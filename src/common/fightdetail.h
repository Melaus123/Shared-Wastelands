/* src/common/fightdetail.h - T-1481 (owner decision 1921 b; F2106 / F2153 / F2158): FIGHT DETAIL - EVERY PLAYER'S CAMERA COUNTS,
 * the engine's loaded-area test it obeys, and the counters of one phase.
 *
 * Each game's engine runs a computer-run character at full detail (the every-frame update, Character +0xE4) only while ITS OWN
 * camera sees it (0x5C94D0, decomp_5c94d0:29-140) - or while the engine's keep-updated test 0x5C6F30 (1.0.68 0x5C79C0) says yes:
 * a player-faction character, or one marked 'engaged with a player' (decomp_5c6f30:17-19). Off camera the rest get turns about 6 a
 * frame, one hit check per turn (decomp_609b00:55-58, decomp_7862f0:63-90): with the deciding game's camera far, its NPC fights
 * resolve about a tenth of the blows per fighter (F2153 / F2158).
 *
 * The mod hooks that keep-updated test (spawn.cpp detour_KeepUpdatedTest, row CharacterKeepUpdatedTest, T-1411). After the engine's
 * own 'no', the hook also answers 'keep' for a character ANY other player's camera sees (common/camview.h: each game shares its
 * camera; the remote rule is the engine's own camera rule, 0x5C94D0:41-84), where the engine's own loaded-area test passes - so
 * whatever any player looks at runs as it does in single player.
 * T-1494 (owner decision 1926 d): the hook ALSO answers 'keep' for a character within the near radius R (horizontal x, z distance)
 * of a player's character (towngen.cpp TownGenPlayerPositions, each position tagged: this game's own player character, or a copy
 * of another player's) where the same loaded-area test passes: off camera the engine's rotation (0x7862F0: about 6 a frame, the
 * rest banked) moves a character in jumps (F2204). Which player's characters count depends on who runs the character (RunKind,
 * NearDecide): one this game runs - within R of ANOTHER player's character; a copy of a character another game runs - within R
 * of this game's OWN player character, and only while this game runs faster than normal speed (SpeedFast); one whose runner is
 * not known - within R of any player's character. That is the release behaviour ('near'), with no switch. The modes below exist
 * for the TEST-ONLY `fightdetail` lever of the DEV build (02-project-rules.md:36):
 *   kOff     - nothing more: the engine's answer (and the carry keep of T-1411) exactly as before;
 *   kCamera  - another player's camera alone (T-1481's behaviour; for measuring);
 *   kAll     - every character the view pass asks about (the measuring upper bound);
 *   kNear    - a camera sees it OR the near rule above keeps it - the release behaviour (the default);
 *   kNearAny - a camera sees it OR it stands within R of any player's character, whoever runs it (the untagged test; for comparing).
 *
 * And the counters of one phase (the time between two mode switches, or a world's start): frame time, how many characters had the
 * every-frame flag each frame, the blows this game decided and the blows it received, the cameras known, written as one [DETAIL]
 * REPORT line.
 *
 * Pure: no engine memory, no globals, no Windows; the offline suite drives it. C++03 (VS2010 v100).
 */
#pragma once

#include <algorithm>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

namespace fightdetail {

const int kOff    = 0;
const int kCamera = 1;
const int kAll    = 2;
const int kNear   = 3;
const int kNearAny = 4;   /* TEST-ONLY (DEV lever): near with the untagged test - within R of any player's character, whoever runs it */

/* The mode every build starts in, and the only one a release build has (owner decisions 1921 b, 1926 d). */
const int kDefaultMode = kNear;

/* T-1494: the near radius R - its default (camview::kRangeFallback, the NPC View Range option's lowest value) and the range the
   TEST-ONLY `fightdetail near <R>` accepts; the most player-character positions published (more are published as 'all near' and
   counted); how often the main thread publishes them. */
const float kNearDefaultR = 1000.0f;
const float kNearMinR = 100.0f, kNearMaxR = 20000.0f;
const int   kMaxNear = 256;
const unsigned long kNearPublishMs = 200ul;

/* The bound of the frame-time samples kept for the percentile (about 55 minutes at 60 frames a second). */
const size_t kMaxFrameSamples = 200000;

inline const char* ModeName(int m)
{
    return m == kOff ? "off" : m == kCamera ? "camera" : m == kAll ? "all" : m == kNear ? "near" : m == kNearAny ? "nearany" : "?";
}

/* `fightdetail off|camera|all|near|nearany` -> the mode, or -1 for anything else. */
inline int ParseMode(const std::string& s)
{
    if (s == "off") return kOff;
    if (s == "camera") return kCamera;
    if (s == "all") return kAll;
    if (s == "near") return kNear;
    if (s == "nearany") return kNearAny;
    return -1;
}

/* `fightdetail near <R>`: the whole word a plain number (digits, one optional point) from kNearMinR to kNearMaxR, edges included
   -> *r; false (and *r untouched) for anything else. */
inline bool ParseNearR(const std::string& s, float* r)
{
    if (r == 0 || s.empty()) return false;
    int points = 0, digits = 0;
    for (size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] == '.') { if (++points > 1) return false; }
        else if (s[i] >= '0' && s[i] <= '9') ++digits;
        else return false;
    }
    if (digits == 0) return false;
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    double v = 0.0;
    in >> v;
    if (in.fail()) return false;
    if (!(v >= (double)kNearMinR && v <= (double)kNearMaxR)) return false;
    *r = (float)v;
    return true;
}

/* The hook's extra answer by mode, asked only after the engine said 'no' (the loaded-area test comes after it, camview::Keeps):
   all - every character; camera - when another player's camera sees it; near and nearany - when a camera sees it or the mode's
   near test keeps it (near: NearDecide's keep; nearany: NearKeeps); off (or an unknown mode) - never. */
inline bool ModeKeeps(int mode, bool cameraKeeps, bool nearKeeps)
{
    if (mode == kAll) return true;
    if (mode == kCamera) return cameraKeeps;
    if (mode == kNear || mode == kNearAny) return cameraKeeps || nearKeeps;
    return false;
}

/* T-1494: does (x, z) stand within r (horizontal distance, squared compare, the edge counts as within) of any of the n published
   player-character positions? n < 0 = more player characters than kMaxNear were found: every character is near. n is clamped to
   kMaxNear; a position that is not a number is never near. */
inline bool NearKeeps(const float* px, const float* pz, int n, float x, float z, float r)
{
    if (n < 0) return true;
    if (px == 0 || pz == 0 || n == 0) return false;
    if (n > kMaxNear) n = kMaxNear;
    const float r2 = r * r;
    for (int i = 0; i < n; ++i)
    {
        const float dx = x - px[i], dz = z - pz[i];
        if (dx * dx + dz * dz <= r2) return true;
    }
    return false;
}

/* WHO RUNS A CHARACTER, for the near rule. kRunsHere: this game decides it (its uid is in this game's owned set); kCopy: another
   game decides it (a uid the mod knows that is not this game's, while the owned mirror is exact - only then is its 'not mine'
   proof); kUnknown: a character the mod has no uid for (0), or a 'not mine' while the mirror is not exact. */
const int kRunsHere = 0;
const int kCopy     = 1;
const int kUnknown  = 2;

inline int RunKind(unsigned int uid, bool mine, bool mirrorExact)
{
    if (uid == 0) return kUnknown;
    if (mine) return kRunsHere;
    return mirrorExact ? kCopy : kUnknown;
}

/* Each published player-character position carries a tag: whose player character stands there. Any tag but kTagOwn counts as
   another player's. */
const unsigned char kTagOwn    = 0;   /* this game's own player character */
const unsigned char kTagRemote = 1;   /* a copy of another player's character */

/* FAST: this game runs faster than normal speed. m = its recent game speed (replicate.cpp g_gameSpeedM =
   followplay::SpeedRecentMul: the highest live speed over the last 1-2 real seconds, never below 1; the speed steps are whole
   numbers). Above 1.5: 1x reads as not fast, 2x and above as fast; a value that is not a number is not fast. */
const float kFastSpeed = 1.5f;
inline bool SpeedFast(float m) { return m > kFastSpeed; }

/* The near rule's answer for one character (NearDecide). */
const int kNearNo             = 0;   /* within R of no published position */
const int kNearKeepRun        = 1;   /* runs here, within R of another player's character */
const int kNearKeepCopy       = 2;   /* a copy, within R of this game's own player character while this game runs fast */
const int kNearKeepUnk        = 3;   /* runner not known, within R of any player's character */
const int kNearSkipOwnOnly    = 4;   /* runs here, within R only of this game's own player character: not kept by nearness */
const int kNearSkipCopySlow   = 5;   /* a copy within R of this game's own player character at normal speed: not kept by nearness */
const int kNearSkipCopyRemote = 6;   /* a copy within R only of other players' characters: not kept by nearness */

inline bool NearHowKeeps(int how) { return how == kNearKeepRun || how == kNearKeepCopy || how == kNearKeepUnk; }

/* THE NEAR RULE. kind = RunKind's answer (any other value counts as kUnknown); px / pz / tag = the n published positions and their
   tags (no tags: every kind counts as kUnknown); fast = the publish's fast flag; (x, z) the character; r the radius (horizontal,
   squared compare, the edge counts as within, a position that is not a number is never within). n < 0 = more player characters
   than kMaxNear were found: every character counts as near every player (a copy still only while fast). n is clamped to kMaxNear.
   runs here - kept when within r of a position tagged another player's; within r only of own positions: kNearSkipOwnOnly.
   copy      - kept when within r of a position tagged own AND fast; own near but not fast: kNearSkipCopySlow; only other
               players' positions near: kNearSkipCopyRemote.
   unknown   - kept when within r of any position (NearKeeps' answer). */
inline int NearDecide(int kind, const float* px, const float* pz, const unsigned char* tag, int n, bool fast, float x, float z, float r)
{
    if (kind != kRunsHere && kind != kCopy) kind = kUnknown;
    if (tag == 0) kind = kUnknown;
    if (n < 0) return kind == kRunsHere ? kNearKeepRun : kind == kCopy ? (fast ? kNearKeepCopy : kNearSkipCopySlow) : kNearKeepUnk;
    if (px == 0 || pz == 0 || n == 0) return kNearNo;
    if (n > kMaxNear) n = kMaxNear;
    const float r2 = r * r;
    bool own = false, remote = false;
    for (int i = 0; i < n; ++i)
    {
        const float dx = x - px[i], dz = z - pz[i];
        if (!(dx * dx + dz * dz <= r2)) continue;
        if (tag != 0 && tag[i] == kTagOwn) own = true; else remote = true;
    }
    if (!own && !remote) return kNearNo;
    if (kind == kRunsHere) return remote ? kNearKeepRun : kNearSkipOwnOnly;
    if (kind == kCopy) return !own ? kNearSkipCopyRemote : (fast ? kNearKeepCopy : kNearSkipCopySlow);
    return kNearKeepUnk;
}

/* Is a publish of the player positions due (never published, or kNearPublishMs since the last; millisecond ticks, wrap-safe)? */
inline bool NearPublishDue(bool ever, unsigned long lastMs, unsigned long nowMs)
{
    return !ever || (unsigned long)(nowMs - lastMs) >= kNearPublishMs;
}

/* THE ENGINE'S OWN LOADED-AREA TEST, before an extra 'keep'. The engine's keep-updated test 0x5C6F30, on its road for a character
   that is neither player-faction nor 'engaged with a player' (decomp_5c6f30:20-29), answers yes only when the character's area is
   loaded and the character stands inside that area's keep rectangle: area = sectorRecord 0x9B1EC0 of (x, z) (0xA07C50), ZoneMap =
   ZoneManager + 0xC8 + (sx * 64 + sy) * 0x168, none outside 0..63 (0xA07C10); loaded = ZoneMap +0xB1 (0xA081E0); rectangle =
   ZoneMap +0xE8 / +0xEC / +0xF0 / +0xF4 (min x, min z, max x, max z) widened by 10 on every side, then narrowed by 170 on each side
   whose neighbour (the four ZoneMap pointers at +0x128) has neither +0xB1 nor +0xB0 set, the side told by the neighbour's area words
   +0x18 / +0x1C against this area's (0xA088A0, called with DAT_1416e1a90 - the same constant the squad frame check 0x4FE140:47
   passes; the 10 / 170 constants as read for that check, common/liveowner.h kEngineEdgeStrip). The mod asks the same question so
   that a remote camera never keeps a character the engine would not run in a loaded area (a camera over ground this game has not
   loaded keeps nothing). */
const float kAreaSize = 4608.0f, kAreaOrigin = 147456.0f;   /* zones.cpp kSectorSize / kSectorOrigin (poskey.h) */
const int   kAreaGrid = 64;
const float kZoneWiden = 10.0f, kZoneNarrow = 170.0f;

/* The area index of one coordinate as sectorRecord makes it (floor((origin + c) / size)); -1 off the 0..63 grid. */
inline int AreaIndex(float c)
{
    const double v = ((double)kAreaOrigin + (double)c) / (double)kAreaSize;
    if (!(v >= 0.0) || v >= (double)kAreaGrid) return -1;
    return (int)v;
}

/* Inside the keep rectangle? r = the area's own min x, min z, max x, max z; self = its area words; nb* = the n (<= 4) neighbours
   present - their area words and 1 when loaded (+0xB1 or +0xB0), 0 when not. */
inline bool ZoneKeepsPoint(float x, float z, const float* r, int selfX, int selfY, const int* nbX, const int* nbY, const int* nbLoaded, int n)
{
    float minX = r[0] - kZoneWiden, minZ = r[1] - kZoneWiden, maxX = r[2] + kZoneWiden, maxZ = r[3] + kZoneWiden;
    for (int i = 0; i < n && i < 4; ++i)
    {
        if (nbLoaded[i] != 0) continue;
        if (nbX[i] < selfX) minX += kZoneNarrow;
        if (selfX < nbX[i]) maxX -= kZoneNarrow;
        if (nbY[i] < selfY) minZ += kZoneNarrow;
        if (selfY < nbY[i]) maxZ -= kZoneNarrow;
    }
    return minX <= x && x <= maxX && minZ <= z && z <= maxZ;
}

/* A frame longer than this is a load, a world change or a stall of the whole game, not a frame of play: counted as a gap only. */
const float kGapMs = 5000.0f;
inline bool FrameCounted(float ms) { return ms >= 0.0f && ms <= kGapMs; }

/* The p-th percentile (0 < p <= 100) of the samples by the nearest-rank rule: the smallest sample at least p percent of the
   samples are at or below. Reorders *v. 0 when there are none. */
inline float Percentile(std::vector<float>* v, double p)
{
    if (v == 0 || v->empty()) return 0.0f;
    if (p <= 0.0) p = 0.000001;
    if (p > 100.0) p = 100.0;
    const size_t n = v->size();
    const double exact = (p / 100.0) * (double)n;
    size_t rank = (size_t)exact;
    if ((double)rank < exact - 1e-9) ++rank;   /* ceil, a rounding hair below a whole rank not counted */
    if (rank < 1) rank = 1;
    if (rank > n) rank = n;
    std::nth_element(v->begin(), v->begin() + (rank - 1), v->end());
    return (*v)[rank - 1];
}

/* One phase's frame figures, kept on the main thread. */
struct Frames
{
    long long frames;      /* frames measured (each has a time and a full-update count) */
    double    sumMs;
    float     worstMs;
    long long fullSum;     /* characters with the every-frame flag, summed over the frames */
    int       fullMax;
    long long charsSum;    /* registered characters looked at, summed over the frames */
    long long gaps;        /* frames longer than kGapMs - a load or a stall, kept out of every figure above */
};

inline void FramesClear(Frames* f)
{
    f->frames = 0; f->sumMs = 0.0; f->worstMs = 0.0f; f->fullSum = 0; f->fullMax = 0; f->charsSum = 0; f->gaps = 0;
}

inline void FramesAdd(Frames* f, float ms, int full, int chars)
{
    if (!FrameCounted(ms)) { ++f->gaps; return; }
    ++f->frames;
    f->sumMs += ms;
    if (ms > f->worstMs) f->worstMs = ms;
    f->fullSum += full;
    if (full > f->fullMax) f->fullMax = full;
    f->charsSum += chars;
}

/* One phase's melee figures. dec* = blows this game decided (its engine's hit call on a character it runs, or its player
   character's blow on a copy of an NPC another game runs); recv* = blows another game decided, received here (MSG HIT). */
struct Melee
{
    long long decHits;         /* engine hit calls this game decided */
    long long decLanded;       /* answered 2: the wound path ran */
    long long decBlocked;      /* answered 5: blocked (parried) */
    long long decMissed;       /* answered 0: no hit (the victim's combat class said none - missed or dodged) */
    long long decOther;        /* any other answer (landed + blocked + missed + other = hits) */
    long long decStagger;      /* a stumble was picked in the hit (the stumble picker's answer, not none) */
    double    decDmgFlesh;     /* flesh lost by this game's own victims inside the hit calls (sum over body parts) */
    double    decDmgStun;      /* stun damage gained by them likewise */
    long long decDmgUnread;    /* own-victim hits whose health could not be read before and after */
    long long recvArrived;     /* received blows another game decided (ApplyRemoteHit calls that are not echoes) */
    long long recvEcho;        /* this game's own decided blows coming back (already played here; only the owner's health applied) */
    long long recvPlayed;      /* played through this game's engine on the copy */
    long long recvApplied;     /* the owner's health figure written on the copy */
    long long recvHealthChanged;   /* the copy's health differs after the blow's handling from before it */
    long long recvStagger;     /* a stumble was picked in the played hit */
    long long recvStaggerUnknown;  /* the stumble could not be told (picker hook or slot missing) */
};

inline void MeleeClear(Melee* m)
{
    m->decHits = m->decLanded = m->decBlocked = m->decMissed = m->decOther = m->decStagger = 0;
    m->decDmgFlesh = m->decDmgStun = 0.0;
    m->decDmgUnread = 0;
    m->recvArrived = m->recvEcho = m->recvPlayed = m->recvApplied = m->recvHealthChanged = m->recvStagger = m->recvStaggerUnknown = 0;
}

/* Did a health figure change (flesh or stun moved by more than a rounding)? */
inline bool HealthMoved(float fleshBefore, float stunBefore, float fleshAfter, float stunAfter)
{
    const float df = fleshAfter - fleshBefore, ds = stunAfter - stunBefore;
    return df > 0.01f || df < -0.01f || ds > 0.01f || ds < -0.01f;
}

/* One phase's camera figures (main thread; kept is added by the AI worker's hook, approximate). */
struct Cams
{
    int       known;       /* other players' cameras held now (fresh, in the world) */
    int       published;   /* of them, the ones the hook tests now (a camera whose view could not be made is held, not tested) */
    long long kept;        /* the hook's extra 'keep' answers in the phase (by a camera or nearness; every one in all) */
    long long keptCam;     /* T-1494: of them, kept by a camera (in near mode: a camera with no player near - nearness is asked first) */
    long long keptNear;    /* T-1494: of them, kept by nearness to a player's character (near and nearany modes) */
    long long zoneRefused; /* answers a camera (or all) would have given but the engine's loaded-area test refused */
    long long zoneUnread;  /* of them, the area could not be read at all */
    long long staleDrops;  /* cameras dropped with no message for camview::kStaleMs */
    long long leftDrops;   /* cameras dropped on their game's 'out of the world' or on its slot leaving the roster */
    long long malformed;   /* CAM_VIEW messages refused (length, version, flags, a value not finite or out of range, the slot) */
    long long sent;        /* CAM_VIEW messages this game sent */
    long long sendFailed;  /* ... that the live road refused */
    long long camUnread;   /* due sends skipped: this game's camera could not be read */
    float     nearR;       /* T-1494: the near radius R now */
    int       nearLast;    /* T-1494: player-character positions in the last publish (the bound when more were found) */
    int       nearMax;     /* T-1494: the most in one publish in the phase */
    long long nearPubs;    /* T-1494: publishes in the phase (near mode only, every kNearPublishMs) */
    long long nearOver;    /* T-1494: of them, more player characters than kMaxNear - published as 'all near' */
    long long keptNearRun;     /* of keptNear (near mode): characters this game runs, near another player's character */
    long long keptNearCopy;    /* ... copies near this game's own player character while this game ran fast */
    long long keptNearUnk;     /* ... characters whose runner was not known, near any player's character */
    long long skipOwnOnly;     /* near-rule refusals (near mode; a camera may still keep the character): runs here, near only this
                                  game's own player character */
    long long skipCopySlow;    /* ... a copy near this game's own player character while this game ran at normal speed */
    long long skipCopyRemote;  /* ... a copy near only other players' characters */
    int       nearFast;        /* the last publish's fast flag (1 = this game ran faster than normal speed) */
    long long nearFastPubs;    /* publishes in the phase with the fast flag set */
};

inline void CamsClear(Cams* c)
{
    c->known = 0; c->published = 0;
    c->kept = c->zoneRefused = c->zoneUnread = c->staleDrops = c->leftDrops = c->malformed = c->sent = c->sendFailed = c->camUnread = 0;
    c->keptCam = c->keptNear = 0;
    c->nearR = 0.0f; c->nearLast = 0; c->nearMax = 0; c->nearPubs = 0; c->nearOver = 0;
    c->keptNearRun = c->keptNearCopy = c->keptNearUnk = c->skipOwnOnly = c->skipCopySlow = c->skipCopyRemote = 0;
    c->nearFast = 0; c->nearFastPubs = 0;
}

/* The [DETAIL] REPORT line of one phase. p95 is computed by the caller (Percentile); range = this game's own NPC View Range as it
   sends it (0 = unread); hook = the keep-updated hook's state word. */
inline std::string ReportLine(int mode, double secs, const Frames& f, float p95Ms, const Melee& m, const Cams& c, float range, const char* hook)
{
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o.setf(std::ios::fixed);
    o.precision(1);
    const double meanMs = f.frames > 0 ? f.sumMs / (double)f.frames : 0.0;
    const double fullMean = f.frames > 0 ? (double)f.fullSum / (double)f.frames : 0.0;
    const double charsMean = f.frames > 0 ? (double)f.charsSum / (double)f.frames : 0.0;
    o << "[DETAIL] REPORT mode=" << ModeName(mode) << " secs=" << secs
      << " frames=" << f.frames << " meanMs=" << meanMs << " p95Ms=" << (double)p95Ms << " worstMs=" << (double)f.worstMs
      << " fullMean=" << fullMean << " fullMax=" << f.fullMax << " charsMean=" << charsMean
      << " gaps=" << f.gaps << " kept=" << c.kept << " keptCam=" << c.keptCam << " keptNear=" << c.keptNear
      << " zoneRefused=" << c.zoneRefused << " zoneUnread=" << c.zoneUnread
      << " | near R=" << (double)c.nearR << " positions=" << c.nearLast << " positionsMax=" << c.nearMax << " publishes=" << c.nearPubs
      << " overBound=" << c.nearOver
      << " | cameras known=" << c.known << " tested=" << c.published << " staleDrops=" << c.staleDrops << " leftDrops=" << c.leftDrops
      << " malformed=" << c.malformed << " sent=" << c.sent << " sendFailed=" << c.sendFailed << " camUnread=" << c.camUnread
      << " ownRange=" << (double)range
      << " | decided hits=" << m.decHits << " landed=" << m.decLanded << " blocked=" << m.decBlocked << " missed=" << m.decMissed << " other=" << m.decOther
      << " stagger=" << m.decStagger << " dmgFlesh=" << m.decDmgFlesh << " dmgStun=" << m.decDmgStun << " dmgUnread=" << m.decDmgUnread
      << " | received arrived=" << m.recvArrived << " echo=" << m.recvEcho << " played=" << m.recvPlayed << " applied=" << m.recvApplied
      << " healthChanged=" << m.recvHealthChanged << " stagger=" << m.recvStagger << " staggerUnknown=" << m.recvStaggerUnknown
      << " | hook=" << (hook != 0 ? hook : "?")
      << " | nearRule keptNearRun=" << c.keptNearRun << " keptNearCopy=" << c.keptNearCopy << " keptNearUnk=" << c.keptNearUnk
      << " skipOwnOnly=" << c.skipOwnOnly << " skipCopySlow=" << c.skipCopySlow << " skipCopyRemote=" << c.skipCopyRemote
      << " fast=" << c.nearFast << " fastPublishes=" << c.nearFastPubs;
    return o.str();
}

}   /* namespace fightdetail */

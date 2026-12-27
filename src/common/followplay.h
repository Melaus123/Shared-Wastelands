/* src/common/followplay.h - EVERY COPY FOLLOWS BEHIND ITS OWNER: the copy of a character another game owns (a player's own
 * character, its squad, or any NPC) replays its owner's reported route a small fixed delay behind, never past the furthest
 * point the owner is known to have reached, and stops on the exact spot the owner's own stop message names.
 *
 * ONE RULE, ownedmirror.h's: nothing in here reads engine memory, reads a global, calls the operating system or includes
 * a header, so the offline suite drives it directly. replicate.cpp (ApplyRemoteMove, ApplyRemoteMoveStop, FollowDriveStep,
 * ApplyDriveSpeed, the owner's per-frame stop check) calls these.
 *
 *   the recording  = the owner's last kTrackLen reports, each stamped with the OWNER's clock (MOVE's stamp), oldest first;
 *                    a report older than the newest is dropped (MOVE rides the unreliable road and can arrive out of order).
 *   the clock      = the smallest (arrival - stamp) over the last kClockWindowSec: the fastest delivery, so a later report
 *                    reads late by exactly its jitter. Owner time now = arrival time - that offset.
 *   the delay D    = clamp(kDelayIntervals x the measured report interval, kDelayMinSec, kDelayMaxSec): two intervals, so
 *                    one lost report still leaves a real report on either side of the replayed moment.
 *   the target T   = the recording at owner time (now - offset - D), on a straight line between the two reports either side;
 *                    past the newest report it moves on along that report's velocity for at most kExtrapMaxSec, then holds.
 *   N, h           = the newest reported point (the furthest the owner is KNOWN to have reached) and the direction of the
 *                    newest moving report's velocity (unsmoothed).
 *   owner moving   = the newest report is a moving one AND it arrived within the velocity's horizon (OwnerMovingNow): an
 *                    owner that falls silent mid-walk - a character its game stopped streaming without a word - stands
 *                    where it was last reported, so its copy walks there and goes idle.
 *   destination    = the engine's pathfinder walks the copy to: the owner's stop point once it is stated; else N on a
 *                    copy the engine updates only in turns (it moves in big saved-up steps, which must end at a reported
 *                    point), on the copy of a character outside every player stand-in's faction (an NPC copy), or while
 *                    the owner stands; else - a player's copy - the nearer of the owner's goal G (where its Move order's
 *                    walk really ends when its INTENT carries a walk-end block - THE OWNER'S WALK END below -, else the
 *                    ordered point) and the
 *                    keep-walking point K = N + h x KeepWalkDist(owner speed), so a fresh path always lands before the old
 *                    one ends; G counts only within GoalReachDist (game-time ground) of N.
 *   path or push   = a player's copy takes the path from its owner's first moving report; an NPC copy only beyond the
 *                    path-entry distance from its replay target or after a stalled window (FollowPathEnter), and a hidden
 *                    NPC copy re-plans to N only after N moved kNpcHiddenReplanDist (NewestReplanDist).
 *   path service   = the per-frame path budget serves player copies first - their stop issues, then their other issues -
 *                    and NPC copies after them, oldest waiting first within each (PathServeRank); an NPC copy's issue
 *                    always waits for that queue (PathTakesLeftover).
 *   never past     = a copy updated every frame halts the frame it is level with N (or the stop point) along h.
 *   speed          = the error e = (T - copy) . h: behind raises the speed (the catch-up levers, fed e), ahead by more than
 *                    kPaceDeadErr lowers it by up to kPaceMaxCut.
 *   the stop       = the owner sends one stop for any character it streams that moved, the frame the engine's own
 *                    moving flag reads 0 and the body has stood still kStopStillFrames frames running. A player's copy
 *                    arrives within kStopArriveDist of it; an NPC copy, or any copy that has stopped closing on it for
 *                    kStopStallSec (a crowd round the spot), within kStopArriveWide (StopArriveRadius).
 *   idle           = a copy standing on its owner's standing point, on no path, whose replay has passed the owner's last
 *                    moving report: only the arrival stop acts on it, so its replay is not run (ReplayIdle).
 *   behind schedule= no stop is stated and the target T lies further from the owner's newest reported point O (the last
 *                    report that reached this game, recorded or not) than the delay allows (BehindScheduleStep). Then the
 *                    recording no longer says where the owner is: the copy aims at O, its destination is O, its catch-up is
 *                    fed by its distance to O and the never-past halt is off (its path and push end at O itself) - the way
 *                    the drive before the follow drive closed a gap. Every snap of a follow copy places it on O, or on the
 *                    stated stop point (OwnerPoint), never on a target the recording left behind.
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for.
 */
#ifndef FOLLOWPLAY_H_INCLUDED
#define FOLLOWPLAY_H_INCLUDED

namespace followplay {

const int    kTrackLen        = 16;      /* 16 reports at ~0.1 s = 1.6 s: the delay plus a lost burst */
const double kDelayDefaultSec = 0.2;     /* the delay while no report interval has been measured */
const double kDelayMinSec     = 0.15;    /* covers the newest report's largest measured age (0.12 s) */
const double kDelayMaxSec     = 0.30;    /* a slow owner's longer interval never pushes the delay past this */
const double kDelayIntervals  = 2.0;     /* the delay in report intervals */
const double kExtrapMaxSec    = 0.05;    /* the furthest the target is moved on past the newest report */
const double kClockWindowSec  = 5.0;     /* the clock offset is the smallest gap over this long */
const float  kKeepWalkSec     = 0.75f;   /* the keep-walking point lies this many seconds of the owner's speed beyond N ... */
const float  kKeepWalkPad     = 2.0f;    /* ... plus this many units ... */
const float  kKeepWalkMin     = 8.0f;    /* ... at least this ... */
const float  kKeepWalkMax     = 60.0f;   /* ... at most this */
const float  kPastSlack       = 0.5f;    /* a copy less than this short of the limit along h is level with it */
const float  kPastRange       = 30.0f;   /* the never-past check applies only this close to the limit */
const float  kRestartAhead    = 6.0f;    /* a halted copy starts again once N is this far ahead of it along h */
const float  kBoostEnterLag   = 4.0f;    /* the run raise starts this far behind the target ... */
const float  kBoostLeaveLag   = 1.0f;    /* ... and ends under this */
const float  kPaceDeadErr     = 1.5f;    /* ahead of the target by more than this: slowed */
const float  kPaceFullErr     = 10.0f;   /* the full cut at this far ahead */
const float  kPaceMaxCut      = 0.3f;    /* at most 30% off the speed */
const float  kStopStillMove   = 0.05f;   /* the body moved less than this since the previous frame: still */
const int    kStopStillFrames = 2;       /* still this many frames running (with the engine's flag 0) = stopped */
const int    kStopStillPasses = 2;       /* an unreadable flag: still on this many FULL (12-frame) send passes running = stopped */
const float  kStopArriveDist  = 0.5f;    /* the arrival radius of the last push onto a stated stop point */
const float  kGoalSameDist    = 2.0f;    /* a goal within this of the one a stop used up is that goal again */
const float  kStopSameDist    = 0.5f;    /* a moving report this close to the stop point is the stop's own trailing report */
const float  kStopLeaveDist   = 2.0f;    /* any report this far from the stop point, stamped after it, ends the stop */
const double kReplaySettleSec = 1.0;     /* the replay has passed the last moving report this long after delay D */
const float  kStopArriveWide  = 1.5f;    /* the stop's arrival radius for an NPC copy, or a copy that stopped closing on it:
                                            the general arrival radius, which NPC copies stopped within before the follow drive */
const float  kStopProgressMin = 0.25f;   /* closing on the stop point = a new nearest distance by at least this much ... */
const double kStopStallSec    = 1.0;     /* ... within this long; none = the copy stopped closing (blocked by bodies round the
                                            spot). A walking copy closes by several units a second; four 0.25 u steps at most
                                            fit between the two radii, so a jittering body cannot hold the narrow one long */
const double kBehindPadSec   = 0.1;    /* behind schedule: T further from O than the owner's speed x (D + this) ... */
const float  kBehindPadDist  = 4.0f;   /* ... + this. A healthy recording keeps T within speed x D of O (the newest report's
                                          owner time is never later than the owner time the copy reads now, and T is D before
                                          that). The pad is one report interval of the owner's motion - the reported speed
                                          is one 0.1 s sample's and an owner speeding up outruns it - plus kBoostEnterLag, the
                                          lag at which the follow catch-up starts anyway: a walker (27 u/s, D 0.2) is behind
                                          past 12.1 u against 5.4 u on schedule, a runner (73 u/s) past 25.9 u against 14.6 */
const float  kNpcHiddenReplanDist = 12.0f;   /* a hidden NPC copy re-plans to N once N moved this far from its destination:
                                            3 x the visible re-plan distance, a third of the path requests of a running NPC
                                            nobody sees; under half a second of a 27 u/s run, and well inside the never-past
                                            range and the teleport distance */

/* One MOVE sample's own verdict (the owner's MeasureVelocity). */
const int kSampleNone   = 0;
const int kSampleMoving = 1;
const int kSampleStill  = 2;

enum { kModeEmpty = 0, kModeInterp = 1, kModeExtrap = 2, kModeHeld = 3 };
enum { kDestNone = 0, kDestStop = 1, kDestGoal = 2, kDestKeep = 3, kDestNewest = 4 };
enum { kMoveApply = 0, kMoveStale = 1, kMoveClearsStop = 2 };

inline bool FpFinite(double v) { return v == v && v < 1.0e300 && v > -1.0e300; }
inline bool FpFiniteF(float v) { return v == v && v < 3.0e38f && v > -3.0e38f; }

/* GAME SPEED (T-1494). The replay runs on REAL time - the owner's stamps, the clock offset, the delay D, the report cadence - and
   stays there. A limit about what a BODY can do is a distance per GAME second: at game speed k a body covers k times the ground
   per real second. ScaledLimit widens such a limit by m, this game's recent speed; m of 1 or less (or not a number) leaves it at
   its written value, so at 1x every limit is unchanged. */
const float  kSpeedMulMax     = 10.0f;    /* a live speed above this is not a game speed (a bad read): it counts as this */
const double kSpeedWindowSec  = 1.0;      /* m is the highest live speed over the current window and the one before it */
const double kSpeedSameAsReal = 1.0e-3;   /* a window's mean game speed this close to 1 is 1 exactly */
inline float ScaledLimit(float base, float m) { return (FpFiniteF(m) && m > 1.0f) ? base * m : base; }
/* m: the highest live game speed this game ran at over the last 1-2 real seconds, at least 1. A speed-up counts at once; a
   slow-down only once both windows have passed, so a gate stays wide while the owner's game may still run at the higher speed
   (the world speed reaches the two games one message apart). A pause (live speed 0) adds nothing. */
struct SpeedRecent { double curAt; float curMax, prevMax; };
inline void SpeedRecentReset(SpeedRecent* r) { r->curAt = 0.0; r->curMax = r->prevMax = 0.0f; }
inline void SpeedRecentNote(SpeedRecent* r, double now, float live)
{
    if (!FpFinite(now)) return;
    if (r->curAt <= 0.0 || now < r->curAt || now - r->curAt >= kSpeedWindowSec)
    {
        r->prevMax = (r->curAt > 0.0 && now >= r->curAt && now - r->curAt < 2.0 * kSpeedWindowSec) ? r->curMax : 0.0f;
        r->curAt = now; r->curMax = 0.0f;
    }
    float v = (FpFiniteF(live) && live > 0.0f) ? live : 0.0f;
    if (v > kSpeedMulMax) v = kSpeedMulMax;
    if (v > r->curMax) r->curMax = v;
}
inline float SpeedRecentMul(const SpeedRecent& r) { const float m = r.curMax > r.prevMax ? r.curMax : r.prevMax; return m > 1.0f ? m : 1.0f; }
/* The sender's scale for one sample window: its mean game speed, game seconds / real seconds (1 exactly within kSpeedSameAsReal
   of it; at most kSpeedMulMax). 0 = no game time passed in the window (the game stood paused): the body cannot have moved by
   itself, so the window gives no sample. A real span that is not positive, or a time that is not a number, keeps the scale 1. */
inline int SendSpeedScale(double gameDt, double realDt, float* mul)
{
    *mul = 1.0f;
    if (!(realDt > 0.0) || !FpFinite(realDt) || !FpFinite(gameDt)) return 1;
    if (!(gameDt > 0.0)) return 0;
    double k = gameDt / realDt;
    if (k > 1.0 - kSpeedSameAsReal && k < 1.0 + kSpeedSameAsReal) k = 1.0;
    if (k > (double)kSpeedMulMax) k = (double)kSpeedMulMax;
    *mul = (float)k;
    return 1;
}

struct Sample { float x, y, z, vx, vz; double t; bool still; };
struct Track { Sample s[kTrackLen]; int first; int n; };

inline void TrackClear(Track* k) { k->first = 0; k->n = 0; }
/* i = 0 the oldest .. n - 1 the newest */
inline const Sample& TrackGet(const Track& k, int i) { return k.s[(k.first + i) % kTrackLen]; }
inline const Sample& TrackNewest(const Track& k) { return TrackGet(k, k.n - 1); }

/* 1 = added, 2 = it replaced the newest (the same owner time), 0 = dropped (older than the newest, or not a number). */
inline int Push(Track* k, const Sample& s)
{
    if (!FpFinite(s.t) || !FpFiniteF(s.x) || !FpFiniteF(s.z) || !FpFiniteF(s.vx) || !FpFiniteF(s.vz)) return 0;
    if (k->n > 0)
    {
        const Sample& nw = TrackNewest(*k);
        if (s.t < nw.t) return 0;
        if (s.t == nw.t) { k->s[(k->first + k->n - 1) % kTrackLen] = s; return 2; }
    }
    if (k->n < kTrackLen) { k->s[(k->first + k->n) % kTrackLen] = s; ++k->n; return 1; }
    k->s[k->first] = s;   /* full: the oldest slot takes the newest */
    k->first = (k->first + 1) % kTrackLen;
    return 1;
}

/* The recording at owner time tPlay. Before the oldest report: the oldest. Between two: a straight line. Past the newest:
   on along its velocity (a still report stays put) for at most maxExtrapSec - kModeExtrap - then held there - kModeHeld. */
inline int TargetAt(const Track& k, double tPlay, double maxExtrapSec, Sample* out)
{
    if (k.n <= 0 || !FpFinite(tPlay)) return kModeEmpty;
    const Sample& o = TrackGet(k, 0);
    if (tPlay <= o.t) { *out = o; return kModeInterp; }
    for (int i = 0; i + 1 < k.n; ++i)
    {
        const Sample& a = TrackGet(k, i);
        const Sample& b = TrackGet(k, i + 1);
        if (tPlay > b.t) continue;
        const double span = b.t - a.t;
        const float u = span > 0.0 ? (float)((tPlay - a.t) / span) : 1.0f;
        out->x = a.x + (b.x - a.x) * u; out->y = a.y + (b.y - a.y) * u; out->z = a.z + (b.z - a.z) * u;
        out->vx = a.vx + (b.vx - a.vx) * u; out->vz = a.vz + (b.vz - a.vz) * u;
        out->t = tPlay; out->still = a.still && b.still;
        return kModeInterp;
    }
    const Sample& nw = TrackNewest(k);
    const double over = tPlay - nw.t;
    const double e = over < maxExtrapSec ? over : maxExtrapSec;
    *out = nw;
    if (!nw.still) { out->x = nw.x + nw.vx * (float)e; out->z = nw.z + nw.vz * (float)e; }
    out->t = tPlay;
    return over <= maxExtrapSec ? kModeExtrap : kModeHeld;
}

/* The owner moves now: its newest report is a moving one and it arrived no more than maxAgeSec ago (newestAgeSec, the
   velocity's horizon - the expiry the copy's arrival stop uses). An owner game does not announce every character it stops
   streaming, and silence means stop: an expired moving report is the owner standing where it was last reported. A value
   that is not a number is not moving. */
inline bool OwnerMovingNow(const Track& k, double newestAgeSec, double maxAgeSec)
{
    if (k.n <= 0 || TrackNewest(k).still) return false;
    return FpFinite(newestAgeSec) && FpFinite(maxAgeSec) && newestAgeSec <= maxAgeSec;
}

/* h: the unit direction of the newest MOVING report's velocity, and that report's speed. false = none in the recording. */
inline bool RouteHeading(const Track& k, float* hx, float* hz, float* speed)
{
    for (int i = k.n - 1; i >= 0; --i)
    {
        const Sample& s = TrackGet(k, i);
        if (s.still) continue;
        const float v2 = s.vx * s.vx + s.vz * s.vz;
        if (!(v2 > 1.0e-6f) || !FpFiniteF(v2)) continue;
        float v = v2 > 1.0f ? v2 : 1.0f;   /* the square root by Newton steps: no <cmath> in a pure header */
        for (int j = 0; j < 40; ++j) v = 0.5f * (v + v2 / v);
        *hx = s.vx / v; *hz = s.vz / v; *speed = v;
        return true;
    }
    return false;
}

/* The point of segment a-b nearest (x, z): *u its fraction along a-b (0..1; a segment of no length gives 0); returns the squared
   distance to it. */
inline float SegNear2(float ax, float az, float bx, float bz, float x, float z, float* u)
{
    const float sx = bx - ax, sz = bz - az;
    const float l2 = sx * sx + sz * sz;
    float f = l2 > 1.0e-6f ? ((x - ax) * sx + (z - az) * sz) / l2 : 0.0f;
    if (f < 0.0f) f = 0.0f;
    if (f > 1.0f) f = 1.0f;
    const float px = ax + sx * f - x, pz = az + sz * f - z;
    *u = f;
    return px * px + pz * pz;
}

/* lagT's half: the owner time at which the recorded route passes nearest (x, z) - the copy is where the owner was then.
   false = no recording. */
inline bool TrackTimeNear(const Track& k, float x, float z, double* t)
{
    if (k.n <= 0) return false;
    if (k.n == 1) { *t = TrackGet(k, 0).t; return true; }
    float best = -1.0f; double bt = 0.0;
    for (int i = 0; i + 1 < k.n; ++i)
    {
        const Sample& a = TrackGet(k, i);
        const Sample& b = TrackGet(k, i + 1);
        float u = 0.0f;
        const float d2 = SegNear2(a.x, a.z, b.x, b.z, x, z, &u);
        if (best < 0.0f || d2 < best) { best = d2; bt = a.t + (b.t - a.t) * u; }
    }
    *t = bt;
    return true;
}

/* T-1494 measure (owner 1958 b), LOG ONLY - what the drift bar reads: how far (x, z) is from the owner's recent path, the
   recorded track from the replay point (the recording at owner time tFrom, as TargetAt gives it) through every report after
   tFrom up to tTo (the newest report's time), and on to the end point (ex, ez) when haveEnd (a held stop: the stated stop
   point). 0 anywhere on that stretch; off it, the distance to its nearest piece; behind the replay point, the distance to the
   replay point. -1 = no recording, or a time or position that is not a number. */
inline float PathStretchDist(const Track& k, double tFrom, double tTo, bool haveEnd, float ex, float ez, float x, float z)
{
    if (k.n <= 0 || !FpFinite(tFrom) || !FpFinite(tTo) || !FpFiniteF(x) || !FpFiniteF(z)) return -1.0f;
    Sample r;
    TargetAt(k, tFrom, kExtrapMaxSec, &r);
    float px = r.x, pz = r.z, u = 0.0f;
    float best = (r.x - x) * (r.x - x) + (r.z - z) * (r.z - z);
    for (int i = 0; i < k.n; ++i)
    {
        const Sample& s = TrackGet(k, i);
        if (!(s.t > tFrom) || s.t > tTo) continue;
        const float d2 = SegNear2(px, pz, s.x, s.z, x, z, &u);
        if (d2 < best) best = d2;
        px = s.x; pz = s.z;
    }
    if (haveEnd && FpFiniteF(ex) && FpFiniteF(ez))
    {
        const float d2 = SegNear2(px, pz, ex, ez, x, z, &u);
        if (d2 < best) best = d2;
    }
    if (!FpFiniteF(best)) return -1.0f;
    float v = best > 1.0f ? best : 1.0f;   /* the square root by Newton steps, as RouteHeading */
    for (int j = 0; j < 40; ++j) v = 0.5f * (v + best / v);
    return best > 0.0f ? v : 0.0f;
}

/* The keep-walking distance beyond N for an owner moving at v (its reported speed, never the copy's). The cap is a distance a
   body covers, so it widens by this game's recent speed m (ScaledLimit). */
inline float KeepWalkDist(float v, float m = 1.0f)
{
    const float u = (v > 0.0f && FpFiniteF(v)) ? v : 0.0f;
    const float hi = ScaledLimit(kKeepWalkMax, m);
    float d = u * kKeepWalkSec + kKeepWalkPad;
    if (d < kKeepWalkMin) d = kKeepWalkMin;
    if (d > hi) d = hi;
    return d;
}

/* T-1494 attempt 3 (H-T1494-reach): the reach within which the owner's Move-order goal ends this walk (FollowDest's goal
   switch), for an owner moving at v (its reported speed, per real second) while this game recently ran at m. The keep-walking
   point must cover the real-time delay, so it keeps KeepWalkDist; the goal's reach is ground a body covers in GAME time - v / m
   (m of 1 or less, or not a number, is 1) - so it is the same ground at every game speed, clamped to kKeepWalkMin..kKeepWalkMax
   unwidened. At m = 1 it equals KeepWalkDist. */
inline float GoalReachDist(float v, float m = 1.0f)
{
    const float u = (v > 0.0f && FpFiniteF(v)) ? v : 0.0f;
    const float k = (FpFiniteF(m) && m > 1.0f) ? m : 1.0f;
    float d = (u / k) * kKeepWalkSec + kKeepWalkPad;
    if (d < kKeepWalkMin) d = kKeepWalkMin;
    if (d > kKeepWalkMax) d = kKeepWalkMax;
    return d;
}

/* The playback delay for a measured report interval (<= 0 = not measured yet). */
inline double PlaybackDelay(double intervalSec)
{
    if (!(intervalSec > 0.0) || !FpFinite(intervalSec)) return kDelayDefaultSec;
    double d = intervalSec * kDelayIntervals;
    if (d < kDelayMinSec) d = kDelayMinSec;
    if (d > kDelayMaxSec) d = kDelayMaxSec;
    return d;
}

/* T-1494 attempt 2 (owner decision 1950 a): THE SENDER'S CADENCE for a MOVING character's report. At live game speed s above 1
   it goes out every max(1, round(base / s)) frames, so one report spans about the ground a 1x report does; at s of 1 or less,
   held (0) or not a number, exactly base (owner 1858: every 12 frames at 1x). s above kSpeedMulMax counts as kSpeedMulMax.
   base 12: 6 frames at 2x, 4 at 3x, 3 at 4x, 2 at 5x (2.4 rounds to 2), 1 at 10x. */
inline int MovingSendEveryTicks(float speed, int base)
{
    if (base < 1 || !FpFiniteF(speed) || !(speed > 1.0f)) return base;
    if (speed > kSpeedMulMax) speed = kSpeedMulMax;
    const int n = (int)((float)base / speed + 0.5f);
    return n < 1 ? 1 : n;
}
/* THE LONGEST REAL TIME BETWEEN TWO REPORTS OF A MOVING CHARACTER OF THE PLAYER'S OWN.
   The cadence above counts frames, so a game that draws fewer than kSendRefFps frames a second would report more rarely than
   the copy's replay can bridge (the delay D is at most kDelayMaxSec, plus kExtrapMaxSec). kMovingSendMaxSec / speed, and never less than the frame cadence takes at kSendRefFps: at
   that rate and above the frames always come first, and a slower game never sends more than one at that rate does. At a speed
   under 1 it stays kMovingSendMaxSec, as the replay runs on real time. 0 = no limit by time: the world stands (speed 0) or the
   speed is not a number. */
const double kMovingSendMaxSec = 0.2;
const double kSendRefFps       = 60.0;
const double kSendClockEps     = 1.0e-6;   /* four frames of 0.05 s are 0.2 s, whatever the last digit of the sum says */
inline double MovingSendMaxGapSec(float speed, int base)
{
    if (!FpFiniteF(speed) || !(speed > 0.0f)) return 0.0;
    double k = speed > 1.0f ? (double)speed : 1.0;
    if (k > (double)kSpeedMulMax) k = (double)kSpeedMulMax;
    const double byTime = kMovingSendMaxSec / k;
    const double byFrames = (double)MovingSendEveryTicks(speed, base) / kSendRefFps;
    return byTime > byFrames ? byTime : byFrames;
}
/* THE SENDER'S PASS OF THIS FRAME, asked once a frame. By frames: a full pass (every character, INTENT, the probes) on every
   base-th frame, a moving pass (only the characters that move) on every MovingSendEveryTicks-th. By the clock: a moving pass
   for the player's own characters as soon as MovingSendMaxGapSec has gone by since they last went out, by either kind of pass.
   The clock never brings a full pass on. Who goes with a pass: SendPassTakes.
     one pass per gap    = the time counts from the pass just made, so one long frame (a load, a hitch) gives one pass.
     no second report    = a frame pass that comes less than one frame cadence and less than the limit after a pass by the clock
                           does not carry the player's own moving characters again: it answers kSendOwnDone. So their reports
                           keep one spacing where the two rhythms do not meet. Everybody else goes with it as with any other.
     the world stands    = frames only.
     no usable time      = (0, not a number, no pass yet) frames only; a clock that stepped back counts from where it is now. */
const int kSendNothing    = 0;
const int kSendFullPass   = 1;
const int kSendMovingPass = 2;
const int kSendByClock    = 4;   /* with kSendMovingPass: the clock brought it, not the frame count */
const int kSendOwnDone    = 8;   /* with a pass by frames: the player's own moving characters went out just before, by the clock */
struct SendClock { double lastAt; long long lastTick; bool byClock; };   /* the last pass that carried the player's own moving characters */
inline void SendClockReset(SendClock* c) { c->lastAt = 0.0; c->lastTick = 0; c->byClock = false; }
inline int SendPassStep(SendClock* c, long long tick, double now, float speed, int base)
{
    if (base < 1) base = 1;
    const int every = MovingSendEveryTicks(speed, base);
    const bool full = (tick % base) == 0;
    const bool byFrames = full || (tick % every) == 0;
    const bool timed = FpFinite(now) && now > 0.0;
    if (timed && now < c->lastAt) c->lastAt = now;
    const double limit = MovingSendMaxGapSec(speed, base);
    const bool due = timed && limit > 0.0 && c->lastAt > 0.0 && now - c->lastAt + kSendClockEps >= limit;
    if (!byFrames && !due) return kSendNothing;
    if (c->byClock && byFrames && !due && tick - c->lastTick < (long long)every) return (full ? kSendFullPass : kSendMovingPass) | kSendOwnDone;
    c->byClock = !byFrames;
    c->lastTick = tick;
    if (timed) c->lastAt = now;
    return full ? kSendFullPass : (byFrames ? kSendMovingPass : (kSendMovingPass | kSendByClock));
}
/* WHO GOES WITH A PASS, and with what. moving = moving at its last report; stopOwed = its stop is armed and not sent yet; own = a
   character of this game's own player faction.
     by frames     = everyone on a full pass, whoever moves (or owes its stop) on a moving pass.
     by the clock  = the player's own characters alone. The engine updates those every frame, wherever the camera is. It moves the
                     other people off camera in turns, several frames' way in one step: read more often than every 12 frames, such a
                     body has not moved, or has moved too far for a walk. The first says it stands, the second gives no speed and is
                     not recorded by its copy, which then falls behind. So nobody else is read, measured or sent by the clock.
     kSendOwnDone  = the player's own moving characters leave their report out: a full pass still gives them the rest of what it
                     carries, a moving pass has nothing for them. */
const int kTakeNothing = 0;   /* not looked at on this pass */
const int kTakeReport  = 1;   /* measured and sent, and whatever else the pass carries */
const int kTakeRest    = 2;   /* what a full pass carries, without the report */
inline int SendPassTakes(int pass, bool moving, bool stopOwed, bool own)
{
    if (pass == kSendNothing) return kTakeNothing;
    const bool full = (pass & kSendFullPass) != 0;
    if (!full && !moving && !stopOwed) return kTakeNothing;
    if ((pass & kSendByClock) != 0) return own ? kTakeReport : kTakeNothing;
    if ((pass & kSendOwnDone) != 0 && own && moving) return full ? kTakeRest : kTakeNothing;
    return kTakeReport;
}
/* WHO STANDS, AND HOW OFTEN HE IS REPORTED (owner 2253). A person who stands still is reported every kStandSendSec of real time.
   Everybody else keeps the full pass's rate, and so does one who has stood for less than kStandTailSec, so the last spot reaches
   every game several times. Standing is read from the live game, never from how long nothing was sent; anything not readable counts
   as not standing. Between two passes each such person is looked at every frame (StandFrameStep): on the first change one report goes
   out in that frame, at the spot he has then and with no velocity, and he is back at the full pass's rate. The velocity is measured
   on every full pass whether he is reported or not, so a walk's first moving report is the one the full pass's rate gives. */
const double kStandSendSec   = 1.0;
const double kStandTailSec   = 1.5;
const double kStandGoneSec   = 3.0;      /* not looked at for this long (another game ran him, his area was away): he starts anew */
const float  kStandMoved     = 0.1f;     /* further than this from the spot last sent: not standing (a slow push or creep) */
const float  kStandTurnCos   = 0.9986f;  /* turned by more than about 3 degrees from the facing last sent */
const float  kStandGaitDiff  = 0.01f;    /* the commanded speed differs from the one last sent */
const float  kStandDestMoved = 0.5f;     /* his movement's destination moved by more than this: a new way to go */
/* why somebody is not standing; kStandOk = he stands */
enum { kStandOk = 0, kStandNew = 1, kStandOwn = 2, kStandAttached = 3, kStandBody = 4, kStandFight = 5, kStandWalk = 6, kStandOrder = 7,
       kStandTurn = 8, kStandTail = 9, kStandReasons = 10 };
enum { kStandReport = 0, kStandSkip = 1, kStandBeat = 2, kStandWake = 3 };   /* the full pass's report, none, the once-a-second one, a change's */
struct StandFacts
{
    int own;                    /* a character of this game's own player faction; not readable counts as one */
    int attached;               /* carried, carrying, in a cage, bed, seat or building slot */
    int body;                   /* down, crawling, limp, or no trusted spot */
    int fight;                  /* fights, swings, blocks, stumbles, or is somebody's target */
    int walk;                   /* walks: the engine's moving flag, a moving sample, or a stop not sent yet */
    int order;                  /* under a Move order */
    int halted;                 /* the engine's 'officially stopped' flag */
    int haveDest; float dx, dz; /* his movement's destination */
    float x, y, z;
    int look; float fx, fz, des;   /* look: facing and commanded speed were read (full pass) */
};
inline void StandFactsClear(StandFacts* f)
{
    f->own = f->attached = f->body = f->fight = f->walk = f->order = f->halted = f->haveDest = f->look = 0;
    f->dx = f->dz = f->x = f->y = f->z = f->fx = f->fz = f->des = 0.0f;
}
struct StandSend
{
    unsigned int uid;
    double busyAt, sentAt, seenAt;   /* last not standing, last reported, last looked at */
    bool thin;                       /* reported once a second now */
    bool haveSent; float x, y, z, fx, fz, des;   /* what the last report said */
    int halted, haveDest; float dx, dz;          /* as they were when he became thin */
};
inline void StandReset(StandSend* s, unsigned int uid, double now)
{
    s->uid = uid; s->busyAt = now; s->sentAt = 0.0; s->seenAt = now; s->thin = false; s->haveSent = false;
    s->x = s->y = s->z = s->fx = s->fz = s->des = 0.0f; s->halted = 0; s->haveDest = 0; s->dx = s->dz = 0.0f;
}
inline int StandBusyWhy(const StandSend& s, const StandFacts& f)
{
    if (f.own != 0) return kStandOwn;
    if (f.attached != 0) return kStandAttached;
    if (f.body != 0) return kStandBody;
    if (f.fight != 0) return kStandFight;
    if (f.walk != 0) return kStandWalk;
    if (f.order != 0) return kStandOrder;
    if (s.haveSent)
    {
        const float mx = f.x - s.x, my = f.y - s.y, mz = f.z - s.z;
        if (!(mx * mx + my * my + mz * mz <= kStandMoved * kStandMoved)) return kStandWalk;   /* not a number: not standing */
    }
    if (s.thin)
    {
        if (s.halted != 0 && f.halted == 0) return kStandOrder;
        if (s.haveDest != f.haveDest) return kStandOrder;
        if (f.haveDest != 0)
        {
            const float ex = f.dx - s.dx, ez = f.dz - s.dz;
            if (!(ex * ex + ez * ez <= kStandDestMoved * kStandDestMoved)) return kStandOrder;
        }
    }
    if (f.look != 0 && s.haveSent)
    {
        const bool a = f.fx != 0.0f || f.fz != 0.0f, b = s.fx != 0.0f || s.fz != 0.0f;
        if (a != b || (a && !(f.fx * s.fx + f.fz * s.fz >= kStandTurnCos))) return kStandTurn;
        const float g = f.des - s.des;
        if (!(g <= kStandGaitDiff && g >= -kStandGaitDiff)) return kStandTurn;
    }
    return kStandOk;
}
inline bool StandBeatDue(const StandSend& s, double now) { return !(now - s.sentAt + kSendClockEps < kStandSendSec); }
/* A full pass: report him at its rate, once a second, or not. *why: the reason of a report at the full rate. */
inline int StandPassStep(StandSend* s, unsigned int uid, const StandFacts& f, double now, int* why)
{
    if (s->uid != uid || !(now >= s->seenAt) || now - s->seenAt > kStandGoneSec) { StandReset(s, uid, now); *why = kStandNew; return kStandReport; }
    s->seenAt = now;
    *why = StandBusyWhy(*s, f);
    if (*why != kStandOk) { s->busyAt = now; s->thin = false; return kStandReport; }
    if (now - s->busyAt < kStandTailSec) { *why = kStandTail; s->thin = false; return kStandReport; }
    if (!s->thin) { s->thin = true; s->haveDest = f.haveDest; s->dx = f.dx; s->dz = f.dz; }
    s->halted = f.halted;
    return StandBeatDue(*s, now) ? kStandBeat : kStandSkip;
}
/* A frame between two passes, for one who is thin: a change reports him in this frame and ends it; else the once-a-second report. */
inline int StandFrameStep(StandSend* s, const StandFacts& f, double now, int* why)
{
    *why = kStandOk;
    if (!s->thin) return kStandSkip;
    s->seenAt = now;
    *why = StandBusyWhy(*s, f);
    if (*why != kStandOk) { s->busyAt = now; s->thin = false; return kStandWake; }
    s->halted = f.halted;
    return StandBeatDue(*s, now) ? kStandBeat : kStandSkip;
}
inline void StandSentNote(StandSend* s, double now, float x, float y, float z, float fx, float fz, float des)
{
    s->sentAt = now; s->haveSent = true; s->x = x; s->y = y; s->z = z; s->fx = fx; s->fz = fz; s->des = des;
}
/* Back at the full pass's rate for kStandTailSec: his report did not go out, or a game has just been given him. */
inline void StandReportSoon(StandSend* s, double now) { s->busyAt = now; s->thin = false; }

/* THE COPY'S SIDE OF IT. The gap between two standing reports says nothing about how often the owner's game reports somebody who
   walks. cadence = that game's own (the gaps of its walking characters, OwnerCadenceStep), or this copy's measured interval, or
   <= 0 = neither is known. A gap kStandGapTimes longer or shorter than that (a once-a-second report; the pass's report right after
   a change's), or with no cadence one near a second, is a standing one: it is kept out of the interval the delay and the velocity's
   horizon are read from. */
const double kStandGapTimes   = 1.5;
const double kStandGapUnknown = 0.9;
inline bool StandingGap(bool wasStill, bool still, double gapSec, double cadence)
{
    if (!wasStill || !still) return false;
    if (!(cadence > 0.0)) return gapSec > kStandGapUnknown;
    return gapSec > cadence * kStandGapTimes || gapSec * kStandGapTimes < cadence;
}
inline double OwnerCadenceStep(double ema, double gapSec)
{
    if (!(gapSec > 0.005 && gapSec < 5.0)) return ema;
    return ema <= 0.0 ? gapSec : ema * 0.8 + gapSec * 0.2;
}
/* The reports a standing gap left out, for a rule that counts reports: 0 with no cadence, at most kStandLeftOutMax. */
const int kStandLeftOutMax = 20;
inline int ReportsLeftOut(double gapSec, double cadence)
{
    if (!(cadence > 0.005) || !(gapSec > 0.0) || !(gapSec < 5.0)) return 0;
    const int n = (int)(gapSec / cadence + 0.5) - 1;
    return n < 0 ? 0 : (n > kStandLeftOutMax ? kStandLeftOutMax : n);
}
/* T-1494 attempt 2: THE INTERVAL THE DELAY IS READ FROM. The receiver's all-reports interval mixes a standing owner's reports
   (still every 12 frames) with a moving one's (every 12 / s), and D is re-read only while the owner stands - so at a sped-up
   speed D would keep the standing cadence. This one is the gap between two MOVING reports in a row, smoothed as the
   all-reports one (0.8 / 0.2, gaps of 5 ms - 5 s only): *lastAt = the previous moving report's arrival, 0 after a standing
   one. Returns the new smoothed gap (<= 0 = none yet). */
inline double MovingIntervalStep(double ema, double* lastAt, double now, bool moving)
{
    if (!moving) { *lastAt = 0.0; return ema; }
    if (*lastAt > 0.0)
    {
        const double d = now - *lastAt;
        if (d > 0.005 && d < 5.0) ema = (ema <= 0.0) ? d : (ema * 0.8 + d * 0.2);
    }
    *lastAt = now;
    return ema;
}
/* The interval PlaybackDelay is given: the moving-report one while this game runs sped up (m > 1) and it was measured; else the
   all-reports one. At 1x both are 12 frames of an owner at 60 frames a second or more; a slower owner's player characters report
   more often while they move (SendPassStep), and either interval then gives the longest delay, kDelayMaxSec. */
inline double DelayInterval(double movingIvl, double anyIvl, float m)
{
    return (FpFiniteF(m) && m > 1.0f && movingIvl > 0.0) ? movingIvl : anyIvl;
}

/* The owner's clock, per owner game: the stamp (u32 milliseconds) unwrapped against the last one, and the offset. */
struct ClockOff { bool have; double curMin, prevMin, bucketAt; bool haveStamp; double lastMs; };
inline void ClockReset(ClockOff* c) { c->have = false; c->curMin = c->prevMin = 0.0; c->bucketAt = 0.0; c->haveStamp = false; c->lastMs = 0.0; }
/* A u32 millisecond stamp as a continuous count of milliseconds: the wrap at 2^32 is taken against the last stamp seen. */
inline double StampUnwrapMs(ClockOff* c, unsigned int stamp)
{
    const double kWrap = 4294967296.0;
    double v = (double)stamp;
    if (c->haveStamp)
    {
        const double cycles = (double)(long long)(c->lastMs / kWrap);   /* whole wraps in the count so far */
        v = cycles * kWrap + (double)stamp;
        if (v < c->lastMs - kWrap * 0.5) v += kWrap;
        else if (v > c->lastMs + kWrap * 0.5) v -= kWrap;
    }
    if (!c->haveStamp || v > c->lastMs) c->lastMs = v;
    c->haveStamp = true;
    return v;
}
/* One report's (arrival, owner time) in seconds: the offset = the smallest arrival - owner time over the last 2 half-windows
   (kClockWindowSec in all). Returns the offset to use now. */
inline double ClockOffsetUpdate(ClockOff* c, double arrival, double ownerT)
{
    const double gap = arrival - ownerT;
    if (!FpFinite(gap)) return c->have ? (c->curMin < c->prevMin ? c->curMin : c->prevMin) : 0.0;
    if (!c->have) { c->have = true; c->curMin = gap; c->prevMin = gap; c->bucketAt = arrival; }
    else if (arrival - c->bucketAt >= kClockWindowSec * 0.5 || arrival < c->bucketAt)
    {
        c->prevMin = c->curMin; c->curMin = gap; c->bucketAt = arrival;
    }
    else if (gap < c->curMin) c->curMin = gap;
    return c->curMin < c->prevMin ? c->curMin : c->prevMin;
}

/* e = (T - copy) . h: positive = the copy is behind the target along the owner's route. */
inline float AlongError(float tx, float tz, float cx, float cz, float hx, float hz) { return (tx - cx) * hx + (tz - cz) * hz; }

/* A point never past the limit (lx, lz) along h: one beyond it is moved back along h onto the limit's crossing line. */
inline void ClampToLimit(float tx, float tz, float lx, float lz, float hx, float hz, float* ox, float* oz)
{
    const float over = (tx - lx) * hx + (tz - lz) * hz;
    if (over > 0.0f) { *ox = tx - hx * over; *oz = tz - hz * over; }
    else { *ox = tx; *oz = tz; }
}

/* The never-past check: the copy at (cx, cz), within kPastRange of the limit, is level with it along h (less than
   kPastSlack short of it, or past it) - it halts. */
inline bool NeverPastHalt(float cx, float cz, float lx, float lz, float hx, float hz)
{
    const float dx = cx - lx, dz = cz - lz;
    const float d2 = dx * dx + dz * dz;
    if (!FpFiniteF(d2) || d2 > kPastRange * kPastRange) return false;
    return dx * hx + dz * hz > -kPastSlack;
}
/* A halted copy starts again once N is more than kRestartAhead ahead of it along h. */
inline bool NeverPastRestart(float cx, float cz, float nx, float nz, float hx, float hz)
{
    return (nx - cx) * hx + (nz - cz) * hz > kRestartAhead;
}

/* THE DESTINATION the engine's pathfinder walks the copy to. */
struct DestIn
{
    bool stopHeld; float sx, sz;          /* the owner's stated stop point */
    bool hidden;                          /* the engine updates this copy only in turns (Character +0xE4 == 0) */
    bool ownerMoving;                     /* the owner's newest report is a moving one */
    bool haveN; float nx, nz;             /* N */
    bool haveH; float hx, hz, v;          /* h and the owner's reported speed */
    bool haveG; float gx, gz;             /* the owner's goal: its walk end (WalkEndApply), or the ordered point when no walk-end block came */
    float cx, cz;                         /* the copy */
    bool playerCopy;                      /* the character is in a player stand-in's faction */
};
/* An NPC copy - whose owner gives it no Move order, so no goal ends a keep-walking path - walks only to N, as a hidden copy
   does: never to a point past where its owner is known to be. */
/* The owner's goal (its walk end, or the ordered point when no walk-end block came) ends this walk only when the owner's newest known point already stands within reach of it - within the
   ground the owner covers in kKeepWalkSec of game time. A goal that is merely ahead along the owner's heading but off to the side of a route that
   bends is not the walk's next point: the copy would plan its own route to it and leave the owner's. The reach is
   GoalReachDist, not the keep-walking distance (which covers the real-time delay). */
inline bool GoalNearNewest(const DestIn& in, float reach)
{
    const float ex = in.gx - in.nx, ez = in.gz - in.nz;
    const float d2 = ex * ex + ez * ez;
    return FpFiniteF(d2) && d2 <= reach * reach;
}
inline int FollowDest(const DestIn& in, float* dx, float* dz, float m = 1.0f)
{
    if (in.stopHeld) { *dx = in.sx; *dz = in.sz; return kDestStop; }
    if (!in.haveN) return kDestNone;
    *dx = in.nx; *dz = in.nz;
    if (!in.ownerMoving || !in.haveH) return kDestNewest;
    const float alongN = (in.nx - in.cx) * in.hx + (in.nz - in.cz) * in.hz;
    const float alongG = in.haveG ? (in.gx - in.cx) * in.hx + (in.gz - in.cz) * in.hz : -1.0f;
    const bool gAhead = in.haveG && FpFiniteF(alongG) && alongG >= 0.0f;   /* behind the copy: passed, so not this trip's */
    const float kw = KeepWalkDist(in.v, m);
    const float reach = GoalReachDist(in.v, m);   /* game-time ground: the same at every game speed */
    if (in.hidden || !in.playerCopy)
    {
        if (gAhead && alongG < alongN && GoalNearNewest(in, reach)) { *dx = in.gx; *dz = in.gz; return kDestGoal; }
        return kDestNewest;
    }
    if (gAhead && alongG < alongN + reach && GoalNearNewest(in, reach)) { *dx = in.gx; *dz = in.gz; return kDestGoal; }
    *dx = in.nx + in.hx * kw; *dz = in.nz + in.hz * kw;
    return kDestKeep;
}

/* THE OWNER'S WALK END (owner 1966 b; F2313). A player's own walk ends where the engine's route-finder put its route's end - the
   path agent's route end, which can lie tens of units from the ordered point - not on the ordered point. The owner reads that end
   only while the route has landed (moving state kWalkStateLanded, route status kWalkStatusLanded): before landing the field holds
   the old position, right after a re-order the previous route's end, after the stop the stop position. It rides the order's INTENT
   (aiplan.h, the walk-end block) under the order's number - the owner's clock (ms) when it first saw the order; every Move-order
   INTENT of the owner game's own player character carries the block (flags 0 until an end has landed). A copy whose INTENT carries
   the block aims at that walk end, never the ordered point, and has no goal while the block carries no end; an INTENT with no block
   (an NPC's) keeps the ordered point as the goal, unchanged (replicate.cpp ApplyRemoteWalkEnd). */
const float kWalkOrderSameDist = 2.0f;    /* an ordered point within this of the walk's own is the same order (cooppath's resend distance) */
const float kWalkEndSameDist   = 0.5f;    /* a landed end within this of the one sent is not sent again; within this of the previous
                                             walk's end it may be that walk's end still standing */
const float kWalkAgentNearDist = 10.0f;   /* the path agent's own position within this of the character's in x,z: the agent is this
                                             character's and its units are read right (T3185: equal in x,z) */
const int   kWalkStateLanded   = 2;       /* the path agent's moving state once its route has landed ... */
const int   kWalkStatusLanded  = 1;       /* ... and its route status */

/* THE OWNER's side, per character. */
struct WalkEndOwner
{
    unsigned int uid;                 /* the character this is for: a send slot another uid takes starts afresh */
    int haveOrder; float ox, oz;      /* the Move order the walk follows: its ordered point */
    unsigned int order;               /* the order's number: the owner's clock (ms) when it was first seen, above the previous one */
    int unlanded;                     /* a read not landed was seen since this order began */
    int lastHave; float lx, lz;       /* the newest landed end read, of any route (a job's, a follow's, a Move order's) */
    int prevHave; float px, pz;       /* the landed end standing when this order began: the previous walk's */
    int sent; float ex, ey, ez;       /* the walk end sent for this order */
    int player;                       /* the last good answer to 'this game's own player character?' (1 / 0; -1 none yet) */
};
inline void WalkEndOwnerReset(WalkEndOwner* w, unsigned int uid)
{
    w->uid = uid; w->haveOrder = 0; w->ox = w->oz = 0.0f; w->order = 0; w->unlanded = 0;
    w->lastHave = 0; w->lx = w->lz = 0.0f; w->prevHave = 0; w->px = w->pz = 0.0f; w->sent = 0; w->ex = w->ey = w->ez = 0.0f;
    w->player = -1;
}
/* This game's own player character? pod: the faction read now - 1 yes, 0 no, -1 the read failed. A failed read uses the character's
   last good answer, and with none counts as yes: its Move-order INTENT then carries a block (flags 0 until an end lands), never no
   block - which would make a player's copy aim at the ordered point. 1 / 0. */
inline int WalkEndPlayer(WalkEndOwner* w, int pod)
{
    if (pod == 0 || pod == 1) { w->player = pod; return pod; }
    return w->player == 0 ? 0 : 1;
}
/* (ax, az) within r of (bx, bz); a distance that is not a number is not near */
inline bool WalkNear(float ax, float az, float bx, float bz, float r)
{
    const float dx = ax - bx, dz = az - bz, d2 = dx * dx + dz * dz;
    return FpFiniteF(d2) && d2 <= r * r;
}
/* A Move order's ordered point (ox, oz) this pass, at owner clock nowMs. 1 = a new walk (none followed, or the point moved more than
   kWalkOrderSameDist): its number is nowMs, or one above the previous number when the clock has not passed it (two orders never
   share a number), and never 0 (the copy ignores an unnumbered block); nothing is sent for it yet; the landed end standing now (of
   any route - WalkEndNoteLanded) is kept as the previous walk's. 0 = the same walk. */
inline int WalkEndOrderSeen(WalkEndOwner* w, float ox, float oz, unsigned int nowMs)
{
    if (w->haveOrder && WalkNear(ox, oz, w->ox, w->oz, kWalkOrderSameDist)) return 0;
    const unsigned int next = w->order + 1u;
    w->order = (w->order != 0u && (int)(nowMs - next) < 0) ? next : nowMs;
    if (w->order == 0u) w->order = 1u;
    w->haveOrder = 1; w->ox = ox; w->oz = oz; w->unlanded = 0; w->sent = 0;
    w->prevHave = w->lastHave; w->px = w->lx; w->pz = w->lz;
    return 1;
}
/* No Move order this pass: the next one is a new walk. */
inline void WalkEndNoOrder(WalkEndOwner* w) { w->haveOrder = 0; }
/* A landed read of the path agent (WalkEndRead's terms): the route has landed, the agent is the character's, the end is a number. */
inline bool WalkEndLanded(int readOk, int state, int status, int agentNear, float ex, float ez)
{
    return readOk != 0 && state == kWalkStateLanded && status == kWalkStatusLanded && agentNear != 0 && FpFiniteF(ex) && FpFiniteF(ez);
}
/* A pass with no Move order (a job's or a follow's route): its landed end is remembered all the same, so a Move order that comes
   next does not take that route's end, still standing, for its own (the previous walk's end, WalkEndOrderSeen / WalkEndRead). */
inline void WalkEndNoteLanded(WalkEndOwner* w, int readOk, int state, int status, int agentNear, float ex, float ez)
{
    if (WalkEndLanded(readOk, state, status, agentNear, ex, ez)) { w->lastHave = 1; w->lx = ex; w->lz = ez; }
}
/* This pass's read of the path agent for the walk: readOk the agent was read; state / status its moving state and route status;
   agentNear its own position lies on the character (kWalkAgentNearDist); (ex, ez) its route end. 1 = the walk's end: the route has
   landed, the agent is the character's, the end is a number, and it is not the previous walk's end still standing - an end within
   kWalkEndSameDist of that counts only once a read not landed was seen since the order began. Any read not landed is never the end. */
inline int WalkEndRead(WalkEndOwner* w, int readOk, int state, int status, int agentNear, float ex, float ez)
{
    if (!w->haveOrder || !readOk) return 0;
    if (state != kWalkStateLanded || status != kWalkStatusLanded) { w->unlanded = 1; return 0; }
    if (!agentNear || !FpFiniteF(ex) || !FpFiniteF(ez)) return 0;
    w->lastHave = 1; w->lx = ex; w->lz = ez;
    /* a new walk that lands within kWalkEndSameDist of the previous end with no read not landed between two passes is never sent: its
       copy has no goal and follows its owner's newest points and the stop, as an NPC copy does */
    if (!w->unlanded && w->prevHave && WalkNear(ex, ez, w->px, w->pz, kWalkEndSameDist)) return 0;
    return 1;
}
/* The walk end (ex, ez) WalkEndRead passed: send it? Not sent for this walk yet, or it lies more than kWalkEndSameDist from the one
   sent (a re-plan that landed elsewhere). */
inline int WalkEndDue(const WalkEndOwner& w, float ex, float ez) { return (!w.sent || !WalkNear(ex, ez, w.ex, w.ez, kWalkEndSameDist)) ? 1 : 0; }
inline void WalkEndSentNote(WalkEndOwner* w, float ex, float ey, float ez) { w->sent = 1; w->ex = ex; w->ey = ey; w->ez = ez; }

/* THE COPY's side: the owner's order its goal belongs to. */
struct WalkEndCopy { int haveOrder; unsigned int order; };
inline void WalkEndCopyReset(WalkEndCopy* c) { c->haveOrder = 0; c->order = 0u; }
enum { kWalkNoBlock = 0, kWalkTake = 1, kWalkSame = 2, kWalkSpent = 3, kWalkClear = 4, kWalkKeep = 5, kWalkOld = 6, kWalkUnnumbered = 7 };
/* A Move order's INTENT at the copy; block: it carried a walk-end block (order, endHave, ex, ez). The goal (*goalHave, *gx, *gz):
   kWalkNoBlock - no block (no walk end is sent for this character - an NPC): nothing changes here; the caller keeps the ordered
                  point as the goal, as before the walk end;
   kWalkUnnumbered - the block's order is 0 (the owner had no number for it yet - a catch-up before its stream saw the order):
                  ignored, nothing changes (adopted, 0 would read every later number as older once the owner's clock is past 2^31 ms);
   kWalkOld     - the block's order is older than the copy's (a smaller number, wrap-aware): ignored, nothing changes;
   kWalkClear   - a newer order with no walk end yet: no goal until its end comes;
   kWalkKeep    - the copy's own order with no end: unchanged;
   kWalkTake    - an end for the copy's order or a newer one: the goal is that end;
   kWalkSame    - the end the goal already holds;
   kWalkSpent   - an end within kGoalSameDist of the goal the owner's last stop used up (*spent, at sx, sz): not brought back (a
                  newer order's then has no goal).
   A taken end clears *spent, as the goal rule before the walk end did. */
inline int WalkEndApply(WalkEndCopy* c, int block, unsigned int order, int endHave, float ex, float ez,
                        bool* spent, float sx, float sz, bool* goalHave, float* gx, float* gz)
{
    if (!block) return kWalkNoBlock;
    if (order == 0u) return kWalkUnnumbered;
    const bool newer = !c->haveOrder || (int)(order - c->order) > 0;
    if (!newer && order != c->order) return kWalkOld;
    c->haveOrder = 1; c->order = order;
    if (!endHave) { if (newer) { *goalHave = false; return kWalkClear; } return kWalkKeep; }
    if (*spent && WalkNear(ex, ez, sx, sz, kGoalSameDist)) { if (newer) *goalHave = false; return kWalkSpent; }
    if (*goalHave && *gx == ex && *gz == ez) return kWalkSame;
    *goalHave = true; *gx = ex; *gz = ez; *spent = false;
    return kWalkTake;
}

/* THE PATH OR THE PUSH, entry (a copy not on a path): beyond enterDist from its aim (the replay target, or the stop point),
   or after a stalled window still leaveDist or more from it; and a player's copy also from its owner's first moving report
   (with h), so its planning overlaps the delay. An NPC copy keeps the push near its target, as before the follow drive: the
   path budget is shared by every copy in the area. A distance that is not a number enters nothing. */
inline bool FollowPathEnter(bool playerCopy, bool ownerMoving, bool haveH, float distA, float enterDist, float leaveDist, int stalledWindows)
{
    if (!FpFiniteF(distA)) return false;
    if (distA > enterDist) return true;
    if (playerCopy && ownerMoving && haveH) return true;
    return stalledWindows >= 1 && distA >= leaveDist;
}

/* The distance N must move from a live destination at N before the copy re-plans to it: baseDist, or kNpcHiddenReplanDist
   for a hidden NPC copy (nobody sees it; the engine moves it in saved-up steps anyway); widened by this game's recent speed m,
   since N moves m times as far between reports. */
inline float NewestReplanDist(bool playerCopy, bool hidden, float baseDist, float m = 1.0f)
{
    return ScaledLimit((hidden && !playerCopy) ? kNpcHiddenReplanDist : baseDist, m);
}

/* THE PATH BUDGET's order (lower first; oldest waiting first within a rank): a player's copy's stop issue (0), its other
   issues (1), an NPC copy's stop issue (2), its other issues (3). Every copy that is not a player's is an NPC copy here. */
inline int PathServeRank(bool playerCopy, bool priority)
{
    return (playerCopy ? 0 : 2) + (priority ? 0 : 1);
}
/* Whether an issue that fell due this frame may take budget the queue left over: a player's copy, or a row the follow drive
   does not drive (its old rule). An NPC follow copy always queues, one frame at least, so a player's copy due this frame is
   never refused because an NPC copy earlier in the map took the last of it. */
inline bool PathTakesLeftover(bool followCopy, bool playerCopy)
{
    return !followCopy || playerCopy;
}

/* THE STOP's arrival radius: kStopArriveDist for a player's copy still closing on the stop point; kStopArriveWide for an NPC
   copy, or a copy that stopped closing (StopProgressStep). */
inline float StopArriveRadius(bool playerCopy, bool stalled)
{
    return (playerCopy && !stalled) ? kStopArriveDist : kStopArriveWide;
}
/* Closing on the stop point, per drive frame while a stop is held: d = the copy's distance to it. A new nearest distance by
   at least kStopProgressMin restarts the watch; none for kStopStallSec = stalled (true). Reset when no stop is held or a new
   one is stated. A value that is not a number changes nothing and is not stalled. */
struct StopProgress { bool armed; float best; double bestAt; };
inline void StopProgressReset(StopProgress* s) { s->armed = false; s->best = 0.0f; s->bestAt = 0.0; }
inline bool StopProgressStep(StopProgress* s, float d, double now)
{
    if (!FpFiniteF(d) || !FpFinite(now)) return false;
    if (!s->armed || d < s->best - kStopProgressMin || now < s->bestAt) { s->armed = true; s->best = d; s->bestAt = now; return false; }
    return now - s->bestAt >= kStopStallSec;
}

/* The run raise for a follow copy: runboost.h's Decide with the follow thresholds (lag = e). */
inline int BoostDecide(bool enabled, bool boosted, bool running, bool dirOk, float lag, int idle, int enter, int keep, int restore)
{
    const bool ok = enabled && running && dirOk && FpFiniteF(lag);
    if (!ok) return boosted ? restore : idle;
    if (boosted) return lag < kBoostLeaveLag ? restore : keep;
    return lag > kBoostEnterLag ? enter : idle;
}

/* The slow-down for a copy AHEAD of its target (e < -kPaceDeadErr): 1 - kPaceMaxCut x clamp(-e / kPaceFullErr, 0, 1). */
inline float PaceFactor(float e)
{
    if (!FpFiniteF(e) || !(e < -kPaceDeadErr)) return 1.0f;
    float x = -e / kPaceFullErr;
    if (x > 1.0f) x = 1.0f;
    return 1.0f - kPaceMaxCut * x;
}
inline float PaceSlowSpeed(float base, float e) { return base * PaceFactor(e); }

/* THE OWNER'S STOP (sender). armed: a character this game owns and streams produced a moving report, whatever its faction
   or task. due: armed, and the engine's moving flag (1 / 0, -1 unreadable) reads 0 with the body still kStopStillFrames
   frames running; an unreadable flag falls back to kStopStillPasses still send passes running. */
inline bool OwnerStopArm(bool armed, int sample)
{
    if (sample == kSampleMoving) return true;
    return armed;
}
inline int StillFramesStep(int prev, float moved) { return (FpFiniteF(moved) && moved < kStopStillMove) ? prev + 1 : 0; }
inline int StillPassesStep(int prev, int sample) { return sample == kSampleMoving ? 0 : (sample == kSampleStill ? prev + 1 : prev); }
inline bool OwnerStopDue(bool armed, int engineMoving, int stillFrames, int stillPasses)
{
    if (!armed || engineMoving == 1) return false;
    if (engineMoving == 0) return stillFrames >= kStopStillFrames;
    return stillPasses >= kStopStillPasses;
}

/* (x, z) is more than r from (sx, sz). Not a number: not further. */
inline bool FarFrom(float x, float z, float sx, float sz, float r)
{
    const float dx = x - sx, dz = z - sz;
    const float d2 = dx * dx + dz * dz;
    return FpFiniteF(d2) && d2 > r * r;
}

/* THE OWNER'S STOP (sender), after a stop went out: the owner's velocity is the distance since its previous report, so the
   first report after the body stopped still reads moving while it sits on the stop point. A moving report within
   kStopSameDist of the stop point sent (sx, sz) is that trailing report and arms nothing; one further away is the
   character walking on. */
inline bool MovedOffSentStop(float x, float z, float sx, float sz)
{
    const float dx = x - sx, dz = z - sz;
    const float d2 = dx * dx + dz * dz;
    return !(FpFiniteF(d2) && d2 <= kStopSameDist * kStopSameDist);
}

/* THE OWNER'S STOP (copy), ordered by the owner's own clock. A MOVE stamped before the stop is a report from before it
   that arrived late: dropped. A moving MOVE stamped after it at (mx, mz) more than kStopSameDist from the stop point
   (sx, sz) is the owner walking again: the stop ends. A moving one closer than that is the stop's own trailing report (the
   owner's velocity is the distance since its previous report): dropped. A still one after it keeps the stop. */
inline int MoveVsStop(bool stopHeld, double stopT, double moveT, bool moving, float mx, float mz, float sx, float sz)
{
    if (!stopHeld) return kMoveApply;
    if (moveT < stopT) return kMoveStale;
    if (moving) return (moveT > stopT && FarFrom(mx, mz, sx, sz, kStopSameDist)) ? kMoveClearsStop : kMoveStale;
    return kMoveApply;
}
/* A stop that arrives after a moving report stamped later than itself is already over (the owner walked on) - unless that
   report lies within kStopSameDist of the stop point (sx, sz): then it is the stop's own trailing report. */
inline bool StopAlreadyOver(bool haveNewest, double newestT, bool newestStill, float nx, float nz, double stopT, float sx, float sz)
{
    return haveNewest && !newestStill && newestT > stopT && FarFrom(nx, nz, sx, sz, kStopSameDist);
}
/* A held stop the owner left without a moving report (a prone, crawling, ragdolled or carried body reports no velocity):
   an applied report stamped after the stop more than kStopLeaveDist from the stop point (sx, sz), or an owner teleport,
   ends it. */
inline bool StopLeftBy(bool stopHeld, double stopT, double moveT, float mx, float mz, float sx, float sz, bool jumped)
{
    if (!stopHeld) return false;
    if (jumped) return true;
    return moveT > stopT && FarFrom(mx, mz, sx, sz, kStopLeaveDist);
}

/* BEHIND SCHEDULE, per replay frame (no stop stated): the target (tx, tz) against the owner's newest reported point (ox, oz),
   for an owner reported at speed v (the newest moving report's; 0 = none) and the delay D. Enters when T is further from O
   than v x (D + kBehindPadSec) + kBehindPadDist; leaves at v x (D + kBehindPadSec / 2) + kBehindPadDist / 2 or nearer, so
   a gap on the line does not flip the copy's destination every frame. A speed or delay that is not a usable number counts as
   0 / the default delay; a position that is not a number keeps nothing behind (the drive stays as designed). */
inline bool BehindScheduleStep(bool behind, float tx, float tz, float ox, float oz, float v, double delaySec, float m = 1.0f)
{
    const float dx = ox - tx, dz = oz - tz;
    const float d2 = dx * dx + dz * dz;
    if (!FpFiniteF(d2)) return false;
    const float u = (v > 0.0f && FpFiniteF(v)) ? v : 0.0f;
    const double d = (delaySec > 0.0 && FpFinite(delaySec)) ? delaySec : kDelayDefaultSec;
    const float pad = ScaledLimit(kBehindPadDist, m);   /* a body's distance: widened by this game's recent speed m */
    const float lim = behind ? u * (float)(d + kBehindPadSec * 0.5) + pad * 0.5f
                             : u * (float)(d + kBehindPadSec) + pad;
    return d2 > lim * lim;
}

/* The owner's point a snap places a follow copy on and a copy behind schedule aims at: the stated stop point while a stop is
   held (the owner stands there), else the owner's newest reported point. */
inline void OwnerPoint(bool stopHeld, float sx, float sz, float ox, float oz, float* px, float* pz)
{
    if (stopHeld) { *px = sx; *pz = sz; }
    else { *px = ox; *pz = oz; }
}

/* AN IDLE COPY (the copy's drive, every frame, before the replay): its owner does not move (ownerMoving: a fresh moving
   report or a moving newest report), the copy is within arriveDist of the owner's point (dist) and walks no path, and the
   last moving report arrived more than the delay plus kReplaySettleSec ago (sinceMovingSec; never one = a large number).
   Such a copy takes only the arrival stop, which reads nothing the replay computes, so the replay is skipped: a world area's
   standing NPCs cost the follow drive nothing. A value that is not a number is not idle (the replay runs). */
inline bool ReplayIdle(bool ownerMoving, bool pathMode, float dist, float arriveDist, double sinceMovingSec, double delaySec)
{
    if (ownerMoving || pathMode) return false;
    if (!(FpFiniteF(dist) && dist <= arriveDist)) return false;
    return FpFinite(sinceMovingSec) && FpFinite(delaySec) && sinceMovingSec > delaySec + kReplaySettleSec;
}

}   /* namespace followplay */

#endif

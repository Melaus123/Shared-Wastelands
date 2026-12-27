/* src/common/clockmath.cpp - see clockmath.h. NO ENGINE READ, NO GLOBAL, NO WINDOWS HEADER. */
#include "clockmath.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace coopclock {

ClockTuning ClockDefaultTuning()
{
    ClockTuning t;
    t.deadBandMinutes   = 1.0;
    t.throttleFraction  = 0.5;
    t.forwardSetMinutes = 30.0;
    t.forwardBoundHours = 24.0;
    return t;
}

ClockAct ClockDecide(double localAbs, double sharedAbs, double prevLocalAbs,
                     int joinJumpOwed, const ClockTuning& t)
{
    ClockAct out;
    out.kind = kClockNothing;
    out.writeAbs = 0.0;
    out.gapMinutes = (sharedAbs - localAbs) * 60.0;          /* + = this game is BEHIND the shared clock */
    out.engineAdvanceHours = (prevLocalAbs < 0.0) ? -1.0 : (localAbs - prevLocalAbs);
    out.capHours = 0.0;

    /* THE JOIN JUMP. EITHER DIRECTION - decision 46, and it is what SaveManager::loadGame 0x373DC0 does itself
       at decomp_373dc0.txt:212 (Clock::restore 0x66D0C0) one line below resetGame. It is exempt from
       forwardBoundHours BY CONSTRUCTION: that bound is tested only below this line.
       Owner 2078 (2026-12-09): THE WORLD SERVER'S DAY ALWAYS DECIDES, at any distance and in either direction.
       The save is only a backup, so a joining game AHEAD of the world steps back to the world's day exactly as
       one behind it steps forward; the seven-day refusal of a backward jump (P8a / amendment 46c,
       kClockJumpOverBound) is retired. */
    if (joinJumpOwed) { out.kind = kClockJump; out.writeAbs = sharedAbs; return out; }

    {
        const double absGap = (out.gapMinutes < 0.0) ? -out.gapMinutes : out.gapMinutes;
        if (absGap <= t.deadBandMinutes) { out.kind = kClockNothing; return out; }
    }

    /* AHEAD. NOTHING IS WRITTEN, EVER, IN ANY BAND. There is no arm below this line that can produce a target
       under localAbs, which is why the post-condition holds by construction rather than by a clamp that could
       be got wrong. The ahead gap is closed by the notebook's bounded forward pull (ClockPullDecide) and is
       reported as aheadPassesNoWrite meanwhile. */
    if (out.gapMinutes < 0.0) { out.kind = kClockAheadNoWrite; return out; }

    if (out.gapMinutes > t.forwardSetMinutes)
    {
        /* review-p7j H-3. 24 in-game hours is not drift; the most likely cause is two different saves sharing
           one notebook folder, and writing that set would move a world by a day on a guess. */
        if (out.gapMinutes > t.forwardBoundHours * 60.0) { out.kind = kClockOverBound; return out; }
        out.kind = kClockForwardSet; out.writeAbs = sharedAbs; return out;
    }

    /* THE ENGINE ADDED NOTHING SINCE THE LAST PASS - it is paused, held by a dialogue window, or inside a load.
       review-p7j H-1's failing scenario ends HERE, with no write at all, instead of with a negative one.
       `<= 0.0` and not `== 0.0`: a negative measured advance means something else moved this clock and this
       pass has no business scaling it. -1.0 (no previous pass in this world epoch) lands here too. */
    if (out.engineAdvanceHours <= 0.0) { out.kind = kClockNothing; return out; }

    out.capHours = t.throttleFraction * out.engineAdvanceHours;
    {
        const double gapHours = out.gapMinutes / 60.0;
        const double add = (out.capHours < gapHours) ? out.capHours : gapHours;   /* the tighter of cap and gap */
        out.kind = kClockThrottle;
        out.writeAbs = localAbs + add;   /* >= localAbs: both cap and gap are strictly positive in this arm */
    }
    return out;
}

double ClockSharedHoursAt(double srvHours, double srvAtMs, double nowMs,
                          float srvSpeed, float hourRealSeconds)
{
    if (srvHours < 0.0) return -1.0;
    if (!(hourRealSeconds > 0.0f)) return srvHours;
    {
        const double dtSec = (nowMs - srvAtMs) / 1000.0;
        if (dtSec < 0.0 || dtSec > 30.0) return srvHours;   /* a stale or wrapped reading is not extrapolated */
        return srvHours + dtSec * (double)srvSpeed / (double)hourRealSeconds;
    }
}

int ClockSpeedIsValid(float speed)
{
    /* NaN fails both comparisons; +infinity fails the upper bound; negatives fail the lower one. */
    return (speed >= 0.0f && speed <= kClockSpeedMax) ? 1 : 0;
}

int ClockSpeedIsBuiltIn(float speed)
{
    return (speed == 0.0f || speed == 1.0f || speed == 2.0f || speed == 5.0f) ? 1 : 0;
}

void LiveSpeedMemoReset(LiveSpeedMemo* m)
{
    m->lastSeen = -1.0f; m->appliedFor = -1.0f; m->pending = -1.0f;
    m->adoptAt = 0u; m->holdAt = 0u; m->adopted = 0; m->held = 0; m->holding = 0;
}

void LiveSpeedNoteSeen(LiveSpeedMemo* m, float seen)
{
    m->lastSeen = seen;
    m->appliedFor = -1.0f;   /* the last recorded change is no longer this game's own apply */
    m->holding = 0;
}

void LiveSpeedNoteApplied(LiveSpeedMemo* m, float seenAfter, float srv)
{
    LiveSpeedNoteSeen(m, seenAfter);
    m->appliedFor = srv;
}

void LiveSpeedNoteWaited(LiveSpeedMemo* m, float live)
{
    m->pending = live;
}

void LiveSpeedNoteAdopted(LiveSpeedMemo* m, float seenNow, unsigned int nowMs, int voteCounts)
{
    m->lastSeen = seenNow;
    m->appliedFor = -1.0f;
    m->pending = -1.0f;
    m->adoptAt = nowMs; m->adopted = 1;
    m->holding = (voteCounts && (!m->held || (unsigned int)(nowMs - m->holdAt) >= kClockSpeedRevoteMs)) ? 1 : 0;
    if (m->holding) { m->holdAt = nowMs; m->held = 1; }
}

static int LiveSpeedUnaccountedPace(const LiveSpeedMemo& m, float live)
{
    return (m.lastSeen >= 0.0f && live != m.lastSeen && live > 0.0f && ClockSpeedIsValid(live)) ? 1 : 0;
}

float LiveSpeedAdoptValue(const LiveSpeedMemo& m, float live)
{
    if (LiveSpeedUnaccountedPace(m, live)) return live;
    return (m.pending >= 0.0f) ? m.pending : live;
}

int ClockLiveSpeedDecide(const LiveSpeedMemo& m, float live, float srv, float myVote, unsigned int nowMs, int answered)
{
    const unsigned int sinceAdopt = m.adopted ? (unsigned int)(nowMs - m.adoptAt) : 0u;
    const int gapPassed = (!m.adopted || sinceAdopt >= kClockSpeedAdoptGapMs) ? 1 : 0;
    const int revoteDue = (!m.adopted || sinceAdopt >= kClockSpeedRevoteMs) ? 1 : 0;
    const int pace = (live > 0.0f && ClockSpeedIsValid(live)) ? 1 : 0;
    if (LiveSpeedUnaccountedPace(m, live) && (live != myVote || revoteDue)) return gapPassed ? kLiveSpeedAdopt : kLiveSpeedWait;
    if (m.pending >= 0.0f && gapPassed) return kLiveSpeedAdopt;
    if (live == srv) return kLiveSpeedNothing;
    if (m.holding && !answered && pace && live == myVote && m.adopted && sinceAdopt < kClockSpeedVoteHoldMs) return kLiveSpeedHold;
    if (m.appliedFor >= 0.0f && m.appliedFor == srv && live == m.lastSeen) return kLiveSpeedNothing;
    return kLiveSpeedApply;
}

int ClockSetterCallAccounted(int callerInGameImage, int callerThisMod, float speed, int engineHeldBefore)
{
    return (callerInGameImage || callerThisMod || !(speed > 0.0f) || engineHeldBefore) ? 1 : 0;
}

void ClockEncodeDown(char out14[14], double hours, float speed,
                     unsigned char modeByte, unsigned char seedState)
{
    std::memcpy(&out14[0], &hours, 8);
    std::memcpy(&out14[8], &speed, 4);
    out14[12] = (char)modeByte;
    out14[13] = (char)seedState;
}

int ClockParseDown(const char* p, std::size_t n, double* hours, float* speed,
                   unsigned char* modeByte, unsigned char* seedState)
{
    if (p == 0 || n < 13) return 0;   /* NONE of the out-parameters is written on a refusal */
    std::memcpy(hours, &p[0], 8);
    std::memcpy(speed, &p[8], 4);
    *modeByte = (unsigned char)p[12];
    *seedState = (n >= 14) ? (unsigned char)p[13] : (unsigned char)0;
    return 1;
}

int ClockPullDecide(double shared, int seeded, int joinTime, double fromGame,
                    double pullBoundMinutes, double mismatchBoundMinutes, double* newSharedOut)
{
    /* A world with no time at all is worse than any other outcome here: this arm is what gives an empty
       notebook folder a clock. An unseeded notebook takes the FIRST offer whenever it arrives. */
    if (!seeded) { *newSharedOut = fromGame; return kPullSeed; }
    /* Owner 2078 (2026-12-09): no data is pulled from a save. A clock a game brings TO a join (the HELLO-carried
       one) never moves a seeded world; that game takes this world's day in its own join jump. The seed window's
       forward advance and the seven-day seed bound are retired with it. */
    if (joinTime) return kPullIgnore;
    {
        const double delta = fromGame - shared;
        if (delta <= 0.0) return kPullIgnore;                  /* FORWARD ONLY, ALWAYS - decision 46 */
        /* PLAY-TIME DRIFT (owner rule 1858, kept): a running game's live clock ahead of this world.
           24 in-game hours is not drift, and moving a world by a day on a guess is worse than not
           converging. Refused, and counted apart from the rate limit below (review-p7j H-3). */
        if (delta * 60.0 > mismatchBoundMinutes) return kPullOverBound;
        /* P7w (F583): BOUNDED PER PASS, UNBOUNDED IN TOTAL. The write is at most pullBoundMinutes and the
           next pass repeats it, so the gap converges instead of standing open forever. */
        if (delta * 60.0 > pullBoundMinutes)
        { *newSharedOut = shared + pullBoundMinutes / 60.0; return kPullRateLimited; }
        *newSharedOut = fromGame; return kPullPlayForward;
    }
}

float EffectiveSpeedFrom(const std::vector<void*>& order,
                         const std::map<void*, float>& votes,
                         int consensus, float lastRealSpeed)
{
    /* review-p7e H-3: NOT 0.0. Nobody connected means this world's clock does not ADVANCE - which the caller
       enforces with its own !order.empty() guard - and it does NOT mean the world is paused. */
    if (order.empty()) return lastRealSpeed;
    if (!consensus)
    {
        std::map<void*, float>::const_iterator it = votes.find(order[0]);
        return (it == votes.end()) ? 1.0f : it->second;
    }
    {
        float best = -1.0f;
        for (std::size_t i = 0; i < order.size(); ++i)
        {
            std::map<void*, float>::const_iterator it = votes.find(order[i]);
            if (it == votes.end()) continue;   /* a game that has never voted is NOT counted as 1x */
            if (best < 0.0f || it->second < best) best = it->second;
        }
        return (best < 0.0f) ? 1.0f : best;
    }
}

int TimeModeOfWire(const char* wire)
{
    if (wire == 0) return -1;
    if (std::strcmp(wire, "fixed") == 0) return kTimeModeAdmin;
    if (std::strcmp(wire, "consensus") == 0) return kTimeModeSlowest;
    if (std::strcmp(wire, "vote") == 0) return kTimeModeAgree;
    if (std::strcmp(wire, "locked") == 0) return kTimeModeNormal;
    if (std::strcmp(wire, "latest") == 0) return kTimeModeLatest;
    return -1;
}

const char* TimeModeWire(int mode)
{
    if (mode == kTimeModeAdmin) return "fixed";
    if (mode == kTimeModeSlowest) return "consensus";
    if (mode == kTimeModeAgree) return "vote";
    if (mode == kTimeModeNormal) return "locked";
    if (mode == kTimeModeLatest) return "latest";
    return "";
}

static int SpeedListHas(const std::vector<void*>& list, void* p)
{
    for (std::size_t i = 0; i < list.size(); ++i) if (list[i] == p) return 1;
    return 0;
}

float WorldSpeedFor(int mode, const std::vector<void*>& inWorld, const std::vector<void*>& admins,
                    const std::map<void*, float>& votes, const std::map<void*, long long>& voteSeq, float lastRealSpeed)
{
    return WorldSpeedFor(mode, inWorld, admins, votes, voteSeq, lastRealSpeed, 1.0f);
}

float WorldSpeedFor(int mode, const std::vector<void*>& inWorld, const std::vector<void*>& admins,
                    const std::map<void*, float>& votes, const std::map<void*, long long>& voteSeq, float lastRealSpeed,
                    float latestSpeed)
{
    /* nobody in the world: the clock holds (the caller's own test) and the published speed stays the last real one */
    if (inWorld.empty()) return lastRealSpeed;
    /* T-1499 Latest choice wins: the world's one stored value; no game's vote is read (owner 1928 a) */
    if (mode == kTimeModeLatest) return ClockSpeedIsValid(latestSpeed) ? latestSpeed : 1.0f;
    if (mode == kTimeModeSlowest) return EffectiveSpeedFrom(inWorld, votes, 1, lastRealSpeed);
    /* owner 1351 a: PAUSE IS A SPEED. Normal speed only has one speed, so nobody can pause it; under Everyone agrees a pause is
       compared like any other choice, so the world pauses only when every game in it paused. */
    if (mode == kTimeModeNormal) return 1.0f;
    if (mode == kTimeModeAgree)
    {
        float agreed = -1.0f;
        int same = 1;
        for (std::size_t i = 0; i < inWorld.size(); ++i)
        {
            std::map<void*, float>::const_iterator it = votes.find(inWorld[i]);
            const float v = (it == votes.end()) ? 1.0f : it->second;   /* a game that never chose is at 1x */
            if (agreed < 0.0f) agreed = v;
            else if (v != agreed) same = 0;
        }
        if (!same || agreed < 0.0f) return 1.0f;
        return agreed;
    }
    /* Admin only (and a byte no mode has, which the world server never stores): the latest choice an admin in the world made
       while an admin */
    {
        float speed = 1.0f;
        long long latest = 0;
        int found = 0;
        for (std::size_t i = 0; i < inWorld.size(); ++i)
        {
            void* const p = inWorld[i];
            if (!SpeedListHas(admins, p)) continue;
            std::map<void*, float>::const_iterator vit = votes.find(p);
            if (vit == votes.end()) continue;
            std::map<void*, long long>::const_iterator sit = voteSeq.find(p);
            if (sit == voteSeq.end()) continue;   /* no choice made while an admin: the world server keeps voteSeq only for an admin's press */
            const long long at = sit->second;
            if (!found || at > latest) { found = 1; latest = at; speed = vit->second; }
        }
        return speed;
    }
}

void LatestSpeedSeed(LatestSpeed* s, float worldSpeed)
{
    if (s == 0) return;
    s->speed = ClockSpeedIsValid(worldSpeed) ? worldSpeed : 1.0f;
    s->beforePause = (s->speed > 0.0f) ? s->speed : 1.0f;
}

int LatestSpeedPress(LatestSpeed* s, float vote, float* oldOut)
{
    if (s == 0) return kSpeedChangeRefused;
    if (oldOut != 0) *oldOut = s->speed;
    if (vote == kSpeedVoteResume)
    {
        if (s->speed > 0.0f) return kSpeedChangeNone;   /* an unpause while not paused changes nothing */
        s->speed = (s->beforePause > 0.0f && ClockSpeedIsValid(s->beforePause)) ? s->beforePause : 1.0f;
        return kSpeedChangeUnpaused;
    }
    if (!ClockSpeedIsValid(vote)) return kSpeedChangeRefused;
    if (vote == s->speed) return kSpeedChangeNone;
    if (vote == 0.0f)
    {
        if (s->speed > 0.0f) s->beforePause = s->speed;
        s->speed = 0.0f;
        return kSpeedChangePaused;
    }
    s->speed = vote;
    s->beforePause = vote;
    return kSpeedChangeSet;
}

const char* SpeedChangeKindName(int kind)
{
    switch (kind)
    {
    case kSpeedChangeNone: return "none";
    case kSpeedChangePaused: return "paused";
    case kSpeedChangeUnpaused: return "unpaused";
    case kSpeedChangeSet: return "set";
    default: return "refused";
    }
}

void SpeedVoteEncode(char out5[5], float choice, int pressed)
{
    std::memcpy(&out5[0], &choice, 4);
    out5[4] = (char)(pressed ? 1 : 0);
}

int SpeedVoteDecode(const char* p, std::size_t n, float* choice, int* pressed)
{
    if (p == 0 || n < kSpeedVoteBytes) return 0;
    std::memcpy(choice, &p[0], 4);
    *pressed = (p[4] == 1) ? 1 : 0;
    return 1;
}

void VotePressStep(VotePress* s, int event, int arg, float speed)
{
    if (s == 0) return;
    if (event == kVpChosen) { s->pressed = (arg || s->worldLinked) ? 1 : 0; s->pause = (s->pressed && speed == 0.0f) ? 1 : 0; s->covered = 0; }
    else if (event == kVpOwn) { s->pressed = 0; s->covered = 1; }
    else if (event == kVpBack) { s->pressed = s->pause; s->covered = 0; }
    else if (event == kVpAgain) { if (s->pause && !s->covered) s->pressed = 1; }
    else if (event == kVpSent) { if (arg) s->pressed = 0; }
    else if (event == kVpWorldLinked) s->worldLinked = 1;
    else if (event == kVpWorldClosed) { s->pressed = 0; s->worldLinked = 0; s->pause = 0; s->covered = 0; }
}

int SpeedVoteCounted(int linkUp, int clockSeen, int mode, int inWorldThere)
{
    if (!linkUp || !clockSeen) return 0;
    return (mode == kTimeModeLatest || inWorldThere) ? 1 : 0;
}

int SpeedVoteWaits(int pressed, int counted) { return (pressed && !counted) ? 1 : 0; }

int WorldSpeedChangeKind(float before, float after)
{
    if (after == before) return kSpeedChangeNone;
    if (after == 0.0f) return kSpeedChangePaused;
    return (before == 0.0f) ? kSpeedChangeUnpaused : kSpeedChangeSet;
}

int SpeedChangeSaid(int mode, int pressed, int kind)
{
    if (!pressed || (mode != kTimeModeSlowest && mode != kTimeModeLatest)) return kSpeedChangeNone;
    return (kind == kSpeedChangePaused || kind == kSpeedChangeUnpaused || kind == kSpeedChangeSet) ? kind : kSpeedChangeNone;
}

int SlowestChoiceSaid(long long* pauseSaid, long long order, int inWorld, int pressed, float chosen, float before, float after)
{
    if (chosen != 0.0f)
    {
        *pauseSaid = 0;
        return SpeedChangeSaid(kTimeModeSlowest, pressed, WorldSpeedChangeKind(before, after));
    }
    if (!pressed || !inWorld || *pauseSaid) return kSpeedChangeNone;
    *pauseSaid = order;
    return kSpeedChangePaused;
}

int SlowestStillHolds(long long ownSaid, int pressed, float chosen, float after, const std::vector<long long>& pauseSaid, const std::vector<int>& inWorld)
{
    if (ownSaid == 0 || !pressed || chosen == 0.0f || after != 0.0f) return -1;
    int best = -1;
    for (size_t i = 0; i < pauseSaid.size() && i < inWorld.size(); ++i)
        if (inWorld[i] && pauseSaid[i] != 0 && (best < 0 || pauseSaid[i] > pauseSaid[(size_t)best])) best = (int)i;
    return best;
}

void SpeedChangedEncode(char out9[9], unsigned int slot, int kind, float speed)
{
    std::memcpy(&out9[0], &slot, 4);
    out9[4] = (char)(unsigned char)kind;
    std::memcpy(&out9[5], &speed, 4);
}

int SpeedChangedDecode(const char* p, std::size_t n, unsigned int* slot, int* kind, float* speed)
{
    if (p == 0 || n < kSpeedChangedBytes) return 0;
    unsigned int sl = 0; float sp = 0.0f;
    const int k = (int)(unsigned char)p[4];
    std::memcpy(&sl, &p[0], 4);
    std::memcpy(&sp, &p[5], 4);
    if (k != kSpeedChangePaused && k != kSpeedChangeUnpaused && k != kSpeedChangeSet) return 0;
    if (!ClockSpeedIsValid(sp)) return 0;
    *slot = sl; *kind = k; *speed = sp;
    return 1;
}

std::string SpeedWords(float speed)
{
    char b[32];
    std::sprintf(b, "%.2f", (double)speed);
    std::string s(b);
    if (s.find('.') != std::string::npos)
    {
        while (!s.empty() && s[s.size() - 1] == '0') s.erase(s.size() - 1);
        if (!s.empty() && s[s.size() - 1] == '.') s.erase(s.size() - 1);
    }
    return s;
}

std::string SpeedChangedLine(int kind, const std::string& name, float speed)
{
    if (kind == kSpeedChangePaused) return name + " paused the game.";
    if (kind == kSpeedChangeUnpaused) return name + " unpaused the game.";
    if (kind == kSpeedChangeSet) return name + " set the game speed to " + SpeedWords(speed) + "x.";
    return std::string();
}

int UnpauseSendsResume(int linked, int clockSeenThisLink, int mode) { return (linked && clockSeenThisLink && mode == kTimeModeLatest) ? 1 : 0; }
int PressLiftsPauseFlag(int linked, int inWorld, int flag, float srvSpeed, int loadField, int hostLeftHold)
{
    return (linked && inWorld && flag == 1 && srvSpeed > 0.0f && loadField == 0 && hostLeftHold == 0) ? 1 : 0;
}
int SpeedChangedShown(int mode, int worldOpen) { return ((mode == kTimeModeLatest || mode == kTimeModeSlowest) && worldOpen) ? 1 : 0; }
int MenuRestoreSends(int mode) { return mode == kTimeModeLatest ? 0 : 1; }
int LatestLeftRepublish(int oldMode, int newMode) { return (oldMode == kTimeModeLatest && newMode != kTimeModeLatest) ? 1 : 0; }
int ResumeVoteHeld(int resumeOwed, int linkUp, int clockSeenThisLink) { return (resumeOwed && linkUp && !clockSeenThisLink) ? 1 : 0; }

int TimeModePressCounts(int mode, int adminNow, float speed)
{
    (void)speed;   /* owner 1351 a: a pause is answered like any speed in every mode, so the value no longer decides */
    if (mode == kTimeModeSlowest || mode == kTimeModeAgree || mode == kTimeModeLatest) return 1;   /* T-1499: under Latest choice wins every press counts */
    if (mode == kTimeModeNormal) return 0;   /* one speed, pause included: no press moves it */
    if (mode == kTimeModeAdmin) return adminNow ? 1 : 0;
    return 0;
}

int SpeedPressAnswer(float chosen, float worldSpeed, long long clocksSinceSend)
{
    if (clocksSinceSend < 1) return kSpeedPressWait;
    if (std::fabs(chosen - worldSpeed) < 0.001f) return kSpeedPressTaken;
    return (clocksSinceSend >= 2) ? kSpeedPressNotTaken : kSpeedPressWait;
}

const char* SpeedNotTakenLine(int mode)
{
    if (mode == kTimeModeAdmin) return "Only an admin can change the game speed.";
    if (mode == kTimeModeNormal) return "This world always runs at normal speed.";
    if (mode == kTimeModeAgree) return "The speed changes when every player picks the same one.";
    if (mode == kTimeModeSlowest) return "The slowest speed picked is used.";
    return "";
}

int SpeedLineDue(int saidBefore, unsigned int lastSaidMs, unsigned int nowMs)
{
    if (!saidBefore) return 1;
    return (nowMs - lastSaidMs >= kSpeedLineGapMs) ? 1 : 0;
}

int DialoguePauseLetThrough(int site, int linked, int* suppressed)
{
    if (suppressed == 0) return 1;
    if (site == 1)
    {
        *suppressed = linked ? 1 : 0;
        return linked ? 0 : 1;
    }
    if (site == 2)
    {
        if (*suppressed != 0) { *suppressed = 0; return 0; }
        return 1;
    }
    return 1;
}

int MenusPauseOfWire(const char* wire)
{
    if (wire == 0) return -1;
    if (std::strcmp(wire, "run") == 0) return kMenusKeepRunning;
    if (std::strcmp(wire, "pause") == 0) return kMenusPauseEveryone;
    return -1;
}
const char* MenusPauseWire(int v)
{
    if (v == kMenusKeepRunning) return "run";
    if (v == kMenusPauseEveryone) return "pause";
    return "";
}
int MenuPauseVotes(int mode, int menusPause) { return (mode == kTimeModeSlowest && menusPause == kMenusPauseEveryone) ? 1 : 0; }

int MenuPauseDecide(int site, int linked, int inWorld, int mode, int menusPause, MenuPauseState* st)
{
    if (st == 0) return kMenuPass;
    if (site == kMenuSiteMenuOpen || site == kMenuSiteBuildEnter)
    {
        int* const mine = (site == kMenuSiteMenuOpen) ? &st->menuSkipped : &st->buildSkipped;
        if (!linked || !inWorld) { *mine = 0; return kMenuPass; }
        *mine = 1;
        if (site == kMenuSiteBuildEnter && MenuPauseVotes(mode, menusPause) && !st->voteHeld) { st->voteHeld = 1; return kMenuSkipVote; }
        return kMenuSkip;
    }
    if (site == kMenuSiteMenuClose || site == kMenuSiteBuildLeave)
    {
        int* const mine = (site == kMenuSiteMenuClose) ? &st->menuSkipped : &st->buildSkipped;
        if (*mine == 0) return kMenuPass;
        *mine = 0;
        if (site == kMenuSiteBuildLeave && st->voteHeld && st->menuOpen == 0 && st->loadHeld == 0) { st->voteHeld = 0; return kMenuSkipRestore; }
        return kMenuSkip;
    }
    return kMenuPass;
}

int MenuPauseNoteGameMenu(int open, int linked, int inWorld, int mode, int menusPause, MenuPauseState* st)
{
    if (st == 0) return kMenuPass;
    if (open && linked && inWorld)
    {
        st->menuOpen = 1;
        if (MenuPauseVotes(mode, menusPause) && !st->voteHeld) { st->voteHeld = 1; return kMenuSkipVote; }
        return kMenuPass;
    }
    {
        const int was = st->menuOpen;
        st->menuOpen = 0;
        if (was && st->voteHeld && st->buildSkipped == 0 && st->loadHeld == 0) { st->voteHeld = 0; return kMenuSkipRestore; }
    }
    return kMenuPass;
}

void MenuPauseNotePress(MenuPauseState* st)
{
    if (st == 0) return;
    if (st->loadHeld) st->loadWaived = 1;
    st->voteHeld = 0; st->loadHeld = 0;
}
void MenuPauseNoteWorldClosed(MenuPauseState* st)
{
    if (st == 0) return;
    st->menuSkipped = 0; st->buildSkipped = 0; st->voteHeld = 0; st->menuOpen = 0; st->loadHeld = 0; st->loadWaived = 0; st->loadField = 0;
}

int LoadPauseOfWire(const char* wire)
{
    if (wire == 0) return -1;
    if (std::strcmp(wire, "run") == 0) return kLoadKeepRunning;
    if (std::strcmp(wire, "pause") == 0) return kLoadPauseEveryone;
    return -1;
}
const char* LoadPauseWire(int v)
{
    if (v == kLoadKeepRunning) return "run";
    if (v == kLoadPauseEveryone) return "pause";
    return "";
}
int LoadPauseVotes(int mode, int loadPause) { return (mode == kTimeModeSlowest && loadPause == kLoadPauseEveryone) ? 1 : 0; }

int LoadPauseNoteStart(int linked, int inWorld, int mode, int loadPause, MenuPauseState* st)
{
    if (st == 0) return kMenuPass;
    if (!linked || !inWorld || !LoadPauseVotes(mode, loadPause) || st->loadHeld || st->loadWaived) return kMenuPass;
    st->loadHeld = 1;
    if (!st->voteHeld) { st->voteHeld = 1; return kMenuSkipVote; }
    return kMenuPass;
}

int LoadPauseTick(int field, int linked, int inWorld, int mode, int loadPause, MenuPauseState* st)
{
    if (st == 0) return kMenuPass;
    const int readable = field >= 0 ? 1 : 0, loading = field > 0 ? 1 : 0;
    /* a load's end ends a waiver: a readable 0, a readable value below the last (a new load began between two frames), the world gone */
    if (!inWorld || field == 0 || (readable && field < st->loadField)) st->loadWaived = 0;
    if (!inWorld) st->loadField = 0;
    else if (readable) st->loadField = field;
    if (st->loadHeld == 0) return kMenuPass;
    const int menuHolds = (st->menuOpen != 0 || st->buildSkipped != 0) ? 1 : 0;
    if (!inWorld)
    {
        st->loadHeld = 0;
        if (!menuHolds) st->voteHeld = 0;
        return kMenuPass;
    }
    if (loading && linked && LoadPauseVotes(mode, loadPause)) return kMenuPass;
    st->loadHeld = 0;
    if (!readable) st->loadWaived = 1;   /* review fold MED-1: released once; the loader's next presses cast nothing until a readable 0 */
    if (st->voteHeld && !menuHolds) { st->voteHeld = 0; return kMenuSkipRestore; }
    return kMenuPass;
}
int TimeSkipDecide(double localAbs, double sharedAbs, int joinJumpOwed, double hours, double maxAheadHours,
                   double* targetAbs, int* day, float* hourOfDay)
{
    *targetAbs = localAbs; *day = -1; *hourOfDay = -1.0f;
    if (!(hours > 0.0) || !(hours <= maxAheadHours)) return kSkipBadHours;
    if (!(localAbs >= 0.0)) return kSkipNoClock;
    if (joinJumpOwed) return kSkipJoinOwed;
    {
        const double t = localAbs + hours;
        if (sharedAbs >= 0.0 && t - sharedAbs > maxAheadHours) return kSkipAheadBound;
        int d = (int)(t / 24.0);
        float h = (float)(t - (double)d * 24.0);
        if (!(h >= 0.0f)) h = 0.0f;
        if (!(h < 24.0f)) { ++d; h = 0.0f; }
        *targetAbs = (double)d * 24.0 + (double)h; *day = d; *hourOfDay = h;
    }
    return kSkipOk;
}
const char* TimeSkipVerdictName(int v)
{
    switch (v)
    {
    case kSkipOk: return "ok";
    case kSkipBadHours: return "hours must be above 0 and at most 22";
    case kSkipNoClock: return "no world clock on this game";
    case kSkipJoinOwed: return "this game has not taken the world's clock yet (join jump owed)";
    case kSkipAheadBound: return "the clock would be more than 22 in-game hours ahead of the world's clock - wait for it to follow";
    default: return "unknown";
    }
}

}   /* namespace coopclock */

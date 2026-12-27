/* Owner 2041 (2026-12-04) - THE FRAME-COST METER, AS PURE ARITHMETIC: the game's frame rate and the mod's own main-thread
 * time per frame, split by part, written as one [PERF] REPORT line a minute and kept for the bug report's report.txt.
 *
 * Why: two players said their frame rate dropped after 0.4.6, and no log line carried any frame timing. This meter answers
 * "does the mod cost frame time, and in which part" from the next reports, without a test of our own.
 *
 * How (the plugin side is src/coop-plugin/perf.cpp; it reads QueryPerformanceCounter and hands the ticks in here):
 *   FrameStart(now)   at the top of the in-world frame hook (coop.cpp detour_mainLoop): the interval since the previous
 *                     start is one frame of the GAME's (render and all), counted into the 60 s window - the frame count,
 *                     the sum, a 0.5 ms histogram (the 1% low), the frames over 50 ms and over 100 ms, the worst. An interval
 *                     over 5 s is a load or a stop of the frame hook (the title screen), not a frame: counted as a gap only.
 *   Lap(part, now)    after each part of the mod's per-frame work: the time since the previous lap (or the frame start)
 *                     goes to that part. One clock read per part; a part lapped twice in a frame adds both.
 *   FrameEnd(now, p)  the last lap, then the frame's per-part times are folded into the window (total, worst single frame,
 *                     frames the part ran). Laps outside FrameStart..FrameEnd (the title screen's pump calls the same
 *                     command-channel tick) are dropped.
 *   LineDue(now)      the window is 60 s old: the caller formats Line(), keeps it, calls CloseWindow (which keeps the
 *                     window's summary for the 10-minute text and starts the next window).
 * No allocation per frame (fixed arrays), no lock (main thread only), no Windows here: the offline suite drives it
 * (coop-test, t2041_perf_*). C++03 (VS2010).
 */
#ifndef SW_PERFMETER_H
#define SW_PERFMETER_H

#include <string>
#include <sstream>
#include <iomanip>
#include <locale>
#include <utility>
#include <vector>
#include <cstring>

namespace swperf {

/* The parts. The order is the line's order. kMod[] = 0: not the mod's own work (the engine's frame, and the engine's own AI
   wait that the mod moved to the top of the frame - T450) - listed apart and not in the mod's total. */
enum Part
{
    kAiWait = 0,   /* coop.cpp TickWaitAi: the engine's AI-worker wait (the engine's mainLoop would wait there anyway) */
    kSteam,        /* CrashWatchTick, SteamProbeTick (the host's Steam relay bridge every frame) */
    kNet,          /* net::SessionTick: the network poll and enqueue */
    kApply,        /* InQueueDrain, SessionCatchupApplyTick: received messages applied */
    kRepl,         /* ReplicateTick (movement: copies driven, own characters sent), P071 / P072 */
    kCombat,       /* CombatTick, EffectTick, CombatModeTick */
    kSoak,         /* SoakTick */
    kZones,        /* ZonesTick, HandoffTick (squad hand-overs) */
    kMisc,         /* SnapshotTick and the test-only waits */
    kWState,       /* WorldStateTick */
    kStore,        /* StoreTick (the world server feed and its applies), SaveAtLoadStep */
    kWorld,        /* TownVerTick, CampTick, RelationsTick, PlayerFactionTick, TownGenTick, WorldGenTick */
    kItems,        /* ItemsTick */
    kDoors,        /* DoorsTick */
    kBuild,        /* BuildTick (buildings) */
    kTeam,         /* SettingsTick, TeamTick, PolicyKitTick, CaptureTestTick */
    kWSync,        /* WorldSyncTick */
    kSpawn,        /* SpawnDeathRetryTick, TwinSleepTick (squads / copies spawned) */
    kState,        /* LimbEventDrainTick, RestWatch / LimbOwnWatch / StateTick, StatsTick, ResurrectTick */
    kCrime,        /* CrimeEventDrainTick, CrimeTick */
    kCmd,          /* the rest of CommandChannelTick: the command file (test levers), SaveWatchTick */
    kCopies,       /* coop.cpp: WatchTask .. P306, GetupPulse .. PoseApply, ItemLook - the per-character copy ticks */
    kFight,        /* FightDetailTick (cameras for the keep-updated hook) */
    kInterior,     /* InteriorKeepTick */
    kEngine,       /* orig_mainLoop: the engine's own frame update */
    kTags,         /* TagsTick: the name labels */
    kUi,           /* the windows and tabs after the engine: players / fallen tabs, editor, bug report, chat, ping, team map,
                      money, trade, admin, the queued UI click */
    kParts
};

inline const char* PartName(int p)
{
    static const char* const k[kParts] = { "aiwait", "steam", "net", "apply", "repl", "combat", "soak", "zones", "misc", "wstate",
        "store", "world", "items", "doors", "build", "team", "wsync", "spawn", "state", "crime", "cmd", "copies", "fight",
        "interior", "engine", "tags", "ui" };
    return p >= 0 && p < kParts ? k[p] : "?";
}
inline int PartIsMod(int p) { return p == kAiWait || p == kEngine ? 0 : (p >= 0 && p < kParts ? 1 : 0); }

enum { kHistBuckets = 1000 };   /* 0.5 ms each: 0 .. 500 ms; the last bucket holds every frame of 499.5 ms or more */
enum { kSummaries = 10 };       /* the 10-minute text: the last 10 windows */

struct Window
{
    long long frames, frameSum, worstFrame, over50, over100, gaps;   /* ticks */
    long long partTotal[kParts], partWorst[kParts], partCalls[kParts];
    unsigned int hist[kHistBuckets];
};

struct Summary   /* one closed window, kept for the 10-minute text */
{
    long long frames, frameSum, worstFrame, over50, over100, low1Ticks;
    long long partTotal[kParts];
};

inline void ClearWindow(Window* w) { std::memset(w, 0, sizeof(*w)); }

/* The histogram's bucket of one frame interval (ticks, freq ticks a second). */
inline int Bucket(long long ticks, long long freq)
{
    if (freq <= 0 || ticks <= 0) return 0;
    const long long b = ticks * 2000 / freq;
    return b >= kHistBuckets ? kHistBuckets - 1 : (int)b;
}

/* The 1% low as a frame time in ms: the slowest 1% of the window's frames (at least one frame) took at least this long - the
   upper edge of the 0.5 ms bucket where that slowest 1% begins, so it is at most 0.5 ms over. 0 = no frames. */
inline double Low1Ms(const unsigned int* hist, long long frames)
{
    if (frames <= 0) return 0.0;
    const long long need = (frames + 99) / 100;
    long long acc = 0;
    for (int b = kHistBuckets - 1; b >= 0; --b)
    {
        acc += hist[b];
        if (acc >= need) return (b + 1) * 0.5;
    }
    return 0.5;
}

inline double TicksMs(long long t, long long freq) { return freq > 0 ? (double)t * 1000.0 / (double)freq : 0.0; }

class Meter
{
public:
    Meter() : m_freq(0), m_winStart(0), m_lastStart(0), m_lastLap(0), m_inFrame(0), m_ran(0), m_nSum(0), m_sumNext(0)
    { ClearWindow(&m_w); std::memset(m_cur, 0, sizeof(m_cur)); std::memset(m_sum, 0, sizeof(m_sum)); }

    void SetFreq(long long f) { m_freq = f; }
    long long Freq() const { return m_freq; }

    void FrameStart(long long now)
    {
        if (m_inFrame) Fold();   /* the previous frame never reached its end: its laps still count */
        if (m_winStart == 0) m_winStart = now;
        if (m_lastStart != 0 && now > m_lastStart)
        {
            const long long dt = now - m_lastStart;
            if (dt > m_freq * 5) ++m_w.gaps;
            else
            {
                ++m_w.frames; m_w.frameSum += dt;
                if (dt > m_w.worstFrame) m_w.worstFrame = dt;
                if (dt * 20 > m_freq) ++m_w.over50;
                if (dt * 10 > m_freq) ++m_w.over100;
                ++m_w.hist[Bucket(dt, m_freq)];
            }
        }
        m_lastStart = now; m_lastLap = now; m_inFrame = 1;
    }
    void Lap(int part, long long now)
    {
        if (!m_inFrame || part < 0 || part >= kParts) return;
        m_cur[part] += now - m_lastLap; m_lastLap = now; m_ran |= (1ull << part);
    }
    void FrameEnd(long long now, int lastPart)
    {
        if (!m_inFrame) return;
        Lap(lastPart, now);
        Fold();
    }
    /* The title screen's pump: no frame is open, so its laps are dropped. */
    bool InFrame() const { return m_inFrame != 0; }

    bool LineDue(long long now) const { return m_winStart != 0 && m_freq > 0 && now - m_winStart >= m_freq * 60; }
    const Window& Current() const { return m_w; }
    long long WindowTicks(long long now) const { return m_winStart != 0 ? now - m_winStart : 0; }

    /* The window's summary kept (the last kSummaries), the next window started at `now`. */
    void CloseWindow(long long now)
    {
        Summary& s = m_sum[m_sumNext];
        s.frames = m_w.frames; s.frameSum = m_w.frameSum; s.worstFrame = m_w.worstFrame; s.over50 = m_w.over50; s.over100 = m_w.over100;
        s.low1Ticks = (long long)(Low1Ms(m_w.hist, m_w.frames) * (double)m_freq / 1000.0);
        for (int p = 0; p < kParts; ++p) s.partTotal[p] = m_w.partTotal[p];
        m_sumNext = (m_sumNext + 1) % kSummaries;
        if (m_nSum < kSummaries) ++m_nSum;
        ClearWindow(&m_w);
        m_winStart = now;
    }
    int SummaryCount() const { return m_nSum; }
    /* i = 0 is the newest closed window */
    const Summary& SummaryAt(int i) const { return m_sum[((m_sumNext - 1 - i) % kSummaries + kSummaries) % kSummaries]; }

private:
    void Fold()
    {
        for (int p = 0; p < kParts; ++p)
        {
            if ((m_ran & (1ull << p)) == 0) continue;
            m_w.partTotal[p] += m_cur[p];
            if (m_cur[p] > m_w.partWorst[p]) m_w.partWorst[p] = m_cur[p];
            ++m_w.partCalls[p];
            m_cur[p] = 0;
        }
        m_ran = 0; m_inFrame = 0;
    }

    long long m_freq, m_winStart, m_lastStart, m_lastLap;
    int m_inFrame;
    unsigned long long m_ran;
    long long m_cur[kParts];
    Window m_w;
    Summary m_sum[kSummaries];
    int m_nSum, m_sumNext;
};

/* One part's "<name>=total/perFrame/worst/calls" (ms, ms, ms, frames the part ran). */
inline void PartField(std::ostringstream& o, const Window& w, int p, long long freq)
{
    o << PartName(p) << '=' << std::setprecision(1) << TicksMs(w.partTotal[p], freq) << '/' << std::setprecision(3)
      << (w.frames > 0 ? TicksMs(w.partTotal[p], freq) / (double)w.frames : 0.0) << '/' << std::setprecision(2)
      << TicksMs(w.partWorst[p], freq) << '/' << w.partCalls[p];
}

/* THE LINE (written every 60 s; tools read it by its fields):
   [PERF] REPORT win=<s> fps=<avg> low1=<ms> worst=<ms> over50=<n> over100=<n> gaps=<n> mod[total,perFrame,share%]=<ms>,<ms>,<%>
     part[<name>=total/perFrame/worst/calls ...] notMod[aiwait=... engine=...]
   fps = frames / the sum of their intervals (gaps left out); share% = the mod's total / the sum of the frame intervals. */
inline std::string Line(const Window& w, long long freq, long long windowTicks)
{
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::fixed;
    long long mod = 0;
    for (int p = 0; p < kParts; ++p) if (PartIsMod(p)) mod += w.partTotal[p];
    const double fps = w.frameSum > 0 ? (double)w.frames * (double)freq / (double)w.frameSum : 0.0;
    o << "[PERF] REPORT win=" << std::setprecision(1) << (freq > 0 ? (double)windowTicks / (double)freq : 0.0)
      << "s fps=" << fps << " low1=" << Low1Ms(w.hist, w.frames) << "ms worst=" << TicksMs(w.worstFrame, freq)
      << "ms over50=" << w.over50 << " over100=" << w.over100 << " gaps=" << w.gaps
      << " mod[total,perFrame,share%]=" << TicksMs(mod, freq) << "ms," << std::setprecision(3)
      << (w.frames > 0 ? TicksMs(mod, freq) / (double)w.frames : 0.0) << "ms," << std::setprecision(2)
      << (w.frameSum > 0 ? 100.0 * (double)mod / (double)w.frameSum : 0.0) << " part[";
    bool first = true;
    for (int p = 0; p < kParts; ++p)
    {
        if (!PartIsMod(p)) continue;
        if (!first) o << ' ';
        first = false;
        PartField(o, w, p, freq);
    }
    o << "] notMod[";
    PartField(o, w, kAiWait, freq);
    o << ' ';
    PartField(o, w, kEngine, freq);
    o << ']';
    return o.str();
}

/* The 10-minute text for report.txt: over the last (up to) 10 closed windows - the lowest and highest window fps, the worst
   1% low and frame, the frames over 50 / 100 ms, and the mod part with the largest total (its total and per-frame average). */
inline std::string TenMinuteText(const Meter& m)
{
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::fixed;
    const int n = m.SummaryCount();
    const long long freq = m.Freq();
    if (n == 0) { o << "[PERF] last 10 min: no window closed yet (the first closes after 60 s in a world)"; return o.str(); }
    double fpsMin = 0.0, fpsMax = 0.0;
    long long frames = 0, worst = 0, low1 = 0, over50 = 0, over100 = 0, tot[kParts];
    std::memset(tot, 0, sizeof(tot));
    int withFrames = 0;
    for (int i = 0; i < n; ++i)
    {
        const Summary& s = m.SummaryAt(i);
        frames += s.frames; over50 += s.over50; over100 += s.over100;
        if (s.worstFrame > worst) worst = s.worstFrame;
        if (s.low1Ticks > low1) low1 = s.low1Ticks;
        for (int p = 0; p < kParts; ++p) tot[p] += s.partTotal[p];
        if (s.frameSum <= 0) continue;
        const double fps = (double)s.frames * (double)freq / (double)s.frameSum;
        if (withFrames == 0 || fps < fpsMin) fpsMin = fps;
        if (withFrames == 0 || fps > fpsMax) fpsMax = fps;
        ++withFrames;
    }
    int wp = -1;
    for (int p = 0; p < kParts; ++p) if (PartIsMod(p) && (wp < 0 || tot[p] > tot[wp])) wp = p;
    o << "[PERF] last 10 min: windows=" << n << " fps[min,max]=" << std::setprecision(1) << fpsMin << ',' << fpsMax
      << " low1Max=" << TicksMs(low1, freq) << "ms worst=" << TicksMs(worst, freq) << "ms over50=" << over50 << " over100=" << over100
      << " worstPart=" << PartName(wp) << '(' << TicksMs(tot[wp], freq) << "ms," << std::setprecision(3)
      << (frames > 0 ? TicksMs(tot[wp], freq) / (double)frames : 0.0) << "ms/frame)";
    return o.str();
}

/* THE PIECES OF ONE FRAME'S WORK IN ONE PART: Start, Lap(name) after each piece (the time since the lap before goes to it), Items for each thing
   the piece handled (a squad, a message), Add for work of one kind wherever it was done, inside a piece (its time and how often). Text names the
   longest pieces, each with its time / the processor time of it / its items, and the kinds. Times in ms, the clocks are the caller's: cpu is the
   thread's own processor time - a piece that waited (a disk, a lock) has much less of it than time. Names are string constants */
struct PieceLaps
{
    enum { kTop = 4 };
    struct Piece { const char* name; double ms, cpu; int items; Piece() : name(0), ms(0), cpu(0), items(0) {} };
    int on; double from, at, cpuFrom, cpuAt; int items;
    Piece top[kTop];
    std::vector<std::pair<std::string, std::pair<double, int> > > kinds;
    PieceLaps() : on(0), from(0), at(0), cpuFrom(0), cpuAt(0), items(0) {}
    void Start(double now, double cpuNow) { *this = PieceLaps(); on = 1; from = at = now; cpuFrom = cpuAt = cpuNow; }
    void Lap(const char* what, double now, double cpuNow)
    {
        if (on == 0) return;
        Piece p; p.name = what; p.ms = now - at; p.cpu = cpuNow - cpuAt; p.items = items;
        at = now; cpuAt = cpuNow; items = 0;
        for (int i = 0; i < kTop; ++i) if (p.ms > top[i].ms) std::swap(p, top[i]);
    }
    void Items(int n) { if (on != 0) items += n; }
    void Add(const std::string& kind, double took)
    {
        if (on == 0) return;
        for (size_t i = 0; i < kinds.size(); ++i) if (kinds[i].first == kind) { kinds[i].second.first += took; ++kinds[i].second.second; return; }
        kinds.push_back(std::make_pair(kind, std::make_pair(took, 1)));
    }
    double End(double now, double cpuNow) { Lap("rest", now, cpuNow); on = 0; return now - from; }
    double Cpu() const { return cpuAt - cpuFrom; }   /* the processor time from the start to the last lap */
    std::string Text() const
    {
        std::ostringstream o;
        o.imbue(std::locale::classic());
        o << std::fixed << std::setprecision(1) << "longest[ms/cpuMs/items: ";
        for (int i = 0; i < kTop && top[i].name != 0; ++i) o << (i != 0 ? ", " : "") << top[i].name << '=' << top[i].ms << '/' << top[i].cpu << '/' << top[i].items;
        o << "] inside[";
        for (size_t i = 0; i < kinds.size(); ++i) o << (i != 0 ? ", " : "") << kinds[i].first << '=' << kinds[i].second.first << '/' << kinds[i].second.second;
        o << ']';
        return o.str();
    }
};

}   /* namespace swperf */

#endif

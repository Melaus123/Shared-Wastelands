/* src/common/hostrun.h - AFTER A RECONNECT, WHY THE HOST'S SIDE WAS SILENT: every decision of it, and the one line the waiting
 * player's own log gets.
 *
 * The host's game keeps an id of its start, how long it has been running and when its main thread stood still. It tells its world
 * server at every WELCOME and right after every stand-still. The world server keeps the same three things of itself. To each game it
 * welcomes it sends both (HOST_RUN down); the game puts its own view beside them and writes one [RECONNECT] line.
 *
 * Only durations travel ("ended 13 s ago"): two computers' clocks are never compared. No name, address or account is in the message
 * or in the line, and the ids of the starts are never written.
 *
 * Who runs what:
 *   every game (hostrun.cpp)      Meter (its own frames); a hosting game sends UpEncode, a joined one runs Book
 *   the world server (store_main) Meter (its loop), Decode, AgeLife, AnswerNow, Encode
 *
 * Pure: no global state, no system call. C++03 (VS2010 v100).
 */
#ifndef SW_COMMON_HOSTRUN_H
#define SW_COMMON_HOSTRUN_H

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace hostrun {

typedef unsigned int u32;
typedef unsigned long long u64;

const u32 kStandMs = 2000;       /* a gap this long is a stand-still (the bridge's own measure, relaybridge.h kStallLineMs) */
const size_t kStandsKept = 8;    /* the newest stand-stills kept and told, beside the longest */

inline u32 Ms32(u64 v) { return v > 0xFFFFFFFFull ? 0xFFFFFFFFu : (u32)v; }

/* one stand-still: how long it lasted and how long ago it ended */
struct Stand
{
    u32 lenMs, agoMs;
    Stand() : lenMs(0), agoMs(0) {}
    Stand(u32 len, u32 ago) : lenMs(len), agoMs(ago) {}
};
/* one program's life as it tells it: this start's id (never 0), how long it has run, the longest stand-still (lenMs 0 = none) and
   the newest ones, newest first */
struct Life
{
    u32 id, upMs;
    Stand longest;
    std::vector<Stand> last;
    Life() : id(0), upMs(0) {}
};

/* a start's id: any two starts differ (FNV-1a over what differs between them); never 0 */
inline u32 StartId(u64 a, u64 b, u64 c)
{
    const u64 v[3] = { a, b, c };
    u32 h = 2166136261u;
    for (int i = 0; i < 3; ++i) for (int k = 0; k < 8; ++k) { h ^= (u32)((v[i] >> (8 * k)) & 0xFFu); h *= 16777619u; }
    return h != 0 ? h : 1u;
}

/* THE METER: Tick at every pass of what is measured; a gap of kStandMs or more between two passes is a stand-still. */
class Meter
{
    struct Row { u32 lenMs; u64 endMs; };
    bool started_;
    u32 id_;
    u64 fromMs_, prevMs_;
    Row longest_;
    std::vector<Row> last_;   /* newest first */
public:
    Meter() : started_(false), id_(0), fromMs_(0), prevMs_(0) { longest_.lenMs = 0; longest_.endMs = 0; }
    bool Started() const { return started_; }
    void Start(u32 id, u64 nowMs, u64 alreadyMs)
    {
        *this = Meter();
        started_ = true; id_ = id; prevMs_ = nowMs; fromMs_ = nowMs > alreadyMs ? nowMs - alreadyMs : 0;
    }
    /* true = the gap that ends here was a stand-still */
    bool Tick(u64 nowMs)
    {
        if (!started_) return false;
        const u64 gap = nowMs > prevMs_ ? nowMs - prevMs_ : 0;
        prevMs_ = nowMs;
        if (gap < (u64)kStandMs) return false;
        Row r; r.lenMs = Ms32(gap); r.endMs = nowMs;
        if (r.lenMs >= longest_.lenMs) longest_ = r;
        last_.insert(last_.begin(), r);
        if (last_.size() > kStandsKept) last_.resize(kStandsKept);
        return true;
    }
    u64 SinceTickMs(u64 nowMs) const { return nowMs > prevMs_ ? nowMs - prevMs_ : 0; }
    Life Say(u64 nowMs) const
    {
        Life l;
        l.id = id_; l.upMs = Ms32(nowMs > fromMs_ ? nowMs - fromMs_ : 0);
        if (longest_.lenMs != 0) l.longest = Stand(longest_.lenMs, Ms32(nowMs - longest_.endMs));
        for (size_t i = 0; i < last_.size(); ++i) l.last.push_back(Stand(last_[i].lenMs, Ms32(nowMs - last_[i].endMs)));
        return l;
    }
};

/* a life told `ms` ago, as it stands now */
inline Life AgeLife(const Life& l, u64 ms)
{
    Life r = l;
    r.upMs = Ms32((u64)l.upMs + ms);
    if (r.longest.lenMs != 0) r.longest.agoMs = Ms32((u64)l.longest.agoMs + ms);
    for (size_t i = 0; i < r.last.size(); ++i) r.last[i].agoMs = Ms32((u64)l.last[i].agoMs + ms);
    return r;
}

/* ---------------------------------------------------------------------------------------------------------------------
   HOST_RUN (both ways; part of store protocol 228): {u32 version 1, u32 flags, then the lives the flags name}.
   flags: kHasServer = the world server's life, kHasHost = the host's game's (after the server's), kNoHost = no player's game hosts
   this world. Up: kHasHost alone. Down: kHasServer with kHasHost or kNoHost.
   A life: {u32 id, u32 running ms, u32 longest ms, u32 ended ms ago, u32 n (0-8), n x {u32 ms, u32 ended ms ago}} = 20 to 84 bytes.
   Up 28 to 92 bytes, down at most 176. Anything else is not read at all.
   ------------------------------------------------------------------------------------------------------------------ */
const u32 kMsgHostRun = 117;
const u32 kVersion = 1;
const u32 kHasServer = 1, kHasHost = 2, kNoHost = 4;
struct Msg
{
    u32 flags;
    Life server, host;
    Msg() : flags(0) {}
};
inline bool FlagsOk(u32 f) { return f == kHasHost || f == (kHasServer | kHasHost) || f == (kHasServer | kNoHost); }
inline void Put(std::vector<char>* b, u32 v) { char c[4]; std::memcpy(c, &v, 4); b->insert(b->end(), c, c + 4); }
inline bool Get(const char* p, size_t n, size_t* at, u32* v)
{
    if (p == 0 || *at > n || n - *at < 4) return false;
    std::memcpy(v, p + *at, 4); *at += 4; return true;
}
inline void PutLife(std::vector<char>* b, const Life& l)
{
    const size_t n = l.last.size() > kStandsKept ? kStandsKept : l.last.size();
    Put(b, l.id); Put(b, l.upMs); Put(b, l.longest.lenMs); Put(b, l.longest.agoMs); Put(b, (u32)n);
    for (size_t i = 0; i < n; ++i) { Put(b, l.last[i].lenMs); Put(b, l.last[i].agoMs); }
}
inline bool GetLife(const char* p, size_t n, size_t* at, Life* out)
{
    Life l; u32 cnt = 0;
    if (!Get(p, n, at, &l.id) || !Get(p, n, at, &l.upMs) || !Get(p, n, at, &l.longest.lenMs) || !Get(p, n, at, &l.longest.agoMs) || !Get(p, n, at, &cnt)) return false;
    if (l.id == 0 || cnt > (u32)kStandsKept) return false;
    for (u32 i = 0; i < cnt; ++i) { Stand s; if (!Get(p, n, at, &s.lenMs) || !Get(p, n, at, &s.agoMs)) return false; l.last.push_back(s); }
    *out = l;
    return true;
}
inline bool Encode(const Msg& m, std::vector<char>* b)
{
    if (b == 0 || !FlagsOk(m.flags)) return false;
    b->clear();
    Put(b, kVersion); Put(b, m.flags);
    if ((m.flags & kHasServer) != 0) PutLife(b, m.server);
    if ((m.flags & kHasHost) != 0) PutLife(b, m.host);
    return true;
}
inline bool UpEncode(const Life& host, std::vector<char>* b) { Msg m; m.flags = kHasHost; m.host = host; return Encode(m, b); }
inline bool Decode(const char* p, size_t n, Msg* out)
{
    size_t at = 0; u32 ver = 0; Msg m;
    if (!Get(p, n, &at, &ver) || ver != kVersion || !Get(p, n, &at, &m.flags) || !FlagsOk(m.flags)) return false;
    if ((m.flags & kHasServer) != 0 && !GetLife(p, n, &at, &m.server)) return false;
    if ((m.flags & kHasHost) != 0 && !GetLife(p, n, &at, &m.host)) return false;
    if (at != n) return false;
    *out = m;
    return true;
}

/* ---- the world server: WHAT A WELCOMED GAME IS TOLD NOW ----
   The host's numbers are told only while its game answers: one that has been quiet for kHostQuietMs may be standing still this
   moment, and what it said before knows nothing of that - the game waits until it answers or has said HELLO again. A world that runs
   on its own (kept running) and holds no hosting game has none, except that one gone for less than kHostBackMs is waited for. */
const u32 kHostQuietMs = 3000, kHostBackMs = 60000;
enum Answer { kAnswerWait = 0, kAnswerHost = 1, kAnswerNoHost = 2 };
inline int AnswerNow(bool hostTold, u32 hostQuietMs, bool runsOnItsOwn, bool hostWasHere, u64 hostGoneMs)
{
    if (hostTold) return hostQuietMs < kHostQuietMs ? kAnswerHost : kAnswerWait;
    if (!runsOnItsOwn) return kAnswerWait;
    return (hostWasHere && hostGoneMs < (u64)kHostBackMs) ? kAnswerWait : kAnswerNoHost;
}

/* ---- the joined game: THE SILENCE AND ITS CAUSE ---- */
/* the silence before a lost link: how long nothing came, and how long before the loss it ended (0 = it lasted until the loss) */
struct Quiet
{
    u32 lenMs, endedMs;
    Quiet() : lenMs(0), endedMs(0) {}
    Quiet(u32 len, u32 ended) : lenMs(len), endedMs(ended) {}
};
/* A host's game that stood still hands on what had piled up when it runs again, and only then does the link close: the silence that
   matters is then the one that ended just before the loss, not the moment since the last message. */
const u32 kQuietEndedMaxMs = 15000;
/* Over Steam the bridge closes later still: the world server gave the joiner up during the stand-still, and the bridge's own connection
   to it takes its whole time limit to see that. A silence long enough to end a link, a burst of at most kBurstMaxMs, then silence until
   the loss: the first silence is the one that ended the link. */
const u32 kLinkEndsMs = 28000, kBurstMaxMs = 5000;
inline Quiet QuietPick(u32 sinceHeardMs, const Life& heard)
{
    if (heard.last.empty()) return Quiet(sinceHeardMs, 0);
    const Stand& s = heard.last[0];
    const bool closedAtOnce = sinceHeardMs < kStandMs && s.agoMs <= kQuietEndedMaxMs;
    const bool closedLater = s.lenMs >= kLinkEndsMs && s.agoMs >= sinceHeardMs && (u64)s.agoMs <= (u64)sinceHeardMs + kBurstMaxMs;
    if (closedAtOnce || closedLater) return Quiet(s.lenMs, s.agoMs);
    return Quiet(sinceHeardMs, 0);
}
/* how much of [endedAgo + len, endedAgo] a stand-still covers, all in ms before now */
inline u32 Overlap(const Stand& s, u64 fromAgo, u64 toAgo)
{
    const u64 a = (u64)s.agoMs + s.lenMs < fromAgo ? (u64)s.agoMs + s.lenMs : fromAgo;
    const u64 b = (u64)s.agoMs > toAgo ? (u64)s.agoMs : toAgo;
    return a > b ? Ms32(a - b) : 0u;
}
/* the stand-stills of `l` inside that window: *covered of it, by stand-stills *stoodMs long in all. The longest counts when it is no
   longer among the newest. */
inline void StoodIn(const Life& l, u64 fromAgo, u64 toAgo, u32* covered, u32* stoodMs)
{
    u64 c = 0, s = 0;
    for (size_t i = 0; i < l.last.size(); ++i)
    {
        const u32 o = Overlap(l.last[i], fromAgo, toAgo);
        if (o != 0) { c += o; s += l.last[i].lenMs; }
    }
    const u32 lo = l.longest.lenMs != 0 ? Overlap(l.longest, fromAgo, toAgo) : 0u;
    if ((u64)lo > c) { c = lo; s = l.longest.lenMs; }
    *covered = Ms32(c); *stoodMs = Ms32(s);
}
/* may a stand-still covering `covered` of a silence `len` long be its cause? A quarter of it (2 s at least) may be missing: the last
   message before it came some time earlier, and the link needs some time to come back after it. */
inline bool Covers(u32 covered, u32 len)
{
    const u32 slack = len / 4 > kStandMs ? len / 4 : kStandMs;
    return covered >= kStandMs && (u64)covered + slack >= (u64)len;
}

enum Why { kRanOn = 0, kStartedAgain = 1, kStoodStill = 2, kStoodShort = 3 };
/* One program judged for one lost link. prevId = the id of the start this game knew before the loss (0 = none). downMs = from the
   loss until now. kStartedAgain: it began after the last thing heard of it, and it is not the start known before. kStoodStill: its
   stand-stills cover the silence. kStoodShort: it stood still meanwhile, too short to be the cause. kRanOn: neither. */
const u32 kStartSlackMs = 5000;
inline int Judge(const Life& l, u32 prevId, const Quiet& q, u32 downMs, u32* stoodMs)
{
    const u64 to = (u64)downMs + q.endedMs, from = to + q.lenMs;
    *stoodMs = 0;
    if (prevId != 0 ? (l.id != prevId && (u64)l.upMs <= from + kStartSlackMs) : (u64)l.upMs < from) return kStartedAgain;
    u32 covered = 0;
    StoodIn(l, from, to, &covered, stoodMs);
    if (Covers(covered, q.lenMs)) return kStoodStill;
    if (covered >= kStandMs) return kStoodShort;
    *stoodMs = 0;
    return kRanOn;
}

/* ---- the line ---- */
inline std::string Sec(u32 ms) { char b[32]; _snprintf(b, sizeof(b) - 1, "%llu s", ((u64)ms + 500ull) / 1000ull); b[sizeof(b) - 1] = 0; return b; }
inline std::string LifeText(const Life& l)
{
    std::string s = "running for " + Sec(l.upMs);
    if (l.longest.lenMs == 0) return s + ", never stood still";
    s += ", longest stand-still " + Sec(l.longest.lenMs) + " (ended " + Sec(l.longest.agoMs) + " ago)";
    if (!l.last.empty()) s += ", latest " + Sec(l.last[0].lenMs) + " (ended " + Sec(l.last[0].agoMs) + " ago)";
    return s;
}
/* what a joined game knows of one lost link */
struct Loss
{
    bool known, byThisGame;   /* a link was lost; this game closed it itself */
    Quiet quiet;
    u32 packetMs;             /* since the last packet of any kind, the link's own keep-alive included, at the loss */
    u32 ownMs;                /* of the silence, how long this game itself did not listen (it stood still or was loading) */
    Loss() : known(false), byThisGame(false), packetMs(0), ownMs(0) {}
};
/* the verdict in words; m = 0: no answer came */
inline std::string CauseText(const Msg* m, u32 prevHost, u32 prevServer, const Loss& l, u32 downMs)
{
    if (m == 0) return "not known (the host's side did not say how it had been running)";
    u32 hostStood = 0, serverStood = 0;
    const bool hosted = (m->flags & kHasHost) != 0;
    const int server = Judge(m->server, prevServer, l.quiet, downMs, &serverStood);
    int host = hosted ? Judge(m->host, prevHost, l.quiet, downMs, &hostStood) : (int)kRanOn;
    if (host == kStartedAgain && prevHost == 0 && prevServer != 0) host = kRanOn;   /* no player's game hosted this world before the loss: its first start here is no cause */
    if (host == kStartedAgain) return "the host's game was started again";
    if (host == kStoodStill) return "the host's game stood still for " + Sec(hostStood) + " at that time";
    const std::string ranOn = hosted ? "the host's game ran on" : "the world server ran on";
    if (server == kStartedAgain) return hosted ? "the host's game ran on, but its world server was started again" : std::string("the world server was started again");
    if (server == kStoodStill)
        return std::string(hosted ? "the host's game ran on, but its world server" : "the world server") + " stood still for " + Sec(serverStood) + " at that time";
    if (Covers(l.ownMs, l.quiet.lenMs)) return ranOn + "; this game itself did not listen for " + Sec(l.ownMs) + " at that time";
    const u32 shortMs = host == kStoodShort ? hostStood : server == kStoodShort ? serverStood : 0u;
    if (shortMs != 0)
        return ranOn + ", so the connection was lost (" + (host == kStoodShort ? "it" : hosted ? "its world server" : "it") + " stood still for " + Sec(shortMs)
               + " in that time, too short to be the cause)";
    return ranOn + ", so the connection was lost";
}
inline std::string Line(const Msg* m, u32 prevHost, u32 prevServer, const Loss& l, u32 downMs)
{
    std::string s = "[RECONNECT] ";
    if (!l.known) s += "first link of this game to this world, nothing to compare";
    else if (l.byThisGame) s += "linked again " + Sec(downMs) + " after this game closed the link itself";
    else
    {
        s += "linked again " + Sec(downMs) + " after the link was lost; ";
        s += l.quiet.lenMs < kStandMs ? std::string("it ended without a silence before it") : "nothing had come from the host's side for " + Sec(l.quiet.lenMs);
        if (l.quiet.endedMs != 0) s += ", until " + Sec(l.quiet.endedMs) + " before the loss";
        s += " (last packet of any kind " + Sec(l.packetMs) + " before the loss). Cause: " + CauseText(m, prevHost, prevServer, l, downMs);
    }
    if (m == 0) return s + ".";
    s += (m->flags & kHasHost) != 0 ? ". Host's game: " + LifeText(m->host) : std::string(". No player's game hosts this world, its world server runs on its own");
    s += ". World server: " + LifeText(m->server) + ".";
    if (l.known && !l.byThisGame && l.ownMs != 0) s += " This game itself did not listen for " + Sec(l.ownMs) + " of the silence.";
    return s;
}

/* THE JOINED GAME'S BOOK of its world-server link: one line for every WELCOME - at the answer, or, without one, after kAnswerWaitMs
   or when the link is lost again. Each step gives that line or "" . `where` tells two world servers apart and is never written. */
const u32 kAnswerWaitMs = 90000;
class Book
{
    bool up_, waiting_;
    u64 welcomedMs_, lostMs_;
    Meter heard_, polled_;
    u32 packetMs_, prevHost_, prevServer_;
    Loss loss_;
    std::string where_;

    std::string Give(const Msg* m, u64 nowMs)
    {
        waiting_ = false;
        const std::string s = Line(m, prevHost_, prevServer_, loss_, loss_.known ? Ms32(nowMs - lostMs_) : 0u);
        if (m != 0) { prevHost_ = (m->flags & kHasHost) != 0 ? m->host.id : 0u; prevServer_ = m->server.id; }
        return s;
    }
public:
    Book() : up_(false), waiting_(false), welcomedMs_(0), lostMs_(0), packetMs_(0), prevHost_(0), prevServer_(0) {}
    /* every time the link was read: is it up, did anything come, and how long ago its last packet of any kind came */
    void Polled(u64 nowMs, bool up, bool heard, u32 packetMs)
    {
        if (up && !up_) { heard_.Start(1u, nowMs, 0); polled_.Start(1u, nowMs, 0); }
        polled_.Tick(nowMs);
        if (heard) heard_.Tick(nowMs);
        if (up) packetMs_ = packetMs;
        up_ = up;
    }
    /* the link went down. One that was never welcomed changes nothing: the loss before it still counts. */
    std::string Lost(u64 nowMs, bool welcomed, bool byThisGame)
    {
        up_ = false;
        if (!welcomed) return std::string();
        const std::string s = waiting_ ? Give(0, nowMs) : std::string();
        loss_ = Loss();
        loss_.known = true; loss_.byThisGame = byThisGame; loss_.packetMs = packetMs_;
        loss_.quiet = QuietPick(Ms32(heard_.SinceTickMs(nowMs)), heard_.Say(nowMs));
        u32 stood = 0;
        StoodIn(polled_.Say(nowMs), (u64)loss_.quiet.endedMs + loss_.quiet.lenMs, loss_.quiet.endedMs, &loss_.ownMs, &stood);
        lostMs_ = nowMs;
        return s;
    }
    void Welcomed(u64 nowMs, const std::string& where)
    {
        if (where != where_) { loss_ = Loss(); prevHost_ = 0; prevServer_ = 0; where_ = where; }   /* another world server: nothing known of it */
        waiting_ = true; welcomedMs_ = nowMs;
    }
    std::string Arrived(u64 nowMs, const char* p, size_t n)
    {
        Msg m;
        if (!waiting_ || !Decode(p, n, &m) || (m.flags & kHasServer) == 0) return std::string();
        return Give(&m, nowMs);
    }
    std::string Tick(u64 nowMs) { return waiting_ && nowMs - welcomedMs_ >= (u64)kAnswerWaitMs ? Give(0, nowMs) : std::string(); }
};

/* TEST-ONLY `gamestall <seconds>`: 1 to 90 whole seconds, else -1 */
const long kGameStallMaxS = 90;
inline long GameStallSeconds(long s) { return s >= 1 && s <= kGameStallMaxS ? s : -1; }

}   /* namespace hostrun */

#endif   /* SW_COMMON_HOSTRUN_H */

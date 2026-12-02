/* T-1547 - TWO TEST-ONLY LEVERS for the proving run of "a still-connected game never loses its areas because its reports paused":
 *   - `reportpause <seconds> [nextload]` (the game, command_channel.cpp -> store.cpp StoreReportPauseLever): for N seconds this game
 *     sends NO area report at all (StoreSendAreas refuses every one - the regular report, an early one, the loading mark, a leave), as
 *     a game whose main thread stalls would; a loading mark already on the wire stays the world server's latest. Plain: the pause
 *     starts at the command. `nextload` (T3247): the lever is ARMED and the pause starts at this game's next loading mark, right AFTER
 *     the marked report leaves (MarkThenStart) - the plain form cannot reach a load, because the game reads its command file only
 *     between loads (T3245). One line at the arm, one at the start, one at the end (StoreReportPauseStep).
 *   - `loopstall <seconds>` (the world server): its main loop sleeps N seconds once, as a server freeze would. The road is the one the
 *     TEST-ONLY netthrottle switch uses: loopstall.request in the world folder, written by the hosting game's `loopstall` verb (written
 *     aside and renamed in), taken by the folder watch (renamed loopstall.request.taken, never deleted) and handed to the main loop
 *     (store_main.cpp LoopStallNoticeCheck / LoopStallTick). The world server must run in the hosting game's own world folder (run
 *     option `server in host folder`); a joining game asks no server. A file there at START is set aside and not obeyed.
 * Pure: the seconds' reading, reportpause's form and its order at the loading mark, the request file's name and text -the plugin, the world server and the offline suite compile this.
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for.
 */
#pragma once
#include <string>

namespace stalllever {

const int kReportPauseMaxS = 120;   /* reportpause 1..120 s */
const int kLoopStallMaxS = 60;      /* loopstall 1..60 s */

const char* const kLoopStallFile = "loopstall.request";
const char* const kLoopStallFileAside = "loopstall.request.taken";
const unsigned int kRequestMax = 32;   /* a longer file is not one this lever wrote */

/* a whole number of seconds 1..maxS, spaces / tabs / line ends around it ignored; -1 for anything else */
inline int ParseSeconds(const std::string& text, int maxS)
{
    size_t a = 0, b = text.size();
    while (a < b && (text[a] == ' ' || text[a] == '\t' || text[a] == '\r' || text[a] == '\n')) ++a;
    while (b > a && (text[b - 1] == ' ' || text[b - 1] == '\t' || text[b - 1] == '\r' || text[b - 1] == '\n')) --b;
    if (a == b || b - a > 4) return -1;
    int v = 0;
    for (size_t i = a; i < b; ++i) { if (text[i] < '0' || text[i] > '9') return -1; v = v * 10 + (text[i] - '0'); }
    return (v >= 1 && v <= maxS) ? v : -1;
}

inline std::string Num(long long v)   /* digits by hand: the game's locale mangles stream numbers (F030) */
{
    if (v == 0) return "0";
    const bool neg = v < 0; unsigned long long u = neg ? (unsigned long long)(-v) : (unsigned long long)v;
    std::string d;
    while (u > 0) { d.insert(d.begin(), (char)('0' + (int)(u % 10))); u /= 10; }
    return neg ? "-" + d : d;
}

/* T-1547 T3247: `reportpause <seconds> [nextload]` - true with *seconds (1..kReportPauseMaxS) and *nextLoad (1 = armed for the next
   loading mark, 0 = now) for a valid text; false for anything else (the outputs untouched). */
inline bool ParseReportPause(const std::string& text, int* seconds, int* nextLoad)
{
    size_t a = 0, b = text.size();
    while (a < b && (text[a] == ' ' || text[a] == '\t' || text[a] == '\r' || text[a] == '\n')) ++a;
    while (b > a && (text[b - 1] == ' ' || text[b - 1] == '\t' || text[b - 1] == '\r' || text[b - 1] == '\n')) --b;
    size_t cut = a;
    while (cut < b && text[cut] != ' ' && text[cut] != '\t') ++cut;
    const int s = ParseSeconds(text.substr(a, cut - a), kReportPauseMaxS);
    if (s < 0) return false;
    size_t w = cut;
    while (w < b && (text[w] == ' ' || text[w] == '\t')) ++w;
    const std::string word = text.substr(w, b - w);
    if (!word.empty() && word != "nextload") return false;
    *seconds = s; *nextLoad = word.empty() ? 0 : 1;
    return true;
}

/* the lever's state (store.cpp): idle, ARMED for the next loading mark, or RUNNING (its time counts from its start) */
const int kPauseIdle = 0, kPauseArmed = 1, kPauseRunning = 2;
/* does StoreSendAreas refuse a send now? only a running pause inside its time - an armed lever refuses nothing */
inline bool PauseRefuses(int state, unsigned long elapsedMs, unsigned long pauseMs) { return state == kPauseRunning && elapsedMs < pauseMs; }
/* THE ORDER AT THE LOADING MARK (store.cpp StoreReportPauseMarkSend, from LoadKeepPressed): the marked report is sent FIRST - the lever
   is still only armed, so StoreSendAreas lets it go - and only then does an armed lever start its pause: the world server's latest
   report is the marked one and nothing follows it. Returns send()'s result; *started = 1 when this mark started the pause. */
template <class Send> int MarkThenStart(int* state, Send send, int* started)
{
    const int sent = send();
    *started = 0;
    if (*state == kPauseArmed) { *state = kPauseRunning; *started = 1; }
    return sent;
}

/* the request file's text, and its reading (a longer file is refused whole) */
inline std::string RequestText(int seconds) { return Num(seconds) + "\r\n"; }
inline int RequestParse(const std::string& text) { return text.size() > kRequestMax ? -1 : ParseSeconds(text, kLoopStallMaxS); }

}

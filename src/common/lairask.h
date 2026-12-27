#pragma once
// lairask.h - T-1657 (probe P385): WHY A CAMP OR AN ANIMAL DEN ASKS FOR ANOTHER SQUAD - when a request is written, and the lines'
// text. The pure half, ONE header compiled into the plugin (towngen.cpp) and the offline suite. LOG ONLY.
//
// The engine's check-up of a camp (1.0.65 0x8F7870 / 1.0.68 0x8F8740) adds up the living people of the squads registered to it (its
// population manager's roaming list, type 2) and asks for one more squad while that sum is below the list's target (+0xC, a float)
// rounded down; the cap (+0x8, an int) is what the target grows back to. Each request is judged by the mod's creation gate.
//   [LAIR] ask     a request: the camp, count / target / cap, the squads counted, the squads near it with another home, the area's
//                  holder and the gate's answer. The first of each camp, then only when the count, the target in whole people or the
//                  answer differs from the camp's last written line, at most one a second per camp; the ones not written are counted
//                  onto the camp's next line.
//   [LAIR] state   the same facts of a camp that is not asking (statedump, and the regular report)
// PURE: no engine, no plugin types. C++03 (VS2010 v100).
#include <cmath>
#include <string>
#include "reportlog.h"     /* swreportlog::Dec / Hex */

namespace swlair {

const unsigned int kGapMs = 1000;      // one line a second per camp
const float kNearR = 3000.0f;          // "near the camp": a person of the squad within this of the camp, on the ground
const int kNamesMax = 8;               // squads named on one line; the counts are whole

struct Facts
{
    std::string key;       // the camp: kind@x,z (campwire.h CampKey) - the same text on every game
    int sx, sy;            // its area
    int count;             // living people of the squads registered to it, added up as the engine adds them
    float target; int cap;
    int squads, awake;     // registered squads that were read, and those awake
    int gone, unread;      // list entries that name no squad any more (the engine counts none for them), and ones that did not read
    Facts() : sx(-1), sy(-1), count(0), target(0.0f), cap(0), squads(0), awake(0), gone(0), unread(0) {}
};
struct Near { int read, squads, people; std::string names; Near() : read(0), squads(0), people(0) {} };

/* the target as the engine compares it: whole people, rounded down. -1 = not a usable number */
inline int WholeTarget(float t)
{
    if (!(t == t) || t > 1.0e6f || t < -1.0e6f) return -1;
    return (int)std::floor(t);
}
/* two decimals, rounded half away from zero */
inline std::string Hundredths(float v)
{
    if (!(v == v)) return "nan";
    if (v > 1.0e6f || v < -1.0e6f) return "far";
    const long long t = (long long)std::floor(std::fabs((double)v) * 100.0 + 0.5);
    const std::string s = swreportlog::Dec(t / 100) + (t % 100 < 10 ? ".0" : ".") + swreportlog::Dec(t % 100);
    return (v < 0.0f && t != 0) ? "-" + s : s;
}

/* ---- when a request is written ---- */
struct Gate
{
    int used; unsigned int lastMs; int count, target; std::string answer; long long skipped;
    Gate() : used(0), lastMs(0), count(0), target(0), skipped(0) {}
};
/* 1 = write this request; *skipped = the camp's requests not written since its last line. The clock is GetTickCount: compared by
   difference, so its wrap is safe. A change inside the second is written by the first request after it that still differs. */
inline int AskDue(Gate* g, int count, int target, const std::string& answer, unsigned int nowMs, long long* skipped)
{
    *skipped = 0;
    if (g->used != 0
        && ((g->count == count && g->target == target && g->answer == answer) || (unsigned int)(nowMs - g->lastMs) < kGapMs))
    { ++g->skipped; return 0; }
    *skipped = g->skipped;
    g->used = 1; g->lastMs = nowMs; g->count = count; g->target = target; g->answer = answer; g->skipped = 0;
    return 1;
}

/* ---- the text ---- */
/* one more squad on a line's list: the first kNamesMax are named, the list then ends in "more" */
inline void AddName(std::string* names, int already, const std::string& one)
{
    if (already > kNamesMax) return;
    if (!names->empty()) *names += "; ";
    *names += (already == kNamesMax) ? std::string("more") : one;
}
inline std::string FactsText(const Facts& f, const std::string& names, const Near& n, int holder, int me)
{
    using swreportlog::Dec;
    return "camp=" + f.key + " area=" + Dec(f.sx) + "," + Dec(f.sy) + " count=" + Dec(f.count) + " target=" + Hundredths(f.target) + " cap=" + Dec(f.cap)
           + " squads=" + Dec(f.squads) + " awake=" + Dec(f.awake) + " gone=" + Dec(f.gone) + " unread=" + Dec(f.unread) + " holder=" + Dec(holder) + " me=" + Dec(me)
           + " registered=[" + names + "] nearOtherHome=" + (n.read != 0 ? Dec(n.squads) + "/" + Dec(n.people) : std::string("unread")) + " [" + n.names + "]";
}
/* made: the new squad's id, "" none */
inline std::string AskLine(const std::string& facts, const std::string& made, const std::string& answer, unsigned long long callerRva, long long skipped)
{
    return "[LAIR] ask " + facts + " made=" + (made.empty() ? std::string("none") : made) + " answer='" + answer + "' caller=0x" + swreportlog::Hex(callerRva)
           + " notWritten=" + swreportlog::Dec(skipped);
}
inline std::string StateLine(const std::string& tag, const std::string& facts) { return "[LAIR] state " + tag + " " + facts; }

}   /* namespace swlair */

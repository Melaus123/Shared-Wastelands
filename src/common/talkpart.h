/* src/common/talkpart.h - WHAT A TALK'S LINE DOES TO A LISTENER ANOTHER GAME RUNS: exactly once, on the listener's own game.
 *
 * Someone walks up to a player with a gift, money or thanks. The speaker's own game (A) alone decides the conditions, the random picks and
 * the answers and runs every line. It leaves out of each line what the line does to the listener (talkwire.h TalkPartTakes, the items and
 * the faction relations) and sends that part (MSG_TALK kind 9 PART); the listener's game (B) runs it once on its own character.
 *
 * ONCE, IN ORDER: A numbers its parts and keeps each one until B has answered it. For one listener only the oldest part is on its way, so a
 * war and the peace after it arrive in that order. A part without an answer goes out again; B remembers the numbers it has settled and only
 * answers those a second time.
 *
 * THE GAMES HAVE NO ROAD: A keeps its parts and marks them late. B's own copy of the speaker runs its lines whole then
 * (saywire.h kCopyLineNoRunner). B notes every such line that did something to its own character; a late part of the same speaker, listener
 * and event is not run: B's own run counts. When B's copy ran no such line, the late part runs. The notes of one outage are dropped
 * kTalkOwnRunKeepMs after the road opened again, by when its late parts have come, and at the latest when the next one begins. A line B's copy ran whole although A could be reached (its table of own characters was not exact) is noted as
 * open: the next part of that talk is left out for it, once.
 *
 * The decisions only, no engine and no clock of its own; speech.cpp keeps the lists on the main thread. C++03.
 */
#pragma once

#include <deque>
#include <set>
#include <string>
#include <vector>
#include "talkwire.h"

namespace cooptalk {

const size_t kTalkPartCap = 128;               /* parts waiting on A; the oldest goes when one more comes */
const unsigned int kTalkPartAnswerMs = 5000;   /* a part not answered for this long goes out again */
const unsigned int kTalkPartRetryMs = 1000;    /* one the listener's game could not place (NO_CHAR), or that did not leave */
const int kTalkPartNoCharMax = 30;             /* so many NO_CHAR answers and it is dropped */
const size_t kTalkPartSeenCap = 4096;          /* numbers B remembers: far more than A can still have waiting */
const size_t kTalkOwnRunCap = 256;
const unsigned int kTalkOwnRunKeepMs = 120000; /* an outage's notes are kept this long after it: longer, and one could swallow a later gift */

/* ---- A: the parts waiting ---- */
struct TalkPartEntry
{
    TalkMsg m;
    std::string world;        /* the world it belongs to (StoreWorldStamp) */
    int player;               /* the listener is a player's character */
    int tries;                /* times it went out */
    int noChar;               /* NO_CHAR answers */
    int waitSaid;             /* the log line that says it waits is written */
    unsigned int lastMs;      /* the last try or NO_CHAR answer */
    unsigned int waitMs;      /* from lastMs to the next try; 0 = never tried */
    TalkPartEntry() : player(0), tries(0), noChar(0), waitSaid(0), lastMs(0), waitMs(0) {}
};

/* What to do with an entry now. listenerMine: this game runs the listener since (it was handed over) - the part runs here. road: the games
   can talk at all; runner: a game that runs the listener can be reached. */
const int kPartWait = 0, kPartSend = 1, kPartRunHere = 2, kPartDropWorld = 3, kPartDropNobody = 4, kPartWaitRoad = 5;
inline int TalkPartNext(const TalkPartEntry& e, const std::string& worldNow, int listenerMine, int road, int runner, unsigned int nowMs)
{
    if (!e.world.empty() && !worldNow.empty() && e.world != worldNow) return kPartDropWorld;
    const int due = (e.waitMs == 0 || (unsigned int)(nowMs - e.lastMs) >= e.waitMs) ? 1 : 0;
    if (listenerMine) return due ? kPartRunHere : kPartWait;
    if (!road) return kPartWaitRoad;
    if (!runner) return e.player ? kPartWaitRoad : kPartDropNobody;   /* a player who left keeps what is theirs until they are back; a townsman nobody runs does not */
    return due ? kPartSend : kPartWait;
}
/* A part that waits for a road, or goes out a second time, is late. */
inline void TalkPartWaited(TalkPartEntry* e) { e->m.late = 1; }
inline void TalkPartTried(TalkPartEntry* e, int left, unsigned int nowMs)
{
    if (left) { if (e->tries > 0 && e->noChar == 0) e->m.late = 1; ++e->tries; }
    else e->m.late = 1;
    e->lastMs = nowMs;
    e->waitMs = left ? kTalkPartAnswerMs : kTalkPartRetryMs;
}
/* The late mark must be on the bytes that go out: 1 = this try is a second one after no answer. */
inline int TalkPartResend(const TalkPartEntry& e) { return (e.tries > 0 && e.noChar == 0) ? 1 : 0; }

/* An answer: 1 the part is settled and leaves the list, 0 it stays (NO_CHAR, tried again), 2 dropped after kTalkPartNoCharMax of them,
   -1 no such part waits. */
inline int TalkPartAnswer(std::vector<TalkPartEntry>* q, unsigned int seq, int result, unsigned int nowMs)
{
    for (size_t k = 0; k < q->size(); ++k)
    {
        TalkPartEntry& e = (*q)[k];
        if (e.m.seq != seq) continue;
        if (result == kTalkActNoChar && ++e.noChar < kTalkPartNoCharMax) { e.lastMs = nowMs; e.waitMs = kTalkPartRetryMs; return 0; }
        const int r = result == kTalkActNoChar ? 2 : 1;
        q->erase(q->begin() + k);
        return r;
    }
    return -1;
}
/* 1 = the oldest waiting part had to go for this one (*lost). */
inline int TalkPartPut(std::vector<TalkPartEntry>* q, const TalkPartEntry& e, TalkPartEntry* lost)
{
    int r = 0;
    if (q->size() >= kTalkPartCap) { *lost = (*q)[0]; q->erase(q->begin()); r = 1; }
    q->push_back(e);
    return r;
}
/* 1 = an older part for the same listener still waits: this one waits behind it. */
inline int TalkPartBehind(const std::vector<TalkPartEntry>& q, size_t at)
{
    for (size_t k = 0; k < at && k < q.size(); ++k) if (q[k].m.targetUid == q[at].m.targetUid) return 1;
    return 0;
}

/* ---- B: the numbers settled ---- */
struct TalkPartSeen
{
    std::set<unsigned long long> have;
    std::deque<unsigned long long> order;
    TalkPartSeen() {}
    static unsigned long long Key(unsigned int run, unsigned int seq) { return ((unsigned long long)run << 32) | seq; }
    int Has(unsigned int run, unsigned int seq) const { return have.find(Key(run, seq)) != have.end() ? 1 : 0; }
    void Add(unsigned int run, unsigned int seq)
    {
        const unsigned long long k = Key(run, seq);
        if (!have.insert(k).second) return;
        order.push_back(k);
        while (order.size() > kTalkPartSeenCap) { have.erase(order.front()); order.pop_front(); }
    }
};

/* ---- B: lines its own copy of the speaker ran whole ---- */
struct TalkOwnRun { unsigned int speaker, listener; int ev; int open; };
struct TalkOwnRuns
{
    std::vector<TalkOwnRun> v;
    TalkOwnRuns() {}
    void Note(unsigned int speaker, unsigned int listener, int ev, int open)
    {
        if (!open)   /* one note answers for the whole outage */
            for (size_t k = 0; k < v.size(); ++k)
                if (!v[k].open && v[k].speaker == speaker && v[k].listener == listener && v[k].ev == ev) return;
        if (v.size() >= kTalkOwnRunCap) v.erase(v.begin());
        TalkOwnRun r; r.speaker = speaker; r.listener = listener; r.ev = ev; r.open = open ? 1 : 0;
        v.push_back(r);
    }
    void OutageBegins() { v.clear(); }
    /* 1 = B's own run counts instead of this part. */
    int Counts(const TalkMsg& m)
    {
        for (size_t k = 0; k < v.size(); ++k)
        {
            if (v[k].speaker != m.npcUid || v[k].listener != m.targetUid || v[k].ev != m.event) continue;
            if (v[k].open) { v.erase(v.begin() + k); return 1; }
            if (m.late) return 1;
        }
        return 0;
    }
};

/* What B does with an arrived part. haveBoth: a body of the speaker and of the listener is here and this game runs the listener. */
const int kPartInRun = 0, kPartInAgain = 1, kPartInNoChar = 2, kPartInOwnRan = 3;
inline int TalkPartArrive(TalkPartSeen* seen, TalkOwnRuns* own, const TalkMsg& m, int haveBoth)
{
    if (seen->Has(m.reqId, m.seq)) return kPartInAgain;
    if (!haveBoth) return kPartInNoChar;   /* not settled: it comes again */
    seen->Add(m.reqId, m.seq);
    return own->Counts(m) ? kPartInOwnRan : kPartInRun;
}

}   /* namespace cooptalk */

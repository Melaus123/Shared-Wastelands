/* src/common/statepace.h - WHEN EACH OF THIS GAME'S OWN CHARACTERS IS DUE ITS PERIODIC HEALTH UPDATE (medical.cpp StateTick), by the
 * clock and not by drawn frames, so a slow and a fast computer keep the other games' copies equally fresh.
 *
 * Nothing in here reads engine memory, a global or the operating system's clock: the caller hands in the time in milliseconds
 * (GetTickCount's, which starts over after 49.7 days - every comparison is a difference, so that is harmless).
 *
 * THE STEP. StepDue says yes at most once a call, on a fixed grid of `period` ms. A late frame does not move the grid: the steps after
 * it stand where they would have stood, and the missed ones are not made up one by one (the due times below hold what is owed).
 *
 * WHO IS DUE. Every character has a due time of its own, kRoundMs apart. A new one takes the next of the round's kSlots steps in turn, so
 * the updates spread evenly over the round however many characters arrive at once. A character that comes or goes moves nobody else's
 * due time: none is skipped and none is sent twice in a round because the set changed.
 *
 * AFTER A LATE STEP everything that came due meanwhile goes, the longest overdue first, at most kMaxPerStep a step; the rest stays due
 * for the next step. A late character keeps its old turn: its next update comes sooner than kRoundMs after the late one, and the
 * spread over the round stays as it was.
 *
 * kMaxPerStep = 40 every 250 ms is 800 characters a round at 4 frames a second or more, and 400 characters down to 2. With more than
 * that some turns are left out, the longest overdue still first: a character then waits about two rounds at most.
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for. MAIN THREAD only.
 */
#ifndef SW_COMMON_STATEPACE_H
#define SW_COMMON_STATEPACE_H

#include <algorithm>
#include <map>
#include <vector>

namespace statepace {

const unsigned int kStepMs  = 250;                  /* a step of the health update, the skills' and the crimes' look */
const unsigned int kWatchMs = 1000;                 /* a pass of the fallen-body, stealth and limb watches */
const unsigned int kRoundMs = 5000;                 /* every owned character once in this long */
const unsigned int kSlots   = kRoundMs / kStepMs;   /* the steps of one round */
const int kMaxPerStep       = 40;                   /* updates one step may send */
const unsigned int kLateMs  = 6000;                 /* a gap above this is counted as late on the report */

/* A clock on a fixed grid; a zeroed one has not started. */
struct StepClock { unsigned int last; int started; };

/* 1 = a step is due at `now`; c->last is then the grid time of this step. The first call only starts the clock: its first step comes
   period - phase later (phase < period), so clocks started together with different phases seldom share a frame. */
inline int StepDue(StepClock* c, unsigned int now, unsigned int period, unsigned int phase)
{
    if (c->started == 0) { c->started = 1; c->last = now - phase; return 0; }
    const unsigned int gone = now - c->last;
    if (gone < period) return 0;
    c->last += (gone / period) * period;
    return 1;
}

struct Row
{
    unsigned int dueAt;    /* the grid time of its next update */
    unsigned int sentAt;   /* when its last one went, while haveSent */
    int haveSent;
};

struct Round
{
    std::map<unsigned int, Row> rows;   /* one per owned character, by uid */
    unsigned int nextSlot;              /* the step of the round the next new character takes */
    /* measured between two updates of the same character that went out */
    unsigned int lastGapMs, longestGapMs, longestSinceReportMs;
    long long gaps, lateGaps;
    Round() : nextSlot(0), lastGapMs(0), longestGapMs(0), longestSinceReportMs(0), gaps(0), lateGaps(0) {}
};

/* The rows follow the owned set (ascending, as the session's std::set hands it out): a new character gets a due time, one no longer
   owned loses its row. */
inline void Follow(Round* r, const std::vector<unsigned int>& owned, unsigned int now)
{
    std::map<unsigned int, Row>::iterator it = r->rows.begin();
    size_t i = 0;
    while (it != r->rows.end() || i < owned.size())
    {
        if (it == r->rows.end() || (i < owned.size() && owned[i] < it->first))
        {
            Row n;
            n.dueAt = now + (r->nextSlot % kSlots) * kStepMs;
            n.sentAt = 0;
            n.haveSent = 0;
            r->nextSlot = (r->nextSlot + 1) % kSlots;
            r->rows.insert(it, std::make_pair(owned[i], n));
            ++i;
        }
        else if (i >= owned.size() || it->first < owned[i]) r->rows.erase(it++);
        else { ++it; ++i; }
    }
}

struct Overdue { unsigned int lateMs; unsigned int uid; };
inline bool LongerOverdue(const Overdue& a, const Overdue& b) { return a.lateMs != b.lateMs ? a.lateMs > b.lateMs : a.uid < b.uid; }

/* The characters to send at this step, at most `cap`; each one taken gets its next due time, on its own turn of the round. */
inline void TakeDue(Round* r, unsigned int now, int cap, std::vector<unsigned int>* out)
{
    out->clear();
    std::vector<Overdue> due;
    for (std::map<unsigned int, Row>::const_iterator it = r->rows.begin(); it != r->rows.end(); ++it)
    {
        Overdue d;
        d.lateMs = now - it->second.dueAt;
        d.uid = it->first;
        if (d.lateMs < 0x80000000u) due.push_back(d);   /* else its time is still ahead */
    }
    if (cap < 0) cap = 0;
    if (due.size() > (size_t)cap)
    {
        std::partial_sort(due.begin(), due.begin() + cap, due.end(), LongerOverdue);
        due.erase(due.begin() + cap, due.end());
    }
    for (size_t i = 0; i < due.size(); ++i)
    {
        r->rows[due[i].uid].dueAt += (due[i].lateMs / kRoundMs + 1) * kRoundMs;
        out->push_back(due[i].uid);
    }
}

/* An update of uid went out at `now`: the time since its last one is measured. */
inline void NoteSent(Round* r, unsigned int uid, unsigned int now)
{
    std::map<unsigned int, Row>::iterator it = r->rows.find(uid);
    if (it == r->rows.end()) return;
    if (it->second.haveSent != 0)
    {
        const unsigned int gap = now - it->second.sentAt;
        r->lastGapMs = gap;
        if (gap > r->longestGapMs) r->longestGapMs = gap;
        if (gap > r->longestSinceReportMs) r->longestSinceReportMs = gap;
        ++r->gaps;
        if (gap > kLateMs) ++r->lateGaps;
    }
    it->second.sentAt = now;
    it->second.haveSent = 1;
}

/* Nothing to send for uid at its turn: it has no body here, or no copy in another game. The time until it has is not a late update. */
inline void NoteNothingToSend(Round* r, unsigned int uid)
{
    std::map<unsigned int, Row>::iterator it = r->rows.find(uid);
    if (it != r->rows.end()) it->second.haveSent = 0;
}

}   /* namespace statepace */

#endif

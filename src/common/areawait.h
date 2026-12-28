/* src/common/areawait.h - WHO WAITS FOR WHOSE AREA. A game that loads an area waits for another game in two ways: for the first copy of
 * an area the world server holds none of (one game makes it - the creation lease, areafresh.h), or for the area's holder to write its
 * newest copy (a WRITE round). A game uploads what it makes, and answers a WRITE, only when its own load is through, and a load is not
 * through while it waits - so two games that each wait for the other would wait for ever. Two rules keep the waits free of a ring; the
 * world server (src/coop-store/store_main.cpp) and the offline suite call these functions:
 *   (1) GrantMay   - a game that waits for another game's lease is given no lease: it is told WAIT and asks again (its 10 s re-ask).
 *                    A wait on a WRITE round does not count here: nearly every round is answered at once.
 *   (2) RingClosed - a wait that closes a ring (the area's maker or writer waits, directly or through other games, for the asker) is
 *                    ended at the moment MayBreak names: the asker is answered from the records - the stored copy when it is newer than
 *                    its own, else CANT current, and it loads its own copy of that one area.
 * WHO COUNTS AS WAITING. The world server notes a wait (Note) when it keeps an asker waiting. It counts (WaitCounts) while the asking
 * connection is the slot's connection now, and:
 *   a live ask   - until kWaitCountsMs after the last ask: the game asks again every 10 s while its read is held, so an area whose load
 *                  was dropped meanwhile (the game tells nobody) stops counting by itself;
 *   a settle ask - without an age: a game before its world load does not ask again. Its next settle ask ends its earlier waits (it
 *                  names every area it still needs), and any other ask shows its world runs, so its load is over (DropWaits).
 * The area's answer, or the lease passing to the waiter, takes the wait away. A row whose maker's or writer's connection is gone holds
 * nobody.
 * THE MARK. A game that loaded its own copy of an area while another game's is or becomes the world's is marked (connection, area): its
 * records of the area are refused (MarkBars) until a read of the area takes the world's copy (MarkEndsAtAsk). The mark stays with the
 * player over a link drop (MarksMove). */
#ifndef COOP_COMMON_AREAWAIT_H
#define COOP_COMMON_AREAWAIT_H

#include <cstddef>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace areawait {

const long long kWaitCountsMs = 15000;   /* one re-ask (areafresh::kReaskMs) and a half */
const long long kStoodMs = 9000;         /* a live wait this old is asked AGAIN - just under one re-ask, whose two asks may land closer together than they were sent */

/* one game's wait on one area's row: its connection, 1 = asked before its world load, the time of its first ask and of its last one
   (seconds), and the stamp of the copy it has (0 = none, or not told) */
struct Wait { unsigned connect; int settle; double since, askedAt; long long have; Wait() : connect(0u), settle(0), since(0.0), askedAt(0.0), have(0) {} };
typedef std::map<int, Wait> Waits;   /* slot -> its wait */

inline int WaitCounts(int sameConnection, int settle, long long sinceAskMs)
{
    if (sameConnection == 0) return 0;
    return (settle != 0 || sinceAskMs < kWaitCountsMs) ? 1 : 0;
}
/* this slot's live wait on the row still counts, so its next ask is a re-ask of the same wait */
inline int AskedBefore(const Waits& w, int slot, unsigned connect, double nowSec)
{
    const Waits::const_iterator it = w.find(slot);
    return (it != w.end() && it->second.settle == 0 && WaitCounts(it->second.connect == connect ? 1 : 0, 0, (long long)((nowSec - it->second.askedAt) * 1000.0)) != 0) ? 1 : 0;
}
inline void Note(Waits* w, int slot, unsigned connect, int settle, long long have, double nowSec)
{
    const int again = settle == 0 ? AskedBefore(*w, slot, connect, nowSec) : 0;
    Wait& r = (*w)[slot];
    if (again == 0) r.since = nowSec;
    r.connect = connect; r.settle = settle; r.askedAt = nowSec; r.have = have;
}
/* this slot's wait on the row ends: any (settleOnly 0), or only one from before its world load */
inline void DropWaits(Waits* w, int slot, int settleOnly)
{
    const Waits::iterator it = w->find(slot);
    if (it != w->end() && (settleOnly == 0 || it->second.settle != 0)) w->erase(it);
}

/* what a row holds its askers for: a lease that is out, a WRITE round its holder has not answered, or nothing. A round whose holder said
   FRESH (holderStamp) is written: its record is on the way and waits for no load. */
enum { kRowNone = 0, kRowLease = 1, kRowRound = 2 };
inline int RowKind(int lease, long long doneStamp, double sentAt, long long holderStamp)
{
    if (doneStamp != 0) return kRowNone;
    if (lease != 0) return kRowLease;
    return (sentAt > 0.0 && holderStamp == 0) ? kRowRound : kRowNone;
}
/* a row that holds games, with the ones that count as waiting for it; holder = the lease's maker, or the round's writer */
struct Lease { int area; int holder; int round; std::vector<int> waiters; Lease() : area(-1), holder(-1), round(0) {} };

/* one row of kind kRowLease / kRowRound, added to `out` - unless its holder's connection is gone. conns: slot -> the connection it has now */
inline void Collect(int area, int kind, int holder, unsigned holderConnect, const Waits& waits, const std::map<int, unsigned>& conns, double nowSec, std::vector<Lease>* out)
{
    if (kind == kRowNone) return;
    const std::map<int, unsigned>::const_iterator h = conns.find(holder);
    if (h == conns.end() || h->second != holderConnect) return;
    Lease l; l.area = area; l.holder = holder; l.round = kind == kRowRound ? 1 : 0;
    for (Waits::const_iterator w = waits.begin(); w != waits.end(); ++w)
    {
        const std::map<int, unsigned>::const_iterator c = conns.find(w->first);
        const int same = (c != conns.end() && c->second == w->second.connect) ? 1 : 0;
        if (w->first != holder && WaitCounts(same, w->second.settle, (long long)((nowSec - w->second.askedAt) * 1000.0)) != 0) l.waiters.push_back(w->first);
    }
    out->push_back(l);
}
inline int WaitsOn(const Lease& l, int slot)
{
    for (size_t i = 0; i < l.waiters.size(); ++i) if (l.waiters[i] == slot) return 1;
    return 0;
}
/* the first lease of another game that `slot` waits for, `area` itself left out: its place in `leases`, -1 = it waits for none */
inline int WaitsForOther(const std::vector<Lease>& leases, int slot, int area)
{
    for (size_t i = 0; i < leases.size(); ++i)
        if (leases[i].round == 0 && leases[i].area != area && leases[i].holder != slot && WaitsOn(leases[i], slot) != 0) return (int)i;
    return -1;
}
/* RULE 1: 1 = `slot` may be given the lease of `area` */
inline int GrantMay(const std::vector<Lease>& leases, int slot, int area) { return WaitsForOther(leases, slot, area) < 0 ? 1 : 0; }

/* one step of a ring: `waiter` waits for `area`, which `holder` makes or writes */
struct Link { int waiter; int area; int holder; Link() : waiter(-1), area(-1), holder(-1) {} };
/* RULE 2: 1 = `asker` waiting for an area of `holder` closes a ring; *chain = the waits that lead from `holder` back to `asker`,
   in order. Every game is looked at once, so a ring the asker is not part of ends the walk too. */
inline int RingClosed(const std::vector<Lease>& leases, int asker, int holder, std::vector<Link>* chain)
{
    chain->clear();
    if (asker == holder) return 0;
    std::map<int, Link> cameBy;   /* a game -> the wait that led to it */
    std::set<int> seen; seen.insert(holder);
    std::vector<int> todo(1, holder);
    for (size_t t = 0; t < todo.size(); ++t)
    {
        const int g = todo[t];
        for (size_t i = 0; i < leases.size(); ++i)
        {
            if (WaitsOn(leases[i], g) == 0 || !seen.insert(leases[i].holder).second) continue;
            Link k; k.waiter = g; k.area = leases[i].area; k.holder = leases[i].holder;
            cameBy[k.holder] = k;
            if (k.holder != asker) { todo.push_back(k.holder); continue; }
            for (int at = asker; at != holder; at = cameBy[at].waiter) chain->insert(chain->begin(), cameBy[at]);
            return 1;
        }
    }
    return 0;
}
/* may this ask end a ring it closes? A live ask only once its wait has stood for a re-ask (kStoodMs): a healthy round is answered by
   then, and another game's dropped wait no longer counts. An ask before a world load is not repeated, so on a lease it ends the ring at
   once; on a WRITE round it waits - that round's writer runs its world, so its own wait in the ring is asked again and ends it. */
inline int MayBreak(int kind, int settle, const Waits& waits, int slot, unsigned connect, double nowSec)
{
    if (kind == kRowNone) return 0;
    if (settle != 0) return kind == kRowLease ? 1 : 0;
    if (AskedBefore(waits, slot, connect, nowSec) == 0) return 0;
    return (long long)((nowSec - waits.find(slot)->second.since) * 1000.0) >= kStoodMs ? 1 : 0;
}
/* a lease ends with no copy and every waiter waits for another game's lease too: the first claimer (its copy of `area` is loaded already
   and it does not ask again) that waits for none of the area's other waiters - given the lease it closes no ring. -1 = none. */
inline int ClaimPick(const std::vector<Lease>& leases, int area, const std::vector<int>& claimers, const std::vector<int>& waiters, int endedHolder)
{
    std::vector<Lease> rest; std::vector<Link> chain;
    for (size_t i = 0; i < leases.size(); ++i) if (leases[i].area != area) rest.push_back(leases[i]);
    for (size_t c = 0; c < claimers.size(); ++c)
    {
        int ring = claimers[c] == endedHolder ? 1 : 0;
        for (size_t w = 0; w < waiters.size() && ring == 0; ++w) ring = RingClosed(rest, waiters[w], claimers[c], &chain);
        if (ring == 0) return claimers[c];
    }
    return -1;
}

typedef std::set<std::pair<unsigned, int> > Marks;   /* (connection, area) */
/* does a mark still refuse its game's records of the area? Only while there is another copy to guard: one stored, or one coming (a lease
   out, or a WRITE round open to another game). With none the marked game's copy becomes the area's first and the mark ends. */
inline int MarkBars(int haveCopy, int leaseOut, int roundOfOther) { return (haveCopy != 0 || leaseOut != 0 || roundOfOther != 0) ? 1 : 0; }
/* a new read of the area ends the mark, unless the asker has a copy newer than the stored one: that is its own refused work, the read
   would load it again. (Its refusal, CANT staleBase, makes that game fetch the world's copy at its next read.) */
inline int MarkEndsAtAsk(int haveCopy, long long copyStamp, long long askerStamp) { return (haveCopy != 0 && askerStamp > copyStamp) ? 0 : 1; }
/* every mark of connection `was` ends; its areas */
inline std::vector<int> MarksDrop(Marks* m, unsigned was)
{
    std::vector<int> areas;
    for (Marks::iterator it = m->begin(); it != m->end(); ) { if (it->first == was) { areas.push_back(it->second); m->erase(it++); } else ++it; }
    return areas;
}
/* A player's marks when its connection `was` is followed by `now`. kLifeRuns: the same running world - every mark goes over. kLifeStarts:
   a new game life whose world does not run yet - they go over too, for the last life's saves it may send at its link-up, and are noted
   in `old`, which ends them once that world runs. kLifeRan: that world runs already, and it loaded nothing under them - they end. */
enum { kLifeRuns = 0, kLifeStarts = 1, kLifeRan = 2 };
inline int MarksMove(Marks* m, Marks* old, unsigned was, unsigned now, int life)
{
    const std::vector<int> areas = MarksDrop(m, was);
    MarksDrop(old, was);
    if (life == kLifeRan) return 0;
    for (size_t i = 0; i < areas.size(); ++i)
    {
        if (life == kLifeStarts && m->count(std::make_pair(now, areas[i])) == 0) old->insert(std::make_pair(now, areas[i]));
        m->insert(std::make_pair(now, areas[i]));
    }
    return (int)areas.size();
}
/* a new mark: this connection's own, never the last life's */
inline void MarkSet(Marks* m, Marks* old, unsigned connect, int area) { m->insert(std::make_pair(connect, area)); old->erase(std::make_pair(connect, area)); }
/* the new life's world runs: the marks of its last life end */
inline void MarksWorldRuns(Marks* m, Marks* old, unsigned connect)
{
    const std::vector<int> areas = MarksDrop(old, connect);
    for (size_t i = 0; i < areas.size(); ++i) m->erase(std::make_pair(connect, areas[i]));
}

}   /* namespace areawait */

#endif

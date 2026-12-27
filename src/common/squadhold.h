#pragma once
// squadhold.h - T-1657 (F2851): A SQUAD ANOTHER GAME RUNS COUNTS AS WHOLE ON THIS GAME WHILE PEOPLE OF IT LIVE. The pure half, ONE header
// compiled into the plugin (store.cpp SquadHold*) and the offline suite.
//
// The engine's own test "is this squad intact" (1.0.65 0x7A5040 / 1.0.68 0x7A5BE0) wants a leader and at least a fifth of the squad's
// original size able to stand; the first time it says no it declares the squad dead: off its home town's list, never put back. A copy is
// built one person at a time with its full original size set first, so it fails with one person there, and the town, a camp above all,
// then makes the squad again when this game comes to hold the area. Whether a copy is finished is decided by the game that runs it.
//
// THE TABLE: the squads the plugin answers "intact" for. The MAIN THREAD puts squads in and looks at each again (Decide); ANY THREAD may
// ask (Holds) or take one out (Remove): no lock, no allocation. A row is the squad's address AND its handle's number and serial
// (Platoon+0x6C, 8 bytes), so another squad given a freed address is never taken for it.
// C++03 (VS2010 v100). No engine, no plugin types.

#if defined(_MSC_VER)
extern "C" __int64 _InterlockedCompareExchange64(__int64 volatile* Destination, __int64 Exchange, __int64 Comparand);
#pragma intrinsic(_InterlockedCompareExchange64)
#endif

namespace squadhold {

const int kCap = 512;                    // rows; a squad with no room keeps the engine's own rule (counted)
const unsigned int kFillMs = 10000;      // a copy with nobody in it yet, or people whose runner is not known yet, this long after its last announced person

inline long long Cas(volatile long long* at, long long to, long long from)
{
#if defined(_MSC_VER)
    return _InterlockedCompareExchange64(at, to, from);
#else
    return __sync_val_compare_and_swap(at, from, to);
#endif
}

// me = this game's slot (-1 none); run = the slot running most of its living people (-1 none); other = another slot the world server
// names (-1 none); listHeld = 1 while this link's list of who runs which squad is not complete; living = its living people here (0 or
// below nobody, -1 not read); filling = 1 for a copy made for another game's people; seen = 1 once somebody of it lived here since its last
// announced person; ageMs = since that person was announced
struct Look
{
    int me, run, other, listHeld, living, filling, seen; unsigned int ageMs;
    Look() : me(-1), run(-1), other(-1), listHeld(0), living(0), filling(0), seen(0), ageMs(0) {}
};
inline int OtherRuns(int me, int run, int other) { return (me >= 0 && run != me && (run >= 0 || (other >= 0 && other != me))) ? 1 : 0; }
// 1 = this game answers "intact" for it; 0 = the engine's own rule
inline int Decide(const Look& l)
{
    if (l.me < 0 || l.run == l.me) return 0;
    const int fresh = (l.filling != 0 && l.ageMs <= kFillMs) ? 1 : 0;
    if (OtherRuns(l.me, l.run, l.other) == 0 && l.listHeld == 0 && fresh == 0) return 0;
    if (l.living > 0 || l.living == -1) return 1;
    return (fresh != 0 && l.seen == 0) ? 1 : 0;
}
// the rows looked at in one frame: the whole table within four frames
inline int VisitCount(int top) { const int q = (top + 3) / 4; return q > 16 ? q : (top < 16 ? top : 16); }

// one static object, all zero at the start
struct Table
{
    volatile long long key[kCap];        // the squad's address, 0 = free
    volatile long long tag[kCap];        // its handle's number and serial, written before the key
    volatile long top;                   // rows ever used: nobody looks past it
    unsigned int fillAt[kCap]; unsigned char filling[kCap], seen[kCap];   // MAIN THREAD only

    int Find(long long k) const { const long n = top; for (long i = 0; i < n; ++i) if (key[i] == k) return (int)i; return -1; }
    int Holds(long long k, long long t) const { const int i = k != 0 ? Find(k) : -1; return (i >= 0 && tag[i] == t && key[i] == k) ? 1 : 0; }
    // MAIN THREAD. The row, or -1: no room
    int Put(long long k, long long t, int* added)
    {
        *added = 0;
        if (k == 0) return -1;
        int i = Find(k);
        if (i >= 0 && tag[i] == t) return i;
        if (i >= 0) Cas(&key[i], 0, k);   // another squad at the address: its row ends first
        for (i = 0; i < kCap && key[i] != 0; ++i) {}
        if (i == kCap) return -1;
        fillAt[i] = 0; filling[i] = 0; seen[i] = 0;
        tag[i] = t;
        if (i >= top) top = i + 1;
        key[i] = k;
        *added = 1;
        return i;
    }
    int Remove(long long k)   // ANY THREAD. 1 = it was here
    {
        const int i = k != 0 ? Find(k) : -1;
        return (i >= 0 && Cas(&key[i], 0, k) == k) ? 1 : 0;
    }
    void Clear() { for (int i = 0; i < kCap; ++i) key[i] = 0; top = 0; }   // MAIN THREAD: the world is left
    int Count() const { int c = 0; const long n = top; for (long i = 0; i < n; ++i) if (key[i] != 0) ++c; return c; }
};

}   // namespace squadhold

/* boxtrace.h - THE PURE PARTS OF THE [ITEMS] boxTrace LINES (items.cpp ItBoxTrace): the steps where an item of a box shared between
 * games can be lost or doubled, each named in one line per box and kind.
 *
 * DiffText(before, after, maxRows, &removed, &added): what a stored record laid over a box took out and put in - per item id, the units
 * the after list has fewer of ("removed") and more of ("added") than the before list (each list's counts summed per id first), at most
 * maxRows of each named in id order and the rest as "+N more"; the unit totals in *removed / *added (optional). KindName: the words of
 * one kind of line. ReportToken: the counts on the [ITEMS] REPORT. OpName / DropWhat: a change of a box this game dropped, in words.
 *
 * PURE: shared with the offline suite. C++03 (VS2010 v100).
 */
#ifndef SW_BOXTRACE_H
#define SW_BOXTRACE_H

#include <string>
#include <vector>
#include <map>
#include <cstdio>

namespace swboxtrace {

enum { kLoad = 0, kWrite, kHeldBack, kResearch, kDropped, kLateYes, kRefused, kTimedOut, kKinds };

typedef std::vector<std::pair<std::string, long long> > Units;   /* (item id, units) per stack */

inline const char* KindName(int k)
{
    switch (k)
    {
    case kLoad: return "load"; case kWrite: return "write"; case kHeldBack: return "heldBack"; case kResearch: return "research";
    case kDropped: return "dropped"; case kLateYes: return "lateYes"; case kRefused: return "refused"; case kTimedOut: return "timedOut";
    default: return "?";
    }
}

inline std::string Num(long long v) { char b[32]; std::sprintf(b, "%lld", v); return b; }

inline void DiffRow(std::string* s, size_t* n, size_t maxRows, const std::string& id, long long units)
{
    if (*n < maxRows)
    {
        if (!s->empty()) *s += ", ";
        *s += "'" + id + "' x" + Num(units);
    }
    ++*n;
}

inline void DiffMore(std::string* s, size_t n, size_t maxRows)
{
    if (n <= maxRows) return;
    if (!s->empty()) *s += ", ";
    *s += "+" + Num((long long)(n - maxRows)) + " more";
}

inline std::string DiffText(const Units& before, const Units& after, size_t maxRows, long long* removedUnits, long long* addedUnits)
{
    std::map<std::string, long long> d;
    for (size_t i = 0; i < before.size(); ++i) d[before[i].first] -= before[i].second;
    for (size_t i = 0; i < after.size(); ++i) d[after[i].first] += after[i].second;
    std::string rem, add;
    size_t nr = 0, na = 0;
    long long ur = 0, ua = 0;
    for (std::map<std::string, long long>::const_iterator it = d.begin(); it != d.end(); ++it)
    {
        if (it->second < 0) { ur += -it->second; DiffRow(&rem, &nr, maxRows, it->first, -it->second); }
        else if (it->second > 0) { ua += it->second; DiffRow(&add, &na, maxRows, it->first, it->second); }
    }
    DiffMore(&rem, nr, maxRows);
    DiffMore(&add, na, maxRows);
    if (removedUnits != 0) *removedUnits = ur;
    if (addedUnits != 0) *addedUnits = ua;
    return "removed[" + rem + "] added[" + add + "]";
}

/* the meaning of a rung move's op in words (items.h's table): 0 add, 1 remove, 2 count change, 3 split */
inline const char* OpName(int op)
{
    switch (op)
    {
    case 0: return "add"; case 1: return "remove"; case 2: return "count change"; case 3: return "split";
    default: return "?";
    }
}

/* a dropped change of a box in words: the op, the item id ('?' when unread) and the units it moved. The ring's quantity means a different
   thing per op: add - the stack that entered the cell; remove - the stack that left it; count change - the stack's count AFTER, with
   qtyBefore its count before (0 = not read), so the units moved are after - before; split - the units taken out of the stack */
inline std::string DropWhat(int op, const std::string& sid, long long quantity, long long qtyBefore)
{
    const std::string s = std::string(OpName(op)) + " (op " + Num(op) + ") item='" + (sid.empty() ? std::string("?") : sid) + "' ";
    switch (op)
    {
    case 0: return s + "units=" + Num(quantity) + " (the stack that entered the cell)";
    case 1: return s + "units=" + Num(quantity) + " (the stack that left the cell)";
    case 2:
        if (qtyBefore > 0)
        {
            const long long d = quantity - qtyBefore;
            return s + "units=" + std::string(d > 0 ? "+" : "") + Num(d) + " (stack " + Num(qtyBefore) + " -> " + Num(quantity) + ")";
        }
        return s + "units=? (stack now " + Num(quantity) + ", its count before not read)";
    case 3: return s + "units=" + Num(quantity) + " (taken out of the stack)";
    default: return s + "qty=" + Num(quantity);
    }
}

/* counts: kKinds lines seen per kind; offMain: lines from a thread other than the main one (counted, not written); capped: lines held
   by the per-box cap */
inline std::string ReportToken(const long long* counts, long long offMain, unsigned long long capped)
{
    std::string s = "boxTrace[";
    for (int k = 0; k < kKinds; ++k) { s += KindName(k); s += ","; }
    s += "offMain,capped]=";
    for (int k = 0; k < kKinds; ++k) { s += Num(counts != 0 ? counts[k] : 0); s += ","; }
    return s + Num(offMain) + "," + Num((long long)capped);
}

}   /* namespace swboxtrace */

#endif

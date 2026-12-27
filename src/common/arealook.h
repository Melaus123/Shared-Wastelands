/* src/common/arealook.h - finding a building by its map area without going through every loaded building.
 *
 * AreaNearKey: whether a loaded map area can hold the piece a key names. A key names the area its rounded position falls in; the piece
 * may stand in a neighbour's list (it stands on the border, or it is inside a house whose own area is the neighbour), so an area counts
 * when it is the key's own or touches it.
 * AreaSpanFirst: the first row of an area in rows sorted by area; the area's rows follow each other from there.
 * AreaBook: which entries belong to which area, so an area's own are found without going through all of them.
 *
 * PURE C++03 (VS2010 v100), header-only. Swept by the offline suite (t1643_area_look). */
#ifndef AREALOOK_H_INCLUDED
#define AREALOOK_H_INCLUDED
#include <set>
#include <utility>
#include <vector>

namespace arealook {

inline int AreaNearKey(int ax, int ay, int kx, int ky)
{
    const int dx = ax - kx, dy = ay - ky;
    return (dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1) ? 1 : 0;
}
inline int AreaBefore(int ax, int ay, int bx, int by) { return (ax != bx) ? (ax < bx ? 1 : 0) : (ay < by ? 1 : 0); }
/* T has sx and sy; `rows` is sorted by AreaBefore. The first row not before (sx, sy), n when every row is before it. */
template <class T> int AreaSpanFirst(const T* rows, int n, int sx, int sy)
{
    int lo = 0, hi = n;
    while (lo < hi)
    {
        const int mid = lo + (hi - lo) / 2;
        if (AreaBefore(rows[mid].sx, rows[mid].sy, sx, sy) != 0) lo = mid + 1; else hi = mid;
    }
    return lo;
}
/* `b` goes from area `from` to area `to`; below 0 = in no area. T() is the smallest T (a null pointer, 0). */
template <class T> struct AreaBook
{
    typedef std::set<std::pair<int, T> > Rows;
    Rows rows;
    void Move(const T& b, int from, int to)
    {
        if (from == to) return;
        if (from >= 0) rows.erase(std::pair<int, T>(from, b));
        if (to >= 0) rows.insert(std::pair<int, T>(to, b));
    }
    void Of(int area, std::vector<T>* out) const
    {
        for (typename Rows::const_iterator it = rows.lower_bound(std::pair<int, T>(area, T())); it != rows.end() && it->first == area; ++it)
            out->push_back(it->second);
    }
};
/* One word more in a list's order-dependent sum (LoadedBuildingsStamp): two lists that differ in one entry, or in the order of two,
   have different sums but for a chance of one in 2^64. */
inline unsigned long long StampAdd(unsigned long long h, unsigned long long v)
{
    h ^= v;
    h *= 0x9E3779B97F4A7C15ull;
    return h ^ (h >> 29);
}

}   /* namespace arealook */
#endif

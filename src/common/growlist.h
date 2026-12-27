/* src/common/growlist.h - a list that is as long as what it has to hold.
 *
 * A static list with a fixed length drops whatever does not fit. This one takes more memory when more is asked of it.
 *
 * GrowRoom keeps the old block when it takes a larger one and never gives it back: a caller further up the stack may still be reading
 * the list through the old address. The old blocks together are smaller than the one in use, because each is at least twice the last.
 *
 * No constructor and no destructor: a static GrowList starts all zero, and a function with __try can use one.
 *
 * AgeRoom is for a table by key whose entries stop counting after a time: it holds every entry that counts, however many, and drops the
 * others when the table has doubled since the last time it did.
 * PURE C++03 (VS2010 v100), header-only. T must be plain memory. Swept by the offline suite (t1643_grow_list). */
#ifndef GROWLIST_H_INCLUDED
#define GROWLIST_H_INCLUDED
#include <cstdlib>
#include <cstring>

namespace growlist {

const int kGrowFirst = 1024;   /* the smallest block taken */

template <class T> struct GrowList
{
    T* at;
    int room;
    operator T*() const { return at; }
};
/* Room for `want` entries, the first `used` kept. 1 = there is room; 0 = no memory was given and the list is as it was. */
template <class T> int GrowRoom(GrowList<T>* l, int used, int want)
{
    if (want <= l->room && l->at != 0) return 1;
    int room = (l->room > kGrowFirst / 2) ? l->room * 2 : kGrowFirst;
    if (room < want) room = want;
    T* const at = (T*)std::malloc((size_t)room * sizeof(T));
    if (at == 0) return 0;
    if (used > 0 && l->at != 0) std::memcpy(at, l->at, (size_t)used * sizeof(T));
    l->at = at;
    l->room = room;
    return 1;
}
/* before an entry is put into `m` (a std::map whose values carry `at`, a tick count): entries older than keepMs dropped once the table holds
   *next of them. *next starts at 0 and is this function's own. An entry keepMs old or younger is never dropped. */
template <class M> void AgeRoom(M& m, size_t* next, unsigned int now, unsigned int keepMs)
{
    if (*next < (size_t)kGrowFirst) *next = (size_t)kGrowFirst;
    if (m.size() < *next) return;
    for (typename M::iterator it = m.begin(); it != m.end(); )
    {
        if ((unsigned int)(now - (unsigned int)it->second.at) > keepMs) m.erase(it++); else ++it;
    }
    *next = m.size() * 2;
}

}   /* namespace growlist */
#endif

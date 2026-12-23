/* src/common/deadcarrier.h - T-1604: A PACK WHOSE CARRIER IS DEAD.
 * The pure part only: no engine memory, no Windows, no globals. The plugin (spawn.cpp DeathParadeCharacters, items.cpp
 * ItBagResolveEntry / ItBagNestFind) and the offline suite (coop-test) compile the same functions. C++03 (VS2010 v100).
 *
 * A character that dies is taken off the game's update list (GameWorld+0x750, the set the owner searches walk) by addToDeathParade
 * (1.0.68 0x7960A0, which calls removeFromUpdateListMain 0x7869A0) and kept on the game's death list (GameWorld+0x708, a hash map
 * from the character's handle to the character; the game world's `deathParade`). The owner search of a move inside
 * a pack asks the update list, then the live boxes, then the death list; a carrier found on the death list becomes the same
 * character entry a living carrier makes, so the take / give / publish roads carry it unchanged.
 */
#ifndef COOP_COMMON_DEADCARRIER_H
#define COOP_COMMON_DEADCARRIER_H

#include <cstddef>

namespace deadcarrier {

enum { kNone = 0, kLive = 1, kBox = 2, kDead = 3 };

static const int kListCap = 4096;                /* the most death-list entries one read copies out */
static const size_t kListImplausible = 20000;   /* a list larger than this is not walked (the bound the update-list walks use) */
static const long long kSayFirst = 5;            /* the first few dead-carrier hits are logged with the carrier's uid */

/* Which set names the pack's carrier: the first, in the search order (update list, live boxes, death list), that holds it. */
inline int OwnerFrom(int onLive, int onBox, int onDead)
{
    if (onLive != 0) return kLive;
    if (onBox != 0) return kBox;
    if (onDead != 0) return kDead;
    return kNone;
}

/* 1 = a hit from this set becomes a character entry (a living or a dead carrier); 0 = a box entry, or no carrier. */
inline int IsCharacterEntry(int where) { return (where == kLive || where == kDead) ? 1 : 0; }

/* 1 = the n-th dead-carrier hit (counted from 1) is logged. */
inline int SayHit(long long n) { return (n >= 1 && n <= kSayFirst) ? 1 : 0; }

/* The death list's characters copied out: every value of `m` that `usable` accepts, in the map's order, up to `cap`; *cut = 1 when
   an accepted value was left out for want of room. -1 = the list's size is implausible (nothing is walked). `Map` is any map whose
   value is the character pointer (the game's boost map in the plugin, a std::map in the suite). */
template <class Map, class Usable>
int CopyValues(const Map& m, Usable usable, typename Map::mapped_type* out, int cap, int* cut)
{
    if (cut != 0) *cut = 0;
    if (out == 0 || cap <= 0) return 0;
    if (m.size() > kListImplausible) return -1;
    int n = 0;
    for (typename Map::const_iterator it = m.begin(); it != m.end(); ++it)
    {
        if (!usable(it->second)) continue;
        if (n >= cap) { if (cut != 0) *cut = 1; break; }
        out[n++] = it->second;
    }
    return n;
}

}   /* namespace deadcarrier */

#endif

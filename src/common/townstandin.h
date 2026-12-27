/* src/common/townstandin.h - a teammate's outpost in a save stays that teammate's when the save is loaded.
 *
 * A save's town record names its owner faction by id ("faction"; "coop-p<n>" for the stand-in of player n). The engine makes every
 * player outpost of the save with this player's faction and then reads its record (TownListLoadStates): the id is looked up in the
 * faction directory, and an id it does not know leaves the town this player's; the record of a player's town saved as not
 * discovered is not read at all. So before that read the stand-in each such record names is made, and the town is given to it:
 *   - at a load, before the read: the record of a town that is not a player's is then read whether discovered or not;
 *   - at an import, after the read: an import reads the records of player towns only.
 * This game's own number is left to the engine. It is not known at the first load after a start, so every coop-p<n> is made then.
 *
 * The engine's clean-up runs right after that read: of two of this player's towns, one inside the other's radius, it removes one,
 * whichever its list names first - so beside an outpost that only names this player as owner a real one could go. A town on the
 * player-town list already is passed over, so every live town of this player's is put there before it (OwnListed).
 *
 * Pure: no engine memory, no Windows (the readers take raw memory: the caller guards faults). C++03.
 */
#pragma once
#include <string>
#include <vector>
#include <cstddef>
#include <cstring>
#include "loadraidstandin.h"

namespace townstandin {

/* a VS2010 std::string in raw memory: 16 bytes of text or a pointer at +0, size +0x10, capacity +0x18. *size = its length; the text,
   or 0 when it reads as none */
inline const char* StrOf(const char* s, std::size_t* size)
{
    typedef unsigned long long U;
    const U n = *(const U*)(s + 0x10), res = *(const U*)(s + 0x18);
    *size = 0;
    if (n > res) return 0;
    const char* t = res >= 16 ? *(const char* const*)s : s;
    if (t == 0) return 0;
    *size = (std::size_t)n;
    return t;
}
/* 1 = the raw string is exactly `want` */
inline int StrIs(const char* s, const char* want)
{
    std::size_t n = 0;
    const char* t = StrOf(s, &n);
    return (t != 0 && n == std::strlen(want) && std::memcmp(t, want, n) == 0) ? 1 : 0;
}
/* the text field `key` of a save record's string fields (GameData+0x138, the table loadraid::EnemyKeysOfMap walks: node +8 hash,
   +0x10 the key, +0x38 the value). 1 = read whole into out; 0 = no such field, empty, or it does not fit. Nothing is added to the
   table. */
inline int FieldOfMap(const char* m, const char* key, char* out, std::size_t cap)
{
    typedef unsigned long long U;
    if (out == 0 || cap == 0) return 0;
    out[0] = 0;
    if (m == 0 || key == 0) return 0;
    const U nb = *(const U*)(m + 0x18), size = *(const U*)(m + 0x20);
    if (size == 0 || nb == 0 || (nb & (nb - 1)) != 0 || nb > (1ull << 24)) return 0;
    const char* const* buckets = *(const char* const* const*)(m + 0x38);
    if (buckets == 0) return 0;
    U seen = 0;
    for (U b = 0; b < nb && seen <= size; ++b)
    {
        const char* link = buckets[b];
        if (link == 0) continue;
        for (const char* node = *(const char* const*)link; node != 0 && seen <= size; node = *(const char* const*)node)
        {
            if ((*(const U*)(node + 8) & (nb - 1)) != b) break;   /* the next bucket's first node */
            ++seen;
            if (StrIs(node + 0x10, key) == 0) continue;
            std::size_t n = 0;
            const char* t = StrOf(node + 0x38, &n);
            if (t == 0 || n == 0 || n >= cap) return 0;
            std::memcpy(out, t, n);
            out[n] = 0;
            return 1;
        }
    }
    return 0;
}

enum Verdict
{
    kLeave = 0,       /* not a stand-in's record, or a town the engine did not make this player's: the engine's own read, untouched */
    kUse = 1,         /* the stand-in stands: the town goes to it */
    kMake = 2,        /* the stand-in is made first, then the town goes to it */
    kOwnNumber = 3    /* this game's own number: left to the engine */
};
/* one town record: sid = its saved owner id; exists = the faction directory knows that id; mySlot = this game's number, -1 unknown;
   madePlayers = the engine made the town with this player's faction. *slotOut = the id's number, or -1 */
inline int Judge(const std::string& sid, bool exists, int mySlot, int madePlayers, int* slotOut)
{
    int slot = -1;
    const int v = loadraid::Judge(sid, exists, mySlot, &slot);
    if (slotOut != 0) *slotOut = slot;
    if (v == loadraid::kNotStandIn || madePlayers == 0) return kLeave;
    if (mySlot >= 0 && slot == mySlot) return kOwnNumber;
    return exists ? kUse : kMake;
}
/* 1 = the town is given to its stand-in before the engine reads its record (a load); 0 = after it (an import) */
inline int GiveBefore(int imported) { return imported == 0 ? 1 : 0; }

/* 1 = a town of this player's that is put on the player-town list before the clean-up: its faction is a player's, and it is not dead
   (a dead one is left to the clean-up) */
inline int OwnListed(int playerFaction, int state, int deadState) { return (playerFaction != 0 && state != deadState) ? 1 : 0; }
struct OwnTown
{
    void* town;
    float x, z, r;   /* its centre and its radius */
    OwnTown() : town(0), x(0.0f), z(0.0f), r(0.0f) {}
};
/* 1 = town i stands inside the radius of another town of the list: the clean-up would remove one of the two */
inline int InsideOther(const std::vector<OwnTown>& t, std::size_t i)
{
    for (std::size_t j = 0; j < t.size(); ++j)
    {
        const float dx = t[j].x - t[i].x, dz = t[j].z - t[i].z;
        if (j != i && t[j].r > 0.0f && dx * dx + dz * dz < t[j].r * t[j].r) return 1;
    }
    return 0;
}

/* a kept outpost takes a town that stands already: 1 = the kept name is written on it. A save holds the name of this player's own
   towns only, so a teammate's comes back under the default name; a town shown for its owner (tracked) carries that road's label */
inline int KeptNameDue(int ownTown, int tracked, const std::string& now, const std::string& kept)
{
    return (ownTown == 0 && tracked == 0 && !kept.empty() && now != kept) ? 1 : 0;
}

} // namespace townstandin

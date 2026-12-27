/* src/common/partorder.h - THE ORDER A BODY'S PARTS TRAVEL IN, the same on every game.
 *
 * The engine keeps a body's parts in a hash table with one part a data record, and lists them sorted by one byte when the body is made
 * (0x64D980 fills MedicalSystem +0x198 / +0x1A0). The chest and the stomach share kind and side, and which of the two stands first
 * differs from body to body, within one game too: two games list one person's parts in different orders. A place in that list
 * therefore says nothing to another game. STATE, HIT and TREAT carry a body's parts in the order made here instead: by kind, then
 * side, then the record's text id (GameData::stringID, the same on every game with the same mods). Every number that names a part to
 * another game, or is kept beside one that does, is a place in THIS order (the wire place).
 *
 * Two parts of one body never compare equal: the engine's table holds one part a record. If two did (no id read), they keep the list's order.
 * A lost, crushed or robotic limb stays in the engine's list, so a body's count is its race's; two games whose counts differ hold different
 * bodies, and no order can match their parts.
 *
 * Pure: no engine memory, no Windows, no allocation - an AI worker may use it. C++03 (VS2010 v100).
 */
#pragma once

#include <cstring>

namespace partorder {

const int kMaxParts = 32;   /* as the STATE, HIT and TREAT buffers */

struct PartKey
{
    int          kind;    /* HealthPartStatus +0x08 */
    int          side;    /* HealthPartStatus +0x20 */
    const char*  id;      /* the record's text id, not ended by a 0; 0 = not read */
    unsigned int idLen;
};

/* below 0: a goes first; above 0: b does; 0: nothing tells them apart */
inline int Compare(const PartKey& a, const PartKey& b)
{
    if (a.kind != b.kind) return a.kind < b.kind ? -1 : 1;
    if (a.side != b.side) return a.side < b.side ? -1 : 1;
    const unsigned int la = a.id != 0 ? a.idLen : 0u, lb = b.id != 0 ? b.idLen : 0u;
    const unsigned int m = la < lb ? la : lb;
    const int c = m > 0u ? std::memcmp(a.id, b.id, m) : 0;
    if (c != 0) return c;
    return la == lb ? 0 : (la < lb ? -1 : 1);
}

/* listAt[w] = the place in the engine's list of the part at wire place w. 1 done, 0 refused (no parts, or more than kMaxParts).
   An insertion sort: a body has 7 parts, so at most 21 compares, nearly all of two numbers - worked out anew for each use, nothing kept. */
inline int Order(const PartKey* key, int n, int* listAt)
{
    if (key == 0 || listAt == 0 || n <= 0 || n > kMaxParts) return 0;
    for (int i = 0; i < n; ++i)
    {
        int w = i;
        while (w > 0 && Compare(key[i], key[listAt[w - 1]]) < 0) { listAt[w] = listAt[w - 1]; --w; }
        listAt[w] = i;
    }
    return 1;
}

}   /* namespace partorder */

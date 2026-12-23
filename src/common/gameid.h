/* src/common/gameid.h - THE ONE LENGTH LIMIT FOR A GAME-DATA ID: an item's own id and its maker's, material's and colour's ids,
 * wherever the mod reads one out of the game, carries one between games or keeps one in a record.
 *
 * The game keeps a game-data id as text of any length (GameData::stringID). The mod carries an id of 1..kGameIdMax characters;
 * an item whose own id is longer is not shared between games (it stays on its own game alone) and one release line names it
 * (LongIdLine), once per id (LongIdFirst). kGameIdMax is 255: all a u8 length carries, and the bound the box record
 * (boxrec.h kBrTextMax) and the parity wire (paritywire.h kParityStrMax) use. A buffer that holds an id is kGameIdMax + 1 bytes
 * with its terminator (items.cpp kSidCap).
 *
 * Position keys keep their own room (poskey.h kSidRoom, groundkey.h kGroundSidRoom): a longer id is hashed there, so a key stays
 * the same text it was.
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for.
 */
#pragma once

#include <cstddef>
#include <cstdio>
#include <string>

namespace gameid {

const unsigned int kGameIdMax = 255u;          /* an id's longest carried form, in characters */
const unsigned int kGameIdHeadChars = 60u;     /* the characters of an over-long id its release line shows */
const unsigned int kLongIdRemembered = 256u;   /* over-long ids remembered as already named; past this many no further line is written */
/* T-1579 T3636: TEST LEVERS ONLY (kitgive, groundtest) - the longest id such a lever's own argument takes. Past kGameIdMax on purpose: a
   lever that makes, drops or finds an item must reach one whose id is over the carried limit, so a run can see the release refusal
   (T3626: kitgive's old 200 kept the 300-character shirt from being made). Never a carried, stored or release limit. */
const unsigned int kLeverIdMax = 4u * kGameIdMax;   /* 1020 */

/* 1 = an id of n characters is carried (1..kGameIdMax) */
inline int IdLenOk(size_t n) { return (n >= 1u && n <= (size_t)kGameIdMax) ? 1 : 0; }

/* 64-bit FNV-1a of n bytes: what LongIdFirst remembers an over-long id by (the id itself is longer than any buffer kept) */
inline unsigned long long IdHash(const char* p, size_t n)
{
    unsigned long long h = 14695981039346656037ULL;
    for (size_t i = 0; i < n; ++i) { h ^= (unsigned long long)(unsigned char)p[i]; h *= 1099511628211ULL; }
    return h;
}

/* 1 = an id of s.size() characters fits a field of `room` bytes with its terminator, whole (a longer one is refused, never cut) */
inline int IdFits(const std::string& s, size_t room) { return s.size() < room ? 1 : 0; }

/* WHICH ID AN OVER-LONG LINE NAMES, and so what happens to the item */
enum { kPartItem = 0, kPartMaker = 1, kPartMaterial = 2, kPartColour = 3, kPartCraft = 4 };

/* THE RELEASE LINE for an id over `limit` characters (kGameIdMax, or a format's own smaller room): `part` which id (kPart*), `road`
   where it was read (may be ""), `head` the id's first characters (up to kGameIdHeadChars shown).
     item:                    "[ITEMS] item id over 255 characters - not shared between games: <head> (road: <road>)"
     maker, material, colour: "[ITEMS] maker id over 255 characters - the item is shared without its maker: <head> (road: <road>)"
     craft:                   "[ITEMS] crafting product id over 64 characters - the bench's craft list is not shared: <head> (road: <road>)" */
inline std::string LongIdLine(int part, unsigned int limit, const char* road, const char* head)
{
    std::string h(head != 0 ? head : "");
    if (h.size() > (size_t)kGameIdHeadChars) h.resize(kGameIdHeadChars);
    char lim[16]; std::sprintf(lim, "%u", limit);
    const char* what = part == kPartMaker ? "maker" : part == kPartMaterial ? "material" : part == kPartColour ? "colour" : 0;
    std::string s;
    if (part == kPartCraft) s = std::string("[ITEMS] crafting product id over ") + lim + " characters - the bench's craft list is not shared: ";
    else if (what != 0) s = std::string("[ITEMS] ") + what + " id over " + lim + " characters - the item is shared without its " + what + ": ";
    else s = std::string("[ITEMS] item id over ") + lim + " characters - not shared between games: ";
    s += h;
    if (road != 0 && road[0] != 0) s += std::string(" (road: ") + road + ")";
    return s;
}

/* THE OVER-LONG IDS ALREADY NAMED. LongIdFirst: 1 = the first time this id's hash is seen (write its line), 0 = seen before, or
   kLongIdRemembered hashes are already kept. Plain data; the caller keeps it under its own lock. */
struct LongIdOnce { unsigned long long seen[kLongIdRemembered]; unsigned int n; };
inline void LongIdOnceClear(LongIdOnce* o) { o->n = 0u; }
inline int LongIdFirst(LongIdOnce* o, unsigned long long h)
{
    for (unsigned int i = 0; i < o->n; ++i) if (o->seen[i] == h) return 0;
    if (o->n >= kLongIdRemembered) return 0;
    o->seen[o->n++] = h;
    return 1;
}

}  /* namespace gameid */

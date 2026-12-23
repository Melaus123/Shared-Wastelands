#pragma once
// THE GAME'S OWN RESTOCK OF A SQUAD (owner decision 2128): when a squad's setup starts with its on-activation mark set to refresh
// (Platoon+0x118 == 1), the game skips the setup's member loader, erases the squad's file entry and builds a whole fresh squad from its
// recipe with RootObjectFactory::createRandomSquad; that fill's leader add calls the member loader, which reads the squad's file INSIDE
// the fill. The game's fresh men are kept: the squad's store record is not swapped into that read (it would put the saved men in and
// the fill would add its own on top), and the saved men the record lists go on the squad's gone list, so the squad's next write lists
// only the fresh men. Only a fill whose squad carries the mark at the fill's entry is a restock (RestockMarked): the game also fills a
// never-filled squad whose loader found nobody, with no mark, and a read inside that fill takes the store's ordinary rules. The wake road
// where the mod loads the record itself skips that load for a squad carrying the mark at its wake (the game's setup restocks it). Pure
// decisions, no engine reads (store.cpp detour_squadFill, detour_loadFromDisk, detour_activate and RestockSkip use them).
#include <cstdint>
#include <set>
#include <vector>

namespace squadrestock {

// THE RESTOCK MARK: the squad's on-activation mark (Platoon+0x118; F2601) as read - its int value, -1 = the read
// faulted. 1 = a restock (kMarkRestock): the fill hook notes that fill in its per-thread slots, and the wake road skips its own load of
// the record. Any other value, or not read: 0 - not a restock (the fill is not noted, the slots stay as they were; the wake loads as before).
enum { kMarkRestock = 1 };
inline int RestockMarked(int mark) { return mark == kMarkRestock ? 1 : 0; }

// A SQUAD FILE READ THE RECORD WOULD BE SWAPPED INTO: kReadRestock when the read runs inside the game's own fill of that same squad on
// this thread - fillPlatoon / fillContainer: the Platoon and the character container (ActivePlatoon) the innermost createRandomSquad on
// this thread is filling with the restock mark (0 / 0: no such fill on this thread); platoon / container: the squad whose file is read. Matched by either one; no
// fill, or a fill of another squad: kReadSwap (the store's ordinary swap rules decide).
enum { kReadSwap = 0, kReadRestock = 1 };
inline int ReadRoad(std::uintptr_t fillPlatoon, std::uintptr_t fillContainer, std::uintptr_t platoon, std::uintptr_t container)
{
    if (fillPlatoon != 0 && platoon != 0 && fillPlatoon == platoon) return kReadRestock;
    if (fillContainer != 0 && container != 0 && fillContainer == container) return kReadRestock;
    return kReadSwap;
}

// THE SAVED MEN A RESTOCK THROWS AWAY: each uid the squad's record lists (listed, 0 and repeats skipped) with no body in this game
// (bodyHere), in the list's order. None when the list did not read (listRead != 1) or another game runs the squad now (otherRuns != 0:
// its men are that game's to keep or lose).
inline std::vector<unsigned int> GoneAtRestock(int listRead, int otherRuns, const std::vector<unsigned int>& listed, const std::set<unsigned int>& bodyHere)
{
    std::vector<unsigned int> out;
    if (listRead != 1 || otherRuns != 0) return out;
    std::set<unsigned int> seen;
    for (size_t i = 0; i < listed.size(); ++i)
    {
        const unsigned int u = listed[i];
        if (u == 0 || bodyHere.count(u) != 0 || !seen.insert(u).second) continue;
        out.push_back(u);
    }
    return out;
}

}  // namespace squadrestock

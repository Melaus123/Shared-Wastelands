#pragma once
/* THE CONTEXT MAP'S SQUAD-ID KEY. The plugin keeps one local squad per other player's announced squad (spawn.cpp g_ctxPlatoons).
   When the squad's id is known its row is filed under

       id|<squad id>|<faction tag>

   where the faction tag is the faction the squad was built under, printed by the caller (its address in hex). The faction is part
   of the key because every game numbers its own squads, so two other players' squads can carry the same id ('Nameless_0'); with
   the id alone they shared one row, and one player's announcement reused or destroyed the other player's squad.
   A faction tag never contains '|', so the squad id is everything between "id|" and the LAST '|' (an id may itself hold a bar).
   PURE: the plugin and the offline suite (src/coop-test) compile this same header. */

#include <string>
#include <map>

namespace coopctx {

inline std::string CtxKeyMake(const std::string& id, const std::string& factionTag)
{
    return "id|" + id + "|" + factionTag;
}

/* The squad id of a key CtxKeyMake composed; "" for any other key (the older senders' template|building|town key, or an
   "id|" key with no faction part). */
inline std::string CtxKeyIdOf(const std::string& key)
{
    if (key.size() < 3 || key.compare(0, 3, "id|") != 0) return std::string();
    const std::string::size_type bar = key.rfind('|');
    if (bar == std::string::npos || bar <= 2) return std::string();
    return key.substr(3, bar - 3);
}

/* THE CONTEXT LIST'S ROWS (spawn.cpp g_ctxPlatoons / g_ctxPlatoonSlot). Every local squad that stands for another game's squad is one row:
   key -> squad, and the slot of the player whose person was put in it (that player leaving retires it, cooppg::PlayerGoneTakesRow). A row
   is entered by one step on both roads that make such a squad - the announcement road (PrepareContextForSpawn) and the copy that follows
   its owner's split (store.cpp CmMove) - and leaves the list by the same roads whatever made it: the squad's destroy (the removeSquad
   detour's ForgetContextPlatoon), the retire (peer gone, runner restarted), the asleep supersede, the world's teardown. */
typedef std::map<std::string, void*> CtxRows;
typedef std::map<std::string, int> CtxSlots;

/* the entry step: the row and its owner slot set */
inline void CtxRowPut(CtxRows* rows, CtxSlots* slots, const std::string& key, void* platoon, int slot)
{
    (*rows)[key] = platoon;
    (*slots)[key] = slot;
}

/* the split-follow's entry of a squad it made under the owner's id. kCtxEnterNew: enter it (CtxRowPut). kCtxEnterRunHere: the man moved
   into it is one this game runs (runsHere: net::IsUidMine, the move's own CopyOwnPerson read - a man this game took over whose squad's
   newest record is another game's write) - a squad this game runs is never another game's, so never on the list. kCtxEnterHas: the
   squad is on the list already (under any key) - never entered twice. kCtxEnterHeld: another squad holds the key - never taken from it.
   kCtxEnterNoKey: no squad id or no squad. */
enum { kCtxEnterRunHere = -3, kCtxEnterNoKey = -2, kCtxEnterHeld = -1, kCtxEnterHas = 0, kCtxEnterNew = 1 };
inline int CtxSplitEnterDecide(const CtxRows& rows, const std::string& key, const void* platoon, int runsHere)
{
    if (runsHere != 0) return kCtxEnterRunHere;
    if (platoon == 0 || CtxKeyIdOf(key).empty()) return kCtxEnterNoKey;
    for (CtxRows::const_iterator it = rows.begin(); it != rows.end(); ++it) if (it->second == platoon) return kCtxEnterHas;
    if (rows.find(key) != rows.end()) return kCtxEnterHeld;
    return kCtxEnterNew;
}

/* the squad `platoon` is freed (or emptied by a hire): every row of it off the list, with its slot. The count of rows taken */
inline int CtxRowsForget(CtxRows* rows, CtxSlots* slots, const void* platoon)
{
    int n = 0;
    for (CtxRows::iterator it = rows->begin(); it != rows->end(); )
    {
        if (it->second == platoon) { slots->erase(it->first); rows->erase(it++); ++n; }
        else ++it;
    }
    return n;
}

/* the key of the row whose squad's ActivePlatoon is `active` ("" = none) - the copy's squad matched against the list
   (spawn.cpp ContextKeyOfCopy). activeOf(squad): its ActivePlatoon, 0 when it does not read */
template <class ActiveOf> inline std::string CtxKeyOfActive(const CtxRows& rows, const void* active, const ActiveOf& activeOf)
{
    if (active == 0) return std::string();
    for (CtxRows::const_iterator it = rows.begin(); it != rows.end(); ++it) if (activeOf(it->second) == active) return it->first;
    return std::string();
}

}   // namespace coopctx

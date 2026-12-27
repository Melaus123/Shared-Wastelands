/* src/common/copytown.h - T-1301 (decision 2255): THE TOWN A COPY OF ANOTHER PLAYER'S CHARACTER STANDS IN.
 *
 * The engine keeps every character's current town in its state record (currentTownLocation +0x88). Its AI's periodic step 0x5A4750 writes
 * it; that step is skipped for a copy whose AI is held, so the guards of this game saw such a copy as standing in no town. Step below is
 * that step's town choice, in its order:
 *   1. the nearest town of the character's own side, when the spot is within 1.25 x its radius - also over the town it has now;
 *   2. the town it has now, kept to 1.5 x the radius, or by a gate of it near the spot (NearPoint); a character with no town asks the
 *      nearest town of any side instead, at 1.0 x;
 *   3. the nearest camp, at the same scale (1.5 x for a character that had a town, else 1.0 x);
 *   4. the town of the building the character is in;
 *   5. none.
 * One thing is added: a town the engine's list no longer holds is never kept and never answered.
 *
 * W answers what the engine is asked: NearestOwn(), Nearest(), NearestCamp(), BuildingTown() (a town or 0), Covers(town, scale),
 * NearPoint(town), Listed(town).
 *
 * Pure: no engine memory, no Windows; the offline suite runs the same choice. C++03 (VS2010 v100).
 */
#pragma once

#include <string>

namespace copytown {

const float kOwnScale = 1.25f;    /* 0x168AA14 */
const float kStayScale = 1.5f;    /* 0x1689D18 */
const float kEnterScale = 1.0f;   /* 0x167B308 */

template <class W> void* Step(W& w, void* now)
{
    void* const cur = (now != 0 && w.Listed(now)) ? now : 0;
    void* const own = w.NearestOwn();
    if (own != 0 && w.Listed(own) && w.Covers(own, kOwnScale)) return own;
    void* const t = cur != 0 ? cur : w.Nearest();
    const float scale = cur != 0 ? kStayScale : kEnterScale;
    if (t != 0 && w.Listed(t) && (w.Covers(t, scale) || w.NearPoint(t))) return t;
    void* const camp = w.NearestCamp();
    if (camp != 0 && w.Listed(camp) && w.Covers(camp, scale)) return camp;
    void* const b = w.BuildingTown();
    return (b != 0 && w.Listed(b)) ? b : 0;
}

/* who writes the field of this copy now */
enum { kEngine = 0, kThisMod = 1 };
/* the engine's own step still runs for a copy whose AI is not held, and its knocked-out update (0x50BD30, which ends in the same step)
 * for one that is carried, unconscious or dead (0x5CF620) */
inline int Writer(int aiHeld, int carried, int unconscious, int dead)
{
    return (aiHeld != 0 && carried == 0 && unconscious == 0 && dead == 0) ? kThisMod : kEngine;
}

inline std::string TownWords(const std::string& town) { return town.empty() ? std::string("none") : "'" + town + "'"; }
/* the one line of a change */
inline std::string Line(const std::string& uid, const std::string& name, const std::string& from, const std::string& to)
{
    return "[COPYTOWN] uid=" + uid + " '" + name + "' " + TownWords(from) + " -> " + TownWords(to);
}

}   /* namespace copytown */

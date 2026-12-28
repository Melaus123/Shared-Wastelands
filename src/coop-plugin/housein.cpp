/* housein.cpp - why a character sent into a house stops outside it: the reads round common/housein.h, and its two lines.

   THE COST. Nothing runs for a character with no Move order into a house. A walk into one costs one building search when the order is
   given and a few plain reads a look. The walking map is read only when the walk is judged: the indoor pieces round the house and the
   outdoor pieces of its area once, then at most two walks of 4096 faces. A walk judged while the character and the house are at the line
   limit is counted and nothing is read. */
#include <windows.h>
#include <stdio.h>
#include <string>
#include "housein.h"
#include "coop_log.h"
#include "wayout.h"         /* WayOutHouseRead, WayOutStandsInside */
#include "doors.h"          /* DoorsOfHouse */
#include "build.h"          /* BdHouseAt */
#include "items.h"          /* ObjectPositionKey, BuildingOwnerClass */
#include "store.h"          /* EngineWritesBlocked, StoreWorldGenNow */
#include "zones.h"          /* MyMapLoadedSinceTS */
#include "team.h"           /* TeamSameAnyThread */
#include "playerfaction.h"  /* MySlotForWire */
#include "../common/boxowner.h"

namespace coop {
namespace {
struct Row
{
    unsigned int uid, usedAt, owedAt;
    housein::Walk w;
    std::string key, name;            /* the walk's house */
    std::string owedKey, owedName;    /* the house of its last stopped line, "" = none, or it got in since */
    Row() : uid(0), usedAt(0), owedAt(0) { housein::WalkClear(&w); }
};
const int kRows = 64;
Row g_rows[kRows];
housein::Cap g_cap;                   /* zero at the start, for the whole run of the game */
housein::Counts g_n;
long g_world = -1;

Row* RowOf(unsigned int uid, bool make, unsigned int now)
{
    int old = 0;
    for (int i = 0; i < kRows; ++i)
    {
        if (g_rows[i].uid == uid) return &g_rows[i];
        if (g_rows[i].uid == 0) { if (g_rows[old].uid != 0) old = i; }
        else if (g_rows[old].uid != 0 && now - g_rows[i].usedAt > now - g_rows[old].usedAt) old = i;
    }
    if (!make) return 0;
    g_rows[old] = Row();
    g_rows[old].uid = uid;
    return &g_rows[old];
}
std::string ClockNow()
{
    SYSTEMTIME t;
    char b[16];
    ::GetLocalTime(&t);
    _snprintf_s(b, sizeof b, _TRUNCATE, "%02d:%02d:%02d", (int)t.wHour, (int)t.wMinute, (int)t.wSecond);
    return b;
}
std::string OwnerWord(void* b)
{
    int slot = -1;
    const int k = BuildingOwnerClass(b, &slot);
    if (k == coopown::kOwnMe) return "this-player";
    if (k == coopown::kOwnNone) return "world";
    if (k != coopown::kOwnPeer) return k == coopown::kOwnShared ? "a-player" : "?";
    return (slot >= 0 && TeamSameAnyThread(MySlotForWire(), slot) ? "teammate-slot" : "other-player-slot") + housein::Int(slot);
}
int AreaSeconds(const float* at)
{
    LARGE_INTEGER f, c;
    const double since = MyMapLoadedSinceTS(SectorOf(at[0], at[2]));
    if (!(since > 0.0) || !::QueryPerformanceFrequency(&f) || f.QuadPart == 0 || !::QueryPerformanceCounter(&c)) return -1;
    const double s = (double)c.QuadPart / (double)f.QuadPart - since;
    return s >= 0.0 && s < 1.0e9 ? (int)s : -1;
}
bool KeyIs(void* building, const std::string& key)
{
    char k[160];
    k[0] = 0;
    return building != 0 && !key.empty() && ObjectPositionKey(building, k, (int)sizeof k, "", 3, 1) != 0 && key == k;
}
/* the engine names this house as the place the character is in, and the walking map does not have it on open ground: near the goal it
   is taken as inside whatever it stands on */
int IsIn(void* character, void* building, const std::string& key, const float* pos, const float* goal)
{
    if (!KeyIs(building, key)) return 0;
    if (goal != 0 && housein::Away3(pos, goal) <= housein::kSureOff) return 1;
    return WayOutStandsInside(character) != 0 ? 1 : 0;
}
void Judge(Row* r, int how, void* character, const housein::Look& l, void* building, int whereRead, int pathFailed)
{
    ++g_n.stopped;
    if (housein::CapWould(g_cap, r->uid, r->key.c_str(), l.now) == 0) { ++g_n.capped; return; }
    void* house = 0;
    housein::Walk& w = r->w;
    std::string name, key;
    if (BdHouseAt(w.goal[0], w.goal[1], w.goal[2], &house, w.box, &name, &key) != 1 || key != r->key) { ++g_n.unread; return; }   /* unloaded since */
    housein::MapRead m;
    WayOutHouseRead(character, w.goal, w.box, &m);
    if (m.asked != 0 && housein::MapSettled(m) == 0 && housein::Again(&w, how) != 0) { --g_n.stopped; return; }
    housein::Doors d;
    DoorsOfHouse(house, &d);
    const int worth = housein::WorthLine(how, w, l.pos, m, d, pathFailed);
    if (worth == housein::kNotInside) { ++g_n.notInside; return; }
    if (worth == housein::kCalledOff) { ++g_n.calledOff; return; }
    if (worth != housein::kWrite) return;
    housein::Facts f;
    f.key = key; f.name = name; f.owner = OwnerWord(house); f.clock = ClockNow();
    BdHouseInsideRead(house, &f.insideSet, &f.insideLoaded);
    f.areaSec = AreaSeconds(w.goal);
    f.mark = whereRead == 0 ? -1 : (building == 0 ? 0 : (KeyIs(building, key) ? 1 : 2));
    f.pathFailed = pathFailed;
    housein::CapTake(&g_cap, r->uid, key.c_str(), l.now);
    ++g_n.lines;
    if (strcmp(housein::WhyOf(m, d), "locked") == 0) ++g_n.locked;
    DebugLog(housein::StopLine(r->uid, how, w, l.pos, f, d, m, g_cap.lines));
    r->owedKey = key; r->owedName = name; r->owedAt = l.now;
}
}   /* namespace */

void HouseInLook(unsigned int uid, void* character, housein::Look* l, void* building, int whereRead, int pathFailed)
{
    if (uid == 0 || character == 0 || EngineWritesBlocked()) return;
    if (g_world != StoreWorldGenNow()) { g_world = StoreWorldGenNow(); for (int i = 0; i < kRows; ++i) g_rows[i] = Row(); }
    Row* r = RowOf(uid, l->order == housein::kOrderMove, l->now);
    if (r == 0) return;
    r->usedAt = l->now;
    l->in = r->w.house != 0 ? IsIn(character, building, r->key, l->pos, r->w.goal) : 0;
    if (!r->owedKey.empty() && IsIn(character, building, r->owedKey, l->pos, 0) != 0)
    {
        ++g_n.later;
        if (housein::CapTakeIn(&g_cap) != 0) DebugLog(housein::InLine(uid, r->owedName, r->owedKey, l->now - r->owedAt, ClockNow(), g_cap.lines));
        r->owedKey.clear();
    }
    const int e = housein::Step(&r->w, *l);
    if (e == housein::kNewOrder)
    {
        void* house = 0;
        if (BdHouseAt(l->goal[0], l->goal[1], l->goal[2], &house, r->w.box, &r->name, &r->key) != 1 || r->key.empty()) return;
        if (IsIn(character, building, r->key, l->pos, 0) != 0) return;   /* a walk inside the house */
        r->w.house = 1;
        ++g_n.orders;
    }
    else if (e == housein::kGotIn) ++g_n.gotIn;
    else if (e == housein::kEnded || e == housein::kWaits) Judge(r, e, character, *l, building, whereRead, pathFailed);
}
std::string HouseInCounts() { return housein::CountsText(g_n); }
}   /* namespace coop */

#pragma once
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include "wayout.h"
/* housein.h - WHY A CHARACTER SENT INTO A HOUSE STOPS OUTSIDE IT, pure so the offline suite runs it: when such an order is judged
   (Step), whether it is worth a line (WorthLine), what the reading says (WhyOf), the limits (CapTake) and the lines themselves. The
   engine reads are in coop-plugin/housein.cpp and wayout.cpp. LOG ONLY: nothing is moved, ordered or repaired.

   THE EVENT. The first entry of a character's order list is its running order. A Move order whose goal lies in a house's box starts a
   walk; the walk is judged kEndMs after the order has gone from the list, or when the character has stood still with the order standing
   (kStillNearMs at the house, kStillFarMs anywhere else). An order taken over by another one is never judged, nor is that of a
   character that is down, held, carried or in a fight. Time the game stands still does not count. */

namespace housein {

const int kMoveTask = 29;                    /* the game's own 'Move order' */
const float kSameGoal = 2.0f;                /* an ordered place within this of the walk's own is the same order */
const float kStoodMax = 3.0f;                /* moved less than this = stood still */
const float kNearHouse = 60.0f;              /* this near the house's box = at the house */
const float kThere = 8.0f, kThereUp = 25.0f; /* this near the goal = there */
const float kSureOff = 25.0f;                /* with no walking-map floor under the goal, only a character farther than this from it is told */
const unsigned int kEndMs = 1000, kStillNearMs = 4000, kStillFarMs = 15000, kLookMaxMs = 1000;
const int kTries = 5;                        /* a map that is being changed is read again this often, kEndMs apart */
const unsigned int kLineEveryMs = 60000;     /* one line per character and house */
const int kLinesMax = 40;                    /* lines in one run of the game */

/* the order list as one look finds it: kOrderOther = another order comes first; kOrderUnread = nothing is concluded from this look */
enum { kOrderUnread = -1, kOrderNone = 0, kOrderMove = 1, kOrderOther = 2 };
struct Look
{
    unsigned int now;        /* ms */
    int order;
    float goal[3], pos[3];
    int stopped;             /* 1 = the game stands still (paused) */
    int unfit;               /* 1 = down, held, carried, in a fight, or unread */
    int in;                  /* 1 = inside the walk's house */
    int landed;              /* 1 = the engine's route has landed and ends at `end` */
    float end[3];
};
struct Walk
{
    int on;                  /* 1 = a Move order is followed */
    int house;               /* 1 = its goal lies in a house and it is still to be judged */
    int over;                /* 1 = the order has gone from the list; `at` is where the character was then */
    int tries;
    unsigned int since, lookAt, still, gone;
    float goal[3], from[3], at[3], box[6];
    int endHave;
    float end[3];
    int oldEnd;              /* 1 = the route found landed when the order came is still the one that lands: another order's */
    float was[3];
};
inline void WalkClear(Walk* w) { memset(w, 0, sizeof *w); }
inline float Away3(const float* a, const float* b)
{
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return sqrtf(x * x + y * y + z * z);
}
inline float AwayFlat(const float* a, const float* b)
{
    const float x = a[0] - b[0], z = a[2] - b[2];
    return sqrtf(x * x + z * z);
}
/* how far a place is from the box (middle, half size) on the ground; 0 = over it */
inline float BoxAway(const float* box, const float* p)
{
    const float dx = fabsf(p[0] - box[0]) - box[3], dz = fabsf(p[2] - box[2]) - box[5];
    const float x = dx > 0.0f ? dx : 0.0f, z = dz > 0.0f ? dz : 0.0f;
    return sqrtf(x * x + z * z);
}
/* kNewOrder: the caller looks for the house at w->goal and sets w->house and w->box. kEnded / kWaits: the caller judges the walk now;
   it is over with that, unless the caller asks for another look (Again). kGotIn: it reached the house. */
enum { kNothing = 0, kNewOrder, kEnded, kWaits, kGotIn };
inline const char* HowWord(int how) { return how == kEnded ? "order-over" : (how == kWaits ? "stands-with-order" : "?"); }
inline int Step(Walk* w, const Look& l)
{
    unsigned int dt = w->on != 0 ? l.now - w->lookAt : 0u;
    if (dt > kLookMaxMs) dt = kLookMaxMs;    /* looks far apart, or a stalled frame, count as one long look */
    if (l.stopped != 0) dt = 0;
    w->lookAt = l.now;
    if (l.order == kOrderUnread) return kNothing;
    if (l.order == kOrderMove && (w->on == 0 || w->over != 0 || Away3(l.goal, w->goal) > kSameGoal))
    {
        WalkClear(w);
        w->on = 1; w->since = w->lookAt = l.now;
        for (int i = 0; i < 3; ++i) { w->goal[i] = l.goal[i]; w->from[i] = w->at[i] = l.pos[i]; w->was[i] = l.end[i]; }
        w->oldEnd = l.landed;
        return kNewOrder;
    }
    if (l.order == kOrderOther) { w->on = 0; w->house = 0; }
    if (w->on == 0) return kNothing;
    if (w->house == 0) { if (l.order == kOrderNone) w->on = 0; return kNothing; }
    if (l.in != 0) { w->house = 0; return kGotIn; }
    if (l.unfit != 0) { w->house = 0; return kNothing; }
    if (l.landed == 0 || Away3(l.end, w->was) > 1.0f) w->oldEnd = 0;
    if (l.landed != 0 && w->oldEnd == 0) { w->endHave = 1; for (int i = 0; i < 3; ++i) w->end[i] = l.end[i]; }
    if (l.order == kOrderNone)
    {
        if (w->over == 0) { w->over = 1; w->gone = 0; for (int i = 0; i < 3; ++i) w->at[i] = l.pos[i]; return kNothing; }
        w->gone += dt;
        if (w->gone < kEndMs) return kNothing;
        w->house = 0;
        return kEnded;
    }
    if (Away3(l.pos, w->at) > kStoodMax) { w->still = 0; for (int i = 0; i < 3; ++i) w->at[i] = l.pos[i]; return kNothing; }
    w->still += dt;
    if (w->still < (BoxAway(w->box, l.pos) <= kNearHouse ? kStillNearMs : kStillFarMs)) return kNothing;
    w->house = 0;
    return kWaits;
}
/* the judge's reading fell into a change of the walking map: 1 = the same walk is judged again a little later */
inline int Again(Walk* w, int how)
{
    if (w->tries >= kTries) return 0;
    ++w->tries;
    w->on = 1; w->house = 1;
    if (how == kEnded) w->gone = 0;
    else w->still -= w->still < kEndMs ? w->still : kEndMs;
    return 1;
}

/* ---- THE WALKING MAP AS THE JUDGE READS IT (wayout.cpp WayOutHouseRead) ----
   The house's own piece of the map is the indoor piece whose faces lie in the house's box. joined: from the house's face at the goal
   over the faces' own links, doors and all, open ground outside is reached; passable: also without entering a face marked shut.
   1 yes, 0 no, -1 cannot tell. route: the engine's own route test between that face and the character, which passes shut doors. */
enum { kGoalNone = 0, kGoalHouse = 1, kGoalOutdoors = 2 };
struct MapRead
{
    int asked;               /* 0 = no map, or its calls are off: nothing below was read */
    int rest;                /* wayout::kYes at rest, kRebuilding, kBusy */
    int whole;               /* 1 = the same map before and after the reading, never held */
    int ownStands;           /* 1 = the character stands on a face: ownId its piece, ownMark the mark */
    unsigned int ownId;
    int ownMark;
    unsigned int houseId;    /* 0 = the house has no piece in the map */
    int houseFaces;
    int goalOn;              /* kGoal*: what lies at the goal */
    int goalMark;            /* the mark of the house's face there (goalOn kGoalHouse) */
    int joined, passable;
    int route;               /* wayout::kYes, kNo, kBusy, kUnasked */
    int doorOpen, doorShut;  /* faces in and round the house marked as an open (4) and as a shut (5) door */
};
inline void MapClear(MapRead* m)
{
    memset(m, 0, sizeof *m);
    m->rest = wayout::kBusy; m->ownMark = m->goalMark = wayout::kMarkUnread; m->joined = m->passable = -1; m->route = wayout::kUnasked;
}
inline int MapSettled(const MapRead& m) { return (m.asked != 0 && m.rest == wayout::kYes && m.whole != 0) ? 1 : 0; }

/* a face's height over (x, z), on the plane of its corners; 0 = it stands on edge */
inline int FaceHeight(const wayout::Face& f, float x, float z, float* y)
{
    float n[3] = { 0.0f, 0.0f, 0.0f };
    for (int i = 1; i + 1 < f.corners; ++i)
    {
        float u[3], v[3];
        for (int k = 0; k < 3; ++k) { u[k] = f.corner[i].p[k] - f.corner[0].p[k]; v[k] = f.corner[i + 1].p[k] - f.corner[0].p[k]; }
        n[0] += u[1] * v[2] - u[2] * v[1]; n[1] += u[2] * v[0] - u[0] * v[2]; n[2] += u[0] * v[1] - u[1] * v[0];
    }
    if (fabsf(n[1]) < 0.01f) return 0;
    *y = f.corner[0].p[1] - (n[0] * (x - f.corner[0].p[0]) + n[2] * (z - f.corner[0].p[2])) / n[1];
    return 1;
}
/* how a face lies to the goal: 1 = the goal is on it (this near on the ground, this near in height); *score = the smaller the nearer */
const float kOnFlat = 15.0f, kOnUp = 30.0f;
inline int FaceUnderGoal(const wayout::Face& f, const wayout::Spot& goal, float flatMax, float* score)
{
    float y = 0.0f;
    const float away = wayout::FaceAway(f, goal);
    *score = 1.0e9f;
    if (f.corners < 3) return 0;
    if (away > 0.0f) { wayout::Spot mid; if (wayout::FaceMiddle(f, &mid) == 0) return 0; y = mid.p[1]; }
    else if (FaceHeight(f, goal.p[0], goal.p[2], &y) == 0) return 0;
    const float up = fabsf(y - goal.p[1]);
    *score = away + up;
    return (away <= flatMax && up <= kOnUp) ? 1 : 0;
}
/* 1 = this indoor piece is the house's: most of its readable faces have their middle in the house's box */
inline int PieceIsHouse(int in, int read) { return (in > 0 && in * 2 > read) ? 1 : 0; }
inline int InBox(const float* box, const wayout::Spot& s, float pad)
{
    for (int k = 0; k < 3; ++k) if (!(fabsf(s.p[k] - box[k]) <= box[3 + k] + pad)) return 0;
    return 1;
}

/* the house's doors as they stand on this screen; kept = shut, and this game's player may not open it (Owner only) */
struct Doors { int n, open, shut, locked, kept; };
inline const char* DoorWord(const Doors& d)
{
    if (d.n == 0) return "none";
    if (d.open > 0) return "open";
    if (d.locked > 0) return "locked";
    if (d.kept > 0) return "kept-shut";
    return "shut";
}
/* THE REASON, as far as the reading shows it. A lock is only a mark on the door's faces: a house that has no inside map, or whose inside
   is joined to nothing, is said first, or a lock would hide it */
inline const char* WhyOf(const MapRead& m, const Doors& d)
{
    if (MapSettled(m) != 0 && m.houseId == 0) return "no-inside-map";
    if (MapSettled(m) != 0 && m.joined == 0) return "not-joined";
    if (d.open == 0 && d.locked > 0) return "locked";
    if (d.open == 0 && d.kept > 0) return "kept-shut";
    if (m.asked == 0) return "map-unread";
    if (MapSettled(m) == 0) return "map-changing";
    if (m.joined == 1 && m.passable == 0) return "door-marked-shut";
    if (m.joined == 1 && m.passable == 1) return "way-open";
    return "cannot-tell";
}
/* is it a line? kIsThere = it reached the place, or stands on the house's own floor; kNotInside = the ordered place is open ground
   beside the house; kCalledOff = the way is open, the last route did not fail, and the order ended on the way, away from the house: as
   when the player stops the character */
enum { kWrite = 0, kIsThere, kNotInside, kCalledOff };
inline int WorthLine(int how, const Walk& w, const float* at, const MapRead& m, const Doors& d, int pathFailed)
{
    const float* const goal = w.goal;
    if (MapSettled(m) != 0 && m.ownStands != 0 && m.houseId != 0 && m.ownId == m.houseId) return kIsThere;
    if (AwayFlat(goal, at) <= kThere && fabsf(goal[1] - at[1]) <= kThereUp) return kIsThere;
    if (m.goalOn == kGoalOutdoors) return kNotInside;
    if (m.goalOn == kGoalNone && Away3(goal, at) <= kSureOff) return kNotInside;
    if (how == kEnded && pathFailed != 1 && Away3(w.from, at) > kStoodMax && BoxAway(w.box, at) > kNearHouse && strcmp(WhyOf(m, d), "way-open") == 0) return kCalledOff;
    return kWrite;
}

/* the limits: one stopped line per character and house in kLineEveryMs, kLinesMax lines in all (a got-in line counts there too) */
struct CapRow { unsigned int uid, house, at; int used; };
struct Cap { int lines; int next; CapRow row[64]; };
inline unsigned int KeyHash(const char* s) { unsigned int h = 2166136261u; for (; *s != 0; ++s) h = (h ^ (unsigned char)*s) * 16777619u; return h; }
inline int CapRowOf(const Cap& c, unsigned int uid, unsigned int house)
{
    for (int i = 0; i < 64; ++i) if (c.row[i].used != 0 && c.row[i].uid == uid && c.row[i].house == house) return i;
    return -1;
}
/* 1 = a line may be written now; nothing is taken */
inline int CapWould(const Cap& c, unsigned int uid, const char* houseKey, unsigned int now)
{
    const int at = CapRowOf(c, uid, KeyHash(houseKey));
    return (c.lines < kLinesMax && (at < 0 || now - c.row[at].at >= kLineEveryMs)) ? 1 : 0;
}
inline int CapTake(Cap* c, unsigned int uid, const char* houseKey, unsigned int now)
{
    if (CapWould(*c, uid, houseKey, now) == 0) return 0;
    const unsigned int house = KeyHash(houseKey);
    int at = CapRowOf(*c, uid, house);
    if (at < 0) { at = c->next; c->next = (c->next + 1) % 64; }
    c->row[at].used = 1; c->row[at].uid = uid; c->row[at].house = house; c->row[at].at = now;
    ++c->lines;
    return 1;
}
inline int CapTakeIn(Cap* c) { if (c->lines >= kLinesMax) return 0; ++c->lines; return 1; }

/* what the judge knows of the house and of the character's walk */
struct Facts
{
    std::string key, name, owner, clock;
    int insideSet, insideLoaded;     /* the house has an inside / its parts are made; -1 unread */
    int areaSec;                     /* seconds since this game holds the house's area as loaded, -1 = not known */
    int mark;                        /* the engine's 'is inside' mark: 1 this house, 2 another building, 0 none, -1 unread */
    int pathFailed;                  /* the engine's 'last route failed', -1 unread */
    Facts() : insideSet(-1), insideLoaded(-1), areaSec(-1), mark(-1), pathFailed(-1) {}
};
inline std::string Num(const char* f, double v) { char t[48]; _snprintf(t, sizeof t - 1, f, v); t[sizeof t - 1] = 0; return t; }
inline std::string Int(int v) { return Num("%.0f", (double)v); }
inline std::string Hex(unsigned int v) { char t[16]; _snprintf(t, sizeof t - 1, "%x", v); t[sizeof t - 1] = 0; return t; }
inline std::string Place(const float* p) { return "(" + Num("%.1f", p[0]) + "," + Num("%.1f", p[1]) + "," + Num("%.1f", p[2]) + ")"; }
inline std::string Tell(int v) { return v == 1 ? "yes" : (v == 0 ? "NO" : "?"); }
inline std::string MarkText(int m) { return m == wayout::kMarkUnread ? std::string("?") : Int(m); }
inline std::string MapText(const MapRead& m)
{
    if (m.asked == 0) return "map unread";
    std::string s = std::string("map=") + (m.rest == wayout::kYes ? (m.whole != 0 ? "at-rest" : "CHANGED-WHILE-READ") : (m.rest == wayout::kRebuilding ? "REBUILDING" : "BUSY"));
    if (MapSettled(m) == 0) return s;   /* what was read during a change is not to be trusted */
    s += m.houseId != 0 ? " houseMap=" + Hex(m.houseId) + " faces=" + Int(m.houseFaces) : std::string(" houseMap=NONE");
    s += std::string(" goalOn=") + (m.goalOn == kGoalHouse ? "house" : (m.goalOn == kGoalOutdoors ? "open-ground" : "NOTHING"));
    if (m.goalOn == kGoalHouse) s += " goalMark=" + MarkText(m.goalMark);
    s += m.ownStands != 0 ? " standsOn=" + Hex(m.ownId) + " standMark=" + MarkText(m.ownMark) : std::string(" standsOn=nothing");
    s += " joined=" + Tell(m.joined) + " passable=" + Tell(m.passable) + " route=" + wayout::AnswerWord(m.route);
    s += " doorFaces[open4,shut5]=" + Int(m.doorOpen) + "," + Int(m.doorShut);
    return s;
}
inline std::string StopLine(unsigned int uid, int how, const Walk& w, const float* at, const Facts& f, const Doors& d, const MapRead& m, int line)
{
    std::string s = "[HOUSEIN] stopped outside uid=" + Num("%.0f", (double)uid) + " why=" + WhyOf(m, d) + " how=" + HowWord(how);
    s += " house='" + f.name + "' key=" + f.key + " owner=" + f.owner;
    s += " goal=" + Place(w.goal) + " stopped=" + Place(at) + " off=" + Num("%.1f", AwayFlat(w.goal, at)) + " up=" + Num("%.1f", w.goal[1] - at[1]) + " fromHouse=" + Num("%.1f", BoxAway(w.box, at))
         + " walked=" + Num("%.1f", AwayFlat(w.from, at));
    s += " areaLoaded=" + (f.areaSec >= 0 ? Int(f.areaSec) + "s" : std::string("?"));
    s += " | inside=" + (f.insideSet == 0 ? std::string("NONE") : (f.insideLoaded == 1 ? std::string("loaded") : (f.insideLoaded == 0 ? std::string("not-loaded") : std::string("?"))));
    s += std::string(" countedInside=") + (f.mark == 1 ? "THIS-HOUSE" : (f.mark == 2 ? "another" : (f.mark == 0 ? "no" : "?")));
    s += std::string(" door=") + DoorWord(d) + " doors[n,open,shut,locked,keptShut]=" + Int(d.n) + "," + Int(d.open) + "," + Int(d.shut) + "," + Int(d.locked) + "," + Int(d.kept);
    s += " | " + MapText(m);
    s += " | routeEnd=" + (w.endHave != 0 ? Place(w.end) + " short=" + Num("%.1f", Away3(w.goal, w.end)) : std::string("none"));
    s += " pathFailed=" + Tell(f.pathFailed) + " clock=" + f.clock + " line=" + Int(line) + "/" + Int(kLinesMax);
    return s;
}
inline std::string InLine(unsigned int uid, const std::string& name, const std::string& key, unsigned int afterMs, const std::string& clock, int line)
{
    return "[HOUSEIN] got in later uid=" + Num("%.0f", (double)uid) + " house='" + name + "' key=" + key + " after=" + Num("%.1f", (double)afterMs / 1000.0) + "s clock=" + clock
           + " line=" + Int(line) + "/" + Int(kLinesMax);
}
/* the counts, for the REPORT line and the report's own text */
struct Counts { long long orders, gotIn, stopped, lines, capped, locked, later, notInside, calledOff, unread; };
inline std::string CountsText(const Counts& c)
{
    const long long v[10] = { c.orders, c.gotIn, c.stopped, c.lines, c.capped, c.locked, c.later, c.notInside, c.calledOff, c.unread };
    std::string s = "houseIn[orders,gotIn,stopped,lines,capped,locked,gotInLater,notInside,calledOff,unread]=";
    for (int i = 0; i < 10; ++i) s += (i == 0 ? "" : ",") + Num("%.0f", (double)v[i]);
    return s;
}

}   /* namespace housein */

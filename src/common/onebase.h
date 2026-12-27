#pragma once
/* onebase.h - T-1724: ONE BASE, ONE OUTPOST FOR A FACTION. Pure rules, shared by the world server (store_main.cpp), the game
   (build.cpp, towngen.cpp) and the offline suite.
   A team plays as one faction, but each player's game founds its own outposts, so two teammates who build next to each other get two
   outposts on one spot. The engine joins only one player's own overlapping outposts (its test 0x54C5F0: the ground distance of two
   centres under the sum of their radii). Here the outposts of DIFFERENT players of ONE team that overlap by that test become one:
     - one of them stays; every other one's row is MARKED: `into` (townkeep.h TownRow, baseshow.h ShowRow) names the outpost that
       stays - always the final one, never a chain. 0 = the row stands for itself.
     - A MARKED OUTPOST IS AN ALIAS. No piece record is rewritten: a record that names X still names X, and every place that turns an
       outpost id into a town asks for the RESOLVED id (Resolve). A building keeps its owner. Leaving the team is only the mark
       cleared: the pieces' records still name the outpost they were in.
     - WHO STAYS: a group that has a mark keeps the outpost its marks name; else the outpost most live pieces of any player name
       (townkeep::OutpostPieces::CountAll); a tie: the lower id.
     - THREE IN A ROW join through the middle one. Two outposts of ONE player are never compared (the engine's own business), and are
       in one group only through a teammate's outpost: with no teammate's outpost left in it, such a mark goes.
     - A MARK ENDS only when the two owners are in one team no longer, or the outpost it names has no row any more, or (two outposts
       of one player) no teammate's outpost is left in the group. Never because of distance, size or counts.
     - THE ONE THAT STAYS CHANGES when its owner's game no longer has it and no live piece of its owner names it (the row is kept by
       other players' pieces only, so no game would ever found it again): another outpost of the group that can stand takes its place
       (CanStand), and it is marked like the others. With none that can, everything stays as it was.
     - While the teams could not be read (teams.txt or slots.txt) the marks are carried as they are.
     - A row with id 0 takes no part.
   The world server runs MarkStep after every SAY that changed its file, at every team change and at its start; its row of a marked
   outpost is kept while any player's live piece names it (townkeep.h LostWhileLinked) and is never sent back to its owner
   (SayBackStep) until the mark ends (BackAfterMark). */
#include <string>
#include <vector>
#include <map>
#include <set>
#include "townkeep.h"
#include "piecerec.h"    /* the own-piece check's steps (kOe*, kOo*) */
#include "buildnear.h"   /* the placement's keep range (TownKept) */

namespace onebase {

/* the ground distance of two rows' centres, squared */
template <class A, class B> inline double Dist2(const A& a, const B& b)
{
    const double dx = (double)a.pos[0] - (double)b.pos[0], dz = (double)a.pos[2] - (double)b.pos[2];
    return dx * dx + dz * dz;
}
/* 1 = the two outposts overlap: the ground distance of their centres is UNDER the sum of their radii (engine 0x54C5F0); a radius not
   said counts as townkeep::kOneBaseUnsaid */
template <class A, class B> inline int Overlap(const A& a, const B& b)
{
    const double r = (double)townkeep::OneBaseRadius(a.radius) + (double)townkeep::OneBaseRadius(b.radius);
    return Dist2(a, b) < r * r ? 1 : 0;
}
/* the outpost id a record's outpost id stands for among the held rows: the mark's when a row of that id is marked, else itself */
template <class Row> inline unsigned Resolve(const std::vector<Row>& rows, unsigned id)
{
    if (id == 0) return 0;
    for (size_t i = 0; i < rows.size(); ++i) if (rows[i].id == id && rows[i].into != 0) return rows[i].into;
    return id;
}
/* the same, from the marks alone (id -> the outpost it stands in for): what a game holds of its SHOW rows */
typedef std::map<unsigned, unsigned> Marks;
template <class Row> inline void MarksOf(const std::vector<Row>& rows, Marks* m)
{
    m->clear();
    for (size_t i = 0; i < rows.size(); ++i) if (rows[i].id != 0 && rows[i].into != 0 && rows[i].into != rows[i].id) (*m)[rows[i].id] = rows[i].into;
}
inline unsigned Resolve(const Marks& m, unsigned id)
{
    const Marks::const_iterator it = m.find(id);
    return it == m.end() ? id : it->second;
}

/* slot -> the team its profile is in (any number, the same for teammates); a slot with no team is not in it */
typedef std::map<int, int> Teams;
inline int SameTeam(const Teams& t, int a, int b)
{
    if (a == b) return 1;
    const Teams::const_iterator x = t.find(a), y = t.find(b);
    return x != t.end() && y != t.end() && x->second == y->second ? 1 : 0;
}

const int kSet = 1, kClearTeam = 2, kClearGone = 3, kClearAlone = 4, kClearStays = 5;
inline const char* ClearText(int what)
{
    return what == kClearTeam ? "its player and that outpost's are in one team no longer" : what == kClearGone ? "that outpost is gone"
         : what == kClearStays ? "whose player's game no longer has it and has no piece in it - this one stays in its place"
         : "no teammate's outpost joins the two any more";
}
/* one mark set (what kSet: `into` the new one, `was` the old one or 0) or cleared (kClear*: `into` 0, `was` the old one). other* are
   of the outpost named - for a cleared mark with its row gone, otherOwner is -1 */
struct Change
{
    int what;
    unsigned id, into, was;
    int owner, otherOwner, pieces, otherPieces;
    double dist;
    float radius, otherRadius;
    Change() : what(0), id(0), into(0), was(0), owner(-1), otherOwner(-1), pieces(0), otherPieces(0), dist(0.0), radius(0.0f), otherRadius(0.0f) {}
};
inline int RowOfId(const std::vector<townkeep::TownRow>& rows, unsigned id)
{
    if (id == 0) return -1;
    for (size_t i = 0; i < rows.size(); ++i) if (rows[i].id == id) return (int)i;
    return -1;
}
inline double Root(double v)
{
    if (!(v > 0.0)) return 0.0;
    double r = v > 1.0 ? v : 1.0;
    for (int i = 0; i < 80; ++i) r = 0.5 * (r + v / r);
    return r;
}
inline Change MakeChange(int what, const std::vector<townkeep::TownRow>& rows, size_t i, unsigned named, const townkeep::OutpostPieces& live)
{
    Change c;
    c.what = what; c.id = rows[i].id; c.owner = rows[i].owner;
    c.pieces = live.CountAll(rows[i].id); c.radius = townkeep::OneBaseRadius(rows[i].radius);
    const int y = RowOfId(rows, named);
    if (y >= 0)
    {
        c.otherOwner = rows[(size_t)y].owner; c.otherPieces = live.CountAll(named);
        c.otherRadius = townkeep::OneBaseRadius(rows[(size_t)y].radius); c.dist = Root(Dist2(rows[i], rows[(size_t)y]));
    }
    return c;
}
inline size_t GroupRoot(std::vector<size_t>* g, size_t i)
{
    while ((*g)[i] != i) { (*g)[i] = (*g)[(*g)[i]]; i = (*g)[i]; }
    return i;
}
/* 1 = this outpost's town stands on its owner's game (the handle that game last said for it) or can be founded there again (a live
   piece of its owner names it: townkeep.h FillKeptKeys gives the LIST row that piece's key). A joined outpost keeps its handle after
   its town was taken out (townkeep.h KeepLostRows): there only a piece counts */
inline int CanStand(const townkeep::TownRow& t, const townkeep::OutpostPieces& live)
{
    return ((t.into == 0 && townkeep::HandKnown(t.hand)) || live.Count(t.owner, t.id) > 0) ? 1 : 0;
}
/* THE STEP over every row on file: marks that ended cleared, the groups of overlapping outposts of one team found, every outpost of a
   group but the one that stays marked with it. A second run over its own answer changes nothing. *changes (when not 0): one entry per
   row whose mark changed. teamsKnown 0: the teams could not be read - only a mark whose outpost is gone ends, nothing new is joined.
   vacated (when not 0): the outposts of the whole SAY's player that no town and no live piece of that player holds any longer
   (Vacated) - one that stays gives its place to the group's outpost that can stand (CanStand) with the most live pieces, a tie the
   lower id. Returns the number of rows changed */
inline size_t MarkStep(std::vector<townkeep::TownRow>* rowsIo, const Teams& teams, const townkeep::OutpostPieces& live, std::vector<Change>* changes,
                       int teamsKnown = 1, const std::set<unsigned>* vacated = 0)
{
    std::vector<townkeep::TownRow>& rows = *rowsIo;
    const size_t n = rows.size();
    std::vector<unsigned> was(n, 0);
    std::vector<int> why(n, 0);
    for (size_t i = 0; i < n; ++i) was[i] = rows[i].into;
    for (size_t i = 0; i < n; ++i)
    {   /* 1: the marks that ended */
        if (rows[i].into == 0) continue;
        const int y = RowOfId(rows, rows[i].into);
        if (rows[i].id == 0 || y < 0 || (size_t)y == i) { rows[i].into = 0; why[i] = kClearGone; }
        else if (teamsKnown != 0 && SameTeam(teams, rows[i].owner, rows[(size_t)y].owner) == 0) { rows[i].into = 0; why[i] = kClearTeam; }
    }
    std::vector<size_t> g(n, 0);
    for (size_t i = 0; i < n; ++i) g[i] = i;
    for (size_t i = 0; i < n; ++i)
    {   /* 2: the groups - the marks that hold, and two teammates' overlapping outposts */
        if (rows[i].id == 0) continue;
        if (rows[i].into != 0) g[GroupRoot(&g, i)] = GroupRoot(&g, (size_t)RowOfId(rows, rows[i].into));
        for (size_t j = i + 1; j < n && teamsKnown != 0; ++j)
            if (rows[j].id != 0 && rows[j].owner != rows[i].owner && SameTeam(teams, rows[i].owner, rows[j].owner) != 0 && Overlap(rows[i], rows[j]) != 0)
                g[GroupRoot(&g, i)] = GroupRoot(&g, j);
    }
    std::map<size_t, std::vector<size_t> > groups;
    for (size_t i = 0; i < n; ++i) if (rows[i].id != 0) groups[GroupRoot(&g, i)].push_back(i);
    for (std::map<size_t, std::vector<size_t> >::const_iterator it = groups.begin(); it != groups.end() && teamsKnown != 0; ++it)
    {
        const std::vector<size_t>& m = it->second;
        int two = 0;   /* 1 = outposts of more than one player */
        for (size_t k = 1; k < m.size() && two == 0; ++k) if (rows[m[k]].owner != rows[m[0]].owner) two = 1;
        if (two == 0)
        {
            for (size_t k = 0; k < m.size(); ++k) if (rows[m[k]].into != 0) { rows[m[k]].into = 0; why[m[k]] = kClearAlone; }
            continue;
        }
        std::set<unsigned> named;   /* 3: who stays - the outposts the group's marks name, else every one of the group */
        for (size_t k = 0; k < m.size(); ++k) if (rows[m[k]].into != 0) named.insert(rows[m[k]].into);
        int stay = -1, best = 0;
        for (int pass = 0; pass < 2 && stay < 0; ++pass)
            for (size_t k = 0; k < m.size(); ++k)
            {
                const townkeep::TownRow& t = rows[m[k]];
                if (pass == 0 && (t.into != 0 || named.count(t.id) == 0)) continue;
                const int c = live.CountAll(t.id);
                if (stay < 0 || c > best || (c == best && t.id < rows[(size_t)stay].id)) { stay = (int)m[k]; best = c; }
            }
        if (vacated != 0 && vacated->count(rows[(size_t)stay].id) != 0)
        {
            int other = -1;
            for (size_t k = 0; k < m.size(); ++k)
            {
                const townkeep::TownRow& t = rows[m[k]];
                if (vacated->count(t.id) != 0 || CanStand(t, live) == 0) continue;
                const int c = live.CountAll(t.id);
                if (other < 0 || c > best || (c == best && t.id < rows[(size_t)other].id)) { other = (int)m[k]; best = c; }
            }
            if (other >= 0) { stay = other; why[(size_t)other] = kClearStays; }
        }
        const unsigned to = rows[(size_t)stay].id;
        for (size_t k = 0; k < m.size(); ++k) rows[m[k]].into = rows[m[k]].id == to ? 0u : to;
    }
    size_t did = 0;
    for (size_t i = 0; i < n; ++i)
    {
        if (rows[i].into == was[i]) continue;
        ++did;
        if (changes == 0) continue;
        Change c = MakeChange(rows[i].into != 0 ? kSet : (why[i] != 0 ? why[i] : kClearGone), rows, i, rows[i].into != 0 ? rows[i].into : was[i], live);
        c.into = rows[i].into; c.was = was[i];
        changes->push_back(c);
    }
    return did;
}

/* ---- the world server's order ---- */
/* the outposts of `slot` its whole SAY no longer names, kept on file by other players' pieces only: the held rows that stand for
   themselves and that no live piece of the slot names. An owner back with an older save, or after a crash, still has live pieces naming
   its outpost: that one is not in the set and is sent back as ever (SayBackStep) */
inline std::set<unsigned> Vacated(const townkeep::SayKeep& k, int slot, int whole, const townkeep::OutpostPieces& live)
{
    std::set<unsigned> o;
    if (whole == 0 || k.ignored != 0) return o;
    for (size_t h = 0; h < k.held.size(); ++h)
    {
        const int r = RowOfId(k.next, k.held[h].id);
        if (r >= 0 && k.next[(size_t)r].owner == slot && k.next[(size_t)r].into == 0 && live.Count(slot, k.held[h].id) == 0) o.insert(k.held[h].id);
    }
    return o;
}
/* THE MARKS IN ONE SAY of `slot`, after townkeep::SayKeepStep: the step over the file the SAY leaves (o->next), then what goes back to
   the game worked out again with those marks (SayBackStep). gone (when not 0; kept by the world server per link, dropped when that
   game leaves its world): gets the marked rows this whole SAY does not name - their towns are taken out in the player's loaded world -
   also from a whole SAY that is ignored because it is empty (a joined outpost can be its player's only one). Returns how many were
   new to it.
   THE SAME OUTPOST FROM AN OLDER SAVE: a player back with a save from before the join has the joined outpost's town again, with an
   earlier centre and mostly no pieces (they went to the outpost that stays before the SAY). It gets its own row - id and mark, so it
   is taken out again - by the owner and the handle, which a save keeps, when it lies within the row's radius and the row is not in
   gone (townkeep.h MarkedRowNear). In doubt it is a new outpost: a new id, no mark */
inline int SayMarkStep(townkeep::SayKeep* o, int slot, int whole, const std::set<unsigned>& lastSent, const Teams& teams,
                        const townkeep::OutpostPieces& live, std::vector<Change>* changes, int teamsKnown = 1, std::set<unsigned>* gone = 0)
{
    if (o->ignored == 0)
    {
        const std::set<unsigned> vacated = Vacated(*o, slot, whole, live);
        MarkStep(&o->next, teams, live, changes, teamsKnown, &vacated);
    }
    int fresh = 0;
    for (size_t h = 0; h < o->held.size() && gone != 0; ++h)
    {
        const int r = RowOfId(o->next, o->held[h].id);
        if (r >= 0 && o->next[(size_t)r].owner == slot && o->next[(size_t)r].into != 0 && gone->insert(o->held[h].id).second) ++fresh;
    }
    if (o->ignored == 0) townkeep::SayBackStep(o, slot, whole, lastSent);
    return fresh;
}
/* after the marks were stepped: a row that stands for itself again while its town is taken out in its player's loaded world (gone)
   loses its handle words - they name no town there - so BackAfterMark sends it back and the town founded for it takes the row at its
   centre. Returns the ids; they are gone no longer */
inline std::set<unsigned> HandsOfGone(std::vector<townkeep::TownRow>* rows, const std::set<unsigned>& gone)
{
    std::set<unsigned> o;
    for (size_t i = 0; i < rows->size(); ++i)
    {
        townkeep::TownRow& t = (*rows)[i];
        if (t.into != 0 || t.id == 0 || gone.count(t.id) == 0) continue;
        for (int j = 0; j < 5; ++j) t.hand[j] = 0;
        o.insert(t.id);
    }
    return o;
}
/* the outposts to send back to their owners' games once their marks ended: owner slot -> the ids of the rows whose mark was cleared
   and whose owner's game holds no town for them (no handle words on file: HandsOfGone; a player away is sent theirs at their next
   whole SAY without it, SayBackStep). except: the slot whose own SAY caused it (SayBackStep sends it its rows); -1 = none */
inline std::map<int, std::set<unsigned> > BackAfterMark(const std::vector<Change>& changes, const std::vector<townkeep::TownRow>& rows, int except)
{
    std::map<int, std::set<unsigned> > o;
    for (size_t i = 0; i < changes.size(); ++i)
    {
        if (changes[i].what == kSet || changes[i].owner == except) continue;
        const int r = RowOfId(rows, changes[i].id);
        if (r >= 0 && rows[(size_t)r].into == 0 && !townkeep::HandKnown(rows[(size_t)r].hand)) o[changes[i].owner].insert(changes[i].id);
    }
    return o;
}
/* the rows of a list no game may found again: those whose id is marked in the file (said) are left out, and those
   standing where a marked row of the same player stands (a reset's list may know that outpost by another id) */
inline std::vector<townkeep::TownRow> WithoutMarked(const std::vector<townkeep::TownRow>& list, const std::vector<townkeep::TownRow>& said)
{
    std::vector<townkeep::TownRow> o;
    for (size_t i = 0; i < list.size(); ++i)
    {
        int marked = Resolve(said, list[i].id) != list[i].id ? 1 : 0;
        for (size_t j = 0; j < said.size() && marked == 0; ++j)
            if (said[j].into != 0 && said[j].owner == list[i].owner && townkeep::TownStands(list[i].pos, said[j]) != 0) marked = 1;
        if (marked == 0) o.push_back(list[i]);
    }
    return o;
}
/* RESET WORLD, KEEPING BUILDINGS: the outposts carried over hold no mark. One that stood in for another outpost of the SAME player is
   folded into it: its kept pieces' keys go to that row and it is carried no more. One that stood in for a teammate's stays a row of its
   own - a kept piece's outpost is founded for the piece's own player (build.cpp BdKeptTownForKey), so a key in another player's row
   would found nothing of the owner's - and the two are joined again by MarkStep once both players' games say them. A fold past
   townkeep::kMaxTownKeys is not made. Returns the rows folded away */
inline int ResetFold(std::vector<townkeep::TownRow>* rows)
{
    int folded = 0;
    std::vector<int> gone(rows->size(), 0);
    for (size_t i = 0; i < rows->size(); ++i)
    {
        townkeep::TownRow& x = (*rows)[i];
        if (x.into == 0) continue;
        const int y = RowOfId(*rows, x.into);
        x.into = 0;
        if (y < 0 || (size_t)y == i || (*rows)[(size_t)y].owner != x.owner || (*rows)[(size_t)y].into != 0) continue;
        townkeep::TownRow& to = (*rows)[(size_t)y];
        std::vector<std::string> keys(to.keys);
        std::set<std::string> have(keys.begin(), keys.end());
        for (size_t k = 0; k < x.keys.size(); ++k) if (have.insert(x.keys[k]).second) keys.push_back(x.keys[k]);
        if (keys.size() > townkeep::kMaxTownKeys) continue;
        to.keys.swap(keys);
        if (x.cut != 0) to.cut = 1;
        gone[i] = 1; ++folded;
    }
    std::vector<townkeep::TownRow> o;
    for (size_t i = 0; i < rows->size(); ++i) if (gone[i] == 0) o.push_back((*rows)[i]);
    rows->swap(o);
    return folded;
}

/* ---- a game's order ---- */
/* 1 = a LIST row (its outpost id) stands for itself; 0 = it stands in for another outpost by the marks held: no game founds or takes a
   town for it, and the town chosen for it is no reason to keep that town. A row with no id stands for itself */
inline int ListRowStands(const Marks& m, unsigned id) { return Resolve(m, id) == id ? 1 : 0; }
/* the outpost id an own piece's write carries: the engine's (engineId, 0 = none known) - but a stored record's id (kept) that stands
   for the same outpost stays as it is, so no record is rewritten by a join and an ended mark finds every piece where it was */
inline unsigned LinkFor(const Marks& m, unsigned kept, unsigned engineId)
{
    return (kept != 0 && engineId != 0 && Resolve(m, kept) == Resolve(m, engineId)) ? kept : engineId;
}
/* the own-piece check's step (piecerec::PieceOwnOutStep / PieceOwnPickedStep) once more for a piece that stands in a live outpost of
   this player or of a teammate whose row is marked: moved to the outpost it stands in for when that one stands here and the piece is
   not in it. Every other step stands - a rebuilt piece keeps waiting for its outpost (it is linked by the resolved id), and with the
   other outpost not here nothing moves */
inline int JoinedMoveStep(int step, int engine, int marked, int stayHere, int inStay)
{
    if (marked == 0 || stayHere == 0 || inStay != 0) return step;
    if (engine != piecerec::kOeOwnLive && engine != piecerec::kOeMate) return step;
    return (step == piecerec::kOoKeep || step == piecerec::kOoSame || step == piecerec::kOoNoRecord || step == piecerec::kOoUnresolved) ? piecerec::kOoMove : step;
}
/* another player's row at the show apply (BdShowApply): 1 = applied as any row, 0 = left out. A marked row is never founded; its copy
   that stands here already is kept until the outpost it stands in for stands here, then its row counts as gone (put back, taken out) */
inline int ShowRowStep(int marked, int stayHere, int copyStands)
{
    if (marked == 0) return 1;
    return (stayHere == 0 && copyStands != 0) ? 1 : 0;
}
/* 1 = the placement pick `picked` (an outpost whose row is marked) gives way to the outpost it stands in for: that one stands here and
   the caller keeps it (its centre within the confirm's range of the spot, buildnear::TownKept) */
inline int PickStay(int marked, int stayHere, float stayDist)
{
    return (marked != 0 && stayHere != 0 && buildnear::TownKept(1, stayDist) == 1) ? 1 : 0;
}
/* THE AREAS AN EMPTIED OUTPOST'S REMOVAL ASKS FOR: the half-size of the square around its centre whose areas must be loaded here: its
   radius (at least kDupAroundMin), never past one area's side; -1 = its radius did not read. One game loads the 3 x 3 areas around its
   camera (0xA0E6C0) and only the area(s) under each of its characters (0xA0E770), so a square past one area's side each way may never
   be loaded whole, while this one is with the camera's block on the outpost's own area. Nothing further out needs to be loaded: an
   area not loaded holds no building in memory (0xA09620 deletes them), only saved town words, looked up when it loads
   (0x9F8230) - and a piece whose words name no town is moved by its record (piecerec::PieceOwnOutStep), which names the outpost that
   stays (Resolve). The near square is for a piece no record names yet: it is seen here first */
const float kJoinedAroundMax = 4600.0f;   /* just under an area's side (poskey.h kSectorSize 4608), so a rounding never asks for a fourth area */
inline float JoinedAroundHalf(float radius)
{
    const float h = townkeep::DupAroundHalf(radius, 0.0f);
    return h > kJoinedAroundMax ? kJoinedAroundMax : h;
}
/* THE EMPTIED OUTPOST ON ITS OWNER'S GAME: taken out (kRetireYes) only while the outpost it stands in for stands here, with no area
   being loaded (settled: the zone manager's field reads 0 - a building of an area half loaded is not in the loaded list yet), and by the
   gates of a duplicate's removal (townkeep::DuplicateRemoveStep: no loaded piece or waiting placement names it, the areas around it
   loaded (JoinedAroundHalf), its model-piece store empty), and no raid is aimed at it; else the first reason it stays */
const int kRetireYes = townkeep::kRemoveYes, kRetireNoStay = 9, kRetireFault = 10, kRetireRaid = 11;
inline int RetireStep(int stayHere, int unread, int linked, int storeKeep, int chosen, int settled, int around, int haveCall, int raid)
{
    if (stayHere == 0) return kRetireNoStay;
    const int s = townkeep::DuplicateRemoveStep(unread, linked, storeKeep, chosen, settled, around, haveCall);
    return (s == kRetireYes && raid != 0) ? kRetireRaid : s;
}
inline const char* RetireText(int why)
{
    static const char* const n[] = { "", "the loaded pieces or the waiting placements could not all be read", "a loaded piece or a waiting placement still names it as its town",
        "its model-piece store still holds pieces (or did not read)", "TownDestroy is not in the address table", "it is the town chosen for a kept outpost",
        "an area is being loaded here now", "an area around it is not loaded here", "its own radius did not read",
        "the outpost it stands in for does not stand here", "TownDestroy FAULTED", "a raid under way or waiting is aimed at it" };
    return (why >= 0 && why <= kRetireRaid) ? n[why] : "unknown";
}

}   /* namespace onebase */

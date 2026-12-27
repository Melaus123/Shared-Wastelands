/* src/common/campgame.h - THE GAME'S SIDE OF THE WORLD'S CAMP LIST (T-929, CAMP 93, src/common/campwire.h). Pure: the game
 * (src/coop-plugin/camp.cpp) and the offline suite (src/coop-test) compile this same header.
 *
 * THE ENGINE'S CAMP PASS (1.0.65 0x8F6440, build/decomp_8f6440.txt), every 2 s on the engine's background worker: for each region
 * whose camps number less than its limit times the world's camp scale (region+0 int, region+0x40 count, the float at 0x2132538), it
 * picks a camp kind from the region's "nests" list (0x57F880), a spot (0x8F5480) and builds the camp (0x582970), then returns. The
 * game turns that pass into ONE ROAD whatever the player count:
 *   DRAW   the engine's own kind and spot become a PROPOSE (nothing is built); later regions are skipped; the pass ends.
 *   BUILD  a camp of the list this game has not built waits (WaitList below). The engine's pass asks for a kind only for a region that is
 *          loaded and under its limit; asked for a region with a waiting camp, the game answers with that camp's kind and spot: the
 *          engine's own build, town-list entry and furniture step run as for any camp. A region with none waiting draws as above.
 *   SKIP   the pass does nothing (a proposal waits for its answer, or the world's list is not here).
 * A single-player game answers its own proposal (there is no other game to agree with): accepted at once, then built by BUILD. */
#ifndef COOP_COMMON_CAMPGAME_H
#define COOP_COMMON_CAMPGAME_H

#include <cmath>
#include "campwire.h"

namespace campg {

/* THE REGION'S LIMIT AS THE ENGINE APPLIES IT: the pass builds while count < limit * scale, so the most camps the region holds is the
   smallest whole number n with !(n < limit * scale) - ceil(limit * scale), the product taken in float as the engine takes it. 0 =
   unreadable (no proposal is made from it). */
const unsigned int kCampCapMax = 100000;
inline unsigned int CampCapOf(int limit, float scale)
{
    if (limit <= 0 || !(scale > 0.0f) || !(scale < 1.0e6f)) return 0;
    const float vf = (float)limit * scale;   /* the engine multiplies in float (decomp_8f6440: (float)limit * scale) */
    const double v = (double)vf;
    if (!(v > 0.0) || v > (double)kCampCapMax) return 0;
    const double c = std::ceil(v);
    return c < 1.0 ? 1u : (unsigned int)c;
}

/* WHAT ONE ENGINE PASS DOES (read at the pass's start, under the camp lock). hooked = all four hooks are in (else the engine runs as
   itself - nothing of this rule is in force); single = a single-player game; scanDue = this game's own camps are to be read (SCAN: the
   pass reads the town list's camps instead of running - for the seed or for matching the list, CampScanWhy); haveBuild = a camp of
   the list waits to be built here (such a pass draws too where CampPassDraws allows it); waiting = this game's proposal waits
   for its answer; listComplete / listState = the world server's whole list arrived (BEGIN..END) and its state (campl::kListNone = no
   list yet: the seed comes first; kListUnreadable = the world server refuses every change this session). */
enum { kPassEngineAlone = 0, kPassBuild = 1, kPassDraw = 2, kPassSkip = 3, kPassScan = 4 };
inline int CampPassMode(int hooked, int single, int scanDue, int haveBuild, int waiting, int listComplete, unsigned int listState)
{
    if (!hooked) return kPassEngineAlone;
    if (scanDue) return kPassScan;
    if (haveBuild) return kPassBuild;
    if (waiting) return kPassSkip;
    if (single) return kPassDraw;
    if (!listComplete || listState != (unsigned int)campl::kListHere) return kPassSkip;
    return kPassDraw;
}
/* May this pass draw a new camp? The same rule whether or not a listed camp waits: a waiting camp whose region is not loaded here never
   stops the draws of the regions that are. */
inline int CampPassDraws(int single, int waiting, int listComplete, unsigned int listState) { return CampPassMode(1, single, 0, 0, waiting, listComplete, listState) == kPassDraw ? 1 : 0; }

/* WHAT THE PASS DOES IN ONE REGION, asked when the engine asks for its camp kind - which it does only for a region with a loaded cell
   and fewer camps than its limit. A waiting camp of the region that may be built now comes before any draw; the engine returns after one
   camp, so one pass builds at most one, and after a build the engine refused the rest of the pass does nothing. One draw a pass; none in
   a region the world server answered "full" for. */
enum { kRegionNone = 0, kRegionBuild = 1, kRegionDraw = 2 };
inline int CampRegionStep(int builtThisPass, int haveWaiting, int mayDraw, int drawnThisPass, int regionFull)
{
    if (builtThisPass) return kRegionNone;
    if (haveWaiting) return kRegionBuild;
    return (mayDraw && !drawnThisPass && !regionFull) ? kRegionDraw : kRegionNone;
}

/* WHO ANSWERS A CALL TO THE KIND PICKER 0x57F880 ON A CAMP PASS'S THREAD. The picker serves every caller of the engine: the pass asks
   it for a camp kind (the region's "nests" list, type 13 - decomp_8f6440), and the camp's own build asks it again inside 0x582970 (town
   setup 0x9344F0 picks the camp's "material", type 0x2C - decomp_9344f0, reached through decomp_580ce0). Only the pass's own call -
   outside the build (spawnDepth 0) and of the town-record type - follows the rule; every other call is the engine's own pick. */
enum { kKindEngine = 0, kKindRule = 1 };
inline int CampKindAnswer(int inPass, int spawnDepth, int type, int townType) { return (inPass && spawnDepth == 0 && type == townType) ? kKindRule : kKindEngine; }

/* A STORED outside a whole list (an accepted proposal: this game's own answer, or another game's camp added to the list). It is built
   here unless this game already holds it: the key is in the list it holds (a duplicate's answer carries the stored camp it collided
   with) or this game built or queued it this session. */
enum { kStoredBuild = 0, kStoredKnown = 1 };
inline int CampStoredAction(int inList, int builtHere) { return (inList || builtHere) ? kStoredKnown : kStoredBuild; }

/* A REFUSED to this game. key "?" = the world server could not read a CAMP message: every waiting proposal ends. Otherwise the answer
   to the waiting proposal ends it; "region full" also marks the region (no proposal for it until a camp of it is removed). A REFUSED
   for another key is stale (counted only). */
enum { kRefusedStale = 0, kRefusedEnds = 1, kRefusedEndsMarkFull = 2 };
inline int CampRefusedAction(int waiting, int keyIsWaiting, int keyUnreadable, unsigned int reason)
{
    if (!waiting) return kRefusedStale;
    if (keyUnreadable) return kRefusedEnds;
    if (!keyIsWaiting) return kRefusedStale;
    return reason == (unsigned int)campl::kCampRegionFull ? kRefusedEndsMarkFull : kRefusedEnds;
}

/* THE END OF A WHOLE LIST: complete only when a BEGIN opened it and the STOREDs held number exactly its count (an END's count is the
   BEGIN's). Anything else leaves the list incomplete - no proposal until the next whole list. */
inline int CampListEndComplete(int begun, unsigned int beginCount, unsigned int endCount, unsigned int held)
{
    return (begun && beginCount == endCount && held == beginCount) ? 1 : 0;
}

/* A FORCED BUILD'S ENDING, read after the engine's pass returned: the camp's kind was handed out, then its spot, and the engine's build
   (0x582970) returned a camp. Anything else is the engine's refusal (campl::kNbEngineRefused). A pass that handed out no waiting camp's
   kind built nothing and refused nothing: the camps go on waiting. */
enum { kBuiltOk = 0, kBuiltEngineRefused = 1 };
inline int CampBuildOutcome(int spotGiven, int spawned) { return (spotGiven && spawned) ? kBuiltOk : kBuiltEngineRefused; }

/* T-929 part 7 - THE ENGINE'S VIEW RULE ON EVERY GAME. The engine never draws a camp spot closer than its distance (the constant
   1382.4 the spot test 0x8F4200 copies from 0x172F4F0, the CampViewDistance row) to this game's view point (PlayerInterface 0x7F1DC0):
   a camp never appears in front of a player. The proposer's draw obeys it for its own view point only, so every game applies it to
   its own view point when it BUILDS a camp of the list - the real position, read on the pass's thread as the engine's test reads it.
   A spot within the distance (squared 3-D distance, as Ogre::Vector3::squaredDistance) is not built now: the camp goes on waiting. */
inline int CampNearView(const float* view, const float* spot, float dist)
{
    if (!(dist > 0.0f)) return 0;
    const float dx = view[0] - spot[0], dy = view[1] - spot[1], dz = view[2] - spot[2];
    return (dx * dx + dy * dy + dz * dz < dist * dist) ? 1 : 0;
}

/* T-929 parts 2 / 3 - WHY THIS GAME READS ITS OWN CAMPS (main thread, when a whole list ends or a world was loaded). SEED: the world
   has no list and this game has not sent its seed on this link (owner 1376 - its camps become the list); a single-player game reads
   its own once per world load (its list is its own). MATCH: the list is here - this game's camps are made to match it (owner 1376: a
   camp not on the list is removed, a list camp it lacks is built). NONE: the list is incomplete or unreadable (every game keeps its
   own camps), or the seed went out on this link already. */
enum { kScanNone = 0, kScanSeed = 1, kScanMatch = 2 };
inline int CampScanWhy(int single, int loadScanned, int listComplete, unsigned int listState, int seededThisLink)
{
    if (single) return loadScanned ? kScanNone : kScanSeed;
    if (!listComplete) return kScanNone;
    if (listState == (unsigned int)campl::kListNone) return seededThisLink ? kScanNone : kScanSeed;
    if (listState == (unsigned int)campl::kListHere) return kScanMatch;
    return kScanNone;
}

/* THE LIST KEYS OF THIS GAME'S CAMPS. A camp is looked up by its list key, so its key has to be known before anything that waited for a camp
   (a held furniture step, a stored camp pieces record) is decided. HERE: the camps have their keys (named: the match or the naming ran for
   this list) - a camp without one is not on the list. NOW: the whole list is here and the world runs - name them. WAIT: they have none yet.
   The wait ends with the whole list (while the world has no list: the one made from a seed) or with the area's unload, never by a clock.
   NEVER: no naming comes in this session (the list rule is off, single player - its camps are its list -, or the world server cannot read
   its list). */
enum { kNamesHere = 0, kNamesNow = 1, kNamesWait = 2, kNamesNever = 3 };
inline int CampNamesState(int ruleOn, int single, int named, int receiving, int listComplete, unsigned int listState, int worldReady)
{
    if (!ruleOn || single) return kNamesNever;
    if (named) return kNamesHere;
    if (receiving || !listComplete) return kNamesWait;
    if (listState == (unsigned int)campl::kListUnreadable) return kNamesNever;
    return (listState == (unsigned int)campl::kListHere && worldReady) ? kNamesNow : kNamesWait;
}

/* ONE CAMP READ FROM THIS GAME'S TOWN LIST (its kind's sid, its region's world-record sid, the region's limit, the world's camp scale,
   its position) as a list record: false when it cannot be one (campl::CampValid). */
inline bool CampFromScan(const std::string& kind, const std::string& region, int limit, float scale, float x, float y, float z, campl::Camp* out)
{
    campl::Camp c;
    c.kind = kind; c.region = region; c.x = x; c.y = y; c.z = z;
    c.regionCap = CampCapOf(limit, scale);
    c.key = campl::CampKey(kind, x, z);
    if (!campl::CampValid(c)) return false;
    *out = c;
    return true;
}

/* WHICH LIST CAMP A CAMP OF THIS GAME IS. Its key first (the kind and the spot rounded); else the nearest list camp of the same kind
   within kCampMatchDist that no other camp of this game took (a camp's centre may sit off its spot by a rounding step). Each list camp
   names at most one camp of this game. */
const float kCampMatchDist = 4.0f;
struct LiveCamp { std::string kind; float x, z; LiveCamp() : x(0), z(0) {} };
/* toBuild: list keys no camp of this game is; toRemove: indexes into live of camps no list camp names (owner 1376). */
/* liveKey (optional): the list key each camp of this game is, "" for one to remove. */
inline void CampMatchLive(const std::map<std::string, campl::Camp>& list, const std::vector<LiveCamp>& live, std::vector<std::string>* toBuild, std::vector<size_t>* toRemove,
                          std::vector<std::string>* liveKey = 0)
{
    toBuild->clear(); toRemove->clear();
    if (liveKey != 0) liveKey->assign(live.size(), std::string());
    std::set<std::string> used;
    std::vector<int> matched(live.size(), 0);
    for (size_t i = 0; i < live.size(); ++i)
    {
        const std::string k = campl::CampKey(live[i].kind, live[i].x, live[i].z);
        const std::map<std::string, campl::Camp>::const_iterator it = list.find(k);
        if (it != list.end() && it->second.kind == live[i].kind && used.insert(k).second) { matched[i] = 1; if (liveKey != 0) (*liveKey)[i] = k; }
    }
    for (size_t i = 0; i < live.size(); ++i)
    {
        if (matched[i]) continue;
        std::string best; float bestD2 = kCampMatchDist * kCampMatchDist;
        for (std::map<std::string, campl::Camp>::const_iterator it = list.begin(); it != list.end(); ++it)
        {
            if (it->second.kind != live[i].kind || used.find(it->first) != used.end()) continue;
            const float dx = it->second.x - live[i].x, dz = it->second.z - live[i].z, d2 = dx * dx + dz * dz;
            if (d2 <= bestD2) { bestD2 = d2; best = it->first; }
        }
        if (!best.empty()) { used.insert(best); matched[i] = 1; if (liveKey != 0) (*liveKey)[i] = best; }
    }
    for (size_t i = 0; i < live.size(); ++i) if (!matched[i]) toRemove->push_back(i);
    for (std::map<std::string, campl::Camp>::const_iterator it = list.begin(); it != list.end(); ++it) if (used.find(it->first) == used.end()) toBuild->push_back(it->first);
}
/* The list key one camp of this game is (the same rule, alone); "" = none. */
inline std::string CampMatchOne(const std::map<std::string, campl::Camp>& list, const LiveCamp& c)
{
    std::vector<LiveCamp> one(1, c); std::vector<std::string> b; std::vector<size_t> r;
    std::map<std::string, campl::Camp> sub;
    for (std::map<std::string, campl::Camp>::const_iterator it = list.begin(); it != list.end(); ++it) if (it->second.kind == c.kind) sub.insert(*it);
    CampMatchLive(sub, one, &b, &r);
    if (!r.empty()) return std::string();
    std::set<std::string> unbuilt(b.begin(), b.end());
    for (std::map<std::string, campl::Camp>::const_iterator it = sub.begin(); it != sub.end(); ++it) if (unbuilt.find(it->first) == unbuilt.end()) return it->first;
    return std::string();
}

/* T-929 part 4 - A CAMP GONE FROM THIS GAME. The engine removes a camp in play only through its cell check 0x8F5100 (a camp whose spot
   no longer holds when its cell loads: Nest vt+0x208, then TownDestroy 0x92A4F0 - decomp_8f5100); its other TownDestroy callers are
   the town list's clear (camps already unlisted), the save import's "remove every camp" 0x92B6D0 (from 0x3788F0), the town merge
   (player towns) and an editor tool. A wiped-out camp is NOT removed (0x92E140 only shows its message). So a GONE is sent only for a
   TownDestroy whose caller is that cell check (its return address, the CampNestCheckRet row), for a camp of the list, while the list
   is whole on the link - the world server takes it only from the camp's area holder. Single player: the camp leaves its own list. */
inline int CampGoneSend(int fromNestCheck, int ownRemoval, int haveKey, int single, int listComplete, int linkUp)
{
    if (!fromNestCheck || ownRemoval || !haveKey) return 0;
    return (single || (listComplete && linkUp)) ? 1 : 0;
}

/* A removal of this game's camp (part 3) runs only when the camp is still the one the scan read: still on the town list's camp list,
   the same kind, within kCampMatchDist of where the scan saw it. */
inline int CampRemoveStill(int listed, int sameKind, float dx, float dz) { return (listed && sameKind && dx * dx + dz * dz <= kCampMatchDist * kCampMatchDist) ? 1 : 0; }
/* ...and only while its area is not loaded on this game - the engine removes a camp only as its area loads (the cell check 0x8F5100 from
   processLoading 0xA0E950, before the area's loaded byte is set), never in front of a player. keep = the engine's own test of the camp's
   area, as its camp pass reads it (0xA081E0 / 0xA08200: ZoneMap +0xB1 or +0xB0 set - ZoneKeepSectorTri): 1 kept, 0 not, -1 unreadable.
   A held removal is tried again on every later tick until its area is no longer kept. */
enum { kRemoveNow = 0, kRemoveHold = 1 };
inline int CampRemoveWhen(int keep) { return keep == 0 ? kRemoveNow : kRemoveHold; }

/* THIS GAME'S CAMPS ARE READ (SCAN) ONLY ONCE ITS WORLD RUNS: the current world load reached its first running tick (the in-game frame
   counter moved - StoreWorldLoadAgeMs is known) and no engine write is blocked (no load or teardown under way - EngineWritesBlocked). A
   town list read before that may hold part of the save's camps, and a seed made from it would become the world's list. */
inline int CampScanWorldReady(int loadAgeKnown, int writesBlocked) { return (loadAgeKnown && !writesBlocked) ? 1 : 0; }

/* A LIST CAMP THE ENGINE REFUSED TO BUILD here is tried at most kCampBuildTries times in one world load. A camp whose kind this game does
   not have is never tried again (kCampTriesNoKind). */
const int kCampBuildTries = 3;
const int kCampTriesNoKind = 1000;
inline int CampRetryBuild(int tries) { return tries < kCampBuildTries ? 1 : 0; }

/* THE CAMPS OF THE LIST THIS GAME HAS NOT BUILT, by list key. "Not loaded here" and "no room here now" are not refusals: the camp waits
   until the engine itself asks for a camp in its region. It stops waiting when it is built, when its tries are used up, when the
   list no longer holds it, and with the world load or the link its list came on. taken = a pass handed it to the engine's build and the
   main thread has not read the answer yet: it is not handed out again. tries = how often the engine refused it in this world load. since
   = GetTickCount as the wait began. */
struct WaitCamp { campl::Camp rec; void* kindGd; int taken; int tries; unsigned int since; WaitCamp() : kindGd(0), taken(0), tries(0), since(0) {} };
typedef std::map<std::string, WaitCamp> WaitList;

/* MAY A LIST CAMP START TO WAIT? Not when it waits already, not when this game built it in this world load, and not when its tries are used
   up. A camp of this game's save that the engine's cell check removed starts to wait like any other while the list still holds it. Built
   here = once a world load: the cell check can take the rebuilt camp again at the next load of its cell, and it is not built a second time. */
enum { kWaitStart = 0, kWaitAlready = 1, kWaitBuiltHere = 2, kWaitGaveUp = 3 };
inline int CampWaitDecide(int waiting, int builtHere, int tries)
{
    if (waiting) return kWaitAlready;
    if (builtHere) return kWaitBuiltHere;
    return CampRetryBuild(tries) ? kWaitStart : kWaitGaveUp;
}
/* Does a camp the engine refused go on waiting? While it has tries left and the list this game's camps were matched to holds it; without
   such a list the match to come decides. */
inline int CampRefusedWaits(int tries, int listed, int matched) { return (CampRetryBuild(tries) && listed && matched) ? 1 : 0; }
/* An accepted camp waits at once when this game drew it (its spot is new), in single player, or once this game's own camps were matched
   to the list. Before that match this game's save may hold the camp already: it is only listed, and the match decides. */
inline int CampStoredWaits(int ownDraw, int single, int matched) { return (ownDraw || single || matched) ? 1 : 0; }
/* THE WAITING CAMP A REGION GETS: among those not taken and not near the view (CampNearView) the one the engine refused least often - a
   refused camp goes behind the others of its region - and of these the nearest to this game's view point on the ground (the list's height
   can be the engine's "no ground"). With no view point: the first by key. "" = none may be built now.
   heldByView = how many the view rule alone holds back. */
inline std::string CampWaitPick(const WaitList& w, const std::string& region, int haveView, const float* view, float dist, int* heldByView)
{
    std::string best; float bestD2 = 0.0f; int bestTries = 0;
    *heldByView = 0;
    for (WaitList::const_iterator it = w.begin(); it != w.end(); ++it)
    {
        const campl::Camp& c = it->second.rec;
        if (it->second.taken || c.region != region) continue;
        float d2 = 0.0f;
        if (haveView)
        {
            const float spot[3] = { c.x, c.y, c.z };
            if (CampNearView(view, spot, dist)) { ++*heldByView; continue; }
            const float dx = view[0] - c.x, dz = view[2] - c.z;
            d2 = dx * dx + dz * dz;
        }
        const int t = it->second.tries;
        if (best.empty() || t < bestTries || (t == bestTries && d2 < bestD2)) { best = it->first; bestD2 = d2; bestTries = t; }
    }
    return best;
}
/* The waiting camps a whole list no longer holds stop waiting (one a build has taken is left to its answer). Returns how many. */
inline unsigned int CampWaitKeep(WaitList* w, const std::map<std::string, campl::Camp>& list)
{
    unsigned int n = 0;
    for (WaitList::iterator it = w->begin(); it != w->end(); )
    {
        if (it->second.taken || list.find(it->first) != list.end()) { ++it; continue; }
        w->erase(it++); ++n;
    }
    return n;
}
/* The log's words for camps that start to wait: "'region' count" for each region, at most cap regions named. */
inline std::string CampWaitRegions(const std::vector<campl::Camp>& c, size_t cap)
{
    std::map<std::string, int> n;
    for (size_t i = 0; i < c.size(); ++i) ++n[c[i].region];
    std::string s; size_t named = 0;
    char b[48];
    for (std::map<std::string, int>::const_iterator it = n.begin(); it != n.end() && named < cap; ++it, ++named)
    {
        _snprintf(b, sizeof(b) - 1, "' %d", it->second); b[sizeof(b) - 1] = 0;
        s += (named != 0 ? ", '" : "'") + it->first + b;
    }
    if (n.size() > named) { _snprintf(b, sizeof(b) - 1, ", %d more region(s)", (int)(n.size() - named)); b[sizeof(b) - 1] = 0; s += b; }
    return s;
}
/* A CAMP BUILT LATE IS NOT FILLED BEFORE ITS OWN GROUPS HAVE THEIR HOME. The engine's spawner runs right after the camp pass, on the
   pass's thread; groups already here that belong to the camp get it as their home town on the main thread, when it reads the build's
   answer. Until then the engine counts the camp as empty and would make its people a second time. inBuild = the camp's own build runs
   now, unanswered = it was built and the main thread has not read the answer; homesOwed = groups here are owed it. */
inline int CampFillHold(int inBuild, int unanswered, int homesOwed) { return ((inBuild || unanswered) && homesOwed) ? 1 : 0; }

/* T-929 part 6 - A GROUP'S HOME CAMP. A group whose home is a camp of the list names it by the camp's list key; the kind's sid alone
   names the FIRST camp of that kind (GetTownBySid), the wrong one where a kind has several camps. The receiver resolves a key to its
   own camp of that key (none while it is not built here - never the kind's first camp); a group with no key (its home is a town, or the
   sender holds no list) keeps the sid lookup. A home that is on the engine's camp list but names no list key on the sender (not matched
   there yet, or a camp the list does not hold) travels as the marker kCampKeyUnknown - never a key (every key holds '@') - and the
   receiver gives no home town for it (and owes none). */
const char* const kCampKeyUnknown = "?";
enum { kHomeNone = 0, kHomeBySid = 1, kHomeByCampKey = 2, kHomeCampUnknown = 3 };
inline int CampHomeWay(int haveCampKey, int keyUnknown, int haveSid) { return keyUnknown ? kHomeCampUnknown : haveCampKey ? kHomeByCampKey : haveSid ? kHomeBySid : kHomeNone; }
/* what the sender puts in the key field: the key when its camp of that key still reads as it; the marker when it holds the whole list
   and the home is on the engine's camp list; else nothing (a town, or no list here - the sid decides) */
enum { kSendNoKey = 0, kSendKey = 1, kSendKeyUnknown = 2 };
inline int CampKeyToSend(int mappedStill, int listHeld, int onCampList) { return mappedStill ? kSendKey : (listHeld && onCampList) ? kSendKeyUnknown : kSendNoKey; }
/* the home building on the key path (a key or the marker): kept only when the engine's own town of it (BuildingGetTown) is the keyed camp
   - a sent handle can name another camp's building here by chance; else none, and the owed-home check gives it by its position key */
inline int CampHomeBuildingKept(int keyPath, int haveBuilding, int buildingTownIsCamp) { return (haveBuilding && (!keyPath || buildingTownIsCamp)) ? 1 : 0; }
/* A GROUP BUILT WITH A KEY WHOSE CAMP IS NOT BUILT HERE is owed its home town: listed (at most kCampHomeOwedCap groups), and given when
   that key's camp is built or matched here, or when the group wakes and the camp stands. Asleep or awake, run here or elsewhere, on the
   context list or off it: the entry stays with the squad. It leaves when the squad is freed (its record then carries the home: store.cpp
   HtPut), the camp leaves the world's list, or the world unloads. */
const unsigned int kCampHomeOwedCap = 512;
enum { kOweNo = 0, kOweYes = 1, kOweFull = 2 };
inline int CampHomeOwe(int homeWay, int townFound, unsigned int owedNow) { return (homeWay != kHomeByCampKey || townFound) ? kOweNo : owedNow < kCampHomeOwedCap ? kOweYes : kOweFull; }
/* an owed home at one of its events, its camp standing here (campHere). squadHere: the address still is the squad it was owed to;
   homeRead / hasHome: its home town now - one it got since wins */
enum { kDebtKeep = 0, kDebtGive = 1, kDebtGone = 2, kDebtHasHome = 3 };
inline int CampDebtAct(int squadHere, int campHere, int homeRead, int hasHome)
{
    if (!squadHere) return kDebtGone;
    if (homeRead && hasHome) return kDebtHasHome;
    return (campHere && homeRead) ? kDebtGive : kDebtKeep;
}
/* after the set (spawn.cpp's setter: 1 set and read back, 2 refused by the engine's resident rule, 0 the engine did not take it - a fault, or
   a missing or other faction, which it passes over in silence): only a 0 leaves the debt for the next event */
inline int CampDebtEnds(int setAnswer) { return setAnswer != 0 ? 1 : 0; }
/* THE CAMP A HOME-TOWN ID NAMES (townpop.<sx>.<sy>.<kind>), for a record that does not carry the camp's own key. The id holds the kind and the area square, not the spot: of the listed camps
   of that kind in that square, the only one; of several, the nearest to the squad's own spot; several and no spot known: none. */
struct CampSpot { std::string key; float x, z; CampSpot() : x(0.0f), z(0.0f) {} };
inline std::string CampHomePick(const std::vector<CampSpot>& c, int spotKnown, float x, float z)
{
    if (c.empty() || (c.size() > 1 && !spotKnown)) return std::string();
    size_t at = 0; float best = 0.0f;
    for (size_t i = 0; i < c.size(); ++i)
    {
        const float dx = c[i].x - x, dz = c[i].z - z, d = dx * dx + dz * dz;
        if (i == 0 || d < best) { best = d; at = i; }
    }
    return c[at].key;
}
/* what the world's camp list says of a camp: gone only while this game holds the whole list (receiving: it is arriving now; complete / state:
   as CampPassMode's) and the list lacks it; before that nothing is known of a camp it does not hold */
enum { kListUnknown = 0, kListHas = 1, kListGone = 2 };
inline int CampOnList(int receiving, int complete, unsigned int state, int listed)
{
    if (receiving || !complete || state != (unsigned int)campl::kListHere) return kListUnknown;
    return listed ? kListHas : kListGone;
}
/* a quick test before the look-up above: the camp key's kind (before its '@') is the kind the home-town id ends in */
inline int CampKindInTownId(const std::string& campKey, const std::string& townPopId)
{
    const size_t n = campKey.rfind('@');
    if (n == std::string::npos || n == 0 || townPopId.size() <= n) return 0;
    const size_t at = townPopId.size() - n;
    return (townPopId[at - 1] == '.' && townPopId.compare(at, n, campKey, 0, n) == 0) ? 1 : 0;
}

/* A PROPOSAL'S WAIT ENDS when its answer arrives (above), or when the link it went out on is gone: the link is down, or a newer link
   (another connection) is up - that link's world server never saw it. */
inline int CampWaitLinkGone(int linkUp, long sentGen, long nowGen) { return (!linkUp || sentGen != nowGen) ? 1 : 0; }

/* A LIST CAMP'S FURNITURE IS LAID OUT AROUND ITS LIST SPOT (option A, 2026-11-02, run T1860). The engine lays a camp's furniture out
   again at every area load (CampDebrisPlace 0x937570) around a point it queued - the camp's position, or a home building's current
   position (decomp_9344f0:328-335, decomp_57e760:96-98) - and seeds its random stream from that point's whole x / z
   (decomp_937570:111-117): a live point, so the layout differed between games and between one game's visits. For this game's camp of
   a list key (still reading as that camp) the point's x and z become the list spot; the height stays the engine's (the list's height
   can be the engine's "no ground" -99). Every other step keeps the engine's point: a town's houses, a camp the list names no key for
   here, a step off the main thread (the key map is the main thread's), and a step centred on one of the camp's buildings (a
   'nest' building's step, decomp_57e760:68-98, passes that building as its hand; only the camp's own step passes none,
   decomp_9344f0:335 - review 2026-11-02: forcing a building's step would lay its pieces at the camp's centre). One road: single
   player names its own camps by key too. */
enum { kDebrisEngine = 0, kDebrisForced = 1 };
inline int CampDebrisPoint(int onMain, int listCamp, int campCentre, float listX, float listZ, const float* engine, float* out)
{
    out[0] = engine[0]; out[1] = engine[1]; out[2] = engine[2];
    if (!onMain || !listCamp || !campCentre) return kDebrisEngine;
    out[0] = listX; out[2] = listZ;
    return kDebrisForced;
}

/* T-1429 design A1 (owner 1777 / 1788; F1591 / F1592) - THE CAMP PIECES ARE KEPT IN THE ENGINE'S OWN AREA SAVE. A camp piece (furniture,
   a small building or a box the camp maker 0x92F250 makes, Building+0x241 = 1, decomp_92f250:293-298) is left out of the engine's
   one-area save by the buildings' 'needs saving' check 0x54F690 (decomp_54f690:27-40: a stricter path), and the furniture step lays a
   new random set on every visit - so the area record (that save file) carried none, a joiner got none and every visit laid a
   different set. Two halves, one switch (both hooks in, or neither):
   (1) SAVE: in an area save (the save-file name passed in is empty - decomp_36dca0:133-146; the full save calls it so too) a camp
       piece that is not destroyed (+0x1A1) answers 'yes'; it is written with its flags (bit value 4 = +0x241, 0x551890:174) and comes
       back as a camp piece on load (0x5520E0:132). Every other answer is the engine's.
   (2) STEP: design (b) (camplaid.h, F1600) decides each furniture step by its nest entry's key and the area's camp mark - A1's
       250-unit 'pieces stand near the point' stand-in is gone (review F1597). A step that makes nothing sets the camp maker's count
       to 0 (the maker frees its list as usual, decomp_92f250:392-397) and, on the main thread, holds the area's first-load byte at 0
       for the call, so the engine leaves out its loose 'debris' and 'loot spawn' items (camplaid.h CampStepMakesLoose); only its
       ground meshes are made. */
/* x / z within r (inclusive) - the step line's count of the pieces a step made around its point */
inline int CampPieceNear(float px, float pz, float bx, float bz, float r)
{
    const float dx = bx - px, dz = bz - pz;
    return (dx * dx + dz * dz <= r * r) ? 1 : 0;
}
/* the 'needs saving' answer: 1 save, 0 not. engine = the engine's own answer (kept whenever it is 'yes'). */
inline int CampPieceSaveAnswer(int keepOn, int nameEmpty, int campPiece, int destroyed, int engine)
{
    if (engine) return 1;
    return (keepOn && nameEmpty && campPiece && !destroyed) ? 1 : 0;
}
/* the camp maker's count during a step: 0 while the step is skipped (main thread, inside that step), else the engine's own */
inline unsigned long long CampMakeCount(int skipping, unsigned long long engineCount) { return skipping ? 0ULL : engineCount; }

}   // namespace campg

#endif   // COOP_COMMON_CAMPGAME_H

#pragma once
// reportlog.h - T-1623 (owner 2144, 2026-12-20): THE SIX RELEASE LOG LINES a bug report needs, built here so the offline suite pins
// each line's words and fields and each gate's key. The plugin writes every line in BOTH builds through a gate of its own site
// (coop_log.h QuietLogDecide: up to 5 full lines per key a minute, then one count line a minute). LOG ONLY: nothing here, and nothing
// at the sites, changes what the game does. PURE: no engine, no plugin types. C++03 (VS2010 v100).
//   [STEAL] take        items.cpp detour_rclickTrade / detour_guiPlace, after the engine's move, only when the engine's stealing
//                       answer for the move (0x710B70, read in policy.cpp detour_StealFlag during the move) was 1
//   [STEAL] window      policy.cpp detour_KitShowTrade, where the mod skips, diverts or changes the window of another player's thing
//   [DOOR] unlocked     doors.cpp DoorApplyLock, after an unlock step this game's applier made moved the lock word
//   [DOOR] open refused doors.cpp DoorOpenActRun, the lock-test action whose run set the opener's cancel flag (+0x26D 0 -> 1)
//   carry let-go tail   spawn.cpp CarryWatchTick's "own let go" line, from the put-down memo handoff.cpp detour_lhDropped fills
//   [LAIR] pack made    store.cpp detour_squadFill (the game's fill) and detour_loadFromDisk (a record read in), for a nest's squad
//   [PUPPET] gave up    replicate.cpp, beside each "catch-up GIVING UP" line: the owner's slot and its last report's age
//   [WALL] inside       replicate.cpp's own-character move send, when the character enters a new cell: build.cpp BdWallInsideNote

#include <string>
#include <cmath>
#include "logbudget.h"     /* swlogbudget::KeyOf */
#include "thingaccess.h"   /* swaccess: the owner classes and the window answers */

namespace swreportlog {

/* ---- the text helpers (no sprintf: the same words on every compiler) ---- */
inline std::string Dec(long long v)
{
    char b[24];
    int i = 23;
    b[i] = 0;
    const bool neg = v < 0;
    unsigned long long u = neg ? (unsigned long long)(-(v + 1)) + 1ULL : (unsigned long long)v;
    do { b[--i] = (char)('0' + (int)(u % 10ULL)); u /= 10ULL; } while (u != 0 && i > 1);
    if (neg) b[--i] = '-';
    return std::string(b + i);
}
/* one decimal place, rounded half away from zero ("-0.0" is written "0.0") */
inline std::string Tenths(double v)
{
    if (!(v == v)) return "nan";
    if (v > 1e15 || v < -1e15) return "far";
    const long long t = (long long)std::floor(std::fabs(v) * 10.0 + 0.5);
    const std::string s = Dec(t / 10) + "." + Dec(t % 10);
    return (v < 0.0 && t != 0) ? "-" + s : s;
}
inline std::string Hex(unsigned long long v)
{
    const char* const d = "0123456789ABCDEF";
    char b[20];
    int i = 19;
    b[i] = 0;
    do { b[--i] = d[(int)(v & 0xFULL)]; v >>= 4; } while (v != 0 && i > 0);
    return std::string(b + i);
}
/* a compiler class name as RTTI stores it (".?AVTaskFollow@@") without its marks ("TaskFollow"); "" stays "" */
inline std::string ClassShort(const std::string& rtti)
{
    std::string s = rtti;
    if (s.compare(0, 4, ".?AV") == 0 || s.compare(0, 4, ".?AU") == 0) s = s.substr(4);
    if (s.size() >= 2 && s.compare(s.size() - 2, 2, "@@") == 0) s = s.substr(0, s.size() - 2);
    return s;
}

/* ---- 1. STEAL ---- */
enum { kRoadRClick = 0, kRoadDrag = 1 };
inline const char* RoadName(int road) { return road == kRoadDrag ? "drag" : "rclick"; }
/* the thing-access class (swaccess::Who), as the line says it; -1 = not judged (the mod's table was not asked) */
inline const char* ClassName(int who)
{
    switch (who)
    {
    case swaccess::kNotPlayer: return "notPlayer";
    case swaccess::kOwn: return "own";
    case swaccess::kTeam: return "team";
    case swaccess::kFriendAllowed: return "friendAllowed";
    case swaccess::kFriendRefused: return "friendRefused";
    case swaccess::kStranger: return "stranger";
    default: return "unjudged";
    }
}
/* the move's result: the right-click's TradeResult 11 is the engine's refusal (a side has no inventory); otherwise `moved` - the
   right-click's TradeResult was 0 (the engine's OK), or the drag's cursor item emptied or changed */
inline const char* ResultName(int road, int result, int moved)
{
    if (road == kRoadRClick && result == 11) return "refused";
    return moved != 0 ? "moved" : "nothing moved";
}
/* the take line is written only for a move the engine answered 'stealing' for (after the mod's own answer) - never for an ordinary
   trade, loot of the player's own or a teammate's thing */
inline int StealTakeDue(int stealing) { return stealing == 1 ? 1 : 0; }
/* the gate key of both steal lines: the thief's (or the player's) uid; 0 = one key for every unnamed thief */
inline unsigned long long StealKey(unsigned int uid) { return (unsigned long long)uid; }
/* stealing: the answer the move used; engine: the engine's own answer before the mod's (1 / 0, -1 unread) */
inline std::string StealTakeLine(unsigned int thiefUid, const std::string& from, const std::string& owner, const std::string& sid, int n,
                                 int road, int stealing, int engine, int modClass, int result, int moved)
{
    return "[STEAL] take thief uid=" + Dec((long long)thiefUid) + " from=" + (from.empty() ? std::string("unread") : from)
           + " owner=" + (owner.empty() ? std::string("unread") : owner) + " item='" + sid + "' n=" + Dec((long long)n)
           + " road=" + RoadName(road) + " stealing=" + Dec((long long)stealing) + " engine=" + Dec((long long)engine)
           + " modClass=" + ClassName(modClass) + " result=" + Dec((long long)result) + "," + ResultName(road, result, moved);
}
/* the window the mod chose (swaccess::WindowFor, or the engine's own type number) */
inline std::string WindowName(int want)
{
    if (want == swaccess::kTradeNever) return "loot";
    if (want == swaccess::kNoWindow) return "none";
    if (want == swaccess::kTradeWin) return "trade";
    if (want == 1) return "shop";
    return "engine" + Dec((long long)want);
}
enum { kModSkipped = 0, kModDiverted = 1, kModOpened = 2 };
inline const char* ModName(int mod) { return mod == kModSkipped ? "skipped" : (mod == kModDiverted ? "diverted" : "opened"); }
/* the window line is written where the mod changed the engine's window for another player's thing: no window (skipped), the mod's
   TRADE window instead (diverted), or a different window type than the call asked (opened) */
inline int StealWindowDue(int askedType, int want, int mod)
{
    if (mod == kModSkipped || mod == kModDiverted) return 1;
    return (mod == kModOpened && want != askedType) ? 1 : 0;
}
inline std::string StealWindowLine(unsigned int playerUid, const std::string& thing, int who, int character, int down, int askedType,
                                   int want, int mod)
{
    return "[STEAL] window player uid=" + Dec((long long)playerUid) + " thing=" + (thing.empty() ? std::string("unread") : thing)
           + " class=" + ClassName(who) + " character=" + Dec((long long)character) + " down=" + Dec((long long)down)
           + " asked=" + WindowName(askedType) + " want=" + WindowName(want) + " mod=" + ModName(mod);
}

/* ---- 2. DOORS ---- */
inline std::string DoorUnlockLine(const std::string& key, long before, long after, long holderWord)
{
    return "[DOOR] unlocked by this game's applier key=" + key + " lockWord " + Dec((long long)before) + "->" + Dec((long long)after)
           + " holderWord=" + Dec((long long)holderWord);
}
/* the unlock line is due when the step was an unlock and the word it left differs from the word before it */
inline int DoorUnlockDue(int wasUnlockStep, long before, long after) { return (wasUnlockStep != 0 && before != after) ? 1 : 0; }
/* the opener's cancel flag (+0x26D: 1 / 0, -1 unread) before and after the lock-test action: the engine's locked-door branch is the
   action's only writer of it (decomp_3370b0: FUN_140019538 sets it and returns); a refusal by the mod's own Owner-only rule inside the
   same action (detour_openDoor) sets it too and has its own line, so it is left out (byMod 1) */
inline int DoorRefusedDue(int before, int after, int byMod) { return (before == 0 && after == 1 && byMod == 0) ? 1 : 0; }
enum { kOpenerUnread = 0, kOpenerMine = 1, kOpenerOther = 2 };   /* doors.cpp kOpenerNone / kOpenerMine / kOpenerOther */
inline const char* OpenerName(int cls) { return cls == kOpenerMine ? "mine" : (cls == kOpenerOther ? "other" : "unread"); }
/* the action runs on the AI worker thread as often as the main thread: the door is found there only by an engine lookup of the task's
   hand (0x9F8050), which this line does not make, so the door and its lock word are not named */
inline std::string DoorRefusedLine(unsigned int openerUid, int openerCls)
{
    return "[DOOR] open refused by a lock door=unread lockWord=unread opener uid=" + Dec((long long)openerUid) + " " + OpenerName(openerCls)
           + " (the engine's lock test ended the opener's order: cancel 0->1)";
}
/* the refused line's gate key: the opener's uid (0 = one key for every opener with no uid) */
inline unsigned long long DoorRefusedKey(unsigned int openerUid) { return (unsigned long long)openerUid; }

/* ---- 3. CARRY ---- */
/* the tail the "own let go" line adds: the carrier's task when the body was put down (its class), its goal now, and the engine code
   that put it down (the caller's address in the game's image); found 0 = no put-down was seen for this carrier and body */
inline std::string CarryLetGoTail(int found, const std::string& taskClass, const std::string& goal, unsigned long long callerRva)
{
    return " task=" + (taskClass.empty() ? std::string("none") : ClassShort(taskClass)) + " goal='" + goal + "' caller="
           + (found == 0 ? std::string("none") : (callerRva == 0 ? std::string("outside") : "0x" + Hex(callerRva)));
}
/* the put-down memo's match: the same carrier and body, and at most kCarryMemoMs old */
const unsigned int kCarryMemoMs = 5000u;
inline int CarryMemoMatches(unsigned int rowCarrier, unsigned int rowBody, unsigned int rowAt, unsigned int carrier, unsigned int body,
                            unsigned int now)
{
    return (rowCarrier != 0 && rowCarrier == carrier && rowBody == body && (unsigned int)(now - rowAt) <= kCarryMemoMs) ? 1 : 0;
}

/* ---- 4. LAIRS ---- */
enum { kLairGameNew = 0, kLairGameRestock = 1, kLairRecord = 2 };
inline const char* LairRoadName(int road) { return road == kLairGameRestock ? "game-restock" : (road == kLairRecord ? "record" : "game-new"); }
/* a squad's pack line: only a squad whose home town is a nest (swclearnear::HomeKind's kHomeBase = 2) */
inline int LairDue(int homeKind) { return homeKind == 2 ? 1 : 0; }
inline unsigned long long LairKey(const std::string& lair) { return swlogbudget::KeyOf(lair.c_str()); }
/* men: the squad's characters as the fill or the read left them. The dead men a record names and the ones that came back alive are
   not read here (the record's people are not compared with the squad's at the fill): written as unread */
inline std::string LairLine(const std::string& squadId, const std::string& lair, int road, int men)
{
    return "[LAIR] pack made squad=" + (squadId.empty() ? std::string("unread") : squadId) + " lair='" + lair + "' road=" + LairRoadName(road)
           + " men=" + Dec((long long)men) + " deadInRecord=unread backAlive=unread";
}

/* ---- 5. UNMOVED COPIES ---- */
/* agoSec < 0: no owner report since the copy was made */
inline std::string GaveUpOwnerLine(unsigned int uid, int ownerSlot, double agoSec)
{
    return "[PUPPET] catch-up gave up uid=" + Dec((long long)uid) + " owner slot=" + Dec((long long)ownerSlot) + " lastOwnerReport="
           + (agoSec < 0.0 ? std::string("none") : Tenths(agoSec) + " s ago") + " (log only: nothing is asked of the owner)";
}

/* ---- 6. WALLS ---- */
/* the cell a character stands in: kWallCell units a side on the ground plane; the wall test runs only when this changes */
const float kWallCell = 4.0f;
inline int WallCellOf(float v) { return (int)std::floor((double)v / (double)kWallCell); }
inline int WallCellChanged(int haveOld, int oldX, int oldZ, int newX, int newZ) { return (haveOld == 0 || oldX != newX || oldZ != newZ) ? 1 : 0; }
/* a point inside a building's box as the engine stores it (+0x27C: centre x, y, z, then half-size x, y, z); a box with a half-size
   not above 0 is no box */
inline int WallInsideBox(const float* box, float x, float y, float z)
{
    if (box == 0 || !(box[3] > 0.0f) || !(box[4] > 0.0f) || !(box[5] > 0.0f)) return 0;
    return (std::fabs(x - box[0]) <= box[3] && std::fabs(y - box[1]) <= box[4] && std::fabs(z - box[2]) <= box[5]) ? 1 : 0;
}
inline unsigned long long WallKey(unsigned int uid, const std::string& pieceKey)
{
    return swlogbudget::KeyOf(pieceKey.c_str()) ^ ((unsigned long long)uid * 0x9E3779B97F4A7C15ULL);
}
inline std::string WallLine(unsigned int uid, const std::string& piece, int built, int solid, float fx, float fy, float fz,
                            const std::string& goal, int placedByMod)
{
    return "[WALL] inside uid=" + Dec((long long)uid) + " piece=" + piece + " built=" + Dec((long long)built) + " walkMap="
           + (solid != 0 ? "solid" : "notSolid") + " from=" + Tenths(fx) + "," + Tenths(fy) + "," + Tenths(fz) + " goal='" + goal
           + "' placedByMod=" + Dec((long long)placedByMod) + " (test: the piece's axis-aligned box)";
}

/* ======== T-1633 (owner 2162, 2026-12-21): two more release log lines. LOG ONLY, as above. ========
   [STUCK]           replicate.cpp StuckWatch, on the 12-frame send pass, for this game's own player characters: checked once
                     kStuckSettleMs after a character is first seen in this world (a load, or a new character) and each time it
                     stops moving (it moved between two passes, then did not)
   far SNAP tail     replicate.cpp's [PUPPET] far SNAP line: the holding game's report gap on its own clock (every MOVE carries
                     the holder's clock stamp) and this game's smoothed arrival gap. The holder's frame time is NOT on the wire;
                     at normal speed one report is every 12 of the holder's frames (replicate.cpp kSendEveryTicks); for
                     a moving character of the holder's player at the latest 0.2 s after its last (followplay::SendPassStep). */

/* ---- 7. STUCK: A PLAYER'S CHARACTER BELOW THE GROUND OR INSIDE A BUILDING'S BOX ---- */
const float kStuckBelowMargin = 10.0f;            /* feet more than this (1 m) under the terrain height = below the ground */
const unsigned int kStuckSettleMs = 10000u;       /* the load check waits this long after a character is first seen */
const float kStuckMoveEps = 0.5f;                 /* moved between two passes: more than this on x or z */
const int kStuckLinesPerWindow = 10;              /* lines written in full per window, all characters together */
const unsigned int kStuckWindowMs = 60000u;
enum { kStuckBelowGround = 1, kStuckInBuilding = 2 };
enum { kStuckAtNone = 0, kStuckAtLoad = 1, kStuckAtStop = 2 };
enum { kStuckLogNone = 0, kStuckLogWrite = 1, kStuckLogCapped = 2, kStuckLogFreed = 3, kStuckLogBoxOnly = 4 };
/* one character's watch row (POD; zeroed = empty). ch: the character object it was made for - a new object (a load) starts it over */
struct StuckRow { unsigned int uid; const void* ch; int flagged, moving, settled; float lx, lz; unsigned int seenAt; };
/* the rate cap across all characters */
struct StuckCap { unsigned int windowAt; int inWindow; int started; };
/* the check moment for one pass: kStuckAtLoad once, kStuckSettleMs after the row was (re)made; then kStuckAtStop on each pass
   that follows a moving pass without moving itself (a stop before the load check is covered by it) */
inline int StuckCheckDue(StuckRow* r, unsigned int uid, const void* ch, float x, float z, unsigned int now)
{
    if (r->uid != uid || r->ch != ch)
    {
        r->uid = uid; r->ch = ch; r->flagged = 0; r->moving = 0; r->settled = 0; r->lx = x; r->lz = z; r->seenAt = now;
        return kStuckAtNone;
    }
    const int moved = (std::fabs(x - r->lx) > kStuckMoveEps || std::fabs(z - r->lz) > kStuckMoveEps) ? 1 : 0;
    r->lx = x; r->lz = z;
    if (r->settled == 0)
    {
        if ((unsigned int)(now - r->seenAt) < kStuckSettleMs) { r->moving = moved; return kStuckAtNone; }
        r->settled = 1; r->moving = moved;
        return kStuckAtLoad;
    }
    if (moved != 0) { r->moving = 1; return kStuckAtNone; }
    if (r->moving != 0) { r->moving = 0; return kStuckAtStop; }
    return kStuckAtNone;
}
/* the building search (a walk of the loaded buildings) runs only when the engine's walk has the character on no walking-map piece */
inline int StuckNeedsBuildingWalk(int keyRead, int walkKey) { return (keyRead == 1 && walkKey == -1) ? 1 : 0; }
/* what the check found: terrainRead 1 = terrainY holds the terrain height; keyRead 1 = walkKey holds the body's walking-map piece
   (-1 = none); inBox 1 = the point is inside a loaded building's box. 0 = free */
inline int StuckKind(int terrainRead, float y, float terrainY, int keyRead, int walkKey, int inBox)
{
    int k = 0;
    if (terrainRead == 1 && y < terrainY - kStuckBelowMargin) k |= kStuckBelowGround;
    if (StuckNeedsBuildingWalk(keyRead, walkKey) == 1 && inBox == 1) k |= kStuckInBuilding;
    return k;
}
/* the decision: one line per character until a check finds it free (kStuckLogFreed, no line). Only a below-the-ground result is
   written in full: at most kStuckLinesPerWindow lines a window, the rest kStuckLogCapped. A result that is only inside a building's
   box is kStuckLogBoxOnly - kept in the recent-lines record, never written in full, and not counted against the window (on open
   ground and indoors the walking map often has no piece, so the box test alone would flood the log: review fold 2). Either way the
   character is marked (flagged 1 = below the ground, 2 = only inside a box), so it makes one line however often it is checked; one
   marked 2 that is then below the ground still makes that line */
inline int StuckLogDecide(StuckRow* r, StuckCap* cap, int kind, unsigned int now)
{
    if (kind == 0)
    {
        if (r->flagged != 0) { r->flagged = 0; return kStuckLogFreed; }
        return kStuckLogNone;
    }
    const int below = (kind & kStuckBelowGround) != 0 ? 1 : 0;
    if (r->flagged == 1 || (r->flagged == 2 && below == 0)) return kStuckLogNone;
    r->flagged = below != 0 ? 1 : 2;
    if (below == 0) return kStuckLogBoxOnly;
    if (cap->started == 0 || (unsigned int)(now - cap->windowAt) >= kStuckWindowMs) { cap->started = 1; cap->windowAt = now; cap->inWindow = 0; }
    if (cap->inWindow >= kStuckLinesPerWindow) return kStuckLogCapped;
    ++cap->inWindow;
    return kStuckLogWrite;
}
inline std::string StuckWhere(int kind)
{
    if (kind == (kStuckBelowGround | kStuckInBuilding)) return "below-ground,inside-building-box";
    if (kind == kStuckBelowGround) return "below-ground";
    if (kind == kStuckInBuilding) return "inside-building-box";
    return "free";
}
/* building / buildingKey: "" = none found (or not searched: the body is on a walking-map piece) */
inline std::string StuckLine(unsigned int uid, int kind, int at, float x, float y, float z, int terrainRead, float terrainY, int keyRead,
                             int walkKey, const std::string& building, const std::string& buildingKey, int ragdoll)
{
    return "[STUCK] uid=" + Dec((long long)uid) + " where=" + StuckWhere(kind) + " at=" + (at == kStuckAtLoad ? "load" : "stop")
           + " pos=" + Tenths(x) + "," + Tenths(y) + "," + Tenths(z) + " ground=" + (terrainRead == 1 ? Tenths(terrainY) : std::string("unread"))
           + " walkMap=" + (keyRead != 1 ? std::string("unread") : (walkKey == -1 ? std::string("none") : "piece " + Dec((long long)walkKey)))
           + " building='" + building + "' key=" + (buildingKey.empty() ? std::string("none") : buildingKey) + " ragdoll="
           + Dec((long long)(ragdoll != 0 ? 1 : 0)) + " (log only; once until it is free)";
}

/* ---- 8. FAR JUMP-BACK: THE HOLDING GAME'S SIDE ---- */
/* one copy's holder report gap, on the holder's own clock (the MOVE's stamp, ms, wraps at 32 bits) */
const unsigned int kHolderGapMaxMs = 5000u;   /* a longer gap is a pause in the reports, not their cadence: not counted */
struct HolderGap
{
    int have; unsigned int lastStamp; unsigned int lastGapMs; double avgMs;
    HolderGap() : have(0), lastStamp(0), lastGapMs(0), avgMs(0.0) {}
};
/* a stamp the same as or older than the newest one seen (a report out of order) changes nothing */
inline void HolderGapStep(HolderGap* g, unsigned int stampMs)
{
    if (g->have == 0) { g->have = 1; g->lastStamp = stampMs; return; }
    const unsigned int d = stampMs - g->lastStamp;
    if (d == 0 || d >= 0x80000000u) return;
    g->lastStamp = stampMs;
    if (d > kHolderGapMaxMs) return;
    g->lastGapMs = d;
    g->avgMs = (g->avgMs <= 0.0) ? (double)d : g->avgMs * 0.8 + (double)d * 0.2;
}
/* the far SNAP line's tail; arrivalSec: this game's smoothed gap between the copy's reports as they arrive (<= 0 = none yet) */
inline std::string HolderTail(const HolderGap& g, double arrivalSec)
{
    return " holderReportGap[lastMs,avgMs]=" + (g.avgMs > 0.0 ? Dec((long long)g.lastGapMs) + "," + Tenths(g.avgMs) : std::string("none,none"))
           + " (holder's clock; 12 of its frames a report at normal speed, a player's own at most 0.2 s, one who stands 1 s) arrivalGapAvgMs="
           + (arrivalSec > 0.0 ? Tenths(arrivalSec * 1000.0) : std::string("none"));
}

/* ---- 9. FOOD: A PLAYER'S CHARACTER WHOSE 'GETTING FOOD' CHECK SAID NO (T-1633 b) ----
   The check (row GetFoodCheck: 1.0.65 0x59B140, 1.0.68 0x59BBD0, decomp_59b140.txt) answers a FLOAT (xorps xmm0 / movss xmm0 then
   ret, Confirmed from its bytes); 0.0 is its no. Its own roads to 0.0 (Read): the eater's record (+0x18) has no town (+0x88) -
   :16-19; the town's faction (vt+0x58) is not the eater's and the town's test (vt+0x2C0) says no - :34-39; a town state test
   (vt+0x2F0) - :46; else the answer of its tail call (vt+0xC8, not decompiled here). policy.cpp's hook (detour_FoodCheck) returns the
   check's answer unchanged; on a 0.0 for a hungry player's character (its faction holds a player interface, +0x250)
   it queues a fixed-size note; the main thread writes the line. */
enum { kFoodNone = 0, kFoodNoTown = 1, kFoodOtherTown = 2, kFoodLaterNo = 3, kFoodOutsideRadius = 4,
       kFoodTownTook = 5 };   /* kFoodTownTook: no refusal - a town took this player's faction (FoodTownTookLine) */
/* ANY THREAD, from the hook's reads. answerZero: the check answered 0.0; eaterPlayer: 1 = the eater's faction is a player's (-1
   unread, 0 not: never noted); haveTown: the eater's record names a town; townOwnOrMate: the town's faction is the eater's own or a
   teammate's (the gate-2 cells), or the eater's faction is in the town's set. kFoodLaterNo: hungry, in such a town, and the check still said no - the town state
   test :46 or the tail's answer (the hunger need 0x5972A0 and what follows it; not told apart here) */
inline int FoodRefusalReason(int answerZero, int eaterPlayer, int haveTown, int townOwnOrMate)
{
    if (answerZero == 0 || eaterPlayer != 1) return kFoodNone;
    if (haveTown == 0) return kFoodNoTown;
    if (townOwnOrMate == 0) return kFoodOtherTown;
    return kFoodLaterNo;
}
/* review fold 1: ONLY A HUNGRY CHARACTER'S NO IS NOTED. The check's no-town and other-town answers come before any hunger read, so
   a well-fed character away from its town is refused on every check. The hunger need (the check's tail, AI vt+0xC8 = 1.0.65 0x5972A0
   / 1.0.68 0x597D30, build/decomp_5972a0.txt:13) goes on only when the float at [AI+0x318]+0x60 is at or below the limit the game
   keeps at 1.0.65 0x16EECA0 / 1.0.68 0x16EFDD0 (2.4; row FoodNeedHungerLimit, its `comiss` Confirmed from both executables' bytes);
   above it the need answers 0. hungerRead: 1 = hunger holds that float; an unread value or limit (or NaN) is not hungry. */
inline int FoodHungry(int hungerRead, float hunger, int limitRead, float limit)
{
    return (hungerRead == 1 && limitRead == 1 && hunger <= limit) ? 1 : 0;
}
/* MAIN THREAD: a no-town no is 'outside the radius' when the nearest town of the eater's faction (or a teammate's) exists and does not
   cover the spot at the town update's own scale (1.25, TownContainsPoint) */
inline int FoodRefineNoTown(int reason, int nearestFound, int nearestCovers)
{
    return (reason == kFoodNoTown && nearestFound == 1 && nearestCovers == 0) ? kFoodOutsideRadius : reason;
}
inline const char* FoodReasonName(int r)
{
    return r == kFoodNoTown ? "no-town" : r == kFoodOtherTown ? "other-faction-town" : r == kFoodLaterNo ? "later-no"
         : r == kFoodOutsideRadius ? "outside-town-radius" : "none";
}
/* whose game the town belongs to: this game's player faction, a teammate's, another player's, an NPC faction's */
enum { kFoodTownNone = 0, kFoodTownThis = 1, kFoodTownMate = 2, kFoodTownPlayer = 3, kFoodTownNpc = 4 };
inline int FoodTownGame(int haveTown, int isLocal, int isMate, int isPlayer)
{
    if (haveTown == 0) return kFoodTownNone;
    if (isLocal == 1) return kFoodTownThis;
    if (isMate == 1) return kFoodTownMate;
    return isPlayer == 1 ? kFoodTownPlayer : kFoodTownNpc;
}
inline const char* FoodTownGameName(int g)
{
    return g == kFoodTownThis ? "this-game" : g == kFoodTownMate ? "teammate" : g == kFoodTownPlayer ? "other-player" : g == kFoodTownNpc ? "npc" : "none";
}
/* once per character per reason: said = the reasons already written for this character (bit per reason) */
inline int FoodOnceDue(unsigned int* said, int reason)
{
    if (said == 0 || reason <= kFoodNone || reason > kFoodOutsideRadius) return 0;
    const unsigned int bit = 1u << reason;
    if ((*said & bit) != 0) return 0;
    *said |= bit;
    return 1;
}
/* THE NOTE RING (policy.cpp FoodNoteRefusal writes, FoodDrain reads on the main thread). A writer takes index head++ and writes slot
   index % cap, its seq 0 while written and index + 1 when done. The reader keeps tail. When more than cap notes were queued since the
   last drain, the oldest are gone (their slots reused): the tail skips to head - cap and they are counted lost. Returns the count
   skipped. */
inline long long FoodRingCatchUp(long long head, long long* tail, int cap)
{
    if (tail == 0 || cap <= 0 || head - *tail <= (long long)cap) return 0;
    const long long lost = head - *tail - (long long)cap;
    *tail = head - (long long)cap;
    return lost;
}
/* one slot at the tail: kFoodSlotWait = still being written (the next drain), kFoodSlotTake = this note, kFoodSlotLost = a later
   note took the slot (counted lost, skipped) */
enum { kFoodSlotWait = 0, kFoodSlotTake = 1, kFoodSlotLost = 2 };
inline int FoodSlotRead(long long seq, long long tail)
{
    if (seq < tail + 1) return kFoodSlotWait;   /* 0, or the slot's earlier note: the writer that took this index has not reached it yet */
    return seq == tail + 1 ? kFoodSlotTake : kFoodSlotLost;
}
/* the off-thread repeat filter's key: the character's address (aligned to 8) with the reason in its low bits */
inline unsigned long long FoodSeenKey(unsigned long long ch, int reason) { return (ch & ~7ULL) | (unsigned long long)(reason & 7); }
inline int FoodSeenSlot(unsigned long long key, int cap) { return cap > 0 ? (int)(((key >> 3) ^ (key >> 13)) % (unsigned long long)cap) : 0; }
/* nearestDist < 0: no nearest town of its side measured (written only for outside-town-radius) */
inline std::string FoodLine(unsigned int uid, int reason, const std::string& town, int townGame, const std::string& townFaction,
                            const std::string& eaterFaction, float x, float y, float z, const std::string& nearest, double nearestDist)
{
    std::string s = "[FOOD] refused uid=" + Dec((long long)uid) + " reason=" + FoodReasonName(reason) + " town='" + town + "' townGame="
                    + FoodTownGameName(townGame) + " townFaction='" + townFaction + "' eaterFaction='" + eaterFaction + "' pos=" + Tenths(x)
                    + "," + Tenths(y) + "," + Tenths(z);
    if (reason == kFoodOutsideRadius) s += " nearest='" + nearest + "' dist=" + (nearestDist >= 0.0 ? Tenths(nearestDist) : std::string("unread"));
    return s + " (the game's 'Getting food' check said no; log only)";
}
/* an NPC town took this player's faction because their character (uid) stands in a teammate's house there (teamstub.h MateHouseTownStep) */
inline std::string FoodTownTookLine(unsigned int uid, const std::string& town, const std::string& townFaction, const std::string& houseFaction)
{
    return "[FOOD] town='" + town + "' townFaction='" + townFaction + "' now counts this player's faction among its own: uid=" + Dec((long long)uid)
           + " stands in a teammate's house there, houseFaction='" + houseFaction + "' (they may eat in this town, as the house's owner may)";
}

}   /* namespace swreportlog */

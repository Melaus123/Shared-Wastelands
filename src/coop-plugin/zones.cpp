// zones.cpp - M-A step 1. See zones.h.
#include "zones.h"
#include "addresses.h"   /* P8h: kXxxRva below is filled from the address table, not hard-coded */
#include "store.h"   /* StoreSendAreas, StoreRelayLinked (decision 32) */
#include "ai_spike.h"      // GetTarget(): the watched player character (P006)
#include "soak.h"   /* T-1576: GameplayRunning */
#include "config.h"   /* T-1576: ConfigRole */
#include "../common/areawatch.h"   /* T-1576 (F2445): the joiner's no-report line - its gates, its once-a-minute rule, the pick's refusals in words */
#include "net/session.h"
#include "playerfaction.h"   // LocalPlayerFaction (the ownbuilding lever)
#include "replicate.h"       // E25: PeerPlayerPosition - where the OTHER player was last seen
#include "handoff.h"   /* T-1008 fold: SquadHoldsLiveCopy - the keep-check hook spares only a squad holding a live copy */
#include "../common/squadwriter.h"   /* M7a3f5 [m7a3f5-zc0]: PutAwayOtherKeeps, swept by the offline suite */
#include "../common/areadrop.h"   /* W1-b (review 2026-09-22 H2/H3): the effective area map as a pure function, swept by the offline suite */
#include "../common/areaaway.h"   /* T-1587 (F2577): the AREAMAP's away trailer - areas the world server keeps for a game cut off with them open */
#include "../common/orphanhold.h"   /* T-306 (owner decision 226; fold 1): when an orphaned zone tick sends its player sector as unknown, swept by the offline suite */
#include "../common/townverwire.h"   /* TvKey - the placed-town key the world server stores */
#include "../common/townrefill.h"   /* PlacedTown - TownPlacedList */
#include "../common/presence.h"   /* M11 C1: is another player in this world - the old link or the roster (PresenceDecide) */
#include "../common/peergone.h"   /* M8 review F9: the loaded-bit rule of a departure (PeerGoneMaskBits), swept by the offline suite */
#include "../common/arealook.h"   /* AreaNearKey, StampAdd: a lookup in an area that is not loaded, and the building list kept while nothing changed */
#include "../common/loadedzones.h"   /* the loaded set from the engine's active-zone list (SectorOfZoneAt, Normalise, CountSources), swept by the offline suite */
#include "../common/liveowner.h"   /* EngineKeepsAt - the engine's keep rule, swept by the offline suite */
#include "../common/townnear.h"   /* T-795 step 4: the townnear reply line, swept by the offline suite */
#include "../common/groundsync.h"   /* T-1100: GsHolderStep - the holder before this game per area, swept by the offline suite */
#include "../common/zonerec.h"   /* T-1322: ZoneLastHolderState / ZoneGivenUpAt - who was last in charge of an area nobody holds, swept by the offline suite */
#include "../common/fartown.h"   /* T-1469: the far town model line - its timing, cap and text, swept by the offline suite */
#include "coop_log.h"
#include "hooks.h"   /* T-1442 step 1b: coop::AddHook for the area update 0xA0A960 */

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
static swlogbudget::Gate s_rlEarlyLines;   /* [ZONES] AREAS early */
namespace { swlogbudget::Gate g_qZonesPlayer; }   /* the release build's quiet-logging gates (coop_log.h SW_QUIETLOG) */
#include "game/Character.h"
#include "game/RootObjectBase.h"
#include "game/GameWorld.h"   /* recruit3: activeCharacters (recruitlist) */
#include "../common/recruitmult.h"   /* recruit3: RecruitSlotCount */
#include "game/lektor.h"   // F478 diagnostic: the engine fills a lektor of active zones
/* inv5: ZoneMapContent::items is read as a raw field at +0x110 (no ZoneMapContent class is declared) */
#include "game/hand.h"        /* inv5: hand::getItem */
#include <ogre/OgreVector3.h>
#include <Windows.h>
#include "handoverlog.h"   /* the [HANDOVER] area lines */
#include <map>
#include <vector>
#include <algorithm>
#include <sstream>
#include <cmath>
#include "../common/poskey.h"   /* the sector formula, shared with the world server's kept pieces */
#include <cstdlib>
#include <cstdio>

namespace coop {
std::string BdTownSizeText(void* t);   /* build.cpp: a town's radius, its size fields, player-faction mark and the keep-away's answer (townlist) */
void GroundAreaReportNote(int sx, int sy, int leaving);   /* T-1587 (T3453), items.cpp: before each AREAS report - a loaded area left out as leaving gets its close ground record now, from its holder */
namespace {

const float kSectorSize   = poskey::kSectorSize;     /* 4608 */
const float kSectorOrigin = poskey::kSectorOrigin;   /* 4608 * 32 */
unsigned long long kZoneManagerPtrRva = 0; static coop::AddrReg kZoneManagerPtrRva_reg("ZoneManagerPtr", &kZoneManagerPtrRva);   /* P8h: the address table fills this. Steam_1.0.65 0x2133960 */   // DAT_142133960: ZoneManager*
unsigned long long kIsZoneLoadedTRva = 0; static coop::AddrReg kIsZoneLoadedTRva_reg("IsZoneLoadedT", &kIsZoneLoadedTRva);   /* P8h: the address table fills this. Steam_1.0.65 0xA0D560 */    // bool ZoneManager::isZoneLoadedT(const Ogre::Vector3&) - resolver-verified
const int kRing = 3;                               // the 7x7 block around the watched character: probed only when the engine's zone list cannot be read, and the 'outside' count of the loaded-set line
const int kTickEvery = 118;                        // retired by P4s: the report is gated by the clock (review-p4o Q5: 118 frames is 10 s below 12 fps)

typedef bool (*IsZoneLoadedFn)(void* zoneManager, const Ogre::Vector3& pos);

std::string N(long long v) { std::ostringstream o; o << v; return o.str(); }
std::string F1(float v) { std::ostringstream o; o.precision(1); o << std::fixed << v; return o.str(); }
double NowSec() { static LARGE_INTEGER f; static bool have = false; if (!have) { QueryPerformanceFrequency(&f); have = true; } LARGE_INTEGER c; QueryPerformanceCounter(&c); return (double)c.QuadPart / (double)f.QuadPart; }   /* review-p4q: the frequency is a constant */

bool PlausiblePod(const void* p) { return p != 0 && (uintptr_t)p > 0x10000 && (uintptr_t)p < 0x00007FFFFFFFFFFFull; }

// POD SEH wrappers
// ZoneManager::getAllActiveZones(lektor<ZoneMap*>&) 0xA09840, ZoneMap::isActivationType(ZoneActivationType) 0xA07B70 (0 camera,
// 1 player character, 2 town), ZoneMap::getDeactivationCountdown 0xA084B0 = max(camera, player) countdown - address-table rows.
static unsigned long long kZnIsActivationTypeRva = 0; static coop::AddrReg kZnIsActivationTypeRva_reg("ZoneIsActivationType", &kZnIsActivationTypeRva);   /* stage 7/9: the address table fills this. Steam_1.0.65 0xA07B70 */
static unsigned long long kZnDeactivationCountdownRva = 0; static coop::AddrReg kZnDeactivationCountdownRva_reg("ZoneDeactivationCountdown", &kZnDeactivationCountdownRva);   /* stage 7/9: the address table fills this. Steam_1.0.65 0xA084B0 */
/* decision 1556: ZoneMap::activate's default lengths (camera, player character, town - DAT_1417477a0, read-only data) */
static unsigned long long kZnActivationDefaultsRva = 0; static coop::AddrReg kZnActivationDefaultsRva_reg("ZoneActivationDefaults", &kZnActivationDefaultsRva);   /* Steam_1.0.65 0x17477A0, 1.0.68 0x1748740 */
static unsigned long long kZnGetAllActiveZonesRva = 0; static coop::AddrReg kZnGetAllActiveZonesRva_reg("ZoneGetAllActiveZones", &kZnGetAllActiveZonesRva);   /* stage 7/9: the address table fills this. Steam_1.0.65 0xA09840 */
static unsigned long long kZnTownListRva = 0; static coop::AddrReg kZnTownListRva_reg("TownList", &kZnTownListRva);   /* stage 7/9: the address table fills this. Steam_1.0.65 0x21330A0 */
/* T-1442 step 1b (F1421): the engine's per-frame area update (one call per listed area per frame, main thread; 0 = the area was unloaded
   and removed) - hooked by detour_ZoneMapUpdate to raise the early area report's mark */
static unsigned long long kZnMapUpdateRva = 0; static coop::AddrReg kZnMapUpdateRva_reg("ZoneMapUpdate", &kZnMapUpdateRva);   /* Steam_1.0.65 0xA0A960, 1.0.68 0xA0B830 */
/* T-1008 (owner 1971 road b; F2319 / F2342): the squad's per-frame keep check (ActivePlatoon, its only caller the squad's frame update at
   ActivePlatoon::vftable +0x20; main thread) - hooked by detour_SquadKeepCheck to keep a stand-in squad in its own loaded area */
static unsigned long long kZnSquadKeepCheckRva = 0; static coop::AddrReg kZnSquadKeepCheckRva_reg("SquadKeepCheck", &kZnSquadKeepCheckRva);   /* Steam_1.0.65 0x4FE140, 1.0.68 0x4FEBD0 */
typedef void  (*GetAllActiveZonesFn)(void* zm, lektor<void*>* out);
typedef bool  (*IsActivationTypeFn)(void* zoneMap, int type);
typedef float (*DeactivationCountdownFn)(void* zoneMap);
int ReadZoneReasonPod(void* m, int* cx, int* cy, char* c, char* p, char* t, float* cd)
{
    if (kZnIsActivationTypeRva == 0 || kZnDeactivationCountdownRva == 0) return 0;
    __try
    {
        *cx = *(int*)((char*)m + 0x18); *cy = *(int*)((char*)m + 0x1C);
        IsActivationTypeFn isType = (IsActivationTypeFn)coop::AddrAbs(kZnIsActivationTypeRva);
        *c = isType(m, 0) ? 'c' : '-'; *p = isType(m, 1) ? 'p' : '-'; *t = isType(m, 2) ? 't' : '-';
        *cd = ((DeactivationCountdownFn)coop::AddrAbs(kZnDeactivationCountdownRva))(m);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int FillActiveZonesPod(void* zm, lektor<void*>* zones)
{
    if (kZnGetAllActiveZonesRva == 0) return 0;
    __try { ((GetAllActiveZonesFn)coop::AddrAbs(kZnGetAllActiveZonesRva))(zm, zones); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
// P6w (review-p6n HIGH-1). WHY THERE IS NO ACTIVITY TEST IN THE BUILDINGS WALK, written here because
// P6n put one in and it had to come out again.
//
// THE SHORT OF IT. Membership in the list `ZoneManager::getAllActiveZones` hands back already IS the
// liveness test. The test P6n added measured a KEEP-ALIVE LEASE, not destruction, so it could only ever
// withhold zones that were still loaded and still full of buildings. And the observation it was built on
// - F544(e)'s resolve of a zone-20.32 building at 256 s, 55 s after that zone's level data was written -
// is unexplained: F544 recorded it as unexplained and it is unexplained still, because the decompiles
// below say the active list cannot go stale on the ordinary path. P6n's comment here promoted it into
// "the shape this exists to make visible", which is an inference written as an observation.
//
// P6n's premise was that `ZoneManager::getAllActiveZones` 0xA09840 can hand back a zone the engine has
// stopped keeping, so the walk should ask `ZoneMap::isActivationType` 0xA07B70 before reading one. The first
// half is true: 0xA09840 applies no test at all - it walks the manager's own hash set and copies every node's
// key (build/decomp_a09840.txt, Confirmed). THE CONCLUSION IS NOT. `ZoneManager::deactivateZone` 0xA09BB0 is
// three statements (build/decomp_a09bb0.txt, Confirmed): ZoneMap::deactivate 0xA09620, then 0x9F0100 on the
// object at ZoneManager+0x168108. 0x9F0100 IS a boost unordered_set erase-by-key (build/decomp_9f0100.txt:
// it hashes *key, walks bucket [+0x38][idx], unlinks the node and frees it), and that container base is
// exactly the one 0xA09840 reads - +0x168120 bucket index, +0x168128 size, +0x168140 buckets. So an
// ordinarily unloaded zone is REMOVED FROM THE VERY LIST THIS WALK READS, in the same call that unloaded it.
// MEMBERSHIP IN THE LIST IS ALREADY THE LIVENESS TEST, and nothing needs to be asked on top of it. The one
// path that leaves an entry standing is `ZoneManager::deactivateAll` 0xA098E0, which walks the fixed 64x64
// array and never touches the set - but it also writes 0 to the ZoneMap's content pointer (*ZoneMap = 0), so
// ContentOfZonePod returns 0 and PlausiblePod skips it one line later, as it did before P6n.
//
// WHAT THE LEASE TEST ACTUALLY MEASURED, and why keeping it was worse than not having it. 0xA07B70 is
// `DAT_141680b38 < *(float*)(ZoneMap + 0xC0 + type*4)` (Confirmed from the bytes) and ZoneMap::activate
// 0xA0D6A0 writes that slot with a DURATION. It is a KEEP-ALIVE LEASE, not a record of destruction. The only
// zones it can answer 0 for are ones still in the manager's set, still holding their content and still full
// of buildings - a zone whose lease has run out but whose deactivateZone call has not happened yet. The walk
// therefore withheld LIVE zones from the box resolver, and the cost was a legitimate box move refused as
// `keyUnresolved` - the very symptom the effort exists to remove. It also disagreed, inside one commit, with
// the live area read the item layer had just been given: that reads the loaded byte at ZoneMap+0xB3 under the
// zone's own mutex (0xA0D560, Confirmed) and ZoneMap::deactivate clears +0xB1, so the two gates read two
// different fields and could not flip together.
//
// AND THE OBSERVATION IT WAS BUILT ON IS STILL UNEXPLAINED. F544(e) recorded that T230's boxtest resolved a
// building of zone 20.32 at 256 s although that zone's level data had been written at 200.9 s. P6n's comment
// promoted that into "the shape this exists to make visible" - an inference written as an observation. It is
// not evidence for a stale active list, because the decompiles above say the list cannot be stale on the
// ordinary path. Two explanations fit and NEITHER IS EXCLUDED: a [ZONE] save line is not an unload at all
// (ZoneMapContent::saveLevelData 0x36DCA0 has three callers - the unload, SaveManager's explicit save through
// 0x36E310, and the level editor's 0x36EAD0), and GameWorld::destroy 0x798F50 has a branch that QUEUES an
// object instead of destroying it, so a building can outlive the frame its zone was taken apart on. F544(e)
// stands as UNEXPLAINED, which is what it was recorded as.
//
// The engine's own lease is still readable where it belongs: the `buildings` command prints every listed
// zone's three reasons and its deactivation countdown, through ReadZoneReasonPod above.
// piece 3b levers (build/building-owner-read.md 3.2, Read): ZoneMap -> ? (the content is reached from the ZoneMap through the
// engine's ZoneMapContent+0xD0 back-pointer only; the forward link is ZoneMap+0x?? - not read), so the walk goes through the
// active zones' contents via ZoneManager::getAllActiveZones and each ZoneMap's content pointer read from the ZoneMap header:
// ZoneMap.h has `ZoneMapContent* content` - offset taken from the header at build time (kZoneMapContentOffset below).
// things = lektor<RootObject*> at ZoneMapContent+0x50 (count +0x58, array +0x60); getDataType = vtbl+0x20 (0 = BUILDING);
// getOwnerFaction = vtbl+0x58; setFaction(Faction*, ActivePlatoon*) = vtbl+0xA0; getPosition = vtbl+0x40 (Vector3* out).
typedef int    (*GetDataTypeFn)(void* obj);
typedef void*  (*GetFactionFn)(void* obj);
typedef void   (*SetFactionFn)(void* obj, void* faction, void* activePlatoon);
typedef void*  (*GetPositionFn)(void* obj, float* out);
int CopyStdStringPodZ(const char* s, char* buf, int cap)
{
    __try
    {
        const size_t len = *(const size_t*)(s + 0x10), res = *(const size_t*)(s + 0x18);
        const char* p = (res >= 16) ? *(const char* const*)s : s;
        size_t n = len; if (n > (size_t)(cap - 1)) n = (size_t)(cap - 1);
        for (size_t i = 0; i < n; ++i) buf[i] = p[i];
        buf[n] = 0; return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
long long g_leverReadFaults = 0;
void* ReadPtrAtPod(void** arr, unsigned k)
{
    __try { return arr[k]; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int ReadThingsPod(void* content, void*** arr, unsigned* n)
{
    __try { *n = *(unsigned*)((char*)content + 0x58); *arr = *(void***)((char*)content + 0x60); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int BuildingInfoPod(void* obj, void** faction, float* pos)
{
    __try
    {
        void** vt = *(void***)obj;
        if (((GetDataTypeFn)vt[4])(obj) != 0) return 0;          // vtbl+0x20: 0 = BUILDING
        *faction = ((GetFactionFn)vt[11])(obj);                   // vtbl+0x58
        float v[3] = { 0, 0, 0 }; ((GetPositionFn)vt[8])(obj, v); pos[0] = v[0]; pos[1] = v[1]; pos[2] = v[2];   // vtbl+0x40
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int SetBuildingFactionPod(void* obj, void* faction)
{
    __try { void** vt = *(void***)obj; ((SetFactionFn)vt[20])(obj, faction, 0); return 1; }   // vtbl+0xA0
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// ZoneMap+0x0 = ZoneMapContent* mapContent (ZoneManager.h) - Read from the header; the content's things list holds every loaded object
bool ReadPosition(::Character* c, float* x, float* y, float* z);   // defined below
void* ContentOfZonePod(void* zoneMap)
{
    __try { return *(void**)zoneMap; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
std::string FactionNamePod(void* f)
{
    if (!PlausiblePod(f)) return "<none>";
    char buf[96]; if (!CopyStdStringPodZ((const char*)f + 0x1A8, buf, 96)) return "<unreadable>";   // Faction::name +0x1A8
    return std::string(buf);
}
// `buildings`: every building in the active zones, counted by owner faction name, with the player's and the peer's named
std::string BuildingsReport(void* zm)
{
    static lektor<void*> zones; zones.clear();
    if (!FillActiveZonesPod(zm, &zones)) return "<getAllActiveZones faulted>";
    std::map<std::string, int> byOwner; int total = 0, faults = 0;
    for (unsigned i = 0; i < zones.size() && i < 64; ++i)
    {
        void* content = ContentOfZonePod(zones[i]); if (!PlausiblePod(content)) continue;
        void** arr = 0; unsigned n = 0; if (!ReadThingsPod(content, &arr, &n) || !PlausiblePod(arr) || n > 20000) continue;
        for (unsigned k = 0; k < n; ++k)
        {
            void* obj = ReadPtrAtPod(arr, k); if (!PlausiblePod(obj)) { if (obj == 0 && k < n) ++g_leverReadFaults; continue; }
            void* fac = 0; float pos[3];
            const int r = BuildingInfoPod(obj, &fac, pos);
            if (r < 0) { ++faults; continue; }
            if (r == 0) continue;
            ++total; ++byOwner[FactionNamePod(fac)];
        }
    }
    std::string out = "buildings=" + N(total) + " faults=" + N(faults) + " readFaults=" + N(g_leverReadFaults);
    for (std::map<std::string, int>::const_iterator it = byOwner.begin(); it != byOwner.end(); ++it) out += " '" + it->first + "'=" + N(it->second);
    return out;
}
// `ownbuilding`: the building nearest the watched player becomes my player faction's (Building::setFaction vtbl+0xA0 = 0x556EC0)
std::string OwnNearestBuilding(void* zm, ::Faction* mine)
{
    ::Character* pc = GetTarget(); float px = 0, py = 0, pz = 0;
    if (!PlausiblePod(pc) || !ReadPosition(pc, &px, &py, &pz)) return "error ownbuilding: no player";
    if (!PlausiblePod(mine)) return "error ownbuilding: no player faction";
    static lektor<void*> zones; zones.clear();
    if (!FillActiveZonesPod(zm, &zones)) return "error ownbuilding: zones unreadable";
    void* best = 0; double bestD2 = 0; void* bestFac = 0;
    for (unsigned i = 0; i < zones.size() && i < 64; ++i)
    {
        void* content = ContentOfZonePod(zones[i]); if (!PlausiblePod(content)) continue;
        void** arr = 0; unsigned n = 0; if (!ReadThingsPod(content, &arr, &n) || !PlausiblePod(arr) || n > 20000) continue;
        for (unsigned k = 0; k < n; ++k)
        {
            void* obj = ReadPtrAtPod(arr, k); if (!PlausiblePod(obj)) { if (obj == 0 && k < n) ++g_leverReadFaults; continue; }
            void* fac = 0; float pos[3];
            if (BuildingInfoPod(obj, &fac, pos) != 1) continue;
            const double dx = pos[0] - px, dz = pos[2] - pz, d2 = dx * dx + dz * dz;
            if (best == 0 || d2 < bestD2) { best = obj; bestD2 = d2; bestFac = fac; }
        }
    }
    if (best == 0) return "error ownbuilding: no building in the active zones";
    const std::string before = FactionNamePod(bestFac);
    if (SetBuildingFactionPod(best, mine) != 1) return "error ownbuilding: setFaction faulted";
    void* after = 0; float pos[3]; BuildingInfoPod(best, &after, pos);
    char buf[160]; _snprintf(buf, sizeof buf - 1, "ok ownbuilding %p at %.0f,%.0f dist=%.0f owner '%s' -> '%s'", best, pos[0], pos[2], sqrt(bestD2), before.c_str(), FactionNamePod(after).c_str()); buf[sizeof buf - 1] = 0;
    DebugLog(std::string("[ZONES] ") + buf);
    return std::string(buf);
}
std::string ActiveZoneReasons(void* zm)
{
    // review-p3h H3: lektor never frees what the engine's grow allocated - one reused list, cleared each call (the engine's
    // grow check is capacity <= count, so it allocates once and reuses)
    static lektor<void*> zones;
    zones.clear();
    if (!FillActiveZonesPod(zm, &zones)) return "<getAllActiveZones faulted>";
    std::string out;
    for (unsigned i = 0; i < zones.size() && i < 64; ++i)
    {
        void* m = zones[i];
        if (!PlausiblePod(m)) continue;
        int cx = 0, cy = 0; char c = '-', p = '-', t = '-'; float cd = -1.0f;
        if (!ReadZoneReasonPod(m, &cx, &cy, &c, &p, &t, &cd)) continue;
        if (!out.empty()) out += " ";
        if (!(cd > -1e6f && cd < 1e6f)) cd = -1.0f;   // review-p3h H4: a garbage countdown must not overrun the print
        char buf[96]; _snprintf(buf, sizeof buf - 1, "%d,%d[%c%c%c %.0fs]", cx, cy, c, p, t, cd); buf[sizeof buf - 1] = 0; out += buf;
    }
    return out.empty() ? std::string("<none>") : out;
}
void* ZoneManagerPtr()
{
    __try { return *(void**)((uintptr_t)::GetModuleHandleA(0) + kZoneManagerPtrRva); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int IsLoadedAt(void* zm, float x, float y, float z)   // 1 loaded, 0 not, -1 faulted
{
    __try
    {
        IsZoneLoadedFn fn = (IsZoneLoadedFn)((uintptr_t)::GetModuleHandleA(0) + kIsZoneLoadedTRva);
        return fn(zm, Ogre::Vector3(x, y, z)) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
bool ReadPosition(::Character* c, float* x, float* y, float* z)
{
    __try { Ogre::Vector3 p = c->worldPosition(); *x = p.x; *y = p.y; *z = p.z; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

long long g_tick = 0;
std::vector<Sector> g_loaded;              // this instance's loaded set, last computed
std::string g_zonesListShown;              /* the loaded list the last [ZONES] summary printed - it prints again on a change */
Sector g_playerSector = { -1, -1 };
Sector g_lastPlayerSector = { -1, -1 };   /* T-1402: the last g_playerSector this launch, NOT cleared when the world closes (a bug report from the title screen still carries it); memory only */
/* T-772 T1544 (TEST-ONLY lever `areaquiet <x>,<y> on|off`, command_channel.cpp; ZonesAreaQuietCommand below): the areas this game LEAVES
   OUT of its AREAS report. Only the report changes - the area stays in g_loaded / g_loadedHere, the player-sector list and the party halo
   are built as before, and the people this game runs stay its own - so at this game's next report another game whose latest report
   lists the area becomes its holder at once (T-1285, store_main.cpp AreaChargeSweep; with no such game nobody holds it, decision 1556): a split
   town on demand. While it is on, the other games see the area as NOT loaded here (T-850 T2186, Read): they send this game none of their
   people there (no SPAWN; their announce waits, counted as `withheld`, worldsync.cpp / OtherLoadedTS) while live updates for people it
   never got still arrive (liverelay.h: reported areas plus one ring). MAIN THREAD only (the command channel and ZonesTick); kept across
   a world load until `off`.
   g_areaQuietLogged: the one log line per `on` when a report first leaves the area out. */
unsigned char g_areaQuiet[64][64];
unsigned char g_areaQuietLogged[64][64];
long long g_areaQuietReports = 0;   /* reports sent that left at least one quiet area out */
long long g_noPlayerHeldUnreadable = 0, g_noPlayerNothingHeld = 0;   /* T-1479 (F2050), MAIN THREAD: g_noPlayer split - a watched character held but not readable / none held */
long long g_ticks = 0, g_probes = 0, g_probeFaults = 0, g_noZoneManager = 0, g_noPlayer = 0;   /* M2 (decisions 32/44/54): sent / recv, the session-link ZONES counters, are retired with the message - a readout writes ABSENT */
// review-p5j MEDIUM-4: IsPositionLoadedHere answered "not loaded" for a probe that FAULTED, and E15 wired that answer
// into both of its legs - so an unreadable zone manager during a world transition would withdraw every announced
// character and re-announce none, the same unload storm E15 exists to remove. These two say which it was. They are
// kept apart on purpose (a counter that counts two things cannot answer either question - review-p5j LOW-1).
long long g_posLoadedFault = 0, g_posLoadedNoZm = 0;
/* T-306 (owner decision 226, 2026-09-30): "a game keeps control of the areas it holds while its player is connected, dead or
   alive". THE LAST KNOWN CENTRE. The watched character is this tick's centre; ForgetTarget clears the watch when the engine
   DESTROYS that character (T674: the corpse was eaten, log-A.txt:21277), and the tick used to bail out from then on with no
   AREAS report at all - so the notebook released every area this game held after its 10 s lease (log-store 09:00:07
   "AREA 43,11 slot 0 -> 1") and the other game adopted everything standing in it. A dead body that still exists was never the
   problem (it stays the watch and its position still reads). Now a tick with no readable watched character keeps the LAST
   position it read as its centre and reports EXACTLY what a live tick would: every area the engine has loaded (fold 1,
   manager ruling on the review of 584c3b71 - a dead or spectating player's game keeps streaming what its camera sees, like a
   live one; worldsync reads this report as "the areas I can see", and the notebook's own lease and hand-over rules decide who
   holds what, exactly as for a live player whose camera moves). It differs from a live tick in two things only: the ring-1
   halo round the followed character stays cleared (its other parties' areas still count), and from the second consecutive orphaned tick (cooporphan::OrphanSendUnknownSector) the player sector
   goes out as unknown (kNoSector) - one unreadable tick while alive must not erase this game's player row at the notebook.
   Main thread only; the world teardown forgets the centre. */
int g_orphanCentreValid = 0; float g_orphanX = 0.0f, g_orphanY = 0.0f, g_orphanZ = 0.0f;
int g_orphanRun = 0;   /* consecutive orphaned ticks in the current spell, this one included; 0 = the tick is live */
long long g_orphanTicks = 0, g_orphanEntered = 0, g_orphanEnded = 0, g_orphanSentUnknown = 0;
int g_areasWorldSaid = 0;   /* T-1724: a regular AREAS of a world is on the wire and that world's end is not (ZonesAreasLeave) */
int g_areasLastNonEmpty = 0; volatile LONG g_areasLeaveOwed = 0; long long g_areasLeaveSent = 0;   /* M6 fold 1: the last AREAS sent listed sectors / a teardown owes one empty AREAS / how many went (ZonesAreasLeave) */
/* T-1442 step 1: the holder each applied area map named per area (ApplyRelayAreaMap, an empty map too) - one [ZONES] holder line per
   area whose holder changed, to or from nobody included (-1 = nobody: no row, or a row naming nobody); the first kHolderLinesMax, the
   rest counted (holderLines[changes,quiet] on the REPORT line). The first map on a link seeds it, no lines (loadedzones::HolderSeedOnLink). */
int g_holderSeen[64][64]; struct HolderSeenInit { HolderSeenInit() { for (int x = 0; x < 64; ++x) for (int y = 0; y < 64; ++y) g_holderSeen[x][y] = -1; } } g_holderSeenInit;
long g_holderSeenLinkGen = -1; long long g_holderLines = 0, g_holderLinesQuiet = 0, g_holderChanges = 0;
const long long kHolderLinesMax = 300;
/* the [HANDOVER] area lines: the holder each area had at the last applied map, kept across links (never seeded), so the first map
   after a reconnect says every area whose holder differs from the one this game believed before the link went */
int g_hoAreaSeen[64][64]; struct HoAreaSeenInit { HoAreaSeenInit() { for (int x = 0; x < 64; ++x) for (int y = 0; y < 64; ++y) g_hoAreaSeen[x][y] = -1; } } g_hoAreaSeenInit;
long g_hoAreaLinkGen = -1;
int g_lastSentAny = 0, g_lastSentX = 0, g_lastSentY = 0;   /* the player sector the last AREAS that reached the wire carried (x < 0 = unknown) */
/* T-1442 step 1b (F1421): THE EARLY AREA REPORT - this game reports its loaded areas when an area becomes loaded or stops being loaded,
   not only on its 1 s clock. Two hooks raise the 'report owed' mark: the engine's per-frame area update (detour_ZoneMapUpdate, MAIN
   THREAD: the area's 'loaded' byte 0 -> 1, or the update unloading the area) names the area; ZoneMapContent::deactivate (items.cpp, any
   thread) names none. ZonesTick sends the early report on its next run (ZonesEarlyReport) without touching the 1 s clock state
   (lastReport, g_ticks, g_zonesSeconds, g_zlPrevCd / g_zlPrevTick, g_orphan*). The mark is cleared only when a report that reflects
   the change is on the wire: a regular report read after it, or an early read showing every named change whose list is sent or
   already the wire's (loadedzones::EarlyClears). No timer.
   g_areaEvSeq: events raised (interlocked, any thread); g_areaEvCleared: the seq the last such report reflected (main thread). */
volatile LONG g_areaEvSeq = 0; LONG g_areaEvCleared = 0;
const int kAreaEvMax = 32;
int g_areaEv[kAreaEvMax * 3]; int g_areaEvN = 0;   /* MAIN THREAD: the named events (x, y, kind) since the last clear; past kAreaEvMax counted, not kept */
volatile LONG64 g_areaEvLoaded = 0, g_areaEvUnloaded = 0, g_areaEvUnnamed = 0, g_areaEvDropped = 0;
/* the last REGULAR report of this world, read from the engine's list: its judged areas, loading mark, height and player-sector list -
   what an early report carries for every area it listed (the fold 1c BLOCKER). g_earlyHaveRegular 0 = none (a new world, a probe-only
   read, or an empty leave report since): no early report. MAIN THREAD. */
int g_earlyHaveRegular = 0, g_earlyLastLoading = 0; float g_earlyLastPy = 0.0f;
std::vector<loadedzones::Area> g_earlyLastAreas; std::vector<int> g_earlyLastPs;
std::vector<int> g_lastSentXY; int g_lastSentLoading = 0;
long long g_areasScreenClosedSent = 0;   /* T-1665: reports sent at once because the new-game character screen closed (ZonesScreenClosedReport) */
int g_regularThisWorld = 0;   /* T-1547: a regular AREAS of this world is on the wire (ZonesSendLoadingMark builds on it); 0 at the world's teardown */   /* the areas and loading mark of the last AREAS on the wire (regular or early) */
long long g_areasEarlySent = 0, g_areasEarlySame = 0, g_areasEarlyReads = 0, g_areasEarlyCleared = 0, g_areasRegularSent = 0, g_earlyLines = 0, g_earlyLinesQuiet = 0;
LONG g_earlyLoggedSeq = -1;
const long long kEarlyLinesMax = 300;
int g_zoneMapUpdateHook = 0;   /* 0 not installed, 1 on, -1 no address row, -2 the hook failed */
/* fold 1b-2 (review SHOULD 2): events no area could be named for (the unload hook outside the area update or off the main thread, an
   unplaced area, past kAreaEvMax) - only a regular report read after them clears them. Interlocked (any thread) / main thread. */
volatile LONG g_areaEvUnnamedSeq = 0; LONG g_areaEvUnnamedCleared = 0;
volatile LONG g_unloadInFlight = 0;   /* fold 1b-3: unload hooks entered and not yet returned (any thread) */
int g_zoneMapUpdateDepth = 0;   /* MAIN THREAD: inside the area update's original - its unload hook call is named by the update's 0 answer */
int g_liveLoadingPrev = -1, g_loadEndPending = 0; long long g_areaEvLoadEnd = 0;   /* fold 1b-2 (review SHOULD 1): the loading field's last live value; a load end owed */
/* THE LOADED SET, FROM THE ENGINE'S OWN LIST. ZoneManager::getAllActiveZones (FillActiveZonesPod) copies every ZoneMap of the
   manager's active set - the areas its engine keeps for any player character, the camera or a town; ZoneManager::deactivateZone
   removes an area from that set in the same call that unloads it. Each listed ZoneMap's area is where it sits in the manager's
   fixed 64x64 array (loadedzones::SectorOfZoneAt - the lookup ZoneManager::isZoneLoadedT itself makes), or its header's
   +0x18 / +0x1C when the pointer is not in that array; the area counts as loaded when the engine's loaded test at its centre
   (IsLoadedAt) says so - the same test the 7x7 probe makes. The reasons each area is kept (camera / player character / town) go
   to the loaded-set line only. Returns 1 when the list was read (out = its loaded areas in row order), 0 when it could not be
   (no address row, or the call faulted). Bounded by the 64x64 grid; one pass a second. MAIN THREAD. */
long long g_zlReads = 0, g_zlFaults = 0, g_zlListed = 0, g_zlNotLoaded = 0, g_zlNotInArray = 0, g_zlHeaderDiffers = 0, g_zlUnplaced = 0, g_zlProbeFaults = 0, g_zlChanges = 0;
int ReadZoneHeaderSectorPod(void* m, int* x, int* y)
{
    __try { *x = *(int*)((char*)m + 0x18); *y = *(int*)((char*)m + 0x1C); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* decision 1556: WHAT THIS TICK JUDGES 'KEPT' WITH (loadedzones.h WhyFromCountdowns), read once a tick by ZonesTick before the engine's
   list: the zone manager's loading field (+0x1681D8, the engine's own freeze test in its area update, decomp_a0a960.txt:14) and the
   default lengths. g_zlFullKnown 0 (no row, a faulted read, or an implausible value) = every area is taken as kept, as before. MAIN THREAD. */
int g_zlLoading = 0, g_zlFieldKnown = 0, g_zlField = 0, g_zlFullKnown = 0;
float g_zlFull[3] = { 0.0f, 0.0f, 0.0f };
/* fold 3: each area's three countdowns at the report tick they were read (g_ticks) - the 'held' half of loadedzones::CountdownRenewed
   (a left area's countdown only falls); and this read's renewal lag (loadedzones::RenewLagSec), no frame timer */
float g_zlPrevCd[64][64][3]; long long g_zlPrevTick[64][64];
float g_zlLag = 0.0f;
struct ZlRawArea { int x, y, why, read; float cd[3]; };   /* one area of the engine's list as read, before it is judged */
int ReadZoneMgrFieldPod(void* zm, int* v)
{
    __try { *v = *(const int*)((const char*)zm + loadedzones::kZoneMgrLoadingField); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int ReadActivationDefaultsPod(float* d)
{
    if (kZnActivationDefaultsRva == 0) return 0;
    __try { const float* t = (const float*)(uintptr_t)coop::AddrAbs(kZnActivationDefaultsRva); d[0] = t[0]; d[1] = t[1]; d[2] = t[2]; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void ZonesReadKeepInputs(void* zm)
{
    int f = 0;
    g_zlFieldKnown = ReadZoneMgrFieldPod(zm, &f);
    g_zlField = g_zlFieldKnown != 0 ? f : -1;
    g_zlLoading = loadedzones::ZonesLoading(g_zlFieldKnown, f);
    float d[3] = { 0.0f, 0.0f, 0.0f };
    const int got = ReadActivationDefaultsPod(d);
    g_zlFullKnown = (got == 1 && d[0] > 0.0f && d[0] < 100.0f && d[1] > 0.0f && d[1] < 100.0f) ? 1 : 0;
    g_zlFull[0] = d[0]; g_zlFull[1] = d[1]; g_zlFull[2] = loadedzones::TownFullSec(d[0], d[1]);
}
/* loadedzones::kWhy* bits of one engine area: the reason test's camera / player / town bits, kWhyKept (decision 1556) and
   kWhyPlayerLeaving (T-1285 (d), now the player countdown itself), from the three countdowns read per type at ZoneMap +0xC0 / +0xC4 / +0xC8
   (written only by ZoneMap::activate, decomp_a0d6a0.txt:17-24). Nothing readable = kWhyKept alone: the area is reported, as before. */
/* fold 3: the raw read only (reason bits and the three countdowns); EngineLoadedAreas judges every area once the whole list is read,
   because the renewal lag comes from the freshest camera countdown of the read. 1 = read (cd filled, the constructor's fill -2.29e27
   included - 'never renewed'); 0 = nothing readable: the area is kept, as before */
int ReadZoneRawPod(void* m, int* why, float* cd)
{
    *why = 0; cd[0] = cd[1] = cd[2] = 0.0f;
    if (kZnIsActivationTypeRva == 0) return 0;
    __try
    {
        IsActivationTypeFn isType = (IsActivationTypeFn)coop::AddrAbs(kZnIsActivationTypeRva);
        *why = (isType(m, 0) ? loadedzones::kWhyCamera : 0) | (isType(m, 1) ? loadedzones::kWhyPlayer : 0) | (isType(m, 2) ? loadedzones::kWhyTown : 0);
        const float* c = (const float*)((const char*)m + loadedzones::kZoneMapCountdownAt);
        cd[0] = c[0]; cd[1] = c[1]; cd[2] = c[2];
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *why = 0; return 0; }
}
/* T-1442 step 1b: THE RAW READ OF THE ENGINE'S LIST, shared by the regular read (EngineLoadedAreas, which adds `c` to its counters) and
   the early report's read (ZonesEarlyReport, which counts nothing on the regular read's counters): each listed, placed, loaded area
   once, with its reason bits and countdowns; *maxCamera = the freshest readable camera countdown. 0 = the list could not be read. */
struct ZlReadCounts { long long faults, reads, listed, unplaced, notInArray, headerDiffers, probes, probeFaults, notLoaded; };
int EngineReadRaw(void* zm, float py, std::vector<ZlRawArea>* raw, float* maxCamera, ZlReadCounts* c)
{
    std::memset(c, 0, sizeof(*c));
    raw->clear(); *maxCamera = 0.0f;
    static lektor<void*> zones;   /* one reused list, as ActiveZoneReasons keeps: the engine's grow allocates it, the mod never frees it */
    zones.clear();
    if (!FillActiveZonesPod(zm, &zones)) { ++c->faults; return 0; }
    ++c->reads;
    unsigned char seen[loadedzones::kGrid][loadedzones::kGrid];
    std::memset(seen, 0, sizeof(seen));
    const unsigned n = zones.size(), cap = (unsigned)(loadedzones::kGrid * loadedzones::kGrid);
    for (unsigned i = 0; i < n && i < cap; ++i)
    {
        void* m = zones[i];
        if (!PlausiblePod(m)) { ++c->unplaced; continue; }
        ++c->listed;
        int sx = -1, sy = -1, hx = -1, hy = -1;
        const int header = ReadZoneHeaderSectorPod(m, &hx, &hy);
        if (loadedzones::SectorOfZoneAt((unsigned long long)(uintptr_t)zm, (unsigned long long)(uintptr_t)m, &sx, &sy) == 1)
        {
            if (header == 1 && (hx != sx || hy != sy)) ++c->headerDiffers;
        }
        else
        {
            ++c->notInArray;
            if (header != 1 || loadedzones::InGrid(hx, hy) == 0) { ++c->unplaced; continue; }
            sx = hx; sy = hy;
        }
        if (seen[sx][sy] != 0) continue;
        seen[sx][sy] = 1;
        const float cx = (sx + 0.5f) * kSectorSize - kSectorOrigin, cz = (sy + 0.5f) * kSectorSize - kSectorOrigin;
        ++c->probes;
        const int r = IsLoadedAt(zm, cx, py, cz);
        if (r < 0) { ++c->probeFaults; continue; }
        if (r == 0) { ++c->notLoaded; continue; }
        ZlRawArea ra; ra.x = sx; ra.y = sy;
        ra.read = ReadZoneRawPod(m, &ra.why, ra.cd);
        if (ra.read != 0 && loadedzones::CountdownsReadable(ra.cd) != 0 && ra.cd[0] > *maxCamera) *maxCamera = ra.cd[0];
        raw->push_back(ra);
    }
    return 1;
}
int EngineLoadedAreas(void* zm, float py, std::vector<loadedzones::Area>* out)
{
    out->clear();
    static std::vector<ZlRawArea> raw;   /* fold 3: read the whole list, then judge each area with this read's renewal lag */
    float maxCamera = 0.0f; ZlReadCounts c;
    const int got = EngineReadRaw(zm, py, &raw, &maxCamera, &c);
    g_zlFaults += c.faults; g_zlReads += c.reads; g_zlListed += c.listed; g_zlUnplaced += c.unplaced; g_zlNotInArray += c.notInArray;
    g_zlHeaderDiffers += c.headerDiffers; g_probes += c.probes; g_probeFaults += c.probeFaults; g_zlProbeFaults += c.probeFaults; g_zlNotLoaded += c.notLoaded;
    if (got == 0) return 0;
    /* fold 3: KEPT = renewed by the engine (loadedzones::CountdownRenewed): at full now and not fallen since this area's read at the
       previous report; widened only by the engine's own lag (the freshest camera countdown below full), never by a frame timer */
    g_zlLag = (g_zlFullKnown != 0 && g_zlLoading == 0) ? loadedzones::RenewLagSec(maxCamera, g_zlFull[0]) : 0.0f;
    for (size_t i = 0; i < raw.size(); ++i)
    {
        const ZlRawArea& ra = raw[i];
        loadedzones::Area a; a.x = ra.x; a.y = ra.y;
        if (ra.read == 0) a.why = loadedzones::kWhyKept;
        else
        {
            const int prevKnown = (g_ticks > 1 && g_zlPrevTick[ra.x][ra.y] == g_ticks - 1) ? 1 : 0;   /* read at the previous report tick */
            a.why = loadedzones::WhyFromCountdowns(ra.why, g_zlFullKnown, g_zlLoading, ra.cd, g_zlFull, prevKnown, g_zlPrevCd[ra.x][ra.y], g_zlLag);
            for (int k = 0; k < 3; ++k) g_zlPrevCd[ra.x][ra.y][k] = ra.cd[k];
            g_zlPrevTick[ra.x][ra.y] = g_ticks;
        }
        out->push_back(a);
    }
    loadedzones::Normalise(out);
    return 1;
}

/* M2: THE NO-NOTEBOOK FEEDS ARE DELETED - the A6 first-loader owner map (OwnerRow / g_map / HostNote and its claims
   counters), the host's copy of the peer's MSG_ZONES set (g_peerLoaded), both games' B9 grid of it (g_peerLoadedGrid)
   and the client's copy of the host's SECTORMAP (g_clientMap). A co-op save never runs without its notebook
   (decision 44), so there was no world for them to serve; every reader answers from the notebook's map below. */
// P4b (F503): the same map as a fixed 64x64 byte grid under a lock, for readers OFF the main thread (the town-generation detour).
CRITICAL_SECTION g_heldLock; bool g_heldLockInit = false; unsigned char g_hostHeld[64][64]; double g_hostHeldAt = 0.0;
/* P97 (p97-zones, owner 334 a / 337 a): F666's bounded no-map wait and its outage stamp are RETIRED - with no
   fresh area map every gate refuses on every game until the map is back. */
// T215: the announce question is not "who HOLDS this area" but "does another game have it LOADED" - a client's own town is owned by the client, so the host never held it and 50 of 51 townspeople were withheld. Same lock, same clock, filled from the relay's loadedMask.
unsigned char g_otherLoaded[64][64]; double g_otherLoadedAt = 0.0;
/* T-1587 (F2577): the areas the latest map's away trailer names for another game - cut off from the world server with the area open, within
   the reconnect window (areaaway.h). Same lock and clock as g_otherLoaded; only OtherSeesAreaTS reads it. g_awayRowsHeard: that trailer's rows. */
unsigned char g_otherAway[64][64]; long long g_awayRowsHeard = 0;
unsigned g_areaMapApplySeq = 0;   /* M7a3-owed: +1 at every map that stamps g_otherLoadedAt. Under g_heldLock */
/* W1-b (T240; review 2026-09-22 H2/H3): THE EFFECTIVE AREA MAP - per sector, the loadedMask each reporter is TAKEN to hold
   (coopdrop::AreaEffectiveMask). A reporter listed in the latest AREAMAP is taken exactly; one ABSENT from it keeps its last
   known bits here, so a notebook restart whose first map knows only one game never reads the other as holding nothing.
   g_otherLoaded above is derived from THIS grid, not from the raw map. Under g_heldLock. Zeroed at HeldLockInit, at a world
   teardown that drops the relay grid (ZonesForgetHeldGrid(0)), and on the SESSION peer-gone path (ZonesForgetEffectiveMask) -
   never at a notebook link-down: the peer did not go anywhere when the notebook did (M2: the relay-absent fills it was also
   kept from are deleted). During a notebook outage this map is CARRIED UNCHANGED - see the freeze rule at OtherHasSector. */
unsigned g_effMask[64][64][coopdrop::kAreaMaskWords];       /* M9 (T-197; world-server protocol 65): SEAT-indexed, 256 wide (8 words a cell, 128 KB) */
unsigned g_areaNewMask[64][64][coopdrop::kAreaMaskWords];   /* ApplyRelayAreaMap's scratch: this map's loadedMask per sector, 0 = omitted. Under g_heldLock */
/* M9 (T-197) + M9f1 (M9 review M1, LOW "apply core"): g_areaBook = the seat book (the slot each seat COLUMN of g_effMask
   belongs to), the armed seats (W1-c) and the pending slots (named gone before any map gave them a column; settled at the next
   non-empty map, 15 s at most) - coopdrop::AreaBook, applied by coopdrop::AreaApplyMapCore. All under g_heldLock. */
coopdrop::AreaBook g_areaBook;
struct AreaBookBoot { AreaBookBoot() { coopdrop::AreaBookInit(&g_areaBook); } } g_areaBookBoot;
unsigned char g_areaCellFlags[64 * 64];   /* M9f1: AreaApplyMapCore's per-cell answer (kAreaCell*), cell = x * 64 + y. Under g_heldLock */
long long g_areaMapPendingArmed = 0, g_areaMapPendingDropped = 0, g_areaMapPendingExpired = 0;   /* M9f1: areaMapOdd[...,pendingArmed,pendingDropped,pendingExpired]. Under g_heldLock */
long long g_areaMapRows = 0, g_areaMapSeats = 0, g_areaMapRekeyed = 0, g_areaMapBytes = 0, g_areaMapRekeyDropped = 0, g_areaMapMalformed = 0;   /* M9: areaMap[rows,seats,rekeyed,bytes] (latest map, rekeyed cumulative) and areaMapOdd[rekeyDropped,malformed] */
long long g_areaMineMarkLines = 0, g_areaMineMarkSuppressed = 0;   /* T-1351: areaMineMarkLines[lines,suppressed] (AreaMineMarkSay) */
long long g_announceAbsentReporter = 0;  /* maps in which a slot other than mine held something in the effective map and was absent from the map. Under g_heldLock */
/* M9f1: the W1-c arms (seat-indexed words, moved by the rekey with their columns) live in g_areaBook.dropOnAbsence */
long long g_effDroppedAfterPeerGone = 0; /* W1-c: maps in which an armed slot was absent and its bits were dropped. Under g_heldLock */
int g_effCarriedCells = 0;               /* latest map: sectors whose effective mask differs from the map's own mask (an absent reporter's bits carried). Under g_heldLock */
// decision 35: the third grid - the areas THIS game holds (owner == my slot). "No other player holds it" and "I hold it" are different facts: an area nobody holds may still be LOADED by the other game, and a game must not invent people into an area the other game is already showing. Same lock, same clock as g_hostHeld.
unsigned char g_mineHeld[64][64];
// The OWNER SLOT the relay's map named for each area. P025 (F527/E13) kept it beside the three booleans above so a refusal could
// report the input it was decided from; M7b slice 2 (T-197) DECIDES on it (AreaHolderSlotTS: an item message goes to the area's
// holder), so it is no longer inside the P025 markers. An int, not a signed char: a slot above 126 read as nobody (owner S2-67).
// -2 = the map carried no row for this area at all, -1 = a row that names nobody, >= 0 = the slot. Same lock, same clock
// (g_hostHeldAt) as g_hostHeld/g_mineHeld.
int g_ownerSlot[64][64];
/* 1 = the map names this area for another player who is not in the world on this link's roster (coopdrop::AreaFrozenDecide):
   HostHoldsSectorTS, MineHeldTS, AreaViewTS (held, mine) and AreaHolderSlotTS answer coopdrop::kAreaFrozen there. Same lock, same
   clock (g_hostHeldAt) as g_ownerSlot, and cleared with it. */
unsigned char g_areaFrozen[64][64];
long long g_areaFrozenCells = 0, g_areaFrozenMaps = 0, g_areaFrozenAnswers = 0;   /* the latest map's frozen areas; maps with any; area queries answered frozen. Under g_heldLock */
static void OwnerSlotClear() { for (int x = 0; x < 64; ++x) for (int y = 0; y < 64; ++y) g_ownerSlot[x][y] = -2; std::memset(g_areaFrozen, 0, sizeof(g_areaFrozen)); }
/* T-1100: per area, the last real holder (a slot) this game's area maps named and the one named before it (coopgsync::GsHolderStep),
   stepped by ApplyRelayAreaMap AFTER an `areamaphold` keeps a held area's old view (so they follow the view this game decides from).
   The slots are this link's numbering: both are forgotten when the link generation changes. -1 = none. Under g_heldLock. */
int g_ahLast[64][64], g_ahBefore[64][64];
double g_ahGivenUpAt[64][64];   /* T-1322: NowSec() of the first map that named nobody after g_ahLast (zonerec::ZoneGivenUpAt); 0 = named now, or never. Same lock, forgotten with g_ahLast */
int g_ahInit = 0;
long g_ahLinkGen = 0;
/* T-1100 (TEST-ONLY lever `areamaphold <x>,<y> <secs>`, command_channel.cpp; ZonesAreaMapHoldCommand): while an area is held, every
   area map this game applies keeps that area's OLD holder view (held / mine / owner slot / frozen / the raw holder) - the hand-over is
   learnt late on this game. g_amHoldUntil: NowSec() when the hold ends, 0 = not held; released by the first map after that (one line).
   Never active unarmed: nothing reads the snapshot unless g_amHoldN > 0. Under g_heldLock. */
double g_amHoldUntil[64][64];
double g_amHoldSince[64][64];
int g_amHoldN = 0;
long long g_amHoldArmed = 0, g_amHoldMaps = 0, g_amHoldReleased = 0;
struct AmKeep { int x, y; unsigned char hostHeld, mineHeld, frozen; int owner, raw; };   /* one held area's old view (ApplyRelayAreaMap) */
// decision 37 AMENDED (review-p5g HIGH-2): the FOURTH grid - the areas THIS GAME has loaded, as a lockable copy of g_loaded.
// The three grids above all come from the relay's map, and an area the relay's map does not mention at all reads held=0 and
// mine=0 on both games: MayInventHereTS then answered 0 to everyone, so every town outside both games' loaded rings was refused
// by both games permanently, and a town's residents - generated ONCE per zone load, in the second before the relay names the
// arriving game the holder - were lost for that load. This grid is the first-there presumption: an unclaimed area I have
// LOADED is mine to invent in. It is filled on the main thread at the zone tick (from the same `loaded` vector the relay is
// told about) and read on any thread through AreaViewTS, so it needs the same lock as the other three. It carries NO clock:
// it is this game's own state, not a remote report, so there is nothing to go stale.
unsigned char g_loadedHere[64][64];
/* fold 1 (review M2, decision 1556): THIS GAME'S KEPT AREAS as a grid (loadedzones::KeptGridFill) - what AreaViewTS answers as `loadedHere`
   for the "nobody holds it and I have it, so it is mine" presumption: an area the engine is unloading is not this game's. Same lock, same
   pass as g_loadedHere; kept as it was through a loading tick. SectorLoadedHereTS still answers the engine's loaded set. */
unsigned char g_keptHere[64][64];
/* B10-b (review-b10 M-6): THE HEIGHT THE LAST PROBE PASS USED. ZonesTick asks the engine "is this point
   loaded" at each sector's centre using the PLAYER'S OWN Y - a world height, not zero - and a road that has
   only a sector must ask the same question at the same height or it is asking a different one. Written under
   g_heldLock beside the grids, in the same pass that produced them. */
float g_playerYTS = 0.0f;
// E13 attempt 2 / decision 37 RING-1 PRESUMPTION (2026-09-04). H047 (F529, T224): the zone-loaded flag and everything downstream of it stay down for ~10-12 s after a teleport while the engine populates the town; the player's own ring-1 sectors are being loaded by this game and nobody else.
// g_playerSector above is written by the main thread and read by the main thread; this is the SAME value under
// g_heldLock, written at the one place g_playerSector changes and at the world teardown that clears it, so a worker
// thread inside a creation gate can ask "is this area within ring 1 of my own player" from the same locked read that
// answers held/mine/loadedHere. (-1,-1 = unset, exactly as SectorInMyRing reads g_playerSector.) It carries no clock:
// like g_loadedHere it is this game's own state, not a remote report, so there is nothing to go stale.
Sector g_playerSectorTS = { -1, -1 };
// E25 / review-p5p HIGH-1 (2026-09-04) - THE OTHER PLAYER'S SECTOR, the same field for the other side of the world.
// The ring-1 presumption as P5p built it is UNILATERAL: it says "an area next to my player is being loaded by this
// game and nobody else", which is false the moment the other player is standing two sectors away - and that is
// precisely the arrangement the presumption exists to serve, because two players arriving at one town is what T226
// is about. Both games then presume, both invent, and the town's crowd is duplicated: the very defect decision 37
// was written to remove, reintroduced by the exception to it.
//
// This is filled from the copies of the peer's characters this game already holds (replicate.cpp
// PeerPlayerPosition), on the main thread at the zone tick, under the same lock and out of the same tick as
// g_playerSectorTS - so the two halves of the tie-break cannot come from different moments. (-1,-1 = unset, and it
// answers 0, exactly as an unset player sector does.)
// x, y = the freshest copy's area (-1 = none - every clear sets only x, y, and the list is not read then); n, xs, ys = every area a
// copy of another player's player-faction character stood in within kPeerSectorMaxAgeSec, each once, at most kPeerPartyMax, so the
// no-relay answer sees each of the other players' parties.
const int kPeerPartyMax = coopdrop::kAreasPlayerSectorsMax;
struct PeerPartyTS { int x, y, n; int xs[kPeerPartyMax], ys[kPeerPartyMax]; };
PeerPartyTS g_peerSectorTS = { -1, -1, 0 };
// T-1076 (owner decision 1076 c): THE PARTY HALO. 1 where the engine's active-zone list keeps the area for a player character of
// this game (the 'p' reason - Character::fourFrameUpdate calls playerActivate for every character whose faction is the player's),
// written by the zone tick under g_heldLock out of the same pass as g_loadedHere; AreaViewTS's ring1 is 1 next to any of them.
// Drawn from the player-sector list the tick sends (PlayerSectorList, capped), so it is exactly what the other games are told. Cleared
// at no zone manager, no player and world teardown; orphaned, it keeps the other parties' areas and leaves out the followed
// character's last area (PartyHaloFromList). Read only by AreaViewTS.
unsigned char g_partyAreaTS[64][64];
// E25 RE-DESIGNED (verify-p5t HIGH-1, decision 37 amended 2026-09-04) - THE OTHER PLAYER'S SECTOR FROM THE NOTEBOOK
// PROCESS, which is the only source that still answers inside the window the tie-break exists for.
// g_peerSectorTS above comes from PeerPlayerPosition, i.e. from the copies of the peer's characters this game holds
// - and those copies exist only while the peer's announce pass is announcing them. review-p5t HIGH-1 traced the
// chain: in the H047 window the announcing game's own IsPositionLoadedHere reads 0 for ~10-12 s after a teleport
// (worldsync.cpp:443,446), so it sends an UNLOAD, the puppet row is erased (spawn.cpp DropPuppet) and
// PeerPlayerPosition answers false. The tie-break therefore read "the other player is not beside this area" at
// precisely the moment two players were converging on one town, which is the ONE case it was written for.
// The relay hears each game's AREAS message directly and republishes every game's player sector once a second, so
// this table answers whether or not either game's zones are loaded. Slots 0..15 (the relay assigns from 0 and a
// session is two games; a higher slot is dropped and shows as recv > valid, never as a silent zero).
// The table is REPLACED wholesale by each message (ApplyRelayPlayerSectors below), exactly as the AREAMAP replaces
// the grids: the relay sends every current sector every second, so a slot missing from a message is a slot that has
// gone quiet and must stop answering here too.
struct PeerSectorRow { int slot, x, y, valid; double at; };   /* area2 fold: at = when the notebook last heard the row (NowSec), 0 = unknown. M9 (T-197): slot = the player's slot - a row per player in message order; the table is KEYED by slot (any of 0..65519), no longer indexed by it */
const int kPeerSectorRows = coopdrop::kPlayerSectorsMaxRows;   /* every row PLAYERSECTORS can carry */
PeerSectorRow g_peerSectorRelay[kPeerSectorRows];
/* recruit3: every slot the relay's player-sector table has ever named in this process (sticky; bit = slot) - `recruitmult auto` counts it */
std::vector<int> g_slotsSeen;   /* M9 (T-197): the distinct slots (sorted), any number - the 16-bit mask keyed by slot could not hold slot 40000. Under g_heldLock */
double g_peerSectorRelayAt = 0.0;   /* the table's OWN clock - review-p5b HIGH-1's rule: the guard reads the clock the answer comes from */
/* P6q (review-p6j MEDIUM-1): and the LINK GENERATION it was applied under, under the same lock. A clock says how
   old a table is; this says whose numbering its slot column belongs to, which is the thing the row-skip needs and
   the thing a clock cannot express. -1 = no table has been applied in this process. */
int g_peerSectorRelayGen = -1;
const double kPeerSectorRelayFreshSec = 5.0;
// E25: peerSect[recv,valid,ring1Relay,ring1Puppet]. `recv` is entries the relay sent (per entry, not per message),
// `valid` is entries actually stored - so a slot above 15 or an out-of-range sector is visible as the difference,
// never as a zero that reads like "the relay said nothing". `ring1Relay` / `ring1Puppet` are the two sources of a
// peerRing1 == 1 answer, counted apart because the whole point of this change is which one answered.
volatile LONG64 g_peerSectRecv = 0, g_peerSectValid = 0, g_peerSectRing1Relay = 0, g_peerSectRing1Puppet = 0;
// P6c (p5z MEDIUM-3) - THE BOTH-PRESUME RESIDUAL, SIZED. The design states it: for the seconds between this game
// linking to the relay and the OTHER game reporting its first sector, the table is FRESH and EMPTY, so both games
// answer "nobody beside me" and both may presume. `peerSect[valid]` cannot size that - it says whether the relay
// ever carried a peer sector cumulatively - and `ring1Relay` counts the presumptions that YIELDED. This counts the
// other side of the same test: a view in which the table was fresh, named nobody beside this sector, and this
// game's own player IS beside it, which is the input that grants the ring-1 presumption.
// P6q (review-p6j MEDIUM-2) - THIS PARAGRAPH USED TO END BY SAYING THE OPPOSITE OF WHAT THE NUMBER NOW MEANS, and
// that is the version a reader would have found first. P6j moved the increment OUT of AreaViewTS and into
// MayInventFromView's ring-1 grant - which was the right move - and left this comment saying "read it as how often
// the empty-table presumption was ON OFFER ... and not as how many towns were invented on it". It is now exactly
// the second of those: a count of grants, taken at the grant, after every answer that could have short-circuited
// above it (another player holds the area, the relay names me holder, I have it loaded) has already returned, and
// with a yield to a lower slot excluded. The report field is renamed to `presumedEmptyGranted` in the same change,
// because a P6h log and a P6j log printed the same name for two different quantities and nothing said so.
volatile LONG64 g_peerSectPresumedEmpty = 0;
// P6q (review-p6j MEDIUM-1) - PLAYERSECTORS MESSAGES DROPPED BECAUSE THIS LINK'S WELCOME HAD NOT ARRIVED YET.
// The relay broadcasts the table to every CONNECTED peer with no welcome test, and the plugin used to apply it
// with none either - so for the window between the ENet link coming up and the WELCOME being drained, a game with
// no slot of its own was reading a table in which one of the rows was its own echo. P6j's fallback (skip the row
// of the slot this game was LAST given) is reachable only in that same window, and it is exactly the window in
// which the last-known slot names the PREVIOUS link's numbering: the relay assigns slots by first-free index in
// HELLO order, so after a restart or a reconnect in the other order that index is the OTHER player, and the skip
// removes a real peer. The table is simply not applied until the WELCOME of the current link generation has been
// processed. A non-zero here is the window being real, not an error.
volatile LONG64 g_peerSectPreWelcomeIgnored = 0;
// P6c (p5z HIGH-2) - AREAS SENT WITH AN EMPTY LOADED SET. The player sector is a trailing field of AREAS, and AREAS
// used to be sent only when this game had at least one sector loaded. The 10-12 s after a teleport is precisely when
// the engine's own zone-loaded flag reads 0 (H047/F529), so the set is empty and the one message that reports where
// the player is standing was not sent - during the exact window the channel exists for. The guard is gone; this
// counts the sends it used to drop, so "the notebook knew where each player was throughout the arrival window" is a
// number rather than a hope.
long long g_areasSentEmpty = 0;
long long g_areasSentLoading = 0, g_areasSentLeftOut = 0;   /* decision 1556: reports sent with the loading mark / reports that left out an area the engine is unloading */
std::string g_reportShown;   /* decision 1556: what the last [ZONES] AREAS names line said */
long long g_psSentEntries = 0, g_psSentCapped = 0, g_psSentNone = 0;   /* player-sector list entries sent; sends that left marked areas out at the cap; sends saying "not known" */
/* P8a (build/read-roster-t236.md 4b): THE COUNTER THAT DID NOT EXIST.  T236a could not tell whether the host
   ever reported its areas to the notebook, because `[ZONES] REPORT`'s sent= is g_sent - the SESSION-link
   ZONES message, which only a client sends - and areasSentEmpty only moves when the loaded set is EMPTY.
   The relay logs a line only when an award CHANGES, so it says nothing about a message it received and
   ignored.  This is StoreSendAreas's own return value (M2: one arm now, and g_sent / SendZones are retired). */
long long g_areasSent = 0;
// P6c (p5z MEDIUM-2) - INVENTIONS REFUSED BECAUSE THE ENGINE IS TEARING THE WORLD DOWN. E33 keeps the sector grid
// alive across the engine's own teardown so the sleep hook can still ask who holds an area; g_loadedHere has no
// clock and ZonesTick's bail-outs do not clear it, so during that window it keeps answering 1 for the last live
// world's sectors and MayInventFromView returned 1 where it used to return -1 (which a declared client refuses).
// This is that widening closed, and the count is what says whether it was ever reached.
volatile LONG64 g_inventRefusedTeardown = 0;
volatile LONG64 g_yieldedNearPeer = 0;   /* T-1285 fold 1: loaded-here presumptions answered "not mine" because another player is beside the unheld area (MayInventFromView) */
// How old the peer's last streamed sample may be and still count. It matches the world server's report-silence limit
// (store_main.cpp kGraceSec): after that long without a report from a game its areas pass on, and a
// halo that outlived the server's own patience is a frozen inference of exactly the kind E25.7 removes below.
const double kPeerSectorMaxAgeSec = 10.0;
// review-p4b HIGH-1: initialised ONCE at install on the main thread (ZonesInitLocks); the lazy form raced from worker threads and its memset could zero a filled grid
void HeldLockInit() { if (!g_heldLockInit) { ::InitializeCriticalSection(&g_heldLock); g_heldLockInit = true; std::memset(g_hostHeld, 0, sizeof(g_hostHeld)); std::memset(g_otherLoaded, 0, sizeof(g_otherLoaded)); std::memset(g_otherAway, 0, sizeof(g_otherAway)); std::memset(g_effMask, 0, sizeof(g_effMask)); /* W1-b */ std::memset(g_mineHeld, 0, sizeof(g_mineHeld)); std::memset(g_loadedHere, 0, sizeof(g_loadedHere)); std::memset(g_peerSectorRelay, 0, sizeof(g_peerSectorRelay)); g_peerSectorRelayAt = 0.0; g_peerSectorRelayGen = -1; /* E25: the relay's player-sector table starts empty and unstamped, so it answers "no fresh table" until one lands */   /* P6q: and belongs to no link */ OwnerSlotClear(); /* M7b slice 2: -2 = no row (an int grid - no longer a memset) */ std::memset(g_partyAreaTS, 0, sizeof(g_partyAreaTS)); /* T-1076 */ g_playerSectorTS.x = -1; g_playerSectorTS.y = -1; g_peerSectorTS.x = -1; g_peerSectorTS.y = -1; /* E13 attempt 2: unset, not 0,0 - sector 0,0 is a real sector. E25: the peer's halo starts unset too */ } }
// E25.7 / review-p5p MEDIUM-2 - THE HALO EXPIRES WITH THE TICK THAT DRAWS IT. Every other grid in the view either
// carries a 5 s clock and answers -1 when it goes stale, or is rewritten wholesale by each completed tick.
// g_playerSectorTS is written ONLY by a completed tick, and the tick bails out for good the moment the watched
// character is destroyed (ai_spike.cpp ForgetTarget) - so the halo kept naming wherever that character last stood
// until the world was torn down, while the relay released this game's areas after ten seconds of silence. A frozen
// OBSERVATION (g_loadedHere) is a record of something that was true; a frozen INFERENCE is a claim about sectors
// nothing ever confirmed, and only the second one can be wrong in a direction that invents people.
// T-306 (owner decision 226) CORRECTION: the tick no longer bails out for good when the watched character is destroyed - it
// carries on ORPHANED around the last known position (see g_orphanCentreValid) and keeps this halo CLEARED on every orphaned
// tick (ZonesTick calls ForgetPlayerHaloTS and re-clears after the grids), so the frozen-halo hazard above stays closed, and
// the areas are no longer released for silence.
void ForgetPlayerHaloTS()
{
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    g_playerSectorTS.x = -1; g_playerSectorTS.y = -1;
    g_peerSectorTS.x = -1; g_peerSectorTS.y = -1;
    std::memset(g_partyAreaTS, 0, sizeof(g_partyAreaTS));   /* T-1076: the party halo goes with the followed character's */
    /* E25: the relay's table is NOT cleared here. ForgetPlayerHaloTS runs when THIS game's zone tick cannot answer
       where its own player is, which says nothing at all about where the other player is - and the relay's answer
       has its own clock and expires on it. Clearing it here would let one game's bail-out grant the presumption to
       both games at once, which is the defect this whole mechanism removes. */
    ::LeaveCriticalSection(&g_heldLock);
}

/* T-274 (t274-zone-scan.md S1): ONE zone's walk - the per-zone loop LoadedBuildings and LoadedBuildingsInSector share (one copy of
   it). Every thing of the zone's content that passes BuildingInfoPod is appended to out[written..cap); returns the new count. The
   flags are LoadedBuildings' (see its notes): a content pointer that will not read is skipped UNFLAGGED (the deactivateAll case,
   P7g L-4), an object array that will not read (or claims more than kZoneThingsSane things) raises `truncated` (P7a), and so does a walk
   that stopped with things unexamined (P7g M-2 - it counts BUILDINGS LOST, not zones that are merely large; the index is hoisted
   for that test, C89 declaration). */
const unsigned kZoneThingsSane = 200000;   /* one area's objects: a count past this is not a count */
int ZoneBuildingsOfPod(void* zone, void** out, int cap, int written, int* truncated)
{
    void* content = ContentOfZonePod(zone); if (!PlausiblePod(content)) return written;
    void** arr = 0; unsigned n = 0;
    if (!ReadThingsPod(content, &arr, &n) || !PlausiblePod(arr) || n > kZoneThingsSane)
    { if (truncated != 0) *truncated = 1; return written; }   /* P7a: a whole zone skipped is a truncation */
    unsigned k = 0;
    for (; k < n && written < cap; ++k)
    {
        void* obj = ReadPtrAtPod(arr, k); if (!PlausiblePod(obj)) continue;
        void* fac = 0; float pos[3];
        if (BuildingInfoPod(obj, &fac, pos) != 1) continue;
        out[written++] = obj;
    }
    if (truncated != 0 && k < n) *truncated = 1;   /* the output cap bit: things in this zone unexamined */
    return written;
}
/* The same into a list that is first made long enough for everything this zone holds. No memory for it: what fits is written and
   ZoneBuildingsOfPod raises `truncated` if something did not. */
int ZoneBuildingsGrow(void* zone, BuildingList* out, int written, int* truncated)
{
    void* content = ContentOfZonePod(zone);
    void** arr = 0; unsigned n = 0;
    if (PlausiblePod(content) && ReadThingsPod(content, &arr, &n) && n <= kZoneThingsSane) growlist::GrowRoom(out, written, written + (int)n);
    return ZoneBuildingsOfPod(zone, out->at, out->room, written, truncated);
}
/* One zone's object array added to a list's sum, the pointers only. 0 = it did not read. */
int ZoneStampPod(void* zone, unsigned long long* h)
{
    void* content = ContentOfZonePod(zone);
    *h = arealook::StampAdd(*h, (unsigned long long)(uintptr_t)zone);
    *h = arealook::StampAdd(*h, (unsigned long long)(uintptr_t)content);
    if (!PlausiblePod(content)) return 1;   /* a zone that is going: the walk skips it too */
    void** arr = 0; unsigned n = 0;
    if (!ReadThingsPod(content, &arr, &n) || !PlausiblePod(arr) || n > kZoneThingsSane) return 0;
    unsigned long long s = arealook::StampAdd(*h, (unsigned long long)n);
    __try { for (unsigned k = 0; k < n; ++k) s = arealook::StampAdd(s, (unsigned long long)(uintptr_t)arr[k]); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    *h = s;
    return 1;
}

} // namespace

std::string BuildingsCommand() { void* zm = ZoneManagerPtr(); if (!PlausiblePod(zm)) return "error buildings: no zone manager"; const std::string r = BuildingsReport(zm); DebugLog("[ZONES] " + r); return "ok " + r; }
/* P18 fold 1 (`buyhouse nearest`): the building nearest the watched player that `want` accepts (answers 1) - OwnNearestBuilding's walk */
void* NearestBuildingWhere(int (*want)(void*), double* dist, std::string* err, unsigned* seen)
{
    if (seen != 0) *seen = 0;   /* every building the walk examined, accepted or not - a refusal can say how many were looked at */
    void* zm = ZoneManagerPtr();
    if (!PlausiblePod(zm)) { *err = "no zone manager"; return 0; }
    ::Character* pc = GetTarget(); float px = 0, py = 0, pz = 0;
    if (!PlausiblePod(pc) || !ReadPosition(pc, &px, &py, &pz)) { *err = "no player"; return 0; }
    static lektor<void*> zones; zones.clear();
    if (!FillActiveZonesPod(zm, &zones)) { *err = "zones unreadable"; return 0; }
    void* best = 0; double bestD2 = 0;
    for (unsigned i = 0; i < zones.size() && i < 64; ++i)
    {
        void* content = ContentOfZonePod(zones[i]); if (!PlausiblePod(content)) continue;
        void** arr = 0; unsigned n = 0; if (!ReadThingsPod(content, &arr, &n) || !PlausiblePod(arr) || n > 20000) continue;
        for (unsigned k = 0; k < n; ++k)
        {
            void* obj = ReadPtrAtPod(arr, k); if (!PlausiblePod(obj)) continue;
            void* fac = 0; float pos[3];
            if (BuildingInfoPod(obj, &fac, pos) != 1) continue;
            if (seen != 0) ++*seen;
            if (want != 0 && want(obj) != 1) continue;
            const double dx = pos[0] - px, dz = pos[2] - pz, d2 = dx * dx + dz * dz;
            if (best == 0 || d2 < bestD2) { best = obj; bestD2 = d2; }
        }
    }
    if (best == 0) { *err = "no matching building in the active zones"; return 0; }
    *dist = sqrt(bestD2);
    return best;
}
std::string OwnBuildingCommand() { void* zm = ZoneManagerPtr(); if (!PlausiblePod(zm)) return "error ownbuilding: no zone manager"; return OwnNearestBuilding(zm, LocalPlayerFaction()); }

// E22c (P6e). See zones.h. `BuildingInfoPod` IS the "is this thing a building" test (it answers 0 for
// anything whose getDataType is not BUILDING) and it is called here rather than re-implemented, for the
// reason lesson 11 gives: a predicate kept in step by hand is a predicate that drifts.
/* NOTHING LOADED IS LEFT OUT BY A NUMBER: the list grows zone by zone to hold every object the zone names, and every active zone is
   walked. items.cpp's box resolver uses membership in this list as its LIVENESS TEST, so a missing live building would make it refuse a
   cache row that was correct. What can still leave one out raises `truncated`: a zone whose object array will not read, or no memory for
   the list.
   P7g (review-p7a L-4): one skip raises nothing - a zone whose content pointer will not read (`PlausiblePod(content)`). It is left
   unflagged deliberately: that is overwhelmingly the `deactivateAll` case, a zone that is going, so what is missing from the list is not
   a live building. */
const unsigned kZonesSane = 4096;   /* the map has 64 x 64 areas: more entries than that is not the engine's list */
int LoadedBuildings(BuildingList* out, int* zonesSeen, int* truncated)
{
    if (zonesSeen != 0) *zonesSeen = 0;
    if (truncated != 0) *truncated = 0;
    if (out == 0) return 0;
    void* zm = ZoneManagerPtr();
    if (!PlausiblePod(zm)) return 0;
    static lektor<void*> zones; zones.clear();
    if (!FillActiveZonesPod(zm, &zones)) return 0;
    if (truncated != 0 && zones.size() > kZonesSane) *truncated = 1;
    int written = 0;
    for (unsigned i = 0; i < zones.size() && i < kZonesSane; ++i)
    {
        if (zonesSeen != 0) ++(*zonesSeen);
        /* P6w (review-p6n HIGH-1): NO ACTIVITY TEST HERE. Being on this list is the test - deactivateZone
           erases an unloaded zone from the set getAllActiveZones reads. The null content pointer below is
           what catches deactivateAll's entries, as it did before P6n. See the note above ContentOfZonePod. */
        written = ZoneBuildingsGrow(zones[i], out, written, truncated);   /* T-274: the per-zone walk, one copy (P7a / P7g flags inside) */
    }
    return written;
}
unsigned long long LoadedBuildingsStamp()
{
    void* zm = ZoneManagerPtr();
    if (!PlausiblePod(zm)) return 0;
    static lektor<void*> zones; zones.clear();
    if (!FillActiveZonesPod(zm, &zones) || zones.size() > kZonesSane) return 0;
    unsigned long long h = arealook::StampAdd(1, (unsigned long long)zones.size());
    for (unsigned i = 0; i < zones.size(); ++i) if (ZoneStampPod(zones[i], &h) == 0) return 0;
    return (h != 0) ? h : 1;
}

/* par1 (docs/design-loot2.md rev 2, 0.3-0.4): the SECTOR of every active zone - the same list LoadedBuildings walks, the same
   content-pointer skip - read without touching a single object in it. items.cpp's ItParityTick compares it drain to drain: a
   sector that joins it is a ZONE ARRIVAL (the furniture registry is rebuilt and the box-parity request is armed), one that
   leaves it is forgotten. ZoneMap+0x18/+0x1C are the sector (the reads ReadZoneReasonPod and P085 make). MAIN THREAD. */
namespace {
int ZoneSectorPod(void* m, int* cx, int* cy)
{
    __try
    {
        *cx = *(const int*)((const char*)m + 0x18);
        *cy = *(const int*)((const char*)m + 0x1C);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
}   /* namespace (par1) */
int ActiveZoneNear(int sx, int sy)
{
    void* zm = ZoneManagerPtr();
    if (!PlausiblePod(zm)) return -1;
    static lektor<void*> zones; zones.clear();
    if (!FillActiveZonesPod(zm, &zones) || zones.size() == 0 || zones.size() > kZonesSane) return -1;
    for (unsigned i = 0; i < zones.size(); ++i)
    {
        int cx = 0, cy = 0;
        if (!PlausiblePod(zones[i]) || ZoneSectorPod(zones[i], &cx, &cy) == 0) return 1;   /* an area that cannot be told apart may be the one */
        if (arealook::AreaNearKey(cx, cy, sx, sy) != 0) return 1;
    }
    return 0;
}
int ActiveZoneSectors(int* sx, int* sy, int cap)
{
    if (sx == 0 || sy == 0 || cap <= 0) return -1;
    void* zm = ZoneManagerPtr();
    if (!PlausiblePod(zm)) return -1;
    static lektor<void*> zones; zones.clear();
    if (!FillActiveZonesPod(zm, &zones)) return -1;
    int n = 0;
    for (unsigned i = 0; i < zones.size() && n < cap; ++i)
    {
        if (!PlausiblePod(zones[i])) continue;
        void* content = ContentOfZonePod(zones[i]); if (!PlausiblePod(content)) continue;
        if (ZoneSectorPod(zones[i], sx + n, sy + n) == 0) continue;
        ++n;
    }
    return n;
}
/* T-274 (t274-zone-scan.md S1): LoadedBuildings restricted to the ONE active zone whose sector (ZoneMap+0x18/+0x1C) is (sx, sy) -
   the same zone list (a zone off it is not live), the same per-zone walk (ZoneBuildingsOfPod) and the same `truncated` flag. One
   ZoneMap per sector (ZoneManager + 0xC8 + (sx * 64 + sy) * 0x168), so the first match is the zone. -1 = the zone list could not be
   read; otherwise the count written (0 = no active zone has that sector). MAIN THREAD. */
namespace {
void* ActiveZoneOfSector(int sx, int sy, int* listRead)   /* the active zone whose area is (sx, sy), 0 = none; *listRead 0 = the zone list did not read */
{
    *listRead = 0;
    void* zm = ZoneManagerPtr();
    if (!PlausiblePod(zm)) return 0;
    static lektor<void*> zones; zones.clear();
    if (!FillActiveZonesPod(zm, &zones)) return 0;
    *listRead = 1;
    for (unsigned i = 0; i < zones.size(); ++i)
    {
        if (!PlausiblePod(zones[i])) continue;
        int cx = -1, cy = -1;
        if (ZoneSectorPod(zones[i], &cx, &cy) != 0 && cx == sx && cy == sy) return zones[i];
    }
    return 0;
}
}   /* namespace */
int LoadedBuildingsInSector(int sx, int sy, void** out, int cap, int* truncated)
{
    if (truncated != 0) *truncated = 0;
    if (out == 0 || cap <= 0) return -1;
    int listRead = 0;
    void* const zone = ActiveZoneOfSector(sx, sy, &listRead);
    if (listRead == 0) return -1;
    return (zone != 0) ? ZoneBuildingsOfPod(zone, out, cap, 0, truncated) : 0;
}
int LoadedBuildingsInSector(int sx, int sy, BuildingList* out, int* truncated)
{
    if (truncated != 0) *truncated = 0;
    if (out == 0) return -1;
    int listRead = 0;
    void* const zone = ActiveZoneOfSector(sx, sy, &listRead);
    if (listRead == 0) return -1;
    return (zone != 0) ? ZoneBuildingsGrow(zone, out, 0, truncated) : 0;
}

// PROBE-START: P085
/* PROBE P085 (loot2a4): per active zone, its sector (ZoneMap+0x18/+0x1C, as ReadZoneReasonPod), ZoneMapContent+0xA8 (the
   fresh byte, answers-loot2b R3), ZoneMap+0x24 (hasFile, answers-loot2c Q4) and ZoneMap+0xA8 (build.cpp's read). Read-only,
   every read guarded. MAIN THREAD (the zone list is the one LoadedBuildings takes). */
namespace {
int P085ZoneReadPod(void* m, int* cx, int* cy, int* fresh, int* hasFile, int* mapA8)
{
    __try
    {
        *cx = *(const int*)((const char*)m + 0x18); *cy = *(const int*)((const char*)m + 0x1C);
        *hasFile = (int)*(const unsigned char*)((const char*)m + 0x24);
        *mapA8 = (int)*(const unsigned char*)((const char*)m + 0xA8);
        const void* c = *(void* const*)m;
        *fresh = PlausiblePod(c) ? (int)*(const unsigned char*)((const char*)c + 0xA8) : -1;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
}   /* namespace (P085) */
int LoadedZoneFreshness(int* sx, int* sy, int* fresh, int* hasFile, int* mapA8, int cap)
{
    if (sx == 0 || sy == 0 || fresh == 0 || hasFile == 0 || mapA8 == 0 || cap <= 0) return 0;
    void* zm = ZoneManagerPtr();
    if (!PlausiblePod(zm)) return 0;
    static lektor<void*> zones; zones.clear();
    if (!FillActiveZonesPod(zm, &zones)) return 0;
    int n = 0;
    for (unsigned i = 0; i < zones.size() && n < cap; ++i)
    {
        if (!PlausiblePod(zones[i])) continue;
        if (P085ZoneReadPod(zones[i], sx + n, sy + n, fresh + n, hasFile + n, mapA8 + n) == 0) continue;
        ++n;
    }
    return n;
}
// PROBE-END: P085

/* inv5 (phase 0 probe P090, kept by phase 1: the ground finder and groundtest walk it). The zone list and the content-pointer skip are LoadedBuildings' own; per zone the ground set
   is ZoneMapContent::items (header +0x110, the set saveItems 0x36B710 walks), each hand resolved by hand::getItem (the
   engine's own lookup; a stale hand answers null and is skipped). Read-only. MAIN THREAD. */
/* The walk of one zone ground set under a fault guard: the resource thread can join items into it while we read (0x761BA0 ->
   addItem 0x9FD150 takes no lock). Plain locals only (C2712). Returns the new written count, or -1 on a fault. */
static int GroundSetWalkPod(const void* content, void** out, int cap, int written, int* truncated)
{
    __try
    {
        const GameHashSet<hand>::type& set = *(const GameHashSet<hand>::type*)((const char*)content + 0x110);
        if (set.size() > 20000) { if (truncated != 0) *truncated = 1; return written; }
        for (GameHashSet<hand>::type::const_iterator it = set.begin(); it != set.end(); ++it)
        {
            if (written >= cap) { if (truncated != 0) *truncated = 1; break; }
            void* item = (void*)it->getItem();
            if (PlausiblePod(item)) out[written++] = item;
        }
        return written;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int LoadedGroundItems(void** out, int cap, int* zonesSeen, int* truncated, int* unread)
{
    if (zonesSeen != 0) *zonesSeen = 0;
    if (truncated != 0) *truncated = 0;
    if (unread != 0) *unread = 0;
    if (out == 0 || cap <= 0) return 0;
    void* zm = ZoneManagerPtr();
    if (!PlausiblePod(zm)) { if (unread != 0) *unread = 1; return 0; }   /* T-1039 fold 1: no zone list is not "no items" */
    static lektor<void*> zones; zones.clear();
    if (!FillActiveZonesPod(zm, &zones)) { if (unread != 0) *unread = 1; return 0; }
    if (truncated != 0 && zones.size() > 64) *truncated = 1;
    int written = 0;
    for (unsigned i = 0; i < zones.size() && i < 64; ++i)
    {
        if (zonesSeen != 0) ++(*zonesSeen);
        void* content = ContentOfZonePod(zones[i]); if (!PlausiblePod(content)) { if (unread != 0) ++*unread; continue; }   /* T-1039 fold 1 */
        const int w = GroundSetWalkPod(content, out, cap, written, truncated);   /* review-inv5p0 M: guarded (the set may grow off-thread) */
        if (w < 0) { if (truncated != 0) *truncated = 1; continue; }
        written = w;
    }
    return written;
}

Sector SectorOf(float x, float z)
{
    Sector s;
    poskey::SectorOf(x, z, &s.x, &s.y);
    return s;
}
std::string SectorString(const Sector& s) { return N(s.x) + "," + N(s.y); }

// E25: what goes on the wire for "where my player is". kNoSector is INT_MIN written without dragging <climits> in;
// the relay stores nothing for it, so an unknown sector expires the previous answer rather than replacing it with
// sector 0,0 - which is a real sector. This reads g_playerSector, the SAME value the tick copies into
// g_playerSectorTS three statements after it is written, so the two halves of the tie-break agree by construction.
const int kNoSector = (-2147483647 - 1);
static int MySectorForRelayX() { return (g_playerSector.x >= 0 && g_playerSector.y >= 0) ? g_playerSector.x : kNoSector; }
static int MySectorForRelayY() { return (g_playerSector.x >= 0 && g_playerSector.y >= 0) ? g_playerSector.y : kNoSector; }
/* T-306 fold 1: a player sector as it went on the wire - "unknown" for kNoSector (any negative), else "x,y". */
static std::string SentSectorString(int x, int y) { return (x < 0 || y < 0) ? std::string("unknown") : (N(x) + "," + N(y)); }
/* the player-sector list as it went on the wire: "x,y;x,y" in order (the followed character's first), "unknown" for none */
static std::string PlayerAreasString(const std::vector<int>& xy)
{
    if (xy.size() < 2) return std::string("unknown");
    std::string o;
    for (size_t i = 0; i + 1 < xy.size(); i += 2) { if (i != 0) o += ";"; o += N(xy[i]) + "," + N(xy[i + 1]); }
    return o;
}
/* M6 fold 1 (review of 49bac485, MED 2) - LEAVING A WORLD EMPTIES THIS GAME'S AREA SETS AT ONCE. A game with no world sends no
   AREAS (the two bail-outs in ZonesTick), so the world server kept its last delivery set for up to its 10 s grace and AREA
   traffic kept reaching a game with no world (owner decision 57). ONE AREAS with count 0 and no player sector goes out on the
   world teardown (store.cpp TeardownBroadcastLateLog, the normal path; if an unwind skipped it, the flag ZonesForgetHeldGrid
   raised makes the next tick send it first) and when the tick bails out for no zone manager or no player - only if the last
   AREAS this game sent listed sectors, so it goes ONCE, never every tick. The world server's answer: empty sets and cleared
   catch-up stamps (whatever this game loads next is caught up in full). T-1724: the teardown's report alone says that the world is
   left (coopdrop::kAreasFlagWorldLeft), and it goes after an empty last report too, once per world. MAIN THREAD. */
void ZonesAreasLeave(const char* why)
{
    const int left = g_areasLeaveOwed != 0 ? 1 : 0;   /* a teardown raised it; the bail-outs of ZonesTick alone do not leave a world */
    if (coopdrop::AreasLeaveDue(g_areasLastNonEmpty, left, g_areasWorldSaid) == 0) { g_areasLeaveOwed = 0; return; }
    for (size_t i = 0; i + 1 < g_lastSentXY.size(); i += 2) GroundAreaReportNote(g_lastSentXY[i], g_lastSentXY[i + 1], 1);   /* T-1587 review fold 3: this empty report ends every holding too - the close records first */
    if (!StoreSendAreas(0, 0, 0, 0, 0, left)) return;   /* no notebook link: its PeerGone already dropped the sets; tried again on the next bail-out */
    g_areasLastNonEmpty = 0; g_areasLeaveOwed = 0; ++g_areasLeaveSent;
    if (left != 0) g_areasWorldSaid = 0;
    g_earlyHaveRegular = 0; g_lastSentXY.clear(); g_lastSentLoading = 0; g_regularThisWorld = 0;   /* T-1547: no loading mark builds on the old world; T-1442 step 1b: no early report until a regular one names areas again */
    DebugLog(std::string("[ZONES] one empty AREAS sent (") + (why != 0 ? why : "?") + ") - the world server stops sending this game AREA traffic now" + (left != 0 ? ", and hears that the world is left" : "") + " (areasLeaveSent "
             + N(g_areasLeaveSent) + ")");
}
/* One line each time the loaded set names different areas or comes from a different source: how many areas, by the engine's
   reasons (or the 7x7 probe when the engine's list could not be read), and how many lie outside the watched character's 7x7.
   Each listed area carries its reasons [camera, player character, town]. MAIN THREAD. */
static void ZonesLogLoadedChange(const std::vector<loadedzones::Area>& areas, int fromList)
{
    static std::vector<loadedzones::Area> s_last; static int s_lastFromList = -1;
    if (fromList == s_lastFromList && loadedzones::SameAreas(areas, s_last)) return;
    s_last = areas; s_lastFromList = fromList; ++g_zlChanges;
    loadedzones::Sources src; loadedzones::CountSources(areas, g_playerSector.x, g_playerSector.y, kRing, &src);
    std::string list;
    for (size_t i = 0; i < areas.size(); ++i)
    {
        if (i != 0) list += " ";
        list += N((long long)areas[i].x) + "," + N((long long)areas[i].y);
        if (fromList == 1)
        {
            list += "["; list += (areas[i].why & loadedzones::kWhyCamera) ? "c" : "-"; list += (areas[i].why & loadedzones::kWhyPlayer) ? "p" : "-";
            list += (areas[i].why & loadedzones::kWhyTown) ? "t" : "-"; list += "]";
        }
    }
    const std::string from = (fromList == 1)
        ? "the engine's active-zone list - by reason (an area can have several): camera " + N((long long)src.camera) + ", player characters " + N((long long)src.player)
          + ", towns " + N((long long)src.town) + ", none now (lease running out) " + N((long long)src.leaseOnly)
        : std::string("the 7x7 probe around the watched character (the engine's list could not be read)");
    DebugLog("[ZONES] loaded set: " + N((long long)src.total) + " area(s) from " + from + "; outside the watched character's 7x7 around "
             + SectorString(g_playerSector) + ": " + N((long long)src.outsideRing) + " list=" + list);
}
/* T-1442 step 1b (F1421): THE EARLY AREA REPORT'S EVENTS. ZonesAreaEventNamed: an area update changed the area's loaded byte or unloaded
   it (main thread - the area is named and kept for the clear test; off the main thread, unplaced or past kAreaEvMax it is UNNAMED);
   ZonesAreaUnloadBegin (below): the unload hook (items.cpp detour_zoneDeactivate, any thread) - inside the area update's original on the main
   thread the update's own answer names it; anywhere else it is UNNAMED. An unnamed event is cleared only by a regular report (fold 1b-2,
   review SHOULD 2: an early read racing an off-thread unload must not clear it). Interlocked writes only; nothing is read or sent here. */
static void ZonesAreaEventUnnamed() { ::InterlockedIncrement64(&g_areaEvUnnamed); ::InterlockedIncrement(&g_areaEvUnnamedSeq); }
void FarTownQueue(int x, int y);   /* T-1469: below, with the town readers - an area's loaded event queues its far town line */
void FarTownStep();                /* T-1469: below - ZonesTick, every frame: the lines that are due */
long long FarTownStuckCount();     /* T-1469: below - the [ZONES] REPORT's farTownStuck */
/* fold 1b-3: an event is fully recorded (named, or the unnamed count raised) BEFORE g_areaEvSeq moves, so a read between the two can
   never take it as done */
static void ZonesAreaEventNamed(void* m, int before, int after, int ret)
{
    if (before < 0 || after < 0) { before = 1; after = 1; }   /* an unreadable byte: only the original's 0 answer counts */
    const int kind = loadedzones::AreaUpdateEvent(before, after, ret);
    if (kind == loadedzones::kAreaEvNone) return;
    ::InterlockedIncrement64(kind == loadedzones::kAreaEvLoaded ? &g_areaEvLoaded : &g_areaEvUnloaded);
    const unsigned long mainId = StoreMainThreadId();
    int sx = -1, sy = -1, hx = -1, hy = -1, named = 0;
    if (mainId != 0 && ::GetCurrentThreadId() == (DWORD)mainId)
    {
        void* zm = ZoneManagerPtr();
        if (loadedzones::SectorOfZoneAt((unsigned long long)(uintptr_t)zm, (unsigned long long)(uintptr_t)m, &sx, &sy) == 1) named = 1;
        else if (ReadZoneHeaderSectorPod(m, &hx, &hy) == 1 && loadedzones::InGrid(hx, hy) != 0) { sx = hx; sy = hy; named = 1; }
        if (named != 0 && kind == loadedzones::kAreaEvLoaded) FarTownQueue(sx, sy);   /* T-1469: the far town line, kFramesAfterLoad ticks from now */
        if (named != 0 && g_areaEvN >= kAreaEvMax) { ::InterlockedIncrement64(&g_areaEvDropped); named = 0; }   /* overflow: owed until a regular report */
    }
    if (named != 0) { g_areaEv[g_areaEvN * 3] = sx; g_areaEv[g_areaEvN * 3 + 1] = sy; g_areaEv[g_areaEvN * 3 + 2] = kind; ++g_areaEvN; }
    else ZonesAreaEventUnnamed();
    ::InterlockedIncrement(&g_areaEvSeq);
}
/* the area's 'loaded' byte (ZoneMap +0xB3, written only by the copy routine the update runs, F1421): 1 / 0, -1 unreadable */
static int ZoneMapLoadedBytePod(void* m)
{
    __try { return *((const unsigned char*)m + loadedzones::kZoneMapLoadedByte) != 0 ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
typedef unsigned long long (*ZoneMapUpdateFn)(void* zoneMap);
static ZoneMapUpdateFn g_zoneMapUpdateOrig = 0;
static unsigned long long ZoneMapUpdateCallOrig(void* m)
{
    ++g_zoneMapUpdateDepth;
    unsigned long long r = 0;
    __try { r = g_zoneMapUpdateOrig(m); }
    __finally { --g_zoneMapUpdateDepth; }
    return r;
}
/* EVERY FRAME, EVERY LISTED AREA (0xA11B70 calls the update once per area, main thread): two byte reads and a compare; the event path
   runs only when the byte moved or the original unloaded the area (the caller reads the answer's low byte, decomp_a11b70.txt:88) */
static unsigned long long detour_ZoneMapUpdate(void* m)
{
    const int before = ZoneMapLoadedBytePod(m);
    const unsigned long long r = ZoneMapUpdateCallOrig(m);
    const int after = ZoneMapLoadedBytePod(m);
    if (before == after && (r & 0xFF) != 0) return r;
    ZonesAreaEventNamed(m, before, after, (int)(r & 0xFF));
    return r;
}
/* fold 1b-3 (review item 2): THE UNLOAD HOOK runs BEFORE the engine's unload clears the loaded byte and drops the area (F1421: 0x9FDAB0 is
   called from 0xA09620 / 0xA098E0 before +0xB3 is cleared). Inside the area update's original (main thread) the update's own 0 answer
   names the area once the unload is done - nothing here. Anywhere else the area is not known (the hook gets the ZoneMapContent, no proven
   way to its area): the event is UNNAMED (raised before g_areaEvSeq moves) and the unload is IN FLIGHT until the hook returns - a regular
   read that saw an unload in flight clears no unnamed event, and no early read ever does (EarlyClears). */
void ZonesAreaUnloadBegin()
{
    ::InterlockedIncrement(&g_unloadInFlight);
    const unsigned long mainId = StoreMainThreadId();
    if (mainId != 0 && ::GetCurrentThreadId() == (DWORD)mainId && g_zoneMapUpdateDepth > 0) return;   /* the area update's own 0 answer names it */
    ZonesAreaEventUnnamed();
    ::InterlockedIncrement(&g_areaEvSeq);
}
void ZonesAreaUnloadEnd() { ::InterlockedDecrement(&g_unloadInFlight); }
void InstallZonesAreaUpdate()
{
    if (g_zoneMapUpdateHook != 0) return;
    if (kZnMapUpdateRva == 0) g_zoneMapUpdateHook = -1;
    else g_zoneMapUpdateHook = (coop::AddHook((void*)coop::AddrAbs(kZnMapUpdateRva), (void*)&detour_ZoneMapUpdate, (void**)&g_zoneMapUpdateOrig) == coop::SUCCESS) ? 1 : -2;
    if (g_zoneMapUpdateHook == 1) DebugLog("[ZONES] hook installed: the area update (1.0.65 0xA0A960 / 1.0.68 0xA0B830) - an area loaded or unloaded marks the area report owed; ZonesTick sends it at its next run");
    else ErrorLog(std::string("[ZONES] the area update hook is NOT installed (") + (g_zoneMapUpdateHook == -1 ? "no ZoneMapUpdate row in the address table" : "AddHook failed")
                  + ") - this game reports its areas on its 1 s clock only, as before");
}
/* T-1008 (owner 1971 road b; F2341 / F2342): THE SQUAD KEEP CHECK. Each frame the engine asks of every awake squad (ActivePlatoon) whether
   it stays awake (1.0.68 0x4FEBD0 / 1.0.65 0x4FE140, decomp_4febd0.txt): kept when its player pointer (+0xE8) is set, a member is of a
   player faction, no area lies at its stored spot (+0xB4 / +0xBC), or that spot is inside its area's keep box - the area widened by 10
   and narrowed by 170 on each side whose neighbour area is not loaded; otherwise a 4 s grace (+0xB0) runs down and then it answers 0 (put
   away). Another player's characters copied here stand in that player's stand-in faction, and the strip along a side this game has not
   loaded put them away while they stood on loaded ground in their own area (F2341) - then came back, again and again. The original is
   called first; only when it answers put away for a squad of a stand-in faction whose own area (the one the engine looked up at the
   stored spot: ZoneManager + 0xC8 + (sx * 64 + sy) * 0x168, 0xA08AE0) has its +0xB1 or +0xB0 flag set (0xA090B0 / 0xA090D0 - the
   engine's own "own area loaded" test in this function) does the hook write the engine's own keep branch: grace +0xB0 = 4.0, area +0x90
   = that area, answer 1 (cooplo::KeepCheckSpare). T-1008 fold (MED-2; owner 1971 road b spares stand-in COPIES): the squad must also
   hold a LIVE copy of a connected player's character (SquadHoldsLiveCopy: a member this game puppets for its owner's game) - a
   stand-in squad of an offline player's saved characters, or of this game's own twins waiting in the twin queue, keeps the engine's
   answer (counted noCopy). T-1356 (design A, F2343 / F2344): a LENT RAID COPY - a sleeping raid squad another game lent this one, in a
   real NPC faction - is spared the same way while its lend is open (store.cpp StoreRaidLentState - an entry marked destroyed off the main
   thread counts as ended - cooplo::KeepCheckSpareLent; the whole order is cooplo::KeepCheckStep; counted
   sparedLent): the engine put it away in the strip every ~1.1 s, travelled and woke it, and its walk took it back. T-1356 design H
   (F2365 / F2366): ONLY WHILE IT MOVES - a lent copy whose stored point moved cooplo::kLentMoveMinUnits or less since the last put-away
   answer judged for it (cooplo::LentMoveStep, g_skcMoves, main thread) gets the engine's put-away (counted notMovingLent), and
   RaidLentAtSleep gave it back (raidsq::kSlAtRestNoWake - T-1384 D2: now kept, left to its engine's own update, F2413); a full table gives the engine's answer too (counted moveTableFull). Every
   other squad gets the engine's answer untouched. A spared squad whose own area unloads gets the engine's countdown again (a lent copy
   then meets the lend's give-back line at its put-away, store.cpp RaidLentAtSleep). */
static long long g_skcSpared = 0, g_skcFaultRead = 0, g_skcNoCopy = 0, g_skcOffMain = 0, g_skcSparedLent = 0, g_skcStillLent = 0, g_skcMoveFull = 0, g_skcSeenLent = 0, g_skcMoveCleared = 0;
static swlogbudget::Gate s_qSkcSpared;       /* the spare line: about 5 a minute per area */
static swlogbudget::Gate s_qSkcSparedLent;   /* T-1356: the lent spare line, about 5 a minute per lent copy */
static swlogbudget::Gate s_qSkcStillLent;    /* T-1356 design H: the at-rest line, about 5 a minute per lent copy */
static swlogbudget::Gate s_qSkcSeenLent;     /* T-1356 review fold 1: the seen-by-another-camera line, about 5 a minute per lent copy */
static cooplo::LentMoveTable g_skcMoves;     /* T-1356 design H: each lent copy's stored point at its last judged put-away answer - MAIN THREAD */
typedef unsigned long long (*SquadKeepCheckFn)(void* activePlatoon);
static SquadKeepCheckFn g_squadKeepCheckOrig = 0;
static int g_squadKeepCheckHook = 0;   /* 0 not tried, 1 installed, -1 no address row, -2 AddHook failed */
/* the squad's platoon (ActivePlatoon +0x78, the key of the lend registry) and faction (Platoon +0x10 -> Faction, as spawn.cpp
   ReadPlatoonFactionPod) and its stored spot; 1 read, 0 faulted */
static int SquadKeepReadPod(void* ap, void** platoonOut, void** faction, float* x, float* z)
{
    *platoonOut = 0; *faction = 0; *x = 0.0f; *z = 0.0f;
    __try
    {
        const char* a = (const char*)ap;
        *x = *(const float*)(a + 0xB4); *z = *(const float*)(a + 0xBC);
        const char* platoon = *(char* const*)(a + 0x78);
        if (!PlausiblePod(platoon)) return 1;
        *platoonOut = (void*)platoon;
        *faction = *(void* const*)(platoon + 0x10);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static int SquadKeepWritePod(void* ap, void* zone)
{
    __try { *(float*)((char*)ap + 0xB0) = 4.0f; *(void**)((char*)ap + 0x90) = zone; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static unsigned long long detour_SquadKeepCheck(void* ap)
{
    const unsigned long long r = g_squadKeepCheckOrig(ap);
    cooplo::KeepCheckIn in; in.engineKeeps = (r & 0xFF) != 0 ? 1 : 0;   /* kept: the engine's answer */
    void* p = 0; void* f = 0; float x = 0.0f, z = 0.0f; int sx = 0, sy = 0; void* zone = 0;
    int verdict = cooplo::kKcEngine;
    for (int n = 0; n < 16; ++n)   /* the order is cooplo::KeepCheckStep's: each read is made only when the step asks for it (at most 9 steps; the bound only guards a read that answered kKcUnread) */
    {
        const int step = cooplo::KeepCheckStep(in);
        if (step == cooplo::kKcNeedMain)
        {
            const unsigned long mainId = StoreMainThreadId();   /* the copy and puppet tables below are main-thread only */
            in.onMain = (mainId != 0 && ::GetCurrentThreadId() == (DWORD)mainId) ? 1 : 0;
            if (in.onMain == 0) ++g_skcOffMain;
        }
        else if (step == cooplo::kKcNeedSquad) { in.squadRead = SquadKeepReadPod(ap, &p, &f, &x, &z); if (in.squadRead == 0) ++g_skcFaultRead; }
        else if (step == cooplo::kKcNeedStandIn)
            in.standIn = PlausiblePod(f) ? cooplo::KeepCheckStandIn(IsStandInFaction((::Faction*)f) ? 1 : 0, StandInRecordSlot((::Faction*)f)) : 0;
        else if (step == cooplo::kKcNeedLent) { int ended = 0; in.lent = StoreRaidLentState(p, &ended); in.ended = ended; }   /* T-1356: a lent raid copy is of a real faction - asked only of a put-away non-stand-in squad */
        else if (step == cooplo::kKcNeedOwnArea)
        {
            sx = (int)floorf((kSectorOrigin + x) / kSectorSize); sy = (int)floorf((kSectorOrigin + z) / kSectorSize);
            in.ownAreaLoaded = ZoneKeepSectorTri(sx, sy);
        }
        else if (step == cooplo::kKcNeedLive) { in.liveCopy = SquadHoldsLiveCopy(ap); if (in.liveCopy != 1) ++g_skcNoCopy; }   /* read last: a squad walk, only for a put-away stand-in squad in its own loaded area */
        else if (step == cooplo::kKcNeedAreaNamed)
        {   /* the area's own words name it, as every hand-off to the engine checks */
            int rx = -1, ry = -1;
            in.areaNamed = (ZoneMapOfSectorPod(sx, sy, &zone, &rx, &ry) == 1 && zone != 0 && rx == sx && ry == sy) ? 1 : 0;
        }
        else if (step == cooplo::kKcNeedPeerSeen) in.peerSeen = SquadSeenByPeerCamera(ap);   /* T-1356 review fold 1: a member in another game's camera view (main thread) */
        else if (step == cooplo::kKcNeedMoved) in.moved = cooplo::LentMoveStep(&g_skcMoves, (unsigned long long)(uintptr_t)p, x, z, ::GetTickCount());   /* T-1356 design H (main thread: asked after onMain) */
        else if (step == cooplo::kKcNeedWrite) { in.written = SquadKeepWritePod(ap, zone); if (in.written == 0) ++g_skcFaultRead; }
        else { verdict = step; break; }
    }
    if (in.onMain == 1 && in.lent == 1 && in.ended != 0) cooplo::LentMoveForget(&g_skcMoves, (unsigned long long)(uintptr_t)p);   /* T-1356 design H: its lend ended - its row goes */
    if (verdict == cooplo::kKcEngine) return r;
    if (verdict == cooplo::kKcStillLent)
    {   /* T-1356 design H: a lent copy at rest (or no room in the table) - the engine puts it away; RaidLentAtSleep keeps it (T-1384 D2) */
        if (in.moved == cooplo::kLmFull) ++g_skcMoveFull; else ++g_skcStillLent;
        const std::string who = StoreRaidLentName(p);
        SW_RATELOG(s_qSkcStillLent, "[ZONES] lent copy at rest", swlogbudget::KeyOf(who.c_str()), who.c_str(),
                   "[ZONES] a lent raid copy " + who + " at " + N((long long)x) + "," + N((long long)z) + " (area " + N((long long)sx) + "," + N((long long)sy)
                   + ", loaded) is not spared: " + (in.moved == cooplo::kLmFull ? std::string("the moving-copy table is full") : in.moved == cooplo::kLmBadSpot ? std::string("its stored point did not read")
                                                  : "it moved " + N((long long)cooplo::kLentMoveMinUnits) + " u or less since its last put-away answer (at rest)")
                   + " and no other game's camera sees a member - the engine's answer stands (put away unless a member is on this game's screen; at rest it is KEPT asleep and left to its engine's own update - the store REPORT's raidLendAtRestKept) (squadKeep notMovingLent "
                   + N(g_skcStillLent) + ", moveTableFull " + N(g_skcMoveFull) + ")");
        return r;
    }
    if (verdict == cooplo::kKcSpareLentSeen)
    {   /* T-1356 review fold 1: at rest, but another player's camera sees a member - kept as that player's own game would */
        ++g_skcSeenLent;
        const std::string who = StoreRaidLentName(p);
        SW_RATELOG(s_qSkcSeenLent, "[ZONES] lent copy seen by another camera", swlogbudget::KeyOf(who.c_str()), who.c_str(),
                   "[ZONES] a lent raid copy " + who + " at rest at " + N((long long)x) + "," + N((long long)z) + " (area " + N((long long)sx) + "," + N((long long)sy)
                   + ", loaded) is kept: a member stands where another game's camera sees it (as the engine keeps a squad on a player's screen) (squadKeep seenLent " + N(g_skcSeenLent) + ")");
        return 1;
    }
    if (verdict == cooplo::kKcSpareLent)
    {
        ++g_skcSparedLent;
        const std::string who = StoreRaidLentName(p);
        SW_RATELOG(s_qSkcSparedLent, "[ZONES] lent copy kept", swlogbudget::KeyOf(who.c_str()), who.c_str(),
                   "[ZONES] a lent raid copy " + who + " (its lend open) at " + N((long long)x) + "," + N((long long)z) + " (area " + N((long long)sx) + "," + N((long long)sy)
                   + ", loaded) is kept while it moves (" + (in.moved == cooplo::kLmFirst ? std::string("the first answer judged for it") : "it moved more than " + N((long long)cooplo::kLentMoveMinUnits) + " u since its last")
                   + "): the engine's keep check would put it away at the edge of an area side this game has not loaded (squadKeepSparedLent " + N(g_skcSparedLent) + ")");
        return 1;
    }
    ++g_skcSpared;
    char area[32];
    _snprintf_s(area, sizeof(area), _TRUNCATE, "area %d,%d", sx, sy);
    SW_RATELOG(s_qSkcSpared, "[ZONES] stand-in squad kept", swlogbudget::KeyOf(area), area,
               "[ZONES] a stand-in squad holding a live copy at " + N((long long)x) + "," + N((long long)z) + " (area " + N((long long)sx) + "," + N((long long)sy)
               + ", loaded) is kept: the engine's keep check would put it away at the edge of an area side this game has not loaded (squadKeepSpared "
               + N(g_skcSpared) + ")");
    return 1;
}
/* T-1356 review fold 4: the move table's rows are keyed by platoon address, which a destroyed copy, the next world and the next session
   reuse. MAIN THREAD */
void ZonesKeepLentForget(void* platoon) { cooplo::LentMoveForget(&g_skcMoves, (unsigned long long)(uintptr_t)platoon); }
void ZonesKeepLentForgetAll(const char* why)
{
    int n = 0;
    for (int i = 0; i < cooplo::kLentMoveRows; ++i) if (g_skcMoves.rows[i].key != 0) { g_skcMoves.rows[i].key = 0; ++n; }
    g_skcMoveCleared += n;
    static swlogbudget::Gate s_qSkcCleared;
    if (n > 0) SW_RATELOG(s_qSkcCleared, "[ZONES] move table cleared", 0, 0, "[ZONES] the lent copies' move table cleared (" + N((long long)n) + " rows) - " + std::string(why != 0 ? why : "?"));
}
void InstallSquadKeepCheck()
{
    if (g_squadKeepCheckHook != 0) return;
    if (kZnSquadKeepCheckRva == 0) g_squadKeepCheckHook = -1;
    else g_squadKeepCheckHook = (coop::AddHook((void*)coop::AddrAbs(kZnSquadKeepCheckRva), (void*)&detour_SquadKeepCheck, (void**)&g_squadKeepCheckOrig) == coop::SUCCESS
                                 && g_squadKeepCheckOrig != 0) ? 1 : -2;
    if (g_squadKeepCheckHook == 1) DebugLog("[ZONES] hook installed: the squad keep check (1.0.65 0x4FE140 / 1.0.68 0x4FEBD0) - a stand-in squad holding a live copy, or a lent raid copy, in its own loaded area is kept at an unloaded side");
    else ErrorLog(std::string("[ZONES] the squad keep check hook is NOT installed (") + (g_squadKeepCheckHook == -1 ? "no SquadKeepCheck row in the address table" : "AddHook failed")
                  + ") - the engine puts away another player's characters and lent raid copies standing within 160 of an area side this game has not loaded");
}
/* THE EARLY READ: the engine's loaded areas now, each judged as a FIRST SIGHT (no previous read; the report's loading mark and the default
   lengths; this read's own lag) - nothing of the 1 s clock state is read or written (g_zlPrevCd / g_zlPrevTick / g_zlLag / the regular
   read's counters stay as they are). 0 = the list could not be read. MAIN THREAD. */
static int EngineLoadedNowFirstSight(void* zm, float py, int loading, std::vector<loadedzones::Area>* out)
{
    out->clear();
    static std::vector<ZlRawArea> raw;
    float maxCamera = 0.0f; ZlReadCounts c;
    if (EngineReadRaw(zm, py, &raw, &maxCamera, &c) == 0) return 0;
    const float lag = (g_zlFullKnown != 0 && loading == 0) ? loadedzones::RenewLagSec(maxCamera, g_zlFull[0]) : 0.0f;
    for (size_t i = 0; i < raw.size(); ++i)
    {
        loadedzones::Area a; a.x = raw[i].x; a.y = raw[i].y;
        a.why = raw[i].read == 0 ? loadedzones::kWhyKept : loadedzones::WhyFromCountdowns(raw[i].why, g_zlFullKnown, loading, raw[i].cd, g_zlFull, 0, 0, lag);
        out->push_back(a);
    }
    loadedzones::Normalise(out);
    return 1;
}
static void ZonesAreaEvClear(LONG seq) { g_areaEvCleared = seq; g_areaEvN = 0; g_loadEndPending = 0; }
/* THE EARLY REPORT (ZonesTick, every frame the 1 s clock is not due): with an event owed and a regular report of this world to build on,
   read the engine's list, carry the last regular read's judgement for every area it listed (loadedzones::EarlyMerge), add an area newly
   loaded with its first-sight judgement and drop one no longer loaded; send it when it differs from the last report on the wire. One
   read a frame at most. The 1 s clock state is not touched. MAIN THREAD.
   fold 1b-2 (review SHOULD 1): THE LOADING MARK. The engine's load sets the areas' loaded bytes at its 4 -> 5 step while the zone
   manager's loading field stays 5 (decomp_a0e950.txt:77-91) and drops to 0 only later (:42, :59) - so the field is read live here (no
   global written) and the report carries the loading mark when the last regular report OR the live field says loading; the field's
   change to 'not loading' (the load's end) is itself an event that marks the report owed. */
static void ZonesEarlyReport()
{
    int liveLoading = -1;
    void* zm = 0;
    if (g_earlyHaveRegular != 0)
    {
        zm = ZoneManagerPtr();
        int f = 0;
        if (PlausiblePod(zm)) { const int known = ReadZoneMgrFieldPod(zm, &f); liveLoading = known != 0 ? loadedzones::ZonesLoading(known, f) : 1; }   /* fold 1b-3: unreadable = loading (no false load end) */
        if (liveLoading == 0 && g_liveLoadingPrev == 1) { ::InterlockedIncrement(&g_areaEvSeq); ++g_areaEvLoadEnd; g_loadEndPending = 1; }   /* the load's end */
        if (liveLoading >= 0) g_liveLoadingPrev = liveLoading;
    }
    const LONG seq = g_areaEvSeq;
    if (loadedzones::EarlyReportRuns(seq != g_areaEvCleared ? 1 : 0, 0, g_earlyHaveRegular) == 0) return;
    if (!StoreRelayLinked()) return;   /* no link: the mark stays for the first report after it */
    if (!PlausiblePod(zm) || liveLoading < 0) return;
    ++g_areasEarlyReads;
    /* fold 1b-3 (review item 1): THE MARK IS THE LIVE FIELD ALONE - the regular report's mark comes from nothing else (ZonesReadKeepInputs:
       g_zlLoading = ZonesLoading(field known, field), sent as StoreSendAreas' loading); a stale regular value would keep the load-END early
       report marked. The last regular read's judgements are carried only when that read was not loading (EarlyMerge lastJudged). */
    const int mark = liveLoading != 0 ? 1 : 0;
    static std::vector<loadedzones::Area> now, merged;
    if (EngineLoadedNowFirstSight(zm, g_earlyLastPy, mark, &now) == 0) return;
    int added = 0, removed = 0;
    loadedzones::EarlyMerge(g_earlyLastAreas, now, &merged, &added, &removed, g_earlyLastLoading == 0 ? 1 : 0);
    const int reflects = (loadedzones::EarlyReflects(merged, g_areaEv, g_areaEvN) != 0 && (g_loadEndPending == 0 || liveLoading == 0)) ? 1 : 0;
    const int unnamedOwed = g_areaEvUnnamedSeq != g_areaEvUnnamedCleared ? 1 : 0;
    std::vector<int> xy; std::vector<Sector> reported;
    for (size_t i = 0; i < merged.size(); ++i)
    {
        const loadedzones::Area& a = merged[i];
        if (loadedzones::ReportsArea(a.why, mark) == 0) { GroundAreaReportNote(a.x, a.y, 1); continue; }   /* T-1587 (T3453): the close record before this report ends the holding */
        GroundAreaReportNote(a.x, a.y, 0);
        if (loadedzones::InGrid(a.x, a.y) != 0 && g_areaQuiet[a.x][a.y] != 0) continue;   /* T-772 TEST-ONLY: left out as the regular report leaves it */
        Sector s; s.x = a.x; s.y = a.y; reported.push_back(s); xy.push_back(a.x); xy.push_back(a.y);
    }
    const int wire = (mark != 0 || StoreLoadMarkHeld() != 0) ? 1 : 0;   /* T-1547: the loader's press holds the mark on the wire until its load ends */
    const int action = loadedzones::EarlyAction(xy, wire, g_lastSentXY, g_lastSentLoading);
    const int fresh = seq != g_earlyLoggedSeq ? 1 : 0;   /* the first read since this event (counts are per event, not per frame) */
    int sent = 0;
    if (action == loadedzones::kEarlySend)
    {
        sent = StoreSendAreas(xy.empty() ? 0 : &xy[0], (int)reported.size(), g_earlyLastPs.empty() ? 0 : &g_earlyLastPs[0], (int)(g_earlyLastPs.size() / 2), wire) ? 1 : 0;
        if (sent != 0)
        {
            ++g_areasSent; ++g_areasEarlySent;
            if (xy.empty()) ++g_areasSentEmpty;
            if (wire != 0) ++g_areasSentLoading;
            StoreAreaFileNote(xy.empty() ? 0 : &xy[0], (int)reported.size(), g_earlyLastPs.empty() ? 0 : &g_earlyLastPs[0], (int)(g_earlyLastPs.size() / 2));
            if (StoreAreasTaken() != 0 && wire == 0) ZonesNoteReported(reported);
            g_areasLastNonEmpty = xy.empty() ? 0 : 1;
            g_lastSentXY = xy; g_lastSentLoading = wire;
        }
    }
    else if (fresh != 0) ++g_areasEarlySame;
    const int clears = loadedzones::EarlyClears(reflects, action, sent, unnamedOwed);
    if (sent != 0 || fresh != 0)   /* one line per send, and one per new event that sent nothing */
    {
        g_earlyLoggedSeq = seq;
        if (const int sw_qd = QuietLogDecide(&s_rlEarlyLines, "[ZONES] AREAS early", 0, 0))
        {
            ++g_earlyLines;
            std::string why;
            for (int k = 0; k < g_areaEvN; ++k)
            {
                if (k != 0) why += ";";
                why += std::string(g_areaEv[k * 3 + 2] == loadedzones::kAreaEvLoaded ? "loaded " : "unloaded ") + N((long long)g_areaEv[k * 3]) + "," + N((long long)g_areaEv[k * 3 + 1]);
            }
            if (g_loadEndPending != 0) why += std::string(why.empty() ? "" : ";") + "load end";
            if (unnamedOwed != 0) why += std::string(why.empty() ? "" : ";") + "unloaded ?";   /* the unload hook, no area named: a regular report clears it */
            std::string named;
            for (size_t i = 0; i < reported.size(); ++i) { if (i) named += " "; named += SectorString(reported[i]); }
            RateLogOut(sw_qd, std::string(action == loadedzones::kEarlySend ? (sent != 0 ? "[ZONES] AREAS early why=" : "[ZONES] AREAS early-unsent why=") : "[ZONES] AREAS early-same why=")
                     + why + " listed=" + N((long long)reported.size()) + " mark=" + (mark != 0 ? "L" : "K") + " live=" + N((long long)liveLoading) + " added=" + N((long long)added)
                     + " removed=" + N((long long)removed) + " reflects=" + N((long long)reflects) + " cleared=" + N((long long)clears) + " names=" + named);
        }
        else ++g_earlyLinesQuiet;
    }
    if (clears != 0) { ZonesAreaEvClear(seq); ++g_areasEarlyCleared; }
}
/* T-1665: THE NEW-GAME CHARACTER SCREEN CLOSED - the world server gives this game no area while its last report says that screen is open,
   so one report goes in the same frame, naming what the last one named (the same areas, player areas and loading mark; nothing is judged
   here). A send that fails is tried again next frame. Asked every frame between two timed reports; it reads the game only while the
   last report says open. MAIN THREAD. */
static void ZonesScreenClosedReport()
{
    if (StoreAreasScreenSent() == 0) return;
    if (coopdrop::NewGameScreenClosedDue(1, StoreNewGameScreenNow(), g_regularThisWorld, g_areasLeaveOwed != 0 ? 1 : 0) == 0) return;
    const std::vector<int> xy = g_lastSentXY;
    if (!StoreSendAreas(xy.empty() ? 0 : &xy[0], (int)(xy.size() / 2), g_earlyLastPs.empty() ? 0 : &g_earlyLastPs[0], (int)(g_earlyLastPs.size() / 2), g_lastSentLoading)) return;
    ++g_areasSent; ++g_areasScreenClosedSent;
    if (xy.empty()) ++g_areasSentEmpty;
    if (g_lastSentLoading != 0) ++g_areasSentLoading;
    DebugLog("[ZONES] AREAS sent at once: the new-game character screen closed - this game can be given areas again; it names the " + N((long long)(xy.size() / 2)) + " area(s) of its last report"
             + (g_lastSentLoading != 0 ? " (LOADING mark)" : ""));
}
long long g_zonesSeconds = 0;   /* T-492, MAIN THREAD: the seconds ZonesTick spent (its once-a-second work ran) */
/* T-1576 (F2445): THE JOINER'S NO-REPORT LINE, release build. With a session role and the world running, a tick that stops before
   its report (no area manager; no watched character and no last known spot) or a report StoreSendAreas refuses, for 30 s without a
   break counted from the first stopped tick (areawatch::JoinerStep), writes one line naming the gate and the watched-character pick's
   refusals - then at most once a minute (whatever the gate). "Goes again" only after a stop that wrote a line. Log only. MAIN THREAD
   (ZonesTick). */
static int g_awWorldOn = 0, g_awLastGate = 0;
static unsigned long g_awWorldFromMs = 0;
static areawatch::JoinerWatch g_aw;
static long long g_awLines = 0;
namespace { swlogbudget::Gate g_qAreaWatchEnd; }
static void AreaWatchNote(int gate)
{
    const unsigned long now = ::GetTickCount();
    const int running = GameplayRunning() ? 1 : 0;
    const int role = ConfigRole() != kRoleSingle ? 1 : 0;
    if (running == 0) g_awWorldOn = 0; else if (g_awWorldOn == 0) { g_awWorldOn = 1; g_awWorldFromMs = now; }
    if (gate != areawatch::kGateNone && role != 0 && running != 0) g_awLastGate = gate;
    const int say = areawatch::JoinerStep(&g_aw, role, running, gate, now);
    if (say == areawatch::kJoinerSayAgain)
        SW_RATELOG(g_qAreaWatchEnd, "[ZONES] area report goes again", 0, 0, std::string("[ZONES] area report goes again - the last stop was: ") + areawatch::GateText(g_awLastGate));
    if (say != areawatch::kJoinerSayStop) return;
    ++g_awLines;
    long long pc[7] = { 0, 0, 0, 0, 0, 0, 0 }; PickCounts(pc);
    DebugLog(std::string("[ZONES] no area report: stopped at ") + areawatch::GateText(gate) + " - stopped " + N((long long)((now - g_aw.stopFromMs) / 1000))
             + " s without a break, in the world " + N((long long)((now - g_awWorldFromMs) / 1000))
             + " s; watched-character pick: " + areawatch::PickWhyText(TargetHeld() ? 1 : 0, pc[0], pc[1], pc[2], pc[3], pc[4], pc[5], pc[6]) + PickReport()
             + " noZoneManager=" + N(g_noZoneManager) + " noPlayer=" + N(g_noPlayer) + " areasSent=" + N(g_areasSent)
             + " (the first line after 30 s stopped, then at most once a minute while a report stops)");
}
long long ZonesSecondCount() { return g_zonesSeconds; }
void ZonesTick()
{
    ++g_tick;
    FarTownStep();   /* T-1469: every frame - reads only, and only when an area's line is due */
    WatchTick();   /* every frame, before the watched character is asked for below: one the engine no longer knows is let go, a dead one gives way to a living one */
    static double lastReport = 0.0; const double nowR = NowSec();
    if (nowR - lastReport < 1.0) { ZonesEarlyReport(); ZonesScreenClosedReport(); return; }   /* P4s: once a second by the clock; T-1442 step 1b: between them, the early report of an area loaded / unloaded (no clock state touched) */
    void* zm = ZoneManagerPtr();
    /* E25.7 (review-p5p MEDIUM-2): a tick that cannot answer "where is my player" must not leave the last answer
       standing as though it still held. Both bail-outs clear the halo, so `ring1` reads 0 rather than granting nine
       sectors around a position nobody is at any more. */
    if (!PlausiblePod(zm)) { ++g_noZoneManager; ForgetPlayerHaloTS(); ZonesAreasLeave("no zone manager"); AreaWatchNote(areawatch::kGateNoZoneManager); return; }   /* M6 fold 1: once, if the last report listed sectors */
    ::Character* pc = GetTarget();
    float px = 0, py = 0, pz = 0;
    /* T-306: no readable watched character is not "gone" - with a last known centre the tick carries on ORPHANED (see the
       note at g_orphanCentreValid); without one (nothing watched yet in this world) it bails out as before. */
    int orphan = 0;
    if (!PlausiblePod(pc) || !ReadPosition(pc, &px, &py, &pz))
    {
        ForgetPlayerHaloTS();
        if (g_orphanCentreValid == 0) { ++g_noPlayer; if (TargetHeld()) ++g_noPlayerHeldUnreadable; else ++g_noPlayerNothingHeld; ZonesAreasLeave("no player"); AreaWatchNote(areawatch::kGateNoPlayer); return; }   /* M6 fold 1: once, if the last report listed sectors; T-1479: held-but-unreadable vs nothing held */
        orphan = 1; px = g_orphanX; py = g_orphanY; pz = g_orphanZ;
    }
    else
    {
        g_orphanCentreValid = 1; g_orphanX = px; g_orphanY = py; g_orphanZ = pz;
        if (g_orphanRun > 0)
        {
            ++g_orphanEnded;
            DebugLog("[ZONES] ORPHAN ends: a player character is watched again after " + N((long long)g_orphanRun)
                     + " orphaned tick(s) - the live report and the live player sector resume");
            g_orphanRun = 0;
        }
    }
    lastReport = nowR;   /* review-p4y MEDIUM-2: the second is spent HERE, below the last bail-out - a tick that reported nothing must not consume it */
    ++g_zonesSeconds;
    ++g_ticks;   /* review-p5a MEDIUM-3: the clock is spent here, so the count belongs here too - g_ticks is REPORTS again, not frames spent inside a bail-out window (the bail-out counters below stay frames, which is what they are) */
    g_playerSector = SectorOf(px, pz);
    g_lastPlayerSector = g_playerSector;   /* T-1402 */
    std::vector<Sector> loaded;
    /* The loaded set is every area this game's engine has loaded - around each of its player characters, its camera and its
       towns - read from the engine's own active-zone list (EngineLoadedAreas). Only when that list cannot be read does the tick
       probe the 7x7 block around the watched character instead. */
    std::vector<loadedzones::Area> areas;
    const LONG evSeqAtRead = g_areaEvSeq, evUnnamedAtRead = g_areaEvUnnamedSeq, unloadInFlightAtRead = g_unloadInFlight;   /* T-1442 step 1b: the events this read reflects (a report sent from it clears them) */
    ZonesReadKeepInputs(zm);   /* decision 1556: the loading field and the default lengths, before the list is judged */
    g_liveLoadingPrev = g_zlFieldKnown != 0 ? g_zlLoading : 1;   /* fold 1b-2: the early path's load-end edge starts from this read (fold 1b-3: unreadable = loading) */
    const int fromList = EngineLoadedAreas(zm, py, &areas);
    if (fromList == 0)
    {
        for (int dy = -kRing; dy <= kRing; ++dy)
            for (int dx = -kRing; dx <= kRing; ++dx)
            {
                Sector s; s.x = g_playerSector.x + dx; s.y = g_playerSector.y + dy;
                if (s.x < 0 || s.x > 63 || s.y < 0 || s.y > 63) continue;
                // the sector's centre in world units
                const float cx = (s.x + 0.5f) * kSectorSize - kSectorOrigin;
                const float cz = (s.y + 0.5f) * kSectorSize - kSectorOrigin;
                ++g_probes;
                const int r = IsLoadedAt(zm, cx, py, cz);
                if (r < 0) { ++g_probeFaults; continue; }
                if (r == 1) { loadedzones::Area a; a.x = s.x; a.y = s.y; a.why = loadedzones::kWhyKept; areas.push_back(a); }   /* decision 1556: no reasons here - reported, as before */
            }
        loadedzones::Normalise(&areas);
    }
    for (size_t ai = 0; ai < areas.size(); ++ai) { Sector s; s.x = areas[ai].x; s.y = areas[ai].y; loaded.push_back(s); }
    ZonesLogLoadedChange(areas, fromList);
    /* T-306 fold 1: WHAT GOES ON THE WIRE is the loaded set, live or orphaned - the same areas a live tick reports. Orphaned,
       only the player sector differs, and only from the second consecutive orphaned tick (cooporphan::OrphanSendUnknownSector). */
    if (orphan != 0)
    {
        ++g_orphanRun; ++g_orphanTicks;
        if (g_orphanRun == 1)
        {
            ++g_orphanEntered;
            DebugLog("[ZONES] ORPHAN: no live watched character - this game keeps reporting every area its engine has loaded, with its last known position (sector "
                     + SectorString(g_playerSector) + ") as the centre, as a live tick would; the player sector goes out as unknown from orphaned tick "
                     + N((long long)cooporphan::kOrphanUnknownAfterTicks));
        }
    }
    const int sendUnknown = (orphan != 0 && cooporphan::OrphanSendUnknownSector(g_orphanRun) != 0) ? 1 : 0;
    const int sendX = sendUnknown ? kNoSector : MySectorForRelayX();
    const int sendY = sendUnknown ? kNoSector : MySectorForRelayY();
    /* THE PLAYER-SECTOR LIST, built once a tick: the followed character's area (sendX, sendY) first, then every other area the engine's
       list keeps for a player character of this game, at most kAreasPlayerSectorsMax in all. The same list goes to the world server and
       draws this game's own party halo (partyNow), so this game never counts itself beside an area by a party the other games were not
       told of. The marks are kept while orphaned - another party of this game beside a town is still there; only the followed
       character's own area is a last known position then. The probe fallback (fromList 0) has no marks. Empty ("not known", m = 0)
       only when there is neither a followed area nor a mark. */
    std::vector<int> psXY;
    const int psLeftOut = loadedzones::PlayerSectorList(sendX, sendY, areas, fromList == 1 ? 1 : 0, coopdrop::kAreasPlayerSectorsMax, &psXY);
    unsigned char partyNow[loadedzones::kGrid * loadedzones::kGrid];
    loadedzones::PartyHaloFromList(psXY, loadedzones::InGrid(sendX, sendY), orphan, areas, partyNow);
    g_loaded = loaded;
    /* decision 37 amended (review-p5g HIGH-2): the same set as a locked grid, so a worker thread can ask "have I got this area
       loaded" without touching the std::vector the main thread reassigns here every second. Written under g_heldLock at the one
       place g_loaded changes, so the grid and the vector cannot disagree. */
    /* E25: where the OTHER player was last seen, resolved BEFORE the lock is taken - PeerPlayerPosition walks the
       puppet map, and no engine-side walk belongs inside g_heldLock (every holder of that lock is a bounded memset
       or grid loop, and review-p4z audited them all on that basis). An answer older than the relay's own ownership
       grace is discarded rather than used: a stale peer halo would make this game YIELD a town it is entitled to. */
    PeerPartyTS peerSec; peerSec.x = -1; peerSec.y = -1; peerSec.n = 0;
    {
        float qx = 0, qy = 0, qz = 0; double qAge = -1.0;
        if (PeerPlayerPosition(&qx, &qy, &qz, &qAge) && qAge >= 0.0 && qAge <= kPeerSectorMaxAgeSec)
        {
            const Sector f = SectorOf(qx, qz); peerSec.x = f.x; peerSec.y = f.y;
            peerSec.xs[0] = f.x; peerSec.ys[0] = f.y; peerSec.n = 1;   /* the freshest copy's area first */
            int qxs[kPeerPartyMax], qys[kPeerPartyMax];
            const int qn = PeerPlayerSectors(qxs, qys, kPeerPartyMax, kPeerSectorMaxAgeSec);   /* every copy looked at, each area once */
            for (int pq = 0; pq < qn && peerSec.n < kPeerPartyMax; ++pq)
            {
                int have = 0;
                for (int k = 0; k < peerSec.n; ++k) if (peerSec.xs[k] == qxs[pq] && peerSec.ys[k] == qys[pq]) { have = 1; break; }
                if (have == 0) { peerSec.xs[peerSec.n] = qxs[pq]; peerSec.ys[peerSec.n] = qys[pq]; ++peerSec.n; }
            }
        }
    }
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    std::memset(g_loadedHere, 0, sizeof(g_loadedHere));
    for (size_t li = 0; li < loaded.size(); ++li)
        if (loaded[li].x >= 0 && loaded[li].x < 64 && loaded[li].y >= 0 && loaded[li].y < 64) g_loadedHere[loaded[li].x][loaded[li].y] = 1;
    loadedzones::KeptGridFill(areas, g_zlLoading, &g_keptHere[0][0]);   /* fold 1 (review M2): the presumption's grid, same pass */
    g_playerYTS = py;                    /* B10-b (review-b10 M-6): out of the SAME pass as the grids */
    g_playerSectorTS = g_playerSector;   /* E13 attempt 2: the ring-1 answer comes off the same locked read as the three grids, and out of the same tick that produced them */
    g_peerSectorTS = peerSec;            /* E25: and the tie-break's other half out of the same one */
    /* the party halo out of the same pass, from exactly the list this tick sends (partyNow above). The probe fallback (fromList 0)
       carries no marks, so ring1 then follows the followed character alone. */
    std::memcpy(g_partyAreaTS, partyNow, sizeof(g_partyAreaTS));
    if (orphan != 0) { g_playerSectorTS.x = -1; g_playerSectorTS.y = -1; g_peerSectorTS.x = -1; g_peerSectorTS.y = -1; }   /* T-306: orphaned, there is no player to draw a halo round (ForgetPlayerHaloTS above) - keep it cleared */
    ::LeaveCriticalSection(&g_heldLock);
    // PROBE-START: P025
#ifdef SW_DEV_BUILD   /* T-879 A: the P025 eye (every 10 s) is the test build's only - a DEV probe; its clock and reads feed only this line */
    /* P025 (F527/E13): the client is refused throughout its own town both before and after the relay names it holder. This
       samples the SAME view the refusal path reads, for the player's own sector, every 10 s on the main thread - so the
       refusals have a continuous background to be read against instead of eight isolated lines. */
    {
        static double lastEyeP025 = 0.0;
        if (nowR - lastEyeP025 >= 10.0)
        {
            lastEyeP025 = nowR;
            const Sector ps = MyPlayerSector();
            int hP = 0, mP = 0, olP = 0, lP = 0, r1P = 0, pr1P = 0, lowP = -2, oP = -2; double ageP = -1.0;
            AreaViewTS(ps, &hP, &mP, &olP, &lP, &r1P, &pr1P, &lowP);
            AreaProbeTS(ps, &oP, &ageP);
            char bP[256];
            /* E25.9 (review-p5p MEDIUM-4): `ring1` IS GONE FROM THIS LINE. The eye asks about the player's own
               sector, from inside the tick that has just written g_playerSectorTS three statements above, so the
               Chebyshev test was abs(0) <= 1 on every line this probe could ever print - a 1 fixed by control flow,
               which a readout was reading as corroboration that the presumption was live. `peerRing1` is not
               tautological: it says whether the other player was beside this one, which is the new question. */
            /* E25 re-designed: WHICH SOURCE ANSWERED peerRing1. `relay` = the notebook process's player-sector
               table (the one that still answers inside the H047 window); `puppet` = the old path, this game's
               copies of the peer's characters, used only when no fresh relay table exists. A run in which the
               tie-break matters and this says `puppet` is a run in which the re-design did not take effect. */
            _snprintf(bP, 255, "[PROBE] TOWNALLOW eye: sector %d,%d held=%d mine=%d kept=%d peerRing1=%d peerRing1Src=%s peerLowSlot=%d owner=%d heldAge=%.2f mySlot=%d",
                      ps.x, ps.y, hP, mP, lP, pr1P, (lowP == -2 ? "puppet" : "relay"), lowP, oP, ageP, StoreMySlot());
            bP[255] = 0; DebugLog(bP);
        }
    }
#endif   /* T-879 A */
    // PROBE-END: P025
    std::string list;
    for (size_t i = 0; i < loaded.size(); ++i) { if (i) list += " "; list += SectorString(loaded[i]); }
    if (g_ticks % 5 == 1 || list != g_zonesListShown)   // one line every ~5 s and whenever the list changes; the [VERDICT] at report carries the set
    {
        const bool zonesChanged = list != g_zonesListShown;
        g_zonesListShown = list;
#ifndef SW_DEV_BUILD
        /* the release build: a changed list in full always; the 5-second repeat the first few times, then a count a minute */
        const int zonesGate = zonesChanged ? (int)kLogGateWrite : QuietLogDecide(&g_qZonesPlayer, "[ZONES] player (unchanged list, every 5 s)", 0, 0);
#else
        const int zonesGate = kLogGateWrite;
#endif
        if (zonesGate != kLogGateDrop)
        {
        (void)zonesChanged;
        const std::string zonesLine = "[ZONES] player sector=" + SectorString(g_playerSector) + " loaded(" + N((long long)loaded.size()) + ")=" + list
                 + (orphan != 0 ? " orphan=1 (last known position, no live watched character; orphaned tick " + N((long long)g_orphanRun)
                                  + ") sent=" + SentSectorString(sendX, sendY) : std::string()) + " playerAreas=" + PlayerAreasString(psXY);   /* T-306 fold 1: what actually went out while orphaned */
        // F478: the engine's own active-zone list with the reason each is alive - c = camera, p = player character, t = town
        // (ZoneMap::isActivationType 0xA07B70 over activatedCountdown[3] at +0xC0) and the seconds left on its deactivation.
        const std::string activeLine = "[ZONES] active: " + ActiveZoneReasons(zm);
        if (zonesGate == kLogGateWrite) { DebugLog(zonesLine); DebugLog(activeLine); } else { HeldLineKeep(zonesLine); HeldLineKeep(activeLine); }
        }
    }
    /* M2 (decisions 32/44/54): ONE REPORT, TO THE NOTEBOOK, FROM EITHER ROLE. The host's arm used to keep the A6
       first-loader owner map (HostNote) and send MSG_ZONES and MSG_SECTORMAP to the other game, and the client's arm
       sent MSG_ZONES; all three went with the no-notebook fallback they fed, which left the two arms the same code.
       P6c (p5z HIGH-2) - NO !empty GUARD. An empty loaded set is a REPORT, not a reason to stay silent: this message
       also carries where this game's own player is standing, and the window in which the set is empty (the 10-12 s
       after a teleport, while the engine's zone-loaded flag is still down) is the window the other game needs that
       answer in. StoreSendAreas accepts count 0 and builds a valid payload for it. The pointer is 0 rather
       than &v[0] because taking the first element of an empty vector is undefined even when nothing reads it.
       P6j (verify-p6c MEDIUM-1): THE SEND, NOT THE TICK - StoreSendAreas refuses with no notebook link and when the
       send fails, and the counters read its answer. */
    {
        if (g_areasLeaveOwed != 0) ZonesAreasLeave("world torn down");   /* M6 fold 1: an unwind skipped the teardown's send - the empty report goes BEFORE the new world's first one */
        std::vector<int> xy; xy.reserve(loaded.size() * 2);
        /* T-772 T1544 (TEST-ONLY): what this report names - the loaded set less any `areaquiet` area (g_areaQuiet). The stamps
           (ZonesNoteReported) and the area file take the same list, because each says what was SENT; `loaded` itself is untouched. */
        std::vector<Sector> reported; reported.reserve(loaded.size());
        int quietOut = 0;
        /* decision 1556: WHAT THE REPORT NAMES. Not loading: only the areas the engine KEEPS (loadedzones::ReportsArea - one countdown at its
           renewal value), so the world server never names this game for an area it is unloading, and an area it left goes at this game's
           first report without it. Loading (zone manager +0x1681D8 >= 2): every loaded area, with the loading mark - the world server
           changes no listing and no holder on it (areaclaim.h AreasReportListing); the list only says where AREA traffic goes. */
        std::string leaving;
        for (size_t i = 0; i < loaded.size(); ++i)
        {
            const Sector& s = loaded[i];
            if (i < areas.size() && loadedzones::ReportsArea(areas[i].why, g_zlLoading) == 0) { GroundAreaReportNote(s.x, s.y, 1); if (!leaving.empty()) leaving += " "; leaving += SectorString(s); continue; }   /* T-1587 (T3453): the close record before this report ends the holding */
            GroundAreaReportNote(s.x, s.y, 0);
            if (s.x >= 0 && s.x < 64 && s.y >= 0 && s.y < 64 && g_areaQuiet[s.x][s.y] != 0)
            {
                ++quietOut;
                if (g_areaQuietLogged[s.x][s.y] == 0)
                {
                    g_areaQuietLogged[s.x][s.y] = 1;
                    DebugLog("[ZONES] areaquiet: this AREAS report leaves out " + SectorString(s) + " (TEST-ONLY lever) - still loaded here and"
                             " the people this game runs there stay its own; the world server moves the area's holder once this game has been"
                             " silent on it past its grace, if another game reports it");
                }
                continue;
            }
            reported.push_back(s); xy.push_back(s.x); xy.push_back(s.y);
        }
        /* T-1547 (F2376): from the loader's own pause press to its loading field's 0 (store.cpp LoadKeepTick) every report carries the loading
           mark, so no report between the press and the load's long frames clears it on the world server; the list itself is unchanged. */
        const int wireMark = (g_zlLoading != 0 || StoreLoadMarkHeld() != 0) ? 1 : 0;
        const bool sentAreas = StoreSendAreas(xy.empty() ? 0 : &xy[0], (int)reported.size(), psXY.empty() ? 0 : &psXY[0], (int)(psXY.size() / 2), wireMark);   /* T-306 fold 1: sendX/sendY - the live sector, or unknown from the second orphaned tick */   /* decision 32: the notebook keeps the map */   /* E25: and the player sector, out of the same tick as the halo above */
        if (sentAreas) ++g_areasSent;
        AreaWatchNote(sentAreas ? (int)areawatch::kGateNone : StoreSendAreasSkip());   /* T-1576: log only */
        if (sentAreas && quietOut > 0) ++g_areaQuietReports;   /* T-772 T1544 */
        StoreAreaFileNote(xy.empty() ? 0 : &xy[0], (int)reported.size(), psXY.empty() ? 0 : &psXY[0], (int)(psXY.size() / 2));   /* this game's area file: the same lists, sent or not */
        if (sentAreas && StoreAreasTaken() != 0 && wireMark == 0) ZonesNoteReported(reported);   /* decision 1556: a loading report changes nothing the world server reads as loaded here */   /* fold 3 (T1506): what the world server now reads as loaded here - the piece writer's question; fold 4 (review): only a report the world server takes (JoinAreasAdmit) */
        if (sentAreas) { g_lastSentAny = 1; g_lastSentX = sendX; g_lastSentY = sendY; if (sendUnknown != 0) ++g_orphanSentUnknown; }   /* T-306 fold 1: for the VERDICT */
        if (sentAreas && xy.empty()) ++g_areasSentEmpty;
        if (sentAreas) { g_psSentEntries += (long long)(psXY.size() / 2); if (psLeftOut > 0) ++g_psSentCapped; if (psXY.empty()) ++g_psSentNone; }
        if (sentAreas) g_areasLastNonEmpty = xy.empty() ? 0 : 1;   /* M6 fold 1: what ZonesAreasLeave reads */
        if (sentAreas && wireMark != 0) ++g_areasSentLoading;
        if (sentAreas && !leaving.empty()) ++g_areasSentLeftOut;
        if (sentAreas)   /* T-1442 step 1b: what an early report builds on until the next regular one, and the events this read reflects are cleared */
        {
            ++g_areasRegularSent;
            g_areasWorldSaid = 1;
            g_lastSentXY = xy; g_lastSentLoading = wireMark; g_regularThisWorld = 1;   /* T-1547: the wire's mark */
            g_earlyHaveRegular = fromList == 1 ? 1 : 0;   /* the probe fallback carries no judgements to build on */
            g_earlyLastAreas = areas; g_earlyLastLoading = g_zlLoading; g_earlyLastPy = py; g_earlyLastPs = psXY;
            ZonesAreaEvClear(evSeqAtRead);
            if (unloadInFlightAtRead == 0 && g_unloadInFlight == 0) g_areaEvUnnamedCleared = evUnnamedAtRead;   /* fold 1b-3: not over an unload still running */
        }
        /* decision 1556: one line whenever what the report names changes - the kept list, the areas left out as leaving, the loading mark */
        std::string named;
        for (size_t i = 0; i < reported.size(); ++i) { if (i) named += " "; named += SectorString(reported[i]); }
        const std::string shown = (g_zlLoading != 0 ? std::string("L|") : std::string("K|")) + named + "|" + leaving + (StoreAreasScreenSent() != 0 ? "|S" : "");
        if (shown != g_reportShown)
        {
            g_reportShown = shown;
            DebugLog("[ZONES] AREAS names (" + N((long long)reported.size()) + ")=" + named
                     + (g_zlLoading != 0 ? " LOADING mark (zone manager field " + N((long long)g_zlField) + "): every loaded area; the world server changes no holder on it"
                                         : " kept" + (leaving.empty() ? std::string() : " - left out as leaving: " + leaving))
                     + (g_zlFullKnown == 0 ? " (default lengths unreadable: every loaded area taken as kept)" : std::string())
                     + (StoreAreasScreenSent() != 0 ? " - the new-game character screen is open here: the world server gives this game no area" : ""));
        }
    }
}

/* M2 (decisions 32/44/54) - THE NOTEBOOK'S ANSWER AND NO OTHER. The two role-specific fallbacks that stood here
   (the host walking the peer's MSG_ZONES set, the client reading the host's SECTORMAP) are deleted with
   ApplyRemoteZones, ApplyRemoteSectorMap and OwnedByOther. With no fresh notebook map this answers false, so a
   caller that must not read that as "nobody has it" asks RelayMapFresh() first. ANY THREAD: OtherLoadedTS takes
   g_heldLock.
   THE FREEZE RULE (manager ruling, 2026-09-22). While the NOTEBOOK link is down mid-session (T240/T241's
   kill-and-restart) there is NO live source of who has which area loaded. Nothing is inferred in its place: the
   announce pass (worldsync.cpp AnnouncePass) neither withdraws nor re-announces while the map is not fresh and
   counts each frozen pass announceStale; the W1-b effective map is carried unchanged; the writer ladder answers
   NO-ANSWER for anything it cannot decide without the notebook. */
bool OtherHasSector(const Sector& s) { return OtherLoadedTS(s) == 1; }
/* P6w (review-p6n MEDIUM-2). THE THIRD ANSWER, KEPT. 1 loaded, 0 not loaded, -1 the question could not be
   asked at all - no ZoneManager, or the engine's own probe faulted. Both of those still increment the two
   counters they always did; what is new is that a caller can now SEE which answer it got instead of reading
   a false that means three different things. IsPositionLoadedHere is unchanged in behaviour: it folds -1 into
   false, which is the safe direction for every caller that only wants a yes. */
int IsPositionLoadedHereTri(float x, float y, float z)
{
    void* zm = ZoneManagerPtr();
    if (!PlausiblePod(zm)) { ++g_posLoadedNoZm; return -1; }
    const int r = IsLoadedAt(zm, x, y, z);
    if (r < 0) { ++g_posLoadedFault; return -1; }
    return (r == 1) ? 1 : 0;
}
bool IsPositionLoadedHere(float x, float y, float z) { return IsPositionLoadedHereTri(x, y, z) == 1; }
/* mmo8a3 (zone-building-load-order.md sec. 2 item 3): the engine's OWN "this zone is loaded" byte, ZoneMap+0xB1 (the byte
   ZoneMap::isLoadedMT 0xA081E0 returns). processLoading 0xA0E950 sets it in phase 4 - after the zone's saved buildings were
   created (ZoneMapContent::_activate 0x9FEC00, phase 2) and after it joined activeZones (phase 3) - and the unload clears it
   first thing (0xA09620:14), so unlike +0xB3 (what IsPositionLoadedHere reads through 0xA0D560) it never reads a stale
   "loaded". The ZoneMap is located exactly as 0xA0D560 does it: sector = sectorRecord 0x9B1EC0 of (x, z), UNCLAMPED
   (SectorOf clamps; the engine does not), refused unless 0 <= sx < 64 and 0 <= sy < 64 (the engine answers false there),
   ZoneMap = ZoneManager + 0xC8 + (sx * 64 + sy) * 0x168. MAIN THREAD ONLY - the flag and the ZoneMap array are the frame
   thread's; any other thread is refused (-1) and counted. 1 = loaded, 0 = not, -1 = refused / no ZoneManager / faulted. */
long long g_zbOffMain = 0, g_zbNoZm = 0;
/* T-274 (t274-zone-scan.md S1): the +0xB1 read by SECTOR - the thread test, the ZoneManager test, the bounds (0 outside, as the
   engine answers) and the guarded byte, in that order (ZoneBuildingsInHereTri's, unchanged). */
int ZoneLoadedSectorTri(int sx, int sy)
{
    const unsigned long mt = StoreMainThreadId();
    if (mt == 0 || ::GetCurrentThreadId() != (DWORD)mt) { ++g_zbOffMain; return -1; }
    void* zm = ZoneManagerPtr();
    if (!PlausiblePod(zm)) { ++g_zbNoZm; return -1; }
    if (sx < 0 || sx >= 64 || sy < 0 || sy >= 64) return 0;
    __try
    {
        const unsigned char b1 = *(const unsigned char*)((uintptr_t)zm + 0xC8 + (uintptr_t)(sx * 64 + sy) * 0x168 + 0xB1);
        return (b1 != 0) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* the engine's side-neighbour test (0xA088A0) counts a neighbour as loaded when its ZoneMap +0xB1 OR +0xB0 byte is set (Read);
   the same thread test, ZoneManager test, bounds and guarded read as ZoneLoadedSectorTri above, reading both bytes */
int ZoneKeepSectorTri(int sx, int sy)
{
    const unsigned long mt = StoreMainThreadId();
    if (mt == 0 || ::GetCurrentThreadId() != (DWORD)mt) { ++g_zbOffMain; return -1; }
    void* zm = ZoneManagerPtr();
    if (!PlausiblePod(zm)) { ++g_zbNoZm; return -1; }
    if (sx < 0 || sx >= 64 || sy < 0 || sy >= 64) return 0;
    __try
    {
        const unsigned char* zone = (const unsigned char*)((uintptr_t)zm + 0xC8 + (uintptr_t)(sx * 64 + sy) * 0x168);
        return (zone[0xB1] != 0 || zone[0xB0] != 0) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* T-936: MAIN THREAD. The ZoneMap of area (sx, sy), located as ZoneLoadedSectorTri locates it (ZoneManager + 0xC8 + (sx * 64 + sy)
   * 0x168), and its own area words +0x18 / +0x1C (the x / y ReadZoneReasonPod reads from an active zone). 1 = read; 0 = off the grid;
   -1 refused off the main thread / no ZoneManager / faulted (counted as ZoneLoadedSectorTri's are). The caller compares the words
   with (sx, sy) before handing *zone to the engine. */
int ZoneMapOfSectorPod(int sx, int sy, void** zone, int* rx, int* ry)
{
    *zone = 0; *rx = -1; *ry = -1;
    const unsigned long mt = StoreMainThreadId();
    if (mt == 0 || ::GetCurrentThreadId() != (DWORD)mt) { ++g_zbOffMain; return -1; }
    void* zm = ZoneManagerPtr();
    if (!PlausiblePod(zm)) { ++g_zbNoZm; return -1; }
    if (sx < 0 || sx >= 64 || sy < 0 || sy >= 64) return 0;
    __try
    {
        char* z = (char*)((uintptr_t)zm + 0xC8 + (uintptr_t)(sx * 64 + sy) * 0x168);
        *rx = *(const int*)(z + 0x18); *ry = *(const int*)(z + 0x1C);
        *zone = z;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *zone = 0; return -1; }
}
/* the live keep question at a squad's centre - asked at the moment of each hand-over decision and each take */
int EngineKeepsHere(float x, float z)
{
    const int sx = (int)floorf((kSectorOrigin + x) / kSectorSize);
    const int sy = (int)floorf((kSectorOrigin + z) / kSectorSize);
    const int self = ZoneKeepSectorTri(sx, sy);
    if (self <= 0) return self;
    const int w = sx > 0 ? ZoneKeepSectorTri(sx - 1, sy) : 1;   /* off the grid: the engine has no neighbour there to narrow by */
    const int e = sx < 63 ? ZoneKeepSectorTri(sx + 1, sy) : 1;
    const int so = sy > 0 ? ZoneKeepSectorTri(sx, sy - 1) : 1;
    const int no = sy < 63 ? ZoneKeepSectorTri(sx, sy + 1) : 1;
    return cooplo::EngineKeepsAt(x, z, sx * kSectorSize - kSectorOrigin, sy * kSectorSize - kSectorOrigin, kSectorSize, self, w, e, so, no, cooplo::kKeepMarginUnits);
}
int ZoneBuildingsInHereTri(float x, float y, float z)
{
    (void)y;
    const int sx = (int)floorf((kSectorOrigin + x) / kSectorSize);
    const int sy = (int)floorf((kSectorOrigin + z) / kSectorSize);
    return ZoneLoadedSectorTri(sx, sy);   /* T-274: the sector arithmetic + the by-sector read */
}
void ZoneBuildingsGateRefusals(long long* offMain, long long* noZm) { *offMain = g_zbOffMain; *noZm = g_zbNoZm; }
Sector MyPlayerSector() { return g_playerSector; }
Sector MyLastPlayerSector() { return g_lastPlayerSector; }   /* T-1402: see zones.h */
void ForgetLastPlayerSector() { const Sector none = { -1, -1 }; g_lastPlayerSector = none; }   /* T-1402 fold 4: see zones.h */
bool SectorInMyRing(const Sector& s, int ring) { return g_playerSector.x >= 0 && abs(s.x - g_playerSector.x) <= ring && abs(s.y - g_playerSector.y) <= ring; }
bool SectorLoadedHere(const Sector& s) { for (size_t i = 0; i < g_loaded.size(); ++i) if (g_loaded[i].x == s.x && g_loaded[i].y == s.y) return true; return false; }   /* review-p4w HIGH-1: the 7x7 probe box is NOT what the relay knows; g_loaded is */

void ReportZones()
{
    const std::string q(1, (char)34);
    std::string list;
    for (size_t i = 0; i < g_loaded.size(); ++i) { if (i) list += " "; list += SectorString(g_loaded[i]); }
    DebugLog("[ZONES] REPORT ticks=" + N(g_ticks) + " probes=" + N(g_probes) + " probeFaults=" + N(g_probeFaults)
             + " noZoneManager=" + N(g_noZoneManager) + " noPlayer=" + N(g_noPlayer) + " orphan[entered,ticks,ended,sentUnknown,runNow]=" + N(g_orphanEntered) + "," + N(g_orphanTicks) + "," + N(g_orphanEnded) + "," + N(g_orphanSentUnknown) + "," + N((long long)g_orphanRun) + " posLoadedFault=" + N(g_posLoadedFault) + " posLoadedNoZm=" + N(g_posLoadedNoZm)
             + " zoneList[reads,faults,listed,notLoaded,notInArray,headerDiffers,unplaced,probeFaults,changes]=" + N(g_zlReads) + "," + N(g_zlFaults) + "," + N(g_zlListed)
             + "," + N(g_zlNotLoaded) + "," + N(g_zlNotInArray) + "," + N(g_zlHeaderDiffers) + "," + N(g_zlUnplaced) + "," + N(g_zlProbeFaults) + "," + N(g_zlChanges)
             + " playerSector=" + SectorString(g_playerSector) + " loaded=" + N((long long)g_loaded.size())
             + " yieldedNearPeer=" + N((long long)g_yieldedNearPeer) + " peerSect[recv,valid,ring1Relay,ring1Puppet,presumedEmptyGranted,preWelcomeIgnored]=" + N((long long)g_peerSectRecv) + "," + N((long long)g_peerSectValid) + "," + N((long long)g_peerSectRing1Relay) + "," + N((long long)g_peerSectRing1Puppet) + "," + N((long long)g_peerSectPresumedEmpty) + "," + N((long long)g_peerSectPreWelcomeIgnored) + " (presumedEmptyGranted is NOT the old presumedEmpty - it counts ring-1 presumptions actually GRANTED, where the old name counted views on which one was on offer; preWelcomeIgnored is PLAYERSECTORS tables dropped because this link's WELCOME had not been processed yet)"
             + " areasSent=" + N(g_areasSent) + " areasSentEmpty=" + N(g_areasSentEmpty) + " areasSentLoading=" + N(g_areasSentLoading) + " areasSentLeftOut=" + N(g_areasSentLeftOut) + " areasScreen[sent,closedSent,now]=" + N(StoreAreasScreenReports()) + "," + N(g_areasScreenClosedSent) + "," + N((long long)StoreAreasScreenSent()) + " playerSecSent[entries,capped,unknown]=" + N(g_psSentEntries) + "," + N(g_psSentCapped) + "," + N(g_psSentNone) + " areasLeaveSent=" + N(g_areasLeaveSent) + " holderLines[changes,quiet]=" + N(g_holderChanges) + "," + N(g_holderLinesQuiet) + handover::GameReportToken() + " inventRefusedTeardown=" + N((long long)g_inventRefusedTeardown)
             + " areaMapHold[armed,mapsHeld,released,now]=" + N(g_amHoldArmed) + "," + N(g_amHoldMaps) + "," + N(g_amHoldReleased) + "," + N((long long)g_amHoldN)   /* T-1100 TEST-ONLY */
             + " areasEarly[sent,same,reads,cleared,regularSent,lines,linesQuiet]=" + N(g_areasEarlySent) + "," + N(g_areasEarlySame) + "," + N(g_areasEarlyReads) + "," + N(g_areasEarlyCleared) + "," + N(g_areasRegularSent) + "," + N(g_earlyLines) + "," + N(g_earlyLinesQuiet)   /* T-1442 step 1b */
             + " areaEv[loaded,unloaded,unnamed,dropped,owed,hook]=" + N((long long)g_areaEvLoaded) + "," + N((long long)g_areaEvUnloaded) + "," + N((long long)g_areaEvUnnamed) + "," + N((long long)g_areaEvDropped) + "," + N((long long)(g_areaEvSeq != g_areaEvCleared ? 1 : 0)) + "," + N((long long)g_zoneMapUpdateHook) + " areaEvLoadEnd=" + N(g_areaEvLoadEnd)
             + " squadKeep[hook,spared,readFault,noCopy,offMain,sparedLent,notMovingLent,moveTableFull,seenLent,moveCleared]=" + N((long long)g_squadKeepCheckHook) + "," + N(g_skcSpared) + "," + N(g_skcFaultRead) + "," + N(g_skcNoCopy) + "," + N(g_skcOffMain) + "," + N(g_skcSparedLent) + "," + N(g_skcStillLent) + "," + N(g_skcMoveFull) + "," + N(g_skcSeenLent) + "," + N(g_skcMoveCleared)   /* T-1008; T-1356 sparedLent; design H notMovingLent, moveTableFull; review folds seenLent, moveCleared */
             + " farTownStuck=" + N(FarTownStuckCount())   /* T-1469: towns seen with the far model shown while their area is loaded */
             + " noPlayerWhy[heldUnreadable,nothingHeld]=" + N(g_noPlayerHeldUnreadable) + "," + N(g_noPlayerNothingHeld) + PickReport()
             + " noReportLines[lines,lastGate,sendSkip]=" + N(g_awLines) + "," + N((long long)g_awLastGate) + "," + N((long long)StoreSendAreasSkip())   /* T-1576 (F2445) */   /* T-1479 (F2050): the centring pick's state, ai_spike.cpp */
             + " (areasSent is AREAS messages this game got onto the wire to the NOTEBOOK; areasSentEmpty is"
               " the span of those whose loaded set was empty. A zero here on a linked game is a game never reporting"
               " its areas. mapSent, mapRecv, mapSkippedRelay, sent and recv - the session-link SECTORMAP / ZONES"
               " counters - are RETIRED with the two messages, so a readout writes ABSENT for them; the sectormap"
               " VERDICT went with the owner map it printed.)");
    SW_DEVLOG("[VERDICT] {" + q + "ev" + q + ":" + q + "zones" + q + "," + q + "host" + q + ":" + (net::SessionIsHost() ? "1" : "0")
             + "," + q + "playerSector" + q + ":" + q + SectorString(g_playerSector) + q
             + "," + q + "orphan" + q + ":" + q + (g_orphanRun > 0 ? "1" : "0") + q + "," + q + "sentSector" + q + ":" + q + (g_lastSentAny != 0 ? SentSectorString(g_lastSentX, g_lastSentY) : std::string("none")) + q   /* T-306 fold 1 */
             + "," + q + "loaded" + q + ":" + q + list + q + "}");
}

} // namespace coop

namespace coop {
// P4b: thread-safe "does the host hold this sector" for the client (fails closed: no map or a stale one -> -1). Key() = y*64 + x.
int HostHoldsSectorTS(const Sector& s)
{
    if (s.x < 0 || s.x >= 64 || s.y < 0 || s.y >= 64) return 0;
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    int held = (g_hostHeldAt > 0.0 && NowSec() - g_hostHeldAt <= 5.0) ? (int)g_hostHeld[s.x][s.y] : -1;
    if (held >= 0 && g_areaFrozen[s.x][s.y] != 0) { held = coopdrop::kAreaFrozen; ++g_areaFrozenAnswers; }
    ::LeaveCriticalSection(&g_heldLock);
    return held;   // 1 held, 0 not held, -1 no fresh map, -2 frozen (the holder is a player not in the world)
}
// T215: "does ANOTHER game have this area loaded" - the same lock and the same 5-s freshness rule, over the grid the relay's
// loadedMask fills. This is the announce question; holding is a different one (HostHoldsSectorTS above).
int OtherLoadedTS(const Sector& s)
{
    if (s.x < 0 || s.x >= 64 || s.y < 0 || s.y >= 64) return 0;
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const int on = (g_otherLoadedAt > 0.0 && NowSec() - g_otherLoadedAt <= 5.0) ? (int)g_otherLoaded[s.x][s.y] : -1;
    ::LeaveCriticalSection(&g_heldLock);
    return on;   // 1 another game has it loaded, 0 not, -1 no fresh relay map
}
// T-1587 (F2577): "does another game still SEE this area's items" - OtherLoadedTS, and also 1 where the latest map's away trailer names
// the area (a game cut off from the world server with it open, within the reconnect window, areaaway.h). The same lock and the same 5-s
// freshness rule. Only the ground record's area close asks it (items.cpp GroundGiveUpWrite): every other OtherLoadedTS question - who
// announces, who runs or wakes a raid squad, who could receive a squad - is about a game that is there now, and a cut-off one is not.
int OtherSeesAreaTS(const Sector& s)
{
    if (s.x < 0 || s.x >= 64 || s.y < 0 || s.y >= 64) return 0;
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const int on = (g_otherLoadedAt > 0.0 && NowSec() - g_otherLoadedAt <= 5.0) ? ((g_otherLoaded[s.x][s.y] != 0 || g_otherAway[s.x][s.y] != 0) ? 1 : 0) : -1;
    ::LeaveCriticalSection(&g_heldLock);
    return on;   // 1 another game has it loaded or is cut off with it open, 0 neither, -1 no fresh relay map
}
/* M7a A1 build 2 [a1b2-zc0]: OtherKeepsBetterTS / OtherKeepsBetterDiagTS and their stamps are RETIRED (design 2.2) - the giver no longer
   predicts another game's engine; the receiver decides (liveowner.h AdoptDecide). */
// decision 35: "do I hold this area myself" - the relay's owner column read back for MY slot, on the same lock and the same clock
// as HostHoldsSectorTS (both are filled from one AREAMAP, so one clock covers both).
int MineHeldTS(const Sector& s)
{
    if (s.x < 0 || s.x >= 64 || s.y < 0 || s.y >= 64) return 0;
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    int mine = (g_hostHeldAt > 0.0 && NowSec() - g_hostHeldAt <= 5.0) ? (int)g_mineHeld[s.x][s.y] : -1;
    if (mine >= 0 && g_areaFrozen[s.x][s.y] != 0) { mine = coopdrop::kAreaFrozen; ++g_areaFrozenAnswers; }
    ::LeaveCriticalSection(&g_heldLock);
    return mine;   // 1 I hold it, 0 I do not, -1 no fresh map, -2 frozen (the holder is a player not in the world)
}
// review-p5i CRASH-2: THE LOADED-HERE QUESTION, ASKABLE FROM A WORKER. SectorLoadedHere (above) walks g_loaded, and ZonesTick
// reassigns that whole vector on the main thread every second - the assignment frees the old buffer, so a worker that has
// already read .size() can dereference freed heap. g_loadedHere is the SAME set as a fixed grid, written under g_heldLock at
// the one place g_loaded changes, so the two cannot disagree. No clock is applied: unlike the relay's maps, this game's own
// loaded set is never stale, only empty. Out of range answers 0, exactly as the other any-thread queries above do.
/* fold 3 (T1506): WHEN THIS GAME LAST SENT A LOADED REPORT NAMING EACH AREA - the world server reads 'loaded' from that report
   (lastSeen within kGraceSec), so the piece writer asks this, not the engine's active list. Written at the send, under g_heldLock. */
double g_reportedAt[64][64];   /* 0 = never */
/* fold 4 (review): each taken report is numbered (an event for the piece writer), each area keeps the number of the last one naming
   it, and the stamps belong to one link (cleared at a link change and at world teardown) */
unsigned g_reportSeqAt[64][64];
unsigned g_reportSeq = 0;
long g_reportedLinkGen = -1;
/* fold 4 (review): THE LAST AREA MAP VERBATIM - its holder column (a frozen holder too: the world server still names the restored
   holder, store_main.cpp AreaMapBuild) and its loaded masks, no freshness clock (ageing is no event); one link's */
int g_pmHolder[64][64];
unsigned g_pmMask[64][64][coopdrop::kAreaMaskWords];
unsigned g_pmSeq = 0;
long g_pmLinkGen = -1;
int g_pmHave = 0;
static void PieceMapRawClearLocked()
{
    for (int x = 0; x < 64; ++x) for (int y = 0; y < 64; ++y) g_pmHolder[x][y] = -1;
    std::memset(g_pmMask, 0, sizeof(g_pmMask));
}
static void ZonesReportedClearLocked()
{
    std::memset(g_reportedAt, 0, sizeof(g_reportedAt));
    std::memset(g_reportSeqAt, 0, sizeof(g_reportSeqAt));
}
void ZonesNoteReported(const std::vector<Sector>& loaded)
{
    const double now = NowSec();
    const long lg = (long)StoreLinkGen();
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    if (lg != g_reportedLinkGen) { ZonesReportedClearLocked(); g_reportedLinkGen = lg; }   /* fold 4 (review): another link's stamps are gone */
    if (++g_reportSeq == 0) g_reportSeq = 1;
    for (size_t i = 0; i < loaded.size(); ++i)
        if (loaded[i].x >= 0 && loaded[i].x < 64 && loaded[i].y >= 0 && loaded[i].y < 64)
        { g_reportedAt[loaded[i].x][loaded[i].y] = now > 0.0 ? now : 1e-9; g_reportSeqAt[loaded[i].x][loaded[i].y] = g_reportSeq; }
    ::LeaveCriticalSection(&g_heldLock);
}
/* T-772 T1544 (TEST-ONLY): `areaquiet <x>,<y> on|off` - sets g_areaQuiet for one area (see its comment above ZonesTick's globals) and
   answers one status line: what it was, whether the area is loaded here, and the holder the last area map names (-1 nobody, `?` no map
   on this link). Its only switch is g_areaQuiet, but through the report that is not small: the other games send this game no people
   in the area while it is on (see the comment above ZonesTick's globals). MAIN THREAD (the command channel). */
std::string ZonesAreaQuietCommand(int x, int y, int on)
{
    if (x < 0 || x >= 64 || y < 0 || y >= 64) return "error areaquiet: area " + N((long long)x) + "," + N((long long)y) + " is off the 64x64 grid - nothing changed";
    const int was = g_areaQuiet[x][y] != 0 ? 1 : 0;
    g_areaQuiet[x][y] = (unsigned char)(on != 0 ? 1 : 0);
    if (on != 0 && was == 0) g_areaQuietLogged[x][y] = 0;   /* a new `on`: its first left-out report logs again */
    Sector s; s.x = x; s.y = y;
    int loadedHere = 0;
    for (size_t i = 0; i < g_loaded.size(); ++i) if (g_loaded[i].x == x && g_loaded[i].y == y) { loadedHere = 1; break; }
    int holder = -1;
    const int haveMap = AreaMapRawViewTS(s, StoreMySlot(), &holder);
    const std::string line = std::string("ok areaquiet ") + SectorString(s) + (on != 0 ? " on" : " off") + " was=" + (was != 0 ? "on" : "off")
                             + " loadedHere=" + N((long long)loadedHere) + " holder=" + (haveMap < 0 ? std::string("?") : N((long long)holder))
                             + " mySlot=" + N((long long)StoreMySlot()) + " reportsLeftOut=" + N(g_areaQuietReports);
    DebugLog("[ZONES] " + line + (on != 0 ? " (TEST-ONLY: this game's AREAS report leaves the area out from its next send, so the world server counts it not loaded here and the other games send no people there until `off`)"
                                          : " (TEST-ONLY: the area is reported again from the next send when loaded here)"));
    return line;
}
/* T-1100 (TEST-ONLY): `areamaphold <x>,<y> <secs>` - for secs seconds (1-600) every area map this game applies keeps that area's present
   holder view, so a hand-over the world server made is learnt late here; 0 releases it at the next map. One line when armed (the
   held view's holder), one when released (ApplyRelayAreaMap); areaMapHold[armed,mapsHeld,released,now] on the [ZONES] REPORT.
   MAIN THREAD (the command channel). */
std::string ZonesAreaMapHoldCommand(int x, int y, int secs)
{
    if (x < 0 || x >= 64 || y < 0 || y >= 64) return "error areamaphold: area " + N((long long)x) + "," + N((long long)y) + " is off the 64x64 grid - nothing changed";
    if (secs < 0 || secs > 600) return "error areamaphold: seconds " + N((long long)secs) + " are not 0..600 - nothing changed";
    Sector s; s.x = x; s.y = y;
    int holder = -1;
    const int haveMap = AreaMapRawViewTS(s, StoreMySlot(), &holder);
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const int was = (g_amHoldUntil[x][y] != 0.0) ? 1 : 0;
    const double now = NowSec();
    if (secs > 0)
    {
        if (was == 0) { ++g_amHoldN; g_amHoldSince[x][y] = now; }
        g_amHoldUntil[x][y] = now + (double)secs;
        ++g_amHoldArmed;
    }
    else if (was != 0) g_amHoldUntil[x][y] = now;   /* released by the next map (its line) */
    const long long armedN = g_amHoldArmed;
    ::LeaveCriticalSection(&g_heldLock);
    const std::string line = std::string("ok areamaphold ") + SectorString(s) + " secs=" + N((long long)secs) + " was=" + (was != 0 ? "held" : "free")
                             + " heldHolder=" + (haveMap < 0 ? std::string("?") : N((long long)holder)) + " mySlot=" + N((long long)StoreMySlot());
    DebugLog("[ZONES] " + line + (secs > 0 ? " ARMED (TEST-ONLY: every area map for " + N((long long)secs) + " s keeps this game's present view of who holds the area; areaMapHold armed="
                                             + N(armedN) + ")"
                                           : std::string(" (TEST-ONLY: the hold ends at the next area map)")));
    return line;
}
double SectorReportedAgoTS(const Sector& s)
{
    if (s.x < 0 || s.x >= 64 || s.y < 0 || s.y >= 64) return -1.0;
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const double at = (g_reportedLinkGen == (long)StoreLinkGen()) ? g_reportedAt[s.x][s.y] : 0.0;
    ::LeaveCriticalSection(&g_heldLock);
    if (!(at > 0.0)) return -1.0;
    const double age = NowSec() - at;
    return age < 0.0 ? 0.0 : age;
}
unsigned ZonesReportSeqTS()
{
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const unsigned n = g_reportSeq;
    ::LeaveCriticalSection(&g_heldLock);
    return n;
}
unsigned SectorReportSeqTS(const Sector& s)
{
    if (s.x < 0 || s.x >= 64 || s.y < 0 || s.y >= 64) return 0;
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const unsigned n = (g_reportedLinkGen == (long)StoreLinkGen()) ? g_reportSeqAt[s.x][s.y] : 0u;
    ::LeaveCriticalSection(&g_heldLock);
    return n;
}
int SectorLoadedHereTS(const Sector& s)
{
    if (s.x < 0 || s.x >= 64 || s.y < 0 || s.y >= 64) return 0;
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const int here = (int)g_loadedHere[s.x][s.y];
    ::LeaveCriticalSection(&g_heldLock);
    return here;   // 1 this game has the area loaded, 0 it has not
}
/* B10-b (review-b10 M-6). THE CENTRE POINT OF A SECTOR, so a road that holds only a sector - the zone-file
   writer - can take the very same LIVE POINT READ the box road takes instead of a 1 Hz grid flag. ANY
   THREAD: the only shared state read is g_playerYTS, under g_heldLock like every other TS reader here.
   The height is the one ZonesTick's own probe pass used; with no pass yet it is 0, which is a real world
   height and is the same answer the probe would have had. */
void SectorCentrePointTS(const Sector& s, float* xyz)
{
    if (!xyz) return;
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const float py = g_playerYTS;
    ::LeaveCriticalSection(&g_heldLock);
    xyz[0] = (s.x + 0.5f) * kSectorSize - kSectorOrigin;
    xyz[1] = py;
    xyz[2] = (s.y + 0.5f) * kSectorSize - kSectorOrigin;
}
/* B9 (design-e46-store 2.3); M2: the NOTEBOOK'S grid - see zones.h for the three answers. It reads exactly what
   OtherLoadedTS reads, on the same 5 s clock, so the two cannot disagree about "fresh". Out of range answers -1, NOT 0: a sector nobody can name is a question that was not
   answered, and the caller drops a player's move on the difference. */
int PeerSectorLoadedTS(const Sector& s)
{
    if (s.x < 0 || s.x >= 64 || s.y < 0 || s.y >= 64) return -1;
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const int on = (g_otherLoadedAt > 0.0 && NowSec() - g_otherLoadedAt <= 5.0) ? (int)g_otherLoaded[s.x][s.y] : -1;
    ::LeaveCriticalSection(&g_heldLock);
    return on;
}
// review-p5b HIGH-1: the freshness of the RELAY's loaded-by map, on its own clock. The announce pass's guard used to read the
// session clock (PeerZonesFresh) while its answer came from here, so a stalled relay with the session link still up read as
// "the peer holds nothing" and sent an UNLOAD for every announced character - H030/F445's failure, through a second clock.
bool RelayMapFresh()
{
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const bool fresh = (g_otherLoadedAt > 0.0 && NowSec() - g_otherLoadedAt <= 5.0);
    ::LeaveCriticalSection(&g_heldLock);
    return fresh;
}
/* M7a3-owed (owner decision 334 a): see zones.h. */
unsigned AreaMapApplySeqTS()
{
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const unsigned seq = g_areaMapApplySeq;
    ::LeaveCriticalSection(&g_heldLock);
    return seq;
}
unsigned AreaMapApplySeqFreshTS(int* fresh)
{
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const unsigned seq = g_areaMapApplySeq;
    *fresh = (g_hostHeldAt > 0.0 && NowSec() - g_hostHeldAt <= 5.0) ? 1 : 0;
    ::LeaveCriticalSection(&g_heldLock);
    return seq;
}
int SectorHoldersTS(const Sector& s, unsigned* words, int n)
{
    for (int w = 0; w < n; ++w) words[w] = 0;
    if (s.x < 0 || s.x >= 64 || s.y < 0 || s.y >= 64) return 0;
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const bool fresh = (g_otherLoadedAt > 0.0 && NowSec() - g_otherLoadedAt <= 5.0);
    if (fresh) for (int w = 0; w < n && w < coopdrop::kAreaMaskWords; ++w) words[w] = g_effMask[s.x][s.y][w];
    ::LeaveCriticalSection(&g_heldLock);
    return fresh ? 1 : -1;
}
}

namespace coop {
// `towns`: the engine's TownList (global pointer at RVA 0x21330A0; getAllTowns = this+0x50: count +0x58, pointers +0x60 - decomp_b85f0 /
// decomp_927d30) listed nearest-first from the watched player: sid, sector, position, held-by-the-host (client) - a recipe aid for T192+.
struct TownRow { float d; float x, y, z; char sid[96]; char name[96]; char own[96]; char repl[96]; char fac[96]; };   /* sid/name = the record the engine reads now; own = the placed town's own record; repl = the applied version's sid ("" = none); fac = the owner faction's sid */
static bool TownRowLess(const TownRow& a, const TownRow& b) { return a.d < b.d; }
static int ReadTownListPod(void** count_out, void*** ptrs_out)
{
    __try
    {
        if (kZnTownListRva == 0) return 0;
        void* tl = *(void**)(uintptr_t)coop::AddrAbs(kZnTownListRva);
        if (tl == 0) return 0;
        const unsigned n = *(unsigned*)((char*)tl + 0x58); void** ptrs = *(void***)((char*)tl + 0x60);
        if (n > 4096 || (n != 0 && ptrs == 0)) return 0;
        *count_out = (void*)(size_t)n; *ptrs_out = ptrs; return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static int ReadTownPtrPod(void** ptrs, unsigned i, void** out) { __try { *out = ptrs[i]; return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }   // review-p4c HIGH-1: the element read under SEH
static int TownRowPod(void* town, TownRow* r)
{
    __try
    {
        void** vt = *(void***)town; float v[3] = { 0, 0, 0 }; ((GetPositionFn)vt[8])(town, v);
        if (v[0] == 0.0f && v[2] == 0.0f) return 0;   // (0,0) = no write (review-p4c MEDIUM: sector 32,32 otherwise)
        r->x = v[0]; r->y = v[1]; r->z = v[2]; r->sid[0] = 0; r->name[0] = 0; r->own[0] = 0; r->repl[0] = 0; r->fac[0] = 0;
        void* gd = ((RootObjectBase*)town)->getRecord();
        if (gd != 0) { CopyStdStringPodZ((const char*)gd + 0x58, r->sid, 96); CopyStdStringPodZ((const char*)gd + 0x28, r->name, 96); }   /* GameData stringID +0x58, name +0x28 (build.cpp kGdName) */
        /* own = RootObjectBase::data +0x40. The virtual record read (0x9510A0) answers the applied version (Town+0x338) when there is
           one, else +0x40 - so "a version is applied" = the two differ, and repl = that version's sid. +0x338 is not read raw: a
           TownBase that is not a Town ends there. Owner: RootObjectBase::owner +0x10 -> Faction+0x240 record -> stringID +0x58. */
        void* own = *(void**)((char*)town + 0x40);
        if (own == 0) own = gd;
        if (own != 0) CopyStdStringPodZ((const char*)own + 0x58, r->own, 96);
        if (gd != 0 && gd != own) CopyStdStringPodZ((const char*)gd + 0x58, r->repl, 96);
        void* fac = *(void**)((char*)town + 0x10);
        if (fac != 0) { void* fgd = *(void**)((char*)fac + 0x240); if (fgd != 0) CopyStdStringPodZ((const char*)fgd + 0x58, r->fac, 96); }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* THE PLACED-TOWN KEY: one town record is placed several times (Hive Village x8), so a town is keyed by its OWN record id
   (RootObjectBase::data +0x40, not the applied version) and its position rounded to whole metres - both games place towns from the
   same data. The world server stores exactly this key (townverwire.h TvKey). */
static std::string TownKey(const TownRow& r)
{
    return cooptv::TvKey(r.own, r.x, r.z);
}
static std::string TownVal(const char* s) { return s[0] != 0 ? ("'" + std::string(s) + "'") : std::string("-"); }
/* townver.cpp, MAIN THREAD: the placed town as the readout sees it (key, applied version, owner, position), and the town of a key. */
bool TownPlacedRead(void* town, std::string* key, std::string* repl, std::string* fac, float* x, float* y, float* z)
{
    TownRow r;
    if (town == 0 || !TownRowPod(town, &r) || r.own[0] == 0) return false;
    *key = TownKey(r); *repl = r.repl; *fac = r.fac; *x = r.x; *y = r.y; *z = r.z;
    return true;
}
void* TownFindByKey(const std::string& key)
{
    void* countv = 0; void** ptrs = 0;
    if (key.empty() || !ReadTownListPod(&countv, &ptrs)) return 0;
    const unsigned n = (unsigned)(size_t)countv;
    for (unsigned i = 0; i < n; ++i)
    {
        TownRow r; void* tp = 0;
        if (!ReadTownPtrPod(ptrs, i, &tp) || tp == 0 || !TownRowPod(tp, &r) || r.own[0] == 0) continue;
        if (TownKey(r) == key) return tp;
    }
    return 0;
}
int TownOnList(const void* town)
{
    void* countv = 0; void** ptrs = 0;
    if (town == 0 || !ReadTownListPod(&countv, &ptrs)) return 0;
    const unsigned n = (unsigned)(size_t)countv;
    for (unsigned i = 0; i < n; ++i) { void* tp = 0; if (ReadTownPtrPod(ptrs, i, &tp) && tp == town) return 1; }
    return 0;
}
/* 1 = the town stands at (0,0), where TownRowPod reads no row: no place on the map, not a failed read */
static int TownAtOriginPod(void* town)
{
    __try { void** vt = *(void***)town; float v[3] = { 0, 0, 0 }; ((GetPositionFn)vt[8])(town, v); return (v[0] == 0.0f && v[2] == 0.0f) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* every town of the engine's list as the empty-town repair tells them apart (zones.h) */
bool TownPlacedList(std::vector<townrefill::PlacedTown>* out)
{
    out->clear();
    void* countv = 0; void** ptrs = 0;
    if (!ReadTownListPod(&countv, &ptrs)) return false;
    const unsigned n = (unsigned)(size_t)countv;
    for (unsigned i = 0; i < n; ++i)
    {
        TownRow r; void* tp = 0;
        if (!ReadTownPtrPod(ptrs, i, &tp)) { out->clear(); return false; }   /* a town left out would make a shared name look like one town's */
        if (tp == 0) continue;
        if (!TownRowPod(tp, &r)) { if (TownAtOriginPod(tp) != 0) continue; out->clear(); return false; }
        if (r.own[0] == 0) continue;   /* no record id: no name to share */
        townrefill::PlacedTown p;
        p.key = TownKey(r); p.shown = r.sid; p.x = r.x; p.z = r.z;
        const Sector s = SectorOf(r.x, r.z); p.sx = s.x; p.sy = s.y;
        out->push_back(p);
    }
    return true;
}
/* TEST, read-only: `townparity` - every PLACED town as one sorted [TOWNPARITY] row holding exactly what every game must agree on
   (key, applied version, owner) and nothing that legitimately differs (distance, holder), then one summary line with an FNV-1a
   digest of the rows. Equal digests = the same towns on both games; on a mismatch the rows diff by key. dupKeys counts two placed
   towns that round to the same key (the key would then be ambiguous). */
std::string TownParityCommand()
{
    void* countv = 0; void** ptrs = 0;
    if (!ReadTownListPod(&countv, &ptrs)) return "error townparity: no town list";
    const unsigned n = (unsigned)(size_t)countv;
    unsigned faults = 0, rejected = 0, withRepl = 0, dupKeys = 0;
    std::vector<std::pair<std::string, std::string> > rows; rows.reserve(n);
    for (unsigned i = 0; i < n; ++i)
    {
        TownRow r; void* tp = 0;
        if (!ReadTownPtrPod(ptrs, i, &tp) || tp == 0) { ++faults; continue; }
        if (!TownRowPod(tp, &r) || r.own[0] == 0) { ++rejected; continue; }
        if (r.repl[0] != 0) ++withRepl;
        rows.push_back(std::make_pair(TownKey(r), "repl=" + TownVal(r.repl) + " fac=" + TownVal(r.fac)));
    }
    std::sort(rows.begin(), rows.end());
    unsigned h = 2166136261u;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (i > 0 && rows[i].first == rows[i - 1].first) ++dupKeys;
        const std::string row = "key='" + rows[i].first + "' " + rows[i].second;
        for (size_t k = 0; k < row.size(); ++k) { h ^= (unsigned char)row[k]; h *= 16777619u; }
        h ^= (unsigned char)'\n'; h *= 16777619u;
        DebugLog("[TOWNPARITY] " + row);
    }
    char hx[16]; _snprintf(hx, 15, "%08X", h); hx[15] = 0;
    std::ostringstream o; o.imbue(std::locale::classic());
    o << "townparity towns=" << n << " rows=" << rows.size() << " withRepl=" << withRepl << " faults=" << faults << " rejected=" << rejected << " dupKeys=" << dupKeys << " digest=" << hx;
    DebugLog("[TOWNPARITY] " + o.str()); return o.str();
}
std::string TownsCommand()
{
    ::Character* pc = GetTarget(); float px = 0, py = 0, pz = 0;
    if (!PlausiblePod(pc) || !ReadPosition(pc, &px, &py, &pz)) return "error towns: no player";
    void* countv = 0; void** ptrs = 0;
    if (!ReadTownListPod(&countv, &ptrs)) return "error towns: no town list";
    const unsigned n = (unsigned)(size_t)countv;
    std::vector<TownRow> rows; rows.reserve(n);
    unsigned townFaults = 0, townRejected = 0;
    for (unsigned i = 0; i < n; ++i) { TownRow r; void* tp = 0; if (!ReadTownPtrPod(ptrs, i, &tp) || tp == 0) { ++townFaults; continue; } if (!TownRowPod(tp, &r)) { ++townRejected; continue; } { r.d = sqrtf((r.x - px) * (r.x - px) + (r.z - pz) * (r.z - pz)); rows.push_back(r); } }
    std::sort(rows.begin(), rows.end(), TownRowLess);
    std::ostringstream o; o.imbue(std::locale::classic()); o << "towns=" << n << " rows=" << rows.size() << " faults=" << townFaults << " rejected=" << townRejected << " listed=" << (rows.size() < 16 ? rows.size() : 16) << " from " << F1(px) << "," << F1(pz) << ":";
    for (size_t i = 0; i < rows.size() && i < 16; ++i)
    {
        const Sector s = SectorOf(rows[i].x, rows[i].z);
        o << " | '" << rows[i].sid << "' key='" << TownKey(rows[i]) << "' name=\"" << rows[i].name << "\" d=" << F1(rows[i].d) << " sector=" << s.x << "," << s.y << " pos=" << F1(rows[i].x) << "," << F1(rows[i].y) << "," << F1(rows[i].z)
          << " repl=" << TownVal(rows[i].repl) << " fac=" << TownVal(rows[i].fac) << " hold=" << MayInventHereTS(s);   /* hold: does THIS game run the area (1 yes, 0 no, -1 no fresh map, -2 teardown) */
        if (!net::SessionIsHost()) o << " host=" << HostHoldsSectorTS(s);
    }
    const std::string line = o.str(); DebugLog("[TOWNS] " + line); return line;
}

// towns1 (loot2 test ground): `townlist` - EVERY town in the engine's TownList (ruins and labs are towns too), one log line
// each with its record name, sid, sector and position, so a test can teleport to a named place. Read-only; the same guarded
// reads as `towns`. The status line is the tally only.
std::string TownListCommand()
{
    void* countv = 0; void** ptrs = 0;
    if (!ReadTownListPod(&countv, &ptrs)) return "error townlist: no town list";
    const unsigned n = (unsigned)(size_t)countv;
    unsigned faults = 0, rejected = 0, listed = 0;
    for (unsigned i = 0; i < n; ++i)
    {
        TownRow r; void* tp = 0;
        if (!ReadTownPtrPod(ptrs, i, &tp) || tp == 0) { ++faults; continue; }
        if (!TownRowPod(tp, &r)) { ++rejected; continue; }
        const Sector s = SectorOf(r.x, r.z);
        std::ostringstream o; o.imbue(std::locale::classic());
        o << "[TOWNS] town name='" << r.name << "' sid='" << r.sid << "' sector=" << s.x << "," << s.y << " pos=" << F1(r.x) << "," << F1(r.y) << "," << F1(r.z)
          << " key='" << TownKey(r) << "' repl=" << TownVal(r.repl) << " fac=" << TownVal(r.fac) << BdTownSizeText(tp);
        DebugLog(o.str()); ++listed;
    }
    std::ostringstream t; t.imbue(std::locale::classic());
    t << "townlist towns=" << n << " listed=" << listed << " faults=" << faults << " rejected=" << rejected;
    DebugLog("[TOWNS] " + t.str()); return t.str();
}
bool TownDistances(float x, float z, std::vector<std::pair<std::string, float> >* out, unsigned* faults)
{
    out->clear(); *faults = 0;
    void* countv = 0; void** ptrs = 0;
    if (!ReadTownListPod(&countv, &ptrs)) return false;
    const unsigned n = (unsigned)(size_t)countv;
    for (unsigned i = 0; i < n; ++i)
    {
        TownRow r; void* tp = 0;
        if (!ReadTownPtrPod(ptrs, i, &tp) || tp == 0 || !TownRowPod(tp, &r)) { ++*faults; continue; }
        out->push_back(std::make_pair(std::string(r.name), sqrtf((r.x - x) * (r.x - x) + (r.z - z) * (r.z - z))));
    }
    return true;
}
/* T-1469 (F1904, owner 1854): THE FAR TOWN MODEL LINE (fartown.h) - ships to players, log file only. An area's loaded event
   (ZonesAreaEventNamed, main thread, named) queues the area; ZonesTick, every frame, writes kFramesAfterLoad ticks later one [FARTOWN]
   line for each town whose centre lies in that area: its far model (the object at Town +0x4F8, its shown byte +0xC and model +0x10),
   the loaded test of the town's area (ZoneMap +0xB0 | +0xB1, as 0xA08490) and the camera square loadDistantTowns last worked from
   (ZoneManager +0x1681C8 / +0x1681CC). Reads only: the town walk is the townlist one (TownRowPod: the position and record getters) plus
   the town test vt+0x268 the engine's own loop calls on each entry (isTown, a getter - a TownBase that is not a Town ends before
   +0x4F8); every read guarded. kLineCap lines a session; the [ZONES] REPORT's farTownStuck counts on past it. */
struct FarTownWait { int x, y; long long tick; double at; };
static FarTownWait g_farTownQ[fartown::kQueueCap];
static int g_farTownQN = 0;   /* MAIN THREAD */
static long long g_farTownLines = 0, g_farTownStuck = 0, g_farTownDropped = 0;
const size_t kFtTownModel = 0x4F8, kFtModelShown = 0xC, kFtModelMesh = 0x10, kFtVtIsTown = 0x268;
const size_t kFtZmLoadedA = 0xB0, kFtZmLoadedB = 0xB1, kFtCamSquare = 0x1681C8;
typedef void* (*FtSelfFn)(void* self);
void FarTownQueue(int x, int y)
{
    for (int i = 0; i < g_farTownQN; ++i) if (g_farTownQ[i].x == x && g_farTownQ[i].y == y) return;   /* already waiting: the first event's line */
    if (g_farTownQN >= fartown::kQueueCap) { ++g_farTownDropped; return; }
    FarTownWait w; w.x = x; w.y = y; w.tick = g_tick; w.at = NowSec();
    g_farTownQ[g_farTownQN++] = w;
}
long long FarTownStuckCount() { return g_farTownStuck; }
/* the entry's isTown (vt+0x268): the Town, or 0 */
static void* FtIsTownPod(void* t)
{
    __try
    {
        FtSelfFn f = *(FtSelfFn*)(*(const char* const*)t + kFtVtIsTown);
        return f != 0 ? f(t) : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the far model: *objRead 0 = the +0x4F8 read faulted; *hasObj; *shown the byte +0xC (-1 unread); *mesh +0x10 set (-1 unread) */
static void FtModelPod(void* town, int* objRead, int* hasObj, int* shown, int* mesh)
{
    *objRead = 0; *hasObj = 0; *shown = -1; *mesh = -1;
    const char* o = 0;
    __try { o = *(const char* const*)((const char*)town + kFtTownModel); *objRead = 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (o == 0) return;
    *hasObj = 1;
    __try { *shown = *(const unsigned char*)(o + kFtModelShown); *mesh = (*(void* const*)(o + kFtModelMesh) != 0) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { *shown = -1; *mesh = -1; }
}
/* the area's loaded test as 0xA08490 makes it: 1 / 0, -1 unread or off the grid */
static int FtAreaLoadedPod(void* zm, int x, int y)
{
    const unsigned long long m = loadedzones::ZoneMapAddr((unsigned long long)(uintptr_t)zm, x, y);
    if (m == 0) return -1;
    __try { const char* c = (const char*)(uintptr_t)m; return (c[kFtZmLoadedA] != 0 || c[kFtZmLoadedB] != 0) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
static void FtCamSquarePod(void* zm, int* x, int* y)
{
    *x = -1; *y = -1;
    __try { const char* c = (const char*)zm; *x = *(const int*)(c + kFtCamSquare); *y = *(const int*)(c + kFtCamSquare + 4); }
    __except (EXCEPTION_EXECUTE_HANDLER) { *x = -1; *y = -1; }
}
static void FarTownCheck(const FarTownWait& w)
{
    void* zm = ZoneManagerPtr();
    void* countv = 0; void** ptrs = 0;
    if (!PlausiblePod(zm) || !ReadTownListPod(&countv, &ptrs)) return;
    int camX = -1, camY = -1;
    FtCamSquarePod(zm, &camX, &camY);
    const unsigned n = (unsigned)(size_t)countv;
    for (unsigned i = 0; i < n; ++i)
    {
        TownRow r; void* tp = 0;
        if (!ReadTownPtrPod(ptrs, i, &tp) || tp == 0 || !TownRowPod(tp, &r)) continue;
        const Sector s = SectorOf(r.x, r.z);
        if (s.x != w.x || s.y != w.y) continue;
        void* const town = FtIsTownPod(tp);
        if (town == 0) continue;
        int objRead = 0, hasObj = 0, shown = -1, mesh = -1;
        FtModelPod(town, &objRead, &hasObj, &shown, &mesh);
        fartown::Fields f;
        f.areaX = w.x; f.areaY = w.y; f.frames = g_tick - w.tick; f.secs = NowSec() - w.at;
        f.name = r.name; f.sid = r.sid; f.townX = s.x; f.townY = s.y;
        f.state = fartown::ModelState(objRead, hasObj, shown); f.meshMade = mesh;
        f.townAreaLoaded = FtAreaLoadedPod(zm, s.x, s.y);
        f.camX = camX; f.camY = camY; f.playerX = g_playerSector.x; f.playerY = g_playerSector.y;
        f.dropped = g_farTownDropped;
        if (fartown::Stuck(f.state, f.townAreaLoaded) == 1) ++g_farTownStuck;
        if (!fartown::MayLog(g_farTownLines)) continue;
        f.lineNo = ++g_farTownLines;
        DebugLog(fartown::Line(f));
    }
}
void FarTownStep()
{
    int k = 0;
    for (int i = 0; i < g_farTownQN; ++i)
    {
        if (fartown::Due(g_tick, g_farTownQ[i].tick)) FarTownCheck(g_farTownQ[i]);
        else g_farTownQ[k++] = g_farTownQ[i];
    }
    g_farTownQN = k;
}
// T-795 step 4: `townnear` (TEST, read-only) - the nearest town to this game's player character (GetTarget, as `towns`) and its
// distance on the ground, one reply line (townnear.h Reply); the harness's town-far check reads dist=. Nothing is changed.
std::string TownNearCommand()
{
    ::Character* pc = GetTarget(); float px = 0, py = 0, pz = 0;
    if (!PlausiblePod(pc) || !ReadPosition(pc, &px, &py, &pz)) return "error townnear: no player";
    std::vector<std::pair<std::string, float> > rows; unsigned faults = 0;
    if (!TownDistances(px, pz, &rows, &faults)) return "error townnear: no town list";
    const std::string line = swtownnear::Reply(rows, faults, px, pz);
    DebugLog("[TOWNS] " + line);
    return line;
}
}

namespace coop { void ZonesInitLocks() { HeldLockInit(); } }   // called from InstallTownGen (preload, main thread) before any worker can reach HostHoldsSectorTS
// P6j (verify-p6c HIGH-2) - THE NOTEBOOK'S PLAYER-SECTOR TABLE IS THE LINK'S, AND IT DIES WITH THE LINK.
// This is deliberately NOT folded into ZonesForgetHeldGrid: that one runs at a world teardown, and the table is not
// world state - it describes where the players are, which outlives any one world. The link is what it belongs to.
// Clearing the clock alone would be enough for every reader (a stale clock answers "no fresh table" and `low` stays
// -2), but the valid flags are cleared as well so a later message that fills only some rows cannot leave an old row
// standing beside the new ones. Under g_heldLock because AreaViewTS reads this table from worker threads.
namespace coop { void ZonesForgetPeerSectors() { HeldLockInit(); ::EnterCriticalSection(&g_heldLock); for (int fps = 0; fps < kPeerSectorRows; ++fps)   /* M9 (T-197) */ { g_peerSectorRelay[fps].valid = 0; g_peerSectorRelay[fps].x = 0; g_peerSectorRelay[fps].y = 0; } g_peerSectorRelayAt = 0.0; g_peerSectorRelayGen = -1;   /* P6q (review-p6j MEDIUM-1): the generation goes with the table - the next link is a different numbering */ ::LeaveCriticalSection(&g_heldLock); } }
// P6q (review-p6j HIGH-1) - THE FOUR RELAY-WRITTEN GRIDS ARE KEPT WHEN A NOTEBOOK PROCESS IS LINKED.
// They are the ONLY things here that something outside this game refreshes: ApplyRelayAreaMap replaces all four and
// both clocks wholesale, once a second. Wiping them at a world teardown made AreaViewTS answer held = -1 at the
// instant the engine started building the next world's towns, and a declared client's bar-fly gate refuses on -1
// and drains the town's resident list for the life of that world (review-p6c HIGH-1, review-p6j HIGH-1). A KEPT map
// answers the right question about each area instead - mine, theirs, or unclaimed.
// P6x (review-p6q MEDIUM-3) - AND THE BOUND IS 5 s SINCE THE LAST AREAMAP, NOT ONE SECOND. One second is the
// relay's publication interval. What the readers apply is a 5 s staleness cap on the clock this grid carries -
// HostHoldsSectorTS, OtherLoadedTS, MineHeldTS, RelayMapFresh and AreaViewTS all answer -1 past it. Two
// consequences, in opposite directions, and both belong in writing: the kept map CANNOT FREEZE, because it expires
// on that cap by itself 5 s after the last AREAMAP whether or not a teardown happened (so "a frozen map is a claim
// nobody is maintaining" is guarded twice, not once); and the repair is therefore AT MOST 5 s WIDE while the load
// it covers is not bounded by 5 s. Kenshi's load blocks the main thread and PumpLink runs on the main-thread tick,
// so no AREAMAP arrives during the load and the kept clock simply ages; if the new world's towns are generated
// more than 5 s after the last map that landed before the teardown, held is -1 again and a declared client drains
// that town exactly as before, with cause `stale-lease`. T228 measured ~9.1 s of held stop-state across that
// window. The residual is visible rather than silent: `stale-lease` is its own cause string and P027 prints the
// inputs behind it.
// EVERYTHING ELSE IS EMPTIED IN BOTH CASES, and each for its own reason: g_loadedHere has no clock and nothing
// refreshes it during a teardown, so it would keep answering 1 for the world being freed (it is the reason the
// no-inventing gate exists at all); the two halos are this game's own inference about where the players are and a
// frozen inference is the E25.7 mistake; the loaded set and the player sector are the same world state one level
// up. (M2 deleted g_clientMap / g_peerLoaded / g_map, the no-notebook fallback containers this also emptied.)
namespace coop { void HandoffForgetWorldRequest(); }   /* M7a3f1: handoff.cpp - an interlocked POD flag, nothing else (this runs where TeardownBroadcastLateFlags runs) */
namespace coop { void ZonesForgetHeldGrid(int keepRelayGrid)
{
    HandoffForgetWorldRequest();   /* M7a3f1 (review fold 1 #1/#2): the owed hand-overs belong to the world being freed - only ASKED here (Z1-c: this may run off the main thread, no allocation, no logging); the main thread's next HandoffTick / ACK clears them */
    HeldLockInit(); ::EnterCriticalSection(&g_heldLock);
    if (keepRelayGrid == 0)
    {
        std::memset(g_hostHeld, 0, sizeof(g_hostHeld)); g_hostHeldAt = 0.0;
        std::memset(g_otherLoaded, 0, sizeof(g_otherLoaded)); g_otherLoadedAt = 0.0; std::memset(g_otherAway, 0, sizeof(g_otherAway));   /* T-1587 (F2577) */
        std::memset(g_mineHeld, 0, sizeof(g_mineHeld));
        OwnerSlotClear();   /* M7b slice 2 */
        std::memset(g_effMask, 0, sizeof(g_effMask));   /* W1-b: the effective map is the relay grid's source, so it goes when the relay grid goes and is kept when it is kept */
        PieceMapRawClearLocked(); g_pmHave = 0;   /* fold 4 (review): the piece writer's copy of the last map goes with it */
    }
    std::memset(g_loadedHere, 0, sizeof(g_loadedHere));
    std::memset(g_keptHere, 0, sizeof(g_keptHere));   /* fold 1 (review M2) */
    ZonesReportedClearLocked();   /* fold 4 (review): this world's loaded-report stamps go at its teardown */
    std::memset(g_partyAreaTS, 0, sizeof(g_partyAreaTS));   /* T-1076: the party halo is this world's too */
    g_playerSectorTS.x = -1; g_playerSectorTS.y = -1; g_peerSectorTS.x = -1; g_peerSectorTS.y = -1;   /* E13 attempt 2: the player's sector is stale world state too, and it is cleared UNDER THE LOCK because a worker reads it. E25: the peer's with it */
    ::LeaveCriticalSection(&g_heldLock);
    g_loaded.clear(); g_playerSector.x = -1; g_playerSector.y = -1;
    g_orphanCentreValid = 0; g_orphanRun = 0; g_lastSentAny = 0; g_areasLeaveOwed = 1;   /* T-306: the last known centre (and what the last report said) belong to the world being freed */
    g_earlyHaveRegular = 0;   /* T-1442 step 1b: the last regular report is the freed world's - no early report until the new world's first regular one (which clears the marks) */
} }   /* review-p4y MEDIUM-3: the loaded set and the player sector are stale world state too (-1,-1 = unset, as SectorInMyRing reads it) */   /* world teardown: the grid under its lock; the loaded set unlocked because every reader of it is main-thread (the any-thread readers read only the locked grids; M2 deleted the no-notebook maps that stood beside it) - TeardownBroadcast probes and logs an off-thread call (review-p4n) */
namespace coop { int HeldByOtherTS(const Sector& s) { return HostHoldsSectorTS(s); } }   /* decision 31(b): on either side, "held by someone other than me" (the grid is filled from each side's own view) */
namespace coop {
// review-p5f MEDIUM-2: ALL THREE GRIDS AND BOTH CLOCKS UNDER ONE LOCK ACQUISITION. The composed question below used to call
// HeldByOtherTS, MineHeldTS and OtherLoadedTS in turn, taking and releasing g_heldLock three times, so ApplyRelayAreaMap could
// swap the whole map between two of them. The interleaving that mattered turned a refusal into an allow: a worker read
// "held == 0" from a populated map, an empty AREAMAP zeroed both clocks, and the follow-up reads came back -1 from a map that
// no longer existed. The three single queries above are untouched - they still serve their own callers.
// Out of range answers 0 in every slot, exactly as those queries do; -1 means "no fresh map for that grid".
void AreaViewTS(const Sector& s, int* held, int* mine, int* otherLoaded, int* loadedHere, int* ring1, int* peerRing1, int* peerRing1LowestSlot, int* presumedEmptyOffer, int* ring1PartyOnly)
{
    int h = 0, m = 0, o = 0, l = 0, r1 = 0, pr1 = 0, low = -2, pe = 0;
    int po = 0;   /* T-1076: ring 1 came only from a non-followed player character of this game */
    const int mySlot = StoreMySlot();   /* read OUTSIDE the lock: a plain aligned int the main thread writes once per WELCOME, exactly as MySlotLower has always read it */
    /* P6j (verify-p6c HIGH-2): and the slot this game was LAST given, read the same way. The row-skip below needs it
       because g_mySlot is reset to -1 at link-down (P6c, correctly - a slot outliving its numbering is worse) while
       the notebook's table and its 5 s clock were left standing, and the relay echoes this game's OWN row back to it.
       For those seconds a game with no slot found itself in the table, called itself the other player, and - on a
       client - flipped invent into refuse. The table is invalidated at link-down now as well; this is the second
       half, and it holds for any other route by which a table could outlive a slot. */
    const int lastSlot = StoreLastKnownSlot();
    /* P6q (review-p6j MEDIUM-1): and the generation the table would have to belong to. Read outside the lock, like
       the two slots above, and for the same reason - it is an interlocked read of a value the main thread writes on
       a link edge, and a worker one edge behind decides as it would have decided a moment earlier. */
    const int linkGen = StoreLinkGen();
    if (s.x >= 0 && s.x < 64 && s.y >= 0 && s.y < 64)
    {
        HeldLockInit();
        ::EnterCriticalSection(&g_heldLock);
        const double now = NowSec();
        const bool heldFresh = (g_hostHeldAt > 0.0 && now - g_hostHeldAt <= 5.0);
        const bool loadedFresh = (g_otherLoadedAt > 0.0 && now - g_otherLoadedAt <= 5.0);
        h = heldFresh ? (int)g_hostHeld[s.x][s.y] : -1;
        m = heldFresh ? (int)g_mineHeld[s.x][s.y] : -1;
        if (heldFresh && g_areaFrozen[s.x][s.y] != 0) { h = coopdrop::kAreaFrozen; m = coopdrop::kAreaFrozen; ++g_areaFrozenAnswers; }   /* frozen: the holder is a player not in the world - no answer anything acts on */
        o = loadedFresh ? (int)g_otherLoaded[s.x][s.y] : -1;
        l = (int)g_keptHere[s.x][s.y];   /* decision 37 amended: no clock - my own set is never "stale", only empty; fold 1 (review M2, decision 1556): the KEPT set, not an area the engine is unloading */
        /* E13 attempt 2: Chebyshev distance <= 1 from THIS game's own player, off the locked copy of the sector so it
           cannot come from a different tick than l did. An unset player sector (-1,-1) answers 0, never 1. */
        /* T-1076 (owner decision 1076 c): or from ANY player character of this game - the party halo, same lock, same tick. */
        r1 = loadedzones::Ring1Of(g_playerSectorTS.x, g_playerSectorTS.y, &g_partyAreaTS[0][0], s.x, s.y, &po);
        /* E25 RE-DESIGNED (verify-p5t HIGH-1): the same test about the OTHER player, off the same locked read, so
           "I am beside it" and "they are beside it" can never come from two different ticks - but asked of the
           NOTEBOOK PROCESS'S table when that table is fresh. Any slot other than mine whose player is within
           Chebyshev 1 of this sector makes the answer 1, and the LOWEST such slot is handed out, because that is
           the only thing MySlotLower can actually compare against. -1 = the table is fresh and nobody else is
           beside it. The puppet path below is kept for a session with no relay at all, where there is no table to
           read; it is the source review-p5t refuted for the relay case, and `low` stays -2 so the P025 eye and
           MySlotLower can both tell which one answered. */
        /* P6q (review-p6j MEDIUM-1): FRESH IS NOT ENOUGH - THE TABLE HAS TO BELONG TO THE LINK THIS GAME IS ON.
           A slot column is only meaningful under the numbering that issued it, and every link-up edge is a new
           numbering. ApplyRelayPlayerSectors refuses a table that arrives before this link's WELCOME, so a stored
           table is always post-WELCOME for the generation it carries; this second test covers the other direction,
           a table that was applied under a generation the game has since left. */
        const bool tableThisLink = (g_peerSectorRelayGen == linkGen);
        const bool relayFresh = (g_peerSectorRelayAt > 0.0 && now - g_peerSectorRelayAt <= kPeerSectorRelayFreshSec && tableThisLink);
        if (relayFresh)
        {
            low = -1;
            for (int ri = 0; ri < kPeerSectorRows; ++ri)
            {
                if (g_peerSectorRelay[ri].valid == 0) continue;
                const int si = g_peerSectorRelay[ri].slot;
                if (mySlot >= 0 && si == mySlot) continue;   // my own row is not "the other player"
                /* P6j (verify-p6c HIGH-2): and it is still not the other player after the link went down and took the
                   slot with it. P6q (review-p6j MEDIUM-1): BOTH CONDITIONS ARE STATED HERE - no slot of my own, AND
                   a table that belongs to the link I am on (i.e. one that arrived after this link's WELCOME, which
                   is what ApplyRelayPlayerSectors enforces). `tableThisLink` is already implied by `relayFresh`
                   above; it is written out again because this line is the one review-p6j MEDIUM-1 is about, and a
                   reader must not have to reconstruct the precondition from another branch. Without it the skip
                   fires in exactly the window where g_lastKnownSlot names the PREVIOUS numbering, and removes a
                   real peer's row instead of this game's own echo. */
                if (mySlot < 0 && lastSlot >= 0 && tableThisLink && si == lastSlot) continue;
                if (abs(s.x - g_peerSectorRelay[ri].x) > 1 || abs(s.y - g_peerSectorRelay[ri].y) > 1) continue;
                pr1 = 1;
                if (low < 0 || si < low) low = si;   /* M9 (T-197): row ri, slot si */
            }
            if (pr1 == 1) ::InterlockedIncrement64(&g_peerSectRing1Relay);
            /* P6c (p5z MEDIUM-3), CORRECTED BY P6j (verify-p6c MEDIUM-4): the table was fresh, it named NOBODY beside
               this sector, and this game's player IS beside it - the configuration in which the ring-1 presumption is
               granted with nothing to yield to. In the arrival window that is true on BOTH games at once, which is the
               residual the design admits. THE COUNT NO LONGER HAPPENS HERE. This function is asked about an area long
               before anyone decides anything with the answer, and it cannot see the three short-circuits above the
               grant - so every view of an area another player HOLDS was being counted as a presumption on offer, and
               so was every pass of the 10 s eye, which never invents anything. The configuration is handed out as an
               OFFER and MayInventFromView counts it where it is actually granted. */
            else if (low == -1 && r1 == 1) pe = 1;
        }
        else
        {
            /* beside ANY of the other players' parties this game holds copies of (g_peerSectorTS's list) */
            if (g_peerSectorTS.x >= 0 && g_peerSectorTS.y >= 0)
                for (int pk = 0; pk < g_peerSectorTS.n && pk < kPeerPartyMax; ++pk)
                    if (abs(s.x - g_peerSectorTS.xs[pk]) <= 1 && abs(s.y - g_peerSectorTS.ys[pk]) <= 1) { pr1 = 1; break; }
            if (pr1 == 1) ::InterlockedIncrement64(&g_peerSectRing1Puppet);
        }
        ::LeaveCriticalSection(&g_heldLock);
    }
    if (held != 0) *held = h;
    if (mine != 0) *mine = m;
    if (otherLoaded != 0) *otherLoaded = o;
    if (loadedHere != 0) *loadedHere = l;
    if (ring1 != 0) *ring1 = r1;
    if (peerRing1 != 0) *peerRing1 = pr1;
    if (peerRing1LowestSlot != 0) *peerRing1LowestSlot = low;
    if (presumedEmptyOffer != 0) *presumedEmptyOffer = pe;   /* P6j (verify-p6c MEDIUM-4) */
    if (ring1PartyOnly != 0) *ring1PartyOnly = po;   /* T-1076 */
}
// PROBE-START: P025
// P025 (F527/E13): the two inputs AreaViewTS does not return - WHICH slot the relay's map named for this area, and HOW OLD
// that map is. Read under the same lock so the owner and the age cannot come from two different maps. -2 = no row for
// this area, -1 = a row naming nobody. heldAge is seconds since g_hostHeldAt, -1.0 if no map has ever landed.
void AreaProbeTS(const Sector& s, int* owner, double* heldAge)
{
    int o = -2; double age = -1.0;
    if (s.x >= 0 && s.x < 64 && s.y >= 0 && s.y < 64)
    {
        HeldLockInit();
        ::EnterCriticalSection(&g_heldLock);
        o = (int)g_ownerSlot[s.x][s.y];
        age = (g_hostHeldAt > 0.0) ? (NowSec() - g_hostHeldAt) : -1.0;
        ::LeaveCriticalSection(&g_heldLock);
    }
    if (owner != 0) *owner = o;
    if (heldAge != 0) *heldAge = age;
}
// PROBE-END: P025
/* M7b slice 2 (T-197): the area's HOLDER for deciding - the same grid AreaProbeTS reports, read under the same lock with the
   freshness every other area answer has (a map no older than 5 s). -1 = unknown. */
int AreaHolderSlotSeqTS(const Sector& s, int* mapFresh, unsigned* mapSeq)   /* T-1129 part 3: mapFresh = the same 5 s freshness, read under the same lock; T-1429 F1630 item 1: mapSeq likewise */
{
    int o = -1, frozen = 0, fresh = 0;
    if (mapSeq != 0) *mapSeq = 0;
    if (s.x >= 0 && s.x < 64 && s.y >= 0 && s.y < 64)
    {
        HeldLockInit();
        ::EnterCriticalSection(&g_heldLock);
        fresh = (g_hostHeldAt > 0.0 && NowSec() - g_hostHeldAt <= 5.0) ? 1 : 0;
        if (mapSeq != 0) *mapSeq = g_areaMapApplySeq;
        if (fresh != 0) o = g_ownerSlot[s.x][s.y];
        if (o >= 0 && g_areaFrozen[s.x][s.y] != 0) { frozen = 1; ++g_areaFrozenAnswers; }
        ::LeaveCriticalSection(&g_heldLock);
    }
    if (mapFresh != 0) *mapFresh = fresh;
    if (frozen != 0) return coopdrop::kAreaFrozen;   /* -2 frozen: the holder is a player not in the world */
    return (o >= 0) ? o : -1;
}
int AreaHolderSlotAgeTS(const Sector& s, int* mapFresh) { return AreaHolderSlotSeqTS(s, mapFresh, 0); }
int AreaHolderSlotTS(const Sector& s) { return AreaHolderSlotAgeTS(s, 0); }
// THE RULE ITSELF, over a view somebody else has already read. One copy, called from the wrapper below AND from every gate
// that needs the refusal's CAUSE as well as the decision (review-p5g Q5: those gates used to ask a SECOND question through
// HeldByOtherTS after the decision, so an AREAMAP arriving between the two could label a refusal with a different map's
// answer). This project's rule about two things kept in step by hand applies to a predicate as much as to a counter.
// E25 RE-DESIGNED - WHICH OF US GOES FIRST WHEN BOTH OF US COULD, as a real comparison.
// The relay hands every game a slot in its WELCOME (store.cpp g_mySlot, decision 32), and a slot is the only totally
// ordered name the games share, so it is what breaks the tie. `peerRing1LowestSlot` is the lowest slot, other than
// mine, whose player AreaViewTS has just found within ring 1 of the area in question, so "my slot is lower than
// every one of them" is exactly `mine < lowest` - no assumption about how many games there are, and the two halves
// come out of one locked read.
//
// verify-p5t MEDIUM-2 - WHAT THIS REPLACES, AND WHY THE OLD JUSTIFICATION WAS FALSE. The old rule was
// `(StoreMySlot() > 0) ? 0 : 1`, which answers "I am lower" for a slot of -1 - i.e. on BOTH games at once whenever
// there is no relay, or before either WELCOME lands. Its stated reason was that "with no relay `peerRing1` is 0
// anyway, so nothing turns on it", and that is not true: `peerRing1` came from the replicated puppets, which arrive
// over the SESSION link and need no relay at all, and the no-relay grid fill stamps a fresh clock so the escape at
// `held < 0` does not fire either. Both games therefore reached the tie-break, both answered "lower", and both
// invented - the tie-break was inoperative in exactly the configuration its own comment said it could not matter in.
// With no relay slot there is no shared numbering to compare, so the session role is used instead: the host is the
// lower one. It is the same kind of name (totally ordered, and both games agree on it), and it is the only other
// one they share.
//
// g_mySlot is a plain aligned int written once per WELCOME on the main thread and read here from worker threads:
// a torn read is not possible on this architecture, and a worker seeing the previous value for one tick decides the
// tie the way it would have a tick earlier.
// P6c (p5z MEDIUM-1) - THE TEST IS ON THE TABLE THAT ANSWERED, NOT ON WHETHER I HAVE A SLOT.
// `peerRing1LowestSlot` carries WHICH SOURCE answered, and the three values mean three different things:
//   low == -2  no fresh relay table at all, so AreaViewTS answered peerRing1 from the replicated puppets and NO
//              slot is known - and in that branch peerRing1 may perfectly well be 1. This is not "nobody is beside
//              this area"; it is "the notebook did not answer". There is no shared numbering to compare, so the
//              session role decides, exactly as it does when this game has never had a slot.
//   low == -1  the table WAS fresh and named nobody else beside this area: there is nobody to yield to.
//   low >= 0   the lowest other slot beside this area; the comparison is the real one.
// The old first line asked `me >= 0` instead, and `g_mySlot` survived a relay outage (it had two writers in the
// whole tree - its initialiser and the WELCOME). So during an outage both games still held slots >= 0, the table
// aged past its 5 s freshness, `low` fell back to -2, both games took "I have a slot, nobody is beside me", both
// answered "I am lower" and both invented - verbatim the configuration verify-p5t MEDIUM-2 refuted, narrowed from
// "no relay at all" to "the relay went away". P6c closes the other half too: g_mySlot is reset to -1 at link-down
// (store.cpp, PumpLink), so the slot cannot outlive the numbering it belongs to.
/* P97 (owner 334 a / 337 a): F666's bounded no-map wait - the 20 s after which the game holding slot 0
   generated and announced with no fresh area map - is RETIRED with its fresh-sample and reset calls.  The
   town gates set refused work aside (T-392); the character factory and the announce sweep refuse/skip. */
/* B9-b (review-b9 M-3): ONE BODY, and the caller may now ask which of the two answers it got. The
   role-decided arm is the one `SessionIsHost()` return below and nothing else.
   M11 C1 (T-197, to-do M11): THE NO-TABLE ARMS ASK THE ROSTER BEFORE THE ROLE. "The host" is no ordering with three games or a
   headless server - nobody is the host of the others, so nobody wrote - and a world-road game has no session role at all. With the
   old link DOWN and a slot of my own, the LOWEST IN_WORLD slot on this link's PLAYERS roster writes (mppresence::TieBreakNoTable,
   the offline suite): every game reads the same roster, so exactly one answers "lower". With the old link UP, no slot, or no
   IN_WORLD row: the session role as before, so a two-game session run decides exactly as it did. */
int MySlotLowerEx(int peerRing1LowestSlot, int* byRoleOut)
{
    if (byRoleOut != 0) *byRoleOut = 0;
    const int me = StoreMySlot();
    if (peerRing1LowestSlot == -2 || me < 0)   // the notebook did not answer (-2), or a fresh table but no slot of my own to compare with
    {
        const int byRoster = mppresence::TieBreakByRoster(StorePresenceOldLinkTS(), me, StoreRosterLowestInWorldTS());
        StorePresenceTieNote(byRoster >= 0 ? 1 : 0);
        if (byRoster >= 0) return byRoster;   // M11 C1: the lowest IN_WORLD slot on the roster - the one ordering every game in the world shares
        if (byRoleOut != 0) *byRoleOut = 1;
        return net::SessionIsHost() ? 1 : 0;   // the old link up (or no roster / no slot): the session role is the only ordering the two games share
    }
    if (peerRing1LowestSlot < 0) return 1;             // low == -1: the table is fresh and no other game's player is beside this area
    return (me < peerRing1LowestSlot) ? 1 : 0;
}
int MySlotLower(int peerRing1LowestSlot) { return MySlotLowerEx(peerRing1LowestSlot, 0); }

int MayInventFromView(int held, int mine, int loadedHere, int ring1, int peerRing1, int mySlotLower, int presumedEmptyOffer)
{
    /* P6c (p5z MEDIUM-2) - NOTHING IS INVENTED WHILE THE ENGINE IS DESTROYING THE WORLD. E33 moved
       ZonesForgetHeldGrid() to AFTER the engine's own teardown on purpose, so a sleep-time note taken during that
       window can still ask who holds an area instead of getting "no fresh map" - and that is an improvement. This
       is the other half of the same retention, pointing the other way: g_loadedHere has NO clock and neither of
       ZonesTick's bail-outs clears it, so once the teardown stops the zone manager or the player from resolving it
       freezes at the last live world's loaded set and keeps answering 1. With held = 0 and mine = 0 that reaches
       `loadedHere == 1` below and returns 1 where it used to return -1, and a declared client refuses on -1 but
       acts on 1 - so a client could populate an area while the world it belongs to is being freed. This is FIRST
       because it is not a question about the area at all.
       P6q (review-p6j LOW-1) - TWO CORRECTIONS TO THE SENTENCE THAT USED TO SIT HERE. It named g_tearingDown; the
       flag this gate reads has been g_engineTeardown since P6j, and the two have different spans. And it borrowed
       g_mySlot's staleness argument, which does not transfer: a one-tick-stale slot is a valid EARLIER ANSWER to a
       question about ordering, while a one-tick-stale `false` here is "invent into a world the engine is freeing
       right now", which is the one thing this gate exists to forbid - and the window it guards is 171 ms wide, not
       a run. StoreTearingDown() is an interlocked read now (store.cpp); the gate is asked from worker threads
       (towngen's two gates, worldgen's leaf gate) and it costs nothing per creation. */
    /* P6j (verify-p6c HIGH-1 + MEDIUM-2). TWO corrections to the line P6c wrote here.
       WHAT IT ASKS: StoreTearingDown() now reports a flag that is raised in TeardownBroadcast and lowered in
       TeardownBroadcastLate - the engine's own teardown and nothing else, 171 ms in T228. It used to report
       g_tearingDown, whose only clear anywhere in the tree is the first SquadContainer load of the NEXT world, and
       the teardown that fires on a world LOAD is resetGame: so this gate was up across the opening stretch of every
       load, and a refusal here drains a town's bar-fly list for the life of that world.
       WHAT IT ANSWERS: -2, not 0. A bare 0 is the answer every caller already had a cause for, so a refusal during a
       teardown was filed under `not-mine` / `gatedNotMine` / `mineArea[notMine]` - three pre-existing labels, one of
       them the exact shape a probe is watching for. All four callers name this one for what it is. */
    if (StoreTearingDown() != 0) { ::InterlockedIncrement64(&g_inventRefusedTeardown); return kInventTeardown; }
    if (held == 1) return 0;      // another player holds the area - theirs to populate (decision 31b, unchanged)
    if (held < 0) return -1;      // no fresh map - say so, do not guess
    if (mine == 1) return 1;      // the relay names me the holder (decision 37 as built in P5g)
    /* T-1261 (owner decision 1531): THE ARMS BELOW (loaded here, ring 1) NO LONGER DECIDE ANY CREATION - the creation gates ask
       MayMakeFromView (the named holder only). They answer only the callers that presume an unclaimed area is theirs for
       something other than making people: the engine's off-screen update (store.cpp, through MayInventHereTS), the own-raid travel
       and lend give-back reads (store.cpp), the town-record checks (townver.cpp - T-1268 fold 1: left as they are, the town version has
       its own design read) and the owed-claim keep (towngen.cpp). T-1268: the box / door / ground / restock answer (items.cpp
       ItAreaVerdictAt, loadedzones::HolderVerdict) asks the named holder only. */
    // decision 37 amended (review-p5g HIGH-2): an unclaimed area I have loaded is presumed mine
    /* P5t (T418), T-1285 fold 1 (review M3): AND WITH ANOTHER PLAYER BESIDE IT, NOBODY PRESUMES. The world server names an unheld
       area's holder at the first report that lists it KEPT - the first or only game with it loaded (decision 1556; store_main.cpp
       AreaChargeSweep, coopstore::AreaChargeDecide; a report with the loading mark names nothing) - a choice no game can see before the
       map that carries it. So while another player's character is
       within one area of it this game answers "not mine" until a holder is named (loadedzones::LoadedHereGrants): two games arriving
       together never both act as holder, for the second or two before the map lands. A claimed area was answered above (held /
       mine: decision 15, sticky). */
    if (loadedHere == 1)
    {
        if (loadedzones::LoadedHereGrants(peerRing1) != 0) return 1;
        ::InterlockedIncrement64(&g_yieldedNearPeer);
        return 0;
    }
    // E13 ATTEMPT 2, THE RING-1 PRESUMPTION (2026-09-04). H047 (F529, T224): the zone-loaded flag and everything downstream of it stay down for ~10-12 s after a teleport while the engine populates the town; the player's own ring-1 sectors are being loaded by this game and nobody else.
    // T224 measured it: the client teleported to sector 23,33 at 186.582 s, its own eye probe read
    // `held=0 mine=0 loadedHere=0 owner=-2` at 188.088 s, and the town-squad gate refused `44852-rebirth.mod` at 23,33
    // and `16842-gamedata.base` at 24,33 with exactly those inputs between 193.3 s and 195.0 s - the whole life of that
    // load's resident generation. The first sample with `loadedHere=1` is the ALLOWED line at 195.146 s, and the eye did
    // not read `mine=1 loadedHere=1 owner=1` until 198.140 s. So the refusals are not a wrong answer to the question
    // asked; they are the right answer to a question asked while every input was still down.
    // Ring 1 is the one fact that is true immediately and cannot belong to anybody else: the engine streams only the
    // ~3x3 sectors around the player, so an area next to MY player is being loaded by THIS game, and a game three or
    // four sectors away is not loading it and has nothing to have trampled. A HELD area is still refused first, above
    // this line, so the presumption can never take an area away from the player the relay named.
    // E25 / review-p5p HIGH-1 - AND IT YIELDS. "Nobody else is loading it" is the whole justification for the
    // presumption, and it stops being true the moment the other player is standing within a sector of the same
    // place: both games then presume, both invent, and the town's crowd is doubled - the F514c defect decision 37
    // removed, coming back through the exception to it. Two players converging on one town is not a corner case
    // here; it is what T226 is. So when they are beside it too, only the lower relay slot invents. Neither game
    // needs to agree with the other about anything but the slot order, which the relay gave them both.
    /* P6j (verify-p6c MEDIUM-4): THE GRANT, which is where the both-presume residual is really spent. Everything
       that could have answered instead - another player holds it, the relay names me holder, I have it loaded - has
       already returned above, so reaching this line with the offer set is the one event the counter claims to
       describe. `presumedEmptyOffer` says the table was fresh and named nobody; the rest of the condition is the
       ring-1 rule itself, so a yield to a lower slot is not counted as a presumption either. */
    /* the rule lives in loadedzones::Ring1Grants: next to any of this game's player characters, and nobody else beside it or this
       game's slot is lower - the other games see every party of this game in the player-sector list and yield to it the same way. */
    if (loadedzones::Ring1Grants(ring1, peerRing1, mySlotLower) == 1)
    {
        if (presumedEmptyOffer == 1) ::InterlockedIncrement64(&g_peerSectPresumedEmpty);
        return 1;
    }
    return 0;                     // nobody holds it, I have not got it loaded, and either it is not next to my own player or the other player is next to it as well and outranks me here
}
// MayInventFromView OVER ONE LOCKED READ OF THE AREA - the presumption answer, NOT the creation gates' answer.
// decision 37 (E6, 2026-09-04): with the relay present a game invents people only where the relay names it the holder.
// T-1261 (owner decision 1531): the creation gates (town squads, building residents, bar crowds, the character factory) ask
// MayMakeFromView below - the named holder only. This answer, with the loaded-here and ring-1 presumptions, is kept for the
// engine's own off-screen update (store.cpp), the town-record check (townver.cpp) and the `hold=` column of the town table.
//   1  = the relay names ME the holder of this area, OR nobody holds it and I have it loaded / it is next to my player
//   0  = another player holds it, or nobody does and I have not got it loaded
//  -1  = no fresh map; the caller's own no-map rule decides, the same on every game (decision 48 - no role decides it). T-392
//        (owner 337 a): the town gates SET THE WORK ASIDE and re-offer it from the town's own check-up; the character
//        factory and the announce sweep refuse until the map is back (P97: the bounded wait is retired).
//
// AMENDED 2026-09-04 (review-p5g HIGH-2). As built in P5g the answer for an area the relay's map does not mention AT ALL was
// the same as for an area another player owns: held=0, mine=0 -> 0. Nobody has such an area loaded, so nobody ever reports it,
// so it never enters the map - every town outside both games' loaded rings was refused by BOTH games, permanently. And even
// inside a ring the map lags the load by up to a second, which is the whole life of a town's resident generation. The fourth
// answer closes both: an unclaimed area THIS game has loaded is this game's (first-there presumption). A HELD area is still
// refused first, so the amendment can never take an area away from the player the relay named.
int MayInventHereTS(const Sector& s)
{
    int held = 0, mine = 0, otherLoaded = 0, loadedHere = 0, ring1 = 0, peerRing1 = 0, peerLow = -2, presumedEmpty = 0;
    AreaViewTS(s, &held, &mine, &otherLoaded, &loadedHere, &ring1, &peerRing1, &peerLow, &presumedEmpty);   /* one lock, one map: the eight answers cannot come from eight different maps */
    return MayInventFromView(held, mine, loadedHere, ring1, peerRing1, MySlotLower(peerLow), presumedEmpty);   /* P6j: and the presumption offer rides the same read as everything it is composed with */
}
/* T-1261 (owner decision 1531, H-T1261-preholder): THE CREATION GATES' ANSWER - only the game the world server names the area's
   holder makes a town's people. A separate function rather than a mode of MayInventFromView: the creation gates have no use for
   the loaded-here / ring-1 / slot inputs, and a function that cannot read them cannot be handed the wrong mode. The teardown
   refusal comes first, exactly as in MayInventFromView (the same counter, the same -2); the rest is loadedzones::HolderMakes.
   While nobody holds the area the gates refuse; a building's residents and a bar crowd are SET ASIDE (townreoffer: kDefNobody /
   kDefLoading) and the town's check-up offers them again once the area is named; a town's roaming / military group is asked for
   again by the engine; a sleeping group's wake waits for the naming (store.cpp); a single character is skipped (T-1261 fold).
   ANY THREAD. */
int MayMakeFromView(int held, int mine)
{
    if (StoreTearingDown() != 0) { ::InterlockedIncrement64(&g_inventRefusedTeardown); return kInventTeardown; }
    return loadedzones::HolderMakes(held, mine);
}
}
namespace coop {
// E25 / decision 37 amended - THE NOTEBOOK PROCESS'S ANSWER TO "WHERE IS THE OTHER PLAYER".
// MAIN THREAD (the store link's receive), writing under g_heldLock because AreaViewTS reads the table from worker
// threads. The whole table is REPLACED by each message, exactly as ApplyRelayAreaMap replaces the grids: the relay
// sends every current sector every second, so a slot missing from this message is a slot that has said nothing for
// the relay's own window and must stop answering here as well.
// An EMPTY message (n == 0, buf may be 0) is a fresh answer, not a missing one - it says no game reported a player
// sector inside that window - and it stamps the clock like any other. The residual, stated because it is one: for
// the seconds between this game linking to the relay and the OTHER game reporting its first sector, the table is
// fresh and empty, so both games answer "nobody beside me" and both may presume. `peerSect[recv,valid,...]` is what
// makes that visible - valid == 0 across a run means the relay never carried a peer sector at all.
void ApplyRelayPlayerSectors(const char* buf, int n, const char* ages)
{
    if (buf == 0) n = 0;
    if (n < 0) n = 0;
    /* P6q (review-p6j MEDIUM-1) - NOTHING IS APPLIED UNTIL THIS LINK'S WELCOME HAS BEEN PROCESSED. The relay
       broadcasts this table to every CONNECTED peer with no welcome test of its own, so it can and does land
       before the handshake that tells this game its slot. Applying it then gives AreaViewTS a table in which one
       row is this game's own echo and no way to tell which - and P6j's last-known-slot fallback, which exists for
       exactly that, is wrong in the same window, because a new link is a new numbering. Dropping the message is
       the conservative answer: with no fresh table the tie-break falls back to the session role, which is the
       designed no-relay behaviour, and the next broadcast is one second away. */
    if (StoreWelcomedThisLink() == 0) { ::InterlockedIncrement64(&g_peerSectPreWelcomeIgnored); return; }
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    std::memset(g_peerSectorRelay, 0, sizeof(g_peerSectorRelay));
    int rows = 0;
    for (int i = 0; i < n; ++i)
    {
        ::InterlockedIncrement64(&g_peerSectRecv);
        /* M9 (T-197; world-server protocol 65): 10 bytes a row - u16 slot, i32 x, i32 y. A row per player-character area: several rows can name one slot. */
        const int slot = (int)(unsigned char)buf[i * 10] | ((int)(unsigned char)buf[i * 10 + 1] << 8);
        int px = 0, py = 0;
        std::memcpy(&px, buf + i * 10 + 2, 4); std::memcpy(&py, buf + i * 10 + 6, 4);
        if (rows >= kPeerSectorRows) continue;                        // more rows than the table holds: recv > valid
        if (px < 0 || px >= 64 || py < 0 || py >= 64) continue;      // INT_MIN ("I do not know") and anything off the grid
        PeerSectorRow& pr = g_peerSectorRelay[rows++];
        pr.slot = slot; pr.x = px; pr.y = py; pr.valid = 1;
        { const int ag = (ages != 0) ? (int)(unsigned char)ages[i] : 255; pr.at = (ag == 255) ? 0.0 : NowSec() - (double)ag / 10.0; }   /* area2 fold */
        if (!std::binary_search(g_slotsSeen.begin(), g_slotsSeen.end(), slot)) g_slotsSeen.insert(std::lower_bound(g_slotsSeen.begin(), g_slotsSeen.end(), slot), slot);   /* recruit3: a player slot seen in this world */
        ::InterlockedIncrement64(&g_peerSectValid);
    }
    g_peerSectorRelayAt = NowSec();
    g_peerSectorRelayGen = StoreLinkGen();   /* P6q (review-p6j MEDIUM-1): stamped with the link whose WELCOME the test above just confirmed */
    ::LeaveCriticalSection(&g_heldLock);
}
// W1-b: the session peer-gone path - the ONE event that says every other reporter is gone. Not the notebook link-down and not the
// relay-absent fills: a notebook restart says nothing about where the peer is, and that is exactly the T240 input.
int ZonesForgetEffectiveMask(int slot)
{
    HeldLockInit(); ::EnterCriticalSection(&g_heldLock);
    /* M8 (T-197 piece 8): a KNOWN slot forgets and arms only its own bit - every other player's carried bits stand (owner decision
       54). M9: any slot with a column arms that seat's bit; one with none arms nothing here and goes pending (M9f1, below). An UNKNOWN slot (-1: a session peer that
       never announced its number) keeps the pre-M8 rule: every bit (W1-c, below). The rule is cooppg::PeerGoneMaskBits (peergone.h). */
    /* M9 (T-197) + M9f1 (M9 review M1): the mask is SEAT-indexed; the slot's seat is its column in the seat book. A slot with no
       column yet goes PENDING (coopdrop::AreaBookForget): the next non-empty map arms its seat if it lists the slot and DROPS the
       entry if it does not, and an entry goes after kAreaPendingSec (15 s) whatever comes - left standing, it would land on the
       seat that player takes when it rejoins, and its next absence would drop its bits (duplicates, then a withdraw storm). */
    const double nowSec = NowSec();
    const int seat = coopdrop::AreaSeatOfSlot(g_areaBook.slotOfSeat, slot);
    unsigned int bits[coopdrop::kAreaMaskWords];
    const int armed = cooppg::PeerGoneMaskBits(slot, seat, bits);
    if (coopdrop::AreaMaskAny(bits)) for (int x = 0; x < 64; ++x) for (int y = 0; y < 64; ++y) for (int w = 0; w < coopdrop::kAreaMaskWords; ++w) g_effMask[x][y][w] &= ~bits[w];
    /* W1-c (re-check 2026-09-22): the notebook keeps listing a departed player for its own grace (store_main.cpp kGraceSec 10 s), so
       the clear above alone is undone by the next maps and the player's bits are then CARRIED as absent-but-known forever. Arm
       the seat: its next absence from a map drops its bits instead of carrying them, and the arm is spent. */
    g_areaMapPendingExpired += coopdrop::AreaBookExpirePending(&g_areaBook, nowSec);
    coopdrop::AreaBookForget(&g_areaBook, slot, seat, bits, nowSec);
    ::LeaveCriticalSection(&g_heldLock);
    return armed;
}
long long ZonesAnnounceAbsentReporter() { HeldLockInit(); ::EnterCriticalSection(&g_heldLock); const long long v = g_announceAbsentReporter; ::LeaveCriticalSection(&g_heldLock); return v; }
/* W1-c: the session link is back, so the peer did not leave - an arm still standing would drop its bits at its NEXT absence
   (a notebook restart, say), which is T240's storm by another road. Called from the link-up edge in WorldSyncTick. */
void ZonesDisarmDropOnAbsence() { HeldLockInit(); ::EnterCriticalSection(&g_heldLock); coopdrop::AreaBookDisarm(&g_areaBook);   /* M9 (T-197); M9f1: the arms and the pending slots */ ::LeaveCriticalSection(&g_heldLock); }
std::string ZonesAreaMapCounters()   /* M9 (T-197): areaMap[rows,seats,rekeyed,bytes] areaMapOdd[rekeyDropped,malformed,pendingArmed,pendingDropped,pendingExpired] (M9f1) */
{
    HeldLockInit(); ::EnterCriticalSection(&g_heldLock);
    const std::string v = N(g_areaMapRows) + "," + N(g_areaMapSeats) + "," + N(g_areaMapRekeyed) + "," + N(g_areaMapBytes)
        + " areaMapOdd[rekeyDropped,malformed,pendingArmed,pendingDropped,pendingExpired]=" + N(g_areaMapRekeyDropped) + "," + N(g_areaMapMalformed)
        + "," + N(g_areaMapPendingArmed) + "," + N(g_areaMapPendingDropped) + "," + N(g_areaMapPendingExpired)   /* M9f1 */
        + " areaFrozen[cells,maps,answers]=" + N(g_areaFrozenCells) + "," + N(g_areaFrozenMaps) + "," + N(g_areaFrozenAnswers)
        + " areaMineMarkLines[lines,suppressed]=" + N(g_areaMineMarkLines) + "," + N(g_areaMineMarkSuppressed);   /* T-1351 */
    ::LeaveCriticalSection(&g_heldLock);
    return v;
}
long long ZonesEffDroppedAfterPeerGone() { HeldLockInit(); ::EnterCriticalSection(&g_heldLock); const long long v = g_effDroppedAfterPeerGone; ::LeaveCriticalSection(&g_heldLock); return v; }
int ZonesEffCarriedCells() { HeldLockInit(); ::EnterCriticalSection(&g_heldLock); const int v = g_effCarriedCells; ::LeaveCriticalSection(&g_heldLock); return v; }
// decision 32: the relay's owner map (x, y, slot triples). The locked grid becomes "held by a slot other than mine"; while the relay
// is present its map wins over the host-computed one (both games see the same map from one clock).
double g_mySince[64][64];   /* inv4 fold 4: when my slot's bit appeared in each cell's effective mask (0 = clear); under g_heldLock */
/* T-1351: one line each time an area's own loaded mark (g_mySince) is set, said after g_heldLock is left (about 5 a minute per area,
   the rest counted in areaMineMarkLines[...]) */
static void AreaMineMarkSay(const std::vector<int>& cells, double at)
{
    for (size_t i = 0; i + 1 < cells.size(); i += 2)
    {
        static swlogbudget::Gate s_qMineMark;   /* each area's mark lines: about 5 a minute */
        const int markGate = QuietLogDecide(&s_qMineMark, "[ZONES] area loaded mark SET", ((unsigned long long)(unsigned int)cells[i] << 32) | (unsigned long long)(unsigned int)cells[i + 1], 0);
        if (markGate == kLogGateWrite) ++g_areaMineMarkLines; else ++g_areaMineMarkSuppressed;
        if (markGate == kLogGateDrop) continue;
        const std::string markLine = "[ZONES] area loaded mark SET zone." + N((long long)cells[i]) + "." + N((long long)cells[i + 1]) + ": this game's own map bit appeared; atMs="
                 + N((long long)(at * 1000.0)) + " (performance clock, ms - the clock the kept-in-step test compares with the record-landed time)";
        if (markGate == kLogGateWrite) DebugLog(markLine); else HeldLineKeep(markLine);
    }
}
/* MAIN THREAD (ApplyRelayAreaMap): one line each time the set of frozen areas changes - x, y, holder triples. */
static std::string g_areaFrozenSaid;
static void AreaFrozenSay(const std::vector<int>& cells)
{
    std::string t;
    for (size_t i = 0; i + 2 < cells.size() && t.size() < 400; i += 3) t += " " + N((long long)cells[i]) + "," + N((long long)cells[i + 1]) + "(slot " + N((long long)cells[i + 2]) + ")";
    const std::string key = N((long long)(cells.size() / 3)) + t;
    if (key == g_areaFrozenSaid) return;
    g_areaFrozenSaid = key;
    if (cells.empty()) DebugLog("[ZONES] no area is frozen now - every holder the area map names is in the world on this link's roster");
    else DebugLog("[ZONES] AREAS FROZEN: " + N((long long)(cells.size() / 3)) + " area(s) named for a player who is not in the world on this link's roster"
                  " - nothing is created, adopted, removed, woken or loaded from a record there until that player is in the world:" + t);
}
/* T-1442: UNDER g_heldLock - the holder each area's applied view names now (g_ownerSlot; < 0 = nobody) against the last map's; moves
   appended as x, y, before, after (loadedzones::HolderMovesDiff). The first map on a link seeds the grid and says nothing. */
static void HolderMovesStep(std::vector<int>* moves)
{
    const int seed = loadedzones::HolderSeedOnLink(&g_holderSeenLinkGen, (long)StoreLinkGen());
    loadedzones::HolderMovesDiff(&g_holderSeen[0][0], &g_ownerSlot[0][0], 64, seed, moves);
}
/* T-1442: after the lock - one line per area whose holder this map changed (-1 = nobody), the first kHolderLinesMax; the rest counted */
static void HolderMovesSay(const std::vector<int>& m, double nowSec)
{
    for (size_t i = 0; i + 3 < m.size(); i += 4)
    {
        ++g_holderChanges;
        if (g_holderLines >= kHolderLinesMax) { ++g_holderLinesQuiet; continue; }
        ++g_holderLines;
        DebugLog("[ZONES] holder " + N((long long)m[i]) + "," + N((long long)m[i + 1]) + " " + N((long long)m[i + 2]) + "->" + N((long long)m[i + 3])
                 + " atMs=" + N((long long)(nowSec * 1000.0 + 0.5)) + (g_holderLines == kHolderLinesMax ? " (the last such line - the rest counted, holderLines[quiet] on the REPORT line)" : ""));
    }
}
/* UNDER g_heldLock: every area whose holder the applied view names now differs from this game's handover grid - moves appended x, y,
   before, after (the holder read live from g_ownerSlot). Returns 1 when this map is the first on its link. */
static int HandoverAreaStep(std::vector<int>* moves)
{
    const long lg = (long)StoreLinkGen();
    const int relink = g_hoAreaLinkGen != lg ? 1 : 0;
    g_hoAreaLinkGen = lg;
    loadedzones::HolderMovesDiff(&g_hoAreaSeen[0][0], &g_ownerSlot[0][0], 64, 0, moves);
    return relink;
}
/* after the lock: one [HANDOVER] area line per changed area, no cap but the per-road one; gen = the map's own sequence (g_pmSeq) */
static void HandoverAreaSay(const std::vector<int>& m, int mySlot, int relink, unsigned seq)
{
    for (size_t i = 0; i + 3 < m.size(); i += 4)
        handover::GameSay(handover::kArea, handover::AreaKey(m[i], m[i + 1]), mySlot, m[i + 3], relink != 0 ? "relink-map" : "map", seq);
}
int ApplyRelayAreaMap(const char* msg, int bytes, int mySlot)
{
    /* M9 (T-197; world-server protocol 65; design-many D6 (a)): the map is {seat table, rows} (coopdrop::AreaMapLayout) and every
       mask is 256 SEATS wide. Returns 1 applied, 0 malformed (counted areaMapOdd[malformed]; nothing is touched - the last good map
       ages out on its own 5 s clock, as a lost one does). */
    int listed[coopdrop::kAreaSeats]; int seatCount = 0, count = 0; size_t rowsAt = 0;
    const int ok = (msg != 0 && bytes > 0) ? coopdrop::AreaMapLayout((const unsigned char*)msg, (size_t)bytes, listed, &seatCount, &rowsAt, &count) : 0;
    /* THE FROZEN AREAS: each slot the map names other than mine is looked up on this link's PLAYERS roster now, before the lock (the
       roster is main-thread state), and an area whose holder is not in the world is frozen with its row below (coopdrop::AreaFrozenDecide). */
    std::map<int, int> frozenOfSlot; std::vector<int> frozenCells;
    if (ok && count > 0)
    {
        size_t fAt = rowsAt;
        for (int i = 0; i < count; ++i)
        {
            int fx = 0, fy = 0, fo = -1; unsigned fMask[coopdrop::kAreaMaskWords];
            if (!coopdrop::AreaMapNextRow((const unsigned char*)msg, (size_t)bytes, &fAt, &fx, &fy, &fo, fMask)) break;
            if (fo < 0 || fo == mySlot || frozenOfSlot.find(fo) != frozenOfSlot.end()) continue;
            const int inWorld = StoreRosterSlotInWorld(fo);   /* 1 in the world, 0 not, -1 no roster on this link */
            frozenOfSlot[fo] = coopdrop::AreaFrozenDecide(fo, mySlot, inWorld >= 0 ? 1 : 0, inWorld == 1 ? 1 : 0);
        }
    }
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    if (!ok) { ++g_areaMapMalformed; ::LeaveCriticalSection(&g_heldLock); return 0; }
    /* T-1100 (TEST-ONLY areamaphold): each held area's old view, read before this map clears the grids and put back after its rows; a
       hold whose time is up is released here (said after the lock). Nothing of this runs while no hold is armed. */
    std::vector<AmKeep> amKeep;
    std::vector<int> amReleased;   /* x, y, the held view's holder, seconds held */
    if (g_amHoldN > 0 && count > 0)
    {
        const double amNow = NowSec();
        for (int x = 0; x < 64; ++x)
            for (int y = 0; y < 64; ++y)
            {
                if (g_amHoldUntil[x][y] == 0.0) continue;
                if (amNow >= g_amHoldUntil[x][y])
                {
                    amReleased.push_back(x); amReleased.push_back(y); amReleased.push_back(g_ownerSlot[x][y]); amReleased.push_back((int)(amNow - g_amHoldSince[x][y]));
                    g_amHoldUntil[x][y] = 0.0; g_amHoldSince[x][y] = 0.0; --g_amHoldN; ++g_amHoldReleased;
                    continue;
                }
                AmKeep k; k.x = x; k.y = y; k.hostHeld = g_hostHeld[x][y]; k.mineHeld = g_mineHeld[x][y]; k.frozen = g_areaFrozen[x][y];
                k.owner = g_ownerSlot[x][y]; k.raw = g_pmHolder[x][y];
                amKeep.push_back(k);
            }
        if (!amKeep.empty()) ++g_amHoldMaps;
    }
    g_areaMapRows = count; g_areaMapSeats = seatCount; g_areaMapBytes = bytes;
    std::memset(g_hostHeld, 0, sizeof(g_hostHeld));
    std::memset(g_otherLoaded, 0, sizeof(g_otherLoaded));
    std::memset(g_mineHeld, 0, sizeof(g_mineHeld));
    OwnerSlotClear();   /* M7b slice 2: cleared with the grids it sits beside */
    PieceMapRawClearLocked(); g_pmHave = 1; g_pmLinkGen = (long)StoreLinkGen(); if (++g_pmSeq == 0) g_pmSeq = 1;   /* fold 4 (review): every applied map, an empty one too, is an event */
    const double nowSec = NowSec();
    if (count == 0)
    {
        /* review-p5d HIGH-1 + HIGH-2: an empty area map is NO map, not a fresh one, and it never stamps freshness (no game has
           reported an area inside the notebook's grace). Zeroing both clocks makes HeldByOtherTS / OtherLoadedTS / MineHeldTS all
           return -1 and RelayMapFresh() false. W1-b: g_effMask is NOT touched - no reporter in an empty map is gone. M9: nor is
           the seat book - an empty map re-seats nobody. M9f1 (M9 review M1): only the pending slots' 15 s limit runs. */
        g_areaMapPendingExpired += coopdrop::AreaBookExpirePending(&g_areaBook, nowSec);
        g_hostHeldAt = 0.0;
        g_otherLoadedAt = 0.0;
        g_areaFrozenCells = 0;
        if (g_ahInit != 0 && g_ahLinkGen == (long)StoreLinkGen())   /* T-1322: an empty map gives every area up at this moment, not at the next map with rows */
            for (int x = 0; x < 64; ++x) for (int y = 0; y < 64; ++y) g_ahGivenUpAt[x][y] = zonerec::ZoneGivenUpAt(-1, g_ahLast[x][y], g_ahGivenUpAt[x][y], nowSec);
        std::vector<int> holderMoves; HolderMovesStep(&holderMoves);   /* T-1442: an empty map names nobody - a move to nobody is said too */
        std::vector<int> hoMoves; const int hoRelink = HandoverAreaStep(&hoMoves); const unsigned hoSeq = g_pmSeq;
        ::LeaveCriticalSection(&g_heldLock);
        AreaFrozenSay(frozenCells);
        HolderMovesSay(holderMoves, nowSec);
        HandoverAreaSay(hoMoves, mySlot, hoRelink, hoSeq);
        return 1;
    }
    /* M9f1 (M9 review M2): rows are variable length - walked with a cursor over the payload AreaMapLayout has already walked */
    std::memset(g_areaNewMask, 0, sizeof(g_areaNewMask));
    size_t rowAt = rowsAt;
    for (int i = 0; i < count; ++i)
    {
        int x = 0, y = 0, o = -1; unsigned mask[coopdrop::kAreaMaskWords];
        if (!coopdrop::AreaMapNextRow((const unsigned char*)msg, (size_t)bytes, &rowAt, &x, &y, &o, mask)) break;   /* cannot fail: the layout check walked every row */
        if (x < 0 || x >= 64 || y < 0 || y >= 64) continue;
        if (o >= 0 && o != mySlot) g_hostHeld[x][y] = 1;
        if (o >= 0 && mySlot >= 0 && o == mySlot) g_mineHeld[x][y] = 1;   /* decision 35: the areas I hold, read back out of the same owner column */
        g_ownerSlot[x][y] = (o >= 0) ? o : -1;   /* M7b slice 2: this row's owner column verbatim, any slot (S2-67); -1 = the row names nobody */
        g_pmHolder[x][y] = (o >= 0) ? o : -1;   /* fold 4 (review): verbatim, a frozen holder too */
        for (int pw = 0; pw < coopdrop::kAreaMaskWords; ++pw) g_pmMask[x][y][pw] |= mask[pw];
        if (o >= 0 && o != mySlot)
        {
            const std::map<int, int>::const_iterator fz = frozenOfSlot.find(o);
            if (fz != frozenOfSlot.end() && fz->second != 0) { g_areaFrozen[x][y] = 1; frozenCells.push_back(x); frozenCells.push_back(y); frozenCells.push_back(o); }
        }
        for (int w = 0; w < coopdrop::kAreaMaskWords; ++w) g_areaNewMask[x][y][w] |= mask[w];   /* W1-b: g_otherLoaded is written from the EFFECTIVE map below, not from this row */
    }
    {   /* T-1587 (F2577): the away trailer after the rows (areaaway.h) - each area the world server keeps for a game cut off with it open,
           within the reconnect window; a row of my own slot is not another game's. A map without one keeps nothing away. */
        std::vector<areaaway::AwayRow> away;
        areaaway::AwayTrailerRead((const unsigned char*)msg, (size_t)bytes, rowAt, &away);
        std::memset(g_otherAway, 0, sizeof(g_otherAway));
        for (size_t k = 0; k < away.size(); ++k) if (away[k].slot != mySlot) g_otherAway[away[k].x][away[k].y] = 1;
        g_awayRowsHeard = (long long)away.size();
    }
    for (size_t k = 0; k < amKeep.size(); ++k)
    {   /* T-1100 (TEST-ONLY areamaphold): the held area keeps the view it had before this map */
        const AmKeep& h = amKeep[k];
        g_hostHeld[h.x][h.y] = h.hostHeld; g_mineHeld[h.x][h.y] = h.mineHeld; g_areaFrozen[h.x][h.y] = h.frozen;
        g_ownerSlot[h.x][h.y] = h.owner; g_pmHolder[h.x][h.y] = h.raw;
    }
    {   /* T-1100: the holder before this game per area, stepped from the view this game now decides from (a held area's old one) */
        const long lg = (long)StoreLinkGen();
        if (g_ahInit == 0 || g_ahLinkGen != lg)
        {
            for (int x = 0; x < 64; ++x) for (int y = 0; y < 64; ++y) { g_ahLast[x][y] = -1; g_ahBefore[x][y] = -1; g_ahGivenUpAt[x][y] = 0.0; }
            g_ahInit = 1; g_ahLinkGen = lg;
        }
        for (int x = 0; x < 64; ++x)
            for (int y = 0; y < 64; ++y)
            {
                coopgsync::GsHolderStep(&g_ahLast[x][y], &g_ahBefore[x][y], g_ownerSlot[x][y]);
                g_ahGivenUpAt[x][y] = zonerec::ZoneGivenUpAt(g_ownerSlot[x][y], g_ahLast[x][y], g_ahGivenUpAt[x][y], nowSec);
            }
    }
    std::vector<int> holderMoves;   /* T-1442: x, y, before, after - said after the lock */
    HolderMovesStep(&holderMoves);
    /* M9f1 (M9 review LOW "apply core"): THE REKEY, the pending slots, my own seat, every cell (W1-b: a present reporter is taken
       exactly - ANDed with the seats the map's table lists; an absent one keeps its last known bits; W1-c: an armed seat's absence
       drops them), the spent arms and the freed columns - one pure function, swept offline (m9f1_restart_sequence, m9f1_pending_*). */
    coopdrop::AreaApplyTally t;
    coopdrop::AreaApplyMapCore(&g_areaBook, listed, mySlot, nowSec, &g_effMask[0][0][0], &g_areaNewMask[0][0][0], 64 * 64, g_areaCellFlags, &t);
    std::vector<int> mineMarkCells;   /* T-1351: the cells whose own loaded mark is set by this map (AreaMineMarkSay, after the lock) */
    for (int x = 0; x < 64; ++x)
        for (int y = 0; y < 64; ++y)
        {
            const unsigned char f = g_areaCellFlags[x * 64 + y];
            if ((f & coopdrop::kAreaCellMineNow) != 0) { if ((f & coopdrop::kAreaCellMineBefore) == 0 || g_mySince[x][y] == 0.0) { g_mySince[x][y] = nowSec; mineMarkCells.push_back(x); mineMarkCells.push_back(y); } }   /* inv4 fold 4 */
            else g_mySince[x][y] = 0.0;
            g_otherLoaded[x][y] = ((f & coopdrop::kAreaCellOther) != 0) ? 1 : 0;
        }
    g_areaMapRekeyed += t.moved; g_areaMapRekeyDropped += t.lost;
    g_areaMapPendingArmed += t.pendingArmed; g_areaMapPendingDropped += t.pendingDropped; g_areaMapPendingExpired += t.pendingExpired;
    if (t.absentOther) ++g_announceAbsentReporter;
    if (t.droppedArmed) ++g_effDroppedAfterPeerGone;
    g_effCarriedCells = t.carried;
    g_hostHeldAt = NowSec();
    g_otherLoadedAt = g_hostHeldAt;
    ++g_areaMapApplySeq;   /* M7a3-owed: a new fresh map - what the owed hand-overs wait for */
    std::vector<int> hoMoves; const int hoRelink = HandoverAreaStep(&hoMoves); const unsigned hoSeq = g_pmSeq;   /* after the held areas' old views are put back */
    g_areaFrozenCells = (long long)(frozenCells.size() / 3);
    if (!frozenCells.empty()) ++g_areaFrozenMaps;
    ::LeaveCriticalSection(&g_heldLock);
    AreaFrozenSay(frozenCells);
    AreaMineMarkSay(mineMarkCells, nowSec);   /* T-1351 */
    HolderMovesSay(holderMoves, nowSec);   /* T-1442 */
    HandoverAreaSay(hoMoves, mySlot, hoRelink, hoSeq);
    for (size_t i = 0; i + 3 < amReleased.size(); i += 4)
    {   /* T-1100 (TEST-ONLY areamaphold): one line per release */
        Sector rs; rs.x = amReleased[i]; rs.y = amReleased[i + 1];
        int nowHolder = -1;
        AreaMapRawViewTS(rs, -1, &nowHolder);
        DebugLog("[ZONES] areamaphold " + SectorString(rs) + " RELEASED after " + N((long long)amReleased[i + 3]) + " s (TEST-ONLY): the held view named holder="
                 + N((long long)amReleased[i + 2]) + "; this area map names holder=" + N((long long)nowHolder) + " and is applied (areaMapHold released="
                 + N(g_amHoldReleased) + ")");
    }
    return 1;
}
/* T-1100: the holder this game's area map named for area s just before it named this game; -1 when the last holder named is not this
   game, or none was named before it. ANY THREAD. */
int AreaHolderBeforeMeTS(const Sector& s, int mySlot)
{
    if (s.x < 0 || s.x >= 64 || s.y < 0 || s.y >= 64 || mySlot < 0) return -1;
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const int b = (g_ahInit != 0 && g_ahLinkGen == (long)StoreLinkGen() && g_ahLast[s.x][s.y] == mySlot) ? g_ahBefore[s.x][s.y] : -1;
    ::LeaveCriticalSection(&g_heldLock);
    return b;
}
/* T-1322: zonerec::ZoneLastHolderState of area s from one locked read. *lastNamed: the last slot this link's maps named (-1 none, or no map
   of this link - said even when the map is stale); *givenUpAt: when the area was given up (NowSec, 0 = not). ANY THREAD. */
int AreaLastHolderTS(const Sector& s, int mySlot, int* lastNamed, double* givenUpAt)
{
    int last = -1, state = zonerec::kLhNotKnown;
    double at = 0.0;
    if (s.x >= 0 && s.x < 64 && s.y >= 0 && s.y < 64)
    {
        HeldLockInit();
        ::EnterCriticalSection(&g_heldLock);
        const int ours = (g_ahInit != 0 && g_ahLinkGen == (long)StoreLinkGen()) ? 1 : 0;
        if (ours != 0) { last = g_ahLast[s.x][s.y]; at = g_ahGivenUpAt[s.x][s.y]; }
        const int fresh = (ours != 0 && g_hostHeldAt > 0.0 && NowSec() - g_hostHeldAt <= 5.0) ? 1 : 0;
        state = zonerec::ZoneLastHolderState(fresh, g_ownerSlot[s.x][s.y], g_areaFrozen[s.x][s.y], last, mySlot);
        ::LeaveCriticalSection(&g_heldLock);
    }
    if (lastNamed != 0) *lastNamed = last;
    if (givenUpAt != 0) *givenUpAt = at;
    return state;
}
/* inv4 fold (review-inv4 fold 1): THE ONE INPUT BOTH GAMES SHARE for a player-owned box - is `slot`'s bit set in the
   notebook's EFFECTIVE loaded map for this sector (the mask ApplyRelayAreaMap keeps, both games from the same maps). ANY THREAD.
   1 set, 0 clear (M9: also a slot with no column), -1 no fresh map (the same 5 s clock PeerSectorLoadedTS reads), a sector out of
   range or a negative slot. M9f1 */
/* fold 4 (review): the last area map of this link exactly as the world server sent it (see g_pmHolder) */
int AreaMapRawViewTS(const Sector& s, int slot, int* holderOut)
{
    if (holderOut != 0) *holderOut = -1;
    if (s.x < 0 || s.x >= 64 || s.y < 0 || s.y >= 64) return -1;
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    int on = -1;
    if (g_pmHave != 0 && g_pmLinkGen == (long)StoreLinkGen())
    {
        if (holderOut != 0) *holderOut = g_pmHolder[s.x][s.y];
        on = (slot < 0) ? 0 : coopdrop::AreaMaskTest(g_pmMask[s.x][s.y], coopdrop::AreaSeatOfSlot(g_areaBook.slotOfSeat, slot));
    }
    ::LeaveCriticalSection(&g_heldLock);
    return on;
}
unsigned PieceMapSeqTS()
{
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const unsigned n = g_pmSeq;
    ::LeaveCriticalSection(&g_heldLock);
    return n;
}
int SlotMapLoadedTS(const Sector& s, int slot)
{
    if (s.x < 0 || s.x >= 64 || s.y < 0 || s.y >= 64 || slot < 0) return -1;   /* M9 (T-197): any slot - its seat is looked up below */
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const int on = (g_otherLoadedAt > 0.0 && NowSec() - g_otherLoadedAt <= 5.0) ? coopdrop::AreaMaskTest(g_effMask[s.x][s.y], coopdrop::AreaSeatOfSlot(g_areaBook.slotOfSeat, slot)) : -1;   /* M9 (T-197): 0 for a slot with no column */
    ::LeaveCriticalSection(&g_heldLock);
    return on;
}
/* T-1261 fold (review LOW 4): IS THE AREA'S NAMING CONFIRMED - does the game the fresh area map names the holder (another game or this
   one) also have the area in its bits of the effective loaded map. T-1285 / decision 1556: the world server names only a game whose
   latest unmarked report lists the area kept, and a holder whose report drops it passes it at once (areaclaim.h AreaChargeDecide); the
   map can still name a holder ahead of its bit for a map period, so the holder's own loaded bit is the game's view of it. 1 = named and loaded by its holder; 0 = named and not
   loaded by it (a holder past its report); -1 = no fresh map, nobody named, a frozen holder, or s off the grid. ANY THREAD. */
int HolderLoadedTS(const Sector& s)
{
    if (s.x < 0 || s.x >= 64 || s.y < 0 || s.y >= 64) return -1;
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const double t = NowSec();
    int on = -1;
    if (g_hostHeldAt > 0.0 && t - g_hostHeldAt <= 5.0 && g_otherLoadedAt > 0.0 && t - g_otherLoadedAt <= 5.0 && g_areaFrozen[s.x][s.y] == 0)
    {
        const int h = g_ownerSlot[s.x][s.y];
        if (h >= 0) on = coopdrop::AreaMaskTest(g_effMask[s.x][s.y], coopdrop::AreaSeatOfSlot(g_areaBook.slotOfSeat, h)) != 0 ? 1 : 0;
    }
    ::LeaveCriticalSection(&g_heldLock);
    return on;
}
/* T-1586 gap 1 (F2563): THE ROWS OF ONE AREA FROM ONE MAP - every seated slot of the seat book, its bit in the area and the same
   seat's bits in the four SIDE neighbours (W, E, S, N - the engine's keep rule reads only those; off the grid = 1), at most cap rows.
   The live map (AreaSquadViewTS, under g_heldLock) and the lease's copy frozen at the link-down edge (AreaSquadViewFrozen) both read
   through it. */
template <class EffT, class SeatT>
static int AreaSquadRows(const Sector& s, const EffT& eff, const SeatT& slotOfSeat, int* slots, int* bits, int cap, int* sideBits)
{
    int n = 0;
    for (int j = 0; j < coopdrop::kAreaSeats && n < cap; ++j)
    {
        const int sl = slotOfSeat[j];
        if (sl < 0) continue;
        if (slots != 0) slots[n] = sl;
        if (bits != 0) bits[n] = coopdrop::AreaMaskTest(eff[s.x][s.y], j);
        if (sideBits != 0)
        {
            sideBits[n * 4 + 0] = s.x > 0 ? coopdrop::AreaMaskTest(eff[s.x - 1][s.y], j) : 1;
            sideBits[n * 4 + 1] = s.x < 63 ? coopdrop::AreaMaskTest(eff[s.x + 1][s.y], j) : 1;
            sideBits[n * 4 + 2] = s.y > 0 ? coopdrop::AreaMaskTest(eff[s.x][s.y - 1], j) : 1;
            sideBits[n * 4 + 3] = s.y < 63 ? coopdrop::AreaMaskTest(eff[s.x][s.y + 1], j) : 1;
        }
        ++n;
    }
    return n;
}
/* T-1586 gap 1 (F2563): THE LEASE'S COPY OF THE AREA MAP, taken once per lease (net LeaseFreeze: at the world-server link-down edge, or
   at the lapse of a link still nominally up but silent): the effective loaded map, the seat book, the holders and the frozen marks as
   they are then - the map the world server last sent, the one its hand-on works from - and whether the loaded map and the holders were
   fresh, judged against the last message heard (silenceSec before the copy), not against now: the live map reads stale 5 s after the
   last map, and a silent link goes 30 s or more without one. MAIN THREAD (the edge and the lapse both run there). */
static decltype(g_effMask) g_leaseEffMask;
static decltype(g_ownerSlot) g_leaseOwnerSlot;
static decltype(g_areaFrozen) g_leaseAreaFrozen;
static decltype(g_areaBook.slotOfSeat) g_leaseSlotOfSeat;
static int g_leaseMapTaken = 0, g_leaseMapFresh = 0, g_leaseHolderFresh = 0;
void AreaMapFreeze(double silenceSec)
{
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const double t = NowSec();
    g_leaseHolderFresh = cooppg::LeaseMapFresh(g_hostHeldAt > 0.0 ? t - g_hostHeldAt : -1.0, silenceSec, 5.0);
    g_leaseMapFresh = cooppg::LeaseMapFresh(g_otherLoadedAt > 0.0 ? t - g_otherLoadedAt : -1.0, silenceSec, 5.0);
    std::memcpy(g_leaseEffMask, g_effMask, sizeof(g_leaseEffMask));
    std::memcpy(g_leaseOwnerSlot, g_ownerSlot, sizeof(g_leaseOwnerSlot));
    std::memcpy(g_leaseAreaFrozen, g_areaFrozen, sizeof(g_leaseAreaFrozen));
    std::memcpy(g_leaseSlotOfSeat, g_areaBook.slotOfSeat, sizeof(g_leaseSlotOfSeat));
    g_leaseMapTaken = 1;
    ::LeaveCriticalSection(&g_heldLock);
}
/* AreaSquadViewTS's answer from the lease's frozen copy, freshness as it was at the freeze: 1 fresh, 0 not (or no copy taken), -1 off
   the grid. MAIN THREAD. */
int AreaSquadViewFrozen(const Sector& s, int* holderOut, int* slots, int* bits, int cap, int* nOut, int* sideBits)
{
    if (holderOut != 0) *holderOut = -1;
    if (nOut != 0) *nOut = 0;
    if (s.x < 0 || s.x >= 64 || s.y < 0 || s.y >= 64) return -1;
    if (g_leaseMapTaken == 0) return 0;
    int h = g_leaseHolderFresh != 0 ? g_leaseOwnerSlot[s.x][s.y] : -1;
    if (h >= 0 && g_leaseAreaFrozen[s.x][s.y] != 0) h = -1;
    const int n = g_leaseMapFresh != 0 ? AreaSquadRows(s, g_leaseEffMask, g_leaseSlotOfSeat, slots, bits, cap, sideBits) : 0;
    if (holderOut != 0) *holderOut = h < 0 ? -1 : h;
    if (nOut != 0) *nOut = n;
    return g_leaseMapFresh;
}
/* T-650 fold 1 (review L1): ONE locked read of everything a squad hand-over decides on for sector s, so the holder and the loaded bits
   come from the same moment: *holderOut = the area's holder on the holder map's 5 s clock (-1 none, not fresh, or frozen - a frozen
   holder is a player not in the world); slots[i] / bits[i] = every seated slot and its bit in the effective loaded map (at most cap rows,
   *nOut of them). Returns 1 = the loaded map is fresh, 0 = it is not (no rows: the caller keeps or holds), -1 = s off the grid. ANY THREAD. */
int AreaSquadViewTS(const Sector& s, int* holderOut, int* slots, int* bits, int cap, int* nOut, int* sideBits)
{
    if (holderOut != 0) *holderOut = -1;
    if (nOut != 0) *nOut = 0;
    if (s.x < 0 || s.x >= 64 || s.y < 0 || s.y >= 64) return -1;
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const double t = NowSec();
    int h = (g_hostHeldAt > 0.0 && t - g_hostHeldAt <= 5.0) ? g_ownerSlot[s.x][s.y] : -1;
    if (h >= 0 && g_areaFrozen[s.x][s.y] != 0) { h = -1; ++g_areaFrozenAnswers; }
    const int fresh = (g_otherLoadedAt > 0.0 && t - g_otherLoadedAt <= 5.0) ? 1 : 0;
    const int n = fresh != 0 ? AreaSquadRows(s, g_effMask, g_areaBook.slotOfSeat, slots, bits, cap, sideBits) : 0;
    ::LeaveCriticalSection(&g_heldLock);
    if (holderOut != 0) *holderOut = h < 0 ? -1 : h;
    if (nOut != 0) *nOut = n;
    return fresh;
}
/* inv4 fold 4: when this game's own bit last APPEARED in this sector's effective map (0 = not set now). ANY THREAD. */
double MyMapLoadedSinceTS(const Sector& s)
{
    if (s.x < 0 || s.x >= 64 || s.y < 0 || s.y >= 64) return 0.0;
    HeldLockInit();
    ::EnterCriticalSection(&g_heldLock);
    const double v = g_mySince[s.x][s.y];
    ::LeaveCriticalSection(&g_heldLock);
    return v;
}
}

/* recruit3 */
namespace coop {
void ZonesSlotsSeenReset(const char* why)
{
    (void)why;   /* no log line: world teardown may run off the main thread */
    HeldLockInit(); ::EnterCriticalSection(&g_heldLock); g_slotsSeen.clear(); ::LeaveCriticalSection(&g_heldLock);   /* M9 (T-197) */
}
int ZonesSlotsSeen()
{
    /* M9 (T-197): the distinct slots of any number, plus my own (was coopr::RecruitSlotCount over a 16-bit mask keyed by slot:
       slots 16 and past were not counted). RecruitMultEffective caps what it is given. */
    const int me = StoreMySlot();
    HeldLockInit(); ::EnterCriticalSection(&g_heldLock);
    int n = (int)g_slotsSeen.size();
    if (me >= 0 && !std::binary_search(g_slotsSeen.begin(), g_slotsSeen.end(), me)) ++n;
    ::LeaveCriticalSection(&g_heldLock);
    return n;
}
static void* RlFactionPod(::Character* c)
{
    __try { return (void*)c->getOwnerFaction(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
std::string RecruitListCommand(const std::string& arg)
{
    double cx = 0.0, cz = 0.0, r = 0.0;
    if (std::sscanf(arg.c_str(), "%lf %lf %lf", &cx, &cz, &r) < 3 || r <= 0.0) return "error recruitlist: usage recruitlist <x> <z> <r>";
    if (StoreTearingDown() != 0) return "error recruitlist: the engine is tearing the world down - try again";
    if (coop::GameWorldPtr() == 0) return "error recruitlist: no game world";
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return "error recruitlist: implausible character list";
    std::map<std::string, int> byFac; int total = 0, noPos = 0;
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        ::Character* c = *it;
        if (c == 0) continue;
        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (!ReadPosition(c, &x, &y, &z)) { ++noPos; continue; }
        const double dx = (double)x - cx, dz = (double)z - cz;
        if (dx * dx + dz * dz > r * r) continue;
        ++total; ++byFac[FactionNamePod(RlFactionPod(c))];
    }
    const std::map<std::string, int>::const_iterator d = byFac.find("Drifters");
    char h[160];
    _snprintf(h, 159, "recruitlist at %.0f,%.0f r=%.0f chars=%d drifters=%d noPos=%d factions:", cx, cz, r, total, d != byFac.end() ? d->second : 0, noPos);
    h[159] = 0;
    std::string s(h);
    int shown = 0;
    for (std::map<std::string, int>::const_iterator f = byFac.begin(); f != byFac.end() && shown < 24; ++f, ++shown) s += " '" + f->first + "'=" + N(f->second);
    if ((int)byFac.size() > shown) s += " (+" + N((long long)byFac.size() - shown) + " more)";
    DebugLog("[RECRUIT] list " + s);
    return "ok " + s;
}
}
namespace coop {
/* M7a A1 build 1 [a1b1-zc0] (design 2.6 / 3.13): the published player-sector rows of THIS link - every slot, this game's own too - when
   the table is fresh (kPeerSectorRelayFreshSec) and belongs to this link; -1 = no such table. ANY THREAD, under g_heldLock. */
int PeerPlayerSectorsTS(int* slots, int* xs, int* ys, int cap)
{
    HeldLockInit();
    const int linkGen = StoreLinkGen();
    const double now = NowSec();
    int n = 0;
    ::EnterCriticalSection(&g_heldLock);
    const bool fresh = g_peerSectorRelayAt > 0.0 && now - g_peerSectorRelayAt <= kPeerSectorRelayFreshSec && g_peerSectorRelayGen == linkGen;
    for (int ri = 0; fresh && ri < kPeerSectorRows && n < cap; ++ri)
    {
        if (g_peerSectorRelay[ri].valid == 0) continue;
        slots[n] = g_peerSectorRelay[ri].slot; xs[n] = g_peerSectorRelay[ri].x; ys[n] = g_peerSectorRelay[ri].y; ++n;
    }
    ::LeaveCriticalSection(&g_heldLock);
    return fresh ? n : -1;
}
}
namespace coop {
// PROBE-START: P119 (M7a A1 P-a, 2026-10-02) - the engine's put-away condition (squad position vs the loaded edge): two main-thread readers
/* the engine's own activation flags and seconds left for sector (sx, sy), as ActiveZoneReasons prints them; "none" = no active zone there */
std::string P119ZoneText(int sx, int sy)
{
    const std::string all = ActiveZoneReasons(ZoneManagerPtr());
    const std::string key = N((long long)sx) + "," + N((long long)sy) + "[";
    size_t at = 0;
    while ((at = all.find(key, at)) != std::string::npos)
    {
        if (at == 0 || all[at - 1] == ' ') { const size_t e = all.find(']', at); return e == std::string::npos ? all.substr(at) : all.substr(at, e - at + 1); }
        at += key.size();
    }
    return "none";
}
/* world units from (x, z) to the nearest sector within 3 of its own that this game has NOT loaded (SectorLoadedHere); -1 = its own sector
   is not loaded; 99999 = every sector within 3 is loaded */
float P119EdgeDist(float x, float z)
{
    const Sector s = SectorOf(x, z);
    if (!SectorLoadedHere(s)) return -1.0f;
    float best = 99999.0f;
    for (int dy = -3; dy <= 3; ++dy)
        for (int dx = -3; dx <= 3; ++dx)
        {
            Sector n; n.x = s.x + dx; n.y = s.y + dy;
            if (n.x < 0 || n.x > 63 || n.y < 0 || n.y > 63 || SectorLoadedHere(n)) continue;
            const float x0 = n.x * kSectorSize - kSectorOrigin, z0 = n.y * kSectorSize - kSectorOrigin;
            const float ddx = x < x0 ? x0 - x : (x > x0 + kSectorSize ? x - (x0 + kSectorSize) : 0.0f);
            const float ddz = z < z0 ? z0 - z : (z > z0 + kSectorSize ? z - (z0 + kSectorSize) : 0.0f);
            const float d = sqrtf(ddx * ddx + ddz * ddz);
            if (d < best) best = d;
        }
    return best;
}
// PROBE-END: P119
/* T-1550: the zone manager's loading field (+0x1681D8, loadedzones::kZoneMgrLoadingField) read now - 0 = not loading, 1..5 a load's
   steps (decomp_a0e950.txt; it drops to 0 only at the load's real end, :57-61), -1 = it could not be read (no manager, a fault, a
   value outside 0..5). The load's pause vote (store.cpp ClockLoadVoteTick, coopclock::LoadPauseTick) ends at a readable 0; an
   unreadable field releases it once with no new vote until a readable 0 (review fold MED-1). MAIN THREAD. */
/* T-1547 (F2376): THE LOADING MARK AT THE LOADER'S OWN PAUSE PRESS (store.cpp LoadKeepPressed) - before the load's long frames stop the
   reports, one AREAS with the loading mark goes at once, naming what the last report on the wire named (the world server changes no
   listing and no holder on a marked report; while this game's link is live it does not judge it gone by silence until its limit).
   1 sent; 0 nothing to build on (no regular report of this world yet, or a leave owed); -1 the send failed (no link). MAIN THREAD. */
int ZonesSendLoadingMark()
{
    if (g_regularThisWorld == 0 || g_areasLeaveOwed != 0) return 0;
    const std::vector<int> xy = g_lastSentXY;
    if (!StoreSendAreas(xy.empty() ? 0 : &xy[0], (int)(xy.size() / 2), g_earlyLastPs.empty() ? 0 : &g_earlyLastPs[0], (int)(g_earlyLastPs.size() / 2), 1)) return -1;
    ++g_areasSent; ++g_areasSentLoading;
    g_lastSentLoading = 1;
    return 1;
}
int ZonesLoadField()
{
    void* const zm = ZoneManagerPtr();
    if (!PlausiblePod(zm)) return -1;
    int f = 0;
    if (ReadZoneMgrFieldPod(zm, &f) == 0 || f < 0 || f > 5) return -1;
    return f;
}
#ifdef SW_DEV_BUILD
int ZonesLoadedCount() { return (int)g_loaded.size(); }
#endif
}

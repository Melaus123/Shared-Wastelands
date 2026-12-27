// playerfaction.cpp - see playerfaction.h. Engine facts (Read, 2026-09-02):
//   FactionDirectory::findOrAddFaction(const std::string& id, const std::string& name) 0x2E77B0: walks the manager's array
//   (+0x10, count +8) comparing each faction's GameData stringID (GameData+0x58) with `id`; absent -> new Faction(name) +
//   GameDataContainer::getData(id, FACTION) (a LOOKUP - F471: with no record it runs Faction::setup(NULL) and the engine's
//   next faction update crashes on the half-built faction, T158). So the RECORD comes first: GameDataContainer::newRecord
//   (FACTION, forceID, name) 0x6C0400, then the findOrAddFaction(GameData*) overload 0x2E7650 (new Faction(gd->name) +
//   setup(gd)). Renames: Faction::setName 0x385670 + GameDataContainer::renameRecord 0x6BF820 (the record's name).
//   FactionRelations::treatsAsEnemy 0x6B2380: relation <= -30 (.rdata 0x16CBCFC); isAlly 0x6B22E0: >= +50 (.rdata 0x1682170) or the
//   entry's ally flag. A new faction's relations start at the default (read at creation and logged, not assumed).
#include "playerfaction.h"
#include "relations.h"   // RelationsSendSnapshot on a rename
#include "policy.h"      // E36 / decision 40: PROBE P028 and the pointer the OwnedByAPlayerFaction hook compares against
#include "net/session.h"  // SessionLinked, SendRelSync
#include "store.h"        /* stand1: StoreMySlot / StoreLastKnownSlot - my slot for the wire */
#include "config.h"       /* RoleIsSingle */
#include "../common/slotwire.h"   /* stand1: coop-p<n>, @slot:<n> */
#include "../common/loadraidstandin.h"   /* T-1477 A1: the saved raid's stand-in made at its load */
#include "../common/factionkey.h"   /* an NPC faction travels by its stringID */
#include "../common/liveowner.h"   /* T-1008 fold: KeepCheckStandIn / WireStandInDecide - WireFactionStandIn's pure answer */
#include "../common/profiles.h"   /* T-368: FactionApplyDecide, kEngineFactionDefault */
#include "../common/panelstatus.h"   /* T-368: the Faction Name boxes' approved words */
#include "../common/playerstab.h"    /* T-717: EscapeHash - the message line's '#' doubled */
#include "hooks.h"        /* T-368: coop::AddHook */
#include "ui.h"           /* T-368: UiFactionTabCaption */
#include "team.h"         /* TeamTabNameHeld / TeamShownFactionName: a member's FACTION tab shows the team's name */
#include "../common/teameffect.h"   /* ShownWordTag / PairListSane: the dialogue's faction words, the bail window's rows */
#include "../common/goalshown.h"   /* the goal line of a character another game runs */
#include "replicate.h"    /* CopyGoalReceived, TaskDataOfType */
#include "speech.h"       /* TalkCursorFaultReset */
#include "worldsync.h"    /* stand1 fold (1d): WorldSyncReannounceAll */
#include "tags.h"         // tags1: a peer-faction rename re-captions the name labels
#include "coop_log.h"
#include "addresses.h"   /* mig3: coop::GameWorldPtr() / OptionsPtr() - our rows for what `ou` / `options` imported */
#include "game/GameWorld.h"
#include "game/Faction.h"
#include "game/FactionRelations.h"
#include "game/GameData.h"
#include "game/GameDataManager.h"
#include "game/Enums.h"
#include <stdint.h>   /* mig3: what <core/Functions.h> also brought in */
#include <Windows.h>
#include <sstream>
#include <cstring>   /* T-1477 A1: memcpy in the save-record reads */

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
static swlogbudget::Gate s_rlLrFaults;   /* [PF] saved raids at */
static swlogbudget::Gate s_rlPlayerfactionL1288;   /* [PF] a faction line */
static swlogbudget::Gate s_rlPlayerfactionL1305;   /* [PF] a dialogue word */
static swlogbudget::Gate s_rlPlayerfactionL1376;   /* [PF] a bail window */
static swlogbudget::Gate s_rlPlayerfactionL897;   /* [PF] FACTION tab */
static swlogbudget::Gate s_rlRaidLinesSwapped;   /* [PF] raid line names */
static swlogbudget::Gate s_rlTabTeamNameLeft;   /* [PF] FACTION tab */
static swlogbudget::Gate s_rlTabUnread;   /* [PF] FACTION tab */
static swlogbudget::Gate s_rlWireLegacy;   /* [PF] protocol-67 wire name */
static swlogbudget::Gate s_rlWireNoSlot;   /* [PF] wire */
static swlogbudget::Gate s_rlWireSelfSlot;   /* [PF] wire */

namespace {
const char* const kLegacyWirePrefix = "@player:";   /* stand1: the protocol-67 form - never sent now; a 67 game is refused at HELLO (68) */
/* stand1 (docs/design-profiles1.md s2 Required 1): ONE stand-in faction per player SLOT (the notebook slot, B13 slots.txt), record
   id coop-p<slot> (coopslot::StandInId). The table is written on the MAIN THREAD only; g_siPtr is the pointer copy another
   thread may compare against (IsPeerFaction - the policy, peace and crime detours run off the main thread). */
const int kMaxStandIns = coop::kStandInTableCap;   /* T-356: crime's sight cells are sized above it (crimewire.h kSightCellCap) */
struct StandIn { int slot; ::Faction* f; ::GameData* gd; std::string name, asked; bool placeholder; StandIn() : slot(-1), f(0), gd(0), placeholder(false) {} };   /* asked = the name last asked for (name differs when another faction record carries it); placeholder = made before its player was seen here (MakeAreaWriterStandIn), named "Player <n>" until that player's name arrives */
StandIn g_si[kMaxStandIns];
::Faction* volatile g_siPtr[kMaxStandIns];
int g_wireRelayedSlot = -1;   /* M5a fold 1: while a RELAYED message's names are resolved, its stamped sender slot; -1 = the session road */
int g_linkPeerSlot = -1;   /* the slot the one other game on the session link announced in its wire names; -1 unknown. Survives a world reload (it is the link's, and B13 slots are stable) */
unsigned g_wireSelfSlot = 0, g_wireNoSlot = 0, g_wireLegacy = 0, g_tableFull = 0;
unsigned g_placeholderMade = 0, g_placeholderNamed = 0, g_clashRenamed = 0;   /* stand-ins made before their player was seen / later named by that player / names moved by the clash rule */
::Faction* volatile g_legacyPeer = 0; bool g_legacyLooked = false;   /* stand1 fold (2b): a save's protocol-67 coop-peer, looked up once per world on the main thread */
volatile LONG g_slotHeld = 0; LONG g_slotHeldSeen = 0; long long g_slotReleases = 0; bool g_slotWaitSaid = false;   /* stand1 fold (1d): sends held for my slot */
bool g_anyMiss = false; long g_anyMissLinkGen = -1; long long g_anyMissCached = 0;   /* stand1 fold (6c): PeerFactionAny's negative answer, per world/link/table */
bool g_tickLinked = false;   /* stand1 fold (6b): the link edge that forgets the other game's slot */
unsigned g_wireSent = 0, g_wireResolved = 0, g_created = 0, g_byName = 0, g_byNameMissed = 0, g_mgrMissing = 0, g_renamed = 0, g_createFailed = 0;
unsigned g_keySidSent = 0, g_keyById = 0, g_keyByName = 0, g_keyByRecord = 0, g_keyMissed = 0, g_keyRekeyed = 0;   /* factionkey: SPAWN faction keys sent as a stringID; keys found here by stringID, by name, by a record's name, not at all; world-store rows re-keyed */
float g_relationAtCreate = 0.0f; int g_relationRead = 0; unsigned g_renameRefused = 0;
std::string g_lastSeenName; ::Faction* g_lastSeenFaction = 0; bool g_worldWasTornDown = false, g_nameBaselined = false; long long g_worldRebasedLinked = 0; long long g_nameChanges = 0, g_renameVerb = 0, g_nameTickNoFaction = 0, g_nameTickBaseline = 0;   // the rename-as-state-change check (declared here: used by the verb and the tick)

template <class T> std::string S(const T& v) { std::ostringstream o; o << v; return o.str(); }
::Faction* CreatePeer(int slot, const std::string& name);
void RenamePeer(int idx, const std::string& name);
bool NameTaken(const std::string& name, ::Faction* except);
void AskClashNamesAgain();
bool Plaus(const void* p) { return p != 0 && (uintptr_t)p > 0x10000 && (uintptr_t)p < 0x00007FFFFFFFFFFFull; }
// the module's own copy, as every module keeps one (identity.cpp's rule): the object and its vtable pointer both readable
bool PlausibleObject(const void* p)
{
    if (!Plaus(p) || ((uintptr_t)p & 7)) return false;
    __try { const void* vt = *(const void* const*)p; if (!Plaus(vt)) return false; volatile uintptr_t probe = *(const uintptr_t*)vt; (void)probe; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return true;
}

int IsPlayerPod(::Faction* f)
{
    __try { return (*(void**)((char*)f + 0x250) != 0) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
::Faction* LocalPlayerFactionImpl()
{
    if (!Plaus(coop::GameWorldPtr()) || !Plaus(coop::GameWorldPtr()->factionDirectory)) return 0;
    void** arr = 0; unsigned n = 0;
    __try { arr = *(void***)((char*)coop::GameWorldPtr()->factionDirectory + 0x10); n = *(unsigned*)((char*)coop::GameWorldPtr()->factionDirectory + 8); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    if (!Plaus(arr) || n > 4096) return 0;
    for (unsigned i = 0; i < n; ++i) { ::Faction* f = (::Faction*)arr[i]; if (Plaus(f) && IsPlayerPod(f) == 1) return f; }
    return 0;
}
int ReadFactionDataPod(::Faction* f, void** gd)
{
    __try { *gd = *(void**)((char*)f + 0x240); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int ReadFactionArrayPod(void*** arr, unsigned* n)   /* stand1: the manager's array (+0x10, count +8), as LocalPlayerFactionImpl reads it */
{
    __try { *arr = *(void***)((char*)coop::GameWorldPtr()->factionDirectory + 0x10); *n = *(unsigned*)((char*)coop::GameWorldPtr()->factionDirectory + 8); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int ReadSidPod(::Faction* f, char* buf, int cap)   /* stand1: GameData+0x58 stringID, relations.cpp's reader's shape (v100 std::string) */
{
    __try
    {
        const void* gd = *(const void* const*)((const char*)f + 0x240);
        if (!Plaus(gd)) return 0;
        const char* s = (const char*)gd + 0x58;
        const size_t len = *(const size_t*)(s + 0x10);
        const size_t res = *(const size_t*)(s + 0x18);
        const char* p = (res >= 16) ? *(const char* const*)s : s;
        size_t k = len; if (k > (size_t)(cap - 1)) k = (size_t)(cap - 1);
        for (size_t i = 0; i < k; ++i) buf[i] = p[i];
        buf[k] = 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static unsigned long long kPfRelSetupPhase1Rva = 0; static coop::AddrReg kPfRelSetupPhase1Rva_reg("RelationsSetupPhase1", &kPfRelSetupPhase1Rva);   /* stage 7/9: the address table fills this. Steam_1.0.65 0x6B3C30 */
typedef void (*RelSetupPhase1Fn)(void* relations, ::Faction* f);
int RelationsSetupPod(::Faction* f)
{
    __try
    {
        if (!Plaus(*(void**)((char*)f + 0x240))) return 0;   // review-p3o H3: the engine's own pass skips a faction without data
        void* rel = *(void**)((char*)f + 0x78);   // Faction::relations
        if (!Plaus(rel)) return 0;
        if (kPfRelSetupPhase1Rva == 0) return 0;
        ((RelSetupPhase1Fn)coop::AddrAbs(kPfRelSetupPhase1Rva))(rel, f);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int ReadRelationPod(::Faction* from, ::Faction* to, float* out)
{
    __try { if (!Plaus(from->relations)) return 0; *out = from->relations->relationTo(to); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
}

namespace {
// stand1: the table's helpers - MAIN THREAD writers; g_siPtr is what another thread compares against.
int FindStandIn(int slot) { for (int i = 0; i < kMaxStandIns; ++i) if (g_si[i].f != 0 && g_si[i].slot == slot) return i; return -1; }
int FindStandInPtr(const ::Faction* f) { if (f == 0) return -1; for (int i = 0; i < kMaxStandIns; ++i) if (g_siPtr[i] == f) return i; return -1; }
int FreeStandIn() { for (int i = 0; i < kMaxStandIns; ++i) if (g_si[i].f == 0) return i; return -1; }
/* T-968: the coop-p<n> records the loaded world carries (any slot), read once per world in PlayerFactionTick's first tick of that
   world, before the engine reads an area. Such a record enters the stand-in table only when its player is resolved
   (ResolveStandIn, OwnerFactionForSlot(...,true)), and IsStandInFaction does not answer for it until then. MAIN THREAD. */
const int kSavedSiCap = kMaxStandIns;
struct SavedSi { int slot; ::Faction* f; };
SavedSi g_savedSi[kSavedSiCap];
int g_savedSiN = 0, g_savedSiOver = 0;
int g_cellsMe = -1;   /* this game's slot at the last refresh: its own coop-p<n> record is left out of the cells */
/* T-968: the foliage stub's cells (policy.cpp PolicyStandInFactions) - every other player's faction on this game: each stand-in in
   the table, an old save's coop-peer, and each saved coop-p<n> record not of this game's slot. MAIN THREAD, at each change
   (RegisterStandIn, the once-per-world lookup, a change of this game's slot, the world's teardown); the stub, on any thread,
   only compares against them. */
void StandInCellsRefresh()
{
    void* facs[kMaxStandIns + 1 + kSavedSiCap];
    int n = 0;
    for (int i = 0; i < kMaxStandIns; ++i) if (g_siPtr[i] != 0) facs[n++] = (void*)g_siPtr[i];
    ::Faction* lp = g_legacyPeer;
    if (lp != 0 && FindStandInPtr(lp) < 0) facs[n++] = (void*)lp;
    const int me = coop::MySlotForWire();
    g_cellsMe = me;
    for (int i = 0; i < g_savedSiN; ++i)
        if (g_savedSi[i].f != 0 && !(me >= 0 && g_savedSi[i].slot == me)) facs[n++] = (void*)g_savedSi[i].f;
    coop::PolicyStandInFactions(facs, n);
}
unsigned int g_siRegistrations = 0;   /* MAIN THREAD: RegisterStandIn's calls that wrote the table (StandInRegistrations) */
int RegisterStandIn(int slot, ::Faction* f, ::GameData* gd, const std::string& name)
{
    int i = FindStandIn(slot); if (i < 0) i = FreeStandIn();
    if (i < 0) { ++g_tableFull; return -1; }
    g_si[i].slot = slot; g_si[i].f = f; g_si[i].gd = gd; g_si[i].name = name; g_si[i].asked = name; g_si[i].placeholder = false;
    g_siPtr[i] = f; g_anyMiss = false;   /* stand1 fold (6c) */
    ++g_siRegistrations;
    StandInCellsRefresh();
    return i;
}
std::string StandInsText()
{
    std::string t; int n = 0;
    for (int i = 0; i < kMaxStandIns; ++i)
        if (g_si[i].f != 0) { t += (n++ ? " " : "") + std::string("p") + S(g_si[i].slot) + "='" + g_si[i].name + "'@" + S((const void*)g_si[i].f); }
    return n ? "[" + t + "]" : std::string("none");
}
/* a stand-in's name when another faction may carry the one wanted (coopslot::StandInClashName; NameTaken judges current names) -
   create and rename alike.
   The world keeps faction names unique (T-368), so " (peer)" shows only where this game's records still disagree with the world: a
   world whose names clashed before the rule (until the later player's next load renames it), a stand-in this save carries under a name
   the world has since given another player (a deleted profile's, or a rename made while this game was away), or a player faction named
   like one of Kenshi's own factions. */
std::string ClashFreeName(const std::string& want, int slot, ::Faction* except)
{
    const bool wt = NameTaken(want, except);
    const bool pt = wt && NameTaken(want + " (peer)", except);
    return coopslot::StandInClashName(want, slot, wt, pt);
}
// F471: the record first, then the faction object from it - never findOrAddFaction(id, name).
// stand1: one per SLOT - record id coop-p<slot> (docs/design-profiles1.md s2 Required 1), through the same setupPhase1 path.
::Faction* CreatePeer(int slot, const std::string& wanted)
{
    std::string name(wanted);
    const std::string id = coopslot::StandInId(slot);
    if (FindStandIn(slot) < 0 && FreeStandIn() < 0) { ++g_tableFull; ErrorLog("[PF] stand-in for slot " + S(slot) + " refused: the table of " + S(kMaxStandIns) + " stand-ins is full"); return 0; }
    ::Faction* existing = coop::GameWorldPtr()->factionDirectory->findFactionById(id);
    ::GameData* gd = 0;
    if (PlausibleObject(existing))
    {
        void* d = 0; ReadFactionDataPod(existing, &d); gd = (::GameData*)d;
        DebugLog("[PF] peer faction already in the manager: id='" + id + "' (" + S((const void*)existing) + ", record " + S((const void*)gd) + ") - reused");
        const int idx = RegisterStandIn(slot, existing, gd, existing->getName());
        if (idx < 0) return 0;
        coop::TagsCaptionsDirty();   /* tags1 */
        coop::TeamTabNameDirty();    /* the founder's name as this game shows it may be this faction's now */
        coop::PolicyNotePeerFaction((void*)existing);   /* E36 / decision 40: the REUSE branch reaches a live stand-in too (P028 probe) */
        const int rs = RelationsSetupPod(existing);   // review-p3o M1: the reuse branch needs the relations setup too (idempotent: phase1 re-sets the same fields)
        DebugLog(std::string("[PF] relations setup on the reused peer faction: ") + (rs == 1 ? "phase1 ok" : rs == 0 ? "skipped" : "FAULTED"));
        if (g_si[idx].name != name) RenamePeer(idx, name);
        coop::StoreApplyBlockToNewFaction(existing);   /* its squads are numbered in this game's block */
        return existing;
    }
    name = ClashFreeName(name, slot, 0);   // review-p3-factions: never create a record under an existing faction name   /* stand1: two stand-ins may carry the same player name - " (peer)", then " (p<slot>)"; the rename uses the same rule */
    gd = coop::GameWorldPtr()->gamedata.newRecord(FACTION, id, name);
    if (!PlausibleObject(gd)) { ++g_createFailed; ErrorLog("[PF] newRecord(FACTION, '" + id + "', '" + name + "') returned " + S((const void*)gd)); return 0; }
    ::Faction* f = coop::GameWorldPtr()->factionDirectory->findOrAddFaction(gd);
    if (!PlausibleObject(f)) { ++g_createFailed; ErrorLog("[PF] findOrAddFaction(record " + S((const void*)gd) + ") returned " + S((const void*)f)); return 0; }
    void* d = 0; ReadFactionDataPod(f, &d);
    // H040 (T173/F485): a faction made at runtime never gets FactionDirectory::setupAndLinkAllFactions' per-faction pass, so its
    // FactionRelations has no owner (+8), no default relation (+0x60) and no self entry - the engine's event-driven relation
    // change then reads this->me+0x1D0 through NULL. FactionRelations::setupPhase1(this, Faction*) 0x6B3C30 (Read) sets all three.
    const int rs = RelationsSetupPod(f);
    RegisterStandIn(slot, f, gd, name); ++g_created;
    coop::TagsCaptionsDirty();   /* tags1 */
    coop::TeamTabNameDirty();    /* the founder's name as this game shows it may be this faction's now */
    coop::PolicyNotePeerFaction((void*)f);   /* E36 / decision 40: PROBE P028 - is the stand-in a player faction? `locked` mode rests on the answer being no */
    ::Faction* mine = LocalPlayerFactionImpl();
    float rel = 0.0f; g_relationRead = (mine != 0) ? ReadRelationPod(mine, f, &rel) : 0; g_relationAtCreate = rel;
    DebugLog("[PF] peer faction created: id='" + id + "' slot=" + S(slot) + " name='" + name + "' " + S((const void*)f) + " record " + S((const void*)gd)
             + " (faction data field " + S(d) + (d == (void*)gd ? " = the record" : " != the record!") + ") getName='" + f->getName() + "' isPlayer=" + S(IsPlayerPod(f))
             + " relation(mine->peer)=" + (g_relationRead == 1 ? S(rel) : std::string("unread")) + " (enemy<=-30, ally>=50)"
             + " relations setup: " + (rs == 1 ? "phase1 ok" : rs == 0 ? "NO relations object" : "phase1 FAULTED"));
    coop::StoreApplyBlockToNewFaction(f);   /* a new faction's counter starts at 0: its squads are numbered in this game's block */
    return f;
}
/* The faction record that holds `name` here, `except` (and its record) never counting: a live faction carrying the name now (its
   record), else the record Kenshi's record index names while it and its live faction still carry the name (coopslot::FactionNameHeld -
   the index keeps every old name, and the FACTION tab renames a faction without its record). The live factions are the faction
   directory's array, compared by current name as FactionDirectory::findFactionByName compares. 0 = no faction holds it; *held says
   whether one does (a live holder whose record is unreadable still holds the name). MAIN THREAD. */
::GameData* NameHolder(const std::string& name, ::Faction* except, bool* held)
{
    *held = false;
    if (!Plaus(coop::GameWorldPtr()) || !Plaus(coop::GameWorldPtr()->factionDirectory)) return 0;
    void* ex = 0; if (except != 0) ReadFactionDataPod(except, &ex);
    ::GameData* gd = coop::GameWorldPtr()->gamedata.findRecordByName(name, FACTION);
    const bool indexHit = PlausibleObject(gd) && (void*)gd != ex;
    bool liveHit = false, indexHasLive = false;
    ::GameData* liveRec = 0;
    std::string indexLiveName;
    void** arr = 0; unsigned n = 0;
    if (ReadFactionArrayPod(&arr, &n) == 1 && Plaus(arr) && n <= 4096)
        for (unsigned i = 0; i < n; ++i)
        {
            ::Faction* f = (::Faction*)arr[i];
            if (f == 0 || f == except || !PlausibleObject(f)) continue;
            void* d = 0; ReadFactionDataPod(f, &d);
            if (d != 0 && d == ex) continue;
            const std::string& fn = f->getName();
            if (indexHit && d == (void*)gd) { indexHasLive = true; indexLiveName = fn; }
            if (!liveHit && fn == name) { liveHit = true; liveRec = PlausibleObject(d) ? (::GameData*)d : 0; }
        }
    *held = coopslot::FactionNameHeld(name, liveHit, indexHit, indexHit ? gd->name : std::string(), indexHasLive, indexLiveName);
    if (!*held) return 0;
    return liveHit ? liveRec : gd;
}
bool NameTaken(const std::string& name, ::Faction* except)
{
    bool held = false;
    NameHolder(name, except, &held);
    return held;
}
/* one stand-in takes the name wanted, or its clash name; true = its name changed */
bool RenamePeerOnce(int idx, const std::string& want)
{
    if (idx < 0 || idx >= kMaxStandIns || g_si[idx].f == 0) return false;
    StandIn& s = g_si[idx];
    s.asked = want;   /* ResolveStandIn asks again only when the wanted name changes */
    /* a name another faction record carries is resolved by the create path's rule, never refused: two players may pick one name, and
       a placeholder stand-in must still take its player's name */
    const std::string name = ClashFreeName(want, s.slot, s.f);
    if (name == s.name) return false;
    const std::string before = s.name;
    s.f->setName(name);
    if (PlausibleObject(s.gd)) coop::GameWorldPtr()->gamedata.renameRecord(s.gd, name);
    s.name = name; ++g_renamed; if (name != want) ++g_clashRenamed;
    coop::TagsCaptionsDirty();   /* the name tags show this faction name */
    coop::TeamTabNameDirty();    /* a founder's name is a team's shown name: the FACTION tab's box is looked at again */
    DebugLog("[PF] peer faction renamed (slot " + S(s.slot) + ") '" + before + "' -> '" + name + "'"
             + (name != want ? " ('" + want + "' is another faction's name here)" : std::string()) + " (getName now '" + s.f->getName() + "')");
    return true;
}
/* every stand-in under a clash name asks for its player's name again (a faction name changed here, so it may be free now); a stand-in
   taking its name back frees its clash name for another, so the pass repeats until no name changes (bounded by the table's size).
   MAIN THREAD. */
void AskClashNamesAgain()
{
    for (int pass = 0; pass <= kMaxStandIns; ++pass)
    {
        bool changed = false;
        for (int i = 0; i < kMaxStandIns; ++i)
        {
            if (g_si[i].f == 0 || !coopslot::StandInAsksAgain(g_si[i].name, g_si[i].asked)) continue;
            const std::string want(g_si[i].asked);
            if (RenamePeerOnce(i, want)) changed = true;
        }
        if (!changed) return;
    }
}
/* a stand-in takes the name wanted (or its clash name); a name it leaves may be the one another stand-in is waiting for */
void RenamePeer(int idx, const std::string& want)
{
    if (RenamePeerOnce(idx, want)) AskClashNamesAgain();
}
// Named after that player's own faction; if that collides with OUR player faction's name (both "Nameless" by default) it is
// suffixed - name lookups elsewhere in this plugin must never land on the wrong player. The name is re-applied on every
// resolve, so a player renaming their faction mid-session is followed (the relations snapshot sent on a rename carries it too).
/* T-368: THE NAME WRITE THE FACTION TAB MAKES (decomp_491940: PlayerInterface+8 and the player faction's own name, Faction+0x1A8), plus
   the faction's record name (renameRecord - the record index). PlayerInterface+8 is a std::string the tab compares a typed name with and
   puts back after a refusal; it is written only while it mirrors the faction's name. MAIN THREAD. */
static unsigned long long kPfPlayerIfaceRva = 0; static coop::AddrReg kPfPlayerIfaceRva_reg("PlayerInterfaceGlobal", &kPfPlayerIfaceRva);   /* Steam_1.0.65 0x2133630 (var): PlayerInterface* */
int PlayerIfaceNamePod(std::string** out)
{
    const unsigned long long g = coop::AddrAbs(kPfPlayerIfaceRva);
    if (g == 0) return 0;
    __try
    {
        char* pi = *(char**)g;
        if (!Plaus(pi)) return 0;
        const size_t len = *(const size_t*)(pi + 0x18), res = *(const size_t*)(pi + 0x20);
        if (len > res || res > 0x10000) return 0;
        *out = (std::string*)(pi + 8);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
void WriteMyFactionName(::Faction* mine, const std::string& name)
{
    const std::string before = mine->getName();
    std::string* pin = 0;
    const int pr = PlayerIfaceNamePod(&pin);
    const bool mirror = pr == 1 && pin != 0 && *pin == before;
    mine->setName(name);
    void* d = 0; ReadFactionDataPod(mine, &d);
    if (PlausibleObject(d)) coop::GameWorldPtr()->gamedata.renameRecord((::GameData*)d, name);
    if (mirror) pin->assign(name);
    else DebugLog("[PF] PlayerInterface's copy of the faction name was not written (" + std::string(pr != 1 ? "unreadable" : "it does not read '" + before + "'") + ")");
    AskClashNamesAgain();   /* the name my faction left may be the one a stand-in is waiting for */
}
/* The FACTION tab renames my faction (Faction+0x1A8) but not its record (decomp_491940): the record takes the faction's name, so a record
   and its faction carry one name. MAIN THREAD. */
void MyRecordFollowsName(::Faction* mine, const std::string& now)
{
    void* d = 0; ReadFactionDataPod(mine, &d);
    if (!PlausibleObject(d)) return;
    ::GameData* gd = (::GameData*)d;
    if (gd->name == now) return;
    const std::string was = gd->name;
    coop::GameWorldPtr()->gamedata.renameRecord(gd, now);
    DebugLog("[PF] my faction's record follows its name: '" + was + "' -> '" + gd->name + "'");
}
::Faction* ResolveStandIn(int slot, const std::string& raw)
{
    std::string name(raw);
    if (name.empty()) name = "Player 2";
    ::Faction* mine = LocalPlayerFactionImpl();
    if (mine != 0 && name == mine->getName()) name += " (2)";
    const int i = FindStandIn(slot);
    if (i >= 0 && PlausibleObject(g_si[i].f))
    {
        if (g_si[i].placeholder)
        {
            if (raw.empty()) return g_si[i].f;   /* no name from that player yet: the placeholder name stays */
            g_si[i].placeholder = false; ++g_placeholderNamed;
            DebugLog("[PF] stand-in " + coopslot::StandInId(slot) + " was made before its player was seen here; it takes that player's name '" + name + "' now");
        }
        if (name != g_si[i].asked) RenamePeer(i, name);
        return g_si[i].f;
    }
    return CreatePeer(slot, name);
}
void NoteLinkPeerSlot(int slot)
{
    if (slot == g_linkPeerSlot) return;
    DebugLog("[PF] the other game on the session link speaks for slot " + S(slot) + (g_linkPeerSlot >= 0 ? " (was " + S(g_linkPeerSlot) + ")" : std::string())
             + " - its stand-in is " + coopslot::StandInId(slot));
    g_linkPeerSlot = slot; g_anyMiss = false;   /* stand1 fold (6c) */
}
}

namespace coop {

bool IsPlayerFaction(::Faction* f) { return Plaus(f) && IsPlayerPod(f) == 1; }
bool IsPeerFaction(::Faction* f) { return FindStandInPtr(f) >= 0; }   /* stand1: ANY player's stand-in (coop-p<n>) created or reused here - pointer compares only, any thread */
bool IsStandInFaction(::Faction* f) { return f != 0 && (FindStandInPtr(f) >= 0 || f == g_legacyPeer); }   /* stand1 fold (review-stand1 2b): an old save's coop-peer too */
void NoteHeldForSlot() { ::InterlockedIncrement(&g_slotHeld); }   /* stand1 fold (1d) */
int StandInSlotOf(::Faction* f) { const int i = FindStandInPtr(f); return i >= 0 ? g_si[i].slot : -1; }
int StandInAnyAnyThread() { for (int i = 0; i < kMaxStandIns; ++i) if (g_siPtr[i] != 0) return 1; return 0; }   /* P26s6 fold 1: ANY THREAD - FindStandInPtr's own reads; S6-2 skips its retry while no stand-in exists */
/* inv4 fold (review-inv4): ANY THREAD, POD. The slot a faction's RECORD id names ("coop-p<n>"), whether or not the stand-in table
   has it yet (the table is empty after a world load, ResetPlayerFactionState). -2 = "coop-peer" (protocol 67), -1 = any other
   id, -3 = the record id cannot be read. */
int StandInRecordSlot(::Faction* f)
{
    if (!Plaus(f)) return -3;
    char id[64]; id[0] = 0;
    if (ReadSidPod(f, id, 64) == 0) return -3;
    const std::string s(id);
    if (s == coopslot::kLegacyPeerId) return -2;
    const std::string pre(coopslot::kStandInPrefix);
    if (s.size() <= pre.size() || s.compare(0, pre.size(), pre) != 0) return -1;
    int n = 0;
    for (size_t i = pre.size(); i < s.size(); ++i)
    {
        if (s[i] < '0' || s[i] > '9') return -1;
        n = n * 10 + (s[i] - '0');
        if (n > coopslot::kSlotMax) return -1;
    }
    return n;
}
int MySlotForWire() { const int s = coop::StoreMySlot(); return s >= 0 ? s : coop::StoreLastKnownSlot(); }
int LinkPeerSlot() { return g_linkPeerSlot; }
void NoteLinkPeerSlotAnnounced(int slot) { NoteLinkPeerSlot(slot); }   /* M5b: MSG_PEER_SLOT */
/* M5b fold 1 (review 2026-09-30 item 3): the link-down EDGE forgets the other game's slot. The tick below compared SessionLinked()
   tick to tick, which cannot see a drop and a re-connect drained in one Poll (the transport reads UP on both ticks). */
void PlayerFactionOnLinkDown()
{
    if (g_linkPeerSlot < 0) return;
    DebugLog("[PF] link down - forgetting the other game's slot " + S(g_linkPeerSlot));
    g_linkPeerSlot = -1; g_anyMiss = false;
}
int WireSenderSlot() { return g_wireRelayedSlot >= 0 ? g_wireRelayedSlot : g_linkPeerSlot; }   /* M5b */
void SetWireRelayedSender(int slot) { g_wireRelayedSlot = slot; }
::Faction* StandInForSlot(int slot) { const int i = FindStandIn(slot); return (i >= 0 && PlausibleObject(g_si[i].f)) ? g_si[i].f : 0; }
unsigned int StandInRegistrations() { return g_siRegistrations; }
int StandInList(int* slots, ::Faction** out, int cap)   /* T-356: crime's sight cells - one per other player's faction */
{
    int n = 0;
    for (int i = 0; i < kMaxStandIns && n < cap; ++i)
        if (g_si[i].f != 0 && PlausibleObject(g_si[i].f)) { slots[n] = g_si[i].slot; out[n] = g_si[i].f; ++n; }
    return n;
}
bool LegacyPeerFactionExists()
{
    if (!Plaus(coop::GameWorldPtr()) || !Plaus(coop::GameWorldPtr()->factionDirectory)) return false;
    return PlausibleObject(coop::GameWorldPtr()->factionDirectory->findFactionById(std::string(coopslot::kLegacyPeerId)));
}
::Faction* LegacyPeerFaction()
{
    if (!Plaus(coop::GameWorldPtr()) || !Plaus(coop::GameWorldPtr()->factionDirectory)) return 0;
    ::Faction* const f = coop::GameWorldPtr()->factionDirectory->findFactionById(std::string(coopslot::kLegacyPeerId));
    return PlausibleObject(f) ? f : 0;
}
bool StandInExistsForSlot(int slot)
{
    if (slot < 0) return false;
    if (StandInForSlot(slot) != 0) return true;
    if (!Plaus(coop::GameWorldPtr()) || !Plaus(coop::GameWorldPtr()->factionDirectory)) return false;
    return PlausibleObject(coop::GameWorldPtr()->factionDirectory->findFactionById(coopslot::StandInId(slot)));
}
/* MAIN THREAD, engine writes allowed (store.cpp AreaWriterStandInsTick, at the head of the drain): a stand-in for player `slot`
   before that player has been seen here, so an area record that player wrote can be loaded with its owners translated. Made by
   CreatePeer, the path every stand-in takes (record first, then the faction, then its relations setup), under the placeholder
   name "Player <slot>"; ResolveStandIn finds it when that player's characters or names arrive and renames it - never a second
   one. 1 made; 0 one exists already (in the table, or a coop-p<slot> record the loaded world carries, which the area swap accepts
   and CreatePeer reuses later); -1 not made (*detail says why). */
static int MakePlaceholderStandIn(int slot, std::string* detail);   /* below: the one placeholder road, after each caller's own gate */
int MakeAreaWriterStandIn(int slot, std::string* detail)
{
    const int me = MySlotForWire();
    if (slot < 0 || slot > coopslot::kSlotMax || me < 0 || slot == me) { if (detail) *detail = "not another player's number (mine " + S(me) + ")"; return -1; }
    return MakePlaceholderStandIn(slot, detail);
}
static int MakePlaceholderStandIn(int slot, std::string* detail)
{
    if (!Plaus(coop::GameWorldPtr()) || !Plaus(coop::GameWorldPtr()->factionDirectory)) { if (detail) *detail = "no faction manager"; return -1; }
    if (StandInExistsForSlot(slot)) return 0;
    std::string name = coopslot::PlaceholderName(slot);
    ::Faction* mine = LocalPlayerFactionImpl();
    if (mine != 0 && name == mine->getName()) name += " (2)";   /* never my own faction's name */
    ::Faction* f = CreatePeer(slot, name);
    const int i = FindStandIn(slot);
    if (f == 0 || i < 0) { if (detail) *detail = "CreatePeer made none - the [PF] line above says why"; return -1; }
    g_si[i].placeholder = true; ++g_placeholderMade;
    if (detail) *detail = "'" + g_si[i].name + "' " + S((const void*)f);
    return 1;
}
int MakeLoadStandIn(int slot, std::string* detail)   /* playerfaction.h: the town records' road (build.cpp BdLoadTownsBefore) */
{
    if (slot < 0 || slot > coopslot::kSlotMax) { if (detail) *detail = "not a player's number"; return -1; }
    return MakePlaceholderStandIn(slot, detail);
}
/* T-1477 design A1 (F2019 / F2020; pure half src/common/loadraidstandin.h). The war manager's load 0x9C8EF0 (Read,
   decomp_9c8ef0:151-157) reads each running raid's target as the saved id "enemy c<i>" and looks it up with 0x2E79E0, which gives
   0 for an id not in the directory - a stand-in this mod makes only after the load - and the raid keeps the null until its
   retarget dereferences it (run T3028). Hooked on entry: every "enemy c<i>" the save record holds that names a missing stand-in
   id gets its placeholder through the one placeholder road (MakePlaceholderStandIn - MakeAreaWriterStandIn's road without its
   'this game's number known / another player' gate, which a load after a restart cannot pass: the world server has not
   answered yet), so the engine's own lookup finds it; the player's arrival later takes CreatePeer's reuse branch and renames it.
   Any other missing name is left exactly as today. */
typedef void (*PfWarMgrLoadFn)(void* warManager, void* save, void* a3, void* a4);
typedef void* (*PfSdataIndexFn)(void* stringFields, const std::string* key);
static unsigned long long kPfWarMgrLoadRva = 0; static coop::AddrReg kPfWarMgrLoadRva_reg("FactionWarMgrLoad", &kPfWarMgrLoadRva);   /* Steam_1.0.65 0x9C8EF0, Steam_1.0.68 0x9C9DC0 (hooked); optional:loadraid - not found, only this repair is off */
static unsigned long long kPfSdataIndexRva = 0; static coop::AddrReg kPfSdataIndexRva_reg("StringFieldIndex", &kPfSdataIndexRva);   /* Steam_1.0.65 0x6D150: the engine's own field read (value std::string at node+0x28) */
static PfWarMgrLoadFn orig_pfWarMgrLoad = 0;
static long long g_lrMade = 0, g_lrFailed = 0, g_lrFaults = 0, g_lrOffMain = 0;
/* the save record's "enemy c<i>" keys (loadraidstandin.h EnemyKeysOfMap), read only. ANY THREAD; *faults counts a fault (nothing kept then). */
static int LrEnemyKeysPod(void* save, char (*keys)[16], int cap, int* faults)
{
    __try { return loadraid::EnemyKeysOfMap((const char*)save + 0x138, keys, cap); }   /* the walk: loadraidstandin.h (read only) */
    __except (EXCEPTION_EXECUTE_HANDLER) { ++*faults; return 0; }
}
/* the id a key holds, through the engine's own field read (the key exists - just walked - so nothing is added). 1 read; 0 none or
   too long; -1 no row or a fault. ANY THREAD. */
static int LrSavedIdPod(void* save, const std::string* key, char* out, int cap)
{
    out[0] = 0;
    if (kPfSdataIndexRva == 0) return -1;
    __try
    {
        const char* node = (const char*)((PfSdataIndexFn)(uintptr_t)coop::AddrAbs(kPfSdataIndexRva))((char*)save + 0x138, key);
        if (node == 0) return 0;
        const char* v = node + 0x28;
        const size_t size = *(const size_t*)(v + 0x10), res = *(const size_t*)(v + 0x18);
        if (size >= (size_t)cap) return 0;
        const char* t = res >= 16 ? *(const char* const*)v : v;
        if (t == 0) return 0;
        std::memcpy(out, t, size); out[size] = 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return -1; }
}
static void LoadRaidStandIns(void* save)
{
    if (save == 0) return;
    char keys[loadraid::kMaxNames][16]; int faults = 0;
    const int nk = LrEnemyKeysPod(save, keys, loadraid::kMaxNames, &faults);
    if (faults != 0) { if (const int sw_qd = (++g_lrFaults, QuietLogDecide(&s_rlLrFaults, "[PF] saved raids at", 0, 0))) RateLogErr(sw_qd, "[PF] saved raids at load: the war manager's save record was unreadable - no stand-in made (as before)"); return; }
    if (nk == 0 || !Plaus(coop::GameWorldPtr()) || !Plaus(coop::GameWorldPtr()->factionDirectory)) return;
    const int me = MySlotForWire();
    const unsigned long mt = coop::StoreMainThreadId();
    const bool onMain = mt != 0 && ::GetCurrentThreadId() == mt;   /* store.h: 0 (not known yet) is read as not the main thread */
    const char* const th = mt == 0 ? "unknown" : (onMain ? "main" : "OTHER");
    int done[loadraid::kMaxNames]; int nd = 0;
    for (int i = 0; i < nk; ++i)
    {
        const std::string key(keys[i]);
        char buf[96];
        if (LrSavedIdPod(save, &key, buf, (int)sizeof(buf)) != 1 || buf[0] == 0) continue;
        const std::string sid(buf);
        if (coopslot::StandInSlotOfId(sid) < 0) continue;   /* not a stand-in id: no lookup here, the engine's own as today */
        int slot = -1;
        const int v = loadraid::Judge(sid, PlausibleObject(coop::GameWorldPtr()->factionDirectory->findFactionById(sid)), me, &slot);
        if (v == loadraid::kOwnSlot) { DebugLog("[PF] a saved raid names this game's own number: id=" + sid + " key '" + key + "' - no stand-in made (as before)"); continue; }
        if (v != loadraid::kMake || loadraid::AddUniqueSlot(done, &nd, loadraid::kMaxNames, slot) == 0) continue;
        if (!onMain) { ++g_lrOffMain; ErrorLog("[PF] stand-in NOT made at load for a saved raid: id=" + sid + " slot=" + S(slot) + " - the load runs off the main thread (thread " + th + "), and a stand-in is made on the main thread only - its target stays empty, as before"); continue; }
        std::string detail;
        const int r = MakePlaceholderStandIn(slot, &detail);
        if (r == 1) { ++g_lrMade; DebugLog("[PF] stand-in made at load for a saved raid: id=" + sid + " slot=" + S(slot) + " " + detail + " (key '" + key + "', mySlot " + S(me) + ", role " + ConfigRoleName() + ", thread " + th + ") - the game's own lookup finds it; the player's arrival reuses it"); }
        else { ++g_lrFailed; ErrorLog("[PF] stand-in NOT made at load for a saved raid: id=" + sid + " slot=" + S(slot) + " (" + (r == 0 ? std::string("one is in the table already") : detail) + ", thread " + th + ") - its target stays empty, as before"); }
    }
}
static void detour_pfWarMgrLoad(void* warManager, void* save, void* a3, void* a4)
{
    LoadRaidStandIns(save);   /* before the engine's own "enemy c<i>" lookups */
    orig_pfWarMgrLoad(warManager, save, a3, a4);
}
void InstallLoadRaidStandInHook()
{
    const unsigned long long fn = coop::AddrAbs(kPfWarMgrLoadRva);
    if (fn == 0 || kPfSdataIndexRva == 0) { ErrorLog("[PF] saved-raid stand-in NOT installed - the address table has no FactionWarMgrLoad / StringFieldIndex row (a saved raid on an offline teammate's base still empties at load)"); return; }
    if (coop::AddHook((void*)fn, (void*)&detour_pfWarMgrLoad, (void**)&orig_pfWarMgrLoad) != coop::SUCCESS) { ErrorLog("[PF] AddHook war manager load FAILED - a saved raid on an offline teammate's base still empties at load"); return; }
    DebugLog("[PF] saved-raid stand-in installed: the war manager's load is hooked - a running raid's missing stand-in target gets its placeholder before the game's lookup");
}/* THE player number -> this game's faction lookup (pure half: coopslot::OwnerSlotOfId / OwnerIdForSlot). MAIN THREAD. My number ->
   my player faction; another -> its stand-in in the table. makePlaceholder (engine writes allowed): a coop-p<slot> record the loaded
   world carries enters the table under its own name, else a placeholder is made through MakeAreaWriterStandIn (the one placeholder
   road) - only on the number THIS link's world server gave, and never in a lone game. 0 = none. */
::Faction* OwnerFactionForSlot(int slot, bool makePlaceholder)
{
    if (slot < 0 || slot > coopslot::kSlotMax) return 0;
    if (!Plaus(coop::GameWorldPtr()) || !Plaus(coop::GameWorldPtr()->factionDirectory)) return 0;
    const int me = MySlotForWire();
    if (me >= 0 && slot == me) return LocalPlayerFactionImpl();
    ::Faction* f = StandInForSlot(slot);
    if (f != 0 || !makePlaceholder) return f;
    if (coop::StoreMySlot() < 0 || RoleIsSingle()) return 0;
    ::Faction* saved = coop::GameWorldPtr()->factionDirectory->findFactionById(coopslot::StandInId(slot));
    if (PlausibleObject(saved))
    {
        const std::string savedName = saved->getName();
        f = CreatePeer(slot, savedName);   /* the reuse branch: the save's coop-p<slot> enters the table under its own name */
        const int i = FindStandIn(slot);
        if (f != 0 && i >= 0 && savedName == coopslot::PlaceholderName(slot)) g_si[i].placeholder = true;   /* a placeholder a save kept */
        return f;
    }
    std::string detail;
    if (MakeAreaWriterStandIn(slot, &detail) < 0) { DebugLog("[PF] no placeholder stand-in for player " + S(slot) + ": " + detail); return 0; }
    return StandInForSlot(slot);
}
int StandInIsPlaceholder(int slot) { const int i = FindStandIn(slot); return i < 0 ? -1 : (g_si[i].placeholder ? 1 : 0); }
::Faction* StandInRecordFaction(int slot)
{
    if (slot < 0 || slot > coopslot::kSlotMax || !Plaus(coop::GameWorldPtr()) || !Plaus(coop::GameWorldPtr()->factionDirectory)) return 0;
    ::Faction* f = coop::GameWorldPtr()->factionDirectory->findFactionById(coopslot::StandInId(slot));
    return PlausibleObject(f) ? f : 0;
}
std::string StandInDisplayName(::Faction* f) { const int i = FindStandInPtr(f); return i >= 0 ? g_si[i].name : std::string(); }
::Faction* LocalPlayerFaction() { return LocalPlayerFactionImpl(); }
/* stand1: "the one other player" - the stand-in of the game on the session link (its slot learned from its wire names); before
   that slot is known, the first stand-in in the table. A caller that knows WHOSE character or building it holds asks that
   object's own faction or StandInForSlot instead. */
::Faction* PeerFaction()
{
    if (g_linkPeerSlot >= 0) return StandInForSlot(g_linkPeerSlot);
    for (int i = 0; i < kMaxStandIns; ++i) if (g_si[i].f != 0 && !g_si[i].placeholder && PlausibleObject(g_si[i].f)) return g_si[i].f;   /* never a placeholder: its player has not been seen, so it is not the game on the link */
    return 0;
}
std::string PeerFactionDisplayName() { return StandInDisplayName(PeerFaction()); }   /* tags1; stand1: the one other game on the link */
/* Z1-b / review-pvp1 4: MAIN THREAD. The one other player's stand-in: created or reused here, else a coop-p<n> (n not mine) the
   loaded world already carries (the manager is asked by id, never by name), else a protocol-67 save's `coop-peer`. */
::Faction* PeerFactionAny()
{
    if (PeerFaction() != 0) return PeerFaction();
    if (!Plaus(coop::GameWorldPtr()) || !Plaus(coop::GameWorldPtr()->factionDirectory)) return 0;
    if (g_anyMiss && g_anyMissLinkGen == StorePeerEpoch()) { ++g_anyMissCached; return 0; }   /* M11 C2: a newcomer's stand-in may exist now */   /* stand1 fold (review-stand1 6c): walked already, nothing there */
    if (g_linkPeerSlot >= 0) { ::Faction* f = coop::GameWorldPtr()->factionDirectory->findFactionById(coopslot::StandInId(g_linkPeerSlot)); if (PlausibleObject(f)) return f; }
    const int me = MySlotForWire();
    void** arr = 0; unsigned n = 0;
    if (ReadFactionArrayPod(&arr, &n) && Plaus(arr) && n <= 4096)
        for (unsigned i = 0; i < n; ++i)
        {
            ::Faction* f = (::Faction*)arr[i]; char sid[64];
            if (!Plaus(f) || ReadSidPod(f, sid, 64) != 1) continue;
            const int s = coopslot::StandInSlotOfId(std::string(sid));
            if (s >= 0 && s != me && PlausibleObject(f)) return f;
        }
    ::Faction* legacy = coop::GameWorldPtr()->factionDirectory->findFactionById(std::string(coopslot::kLegacyPeerId));
    if (PlausibleObject(legacy)) return legacy;
    g_anyMiss = true; g_anyMissLinkGen = StorePeerEpoch();   /* M11 C2 */   /* stand1 fold (6c): not walked again until the world, the link or the table changes */
    return 0;
}

bool PeerFactionExists() { return PeerFactionAny() != 0; }

/* a player's faction: this game's own, a stand-in, or a stand-in's record the save carries (StandInRecordSlot); an unreadable kind or
   record id counts as a player's, so such a faction is named by its name (factionkey.h) */
bool AnyPlayersFaction(::Faction* f) { return IsPlayerPod(f) != 0 || IsStandInFaction(f) || StandInRecordSlot(f) != -1; }

std::string FactionKey(::Faction* f, bool* isCode)
{
    if (isCode) *isCode = false;
    if (!Plaus(f)) return std::string();
    const std::string name = f->getName();
    const bool npc = !AnyPlayersFaction(f);
    char sid[factionkey::kMaxSid + 2]; sid[0] = 0;
    const bool read = npc && ReadSidPod(f, sid, (int)sizeof(sid)) == 1;
    const std::string sidS = read ? std::string(sid) : std::string();
    if (isCode) *isCode = npc && factionkey::SidUsable(sidS);
    return factionkey::KeyOf(npc, sidS, name);
}

/* quiet (T-1008 fold, LOW-2): the same lookup with no counter raised and no line written - a read-only question
   (WireFactionStandIn) does not spend the keyById / keyByName / keyByRecord / keyMissed counts or their 20 lines */
static std::map<std::string, std::string> g_pfKeyLastLine;   /* T-1546 g: faction key -> its last [PF] faction key line (a line only when it changed). MAIN THREAD */
static ::Faction* FindFactionByKeyImpl(const std::string& key, bool quiet)
{
    if (key.empty() || !Plaus(coop::GameWorldPtr()) || !Plaus(coop::GameWorldPtr()->factionDirectory)) return 0;
    if (factionkey::TryAsSid(key))
    {
        ::Faction* f = coop::GameWorldPtr()->factionDirectory->findFactionById(key);
        const bool found = PlausibleObject(f);
        if (factionkey::TakeIdMatch(found, found && AnyPlayersFaction(f)))
        {
            if (quiet) return f;
            ++g_keyById;
            static swlogbudget::Gate s_qKeyById;   /* each faction key's lines: about 5 a minute */
            const std::string t = "[PF] faction key '" + key + "' found by its stringID: '" + f->getName() + "' on this game";
            if (swlogbudget::TextChanged(&g_pfKeyLastLine, key, t))
                SW_RATELOG(s_qKeyById, "[PF] faction key found by its stringID", swlogbudget::KeyOf(key.c_str()), key.c_str(), t);
            return f;
        }
    }
    ::Faction* f = coop::GameWorldPtr()->factionDirectory->findFactionByName(key);
    if (PlausibleObject(f)) { if (!quiet) ++g_keyByName; return f; }
    ::GameData* gd = coop::GameWorldPtr()->gamedata.findRecordByName(key, FACTION);
    if (PlausibleObject(gd) && factionkey::SidUsable(gd->stringID))
    {
        ::Faction* r = coop::GameWorldPtr()->factionDirectory->findFactionById(gd->stringID);
        const bool found = PlausibleObject(r);
        if (factionkey::TakeIdMatch(found, found && AnyPlayersFaction(r)))
        {
            if (quiet) return r;
            ++g_keyByRecord;
            static swlogbudget::Gate s_qKeyByRecord;   /* each faction key's lines: about 5 a minute */
            const std::string t = "[PF] faction key '" + key + "' found by its record's name: '" + gd->stringID + "' '" + r->getName() + "' on this game";
            if (swlogbudget::TextChanged(&g_pfKeyLastLine, key, t))
                SW_RATELOG(s_qKeyByRecord, "[PF] faction key found by its record's name", swlogbudget::KeyOf(key.c_str()), key.c_str(), t);
            return r;
        }
    }
    if (!quiet)
    {
        ++g_keyMissed;
        static swlogbudget::Gate s_qKeyMissed;   /* each faction key's lines: about 5 a minute */
        const std::string t = "[PF] faction key '" + key + "' names no faction on this game, by stringID, by name or by record name";
        if (swlogbudget::TextChanged(&g_pfKeyLastLine, key, t))
            SW_RATELOG(s_qKeyMissed, "[PF] faction key names no faction", swlogbudget::KeyOf(key.c_str()), key.c_str(), t);
    }
    return 0;
}
::Faction* FindFactionByKey(const std::string& key) { return FindFactionByKeyImpl(key, false); }

std::string RekeyFactionKey(const std::string& key)
{
    ::Faction* f = FindFactionByKey(key);
    bool code = false;
    const std::string sid = (PlausibleObject(f) && !AnyPlayersFaction(f)) ? FactionKey(f, &code) : std::string();
    if (!factionkey::Rekey(code, key, sid)) return key;
    ++g_keyRekeyed;
    static swlogbudget::Gate s_qKeyRekeyed;   /* each faction key's lines: about 5 a minute */
    static std::map<std::string, std::string> s_rekeyLastLine;   /* T-1546 g: faction key -> its last re-keyed line (a line only when it changed) */
    const std::string t = "[PF] world-store faction '" + key + "' re-keyed to its game-data code '" + sid + "'";
    if (swlogbudget::TextChanged(&s_rekeyLastLine, key, t))
        SW_RATELOG(s_qKeyRekeyed, "[PF] world-store faction re-keyed", swlogbudget::KeyOf(key.c_str()), key.c_str(), t);
    return sid;
}

std::string WireFactionName(::Faction* f, bool sending)
{
    if (!Plaus(f)) return std::string();
    if (IsPlayerPod(f) == 1) { ++g_wireSent; return coopslot::SlotWire(MySlotForWire(), f->getName()); }   /* stand1: "@slot:<my slot>:<name>" ("@slot:?:<name>" before I have one) */
    const std::string key = FactionKey(f);
    if (sending && factionkey::TryAsSid(key) && !AnyPlayersFaction(f) && key != f->getName())
    {
        ++g_keySidSent;
        static swlogbudget::Gate s_qKeySidSent;   /* each faction key's lines: about 5 a minute */
        SW_RATELOG(s_qKeySidSent, "[PF] SPAWN faction travels as its stringID", swlogbudget::KeyOf(key.c_str()), key.c_str(),
                   "[PF] SPAWN faction '" + f->getName() + "' travels as its stringID '" + key + "'");
    }
    return key;
}

::Faction* ResolveWireFaction(const std::string& wire)
{
    if (wire.empty() || !Plaus(coop::GameWorldPtr()) || !Plaus(coop::GameWorldPtr()->factionDirectory)) { if (!wire.empty()) ++g_mgrMissing; return 0; }
    if (wire.compare(0, 8, kLegacyWirePrefix) == 0) { if (const int sw_qd = (++g_wireLegacy, QuietLogDecide(&s_rlWireLegacy, "[PF] protocol-67 wire name", 0, 0))) RateLogErr(sw_qd, "[PF] protocol-67 wire name '" + wire + "' - not resolved (a 67 game is refused at HELLO; logged 3x)"); return 0; }
    int slot = -1; std::string name;
    if (!coopslot::ParseSlotWire(wire, &slot, &name, 0))
    {
        ::Faction* f = FindFactionByKey(wire);   /* an NPC faction's stringID, or a stand-in's name */
        if (PlausibleObject(f)) ++g_byName; else ++g_byNameMissed;
        return f;
    }
    ++g_wireResolved;
    if (slot < 0)   /* the sender had no slot yet: the only game it can be is the one on this link */
    {
        ++g_wireNoSlot; slot = (g_wireRelayedSlot >= 0) ? g_wireRelayedSlot : g_linkPeerSlot;   /* M5a fold 1: a relayed sender is the notebook's stamp, not the session peer */
        if (slot < 0) { if (const int sw_qd = QuietLogDecide(&s_rlWireNoSlot, "[PF] wire", 0, 0)) RateLogErr(sw_qd, "[PF] wire '" + wire + "' carries no slot and the link peer's slot is not known yet - not resolved (logged 3x)"); return 0; }
    }
    if (slot == MySlotForWire()) { if (const int sw_qd = (++g_wireSelfSlot, QuietLogDecide(&s_rlWireSelfSlot, "[PF] wire", 0, 0))) RateLogErr(sw_qd, "[PF] wire '" + wire + "' names MY OWN slot " + S(slot) + " - refused: two games on one notebook slot? (logged 3x)"); return 0; }
    /* M5b (carried leftover): a name no longer moves LinkPeerSlot - a third player's name on the session road (or a relayed one)
       would re-key the session peer's claims; only the peer's own PEER_SLOT sets it (net/session.cpp OnPeerSlot) */   /* M5a fold 1: only the session road names the session peer - a relayed name is another player's */
    return ResolveStandIn(slot, name);
}

/* T-1008 (owner 1971 road b): is a copy SPAWNed under the wire faction name `wire` made in a stand-in faction - the creation road's own
   choice (spawn.cpp CreateAt: the named faction is ResolveWireFaction(wire); none named, the reference character's, this game's own),
   read without creating anything and without counting or logging: a slot wire is that player's stand-in (ResolveStandIn) when
   ResolveWireFaction would name one - a slot known (the relayed sender's or the link peer's when the wire has none), not mine, and room
   in the stand-in table; any other name is the faction the quiet key lookup finds, a stand-in when the table or its record id says so
   (the table is empty just after a world load); no name, no world, a protocol-67 name or an unresolved name: 0 - every road where
   ResolveWireFaction finds no faction answers 0 (cooplo::WireStandInDecide; T-1008 fold LOW-1 / LOW-2). MAIN THREAD. */
int WireFactionStandIn(const std::string& wire)
{
    const int worldUp = (Plaus(coop::GameWorldPtr()) && Plaus(coop::GameWorldPtr()->factionDirectory)) ? 1 : 0;
    const int legacy = wire.compare(0, 8, kLegacyWirePrefix) == 0 ? 1 : 0;
    int slot = -1; std::string name;
    const int slotWire = (worldUp && !legacy && !wire.empty() && coopslot::ParseSlotWire(wire, &slot, &name, 0)) ? 1 : 0;
    if (slotWire && slot < 0) slot = (g_wireRelayedSlot >= 0) ? g_wireRelayedSlot : g_linkPeerSlot;   /* ResolveWireFaction's no-slot fill */
    const int room = (slotWire && slot >= 0 && (FindStandIn(slot) >= 0 || FreeStandIn() >= 0)) ? 1 : 0;
    int keyStandIn = 0;
    if (worldUp && !legacy && !wire.empty() && !slotWire)
    {
        ::Faction* f = FindFactionByKeyImpl(wire, true);
        if (PlausibleObject(f)) keyStandIn = cooplo::KeepCheckStandIn(IsStandInFaction(f) ? 1 : 0, StandInRecordSlot(f));
    }
    return cooplo::WireStandInDecide(wire.empty() ? 0 : 1, worldUp, legacy, slotWire, slot, MySlotForWire(), room, keyStandIn);
}

/* the 'peerfaction <name>' verb (T159): a stand-in without a peer - the link peer's slot, else the first slot that is not mine */
::Faction* PeerFactionForTest(const std::string& name)
{
    if (!Plaus(coop::GameWorldPtr()) || !Plaus(coop::GameWorldPtr()->factionDirectory)) return 0;
    int s = g_linkPeerSlot;
    if (s < 0) s = (MySlotForWire() == 1) ? 0 : 1;
    return ResolveStandIn(s, name);
}

bool RenameMyFaction(const std::string& name)
{
    ::Faction* mine = LocalPlayerFactionImpl();
    if (mine == 0 || name.empty()) return false;
    if (NameTaken(name, mine)) { ErrorLog("[PF] rename refused: a faction record named '" + name + "' already exists"); return false; }   // review-p3a S7 / p3h H2
    const std::string before = mine->getName();
    WriteMyFactionName(mine, name);   // the tick's name check sends the snapshot (one path for the verb and the game's own UI)
    DebugLog("[PF] my player faction renamed '" + before + "' -> '" + name + "' (getName now '" + mine->getName() + "')");
    ++g_renameVerb;        // review-p3s M1: the verb's renames are counted apart from the game's own
    PlayerFactionTick();   // the same state check the tick runs: sends the snapshot now
    return true;
}

/* names2a (investigations/names2-design.md Q3) + T-368: what this game owes the world about its faction name. The LOAD report (kind 3)
   names the name this world loaded with - owed once per world from the name baseline; a RENAME (kind 5) names the faction's name when
   it is sent - owed after a rename. Both wait while the link is down, and the load report always goes first: the world judges the
   loaded name as a load and a rename made meanwhile as its own request, so a "changed back" names a name this save had. */
bool g_facLoadPending = false, g_facRenamePending = false;
std::string g_facLoadName;
void FactionNameReportsFlush(const std::string& now)
{
    if (g_facLoadPending)
    {
        if (!StoreProfileFactionName(g_facLoadName, "world load", 0)) return;
        g_facLoadPending = false;
    }
    if (g_facRenamePending && StoreProfileFactionName(now, "rename", 1)) g_facRenamePending = false;
}

/* T-368 - THE WORLD'S WORD ON MY FACTION NAME (the FACTION answer, coop::PlayerFactionWorldAnswer): held until this game's player
   faction exists, then applied once by PlayerFactionTick. */
struct WorldFacAnswer { int pending, verdict; unsigned num; std::string asked, name; WorldFacAnswer() : pending(0), verdict(0), num(0) {} };
WorldFacAnswer g_worldFac;
std::string g_worldFacReported;   /* the FACTION answer (verdict, asked, name) last reported back with a load report - reported once only */
long long g_worldFacApplied = 0, g_worldFacDropped = 0, g_worldFacRecordTaken = 0, g_worldFacStandInMoved = 0, g_facBoxShown = 0, g_facBoxFailed = 0;
long long g_facLineShown = 0, g_facLineFailed = 0;   /* T-717: the faction-name message line (case B) */

/* T-368 - THE FACTION TAB (FactionsScreen's name box, 1.0.65 0x491940, F995): on Enter (eventEditSelectAccept) or when the box loses
   focus (0x491D40) it asks FactionDirectory::findFactionByName for the typed name and, when a faction is found, shows Kenshi's own
   "Faction Name" / "This faction name already exists" box and puts the old name back in the box; otherwise it writes the name. While
   that handler runs on this thread, the lookup also answers for a name another profile of this world holds (connected or not - the
   world's TAKEN list): it returns this game's own player faction, which the handler only tests against null. */
static unsigned long long kPfFactionNameEditedRva = 0; static coop::AddrReg kPfFactionNameEditedRva_reg("FactionScreen_nameEdited", &kPfFactionNameEditedRva);   /* Steam_1.0.65 0x491940 */
static unsigned long long kPfFindFactionByNameRva = 0; static coop::AddrReg kPfFindFactionByNameRva_reg("FactionDirectory_findFactionByName", &kPfFindFactionByNameRva);   /* Steam_1.0.65 0x2E7910 */
static unsigned long long kPfGuiMessageBoxRva = 0; static coop::AddrReg kPfGuiMessageBoxRva_reg("GuiMessageBox", &kPfGuiMessageBoxRva);   /* Steam_1.0.65 0x741600: (gui, title, text, buttons 1 = OK, byte 1, 0) */
static unsigned long long kPfForgottenGuiRva = 0; static coop::AddrReg kPfForgottenGuiRva_reg("ForgottenGui", &kPfForgottenGuiRva);   /* Steam_1.0.65 0x2132750: the object itself */
typedef void (*FactionNameEditedFn)(void* screen, void* edit);
typedef ::Faction* (*FindFactionByNameFn)(void* directory, const std::string* name);
typedef void* (*GuiMessageBoxFn)(void* gui, const std::string* title, const std::string* text, unsigned buttons, unsigned char modal, void* callback);
FactionNameEditedFn orig_factionNameEdited = 0;
FindFactionByNameFn orig_findFactionByName = 0;
DWORD g_tabThread = 0;   /* the thread inside the FACTION tab's handler; 0 = none */
long long g_tabCalls = 0, g_tabRefused = 0, g_tabTeamNameLeft = 0, g_tabUnread = 0;
std::string g_tabRefusedName;
::Faction* detour_findFactionByName(void* directory, const std::string* name)
{
    ::Faction* f = orig_findFactionByName(directory, name);
    if (f != 0 || g_tabThread == 0 || name == 0 || g_tabThread != ::GetCurrentThreadId()) return f;
    if (!coop::StoreFactionNameTakenInWorld(*name)) return f;
    ::Faction* mine = LocalPlayerFactionImpl();
    if (mine == 0) return f;
    ++g_tabRefused; g_tabRefusedName = *name;
    return mine;
}
/* g_tabThread names this thread for exactly the handler's span: the guard puts the outer value back however the handler ends, a C++
   exception passing through included. */
struct TabThreadScope
{
    DWORD outer;
    TabThreadScope() : outer(g_tabThread) { g_tabThread = ::GetCurrentThreadId(); }
    ~TabThreadScope() { g_tabThread = outer; }
};
/* the FACTION screen's name box as the screen holds it: screen+0x48, where the builder fills it and the tab's handler reads its text
   (decomp_493550, decomp_491940) */
static void* FactionScreenBoxPod(void* screen)
{
    __try { return *(void* const*)((const char*)screen + 0x48); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void detour_factionNameEdited(void* screen, void* edit)
{
    ++g_tabCalls;
    /* the box the engine's handler reads its text from: this call proves its screen alive, so the box is read and written here
       directly (and kept again for the FACTION tab's keeper) - the decision needs no kept box and no search */
    void* box = Plaus(screen) ? FactionScreenBoxPod(screen) : 0;
    if (!Plaus(box)) box = 0;
    if (box != 0 && coop::UiFactionTabBoxMade(box)) coop::TeamTabNameDirty();   /* a box not kept before: the keeper looks again */
    std::string teamShown;
    if (coop::TeamTabNameHeld(&teamShown))
    {   /* a member: the box shows the team's name, which the engine's handler would take for a rename and refuse as another faction's
           name (or rename this game's own faction, which no player would see). The team's name is the founder's to change: the edit is
           not handed on and the box shows the team's name again, as the engine itself puts a refused name back. */
        const long long held = coop::TeamTabHeldEdit();
        bool kept = box != 0;
        const bool put = box != 0 ? coop::UiEditBoxSetText(box, teamShown) : coop::UiFactionTabCaption(teamShown, &kept);
        coop::TeamTabBoxWrote(teamShown, put, kept);   /* the team name this game wrote: a later leave puts the own name back over it */
        coop::TeamTabNameDirty();
        if (const int sw_qd = QuietLogDecide(&s_rlPlayerfactionL897, "[PF] FACTION tab", 0, 0)) RateLogOut(sw_qd, "[PF] FACTION tab: an edit while a team member - not handed to the engine's rename; the box shows the team's name '" + teamShown
                                 + "' again" + (put ? std::string() : std::string(" at the next look")) + " (heldEdits=" + S(held) + ")");
        return;
    }
    std::string boxNow, ownBack;
    const int read = box != 0 ? coop::UiEditBoxText(box, &boxNow) : coop::UiFactionTabCaptionNow(&boxNow);
    const int act = coop::TeamTabEditAction(read, boxNow, &ownBack);
    if (act == coop::kTeamTabUnread)
    {   /* the box cannot be read and may still show the team name this game wrote: not handed to the engine's rename (the keeper looks again) */
        ++g_tabUnread;
        coop::TeamTabNameDirty();
        if (const int sw_qd = QuietLogDecide(&s_rlTabUnread, "[PF] FACTION tab", 0, 0)) RateLogOut(sw_qd, "[PF] FACTION tab: the box could not be read and may still show the team's name - not handed to the engine's rename (tabUnread=" + S(g_tabUnread) + ")");
        return;
    }
    if (act == coop::kTeamTabTeamNameLeft)
    {   /* no longer a member (a leave, a lost link, a cleared table) and the box still shows the team name this game wrote there: the
           engine's rename would refuse it as another faction's name or write the founder's name into this faction's real name fields.
           The own name is put back and the engine's rename is not run. */
        ++g_tabTeamNameLeft;
        bool kept = box != 0;
        const bool put = !ownBack.empty() && (box != 0 ? coop::UiEditBoxSetText(box, ownBack) : coop::UiFactionTabCaption(ownBack, &kept));
        coop::TeamTabBoxWrote(ownBack, put, kept);   /* only now is no team name of this game's in the box (written into the screen's own box) */
        if (const int sw_qd = QuietLogDecide(&s_rlTabTeamNameLeft, "[PF] FACTION tab", 0, 0)) RateLogOut(sw_qd, "[PF] FACTION tab: the box still showed the team name '" + boxNow + "' this game wrote and the player is not a member now - not handed to the engine's rename; the own name '"
                                             + ownBack + "' is back" + (put ? std::string() : std::string(" at the next look")) + " (teamNameLeft=" + S(g_tabTeamNameLeft) + ")");
        return;
    }
    const long long refusedBefore = g_tabRefused;
    {
        TabThreadScope inHandler;
        orig_factionNameEdited(screen, edit);
    }
    if (g_tabRefused != refusedBefore)
    {
        ::Faction* mine = LocalPlayerFactionImpl();
        DebugLog("[PF] FACTION tab: '" + g_tabRefusedName + "' is another player's faction name in this world - refused with Kenshi's own box; the faction is still '"
                 + (mine != 0 ? mine->getName() : std::string("?")) + "' (tabCalls=" + S(g_tabCalls) + " tabRefused=" + S(g_tabRefused) + ")");
    }
}
/* Kenshi's own message box (the one the FACTION tab shows), with one OK - in its own frame, the strings by pointer (C2712). */
int GuiMessageBoxPod(const std::string* title, const std::string* text)
{
    const unsigned long long fn = coop::AddrAbs(kPfGuiMessageBoxRva), gui = coop::AddrAbs(kPfForgottenGuiRva);
    if (fn == 0 || gui == 0) return 0;
    __try { ((GuiMessageBoxFn)fn)((void*)gui, title, text, 1u, (unsigned char)1, 0); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
void ShowFactionBox(const std::string& text)
{
    const std::string title(coopui::kFactionBoxTitle);
    const int r = GuiMessageBoxPod(&title, &text);
    if (r == 1) { ++g_facBoxShown; DebugLog("[PF] box shown: '" + title + "' / '" + text + "'"); }
    else { ++g_facBoxFailed; ErrorLog("[PF] the '" + title + "' box was NOT shown (" + std::string(r == 0 ? "no GuiMessageBox / ForgottenGui row" : "the engine's box FAULTED") + "): '" + text + "'"); }
}
/* MAIN THREAD: this game's player faction takes the name the world gave it, written as the FACTION tab writes one (WriteMyFactionName),
   without telling the world back (the world's row has it already). */
/* T-368: the world named my faction `name` and a STAND-IN record of this save carries it (coopslot::StandInAsideName) - the stand-in
   takes its aside name, record and faction object alike, so my faction can take the world's name. False = the record is not a
   per-slot stand-in's, or a record still carries the name after the move. MAIN THREAD. */
bool MoveStandInAside(const std::string& name)
{
    bool held = false;
    ::GameData* gd = NameHolder(name, LocalPlayerFactionImpl(), &held);
    if (!PlausibleObject(gd)) return false;
    const std::string sid = gd->stringID;
    std::string aside;
    if (!coopslot::StandInAsideName(sid, name, NameTaken(name + " (peer)", 0), &aside)) return false;
    int idx = -1;
    for (int i = 0; i < kMaxStandIns && idx < 0; ++i) if (g_si[i].f != 0 && g_si[i].gd == gd) idx = i;
    ::Faction* f = idx >= 0 ? g_si[idx].f : coop::GameWorldPtr()->factionDirectory->findFactionById(sid);
    if (PlausibleObject(f)) f->setName(aside);
    coop::GameWorldPtr()->gamedata.renameRecord(gd, aside);
    if (idx >= 0) g_si[idx].name = aside;
    ++g_worldFacStandInMoved;
    coop::TagsCaptionsDirty();
    coop::TeamTabNameDirty();   /* a stand-in renamed: a team's shown name may follow */
    DebugLog("[PF] stand-in record '" + sid + "' carried '" + name + "', the name the world gave my faction - it is '" + aside + "' now"
             + (PlausibleObject(f) ? " (its faction " + S((const void*)f) + " too)" : std::string(" (no live faction for it)")));
    return !NameTaken(name, 0);
}
void ApplyWorldFactionName(::Faction* mine)
{
    const WorldFacAnswer a = g_worldFac;
    g_worldFac = WorldFacAnswer();
    const std::string before = mine->getName();
    const int how = coopprof::FactionApplyDecide(a.verdict, before, a.asked, a.name);
    if (how == coopprof::kFacApplyDrop)
    {
        ++g_worldFacDropped;
        DebugLog("[PF] the world's '" + a.asked + "' -> '" + a.name + "' (" + coopprof::FactionVerdictName(a.verdict) + ") is not applied - my faction is '" + before
                 + "' now, which the world judges on its own");
        return;
    }
    if (how == coopprof::kFacApplyHave)
    {
        coop::StoreProfileFactionSeen(a.num, a.name);   /* the faction carries that name already: the world stops sending this answer */
        DebugLog("[PF] the world's '" + a.asked + "' -> '" + a.name + "' (" + coopprof::FactionVerdictName(a.verdict) + ") is the name my faction has - acknowledged");
        return;
    }
    if (NameTaken(a.name, mine) && !MoveStandInAside(a.name))
    {
        ++g_worldFacRecordTaken;
        const std::string answerKey = std::string(coopprof::FactionVerdictName(a.verdict)) + "\t" + a.asked + "\t" + a.name;
        const int reply = coopprof::FactionReplyDecide(how, true, answerKey == g_worldFacReported);
        if (reply == coopprof::kFacReplyReport)
        {
            g_worldFacReported = answerKey;
            g_facLoadPending = true; g_facLoadName = before;   /* the world's row takes the name my faction kept, judged as a load */
        }
        ErrorLog("[PF] the world named my faction '" + a.name + "' but a faction record in this game already carries that name - my faction stays '" + before
                 + (reply == coopprof::kFacReplyReport ? std::string("' and that name is reported back to the world")
                    : std::string("' (this answer was reported back once already; the world sends it again at this profile's next admission)")));
        return;
    }
    WriteMyFactionName(mine, a.name);
    g_lastSeenName = mine->getName();
    if (g_facLoadPending) g_facLoadName = g_lastSeenName;   /* the world's row has this name now: a load report still owed names it */
    g_facRenamePending = false;
    /* the FACTION tab's name box shows the name the faction has now - the team's while a member, kept as the team name written */
    {
        const std::string shownNow = coop::TeamShownFactionName(coop::StoreMySlot(), a.name);
        bool kept = false;
        const bool put = coop::UiFactionTabCaption(shownNow, &kept);
        coop::TeamTabBoxWrote(shownNow, put, kept);
    }
    coop::TeamTabNameDirty();
    ++g_worldFacApplied;
    coop::StoreProfileFactionSeen(a.num, a.name);   /* applied: the world stops sending this answer again */
    DebugLog("[PF] my player faction renamed by the world '" + before + "' -> '" + a.name + "' (" + coopprof::FactionVerdictName(a.verdict) + "; getName now '" + mine->getName() + "')");
    RelationsSendSnapshot();          /* the other games learn the name now */
    coop::TagsCaptionsDirty();
    if (how == coopprof::kFacApplyBackBox) ShowFactionBox(coopui::FactionBackText(a.asked, a.name));
    else if (how == coopprof::kFacApplyMovedLine)
    {   /* T-717 case B (owner 677 A): Kenshi's message line, not a box (cases A and D apply silently); '#' doubled, as every caption -
           a faction name is never read as a colour code (review LOW 2) */
        const std::string line = coopui::FactionMovedLineText(a.asked, a.name);
        const int r = coop::StoreShowPlayerLine(playerstab::EscapeHash(line));
        if (r == 1) { ++g_facLineShown; DebugLog("[PF] message line shown: '" + line + "'"); }
        else { ++g_facLineFailed; ErrorLog("[PF] the faction-name message line was NOT shown (" + std::string(r == 0 ? "no message system" : "the engine's message call FAULTED") + "): '" + line + "'"); }
    }
}

// review-p3r H1: Faction::setName 0x385670 has NO call sites in the engine's .text (inlined everywhere; T176 saw only the plugin's
// own calls), so a hook cannot see an in-game rename. The rename is a state change: the tick compares my player faction's live
// name with the last one seen and sends the standings snapshot on a change (the snapshot carries "@player:<new name>").

void PlayerFactionTick()
{
    /* stand1 fold (review-stand1 6b): the link dropped (the other player left) - its slot is forgotten; the next game to connect announces its own.
       M5b fold 1 (item 3): the forget is done on the link-down edge now (PlayerFactionOnLinkDown). This check is KEPT as a harmless
       backstop: after the edge has run g_linkPeerSlot is -1 and it does nothing. */
    const bool linkedNow = net::SessionLinked();
    if (g_tickLinked && !linkedNow && g_linkPeerSlot >= 0) { DebugLog("[PF] link down - forgetting the other game's slot " + S(g_linkPeerSlot)); g_linkPeerSlot = -1; g_anyMiss = false; }
    g_tickLinked = linkedNow;
    /* stand1 fold (review-stand1 1d): sends held while this game had no slot (SPAWN faction names, relation pairs) are released - my
       characters re-announced and my standings re-sent - the first tick it has one */
    const LONG held = g_slotHeld;
    if (held != g_slotHeldSeen)
    {
        if (MySlotForWire() < 0)
        {
            if (!g_slotWaitSaid) { g_slotWaitSaid = true; DebugLog("[PF] waiting for this game's player number before sharing characters (held so far " + S((long)held) + ")"); }
        }
        else
        {
            ++g_slotReleases; g_slotHeldSeen = held; g_slotWaitSaid = false;
            DebugLog("[PF] this game's player number is " + S(MySlotForWire()) + " - releasing " + S((long)held) + " held sends: re-announcing my characters and my standings");
            if (net::SessionLinked() || coop::StoreLiveReady()) { WorldSyncReannounceAll(); RelationsSendSnapshot(); }   /* on either road: the world server's (every game's road) or the old link */
        }
    }
    ::Faction* mine = LocalPlayerFactionImpl();
    if (!Plaus(mine)) { ++g_nameTickNoFaction; return; }   // no world (a load in progress): the baseline is reset by the teardown, not here
    if (!g_legacyLooked && Plaus(coop::GameWorldPtr()) && Plaus(coop::GameWorldPtr()->factionDirectory))   /* stand1 fold (2b): once per world, on the main thread */
    {
        g_legacyLooked = true;
        ::Faction* lf = coop::GameWorldPtr()->factionDirectory->findFactionById(std::string(coopslot::kLegacyPeerId));
        g_legacyPeer = PlausibleObject(lf) ? lf : 0;
        if (g_legacyPeer != 0) DebugLog("[PF] this world carries a protocol-67 coop-peer faction " + S((const void*)lf) + " - dormant; its buildings still count as another player's");
        /* T-968: every coop-p<n> record the loaded world carries (the faction list read by id, as PeerFactionAny does) goes in the
           foliage cells now, in the world's first main-loop tick and before the engine reads an area, so a copy town saved under
           its stand-in keeps the avoid-towns world objects its owner's game keeps at the load */
        g_savedSiN = 0; g_savedSiOver = 0;
        void** arr = 0; unsigned na = 0;
        if (ReadFactionArrayPod(&arr, &na) && Plaus(arr) && na <= 4096)
            for (unsigned i = 0; i < na; ++i)
            {
                ::Faction* f = (::Faction*)arr[i]; char sid[64];
                if (!Plaus(f) || ReadSidPod(f, sid, 64) != 1) continue;
                const int s = coopslot::StandInSlotOfId(std::string(sid));
                if (s < 0 || !PlausibleObject(f)) continue;
                if (g_savedSiN < kSavedSiCap) { g_savedSi[g_savedSiN].slot = s; g_savedSi[g_savedSiN].f = f; ++g_savedSiN; }
                else ++g_savedSiOver;
            }
        if (g_savedSiN > 0 || g_savedSiOver > 0)
            DebugLog("[PF] this world carries " + S(g_savedSiN + g_savedSiOver) + " saved stand-in faction record(s) (coop-p<n>) - the foliage cells hold every one not of this game's slot ("
                     + S(MySlotForWire()) + ") from now on" + (g_savedSiOver > 0 ? ", " + S(g_savedSiOver) + " past the list's " + S(kSavedSiCap) + " left out" : std::string()));
        StandInCellsRefresh();
    }
    if (MySlotForWire() != g_cellsMe) StandInCellsRefresh();   /* T-968: this game's slot changed - its own saved record leaves the foliage cells */
    const std::string& now = mine->getName();
    // review-p3s M3: keyed on the faction OBJECT too - a different Faction* is a new baseline (a reload), not a rename
    if (mine != g_lastSeenFaction || !g_nameBaselined)   // review-s6 M4: an empty name must not re-arm the edge every frame
    {
        const bool rebuilt = (g_lastSeenFaction != 0 || g_worldWasTornDown);   // a NEW faction object after one was seen (or after a teardown): the world was rebuilt
        g_lastSeenFaction = mine; g_lastSeenName = now; g_nameBaselined = true; ++g_nameTickBaseline; g_worldWasTornDown = false; g_facLoadPending = true; g_facLoadName = now; g_facRenamePending = false;   /* names2a: the load report this world owes */
        if (rebuilt && (net::SessionLinked() || coop::StoreLiveReady()))   /* M5a fold 1 (#4): a notebook-only game re-bases too */
        {
            // review-p3s M4: the standings on both sides must be re-based on the new world - my owned entries go out, the peer's are asked for
            ++g_worldRebasedLinked;
            DebugLog("[PF] world rebuilt while linked - sending my standings snapshot and asking the peer for theirs (RELSYNC)");
            RelationsSendSnapshot(); net::SendRelSync();
        }
        return;
    }
    if (g_worldFac.pending) { ApplyWorldFactionName(mine); return; }   /* T-368: the world's word on my faction name */
    if (now == g_lastSeenName)
    {
        FactionNameReportsFlush(now);   /* names2a: once the link is up and a profile is picked */
        return;
    }
    ++g_nameChanges;
    DebugLog("[PF] my player faction's name changed '" + g_lastSeenName + "' -> '" + now + "' - sending the standings snapshot so the peer learns it now");
    g_lastSeenName = now;
    MyRecordFollowsName(mine, now);
    AskClashNamesAgain();   /* the name my faction left may be the one a stand-in is waiting for */
    RelationsSendSnapshot();
    coop::TagsCaptionsDirty();   /* T-546: line 2 of a team this player founded is this faction's name */
    coop::TeamTabNameDirty();    /* the own name changed: the FACTION tab's box is looked at again */
    g_facRenamePending = true;   /* names2a: the lobby's faction column follows the rename; T-368: the world judges it (kind 5), after a load report still owed */
    FactionNameReportsFlush(now);
}

/* T-368: the world's FACTION answer (store.cpp StoreOnProfiles), MAIN THREAD - applied by the next PlayerFactionTick with a player faction. */
void PlayerFactionWorldAnswer(int verdict, unsigned num, const std::string& asked, const std::string& name)
{
    g_worldFac.pending = 1; g_worldFac.verdict = verdict; g_worldFac.num = num; g_worldFac.asked = asked; g_worldFac.name = name;
}
/* T-368: a new pick or a leave - an answer not applied yet belongs to the profile left (the world sends it again at that profile's next
   admission). A world teardown keeps it: the pick's next world applies it when its faction still carries the name judged. */
void PlayerFactionWorldAnswerForget() { g_worldFac = WorldFacAnswer(); }
/* THE SHOWN FACTION NAME's engine hooks (optional rows, feature teamshown; a missing row turns off only its part):
   - the FACTION screen's builder (1.0.65 0x493550): it fills the name box (screen+0x48) once from the faction's name
     (decomp_493550:186-194); after it the box is kept for the FACTION tab's keeper (ui.cpp) and looked at again (team.cpp).
   - the raid-ended / raid-defeated routines (0x9CAD50 / 0x9CB050): they format "{1} against {2} has ended" (and "has been defeated",
     "was defeated on their way to {2}", "to {2} has failed") with {2} the target faction's name - this game's own faction by default.
     Each argument is added to the text format by its add-argument routine (1.0.65 0xB0550: (format, const std::string* arg), returns
     the format); it stores only the POINTER in the format's slot (format+0xC8 + 16*n, count at +0x148, more in the vector at +0x150),
     and the string is read when the line is rendered in the game's language (0xA9730) and posted. While one of the routines runs on
     the main thread, an argument that is a player faction's name is handed on as its shown name (team.cpp's TeamShownRaidArg), from
     a file-level string that lives until the next raid routine starts - after the format that points at it is rendered and freed.
     The game's own string is never written. Every other use of the add-argument routine passes straight through. */
static unsigned long long kPfFactionScreenSetupRva = 0; static coop::AddrReg kPfFactionScreenSetupRva_reg("FactionScreen_setup", &kPfFactionScreenSetupRva);   /* Steam_1.0.65 0x493550, Steam_1.0.68 0x493FE0; optional:teamshown */
static unsigned long long kPfRaidEndedRva = 0; static coop::AddrReg kPfRaidEndedRva_reg("RaidEndedNotice", &kPfRaidEndedRva);   /* Steam_1.0.65 0x9CAD50, Steam_1.0.68 0x9CBC20; optional:teamshown */
static unsigned long long kPfRaidDefeatedRva = 0; static coop::AddrReg kPfRaidDefeatedRva_reg("RaidDefeatedNotice", &kPfRaidDefeatedRva);   /* Steam_1.0.65 0x9CB050, Steam_1.0.68 0x9CBF20; optional:teamshown */
static unsigned long long kPfFormatArgRva = 0; static coop::AddrReg kPfFormatArgRva_reg("LocaleFormat_addArg", &kPfFormatArgRva);   /* Steam_1.0.65 0x0B0550, Steam_1.0.68 0x0B0590; optional:teamshown */
typedef long long (*FactionScreenSetupFn)(void* screen, void* layout);
typedef void (*RaidNoticeFn)(void* campaign);
typedef void* (*FormatArgFn)(void* format, const std::string* arg);
static FactionScreenSetupFn orig_factionScreenSetup = 0;
static RaidNoticeFn orig_raidEnded = 0, orig_raidDefeated = 0;
static FormatArgFn orig_formatArg = 0;
static DWORD g_raidLineThread = 0;   /* the thread inside a raid-ended / raid-defeated routine; 0 = none */
static const int kRaidArgKeep = 8;   /* shown names one raid routine can hand on; past it an argument passes through */
static std::string g_raidArgShown[kRaidArgKeep];   /* a format keeps a pointer to its argument until it is rendered: these outlive it */
static int g_raidArgUsed = 0;   /* g_raidArgShown entries in use by the raid routine running; 0 again when an outermost one starts */
static long long g_facScreenBuilt = 0, g_raidLinesSwapped = 0;
static long long detour_factionScreenSetup(void* screen, void* layout)
{
    const long long r = orig_factionScreenSetup(screen, layout);
    ++g_facScreenBuilt;
    coop::UiFactionTabBoxMade(Plaus(screen) ? FactionScreenBoxPod(screen) : 0);
    coop::TeamTabBoxBuilt();   /* the box holds the faction's own name again: no team name of this game's is in it */
    return r;
}
/* g_raidLineThread names this thread for exactly the routine's span: the __finally puts the outer value back however the routine
   ends, a hardware fault or a C++ exception passing through included (no C++ object in this function: C2712) */
static void RaidLineCall(RaidNoticeFn fn, void* campaign)
{
    const DWORD outer = g_raidLineThread;
    if (outer == 0) g_raidArgUsed = 0;   /* no raid format is alive between routines: the kept names can be used again */
    g_raidLineThread = ::GetCurrentThreadId();
    __try { fn(campaign); }
    __finally { g_raidLineThread = outer; }
}
static void detour_raidEnded(void* campaign) { RaidLineCall(orig_raidEnded, campaign); }
static void detour_raidDefeated(void* campaign) { RaidLineCall(orig_raidDefeated, campaign); }
static void* detour_formatArg(void* format, const std::string* arg)
{
    const DWORD me = ::GetCurrentThreadId();
    if (g_raidLineThread == 0 || g_raidLineThread != me || me != coop::StoreMainThreadId() || arg == 0 || g_raidArgUsed >= kRaidArgKeep) return orig_formatArg(format, arg);
    std::string shown;
    if (!coop::TeamShownRaidArg(*arg, &shown, true)) return orig_formatArg(format, arg);
    std::string& kept = g_raidArgShown[g_raidArgUsed++];
    kept = shown;
    ++g_raidLinesSwapped;
    if (const int sw_qd = QuietLogDecide(&s_rlRaidLinesSwapped, "[PF] raid line names", 0, 0)) RateLogOut(sw_qd, "[PF] raid line names the team's faction name: '" + *arg + "' -> '" + kept + "' (raidLinesSwapped=" + S(g_raidLinesSwapped) + ")");
    return orig_formatArg(format, &kept);
}
/* THE SHOWN FACTION NAME in the engine's own displays (optional rows, feature teamshown; a missing row turns off only its display).
   Each of these displays reads a faction's name (Faction+0x1A8) itself, so a member's faction - this game's own, or the stand-in of
   another player's - would show the member's own name. It is shown as the team's: team.cpp's TeamShownNameAnyThread, the raid
   lines' (own, shown) names copied at every TeamTick. The game's faction name is never written.
   - the character panel's builder (1.0.65 0x5D37D0: the character, the panel, a mode - three register arguments): for a character
     outside this game's player faction it adds a line = a colour prefix + [character+0x10]+0x1A8, joined by the string join below
     (0x5D3FD2-0x5D400E).
   - the town hover (0x921F90) and its tooltip variant (0x922B00), two arguments each: the 'Faction:' line's text = a colour prefix +
     town->getFaction()+0x1A8, the same join.
   - the string join (0xF4A60: out = a + b; both operands are COPIED into out, which the caller owns; 135 callers): while one of the
     three builders runs on the main thread, a second operand that is a player faction's whole name is handed on as its shown name,
     a string of the detour's own that lives through the call. Outside a builder: one global read, then the engine's call.
   - the dialogue's word swap (0x679AA0: this, out, the tag, the listener, two more; it makes out and returns it): /TARGETFACTION/ =
     a copy of the listener's faction's name, /PLAYERFACTION/ = a copy of this game's own. After it returns, for those two tags only,
     out (the caller's new string) is given the shown name. The dialogue may run off the main thread: only the copied names are asked.
   - the prisoner-bailout window's constructor (0x6AC080): one row per prisoner (rows at +0x20, count at +0x28, 0x68 apart), each with
     a list of label / value pairs at row+0x28 (begin, end, capacity; pairs 0x60 apart, the label's text at +0x08, the value's at +0x30).
     The constructor adds six pairs to that list in each of five passes (decomp_6ac080:210-805), 'Faction:' first in each pass, its
     value a copy of the prisoner's faction's name. The label is the game's text for "Faction:" in the game's language, so a 'Faction:'
     pair is one whose label equals the list's FIRST pair's label. The constructor fills the rows last, so after it returns such a
     value equal to a player faction's whole name is given the shown name (the window's own string). */
static unsigned long long kPfCharPanelRva = 0; static coop::AddrReg kPfCharPanelRva_reg("CharacterPanel_build", &kPfCharPanelRva);   /* Steam_1.0.65 0x5D37D0, Steam_1.0.68 0x5D4260; optional:teamshown */
static unsigned long long kPfTownHoverRva = 0; static coop::AddrReg kPfTownHoverRva_reg("TownHover_build", &kPfTownHoverRva);   /* Steam_1.0.65 0x921F90, Steam_1.0.68 0x922E60; optional:teamshown */
static unsigned long long kPfTownTipRva = 0; static coop::AddrReg kPfTownTipRva_reg("TownHover_tooltip", &kPfTownTipRva);   /* Steam_1.0.65 0x922B00, Steam_1.0.68 0x9239D0; optional:teamshown */
static unsigned long long kPfStrConcatRva = 0; static coop::AddrReg kPfStrConcatRva_reg("String_concat", &kPfStrConcatRva);   /* Steam_1.0.65 0x0F4A60, Steam_1.0.68 0x0F4AA0; optional:teamshown */
static unsigned long long kPfWordSwapRva = 0; static coop::AddrReg kPfWordSwapRva_reg("Dialogue_wordSwap", &kPfWordSwapRva);   /* Steam_1.0.65 0x679AA0, Steam_1.0.68 0x67A530; optional:teamshown */
static unsigned long long kPfBailCtorRva = 0; static coop::AddrReg kPfBailCtorRva_reg("PrisonerBailout_ctor", &kPfBailCtorRva);   /* Steam_1.0.65 0x6AC080, Steam_1.0.68 0x6AB890; optional:teamshown */
typedef long long (*ShownBuilderFn)(void* a, void* b, void* c, void* d);
typedef void* (*StrConcatFn)(void* out, const std::string* a, const std::string* b, void* d);
typedef void* (*WordSwapFn)(void* dlg, std::string* out, const std::string* tag, void* target, void* e, void* f);
typedef void* (*BailCtorFn)(void* self, void* a, void* b, void* prisoners);
static ShownBuilderFn orig_charPanel = 0, orig_townHover = 0, orig_townTip = 0;
static StrConcatFn orig_strConcat = 0;
static WordSwapFn orig_wordSwap = 0;
static BailCtorFn orig_bailCtor = 0;
static DWORD g_shownBuilderThread = 0;   /* the main thread while a builder of a shown display runs; 0 = none */
static void* g_goalPanelChar = 0;   /* the character whose panel is being built on the main thread; 0 = none. Set there only */
static volatile LONGLONG g_shownBuilds[3] = { 0, 0, 0 };   /* builder runs on the main thread: the character panel, the town hover, its tooltip */
static volatile LONGLONG g_shownBuildOffMain = 0, g_shownJoins = 0, g_shownWords = 0, g_shownWordsOffMain = 0, g_shownBailValues = 0, g_shownBailUnread = 0;
static const int kBailValuesCap = 64;   /* 'Faction:' values looked at in one bail window; past it a row keeps the engine's text */
static const int kBailPairsMax = 64;    /* pairs one row's list may hold to be read (the constructor adds 30) */
static const int kBailTextMax = 128;    /* a longer value text is no faction name here: it keeps the engine's text */
struct BailValue { std::string* at; unsigned long long len; char text[kBailTextMax]; };   /* a value's place and a copy of its text */
/* g_shownBuilderThread names the main thread for exactly the builder's span, and g_goalPanelChar the character of a character panel (the
   builder's first argument): the __finally puts the outer values back however the builder ends. Off the main thread the builder runs as
   the engine's (counted). No C++ object in this function (C2712). */
static long long ShownBuilderCall(ShownBuilderFn fn, int which, void* a, void* b, void* c, void* d)
{
    const DWORD me = ::GetCurrentThreadId();
    if (me != coop::StoreMainThreadId()) { ::InterlockedIncrement64(&g_shownBuildOffMain); return fn(a, b, c, d); }
    ::InterlockedIncrement64(&g_shownBuilds[which]);
    const DWORD outer = g_shownBuilderThread;
    void* const outerChar = g_goalPanelChar;
    long long r = 0;
    g_goalPanelChar = which == 0 ? a : 0;
    g_shownBuilderThread = me;
    __try { r = fn(a, b, c, d); }
    __finally { g_shownBuilderThread = outer; g_goalPanelChar = outerChar; }
    return r;
}
/* T-1501 part 2 TEST-ONLY panelshow (command_channel.cpp, DEV build; src/common/panelcap.h): the character whose panel builds are
   watched (0 = none), the build running for it now (0 = none), its faction's own name read at the arm, the faction line seen, its
   builds counted. Main thread only: armed and ended there, and the join's capture runs only inside a builder's scope there. */
static void* g_panelCapChar = 0;
static void* g_panelCapIn = 0;
static std::string g_panelCapFaction;
static panelcap::Seen g_panelCapSeen;
static long long g_panelCapBuilds = 0;
/* a join inside a build for the watched character, as the engine made it: the faction line kept (panelcap::NoteJoin) with the text
   the join hands on - the same lookup StrConcatShown makes right after */
static void PanelCapNote(const std::string& operand)
{
    std::string shown;
    const bool handed = coop::TeamShownNameAnyThread(operand, &shown);
    panelcap::NoteJoin(&g_panelCapSeen, operand, g_panelCapFaction, handed, shown);
}
/* a panel build while a character is watched: a build for THAT character on the main thread is marked as its for exactly its span;
   every build runs inside the scope above as before. No C++ object (C2712). */
static long long PanelCapBuild(void* a, void* b, void* c, void* d)
{
    if (a != g_panelCapChar || ::GetCurrentThreadId() != coop::StoreMainThreadId()) return ShownBuilderCall(orig_charPanel, 0, a, b, c, d);
    ++g_panelCapBuilds;
    void* const outer = g_panelCapIn;
    long long r = 0;
    g_panelCapIn = a;
    __try { r = ShownBuilderCall(orig_charPanel, 0, a, b, c, d); }
    __finally { g_panelCapIn = outer; }
    return r;
}
static long long detour_charPanel(void* a, void* b, void* c, void* d) { return g_panelCapChar == 0 ? ShownBuilderCall(orig_charPanel, 0, a, b, c, d) : PanelCapBuild(a, b, c, d); }
static long long detour_townHover(void* a, void* b, void* c, void* d) { return ShownBuilderCall(orig_townHover, 1, a, b, c, d); }
static long long detour_townTip(void* a, void* b, void* c, void* d) { return ShownBuilderCall(orig_townTip, 2, a, b, c, d); }
/* THE GOAL LINE OF A CHARACTER ANOTHER GAME RUNS (rule: src/common/goalshown.h). The character panel's builder is the only caller in the
   game of the goal text routine (1.0.65 0x50E930, 1.0.68 0x50F3C0: the task system [[character+0x650]+0x20], storage the caller owns).
   The routine makes the text there: a copy of the text (+0x138) of the task row at the task system's +0x1C0, or the game's 'Aimless'
   when that is 0; it reads nothing else. While a copy's panel is being built it is run on a stand-in - memory of this file with only
   +0x1C0 set, to the row of the task type the character's runner named last - so the words are this game's own, in its language, and
   the copy is only read. Any other call, on any thread, gets the engine's own answer: the mod itself reads a copy's own goal through
   this routine (spawn.cpp GetupGoal). */
static unsigned long long kPfGoalTextRva = 0; static coop::AddrReg kPfGoalTextRva_reg("AITaskSytem_describeCurrentGoal", &kPfGoalTextRva);   /* Steam_1.0.65 0x50E930, Steam_1.0.68 0x50F3C0 */
typedef std::string* (*GoalTextFn)(void* tasks, std::string* out);
static GoalTextFn orig_goalText = 0;
static long long g_goalFromRunner = 0;   /* goal lines answered from the runner's goal */
static const size_t kGoalRowAt = 0x1C0;   /* task system: its current goal's task row */
static __declspec(align(16)) char g_goalStandIn[kGoalRowAt + 8];   /* main thread only; all 0 but +0x1C0 */
static void* GoalTasksPod(const void* character)
{
    __try
    {
        const char* ai = *(const char* const*)((const char*)character + 0x650);
        return ai != 0 ? *(void* const*)(ai + 0x20) : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
#ifdef SW_DEV_BUILD
/* TEST-ONLY panelshow goal (command_channel.cpp; src/common/panelcap.h): the character whose goal lines are watched (0 = none) */
static void* g_goalCapChar = 0;
static unsigned int g_goalCapUid = 0;
static panelcap::GoalSeen g_goalCapSeen;
static void GoalCapNote(void* tasks, int how, int word, int type, const std::string& shown)
{
    std::string own = shown;
    if (how != goalshown::kShowOwn)
    {
        typedef std::string Text;
        __declspec(align(16)) char raw[sizeof(Text)];   /* the routine constructs the text here */
        Text* const made = orig_goalText(tasks, (Text*)raw);
        own = *made;
        made->~Text();
    }
    if (panelcap::NoteGoal(&g_goalCapSeen, how, word, type, shown, own, ::GetTickCount()) != 0) DebugLog("[PF] panelgoal " + panelcap::GoalBody(g_goalCapUid, g_goalCapSeen));
}
#endif
static __declspec(noinline) std::string* GoalTextPanel(void* tasks, std::string* out)
{
    void* const who = g_goalPanelChar;
    int type = 0;
    const int word = coop::CopyGoalReceived(who, &type);
    int how = goalshown::Decide(who != 0, GoalTasksPod(who) == tasks, word >= 0, word == 1, type);
    void* const row = how == goalshown::kShowType ? coop::TaskDataOfType(type) : 0;
    if (how == goalshown::kShowType && row == 0) how = goalshown::kShowOwn;
    std::string* shown = 0;
    if (how == goalshown::kShowOwn) shown = orig_goalText(tasks, out);
    else
    {
        *(void**)(g_goalStandIn + kGoalRowAt) = row;   /* 0 = no goal: the game's own word for it */
        shown = orig_goalText(g_goalStandIn, out);
        ++g_goalFromRunner;
    }
#ifdef SW_DEV_BUILD
    if (g_goalCapChar != 0 && g_goalCapChar == who) GoalCapNote(tasks, how, word, type, *shown);
#endif
    return shown;
}
static std::string* detour_goalText(void* tasks, std::string* out)
{
    if (g_goalPanelChar == 0 || ::GetCurrentThreadId() != coop::StoreMainThreadId()) return orig_goalText(tasks, out);
    return GoalTextPanel(tasks, out);
}
static __declspec(noinline) void* StrConcatShown(void* out, const std::string* a, const std::string* b, void* d)
{
    std::string shown;
    if (g_panelCapIn != 0 && b != 0) PanelCapNote(*b);   /* TEST-ONLY panelshow: a join of the watched character's panel build, as the engine made it */
    if (b == 0 || !coop::TeamShownNameAnyThread(*b, &shown)) return orig_strConcat(out, a, b, d);
    const long long n = ::InterlockedIncrement64(&g_shownJoins);
    if (const int sw_qd = QuietLogDecide(&s_rlPlayerfactionL1288, "[PF] a faction line", 0, 0)) RateLogOut(sw_qd, "[PF] a faction line names the team's faction name: '" + *b + "' -> '" + shown + "' (joins=" + S(n) + ")");
    return orig_strConcat(out, a, &shown, d);
}
static void* detour_strConcat(void* out, const std::string* a, const std::string* b, void* d)
{
    if (g_shownBuilderThread == 0 || g_shownBuilderThread != ::GetCurrentThreadId()) return orig_strConcat(out, a, b, d);
    return StrConcatShown(out, a, b, d);
}
static void WordSwapShown(std::string* out, const std::string* tag)
{
    if (out == 0 || tag == 0 || !swteam::ShownWordTag(*tag)) return;
    std::string shown;
    if (!coop::TeamShownNameAnyThread(*out, &shown)) return;
    const std::string was = *out;
    *out = shown;   /* the caller's own new string; the plugin and the game share one C runtime heap (v100 /MD) */
    const long long n = ::InterlockedIncrement64(&g_shownWords);
    if (::GetCurrentThreadId() != coop::StoreMainThreadId()) ::InterlockedIncrement64(&g_shownWordsOffMain);
    else if (const int sw_qd = QuietLogDecide(&s_rlPlayerfactionL1305, "[PF] a dialogue word", 0, 0)) RateLogOut(sw_qd, "[PF] a dialogue word names the team's faction name: /" + *tag + "/ '" + was + "' -> '" + shown + "' (words=" + S(n) + ")");
}
static void* detour_wordSwap(void* dlg, std::string* out, const std::string* tag, void* target, void* e, void* f)
{
    void* r = orig_wordSwap(dlg, out, tag, target, e, f);
    if (coop::TeamShownAnyDisplay()) WordSwapShown(out, tag);
    return r;
}
/* one engine string's text (the game's std::string: a 16-byte inline buffer or a pointer to the text, length +0x10, capacity
   +0x18); false = not readable as one. Called only inside BailValuesPod's guard. */
static bool BailTextPod(const char* str, const char** text, unsigned long long* len)
{
    const unsigned long long size = *(const unsigned long long*)(str + 0x10), room = *(const unsigned long long*)(str + 0x18);
    if (room < 15 || size > room) return false;
    *text = room >= 16 ? *(const char* const*)str : str;
    *len = size;
    return true;
}
/* the 'Faction:' values of the bail window's rows (layout above), each text copied inside the guard; -1 = not readable as that
   layout. No C++ object (C2712). */
static int BailValuesPod(void* self, BailValue* vals, int cap)
{
    __try
    {
        const char* rows = *(const char* const*)((const char*)self + 0x20);
        const unsigned long long n = *(const unsigned long long*)((const char*)self + 0x28);
        if (n == 0) return 0;
        if (rows == 0 || n > 32) return -1;
        int k = 0;
        for (unsigned long long i = 0; i < n; ++i)
        {
            const char* row = rows + i * 0x68;
            const unsigned long long first = *(const unsigned long long*)(row + 0x28), last = *(const unsigned long long*)(row + 0x30);
            if (!swteam::PairListSane(first, last, 0x60, kBailPairsMax)) return -1;
            if (first == last) continue;
            const char* label0 = 0; unsigned long long len0 = 0;
            if (!BailTextPod((const char*)(first + 0x08), &label0, &len0)) return -1;
            for (unsigned long long q = first; q < last && k < cap; q += 0x60)
            {
                const char* label = 0; const char* text = 0; unsigned long long llen = 0, vlen = 0;
                if (!BailTextPod((const char*)(q + 0x08), &label, &llen) || !BailTextPod((const char*)(q + 0x30), &text, &vlen)) return -1;
                if (llen != len0 || std::memcmp(label, label0, (size_t)len0) != 0) continue;   /* not a 'Faction:' pair */
                if (vlen == 0 || vlen > (unsigned long long)kBailTextMax) continue;
                vals[k].at = (std::string*)(q + 0x30);
                vals[k].len = vlen;
                std::memcpy(vals[k].text, text, (size_t)vlen);
                ++k;
            }
        }
        return k;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
static void BailRowsShown(void* self)
{
    BailValue vals[kBailValuesCap];
    const int k = self != 0 ? BailValuesPod(self, vals, kBailValuesCap) : -1;
    const bool onMain = ::GetCurrentThreadId() == coop::StoreMainThreadId();
    if (k < 0)
    {
        if (::InterlockedIncrement64(&g_shownBailUnread) == 1 && onMain)
            ErrorLog("[PF] the bail window's rows do not read as rows +0x20 / count +0x28 / pairs at row+0x28 - its 'Faction:' lines name the faction's own name");
        return;
    }
    std::string shown;
    for (int i = 0; i < k; ++i)
    {
        const std::string was(vals[i].text, (size_t)vals[i].len);
        if (!coop::TeamShownNameAnyThread(was, &shown)) continue;
        *vals[i].at = shown;   /* the window's own string (same C runtime heap) */
        const long long n = ::InterlockedIncrement64(&g_shownBailValues);
        if (onMain && QuietLogPass(&s_rlPlayerfactionL1376, "[PF] a bail window", 0, 0)) DebugLog("[PF] a bail window row names the team's faction name: '" + was + "' -> '" + shown + "' (bailValues=" + S(n) + ")");
    }
}
static void* detour_bailCtor(void* self, void* a, void* b, void* prisoners)
{
    void* r = orig_bailCtor(self, a, b, prisoners);
    if (coop::TeamShownAnyDisplay()) BailRowsShown(self);
    return r;
}
/* T-1501 part 2 TEST-ONLY panelshow: the character's faction's own name as the panel builder reads it ([character+0x10]+0x1A8, an
   engine string), copied inside the guard into buf; its length, -1 unread. No C++ object (C2712). */
static int PanelFactionNamePod(const void* character, char* buf, int cap)
{
    __try
    {
        const char* f = *(const char* const*)((const char*)character + 0x10);
        const char* text = 0; unsigned long long len = 0;
        if (f == 0 || !BailTextPod(f + 0x1A8, &text, &len) || len > (unsigned long long)cap) return -1;
        std::memcpy(buf, text, (size_t)len);
        return (int)len;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
void PlayerFactionPanelCaptureArm(void* character)
{
    char buf[kBailTextMax];
    const int n = character != 0 ? PanelFactionNamePod(character, buf, kBailTextMax) : -1;
    g_panelCapFaction = n > 0 ? std::string(buf, (size_t)n) : std::string();
    g_panelCapSeen = panelcap::Seen();
    g_panelCapBuilds = 0;
    g_panelCapChar = character;
}
int PlayerFactionPanelCaptureEnd(panelcap::Seen* seen, long long* builds)
{
    g_panelCapChar = 0;
    *seen = g_panelCapSeen;
    *builds = g_panelCapBuilds;
    return g_panelCapFaction.empty() ? 0 : 1;
}
std::string PlayerFactionShownDisplaysText()
{
    return "built[panel,town,tip,offMain]=" + S((long long)g_shownBuilds[0]) + "," + S((long long)g_shownBuilds[1]) + "," + S((long long)g_shownBuilds[2]) + "," + S((long long)g_shownBuildOffMain)
         + " joinsShown=" + S((long long)g_shownJoins) + " words[shown,offMain]=" + S((long long)g_shownWords) + "," + S((long long)g_shownWordsOffMain)
         + " bail[shown,unread]=" + S((long long)g_shownBailValues) + "," + S((long long)g_shownBailUnread) + " goalsFromRunner=" + S(g_goalFromRunner);
}
#ifdef SW_DEV_BUILD
/* TEST-ONLY panelshow goal: what the player's left click on a character does - the engine's own click handler (hooked entry) with the
   PlayerInterface's left-button-up byte (+0x2F1) set for exactly the call, which selects the character: the info panel then shows it.
   Nothing is ordered. The PlayerInterface is GameWorld+0x580. 1 made, 0 no world or no row, -1 faulted. */
static unsigned long long kPfCharClickRva = 0; static coop::AddrReg kPfCharClickRva_reg("PlayerInterface_characterSelected", &kPfCharClickRva);   /* Steam_1.0.65 0x7FA870, Steam_1.0.68 0x7FB410 */
static int GoalClickPod(void* who)
{
    typedef void (*CharClickFn)(void* playerInterface, void* who);
    unsigned char* up = 0;
    unsigned char was = 0;
    __try
    {
        const char* const world = (const char*)coop::GameWorldPtr();
        char* const pi = world != 0 ? *(char* const*)(world + 0x580) : 0;
        if (pi == 0 || kPfCharClickRva == 0) return 0;
        up = (unsigned char*)pi + 0x2F1;
        was = *up;
        *up = 1;
        ((CharClickFn)coop::AddrAbs(kPfCharClickRva))(pi, who);
        *up = was;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        __try { if (up != 0) *up = was; } __except (EXCEPTION_EXECUTE_HANDLER) {}
        coop::TalkCursorFaultReset();   /* the click hook's own clean-up did not run */
        return -1;
    }
}
int PlayerFactionPanelGoalArm(void* character, unsigned int uid)
{
    g_goalCapSeen = panelcap::GoalSeen();
    g_goalCapUid = uid;
    g_goalCapChar = character;
    const int clicked = character != 0 ? GoalClickPod(character) : 0;
    if (clicked != 1) g_goalCapChar = 0;
    return clicked;
}
void PlayerFactionPanelGoalEnd(panelcap::GoalSeen* seen)
{
    g_goalCapChar = 0;
    *seen = g_goalCapSeen;
}
#endif
static void InstallShownDisplayHooks()
{
    const unsigned long long concat = coop::AddrAbs(kPfStrConcatRva);
    if (concat == 0) ErrorLog("[PF] the character panel's and the town hover's faction lines NOT team-aware (no String_concat row) - they name the faction's own name");
    else if (coop::AddHook((void*)concat, (void*)&detour_strConcat, (void**)&orig_strConcat) != coop::SUCCESS)
        ErrorLog("[PF] AddHook string join FAILED - the character panel's and the town hover's faction lines name the faction's own name");
    else
    {
        const unsigned long long at[3] = { coop::AddrAbs(kPfCharPanelRva), coop::AddrAbs(kPfTownHoverRva), coop::AddrAbs(kPfTownTipRva) };
        void* det[3] = { (void*)&detour_charPanel, (void*)&detour_townHover, (void*)&detour_townTip };
        ShownBuilderFn* orig[3] = { &orig_charPanel, &orig_townHover, &orig_townTip };
        const char* what[3] = { "character panel (CharacterPanel_build)", "town hover (TownHover_build)", "town hover tooltip (TownHover_tooltip)" };
        for (int i = 0; i < 3; ++i)
        {
            if (at[i] == 0) ErrorLog(std::string("[PF] no ") + what[i] + " row - its faction line names the faction's own name");
            else if (coop::AddHook((void*)at[i], det[i], (void**)orig[i]) != coop::SUCCESS) ErrorLog(std::string("[PF] AddHook ") + what[i] + " FAILED - its faction line names the faction's own name");
        }
    }
    const unsigned long long goal = coop::AddrAbs(kPfGoalTextRva);
    if (orig_charPanel == 0 || goal == 0) ErrorLog("[PF] the goal line NOT hooked (no character panel hook or no AITaskSytem_describeCurrentGoal row) - the panel of another game's character shows the copy's own goal");
    else if (coop::AddHook((void*)goal, (void*)&detour_goalText, (void**)&orig_goalText) != coop::SUCCESS) ErrorLog("[PF] AddHook goal text routine FAILED - the panel of another game's character shows the copy's own goal");
    const unsigned long long words = coop::AddrAbs(kPfWordSwapRva), bail = coop::AddrAbs(kPfBailCtorRva);
    if (words == 0) ErrorLog("[PF] dialogue faction words NOT team-aware (no Dialogue_wordSwap row) - /TARGETFACTION/ and /PLAYERFACTION/ name the faction's own name");
    else if (coop::AddHook((void*)words, (void*)&detour_wordSwap, (void**)&orig_wordSwap) != coop::SUCCESS) ErrorLog("[PF] AddHook dialogue word swap FAILED - /TARGETFACTION/ and /PLAYERFACTION/ name the faction's own name");
    if (bail == 0) ErrorLog("[PF] the bail window NOT team-aware (no PrisonerBailout_ctor row) - its 'Faction:' lines name the faction's own name");
    else if (coop::AddHook((void*)bail, (void*)&detour_bailCtor, (void**)&orig_bailCtor) != coop::SUCCESS) ErrorLog("[PF] AddHook bail window FAILED - its 'Faction:' lines name the faction's own name");
    DebugLog("[PF] shown faction name display hooks installed where their rows are: the character panel, the town hover, the dialogue's faction words, the bail window");
}
static void InstallShownNameHooks()
{
    const unsigned long long setup = coop::AddrAbs(kPfFactionScreenSetupRva);
    if (setup == 0) ErrorLog("[PF] FACTION screen builder NOT hooked (no FactionScreen_setup row) - the FACTION tab's box is found by the widget search");
    else if (coop::AddHook((void*)setup, (void*)&detour_factionScreenSetup, (void**)&orig_factionScreenSetup) != coop::SUCCESS)
        ErrorLog("[PF] AddHook FACTION screen builder FAILED - the FACTION tab's box is found by the widget search");
    else coop::UiFactionTabBoxHooked();   /* no FACTION screen until this builder runs: the box is not searched for before it */
    const unsigned long long ended = coop::AddrAbs(kPfRaidEndedRva), defeated = coop::AddrAbs(kPfRaidDefeatedRva), arg = coop::AddrAbs(kPfFormatArgRva);
    if (ended == 0 || defeated == 0 || arg == 0) { ErrorLog("[PF] raid lines NOT team-aware (no RaidEndedNotice / RaidDefeatedNotice / LocaleFormat_addArg row) - they name the faction's own name"); return; }
    if (coop::AddHook((void*)arg, (void*)&detour_formatArg, (void**)&orig_formatArg) != coop::SUCCESS)
    { ErrorLog("[PF] AddHook text format add-argument routine FAILED - the raid lines name the faction's own name"); return; }
    if (coop::AddHook((void*)ended, (void*)&detour_raidEnded, (void**)&orig_raidEnded) != coop::SUCCESS) ErrorLog("[PF] AddHook raid-ended line FAILED - it names the faction's own name");
    if (coop::AddHook((void*)defeated, (void*)&detour_raidDefeated, (void**)&orig_raidDefeated) != coop::SUCCESS) ErrorLog("[PF] AddHook raid-defeated line FAILED - it names the faction's own name");
    DebugLog("[PF] shown faction name hooks installed: the FACTION screen builder, the raid-ended / raid-defeated lines");
}
/* T-368: the FACTION tab's handler and the lookup it asks, hooked once at start (coop.cpp); the shown faction name's hooks with them. */
void InstallFactionNameHooks()
{
    InstallShownNameHooks();
    InstallShownDisplayHooks();
    const unsigned long long tab = coop::AddrAbs(kPfFactionNameEditedRva), find = coop::AddrAbs(kPfFindFactionByNameRva);
    if (tab == 0 || find == 0) { ErrorLog("[PF] FACTION tab check NOT installed - the address table has no FactionScreen_nameEdited / findFactionByName row"); return; }
    if (coop::AddHook((void*)find, (void*)&detour_findFactionByName, (void**)&orig_findFactionByName) != coop::SUCCESS)
    { ErrorLog("[PF] AddHook findFactionByName FAILED - the FACTION tab does not refuse another player's faction name"); return; }
    if (coop::AddHook((void*)tab, (void*)&detour_factionNameEdited, (void**)&orig_factionNameEdited) != coop::SUCCESS)
    { ErrorLog("[PF] AddHook FactionsScreen name box FAILED - the FACTION tab does not refuse another player's faction name"); return; }
    DebugLog("[PF] FACTION tab check installed: the name box's handler and findFactionByName are hooked; a name another profile of this world"
             " holds is refused with Kenshi's own box");
}

void ReportPlayerFaction()
{
    DebugLog("[PF] REPORT peer=" + StandInsText() + " created=" + S(g_created)
             + " wireSent=" + S(g_wireSent) + " wireResolved=" + S(g_wireResolved) + " byName=" + S(g_byName) + " byNameMissed=" + S(g_byNameMissed)
             + " keySidSent=" + S(g_keySidSent) + " keyById=" + S(g_keyById) + " keyByName=" + S(g_keyByName) + " keyByRecord=" + S(g_keyByRecord) + " keyMissed=" + S(g_keyMissed) + " keyRekeyed=" + S(g_keyRekeyed)
             + " mgrMissing=" + S(g_mgrMissing) + " renamed=" + S(g_renamed) + " nameChanges=" + S(g_nameChanges) + " renameVerb=" + S(g_renameVerb) + " nameTickBaseline=" + S(g_nameTickBaseline) + " nameTickNoFaction=" + S(g_nameTickNoFaction) + " worldRebasedLinked=" + S(g_worldRebasedLinked) + " createFailed=" + S(g_createFailed) + " mySlot=" + S(MySlotForWire()) + " linkPeerSlot=" + S(g_linkPeerSlot) + " wireSelfSlot=" + S(g_wireSelfSlot) + " wireNoSlot=" + S(g_wireNoSlot) + " wireLegacy=" + S(g_wireLegacy) + " tableFull=" + S(g_tableFull) + " placeholders[made,named,clashRenamed]=" + S(g_placeholderMade) + "," + S(g_placeholderNamed) + "," + S(g_clashRenamed) + " slotHeld=" + S((long)g_slotHeld) + " slotReleases=" + S(g_slotReleases) + " anyMissCached=" + S(g_anyMissCached) + " legacyPeer=" + S((const void*)g_legacyPeer) + " relationAtCreate=" + (g_relationRead == 1 ? S(g_relationAtCreate) : std::string("unread")));
    ::Faction* mine = LocalPlayerFactionImpl();
    DebugLog("[PF] REPORT names: mine='" + (mine != 0 ? mine->getName() : std::string("-")) + "' tab[calls,refused]=" + S(g_tabCalls) + "," + S(g_tabRefused) + " tabTeamNameLeft=" + S(g_tabTeamNameLeft) + " tabUnread=" + S(g_tabUnread) + " facScreenBuilt=" + S(g_facScreenBuilt) + " raidLinesSwapped=" + S(g_raidLinesSwapped) + " displays: " + PlayerFactionShownDisplaysText()
             + " world[applied,dropped,recordTaken]=" + S(g_worldFacApplied) + "," + S(g_worldFacDropped) + "," + S(g_worldFacRecordTaken)
             + " boxes[shown,failed]=" + S(g_facBoxShown) + "," + S(g_facBoxFailed) + " lines[shown,failed]=" + S(g_facLineShown) + "," + S(g_facLineFailed) + " owed[load,rename]=" + S(g_facLoadPending ? 1 : 0) + "," + S(g_facRenamePending ? 1 : 0) + " standInMoved=" + S(g_worldFacStandInMoved)
             + " taken=" + coop::StoreTakenFactionsText());
    DebugLog("[PF] REPORT saved raids: loadRaid[made,failed,faults,offMain]=" + S(g_lrMade) + "," + S(g_lrFailed) + "," + S(g_lrFaults) + "," + S(g_lrOffMain));   /* T-1477 A1 */
}
}

namespace coop {
// review-p3-factions: a game reload frees every Faction; the peer pointers must not survive it (called from the world-init hook)
void ResetPlayerFactionState() { coop::PolicyForgetPeerFaction();   /* E36 / decision 40: the stand-in's address dies with the world - see policy.cpp */
                                for (int i = 0; i < kMaxStandIns; ++i) { g_siPtr[i] = 0; g_si[i] = StandIn(); }   /* stand1: every stand-in dies with the world; the link peer's slot does not */
                                g_legacyPeer = 0; g_legacyLooked = false; g_anyMiss = false;   /* stand1 fold */
                                g_savedSiN = 0; g_savedSiOver = 0;
                                StandInCellsRefresh();   /* T-968: the foliage stub's cells empty with the table and the saved records */
                                g_renameRefused = 0; g_lastSeenName.clear(); g_lastSeenFaction = 0; g_nameBaselined = false; g_worldWasTornDown = true; }   /* T-368: a FACTION answer not applied yet waits for the pick's next world (PlayerFactionWorldAnswerForget) */
}

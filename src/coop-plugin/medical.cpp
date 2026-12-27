// medical.cpp - M4 STATE, step 1: MEASUREMENT ONLY.
//
// This file deliberately changes NO behaviour. It exists to answer three questions that
// each change what M4 should build, before any of it is built (docs/m4-state-plan.md):
//
//   1. What THREAD does the medical tick run on? Damage resolves on the AI/locomotion
//      worker rather than the main loop (F095), and assuming otherwise already caused one
//      real defect - an inline network send from a hostile thread. So the detour below
//      obeys hostile-thread rules (no allocation, no locks, interlocked counters only) and
//      the answer is REPORTED from the main thread, never logged from inside.
//
//   2. How fast does an UNGATED puppet's medical state drift? F122 measured 0.6 units over
//      62 s from a single sample. A rate over a longer window sizes the whole problem, and
//      it is the control that a later gated run has to beat.
//
//   3. Does KO ALREADY follow on the puppet from the per-limb health we replicate today?
//      If the engine derives POSE_KNOCKED_OUT from health, M4's primary acceptance criterion may
//      already be met with no code at all. Nearly free to ask, expensive to skip - three
//      M3 runs went into building toward something the criterion never required (F113).
//
// Target, vetted in Ghidra (F123):
//   MedicalSystem::medicalUpdate(float)  RVA 0x651570
// It calls BOTH bloodlossUpdate (0x6456B0) and HealthPartStatus::update (0x64EB30), so it
// is the single per-frame driver - one function to gate later, not two systems to chase.
// Header-comment RVAs are SHIFTED in this build and land mid-function; never use them.
//
// Ownership: MedicalSystem is an inline member at Character+0x458, so the owning character
// is (Character*)((char*)medical - 0x458) - the same offset already used in both directions
// by the health readout.

#include "medical.h"
#include "partlist.h"   // PartsInWireOrder - a body's parts in the order they travel in
#include "combat.h"   // K2: NoteKnockEdgeAnyThread - the knock edge hand-off to the hit hook
#include "stats.h"   // S1: the stats counters ride the [MEDICAL] REPORT line
#include "resurrect.h"   // T-556: the [FALLEN] REPORT line
#include "worldsync.h"   // H030: AnnouncedToPeer
#include "spawn.h"
#include "handoff.h"   /* T3330 hungershow: ReadSquadOf / SquadView */
#include "net/session.h"
#include "addresses.h"   // C2-b: kApplyDamageRva / kApplyDamageHitRetRva come from the address table
#include "appearance.h"   // crash1c (R2c): CopyRebuildInFlightAny
#include "clothing.h"     // LIMBS: LimbsOfOwned (the limb block of every STATE), InstallCopyAmputateGate; T-1205 LimbRegrowOwned
#include "../common/limbwire.h"   // T-1205 /restore: LimbOfPart, RegrownLimbMax
#include "../common/statewire.h"  // T-1205 /god: GodCarried - a copy's god mode from its owner's STATE
#include "tags.h"         // tags1: the [TAGS] REPORT line rides the report
#include "store.h"        // par6 (parity P6): StoreDeclareDeadPod - Character::declareDead 0x7A5660 under SEH, MAIN THREAD
#include "../common/spawnage.h"     // T-303: kSpawnFlagDead / kSpawnFlagKo - the SPAWN's owner flags
#include "../common/prisonwire.h"   // par6 fold (review-par6 #1): MSG_PRISON kind 4 DEATH - the death request to the owner
#include "../common/uidslots.h"     // the per-copy word tables' slot bookkeeping (hunger, knocked out, dead)
#include "../common/corpsedecay.h"   // a copy's dead body is held short of the rot limit
#include "../common/statepace.h"     // the periodic STATE: which own characters are due, by the clock
#include "../common/medrebase.h"     // T-1569 D3: the join clock jump re-bases the medical fed-check stamp
#include "../common/woundlist.h"     // god mode: open wounds stop bleeding
#include "../common/godhold.h"       // god mode: no health value gets worse
#include "replicate.h"   // PuppetUidsSnapshot - the copies this game holds
#include "effect.h"      // EffectKoAwaitingReq: a sneak knockout whose victim's owner applies the knockout
#include <intrin.h>        // C2-b: _ReturnAddress - which caller is applying the damage

#include "coop_log.h"
#include "game/Character.h"
#include "game/MedicalSystem.h"
#include "game/GameWorld.h"   /* T-306 lever (destroybody): GameWorld::destroy 0x798F50 */
#include <stdint.h>   /* mig3: what <core/Functions.h> also brought in */

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
static swlogbudget::Gate s_rlDecayPinned;   /* [DECAY] pin uid */
static swlogbudget::Gate s_rlKoHoldLinesOut;   /* [KOHOLD] release uid */
static swlogbudget::Gate s_rlMedicalL1479;   /* [DEATH] uid */
static swlogbudget::Gate s_rlMedicalL1490;   /* [DEATH] uid */
static swlogbudget::Gate s_rlMedicalL1497;   /* [DEATH] uid */
static swlogbudget::Gate s_rlMedicalL1520;   /* [DEATH] uid */
static swlogbudget::Gate s_rlMedicalL1660;   /* [DEATH] uid */
static swlogbudget::Gate s_rlMedicalL1689;   /* [DEATH] uid */
static swlogbudget::Gate s_rlMedicalL1729;   /* [DEATH] uid */
static swlogbudget::Gate s_rlMedicalL1735;   /* [DEATH] uid */
static swlogbudget::Gate s_rlMedicalL1766;   /* [DEATH] uid */
/* These hook targets are our own address-table rows (coop::AddrAbs gives image base + RVA, or 0 when the
   row is unbound, which each call site below guards). */
static unsigned long long kMig3StartKnockoutTimer = 0; static coop::AddrReg kMig3StartKnockoutTimer_reg("MedicalSystem_beginKnockout", &kMig3StartKnockoutTimer);   /* Steam_1.0.65 0x643D40 */
static unsigned long long kMig3Knockout = 0; static coop::AddrReg kMig3Knockout_reg("MedicalSystem_knockout", &kMig3Knockout);   /* Steam_1.0.65 0x643EF0 */
static unsigned long long kMig3MedicalUpdate = 0; static coop::AddrReg kMig3MedicalUpdate_reg("MedicalSystem_healthTick", &kMig3MedicalUpdate);   /* Steam_1.0.65 0x651570 */
static unsigned long long kT540SafeGetUp = 0; static coop::AddrReg kT540SafeGetUp_reg("Character_isItSafeToGetUp", &kT540SafeGetUp);   /* T-540 D1: Steam_1.0.65 0x5C99C0, 1.0.68 0x5CA450 (called only from 0x5CF620's get-up branch) */
static unsigned long long kStarveRollRva = 0; static coop::AddrReg kStarveRollRva_reg("MedicalSystem_starvationRoll", &kStarveRollRva);   /* Steam_1.0.65 0x643890, 1.0.68 0x644320 */
#include "../common/kohold.h"   /* T-540 D1: the copy's knockout hold and its 'safe to get up' answer - pure decisions */
#include "../common/squadevent.h"   /* T-1429 review fold 2: LimbShare - a limb's flesh over its maximum */
#include "hooks.h"   /* mig1: coop::AddHook (own MinHook) */

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include <sstream>
#include <locale>
#include <map>   // T-303: the SPAWN deaths still to land
#include <stdio.h>   /* _snprintf: the [HEAL] playerorder line */
#include <stdlib.h>   /* atoi: the wound lever's part number */
#include <string.h>   /* T-540 fold 1 R2: memcpy - a float clock's bits for the compare-exchange */
#include <set>   // the copies pinned
#include "playerfaction.h"   /* re-check par6 #1: IsPlayerFaction - an unequip kill only happens to a non-player character */

namespace coop { void LeadNoteChar(const void* character, int dead); }   /* T-1442 step 6: handoff.cpp - a knocked-out character's squad announced the next frame (interlocked only) */
namespace coop {

namespace {

// MedicalSystem sits at this offset inside Character (class layout, not an RVA, so it is
// not subject to the F020 shift).
const size_t kMedicalOffset = 0x458;
// The periodic STATE of this game's own characters (StateTick): each one's own due time and the measured gaps between its updates
// (statepace.h: every character once in kRoundMs, at most kMaxPerStep a step). MAIN THREAD.
statepace::Round g_stateRound;
volatile LONG64 g_statePerTick = 0;   // characters the last step with anyone due took (report)

typedef void (*MedUpdateFn)(MedicalSystem*, float);
MedUpdateFn orig_medicalUpdate = 0;

volatile LONG64 g_medCalls      = 0;   // every character in the loaded world
volatile LONG64 g_medCallsOurs  = 0;   // characters we own
volatile LONG64 g_medCallsTheirs = 0;  // replicated characters owned by the peer
volatile LONG   g_medThreadId   = 0;
volatile LONG64 g_stateSent     = 0;   // M4 authoritative snapshots pushed, all causes
volatile LONG64 g_statePushed   = 0;   // of those, the EVENT-DRIVEN ones (F140)

// H012: the medical gate. OFF by default so the first run can measure the SAME fight with it
// off and then on - a controlled comparison in one session beats two sessions and a hope that
// the fights were comparable.
volatile LONG   g_medGate       = 0;
volatile LONG64 g_medGated      = 0;   // ticks actually suppressed

// Local guard: range + alignment + a readable first qword. spawn.cpp has its own copy in an
// anonymous namespace; duplicating six lines beats exporting a guard across modules.
bool PlausiblePtr(const void* p)
{
    uintptr_t v = (uintptr_t)p;
    if (v < 0x10000 || v >= 0x00007FFFFFFFFFFFull) return false;
    if (v & 0x7) return false;
    __try { volatile uintptr_t probe = *(uintptr_t*)v; (void)probe; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return true;
}

std::string N(long long v)
{
    std::stringstream ss; ss.imbue(std::locale::classic()); ss << v; return ss.str();
}

std::string F2(float v)
{
    std::stringstream ss; ss.imbue(std::locale::classic());
    ss.setf(std::ios::fixed); ss.precision(2); ss << v; return ss.str();
}

// THE PER-COPY WORD TABLES - the owner's hunger, its "knocked out" and its "dead" per copy uid, read lock-free by the medical,
// knockout and death detours on the AI worker; the main thread is the one writer. The slot scheme is src/common/uidslots.h. A
// uid's slot is released when its copy is removed here (MedicalForgetCopy, from spawn.cpp's removal paths), when its ownership
// moves to or from this game (net/session.cpp), and at world teardown and session end (MedicalForgetAllCopies) - so each table
// holds only the copies present now, and a value from a character's earlier stay here is never read again. The fixed size is a
// safety net only: an insert that finds no slot is counted (*TableFull).
// Order: a release zeroes the slot's values first, then makes its key a tombstone; a claim writes the key first, then the
// values. So a reader that matched a key reads that uid's values or zeros ("not carried", "not knocked out", "not dead" - each
// table's conservative answer), and it re-reads the key after the values to drop a slot released or reused while it read.
volatile LONG64 g_copyWordsForgotten = 0;   // slots released (copy removed, ownership moved); teardown clears are not counted

template <class S> struct SlotKeys
{
    const S* t;
    unsigned int operator()(int i) const { return (unsigned int)t[i].uid; }
};

// ANY THREAD. The slot holding uid, or -1.
template <class S> int SlotOf(const S* t, int slots, int probe, unsigned int uid)
{
    SlotKeys<S> k; k.t = t;
    return uidslot::Find(k, slots - 1, probe, uid);
}

// MAIN THREAD. uid's slot, claimed when new (its values are 0: zeroed at release, or never written); -1 = no slot, which the
// caller counts. The claim is a compare-exchange on the key the walk saw, so a second writer racing for that slot walks again.
template <class S> int SlotClaim(S* t, int slots, int probe, unsigned int uid)
{
    SlotKeys<S> k; k.t = t;
    for (int attempt = 0; attempt < 4; ++attempt)
    {
        int existing = -1;
        const int at = uidslot::InsertAt(k, slots - 1, probe, uid, &existing);
        if (at < 0 || existing >= 0) return at;
        const LONG seen = (LONG)k(at);
        if (InterlockedCompareExchange(&t[at].uid, (LONG)uid, seen) == seen) return at;
    }
    return -1;
}

// MAIN THREAD. Release uid's slot: its values to 0, then the tombstone, then every tombstone that now ends a run goes back to
// empty (walking backwards). Returns 1 = released, 0 = the table held nothing for uid.
template <class S> int SlotRelease(S* t, int slots, int probe, unsigned int uid)
{
    const int s = SlotOf(t, slots, probe, uid);
    if (s < 0) return 0;
    t[s].ClearValues();
    InterlockedExchange(&t[s].uid, (LONG)uidslot::kTomb);
    SlotKeys<S> k; k.t = t;
    int i = s;
    for (int n = 0; n < slots && uidslot::Trimmable(k, slots - 1, i); ++n)
    {
        InterlockedExchange(&t[i].uid, (LONG)uidslot::kEmpty);
        i = (i - 1) & (slots - 1);
    }
    InterlockedIncrement64(&g_copyWordsForgotten);
    return 1;
}

// MAIN THREAD. Every slot back to never-used (world teardown, session end), per slot values first, then the key. A reader
// probing meanwhile can miss an entry not yet cleared - a conservative answer, and the copies are going.
template <class S> void SlotClearAll(S* t, int slots)
{
    for (int i = 0; i < slots; ++i)
    {
        if (t[i].uid == 0) continue;
        t[i].ClearValues();
        InterlockedExchange(&t[i].uid, (LONG)uidslot::kEmpty);
    }
}

// T-1205 /god (mockups-t1205.md section 12) - GOD MODE: enemies ignore the character, and it takes no damage, knockouts, hunger or
// lost limbs. THE SOURCE is the owning game's memory: a row here for one of its own characters, set and cleared on the main thread
// only by the /god job (admin.cpp), never saved, gone when this game leaves the world (session end and world teardown clear the
// table, MedicalForgetAllCopies) or the character's ownership moves (MedicalForgetCopy). The owning game sends it in the
// character's STATE (statewire.h kGodBit, spawn.cpp SnapshotState, pushed at once by the job); every other game keeps a row for
// its copy from that STATE (ApplyOwnerGod), released with the copy. THE GATES - existing detours, lock-free reads:
//   this game's own god character - medicalUpdate puts back any drop in its hunger, ends its open wounds and puts back whatever
//     made its blood or a body part worse, in the engine's medical step or since the last one: a wound, a stump, an untreated limb,
//     acid, burning (GodMedicalStep); the hit path's applyDamage is skipped (no
//     damage, and no hit knockout or lost limb, which happen inside it); startKnockoutTimer / knockout are refused; clothing.cpp's
//     amputate gate refuses it (GodOn);
//   any god character, own or a copy - peace.cpp: isEnemyOf answers "not an enemy" and the two fight-picking isAllyOf callers "an
//     ally" when it is the one asked about, on whichever game runs the asker's AI (GodCharacterAnyThread).
// A copy's damage, knockouts, hunger and limbs already come only from its owner (C2-b, C2, par5, LIMBS). A replayed blow still opens
// a wound on it, so a god character's copy gets the same care around its own engine's medical step; between the steps its owner's
// STATE may write any value.
volatile LONG g_godOn = 0;   // rows with god mode on: 0 = every gate is one compare
struct GodSlot
{
    volatile LONG uid; volatile LONG on;
    const void* volatile keptOf;   // own god character: whose body `kept` is (its MedicalSystem); 0 = none yet
    godhold::Body kept;            // that body as its last medical step left it; the medical step alone writes it
    void ClearValues() { if (InterlockedExchange(&on, 0) != 0) InterlockedDecrement(&g_godOn); keptOf = 0; }
};
const int kGodSlots = 256;   // power of two
const int kGodProbe = 64;
GodSlot g_god[kGodSlots];
volatile LONG64 g_godDamageSkipped = 0;   // own god character: the hit path's applyDamage skipped
volatile LONG64 g_godKoRefused     = 0;   // own god character: startKnockoutTimer / knockout refused
volatile LONG64 g_godHungerHeld    = 0;   // own god character: a drop in hunger put back
volatile LONG64 g_godBodyHeld      = 0;   // a god character's medical steps (its own, or its copy's) that ended a wound or put back blood or a body part
volatile LONG64 g_godTableFull     = 0;
// ANY THREAD: god mode on for uid
bool GodOnUid(unsigned int uid)
{
    if (g_godOn == 0 || uid == 0) return false;
    const int s = SlotOf(g_god, kGodSlots, kGodProbe, uid);
    if (s < 0) return false;
    const bool on = g_god[s].on != 0;
    return on && (unsigned int)g_god[s].uid == uid;   // the key read again: a slot released or reused meanwhile reads off
}
// MAIN THREAD: 1 changed, 0 already so, -1 no slot (counted)
int GodWrite(unsigned int uid, bool on)
{
    if (!on)
    {
        const int s = SlotOf(g_god, kGodSlots, kGodProbe, uid);
        if (s < 0 || g_god[s].on == 0) return 0;
        SlotRelease(g_god, kGodSlots, kGodProbe, uid);   // ClearValues: off, the count down
        return 1;
    }
    const int s = SlotClaim(g_god, kGodSlots, kGodProbe, uid);
    if (s < 0) { InterlockedIncrement64(&g_godTableFull); return -1; }
    if (g_god[s].on != 0) return 0;
    g_god[s].keptOf = 0;   // the values as they are now are the ones held from here on
    InterlockedExchange(&g_god[s].on, 1);
    InterlockedIncrement(&g_godOn);
    return 1;
}

// par5 (parity P5; parity-audit-characters row 28) - A COPY'S HUNGER IS ITS OWNER'S.
//
// Hunger (MedicalSystem::hunger +0x60) and `fed` (+0x64) never travelled: each copy ran its own hunger clock inside
// its own medicalUpdate (the H012 gate is off by default, so that tick runs) and never ate, so a long-lived copy could
// be knocked out by hunger (reassessCollapseMode -> isHungerKO, which the C2 clock gate does not see) or starve
// (hunger < 0 in medicalUpdate, F973) on one screen only. The owner now reads both into every STATE; the copy writes
// them on arrival (ApplyOwnerHunger) and, because its own tick keeps counting down between STATEs, puts them back
// BEFORE each of its own medicalUpdate calls (HoldOwnerHunger). The copy's hunger then moves only with the owner's.
//
// DETOUR-THREAD RULES (F124): HoldOwnerHunger runs on the AI worker - fixed array, interlocked counters, no lock, no
// allocation, no log. A slot lives as long as the copy (the per-copy word tables above).
const int kOwnerHungerSlots = 4096;   // a power of two
const int kOwnerHungerProbe = 64;     // a lookup gives up after this many slots, so a crowded table never costs a 4096-slot walk per medical tick
struct OwnerHungerSlot
{
    volatile LONG uid; volatile LONG has; volatile float hunger; volatile float fed;
    void ClearValues() { InterlockedExchange(&has, 0); hunger = 0.0f; fed = 0.0f; }
};
OwnerHungerSlot g_ownerHunger[kOwnerHungerSlots];
volatile LONG64 g_hungerCarried   = 0;   // owner: STATEs built with its hunger
volatile LONG64 g_hungerApplied   = 0;   // copy: owner hunger written on STATE arrival
volatile LONG64 g_hungerHeld      = 0;   // copy: its own tick had moved hunger / fed and the hold put the owner's back
volatile LONG64 g_hungerAbsent    = 0;   // copy: a STATE that carried no hunger
volatile LONG64 g_hungerRefused   = 0;   // copy: implausible values, or a STATE for a character this game drives
volatile LONG64 g_hungerTableFull = 0;

void NoteOwnerHunger(unsigned int uid, float hunger, float fed)
{
    if (uid == 0) return;
    const int at = SlotClaim(g_ownerHunger, kOwnerHungerSlots, kOwnerHungerProbe, uid);
    if (at < 0) { InterlockedIncrement64(&g_hungerTableFull); return; }
    OwnerHungerSlot& s = g_ownerHunger[at];
    s.hunger = hunger;
    s.fed = fed;
    InterlockedExchange(&s.has, 1);
}

bool OwnerHunger(unsigned int uid, float* hunger, float* fed)
{
    const int at = SlotOf(g_ownerHunger, kOwnerHungerSlots, kOwnerHungerProbe, uid);
    if (at < 0) return false;                     // the owner sent no hunger for this copy (or the copy was removed)
    const OwnerHungerSlot& s = g_ownerHunger[at];
    if (s.has == 0) return false;
    const float h = s.hunger, f = s.fed;
    if (s.has == 0 || (unsigned int)s.uid != uid) return false; // released (has goes to 0 before the values) or reused while it was read
    *hunger = h;
    *fed = f;
    return true;
}

// AI WORKER (the medical detour). A copy only; the caller has already decided that.
void HoldOwnerHunger(unsigned int uid, MedicalSystem* self)
{
    float h = 0.0f, f = 0.0f;
    if (!OwnerHunger(uid, &h, &f)) return;       // nothing from the owner yet: the engine's own value stands
    if (self->hunger != h || self->fed != f)
    {
        self->hunger = h;
        self->fed = f;
        InterlockedIncrement64(&g_hungerHeld);
    }
}

// Owner side, MAIN THREAD: {hunger, fed} of a character this game drives into hg[2]; 0 = not readable (not carried).
const float* HungerOfOwned(unsigned int uid, float* hg)
{
    ::Character* c = FindSpawned(uid);
    if (c == 0) return 0;
    MedicalSystem* med = (MedicalSystem*)((char*)c + kMedicalOffset);
    if (!PlausiblePtr(med)) return 0;
    hg[0] = med->hunger;
    hg[1] = med->fed;
    if (!coopstate::HungerPlausible(hg[0], hg[1])) return 0;
    InterlockedIncrement64(&g_hungerCarried);
    return hg;
}

void GodMedicalStep(MedicalSystem* self, float frameTime, unsigned int uid, bool own);   // below, with the body parts' offsets
void KoHoldBeforeTick(unsigned int uid, MedicalSystem* self, float frameTime);   // T-540 D1: below, with the owner's knocked-out word

// The detour. MEASURES AND PASSES THROUGH - it must not change a single value, or the
// drift rate this run exists to measure would be the drift rate of our own interference.
// (Since then it holds a copy's hunger (par5) and, T-540 D1, keeps a copy's knockout running while its owner says knocked out.)
void detour_medicalUpdate(MedicalSystem* self, float frameTime)
{
    InterlockedIncrement64(&g_medCalls);
    if (g_medThreadId == 0)
        InterlockedExchange(&g_medThreadId, (LONG)::GetCurrentThreadId());

    // Attribute per entity. FindSpawnedUid is a flat-array scan - no allocation, no lock,
    // already proven safe from the combat detour on an unmeasured thread.
    const void* owner = (const void*)((const char*)self - kMedicalOffset);
    unsigned int uid = FindSpawnedUid(owner);
    if (uid != 0)
    {
        if (net::IsUidMineAnyThread(uid))
        {
            InterlockedIncrement64(&g_medCallsOurs);   /* O1: the medical detour's thread is not measured to be main */
            if (GodOnUid(uid))
            {   /* /god: no hunger and no worse health - the engine's tick runs, and what it took is put back */
                const float hunger = self->hunger;
                GodMedicalStep(self, frameTime, uid, true);
                if (self->hunger < hunger) { self->hunger = hunger; InterlockedIncrement64(&g_godHungerHeld); }
                return;
            }
        }
        else
        {
            InterlockedIncrement64(&g_medCallsTheirs);

            // H012 / F150 - THE THIRD PUPPET GATE.
            //
            // A replicated character on this instance is a PUPPET. This project already
            // established that a puppet must stop DECIDING (AI::periodicUpdate, F059-F061) and
            // stop LOCOMOTING on its own (threadedUpdate, F047/F052/F058). Medicine is the third
            // system and it was never gated - so the peer has been running a full medical
            // simulation for a character it does not own, and COMPETING with the authority.
            //
            // T048 measured that competition directly: our `unconcious` write lands, and the
            // peer's engine reverts it within 17-128 ms (median 85). It even reached knockouts
            // the authority never had, while we were actively pushing the opposite value. Three
            // attempts to out-write a running simulation have now failed; this removes the
            // simulation instead.
            //
            // Detour-thread rules (F124: this is the AI worker): a pointer compare and an
            // ownership lookup, both of which this function already did as measurement.
            // par5 (parity P5): the owner's hunger, put back before the copy's own tick can move it.
            HoldOwnerHunger(uid, self);
            if (g_medGate)
            {
                InterlockedIncrement64(&g_medGated);
                return;      // the authority's STATE is the only thing that moves this character
            }
            // T-540 D1 (F1882 / F1883): the engine's tick below counts the wake clock down and, at 0, the copy wakes on its own -
            // before its owner. While the owner's word says knocked out, the clock is raised first so this tick leaves it above 0.
            KoHoldBeforeTick(uid, self, frameTime);
            if (GodOnUid(uid)) { GodMedicalStep(self, frameTime, uid, false); return; }
        }
    }

    orig_medicalUpdate(self, frameTime);
}

// C2 (read-KO 2026-09-22) - A COPY STARTS A KNOCKOUT CLOCK ONLY WHEN ITS OWNER SAYS IT IS KNOCKED OUT.
//
// The copy's wake-up clock is MedicalSystem::knockoutClock (+0xA0; Character+0x4F8). Three engine functions
// start it - startKnockoutTimer 0x643D40 and knockout(float) 0x643EF0 (medical.md 'The knockout revert,
// localised'; both RVAs resolved through Steam_1.0.65.br, MedicalSystem slots 34 and 35), gated here, and
// reassessCollapseMode 0x648890, which writes it itself when the starvation roll says yes (gated at the roll:
// detour_starvationRoll) - and reassessCollapseMode keeps the character unconscious while 0 < knockoutClock. On a PUPPET (this game's copy of
// a character the other game drives) the engine's own rolls - a replayed hit among them (T250: the copy went
// down ~144 ms after a hit its owner only stumbled from) - would start that clock by themselves.
// So for a puppet these two run ONLY when:
//   - the owner's latest STATE says it is knocked out (the latch ApplyLatch applied: `unconcious` set, or a
//     wake-up clock still running), or
//   - this very thread is inside ApplyState applying the owner's STATE (ApplyingOwnerState).
// Otherwise the call returns without starting anything and is counted (puppetKoRefused; puppetKoAwaitingOwner for a sneak
// knockout whose victim's own game applies the knockout). Characters this game
// drives, and every character in a lone game (no uid), take the engine's path untouched.
// ApplyLatch itself calls NEITHER function - it writes `unconcious` and `knockoutClock` directly - so the
// owner's own knockout still reaches the copy exactly as before. Nothing here writes a medical field or a prone
// state (H012 refuted, F147/F150): the gate only declines to START a clock.
//
// DETOUR-THREAD RULES (F124: the medical tick runs on the AI worker): no allocation, no lock, no log - fixed
// arrays and interlocked counters only; refusals are logged later from the main thread (DrainKoRefusals).
typedef void (*StartKoTimerFn)(MedicalSystem*);
typedef void (*KnockoutFn)(MedicalSystem*, float);
StartKoTimerFn orig_startKnockoutTimer = 0;
KnockoutFn     orig_knockout           = 0;

// The owner's latest word per puppet uid (a per-copy word table, above: a slot lives as long as the copy). Written from
// ApplyLatch, read from the detours. A uid not found = the owner has not said "knocked out" = refuse - the conservative
// answer, since the owner's real knockout arrives by STATE anyway.
const int kOwnerKoSlots = 4096;   // a power of two
const int kOwnerKoProbe = 64;     // as the hunger table: a lookup gives up after this many slots
// T-540 D1: the same slot carries the owner's latest STATE prone (read by the 'safe to get up' detour off the main thread - the
// get-up watch's own copy, g_getup in spawn.cpp, is a main-thread map) and whether the knockout hold is on for the copy.
struct OwnerKoSlot
{
    volatile LONG uid; volatile LONG ko; volatile LONG prone; volatile LONG held;
    volatile LONG gone;   // the owner's game is gone and the copy was left to this game's engine (CopyKoWordOwnerGone); a new owner's word ends it
    void ClearValues() { InterlockedExchange(&ko, 0); InterlockedExchange(&prone, 0); InterlockedExchange(&held, 0); InterlockedExchange(&gone, 0); }
};
OwnerKoSlot g_ownerKo[kOwnerKoSlots];
volatile LONG64 g_ownerKoTableFull = 0;

// T-540 D1 counters and the capped hold lines (the first kKoHoldLines starts and ends, together).
volatile LONG64 g_koHoldTicks = 0;           // ticks whose wake clock the hold raised
volatile LONG64 g_koHoldStarts = 0;          // holds begun: the copy's own countdown would have ended its knockout while the owner says knocked out
volatile LONG64 g_koHoldEndAwake = 0;        // ended by the owner's word: awake
volatile LONG64 g_koHoldEndForgot = 0;       // ended because the copy's words were forgotten (copy removed, or its ownership moved)
volatile LONG64 g_koHoldEndOwnerGone = 0;    // ended because the owner's game is gone and the copy was withdrawn, not removed
volatile LONG64 g_koHoldUndone = 0;          // fold 1 R2: a raise taken back - the owner's awake word landed while it was written
volatile LONG64 g_getupAskedCopy = 0;        // 'safe to get up' asked for a copy
volatile LONG64 g_getupNotSafe = 0;          // ... answered 'not safe' where the engine said safe: the owner plays dead
const int kKoHoldLines = 20;
struct KoHoldStart { volatile LONG ready; unsigned int uid; float clock; float raiseTo; };
KoHoldStart g_koHoldStart[kKoHoldLines];
volatile LONG g_koHoldStartTaken = 0;
int g_koHoldStartDrained = 0;   // main thread only
int g_koHoldLinesOut = 0;       // main thread only: hold lines printed (starts + ends)

void DrainKoHolds();   // below: main-thread lines for the holds begun on the AI worker
const char* const kKoHoldEndWhy[] = { "", "the owner's latest word says awake", "its copy words were forgotten (copy removed, or ownership moved)",
                                      "the owner's game is gone and the copy was withdrawn" };

// MAIN THREAD. A hold on uid ends (why: 1 awake, 2 forgotten, 3 owner gone): counted, and one of the capped lines. ownerKo / ownerProne:
// the owner's word as the slot held it when the hold ended (fold 1 R5: the real word, not a fixed 0).
void KoHoldEnded(unsigned int uid, int why, int ownerKo, int ownerProne)
{
    if (why == 1) InterlockedIncrement64(&g_koHoldEndAwake);
    else if (why == 2) InterlockedIncrement64(&g_koHoldEndForgot);
    else InterlockedIncrement64(&g_koHoldEndOwnerGone);
    DrainKoHolds();   // its start line first
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((sw_qd = QuietLogDecide(&s_rlKoHoldLinesOut, "[KOHOLD] release uid", (unsigned long long)(uid), SW_UIDKEY)) == kLogGateDrop) return;
    ++g_koHoldLinesOut;
    RateLogOut(sw_qd, "[KOHOLD] release uid=" + N(uid) + ": " + kKoHoldEndWhy[why] + " (owner's word ko=" + N((long long)ownerKo) + ", owner prone=" + N((long long)ownerProne)
             + ") - the copy's own engine wakes it from here (line " + N((long long)g_koHoldLinesOut) + " of at most " + N((long long)kKoHoldLines) + ")");
}

volatile LONG   g_applyingOwnerThread = 0;   // the thread inside ApplyState right now (0 = none)

volatile LONG64 g_puppetKoRefused         = 0;
volatile LONG64 g_puppetKoAllowedOwner    = 0;   // the owner's latest STATE says knocked out
volatile LONG64 g_puppetKoAllowedApplying = 0;   // called from inside ApplyState itself
volatile LONG64 g_puppetKoRefusedRebuild  = 0;   // crash1c (R2c): refused because a body rebuild is in flight on the copy
volatile LONG64 g_puppetKoAwaitingOwner   = 0;   // refused too: a sneak knockout's own knockout of a copy whose owner applies it
// detour_starvationRoll, a yes of the engine's starvation roll on a copy:
volatile LONG64 g_starveRefused           = 0;   // refused: the owner's latest STATE does not say knocked out
volatile LONG64 g_starveLetKo             = 0;   // let through: the owner's latest STATE says knocked out
volatile LONG64 g_starveRefusedRebuild    = 0;   // refused: he says so, but a body rebuild is in flight on the copy
volatile LONG64 g_starveOwnerGone         = 0;   // let through: the owner's game is gone
volatile LONG64 g_starveUnsure            = 0;   // let through: 'not mine' was no proof at that moment

// The refusals, for the main thread to log (T-1546 e: a ring of kKoRefusalLog slots the drain empties; a refusal that finds its slot
// still unread is counted only): uid, which function (3 = the starvation roll, its argument the hunger), its argument, and the clock
// as it stood. The engine computes the timer INSIDE these functions (floor 3.0 s) - startKnockoutTimer takes no
// argument and knockout takes a 0..1 skill - so the timer it would have set does not exist before the call;
// the argument and the current clock are what a refusal can honestly show.
const int kKoRefusalLog = 16;
// A sneak knockout's own knockout of a copy (awaitReq != 0) is logged AWAITING STATE instead.
struct KoRefusal { volatile LONG ready; LONG seq; unsigned int uid; int fn; float arg; float timerNow; unsigned int awaitReq; };
KoRefusal g_koRefusal[kKoRefusalLog];
volatile LONG g_koRefusalTaken  = 0;
int           g_koRefusalLogged = 0;   // main thread only

void KoRefusalPush(unsigned int uid, int fn, float arg, float timerNow, unsigned int awaitReq)   // ANY THREAD
{
    const LONG seq = InterlockedIncrement(&g_koRefusalTaken) - 1;
    KoRefusal& r = g_koRefusal[(unsigned long)seq % (unsigned long)kKoRefusalLog];
    if (InterlockedCompareExchange(&r.ready, 2, 0) != 0) return;   /* T-1546 e: a free ring slot (2 = being written, 1 = ready, 0 = free) */
    r.seq = seq; r.uid = uid; r.fn = fn; r.arg = arg; r.timerNow = timerNow; r.awaitReq = awaitReq;
    InterlockedExchange(&r.ready, 1);
}

void NoteOwnerKo(unsigned int uid, bool ko)
{
    if (uid == 0) return;
    const int at = SlotClaim(g_ownerKo, kOwnerKoSlots, kOwnerKoProbe, uid);
    if (at < 0) { InterlockedIncrement64(&g_ownerKoTableFull); return; }
    InterlockedExchange(&g_ownerKo[at].ko, ko ? 1 : 0);
    InterlockedExchange(&g_ownerKo[at].gone, 0);
    // T-540 D1: the owner's awake word ends a hold (the next tick raises nothing; the copy's own clock runs out).
    if (!ko && InterlockedCompareExchange(&g_ownerKo[at].held, 0, 1) == 1) KoHoldEnded(uid, 1, 0, (int)g_ownerKo[at].prone);
}

// T-540 D1: the owner's latest STATE prone for this copy (ApplyState). MAIN THREAD (the writer of every slot).
void NoteOwnerProne(unsigned int uid, int prone)
{
    if (uid == 0) return;
    const int at = SlotClaim(g_ownerKo, kOwnerKoSlots, kOwnerKoProbe, uid);
    if (at < 0) { InterlockedIncrement64(&g_ownerKoTableFull); return; }
    InterlockedExchange(&g_ownerKo[at].prone, (LONG)prone);
}

// T-540 D1: the owner's latest STATE prone; 0 = none heard (or the copy removed). ANY THREAD.
int OwnerLastProne(unsigned int uid)
{
    const int at = SlotOf(g_ownerKo, kOwnerKoSlots, kOwnerKoProbe, uid);
    if (at < 0) return 0;
    const LONG p = g_ownerKo[at].prone;
    return (unsigned int)g_ownerKo[at].uid == uid ? (int)p : 0;   // released (or reused) while it was read: none
}

bool OwnerSaysKo(unsigned int uid);   // T-540 D1: below - the owner's latest knocked-out word, ANY THREAD

// T-540 D1 (1) - see kohold.h. AI WORKER (the medical detour), a copy only (the caller decided that with the ownership test
// PuppetKoAllowed uses). While the owner's latest word says knocked out and the copy is in a running knockout, the wake clock is
// raised so the engine's tick leaves it above 0 and its collapse check keeps the copy unconscious. It never starts a knockout
// (a clock at 0 is left alone), so the knockdown waits (KnockdownWaitsNow, the rebuild refusal) stay the only road down. Ends:
// the owner's awake word (NoteOwnerKo), the copy's words forgotten (MedicalForgetCopy: removed, or ownership moved - and a uid
// this game drives never reaches here), the owner's game gone (CopyKoWordOwnerGone). Interlocked only; no log here.
void KoHoldBeforeTick(unsigned int uid, MedicalSystem* self, float frameTime)
{
    const int at = SlotOf(g_ownerKo, kOwnerKoSlots, kOwnerKoProbe, uid);
    if (at < 0) return;                                        // no word from the owner: the engine's own tick
    float raiseTo = 0.0f;
    const float clock = self->knockoutClock;
    if (!kohold::HoldRaise(true, OwnerSaysKo(uid), self->dead, clock, frameTime, &raiseTo)) return;
    // fold 1 R2: the main thread's ApplyLatch may lay the owner's awake word (NoteOwnerKo) and then its clock between the read above
    // and this write. The raise is a compare-exchange against the value read (a clock the main thread wrote meanwhile is kept), and
    // the word is asked again after it: now awake = the raise is taken back if it still stands (an awake STATE whose clock is spent
    // writes no clock, ApplyLatch's range guard). An awake word that lands after the last check below leaves the raised clock
    // standing for one tick at most: the next tick raises nothing, so the copy wakes at most one floor (0.1 s) late.
    volatile LONG* const clk = (volatile LONG*)&self->knockoutClock;
    LONG readBits = 0, raiseBits = 0;
    memcpy(&readBits, &clock, 4);
    memcpy(&raiseBits, &raiseTo, 4);
    if (InterlockedCompareExchange(clk, raiseBits, readBits) != readBits) return;   // the main thread wrote the clock meanwhile
    if (!OwnerSaysKo(uid))
    {
        InterlockedCompareExchange(clk, readBits, raiseBits);   // the word turned awake meanwhile: the raise taken back
        InterlockedIncrement64(&g_koHoldUndone);
        return;
    }
    InterlockedIncrement64(&g_koHoldTicks);
    if (InterlockedCompareExchange(&g_ownerKo[at].held, 1, 0) != 0) return;   // already held
    if ((unsigned int)g_ownerKo[at].uid != uid)
    {   // fold 1 R3: the slot was released (or reused) meanwhile - not this copy's hold; starts stay equal to the ends
        InterlockedCompareExchange(&g_ownerKo[at].held, 0, 1);
        return;
    }
    InterlockedIncrement64(&g_koHoldStarts);
    // fold 2 S3: the word asked once more now that the hold is marked - an awake word (or a slot release: ClearValues zeroes the
    // word before the key goes, medical.cpp SlotRelease) that landed after the check above would otherwise leave this mark with no
    // end. Awake now: the mark is taken back here and counted as ended by the awake word (no line - this is the AI worker), and
    // the raise with it. If the main thread's NoteOwnerKo took the mark first, it counted the end itself.
    if (!OwnerSaysKo(uid))
    {
        if (InterlockedCompareExchange(&g_ownerKo[at].held, 0, 1) == 1) InterlockedIncrement64(&g_koHoldEndAwake);
        InterlockedCompareExchange(clk, readBits, raiseBits);
        InterlockedIncrement64(&g_koHoldUndone);
        return;
    }
    const LONG slot = InterlockedIncrement(&g_koHoldStartTaken) - 1;
    if (slot < kKoHoldLines)
    {
        KoHoldStart& r = g_koHoldStart[slot];
        r.uid = uid; r.clock = clock; r.raiseTo = raiseTo;
        InterlockedExchange(&r.ready, 1);
    }
}

// MAIN THREAD. The holds begun since the last call, as capped lines.
void DrainKoHolds()
{
    while (g_koHoldStartDrained < kKoHoldLines && g_koHoldStart[g_koHoldStartDrained].ready)
    {
        const KoHoldStart& r = g_koHoldStart[g_koHoldStartDrained];
        ++g_koHoldStartDrained;
        if (g_koHoldLinesOut >= kKoHoldLines) continue;
        ++g_koHoldLinesOut;
        DebugLog("[KOHOLD] start uid=" + N(r.uid) + ": the owner's latest word says knocked out (ko=1) and the copy's own wake clock ("
                 + F2(r.clock) + ") was about to run out - held above 0 (" + F2(r.raiseTo) + " before the tick) until the owner's awake word (line "
                 + N((long long)g_koHoldLinesOut) + " of at most " + N((long long)kKoHoldLines) + ")");
    }
}

bool OwnerSaysKo(unsigned int uid)
{
    const int at = SlotOf(g_ownerKo, kOwnerKoSlots, kOwnerKoProbe, uid);
    if (at < 0) return false;                     // the owner sent no STATE for this copy (or the copy was removed)
    const bool ko = g_ownerKo[at].ko != 0;
    return ko && (unsigned int)g_ownerKo[at].uid == uid;   // released (or reused) while it was read: not knocked out
}

// true = let the engine start its clock. fn: 1 = startKnockoutTimer(), 2 = knockout(float). ret: the engine caller's return
// address (0 when not known).
// The puppet test is the one detour_medicalUpdate uses: a replicated uid that this game does not own.
bool PuppetKoAllowed(MedicalSystem* self, int fn, float arg, unsigned long long ret)
{
    const void* owner = (const void*)((const char*)self - kMedicalOffset);
    unsigned int uid = FindSpawnedUid(owner);
    if (uid != 0 && net::IsUidMineAnyThread(uid) && GodOnUid(uid))
    {   // T-1205 /god: this game's own god character is never knocked out
        InterlockedIncrement64(&g_godKoRefused);
        return false;
    }
    if (uid == 0 || net::IsUidMineAnyThread(uid)) return true;   // ours, or not replicated at all (a lone game). O1-b: any thread
    // crash1c (review-crash1b R2c): never while a body rebuild is in flight on this copy - the rebuild would then run on the
    // limp body (T293 / T323). Checked before both allow branches; the owner's knockout still arrives by STATE, held by
    // KnockdownMustWait until the rebuild has run.
    if (coop::CopyRebuildInFlightAny((::Character*)owner) != 0)
    {
        InterlockedIncrement64(&g_puppetKoRefusedRebuild);
        return false;
    }
    if (g_applyingOwnerThread != 0 && g_applyingOwnerThread == (LONG)::GetCurrentThreadId())
    {
        InterlockedIncrement64(&g_puppetKoAllowedApplying);
        return true;
    }
    if (OwnerSaysKo(uid))
    {
        InterlockedIncrement64(&g_puppetKoAllowedOwner);
        return true;
    }

    // A sneak knockout this game rolled (or was told) KNOCKED OUT: the victim's own game applies the knockout and its STATE brings
    // the copy down - refused here too, counted and logged apart from a refusal.
    const unsigned int awaitReq = (fn == 2) ? EffectKoAwaitingReq(ret, uid) : 0u;
    if (awaitReq != 0) InterlockedIncrement64(&g_puppetKoAwaitingOwner);
    else InterlockedIncrement64(&g_puppetKoRefused);
    KoRefusalPush(uid, fn, arg, self->knockoutClock, awaitReq);
    return false;
}

// T-540 D1 (2) - 'SAFE TO GET UP' FOR A COPY COMES FROM ITS OWNER.
// Character 0x5C99C0 (row Character_isItSafeToGetUp; 1.0.68 0x5CA450) is called only from the get-up branch of
// threadedUpdatePeriodic 0x5CF620 (decomp_5cf620.txt:185-194): a limp body at prone 3 or 4 with unconscious and dead 0 plays dead
// (prone 3) on 'no', else stands - and it asks again on every pass while the prone is 3. On a copy that let its engine stand it
// after every owner STATE that put it to playing dead (F1883). For a copy (the ownership test first) the answer is 'not safe'
// while its owner's latest STATE prone is 3; otherwise the engine's own answer. OFF THE MAIN THREAD (0x5CF620, world-states.md):
// the uid lookup, the any-thread word table and interlocked counters only.
typedef bool (*SafeGetUpFn)(void*);
SafeGetUpFn orig_isItSafeToGetUp = 0;

bool detour_isItSafeToGetUp(void* character)
{
    const unsigned int uid = FindSpawnedUid(character);
    const bool isCopy = uid != 0 && !net::IsUidMineAnyThread(uid);   // ours, or a lone game's character: the engine's answer
    const bool engine = orig_isItSafeToGetUp(character);
    if (!isCopy) return engine;
    InterlockedIncrement64(&g_getupAskedCopy);
    const bool answer = kohold::SafeToGetUpAnswer(true, engine, OwnerLastProne(uid));
    if (answer != engine) InterlockedIncrement64(&g_getupNotSafe);
    return answer;
}

void InstallCopyGetupAnswer()
{
    intptr_t fn = (intptr_t)coop::AddrAbs(kT540SafeGetUp);
    if (fn == 0)
    {
        ErrorLog("[KOHOLD] isItSafeToGetUp resolved to 0 - a copy's get-up answer is NOT taken from its owner");
        return;
    }
    coop::HookStatus st = coop::AddHook((void*)fn, (void*)&detour_isItSafeToGetUp, (void**)&orig_isItSafeToGetUp);
    DebugLog(std::string("[KOHOLD] isItSafeToGetUp AddHook ") + (st == coop::SUCCESS ? "SUCCESS" : "FAILED")
             + " - a copy plays dead while its owner does; its knockout is held while its owner's word says knocked out");
}

// A COPY COLLAPSES FROM HUNGER ONLY WHEN ITS OWNER'S GAME SAYS SO.
// The starvation roll 0x643890 (row MedicalSystem_starvationRoll) answers yes always below hunger 0.10, and below a line that falls with
// toughness whenever the wait drawn at its last yes (nextKnockoutAt) is over. The collapse check 0x648890 takes a yes as a knockout: it
// sets `unconcious`, writes the wake clock and drops the body itself, through neither function gated above. The roll's yes is refused
// for a copy, whoever asks (the collapse check, applyDamage, three AI 'is it able' tests, the character panel's text), unless the
// owner's latest word says knocked out: his clock can touch 0 before his next check renews it, and a STATE that leaves then would let
// the copy stand up. A clock the copy's roll writes meanwhile lasts until his next STATE: ApplyLatch lays his own over it, and his
// awake word carries 0. The rest of the collapse check stays the
// copy's own: it lays the limp body down for the owner's clock, and blood loss and collapsed parts, which carry no clock, it works out
// from the owner's own blood and wounds. The engine's roll runs first, so its own notes of the last yes (+0x150, +0x158) stay fresh
// for a character that passes to this game. ANY THREAD: the uid lookup, the word table, counters, the refusal ring.
typedef bool (*StarveRollFn)(MedicalSystem*);
StarveRollFn orig_starvationRoll = 0;

bool OwnerGameGone(unsigned int uid)   // ANY THREAD
{
    const int at = SlotOf(g_ownerKo, kOwnerKoSlots, kOwnerKoProbe, uid);
    if (at < 0) return false;
    const bool gone = g_ownerKo[at].gone != 0;
    return gone && (unsigned int)g_ownerKo[at].uid == uid;   // released (or reused) while it was read: not gone
}

bool detour_starvationRoll(MedicalSystem* self)
{
    if (!orig_starvationRoll(self)) return false;
    const void* who = (const void*)((const char*)self - kMedicalOffset);
    const unsigned int uid = FindSpawnedUid(who);
    if (uid == 0 || net::IsUidMineAnyThread(uid)) return true;   // ours, or a lone game's character: the engine's answer
    if (!net::OwnedMirrorExactAnyThread())
    {
        InterlockedIncrement64(&g_starveUnsure);
        return true;
    }
    const bool gone = OwnerGameGone(uid), ownerKo = OwnerSaysKo(uid);
    const bool rebuild = ownerKo && coop::CopyRebuildInFlightAny((::Character*)who) != 0;   // as PuppetKoAllowed: never onto a body being rebuilt
    const bool answer = kohold::StarveRollAnswer(true, true, gone, rebuild, ownerKo);
    if (gone) InterlockedIncrement64(&g_starveOwnerGone);
    else if (rebuild) InterlockedIncrement64(&g_starveRefusedRebuild);
    else if (ownerKo) InterlockedIncrement64(&g_starveLetKo);
    else
    {
        InterlockedIncrement64(&g_starveRefused);
        KoRefusalPush(uid, 3, self->hunger, self->knockoutClock, 0);
    }
    return answer;
}

void InstallCopyStarveGate()
{
    const intptr_t fn = (intptr_t)coop::AddrAbs(kStarveRollRva);
    if (fn == 0)
    {
        ErrorLog("[KNOCKOUT] the starvation roll resolved to 0 - a copy's hunger collapse is NOT taken from its owner");
        return;
    }
    const coop::HookStatus st = coop::AddHook((void*)fn, (void*)&detour_starvationRoll, (void**)&orig_starvationRoll);
    DebugLog(std::string("[KNOCKOUT] starvation roll AddHook ") + (st == coop::SUCCESS ? "SUCCESS" : "FAILED")
             + " - a copy collapses from hunger only by its owner's word");
}

void detour_startKnockoutTimer(MedicalSystem* self)
{
    if (!PuppetKoAllowed(self, 1, 0.0f, 0)) return;   // refused: no clock started on this copy
    orig_startKnockoutTimer(self);
    coop::LeadNoteChar((const char*)self - kMedicalOffset, 0);   /* T-1442 step 6: after the original - its squad's leader announcement may change */
}

void detour_knockout(MedicalSystem* self, float skill01)
{
    const unsigned long long ret = (unsigned long long)(uintptr_t)_ReturnAddress();   // first: which engine call is knocking out
    if (!PuppetKoAllowed(self, 2, skill01, ret)) return;   // refused: no clock started on this copy
    orig_knockout(self, skill01);
    coop::LeadNoteChar((const char*)self - kMedicalOffset, 0);   /* T-1442 step 6: after the original - its squad's leader announcement may change */
    coop::StoreNoteHurt((const char*)self - kMedicalOffset, coop::kHurtWhyKnockout);   /* T-1429 (F2378 step 2): a knockout marks the record of a squad this game writes that holds it (queued off the main thread) */
}

void InstallPuppetKoGate()
{
    intptr_t st = (intptr_t)coop::AddrAbs(kMig3StartKnockoutTimer);
    intptr_t ko = (intptr_t)coop::AddrAbs(kMig3Knockout);
    if (st == 0 || ko == 0)
    {
        ErrorLog("[KNOCKOUT] startKnockoutTimer/knockout resolved to 0 - puppet knockout gate NOT installed");
        return;
    }
    coop::HookStatus a =
        coop::AddHook((void*)st, (void*)&detour_startKnockoutTimer, (void**)&orig_startKnockoutTimer);
    coop::HookStatus b =
        coop::AddHook((void*)ko, (void*)&detour_knockout, (void**)&orig_knockout);
    DebugLog(std::string("[KNOCKOUT] puppet knockout gate: startKnockoutTimer AddHook ")
             + (a == coop::SUCCESS ? "SUCCESS" : "FAILED")
             + ", knockout AddHook " + (b == coop::SUCCESS ? "SUCCESS" : "FAILED"));
}

// C2-b (read-damage 2026-09-22) - A COPY TAKES NO ENGINE DAMAGE OF ITS OWN.
//
// Why (T250 1664, read-damage; Confirmed by Ghidra xrefs): the hit this game replays on a copy (combat.cpp
// orig_hitByMelee -> 0x439150; a ranged hit, 0x4398F0, takes the same road) calls addWound 0x64FE40, which
// applies armour and then calls MedicalSystem::applyDamage 0x64E870 - the call that returns to 0x65060C.
// applyDamage is what subtracts part health and blood and, below its thresholds, sets `unconcious` (+0x161) /
// bloodLossShock (+0x163), calls startKnockoutTimer and queues the ragdoll request (0x5CB2D0): the copy's fall
// ~144 ms after a hit its owner only stumbled from. The hit reaction animation, the sounds, the blood effect and
// the decal are decided OUTSIDE 0x64E870 on the same armour-reduced numbers, so skipping it removes the copy's
// own damage and nothing a player sees of the hit.
//
// So for a copy - a uid this game does not drive (FindSpawnedUid + !net::IsUidMineAnyThread, the knockout gate's lookup)
// - applyDamage is skipped when, and only when, it was called from the hit path (return RVA 0x65060C). Every
// other call runs the original unchanged: characters this game drives, every character in a lone game (uid 0),
// and applyDamage's only other caller, MedicalSystem::load 0x64F0B0 (return 0x64F616), which restores a saved
// character's wounds and must be left alone.
//
// A copy's health comes ONLY from its owner: ApplyHealth, the STATE snapshot and ApplyLatch write the medical
// fields directly and call none of this. The startKnockoutTimer / knockout gate and the starvation roll's gate above
// STAY - the copy's own engine reaches those without passing through applyDamage.
//
// Both callers reach 0x64E870 through the jump thunk 0x290AA (a bare E9, no frame of its own), so
// _ReturnAddress() here is the caller's return address. DETOUR-THREAD RULES as above: no allocation, no lock, no
// log - interlocked counters only, reported on the [MEDICAL] REPORT line.
unsigned long long kApplyDamageRva = 0; static coop::AddrReg kApplyDamageRva_reg("ApplyDamage", &kApplyDamageRva);   /* P8h: the address table fills this. Steam_1.0.65 0x64E870 */   /* MedicalSystem::applyDamage */
unsigned long long kApplyDamageHitRetRva = 0; static coop::AddrReg kApplyDamageHitRetRva_reg("ApplyDamageHitRet", &kApplyDamageHitRetRva);   /* P8h: the address table fills this. Steam_1.0.65 0x65060C */   /* addWound's applyDamage call returns here */

typedef void (*ApplyDamageFn)(MedicalSystem*, void*, float*, char, char, unsigned long long);
ApplyDamageFn orig_applyDamage = 0;
uintptr_t     g_dmgBase        = 0;   /* image base, written once before the hook exists */

volatile LONG64 g_copyDamageSkipped           = 0;   /* hit path, a copy: the engine's own damage NOT applied */
volatile LONG64 g_copyDamagePassedMine        = 0;   /* hit path, ours or not replicated (uid 0): original ran */
volatile LONG64 g_copyDamagePassedOtherCaller = 0;   /* any other caller (MedicalSystem::load among them): original ran */

void detour_applyDamage(MedicalSystem* self, void* part, float* dmg, char a4, char a5, unsigned long long a6)
{
    const uintptr_t ret = (uintptr_t)_ReturnAddress();   /* FIRST, before anything can disturb the frame */
    if (g_dmgBase == 0 || ret < g_dmgBase || ret - g_dmgBase != (uintptr_t)kApplyDamageHitRetRva)
    {
        InterlockedIncrement64(&g_copyDamagePassedOtherCaller);
        orig_applyDamage(self, part, dmg, a4, a5, a6);
        return;
    }
    const void* who = (self != 0) ? *(void* const*)((const char*)self + 0xE0) : 0;   /* the owning Character */
    const unsigned int uid = (who != 0) ? FindSpawnedUid(who) : 0;
    if (uid != 0 && !net::IsUidMineAnyThread(uid))   /* O1-b: hits and ranged hits can run on an AI worker */
    {
        InterlockedIncrement64(&g_copyDamageSkipped);   /* its health arrives from the owner instead */
        return;
    }
    if (GodOnUid(uid))
    {   /* T-1205 /god: this game's own god character takes no damage (a copy returned above) */
        InterlockedIncrement64(&g_godDamageSkipped);
        return;
    }
    InterlockedIncrement64(&g_copyDamagePassedMine);
    // K2 (decision 61 follow-up): a character this game drives (uid != 0) that goes conscious ->
    // unconscious (+0x161 0 -> 1) inside this call was knocked down BY THIS HIT - applyDamage sets the byte
    // and queues the fall 0x5CB2D0(c,1,1) at 0x64EAB6 / 0x64EB0A. The hit hook armed a slot for this
    // thread; NoteKnockEdgeAnyThread marks it (no lock, no allocation).
    const bool k2Watch = (uid != 0 && self != 0 && who != 0);
    const unsigned char k2Before = k2Watch ? *((const unsigned char*)self + 0x161) : 1;
    orig_applyDamage(self, part, dmg, a4, a5, a6);
    if (k2Watch && k2Before == 0 && *((const unsigned char*)self + 0x161) != 0)
        NoteKnockEdgeAnyThread(who);
}

void InstallCopyDamageSkip()
{
    if (kApplyDamageRva == 0 || kApplyDamageHitRetRva == 0)
    {
        ErrorLog("ApplyDamage / ApplyDamageHitRet not in the address table - copy damage skip NOT installed");
        return;
    }
    g_dmgBase = (uintptr_t)::GetModuleHandleA(0);
    coop::HookStatus st = coop::AddHook((void*)(g_dmgBase + (uintptr_t)kApplyDamageRva),
                                                  (void*)&detour_applyDamage, (void**)&orig_applyDamage);
    DebugLog(std::string("copy damage skip: applyDamage 0x64E870 AddHook ")
             + (st == coop::SUCCESS ? "SUCCESS" : "FAILED")
             + " (skipped only for a copy, only on the hit path, return 0x65060C)");
}

// A MEDIC'S WORK ON A COPY, AS THE ENGINE DOES IT. The per-part treatment step (table row MedTreatParts; applyFirstAid calls it at
// 0x64D970, the medic task after its applyFirstAid call - Steam 1.0.68 addresses) raises each treated part's bandageLevel
// (HealthPartStatus +0x48). A robotic part turns bandage into health about 250x faster than flesh, so the half-second sample in
// spawn.cpp TreatTick can miss a robotic part's repair, which turns into health within a frame or two. This hook records what each
// call added, per part, when the PATIENT is a copy (a replicated character this game does not own) and the MEDIC is this game's own
// (a replicated character this game owns); TreatTick sends a part the sample did not see rise as that amount alone, once. The
// engine's drain does not run inside this step, so after - before is the treatment itself.
// Signature: bool (al) step(MedicalSystem* rcx, float skill xmm1, Item* kit r8, float timeStep xmm3, Character* medic [rsp+0x28]) -
// applyFirstAid's call site loads exactly these (0x64D95E-0x64D96B), the step reads the 5th argument at [rsp+0xD0] after its
// 0xA8-byte frame and calls a virtual on it, and items.cpp CcFirstAidFn (applyFirstAid itself) has the same shape.
// DETOUR-THREAD RULES: a medic's work can run on an AI worker - address compares, guarded reads, the any-thread owner tests and
// TreatNoteAdded's own lock only; no allocation, no string, no log.
static unsigned long long kMedTreatPartsRva = 0; static coop::AddrReg kMedTreatPartsRva_reg("MedTreatParts", &kMedTreatPartsRva);   /* Steam_1.0.65 0x648F70, Steam_1.0.68 0x649A00 */
typedef bool (*TreatPartsFn)(void* ms, float skill, void* kit, float timeStep, void* medic);
TreatPartsFn orig_treatParts = 0;
const int kTreatHookParts = 32;          /* as cooptreat::kTreatMaxParts: a record with more parts is not recorded */
const size_t kMsPartCount = 0x198;       /* MedicalSystem: part count (partAt 0x2AA600 and the step's own loop bound read it) */
const size_t kMsPartArray = 0x1A0;       /* MedicalSystem: the HealthPartStatus* array, 8 bytes a part */
const size_t kPartBandage = 0x48;        /* HealthPartStatus::bandageLevel, the value the step raises */
const size_t kPartFlesh = 0x40;          /* T-1429 review fold 2: HealthPartStatus::flesh (game/gamelayout.h HealthPartStatus_flesh; 05-findings F120-F122) */
const size_t kPartMaxHealth = 0x54;      /* T-1429 review fold 2: HealthPartStatus::maxHealthBase, the part's maximum (HealthPartStatus_maxHealthBase; F121 / F122: sent and written, agreeing 7/7) */
const size_t kMsDeadFlag = 0x164;       /* T-1429: MedicalSystem::dead (game/gamelayout.h MedicalSystem_dead) */

// GOD MODE AROUND THE ENGINE'S MEDICAL STEP (godhold.h, woundlist.h). THE MEDICAL STEP'S THREAD: guarded reads and writes, no lock, no
// allocation, no log. A knockout the blood would start inside the step is refused by the knockout gates (PuppetKoAllowed).
// Inside __try only.
void GodBodyRead(const MedicalSystem* self, godhold::Body* out)
{
    out->n = 0;
    out->blood = self->blood;
    out->shock = self->bloodLossShock ? 1 : 0;
    const unsigned int n = *(const unsigned int*)((const char*)self + kMsPartCount);
    MedicalSystem::HealthPartStatus* const* const list = *(MedicalSystem::HealthPartStatus* const* const*)((const char*)self + kMsPartArray);
    if (n > (unsigned int)godhold::kParts || !PlausiblePtr(list)) return;   /* the blood alone */
    for (unsigned int i = 0; i < n; ++i)
    {
        const MedicalSystem::HealthPartStatus* const p = list[i];
        godhold::Part& o = out->part[i];
        o.part = 0;   /* unread: never compared */
        if (!PlausiblePtr(p)) continue;
        o.limb = p->prosthetic; o.base = p->maxHealthBase;
        o.full = p->age * p->maxHealthBase * p->healthScale - p->limbWear;
        o.flesh = p->flesh; o.stun = p->stunDamage; o.bandage = p->bandageLevel;
        o.part = p;
    }
    out->n = (int)n;
}
// Inside __try only. *now, just read from self, is made no worse than was; what changed is written back.
int GodBodyHold(MedicalSystem* self, const godhold::Body& was, godhold::Body* now)
{
    if (godhold::HoldBody(was, now) == 0) return 0;
    if (self->blood < now->blood) self->blood = now->blood;
    if (now->shock == 0 && self->bloodLossShock) self->bloodLossShock = false;   /* else he falls and stays down with the blood put back */
    for (int i = 0; i < now->n; ++i)
    {
        MedicalSystem::HealthPartStatus* const p = (MedicalSystem::HealthPartStatus*)now->part[i].part;
        if (p == 0) continue;
        if (p->flesh < now->part[i].flesh) p->flesh = now->part[i].flesh;
        if (p->stunDamage > now->part[i].stun) p->stunDamage = now->part[i].stun;
    }
    return 1;
}
// Before the step: the wounds end; what got worse since the last step (kept, 0 = not known) is put back; *was = the body the step starts with.
int GodBeforeStep(MedicalSystem* self, const godhold::Body* kept, godhold::Body* was)
{
    was->n = -1;
    __try
    {
        if (self->dead) return 0;
        const int wounds = woundlist::StopAll(self, PlausiblePtr);
        GodBodyRead(self, was);
        const int held = kept != 0 ? GodBodyHold(self, *kept, was) : 0;
        return (wounds != 0 || held != 0) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { was->n = -1; return 0; }
}
int GodAfterStep(MedicalSystem* self, const godhold::Body& was, godhold::Body* now)
{
    now->n = -1;
    if (was.n < 0) return 0;
    __try
    {
        if (self->dead) return 0;
        GodBodyRead(self, now);
        return GodBodyHold(self, was, now);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { now->n = -1; return 0; }
}
void GodMedicalStep(MedicalSystem* self, float frameTime, unsigned int uid, bool own)
{
    const int at = own ? SlotOf(g_god, kGodSlots, kGodProbe, uid) : -1;
    GodSlot* const slot = at >= 0 ? &g_god[at] : 0;
    godhold::Body was, now;
    int held = GodBeforeStep(self, (slot != 0 && slot->keptOf == self) ? &slot->kept : 0, &was);
    orig_medicalUpdate(self, frameTime);
    held |= GodAfterStep(self, was, &now);
    if (slot != 0)
    {
        slot->keptOf = 0;
        if (now.n >= 0 && (unsigned int)slot->uid == uid && slot->on != 0) { slot->kept = now; slot->keptOf = self; }
    }
    if (held != 0) InterlockedIncrement64(&g_godBodyHeld);
}

/* Each part's bandageLevel into out[], in wire order (partlist.h: TreatTick sends the amounts by that place); the part count, or -1 when
   the record cannot be read or holds more than cap parts. Guarded: a fault reads as -1. */
int TreatPartsRead(const void* ms, float* out, int cap)
{
    MedicalSystem::HealthPartStatus* part[partorder::kMaxParts];
    const int n = coop::PartsInWireOrder(ms, part, cap < partorder::kMaxParts ? cap : partorder::kMaxParts);
    if (n < 0) return -1;
    __try
    {
        for (int i = 0; i < n; ++i) out[i] = *(const float*)((const char*)part[i] + kPartBandage);
        return n;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* 1 = the record's character is a copy: a replicated uid this game does not own, with the owned mirror exact (while it may be
   missing an owned uid, "not mine" is no proof and the treatment is left to the sampled road). The tests PuppetKoAllowed and
   items.cpp ItCcIsCopy use. Any thread. */
int TreatPatientIsCopy(void* ms, unsigned int* uid)
{
    const void* owner = (const void*)((const char*)ms - kMedicalOffset);
    *uid = FindSpawnedUid(owner);
    if (*uid == 0 || net::IsUidMineAnyThread(*uid)) return 0;
    return net::OwnedMirrorExactAnyThread() ? 1 : 0;
}

/* 1 = the medic is this game's own: a replicated character this game owns. A medic with no uid (a town character each game runs on
   its own) is not - the patient's owner's game runs that medic's treatment itself. Asked after TreatPatientIsCopy, so the owned
   mirror is exact. No medic: 0 (nobody to credit). Any thread. */
int TreatMedicIsOwn(void* medic)
{
    if (medic == 0 || !PlausiblePtr(medic)) return 0;
    const unsigned int m = FindSpawnedUid(medic);
    return (m != 0 && net::IsUidMineAnyThread(m)) ? 1 : 0;
}

bool detour_treatParts(void* ms, float skill, void* kit, float timeStep, void* medic)
{
    unsigned int uid = 0;
    if (ms == 0 || !PlausiblePtr(ms) || TreatPatientIsCopy(ms, &uid) == 0 || TreatMedicIsOwn(medic) == 0)
        return orig_treatParts(ms, skill, kit, timeStep, medic);
    float before[kTreatHookParts], after[kTreatHookParts];
    const int n = TreatPartsRead(ms, before, kTreatHookParts);
    const bool r = orig_treatParts(ms, skill, kit, timeStep, medic);
    if (n > 0 && TreatPartsRead(ms, after, kTreatHookParts) == n)
        for (int i = 0; i < n; ++i)
            if (before[i] >= 0.0f && after[i] > before[i])
                coop::TreatNoteAdded(uid, i, after[i] - before[i]);
    return r;
}

void InstallCopyTreatCatch()
{
    if (kMedTreatPartsRva == 0)
    {
        ErrorLog("[HEAL] treat catch: MedTreatParts not in the address table - per-part treatment hook OFF (a copy's treatment is only sampled)");
        return;
    }
    const uintptr_t base = (uintptr_t)::GetModuleHandleA(0);
    coop::HookStatus st = coop::AddHook((void*)(base + (uintptr_t)kMedTreatPartsRva),
                                        (void*)&detour_treatParts, (void**)&orig_treatParts);
    DebugLog(std::string("[HEAL] treat catch: per-part treatment hook ") + (st == coop::SUCCESS ? "SUCCESS" : "FAILED")
             + " (records a copy's treatment by a medic that is not a copy)");
}

// par6 (parity P6; parity-audit-characters row 16) - A COPY DIES ONLY WHEN ITS OWNER SAYS IT IS DEAD.
//
// `dead` always rode STATE (the owner's Character::hasDied, +0x5BC) and OnState only logged it, while each game ran the
// copy's own death test: medicalUpdate 0x651570 sets MedicalSystem::dead (+0x164) and calls Character::declareDead
// 0x7A5660 when blood falls below -max, hunger below 0, or a fatal part fails 0x64EB30 (build/decomp_651570.txt:136-142,
// 190-196). So a copy could die on one screen only, or stay alive after its owner died between two STATEs.
// Now: the owner's word per copy uid lives in this table (ApplyOwnerDeath, from every STATE). The one declareDead hook
// (worldstate.cpp detour_declareDead) asks CopyDeathAllowed first: a copy's own death is refused unless the owner's
// latest STATE says dead - and, like the C2 knockout gate, never while a body rebuild is in flight.
// par6b (attempt 2, T500 P6): MedicalSystem::dead (+0x164, medical at +0x458) IS Character::hasDied's byte (+0x5BC) - one
// byte, not two (hasDied 0x620B20 reads it; declareDead's first instruction 0x7A56A2 writes it). So whoever set the flag
// before the call (medicalUpdate, the kill lever, ApplyOwnerDeath) makes the character read dead INSIDE the gate, and the
// gate cannot tell that from a corpse by reading hasDied. The gate therefore recognises medicalUpdate's two call sites by
// return address (coopstate::MedicalUpdateDeathCall - medicalUpdate calls only while the flag was 0, so the character was
// alive) and un-sets the flag it refused; left set, the copy is half-dead: dead to hasDied, never through the death routine,
// its medical tick skipped for good (decomp_651570.txt:131). The lever and ApplyOwnerDeath un-set their own flag when the
// gate refused. The owner's death itself is applied by ApplyOwnerDeath through the engine's own two steps, in
// medicalUpdate's order: MedicalSystem::dead = 1, then declareDead.
// DETOUR-THREAD RULES (F124): CopyDeathAllowed runs on the AI worker - fixed arrays, interlocked counters, no lock, no
// allocation, no log; refusals are logged later from the main thread (DrainDeathRefusals).
const int kOwnerDeadSlots = 4096;   // a power of two
const int kOwnerDeadProbe = 64;     // as par5's hunger table: a lookup gives up after this many slots
struct OwnerDeadSlot
{
    volatile LONG uid; volatile LONG dead;
    void ClearValues() { InterlockedExchange(&dead, 0); }
};
OwnerDeadSlot g_ownerDead[kOwnerDeadSlots];
volatile LONG64 g_ownerDeadTableFull      = 0;
volatile LONG64 g_deathApplied            = 0;   // copy: the owner said dead and the copy died through the engine's path
volatile LONG64 g_deathAlready            = 0;   // copy: the owner said dead and the copy was already dead - a no-op
volatile LONG64 g_deathDeferred           = 0;   // copy: the owner said dead, a body rebuild is in flight or declareDead was refused/faulted - the next STATE retries
volatile LONG64 g_deathFault              = 0;   // copy: declareDead faulted (also counted deferred)
volatile LONG64 g_deathNoCopy             = 0;   // the owner said dead for a uid with no character loaded here
volatile LONG64 g_deathOwnerAliveCopyDead = 0;   // the owner says alive, the copy is dead (never resurrected - reported)
volatile LONG64 g_copyDeathRefused        = 0;   // a copy's own declareDead refused (the owner has not said dead)
// T-681: whether the gate refused the ONE declareDead call a main-thread caller is making. The refusal count above is shared
// with the medical tick on the AI worker thread, so a difference in it can be another copy's refusal; the caller names its
// character and thread here, and the gate marks a refusal only for that character on that thread. MAIN THREAD callers.
static void* volatile g_deathWatchChar = 0;
static volatile DWORD g_deathWatchThread = 0;
static volatile LONG g_deathWatchRefused = 0;
static void DeathWatchBegin(void* character) { g_deathWatchRefused = 0; g_deathWatchThread = ::GetCurrentThreadId(); g_deathWatchChar = character; }
static bool DeathWatchEnd() { const bool refused = g_deathWatchRefused != 0; g_deathWatchChar = 0; g_deathWatchThread = 0; g_deathWatchRefused = 0; return refused; }
volatile LONG64 g_copyDeathRefusedRebuild = 0;   // ... refused because a body rebuild is in flight
volatile LONG64 g_copyDeathAllowedOwner   = 0;   // a copy's declareDead allowed: the owner's latest STATE says dead
volatile LONG64 g_copyDeathMedCleared     = 0;   // refusals that put MedicalSystem::dead back to 0
volatile LONG64 g_killLever               = 0;   // TEST lever `kill <uid>` calls
volatile LONG64 g_copyDeathWorldRecord    = 0;   // review-par6 #2: a copy's declareDead let through - the notebook's (world record's) twin kill
volatile LONG64 g_copyDeathDeadNoClear    = 0;   // review-par6 #8: refusals on a copy that reads dead (not from medicalUpdate) - MedicalSystem::dead left alone
volatile LONG64 g_medicalDeathRefusedUndone = 0; // par6b: a copy's medicalUpdate death refused and its flag (= hasDied's byte) put back to 0
// review-par6 #1 - DEATH REQUESTS. A player's one-shot kill of a copy (butchering: Inventory::deathCheck 0x75DCA0 calls
// declareDead, prints "{1} has been butchered" and marks the job done without checking; Character::unequipItem 0x5DB880
// clears its trigger flag, then calls declareDead - build/decomp_75dca0.txt:38-42, decomp_5db880.txt:47-51) is refused by
// the gate above and nobody retries it, so the kill was lost on both screens. Such a refusal is now queued here (any
// thread: fixed slots, interlocked) and sent to the owner from the main thread (MSG_PRISON kind 4); the owner kills its own
// character if it is alive, and its STATE dead=1 then kills the copy through ApplyOwnerDeath. A health death (medicalUpdate
// 0x651570) sends nothing: the owner's own health decides.
volatile LONG64 g_deathReqQueued          = 0;   // copy side: a refused event kill queued for the owner
volatile LONG64 g_deathReqSent            = 0;   // copy side: sent to the owner (MSG_PRISON kind 4)
volatile LONG64 g_deathReqDropped         = 0;   // copy side: queue full, link down, or the uid became ours before the send
volatile LONG64 g_deathReqApplied         = 0;   // owner side: our character died through declareDead on the request
volatile LONG64 g_deathReqIgnored         = 0;   // owner side: not driven here, not loaded, already dead, or declareDead left it alive
long long       g_deathFaultLogged        = 0;   // review-par6 #6: the deathFault ErrorLog is rate-limited (first 5, every 100th)
// THE EVENT CALLERS, by return address. declareDead's hook is a jump at its entry, and both callers reach it through the
// thunk jump 0x7A5660 (decomp: thunk_FUN_1407a5660), so the hook's _ReturnAddress() is the instruction after the caller's
// CALL - inside the caller's own body. Bodies: [start, next function's start) from the exports (exports_all.txt:
// 0x75DCA0 Inventory::deathCheck, next 0x75DE40; 0x5DB880 Character::unequipItem, next 0x5DBAD0 - Steam 1.0.65). stage 7/9:
// all four, and medicalUpdate's two declareDead return addresses, are address-table rows (both tables; 1.0.68 by
// tools/gen_table_1068.py, each End row checked to be the next function in both builds). g_eventKillBase stays 0 - no
// death requests, gate unchanged - only if a row is unbound.
static unsigned long long kDeathCheckRva = 0; static coop::AddrReg kDeathCheckRva_reg("Inventory_onOwnerDeath", &kDeathCheckRva);   /* stage 7/9: the address table fills this. Steam_1.0.65 0x75DCA0 - Inventory::deathCheck (butchering) */
static unsigned long long kDeathCheckEnd = 0; static coop::AddrReg kDeathCheckEnd_reg("Inventory_onOwnerDeathEnd", &kDeathCheckEnd);   /* stage 7/9: the address table fills this. Steam_1.0.65 0x75DE40 - the next function */
static unsigned long long kUnequipRva = 0; static coop::AddrReg kUnequipRva_reg("Character_takeOffItem", &kUnequipRva);   /* stage 7/9: the address table fills this. Steam_1.0.65 0x5DB880 - Character::unequipItem */
static unsigned long long kUnequipEnd = 0; static coop::AddrReg kUnequipEnd_reg("Character_takeOffItemEnd", &kUnequipEnd);   /* stage 7/9: the address table fills this. Steam_1.0.65 0x5DBAD0 - the next function */
static unsigned long long kMedUpdateDeathRet1Rva = 0; static coop::AddrReg kMedUpdateDeathRet1Rva_reg("MedUpdateDeathRet1", &kMedUpdateDeathRet1Rva);   /* stage 7/9: the address table fills this. Steam_1.0.65 0x651A15 */
static unsigned long long kMedUpdateDeathRet2Rva = 0; static coop::AddrReg kMedUpdateDeathRet2Rva_reg("MedUpdateDeathRet2", &kMedUpdateDeathRet2Rva);   /* stage 7/9: the address table fills this. Steam_1.0.65 0x651C6E */
volatile unsigned long long g_eventKillBase = 0;   // the exe's base, set once at install; 0 = caller ranges off
int EventKillCause(unsigned long long ret)   // ANY THREAD. 0 none, 1 deathCheck, 2 unequip
{
    const unsigned long long base = g_eventKillBase;
    if (base == 0 || ret <= base) return 0;
    const unsigned long long rva = ret - base;
    if (rva > kDeathCheckRva && rva < kDeathCheckEnd) return 1;
    if (rva > kUnequipRva && rva < kUnequipEnd) return 2;
    return 0;
}
const int kDeathReqSlots = 64;
volatile LONG64 g_deathReq[kDeathReqSlots];   // 0 = free; else (cause << 32) | uid
void QueueDeathRequest(unsigned int uid, int cause)   // ANY THREAD - no allocation, no lock, no log
{
    const LONG64 v = ((LONG64)cause << 32) | (LONG64)uid;
    for (int i = 0; i < kDeathReqSlots; ++i)
        if (InterlockedCompareExchange64(&g_deathReq[i], v, 0) == 0) { InterlockedIncrement64(&g_deathReqQueued); return; }
    InterlockedIncrement64(&g_deathReqDropped);
}
// MAIN THREAD (StateTick). Sends every queued request once; a request that cannot be sent now is dropped and counted -
// the kill was one shot, and a late one could land after the owner's own game has moved on.
void DrainDeathRequests()
{
    for (int i = 0; i < kDeathReqSlots; ++i)
    {
        const LONG64 v = InterlockedExchange64(&g_deathReq[i], 0);
        if (v == 0) continue;
        const unsigned int uid = (unsigned int)(v & 0xFFFFFFFF);
        const int cause = (int)(v >> 32);
        cooprison::PrisonMsg m; m.uid = uid; m.kind = cooprison::kPrisonDeath;
        m.cageKey = cause == 1 ? "deathCheck" : "unequip";
        const bool sent = !net::IsUidMine(uid) && net::SendPrison(m);
        const LONG64 n = InterlockedIncrement64(sent ? &g_deathReqSent : &g_deathReqDropped);
        if (n <= 8 || n % 100 == 0)
            DebugLog("[DEATH] death request uid=" + N(uid) + " caller=" + m.cageKey + (sent ? " -> sent to the owner" : " -> NOT sent (link down or the uid is ours now)")
                     + " (#" + N(n) + ")");
    }
}
int DeathIsDeadPod(void* c)   // ANY THREAD: Character::hasDied under SEH - 1 dead, 0 alive, -1 fault
{
    __try { return ((::Character*)c)->hasDied() ? 1 : 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

void NoteOwnerDead(unsigned int uid, bool dead)
{
    if (uid == 0) return;
    const int at = SlotClaim(g_ownerDead, kOwnerDeadSlots, kOwnerDeadProbe, uid);
    if (at < 0) { InterlockedIncrement64(&g_ownerDeadTableFull); return; }
    InterlockedExchange(&g_ownerDead[at].dead, dead ? 1 : 0);
}

bool OwnerSaysDead(unsigned int uid)
{
    const int at = SlotOf(g_ownerDead, kOwnerDeadSlots, kOwnerDeadProbe, uid);
    if (at < 0) return false;                     // the owner said nothing about this copy (or the copy was removed): alive
    const bool dead = g_ownerDead[at].dead != 0;
    return dead && (unsigned int)g_ownerDead[at].uid == uid;   // released (or reused) while it was read: alive
}

const int kDeathRefusalLog = 16;
// T-1420 (F1878): callerRva = the killing call's return address minus the exe's base (0 = not in the exe); taken from
// GetModuleHandleA(0), not g_eventKillBase, which stays 0 when a caller-range row is unbound.
struct DeathRefusal { volatile LONG ready; LONG seq; unsigned int uid; int why; int medDead; float blood; float hunger; unsigned long tid; int cause; unsigned long long callerRva; };
DeathRefusal g_deathRefusal[kDeathRefusalLog];
volatile LONG g_deathRefusalTaken  = 0;
int           g_deathRefusalLogged = 0;   // main thread only

// MAIN THREAD. Logs each copy-death refusal of the ring once (T-1546 e: the slot freed after; the lines refill per uid, about 5 a minute).
static swlogbudget::Gate s_rlDeathRefusal;   /* [DEATH] copy declareDead REFUSED */
void DrainDeathRefusals()
{
    for (int sw_k = 0; sw_k < kDeathRefusalLog; ++sw_k)
    {
        DeathRefusal& r = g_deathRefusal[sw_k];
        if (r.ready != 1) continue;
        ++g_deathRefusalLogged;
        const int sw_qd = QuietLogDecide(&s_rlDeathRefusal, "[DEATH] copy declareDead REFUSED", (unsigned long long)r.uid, SW_UIDKEY);
        if (sw_qd == kLogGateDrop) { InterlockedExchange(&r.ready, 0); continue; }
        char rva[32];
        if (r.callerRva != 0) _snprintf(rva, sizeof(rva), "0x%llX", r.callerRva); else _snprintf(rva, sizeof(rva), "?");
        rva[sizeof(rva) - 1] = 0;
        RateLogOut(sw_qd, "[DEATH] copy declareDead REFUSED #" + N((long long)r.seq + 1) + " uid=" + N(r.uid)
                 + (r.why == 2 ? std::string(" - a body rebuild is in flight on the copy")
                               : std::string(" - the owner's latest STATE does not say dead"))
                 + " medDead=" + N(r.medDead) + " blood=" + F2(r.blood) + " hunger=" + F2(r.hunger)
                 + (r.cause == 1 ? std::string(" caller=deathCheck (death request queued for the owner)")
                    : r.cause == 2 ? std::string(" caller=unequip (death request queued for the owner)") : std::string())
                 + " callerRva=" + rva
                 + " thread=" + N((long long)r.tid) + (r.tid == (unsigned long)::GetCurrentThreadId() ? " (main)" : " (off-main)"));
        InterlockedExchange(&r.ready, 0);
    }
}

// MAIN THREAD. Logs each refusal of the ring once (T-1546 e: the slot freed after; the lines refill per uid, about 5 a minute).
static swlogbudget::Gate s_rlKoRefusal;   /* [KNOCKOUT] puppet knockout */
static swlogbudget::Gate s_rlStarveRefusal;   /* [KNOCKOUT] starvation collapse */
void DrainKoRefusals()
{
    DrainKoHolds();   // T-540 D1: the hold lines ride the same main-thread drain
    for (int sw_k = 0; sw_k < kKoRefusalLog; ++sw_k)
    {
        KoRefusal& r = g_koRefusal[sw_k];
        if (r.ready != 1) continue;
        ++g_koRefusalLogged;
        if (r.fn == 3)
        {
            const int sw_qs = QuietLogDecide(&s_rlStarveRefusal, "[KNOCKOUT] starvation collapse", (unsigned long long)r.uid, SW_UIDKEY);
            if (sw_qs != kLogGateDrop)
                RateLogOut(sw_qs, "[KNOCKOUT] starvation collapse REFUSED uid=" + N(r.uid) + " hunger=" + F2(r.arg) + " timerNow=" + F2(r.timerNow)
                                  + " - the owner's latest STATE does not say knocked out");
            InterlockedExchange(&r.ready, 0);
            continue;
        }
        const int sw_qd = QuietLogDecide(&s_rlKoRefusal, "[KNOCKOUT] puppet knockout", (unsigned long long)r.uid, SW_UIDKEY);
        if (sw_qd == kLogGateDrop) { }
        else if (r.awaitReq != 0)
            RateLogOut(sw_qd, "[KNOCKOUT] puppet knockout AWAITING STATE uid=" + N(r.uid) + " via StealthKO (req=" + N(r.awaitReq) + ")");
        else
            RateLogOut(sw_qd, "[KNOCKOUT] puppet knockout timer REFUSED #" + N((long long)r.seq + 1) + " uid=" + N(r.uid)
                 + (r.fn == 1 ? std::string(" via startKnockoutTimer()")
                              : std::string(" via knockout(skill01=") + F2(r.arg) + ")")
                 + " timerNow=" + F2(r.timerNow)
                 + " - the owner's latest STATE does not say knocked out");
        InterlockedExchange(&r.ready, 0);
    }
}

} // namespace

// par5 (parity P5): outside the anonymous namespace - medical.h declares these.
void ApplyOwnerHunger(unsigned int uid, int has, float hunger, float fed)
{
    if (has == 0) { InterlockedIncrement64(&g_hungerAbsent); return; }
    if (!coopstate::HungerPlausible(hunger, fed) || net::IsUidMine(uid)) { InterlockedIncrement64(&g_hungerRefused); return; }
    NoteOwnerHunger(uid, hunger, fed);          // the hold uses it from the next tick on
    ::Character* c = FindSpawned(uid);
    if (c == 0) return;
    MedicalSystem* med = (MedicalSystem*)((char*)c + kMedicalOffset);
    if (!PlausiblePtr(med)) return;
    med->hunger = hunger;
    med->fed = fed;
    InterlockedIncrement64(&g_hungerApplied);
}

// TEST-ONLY lever (par5): `hungerset <uid> <value>` - make a character this game drives hungry at once, so a run can
// watch its copy follow. Owner side only: on a copy the owner's next STATE would overwrite it anyway.
std::string HungerSetOwned(unsigned int uid, float value)
{
    if (!net::IsUidMine(uid)) return "error hungerset: uid " + N(uid) + " is not driven by this game";
    if (!coopstate::HungerPlausible(value, 0.0f)) return "error hungerset: implausible value";
    ::Character* c = FindSpawned(uid);
    if (c == 0) return "error hungerset: no character for uid " + N(uid);
    MedicalSystem* med = (MedicalSystem*)((char*)c + kMedicalOffset);
    if (!PlausiblePtr(med)) return "error hungerset: medical system unreadable";
    const float before = med->hunger;
    med->hunger = value;
    const bool pushed = StatePush(uid);
    DebugLog("[HUNGER] set uid=" + N(uid) + " hunger " + F2(before) + " -> " + F2(med->hunger)
             + " fed=" + F2(med->fed) + " pushed=" + N(pushed ? 1 : 0));
    return "ok hungerset uid=" + N(uid) + " hunger=" + F2(med->hunger) + " pushed=" + N(pushed ? 1 : 0);
}

// T-1205 THE ADMIN TOOLBOX'S /medic, /heal AND /restore (admin.cpp), on a character THIS game drives - the owning game alone changes it; the
// other games get the change through its STATE (MSG_STATE 14, pushed here at once). Ported in part from public pull request 3
// (author MassDivide) and changed for this project.
//   /medic (full false): every body part's flesh up to the ceiling the engine clamps against (age * maxHealthBase * healthScale -
//     limbWear), its stun damage 0, each part recomputed by the engine's own HealthPartStatus::recomputeHealth, then
//     MedicalSystem::clampHealth; the bleed rate 0; the low-health knockout latch cleared (its health is back).
//   /heal (full true): first every part's limb wear 0 (a crippled limb whole: its ceiling is the part's full one); then as /medic;
//     then the engine's own recalculation (stats.cpp StatsRecalcOwned: MedicalSystem::updateStats sets blood to its maximum) and
//     the blood-loss shock latch cleared; hunger up to at least kAdminHungerFull.
//   /restore (level kAdminRestore): first every lost (stump) or crushed limb grown back (clothing.cpp LimbRegrowOwned: the engine's
//     limb-slot writer RobotLimbs::setLimb with a whole limb), a robotic limb left on; each grown limb's health part given the
//     maximum the character was made with (limbwire.h RegrownLimbMax, from the parts never lost: a part whose robotic limb was taken
//     off was left at 5 by setRobotLimbItem, build/decomp_644c00.txt); then as /heal. The limbs ride the same STATE (LimbsOfOwned) and
//     each copy grows them back through the same call (clothing.cpp kLimbStepRegrow).
// A knockout's clock is left to run: a knocked-out character gets up when it ends (mockups-t1205.md section 4).
// 1 healed (*stillOut = knocked out after it), -2 dead (nothing done), -1 not driven here / no character / unreadable / the writes
// blocked. MAIN THREAD, the K2 safe point (combat.cpp: the AI worker paused).
const float kAdminHungerFull = 300.0f;   /* a full stomach (the pull request's value; Inferred, not read from the engine) */
int AdminHealOwned(unsigned int uid, int level, int* stillOut, int* grown, int* robot)
{
    *stillOut = 0; *grown = 0; *robot = 0;
    const bool full = level >= kAdminHeal;
    if (!net::IsUidMine(uid) || EngineWritesBlocked()) return -1;
    ::Character* c = FindSpawned(uid);
    if (c == 0 || !PlausiblePtr(c)) return -1;
    MedicalSystem* med = (MedicalSystem*)((char*)c + kMedicalOffset);
    if (!PlausiblePtr(med)) return -1;
    if (med->dead) return -2;
    const int count = med->countBodyParts();
    if (count <= 0 || count > 32) return -1;
    for (int i = 0; i < count; ++i) if (!PlausiblePtr(med->partAt((unsigned __int64)i))) return -1;   /* all or nothing */
    unsigned grownMask = 0;
    if (level == kAdminRestore)
    {
        const int g = LimbRegrowOwned(c, grown, robot, &grownMask);
        if (g < 0) return -1;   /* the limbs unreadable, or no road on this build: nothing done */
        if (g == 0) ErrorLog("[ADMIN] /restore uid=" + N(uid) + ": a limb's grow-back call faulted - " + N(*grown) + " grown back, the others left");
        if (grownMask != 0)
        {
            float bodyMax[32]; int nb = 0;
            for (int i = 0; i < count; ++i)
            {
                MedicalSystem::HealthPartStatus* p = med->partAt((unsigned __int64)i);
                if (cooplimb::LimbOfPart((int)p->partKind, (int)p->side) < 0) bodyMax[nb++] = p->maxHealthBase;
            }
            const float whole = cooplimb::RegrownLimbMax(bodyMax, nb);
            for (int i = 0; whole > 0.0f && i < count; ++i)
            {
                MedicalSystem::HealthPartStatus* p = med->partAt((unsigned __int64)i);
                const int l = cooplimb::LimbOfPart((int)p->partKind, (int)p->side);
                if (l >= 0 && (grownMask & (1u << l)) != 0) p->maxHealthBase = whole;
            }
            DebugLog("[ADMIN] /restore uid=" + N(uid) + " limbs grown back mask=" + N(grownMask) + " part maximum " + F2(whole) + (whole > 0.0f ? std::string() : std::string(" (none read - the parts left as they were)")));
        }
    }
    const float bloodWas = med->blood, hungerWas = med->hunger;
    for (int i = 0; i < count; ++i)
    {
        MedicalSystem::HealthPartStatus* p = med->partAt((unsigned __int64)i);
        if (full) p->limbWear = 0.0f;
        const float ceil = p->age * p->maxHealthBase * p->healthScale - p->limbWear;
        if (ceil == ceil && ceil > p->flesh) p->flesh = ceil;
        p->stunDamage = 0.0f;
        p->recomputeHealth();
    }
    med->clampHealth();
    med->bleedRate = 0.0f;
    med->lowHealthKnockout = false;
    int statsRc = 0;
    if (full)
    {
        statsRc = StatsRecalcOwned(uid, c);
        med->bloodLossShock = false;
        if (med->hunger == med->hunger && med->hunger < kAdminHungerFull) med->hunger = kAdminHungerFull;
    }
    *stillOut = med->unconcious ? 1 : 0;
    const bool pushed = StatePush(uid);
    DebugLog("[ADMIN] " + std::string(level == kAdminRestore ? "/restore" : full ? "/heal" : "/medic") + " uid=" + N(uid) + " parts=" + N(count) + " blood " + F2(bloodWas) + " -> " + F2(med->blood)
             + (full ? " (recalc rc=" + N(statsRc) + ")" : std::string()) + " hunger " + F2(hungerWas) + " -> " + F2(med->hunger)
             + " knockedOut=" + N(*stillOut) + (level == kAdminRestore ? " grown=" + N(*grown) + " robotKept=" + N(*robot) : std::string())
             + " pushed=" + N(pushed ? 1 : 0));
    return 1;
}

// P10 TEST-ONLY lever (`bodydown`, appearance.cpp BodyDownLever): knock out a character this game drives with the
// engine's own knockout, through the C2 gate (it lets an owned character through), and push its STATE, so the copy's
// own engine on the other game follows it down (ApplyLatch writes unconcious / knockoutClock, F439) - the T424 road.
int KnockOutOwned(unsigned int uid)
{
    if (!net::IsUidMine(uid)) return -1;
    ::Character* c = FindSpawned(uid);
    if (c == 0) return -1;
    MedicalSystem* med = (MedicalSystem*)((char*)c + kMedicalOffset);
    if (!PlausiblePtr(med) || orig_knockout == 0) return -1;
    // P10 fold 1 (T633): knockout(float) 0x643EF0 multiplies the clock it computes by its argument and floors the result
    // at 3.0 s (build/decomp_643ef0.txt), so 0 always gave the 3 s floor; 1.0 gives the engine's full clock. It only sets
    // knockoutClock - `unconcious` follows at the medical update, which the lever checks one tick and 2 s later.
    detour_knockout(med, 1.0f);
    const int unc = med->unconcious ? 1 : 0;
    const bool pushed = StatePush(uid);
    DebugLog("[ANIMAL] lever bodydown knockout (TEST) owned uid=" + N(uid) + " unconcious=" + N(unc)
             + " koTimer=" + F2(med->knockoutClock) + " prone=" + N((int)c->poseState())
             + " pushed=" + N(pushed ? 1 : 0));
    return unc;
}

#ifdef SW_DEV_BUILD
// T-540 TEST-ONLY, DEV build only (`koself <uid> short`, appearance.cpp KoSelfShortLever): KnockOutOwned with the engine's knockout(float) at
// strength 0 - 0x643EF0 multiplies its computed clock by the argument and floors the result at 3.0 s (T633, build/
// decomp_643ef0.txt), so the clock is the engine's own 3 s floor; no hold. The STATE is pushed as KnockOutOwned pushes it.
// *koBefore / *koAfter = the wake-up clock read before / right after. Returns `unconcious` read right after, -1 not driven
// here / no character / unreadable. MAIN THREAD.
int KnockOutOwnedShort(unsigned int uid, float* koBefore, float* koAfter, int* proneBefore)
{
    *koBefore = -1.0f; *koAfter = -1.0f; *proneBefore = -1;
    if (!net::IsUidMine(uid)) return -1;
    ::Character* c = FindSpawned(uid);
    if (c == 0) return -1;
    MedicalSystem* med = (MedicalSystem*)((char*)c + kMedicalOffset);
    if (!PlausiblePtr(med) || orig_knockout == 0) return -1;
    *koBefore = med->knockoutClock;
    *proneBefore = (int)c->poseState();
    detour_knockout(med, 0.0f);
    *koAfter = med->knockoutClock;
    const int unc = med->unconcious ? 1 : 0;
    StatePush(uid);
    return unc;
}
#endif

// See medical.h. The victim's owner applying a sneak knockout's success: the engine's own knockout(float) through the knockout
// gate (it lets a character this game drives through), as KnockOutOwned does. `unconcious` follows at the medical update.
int StealthKnockOutOwned(unsigned int uid, float skill01, float* koTimerOut)
{
    if (koTimerOut != 0) *koTimerOut = 0.0f;
    if (!net::IsUidMine(uid)) return -1;
    ::Character* c = FindSpawned(uid);
    if (c == 0) return -1;
    MedicalSystem* med = (MedicalSystem*)((char*)c + kMedicalOffset);
    if (!PlausiblePtr(med) || orig_knockout == 0) return -1;
    detour_knockout(med, skill01);
    if (koTimerOut != 0) *koTimerOut = med->knockoutClock;
    return med->unconcious ? 1 : 0;
}

// P11 fold 1 (T652) TEST-ONLY lever (`koself`, appearance.cpp KoSelfLever): after KnockOutOwned, hold the wake-up clock
// at least `seconds` (it never shortens it) and push the STATE again, so a capture test has time to act. Returns the
// clock after, -1 = not ours / no character / unreadable. MAIN THREAD.
float KnockClockAtLeastOwned(unsigned int uid, float seconds)
{
    if (!net::IsUidMine(uid)) return -1.0f;
    ::Character* c = FindSpawned(uid);
    if (c == 0) return -1.0f;
    MedicalSystem* med = (MedicalSystem*)((char*)c + kMedicalOffset);
    if (!PlausiblePtr(med)) return -1.0f;
    const float before = med->knockoutClock;
    if (before < seconds) med->knockoutClock = seconds;
    const bool pushed = StatePush(uid);
    DebugLog("[KOTEST] koself hold (TEST) owned uid=" + N(uid) + " koTimer " + F2(before) + " -> " + F2(med->knockoutClock)
             + " unconcious=" + N(med->unconcious ? 1 : 0) + " pushed=" + N(pushed ? 1 : 0));
    return med->knockoutClock;
}

// T-1411 TEST-ONLY (`koself` hold renewal, appearance.cpp KoSelfHoldTick): while a `koself <uid> <seconds>` hold lasts, an
// engine step that SETS the wake-up clock again (T2533: the engine's put-down set it to 14.48 s from 264, and the body woke
// 9 s later) is overruled - when the character is still unconscious and its clock reads below `below`, the clock is set to
// `to` and its STATE pushed. Writes nothing otherwise. Returns the clock after (>= 0), -1 not ours / no character /
// unreadable, -2 dead, -3 awake (unconcious=0: nothing written - the lever never knocks out again). *beforeOut = the clock
// read. MAIN THREAD.
float KnockClockRenewOwned(unsigned int uid, float below, float to, float* beforeOut)
{
    if (beforeOut != 0) *beforeOut = -1.0f;
    if (!net::IsUidMine(uid)) return -1.0f;
    ::Character* c = FindSpawned(uid);
    if (c == 0) return -1.0f;
    MedicalSystem* med = (MedicalSystem*)((char*)c + kMedicalOffset);
    if (!PlausiblePtr(med)) return -1.0f;
    if (med->dead) return -2.0f;
    const float before = med->knockoutClock;
    if (beforeOut != 0) *beforeOut = before;
    if (!med->unconcious) return -3.0f;
    if (before >= below || before >= to) return before;
    med->knockoutClock = to;
    StatePush(uid);
    return med->knockoutClock;
}

// crash1b (T323): the owner's last STATE said this character is knocked out (the table OwnerSaysKo reads). ANY THREAD.
bool CopyOwnerSaysKo(unsigned int uid) { return OwnerSaysKo(uid); }

// crash1c (review-crash1b R3a): ApplyState writes the owner's word here even when it refuses the health apply, so a stale
// "knocked out" entry cannot hold the looks forever. ANY THREAD.
void CopyNoteOwnerKo(unsigned int uid, bool ko) { NoteOwnerKo(uid, ko); }

// T-540 D1: the owner's latest STATE prone for this copy (spawn.cpp ApplyState, every STATE it applies or refuses). MAIN THREAD.
void CopyNoteOwnerProne(unsigned int uid, int prone) { NoteOwnerProne(uid, prone); }

// T-540 D1: the owner's game is gone and its copy here was withdrawn, not removed (spawn.cpp DropPeerOwnedCopy) - no awake word will
// come, so the knocked-out word ends here and a knockout hold with it; the copy's own clock decides from now on. Its hunger is this
// game's engine's again too: the owner's last value is let go, so it can eat, and its hunger collapse is its own. The slot is claimed
// for a copy whose owner never sent a word. MAIN THREAD.
void CopyKoWordOwnerGone(unsigned int uid)
{
    if (uid == 0) return;
    SlotRelease(g_ownerHunger, kOwnerHungerSlots, kOwnerHungerProbe, uid);
    const int at = SlotClaim(g_ownerKo, kOwnerKoSlots, kOwnerKoProbe, uid);
    if (at < 0) { InterlockedIncrement64(&g_ownerKoTableFull); return; }
    InterlockedExchange(&g_ownerKo[at].ko, 0);
    InterlockedExchange(&g_ownerKo[at].prone, 0);   // nor does its playing dead hold the copy any more
    InterlockedExchange(&g_ownerKo[at].gone, 1);    // detour_starvationRoll gives this game's own answer
    if (InterlockedCompareExchange(&g_ownerKo[at].held, 0, 1) == 1) KoHoldEnded(uid, 3, 0, 0);
}

// An owner's death that found no usable copy here (none loaded, or the liveness check refused the copy after the engine changed
// its handle): one line per uid, the uid kept (at most kDeathMissedMax, then only counted), and the death applied through
// ApplyOwnerDeath when a copy of the uid is usable again (MedicalCopyUsableAgain, drained by MedicalDrainMissedDeaths).
// MAIN THREAD.
static const size_t kDeathMissedMax = 64;
static std::set<unsigned int> g_deathMissed;
static const int kDeathDueMax = 64;
static unsigned int g_deathDue[kDeathDueMax];
static int g_deathDueN = 0;
static volatile LONG64 g_deathNoCopyUnlogged = 0, g_deathMissedApplied = 0;
static volatile LONG64 g_deathNoCopyNoRow = 0;   // an owner's death for a uid this game holds no row for: counted, not held
static void DeathMissedNote(unsigned int uid)
{
    if (g_deathMissed.count(uid) != 0) return;
    if (g_deathMissed.size() >= kDeathMissedMax) { InterlockedIncrement64(&g_deathNoCopyUnlogged); return; }
    g_deathMissed.insert(uid);
    DebugLog("[DEATH] uid=" + N(uid) + " the owner says dead but its copy here is not usable now - the word is kept and the death is applied"
             " when a copy of it is usable again (deathNoCopy=" + N(g_deathNoCopy) + "; one line per uid, at most "
             + N((long long)kDeathMissedMax) + " uids held, then counted deathNoCopyUnlogged)");
}

// The per-copy word tables (above): uid's hunger, knocked-out and dead words are forgotten. Called where its copy is removed
// here (spawn.cpp: RemoveLocalCopy, an inbound DESPAWN, the mirror reclaim) and where its ownership moves to or from this game
// (net/session.cpp: TakeLocalOwner, ReleaseLocalOwner, SetLocalOwner) - a word kept past either would be read as the owner's
// the next time a copy of that uid is held here. MAIN THREAD.
void MedicalForgetCopy(unsigned int uid)
{
    if (uid == 0) return;
    SlotRelease(g_ownerHunger, kOwnerHungerSlots, kOwnerHungerProbe, uid);
    {   // T-540 D1: a knockout hold ends with the copy's words
        const int at = SlotOf(g_ownerKo, kOwnerKoSlots, kOwnerKoProbe, uid);
        if (at >= 0 && InterlockedCompareExchange(&g_ownerKo[at].held, 0, 1) == 1)
            KoHoldEnded(uid, 2, g_ownerKo[at].ko != 0 ? 1 : 0, (int)g_ownerKo[at].prone);
    }
    SlotRelease(g_ownerKo, kOwnerKoSlots, kOwnerKoProbe, uid);
    SlotRelease(g_ownerDead, kOwnerDeadSlots, kOwnerDeadProbe, uid);
    SlotRelease(g_god, kGodSlots, kGodProbe, uid);   /* T-1205 /god: a copy's row, or an own character's whose ownership moved */
    g_deathMissed.erase(uid);
}

void GodForgetCopy(unsigned int uid)
{
    if (uid == 0) return;
    if (GodWrite(uid, false) > 0) DebugLog("[GOD] uid=" + N(uid) + " god mode off - its owning game is gone and the character stays here (withdrawn, not destroyed)");
}

// Every copy's words are forgotten: world teardown (spawn.cpp SpawnWorldTeardown) and session end (net/session.cpp
// SessionLeave). MAIN THREAD.
void MedicalForgetAllCopies()
{
    SlotClearAll(g_ownerHunger, kOwnerHungerSlots);
    for (int i = 0; i < kOwnerKoSlots; ++i)   // fold 1 R3: every hold still on ends here, counted (starts stay equal to the ends)
    {
        const LONG u = g_ownerKo[i].uid;
        if (u == 0 || u == (LONG)uidslot::kTomb) continue;
        if (InterlockedCompareExchange(&g_ownerKo[i].held, 0, 1) == 1)
            KoHoldEnded((unsigned int)u, 2, g_ownerKo[i].ko != 0 ? 1 : 0, (int)g_ownerKo[i].prone);
    }
    SlotClearAll(g_ownerKo, kOwnerKoSlots);
    SlotClearAll(g_ownerDead, kOwnerDeadSlots);
    SlotClearAll(g_god, kGodSlots);   /* T-1205 /god: memory only - this game's god modes end when it leaves the world */
    g_deathMissed.clear();
    g_deathDueN = 0;
}

// T-1205 /god - see the god table above.
bool GodOn(unsigned int uid) { return GodOnUid(uid); }
int GodSet(unsigned int uid, bool on) { return GodWrite(uid, on); }
bool GodCharacterAnyThread(const void* character)
{
    if (g_godOn == 0 || character == 0) return false;
    return GodOnUid(FindSpawnedUid(character));
}
void ApplyOwnerGod(unsigned int uid, unsigned int latchBits)
{
    const int g = coopstate::GodCarried(latchBits);
    if (uid == 0 || g < 0 || net::IsUidMine(uid)) return;   /* not carried, or a STATE for a character this game drives */
    const int w = GodWrite(uid, g != 0);
    if (w > 0) DebugLog("[GOD] copy uid=" + N(uid) + " god mode " + (g != 0 ? "on" : "off") + " (its owner's STATE)");
    else if (w < 0) ErrorLog("[GOD] copy uid=" + N(uid) + " god mode on NOT kept here - the god table is full");
}

// par6 (parity P6) - see the table above. ANY THREAD (the medical tick's AI worker, or a lever on the main thread).
// true = let Character::declareDead run. Characters this game drives, and every character in a lone game (no uid), take
// the engine's path untouched; so does a character whose ownership has moved here (the ownership test is per call).
bool CopyDeathAllowed(void* character, unsigned long long callerRet, bool worldRecordKill)
{
    unsigned int uid = FindSpawnedUid(character);
    if (uid == 0 || net::IsUidMineAnyThread(uid)) return true;
    // review-par6 #2: the notebook's kill of a TWIN (worldstate.cpp, main thread, the flag set around that one call) is the
    // world record's decision, not a copy's own death - it passes.
    if (worldRecordKill) { InterlockedIncrement64(&g_copyDeathWorldRecord); return true; }
    int why = 0;
    if (!OwnerSaysDead(uid)) why = 1;
    else if (CopyRebuildInFlightAny((::Character*)character) != 0) why = 2;
    if (why == 0) { InterlockedIncrement64(&g_copyDeathAllowedOwner); return true; }
    InterlockedIncrement64(&g_copyDeathRefused);
    if (character == g_deathWatchChar && ::GetCurrentThreadId() == g_deathWatchThread) g_deathWatchRefused = 1;   // T-681: this call's own refusal
    if (why == 2) InterlockedIncrement64(&g_copyDeathRefusedRebuild);
    // par6b: MedicalSystem::dead IS hasDied's byte, and medicalUpdate set it just before this call - a call from one of its two
    // call sites began on a LIVE copy (it calls only while the flag was 0), so it is treated as alive and the clear below
    // undoes the half-death. Every other caller keeps review-par6 #8: a copy that reads dead keeps its flag (a corpse).
    const bool fromMedicalUpdate = coopstate::MedicalUpdateDeathCall(callerRet, g_eventKillBase, kMedUpdateDeathRet1Rva, kMedUpdateDeathRet2Rva);
    const int copyDead = fromMedicalUpdate ? 0 : DeathIsDeadPod(character);
    MedicalSystem* med = (MedicalSystem*)((char*)character + kMedicalOffset);
    int medDead = 0; float blood = 0.0f, hunger = 0.0f;
    if (PlausiblePtr(med))
    {
        medDead = med->dead ? 1 : 0;
        blood = med->blood;
        hunger = med->hunger;
        if (med->dead && copyDead == 0)
        {
            med->dead = false;   // the caller set it before calling; left set, the copy is half-dead and its medical tick stops for good
            InterlockedIncrement64(&g_copyDeathMedCleared);
            if (fromMedicalUpdate) InterlockedIncrement64(&g_medicalDeathRefusedUndone);
        }
        else if (med->dead) InterlockedIncrement64(&g_copyDeathDeadNoClear);   // reads dead, not from medicalUpdate (or unreadable): leave the flag set
    }
    // review-par6 #1: a live copy's kill by a one-shot event caller goes to the owner as a death request.
    const int cause = copyDead == 0 ? EventKillCause(callerRet) : 0;
    if (cause != 0) QueueDeathRequest(uid, cause);
    const LONG seq = InterlockedIncrement(&g_deathRefusalTaken) - 1;
    DeathRefusal& r = g_deathRefusal[(unsigned long)seq % (unsigned long)kDeathRefusalLog];
    if (InterlockedCompareExchange(&r.ready, 2, 0) == 0)   /* T-1546 e: a free ring slot (2 = being written, 1 = ready, 0 = free) */
    {
        r.seq = seq; r.uid = uid; r.why = why; r.medDead = medDead; r.blood = blood; r.hunger = hunger;
        r.tid = (unsigned long)::GetCurrentThreadId();
        r.cause = cause;
        const unsigned long long exeBase = (unsigned long long)(uintptr_t)::GetModuleHandleA(0);
        r.callerRva = (exeBase != 0 && callerRet >= exeBase) ? callerRet - exeBase : 0ull;
        InterlockedExchange(&r.ready, 1);
    }
    return false;
}

static volatile LONG64 g_deathHeldForLook = 0;   // T-303 fold 1: a STATE death held - the SPAWN-dead copy's first APPEARANCE comes first
// par6 (parity P6) - the owner's `dead` from its STATE. MAIN THREAD (OnState, after RemoteMayWrite).
void ApplyOwnerDeath(unsigned int uid, int dead)
{
    if (uid == 0 || net::IsUidMine(uid)) return;   // this game's engine decides the deaths of the characters it drives
    NoteOwnerDead(uid, dead != 0);
    ::Character* c = FindSpawned(uid);
    if (c == 0)
    {
        if (dead != 0)
        {
            InterlockedIncrement64(&g_deathNoCopy);
            /* held only while this game has a row for the uid whose copy is not usable now (the liveness check refuses it, e.g.
               after the engine changed its handle); with no row the owner's later SPAWN carries the dead flag */
            if (SpawnedRawObject(uid) != 0) DeathMissedNote(uid);
            else InterlockedIncrement64(&g_deathNoCopyNoRow);
        }
        else g_deathMissed.erase(uid);   // the owner's word is alive now: nothing is owed
        return;
    }
    g_deathMissed.erase(uid);   // a usable copy has the owner's word from here (a deferred kill is retried by the next STATE)
    if (dead == 0)
    {
        if (c->hasDied())
        {
            const LONG64 n = InterlockedIncrement64(&g_deathOwnerAliveCopyDead);
            if (const int sw_qd = QuietLogDecide(&s_rlMedicalL1479, "[DEATH] uid", (unsigned long long)(uid), SW_UIDKEY)) RateLogOut(sw_qd, "[DEATH] uid=" + N(uid) + " the owner says ALIVE but the copy is dead - not resurrected (#" + N(n) + ")");
        }
        return;
    }
    if (c->hasDied()) { InterlockedIncrement64(&g_deathAlready); return; }   // a death that arrives for a dead character: no-op
    if (SpawnDeathLookWanted(uid))
    {
        /* T-303 fold 1 (owner decision 223): a copy its SPAWN said dead takes its owner's first APPEARANCE alive, on its built
           body, before any kill - the STATE route waits too (bounded: kSpawnDeathLookWaitMs after the body is built, 30 s after
           the SPAWN). */
        const LONG64 n = InterlockedIncrement64(&g_deathHeldForLook);
        if (const int sw_qd = QuietLogDecide(&s_rlMedicalL1490, "[DEATH] uid", (unsigned long long)(uid), SW_UIDKEY)) RateLogOut(sw_qd, "[DEATH] uid=" + N(uid) + " the owner says dead - held: its first APPEARANCE is applied alive first"
                             " (deathHeldForLook=" + N(n) + ")");
        return;
    }
    if (CopyRebuildInFlightAny(c) != 0)
    {
        const LONG64 n = InterlockedIncrement64(&g_deathDeferred);
        if (const int sw_qd = QuietLogDecide(&s_rlMedicalL1497, "[DEATH] uid", (unsigned long long)(uid), SW_UIDKEY)) RateLogOut(sw_qd, "[DEATH] uid=" + N(uid) + " the owner says dead - deferred: a body rebuild is in flight on the copy (the next STATE retries, #" + N(n) + ")");
        return;
    }
    MedicalSystem* med = (MedicalSystem*)((char*)c + kMedicalOffset);
    const bool medOk = PlausiblePtr(med);
    // par6b: the flag IS hasDied's byte, so hasDied reads 1 after this call whatever declareDead did - whether the death went
    // through is told by the gate's refusal of this call for this character (DeathWatch) and the call's own fault result.
    DeathWatchBegin(c);
    if (medOk) med->dead = true;                    // medicalUpdate's own order: the flag, then declareDead
    const int called = StoreDeclareDeadPod(c);
    const long long refused = DeathWatchEnd() ? 1 : 0;
    if (called != 1 || refused != 0)
    {
        if (medOk) med->dead = false;   // the death did not go through: do not leave the copy half-dead (the next STATE retries)
        const LONG64 n = InterlockedIncrement64(&g_deathDeferred);
        if (called != 1)
        {
            InterlockedIncrement64(&g_deathFault);
            ++g_deathFaultLogged;   // review-par6 #6: every STATE retries a failing kill - log the first 5, then every 100th
            if (g_deathFaultLogged <= 5 || g_deathFaultLogged % 100 == 0)
                ErrorLog("[DEATH] uid=" + N(uid) + " the owner says dead - declareDead FAULTED; flag cleared, deferred to the next STATE"
                         " (fault #" + N(g_deathFaultLogged) + "; logged: first 5, then every 100th)");
        }
        else if (const int sw_qd = QuietLogDecide(&s_rlMedicalL1520, "[DEATH] uid", (unsigned long long)(uid), SW_UIDKEY))
            RateLogOut(sw_qd, "[DEATH] uid=" + N(uid) + " the owner says dead - declareDead refused by the copy gate; flag cleared, deferred to the next STATE (#" + N(n) + ")");
        return;
    }
    InterlockedIncrement64(&g_deathApplied);
    DebugLog("[DEATH] uid=" + N(uid) + " the owner says dead -> copy killed through the engine's path"
             " (MedicalSystem.dead + Character::declareDead 0x7A5660) isDead=1 applied=" + N(g_deathApplied));
}

void MedicalCopyUsableAgain(unsigned int uid)
{
    if (uid == 0 || g_deathMissed.count(uid) == 0) return;
    for (int i = 0; i < g_deathDueN; ++i)
        if (g_deathDue[i] == uid) return;
    if (g_deathDueN < kDeathDueMax) g_deathDue[g_deathDueN++] = uid;
}

void MedicalDrainMissedDeaths()
{
    unsigned int due[kDeathDueMax];
    const int n = g_deathDueN;
    for (int i = 0; i < n; ++i) due[i] = g_deathDue[i];
    g_deathDueN = 0;
    for (int i = 0; i < n; ++i)
    {
        const unsigned int uid = due[i];
        if (g_deathMissed.count(uid) == 0) continue;                      // applied or forgotten since
        if (!OwnerSaysDead(uid)) { g_deathMissed.erase(uid); continue; }  // the owner's word changed: nothing is owed
        InterlockedIncrement64(&g_deathMissedApplied);
        DebugLog("[DEATH] uid=" + N(uid) + " a copy is usable again - the owner's death it missed is applied now (deathMissedApplied="
                 + N(g_deathMissedApplied) + ")");
        ApplyOwnerDeath(uid, 1);
    }
}

// T-303 (protocol 102) - A CORPSE IS NEVER ANNOUNCED STANDING. T665: the owner re-announced its dead character after a
// rejoin; the SPAWN said nothing about death, so the copy was created ALIVE, dressed alive, and died only 7.5 s later at
// the owner's next periodic STATE (StateTick: every owned character once in statepace::kRoundMs). Now the
// SPAWN carries the owner's dead / knocked-out bits and the copy dies in the same message.
static volatile LONG64 g_spawnFlagDeadSent  = 0;   // owner: SPAWNs sent saying dead
static volatile LONG64 g_spawnFlagKoSent    = 0;   // owner: SPAWNs sent saying knocked out
static volatile LONG64 g_spawnDeadAtArrival = 0;   // copy: the SPAWN said dead and the copy was dead when OnSpawn returned
static volatile LONG64 g_spawnDeadRetried   = 0;   // copy: ... died on a retry (no copy yet / a rebuild in flight / refused)
static volatile LONG64 g_spawnDeadGaveUp    = 0;   // copy: ... still alive after 30 s of retries (the STATE keeps trying)
static volatile LONG64 g_spawnDeadWasDead   = 0;   // copy: ... and the copy was already dead (a repeated SPAWN)
static volatile LONG64 g_spawnDeadDropped   = 0;   // copy: ... declareDead FAULTED on the kill - dropped, left to the STATE (T-303 fold 1)
static volatile LONG64 g_spawnFlagDeadRecv  = 0;   // copy: SPAWNs received saying dead (T-303 fold 1)
static volatile LONG64 g_spawnFlagKoRecv    = 0;   // copy: SPAWNs received saying knocked out (T-303 fold 1)
static volatile LONG64 g_spawnDeadNotYet    = 0;   // copy: arrivals that went pending - caps the 'not dead yet' line (T-303 fold 1)
static volatile LONG64 g_spawnDeadLookApplied = 0; // copy: ... took its owner's APPEARANCE alive before the kill (decision 223)
static volatile LONG64 g_spawnDeadNoLook    = 0;   // copy: ... killed without it - none applied within kSpawnDeathLookWaitMs of a built body, or the apply failed
/* How long a SPAWN death waits for the copy's first APPEARANCE: 3 s from the moment its body is first seen built, so it covers
   the apply only (the knockdown hold's longer bound, kolook.h kFirstLookWaitMs, also covers the build). */
static const DWORD kSpawnDeathLookWaitMs = 3000;
/* T-303 fold 1: one pending SPAWN death. look (owner decision 223): 0 = waiting for the owner's first APPEARANCE to be
   applied to the ALIVE, built copy; 1 = applied; 2 = given up (kSpawnDeathLookWaitMs after the body was first seen
   built, or the apply failed). */
struct SpawnDeadEntry
{
    DWORD at;        // GetTickCount of the SPAWN
    DWORD builtAt;   // GetTickCount when SpawnDeathTry first saw CharacterBuilt == 1 (valid when built)
    bool built;
    int look;
    SpawnDeadEntry() : at(0), builtAt(0), built(false), look(0) {}
};
static std::map<unsigned int, SpawnDeadEntry> g_spawnDeadPending;   // uid -> its entry. MAIN THREAD only.

// A stale copy made again (spawn.cpp RepeatSpawnAct, Rebuild): a waiting SPAWN death's entry describes the OLD body (when it was
// seen built, whether its first look was applied) and is forgotten; the SPAWN that makes the new body adds its own entry after
// the copy is made when it says dead (net/session.cpp OnSpawn). The owner's medical words are kept. MAIN THREAD.
void SpawnDeathForgetCopy(unsigned int uid)
{
    g_spawnDeadPending.erase(uid);
}

bool CopyOwnerSaysDead(unsigned int uid)
{
    return uid != 0 && OwnerSaysDead(uid);
}

unsigned int SpawnOwnerFlags(const void* character)
{
    if (character == 0) return 0;
    unsigned int flags = 0;
    if (DeathIsDeadPod((void*)character) == 1) flags |= coopspawn::kSpawnFlagDead;
    float nextKO = 0.0f, koT = 0.0f;
    const unsigned int bits = SnapshotLatch((::Character*)character, &nextKO, &koT);
    if ((bits & kLatchUnconcious) != 0 || kohold::ClockRuns(koT)) flags |= coopspawn::kSpawnFlagKo;   // NoteOwnerKo's test
    return flags;   // T-303 fold 1: counted by SpawnNoteFlagsSent, only for a SPAWN the send accepted
}

// T-303 fold 1 OWNER: spawnFlagDeadSent / KoSent count a SPAWN the transport accepted (SendSpawn, after Send). MAIN THREAD.
void SpawnNoteFlagsSent(unsigned int flags)
{
    if ((flags & coopspawn::kSpawnFlagDead) != 0) InterlockedIncrement64(&g_spawnFlagDeadSent);
    if ((flags & coopspawn::kSpawnFlagKo) != 0) InterlockedIncrement64(&g_spawnFlagKoSent);
}

// T-303 fold 1 COPY: a SPAWN whose flags byte is present carries the owner's WHOLE word - dead or alive, knocked out or
// not - so an alive SPAWN clears a stale entry of an earlier life. A dead one needs no KO word (its death holds the looks).
// Noted before the copy is created (OnSpawn). MAIN THREAD.
void CopyNoteSpawnFlags(unsigned int uid, unsigned int flags)
{
    const bool dead = (flags & coopspawn::kSpawnFlagDead) != 0;
    const bool ko = (flags & coopspawn::kSpawnFlagKo) != 0;
    if (dead) InterlockedIncrement64(&g_spawnFlagDeadRecv);
    if (ko) InterlockedIncrement64(&g_spawnFlagKoRecv);
    if (uid == 0 || net::IsUidMine(uid)) return;   // this game's engine decides the characters it drives
    NoteOwnerDead(uid, dead);
    CopyNoteOwnerKo(uid, ko && !dead);
    // T-540 fold 1 R6 / fold 2 S4: an earlier life's 'playing dead' does not hold a NEW copy - the owner's next STATE says. A repeat
    // SPAWN for a copy that is here now (session.cpp calls this before ApplyRemoteSpawn either way) keeps the owner's word.
    if (FindSpawned(uid) == 0) NoteOwnerProne(uid, 0);
}

// T-303 fold 1: why a SPAWN death has not landed (SpawnDeathTry's *whyOut).
static const char* SpawnDeathWhy(int why)
{
    return why == 1 ? "no copy loaded" : why == 2 ? "its body is not built yet" : why == 4 ? "declareDead faulted"
         : why == 5 ? "its first appearance is applied alive first, up to 3 s after its body is built"
         : "its death was deferred";
}

// T-303 fold 1 (owner decision 223): true while a copy its SPAWN said dead still waits for its owner's first APPEARANCE - the
// look apply lets it through although the owner says dead (only an ALIVE copy: deadlook1 refuses a dead one first), and the
// STATE route's ApplyOwnerDeath holds its kill. MAIN THREAD.
bool SpawnDeathLookWanted(unsigned int uid)
{
    std::map<unsigned int, SpawnDeadEntry>::const_iterator it = g_spawnDeadPending.find(uid);
    return it != g_spawnDeadPending.end() && it->second.look == 0;
}

// T-303 fold 1 (owner decision 223): the look apply ran for this uid (ok = applied). No-op unless a SPAWN death waits on it.
// MAIN THREAD (AppearanceTick).
void SpawnDeathNoteLookApplied(unsigned int uid, bool ok)
{
    std::map<unsigned int, SpawnDeadEntry>::iterator it = g_spawnDeadPending.find(uid);
    if (it == g_spawnDeadPending.end() || it->second.look != 0) return;
    it->second.look = ok ? 1 : 2;
    const LONG64 n = InterlockedIncrement64(ok ? &g_spawnDeadLookApplied : &g_spawnDeadNoLook);
    if (const int sw_qd = QuietLogDecide(&s_rlMedicalL1660, "[DEATH] uid", (unsigned long long)(uid), SW_UIDKEY))
        RateLogOut(sw_qd, "[DEATH] uid=" + N(uid) + " the SPAWN said dead - its first APPEARANCE " + std::string(ok ? "applied" : "FAILED")
                 + " on the alive copy; the kill follows once its body is built again ("
                 + std::string(ok ? "spawnDeadLookApplied=" : "spawnDeadNoLook=") + N(n) + ")");
}

// T-303 fold 1: ONE kill attempt for a SPAWN death - the arrival and the retry both take it. MAIN THREAD.
// 1 = the copy is dead; 0 = not yet, stays pending (*whyOut 1 no copy, 2 body not built, 3 a body rebuild in flight or
// deferred by ApplyOwnerDeath, 5 waiting for its first appearance); -1 = declareDead FAULTED (*whyOut 4): the caller drops
// the entry and leaves it to the owner's STATE, so a faulting call is not repeated 4x a second for 30 s. The copy is not
// touched until CharacterBuilt(c, 0) == 1 - the test the look and clothing applies take (appearance.cpp):
// CopyRebuildInFlightAny reads a copy with NO appearance object as not busy, so declareDead could otherwise run on a copy
// with no built body / ragdoll. Owner decision 223: the built, standing copy first takes its owner's APPEARANCE once (the
// look apply sets e->look), waiting at most kSpawnDeathLookWaitMs after its body is first seen built (then killed
// anyway, spawnDeadNoLook).
// Its clothing stays held meanwhile (the owner says dead) and goes through the dead-dress path after the kill.
static int SpawnDeathTry(unsigned int uid, ::Character* c, SpawnDeadEntry* e, int* whyOut)
{
    *whyOut = 0;
    if (c == 0) { *whyOut = 1; return 0; }
    if (DeathIsDeadPod(c) == 1) return 1;
    if (CharacterBuilt(c, 0) != 1) { *whyOut = 2; return 0; }
    const DWORD now = ::GetTickCount();
    if (!e->built) { e->built = true; e->builtAt = now; }
    if (e->look == 0)
    {
        if ((DWORD)(now - e->builtAt) < kSpawnDeathLookWaitMs) { *whyOut = 5; return 0; }
        e->look = 2;
        const LONG64 n = InterlockedIncrement64(&g_spawnDeadNoLook);
        if (const int sw_qd = QuietLogDecide(&s_rlMedicalL1689, "[DEATH] uid", (unsigned long long)(uid), SW_UIDKEY))
            RateLogOut(sw_qd, "[DEATH] uid=" + N(uid) + " the SPAWN said dead - no APPEARANCE applied within "
                     + N((long long)kSpawnDeathLookWaitMs) + " ms of its body being built;"
                     " killed with the look it has (spawnDeadNoLook=" + N(n) + ")");
    }
    if (CopyRebuildInFlightAny(c) != 0) { *whyOut = 3; return 0; }   // the look apply's rebuild: waited here, not counted deferred
    const LONG64 faultBefore = g_deathFault;
    ApplyOwnerDeath(uid, 1);   // notes the owner's word first (NoteOwnerDead), so the copy gate lets the engine's death through
    if (g_deathFault != faultBefore) { *whyOut = 4; return -1; }
    if (DeathIsDeadPod(c) == 1) return 1;
    *whyOut = 3;
    return 0;
}

void ApplyOwnerDeathAtSpawn(unsigned int uid)
{
    if (uid == 0 || net::IsUidMine(uid)) return;
    NoteOwnerDead(uid, true);   // T-303 fold 1: the owner's word first - the looks are held on it until the copy is dead
    ::Character* c = FindSpawned(uid);
    if (c != 0 && DeathIsDeadPod(c) == 1)
    {
        InterlockedIncrement64(&g_spawnDeadWasDead);
        g_spawnDeadPending.erase(uid);
        return;
    }
    if (g_spawnDeadPending.find(uid) == g_spawnDeadPending.end()) g_spawnDeadPending[uid].at = ::GetTickCount();
    int why = 0;
    const int r = SpawnDeathTry(uid, c, &g_spawnDeadPending[uid], &why);   // T-303 fold 1: built body, first look, no fault retry
    if (r == 1)
    {
        g_spawnDeadPending.erase(uid);
        InterlockedIncrement64(&g_spawnDeadAtArrival);
        DebugLog("[DEATH] uid=" + N(uid) + " the SPAWN says dead -> the copy is dead from its first frame, before any appearance"
                 " or clothing (spawnDeadAtArrival=" + N(g_spawnDeadAtArrival) + ")");
        return;
    }
    if (r < 0)
    {
        g_spawnDeadPending.erase(uid);
        const LONG64 d = InterlockedIncrement64(&g_spawnDeadDropped);
        if (const int sw_qd = QuietLogDecide(&s_rlMedicalL1729, "[DEATH] uid", (unsigned long long)(uid), SW_UIDKEY))
            RateLogOut(sw_qd, "[DEATH] uid=" + N(uid) + " the SPAWN says dead - declareDead FAULTED on the copy; not retried, left to the"
                     " owner's STATE (spawnDeadDropped=" + N(d) + ")");
        return;
    }
    const LONG64 n = InterlockedIncrement64(&g_spawnDeadNotYet);
    if (const int sw_qd = QuietLogDecide(&s_rlMedicalL1735, "[DEATH] uid", (unsigned long long)(uid), SW_UIDKEY))
        RateLogOut(sw_qd, "[DEATH] uid=" + N(uid) + " the SPAWN says dead - the copy is not dead yet (" + std::string(SpawnDeathWhy(why))
                 + "); retried every ~0.25 s for up to 30 s, its appearance and clothing held meanwhile (logged: first 8, #"
                 + N(n) + ")");
}

void SpawnDeathRetryTick()
{
    if (g_spawnDeadPending.empty()) return;
    static DWORD s_last = 0;
    const DWORD now = ::GetTickCount();
    if ((DWORD)(now - s_last) < 250) return;
    s_last = now;
    std::map<unsigned int, SpawnDeadEntry>::iterator it = g_spawnDeadPending.begin();
    while (it != g_spawnDeadPending.end())
    {
        const unsigned int uid = it->first;
        if (net::IsUidMine(uid) || !OwnerSaysDead(uid)) { g_spawnDeadPending.erase(it++); continue; }   // driven here now, or the owner's later word
        int why = 0;
        const int r = SpawnDeathTry(uid, FindSpawned(uid), &it->second, &why);   // T-303 fold 1: waits for CharacterBuilt; a fault drops the entry
        if (r == 1)
        {
            InterlockedIncrement64(&g_spawnDeadRetried);
            DebugLog("[DEATH] uid=" + N(uid) + " the SPAWN said dead -> the copy died on a retry "
                     + N((long long)(DWORD)(now - it->second.at)) + " ms after its SPAWN (spawnDeadRetried=" + N(g_spawnDeadRetried) + ")");
            g_spawnDeadPending.erase(it++);
            continue;
        }
        if (r < 0)
        {
            const LONG64 d = InterlockedIncrement64(&g_spawnDeadDropped);
            if (const int sw_qd = QuietLogDecide(&s_rlMedicalL1766, "[DEATH] uid", (unsigned long long)(uid), SW_UIDKEY))
                RateLogOut(sw_qd, "[DEATH] uid=" + N(uid) + " the SPAWN said dead - declareDead FAULTED on a retry "
                         + N((long long)(DWORD)(now - it->second.at)) + " ms after its SPAWN; dropped from the retry, left to the owner's"
                         " STATE (spawnDeadDropped=" + N(d) + ")");
            g_spawnDeadPending.erase(it++);
            continue;
        }
        if ((DWORD)(now - it->second.at) > 30000)
        {
            InterlockedIncrement64(&g_spawnDeadGaveUp);
            DebugLog("[DEATH] uid=" + N(uid) + " the SPAWN said dead - the copy is still not dead after 30 s ("
                     + std::string(SpawnDeathWhy(why))
                     + "); left to the owner's STATE (spawnDeadGaveUp=" + N(g_spawnDeadGaveUp) + ")");
            g_spawnDeadPending.erase(it++);
            continue;
        }
        ++it;
    }
}

// par6 fold (review-par6 #1): the copy's game says a player killed its copy of OUR character in one shot (butchering, an
// unequip kill) and its gate refused it. MAIN THREAD (OnPrison). The owner decides: the engine's own call the event caller
// made - Character::declareDead, nothing more - only when the character is driven here and alive; STATE is pushed at once so
// the copy dies through ApplyOwnerDeath. The owner re-checks the caller's own condition on its character (re-check par6 #1).
void ApplyOwnerDeathRequest(unsigned int uid, const std::string& caller, unsigned int fromPeer)
{
    const char* why = 0;
    ::Character* c = 0;
    if (uid == 0 || !net::IsUidMine(uid)) why = "not driven here";
    else if ((c = FindSpawned(uid)) == 0) why = "not loaded";
    else if (c->hasDied()) why = "already dead";
    /* re-check par6 #1/#2: the owner re-checks the condition the engine caller itself tests, on its OWN character, so a request
       never kills what this game's engine would spare: deathCheck kills only an unconscious character (a copy that looked
       knocked out while the owner's had woken is refused), and the unequip kill only a character outside a player faction (the
       other game sees our player characters in its peer faction, which that engine test does not treat as a player one). */
    else if (caller == "deathCheck" && !c->isUnconscious()) why = "our character is not unconscious (deathCheck kills only an unconscious one)";
    else if (caller == "unequip" && IsPlayerFaction(c->getOwnerFactionDirect())) why = "our character is in a player faction (the unequip kill spares player characters)";
    if (why == 0)
    {
        const int called = StoreDeclareDeadPod(c);
        if (called == 1 && c->hasDied())
        {
            const LONG64 n = InterlockedIncrement64(&g_deathReqApplied);
            const bool pushed = StatePush(uid);
            DebugLog("[DEATH] death request uid=" + N(uid) + " caller=" + caller + " from peer " + N(fromPeer)
                     + " -> our character killed through Character::declareDead 0x7A5660 pushed=" + N(pushed ? 1 : 0) + " (#" + N(n) + ")");
            return;
        }
        why = called == 1 ? "declareDead returned and it is alive" : "declareDead FAULTED";
    }
    const LONG64 n = InterlockedIncrement64(&g_deathReqIgnored);
    if (n <= 8 || n % 100 == 0)
        DebugLog("[DEATH] death request uid=" + N(uid) + " caller=" + caller + " from peer " + N(fromPeer) + " IGNORED - " + why + " (#" + N(n) + ")");
}

// T-556 (resurrect.cpp): how Character::declareDead was reached, from the caller's return address. ANY THREAD.
// swfallen::kCause*: 1 MedicalSystem's update (its two declareDead call sites), 2 Inventory::deathCheck, 3 Character::unequipItem,
// 0 anything else (a lever, a script, an unlisted engine path, or the caller rows unbound).
int DeathCallerCause(unsigned long long ret)
{
    if (coopstate::MedicalUpdateDeathCall(ret, g_eventKillBase, kMedUpdateDeathRet1Rva, kMedUpdateDeathRet2Rva)) return 1;
    const int e = EventKillCause(ret);
    return e == 1 ? 2 : (e == 2 ? 3 : 0);
}

// par6 TEST-ONLY lever: `kill <uid>` - the engine's own death steps (MedicalSystem::dead = 1, Character::declareDead) on
// any loaded replicated character. On one this game drives it dies and its STATE is pushed at once; on a copy the call
// goes through the copy gate, which must refuse it (the owner has not said dead) - the lever proves both halves.
std::string KillLever(unsigned int uid)
{
    ::Character* c = FindSpawned(uid);
    if (c == 0) return "error kill: no character for uid " + N(uid);
    const bool mine = net::IsUidMine(uid);
    if (c->hasDied()) return "ok kill uid=" + N(uid) + " mine=" + N(mine ? 1 : 0) + " already dead (no-op)";
    InterlockedIncrement64(&g_killLever);
    MedicalSystem* med = (MedicalSystem*)((char*)c + kMedicalOffset);
    const bool medOk = PlausiblePtr(med);
    DeathWatchBegin(c);
    if (medOk) med->dead = true;
    const int called = StoreDeclareDeadPod(c);
    // par6b: the flag IS hasDied's byte, so hasDied cannot say whether the gate refused - its refusal of this call for this
    // character can (DeathWatch). The copy was alive (checked above), so a refused call has its flag put back; hasDied is read
    // after, for the lever's line.
    const long long refused = DeathWatchEnd() ? 1 : 0;
    if (medOk && refused != 0) med->dead = false;
    const bool nowDead = c->hasDied();
    const bool pushed = (mine && nowDead) ? StatePush(uid) : false;
    const std::string line = "uid=" + N(uid) + " mine=" + N(mine ? 1 : 0) + " call=" + N(called) + " isDead=" + N(nowDead ? 1 : 0)
                           + " refusedByCopyGate=" + N(refused) + " pushed=" + N(pushed ? 1 : 0);
    DebugLog("[DEATH] kill lever (TEST) " + line);
    return "ok kill " + line;
}

// T-1557 TEST-ONLY lever: `kill uid:<n>` - the exact character a request names by its uid (e.g. capturetest's slaver), wherever it
// stands; refused when that uid is not this game's own (not here, or a copy - its death is its owner's game's), else `kill <uid>`.
std::string KillOwnUidLever(unsigned int uid)
{
    if (FindSpawned(uid) == 0) return "error kill: uid " + N(uid) + " is not on this game";
    if (!net::IsUidMine(uid)) return "error kill: uid " + N(uid) + " is not this game's own character (a copy of another game's) - kill it on its owner's game";
    return KillLever(uid);
}

// T-306 TEST-ONLY: the engine's destroy of an eaten body, under SEH (no std::string here - C2712). The arguments are the
// ones MedicalSystem 0x64F8E0 passes at 0x64FDE9: the GameWorld global, the character, justUnloaded=false, "eaten".
// 1 the engine destroyed it, 0 the engine refused (GameWorld::destroy returned false), -1 the call faulted.
static int DestroyBodyPod(::Character* c)
{
    __try { return (coop::GameWorldPtr() != 0 && coop::GameWorldPtr()->destroy(c, false, "eaten")) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// T-306 TEST-ONLY lever: `destroybody <uid>` - see medical.h. MAIN THREAD (the command channel's safe point, like `kill`).
// Nothing reads `c` after the destroy: the name is read first, and the hook retires the pointer inside the call.
std::string DestroyBodyLever(unsigned int uid)
{
    ::Character* c = FindSpawned(uid);
    const char* why = 0;
    if (c == 0) why = "no character for this uid is present on this game";
    else if (!net::IsUidMine(uid)) why = "not this game's own character (a copy of another game's)";
    else if (!c->hasDied()) why = "the character is not dead";
    else if (coop::GameWorldPtr() == 0) why = "the GameWorld global (row GameWorldGlobal) is not bound";
    const std::string name = (c != 0) ? c->getShownNameDirect() : std::string("?");
    const std::string head = "destroybody uid=" + N(uid) + " name='" + name + "'";
    if (why != 0)
    {
        DebugLog("[CMD] " + head + " -> REFUSED - " + why);
        return "error " + head + " refused: " + why;
    }
    const int rc = DestroyBodyPod(c);
    if (rc == 1)
    {
        DebugLog("[CMD] " + head + " -> destroyed through GameWorld::destroy 0x798F50 'eaten' (the same road as an eaten body)");
        return "ok " + head + " destroyed";
    }
    const std::string fail = (rc == 0) ? "GameWorld::destroy returned false (the engine refused)" : "GameWorld::destroy FAULTED";
    DebugLog("[CMD] " + head + " -> NOT destroyed - " + fail);
    return "error " + head + " " + fail;
}

// A COPY'S DEAD BODY IS HELD SHORT OF THE GAME'S ROT LIMIT - its owner's DESPAWN is what removes it (see medical.h and
// src/common/corpsedecay.h). The rot start is Character+0xD0, a float in in-game hours; `now` is the double at +0xA0 of the clock
// object behind ClockOwnerPtr - the two reads Character::_NV_periodicUpdate makes (0x5CC300 / 1.0.68 0x5CCD90: MOVSS from
// [RDI+0xD0]; CVTSD2SS of the double the clock accessor 0x66C170 / 0x66CC00 answers, `LEA RAX,[RCX+0xA0]`).
static unsigned long long kDecayClockRva = 0; static coop::AddrReg kDecayClockRva_reg("ClockOwnerPtr", &kDecayClockRva);   /* a POINTER VARIABLE; Steam_1.0.65 0x212F3C0 */
const size_t kRotStartOff   = 0xD0;    // Character: the corpse rot start (float, in-game hours; 0 = not started)
const size_t kDecayClockNowOff = 0xA0; // the clock object: `now` (double, in-game hours)
const long long kDecayLogFirst = 20;   // pin lines logged; the rest are counted
static long long g_decayPinned = 0;           // rot starts written
static long long g_decayUnread = 0;           // a copy whose dead state or rot start could not be read, or a write that faulted
static std::set<unsigned int> g_decayUids;    // the copies pinned at least once (the count rides the REPORT)
const size_t kDecayUidsCap = 4096;

// 1 and *now = the game clock's `now`, 0 when the row is unbound or a read faults. No C++ object here (C2712).
static int DecayClockNowPod(double* now)
{
    const unsigned long long at = (kDecayClockRva != 0) ? coop::AddrAbs(kDecayClockRva) : 0;
    if (at == 0) return 0;
    __try
    {
        void* clk = *(void**)(uintptr_t)at;
        if (!PlausiblePtr(clk)) return 0;
        *now = *(const double*)((const char*)clk + kDecayClockNowOff);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

// 1 with *dead (hasDied's byte, 1 / 0) and *start (the rot start) read, 0 on a fault. No C++ object here (C2712).
static int DecayReadPod(::Character* c, int* dead, float* start)
{
    if (!PlausiblePtr(c)) return 0;
    __try
    {
        *dead = c->hasDied() ? 1 : 0;
        *start = *(const float*)((const char*)c + kRotStartOff);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

// 1 written, 0 on a fault. No C++ object here (C2712).
static int DecayWritePod(::Character* c, float start)
{
    __try { *(float*)((char*)c + kRotStartOff) = start; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static std::string F3(double v)
{
    std::stringstream ss; ss.imbue(std::locale::classic());
    ss.setf(std::ios::fixed); ss.precision(3); ss << v; return ss.str();
}

void CorpseDecayTick()
{
    if (EngineWritesBlocked()) return;   // no gameplay running, a load in progress or the store tearing down: nothing is written
    std::vector<unsigned int> uids;
    PuppetUidsSnapshot(&uids);
    if (uids.empty()) return;
    double now = 0.0;
    if (DecayClockNowPod(&now) == 0) return;   // no clock: nothing is compared, nothing written
    for (size_t i = 0; i < uids.size(); ++i)
    {
        const unsigned int uid = uids[i];
        if (net::IsUidMine(uid)) continue;
        ::Character* c = FindSpawned(uid);
        if (c == 0) continue;
        int dead = -1;
        float start = 0.0f;
        if (DecayReadPod(c, &dead, &start) == 0) { ++g_decayUnread; continue; }
        float pinned = 0.0f;
        if (corpsedecay::CopyDecayPin(1, dead, start, now, corpsedecay::kDecayHours, corpsedecay::kCopyMarginHours,
                                      &pinned) == 0) continue;
        if (DecayWritePod(c, pinned) == 0) { ++g_decayUnread; continue; }
        if (g_decayUids.size() < kDecayUidsCap) g_decayUids.insert(uid);
        if (const int sw_qd = (g_decayPinned++, QuietLogDecide(&s_rlDecayPinned, "[DECAY] pin uid", (unsigned long long)(uid), SW_UIDKEY)))
            RateLogOut(sw_qd, "[DECAY] pin uid=" + N(uid) + " start=" + F3(start) + " -> " + F3(pinned) + " now=" + F3(now)
                     + " (a copy; its owner decides)");
    }
}

std::string DecaySoonLever(unsigned int uid, float hours)
{
    const std::string head = "decaysoon uid=" + N(uid) + " hours=" + F3(hours);
    ::Character* c = FindSpawned(uid);
    int dead = -1;
    float start = 0.0f;
    double now = 0.0;
    const char* why = 0;
    if (!(hours >= 0.0f && hours < corpsedecay::kDecayHours)) why = "hours must be at least 0 and under the 12-hour rot limit";
    else if (c == 0) why = "no character for this uid is present on this game";
    else if (DecayReadPod(c, &dead, &start) == 0) why = "the dead state or the rot start could not be read";
    else if (dead != 1) why = "the character is not dead";
    else if (DecayClockNowPod(&now) == 0) why = "the game clock (row ClockOwnerPtr) could not be read";
    if (why != 0)
    {
        DebugLog("[DECAY] " + head + " -> REFUSED - " + why);
        return "error " + head + " refused: " + why;
    }
    const float next = (float)(now - ((double)corpsedecay::kDecayHours - (double)hours));
    if (DecayWritePod(c, next) == 0)
    {
        DebugLog("[DECAY] " + head + " -> NOT written - the write faulted");
        return "error " + head + " the write faulted";
    }
    const std::string line = head + " mine=" + N(net::IsUidMine(uid) ? 1 : 0) + " start=" + F3(start) + " -> " + F3(next)
                           + " now=" + F3(now) + " (TEST: the game rots it after " + F3(hours)
                           + " in-game hours unless something moves the start)";
    DebugLog("[DECAY] " + line);
    return "ok " + line;
}

// T-1569 (F2423, design D3) - THE JOIN CLOCK JUMP MOVES EACH CHARACTER'S MEDICAL FED-CHECK STAMP, AS THE ENGINE'S OWN LOAD DOES.
// The pure rule, and why, is src/common/medrebase.h. Here: the jump's published state (written on the main thread by
// store.cpp ClockJoinJumpIfOwed through MedJoinRebaseArm / Landed / Off), the detour of the medical update 0x64CFE0 (1.0.68
// 0x64DA70; MedicalSystem vtable slot +0x10; row MedicalSystem_periodicUpdate) that re-bases a stale stamp before the
// engine reads it, and the main-thread drain of the [CLOCK] lines.
// The re-base is made where the stamp is read, not at the jump: the jump runs on the main thread whenever this game's world
// is live (store.cpp ClockWorldLive / ClockRunPass), and nothing stops the medical updates there - a new game's character
// screen happened to have the AI off in F2423's report, a returning player loading a save has no such screen.
// DETOUR-THREAD RULES (as the other medical detours, F124): no allocation, no lock, no log - fixed arrays and interlocked
// counters; lines are written by DrainJoinRebase on the main thread.
typedef void (*MedPeriodicFn)(MedicalSystem*);
static MedPeriodicFn orig_medPeriodic = 0;
static unsigned long long kMedPeriodicRva = 0; static coop::AddrReg kMedPeriodicRva_reg("MedicalSystem_periodicUpdate", &kMedPeriodicRva);   /* Steam_1.0.65 0x64CFE0, 1.0.68 0x64DA70 */
static const size_t kMedFedStampOff = 0x68;   // MedicalSystem: the last fed-check stamp (double, in-game hours; init 0x64D980 sets it to clock+0xA0)

// The jump's state: seq is odd while the main thread rewrites it, so a reader on another thread never takes half of it.
static volatile LONG g_rbSeq = 0;
static volatile LONG g_rbState = medrebase::kOff;
static volatile double g_rbBefore = 0.0;
static volatile double g_rbAfter = 0.0;

static volatile LONG64 g_rbRebased = 0;        // stamps set to now before the engine's update - this game's characters (own uid or uid 0)
static volatile LONG64 g_rbRebasedCopy = 0;    // the same, copies of characters another game runs
static volatile LONG64 g_rbDuring = 0;         // updates that billed across the jump as it landed: hunger and stomach put back
static volatile LONG64 g_rbClockUnread = 0;    // a jump published but the clock could not be read in the detour
static volatile LONG64 g_rbLinesDropped = 0;   // records the ring had no room for (the counters above still count them)
static volatile LONG g_rbJoinGen = 0;          // one more per join jump published (MedJoinRebaseArm), so the drain's line budget is per join

// MAIN THREAD. state 1 / 2 with its values, or 0.
static void RbPublish(int state, double before, double after)
{
    InterlockedIncrement(&g_rbSeq);
    g_rbBefore = before;
    g_rbAfter = after;
    InterlockedExchange(&g_rbState, (LONG)state);
    InterlockedIncrement(&g_rbSeq);
}

// ANY THREAD. A consistent copy of the state; kOff when a rewrite kept it from being read.
static int RbSnap(double* before, double* after)
{
    for (int i = 0; i < 64; ++i)
    {
        const LONG s1 = g_rbSeq;
        if (s1 & 1) { YieldProcessor(); continue; }
        _ReadWriteBarrier();
        const int st = (int)g_rbState;
        const double b = g_rbBefore, a = g_rbAfter;
        _ReadWriteBarrier();
        if (InterlockedCompareExchange(&g_rbSeq, 0, 0) != s1) continue;
        *before = b; *after = a;
        return st;
    }
    return medrebase::kOff;
}

void MedJoinRebaseArm(double before, double after) { InterlockedIncrement(&g_rbJoinGen); RbPublish(medrebase::kWriting, before, after); }
void MedJoinRebaseLanded(double before, double after) { RbPublish(medrebase::kLanded, before, after); }
void MedJoinRebaseOff() { RbPublish(medrebase::kOff, 0.0, 0.0); }

// The records the detour leaves for the main thread's lines. who: 0 this game's uid, 1 uid 0 (never replicated), 2 a copy.
const int kRbKindRebase = 1, kRbKindDuring = 2;
const int kRbWhoMine = 0, kRbWhoUnreplicated = 1, kRbWhoCopy = 2;
struct RbRec { volatile LONG ready; int kind; int whoKind; unsigned int uid; const void* who; double oldStamp, newStamp, clock, jumpH; };
const LONG kRbRing = 1024;
static RbRec g_rbRing[kRbRing];
static volatile LONG g_rbWrite = 0;   // claimed by the detour threads
static volatile LONG g_rbRead = 0;    // advanced by the main thread only

static void RbPush(int kind, int whoKind, unsigned int uid, const void* who, double oldStamp, double newStamp, double clock, double jumpH)
{
    LONG w;
    for (;;)
    {
        w = g_rbWrite;
        if (w - g_rbRead >= kRbRing) { InterlockedIncrement64(&g_rbLinesDropped); return; }
        if (InterlockedCompareExchange(&g_rbWrite, w + 1, w) == w) break;
    }
    RbRec& r = g_rbRing[w % kRbRing];
    r.kind = kind; r.whoKind = whoKind; r.uid = uid; r.who = who; r.oldStamp = oldStamp; r.newStamp = newStamp; r.clock = clock; r.jumpH = jumpH;
    InterlockedExchange(&r.ready, 1);
}

// MAIN THREAD (StateTick, ReportMedical). The first kRbLinesPerJoin records of a join get a line each; the rest are counted
// and said in one summary line once a drain finds no more of them.
const int kRbLinesPerJoin = 32;
static LONG g_rbLinesGen = -1;
static int g_rbLinesSaid = 0;
static long long g_rbQuiet[3] = { 0, 0, 0 };   // records past the budget, by who
void DrainJoinRebase()
{
    int took = 0;
    for (;;)
    {
        const LONG r = g_rbRead;
        if (r == g_rbWrite) break;
        RbRec& rec = g_rbRing[r % kRbRing];
        if (rec.ready == 0) break;   // claimed, not yet written
        struct { int kind, whoKind; unsigned int uid; const void* who; double oldStamp, newStamp, clock, jumpH; } c;
        c.kind = rec.kind; c.whoKind = rec.whoKind; c.uid = rec.uid; c.who = rec.who; c.oldStamp = rec.oldStamp; c.newStamp = rec.newStamp; c.clock = rec.clock; c.jumpH = rec.jumpH;
        InterlockedExchange(&rec.ready, 0);
        InterlockedExchange(&g_rbRead, r + 1);
        ++took;
        const LONG gen = g_rbJoinGen;
        if (gen != g_rbLinesGen) { g_rbLinesGen = gen; g_rbLinesSaid = 0; }
        if (g_rbLinesSaid >= kRbLinesPerJoin) { if (c.whoKind >= 0 && c.whoKind < 3) ++g_rbQuiet[c.whoKind]; continue; }
        ++g_rbLinesSaid;
        std::stringstream who;
        if (c.whoKind == kRbWhoCopy) who << "uid " << c.uid << " (a copy of a character another game runs)";
        else if (c.uid != 0) who << "uid " << c.uid;
        else who << "uid 0 (a character this game never replicated, at 0x" << std::hex << (unsigned long long)(uintptr_t)c.who << ")";
        DebugLog("[CLOCK] join re-base: " + who.str() + " fedStamp " + F3((float)c.oldStamp) + " -> " + F3((float)c.newStamp)
                 + " (clock " + F3((float)c.clock) + ", jump " + F3((float)c.jumpH) + " h)"
                 + (c.kind == kRbKindDuring ? " - the jump landed inside its medical update; hunger and stomach put back to before it" : ""));
    }
    if (took == 0 && (g_rbQuiet[0] + g_rbQuiet[1] + g_rbQuiet[2]) > 0)
    {
        DebugLog("[CLOCK] join re-base: " + N(g_rbQuiet[0] + g_rbQuiet[1] + g_rbQuiet[2]) + " more characters re-based without a line of"
                 " their own (this game's uids " + N(g_rbQuiet[kRbWhoMine]) + ", never replicated " + N(g_rbQuiet[kRbWhoUnreplicated])
                 + ", copies " + N(g_rbQuiet[kRbWhoCopy]) + ")");
        g_rbQuiet[0] = g_rbQuiet[1] = g_rbQuiet[2] = 0;
    }
}

// MAIN THREAD: the REPORT token.
static std::string JoinRebaseReportToken()
{
    return " joinRebase[rebased,rebasedCopy,landedDuring,clockUnread,linesDropped]=" + N(g_rbRebased) + "," + N(g_rbRebasedCopy) + ","
           + N(g_rbDuring) + "," + N(g_rbClockUnread) + "," + N(g_rbLinesDropped);
}

static const size_t kMedBloodShockOff = 0x163;   // MedicalSystem: the blood-loss shock latch (the struct's bloodLossShock): 0x648890 sets it when blood (+0x70) goes
                                                 // below 0 on an unconscious character and raises the blood knockout threshold, 0x64CFE0 also sets it when
                                                 // 0x6448C0 answers yes, 0x651570 clears it when blood grows back. A real blood state: hungershow reads it,
                                                 // the re-base never writes it (T3330 manager correction)

static int RbWhoKind(const MedicalSystem* self, unsigned int* uid)
{
    *uid = FindSpawnedUid((const void*)((const char*)self - kMedicalOffset));
    if (medrebase::IsCopy(*uid, *uid != 0 && net::IsUidMineAnyThread(*uid) ? 1 : 0)) return kRbWhoCopy;
    return (*uid != 0) ? kRbWhoMine : kRbWhoUnreplicated;
}

// The detour. Without a published jump it reads the jump's state, the stamp, hunger and stomach, calls the engine,
// and reads the jump's state once more.
static void detour_medPeriodic(MedicalSystem* self)
{
    double before = 0.0, after = 0.0;
    const int st0 = RbSnap(&before, &after);
    double* stampAt = (double*)((char*)self + kMedFedStampOff);
    const double stamp0 = *stampAt;
    const float hunger0 = self->hunger, fed0 = self->fed;
    if (st0 == medrebase::kLanded)
    {
        double now = 0.0;
        double ns = 0.0;
        if (DecayClockNowPod(&now) == 0) InterlockedIncrement64(&g_rbClockUnread);
        else if (medrebase::PreAct(st0, before, after, stamp0, now, &ns) == medrebase::kRebase)
        {
            /* Every character, copies included: the stamp is this game's own bookkeeping, and the engine's load re-bases them all. */
            unsigned int uid = 0;
            const int whoKind = RbWhoKind(self, &uid);
            *stampAt = ns;   // what MedicalSystem::init 0x64D980 writes at a creation or a load
            InterlockedIncrement64(whoKind == kRbWhoCopy ? &g_rbRebasedCopy : &g_rbRebased);
            RbPush(kRbKindRebase, whoKind, uid, (const char*)self - kMedicalOffset, stamp0, ns, now, after - before);
            orig_medPeriodic(self);
            return;   // re-based before the engine read it: nothing to put back
        }
    }
    orig_medPeriodic(self);
    {
        double b1 = 0.0, a1 = 0.0;
        const int st1 = RbSnap(&b1, &a1);
        if (st1 == medrebase::kOff) return;
        const double stamp1 = *stampAt;
        if (!medrebase::Crossed(st1, b1, a1, stamp0, stamp1)) return;
        /* The jump landed inside this update, so it billed the whole gap. Copies too: 0x6448C0 / 0x648890 act on it inside this
           same update, before the owner's hunger is put back in 0x651570. */
        unsigned int uid = 0;
        const int whoKind = RbWhoKind(self, &uid);
        self->hunger = hunger0;
        self->fed = fed0;   // the blood-loss shock latch is left as the engine set it: a blood state, not the bill (T3330)
        InterlockedIncrement64(&g_rbDuring);
        RbPush(kRbKindDuring, whoKind, uid, (const char*)self - kMedicalOffset, stamp0, stamp1, stamp1, a1 - b1);
    }
}

// T-1569 (T3330) TEST-ONLY lever, READ ONLY: `hungershow <uid | name:<Name> | spawned:<Template>[#k] | made:<label>[#k]>` - for that
// character and every member of its squad (Character+0x658, handoff.h ReadSquadOf - plain reads), one line each:
// `[MED] hungershow uid=<u> '<name>' hunger=<h> stomach=<s> stamp=<t> now=<c> age=<now-stamp> bloodShock=<0|1> copy=<0|1>` - hunger
// MedicalSystem+0x60, stomach +0x64 (the fields hungerset writes / reads), the fed-check stamp +0x68 (kMedFedStampOff, in-game hours),
// the game clock (DecayClockNowPod, row ClockOwnerPtr; -1 when unreadable), the blood-loss shock latch +0x163 (kMedBloodShockOff).
// Writes nothing. MAIN THREAD (the command channel, as hungerset).
static int HungerShowReadPod(const MedicalSystem* med, float* hunger, float* fed, double* stamp, int* latch)
{
    __try
    {
        *hunger = med->hunger;
        *fed = med->fed;
        *stamp = *(const double*)((const char*)med + kMedFedStampOff);
        *latch = (*((const unsigned char*)med + kMedBloodShockOff) != 0) ? 1 : 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int LeverNameUid(const std::string& w, unsigned int* uid, std::string* label);   /* items.cpp (items.h) */
std::string HungerShowLever(const std::string& arg)
{
    unsigned int uid = 0; std::string lab;
    const int nr = LeverNameUid(arg, &uid, &lab);
    if (nr < 0) { DebugLog("[MED] hungershow REFUSED: " + lab); return "error hungershow: " + lab; }
    if (nr == 0) uid = (unsigned int)strtoul(arg.c_str(), 0, 10);
    if (uid == 0) { DebugLog("[MED] hungershow REFUSED: no target in '" + arg + "'"); return "error hungershow: usage hungershow <uid | name:<Name> | spawned:<Template>[#k] | made:<label>[#k]>"; }
    ::Character* c = FindSpawned(uid);
    if (c == 0 || !PlausiblePtr(c)) { DebugLog("[MED] hungershow REFUSED: no character for uid " + N(uid)); return "error hungershow: no character for uid " + N(uid); }
    ::Character* list[kSquadViewCap + 1]; int n = 0;
    SquadView sv;
    const int sq = ReadSquadOf(c, &sv);
    list[n++] = c;
    if (sq == 1) for (int i = 0; i < sv.stored && n < kSquadViewCap + 1; ++i) if (sv.members[i] != 0 && sv.members[i] != c) list[n++] = sv.members[i];
    double now = -1.0;
    const int clockRead = DecayClockNowPod(&now);
    int shown = 0, unread = 0;
    for (int i = 0; i < n; ++i)
    {
        ::Character* m = list[i];
        if (!PlausiblePtr(m)) { ++unread; continue; }
        const unsigned int mu = FindSpawnedUid((const void*)m);
        const MedicalSystem* med = (const MedicalSystem*)((const char*)m + kMedicalOffset);
        float h = 0.0f, f = 0.0f; double st = 0.0; int latch = 0;
        if (!PlausiblePtr(med) || HungerShowReadPod(med, &h, &f, &st, &latch) == 0) { ++unread; DebugLog("[MED] hungershow uid=" + N(mu) + " unreadable"); continue; }
        std::string name;
        if (!NameOf((const void*)m, &name)) name = "?";
        const int copy = medrebase::IsCopy(mu, mu != 0 && net::IsUidMine(mu) ? 1 : 0);
        DebugLog("[MED] hungershow uid=" + N(mu) + " '" + name + "' hunger=" + F3(h) + " stomach=" + F3(f) + " stamp=" + F3(st)
                 + " now=" + (clockRead != 0 ? F3(now) : std::string("-1")) + " age=" + (clockRead != 0 ? F3(now - st) : std::string("-1"))
                 + " bloodShock=" + N(latch) + " copy=" + N(copy) + (m == c ? " (target)" : ""));
        ++shown;
    }
    return "ok hungershow uid=" + N(uid) + " shown=" + N(shown) + " unreadable=" + N(unread) + (sq == 1 ? " squad=1" : " squad=0");
}

static void InstallJoinRebase()
{
    const intptr_t fn = (intptr_t)coop::AddrAbs(kMedPeriodicRva);
    if (fn == 0) { ErrorLog("[CLOCK] join re-base NOT installed: row MedicalSystem_periodicUpdate is not bound"); return; }
    const coop::HookStatus st = coop::AddHook((void*)fn, (void*)&detour_medPeriodic, (void**)&orig_medPeriodic);
    if (st == coop::SUCCESS) DebugLog("[CLOCK] join re-base installed: the medical update's fed-check stamp follows a join clock jump");
    else ErrorLog("[CLOCK] join re-base NOT installed: AddHook on the medical update failed");
}

void InstallMedicalProbe()
{
    InstallJoinRebase();   // T-1569 D3
    // par6 fold (review-par6 #1), stage 7/9: the event-kill caller ranges are address-table rows - armed when every one is bound.
    if (kDeathCheckRva != 0 && kDeathCheckEnd > kDeathCheckRva && kUnequipRva != 0 && kUnequipEnd > kUnequipRva
        && kMedUpdateDeathRet1Rva != 0 && kMedUpdateDeathRet2Rva != 0)
        g_eventKillBase = (unsigned long long)(uintptr_t)::GetModuleHandleA(0);
    DebugLog(g_eventKillBase != 0 ? "[DEATH] death requests armed: a copy's refused kill from Inventory::deathCheck or Character::unequipItem goes to the owner;"
                                    " medical-death undo armed: a copy's refused medicalUpdate death (rows MedUpdateDeathRet1/2) has its flag put back"
                                  : "[DEATH] death requests OFF, medical-death undo OFF: a caller-range row is not bound in this address table");
    InstallPuppetKoGate();   // C2 (read-KO): independent of the probe below
    InstallCopyGetupAnswer();   // T-540 D1: a copy's 'safe to get up' from its owner's latest prone
    InstallCopyStarveGate();   // a copy collapses from hunger only by its owner's word
    InstallCopyDamageSkip();   // C2-b (read-damage): a copy's hit-path applyDamage is skipped
    InstallCopyAmputateGate();   // LIMBS: a copy loses a limb only when its owner's STATE says so
    InstallCopyTreatCatch();   // a medic's per-part treatment of a copy is recorded for spawn.cpp TreatTick
    InstallRagdollRest();   // R3 (read-ragdoll): a copy's settled ragdoll is moved to its owner's rest, inside 0x7D38D0
    SW_DEVLOG("[MEDICAL] resolving MedicalSystem::medicalUpdate ...");
    intptr_t fn = (intptr_t)coop::AddrAbs(kMig3MedicalUpdate);
    if (fn == 0)
    {
        ErrorLog("[MEDICAL] medicalUpdate resolved to 0 - medical probe NOT installed");
        return;
    }

    coop::HookStatus st =
        coop::AddHook((void*)fn, (void*)&detour_medicalUpdate, (void**)&orig_medicalUpdate);
    DebugLog(st == coop::SUCCESS
             ? "[MEDICAL] medicalUpdate AddHook SUCCESS (MEASUREMENT ONLY - changes nothing)"
             : "[MEDICAL] medicalUpdate AddHook FAILED");
}

// M4 step 3 (F126): push the authority's full state for every character we own, each once in statepace::kRoundMs. Called every
// statepace::kStepMs by the clock; stepAt is that step's grid time.
// MAIN THREAD (rides the command-channel pump), so it may allocate and log freely.
//
// Why periodic rather than on-change: it makes divergence SELF-HEALING. Anything that
// drifts - a hit we could not play, an unexplained max-health difference, a spurious KO
// entered on the peer, a medical tick running at its own rate - is corrected within
// one round without anyone having to work out why it happened. Unreliable delivery is correct
// here: a dropped snapshot is superseded by the next one.
void StateTick(unsigned int stepAt)
{
    DrainKoRefusals();   // C2 (read-KO): main-thread log of the first refusals
    static statepace::StepClock s_rebaseClock;   /* once a second: its summary line is written when a drain finds nothing new, so a shorter pace would cut one join's into several */
    if (statepace::StepDue(&s_rebaseClock, stepAt, statepace::kWatchMs, 0)) DrainJoinRebase();   // T-1569 D3: the [CLOCK] join re-base lines
    DrainDeathRefusals();   // par6 (parity P6): main-thread log of the first copy-death refusals
    DrainDeathRequests();   // par6 fold (review-par6 #1): refused event kills of copies -> death requests to their owners
    static std::vector<unsigned int> s_owned, s_due;   /* kept between steps: they grow once */
    net::OwnedUidsSnapshot(&s_owned);   /* one copy a step, ascending; empty while no road carries the characters: every row goes, so nothing is owed when a road is back */
    statepace::Follow(&g_stateRound, s_owned, stepAt);
    statepace::TakeDue(&g_stateRound, stepAt, statepace::kMaxPerStep, &s_due);
    if (s_due.empty()) return;
    InterlockedExchange64(&g_statePerTick, (LONG64)s_due.size());
    for (size_t i = 0; i < s_due.size(); ++i)
    {
        const unsigned int uid = s_due[i];

        float rec[32 * kPartFloats];
        float blood = 0.0f;
        int prone = 0, dead = 0;
        unsigned int latch = 0; float nextKO = 0.0f, koT = 0.0f;
        float rest[3] = { 0.0f, 0.0f, 0.0f };   // R3
        int nParts = SnapshotState(uid, rec, 32, &blood, &prone, &dead, &latch, &nextKO, &koT);
        if (nParts <= 0) { statepace::NoteNothingToSend(&g_stateRound, uid); continue; }

        if (!AnnouncedToPeer(uid)) { statepace::NoteNothingToSend(&g_stateRound, uid); continue; }   // H030
        float hg[2] = { 0.0f, 0.0f };   /* par5 */ coopstate::PoseWire pose;   // POSE (read-poses, 50): the owner's in-place pose rides every periodic STATE
        const bool sent = net::SendState(uid, rec, nParts, blood, prone, dead, latch, nextKO, koT, CarryingUidOf(uid),
                       RestOfOwned(uid, rest) ? rest : 0,   /* R3 (read-ragdoll): where its ragdoll settled */
                       PoseOfOwned(uid, &pose) ? &pose : 0, HungerOfOwned(uid, hg),
                       LimbsOfOwned(uid));   /* LIMBS: the owner's four limbs ride every periodic STATE */
        if (!sent) continue;   /* it stays unsent until its next turn, and the measured gap says so */
        statepace::NoteSent(&g_stateRound, uid, (unsigned int)::GetTickCount());
        InterlockedIncrement64(&g_stateSent);
    }
}

// C2 (read-KO) - see medical.h. Restores the previous holder, so the guard nests.
ApplyingOwnerState::ApplyingOwnerState() : prev_(g_applyingOwnerThread)
{
    InterlockedExchange(&g_applyingOwnerThread, (LONG)::GetCurrentThreadId());
}

ApplyingOwnerState::~ApplyingOwnerState()
{
    InterlockedExchange(&g_applyingOwnerThread, prev_);
}

unsigned int SnapshotLatch(Character* c, float* nextKnockoutAt, float* koTimer)
{
    if (nextKnockoutAt) *nextKnockoutAt = 0.0f;
    if (koTimer) *koTimer = 0.0f;
    if (c == 0) return 0;
    MedicalSystem* med = (MedicalSystem*)((char*)c + kMedicalOffset);
    if (!PlausiblePtr(med)) return 0;

    unsigned int bits = 0;
    if (med->crippled)       bits |= kLatchCrippled;
    if (med->unconcious)     bits |= kLatchUnconcious;
    if (med->lowHealthKnockout)        bits |= kLatchSub50KO;
    if (med->bloodLossShock)bits |= kLatchBloodTrauma;
    if (med->rightArmUsable)     bits |= kLatchRightArmOk;
    if (med->leftArmUsable)      bits |= kLatchLeftArmOk;
    if (nextKnockoutAt) *nextKnockoutAt = med->nextKnockoutAt;
    if (koTimer) *koTimer = med->knockoutClock;   // H029
    return bits;
}

void ApplyLatch(Character* c, unsigned int bits, float nextKnockoutAt, float koTimer)
{
    if (c == 0) return;
    // C2 (read-KO): the owner's word for the puppet knockout gate - knocked out = `unconcious` set, or a
    // wake-up clock the owner still has running (the same bound as the write at the end).
    NoteOwnerKo(FindSpawnedUid(c),
                (bits & kLatchUnconcious) != 0 || kohold::ClockRuns(koTimer));
    MedicalSystem* med = (MedicalSystem*)((char*)c + kMedicalOffset);
    if (!PlausiblePtr(med)) return;

    // Written BEFORE the prone comparison in ApplyState, deliberately: `unconcious` is what the
    // peer's own collapse decision reads, so setting prone first and the flag second would leave
    // the engine one tick in which to undo us - which is precisely the 9-125 ms undo T047 caught
    // happening eight times.
    med->crippled        = (bits & kLatchCrippled)    != 0;
    med->unconcious      = (bits & kLatchUnconcious)  != 0;
    med->lowHealthKnockout         = (bits & kLatchSub50KO)     != 0;
    med->bloodLossShock = (bits & kLatchBloodTrauma) != 0;
    med->rightArmUsable      = (bits & kLatchRightArmOk)  != 0;
    med->leftArmUsable       = (bits & kLatchLeftArmOk)   != 0;
    med->nextKnockoutAt      = nextKnockoutAt;
    // H029: the wake-up clock. With it positive, the peer's own reassessCollapseMode sets `unconcious`, requests the
    // ragdoll, and threadedUpdatePeriodic keeps prone at 4 - nothing below is out-written any more.
    if (kohold::ClockWritable(koTimer)) med->knockoutClock = koTimer;
}

// One STATE because something about the character just CHANGED (it fell, woke, lost a limb, picked somebody up, sat down), or because its
// copy is new. Always on the reliable channel: the copy learns such a change from nothing else, and the periodic STATE can be
// statepace::kRoundMs away, on a full line several times that (sendbound.h kStateShare). Only the periodic STATE goes unreliably.
bool StatePush(unsigned int uid)
{
    // Only ever for characters WE own. Pushing state for someone else's character is the one
    // thing replication must never do, and the check is cheap enough to keep at the door.
    if (!net::IsUidMine(uid)) return false;

    float rec[32 * kPartFloats];
    float blood = 0.0f;
    int prone = 0, dead = 0;
    unsigned int latch = 0; float nextKO = 0.0f, koT = 0.0f;
    float rest[3] = { 0.0f, 0.0f, 0.0f };   // R3
    int nParts = SnapshotState(uid, rec, 32, &blood, &prone, &dead, &latch, &nextKO, &koT);
    if (nParts <= 0) return false;

    if (!AnnouncedToPeer(uid)) return false;   // H030
    float hg[2] = { 0.0f, 0.0f };   /* par5 */ coopstate::PoseWire pose;   // POSE (read-poses, 50)
    if (!net::SendState(uid, rec, nParts, blood, prone, dead, latch, nextKO, koT, CarryingUidOf(uid),
                       RestOfOwned(uid, rest) ? rest : 0,   /* R3 (read-ragdoll): where its ragdoll settled */
                       PoseOfOwned(uid, &pose) ? &pose : 0, HungerOfOwned(uid, hg),
                       LimbsOfOwned(uid), true)) return false;   /* LIMBS: also on a pushed / catch-up STATE; true = the reliable channel */
    InterlockedIncrement64(&g_stateSent);
    InterlockedIncrement64(&g_statePushed);
    return true;
}

// T-540 fold 3: the transition STATEs' channel outcomes (net/session.cpp SendState) as one REPORT token.
static std::string StateReliableToken()
{
    long long sent = 0, busy = 0;
    net::StateReliableCounts(&sent, &busy);
    return " stateReliable=" + N(sent) + " stateReliableSkippedBusy=" + N(busy);
}

// The periodic STATE's measured pace, in seconds between two updates of the same character that went out: the last one, the longest since
// this game started and since the last report, how many were over statepace::kLateMs, and how many were measured. A load or a stall
// counts: it is that long on the other screens too.
static std::string StateRoundToken()
{
    const std::string t = " stateRound[last,longest,longestSinceReport,over" + N((long long)(statepace::kLateMs / 1000)) + "s,measured]="
        + F2(g_stateRound.lastGapMs / 1000.0f) + "," + F2(g_stateRound.longestGapMs / 1000.0f) + "," + F2(g_stateRound.longestSinceReportMs / 1000.0f)
        + "," + N(g_stateRound.lateGaps) + "," + N(g_stateRound.gaps) + " stateOwned=" + N((long long)g_stateRound.rows.size());
    g_stateRound.longestSinceReportMs = 0;
    return t;
}

void ReportMedical()
{
    std::stringstream ss;
    ss << "[MEDICAL] REPORT medCalls=" << N(g_medCalls)
       << " ours=" << N(g_medCallsOurs)
       << " theirs=" << N(g_medCallsTheirs)
       << " medThread=" << N(g_medThreadId)
       << " statePerTick=" << N(g_statePerTick) << " stateRefreshSec=" << N((long long)(statepace::kRoundMs / 1000)) << StateRoundToken()
       << " medGate=" << N(g_medGate)
       << " medGated=" << N(g_medGated)
       << " stateSent=" << N(g_stateSent)
       << " (periodic=" << N(g_stateSent - g_statePushed)
       << " onEvent=" << N(g_statePushed) << ")"
       << StatsReportFields()   /* S1 (read-stats) */
       << " puppetKoRefused=" << N(g_puppetKoRefused)          // C2 (read-KO)
       << " puppetKoAllowedOwner=" << N(g_puppetKoAllowedOwner)
       << " puppetKoAllowedApplying=" << N(g_puppetKoAllowedApplying)
       << " koRefusedRebuild=" << N(g_puppetKoRefusedRebuild)          // crash1c (R2c)
       << " puppetKoAwaitingOwner=" << N(g_puppetKoAwaitingOwner)   /* a sneak knockout's knockout of a copy, applied by its owner */
       << " starveRoll[refused,letOwnerKo,refusedRebuild,ownerGone,unsure]=" << N(g_starveRefused) << "," << N(g_starveLetKo) << ","
       << N(g_starveRefusedRebuild) << "," << N(g_starveOwnerGone) << "," << N(g_starveUnsure)
       << " ownerKoTableFull=" << N(g_ownerKoTableFull)
       << " koHold[ticks,starts,endAwake,endForgot,endOwnerGone]=" << N(g_koHoldTicks) << "," << N(g_koHoldStarts) << ","   /* T-540 D1 */
       << N(g_koHoldEndAwake) << "," << N(g_koHoldEndForgot) << "," << N(g_koHoldEndOwnerGone)
       << " koHoldUndone=" << N(g_koHoldUndone)   /* T-540 fold 1 R2 */
       << StateReliableToken()   /* T-540 fold 3 */
       << " getupCopy[asked,notSafe]=" << N(g_getupAskedCopy) << "," << N(g_getupNotSafe)
       << " hungerCarried=" << N(g_hungerCarried)          /* par5 (parity P5) */
       << " hungerApplied=" << N(g_hungerApplied)
       << " hungerHeld=" << N(g_hungerHeld)
       << " hungerAbsent=" << N(g_hungerAbsent)
       << " hungerRefused=" << N(g_hungerRefused)
       << " hungerTableFull=" << N(g_hungerTableFull)
       << " copyDamageSkipped=" << N(g_copyDamageSkipped)          // C2-b (read-damage)
       << " copyDamagePassedMine=" << N(g_copyDamagePassedMine)
       << " copyDamagePassedOtherCaller=" << N(g_copyDamagePassedOtherCaller)
       << " god[on,damage,ko,hunger,body,tableFull]=" << N((long long)g_godOn) << "," << N(g_godDamageSkipped) << "," << N(g_godKoRefused)
       << "," << N(g_godHungerHeld) << "," << N(g_godBodyHeld) << "," << N(g_godTableFull)   /* T-1205 /god */
       << " deathApplied=" << N(g_deathApplied)          /* par6 (parity P6) */
       << " deathAlready=" << N(g_deathAlready)
       << " deathDeferred=" << N(g_deathDeferred)
       << " deathFault=" << N(g_deathFault)
       << " deathNoCopy=" << N(g_deathNoCopy) << " deathNoCopyNoRow=" << N(g_deathNoCopyNoRow) << " deathNoCopyUnlogged=" << N(g_deathNoCopyUnlogged)
       << " deathMissedApplied=" << N(g_deathMissedApplied)
       << " deathOwnerAliveCopyDead=" << N(g_deathOwnerAliveCopyDead)
       << " spawnFlagDeadSent=" << N(g_spawnFlagDeadSent)          /* T-303 */
       << " spawnFlagKoSent=" << N(g_spawnFlagKoSent)
       << " spawnDeadAtArrival=" << N(g_spawnDeadAtArrival)
       << " spawnDeadRetried=" << N(g_spawnDeadRetried)
       << " spawnDeadGaveUp=" << N(g_spawnDeadGaveUp)
       << " spawnDeadWasDead=" << N(g_spawnDeadWasDead)
       << " spawnDeadDropped=" << N(g_spawnDeadDropped)          /* T-303 fold 1 */
       << " spawnFlagDeadRecv=" << N(g_spawnFlagDeadRecv)
       << " spawnFlagKoRecv=" << N(g_spawnFlagKoRecv)
       << " spawnDeadLookApplied=" << N(g_spawnDeadLookApplied)
       << " spawnDeadNoLook=" << N(g_spawnDeadNoLook)
       << " deathHeldForLook=" << N(g_deathHeldForLook)
       << " decay[pinned,uids,unread]=" << N(g_decayPinned) << "," << N((long long)g_decayUids.size()) << "," << N(g_decayUnread)
       << " spawnDeadPending=" << N((long long)g_spawnDeadPending.size())
       << " copyDeathRefused=" << N(g_copyDeathRefused)
       << " copyDeathRefusedRebuild=" << N(g_copyDeathRefusedRebuild)
       << " copyDeathAllowedOwner=" << N(g_copyDeathAllowedOwner)
       << " copyDeathMedCleared=" << N(g_copyDeathMedCleared)
       << " ownerDeadTableFull=" << N(g_ownerDeadTableFull)
       << " copyWordsForgotten=" << N(g_copyWordsForgotten)
       << " killLever=" << N(g_killLever)
       << " copyDeathWorldRecord=" << N(g_copyDeathWorldRecord)   /* par6 fold (review-par6 #2) */
       << " copyDeathDeadNoClear=" << N(g_copyDeathDeadNoClear)   /* #8 */
       << " medicalDeathRefusedUndone=" << N(g_medicalDeathRefusedUndone)   /* par6b */
       << " deathReqQueued=" << N(g_deathReqQueued)               /* #1 */
       << " deathReqSent=" << N(g_deathReqSent)
       << " deathReqDropped=" << N(g_deathReqDropped)
       << " deathReqApplied=" << N(g_deathReqApplied)
       << " deathReqIgnored=" << N(g_deathReqIgnored)
       << CarryReportToken()   /* K1 (read-carry) */
       << PrisonReportToken()   /* arrest2 */
       << TreatReportToken()    /* heal1 */
       << RestReportToken()   /* R3 (read-ragdoll) */
       << GetupReportToken()   /* G1 (read-getup) */
       << SneakReportToken()   /* sneaking: STATE bit 7 */
       << PoseReportToken()   /* POSE (read-poses) */
       << JoinRebaseReportToken();   /* T-1569 D3 */
    DebugLog(ss.str());
    DebugLog(NameReportLine());   /* names1 */
    DebugLog(ResurrectReportLine());   /* T-556 */
    DebugLog(SlaveReportLine());   /* slave1 */
    DebugLog(CaptureReportLine());  /* P11 */
    DebugLog(TagsReportLine());   /* tags1 */
    DrainKoRefusals();
    DrainDeathRefusals();   /* par6 */
    DrainJoinRebase();   /* T-1569 D3 */
}

// partlist.h: the body's parts in wire order (../common/partorder.h). The list is read as the treatment hook always read it (count +0x198,
// array +0x1A0); the text id is GameData_stringID, a VS2010 std::string (inline buffer or pointer at +0, size +0x10, capacity +0x18).
const size_t kPartRecordIdOff = 0x58;   /* GameData_stringID (game/gamelayout.h) */
int PartsInWireOrder(const void* medical, MedicalSystem::HealthPartStatus** out, int cap)
{
    if (medical == 0 || out == 0 || cap <= 0) return -1;
    __try
    {
        const unsigned int n = *(const unsigned int*)((const char*)medical + kMsPartCount);
        if (n == 0) return 0;
        if (n > (unsigned int)cap || n > (unsigned int)partorder::kMaxParts) return -1;
        MedicalSystem::HealthPartStatus* const* const list = *(MedicalSystem::HealthPartStatus* const* const*)((const char*)medical + kMsPartArray);
        if (list == 0) return -1;
        partorder::PartKey key[partorder::kMaxParts];
        int listAt[partorder::kMaxParts];
        for (unsigned int i = 0; i < n; ++i)
        {
            const MedicalSystem::HealthPartStatus* const p = list[i];
            if (!PlausiblePtr(p)) return -1;   /* all or nothing */
            key[i].kind = (int)p->partKind;
            key[i].side = (int)p->side;
            key[i].id = 0; key[i].idLen = 0;
            const char* const rec = (const char*)p->data;
            if ((uintptr_t)rec < 0x10000u) continue;
            const char* const s = rec + kPartRecordIdOff;
            const size_t len = *(const size_t*)(s + 0x10);
            const size_t room = *(const size_t*)(s + 0x18);
            if (len == 0 || len > 256 || room < len) continue;
            key[i].id = room >= 16 ? *(const char* const*)s : s;
            key[i].idLen = (unsigned int)len;
        }
        if (partorder::Order(key, (int)n, listAt) == 0) return -1;
        for (unsigned int w = 0; w < n; ++w) out[w] = list[listAt[w]];
        return (int)n;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// F128: `updateDamageState` (0x645DD0) does NOT loop over parts - it reads exactly two,
// cached at MedicalSystem+0x80 and +0x88, and only those two drive the aggregate state.
// Three parts collapsed on both machines in T040 and nobody went down, because the
// collapsed ones were not these. Resolving which INDEX each vital pointer is turns that
// from an offline inference into something a log line states outright.
int VitalPartIndex(MedicalSystem* med, int which)   // which: 0 -> +0x80, 1 -> +0x88
{
    if (!PlausiblePtr(med)) return -1;
    void* vital = *(void**)((char*)med + (which == 0 ? 0x80 : 0x88));
    if (!PlausiblePtr(vital)) return -1;
    MedicalSystem::HealthPartStatus* part[partorder::kMaxParts];
    const int n = PartsInWireOrder(med, part, partorder::kMaxParts);   // the place `wound` and the [ATTACK] health line count by
    for (int i = 0; i < n; ++i)
        if ((void*)part[i] == vital) return i;
    return -1;   // a vital part that is not in the indexed list would itself be a finding
}

// TEST HARNESS ONLY - damage a specific part directly, on a character we own.
//
// Four consecutive runs staged three-attacker brawls and produced a knockout twice, in
// opposite directions, and not at all the third and fourth time. Waiting for the AI to
// deliver a decisive blow to the right limb is not a test, it is a lottery. This makes the
// input deterministic so the QUESTION (does the peer follow the authority into KO?) can
// finally be asked without depending on luck.
//
// It writes only the authority's own copy; the existing replication carries it from there,
// which is exactly the path under test.
// The part is its wire place (partlist.h - the same part on every game) or its record's name as statedump's parts= prints it (Chest,
// Left_Arm). The reply says what was written, or why nothing was; the knock-out itself is not attempted here.
static void LimbPartName(const char* part, char* out, int cap);   /* below */
std::string PartRecordName(const void* part)
{
    char name[32];
    LimbPartName((const char*)part, name, (int)sizeof name);
    return name;
}
std::string WoundPartLever(unsigned int uid, const std::string& partWord, float stun, float cut)
{
    if (!net::IsUidMine(uid))
    {
        ErrorLog("[WOUND] wound refused: uid " + N(uid) + " is not ours - writing a character"
                 " we do not own is the one thing replication must never do");
        return "error wound: uid " + N(uid) + " is not ours - this game does not drive it";
    }
    Character* c = FindSpawned(uid);
    if (c == 0) { ErrorLog("[WOUND] wound: no local object for uid " + N(uid)); return "error wound: no local object for uid " + N(uid); }

    MedicalSystem* med = (MedicalSystem*)((char*)c + kMedicalOffset);
    if (!PlausiblePtr(med)) return "error wound: the medical system of uid " + N(uid) + " is unreadable";
    MedicalSystem::HealthPartStatus* parts[partorder::kMaxParts];
    const int n = PartsInWireOrder(med, parts, partorder::kMaxParts);
    if (n < 0) return "error wound: the body parts of uid " + N(uid) + " are unreadable";
    int part = -1;
    if (!partWord.empty() && partWord.size() <= 2 && partWord.find_first_not_of("0123456789") == std::string::npos) part = std::atoi(partWord.c_str());
    else
        for (int i = 0; i < n && part < 0; ++i) if (PartRecordName(parts[i]) == partWord) part = i;
    if (part < 0 || part >= n)
    {
        ErrorLog("[WOUND] wound refused: no part '" + partWord + "' (0.." + N(n - 1) + " or a part's name)");
        return "error wound: no part '" + partWord + "' (0.." + N(n - 1) + " or a part's name)";
    }
    MedicalSystem::HealthPartStatus* p = parts[part];

    p->stunDamage += stun;
    p->flesh     -= cut;
    p->recomputeHealth();
    med->clampHealth();

    const std::string line = "wound uid=" + N(uid) + " part=" + N(part) + " name=" + PartRecordName(p)
             + " +stun=" + F2(stun) + " -flesh=" + F2(cut)
             + " -> f=" + F2(p->flesh) + " stun=" + F2(p->stunDamage)
             + " coll=" + F2(p->flesh - p->stunDamage + p->splintLevel)
             + " prone=" + N((int)c->poseState());
    DebugLog("[WOUND] " + line);
    return "ok " + line + " knockout=not-attempted (wound only damages a part; koself is the sure knock-out)";
}

// PROBE P017 - see medical.h. Named fields, not raw offsets: the header declares every one of
// these, and a line that reads `sub50=1` explains itself in a log a month from now in a way
// that `+0x162=1` never will.
std::string LatchString(Character* c)
{
    if (c == 0) return "latch=?";
    MedicalSystem* med = (MedicalSystem*)((char*)c + kMedicalOffset);
    if (!PlausiblePtr(med)) return "latch=unreadable";

    return std::string("crip=")  + N(med->crippled        ? 1 : 0)
         + " unc="              + N(med->unconcious       ? 1 : 0)
         + " sub50="            + N(med->lowHealthKnockout          ? 1 : 0)
         + " blt="              + N(med->bloodLossShock  ? 1 : 0)
         + " mdead="            + N(med->dead             ? 1 : 0)
         + " rok="              + N(med->rightArmUsable       ? 1 : 0)
         + " lok="              + N(med->leftArmUsable        ? 1 : 0)
         + " nextKO="           + F2(med->nextKnockoutAt)
         + " koT="              + F2(med->knockoutClock);   // H029: the clock that decides the KO
}

void SetMedicalGate(bool on)
{
    InterlockedExchange(&g_medGate, on ? 1 : 0);
    DebugLog(std::string("[MEDGATE] medical gate ") + (on ? "ON" : "OFF")
             + " - characters we do NOT own "
             + (on ? "no longer run their own medical simulation; the authority's STATE is the"
                     " only thing that moves them"
                   : "simulate medicine locally again (the original behaviour)")
             + ". gatedSoFar=" + N(g_medGated));
}

void ReportKO(unsigned int uid)
{
    Character* c = FindSpawned(uid);
    if (c == 0)
    {
        DebugLog("[WOUND] ko: no local object for uid " + N(uid));
        return;
    }

    MedicalSystem* med = (MedicalSystem*)((char*)c + kMedicalOffset);

    // PoseState: 0 NORMAL, 1 STAYING_LOW, 2 CRIPPLED, 3 PLAYING_DEAD, 4 KO.
    // Printed as a NUMBER AND a name - a bare integer in a log is the kind of value that
    // gets misread months later, and a bare name loses the ordering.
    int prone = (int)c->poseState();
    const char* proneName =
        prone == 0 ? "NORMAL" : prone == 1 ? "STAYING_LOW" : prone == 2 ? "CRIPPLED" :
        prone == 3 ? "PLAYING_DEAD" : prone == 4 ? "KO" : "?";

    DebugLog("[WOUND] ko uid=" + N(uid)
             + " prone=" + N(prone) + "(" + proneName + ")"
             + " dead=" + N(c->hasDied() ? 1 : 0)
             + " blood=" + F2(med->blood)
             + " bleedRatePerSec=" + F2(med->bleedRate)
             + " vital=" + N(VitalPartIndex(med, 0)) + "," + N(VitalPartIndex(med, 1))
             + " mine=" + N(net::IsUidMine(uid) ? 1 : 0)
             + " " + LatchString(c));
}

// THE PLAYER'S OWN TREATMENT ORDER (TEST-ONLY lever `playerorder`). A right-click on a patient runs the selection handler (address
// table: AddOrderSelectedCharacters), which runs the refusal check and then Character's player-order entry (AddOrder) with
// (character, 0, task, target, shift, clear, &Ogre::Vector3::ZERO); the engine's callers load that last pointer from the import slot
// of Ogre::Vector3::ZERO (AddOrderArgGlobal). Task 25 is first aid, task 60 robot repair. The medic's AI pops a treatment order whose
// score is 0 or below, so before the order the lever reads what the score is made of: the patient's needs (MedicalSystem embedded at
// Character +0x458: +0xAC first aid, +0xA8 repair, +0x164 dead - the engine's need reader returns exactly these), the medic's kits
// (Inventory* at Character +0x2E8: item count +0x18, Item* array +0x20, item type +0x124; type 1 first-aid kit, 0xC robot repair
// kit - the engine's has-item-of-type reads the same) and the score itself (AI_treatScore: float(medic, patient, useFirstAidKit,
// useRepairKit); a player-faction medic scores a need only with its kit flag set). Every read and both engine calls are guarded:
// a wrong offset prints garbage or '?', never a crash.
static unsigned long long kPoAddOrderRva = 0; static coop::AddrReg kPoAddOrderRva_reg("AddOrder", &kPoAddOrderRva);   /* Steam_1.0.65 0x5D1640, Steam_1.0.68 0x5D20D0 */
static unsigned long long kPoZeroSlotRva = 0; static coop::AddrReg kPoZeroSlotRva_reg("AddOrderArgGlobal", &kPoZeroSlotRva);   /* Steam_1.0.65 0x2246C68, Steam_1.0.68 0x2247C90 */
static unsigned long long kPoTreatScoreRva = 0; static coop::AddrReg kPoTreatScoreRva_reg("AI_treatScore", &kPoTreatScoreRva);   /* Steam_1.0.65 0x997330, Steam_1.0.68 0x998200 */
typedef void (*PoAddOrderFn)(void* who, void* a2, int taskType, void* target, char shift, char clearOld, unsigned long long zeroVec);
typedef float (*PoTreatScoreFn)(void* medic, void* patient, bool useFirstAidKit, bool useRepairKit);
static const size_t kPoMedical = 0x458, kPoNeedRepair = 0xA8, kPoNeedAid = 0xAC, kPoDead = 0x164;
static const size_t kPoInventory = 0x2E8, kPoInvCount = 0x18, kPoInvArray = 0x20, kPoItemType = 0x124;
static const int kPoKitFirstAid = 1, kPoKitRepair = 0xC;
static const unsigned int kPoInvMax = 4096;   /* a count above this is not a real inventory: the walk is not made */

struct PlayerOrderRead
{
    int needsOk; float needAid; float needRepair; int dead;
    int kitsOk; int kit1; int kitC;
    int scoreOk; float score;
};

static void PlayerOrderNeedsPod(const char* patient, PlayerOrderRead* r)
{
    __try
    {
        const char* ms = patient + kPoMedical;
        r->needAid = *(const float*)(ms + kPoNeedAid);
        r->needRepair = *(const float*)(ms + kPoNeedRepair);
        r->dead = *(const unsigned char*)(ms + kPoDead) != 0 ? 1 : 0;
        r->needsOk = 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { r->needsOk = 0; }
}

static void PlayerOrderKitsPod(const char* medic, PlayerOrderRead* r)
{
    __try
    {
        r->kit1 = 0; r->kitC = 0;
        const char* inv = *(const char* const*)(medic + kPoInventory);
        if (inv == 0) { r->kitsOk = 1; return; }   /* no inventory: no kit */
        const unsigned int n = *(const unsigned int*)(inv + kPoInvCount);
        const char* const* arr = *(const char* const* const*)(inv + kPoInvArray);
        if (n > kPoInvMax || (n != 0 && arr == 0)) return;   /* kitsOk stays 0: printed as '?' */
        for (unsigned int i = 0; i < n; ++i)
        {
            const char* it = arr[i];
            if (it == 0) continue;
            const int type = *(const int*)(it + kPoItemType);
            if (type == kPoKitFirstAid) ++r->kit1;
            else if (type == kPoKitRepair) ++r->kitC;
        }
        r->kitsOk = 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { r->kitsOk = 0; r->kit1 = 0; r->kitC = 0; }
}

static void PlayerOrderScorePod(void* medic, void* patient, bool useKit1, bool useKitC, PlayerOrderRead* r)
{
    if (kPoTreatScoreRva == 0) return;   /* scoreOk stays 0: printed as '?' */
    const PoTreatScoreFn fn = (PoTreatScoreFn)((uintptr_t)::GetModuleHandleA(0) + (uintptr_t)kPoTreatScoreRva);
    __try { r->score = fn(medic, patient, useKit1, useKitC); r->scoreOk = 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { r->scoreOk = 0; }
}

static int PlayerOrderGivePod(void* medic, void* patient, int task, char clearOld)   /* 1 given, 0 no address, -1 faulted */
{
    if (kPoAddOrderRva == 0 || kPoZeroSlotRva == 0) return 0;
    const uintptr_t base = (uintptr_t)::GetModuleHandleA(0);
    const PoAddOrderFn fn = (PoAddOrderFn)(base + (uintptr_t)kPoAddOrderRva);
    __try
    {
        const unsigned long long zeroVec = *(const unsigned long long*)(base + (uintptr_t)kPoZeroSlotRva);
        fn(medic, 0, task, patient, 0, clearOld, zeroVec);   /* shift 0; clearOld 1 = the old orders go first, as a plain right-click */
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

static void PlayerOrderFloat(char* out, size_t cap, int ok, float v)
{
    if (ok) _snprintf(out, cap, "%.3f", v); else _snprintf(out, cap, "?");
    out[cap - 1] = 0;
}

bool PlayerOrderLever(unsigned int medicUid, unsigned int patientUid, int task)
{
    ::Character* medic = medicUid != 0 ? FindSpawned(medicUid) : 0;
    ::Character* patient = patientUid != 0 ? FindSpawned(patientUid) : 0;
    const bool mine = medicUid != 0 && net::IsUidMine(medicUid);
    const bool taskOk = task == 25 || task == 60;
    PlayerOrderRead r;
    r.needsOk = 0; r.needAid = 0.0f; r.needRepair = 0.0f; r.dead = 0;
    r.kitsOk = 0; r.kit1 = 0; r.kitC = 0;
    r.scoreOk = 0; r.score = 0.0f;
    if (patient != 0) PlayerOrderNeedsPod((const char*)patient, &r);
    if (medic != 0) PlayerOrderKitsPod((const char*)medic, &r);
    if (medic != 0 && patient != 0 && taskOk)
        PlayerOrderScorePod(medic, patient, task == 25 && r.kit1 > 0, task == 60 && r.kitC > 0, &r);
    const char* why = 0;
    if (!taskOk) why = "task";
    else if (medic == 0) why = "medic-not-found";
    else if (patient == 0) why = "patient-not-found";
    else if (!mine) why = "medic-not-mine";
    int called = 0;
    if (why == 0)
    {
        const int g = PlayerOrderGivePod(medic, patient, task, 1);
        if (g == 1) called = 1;
        else why = g == 0 ? "no-address" : "fault";
    }
    char fAid[32], fRep[32], fScore[32], fDead[8], fK1[16], fKc[16];
    PlayerOrderFloat(fAid, sizeof(fAid), r.needsOk, r.needAid);
    PlayerOrderFloat(fRep, sizeof(fRep), r.needsOk, r.needRepair);
    PlayerOrderFloat(fScore, sizeof(fScore), r.scoreOk, r.score);
    if (r.needsOk) _snprintf(fDead, sizeof(fDead), "%d", r.dead); else _snprintf(fDead, sizeof(fDead), "?");
    if (r.kitsOk) { _snprintf(fK1, sizeof(fK1), "%d", r.kit1); _snprintf(fKc, sizeof(fKc), "%d", r.kitC); }
    else { _snprintf(fK1, sizeof(fK1), "?"); _snprintf(fKc, sizeof(fKc), "?"); }
    fDead[sizeof(fDead) - 1] = 0; fK1[sizeof(fK1) - 1] = 0; fKc[sizeof(fKc) - 1] = 0;
    char line[512];
    _snprintf(line, sizeof(line), "[HEAL] playerorder medic=%u patient=%u task=%d needAid=%s needRepair=%s dead=%s kit1=%s kitC=%s score=%s called=%d%s%s",
              medicUid, patientUid, task, fAid, fRep, fDead, fK1, fKc, fScore, called, why != 0 ? " why=" : "", why != 0 ? why : "");
    line[sizeof(line) - 1] = 0;
    DebugLog(line);
    return called != 0;
}

#ifdef SW_DEV_BUILD
/* TEST-ONLY lever, DEV build: `guardcapture <guard> <target> [seconds]` gives this game's own NPC the two orders the talk's action 29
   (arrest the target, Dialogue::_doActions) gives its speaker, through the same engine entry (AddOrder): Capture Target (0xF0, the old
   orders cleared), then find a cage and put them in (0x70, added behind it). Nothing else of the talk runs: no bounty, no squad
   memory. The guard's goal is watched for `seconds` ([SPAWNTIME] lines: each change, then `finished`), from before the orders.
   `guardcapture <guard> end` puts a Move order to where he stands in place of his orders, and watches him the same way. One [TEST]
   guardcapture line with his place, the target's distance and the target's current town (for `end`: the last target's). MAIN THREAD. */
std::string CharTownWords(void* ch);   /* items.cpp: a character's current town in words */
static const int kGcCaptureTask = 0xF0, kGcCageTask = 0x70, kGcMoveTask = 29;
static unsigned int g_gcTarget = 0;   /* the last target ordered; `end` reports on it */
std::string GuardCaptureLever(unsigned int guardUid, unsigned int targetUid, int seconds)
{
    const bool end = targetUid == 0;
    const unsigned int tu = end ? g_gcTarget : targetUid;
    ::Character* const guard = guardUid != 0 ? FindSpawned(guardUid) : 0;
    ::Character* const target = tu != 0 ? FindSpawned(tu) : 0;
    Ogre::Vector3 gp(0.0f, 0.0f, 0.0f), tp(0.0f, 0.0f, 0.0f);
    const char* why = 0;
    if (EngineWritesBlocked()) why = "a world is loading";
    else if (guard == 0 || !SafeReadPosition(guard, &gp)) why = "the guard is not on this game";
    else if (!net::IsUidMine(guardUid)) why = "the guard is not run by this game";
    else if (!end && (target == 0 || target == guard)) why = "the target is not on this game, or is the guard";
    const bool targetRead = target != 0 && SafeReadPosition(target, &tp);
    int first = 0, second = 0;
    if (why == 0)
    {
        WatchTask(guardUid, seconds);
        if (end) { if (!InjectOrder(guard, kGcMoveTask, 0, gp)) why = "the Move order was not given"; }
        else
        {
            g_gcTarget = targetUid;
            first = PlayerOrderGivePod(guard, target, kGcCaptureTask, 1);
            if (first == 1) second = PlayerOrderGivePod(guard, target, kGcCageTask, 0);
            if (first != 1 || second != 1) why = (first == 0) ? "AddOrder is not in the address table" : "the engine call faulted";
        }
    }
    std::string line = std::string("guardcapture ") + (end ? "end" : "order") + " guard=" + N(guardUid) + " at=" + N((long long)gp.x) + "," + N((long long)gp.z)
                       + " target=" + N(tu);
    if (targetRead)
    {
        const float dx = tp.x - gp.x, dz = tp.z - gp.z;
        line += " targetMine=" + N(net::IsUidMine(tu) ? 1 : 0) + " targetAt=" + N((long long)tp.x) + "," + N((long long)tp.z)
              + " dist=" + N((long long)sqrt((double)(dx * dx + dz * dz))) + " targetTown=" + CharTownWords((void*)target);
    }
    if (!end) line += " given[capture,cage]=" + N(first) + "," + N(second);
    if (why != 0) line += std::string(" REFUSED: ") + why;
    DebugLog("[TEST] " + line);
    return (why != 0 ? "error " : "ok ") + line;
}
/* TEST-ONLY lever, DEV build: `kidnaporder <who> <body>` - this game's own character gets the order "Kidnap" (0xF6) on the body through the
   entry a right-click reaches (AddOrder, the old orders cleared): the character walks there, commits the crime and picks the body up. The
   menu offers it only on a body of another faction that has a current town no player owns, without a bounty (0x7963E0); the lever asks
   none of that, and says the body's town. MAIN THREAD. */
int CopyDowned(::Character* c);   /* appearance.cpp: 1 lying or unconscious, 0 standing, -1 unreadable */
static const int kKoKidnapTask = 0xF6;
std::string KidnapOrderLever(unsigned int whoUid, unsigned int bodyUid)
{
    ::Character* const who = whoUid != 0 ? FindSpawned(whoUid) : 0;
    ::Character* const body = bodyUid != 0 ? FindSpawned(bodyUid) : 0;
    Ogre::Vector3 wp(0.0f, 0.0f, 0.0f), bp(0.0f, 0.0f, 0.0f);
    const char* why = 0;
    if (EngineWritesBlocked()) why = "a world is loading";
    else if (who == 0 || !SafeReadPosition(who, &wp)) why = "the character is not on this game";
    else if (!net::IsUidMine(whoUid)) why = "the character is not run by this game";
    else if (body == 0 || body == who || !SafeReadPosition(body, &bp)) why = "the body is not on this game, or is the character";
    std::string line = "kidnaporder who=" + N(whoUid) + " body=" + N(bodyUid);
    if (why == 0)
    {
        const float dx = bp.x - wp.x, dz = bp.z - wp.z;
        const int down = CopyDowned(body);
        line += " at=" + N((long long)wp.x) + "," + N((long long)wp.z) + " bodyAt=" + N((long long)bp.x) + "," + N((long long)bp.z)
              + " dist=" + N((long long)sqrt((double)(dx * dx + dz * dz))) + " bodyMine=" + N(net::IsUidMine(bodyUid) ? 1 : 0) + " bodyDown=" + N(down)
              + " bodyTown=" + CharTownWords((void*)body);
        if (down != 1) why = "the body is not down";
        else
        {
            const int g = PlayerOrderGivePod(who, body, kKoKidnapTask, 1);
            line += " given=" + N(g);
            if (g != 1) why = g == 0 ? "AddOrder is not in the address table" : "the engine call faulted";
        }
    }
    if (why != 0) line += std::string(" REFUSED: ") + why;
    DebugLog("[TEST] " + line);
    return (why != 0 ? "error " : "ok ") + line;
}
#endif

/* T-1429 (F2378 step 2, store.cpp HbNoteBands): a LIVING character's limb health - each part's flesh (HealthPartStatus +0x40) over its
   maximum (+0x54), sqevent::LimbShare (1.0 = whole; NaN when the maximum does not read above 0) into out[] (review fold 2: not the
   engine's +0x60 fraction, which reads below 0 on slightly hurt limbs - 05-findings F119), read through the part array the treatment catch reads (TreatPartsRead:
   MedicalSystem +0x198 count, +0x1A0 array) and the MedicalSystem's dead flag (+0x164, MedicalSystem_dead). In the engine's own list
   order, made with the body: the reader compares it only with its own earlier reads of these bodies. The part count; 0 = dead or
   no parts; -1 = unreadable or more than cap parts. Guarded: a fault reads as -1. Any thread; called by the main thread's 1 s walk. */
int LimbHealthRead(const void* character, float* out, int cap)
{
    if (character == 0 || out == 0 || cap <= 0) return -1;
    __try
    {
        const char* const ms = (const char*)character + kMedicalOffset;
        if (*(const bool*)(ms + kMsDeadFlag)) return 0;
        const unsigned int n = *(const unsigned int*)(ms + kMsPartCount);
        if (n > (unsigned int)cap) return -1;
        const char* const* parts = *(const char* const* const*)(ms + kMsPartArray);
        if (n > 0 && parts == 0) return -1;
        for (unsigned int i = 0; i < n; ++i)
            out[i] = parts[i] != 0 ? sqevent::LimbShare(*(const float*)(parts[i] + kPartFlesh), *(const float*)(parts[i] + kPartMaxHealth)) : -1000.0f;
        return (int)n;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* T-1552 (diagnostic, store.cpp HbLogCharValues): a LIVING character's raw limb values - each part's flesh (+0x40) and maximum (+0x54)
   into flesh[] / maxh[] (a missing part: -1000 / 0), and (T3253, F2396) which limb it is: its part kind (+0x08, BodyPartKind) and side
   (+0x20, BodySide) into kind[] / side[] (a missing part: -1 / -1), so a limb is named, not counted by its place in the list - the
   engine's own order, on purpose: a dump then shows that two games list one person's parts differently.
   The part count; 0 = dead or no parts; -1 = unreadable or more than cap parts. Guarded: a fault reads as -1. MAIN THREAD (log lines
   only - nothing is written). */
const size_t kPartKind = 0x08;           /* T-1552: HealthPartStatus::partKind (game/gamelayout.h HealthPartStatus_partKind; a 4-byte enum) */
const size_t kPartSide = 0x20;           /* T-1552: HealthPartStatus::side (HealthPartStatus_side; BodySide, a 4-byte enum) */
/* T-1552 (T3253: two limbs both read kind 0 side 0 - Inferred chest and stomach): a part's data record name, so a limb is named by
   the game's own record. HealthPartStatus +0x00 is its GameData* (game/gamelayout.h HealthPartStatus_data; the struct is not
   polymorphic), and GameData +0x28 its name (GameData_name, a VS2010 std::string: inline buffer or pointer at +0, size +0x10,
   capacity +0x18). Spaces and commas become '_' so the name is one word of a log line. Its own guard: a fault, no record or an
   implausible length gives "?" and the part's values are still read. Log only. */
const size_t kPartData = 0x00;          /* HealthPartStatus_data (GameData*) */
const size_t kGameDataName = 0x28;      /* GameData_name (std::string) */
static void LimbPartName(const char* part, char* out, int cap)
{
    out[0] = '?'; out[1] = 0;
    if (part == 0 || cap < 2) return;
    __try
    {
        const char* const gd = *(const char* const*)(part + kPartData);
        if ((uintptr_t)gd < 0x10000u) return;
        const char* const s = gd + kGameDataName;
        const size_t len = *(const size_t*)(s + 0x10);
        const size_t res = *(const size_t*)(s + 0x18);
        if (len == 0 || len > 256 || res < len) return;
        const char* const p = (res >= 16) ? *(const char* const*)s : s;
        size_t n = len; if (n > (size_t)(cap - 1)) n = (size_t)(cap - 1);
        for (size_t i = 0; i < n; ++i) { const char c = p[i]; out[i] = (c == ' ' || c == ',' || c == '=' || (unsigned char)c < 0x20) ? '_' : c; }
        out[n] = 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = '?'; out[1] = 0; }
}
/* names (may be 0): cap rows of nameCap chars - each part's data record name (LimbPartName); a missing part: "-" */
int LimbRawRead(const void* character, float* flesh, float* maxh, int* kind, int* side, int cap, char* names, int nameCap)
{
    if (character == 0 || flesh == 0 || maxh == 0 || kind == 0 || side == 0 || cap <= 0) return -1;
    __try
    {
        const char* const ms = (const char*)character + kMedicalOffset;
        if (*(const bool*)(ms + kMsDeadFlag)) return 0;
        const unsigned int n = *(const unsigned int*)(ms + kMsPartCount);
        if (n > (unsigned int)cap) return -1;
        const char* const* parts = *(const char* const* const*)(ms + kMsPartArray);
        if (n > 0 && parts == 0) return -1;
        for (unsigned int i = 0; i < n; ++i)
        {
            flesh[i] = parts[i] != 0 ? *(const float*)(parts[i] + kPartFlesh) : -1000.0f;
            maxh[i] = parts[i] != 0 ? *(const float*)(parts[i] + kPartMaxHealth) : 0.0f;
            kind[i] = parts[i] != 0 ? *(const int*)(parts[i] + kPartKind) : -1;
            side[i] = parts[i] != 0 ? *(const int*)(parts[i] + kPartSide) : -1;
            if (names != 0 && nameCap >= 2) { char* const nm = names + (size_t)i * (size_t)nameCap; if (parts[i] != 0) LimbPartName(parts[i], nm, nameCap); else { nm[0] = '-'; nm[1] = 0; } }
        }
        return (int)n;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}


/* Owner 2038 (F2445 R3, REPORT FILE ONLY): report.txt's body-part block - for the selected characters (or, with none selected or
   the selection unreadable, every character this game drives): each part's health (flesh), its maximum (age * maxHealthBase *
   healthScale), its ceiling (that maximum less limb wear - what MedicalSystem::clampHealth holds it to, AdminHealOwned's bound),
   limb wear, whether a robotic limb is fitted on its limb (clothing.cpp LimbStatesRead), and who writes it: a character this game
   drives is written by this game's engine; any other is overwritten from its driving game's STATE (spawn.cpp, every part's six
   floats). Uids only - no names. MAIN THREAD (bugreport.cpp FillJob). */
struct BodyRow { int kind, side; float flesh, stun, wear, maxBase, age, scale; };
static int BodyRowsPod(void* character, BodyRow* rows, int cap, int* dead)
{
    __try
    {
        MedicalSystem* med = (MedicalSystem*)((char*)character + kMedicalOffset);
        *dead = med->dead ? 1 : 0;
        MedicalSystem::HealthPartStatus* part[partorder::kMaxParts];
        const int count = PartsInWireOrder(med, part, partorder::kMaxParts);   /* `part 3` is the same part in two players' reports */
        if (count <= 0 || count > cap) return -1;
        for (int i = 0; i < count; ++i)
        {
            const MedicalSystem::HealthPartStatus* const p = part[i];
            BodyRow& r = rows[i];
            r.kind = (int)p->partKind; r.side = (int)p->side;
            r.flesh = p->flesh; r.stun = p->stunDamage; r.wear = p->limbWear;
            r.maxBase = p->maxHealthBase; r.age = p->age; r.scale = p->healthScale;
        }
        return count;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
std::string MedicalBodyReportText()
{
    const int kChars = 8;
    const size_t kTextCap = 7000;
    void* chars[16];
    int n = SelectedCharacters(chars, 16);
    const char* from = "the selected characters";
    if (n <= 0)
    {
        from = "no selection read - every character this game drives";
        std::vector<unsigned int> owned;
        net::OwnedUidsSnapshot(&owned);
        n = 0;
        for (size_t i = 0; i < owned.size() && n < 16; ++i) { ::Character* c = FindSpawned(owned[i]); if (c != 0) chars[n++] = c; }
    }
    std::string t = std::string("Body parts (") + from + "; uids only):\r\n";
    if (n <= 0) return t + "  none read\r\n\r\n";
    char line[400];
    for (int k = 0; k < n && k < kChars; ++k)
    {
        void* const c = chars[k];
        const unsigned int uid = (c != 0) ? FindSpawnedUid(c) : 0u;
        const int mine = (uid != 0 && net::IsUidMine(uid)) ? 1 : 0;
        BodyRow rows[32];
        int dead = 0;
        const int count = (c != 0 && PlausiblePtr(c)) ? BodyRowsPod(c, rows, 32, &dead) : -1;
        int limbs[cooplimb::kLimbCount];
        const int limbsRead = (count > 0) ? LimbStatesRead(c, limbs) : -1;
        _snprintf_s(line, sizeof line, _TRUNCATE, "Character uid=%u driven by=%s written by=%s dead=%d parts=%d\r\n", uid,
                    uid == 0 ? "unknown (not in the mod's table)" : (mine != 0 ? "this game" : "another game"),
                    mine != 0 ? "this game's engine" : "the driving game's updates (each STATE writes every part)", dead, count);
        t += line;
        for (int i = 0; i < count; ++i)
        {
            const BodyRow& r = rows[i];
            const int limb = cooplimb::LimbOfPart(r.kind, r.side);
            const float maxv = r.age * r.maxBase * r.scale;
            const char* robot = (limb < 0) ? "no (not a limb)" : (limbsRead < 0 ? "?" : (limbsRead == 1 && limbs[limb] == (int)cooplimb::kLimbReplaced) ? "yes" : "no");
            _snprintf_s(line, sizeof line, _TRUNCATE, "  part %d kind=%d side=%d limb=%d health=%.2f max=%.2f ceiling=%.2f limbWear=%.2f stun=%.2f maxBase=%.2f robotic=%s\r\n",
                        i, r.kind, r.side, limb, r.flesh, maxv, maxv - r.wear, r.wear, r.stun, r.maxBase, robot);
            t += line;
        }
        if (t.size() > kTextCap) { t += "  (more characters not listed: the block's size cap)\r\n"; break; }
    }
    if (n > kChars) t += "  (" + N(n - kChars) + " more characters not listed)\r\n";
    return t + "\r\n";
}
} // namespace coop

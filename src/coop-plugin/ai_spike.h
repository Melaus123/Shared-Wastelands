// ai_spike - PROBE P006: per-entity AI suppression spike (hypothesis H004, was H001).
// See ai_spike.cpp for the full rationale and threading rules.
#pragma once

#include <string>   // F330: FreezeDiagnosis returns one

class Character;

namespace coop {

// Install hooks: Character::threadedUpdate (locomotion, AI thread),
// Character::update (main thread), AI::periodicUpdate (decisions - F059/F060).
void InstallAiSpike();

// Arm capture with decision suppression pre-enabled: the next character captured has its
// AI::periodicUpdate skipped (no new goals chosen) while it keeps executing and moving.
void ArmSuppression();

// Capture a target but leave its decisions intact - baseline for the same character.
void ArmWatch();

// Capture the first PLAYER-SQUAD character (known mobile; the real co-op puppet case).
void ArmWatchPlayer();

// Toggle DECISION suppression (AI::periodicUpdate gate) on an already-captured target.
void SetSuppress(bool on);

// Toggle the LOCOMOTION freeze (Character::threadedUpdate gate, the F058 lever) on an
// already-captured target. Independent of decision suppression.
void SetFreeze(bool on);

// Order the captured target to walk to (current position + dx, dz). Returns false if
// there is no target or the reconstructed movement pointer fails validation.
bool MoveTarget(float dx, float dz);

// Drive the target directly for N frames using STEER_BY_DIRECTION (audit sec.12 puppet lever).
// Unlike MoveTarget this is a CONTINUOUS command re-applied every frame.
bool DriveTarget(float dx, float dz, int frames);

// Log current counters (called from the command channel).
void ReportSuppression();

// F145: total engine activity, for the freeze watch in soak.cpp.
//
// T046 caught instance A's world simulation STOPPING mid-run - `aiTotal`, `tuTotal` and
// `upTotal` byte-identical across four samples spanning >=346 s - while frames kept advancing
// at 9-10 ms, the mod pump kept sending, and nothing looked wrong. The executor nearly reported
// it as "the two engines derive prone differently from identical health", which would have been
// a major and entirely false finding. **A frozen engine derives nothing.**
//
// It was only caught because they happened to take extra `netstat` samples. An unattended
// 45-60 minute soak would have produced an hour of confident nonsense.
long long WorldActivityTotal();

// F330 - what to print WHEN the world freezes. T091's host froze for 440 s and the eight repeated
// "still frozen" lines carried no evidence at all. This reports whether the engine's worker threads
// are ALIVE (blocked/idle) or EXITED - different failures needing different investigations.
// Main thread, once per freeze edge. Never on a hot path.
std::string FreezeDiagnosis();

// P26 stage 0 fold 1 (T631): which engine thread this file has recorded a thread id is - "aiThread(...)", "locomotionThread(...)",
// ... - or "unnamed" (none of them, or that detour has not run yet). Plain compares; any thread.
const char* EngineThreadNameOf(unsigned long tid);

// Stop suppressing.
void ReleaseSuppression();

// The currently captured target (0 if none). Main thread only.
::Character* GetTarget();
// H030: clear the watch if `obj` is the target (call from the destroy detour). Main thread only.
void ForgetTarget(const void* obj);
// The destroy hook, after the engine accepted a destroy: the watch is let go if it names `obj`, uid or not. Any thread; no log, no lock.
void TargetDestroyAccepted(const void* obj);
// Every frame, from ZonesTick: the destroy hook's owed line; a held character the engine no longer knows is let go; one held who is dead or
// cannot be read gives way to a living player character of this game. Main thread.
void WatchTick();
// T-1479 (F2050): true while a watched character is held, even one the engine no longer knows (GetTarget then answers 0). Main thread.
bool TargetHeld();
#ifdef SW_DEV_BUILD
// TEST-ONLY (command_channel.cpp `watchplayer squad <n>`): `c` becomes the captured target, its decisions intact. false = not a live
// player character, nothing changed. Main thread only.
bool WatchCharacter(::Character* c);
#endif
// T-1479 (F2050): " pick[held,target,autoCaptured,byVerb,forgotten,letGoDestroy,deadPassed,notLivePassed,letGoNet,movedToLiving]=...
// pickIdle[updates,roleSingle,writesBlocked,notPlayer,busy]=..." for the release [ZONES] REPORT line: what the auto pick holds, how
// watches ended, whom it passed over and why it took nothing. Main thread, report time only.
std::string PickReport();
// T-1576 (F2445): the pick's counters - out7 = updates, roleSingle, writesBlocked, notPlayer, busy, deadPassed, notLivePassed (PickReport's). Main thread.
void PickCounts(long long* out7);

// M2b: suppress decisions for a SPECIFIC character (not just the captured target), so
// several puppets can be gated at once. Idempotent.
void SuppressCharacter(::Character* c, bool on);
// mirror1 fold (review-mirror1 #2): release the gate slot(s) opened for the character at this ADDRESS, never touching the
// object (it may be gone). Called with the character's mirror row. Returns the slots freed. MAIN THREAD.
int ReleaseGateForObject(const void* ch);

// T-578 attempt 2 (F2179): the worker seat hold's table (common/seatworker.h). Set: copy c of uid is held on a seat at p / floor this
// frame (spawn.cpp PoseSeatStep, after its SeatHoldPod placed it). Clear: every road a hold ends (PoseSeatRelease, the lost road, a
// main-thread hold that did not place the copy). ForgetObject: a finished character's address (its mirror row went; not touched).
// The world teardown empties the table (AiSpikeWorldTeardown). Token: the counters for the seat REPORT. All MAIN THREAD.
void SeatWorkerHoldSet(unsigned int uid, const void* c, const float* p, int floor);
void SeatWorkerHoldClear(unsigned int uid);
void SeatWorkerHoldForgetObject(const void* c);
std::string SeatWorkerToken();

// M2b: let exactly ONE AI::periodicUpdate through for a suppressed character, so it can
// consume the needGOAP flag an injected order raised (F081/F082) and adopt that order,
// then go back to being suppressed. Returns false if the character is not suppressed.
bool PulseCharacter(::Character* c);

// Same, but SILENT. The combat path (F233) pulses on a cadence while a puppet is in combat
// mode, and the chatty version would write a line every few frames per character - the F189
// runaway in log form. The count is reported instead, which is the information that matters.
bool PulseCharacterQuiet(::Character* c);

// G1-b (review-g1): take back a pulse that the detour has NOT spent yet. 1 = it was still armed and is now
// withdrawn, 0 = nothing armed (already spent, or never armed), -1 = not gated. MAIN THREAD. The
// compare-exchange races the detour's own spend of the same flag: exactly one of the two wins. Disarms only -
// it never arms, so it adds no pulse-arming site.
int WithdrawPulse(::Character* c);

// G1-c: a READ-ONLY look at the same flag. 1 = a pulse is still armed (not spent), 0 = none armed (spent, withdrawn
// or never armed), -1 = not gated. MAIN THREAD. It neither arms nor disarms, so it adds no pulse-arming site and
// takes no part in the WithdrawPulse / detour compare-exchange race.
int PulseArmed(::Character* c);

// G1-c fold (review-g1c H1 / L1): seven main-thread sites arm the SAME per-slot flag, so a pulse is told apart by its
// arm generation - every arming (PulseCharacter / PulseCharacterQuiet) takes a new one, and so does every new gate
// slot. MAIN THREAD, like every arming site. 0 = not gated.
long PulseArmGen(::Character* c);
// Is the pulse armed with generation `gen` still armed? 1 = yes, 0 = spent (flag 0, generation unchanged),
// 2 = superseded (armed again since, or a new slot), -1 = not gated. Read-only.
int PulseArmedFor(::Character* c, long gen);
// WithdrawPulse for the pulse armed with `gen` only: 1 = withdrawn, 0 = spent (the detour won the same compare-exchange
// race as WithdrawPulse), 2 = superseded (nothing touched), -1 = not gated.
int WithdrawPulseFor(::Character* c, long gen);

// Is this character currently decision-suppressed by us?
bool IsSuppressed(::Character* c);
// T-1586: the gate's room, read only. GateFreeSlots: the gate slots free now. GateCanStillNow: 0 its AI is readable and not gated (a
// SuppressCharacter(c, true) would take a free slot), 1 gated already, -1 its AI unreadable (the gate would refuse it). MAIN THREAD.
long GateFreeSlots();
int GateCanStillNow(::Character* c);

// P059 (review finding 2) - re-gating stops NEW decision passes; it does not stop the one already
// running on the AI worker. Call this AFTER SuppressCharacter(c, true) and BEFORE touching that AI's
// orders/goals. It waits, bounded, until no pass is in flight for ANY gated AI (over-strict: other
// AIs' passes also count - that only makes it wait longer, never return early).
// Returns 0 = nothing was in flight, 1 = waited and it cleared, 2 = timed out (caller counts it).
int  WaitForNoAiPassOn(::Character* c, int maxMs);
// How often two passes were observed in flight at once. Non-zero means the AI worker is NOT a single
// thread and the per-AI wait above cannot be trusted; printed in the NC report.
long AiPassOverlapSeen();


// P057 - **DO NOT USE THIS AS A GUARD FOR TOUCHING AI MEMORY. IT DOES NOT DO THAT. F401.**
//
// It answers exactly one question: *is this character gated AND is no pulse armed*, i.e. is
// **`AI::periodicUpdate`** barred right now. It was written when that was believed to be the only
// worker-thread route into the AI's memory.
//
// **It is not.** `AI::frameTick4` (0x595B20, the vtable slot ADJACENT to the one this mod
// gates) reaches `TaskData::_isRequirementsComplete`, which inserts into the requirements map at
// `AI+0x238` on three exit paths - **every frame, on the AI worker thread, needing no pulse and
// obeying no gate this mod owns.** T101 measured 1,562,804 such calls on suppressed puppets in one
// run.
//
// **AND THE OBVIOUS EXTENSION DOES NOT WORK EITHER.** This function is sound for what it claims only
// because of a specific argument - *once both reads are zero on the main thread no new pass can
// BEGIN, since every site that arms a pulse is itself main-thread.* **That argument does not extend
// to a function that needs no pulse**, so bracketing `frameTick4` with the same in-flight
// count would leave a TOCTOU race against something running at frame rate.
//
// **The only thing that would make main-thread access to AI memory safe is a gate at the engine's
// own choke point, `AITaskSytem::setCurrentTask` (0x50CAB0) - unbuilt, unreviewed (F403).**
//
// Kept because the pulse question is still worth asking on its own terms. **Its one previous caller,
// the requirements-memo eviction, is deleted (F407).**
bool IsQuiescedForMemoryAccess(::Character* c);

// The character's AI object, via the engine's own accessor, SEH-guarded. Returned as void*
// because no AI class is declared here. Caller validates before dereferencing.
void* GetCharacterAI(::Character* c);

// review-p3o H2 - drop the watched target (and its AI), the armed direct drive and every AI gate
// slot before GameWorld::_clearAndDestroyGameWorldStuff frees the objects they name. ForgetTarget
// cannot cover that path: it hangs off the destroy detour, which the teardown does not go through.
// All stores are interlocked, because the AI worker reads these. MAIN THREAD, and only from the
// store's world-teardown hook.
void AiSpikeWorldTeardown();

// What a copy that attacks at range shows the characters around it. The engine fills two numbers of a character's shown state at each
// AI update from its running action and goal; a copy runs neither, so right after its update these two are put there instead.
// brain = the character's AI object; shown = its shown state (character +0x1A0), compared before anything is written.
struct AiShowRow { const void* brain; const void* shown; float attack; float goal; };
const int kAiShowCap = 256;
// The whole list, replacing the last one; n 0 = nobody. MAIN THREAD at the K2 safe point (the AI worker paused) or in the teardown.
void AiShowSet(const AiShowRow* rows, int n);
// One AI object leaves the list at once; the others stay. MAIN THREAD, also while the AI worker runs.
void AiShowDrop(const void* brain);
// Updates written, updates whose AI object no longer named the shown state (nothing written), faults. Any thread.
void AiShowCounts(long long* writes, long long* other, long long* faults);

} // namespace coop

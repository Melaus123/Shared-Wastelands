#pragma once
#include <cstring>
/* T-1573 (F2428): WHAT A CAUGHT EXCEPTION IN A SAVE STEP DOES - the pure decision and the reader of the engine's own C++ cleanup
   tables, shared by the plugin (store.cpp SaveAndSfExcFilter / SaveFaultTake) and the offline suite. No engine type, no I/O: the
   tables are read through a caller's reader (the plugin's reads the game's memory inside __try; the suite's reads bytes copied
   from both game builds).

   Before D3 one caught exception in the own-squad writer or the world-group heartbeat switched ALL saving to the world server
   off for the rest of the process, silently. Now:
   - A fault in one of the four IN-MEMORY steps (the scratch container's making, its clearing, the record's making, the members'
     serialise) cannot leave the engine's save lock held (only the file save, 0x6BD220, takes it - F983). The scratch container
     is abandoned (never cleared or reused - a counted one-time leak), a fresh one is made at its next use, and the squad keeps
     its 'needs saving' mark, so its next ordinary write retries it. The writers stay on.
   - A fault in the FILE SAVE: the filter (first pass, the frames still intact) walks from the fault to the save routine's frame
     and reads that frame's state from the engine's own ip-to-state map. State -1 (or the frame not on the stack) = the lock was
     never taken or already released; state >= 0 = this frame holds it - the filter calls the engine's own release on it once
     (the routine the engine's state-0 cleanup reaches) and marks the frame's state -1 so no later unwind releases it again.
     Either way the fault then retries as an in-memory one. MSVCR100's handler skips every cleanup for a crash-type fault in
     this /EHs function, so without this the lock stays held for the process (Confirmed: unwind decode and msvcr100 bytes).
   - Only 'lock state unknown' (the frame found with state >= 0 but a table / slot check refused or the release faulted, or the
     walk could not finish) stops: both writers stop and the way out starts WITHOUT the leave save (it would wait on the lock).
   - Three faults in a row on one squad (any success on that squad resets its count) or ten in the session = give up: both
     writers stop and the way out starts, with its leave save. */
namespace coopsf {

/* the step that faulted (the guarded wrapper's own exception filter records it) */
const int kStepNone = 0, kStepScratch = 1, kStepClear = 2, kStepNewRecord = 3, kStepSerialise = 4, kStepFileSave = 5, kStepCount = 6;
/* the save lock after the fault, as the file-save filter left it */
const int kLockNotHeld = 0, kLockReleased = 1, kLockUnknown = 2;
/* what to do */
const int kActRetry = 1, kActStopNoSave = 2, kActGiveUpSave = 3;
/* why the writers stopped (the REPORT's give-ups by reason) */
const int kWhyNone = 0, kWhyRun = 1, kWhySession = 2, kWhyLockUnknown = 3, kWhyCount = 4;

const unsigned int kRunLimit = 3;       /* faults in a row on one squad */
const unsigned int kSessionLimit = 10;  /* faults in this process */
const int kStateUnread = -100;          /* the frame's state was not read */

inline bool StepInMemory(int step) { return step >= kStepScratch && step <= kStepSerialise; }

inline bool LimitReached(unsigned int run, unsigned int session) { return run >= kRunLimit || session >= kSessionLimit; }

/* the filter's verdict. walkOk: the walk ended (the save frame found, or SavePod's own frame passed) - 0 = it could not finish
   (a fault, a frame with no unwind entry, the frame bound). found: the save routine's frame was on the stack. state: its C++
   state at the fault (kStateUnread = not read). checksOk: the tables and the slot checked. released: the engine's release returned. */
inline int LockVerdict(int walkOk, int found, int state, int checksOk, int released)
{
    if (found == 0) return walkOk != 0 ? kLockNotHeld : kLockUnknown;
    if (state == kStateUnread) return kLockUnknown;
    if (state < 0) return kLockNotHeld;
    return (checksOk != 0 && released != 0) ? kLockReleased : kLockUnknown;
}

/* one fault, already counted: run = this squad's faults in a row INCLUDING this one, session = the process's INCLUDING this one.
   A step that is not known is read as the file save (its lock verdict decides). */
inline int Decide(int step, int lock, unsigned int run, unsigned int session)
{
    if (!StepInMemory(step) && lock == kLockUnknown) return kActStopNoSave;
    if (LimitReached(run, session)) return kActGiveUpSave;
    return kActRetry;
}

inline bool ActStops(int act) { return act == kActStopNoSave || act == kActGiveUpSave; }
inline bool ActLeaveSave(int act) { return act == kActGiveUpSave; }

/* the give-up's reason for an action that stops */
inline int WhyOf(int act, unsigned int run, unsigned int session)
{
    if (!ActStops(act)) return kWhyNone;
    if (act == kActStopNoSave) return kWhyLockUnknown;
    if (run >= kRunLimit) return kWhyRun;
    return kWhySession;
}

/* owner decision 2044 b: a squad (or world group) whose save step faulted and is retried is NOT picked by an event arm (the 2 s
   change gap, a hand-over, a poke) - a new change keeps it marked, but its next try is its regular heartbeat turn at least one
   heartbeat period (30 s, the writer's own kPeriodMs) after the faulted try. A success clears 'faulted'. So the 3-in-a-row give-up
   takes about 1 - 1.5 minutes. usualDue: the arm's own rule for a squad that has not faulted.
   T-1573 T3314: owedSinceTurn = its turn came and the send budget deferred it AT or AFTER that turn (the world-group heartbeat marks
   it owed then): the pass that serves owed groups takes it like any owed group - without this a faulted group the budget deferred at
   its cursor turn was only marked owed, the owed pass refused it as an event arm, and under steady budget pressure its retry never
   ran (T3314: retriesOkLater=0). A group marked only by an event (a change mark) before its turn is still not picked. */
inline bool FaultPickDue(bool faulted, bool eventArm, bool usualDue, unsigned int sinceFaultMs, unsigned int periodMs, bool owedSinceTurn)
{
    if (!faulted) return usualDue;
    if (eventArm && !owedSinceTurn) return false;
    return sinceFaultMs >= periodMs;
}
/* the '[SAVEFAULT] retry of .. waits' line: at the FIRST budget deferral of a fault's retry only (deferredBefore = this fault's earlier ones) */
inline bool RetryWaitLine(unsigned int deferredBefore) { return deferredBefore == 0; }

/* the FAULT line prints in full for a squad's FIRST fault in this process, counts only after it */
inline bool FaultLineFull(unsigned int squadFaultsBefore) { return squadFaultsBefore == 0; }

inline const char* StepName(int s)
{
    if (s == kStepScratch) return "scratch-make";
    if (s == kStepClear) return "scratch-clear";
    if (s == kStepNewRecord) return "newRecord";
    if (s == kStepSerialise) return "saveMembers";
    if (s == kStepFileSave) return "file-save";
    return "unknown";
}
inline const char* LockName(int l) { return l == kLockNotHeld ? "not-held" : l == kLockReleased ? "released" : "UNKNOWN"; }
inline const char* ActName(int a)
{
    if (a == kActRetry) return "retry";
    if (a == kActStopNoSave) return "STOP-leave-without-save";
    if (a == kActGiveUpSave) return "GIVE-UP-leave-with-save";
    return "none";
}
/* the FAULT line's action: a site with no retry of its own (the sleep, created-record and raid-lend saves: they run on their own
   events, not on a 'needs saving' mark) says what really happens - the writers stay on and that one save is not made again */
inline const char* ActSay(int a, bool retried) { return (a == kActRetry && !retried) ? "continue-this-save-not-retried" : ActName(a); }
inline const char* WhyName(int w)
{
    if (w == kWhyRun) return "inARow";
    if (w == kWhySession) return "session";
    if (w == kWhyLockUnknown) return "lockUnknown";
    return "none";
}
/* an access violation's ExceptionInformation[0]: 0 read, 1 write, 8 execute (DEP) */
inline const char* AvKindName(unsigned long long k) { return k == 0 ? "read" : k == 1 ? "write" : k == 8 ? "execute" : "other"; }

/* ==== the engine's own C++ cleanup tables for the save routine (x64 UNWIND_INFO -> FuncInfo, MSVC 2010 layout) ====
   rd(ctx, rva, out, n): 1 = n bytes at the image's rva copied to out. Every field is checked; any mismatch = 0 and *why. */
typedef int (*MemReadFn)(void* ctx, unsigned long long rva, void* out, unsigned int n);
const unsigned int kEhMagic = 0x19930522u;   /* FuncInfo magic (29 bits) for /EH tables with EHFlags */
const int kEhStates = 7;                     /* the save routine's state count (both game builds, Confirmed) */
struct EhSave
{
    unsigned int funcInfo, ipMap, nIp, action0, thunk, release;
    int maxState, unwindHelp, slot;
    const char* why;
};
inline unsigned int EhU32(const unsigned char* p) { unsigned int v; std::memcpy(&v, p, 4); return v; }
/* an incremental-link thunk chain (E9 rel32 ...) followed to its end; 0 = a read failed */
inline int EhFollowJmp(MemReadFn rd, void* c, unsigned int* rva)
{
    for (int i = 0; i < 4; ++i)
    {
        unsigned char b[5];
        if (!rd(c, *rva, b, 5)) return 0;
        if (b[0] != 0xE9) return 1;
        *rva = *rva + 5u + EhU32(b + 1);
    }
    return 1;
}
inline int EhFail(EhSave* o, const char* why) { o->why = why; return 0; }
/* unwindRva: the save routine's RUNTIME_FUNCTION.UnwindData. Reads the handler data's FuncInfo, its ip-to-state map, state 0's
   cleanup action (lea rcx,[rdx+slot]; jmp T) and T (mov rcx,[rcx]; jmp R): R is the engine's release, slot the frame slot holding
   the lock's address. */
inline int EhSaveRead(MemReadFn rd, void* c, unsigned int unwindRva, EhSave* o)
{
    std::memset(o, 0, sizeof(*o));
    unsigned char h[4];
    if (!rd(c, unwindRva, h, 4)) return EhFail(o, "unwind-info-unread");
    const int flags = h[0] >> 3;
    if ((h[0] & 7) != 1) return EhFail(o, "unwind-version");
    if ((flags & 4) != 0) return EhFail(o, "unwind-chained");
    if ((flags & 1) == 0) return EhFail(o, "no-handler");
    const unsigned int hoff = 4u + (((unsigned int)h[2] + 1u) & ~1u) * 2u;
    unsigned char hd[8];
    if (!rd(c, unwindRva + hoff, hd, 8)) return EhFail(o, "handler-data-unread");
    o->funcInfo = EhU32(hd + 4);
    unsigned char fi[40];
    if (!rd(c, o->funcInfo, fi, 40)) return EhFail(o, "funcinfo-unread");
    if ((EhU32(fi) & 0x1FFFFFFFu) != kEhMagic) return EhFail(o, "funcinfo-magic");
    o->maxState = (int)EhU32(fi + 4);
    if (o->maxState != kEhStates) return EhFail(o, "state-count");
    if (EhU32(fi + 12) != 0) return EhFail(o, "try-blocks");
    o->nIp = EhU32(fi + 20); o->ipMap = EhU32(fi + 24); o->unwindHelp = (int)EhU32(fi + 28);
    if (o->nIp == 0 || o->nIp > 256) return EhFail(o, "ip-map-size");
    if (o->unwindHelp <= 0 || o->unwindHelp > 0x1000) return EhFail(o, "unwind-help-slot");
    unsigned char um[8];
    if (!rd(c, EhU32(fi + 8), um, 8)) return EhFail(o, "unwind-map-unread");
    if ((int)EhU32(um) != -1) return EhFail(o, "state0-to-state");
    o->action0 = EhU32(um + 4);
    unsigned char a[12];
    if (!rd(c, o->action0, a, 12)) return EhFail(o, "action-unread");
    if (a[0] != 0x48 || a[1] != 0x8D || a[2] != 0x8A || a[7] != 0xE9) return EhFail(o, "action-not-lea-jmp");
    o->slot = (int)EhU32(a + 3);
    if (o->slot <= 0 || o->slot > 0x1000) return EhFail(o, "action-slot");
    o->thunk = o->action0 + 12u + EhU32(a + 8);
    if (!EhFollowJmp(rd, c, &o->thunk)) return EhFail(o, "action-target-unread");
    unsigned char t[8];
    if (!rd(c, o->thunk, t, 8)) return EhFail(o, "release-thunk-unread");
    if (t[0] != 0x48 || t[1] != 0x8B || t[2] != 0x09 || t[3] != 0xE9) return EhFail(o, "release-thunk-shape");
    o->release = o->thunk + 8u + EhU32(t + 4);
    if (!EhFollowJmp(rd, c, &o->release)) return EhFail(o, "release-unread");
    return 1;
}
/* the runtime's own lookup (MSVCR100 __StateFromControlPc): the state of the last entry whose ip is at or below pc; none = -1.
   pcRva is the fault address in the frame that faulted, the return address in a calling frame. 0 = not read / out of range. */
/* review 2026-12-04 item 2: THE LOCK'S OWN EDGES. The return addresses (rvas) of every direct call (E8 rel32, its target followed
   through jmp thunks) in [begin, end) to target; the count (rets holds the first max), -1 = a byte of the range was not read. A call
   whose target cannot be read is not counted. */
inline int EhCallRets(MemReadFn rd, void* c, unsigned int begin, unsigned int end, unsigned int target, unsigned int* rets, int max)
{
    int n = 0;
    for (unsigned int a = begin; a + 5u <= end; ++a)
    {
        unsigned char b[5];
        if (!rd(c, a, b, 5)) return -1;
        if (b[0] != 0xE8) continue;
        unsigned int t = a + 5u + EhU32(b + 1);
        if (!EhFollowJmp(rd, c, &t) || t != target) continue;
        if (n < max) rets[n] = a + 5u;
        ++n;
    }
    return n;
}
/* 1 = pcRva is one of the n edges (the take's and the releases' return addresses), 0 = not, -1 = the edges are not known (n < 0) */
inline int EdgeAt(const unsigned int* rets, int n, unsigned int pcRva)
{
    if (n < 0) return -1;
    for (int i = 0; i < n; ++i) if (rets[i] == pcRva) return 1;
    return 0;
}
/* the verdict with the edges: viaCallee = the save frame was reached from a frame below it (the fault was not in the save
   routine's own code), edge = EdgeAt of the save frame's return address. A fault INSIDE the take or a release reads the state at
   the call's return (-1, 'not held') although the take's compare-and-swap may already have won the lock or a release not
   finished it: 'unknown' (so also when the edges are not known and the fault came from below). */
inline int LockVerdictAt(int walkOk, int found, int state, int checksOk, int released, int viaCallee, int edge)
{
    if (found != 0 && viaCallee != 0 && edge != 0) return kLockUnknown;
    return LockVerdict(walkOk, found, state, checksOk, released);
}
inline int EhStateAt(MemReadFn rd, void* c, const EhSave& e, unsigned int pcRva, int* state)
{
    int s = -1;
    for (unsigned int i = 0; i < e.nIp; ++i)
    {
        unsigned char en[8];
        if (!rd(c, e.ipMap + i * 8u, en, 8)) return 0;
        if (pcRva < EhU32(en)) break;
        s = (int)EhU32(en + 4);
    }
    if (s < -1 || s >= e.maxState) return 0;
    *state = s;
    return 1;
}

}   // namespace coopsf

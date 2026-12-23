#pragma once
/* doorsense.h - the door step's sensing-list guard (doors.cpp DoorSenseInstall), pure so the offline suite builds and runs it.

   THE ENGINE FLAW. The AI's door helper (Steam 1.0.65 0x33D630 / 1.0.68 0x33D690, the same 740 bytes 0x60 apart) walks the AI's
   sensing list. Each entry is a hand; the lookup (1.0.65 0x140032411 / 1.0.68 0x14003242F) turns it into the character, MOV R13,RAX
   keeps it, and `mov r8,[r13]` (1.0.65 0x33D6D5 / 1.0.68 0x33D735) reads its vtable with no null check. The game's destroy takes a
   character out of every table the lookup reads, so between that destroy and the sensing pass's rebuild of the list the lookup
   answers null for it - and the step crashed there (a read of address 0, R13 = 0).

   THE GUARD. The 8 bytes at that read (`mov r8,[r13]` / `lea rdx,[rbp-0x15]`) become a jump to a stub near the site:
      test r13,r13 / je gone
      mov r8,[r13] / lea rdx,[rbp-0x15] / jmp site+8      a found character: the engine's own two instructions, then back
      gone: lock inc qword [counter] / jmp site+0x90      a gone one: counted, then the loop's own next-entry code
   site+0x90 (1.0.65 0x33D765 / 1.0.68 0x33D7C5) is where the helper's own `je` at site+0x33 sends an entry it skips: it reads
   r12 (the AI), r14d (the index), r15 (the divide constant) and xmm7, all set before the loop, and writes rax, rcx, rbx and the
   flags before it reads them. A gone character cannot block a door, so a live entry runs exactly as before. When no entry blocks
   the helper returns 1 (site+0xC5, `mov al,1`), as it does for an empty list.

   The counter is a qword in the stub's own page, incremented with a locked instruction (the step runs on the AI thread) and read
   with an interlocked read on the main thread for the REPORT line. */

namespace doorsense {

/* the bytes the site must hold before it is patched: the read itself and the lookup's result kept just before it */
const int kSiteLen = 8;
const unsigned char kSite[kSiteLen] = { 0x4D, 0x8B, 0x45, 0x00, 0x48, 0x8D, 0x55, 0xEB };    /* mov r8,[r13] / lea rdx,[rbp-0x15] */
const int kBeforeOff = 7;                                                                    /* bytes checked before the site */
const unsigned char kBefore[7] = { 0x4C, 0x8B, 0xE8, 0x41, 0xFF, 0x50, 0x40 };               /* mov r13,rax / call [r8+0x40] */
const int kJeOff = 0x33;
const unsigned char kJe[2] = { 0x74, 0x5B };                                                 /* the helper's own skip: je site+0x90 */
const int kNextOff = 0x90;
const unsigned char kNext[10] = { 0x49, 0x8B, 0x04, 0x24, 0x49, 0x8B, 0xCC, 0x41, 0xFF, 0xC6 };   /* mov rax,[r12] / mov rcx,r12 / inc r14d */
/* the window the install reads: from site-7 to the end of kNext */
const int kWindowLen = kBeforeOff + kNextOff + 10;

/* 1 = the window (site-7 .. site+0x9A) holds the helper as both builds have it; 0 = not, *why says which part differs */
inline int CheckWindow(const unsigned char* w, const char** why)
{
    const unsigned char* site = w + kBeforeOff;
    for (int i = 0; i < 7; ++i) if (w[i] != kBefore[i]) { if (why) *why = "the lookup's result is not kept in r13 just before the site"; return 0; }
    for (int i = 0; i < kSiteLen; ++i) if (site[i] != kSite[i]) { if (why) *why = "the 8 bytes at the site are not mov r8,[r13] / lea rdx,[rbp-0x15] (another mod?)"; return 0; }
    for (int i = 0; i < 2; ++i) if (site[kJeOff + i] != kJe[i]) { if (why) *why = "the helper's own skip (je site+0x90) is not at site+0x33"; return 0; }
    for (int i = 0; i < 10; ++i) if (site[kNextOff + i] != kNext[i]) { if (why) *why = "the loop's next-entry code is not at site+0x90"; return 0; }
    if (why) *why = "the helper's bytes match";
    return 1;
}

/* rel32 from the end of an instruction to a target; 0 = out of reach */
inline int Rel32(unsigned long long end, unsigned long long target, int* out)
{
    const long long d = (long long)(target - end);
    if (d > 0x7FFFFFF0LL || d < -0x7FFFFFF0LL) return 0;
    *out = (int)d;
    return 1;
}

const int kStubLen = 31;
const int kCounterOff = 0x40;   /* the counter's place in the stub's page: 8-aligned, after the stub */

/* the stub (layout above) for a stub at stubAt, a site at site and a counter at counterAt; kStubLen, or 0 when a jump is out of reach */
inline int BuildStub(unsigned char* s, unsigned long long stubAt, unsigned long long site, unsigned long long counterAt)
{
    int rBack = 0, rCnt = 0, rNext = 0;
    if (Rel32(stubAt + 18, site + kSiteLen, &rBack) == 0 || Rel32(stubAt + 26, counterAt, &rCnt) == 0
        || Rel32(stubAt + 31, site + kNextOff, &rNext) == 0) return 0;
    s[0] = 0x4D; s[1] = 0x85; s[2] = 0xED;                                           /* test r13,r13 */
    s[3] = 0x74; s[4] = 0x0D;                                                        /* je gone (+13 = offset 18) */
    for (int i = 0; i < kSiteLen; ++i) s[5 + i] = kSite[i];                          /* mov r8,[r13] / lea rdx,[rbp-0x15] */
    s[13] = 0xE9; for (int i = 0; i < 4; ++i) s[14 + i] = (unsigned char)(((unsigned)rBack) >> (8 * i));   /* jmp site+8 */
    s[18] = 0xF0; s[19] = 0x48; s[20] = 0xFF; s[21] = 0x05;                          /* gone: lock inc qword [rip+rel] */
    for (int i = 0; i < 4; ++i) s[22 + i] = (unsigned char)(((unsigned)rCnt) >> (8 * i));
    s[26] = 0xE9; for (int i = 0; i < 4; ++i) s[27 + i] = (unsigned char)(((unsigned)rNext) >> (8 * i));   /* jmp site+0x90 */
    return kStubLen;
}

/* the site's new 8 bytes: jmp stub, then 3 nops never run (the stub returns to site+8); 1, or 0 when the stub is out of reach */
inline int BuildSiteJump(unsigned char* j, unsigned long long site, unsigned long long stubAt)
{
    int r = 0;
    if (Rel32(site + 5, stubAt, &r) == 0) return 0;
    j[0] = 0xE9; for (int i = 0; i < 4; ++i) j[1 + i] = (unsigned char)(((unsigned)r) >> (8 * i));
    j[5] = 0x90; j[6] = 0x90; j[7] = 0x90;
    return 1;
}

/* the guard's state word for the REPORT line: 1 on, 0 off (bytes differ / no page / write refused), -1 no address row */
inline const char* StateWord(int state) { return state == 1 ? "on" : (state == -1 ? "noRow" : "off"); }

/* the REPORT part: " senseGuard=<on|off|noRow> senseGoneSkipped=<n>" - the gone characters the door step met and skipped */
inline int ReportPart(char* out, unsigned cap, int state, long long gone)
{
    if (out == 0 || cap == 0) return 0;
    const char* w = StateWord(state);
    char num[24]; int nn = 0;
    unsigned long long v = gone < 0 ? 0ULL : (unsigned long long)gone;
    do { num[nn++] = (char)('0' + (int)(v % 10)); v /= 10; } while (v != 0 && nn < 23);
    const char* a = " senseGuard="; const char* b = " senseGoneSkipped=";
    unsigned k = 0;
    for (const char* p = a; *p && k + 1 < cap; ++p) out[k++] = *p;
    for (const char* p = w; *p && k + 1 < cap; ++p) out[k++] = *p;
    for (const char* p = b; *p && k + 1 < cap; ++p) out[k++] = *p;
    while (nn > 0 && k + 1 < cap) out[k++] = num[--nn];
    out[k] = 0;
    return (int)k;
}

/* `doortest gone` (doors.cpp, DEV lever): the entry of a bashing NPC's sensing list the lever removes, so that the door step meets a
   character that left the world. One entry as read: resolved (the lookup found a character), player (a player's: this game's, a
   teammate's or another player's stand-in), basher (the bashing NPC itself), mine (run by this game). */
struct GoneEntry { int resolved; int player; int basher; int mine; };
const int kGoneNoBasher = 0, kGoneRemove = 1, kGoneNoEntry = 2;
/* kGoneRemove and *pick = the first entry that is resolved, no player's, not the basher and run by this game; kGoneNoEntry (*pick -1)
   when none is; kGoneNoBasher (*pick -1, nothing looked at) when no bashing NPC was found */
inline int GonePick(int basherFound, const GoneEntry* e, int n, int* pick)
{
    *pick = -1;
    if (basherFound == 0) return kGoneNoBasher;
    for (int i = 0; i < n; ++i)
        if (e[i].resolved != 0 && e[i].player == 0 && e[i].basher == 0 && e[i].mine != 0) { *pick = i; return kGoneRemove; }
    return kGoneNoEntry;
}
/* 1 = an RTTI class name is the bash-door task's */
inline int IsBashTaskClass(const char* cls)
{
    const char* want = ".?AVTask_BashDoor@@";
    if (cls == 0) return 0;
    int i = 0;
    for (; want[i] != 0; ++i) if (cls[i] != want[i]) return 0;
    return cls[i] == 0 ? 1 : 0;
}

/* `doortest gone arm <seconds> [count]` (DEV): the armed lever waits for the scene instead of a timed guess. 1 parsed (*seconds 1..3600,
   *count 1..64, default kArmCountDefault), 0 not the form. */
const int kArmCountDefault = 4;
inline int ArmParse(const char* s, int* seconds, int* count)
{
    *seconds = 0; *count = kArmCountDefault;
    if (s == 0) return 0;
    const char* w = "arm ";
    for (int i = 0; w[i] != 0; ++i, ++s) if (*s != w[i]) return 0;
    long v[2] = { 0, kArmCountDefault }; int k = 0;
    while (k < 2)
    {
        while (*s == ' ') ++s;
        if (*s == 0) break;
        if (*s < '0' || *s > '9') return 0;
        long x = 0; int d = 0;
        while (*s >= '0' && *s <= '9') { x = x * 10 + (*s - '0'); ++s; if (++d > 6) return 0; }
        if (*s != 0 && *s != ' ') return 0;
        v[k++] = x;
    }
    while (*s == ' ') ++s;
    if (*s != 0 || k == 0 || v[0] < 1 || v[0] > 3600 || v[1] < 1 || v[1] > 64) return 0;
    *seconds = (int)v[0]; *count = (int)v[1];
    return 1;
}
/* the armed lever's step on one main-thread tick. haveBasher: a basher is held (its list met a removal); basherLive: it still reads as
   this game's NPC on the bash-door task; markerInList: the removed entry is still in its sensing list (no rebuild since); pendingHit:
   a door hit by an NPC of this game was noted since. */
enum { kArmIdle = 0, kArmDisarmCount, kArmDisarmTime, kArmRemove, kArmWait, kArmDropBasher };
inline int ArmStep(int armed, unsigned long elapsedMs, unsigned long limitMs, int done, int count, int haveBasher, int basherLive, int markerInList, int pendingHit)
{
    if (armed == 0) return kArmIdle;
    if (done >= count) return kArmDisarmCount;
    if (elapsedMs >= limitMs) return kArmDisarmTime;
    if (haveBasher == 0) return pendingHit != 0 ? kArmRemove : kArmWait;
    if (basherLive == 0) return kArmDropBasher;
    return markerInList != 0 ? kArmWait : kArmRemove;   /* the removed entry gone from the list: the sensing pass rebuilt it */
}
/* an armed take that removed nothing is said: the first kArmRefusedLines in full, then one each kArmRefusedEveryMs at most */
const int kArmRefusedLines = 6;
const unsigned long kArmRefusedEveryMs = 10000;
inline int ArmRefusedLineDue(long long written, unsigned long sinceLastMs, int anyWritten)
{
    if (written < kArmRefusedLines || anyWritten == 0) return 1;
    return sinceLastMs >= kArmRefusedEveryMs ? 1 : 0;
}
/* the sensing list as the door helper reads it (Steam 1.0.65 0x33D669..0x33D6B6; 1.0.68 the same bytes 0x60 on): `call [vt+0x68]` on
   the character returns the sensing object; the list is a vector at +0x68 (begin) / +0x70 (end) - its count is (end - begin) / 40 (the
   helper's imul by 0x6666666666666667 and sar 4) and entry i is at begin + i*40 (`lea rcx,[rbx+rbx*4]` / `lea rcx,[rax+rcx*8]`), handed
   to Hand_asCharacter (0x32411 jumps to 0x7974F0). T3579: read as a lektor at AI+0x90 the end pointer's halves came back as
   "count 51634392, capacity 1". */
const int kEntryLen = 0x28, kHandOff = 8, kHandLen = 20;
const int kSenseObjVt = 0x68, kSenseBeginOff = 0x68, kSenseEndOff = 0x70;
/* 1 and *count = the entries between begin and end (an empty vector: both 0, or equal); 0 when end is before begin, the span is not
   whole entries, or more than 4096 */
inline int SenseListCount(unsigned long long begin, unsigned long long end, int* count)
{
    *count = 0;
    if (end < begin || (begin == 0) != (end == 0)) return 0;
    const unsigned long long span = end - begin;
    if (span % (unsigned long long)kEntryLen != 0 || span / (unsigned long long)kEntryLen > 4096ULL) return 0;
    *count = (int)(span / (unsigned long long)kEntryLen);
    return 1;
}
/* 1 = the 20 hand bytes (marker) are one of the list's entries' (each entry kEntryLen bytes, its hand words at +8) */
inline int MarkerInList(const unsigned char* list, int n, const unsigned char* marker)
{
    for (int i = 0; i < n; ++i)
    {
        const unsigned char* h = list + i * kEntryLen + kHandOff;
        int j = 0;
        for (; j < kHandLen; ++j) if (h[j] != marker[j]) break;
        if (j == kHandLen) return 1;
    }
    return 0;
}

}   /* namespace doorsense */

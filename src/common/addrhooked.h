/* addrhooked.h - rk1: A ROW ANOTHER MOD HAS HOOKED, WHEN THIS MOD ONLY CALLS IT.
 *
 * The address gate (src/coop-plugin/addresses.cpp, VerifyEntry) compares the bytes at every table row with the bytes the
 * table was read against. Another mod loaded first (RE_Kenshi 0.3.5, run T1339) may already have replaced a function's
 * first instruction with a 5-byte jump to its own code - its hook. The row then differs, and before rk1 every such
 * difference disabled the whole mod.
 *
 * For a row this mod only CALLS (never hooks or patches), that difference is harmless: the game calls the same address
 * and goes through the other mod's jump every time, and so does this mod. So such a row is ACCEPTED, but only when the
 * bytes prove it is still the same function in the same build:
 *   (a) the row is a code row whose bytes are read at the function's own start (atEntry), and the process's first byte
 *       is E9 - a 5-byte relative jump (E9 + 4 bytes of distance);
 *   (b) every expected byte AFTER those first 5 matches the process, so only the entry was patched - and there must BE
 *       such bytes (a row of 5 bytes or fewer proves nothing and is refused);
 *   (c) the caller says every registration of the row's name is call-only (callOnly != 0).
 * That is the first, oldest rule (AddrHookedVerdict). The gate decides with AddrForeignVerdict further down: it also takes FF 25 [rip+d],
 * rows this mod hooks, and - when the game's file still holds the table's bytes - every jump form AddrChange names, whatever the bytes
 * after the jump are. Refused on every road: a short EB jump, a push/ret pair, any other first instruction that is not one of those
 * forms, a change further into a function than its start, and any jump on a row whose use is kHookUseCaller.
 *
 * Pure: no Windows call. Offline tests: src/coop-test/test_main.cpp (t_rk1_addr_hooked_call_only_verdict,
 * t_rk1_addr_uses_all_call_only).
 * C++03 (VS2010 v100).
 */
#pragma once

namespace coopaddr {

enum
{
    kHookRefuse   = 0,   /* the bytes differ and nothing here allows it: the gate refuses, as before rk1 */
    kHookExact    = 1,   /* every byte matches */
    kHookAccepted = 2    /* another mod's 5-byte jump at the entry, the rest matches, and this mod only calls the row */
};

const int kHookJumpLen = 5;   /* E9 + a 4-byte relative distance */
const int kHookTailMin = 8;   /* review rk1 N2: at least this many matching bytes after the jump, or nothing is proven */

/* expected: the table's bytes; got: the process's bytes at the same place; nbytes: how many of each.
   atEntry: 1 when the row is a code row whose bytes start at the function's own address (verifyAt == rva).
   callOnly: 1 when every registration of the row's name only calls (or reads) the address. */
inline int AddrHookedVerdict(const unsigned char* expected, const unsigned char* got, int nbytes, int atEntry, int callOnly)
{
    int i;
    if (expected == 0 || got == 0 || nbytes <= 0) return kHookRefuse;
    for (i = 0; i < nbytes; ++i)
        if (expected[i] != got[i]) break;
    if (i == nbytes) return kHookExact;
    if (atEntry == 0 || callOnly == 0) return kHookRefuse;      /* (c), and (a)'s "at the function's start" */
    if (nbytes - kHookJumpLen < kHookTailMin) return kHookRefuse;   /* (b): too little after the jump to prove it */
    if (expected[0] == 0xE9) return kHookRefuse;                /* review rk1 N3: the function itself starts with a jump - a changed distance proves nothing */
    if (got[0] != 0xE9) return kHookRefuse;                     /* (a): only the 5-byte relative jump */
    for (i = kHookJumpLen; i < nbytes; ++i)
        if (expected[i] != got[i]) return kHookRefuse;          /* (b): the rest is not the same function */
    return kHookAccepted;
}
/* T-1447: the gate itself now calls AddrForeignVerdict (below), which adds FF 25 rip-relative, the game's function table
   for rows this mod does more than call, and "the jump leaves the game's image"; this E9 / call-only form stays for rk1's
   offline tests and keeps its meaning. */

/* review S2/S3 (2026-10-17): IS A SET OF REGISTRATIONS CALL-ONLY? uses: the use value of each registration in the set
   (1 = kAddrUseCallOnly in src/coop-plugin/addresses.h; anything else is strict); n: how many. 1 only when there is at
   least one and EVERY one is call-only - a single strict registration makes the whole set strict, and an empty set is
   strict (nobody declared a use).
   Two callers in addresses.cpp: RowCallOnly (the set = every registration of one row's NAME - the gate may then accept
   another mod's jump at the row's entry), and AddrHookRefusedAt (the set = every registration bound to the ADDRESS a
   hook is about to be installed at - when it is call-only, coop::AddHook refuses: the gate may have accepted another
   mod's jump there, and this mod promised only to call it). */
const unsigned char kHookUseCallOnly = 1;
const unsigned char kHookUseCaller = 2;   /* the function is known by its calls: this mod compares return addresses with its code, so another mod's code in its place would go unseen */

inline int AddrUsesAllCallOnly(const unsigned char* uses, int n)
{
    int i;
    if (uses == 0 || n <= 0) return 0;
    for (i = 0; i < n; ++i)
        if (uses[i] != kHookUseCallOnly) return 0;
    return 1;
}

/* T-1447 (F1476 design A, re-check fold 2, 2026-11-19): ANOTHER MOD'S JUMP AT THE START OF A GAME FUNCTION - decided
   from the bytes and the game's own function table, never from a hand-made list (complete by construction).
   A code row whose bytes start at a GAME FUNCTION'S START (the row's address is the BeginAddress of an entry of the
   executable's own exception directory, .pdata - every non-leaf x64 function has one; a patch site inside a function has
   none) may carry another mod's hook: its first instruction replaced by a jump OUT of the game's image (to a DLL or to memory
   that mod allocated), every later byte the table names still matching. Then:
     - a row this mod only calls: the call goes through the other mod's jump, as the game's own calls do;
     - a row this mod hooks: our MinHook copies the jump into our trampoline (E9 as an absolute jump to its target,
       trampoline.c:200-229; FF 25 rip-relative with its distance re-aimed, :163-183), so the call runs our detour -> our
       trampoline -> the other mod's code -> the game; coop::AddHook re-reads the bytes first (hooks.cpp);
     - a row this mod asks about before it uses it gets the gate's stored answer (addresses.cpp AddrEntryUsable), never the jump's bytes.
   A PATCH SITE (bytes this mod writes) lies inside a function, so it has no .pdata entry and another mod's jump there is
   refused, exactly as before. The signature road (no table) applies the same rule since T-1476 (AddrGateUse below).
   THE JUMP FORMS ACCEPTED ON THE RUNNING GAME'S BYTES ALONE: E9 rel32 (5 bytes) and FF 25 rip-relative with a non-zero distance (6 bytes, jmp [rip+d]); the
   destination (for FF 25, the 8-byte pointer's value) must lie outside the game's image. FF 25 00000000 + an 8-byte address
   (14 bytes) is refused: it overwrites 14 of the 16 bytes a row names, so the rest cannot prove the function (kWhyLongJump).
   A row this refuses is asked a second time with what the game's FILE holds there (AddrChange, below), which proves the function
   without the bytes after the jump.
   USE: 1 = every registration of the name is call-only (no function-table check needed: we never touch its bytes); 2 = any
   other set (hooked, read, or not declared) - accepted only at a function start; 0 = no registration (a name read through
   Rva() whose use nobody declared, or a registry overflow) - refused; 3 = any registration is kHookUseCaller - refused, whatever
   the jump: with that function replaced its calls come from the other mod's code and this mod would take them for somebody else's. */
enum
{
    kWhyAccepted = 0, kWhyNotEntry = 1, kWhyNoUse = 2, kWhyNotFunction = 3, kWhyExpectedJump = 4, kWhyNoJump = 5,
    kWhyLongJump = 6, kWhyTooShort = 7, kWhyRestDiffers = 8, kWhyInImage = 9,
    kWhyUnknownShape = 10, kWhyPointerFar = 11, kWhyNoPlace = 12,
    kWhyCaller = 13
};

inline const char* AddrWhyText(int why)
{
    switch (why)
    {
    case kWhyAccepted:     return "accepted";
    case kWhyNotEntry:     return "the row is not read at the function's own address";
    case kWhyNoUse:        return "no registration declares a use for this row";
    case kWhyNotFunction:  return "the address is not the start of a game function (no entry in the game's function table) - a patch site or a mid-function hook";
    case kWhyExpectedJump: return "the game's own bytes there start with a jump - a changed jump proves nothing";
    case kWhyNoJump:       return "the first instruction is not a jump this check knows (E9, or FF 25 rip-relative)";
    case kWhyLongJump:     return "the jump is the 14-byte FF 25 00000000 form, which leaves too few bytes to prove the function";
    case kWhyTooShort:     return "too few bytes after the jump to prove the function";
    case kWhyRestDiffers:  return "the bytes after the jump differ - not the same function";
    case kWhyInImage:      return "the jump stays inside the game's own image - not another mod's hook";
    case kWhyUnknownShape: return "the first instruction is not one of the jump forms this check knows (E9, FF 25, or 48 B8 with FF E0)";
    case kWhyPointerFar:   return "the jump reads its destination from memory too far away for our own hook to keep it";
    case kWhyCaller:       return "this mod knows the function by where its calls come from, so another mod's code in its place would go unseen";
    case kWhyNoPlace:      return "the game's function table could not be read to tell a function's start from a place inside one";
    }
    return "?";
}

/* The length of another mod's jump at `got` (n bytes): 5 for E9 rel32, 6 for FF 25 with a non-zero distance, 14 for
   FF 25 00000000 + address; 0 for anything else. Pure. */
inline int AddrForeignJumpLen(const unsigned char* got, int n)
{
    if (got == 0) return 0;
    if (n >= 5 && got[0] == 0xE9) return 5;
    if (n >= 6 && got[0] == 0xFF && got[1] == 0x25) return (got[2] | got[3] | got[4] | got[5]) != 0 ? 6 : 14;
    return 0;
}

/* T-1447: WHERE A JUMP GOES - for the [ADDR] line that names the module behind another mod's jump. p: the bytes at `at`
   (n of them). Returns 1 with *dest = the destination for E9 rel32 (5 bytes), FF 25 00000000 + an 8-byte address (the
   14-byte absolute form multihook's relay uses) and 48 B8 imm64 FF E0 (mov rax / jmp rax, 12 bytes); 2 with *dest = the
   ADDRESS of the 8-byte pointer to read, for FF 25 with a non-zero distance (jmp [rip+d]); 0 for anything else or too few
   bytes. Pure. */
inline int AddrJumpDest(const unsigned char* p, int n, unsigned long long at, unsigned long long* dest)
{
    int i;
    if (p == 0 || dest == 0 || n < 5) return 0;
    if (p[0] == 0xE9)
    {
        const int rel = (int)((unsigned int)p[1] | ((unsigned int)p[2] << 8) | ((unsigned int)p[3] << 16) | ((unsigned int)p[4] << 24));
        *dest = at + 5ull + (unsigned long long)(long long)rel;
        return 1;
    }
    if (p[0] == 0xFF && p[1] == 0x25 && n >= 6)
    {
        const int rel = (int)((unsigned int)p[2] | ((unsigned int)p[3] << 8) | ((unsigned int)p[4] << 16) | ((unsigned int)p[5] << 24));
        if (rel != 0) { *dest = at + 6ull + (unsigned long long)(long long)rel; return 2; }
        if (n < 14) return 0;
        *dest = 0;
        for (i = 7; i >= 0; --i) *dest = (*dest << 8) | (unsigned long long)p[6 + i];
        return 1;
    }
    if (p[0] == 0x48 && p[1] == 0xB8 && n >= 12 && p[10] == 0xFF && p[11] == 0xE0)
    {
        *dest = 0;
        for (i = 7; i >= 0; --i) *dest = (*dest << 8) | (unsigned long long)p[2 + i];
        return 1;
    }
    return 0;
}

/* WHERE A ROW'S ADDRESS LIES in the game's function table (.pdata, sorted by begin): kPlaceStart = a listed function begins there;
   kPlaceInside = inside a listed function (a patch site, a return address); kPlaceTiny = in no listed function - a small function that
   needs no entry (it calls nothing and keeps no stack space); kPlaceUnknown = no table to ask. A listed piece that only continues
   another function (its begin is no function's start) is the caller's to tell: it reads the piece's unwind data. *at (may be 0)
   gets the entry's index for a start or an inside. Pure. */
struct AddrFuncSpan { unsigned int begin, end, unwind; };   /* the layout of a .pdata entry */
enum { kPlaceUnknown = 0, kPlaceStart = 1, kPlaceTiny = 2, kPlaceInside = 3 };
inline int AddrPlaceIn(const AddrFuncSpan* f, unsigned int count, unsigned int rva, unsigned int* at)
{
    unsigned int lo = 0, hi = count;
    if (at) *at = 0;
    if (f == 0 || count == 0) return kPlaceUnknown;
    while (lo < hi)   /* the first entry that begins after rva */
    {
        const unsigned int mid = lo + (hi - lo) / 2;
        if (f[mid].begin <= rva) lo = mid + 1; else hi = mid;
    }
    if (lo == 0) return kPlaceTiny;
    --lo;
    if (f[lo].begin == rva) { if (at) *at = lo; return kPlaceStart; }
    if (rva < f[lo].end) { if (at) *at = lo; return kPlaceInside; }
    return kPlaceTiny;
}

/* WHERE THE BYTES OF AN ADDRESS LIE IN THE GAME'S FILE. head: the file's first bytes (at least its headers); rva / len: the wanted
   bytes, which must lie whole in one section's stored part. 1 with *off = their place in the file and *imageBase = the base the
   file's own pointers are written for (each may be 0); 0 when the headers cannot be read or the bytes are not stored in the file. Pure. */
inline unsigned int AddrU32(const unsigned char* p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}
inline int AddrFileOffset(const unsigned char* head, unsigned int headLen, unsigned int rva, unsigned int len, unsigned long long* off,
                          unsigned long long* imageBase)
{
    unsigned int nt, sections, optSize, at, i;
    if (head == 0 || headLen < 0x40 || len == 0 || head[0] != 'M' || head[1] != 'Z') return 0;
    nt = AddrU32(head + 0x3C);
    if (nt > headLen || headLen - nt < 24 + 32 || AddrU32(head + nt) != 0x00004550u) return 0;
    sections = (unsigned int)head[nt + 6] | ((unsigned int)head[nt + 7] << 8);
    optSize = (unsigned int)head[nt + 20] | ((unsigned int)head[nt + 21] << 8);
    if (head[nt + 24] != 0x0B || head[nt + 25] != 0x02) return 0;   /* a 64-bit executable */
    at = nt + 24 + optSize;
    for (i = 0; i < sections; ++i, at += 40)
    {
        unsigned int va, raw, start;
        if (at > headLen || headLen - at < 40) return 0;
        va = AddrU32(head + at + 12); raw = AddrU32(head + at + 16); start = AddrU32(head + at + 20);
        if (rva < va || rva - va >= raw || raw - (rva - va) < len) continue;
        if (off) *off = (unsigned long long)start + (rva - va);
        if (imageBase) *imageBase = (unsigned long long)AddrU32(head + nt + 48) | ((unsigned long long)AddrU32(head + nt + 52) << 32);
        return 1;
    }
    return 0;
}

/* A ROW WHOSE BYTES DIFFER IN MEMORY WHILE THE GAME'S FILE STILL HAS THE TABLE'S BYTES. Then the table is right for this game and
   something changed the running game after it was loaded: another mod. What it left is judged by its SHAPE alone, never by the bytes
   after it - a hook overwrites whole or part instructions there and only its own code knows them.
     fileRight: 1 the file has the table's bytes there, 0 the file differs, -1 the file could not be read. Only 1 changes an answer.
     place: kPlace* above. live / nlive: the running game's bytes at the row's own address, enough for the longest form (14).
     pointerNear: for FF 25 [rip+d], 1 when the place its destination is read from is near enough (kAddrPointerNear).
   ACCEPTED at a listed function's start or at a tiny function, the jump leaving the game's image:
     a row this mod only calls (use 1): any form below - the call runs through it as the game's own calls do;
     a row this mod hooks (use 2): the same forms, because the way on from our hook to the other mod's code reads nothing of the
     game's code after our own 5 bytes (which the other mod may put back at any time):
       E9 rel32 (5 bytes)             our hook library copies it as an absolute jump to its destination (third_party/minhook/src/trampoline.c);
       FF 25 [rip+d] (6 bytes)        copied with the distance re-aimed at the pointer in the other mod's memory. The distance has 32 bits
                                      and our copy lies up to 1 GB from the function, so a pointer further than kAddrPointerNear is
                                      refused (kWhyPointerFar);
       FF 25 0 + address (14 bytes)   the library's copy would read the address at +6 of the function, and
       48 B8 imm64 FF E0 (12 bytes)   the library's copy would jump back to the FF E0 at +10: for these two (AddrJumpNeedsOwnWay) our hook
                                      goes on through a whole absolute jump of our own instead (addresses.cpp AddrChainedWayOn).
   Refused: every other form, a row nobody declared a use for (use 0), a place inside a function (a patch site), a row read away from
   its own address (a return address), a class table, a number. */
struct AddrChange { int fileRight; int place; const unsigned char* live; int nlive; int pointerNear; };
const int kAddrJumpMax = 14;                    /* the longest jump form */
const long long kAddrPointerNear = 0x3FFF0000ll;

/* The whole length of a jump form AddrJumpDest reads: 5, 6, 14 or 12; 0 for anything else or when n bytes do not hold it all. Pure. */
inline int AddrJumpWholeLen(const unsigned char* p, int n)
{
    unsigned long long d = 0;
    const int k = AddrJumpDest(p, n, 0, &d);
    if (k == 0) return 0;
    if (p[0] == 0xE9) return 5;
    if (p[0] == 0xFF) return k == 2 ? 6 : 14;
    return 12;
}

inline const char* AddrJumpFormName(int wholeLen)
{
    return wholeLen == 5 ? "E9 rel32 (5 bytes)" : wholeLen == 6 ? "FF 25 [rip+d] (6 bytes)" : wholeLen == 14 ? "FF 25 0 + address (14 bytes)"
         : wholeLen == 12 ? "48 B8 address FF E0 (12 bytes)" : "none";
}

/* 1 when FF 25 [rip+d] at p reads its destination from near enough for our own hook, and for every other form. Pure. */
inline int AddrPointerNear(const unsigned char* p, int n)
{
    unsigned long long d = 0;
    if (AddrJumpDest(p, n, 0, &d) != 2) return 1;
    return ((long long)d < kAddrPointerNear && (long long)d > -kAddrPointerNear) ? 1 : 0;
}

/* 1 when the library's copy of the jump at p would go on reading the function's bytes after our 5-byte patch (see above). An FF 25 [rip+d]
   whose pointer lies within the function's first 32 bytes counts too. Pure. */
inline int AddrJumpNeedsOwnWay(const unsigned char* p, int n)
{
    unsigned long long d = 0;
    const int k = AddrJumpDest(p, n, 0x1000, &d);
    if (k == 0 || p[0] == 0xE9) return 0;
    return (k == 1 || (d > 0x1000 - 8 && d < 0x1000 + 32)) ? 1 : 0;
}

/* IS THIS COPY OF THE GAME'S FILE THE ONE THE RUNNING GAME WAS LOADED FROM? The build time and the image size of both headers (AddrReadPeHeader).
   Only then may the file's bytes speak for the running game. Pure. */
inline int AddrFileIsRunning(unsigned int liveTime, unsigned int liveSize, unsigned int fileTime, unsigned int fileSize)
{
    return (liveSize != 0 && liveTime == fileTime && liveSize == fileSize) ? 1 : 0;
}

/* OUR HOOK ON TOP OF ANOTHER MOD'S JUMP: WHAT STANDS THERE NOW? Some hooks put the game's bytes back, call the function and write their
   jump again, and so erase ours at the first call. before: the bytes the start check accepted (the other mod's jump); ours: the bytes right
   after our hook went in; game: the table's bytes (gameN of them); now: the running game's bytes. n: how many of before, ours and now.
     kHookOurs    our jump is there (its first 5 bytes);
     kHookOldBack the other mod's jump is back as it was - ours is gone;
     kHookGameBack the game's own bytes are back - ours is gone;
     kHookOther   something else: another jump on top of ours, or bytes nobody here knows. Said in the log, never acted on. Pure. */
enum { kHookOurs = 0, kHookOldBack = 1, kHookGameBack = 2, kHookOther = 3 };
inline int AddrHookNow(const unsigned char* before, const unsigned char* ours, const unsigned char* now, int n, const unsigned char* game, int gameN)
{
    int i;
    if (before == 0 || ours == 0 || now == 0 || game == 0 || n < kHookJumpLen) return kHookOther;
    for (i = 0; i < kHookJumpLen && now[i] == ours[i]; ++i) {}
    if (i == kHookJumpLen) return kHookOurs;
    const int whole = AddrJumpWholeLen(before, n);
    for (i = 0; i < whole && now[i] == before[i]; ++i) {}
    if (whole != 0 && i == whole) return kHookOldBack;
    const int m = gameN < n ? gameN : n;
    for (i = 0; i < m && now[i] == game[i]; ++i) {}
    return (m > 0 && i == m) ? kHookGameBack : kHookOther;
}

inline int AddrChangedWhy(const AddrChange& c, int atEntry, int use, int jumpOutside)
{
    if (atEntry == 0) return kWhyNotEntry;
    if (use == 3) return kWhyCaller;
    if (use != 1 && use != 2) return kWhyNoUse;
    if (c.place == kPlaceInside) return kWhyNotFunction;
    if (c.place != kPlaceStart && c.place != kPlaceTiny) return kWhyNoPlace;
    if (AddrJumpWholeLen(c.live, c.nlive) == 0) return kWhyUnknownShape;
    if (jumpOutside == 0) return kWhyInImage;
    if (use == 2 && c.pointerNear == 0) return kWhyPointerFar;
    return kWhyAccepted;
}

/* expected / got / nbytes as AddrHookedVerdict. atEntry: the row's bytes start at its own address; use: 0 / 1 / 2 / 3 above;
   funcStart: the address is a .pdata BeginAddress; jumpOutside: the jump's destination lies outside the game's image (the
   caller reads it). *why (may be 0) gets a kWhy* code. change (may be 0 = not looked at): what the game's FILE says about a row
   the rest of this function refuses, see AddrChange above. Returns kHookExact, kHookAccepted or kHookRefuse. Pure. */
inline int AddrForeignVerdict(const unsigned char* expected, const unsigned char* got, int nbytes, int atEntry, int use,
                              int funcStart, int jumpOutside, int* why, const AddrChange* change = 0)
{
    int i, len, w = kWhyAccepted;
    if (expected == 0 || got == 0 || nbytes <= 0) { if (why) *why = kWhyTooShort; return kHookRefuse; }
    for (i = 0; i < nbytes; ++i)
        if (expected[i] != got[i]) break;
    if (i == nbytes) { if (why) *why = kWhyAccepted; return kHookExact; }
    len = AddrForeignJumpLen(got, nbytes);
    if (atEntry == 0) w = kWhyNotEntry;
    else if (use == 0) w = kWhyNoUse;
    else if (use == 3) w = kWhyCaller;
    else if (use != 1 && funcStart == 0) w = kWhyNotFunction;
    else if (expected[0] == 0xE9 || (nbytes >= 2 && expected[0] == 0xFF && expected[1] == 0x25)) w = kWhyExpectedJump;
    else if (len == 0) w = kWhyNoJump;
    else if (len == 14) w = kWhyLongJump;
    else if (nbytes - len < kHookTailMin) w = kWhyTooShort;
    else
    {
        for (i = len; i < nbytes; ++i)
            if (expected[i] != got[i]) { w = kWhyRestDiffers; break; }
        if (w == kWhyAccepted && jumpOutside == 0) w = kWhyInImage;
        if (w == kWhyAccepted && use == 2 && AddrPointerNear(got, nbytes) == 0) w = kWhyPointerFar;
    }
    if (w != kWhyAccepted && change != 0 && change->fileRight == 1) w = AddrChangedWhy(*change, atEntry, use, jumpOutside);
    if (why) *why = w;
    return w == kWhyAccepted ? kHookAccepted : kHookRefuse;
}

/* T-1476 (F2011, owner 1876): THE USE THE GATE APPLIES TO A ROW, on either road (the road is no input: it does not change the
   rule). declared: the row's declared use (RowUse: 0 none, 1 call-only, 2 any other, 3 known by its calls).
   Both roads apply the declared use: the signature road places each row from the executable FILE's own bytes (the file on
   disk, which no other mod can have hooked), so another mod's jump at a function's start changes only those first bytes in
   the running game - the same evidence the table road weighs, and AddrForeignVerdict decides it the same way. Before T-1476
   the signature road gave every row 0 (strict), and RE_Kenshi's jump on a call-only row refused every GOG game (F2011).
   A value other than 1, 2 or 3 is 0 (strict). Pure. */
inline int AddrGateUse(int declared)
{
    return (declared >= 1 && declared <= 3) ? declared : 0;
}

/* THE SET'S USE (registrations of one row name): 3 when any registration is kHookUseCaller; 1 when there is at least one and every one is call-only; 2 when there is
   at least one and any is not call-only; 0 for an empty set. */
inline int AddrUsesCombined(const unsigned char* uses, int n)
{
    int i;
    if (uses == 0 || n <= 0) return 0;
    for (i = 0; i < n; ++i)
        if (uses[i] == kHookUseCaller) return 3;
    return AddrUsesAllCallOnly(uses, n) != 0 ? 1 : 2;
}

/* T-1447: the file-name part of a module path (after the last back or forward slash) - the log names a DLL, never a folder that may
   hold a user's name. Pure. */
inline const char* AddrFileNamePart(const char* path)
{
    const char* r = path;
    const char* q;
    if (path == 0) return "";
    for (q = path; *q != 0; ++q)
        if (*q == '\\' || *q == '/') r = q + 1;
    return r;
}

/* WHY THE START CHECK REFUSED THIS GAME, for the note on the greyed button: 1 = only because of another mod - every refused row was changed in
   the running game while the game's own file has the bytes the table knows; 0 = anything else (a row whose file differs or could not be read, a
   name the table lacks, too many rows, no refused row at all): the game version is the reason, or it is not known. Pure. */
inline int AddrOffByMod(long long mismatch, long long modRefused, long long missing, long long overflow)
{
    return (mismatch > 0 && modRefused == mismatch && missing == 0 && overflow == 0) ? 1 : 0;
}

}   /* namespace coopaddr */

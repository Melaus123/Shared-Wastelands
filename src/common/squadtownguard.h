/* src/common/squadtownguard.h - THE ENGINE'S MISSING TEST FOR A SQUAD WITH NO TOWN (pure: the site's bytes, the check, the stub).
 *
 * The package step at 1.0.65 0x293E60 / 1.0.68 0x293EA0 looks for a place of its squad's town (a seat). It asks the squad for that town
 * (0x291670 / 0x2916B0: the town the squad is in, else its home town, else the nearest) and uses the answer unread:
 *     E8 <rel32>                 call  the squad's town          rax = the town, 0 when it has none
 *   site 1.0.65 0x2940C1 / 1.0.68 0x294101:
 *     +0   4C 8B 08              mov r9, [rax]                   the read of address 0 the game crashes on
 *     +3   4D 8B C6              mov r8, r14
 *     +6   BA 11 00 00 00        mov edx, 0x11
 *     +11  48 8B C8              mov rcx, rax
 *     +14  41 FF 91 D8 02 00 00  call [r9+0x2D8]                 the town's buildings of that use
 *     +21  48 8B F0              mov rsi, rax                    the list
 *     +24  48 8D 9C 24 18 01 00 00  lea rbx, [rsp+0x118]         where the step's own "no target" roads arrive: rsi still names its
 *                                                                empty list on the stack, and both loops below end at once on its count
 * The engine's other caller of that question tests the answer. The first six bytes become `jmp stub` + 1 NOP; no jump of the function
 * lands inside them (Read, capstone on both exes: the jumps go to 8 bytes before the site and to +24). The stub:
 *    0  48 85 C0                 test rax, rax
 *    3  74 14                    je EMPTY
 *    5  4C 8B 08 4D 8B C6        the two replaced instructions
 *    11 FF 25 00000000 <abs64>   jmp [rip] -> site + 6
 *    25 48 89 E9                 EMPTY: mov rcx, rbp             the package (the function's this)
 *    28 48 B8 <abs64>            mov rax, helper                 policy.cpp SquadTownEmptyNote (any thread): counts it
 *    38 FF D0                    call rax
 *    40 FF 25 00000000 <abs64>   jmp [rip] -> site + 24
 * A call was just made there, so rsp is 16-aligned with the function's outgoing-argument space free and every volatile register is
 * dead; the helper keeps rsi / rbp / r14 as every x64 function does. */
#pragma once
#include <cstring>

namespace squadtown {

const int kSiteLen = 32;      /* the bytes checked */
const int kPatchLen = 6;      /* the bytes replaced */
const int kNoTargetOff = 24;  /* site + this: the step's own "no target" arrival */
const int kStubLen = 54;
const unsigned char kSiteOrig[kSiteLen] = {
    0x4C, 0x8B, 0x08, 0x4D, 0x8B, 0xC6, 0xBA, 0x11, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xC8, 0x41, 0xFF,
    0x91, 0xD8, 0x02, 0x00, 0x00, 0x48, 0x8B, 0xF0, 0x48, 0x8D, 0x9C, 0x24, 0x18, 0x01, 0x00, 0x00 };
/* 1 = every byte at the site is the engine's own: only then is it patched */
inline int SiteIsOurs(const unsigned char* now) { return (now != 0 && std::memcmp(now, kSiteOrig, (size_t)kSiteLen) == 0) ? 1 : 0; }
inline void Put64(unsigned char* at, unsigned long long v) { for (int i = 0; i < 8; ++i) at[i] = (unsigned char)((v >> (8 * i)) & 0xFF); }
/* site and helper: absolute addresses. Returns the length, kStubLen */
inline int StubBuild(unsigned char* p, unsigned long long site, unsigned long long helper)
{
    int n = 0;
    p[n++] = 0x48; p[n++] = 0x85; p[n++] = 0xC0;
    p[n++] = 0x74; p[n++] = 0x14;
    for (int i = 0; i < kPatchLen; ++i) p[n++] = kSiteOrig[i];
    p[n++] = 0xFF; p[n++] = 0x25; for (int i = 0; i < 4; ++i) p[n++] = 0;
    Put64(p + n, site + (unsigned long long)kPatchLen); n += 8;
    p[n++] = 0x48; p[n++] = 0x89; p[n++] = 0xE9;
    p[n++] = 0x48; p[n++] = 0xB8; Put64(p + n, helper); n += 8;
    p[n++] = 0xFF; p[n++] = 0xD0;
    p[n++] = 0xFF; p[n++] = 0x25; for (int i = 0; i < 4; ++i) p[n++] = 0;
    Put64(p + n, site + (unsigned long long)kNoTargetOff); n += 8;
    return n;
}
/* the six bytes written at the site: jmp rel32 to the stub, one NOP. rel = stub - (site + 5) */
inline void SitePatch(unsigned char* out, int rel)
{
    const unsigned int u = (unsigned int)rel;
    out[0] = 0xE9;
    for (int i = 0; i < 4; ++i) out[1 + i] = (unsigned char)((u >> (8 * i)) & 0xFF);
    out[5] = 0x90;
}

}   /* namespace squadtown */

/* causelines.h - the small pure parts of the release lines that name the cause of a player report (T-1610): their gate keys and
   the tests that decide when a line is due. No engine, no Windows: the offline suite runs them. */
#pragma once

namespace causelines {

/* (a) [CRIME] own crime: one gate key per character and crime (crime ids are below 64). */
inline unsigned long long OwnCrimeKey(unsigned int uid, int crime)
{
    return (unsigned long long)uid * 64ULL + (unsigned long long)((unsigned)crime & 63u);
}

/* An area's gate key - the same number store.cpp's ST_RATE_AREA gives an area (never 0, so area 0,0 has its own lines). */
inline unsigned long long AreaKey(int x, int y)
{
    return ((((unsigned long long)(unsigned int)x) << 32) | (unsigned int)y) + 1u;
}

/* (b) [RECRUIT] bar roll: one gate key per town (its id's key, swlogbudget::KeyOf) in one area. */
inline unsigned long long TownAreaKey(unsigned long long townKey, int x, int y)
{
    return townKey ^ (AreaKey(x, y) * 0x9E3779B97F4A7C15ULL);
}

/* (c) [AREA] npc groups: what each group that came up in an area was, the per-area table's size, and when its line is due (20 s
   after the area's last group came up). */
enum { kAgFromSave = 0, kAgFromRecord = 1, kAgMadeNew = 2, kAgRefused = 3, kAgKinds = 4 };
const unsigned kAreaQuietMs = 20000;
const unsigned kAreaTallyCap = 256;
inline bool AreaLineDue(unsigned lastMs, unsigned nowMs) { return (unsigned)(nowMs - lastMs) >= kAreaQuietMs; }

/* (d) [KEPT] laid by another game: the slot whose lay of the row's piece this message brings here, when the piece is laid or done and
   that slot is not this game's; -1 otherwise. The layer is the claim field (slot + 1, 0 = nobody): while laid the world server sends
   the layer (keptwire.h ClaimFieldOf), but a done part's field is always 0, so for a piece now done the row's field from before this
   message (claimBefore) names it. A row's ROWS entry (the area's rows reaching this game) and each STATE are looked at; the caller
   notes a row once. Looked at kKeptLookMs later; at most kKeptLookCap rows wait, and kKeptSaidCap rows are remembered as said. */
const unsigned kKeptLookMs = 30000;
const unsigned kKeptLookCap = 64;
const unsigned kKeptSaidCap = 4096;
inline int KeptLaidByOther(bool wasDone, bool nowLaid, bool nowDone, unsigned claimNow, unsigned claimBefore, int mySlot)
{
    if (wasDone) return -1;
    const unsigned layer = nowLaid ? claimNow : (nowDone ? claimBefore : 0u);
    if (layer == 0) return -1;
    const int s = (int)layer - 1;
    return s == mySlot ? -1 : s;
}
inline bool KeptLookDue(unsigned atMs, unsigned nowMs) { return (unsigned)(nowMs - atMs) >= kKeptLookMs; }

/* (a) the caller of a recorded setCrime is kept only while its character's note waits in the event table, so the drain that takes
   the note takes the caller in the same locked step - a refused note leaves no record behind. */
inline bool SetByKept(bool recorded, bool noteWaiting) { return recorded && noteWaiting; }

/* (a) (e) an engine caller's place: its offset in the game's own module (base, size), or not (false: the address is outside it). */
inline bool GameOffsetIn(unsigned long long addr, unsigned long long base, unsigned long long size, unsigned* off)
{
    if (addr < base || addr - base >= size || size == 0) return false;
    if (off != 0) *off = (unsigned)(addr - base);
    return true;
}

/* (f) [FLOOR] copy result: written in full when the copy is placed again, or its height ends more than 50 apart from its owner's. */
const float kFloorSayApart = 50.0f;
inline bool FloorResultSays(bool again, float dY) { return again || dY > kFloorSayApart || dY < -kFloorSayApart; }

}   /* namespace causelines */

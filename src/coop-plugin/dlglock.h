#pragma once
// dlglock.h - T-1429 s14 (owner decision 1846 a): a used conversation line stays used for every player. The game side of the world
// server's dialogue lock table (src/common/dlglockwire.h - the rows, the wire, the merge; dlglock.cpp - the engine reads and writes).
#include <vector>
#include <string>

namespace coop {

/* one character's lock table read before a line's actions run (MAIN THREAD, on the detour's stack) */
struct DlgLockSnap
{
    void* dlg;
    int ok;          /* 1 = the table read (n rows below), 0 = not read here: the after-read compares against the uid's snapshot
                        (a table over 128 rows is read whole into it by DlgLockBefore) */
    int n;
    void* line[128];
    unsigned char val[128];
};

/* hire.cpp detour_doActions, MAIN THREAD: the table before g_doActionsOrig (Before) and the rows it changed sent after it (After) */
void DlgLockBefore(void* dlg, DlgLockSnap* s);
void DlgLockAfter(DlgLockSnap* s);
/* hire.cpp detour_doActions, OFF the main thread, after the original ran: the Dialogue goes on a lock-free ring; the K2 safe point
   compares its table against the shadow copy it last saw */
void DlgLockOffMain(void* dlg);
/* store.cpp, MAIN THREAD: a DLG_LOCK (107) from the world server - rows into this game's copy of the table, writes queued */
void DlgLockNoteRows(const std::vector<char>& payload);
/* store.cpp, MAIN THREAD: a WELCOME - the push that follows refills the table; unanswered sends are forgotten */
void DlgLockLinkReset();
/* net/session.cpp TakeLocalOwner: this game runs the NPC now - its rows are written again at the next safe point */
void DlgLockOwnerTaken(unsigned int uid);
/* store.cpp detour_gdcLoad, ANY THREAD: an area file was read - 10 s later every loaded character gets its rows and this game
   offers its own characters' tables (SEED) */
void DlgLockArmLoad();
/* combat.cpp, the K2 safe point (MAIN THREAD, worker paused): the ring, the queued writes, the after-load pass, the REPORT */
void DlgLockSafePoint();

/* THE KEY (dlglockwire.h ChooseKey / KeyBook; MAIN THREAD). A named character's key is its template's, worked out here from the
   body this game holds (never sent). THE LASTING KEY of any other character: spawn.cpp AdoptExisting: this game took `c` from its own world as `uid` -
   the key its squad's stored record lists beside its handle (listedSerial / listedType, 0 = none), else its own handle, is the
   character's key (dlglk::WorldBodyKey). net/session.cpp OnContext: the key the owner's CONTEXT carried for `uid` (serial 0 = the
   owner has none). spawn.cpp SendContextFor: the key this game holds for `uid`, sent in its CONTEXT (false = none, sent as 0 / 0). */
void DlgLockNoteWorldBody(unsigned int uid, void* c, unsigned int listedSerial, unsigned int listedType, unsigned int listedIndex);   /* T-1575 F2495: listedIndex the listed key's index (dlglk::kNoKeyIndex: an old key) */
void DlgLockNoteContextKey(unsigned int uid, unsigned int serial, unsigned int type, unsigned int index);
/* spawn.cpp MirrorReclaimDestroyed (MAIN THREAD): the uid's character is destroyed and the uid finished - its key and snapshot go */
void DlgLockForgetUid(unsigned int uid);
bool DlgLockKeyForContext(unsigned int uid, unsigned int* serial, unsigned int* type, unsigned int* index);   /* T-1575 F2495: *index the key's index (dlglk::kNoKeyIndex: an old key) */
#ifdef SW_DEV_BUILD
/* command_channel.cpp TEST-ONLY `dlglocktest <uid> <dialog id>` (MAIN THREAD): arms the lock of that conversation on that character
   for the next K2 safe point */
std::string DlgLockTestArm(const std::string& arg);
#endif

}   // namespace coop

// resurrect.h - T-556: the fallen list (a snapshot of each of this player's own characters at its death) and the TEST-ONLY
// bring-back lever. The list's shape and its decisions: src/common/fallenwire.h.
#pragma once

#include "../common/fallentab.h"   /* swtab::Row - the FALLEN tab's rows */
#include <string>
#include <vector>

namespace coop {

// ANY THREAD (declareDead runs on the main thread and off it). Called by the declareDead detour after the engine's own call
// for a death that was let through. Notes the uid of a character this game drives and how the call was reached; the
// snapshot is taken by ResurrectTick on the main thread. No allocation, no lock, no log.
void ResurrectNoteDeath(void* character, unsigned long long callerRet, int unique);

// MAIN THREAD, every command-channel pump. Takes the snapshots noted since the last call and finishes a bring-back whose
// look waits for its body.
void ResurrectTick();

// ANY THREAD (T-1062): 1 while a death noted by ResurrectNoteDeath waits for its snapshot (the snapshot writes the person's
// left note, OwnLeftNoteDeath), else 0. Plain reads of the ring.
int ResurrectDeathsWaiting();

// MAIN THREAD (T-1578, store.cpp OwnOverlayPrepare): the listed rows of the last TABLE on THIS link - each row's uid and its death's
// own-record write number (0 unknown), kept through a world teardown (the next load's overlay strips by them). 1 = a TABLE of this link
// is held; 0 = none (nothing is filled).
int ResurrectFallenRecSeqs(std::vector<unsigned int>* uids, std::vector<unsigned long long>* seqs);

// MAIN THREAD (T-1062, the records report line): the deaths whose left note was never asked for, by why - the death queue full
// (queueFull), dropped while a world loaded or closed (blocked), the character gone before its snapshot (gone), the snapshot's
// read faulted (fault, the note may or may not be written); then leftRepeat, a death of a uid already snapshotted (its note was
// written then, so none is missed). These count deaths of any faction this game drives: the faction is read only by the snapshot.
// ",leftMissed[...],leftRepeat=n".
std::string ResurrectLeftMissWords();

// MAIN THREAD (the command channel). TEST-ONLY lever: `resurrect list` | `resurrect <n> [squad <i> | beside <uid>]` |
// `resurrect killlast` | `resurrect killother <uid>` | `resurrect host on|off` | `resurrect host fee <amount>` |
// `resurrect host growth steady|steep` | `resurrect price` | `resurrect money <n>` | `resurrect tab ...` (fallentab.h).
std::string ResurrectLever(const std::string& args);

// THE FALLEN TAB's reads (fallentab.cpp), MAIN THREAD. on/amount/growth: the host options as this game holds them; alive: the
// names of this player's brought-back characters alive now (their count is A); price: what a bring-back costs now; money: this
// player's purse (moneyRead 0 = it does not read); rows: this game's copy of the list, newest first.
struct FallenTabRead
{
    int on, growth, moneyRead;
    int atLimit;                    /* swtab::AtCharacterLimit: 1 at the game's character limit, 0 below, -1 not judged */
    int camRoad;                    /* swtab::CameraRoadOffered: the camera road, and why; 0 the squadmate road */
    int waived;                     /* 1: the rule's price is not asked on that road (swtab::PriceWaived) - price is then 0 */
    long long amount, price, money;
    std::vector<std::string> alive;
    std::vector<swtab::Row> rows;
    FallenTabRead() : on(0), growth(0), moneyRead(0), atLimit(-1), camRoad(0), waived(0), amount(0), price(0), money(0) {}
};
void ResurrectTabRead(FallenTabRead* out);
// T-1135 review fold 1 (hire.cpp GiveTakeAll), MAIN THREAD: this game's own living characters of its player faction (*alive) and the
// game's character limit (*limit) the engine's recruit compares them with. 1 the limit read, 0 not.
int OwnLivingAndLimit(int* alive, int* limit);
// MAIN THREAD: the character uid is no longer this player's (given or hired away, dismissed). If it was brought back in this world and no
// finished save has it, its bring-back is made final now (SAVED): no record or save of this player's will list it again, and an UNDO after
// a crash would let the player bring back a second one, and make a named one dead in the game that has him. Anything else: nothing.
void ResurrectLeftForGood(unsigned int uid, const char* how);
// The characters a fallen one may come back beside: this game's own living characters of this player's faction that the
// placement rules call free (fallenwire.h BesideVerdict: not knocked out, carried, caged, chained or enslaved), grouped by squad
// in the order each squad's first one is driven here. squad: the squad's name ("" unread).
struct FallenMate { unsigned int uid; std::string name, squad; int selected; FallenMate() : uid(0), selected(0) {} };   /* selected: 1 when the player has it selected in the game */
void ResurrectFreeMates(std::vector<FallenMate>* out);
// THE BRING-BACK, the road the TEST lever takes too: the row of dead character deadUid comes back beside the character
// besideUid. expectPrice >= 0: refused (kRefPriceChanged) when the price read now differs from it. ok = the character was made;
// else refusal = why (swtab::kRef*). name / mate: the row's and the squadmate's names; price, money: as read at the press;
// paid: what was taken.
struct BringBackOut
{
    int ok, refusal;
    std::string name, mate;
    long long price, money, paid;
    BringBackOut() : ok(0), refusal(0), price(0), money(0), paid(0) {}
};
BringBackOut ResurrectBringBackFor(unsigned int deadUid, unsigned int besideUid, long long expectPrice);
// T-1205 /revive, MAIN THREAD: an admin's job only (admin.cpp, an ADMIN_DO kOpRevive the world server sends for a logged-in admin's
// command). The newest row called `name` on this game's copy of the list comes back on the bring-back road beside this player's
// free living characters, tried in swtab::AdminMateOrder while the refusal is about the squadmate (swtab::NextMateAfter); with none
// alive or none free it takes the camera road, where this player's camera is looking (mate stays empty) - free, and not refused by
// the host's resurrection option (owner 1394, 1398). 0 = no row of that name; 1 = *out is the road's result (ok, or a refusal;
// kRefNoMate when none is known free and a state does not read).
int ResurrectAdminRevive(const std::string& name, BringBackOut* out);
// THE CAMERA ROAD (src/common/fallentab.h CameraRoadOffered), read now: swtab::kCamNobodyAlive / kCamNobodyFree while none of this
// player's characters (the people and animals of the player's faction this game drives) is alive / is free - a character then comes
// back where the camera is looking; 0 (kCamNo) the squadmate road. MAIN THREAD.
int ResurrectCameraRoadOffered();
// The bring-back on the camera road: the row of deadUid comes back at the first safe spot of the ground point the camera is
// looking at and the rings round it, in a new squad of the player's faction; the camera is never moved. Refused (kRefFailed, nothing
// made or paid) when that road is not offered at this moment. The same checks and result as ResurrectBringBackFor (mate stays
// empty). MAIN THREAD.
BringBackOut ResurrectBringBackHere(unsigned int deadUid, long long expectPrice);
// T-1492 (decision 1920): the FALLEN tab's REMOVE. The row of deadUid leaves this game's copy at once and a REMOVE (fallenwire.h
// kUpRemove) goes to the world server, which deletes it from this player's list; the row stays hidden until a TABLE drops it, and
// an unanswered REMOVE is sent again (kAddTries sends, then given up: the row shows again) and kept across a world load.
// 1 = sent (the answer later: ResurrectRemoveAnswer), 0 = no such row on this game's copy, -1 = not sent (no world-server link):
// nothing hidden. MAIN THREAD.
int ResurrectRemoveRow(unsigned int deadUid);
// The answer to that REMOVE, once: 1 removed (a TABLE no longer lists the row), 2 given up (the world server never dropped it -
// refused or never handled; the row is back on this game's copy), 0 not yet / unknown. MAIN THREAD.
int ResurrectRemoveAnswer(unsigned int deadUid);

// MAIN THREAD (store.cpp's OPTIONS drain): the host's resurrection options (src/common/resurrectfee.h). Begin before a map,
// ResurrectOption for each row (true = the key is one of resurrect / resurrectfee / resurrectgrowth, taken here), End after a
// map: complete = a whole map of the world's options was read, so a key it did not name goes back to its default.
void ResurrectOptionsMapBegin();
bool ResurrectOption(const std::string& key, const std::string& value);
void ResurrectOptionsMapEnd(bool complete);

// MAIN THREAD, at world teardown: the list, the noted deaths, the uids already snapshotted and the bring-backs in flight are
// all of the world being destroyed - all forgotten; the list is asked for again once a world is loaded.
void ResurrectWorldTeardown();

// MAIN THREAD: a FALLEN message from the world server (TABLE: this player's whole list) - this game's copy is replaced by it.
void ResurrectArrive(const std::vector<char>& payload);

// MAIN THREAD: this game's own save of its profile finished (store.cpp ProfileSavedTell) - the bring-backs made in this world
// since its last save are in it, so they are SAVED (final) on the world server.
void ResurrectSaveFinished(const std::string& saveName);

// MAIN THREAD: the world-server link went down - the list is the server's, so this game's copy goes until the next TABLE.
void ResurrectLinkLost();

// "[FALLEN] REPORT ..." - the counters.
std::string ResurrectReportLine();

} // namespace coop

// crime.h - crime3 (docs/design-crime.md section 3 A; H-crime-owner CONFIRMED by T275 / F894): a character's current crime
// travels from the game that drives it to every game that holds a copy, so THAT game's own witnesses react to it.
//
// T275 (Confirmed): a theft by B's character among A's NPCs got no reaction on either game - B's copies of A's NPCs never
// sense (their AI is gated) and A's copy of the thief carried no crime (the act writes it on B only). The owner now reads its
// characters' crime fields (Character +0x148 crime, +0x150 victim faction, +0x168..+0x178 victim hand, +0x180 expiry) and
// sends MSG_CRIME (src/common/crimewire.h) on a change; the other game writes it onto its copy through the engine's own
// BountyManager::notifyCrimeWitnessed 0x851F40 (a cleared crime through setCrime 0x851DB0 with crime 0) at the K2 safe point
// (combat.cpp detour_tsRagdollUpdates, the AI worker paused), then its witnesses sense the copy as in single player.
//
// crime5 (3 C): a bounty a guard adds to a COPY goes to the owner, and the owner's list is written onto every copy (below).
// Not in this step (design-crime.md 3 D and section 4): arrests of
// a character another game drives are not carried (spawn.cpp K1 v2 gap); a crime whose victim is a PLAYER faction (one player
// stealing from the other) is not sent - decision 4 is the user's.
#pragma once

#include <map>
#include <string>

#include "../common/bountywire.h"   /* crime5: coopbounty::BountyList */

namespace coopcrime { struct CrimeState; struct CrimeCaught; }

namespace coop {

// MAIN THREAD, from the command-channel pump (~4 Hz). The owner's sender: each owned, announced character's crime fields
// are sampled (at most kCrimeScanPerTick a call) and a change goes out as MSG_CRIME. Does nothing while EngineWritesBlocked().
void CrimeTick();
#ifdef SW_DEV_BUILD
std::string MemTestCommand(const std::string& person, const std::string& about, int tag);   /* TEST-ONLY: the lever `memtest` */
std::string MemShowCommand(const std::string& person, const std::string& about);   /* TEST-ONLY: `memtest <person> <about> show` */
#endif

// WHO CAGED A PRISONER (src/common/captormem.h), MAIN THREAD. CaptorNoted: the captor the caging game's engine wrote into its copy's memory, for
// the caging message (0 not known); CaptorSentSay: that message went out. The prisoner's own game judges him by the sender (0 refused) and writes him into the prisoner's memory at
// the safe point (CaptorDrain, combat.cpp). CaptorSeenHere: a character's row was made here, or this game now runs him (taken: from
// another game). CaptorTalkStarts: just before another player's talk with this game's own character starts.
unsigned int CaptorNoted(unsigned int prisoner);
void CaptorSentSay(unsigned int prisoner, unsigned int captor, bool again);
unsigned int CaptorAccept(unsigned int prisoner, unsigned int captor, unsigned int fromPeer);
void CaptorWriteQueue(unsigned int prisoner, unsigned int captor);
void CaptorSeenHere(unsigned int uid, bool taken);
void CaptorTalkStarts(unsigned int npcUid, unsigned int talkerUid);
void CaptorDrain();
void CaptorWorldGone();
void CaptorSlotsOfActive(const void* active, std::map<int, unsigned int>* out);   // an awake squad (ActivePlatoon): what its memory says by itself (this game's own player), by world slot
std::string CaptorReportText();

// T-1442 step 5 (F1453 design A): MAIN THREAD, every frame. The characters the setCrime detour noted (any thread) are decided at
// the next main-thread frame with the sampler's own per-character decision and sent if changed. The note is made before setCrime's
// caller writes the time left: a main-thread caller's crime goes with its time; an AI-worker caller's may go before its time is
// written (then the sampler corrects it, counted lateExpiry). The sampler above is the backstop (the countdown's clear, link resets,
// newly announced characters, anything missed), each send counted by why. Nothing while EngineWritesBlocked() (notes dropped).
void CrimeEventDrainTick();

// MAIN THREAD (the session drain). A decoded MSG_CRIME: checked against the sender's ownership and queued (latest per uid
// wins) for CrimeApplyDrain.
void ApplyRemoteCrime(unsigned int uid, const coopcrime::CrimeState& s, unsigned int fromPeer);
void CrimeNoteMalformed();
void CrimeNoteDroppedBlocked();
// MSG_CRIME kind 1, MAIN THREAD (the session drain): a crime another game's engine recorded on its copy of a character THIS game
// drives - queued for the K2 safe point, where it is recorded on this game's own character (CrimeApplyDrain).
void ApplyRemoteCopyWrite(unsigned int uid, const coopcrime::CrimeState& s, unsigned int fromPeer);
// T-1131 MSG_CRIME kind 3, MAIN THREAD (the session drain): another game's caught roll whose watcher is THIS game's character - the
// thief's crime queued first, the watcher's event raised on our own watcher at the K2 safe point (CrimeApplyDrain); refused with a
// line (no retry) when this game does not run the watcher now.
void ApplyRemoteCaught(unsigned int thiefUid, const coopcrime::CrimeState& s, const coopcrime::CrimeCaught& c, unsigned int fromPeer);
// ANY THREAD (Dialogue::sendEvent's detour, speech.cpp): counts the crime witness events 0x29, 0x2A, 8, 0x11 and 0x3A this game's
// engine raises, and those about a replicated character. Address compares and interlocked counts only.
void CrimeNoteWitnessEvent(int what, const void* who);
#ifdef SW_DEV_BUILD
// TEST build only, ANY THREAD (the same detour): an event 0x11 (intruder found) or 0x3A (carrying somebody off) of `watcher` about
// `who`, for CrimeTick's `[TEST] witness` line. A short lock, no log.
void CrimeWitnessSeenNote(int what, const void* watcher, const void* who);
#endif
// MAIN THREAD (spawn.cpp CarryApplyPass): another game's carrier has just picked up a character THIS game runs. When the carrier's owner
// says it is carrying that very character off (crime 15), the body gets the engine's 'kidnapped' mark (crimewire.h KidnapMarkDecide).
void CrimeCarriedOffPickup(unsigned int carrierUid, unsigned int bodyUid);
// MAIN THREAD (spawn.cpp CarryApplyPass): a player's character of another game has just lifted a character - this game's own or a copy -
// out of the cage of a faction that is not that player's side. The body gets the engine's 'escaped prisoner' mark, as the engine's lift
// order sets it (0x34FB80). 1 set, 0 had it already, -1 not written.
int CrimeLiftedFromCage(unsigned int bodyUid);
// ANY THREAD (handoff.cpp's getPickedUp hook, before the engine's own): this game's lift out of a TEAMMATE's cage leaves no such mark.
void CageLiftPickedUp(void* body);
int EscapedMarkOf(const void* body);   // that mark as it is now: 1 / 0, -1 unread

// crime5 (docs/design-crime.md 3 C): MAIN THREAD (the session drain). A decoded MSG_BOUNTY: kind 0 = the owner's whole list for
// a copy here (accepted only from the uid's owner), kind 1 = what a guard on the other game added to its copy of a character
// THIS game drives. Queued for the K2 safe point, where CrimeApplyDrain writes it and samples the maps it sends.
void ApplyRemoteBounty(unsigned int uid, unsigned char kind, const coopbounty::BountyList& list, unsigned int fromPeer);
void BountyNoteMalformed();
void BountyNoteDroppedBlocked();
// par20 TEST-ONLY lever (`crimetest bountyclear <uid>`, MAIN THREAD): arms one erase of every non-player bounty on character
// <uid> as this game sees it, done at the next K2 safe point - on the NON-owner's game a copy-side clear, which must reach
// the owner (MSG_BOUNTY kind 2) and stay cleared after the owner's next list.
std::string BountyTestClearArm(unsigned int uid);
// TEST-ONLY lever (`crimetest bountyset <personName> <lawNpcName> <amount>`, MAIN THREAD; names already keyed by
// coopsay::BountySetParse): arms one bounty write on this game's own person, done at the next K2 safe point (crime.cpp).
std::string BountyTestSetArm(const std::string& personKey, const std::string& lawKey, int amount);

// MAIN THREAD, worker paused: the K2 safe point (combat.cpp). Writes the queued crimes onto this game's copies.
void CrimeApplyDrain();
// M7b slice 4 fold 1 (F5), MAIN THREAD (net::SendSpawn): a character's crime state - the last one sent, with its latest sampled
// expiry - follows each SPAWN of it on the SPAWN's own road, so a game that gets its copy later gets its crime too. None: nothing.
void CrimeSendWithSpawn(unsigned int uid);

// pvp1: MAIN THREAD, at plugin start beside the other hooks - BountyManager::setCrime refuses a crime that a player's
// character commits against a player's faction (user decision 2026-09-24: no automatic reaction between players).
void InstallCrime();

// One [CRIME] REPORT line.
void ReportCrime();

} // namespace coop

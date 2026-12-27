/* src/common/squadwriter.h - T-1 B1 (owner decisions 104 and 110, 2026-09-28): ONE GAME RUNS EACH NPC SQUAD, and it is the
 * game that runs the squad's leader. The pure decisions only: no engine memory, no Windows, no globals. The plugin
 * (handoff.cpp) and the offline suite (coop-test) compile the same functions. C++03 (VS2010 v100).
 *
 * WHY. Kenshi sleeps and wakes a squad WHOLE by the squad position, which is its leader's (Read, decompile 2026-09-28:
 * 0x4FE2C0 / 0x4FF930 store it at ActivePlatoon+0xB4; the stay-awake test 0x4FE140 resets ActivePlatoon+0xB0 to 4.0 s
 * while that position is inside a loaded or loading zone box, and at zero the squad sleeps). Deciding the running game
 * per member by the member's own position split a squad that straddled the two players' areas between the two games.
 *
 * XFER REASON (protocol 84). The XFER message's second u32, written 1 by every sender since protocol 25 ("forced"), is a
 * reason code: 0 not forced (never sent today), 1 forced (the owner is about to lose the squad - its old meaning, kept),
 * 2 follow-leader (members handed to the game that runs their squad's leader).
 */
#ifndef COOP_COMMON_SQUADWRITER_H
#define COOP_COMMON_SQUADWRITER_H

#include <string>
#include "arearec.h"   /* T-1084 step 3: the off-screen authority's build arm (AuthorityArm) */
namespace coopsquad {
/* M7a A1 build 2 [a1b2-sw0]: the put-away / owed / hand-back / mark decisions are RETIRED (design 2.2) - their replacements are in
   liveowner.h (AdoptDecide, AreaReceiverOrder, ReleaseStep, GiverSettleOnAck, SquadGivenEffective). */

enum { kXferReasonNone = 0, kXferReasonForced = 1, kXferReasonFollowLeader = 2, kXferReasonCarry = 3 };   /* T-1467 (protocol 248): kXferReasonCarry - one carried body, offered alone to its carrier's game (src/common/carryhand.h) */

inline const char* XferReasonName(unsigned int r)
{
    return r == kXferReasonNone ? "none" : (r == kXferReasonForced ? "forced" : (r == kXferReasonFollowLeader ? "follow-leader" : (r == kXferReasonCarry ? "carry" : "unknown")));
}

/* What the game that runs some members of a non-player squad does with them in its follow pass.
   leaderHasUid: the squad leader (ActivePlatoon+0xA0) carries a replicated uid here; leaderRunHere: this game runs that uid;
   inFlightOrBackoff: an XFER keyed by that leader is already waiting for its ACK, or the last follow for it was refused
   moments ago. "uid, else position": a leader with no uid leaves the squad to the position rule. */
enum { kFollowByPosition = 0, kFollowStay = 1, kFollowSend = 2, kFollowWait = 3 };
inline int FollowAction(int leaderHasUid, int leaderRunHere, int inFlightOrBackoff)
{
    if (leaderHasUid == 0) return kFollowByPosition;
    if (leaderRunHere != 0) return kFollowStay;       /* the members already follow this game; the position rule still applies to the squad */
    return inFlightOrBackoff != 0 ? kFollowWait : kFollowSend;
}

/* The receiver's test for ONE member of an XFER. When this game runs, or is taking in this very message, the squad's
   leader and the squad position is known, the SQUAD position decides for every member (the engine sleeps the squad by it);
   otherwise each member's own position decides, as before. 1 = take, 0 = refuse (the sender keeps it). */
inline int XferTakeMember(int leaderHereOrTaking, int squadPosKnown, int squadInRing, int memberInRing)
{
    if (leaderHereOrTaking != 0 && squadPosKnown != 0) return squadInRing != 0 ? 1 : 0;
    return memberInRing != 0 ? 1 : 0;
}

/* T-1239 fix attempt 1 (H-T1239-leader): THE RECEIVER'S OWN GROUP VIEW. Copies are built with no group and each engine groups them
   its own way, so the agreed leader one game computes can name a leader whose group on the other game does not hold the member
   (T2129: one member handed A <-> B 57 times by follow-leader alone). The game asked to take a follow-leader member takes it only
   when ITS OWN copy of that member stands in the named leader's group on its engine, read live at the take: leaderGroup /
   memberGroup are the two characters' active platoons here (0 = none or unreadable). 1 = in the group (the other tests decide),
   0 = refuse with the reason 'not in the leader's group here'. */
inline int FollowMemberInLeaderGroup(const void* leaderGroup, const void* memberGroup)
{
    return (leaderGroup != 0 && memberGroup != 0 && leaderGroup == memberGroup) ? 1 : 0;
}

/* T-1239 fix attempt 1, the sender's side. After that refusal the sender treats the group's leader as unknown: its follow pass runs
   the position rule for the group (its keep check and the area hand-over), and it does not send the refused members by follow-leader
   again until either game's announcement for the group changes - an event, no timer. The mark is what both announcements were when
   the refused XFER went: the other game's (its sender key and seq; 0 = none heard) and this game's own record for the squad (its key
   and the seq of its last send; 0 = none). */
struct FollowAnnounceMark
{
    unsigned int peerSender, peerSeq, myKey, mySeq;
    FollowAnnounceMark() : peerSender(0), peerSeq(0), myKey(0), mySeq(0) {}
};
inline int FollowAnnounceSame(const FollowAnnounceMark& a, const FollowAnnounceMark& b)
{
    return (a.peerSender == b.peerSender && a.peerSeq == b.peerSeq && a.myKey == b.myKey && a.mySeq == b.mySeq) ? 1 : 0;
}
/* The follow pass's action for a group under such a block. blockHolds: a refused member of this group is run here, the agreed
   leader is the one that refused it, no follow XFER for that leader is in flight, and both announcements are as marked. A send or a
   wait then becomes the position rule; any other action stands. */
inline int FollowActionBlocked(int act, int blockHolds)
{
    if (blockHolds != 0 && (act == kFollowSend || act == kFollowWait)) return kFollowByPosition;
    return act;
}

/* Owner 110: this game keeps a copy squad awake (refreshes its ActivePlatoon+0xB0 stay-awake timer) when EVERY member is a
   copy of a character the other game runs, at least one member stands on ground loaded here, and it is not a player's squad
   (a player's squad never sleeps and never changes hands). 1 = refresh. */
inline int KeepCopySquadAwake(int allMembersPeerCopies, int anyMemberOnLoadedGround, int isPlayerSquad)
{
    if (isPlayerSquad != 0) return 0;
    return (allMembersPeerCopies != 0 && anyMemberOnLoadedGround != 0) ? 1 : 0;
}

/* The squad position as read (ActivePlatoon+0xB4..+0xBC) is usable only when finite and not the untouched (0,0,0) of a
   squad the engine has not updated yet. By the bits (the plugin builds with /fp:fast). */
inline int SquadFloatFinite(float f)
{
    union { float f; unsigned int u; } b; b.f = f;
    return (b.u & 0x7F800000u) != 0x7F800000u ? 1 : 0;
}
inline int SquadPosUsable(float x, float y, float z)
{
    if (!SquadFloatFinite(x) || !SquadFloatFinite(y) || !SquadFloatFinite(z)) return 0;
    return (x != 0.0f || y != 0.0f || z != 0.0f) ? 1 : 0;
}

/* T-164 B4-3 (M4, owner 125-130): WHICH POSITION DECIDES WHO RUNS A SQUAD. A trader squad (the engine's getIsTrader) whose
   formal leader has a home building is decided by that building's position - the position its restock (ItRestockHolder) and
   its shop stock (the building's indoor pieces with an inventory) are decided by - so ONE game runs the keeper, holds its stock
   and restocks it. Every other squad: its own position when usable (T-1 B1), else none (the caller keeps the character's). */
enum { kDecideNone = 0, kDecideSquad = 1, kDecideHome = 2 };
inline int SquadDecisionChoice(int traderWithHomeRead, int squadPosUsable)
{
    if (traderWithHomeRead != 0) return kDecideHome;
    return squadPosUsable != 0 ? kDecideSquad : kDecideNone;
}

/* T-1 B1 restructure (re-check N1-N5 of ff655c5, 2026-09-28): ONE AGREED LEADER PER SQUAD, FROM ONE ANNOUNCED PAIR. Each engine
   picks its own squad leader (+0xA0; it re-picks members[0] on removal 0x794C00 / add 0x7922C0) and acting leader (+0xA8 when
   +0xA0 cannot lead), and the two games' engines can disagree (Confirmed T528). Each game ANNOUNCES the acting leader its own
   engine chooses (EngineLeaderChoice, computed once) for every squad it runs members of (MSG_SQUAD_LEAD, squadlead.h), and the
   other game uses that value AS IS - it never re-judges "standing" on its copies (N1: copy state may lag). So both games hold the
   SAME two inputs:
     mineLead - the acting leader this game announced (its engine's choice, any uid, 0 = none);
     peerLead - the acting leader the other game announced for its part of the squad (0 = none / not heard).
   Game A evaluates (a, b) and game B evaluates (b, a); the rule is symmetric, so both land on the same uid, and only the game
   that does NOT run it sends. RULE: a named leader wins over none; two different named leaders -> the LOWER uid. Why the lower
   uid: it is the one input both games hold verbatim (a uid names the same character on both games), it needs no clock, and it
   does not change while both announcements stand. SquadFollowLeader's engine-only fallback (a leader the other game runs that it
   did not name) is gone: the announced value already names the engine's leader when it is a character the other game runs. */
inline unsigned int AgreedSquadLeader(unsigned int mineLead, unsigned int peerLead)
{
    if (mineLead == 0) return peerLead;
    if (peerLead == 0) return mineLead;
    return mineLead < peerLead ? mineLead : peerLead;
}
/* WHO MAY BE NAMED LEADER AT A HAND-OVER. This game's engine can list another game's people in a squad of this game (its merge
   of a small squad into another), and their announced leader is then no leader of this squad. lead: the leader named; runHere: this game
   runs him (its own engine's word stands); leadSquad: the world squad the records place him in, "" not known; squad: the world squad
   handed over, "" not known. The leader, or 0 (none named) when both squads are known and differ. An unknown answer keeps him. */
inline unsigned int LeaderOfSquad(unsigned int lead, int runHere, const std::string& leadSquad, const std::string& squad)
{
    if (lead == 0 || runHere != 0 || leadSquad.empty() || squad.empty()) return lead;
    return leadSquad == squad ? lead : 0u;
}

/* T-1 B1 restructure (point 4): CROSSING follow transfers. While announcements lag, each game can send its members of one squad
   to the other at once (a swap). A game that receives a follow-leader XFER keyed incomingLeader (a leader it runs) while its own
   follow-leader XFER for the same squad, keyed myPendingLeader (a leader the other game runs), still waits for its ACK, takes the
   incoming one only when ITS leader is the lower uid: the transfer whose DESTINATION runs the lower leader proceeds. The other
   game evaluates the same test with the two keys swapped, so exactly one of the two is taken when the keys differ, and neither
   when they are equal (nothing moves; both retry after the follow backoff). 1 = take, 0 = refuse (the ACK names none). */
inline int CrossingTakeIncoming(unsigned int incomingLeader, unsigned int myPendingLeader)
{
    return (incomingLeader != 0 && incomingLeader < myPendingLeader) ? 1 : 0;
}

/* T-1 B1 fold (review M1): the leader the ENGINE acts on. 0x791FF0 (getSquadLeader - never called here: it WRITES +0xA8) skips
   a dead or bed/cage-held (+0x2F8) +0xA0 and writes the acting leader +0xA8; with no acting leader 0x4FE2C0 averages the
   members. Mirror: +0xA0 when present and standing; else +0xA8 when usable (a member, itself standing); else none (the
   position rule). */
enum { kEngineLeadA0 = 0, kEngineLeadA8 = 1, kEngineLeadNone = 2 };
inline int EngineLeaderChoice(int a0Present, int a0Out, int a8Usable)
{
    if (a0Present != 0 && a0Out == 0) return kEngineLeadA0;
    if (a0Present != 0 && a8Usable != 0) return kEngineLeadA8;
    return kEngineLeadNone;
}
/* The person a SQUAD's ownership falls to: getSquadLeader's own order (0x791FF0) - the leader above, else the first standing member (looked
   for only while the formal leader is in no cage or bed: its loop tests his +0x2F8), else the formal leader. 0x5A4050 hands a slave over to
   him only when he is alive, so a dead one is nobody. */
enum { kSquadOwnerA0 = 0, kSquadOwnerA8 = 1, kSquadOwnerMember = 2, kSquadOwnerNone = 3 };
inline int SquadOwnerChoice(int engineLead, int memberStanding, int a0Living, int a0Held)
{
    if (engineLead == kEngineLeadA0) return kSquadOwnerA0;
    if (engineLead == kEngineLeadA8) return kSquadOwnerA8;
    if (memberStanding != 0 && a0Held == 0) return kSquadOwnerMember;
    return a0Living != 0 ? kSquadOwnerA0 : kSquadOwnerNone;
}


/* M7a3f3 H1 [m7a3f3-sw0]: WHAT THE OTHER GAMES WERE TOLD ABOUT ONE OF OUR CHARACTERS - the three states of worldsync.cpp's g_announced
   (AnnouncedState). kAnnNoEntry: no entry - a character this game TOOK by hand-over (the take path writes none; the giver's game holds
   its copy) or a row from before the announce gate; kAnnWithheld: an EXPLICIT 0 - its SPAWN was withheld or its UNLOAD went, so the
   other games have no copy; kAnnAnnounced: an explicit 1. Only kAnnWithheld means "the other games were never told". The values 0 and 1
   keep the meaning the former 0/1 argument had. */
enum { kAnnNoEntry = -1, kAnnWithheld = 0, kAnnAnnounced = 1 };
inline int AnnouncedToOthers(int annState) { return annState != kAnnWithheld ? 1 : 0; }



/* M7a3f3 T-425 [m7a3f3-sw3]: A SQUAD THIS GAME HANDED OVER. After this game hands a squad to another game, its own world data still holds
   that squad; when its engine rebuilds it (a walk-back, a wake, an in-ring put-away's squad re-created) nothing matched the rebuilt
   people to the other game's copies (T735: two of each person for ~40 s). This game keeps the set of squads it handed over, keyed by
   (faction, the engine's own squad id - the id CONTEXT carries and that survives save / load).
   PrepareContextForSpawn: an id minted in MY block is my own squad's (inv7a3: refuse the supersede) - unless I handed that squad over:
   the announcement is then the running squad and my awake / sleeping copy is the stale one. 1 = refuse the supersede. */
inline int SupersedeOwnIdAfterHandover(int ownBlock, int handedOver)
{
    return (ownBlock != 0 && handedOver == 0) ? 1 : 0;
}
/* T-1318 design 1 (T2279: after the receiver's adoption ACK this game's engine woke the handed squad in an area this game holds, rebuilt
   its people under new ids, and the sweep took them over from the area holder): THE ACKNOWLEDGED HAND-OVER DECIDES WHO OWNS THE GROUP.
   given = the squad index says another game took it at its ACK: wholeGiven (HandedOverHas - every person given, none kept / asleep /
   open / live here) or takenSlot >= 0 (the sleeping squad's own people, person by person, all given to one slot - SleepersTakenSlotNow).
   1 = given. */
/* T-1318 attempt 4 (owner 1626, design A; T2343): the squad index's "wholly given" counts only numbered people, so it no longer decides
   alone when the engine's own records read: takenSlot is SleepersTakenSlotNow's answer from the sleeping squad's own 0x24 records (or
   HandoffMembersTakenBy over an awake squad's living members) - >= 0 every one given to that slot; kTakenNot (-1) read and NOT all given
   (a never-numbered person of this game's among them: not given, whatever the index says); kTakenUnread (-2) the records did not read -
   then the index's whole answer stands, as before. */
/* T-1318 a4 fold 1 (review MEDIUM-1): kTakenSplit (-3) - every living person of the records given, not all to one known slot (cooplo::
   SleepersTakenSlot): given. kTakenUnread now also when a given entry has no recorded hand and a record is not found among the given. */
const int kTakenNot = -1, kTakenUnread = -2, kTakenSplit = -3;
inline int GivenAtAck(int wholeGiven, int takenSlot)
{
    return (takenSlot >= 0 || takenSlot == kTakenSplit || (wholeGiven != 0 && takenSlot == kTakenUnread)) ? 1 : 0;
}
/* T-1318 a4 fold 1 (review MEDIUM-2): a wake the given test let through (a person of the squad not given, or its records unread with the
   squad given in part) re-makes the GIVEN people too, beside the running copy of the game that took them. The sweep removes such a re-made
   body (worldsync.cpp GivenRemakeDrain - the mod's own destroy, DestroyLocalObject) when its own hand is given (personGiven 1 - never an
   unread hand) and its squad woke here with given people (wokeWithGiven). 1 = remove. */
inline int GivenRemakeRemove(int personGiven, int wokeWithGiven) { return (personGiven == 1 && wokeWithGiven != 0) ? 1 : 0; }
/* T-1318 a4 fold 2 (re-check MEDIUM-A): a queued re-made given body re-checked at the drain, its identity read again (an address reused
   between the queue and the drain is another body): inList - the engine still lists the address this tick; uid - its mirror uid (0 none);
   player - a player's character (1), not (0), its faction unread (-1: counted as a player's); keyRead - its squad key read; personGiven -
   HandoffPersonGiven of it now; woke - HandoffWokeWithGiven of its squad now. kGrDestroy only when every check holds; otherwise the first
   that failed - the body leaves the queue and is never destroyed (counted). The queue is emptied at the world teardown. */
const int kGrDestroy = 0, kGrGone = 1, kGrNumbered = 2, kGrPlayer = 3, kGrNoKey = 4, kGrNotGiven = 5, kGrNotWoke = 6;
inline int GivenRemakeDrainStep(int inList, unsigned int uid, int player, int keyRead, int personGiven, int woke)
{
    if (inList == 0) return kGrGone;
    if (uid != 0) return kGrNumbered;
    if (player != 0) return kGrPlayer;
    if (keyRead == 0) return kGrNoKey;
    if (personGiven != 1) return kGrNotGiven;
    if (woke == 0) return kGrNotWoke;
    return kGrDestroy;
}
/* T-1318 attempt 4 (design A, site 8): the same-id supersede destroys this game's SLEEPING copy of a squad it handed over only when that
   copy's own people are given (GivenAtAck on its records): a copy holding a person never given (T2343 A 687.687 Starving Bandits_19: its
   never-numbered people destroyed with it) is kept, counted and logged. 1 = destroy. */
inline int SupersedeAsleepDestroys(int wholeGiven, int takenSlot) { return GivenAtAck(wholeGiven, takenSlot); }
/* The wake hook (and the off-thread wake's drain): the wake of a squad given at an ACK is refused WHOEVER HOLDS THE AREA (heldByOther
   is not asked) when it is a world faction's squad, with or without a file here (T-1318 fold 1: a squad with no file is refused too and
   counted noFile - its runner's put-away writes its record). Its container is marked read so no bodies are built (the main-thread wake
   only), and the refused platoon itself rides the duplicate-wake road (store.cpp WakeDupQueue / CtxDropTick: put on ice and destroyed
   under the admin flag, its people never adopted). Before the ACK the squad is not given and wakes; the late adopter's revoke
   (liveowner.h AdoptAfterRewake) decides as before. 1 = refuse. */
inline int HandedOverWakeRefuse(int given, int worldFaction)
{
    return (given != 0 && worldFaction != 0) ? 1 : 0;
}
/* A refused wake the area rule alone would have let through (heldByOther, HeldByOtherTS at the file position: 1 another game holds,
   -2 frozen, 0 this game / nobody, -1 no fresh map): the given entry blocks this game's own wake. It lasts until an event clears the
   entry - the runner's UNLOAD of the person as gone, its DESPAWN or death, a roster / return-check withdrawal, a take-back, or the
   runner leaving the world; a lost UNLOAD keeps it until that player leaves. Counted (givenBlockedWake) and logged. 1 = blocks. */
inline int GivenBlocksOwnWake(int refused, int heldByOther)
{
    return (refused != 0 && heldByOther != 1 && heldByOther != -2) ? 1 : 0;
}
/* T-1318 fold 2 (re-check B1, T2316 Western Hive_13): THE OPEN HAND-OVER. While an offer of the squad is open on this game (sent, no
   ACK or refusal yet - handoff.cpp HandoffSquadOpen: a person of it in this frame's put-away batch or an open RELEASE record, the asleep
   road, or in an XFER still waiting for its ACK, the awake road), its wake is refused on the given refusal's own road (no bodies built,
   the refused copy removed) and the sweep adopts none of its people: a wake then rebuilt its people under new ids before the ACK and the
   sweep took them over (T2316 A 441.201 OPEN, 441.203 adopted, 441.240 ACK, 443.542 offered again). given: GivenAtAck; open: an offer
   of it open here. 1 = a hand-over (given, or open) holds the wake - HandedOverWakeRefuse then asks the faction. */
inline int HandOverHoldsWake(int given, int open)
{
    return (given != 0 || open != 0) ? 1 : 0;
}
/* T-1318 fold 1 (review F3), fold 2 (re-check B1, B2): THE GIVEN-WAIT. A squad whose copy here was refused its wake (given at an ACK, or
   an offer of it open) and removed is built again from its record (the records win) once nothing of it is given and no offer of it is
   open (an event closed it: the runner's UNLOAD as gone, DESPAWN or death, a withdrawal, a take-back, that player leaving; the offer's
   ACK, refusal, time-out or its candidate gone). Looked at when the squad index or the open offers change (store.cpp GivenWaitTick).
   stillGiven: the index still has a person of the id given; open: an offer of it still open here; haveRecord: the store holds its
   record; writerOk: GivenWaitWriterOk. 1 = put it on the release road now (store.cpp SwReleaseBuild), 0 = keep waiting, -1 = drop the
   wait (no record here: nothing to build), -2 = drop the wait (the record is older than the hand-over and not its runner's: not the truth
   of a squad another game ran - the roads that bring it back are the runner's own, store.cpp GivenWaitTick's comment). */
inline int GivenWaitStep(int stillGiven, int open, int haveRecord, int writerOk)
{
    if (stillGiven != 0 || open != 0) return 0;
    if (haveRecord == 0) return -1;
    return writerOk != 0 ? 1 : -2;
}
/* T-1318 fold 2 (re-check B2): may the given-wait build from the record it holds? The writer guard of the runner-restart road
   (ContextRecreateAfterRunnerRestart: recordOwner == the runner's slot). wasGiven: the wait saw the squad given at an ACK (0: only an
   offer of it was open and it closed unaccepted - this game's own record is the truth, built); givenSlot: the one slot it was given to
   (-1 several / unknown); recordOwner: the record's writer slot; mySlot: this game's slot; recAtAck: a record was held when the wait first
   saw it given, seqAtAck its notebook sequence; recordSeq: the record's sequence now. A record written by the given slot, or one written
   after the ACK by a game other than this one (a newer sequence, or none held at the ACK), is built; this game's own write is never the
   runner's truth. 1 = build. */
inline int GivenWaitWriterOk(int wasGiven, int givenSlot, int recordOwner, int mySlot, int recAtAck, unsigned long long seqAtAck, unsigned long long recordSeq)
{
    if (wasGiven == 0) return 1;
    if (givenSlot >= 0 && recordOwner == givenSlot) return 1;
    if (recordOwner == mySlot) return 0;
    return (recAtAck == 0 || recordSeq > seqAtAck) ? 1 : 0;
}
/* THE STALE-SQUAD SWEEP (store.cpp T300SweepTick), armed when another player enters this world (the arrival record: the world server's
   roster or the old link). armed: a sweep is owed; worldReady: a running world this game may write to. The sweep waits for a world,
   so an arrival seen while the world still loads is not lost, and then runs whoever is in the world by then: its own area test
   (another game holds the area; a frozen one is skipped) decides each record. */
enum { kStaleSweepIdle = 0, kStaleSweepWait = 1, kStaleSweepRun = 2 };
inline int StaleSweepStep(int armed, int worldReady)
{
    if (armed == 0) return kStaleSweepIdle;
    return worldReady == 0 ? kStaleSweepWait : kStaleSweepRun;
}
/* The sweep: a rebuilt non-player person of a squad I handed over is never adopted here - whoever holds the area and whether or not
   the other game's copy is live here (T-1318 design 1: the area holder and the context platoon were stand-ins for the ACK). It is
   noted for the orphan clean-up. The squad's index entry is not cleared here: only events clear it (handoff.cpp SquadIdxOwnerWithdrew,
   the player gone, a take-back). Not handed over: the sweep's own rules. */
enum { kHoSweepAdopt = 0, kHoSweepSkip = 1 };
inline int HandedOverSweepAction(int handedOver)
{
    return handedOver != 0 ? kHoSweepSkip : kHoSweepAdopt;
}
/* T-1318 fold 1 (review F2): the sweep's "handed over" for ONE rebuilt person - the squad wholly given (HandedOverHas), or this person
   given (personGiven 1: its own hand is a given entry of its squad - handoff.cpp HandoffPersonGiven). A person of a squad given in part
   whose own hand is not given (kept or asleep here) is not: the sweep's rules decide it (it is this game's). personGiven -1 (hand
   unread) is not given. 1 = handed over. */
/* T-1318 attempt 4 (owner 1626, design A, site 9): a re-made body of a wholly given squad whose own hand is NOT given (personGiven 0 - a
   person never numbered, so never given) is this game's own: the sweep numbers it, so the gap closes. The squad's wholeness decides only
   when the person's hand did not read (personGiven -1). */
inline int SweepGivenPerson(int wholeGiven, int personGiven)
{
    return (personGiven == 1 || (personGiven < 0 && wholeGiven != 0)) ? 1 : 0;
}

/* PrepareContextForSpawn: the awake retire of this game's own platoon whose id is mine but whose squad I handed over (handedOverOnly)
   is refused when that platoon holds a person this game runs (mineHere > 0) or cannot be read (-1). 1 = refuse. */
inline int HandedOverRetireRefuse(int handedOverOnly, int mineHere)
{
    return (handedOverOnly != 0 && mineHere != 0) ? 1 : 0;
}

/* M7a2 [m7a2-sw1] (T803: 220 people in two owed records at once - the squad record the pass made keyed on its leader, and a record of
   one the put-away made once the leader's row was gone - both sent at the resume, each person taken twice, the second ACK counted
   handedOver noKey): ONE PERSON IS IN AT MOST ONE OWED RECORD AND IN AT MOST ONE HAND-OVER IN FLIGHT. A person about to go into an owed
   record (toFlight 0) or into an XFER about to be sent (toFlight 1) is looked up first: inOtherRecord = an owed record under another key
   holds it; inOtherFlight = an XFER in flight under another key names it.
   Into a record: held by another record -> SKIP (the first record keeps it: the squad record, made while the squad was live, keeps its
   members when the engine puts them away); named by a flight only -> PUT (the record holds it - its UNLOAD stays held - and the record's
   resume does not send it while that flight is out).
   Into an XFER: held by another record or named by another flight -> HOLD (the owed resume keeps it in its own record; the put-away
   flush owes it instead of sending it) until that record or flight settles it; else PUT. */
enum { kHoAddPut = 0, kHoAddSkip = 1, kHoAddHold = 2 };
inline int HandoverAddAction(int toFlight, int inOtherRecord, int inOtherFlight)
{
    if (toFlight == 0) return inOtherRecord != 0 ? kHoAddSkip : kHoAddPut;
    return (inOtherRecord != 0 || inOtherFlight != 0) ? kHoAddHold : kHoAddPut;
}
/* M7a2 fold 3 [m7a2h-sw0] (T807 GAP 1: noKey 0 -> 4 at A 779-821, 65 forced sends / 65 ACKs, none owed): THE PASS'S OWN SENDS - the
   per-second forced XFER and the follow-leader XFER - checked only their own key in flight, so a live person could be in two flights
   (the agreed leader, or the squad's key, changed between seconds): the receiver answered already-ours, this game released twice and
   the second release found no member note. Now each member is asked HandoverAddAction(1, 0, another XFER in flight names it): HOLD ->
   left out of this XFER until that flight settles. FLIGHTS ONLY (re-check 2): an owed record is not a flight - a release takes a
   person out of every record, and the resume drops a member live here (the pass decides) and holds back one a flight names - while a
   record waiting for a holder change could hold a live person back for a long time. kept = members left to send: none -> not sent. */
enum { kPassSendGo = 0, kPassSendSkipEmpty = 1 };
inline int PassSendAfterHold(int kept)
{
    return kept > 0 ? kPassSendGo : kPassSendSkipEmpty;
}
/* M7a2 [m7a2-cx0] (T803, 2026-10-02): A CONTEXT PLATOON IS NEVER FILLED OR WRITTEN FROM A STORE RECORD. A context platoon is the
   squad this game builds for another game's announced squad (spawn.cpp PrepareContextForSpawn); its people arrive by SPAWN, always.
   In T803 every LOAD-OVERRIDE (A 138/138, B 111/111) fired as the first puppet went into a new context platoon: the engine built a
   second, unregistered set of the people from the record beside the spawned puppets, and the orphan clean-up removed them.
   Load and wake: a newer record is not applied to a context platoon (skip). */
enum { kCtxRecApply = 0, kCtxRecSkip = 1 };
inline int ContextRecordApply(int isContext)
{
    return isContext != 0 ? kCtxRecSkip : kCtxRecApply;
}
/* Sleep (and the heartbeat's publish, the same table): a context platoon none of whose people this game runs is never written (they
   are another game's puppets); nor is a squad this game marks HANDED OVER whose KNOWN members include none of this game's (T803 A
   808.376: "SLEEP wrote chars=21 known=21 mine=0" published B's people). Not plain mine == 0: at some sleeps the uids are already
   gone and known is 0 - that is why rule E2 (a squad numbered in my block is mine) exists, and it still decides those.
   M7a2 fix-2 (manager): a context platoon holding a person this game runs (mine > 0 - e.g. after a take-back) is NOT refused - that
   would stop this game's own people being saved; it goes on to the existing rules (E2 decides, as before this patch) and is counted
   (kCtxSleepGoContextWithMine). Anything else goes on to the existing rules too (kCtxSleepGo). */
enum { kCtxSleepGo = 0, kCtxSleepRefuseContext = 1, kCtxSleepRefuseHandedOver = 2, kCtxSleepGoContextWithMine = 3 };
inline int ContextSleepWrite(int isContext, int isHandedOver, int known, int mine)
{
    if (isContext != 0) return mine > 0 ? kCtxSleepGoContextWithMine : kCtxSleepRefuseContext;
    if (isHandedOver != 0 && known > 0 && mine == 0) return kCtxSleepRefuseHandedOver;
    return kCtxSleepGo;
}
/* A squad numbered in THIS game's block that this game's engine FORMED around another game's people is not written or published as this
   game's. Rule E2 (decision 31(a)) makes a squad numbered in this game's block this game's whatever its members' uids say, because at
   many sleeps the uids are already gone (known == 0). But this game's engine can also form a squad of its own numbering around characters
   another game runs (copies here): writing it would publish that game's people under this game's number, and every game that does not
   hold the area would build a sleeping copy of them from the record. Refused (kBlockWriteRefuseOtherGame) only when ALL of:
     - numbered in this game's block (mineByBlock);
     - every member identified (known == chars, known > 0): a member whose uid did not resolve may be one of this game's own people;
     - none of them run by this game (mine == 0; a person taken over or hired here counts as this game's);
     - none of them a person this game ran and then released to another game (releasedHere == 0): such a squad is this game's own squad
       whose people were handed over IN PLACE (a dual run's yield, a revoke that leaves a puppet, a hand-over's acknowledgement - the body
       stays in its squad as the new owner's puppet); another game writes a squad of this game's numbering only while it holds the squad's
       area and runs its people (NpcSquadWriter), so outside that, refusing it would lose that squad's state. A squad formed around copies
       that arrived by SPAWN holds no such person.
   Everything else goes on to the existing rules. Asked after ContextSleepWrite (a context platoon and a handed-over squad keep their own
   refusal and counter) and after the player / peer / stand-in skips. The sleep write and the heartbeat publish (HbOwnedAwake) ask the same
   question. */
enum { kBlockWriteGo = 0, kBlockWriteRefuseOtherGame = 1 };
inline int BlockSquadWrite(int mineByBlock, int chars, int known, int mine, int releasedHere)
{
    return (mineByBlock != 0 && known > 0 && known == chars && mine == 0 && releasedHere == 0) ? kBlockWriteRefuseOtherGame : kBlockWriteGo;
}
/* Wake: a context platoon is never woken by this game's engine, whoever holds the area - a wake rebuilds another game's people from the
   platoon's own sleeping data, as unregistered bodies the sweep would adopt beside that game's own. Refused (and dropped) unless its last
   sleep here held a person this game runs (lastSleepHeldMine - the sleep's kCtxSleepGoContextWithMine, e.g. a take-back): that one goes
   on to the existing rules. A refusal needs the squad id to queue the drop; with none the wake goes on and is counted (kCtxWakeNoId). */
enum { kCtxWakeGo = 0, kCtxWakeRefuse = 1, kCtxWakeNoId = 2 };
inline int ContextWake(int isContext, int lastSleepHeldMine, int haveId)
{
    if (isContext == 0 || lastSleepHeldMine != 0) return kCtxWakeGo;
    return haveId != 0 ? kCtxWakeRefuse : kCtxWakeNoId;
}
/* The context platoon's REMOVAL (store.cpp CtxDropTick). A context platoon whose sleep here held none of this game's people is never
   woken here again (ContextWake refuses it) - but left asleep in an area this game has loaded, the engine wakes it each time its
   activation countdown runs out and builds a body from it before any refusal can act. So it is removed from this game at that sleep:
   1 = queue the removal. Kept: one whose sleep held a person this game runs (a take-back), which the existing rules decide. */
inline int ContextSleepDrop(int isContext, int heldMine)
{
    return (isContext != 0 && heldMine == 0) ? 1 : 0;
}
/* T-1229 (run T1944 A 597.915): the ADOPTION SWEEP's answer for a body in a context platoon that is not a registered copy (a person rebuilt
   by this game's engine from the platoon's sleeping data). Refused (kCtxSweepRefuse) - another game's person: adopting it would SPAWN a
   second copy of that game's person under a fresh uid. Except a TAKE-BACK (kCtxSweepTakeBack): the platoon's last sleep here held a person
   this game runs (lastSleepHeldMine - the same fact ContextWake reads) AND every person of that sleep was this game's (sleptChars > 0,
   sleptKnown == sleptChars, sleptMine == sleptKnown): e.g. a town's group this game took over when the other game left, slept here and
   woken again on return - its rebuilt people are this game's own and go on to the existing rules. The sleep keeps only counts, not which
   person was whose, so a MIXED sleep (some of another game's people, or a member whose uid did not resolve) stays refused: one of its
   rebuilt bodies may be another game's person. Not a context platoon: kCtxSweepGo (the existing rules). */
enum { kCtxSweepGo = 0, kCtxSweepRefuse = 1, kCtxSweepTakeBack = 2 };
/* T-1318 design 1: a take-back of a squad the squad index has given people of (HandoffSquadHasGiven - the sleep counts the take-back
   reads are from before the release and are never updated) is refused: its rebuilt people are noted for the orphan clean-up, not
   adopted. Any other answer is kept. */
inline int ContextTakeBackAfterGive(int ctxAns, int squadHasGiven)
{
    return (ctxAns == kCtxSweepTakeBack && squadHasGiven != 0) ? kCtxSweepRefuse : ctxAns;
}
inline int ContextSweepAdopt(int isContext, int lastSleepHeldMine, int sleptChars, int sleptKnown, int sleptMine)
{
    if (isContext == 0) return kCtxSweepGo;
    if (lastSleepHeldMine != 0 && sleptChars > 0 && sleptKnown == sleptChars && sleptMine == sleptKnown) return kCtxSweepTakeBack;
    return kCtxSweepRefuse;
}
/* 1 = a context platoon whose people arrive by SPAWN: a newer store record is never loaded into it (ContextRecordApply). A copy whose last
   sleep here put away this game's people only (the sweep's take-back: its rebuilt people are adopted) is this game's own squad: 0, and it
   takes a newer record like any other squad - another game may have run it and written it since that sleep. */
inline int ContextOthersSquad(int isContext, int lastSleepHeldMine, int sleptChars, int sleptKnown, int sleptMine)
{
    return ContextSweepAdopt(isContext, lastSleepHeldMine, sleptChars, sleptKnown, sleptMine) == kCtxSweepRefuse ? 1 : 0;
}
/* One step of a queued removal, from fresh reads. stillContext: the context map still holds the platoon (an announcement that superseded,
   retired or hired from it has taken it out); sleptMine: its last sleep here held a person this game runs; readable: its state and faction
   were read; awake: it is awake (a wake the rule refused, or an announcement that reused it); asleepListed: asleep and found in its own
   faction's sleeping list; knownMembers: awake members that are registered copies. Cancel = not this rule's any more; KeepLive = an
   announcement filled it again; Retire = awake with no registered member - put on ice, then destroyed; Destroy = asleep - destroyed;
   Retry = not readable or not found in its faction's list yet. */
enum { kCtxDropCancel = 0, kCtxDropKeepLive = 1, kCtxDropRetire = 2, kCtxDropDestroy = 3, kCtxDropRetry = 4 };
inline int ContextDropStep(int stillContext, int sleptMine, int readable, int awake, int asleepListed, int knownMembers)
{
    if (stillContext == 0 || sleptMine != 0) return kCtxDropCancel;
    if (readable == 0) return kCtxDropRetry;
    if (awake != 0) return knownMembers > 0 ? kCtxDropKeepLive : kCtxDropRetire;
    return asleepListed != 0 ? kCtxDropDestroy : kCtxDropRetry;
}
/* After a context platoon that slept holding none of this game's people has been destroyed (CtxDropTick): is its squad re-created asleep
   from the store's record? The removal assumes the game that runs the squad's people sends them again by SPAWN. That fails when that
   game restarted: its new life answered the roster CHECK with NOT-LIVE and this game withdrew its copies (net/session.cpp), so nobody
   refills the platoon, and with no player-gone the peer-gone re-creation (spawn.cpp RetirePeerContextPlatoons) never runs. isDup: a
   refused duplicate wake (not a context platoon) - never; notedAgeMs: ms since that NOT-LIVE withdrawal was noted for this squad, -1 =
   none; haveRecord: the store holds the squad's record (not an area record); recordOwner: the record's writer slot; notedSlot: the slot
   that answered NOT-LIVE. 1 = re-create, 0 = not. A note older than kCtxRecreateNoteMs is stale. */
const int kCtxRecreateNoteMs = 120000;
inline int ContextRecreateAfterRunnerRestart(int isDup, int notedAgeMs, int haveRecord, int recordOwner, int notedSlot)
{
    if (isDup != 0 || notedAgeMs < 0 || notedAgeMs > kCtxRecreateNoteMs || haveRecord == 0) return 0;
    return (notedSlot >= 0 && recordOwner == notedSlot) ? 1 : 0;
}
/* The re-creation's whole verdict (store.cpp CtxRecreateAfterRunnerRestart): ContextRecreateAfterRunnerRestart, then otherHeld - 1 =
   another game holds the record's area (the T-300 test; read only when the rule above passes): that game builds the squad from its own
   world, and a copy made here would be a second one. */
enum { kCtxRecreateSkipRule = 0, kCtxRecreateGo = 1, kCtxRecreateSkipOtherHeld = 2 };
inline int ContextRecreateVerdict(int isDup, int notedAgeMs, int haveRecord, int recordOwner, int notedSlot, int otherHeld)
{
    if (ContextRecreateAfterRunnerRestart(isDup, notedAgeMs, haveRecord, recordOwner, notedSlot) == 0) return kCtxRecreateSkipRule;
    return otherHeld == 1 ? kCtxRecreateSkipOtherHeld : kCtxRecreateGo;
}
/* THE NOT-LIVE WITHDRAWAL RETIRES THE CONTEXT PLATOON IT EMPTIED, IN THE SAME CALL (net/session.cpp's roster withdrawal, spawn.cpp
   RetireContextPlatoonAfterWithdraw). The game's own update discards an awake squad the withdrawal emptied a frame later, and that
   discard never reads the note above - so nothing re-created the squad. Here the squad is put to sleep and destroyed by the peer-gone
   road's own step and re-created through CtxRecreateAfterRunnerRestart with every guard it has (the note's age and slot, the record's
   writer, another game's area, a copy that exists).
     recorded        1 = the answering game is the copy's recorded owner.
     notLive         1 = the answer was NOT-LIVE (a MOVED answer: 0).
     gen             the answer's generation - above 0 is a body that game put away: never rebuilt here.
     stillContext    1 = the context map still holds the squad's platoon; 0 = it was already retired, superseded or freed (a repeated
                     answer for the same squad).
     sessionMembers  PlatoonHasSessionMembers after the withdrawal: 1 = a member a game still runs (a hand-over, a copy whose answer has
                     not come), -1 = unreadable, 0 = none.
   1 = retire now (once: the retire takes the platoon out of the context map), 0 = not. */
inline int ContextRetireOnWithdraw(int recorded, int notLive, unsigned int gen, int stillContext, int sessionMembers)
{
    if (recorded == 0 || notLive == 0 || gen != 0 || stillContext == 0) return 0;
    return sessionMembers == 0 ? 1 : 0;
}
/* A save copy of a world squad waking while this game already runs an awake copy of it. worldFaction: 1 = the squad's faction is a world
   faction (not a player's, a peer's or a stand-in record's); zoneId: 1 = the id is an area record's; twinMine: the people this game owns
   in ANOTHER platoon of that faction awake here under the same world id (its notebook binding or its engine id) - 0 none, -1 unreadable.
   1 = refuse the wake (the engine would build the squad's people a second time beside the live ones); 0 = the wake goes on. */
inline int WakeDupRefuse(int worldFaction, int zoneId, int twinMine)
{
    return (worldFaction == 1 && zoneId == 0 && twinMine > 0) ? 1 : 0;
}

/* WHO WRITES A SQUAD'S HEARTBEAT RECORD IS RE-JUDGED FROM WHO RUNS ITS PEOPLE, at every registry visit (store.cpp HbRegister,
   asked every second for each awake world squad). A squad bound from another game's announcement (a context platoon) whose people this
   game came to run was filed as another game's and never written here: the area-holder test that alone could lift it does not cover a
   context platoon, so after the other game crashed nothing could rebuild those people.
   HbRunnerOf: the slot that runs a strict majority of the members that decide who runs a squad (store.cpp MembersRunner, one count for
   every asker: the members with a session uid - the living ones, or when none is alive the dead ones; a member with no session uid is in
   no count, since no game runs it). living = how many decide; counts[s] = those run by slot s (one whose runner is unknown is in living
   but under no slot). -1 = none decides, or no slot runs more than half of them. */
inline int HbRunnerOf(int living, const int* counts, int nSlots)
{
    if (living <= 0 || counts == 0) return -1;
    for (int s = 0; s < nSlots && s < 64; ++s) if (counts[s] > 0 && counts[s] * 2 > living) return s;
    return -1;
}
/* HbForeignAfter: the registry entry's foreign mark after a visit (1 = another game writes the squad: never published here).
     first       1 = the entry is filed now (curForeign ignored); 0 = a later visit of an existing entry.
     mySlot      this game's slot (-1 unknown).
     runner      HbRunnerOf.
     blockOther  the squad's origin (squadorigin.h) is another game's slot.
     holderRuns  this game holds the area at a member's position and runs some of the people (store.cpp HbHolderRuns; never 1 for a
                 context platoon) - the tie-break, read only when the runner is unknown.
   This game runs a strict majority -> 0, context platoon or not; another game does -> 1. Runner unknown or split: holderRuns 1 -> 0;
   else at filing the origin decides (blockOther), and at a later visit the mark is unchanged. No slot of this game's own: not foreign
   at filing, unchanged later. */
inline int HbForeignAfter(int first, int curForeign, int mySlot, int runner, int blockOther, int holderRuns)
{
    const int cur = (first == 0 && curForeign != 0) ? 1 : 0;
    if (mySlot < 0) return cur;
    if (runner >= 0) return runner == mySlot ? 0 : 1;
    if (holderRuns == 1) return 0;
    if (first != 0) return blockOther != 0 ? 1 : 0;
    return cur;
}
/* WHO WRITES A WORLD NPC SQUAD'S RECORD: whoever runs the squad's area keeps its record current, and the world's version wins. The sleep
   write, the heartbeat's publish and the wipe-out delete ask this first (store.cpp NpcWriterAsk), then NpcCopyFresh.
     npcSquad     - a world faction's squad: not a player's, a peer's or a stand-in record's faction, not a context platoon (another game's
                    announced people) and not a zone record. Anything else: kNpcWriteToday.
     livePos      - a member's position was read; the area is judged there.
     mineHeld     - MineHeldTS at that position: 1 this game holds the area, 0 it does not, -1 no fresh map.
     heldByOther  - HeldByOtherTS there: 1 another game holds it, 0 not, -1 no fresh map.
     mine         - the squad's members this game runs.
     releasedHere - the squad's members this game ran and released in place to another game (store.cpp MembersReleasedHere).
     otherNewer   - NpcRecordOtherNewer: the newest record was written by another game and is newer than this copy's stamp.
   kNpcWriteHolder: this game holds the area and runs some of the squad's people - written whatever block numbered the squad.
   kNpcWriteRefuseStray: another game holds the area and none of the squad's people is this game's - never written, published or deleted
     here (a copy this game's engine woke in another game's area is not the world's version). A squad holding people released in place
     here is this game's own squad and not a stray - unless otherNewer: then the game that wrote that record writes it and this game
     stays out.
   kNpcWriteToday: no position, no fresh answer, nobody holds the area, this game holds it but runs none of the people, or another game
     holds it while this game runs some of them or holds people released in place here - the block and member rules decide. */
enum { kNpcWriteToday = 0, kNpcWriteHolder = 1, kNpcWriteRefuseStray = 2 };
inline int NpcSquadWriter(int npcSquad, int livePos, int mineHeld, int heldByOther, int mine, int releasedHere, int otherNewer)
{
    if (npcSquad == 0 || livePos == 0) return kNpcWriteToday;
    if (mineHeld == 1) return mine > 0 ? kNpcWriteHolder : kNpcWriteToday;
    if (heldByOther == -2 && mine == 0) return kNpcWriteRefuseStray;   /* frozen (coopdrop::kAreaFrozen): the holder is a player not in the world and none of the people is this game's - not written here */
    if (heldByOther == 1 && mine == 0) return (releasedHere == 0 || otherNewer != 0) ? kNpcWriteRefuseStray : kNpcWriteToday;
    return kNpcWriteToday;
}
/* The wake: a world NPC squad woken while another game holds its area (heldByOther 1, at its sleeping position) gets no record applied
   at that wake - the holder's people are the live ones, and loading the record would build a second set beside them. 1 = skip the load. */
inline int NpcWakeSkipLoad(int npcSquad, int heldByOther)
{
    return (npcSquad != 0 && (heldByOther == 1 || heldByOther == -2)) ? 1 : 0;   /* -2 frozen (coopdrop::kAreaFrozen): the holder is a player not in the world */
}
/* A wake loads a world NPC squad's record only when it is newer than the stamp this game last wrote or applied for that copy (store.cpp
   g_localWrittenAt). The stamp is forgotten only when the orphan purge emptied the copy: purgeTouched - the purge took people out of it;
   members - its member count read now (0 empty, -1 unread). Its next wake then loads the world's record whatever its age. A copy that
   still holds people keeps its stamp: a sleep or wake that writes nothing must not let an older record load over a newer snapshot (it
   would bring the dead back). 1 = forget the stamp. */
inline int NpcPurgeForgetStamp(int npcSquad, int purgeTouched, int members)
{
    return (npcSquad != 0 && purgeTouched != 0 && members == 0) ? 1 : 0;
}
/* T-1084 (owner decisions 1125 a, 1126 a): may this game build a sleeping copy of a squad from its world record? A game holds only the
   NPCs of the areas it runs; the one exception is the off-screen authority the world server names, which moves every sleeping squad
   across the map off-screen and holds one sleeping copy of each for that travel. authority: this game is that authority; single: this
   game's configured role is single-player (RoleIsSingle - the configured role, which does not change when other games leave); mineHeld: the world server's area map at the squad's position (zones MineHeldTS: 1 this game holds the area,
   0 another game or nobody does, -1 no fresh map, -2 frozen - its holder is a player not in the world). kCopyBuild: build (the road's
   own tests decide the rest); otherwise the record is kept and no copy is built. heldByOther: HeldByOtherTS at the same position - the
   authority's arm (arearec.h AuthorityArm). A squad the engine does not keep is further held back by CopyKeptGate below. */
enum { kCopyNotOther = 0, kCopyBuild = 1, kCopyNotNoMap = 2, kCopyNotKeptUnloaded = 3 };
inline int CopyBuildGate(int authority, int single, int mineHeld, int heldByOther)
{
    if (single != 0 || mineHeld == 1) return kCopyBuild;
    if (authority != 0)
    {   /* T-1084 step 3: the authority builds only where no game holds the area (heldByOther: HeldByOtherTS, 1 another game, 0 nobody
           else, -1 no fresh map, -2 frozen) - beside the holder's live group its copy is refused as handed and rebuilt by the runner's
           next write (the T1571 loop) */
        const int arm = arearec::AuthorityArm(heldByOther);
        return arm == arearec::kAuthBuild ? kCopyBuild : (arm == arearec::kAuthNoMap ? kCopyNotNoMap : kCopyNotOther);
    }
    return mineHeld == -1 ? kCopyNotNoMap : kCopyNotOther;
}
/* A squad the engine does not keep (its record says 'discard': the kept byte its copy would get, squadbirth.h MadeKeptByte, is 0) is
   woken by the engine after its short non-persistent lifetime wherever it sleeps; where its area is not loaded no people are built and
   the engine destroys it. So its copy is built only where its area is loaded on this game; elsewhere it stays a record. gate:
   CopyBuildGate's answer (or kCopyBuild for a road with its own rule); keptByRecord: MadeKeptByte of the record's birth flag - the same
   call that sets the copy's kept byte, so the two never disagree; areaLoadedHere: the engine's own loaded byte of the area at the
   record's position (zones ZoneLoadedSectorTri: 1 loaded here; 0 not and -1 unreadable are both refused). Every refusal of CopyBuildGate is kept as it is (a no-map answer still arms the sweep); a kept squad is unchanged. */
inline int CopyKeptGate(int gate, int keptByRecord, int areaLoadedHere)
{
    if (gate != kCopyBuild || keptByRecord != 0) return gate;
    return areaLoadedHere == 1 ? kCopyBuild : kCopyNotKeptUnloaded;
}
/* T-1084: the kept-records sweep's answer for one kept record (store.cpp KeptRecordSweepTick). usable: the record is here with a file
   and a position, not gone, not deleted, not held back by the world server's kept list; hasCopy: a squad of its id is bound here, or
   asleep or awake in its faction (looked up under the record's own faction key); failedBefore: a build of it from this record failed in
   this world; gate: CopyBuildGate now; loadedHere: its position is in an area loaded here; newlyHeldHere: the sweep was started because
   this game newly holds the area the record stands in; onlyNewlyHeld: that is the only reason it was queued. A record in an area loaded
   here waits (the arrival road's deferral: a copy would wake at once beside the holder's group) unless this game newly holds that area -
   then this game is the holder and the engine wakes it in place. */
enum { kSwBuild = 0, kSwGone = 1, kSwHasCopy = 2, kSwFailedBefore = 3, kSwOutside = 4, kSwNoCopy = 5, kSwDeferLoaded = 6 };
inline int SweepPick(int usable, int hasCopy, int failedBefore, int gate, int loadedHere, int newlyHeldHere, int onlyNewlyHeld)
{
    if (usable == 0) return kSwGone;
    if (hasCopy != 0) return kSwHasCopy;
    if (failedBefore != 0) return kSwFailedBefore;
    if (onlyNewlyHeld != 0 && newlyHeldHere == 0) return kSwOutside;
    if (gate != kCopyBuild) return kSwNoCopy;
    if (loadedHere != 0 && newlyHeldHere == 0) return kSwDeferLoaded;
    return kSwBuild;
}
/* T-1084: 1 = the authority's position-only note that moved a squad with no copy here into an area this game holds (mineHeld ==
   MineHeldTS == 1) builds it here from its record; the same usable / hasCopy / failedBefore as SweepPick */
inline int TravelInBuild(int usable, int hasCopy, int failedBefore, int mineHeld)
{
    return (usable != 0 && hasCopy == 0 && failedBefore == 0 && mineHeld == 1) ? 1 : 0;
}
/* T-1084 / owner 1127 a: 1 = an applied area map names this game as an area's holder (now: MineHeldTS == 1) where the previous map
   did not (before: this game's last known answer for the area, 1 held) */
inline int NewlyHeld(int before, int now) { return (now == 1 && before != 1) ? 1 : 0; }
/* T-1084: the kept-records sweep's queue (store.cpp KeptSweepQueue / KeptRecordSweepTick). Why a record was queued, kept per entry:
   this game became the off-screen authority / an area map came after a no-map refusal / this game newly holds the record's area. */
enum { kSweepWhyAuthority = 1, kSweepWhyMapFresh = 2, kSweepWhyNewlyHeld = 4, kSweepWhyFreed = 8, kSweepWhyLoaded = 16, kSweepWhyWriterLeft = 32, kSweepWhyReask = 64 };   /* kSweepWhyWriterLeft: a squad another game ran, refused here meanwhile, let go now - queued with its area, as a newly held one [t1084i-sweep]. kSweepWhyReask: a squad still waiting after its release (refused then by the area gate), asked again because an applied map changed its area's holder or came after a no-map refusal - queued with its area the same way */   /* T-1084 step 3: kSweepWhyFreed - the off-screen authority, an area another game held is held by nobody now (arearec.h AreaFreedStep). kSweepWhyLoaded: a record refused as kCopyNotKeptUnloaded whose area is loaded here now - queued with its area, as a newly held one */
/* 1 = a record is queued: not a zone record, and inside the trigger's areas when the trigger names areas (filtered) */
inline int SweepQueueTakes(int isZone, int filtered, int inFilter) { return (isZone == 0 && (filtered == 0 || inFilter != 0)) ? 1 : 0; }
/* 1 = the record stands, at its turn (nowSector), in the area it was queued for as newly held, or as loaded here now for a squad the
   engine does not keep (queuedSector; area key x * 64 + y) - either way this game runs that area and the engine wakes it in place */
inline int SweepInNewlyHeld(int why, int queuedSector, int nowSector)
{
    return ((why & (kSweepWhyNewlyHeld | kSweepWhyLoaded | kSweepWhyWriterLeft | kSweepWhyReask)) != 0 && queuedSector >= 0 && queuedSector == nowSector) ? 1 : 0;
}
/* 1 = the area-bound triggers (newly held, loaded here) are the record's only reasons (then a record outside its area is not built by
   the sweep) */
/* a writer-left or re-asked entry (kSweepWhyWriterLeft, kSweepWhyReask) stops waiting once the sweep decided it [t1084i-f1-sweep]: built (or tried), a copy here, no usable
   record, or failed before; refused by the area gate, deferred or outside its area it keeps waiting for the next release, list end or re-ask */
inline int SweepWriterLeftDone(int pick) { return (pick == kSwBuild || pick == kSwGone || pick == kSwHasCopy || pick == kSwFailedBefore) ? 1 : 0; }
inline int SweepOnlyNewlyHeld(int why) { return (why != 0 && (why & ~(kSweepWhyNewlyHeld | kSweepWhyLoaded | kSweepWhyWriterLeft | kSweepWhyReask)) == 0) ? 1 : 0; }
/* the kept-records sweep's build line [t1084i-f2-sweep]: the words for the entry's reasons (kSweepWhy*), inNew = the record stands in the
   area it was queued for - each trigger its own words */
inline const char* SweepWhyLabel(int why, int inNew)
{
    if ((why & kSweepWhyWriterLeft) != 0) return "the game that ran the squad let it go";
    if ((why & kSweepWhyReask) != 0) return "asked again while waiting since its release: its area's holder changed or an area map came after a no-map refusal";
    if (inNew != 0 && (why & kSweepWhyNewlyHeld) != 0) return "this game newly holds its area";
    if (inNew != 0 && (why & kSweepWhyLoaded) != 0) return "its area is loaded here now (a squad the engine does not keep)";
    if ((why & kSweepWhyFreed) != 0) return "an area another game held is held by nobody now (this game is the off-screen authority)";
    if ((why & kSweepWhyAuthority) != 0) return "this game is the off-screen authority now";
    if ((why & kSweepWhyMapFresh) != 0) return "the area map is fresh again after a no-map refusal";
    return "queued with no reason recorded";
}
/* one area at an applied area map: before = this game's stored answer (1 held, 0 not), now = MineHeldTS (1 / 0 / -1 no fresh map /
   -2 frozen); *newly = 1 when this game newly holds it; returns the answer to store (no fresh map keeps the stored one) */
inline int SweepAreaStep(int before, int now, int* newly)
{
    if (now == -1) { *newly = 0; return before; }
    *newly = NewlyHeld(before, now);
    return now == 1 ? 1 : 0;
}
/* 1 = an area map was applied since the sweep last looked (the map's apply count, zones AreaMapApplySeqTS, moved) */
inline int SweepMapApplied(unsigned lastSeq, unsigned seq) { return seq != lastSeq ? 1 : 0; }
/* 1 = trigger (b): a map was applied and a copy was refused for want of a fresh map before it */
inline int SweepMapFreshFires(int mapApplied, int noMapPending) { return (mapApplied != 0 && noMapPending != 0) ? 1 : 0; }
/* trigger (a): known = the world server has answered on this link (welcomed), now = its answer; *last = the last known answer, kept
   across link drops (a relink is not a new authority). 1 = this game turned from not-authority to authority. */
inline int SweepAuthorityTurned(int known, int now, int* last)
{
    if (known == 0) return 0;
    const int fire = (now != 0 && *last == 0) ? 1 : 0;
    *last = now != 0 ? 1 : 0;
    return fire;
}
/* the sweep and an old world's leftover roaming squad (store.cpp OldRoamingLeftover): retired (a world-wide delete) only by the game
   that holds its area, as at the town-note placing; elsewhere neither retired nor built */
enum { kSwRoadBuild = 0, kSwRoadRetire = 1, kSwRoadLeftoverSkip = 2 };
inline int SweepRetireRoad(int held, int leftover)
{
    if (leftover == 0) return kSwRoadBuild;
    return held != 0 ? kSwRoadRetire : kSwRoadLeftoverSkip;
}
/* The world's version of a world NPC squad. haveRecord - a full record of it is known (writtenAt > 0); owner - the slot that wrote the
   newest record (-1 none); recordAt - its writtenAt; haveStamp / stamp - the newest record this copy wrote or loaded (g_localWrittenAt).
   NpcCopyFresh: 1 = this copy may write, publish or wipe-out-mark the squad - there is no record, the newest record is this game's own,
     or this copy wrote or loaded it (stamp >= recordAt); no slot of my own: 1. Else 0 - refused, and the copy loads the record at its next
     wake. Asked after NpcSquadWriter, so it also stops a stale copy this game adopts when an area changes hands (its stamp bump would
     otherwise win) and one of two drifted copies of one squad. behind 1 = this copy woke while the newest record's set could not be laid
     (store.cpp WokeBehindMark): its people are older than that record whoever wrote it, this game too - refused until a wake loads it.
   NpcRecordOtherNewer: 1 = the newest record was written by another game (a real slot, not mine) and is newer than this copy's stamp (no
     stamp: newer). */
inline int NpcCopyFresh(int mySlot, int haveRecord, int owner, long long recordAt, int haveStamp, long long stamp, int behind = 0)
{
    if (behind != 0) return 0;
    if (mySlot < 0 || haveRecord == 0 || owner == mySlot) return 1;
    return (haveStamp != 0 && stamp >= recordAt) ? 1 : 0;
}
inline int NpcRecordOtherNewer(int mySlot, int haveRecord, int owner, long long recordAt, int haveStamp, long long stamp)
{
    if (mySlot < 0 || haveRecord == 0 || owner < 0 || owner == mySlot) return 0;
    return (haveStamp == 0 || recordAt > stamp) ? 1 : 0;
}
/* HbStampRunner: 1 = this game's copy is stamped current at the newest record's writtenAt (store.cpp HbLiftStamp). At any heartbeat
   registry visit or filing where this game is the squad's writer by the runner rule (nowForeign 0, runner == mySlot, HbRunnerOf), this
   game runs the people live, so its copy is the world's version; a newer record from the old writer - written before the hand-over, or
   arriving after it - would make NpcCopyFresh refuse this copy's heartbeat, sleep write and wipe-out mark, and nobody would write the
   squad. Only a copy NpcCopyFresh refuses is stamped. Never stamped: a copy whose stamp was forgotten (stampErased 1 - the orphan purge
   took people out of it, so its next wake must load the world's record; stamping it would write a record missing those people), and a
   lift by the area holder's tie-break (runner unknown), which is not the runner rule. T-1552 F2590 (T3564): nor a copy whose membership
   disagrees with the stored records (membershipAgrees 0 - squadsplit.h CopyMembershipAgrees: a man of it that a newer stored record places
   in another squad, his move not run yet): stamped, the owner's split would be written over with the copy's old membership. */
inline int HbStampRunner(int nowForeign, int runner, int mySlot, int stampErased, int haveRecord, int owner, long long recordAt, int haveStamp, long long stamp, int membershipAgrees = 1)
{
    if (mySlot < 0 || runner != mySlot || nowForeign != 0 || stampErased != 0 || membershipAgrees == 0) return 0;
    return NpcCopyFresh(mySlot, haveRecord, owner, recordAt, haveStamp, stamp) == 0 ? 1 : 0;
}
/* "Another game's file" (store.cpp T300OtherHeld - the wake refusal, the RECV refusal, the orphan purge's and the arrival sweep's drops
   that throw this game's copy away): a record another game wrote (owner a real slot, not mine) of a squad NOT numbered in my block
   (blockOwner: the squad's origin slot - squadorigin.h: its number's block, or for a squad the save made the game that runs it now; -1 unknown). A squad numbered in my block is my own squad whoever wrote its latest
   record - the holder of its area writes it - and my copy is kept: the orphan sweep takes the holder's people out of it, and it loads the
   world's record at its first wake after that game lets go. No slot of my own: 0. 1 = another game's file. */
inline int OtherGameFile(int mySlot, int owner, int blockOwner)
{
    if (mySlot < 0 || owner < 0 || owner == mySlot) return 0;
    return blockOwner == mySlot ? 0 : 1;
}
/* A full record another game wrote (owner a real slot, not mine) of a squad numbered in MY block (blockOwner == mySlot; blockOwner is the squad's origin slot, squadorigin.h), asleep here at a
   position loaded here, in an area another game holds (heldByOther 1; a frozen one, -2, too), of a world faction's squad
   (worldFaction 1): the squad is left asleep where it is - not moved into that area and woken (the orphan purge would empty the woken
   copy), not thrown away (OtherGameFile keeps it: it is my own squad). The record is kept; the squad's wake loads it once that game lets
   go. No slot of my own: 0. 1 = leave it asleep. */
inline int OwnBlockRecvHold(int mySlot, int owner, int blockOwner, int heldByOther, int worldFaction)
{
    if (mySlot < 0 || owner < 0 || owner == mySlot || blockOwner != mySlot) return 0;
    if (heldByOther == -2 && worldFaction == 1) return 1;   /* frozen (coopdrop::kAreaFrozen): the holder is a player not in the world - left asleep */
    return (heldByOther == 1 && worldFaction == 1) ? 1 : 0;
}

/* The store authority's 1 Hz walk of sleeping squads (PublishSleepingPositions) sends a sleeping squad's position as the
   position of its world record. A copy that is not the world's version (NpcCopyFresh 0: another game wrote a newer record, which
   this copy loads at its next wake) sends nothing - its sleeping position is older than that record. A sleeping position the
   engine never wrote (SquadPosUsable 0) is no position and is never sent. Else a squad with no record here is sent, and one with
   a record is sent when it lies kTravelStepUnits or more from it (movedFar). */
const int kSleepPosKeep = 0;       // not sent: it lies near its record's position
const int kSleepPosSend = 1;       // sent
const int kSleepPosStale = 2;      // not sent: another game's newer record is the world's version
const int kSleepPosUnusable = 3;   // not sent: the engine never wrote a sleeping position
inline int SleepPosPublish(int copyFresh, int posUsable, int haveRecord, int movedFar)
{
    if (copyFresh == 0) return kSleepPosStale;
    if (posUsable == 0) return kSleepPosUnusable;
    if (haveRecord == 0) return kSleepPosSend;
    return movedFar != 0 ? kSleepPosSend : kSleepPosKeep;
}
/* A NEWER RECORD GOES INTO A WAKING SQUAD ONCE. Read (1.0.65): the engine's wake reads the squad's own file into its record
   container only while the container's "already read" byte (+8) is 0 (DataObjectContainer::_NV_loadFromDisk 0x36B490), which is the
   case at the first wake after a save load (the UnloadedPlatoon hands the byte to the ActivePlatoon, base ctor 0x7EB7E0). The engine's
   container load (0x6C0800) never empties the container: a record whose string id is already there is updated (0x6BD190), any other is
   added (0x6BF430). A store reload (LoadPod) carries other string ids than the save's file, so a reload before that read wakes every
   person twice. So with the byte at 0 the store does not reload: the load hook hands the engine the record's file for that read.
   newer: the record is newer than this copy's stamp; gone: the group was wiped out; heldElsewhere: another game holds the squad's
   area; ctx: a context platoon; alreadyRead: the sleeping container's +8 (1 read, 0 not yet, -1 could not be read). A byte that could
   not be read keeps the reload, as before this rule: whether the engine also reads its own file at that wake is then not known. */
const int kWakeRoadNone = 0;       // no newer record to apply
const int kWakeRoadLoad = 1;       // the store reloads the container now: its byte says already read, or could not be read
const int kWakeRoadSwap = 2;       // left to the engine's own read: the load hook swaps in the record's file and stamps it on success
const int kWakeRoadSkipCtx = 3;    // not applied: a context platoon (its people arrive by SPAWN)
const int kWakeRoadSkipHeld = 4;   // not applied: another game holds the squad's area (a later wake loads it)
inline int WakeLoadRoad(bool newer, bool gone, bool heldElsewhere, bool ctx, int alreadyRead)
{
    if (!newer || gone) return kWakeRoadNone;
    if (ctx) return kWakeRoadSkipCtx;
    if (heldElsewhere) return kWakeRoadSkipHeld;
    return alreadyRead == 0 ? kWakeRoadSwap : kWakeRoadLoad;
}
/* T-1552h (T3407): WHETHER THE RECORD HELD HERE IS LOADED OVER THIS GAME'S OWN COPY of a squad (the wake road's `newer` above, the load
   hook's swap, the own-save strip's "the store loads it"). recStamp: the held record's stamp; localStamp: the stamp of the record this
   game last wrote or applied for the copy; keptBackStamp: the stamp of the stored set the world server sent back to this game as that
   set's writer because it keeps listed people away (personrec.h kRecToWriter; 0 none). kRecTakeNewer: written after this copy's own;
   kRecTakeKept: not newer, but it is the world server's stored copy of this game's own latest write, which lists people this game's own
   file lacks - the server always wins, and its file replaces the local one whole (no person twice); kRecTakeNone: this copy's own stands.
   T-1587 fold 4 (owner 2091): recSeq / localSeq - the world server's version of the held record and of the record this copy was last
   loaded from or saved over (0 = not known). A held record of another stamp is ordered by the versions when both are known and differ
   (the higher wins, whatever the clocks say - cooppre::SeqOrder's rule); the stamps decide where a version is missing or both are the
   same, and at the very stamp (this copy's own write, or the stored set sent back) as before. */
const int kRecTakeNone = 0, kRecTakeNewer = 1, kRecTakeKept = 2;
inline int WakeRecordTakes(long long recStamp, long long localStamp, long long keptBackStamp, unsigned long long recSeq = 0ULL, unsigned long long localSeq = 0ULL)
{
    if (recStamp != localStamp && recSeq != 0ULL && localSeq != 0ULL && recSeq != localSeq) return recSeq > localSeq ? kRecTakeNewer : kRecTakeNone;
    if (recStamp > localStamp) return kRecTakeNewer;
    return (keptBackStamp > 0 && keptBackStamp == recStamp && recStamp == localStamp) ? kRecTakeKept : kRecTakeNone;
}
/* T-1552h: 1 = a full record arriving with stamp `arriving` is taken over the one held here with stamp `held` (exists 0: none held) - a
   newer one always; one at the very stamp held only when the world server sent it back to this game as its writer (toWriter, the
   stored set of this game's own write with the people it keeps away). */
inline int RecvStampTakes(int exists, long long held, long long arriving, int toWriter)
{
    if (exists == 0 || arriving > held) return 1;
    return (toWriter != 0 && arriving == held) ? 1 : 0;
}
/* T-1552h review CHECK (T3407): A CONTEXT PLATOON TAKES THE STORED SET OF ITS OWN WRITE. In T3407 A's squad (Dust Bandits_8, 12 people)
   was a context platoon at its wake (log-A :4907 made as one, :21754 the sweep's take-back of its 3), and the load hook and the wake road
   asked the context refusal (ContextRecordApply) before the take answer was used, so the 12 sent back would still be turned away and the
   wake build 3. When the answer is kRecTakeKept and the record's writer is this game, the record is this game's own write as the world
   server stored it, not another game's people arriving by SPAWN: it is applied (the server always wins). Every other answer is refused
   in a context platoon, as before. take: WakeRecordTakes' answer; writerIsThisGame: the record's writer slot is this game's. */
inline int ContextRecordApplyTake(int isContext, int take, int writerIsThisGame)
{
    if (isContext != 0 && take == kRecTakeKept && writerIsThisGame != 0) return kCtxRecApply;
    return ContextRecordApply(isContext);
}

}   /* namespace coopsquad */

#endif

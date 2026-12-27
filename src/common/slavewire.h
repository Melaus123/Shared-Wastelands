/* src/common/slavewire.h - slave1 (T337/T341, Confirmed: a slave owned by game A read SlaveStateEnum 1 on A all run while
 * B's copy switched to 2 ESCAPING on its own). MSG_SLAVE (52, reliable) carries the owner's slave state for one character -
 * after every SPAWN the owner sends, and when the owner's engine changes it (StateBroadcastData::setSlaveState 0x5A3EB0 and
 * the direct writes in StateBroadcastData::periodicUpdate 0x5A44C0) - and the other game sets it on its copy.
 *
 *   uid u32 | state u8 (SlaveStateEnum: 0 NOT_SLAVE, 1 IS_SLAVE, 2 ESCAPING_SLAVE, 3 EX_SLAVE; bit 0x80: the owner is a SQUAD and
 *   ownerUid names its leader) | ownerUid u32
 *
 * P11 (protocol 101): ownerUid = the replicated uid of the character the slave-owner hand (Character +0x328) names;
 * 0 = none, kSlaveOwnerUnknown = an owner that is not a replicated character (the receiver leaves its copy's hand alone).
 *
 * Pure: no engine memory, no Windows; the offline suite hits the same bytes. C++03 (VS2010 v100).
 */
#pragma once

#include <cstring>
#include <string>
#include <vector>

namespace coopslave {

const int    kSlaveStateMax = 3;   /* EX_SLAVE */
const int    kSlaveOwnerSquadBit = 0x80;   /* in the state byte: the slave-owner hand names a squad (a caged slave's owner) */
const size_t kSlaveWireSize = 9;   /* P11 (protocol 101): + u32 ownerUid */
const unsigned int kSlaveOwnerUnknown = 0xFFFFFFFFu;

const int kSlaveDecodeOk       = 0;
const int kSlaveDecodeTooShort = 1;
const int kSlaveDecodeBadState = 2;   /* state byte above kSlaveStateMax */

/* false (nothing appended) for a state outside 0..kSlaveStateMax. */
inline bool EncodeSlave(std::vector<char>* b, unsigned int uid, int state, unsigned int ownerUid, bool ownerSquad = false)
{
    if (b == 0 || state < 0 || state > kSlaveStateMax) return false;
    const size_t at = b->size();
    b->resize(at + kSlaveWireSize);
    char* p = &(*b)[at];
    std::memcpy(p, &uid, 4);
    p[4] = (char)(unsigned char)(state | (ownerSquad ? kSlaveOwnerSquadBit : 0));
    std::memcpy(p + 5, &ownerUid, 4);
    return true;
}

/* Nothing is written on a refusal. */
inline int DecodeSlave(const char* p, size_t size, unsigned int* uid, int* state, unsigned int* ownerUid, bool* ownerSquad = 0)
{
    if (p == 0 || uid == 0 || state == 0 || ownerUid == 0 || size < kSlaveWireSize) return kSlaveDecodeTooShort;
    const int s = (int)(unsigned char)p[4] & ~kSlaveOwnerSquadBit;
    if (s > kSlaveStateMax) return kSlaveDecodeBadState;
    std::memcpy(uid, p, 4);
    *state = s;
    if (ownerSquad != 0) *ownerSquad = ((int)(unsigned char)p[4] & kSlaveOwnerSquadBit) != 0;
    std::memcpy(ownerUid, p + 5, 4);
    return kSlaveDecodeOk;
}

/* ---- a slave-state change made on a COPY reaches the character's owner (MSG_PRISON kind kPrisonSlaveAsk) ----
   The copy's engine still never changes the copy itself (slave1's refusal stands); the change is ASKED of the owner, who makes it
   on its own character through the engine's setter, and its MSG_SLAVE then brings every copy to it. Only the game that runs the
   character's area asks: there the guards and the slave owner's people are run, so its engine's judgement of a freeing (1 -> 3,
   1 -> 0, 2 -> 0) and of an ex-slave's end (3 -> 0) is the area's own; a game whose copy only mirrors another game's area asks
   nothing.
   T-1225 (run T2019, Confirmed): ESCAPING is never asked here, nor taken by the owner from this road. The engine judges 'escaping'
   from the slave owner's presence and distance, and a copy's engine can lack the owner (its copy not yet made after a load, put
   away, or an NPC of the owner's game that no game shares - T2019's 'Slaver Guard' uid 0): A's copy went 1 -> 2 with the owner
   hand naming nobody, B applied it with its owner 7 units away, and the town's guards chased the group.
   T-1225 (design C): an escape's end (2 -> 3) is not asked either. StateBroadcastData::periodicUpdate 0x5A44C0 makes it 12 game-clock
   units after the escape's own stamp (+8), and only the slave's own game made that escape and holds its stamp (Read,
   decomp_5a44c0.txt); its engine makes 2 -> 3 itself (SlaveOwnEscapeRefused never holds it) and MSG_SLAVE carries it.
   Making someone a slave is never asked here - neither 0 -> anything nor anything -> IS_SLAVE (re-enslaving an escaping or freed
   character): the engine sets IS_SLAVE inside a slaver's processing (task 182 body 0x35A9C0, its setSlaveState call), which is the
   capture road's (P11 MSG_CAPTURE), with its checks. */
const int kAskSend      = 0;   /* sender: ask the owner */
const int kAskNotCopy   = 1;   /* this game's own character: the setter ran, slave1 sends MSG_SLAVE */
const int kAskBad       = 2;   /* a state outside 0..kSlaveStateMax */
const int kAskSame      = 3;   /* no change */
const int kAskBail      = 4;   /* inside the bail confirm: its own release message carries the change (prisonwire.h "@bail") */
const int kAskEnslave   = 5;   /* from NOT_SLAVE or to IS_SLAVE: the capture road's */
const int kAskNoMap     = 6;   /* who runs the area is not known (no fresh area map, or no slot of this game) */
const int kAskNotRunner = 7;   /* another game runs the character's area */
const int kAskEscaping  = 8;   /* T-1225: to ESCAPING - never asked (the owner would refuse it: kAskOwnerEscaping) */
const int kAskEscapeEnd = 9;   /* T-1225 design C: ESCAPING -> EX_SLAVE - never asked (the owner would refuse it: kAskOwnerEscapeEnd) */
inline int SlaveAskSenderDecide(bool copy, bool inBail, int cur, int want, int runnerSlot, int mySlot)
{
    if (!copy) return kAskNotCopy;
    if (cur < 0 || cur > kSlaveStateMax || want < 0 || want > kSlaveStateMax) return kAskBad;
    if (cur == want) return kAskSame;
    if (inBail) return kAskBail;
    if (cur == 0 || want == 1) return kAskEnslave;
    if (want == 2) return kAskEscaping;
    if (cur == 2 && want == 3) return kAskEscapeEnd;
    if (runnerSlot < 0 || mySlot < 0) return kAskNoMap;
    if (runnerSlot != mySlot) return kAskNotRunner;
    return kAskSend;
}

/* The engine repeats a refused change every few frames: one ask per copy per wanted state, again only after kSlaveAskResendMs
   (the owner may have refused a stale one; the engine still wanting it is asked once more). */
const unsigned int kSlaveAskResendMs = 3000;
inline bool SlaveAskDue(bool askedBefore, int askedWant, unsigned int msSinceAsk, int want)
{
    return !askedBefore || askedWant != want || msSinceAsk >= kSlaveAskResendMs;
}

/* The owner, one ask about its own character: applied only when the character is ours, its state now is the one the copy had
   (an ask made on a copy that had not yet heard the owner's last change is stale), it is not an enslavement, it is not ESCAPING,
   and the asking game is the one that runs the character's area as this game's area map says (-1 unknown: refused).
   T-1225 (run T2019, Confirmed): ESCAPING (2) is never taken from this road - only the slave's own engine marks its slave
   escaping. The engine judges 'escaping' from the slave owner's presence and distance, and a copy's engine can lack the owner
   (its copy not yet made after a load, put away, or an NPC of the owner's game that no game shares - T2019's 'Slaver Guard'
   uid 0): A's copy went 1 -> 2 with the owner hand naming nobody, B applied it with its owner 7 units away, and the town's
   guards chased the group. Senders since T-1225 do not ask it (kAskEscaping); this refusal is for older peers.
   T-1225 (design C): nor an escape's end (2 -> 3): this game's own engine made the escape and ends it on its own clock
   (kAskEscapeEnd; this refusal, kAskOwnerEscapeEnd, is for older peers). Still taken from the runner: EX_SLAVE from IS_SLAVE
   (a freeing) and NOT_SLAVE (a freeing, an ex-slave's end). */
const int kAskApply          = 0;
const int kAskNotOwner       = 1;
const int kAskOwnerBad       = 2;   /* a state outside 0..kSlaveStateMax, or this game's read failed (cur < 0) */
const int kAskAlready        = 3;   /* ours is already the wanted state */
const int kAskStale          = 4;   /* ours is not the state the copy had */
const int kAskOwnerEnslave   = 5;   /* from NOT_SLAVE or to IS_SLAVE: not taken from this road */
const int kAskHolderUnknown  = 6;   /* this game does not know who runs the area, or the sender's slot */
const int kAskSenderNotHolder = 7;  /* the sender does not run the area */
const int kAskOwnerEscaping  = 8;   /* T-1225: to ESCAPING - only this game's own engine decides it */
const int kAskOwnerEscapeEnd = 9;   /* T-1225 design C: ESCAPING -> EX_SLAVE - only this game's own engine decides it */
const int kAskCodeCount      = 10;  /* counter arrays: sender and owner codes are below this */
inline int SlaveAskOwnerDecide(bool mine, int cur, int from, int want, int holderSlot, int senderSlot)
{
    if (!mine) return kAskNotOwner;
    if (cur < 0 || cur > kSlaveStateMax || from < 0 || from > kSlaveStateMax || want < 0 || want > kSlaveStateMax || from == want)
        return kAskOwnerBad;
    if (cur == want) return kAskAlready;
    if (cur != from) return kAskStale;
    if (from == 0 || want == 1) return kAskOwnerEnslave;
    if (want == 2) return kAskOwnerEscaping;
    if (from == 2 && want == 3) return kAskOwnerEscapeEnd;
    if (holderSlot < 0 || senderSlot < 0) return kAskHolderUnknown;
    if (holderSlot != senderSlot) return kAskSenderNotHolder;
    return kAskApply;
}
/* This game is KNOWN to run the area of one of OUR characters: a fresh area map names this game's slot. Every other answer -
   another game's slot, -1 (no map, a map older than 5 s, a row naming nobody, off the grid; zones.cpp AreaHolderSlotAgeTS) and
   coopdrop::kAreaFrozen -2 (the holder is a player not in the world) - is not, and so is an unknown slot of this game. */
inline bool SlaveAreaKnownHere(int runnerSlot, int mySlot)
{
    return runnerSlot >= 0 && mySlot >= 0 && runnerSlot == mySlot;
}
/* The slave-owner hand (Character +0x328, its type at +0x330) and the two engine lookups the escape routines make from it.
   Hand types (Read): 1 a character, 0x22 (34) a squad, 0x5b (91) the one other type both routines resolve, 11 the empty hand. */
const int kSlaveHandChar  = 1;
const int kSlaveHandSquad = 0x22;
const int kSlaveHandOther = 0x5b;
const int kSlaveHandNone  = 11;
/* ownerHere answers */
const int kOwnerHere        = 1;    /* the engine resolves the owner (or its squad) on this game */
const int kOwnerEmpty       = 0;    /* the empty hand */
const int kOwnerNotHere     = -1;   /* the lookups ran and found nobody, or a hand type neither routine resolves */
const int kOwnerUnreadable  = -2;   /* the hand's type could not be read */
const int kOwnerLookupFault = -3;   /* a type the engine resolves, but this game's lookup could not run (no address, or it faulted) */
/* What each routine resolves (Read, 1.0.65): hand::getCharacter 0x7974F0 (decomp_7974f0.txt) resolves type 1 by the object
   lookups and type 0x5b by the same singleton call 0x5A44C0 makes for it (0x790A60, decomp_790a60.txt), every other type to
   nobody. StateBroadcastData::periodicUpdate 0x5A44C0 resolves types 1 and 0x5b to a character (its type-1 fallback 0x796080
   where getCharacter has 0x7CC8A0) and calls the setter only when that character stands too far, or when it resolved nobody and
   0x4FDC50 does not know the hand either (the empty hand never). AI::updateStateBroadcast 0x5A4050 resolves the owner's SQUAD
   (hand::asActiveSquad 0x791D20, types 1 and 0x22 only) and calls the setter when no squad resolves for 45 s, and when one
   resolves but is down or its owner gone (decomp_5a4050.txt:83-158). So the owner is here when getCharacter resolves (types 1,
   0x5b) or asActiveSquad does (types 1, 0x22): with either, the change is the engine's own judgement from an owner standing on
   this game. charRes / squadRes: 1 found, 0 none, -1 the lookup could not run. handType -1: unreadable. */
inline int SlaveOwnerHereOf(int handType, int charRes, int squadRes)
{
    if (handType < 0) return kOwnerUnreadable;
    if (handType == kSlaveHandNone) return kOwnerEmpty;
    const bool byChar = handType == kSlaveHandChar || handType == kSlaveHandOther;
    const bool bySquad = handType == kSlaveHandChar || handType == kSlaveHandSquad;
    if ((byChar && charRes == 1) || (bySquad && squadRes == 1)) return kOwnerHere;
    if ((byChar && charRes < 0) || (bySquad && squadRes < 0)) return kOwnerLookupFault;
    return kOwnerNotHere;
}
/* T-1225 (design C): the slave's own game decides its slave state wherever it stands. Its engine's own changes - 1 -> 2,
   2 -> 3 and 3 -> 0 (StateBroadcastData::periodicUpdate 0x5A44C0) and 1 -> 2 (AI::updateStateBroadcast 0x5A4050) - are made
   and sent by MSG_SLAVE as when no other game runs the area. Two engines cannot undo each other: the area's game asks only
   1 -> 3, 1 -> 0, 2 -> 0 and 3 -> 0 (never to ESCAPING, never 2 -> 3, never to IS_SLAVE), and the engine never goes 3 -> 2 or
   0 -> 2 (Read, decomp_5a44c0.txt / decomp_5a4050.txt).
   One change is refused: 1 -> 2 while this game is not KNOWN to run the area (another game runs it, or the area map is unknown,
   stale or frozen - the other player's loading screen, a map gap, a reload before the first map) and the slave-owner hand does
   not resolve to its owner on this game by the engine's own lookups (SlaveOwnerHereOf; no uid: an NPC slaver that no game
   shares but that stands on this game resolves, and its slave's real escape goes through). Refused for kOwnerEmpty,
   kOwnerNotHere and kOwnerUnreadable; never for kOwnerLookupFault (a type the engine resolves: the engine's judgement stands).
   Both routines reach it through the setter 0x5A3EB0. 0x5A44C0 goes 1 -> 2 at once when the owner record names no known
   character and 0x5A4050 after no owner squad resolved for 45 s, so on a game that lacks the owner (another game's NPC that no
   game shares, a copy not yet made or put away) they mark a slave escaping whose owner stands beside it in the area's game, and
   the town's guards chase the group. The empty hand is refused too: the capture road leaves it empty when the slaver's copy is
   not on this game (items.cpp g_capOwnerNoSlaver), and 0x5A44C0 then goes 1 -> 2 at once - the same missing owner. Once the
   owner is known, or the map names this game, the engine's next 1 -> 2 goes through (both routines repeat it: 0x5A44C0 every
   periodic update, 0x5A4050 every frame). The cost: while the map is unknown, a real escape from an owner that is truly gone
   waits for the map.
   T-1565: the empty hand is refused only when the capture road noted that IT left this character's owner empty (modGap:
   items.cpp CapGapNote at g_capOwnerNoSlaver, forgotten once the hand names somebody or the slave is freed). An empty hand the
   game itself made - 'The Slaves' start characters have no owner (decomp_62a780.txt:392-399, Read) - lets the engine's own
   1 -> 2 stand, as single player (0x5A44C0 marks such a slave escaping at once, decomp_5a44c0.txt:98-114 - Read; T3540,
   log-B.start.txt:2472 / :3151 - Confirmed on the plain game). kOwnerNotHere and kOwnerUnreadable: as before.
   Known remaining case (Inferred, not folded): a copy of the owner counts as present even when it is stale, downed or alone on
   this game, so its engine can still judge a false escape by distance or by a downed squad; the area's game is not asked. */
inline bool SlaveOwnEscapeRefused(int cur, int want, bool areaKnownHere, int ownerHere, bool modGap)
{
    return cur == 1 && want == 2 && !areaKnownHere
        && ((ownerHere == kOwnerEmpty && modGap) || ownerHere == kOwnerNotHere || ownerHere == kOwnerUnreadable);
}
/* The decision detour_setSlaveState makes on one of OUR characters, from the facts it reads at the moment of the change. */
inline bool SlaveOwnEscapeDecide(int cur, int want, int runnerSlot, int mySlot, int handType, int charRes, int squadRes, bool modGap,
                                 int* ownerHereOut)
{
    const int ownerHere = SlaveOwnerHereOf(handType, charRes, squadRes);
    if (ownerHereOut != 0) *ownerHereOut = ownerHere;
    return SlaveOwnEscapeRefused(cur, want, SlaveAreaKnownHere(runnerSlot, mySlot), ownerHere, modGap);
}

/* ---- a slave-OWNER change made on a COPY (changeSlaveOwner 0x32E3F0, items.cpp detour_capOwner) ----
   One road per call. The mod's own apply pass (CapApplyRequest, CaptureApplyOwnerToCopy, the owner ask's apply) runs; a character no
   game replicates is the engine's own business; our own character's change runs and MSG_SLAVE carries it; a copy inside a slaver's
   processing is refused and the capture request (MSG_CAPTURE kCapFlagOwner) carries it; a copy outside one is refused too - the
   copy keeps its owner until the owner's MSG_SLAVE says otherwise - and the change is asked of the owner (MSG_PRISON kPrisonOwnerAsk)
   when this game runs the copy's area, as for a slave-state change: there the people who made the change (a slaver's hand-over of
   its slaves, FUN_140680560) are this game's, and the owner's engine never sees it. */
const int kOwnRoadApply   = 0;   /* the mod's own apply pass: run */
const int kOwnRoadNoUid   = 1;   /* no game replicates the character: run */
const int kOwnRoadOwn     = 2;   /* our own character: run, MSG_SLAVE carries it */
const int kOwnRoadCapture = 3;   /* a copy inside a slaver's processing: refused, the capture request carries it */
const int kOwnRoadAsk     = 4;   /* a copy outside a slaver's processing: refused, noted for the owner ask */
inline int OwnerChangeRoad(bool applyThread, unsigned int uid, bool mine, bool inCapture)
{
    if (applyThread) return kOwnRoadApply;
    if (uid == 0) return kOwnRoadNoUid;
    if (mine) return kOwnRoadOwn;
    if (inCapture) return kOwnRoadCapture;
    return kOwnRoadAsk;
}

const unsigned int kOwnerUidUnknown = 0xFFFFFFFFu;   /* an owner that is not a replicated character (cooprison::kOwnerAskUnknown) */
/* ---- THE OWNER'S NAME: the uid one slave-owner hand is sent, saved and compared as ----
   handType -1 unreadable. charUid: the uid of the character the hand names (0 none here, or no uid). leaderUid: for a squad hand, the uid
   of the person that squad's ownership falls to (squadwriter.h SquadOwnerChoice; 0 when the squad sleeps, has nobody, or he has no uid).
   setPrisonMode 0x3305C0 makes the cage building's resident squad the owner, and the engine turns that squad into its leader only out of
   the cage (0x5A4050 returns at once for +0x2F8 == 2 - Read), so the leader is named here. */
inline unsigned int SlaveOwnerUidOf(int handType, unsigned int charUid, unsigned int leaderUid)
{
    if (handType < 0) return kOwnerUidUnknown;
    if (handType == kSlaveHandNone) return 0;
    const unsigned int u = (handType == kSlaveHandSquad) ? leaderUid : charUid;
    return u != 0 ? u : kOwnerUidUnknown;
}
/* What a slave's own game says of him: an empty hand on a slave whose owner another game told this one is not 'nobody' - the owner is only
   not known here (a taken-over copy that never got him). */
inline unsigned int SlaveOwnerSaidOf(unsigned int handOwner, bool toldOwned)
{
    return (handOwner == 0 && toldOwned) ? kOwnerUidUnknown : handOwner;
}
/* A copy told its owner's uid. handOwner: the uid the copy's own hand is named by; squadHand: the hand names a squad; toldInSquad: the told
   owner is a member of that very squad here. The squad stands then: it is the same owner, and each game's own pick of its leader may differ
   for a while. toldSquadHere: the sender's hand names a squad (kSlaveOwnerSquadBit) and the told person's squad stands here with a hand of
   its own - the copy's hand names that squad too. A PERSON as the owner is judged by his distance (0x5A44C0: past about 3,535 units the
   slave is escaping, in a cage too), a squad never while the game knows it. */
const int kCopyOwnerNothing = 0;   /* the owner is not known to the sender: the copy's hand is left alone */
const int kCopyOwnerStands  = 1;   /* already so */
const int kCopyOwnerSet     = 2;   /* the told person is set */
const int kCopyOwnerSetSquad = 3;  /* the told person's squad is set */
inline int CopyOwnerDecide(unsigned int handOwner, unsigned int told, bool squadHand, bool toldInSquad, bool toldSquadHere)
{
    if (told == kOwnerUidUnknown) return kCopyOwnerNothing;
    if (squadHand && toldInSquad) return kCopyOwnerStands;
    if (told != 0 && toldSquadHere) return kCopyOwnerSetSquad;
    if (handOwner == told) return kCopyOwnerStands;
    return kCopyOwnerSet;
}
/* OUR slave, taken over with an owner this game was told of and never got (told; the hand empty): the engine's automatic 1 -> 2
   (0x5A44C0 marks an empty hand's slave escaping at once) is held while he is in a cage. In single player his owner is the cage's squad:
   0x5A4050 leaves a caged slave alone, and 0x5A44C0 marks him escaping only once the game no longer knows that squad (0x4FDC50). Each held
   ask is judged (UntoldHoldKept); when it ends, `told` is forgotten and the engine's next ask goes through. Out of the cage, or for any
   other caller (a walk-out, a rescue, a dialogue), the engine decides. */
inline bool UntoldEscapeHeld(int cur, int want, int handType, bool toldOwned, bool caged, bool automatic)
{
    return cur == 1 && want == 2 && handType == kSlaveHandNone && toldOwned && caged && automatic;
}
/* that hold ends only when the told owner is gone (decision 2022: his owner dead or its squad deleted, he goes free). Not found yet - his
   record has not arrived or could not be read, nobody here can name him - is not gone: held, and looked up again at the engine's next ask. */
const int kToldOwnerNotFound = -1;
const int kToldOwnerLives    = 0;
const int kToldOwnerGone     = 1;
inline bool UntoldHoldKept(int ownerGone) { return ownerGone != kToldOwnerGone; }
/* an owner set on OUR slave (items.cpp SlaveRestoreOwnerOwn). asSquad: the owner is the squad itself; squadHere: it stands here with a hand
   of its own. Its leader is not set in its place (a person is judged by his distance): nothing is set and the squad stays owed. */
const int kOwnerSetNo   = 0;
const int kOwnerSetDone = 1;
const int kOwnerSetOwed = 2;
inline int OwnerSetHow(bool asSquad, bool squadHere) { return (asSquad && !squadHere) ? kOwnerSetOwed : kOwnerSetDone; }
/* OUR caged slave told that a squad owns him: still owed that squad while his hand names nobody or only the person it was told by */
inline bool ToldSquadOwed(bool toldSquad, unsigned int toldOwner, unsigned int handOwner, bool handSquad, bool caged)
{
    return toldSquad && caged && !handSquad && (handOwner == 0 || (handOwner == toldOwner && toldOwner != kOwnerUidUnknown));
}

/* The sender, one refused change on a copy (main thread, from the note the detour left): asked only when the copy is still here and
   still a copy, the change names a character the owner can find (or nobody), the old owner can be recognised on the owner's game
   (its uid, or its squad's world id), this game is KNOWN to run the copy's area (a fresh area map naming this game's slot), and the
   captive's own game is connected. */
const int kOaSend        = 0;
const int kOaGone        = 1;   /* the copy is not on this game any more */
const int kOaNotCopy     = 2;   /* this game owns the character now (the copy was taken over): nothing to ask */
const int kOaNewUnknown  = 3;   /* the new owner is a character no game replicates (or the captive itself) */
const int kOaSame        = 4;   /* the old and the new owner are the same */
const int kOaOldUnknown  = 5;   /* the old owner is neither a replicated character nor in a squad whose id could be read */
const int kOaNoMap       = 6;   /* who runs the area is not known (no fresh area map, or no slot of this game) */
const int kOaNotRunner   = 7;   /* another game runs the copy's area: its own engine makes its own changes */
const int kOaNotLinked   = 8;   /* the captive's own game is not connected */
const int kOaSendFailed  = 9;   /* the send was refused (counted at the call site) */
const int kOaSenderCodes = 10;
inline int OwnerAskSenderDecide(bool copyHere, bool copy, unsigned int uid, unsigned int oldOwner, bool oldSquadKnown, unsigned int newOwner,
                                int runnerSlot, int mySlot, bool linked)
{
    if (!copyHere) return kOaGone;
    if (!copy) return kOaNotCopy;
    if (newOwner == kOwnerUidUnknown || newOwner == uid) return kOaNewUnknown;
    if (oldOwner == newOwner) return kOaSame;
    if (oldOwner == kOwnerUidUnknown && !oldSquadKnown) return kOaOldUnknown;
    if (runnerSlot < 0 || mySlot < 0) return kOaNoMap;
    if (runnerSlot != mySlot) return kOaNotRunner;
    if (!linked) return kOaNotLinked;
    return kOaSend;
}
/* T-1557 review F3 / F4: decided at the change, BEFORE the copy refuses it (items.cpp detour_capOwner through spawn.cpp
   SlaveOwnerAskAtChange), from the same facts the sender reads. The copy refuses only when an ask will go from this game (kOaSend),
   or when another game is known to run the area (kOaNotRunner: that game's engine makes the change and asks). Every other answer - a
   new owner the owner cannot name, no change, an old owner that cannot be recognised, no area map, the captive's own game not
   connected - lets the change run on the copy as before (counted by reason): refused there, it would happen on no game. linkKnown:
   the captive's game's link is read on the main thread only; a change made off it is taken as linked here and the drain decides
   the link again (a kOaNotLinked there is counted). */
inline int OwnerAskAtChangeDecide(unsigned int uid, unsigned int oldOwner, bool oldSquadKnown, unsigned int newOwner, int runnerSlot, int mySlot,
                                  bool linkKnown, bool linked)
{
    return OwnerAskSenderDecide(true, true, uid, oldOwner, oldSquadKnown, newOwner, runnerSlot, mySlot, !linkKnown || linked);
}
inline bool OwnerAskAtChangeRefuses(int d) { return d == kOaSend || d == kOaNotRunner; }
/* T-1557 review F5: the notes the detour leaves for the drain (spawn.cpp g_ownerAskNote, one row per captive, drained once per slave
   tick) hold every captive of one slaver's hand-over; a change whose note cannot be kept is let run on the copy (counted), never
   refused unasked. */
const int kOwnerAskNoteCap = 256;

/* The owner's stale check: the ask was made from the owner the copy had. Two games can name two different people of one squad as
   the owner (T3336: A's copy named 4194546, B's own character 4194556, both of the caravan's squad), so the old owner is matched by
   its squad's RECORD id - the id every game shares (review F2: a copy squad's engine id is this game's own, its record id the
   owner's; handoff.cpp SquadRecordIdOf); the same uid matches too. An ask made when the copy's hand named nobody matches only an owner hand that names
   nobody; an owner named on the copy never matches nobody here. */
inline bool OwnerAskFresh(unsigned int curOwner, const std::string& curSquad, unsigned int oldOwner, const std::string& oldSquad)
{
    if (oldOwner == 0) return curOwner == 0;
    if (curOwner == 0) return false;
    if (oldOwner != kOwnerUidUnknown && curOwner == oldOwner) return true;
    return !oldSquad.empty() && curSquad == oldSquad;
}
/* The owner, one ask about its own character (at the safe point, and again when a waited-for owner's body is made): applied only
   when the character is ours and alive, not already owned by the new owner, still owned by the old owner (OwnerAskFresh), the asking
   game is known here to run the captive's area (review R1: as SlaveAskOwnerDecide), and the new owner is a character on this game (a
   copy is fine) or nobody. A new owner not here yet waits for its body (kOoPending). */
const int kOoApply       = 0;
const int kOoNotOurs     = 1;
const int kOoGone        = 2;   /* not on this game, or dead */
const int kOoAlready     = 3;   /* ours is already owned by the new owner */
const int kOoStale       = 4;   /* ours is not owned by the old owner (by squad or uid) */
const int kOoPending     = 5;   /* the new owner has no body on this game yet: kept until its SPAWN */
const int kOoApplyFailed = 6;   /* the engine's call could not be made (counted at the call site) */
const int kOoPendingFull = 7;   /* the waiting list is full: refused (counted at the call site) */
const int kOoHolderUnknown = 8;   /* review R1: who runs the captive's area is not known here (as SlaveAskOwnerDecide's kAskHolderUnknown) */
const int kOoNotHolder   = 9;   /* review R1: the asking game does not run the captive's area (as kAskSenderNotHolder) */
const int kOoOwnerCodes  = 10;
inline int OwnerAskOwnDecide(bool mine, bool alive, unsigned int curOwner, const std::string& curSquad, unsigned int oldOwner,
                             const std::string& oldSquad, unsigned int newOwner, bool newHere, int holderSlot, int senderSlot)
{
    if (!mine) return kOoNotOurs;
    if (!alive) return kOoGone;
    if (newOwner != kOwnerUidUnknown && curOwner == newOwner) return kOoAlready;
    if (!OwnerAskFresh(curOwner, curSquad, oldOwner, oldSquad)) return kOoStale;
    if (holderSlot < 0 || senderSlot < 0) return kOoHolderUnknown;
    if (holderSlot != senderSlot) return kOoNotHolder;
    if (newOwner != 0 && !newHere) return kOoPending;
    return kOoApply;
}
/* The waiting list (asks whose new owner has no body here yet): bounded; one row per captive, the latest ask replacing its row.
   1 replace the captive's row, 2 add a row, 0 full (the ask is refused, counted and logged). Emptied at world teardown. */
const int kOwnerAskPendingCap = 32;
inline int OwnerAskPendingPlace(bool captiveHasRow, int used, int cap)
{
    if (captiveHasRow) return 1;
    return (used < cap) ? 2 : 0;
}
inline const char* OwnerAskWhy(int d, bool owner)
{
    if (owner)
        switch (d)
        {
        case kOoApply: return "applied"; case kOoNotOurs: return "refused: not ours"; case kOoGone: return "refused: not here or dead";
        case kOoAlready: return "already so"; case kOoStale: return "stale (ours is not owned by the old owner's squad)";
        case kOoPending: return "pending (the new owner has no body here yet)"; case kOoApplyFailed: return "refused: the engine's call failed";
        case kOoPendingFull: return "refused: the waiting list is full";
        case kOoHolderUnknown: return "refused: who runs the captive's area is not known here";
        case kOoNotHolder: return "refused: the asking game does not run the captive's area";
        default: return "?";
        }
    switch (d)
    {
    case kOaSend: return "sent"; case kOaGone: return "not sent: the copy is gone"; case kOaNotCopy: return "not sent: own character";
    case kOaNewUnknown: return "not sent: the new owner is not a replicated character"; case kOaSame: return "not sent: no change";
    case kOaOldUnknown: return "not sent: the old owner cannot be recognised (no uid, no squad id)";
    case kOaNoMap: return "not sent: who runs the area is not known"; case kOaNotRunner: return "not sent: another game runs the area";
    case kOaNotLinked: return "not linked: the captive's own game is not connected"; case kOaSendFailed: return "not sent: the send was refused";
    default: return "?";
    }
}

inline const char* SlaveAskWhy(int d, bool owner)
{
    if (owner)
        switch (d)
        {
        case kAskApply: return "applied"; case kAskNotOwner: return "not ours"; case kAskOwnerBad: return "bad state or unreadable";
        case kAskAlready: return "already so"; case kAskStale: return "stale (ours is not the copy's state)";
        case kAskOwnerEnslave: return "an enslavement (the capture road's)"; case kAskHolderUnknown: return "who runs the area is not known";
        case kAskSenderNotHolder: return "the sender does not run the area";
        case kAskOwnerEscaping: return "escaping is decided by this game's own engine only (the asker's engine judged it on its copy)";
        case kAskOwnerEscapeEnd: return "an escape's end is decided by this game's own engine only (it made the escape and keeps its clock)";
        default: return "?";
        }
    switch (d)
    {
    case kAskSend: return "asked"; case kAskNotCopy: return "own character"; case kAskBad: return "bad state";
    case kAskSame: return "no change"; case kAskBail: return "inside the bail"; case kAskEnslave: return "an enslavement (the capture road's)";
    case kAskNoMap: return "who runs the area is not known"; case kAskNotRunner: return "another game runs the area";
    case kAskEscaping: return "escaping is decided by the slave's own game only (this engine judged it on its copy)";
    case kAskEscapeEnd: return "an escape's end is decided by the slave's own game only (its engine made the escape and keeps its clock)";
    default: return "?";
    }
}

} // namespace coopslave

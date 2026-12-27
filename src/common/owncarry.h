/* src/common/owncarry.h - T-1265 (owner 1246 a, 512): MAY ANOTHER GAME'S CARRIER PICK UP THIS GAME'S OWN CHARACTER HERE?
 *
 * Another game's carrier (its copy here) picks up a character THIS game drives. The engine's own carry needs no helpless body: the
 * right-click menu offers carry (LIFT_PERSON_PLAYER_ORDER 225) on an awake character of one's own faction, and the mod's teammate
 * menu keeps that order on an awake teammate's character (owner 1246 a: "teammates pick up shall remain"; owner 512: teammates as if
 * one person owned both sets). So the body's own game takes the carry when:
 *   - the body is helpless here (lying, limp, unconscious or about to be), in nothing (the arrest1 rule, OwnBodyMayBeCarried) or in
 *     a bed: any carrier;
 *   - the body is awake here, standing or asleep in a bed, and the carrier is a PLAYER character of a slot that shares this game's
 *     team (the team table, never a stand-in alone): that player's carry of its teammate's awake character;
 *   - (fold 1, review LOW) the body is awake here, standing or asleep in a bed, and the carrier is a copy (another game drives it) in
 *     THIS game's own faction - a member of this game's own squad another game runs (a save-born body adopted in place as another
 *     game's copy, spawn.cpp AdoptExistingTwin, e.g. a squad handed over): in single player any squad member may carry another.
 *     An NPC of any other faction never carries an awake own character.
 *   - the body is in a CAGE here (a pole is the same state 2) and the carrier is ANY player's character: what the
 *     engine's menu asks before it offers Pick Up there (decomp_7a6b76.txt:438-480) - the cage is the carrier's own side's, locked or
 *     not, or its lock is open or it has none. The menu asks nothing about the prisoner: awake or helpless, of any faction, a player's
 *     character too. An NPC carrier never takes a prisoner out by its game's word (a second guard's lift must not end an arrest).
 * Every other case is refused, with its reason: in a shut cage of another side, inSomething unreadable, awake (the carrier is no
 * teammate's player character), or the lying-state unreadable. The engine's menu offers Pick Up on anyone in a bed, awake or not, and its
 * pick-up order (225) and pick-up call ask neither. An accepted body in a BED or CAGE is lifted at the safe point by the engine's whole
 * pick-up (spawn.cpp CarryApplyPass); liftOpen = that road has not been given up for this body (BedOutGivesUp), else it is refused.
 *
 * downed: CopyDowned's answer - 1 helpless (lying 2..4, ragdoll, unconscious or a wake-up clock), 0 standing awake, -1 unreadable.
 * carrier: kCarrier* - what the carrier is (spawn.cpp CarrierKindOf).
 * cage: kCage* - what the menu asks of the cage the body is in (spawn.cpp CageForCarryRead); read only for a body in a cage.
 *
 * Pure: no engine memory, no globals, no Windows; the offline suite drives it. C++03 (VS2010 v100).
 */
#pragma once

namespace owncarry {

const int kOwnCarryAccept             = 0;   /* helpless, in nothing or in a bed: any carrier (arrest1) */
const int kOwnCarryAcceptTeamAwake    = 1;   /* awake, in nothing or in a bed; the carrier is a teammate's player character */
const int kOwnCarryRefuseInSomething  = 2;   /* in a cage here and the carrier is no player's character, or a lift that was given up */
const int kOwnCarryRefuseInsUnread    = 3;   /* inSomething could not be read */
const int kOwnCarryRefuseAwake        = 4;   /* awake; the carrier is neither a teammate's player character nor own-faction copy */
const int kOwnCarryRefuseStateUnread  = 5;   /* the lying-state could not be read */
const int kOwnCarryAcceptOwnFaction   = 6;   /* awake, in nothing or in a bed; the carrier is a copy in this game's own faction */
const int kOwnCarryAcceptCage         = 7;   /* in a cage that is open or the carrier's side's; the carrier is a player's character */
const int kOwnCarryRefuseCageShut     = 8;   /* in a cage shut here that is not the carrier's side's */
const int kOwnCarryRefuseCageUnread   = 9;   /* the cage, its lock or its faction could not be read */

const int kCarrierOther          = 0;   /* an NPC, this game's own carrier, or unreadable */
const int kCarrierTeamPlayer     = 1;   /* a copy that is a player character of a teammate's slot */
const int kCarrierOwnFactionCopy = 2;   /* a copy (another game drives it) in this game's own faction */
const int kCarrierOtherPlayer    = 3;   /* a copy that is a player character of a slot outside this game's team */
inline bool CarrierIsPlayers(int carrier)
{
    return carrier == kCarrierTeamPlayer || carrier == kCarrierOwnFactionCopy || carrier == kCarrierOtherPlayer;
}

const int kInBed = 1, kInCage = 2;   /* Character inSomething +0x2F8: 0 nothing, 1 a bed, 2 a cage */

/* THE CAGE AS THE MENU SEES IT: the carrier's side's (its faction's, or a teammate's: teammates as if one person owned both sets), else
 * open (unlocked, broken, or no lock at all), else shut. */
const int kCageUnread = -1, kCageShut = 0, kCageOpen = 1, kCageSide = 2;
inline int CageForCarry(bool side, bool hasLock, bool lockOpen)
{
    if (side) return kCageSide;
    return (!hasLock || lockOpen) ? kCageOpen : kCageShut;
}
/* carrierSlot / cageSlot: the player slot whose faction it is, below 0 = no player's; sameTeam: the two slots share a team */
inline bool CageIsCarriersSide(int carrierSlot, int cageSlot, bool sameTeam)
{
    return carrierSlot >= 0 && cageSlot >= 0 && (carrierSlot == cageSlot || sameTeam);
}
/* A lock picked on the carrier's game reaches this game's cage by the cage's record, after the carrier's word that it carries the
 * prisoner: a shut cage is waited on this long (from the first look) before the carry is refused. */
const int kCageShutWaitMs = 5000;
inline bool CageShutWaits(int decision, int msSinceFirstLook)
{
    return decision == kOwnCarryRefuseCageShut && msSinceFirstLook < kCageShutWaitMs;
}

inline int OwnCarryDecide(bool insRead, int inSomething, int downed, int carrier, bool liftOpen, int cage)
{
    if (!insRead) return kOwnCarryRefuseInsUnread;
    if (inSomething == kInCage && liftOpen && CarrierIsPlayers(carrier))
    {
        if (cage == kCageOpen || cage == kCageSide) return kOwnCarryAcceptCage;
        return cage == kCageShut ? kOwnCarryRefuseCageShut : kOwnCarryRefuseCageUnread;
    }
    if (inSomething != 0 && !(inSomething == kInBed && liftOpen)) return kOwnCarryRefuseInSomething;
    if (downed == 1) return kOwnCarryAccept;
    if (downed != 0) return kOwnCarryRefuseStateUnread;
    if (carrier == kCarrierTeamPlayer) return kOwnCarryAcceptTeamAwake;
    if (carrier == kCarrierOwnFactionCopy) return kOwnCarryAcceptOwnFaction;
    return kOwnCarryRefuseAwake;
}

inline bool OwnCarryAccepted(int decision)
{
    return decision == kOwnCarryAccept || decision == kOwnCarryAcceptTeamAwake || decision == kOwnCarryAcceptOwnFaction
        || decision == kOwnCarryAcceptCage;
}

/* THE LIFT OUT OF A BED OR CAGE, its failed tries counted per body. A try fails when the body is not carried right after the engine's
 * pick-up, or when a body lifted moments ago is met in one again (nobody lifts, walks, lays down and lifts again within kBedOutAgainMs).
 * A lift that held longer than that wipes the count. BedOutGivesUp: the carry is broken instead of tried again. */
const int kBedOutAgainMs = 3000;
/* TWO PLAYERS PICK UP THE SAME PERSON OUT OF A BED OR CAGE AT ONCE: the first word to arrive has the person; the other player's word,
 * met while the first carries and within kBedOutAgainMs of the lift, crossed it and is refused. msSinceLift < 0 = no lift out.
 * holderSlot / takerSlot: the player whose game drives each carrier, below 0 = not known. Two characters of ONE player never cross:
 * that player's own game gave the person from the first to the second, so the second takes it over here too. */
inline bool SecondPickerLate(int holder, int taker, int holderSlot, int takerSlot, int msSinceLift)
{
    if (holderSlot >= 0 && holderSlot == takerSlot) return false;
    return CarrierIsPlayers(holder) && CarrierIsPlayers(taker) && msSinceLift >= 0 && msSinceLift < kBedOutAgainMs;
}
/* THE HOLDER IS THIS GAME'S OWN CARRIER, which lets go on no other game's word. When the person is this game's own too, this game's word
 * says who carries it: a player's carrier on another game is told to let go, or both would carry the person, each on its own game.
 * (taker: kCarrier*; handOver: a conversation's hand-over gives the person to the taker.) */
inline bool OwnHolderBreaksTaker(bool bodyMine, bool handOver, int taker)
{
    return bodyMine && !handOver && CarrierIsPlayers(taker);
}

/* THE 'ESCAPED PRISONER' MARK. The engine's lift order sets it on a person a player's character lifts out of a cage of another faction, a
 * real one (its record's "not real" bool is 0). Teammates' cages count as the player's own: no mark. Every game that has the person lifts it
 * out with the pick-up alone, which sets none, and marks its own body or copy by this. The next caging takes the mark off. */
inline bool CageLiftMarks(bool carrierPlayers, bool side, bool notRealFaction)
{
    return carrierPlayers && !side && !notRealFaction;
}
/* THE LIFTING GAME ITSELF runs the engine's order, which compares the factions exactly and so marks at a teammate's cage. Its steps, one
 * after the other on one thread: crime kCrimeEscape recorded on the prisoner against the cage's faction, the mark set, the person picked
 * up. The mark is read at the first step and put back at the third when it was not there before. */
const int kCrimeEscape = 12;
const int kCageLiftStepMs = 1000;   /* the two steps are one call apart; an older note is of a pick-up that never came */
inline bool CageLiftMarkNoted(int crime, bool cageTeammates, int markBefore)   /* markBefore: 1 set, 0 not, -1 unread */
{
    return crime == kCrimeEscape && cageTeammates && markBefore == 0;
}
inline bool CageLiftMarkUndone(bool sameBody, bool sameThread, int msSinceNote)
{
    return sameBody && sameThread && msSinceNote >= 0 && msSinceNote < kCageLiftStepMs;
}
inline int BedOutFailsMet(int fails, bool lifted, int msSinceLift)   /* the body is met in a bed or cage */
{
    if (!lifted) return fails;
    return msSinceLift < kBedOutAgainMs ? fails + 1 : 0;
}
inline int BedOutFailsTried(int fails, bool carried)   /* the engine's pick-up just ran */
{
    return carried ? fails : fails + 1;
}
inline bool BedOutGivesUp(int fails, int tries)
{
    return fails >= tries;
}

}   /* namespace owncarry */

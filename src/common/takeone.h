#ifndef COOP_TAKEONE_H
#define COOP_TAKEONE_H
/* par1 (parity P1): an AI take-one (Inventory::takeOneItemOnly 0x749FF0 - eating, hauling, medic stocking, a builder fetching
   materials) from a storage box. The pure halves of the drain's decision (items.cpp PASS 2f and ItTakeOneConsume) and of the
   requester's answer (ApplyItemConfirm). Header-only, no engine types, so the offline suite runs every branch.

   THE DUPLICATE THIS ENDS. The engine lowers the box stack by one and hands the unit to the task. On a box THIS game writes the
   lowered count is published as before. On a box the OTHER game writes the op 2 was dropped (boxUnpaired): the taker kept its
   unit, the writer's box kept its unit, and the next box check put the unit back on the taker's copy = one unit made twice.

   NOW, on a box the other game writes:
     TRANSFER  the unit landed in our own character's pack in the same drain (hauling, medic stocking): the take is UNDONE here
               (the unit leaves the pack, the stack goes back up by one) and the ordinary cross-game TAKE request asks the
               writer for one unit. The taker keeps a unit only on the writer's confirm; a refusal leaves the unit in the box.
     CONSUME   the unit was used where it was taken (eaten, fed into a build) or went somewhere we cannot name: it cannot be
               taken back; since T-338 our copy of the box stays one short (held, shown at once) until the answer - a refusal or a
               lapse raises it by one again (ItShowSettle; the writer's own take publishes the loss to us) - and the
               same TAKE request of one unit asks the writer to remove it. The confirm places nothing and answers ok, so the
               writer destroys the unit it holds. A refusal leaves the unit in the box and the used one is the booked residual.

   review-par1 fold:
     F1  a TRANSFER whose undo fails (the unit or the stack could not be found) has left the unit in our pack; it goes the
         CONSUME way instead (AfterTransfer), so the writer still removes one unit and the unit is never on both games.
     F2  a unit whose ADD landed on a character this game does not own (a puppet running the task) is not our take: dropped
         as before (boxUnpaired, notOurTaker), nothing sent.
     F3  a CONSUME names the base sid of the stack at the cell; a confirm for any other item is answered 'not placed', so the
         writer puts back what it took, and the used unit is the booked residual, as a refusal.
     F4a an AI TRANSFER is never priced (trade 0), so it never refunds.
     F6  the CONSUME undo is RELATIVE: the stack goes up by one from whatever it holds now (UndoQty). */
namespace cooptake1
{
const int kT1Drop = 0;       /* not this road: a box with no holder, or an unload - the caller's existing counters decide */
const int kT1Publish = 1;    /* a box THIS game writes: the op 2 is published, unchanged */
const int kT1Transfer = 2;   /* the other game's box, the unit is in our own pack: undo + TAKE request, the unit only on confirm */
const int kT1Consume = 3;    /* the other game's box, the unit is used or unnamed: undo the box's loss + TAKE request, place nothing */

/* boxMine: this game writes the box. boxHeldByOther: the other game does. landedInOwnPack: an ADD of the very unit onto one of
   our own characters follows in the same drain. leftAgain: the unit moved on again in that drain (so it is not in the pack). */
inline int Route(int boxMine, int boxHeldByOther, int landedInOwnPack, int leftAgain)
{
    if (boxMine != 0) return kT1Publish;
    if (boxHeldByOther == 0) return kT1Drop;
    if (landedInOwnPack != 0 && leftAgain == 0) return kT1Transfer;
    return kT1Consume;
}

const int kT1CfNothing = 0;    /* refused: nothing changes here (a transfer's unit stays in the box) */
const int kT1CfPlace = 1;      /* a confirmed TRANSFER: the ordinary TAKE placement - the taker gets its unit now */
const int kT1CfAnswerOk = 2;   /* a confirmed CONSUME: nothing is placed; the writer is answered ok and destroys what it holds */
inline int OnConfirm(int ok, int consume)
{
    if (ok == 0) return kT1CfNothing;
    return (consume != 0) ? kT1CfAnswerOk : kT1CfPlace;
}
/* A CONSUME's confirm that arrives after our own 10 s timeout: an ok is still answered ok (the writer holds the unit in escrow
   for our answer); nothing is ever placed. 1 = answer ok. */
inline int LateConsume(int ok) { return (ok != 0) ? 1 : 0; }

/* review-par1 fold F1: what a TRANSFER is once ItCrossTransfer has run. `undone` = it took the unit back out of our pack and
   raised the stack; otherwise the unit is still in our pack and the box one short here, so it is a CONSUME (the writer is asked
   to remove one unit; since T-338 our copy's loss is held until the answer). */
inline int AfterTransfer(int undone) { return (undone != 0) ? kT1Transfer : kT1Consume; }

/* The undo of the box's local loss, RELATIVE (review-par1 fold F6): `live` is the count of the stack the hook lowered, read
   now, and it goes up by one - so two takes from one stack in one drain each give their unit back. A stack of none is not
   this write (-1); the caller books it. */
inline int UndoQty(int live)
{
    if (live < 1) return -1;
    return live + 1;
}

/* t338-consumehold (T-338, owner 108): A CONSUME SHOWS AT ONCE. The engine's take already lowered our copy's stack by one; instead of
   raising it again at the send (the bounce), the unit is HELD off the stack (coopshow kShowTakeUnits, one unit) until the answer.
   showWanted: coopshow::ShowWanted said yes; stackHere: the stack the hook lowered is still the object in its cell (read at the send).
   1 = hold (no undo now); 0 = today's undo at the send (UndoQty, F6). */
inline int ConsumeHolds(int showWanted, int stackHere) { return (showWanted != 0 && stackHere != 0) ? 1 : 0; }
/* The answer to a held CONSUME, as the `ok` the show settle takes: a yes naming the item asked for (F3) is a yes - the held unit is
   gone for good (nothing placed, nothing raised: the writer's own take publishes the same count). A refusal, a lapse or a yes for
   another item (the writer puts back what it took) is a no - the unit goes back on the stack, relative, unless the writer's own move
   named that cell meanwhile (its count is the truth). */
inline int ConsumeSettleOk(int ok, int sameItem) { return (ok != 0 && sameItem != 0) ? 1 : 0; }

/* T-969 (owner decision 992 b, verbatim: "when a world's box access is not 'shared' and the players are not teammates, the taking
   game checks the access rule before a character takes from a box another game writes"). The take-one hook asks BEFORE the engine's
   take. `policy` is this world's base access option as policy.h numbers it (kPolicyUnknown 0 / kPolicyShared 1 / owner 2 / locked 3;
   items.cpp asserts the two mirrored here); unknown is judged as shared, as the writer's own judge does. boxHeldByOther: another
   game writes the box (the area / owner verdict kBoxHeld). 1 = ask the access rule (BoxAccessAllowed with this game's own player as
   the requester - the decision the writer applies to our TAKE request; teammates are allowed inside it). */
const int kT1PolicyUnknown = 0;
const int kT1PolicyShared = 1;
inline int AccessAsk(int policy, int boxHeldByOther)
{
    if (boxHeldByOther == 0) return 0;
    return (policy == kT1PolicyUnknown || policy == kT1PolicyShared) ? 0 : 1;
}
/* 1 = the engine's take runs; 0 = refused here (the detour returns 0: nothing taken, the character does not get the unit) */
inline int AccessTakeRuns(int asked, int allowed) { return (asked == 0 || allowed != 0) ? 1 : 0; }

/* T-969 fold 2 (review): THE GATE'S WHOLE DECISION, the same on every thread - PolicyJudge's answer for this game's own player,
   from what the take hook can read without the writer decision. ownerCls: boxowner.h's classes (mirrored below, items.cpp checks
   them); known 0 = no owner answer here (never read on the main thread, or not resolvable now). thisGameWrites: this game writes
   the box (the owner rung said mine, or the area rule answers this game) - since T-1199 (decision 1348 a) it no longer lets a take through: an owner away is
   protected as an owner present is. mate: the owner's
   slot is this player's current teammate (rule "member"). peerIsPlayer: PolicyPeerIsPlayer (1 = the stand-in is a player
   faction, so `locked` refuses instead of leaning on the engine's lock).
   DIFFERS FROM PolicyJudge ON PURPOSE: an owner this game cannot read is kT1GateRunUnread - PolicyJudge refuses 'owner-unreadable',
   but the gate only refuses a KNOWN other player's box (review item 3). The hook then asks the box window's decision
   (GateAfterWindow). */
const int kT1OwnUnreadable = -1;
const int kT1OwnNone = 0;
const int kT1OwnMe = 1;
const int kT1OwnPeer = 2;
const int kT1OwnShared = 3;
const int kT1OwnUnknown = 4;
const int kT1PolicyOwner = 2;
const int kT1PolicyLocked = 3;
const int kT1GateRun = 0;          /* the engine's take runs (today's road) */
const int kT1GateRunUnread = 1;    /* runs: the owner is not known here - counted */
const int kT1GateRunMate = 2;      /* runs: a teammate's box - counted */
const int kT1GateRefuse = 3;       /* refused: the detour returns 0 */
inline int GateDecide(int policy, int known, int ownerCls, int thisGameWrites, int mate, int peerIsPlayer)
{
    if (AccessAsk(policy, 1) == 0) return kT1GateRun;                  /* shared / not known yet: judged as shared */
    if (known == 0 || ownerCls == kT1OwnUnreadable || ownerCls == kT1OwnUnknown) return kT1GateRunUnread;
    if (ownerCls != kT1OwnPeer) return kT1GateRun;                      /* nobody's (an ore mine's too), mine, a shared faction's: allowed */
    (void)thisGameWrites;   /* T-1199 (decision 1348 a): whichever game writes the box - the owner away included - the rule is the same */
    if (mate != 0) return kT1GateRunMate;
    if (policy == kT1PolicyOwner) return kT1GateRefuse;
    if (policy == kT1PolicyLocked) return (peerIsPlayer == 1) ? kT1GateRefuse : kT1GateRun;   /* else the engine's own lock */
    return kT1GateRun;
}
/* T-1370 (owner 1648): GateDecide's `known` for an owner read from the live box: its class names an owner (or nobody), whatever the age
   of the area map - the map says which game writes the box, not whose it is. Another player with no slot read is not named: the
   teammate test needs the slot. */
inline int OwnerNamed(int ownerCls, int ownerSlot)
{
    if (ownerCls == kT1OwnPeer) return (ownerSlot >= 0) ? 1 : 0;
    return (ownerCls == kT1OwnNone || ownerCls == kT1OwnMe || ownerCls == kT1OwnShared) ? 1 : 0;
}
/* T-1370: the gate's answer once the box window has been asked. Only a take the gate knows no owner for (kT1GateRunUnread) follows the
   window: refused when the window of that box does not open for this game's player (windowRefused: PolicyBoxOpenRefused - the faction
   the box itself carries, OpenRefuse below), run when it opens - a box whose own faction cannot be read opens, so its take runs.
   Every other answer stands. */
inline int GateAfterWindow(int gate, int windowRefused)
{
    return (gate == kT1GateRunUnread && windowRefused != 0) ? kT1GateRefuse : gate;
}
/* T-1199 fold 1 (HIGH, review): ANOTHER PLAYER'S OWNER FACTION. standIn: IsStandInFaction (the stand-in table, pointer compares);
   recordSlot: StandInRecordSlot when it is not a stand-in (the slot its record id coop-p<n> names; < 0 none) - a saved player's
   faction stays out of the stand-in table until that player is resolved (playerfaction.cpp), so after a load with its owner never
   joining only its record id names it; mySlot: this game's slot (MySlotForWire). 1 = another player's.
   Fold 2 (LOW, recheck): before this game knows its own slot (mySlot < 0) no saved player record counts as another player's - this
   game's own record included, which cannot be told apart yet - so nothing is refused by a record alone then. */
inline int OtherPlayerOwner(int standIn, int recordSlot, int mySlot)
{
    if (standIn != 0) return 1;
    if (mySlot < 0) return 0;
    return (recordSlot >= 0 && recordSlot != mySlot) ? 1 : 0;
}
/* T-1199 fold 1 (design B, manager 2026-11-14; decision 1348 a; owner 1480): THE OPEN OF A BOX OR A MACHINE WITH INVENTORY. Under
   Owner only ("who may use a player's chests, machines and doors", rulesfile.h) this game's player's character does not open another non-teammate
   player's box or machine at all - whether or not its owner is in the world (the loot window is not opened: policy.cpp
   detour_KitShowTrade). policy: the base access option; character: the thing opened is a character (the trade window's own rule,
   swaccess::WindowFor, decides those); worldNode: an ore rock (nobody's, owner 1480); otherPlayer: OtherPlayerOwner; mate: that
   player is this game's player's teammate (decision 481). 1 = refused. */
inline int OpenRefuse(int policy, int character, int worldNode, int otherPlayer, int mate)
{
    if (policy != kT1PolicyOwner || character != 0 || worldNode != 0) return 0;
    return (otherPlayer != 0 && mate == 0) ? 1 : 0;
}
/* T-1370 (owner 1648): THE ORDER TO PICK, CUT OR FORCE A LOCK (LockOpenTask) under the setting that keeps the box's window shut. The lock's
   kind: a cage (its record's name says so), a door (its parent building lists it, or the thing ordered is a building with doors: a
   gate), a chest (any other building with an inventory of its own), else other. A name that cannot be read counts as a cage. */
const int kT1TaskPickLock = 76, kT1TaskCutLock = 285, kT1TaskForceLock = 286;   /* the menu's Pick Lock, Use Tools, Use Strength */
inline bool LockOpenTask(int task) { return task == kT1TaskPickLock || task == kT1TaskCutLock || task == kT1TaskForceLock; }
const int kT1LockOther = 0, kT1LockChest = 1, kT1LockDoor = 2, kT1LockCage = 3;
inline int LockKindOf(int isDoor, int nameRead, int isCage, int hasInventory)
{
    if (nameRead != 0 && isCage != 0) return kT1LockCage;
    if (isDoor != 0) return kT1LockDoor;
    if (nameRead == 0) return kT1LockCage;
    return (hasInventory != 0) ? kT1LockChest : kT1LockOther;
}
/* THE ONE PLACE that says which locks a stranger is not ordered to pick: chests, and doors and gates (owner 2248). Cages are not. */
inline int LockPickProtected(int lockKind) { return (lockKind == kT1LockChest || lockKind == kT1LockDoor) ? 1 : 0; }
/* windowRefused: PolicyBoxOpenRefused of the ordered thing (a door answers with its building's owner) - 0 for the owner, a teammate, an
   NPC's or a town's chest or door and every setting but Owner only. 1 = the order is not given. */
inline int PickOrderRefuse(int task, int lockKind, int windowRefused)
{
    return (LockOpenTask(task) && windowRefused != 0 && LockPickProtected(lockKind) != 0) ? 1 : 0;
}
/* T-1704 (owner 2251: "make doors and buildings and walls and all owned structures immune to other players damage"): THE ORDER TO SMASH a
   door or gate - the three tasks the menu words 'Smash' (0x79A730: 123, 226 a door, 290 a gate). windowRefused as in PickOrderRefuse.
   1 = the order is not given. */
const int kT1TaskSmash = 123, kT1TaskSmashDoor = 226, kT1TaskSmashGate = 290;
inline bool SmashTask(int task) { return task == kT1TaskSmash || task == kT1TaskSmashDoor || task == kT1TaskSmashGate; }
inline int SmashOrderRefuse(int task, int windowRefused) { return (SmashTask(task) && windowRefused != 0) ? 1 : 0; }
/* every order the setting keeps from a stranger at a lock: the pick-lock three and the smash three */
inline bool LockOrderTask(int task) { return LockOpenTask(task) || SmashTask(task); }
inline int LockOrderRefuse(int task, int lockKind, int windowRefused)
{
    return (PickOrderRefuse(task, lockKind, windowRefused) != 0 || SmashOrderRefuse(task, windowRefused) != 0) ? 1 : 0;
}
/* the right-click menu's list for that thing, in place: every entry LockOrderRefuse would refuse goes, every other keeps its order.
   Returns the new count; *removed (may be 0) gets how many went. A list that cannot be read (n < 0) is left as it is. */
inline int FilterForShutLock(int* tasks, int n, int lockKind, int windowRefused, int* removed)
{
    if (removed != 0) *removed = 0;
    if (tasks == 0 || n <= 0) return n < 0 ? n : 0;
    int w = 0;
    for (int r = 0; r < n; ++r)
    {
        if (LockOrderRefuse(tasks[r], lockKind, windowRefused) != 0) { if (removed != 0) ++*removed; continue; }
        tasks[w++] = tasks[r];
    }
    return w;
}
/* T-1704: WHO STRIKES A PIECE, seen from its owner. attacker: there is one (a test command's or a replayed hit's blow has none);
   attackerPlayer: its faction is a player's (this game's or another player's) - an NPC, a raider, an animal of no player and a hired
   guard, who keeps a faction of their own, are not; sameOwner: that faction owns the piece; sameTeam: the two players share a team. */
const int kT1AtkNobody = 0, kT1AtkNpc = 1, kT1AtkOwner = 2, kT1AtkTeammate = 3, kT1AtkStranger = 4;
inline int AttackerRelation(int attacker, int attackerPlayer, int sameOwner, int sameTeam)
{
    if (attacker == 0) return kT1AtkNobody;
    if (attackerPlayer == 0) return kT1AtkNpc;
    if (sameOwner != 0) return kT1AtkOwner;
    return (sameTeam != 0) ? kT1AtkTeammate : kT1AtkStranger;
}
/* THE ONE RULE for a blow on a wall, door or gate: under Owner only a player's character outside the owner's team does no damage to a
   player's piece. Every other setting (Locked down too), attacker and piece: the blow goes on as before. 1 = refused. */
inline int BlowRefuse(int policy, int relation, int ownerPlayer)
{
    return (policy == kT1PolicyOwner && ownerPlayer != 0 && relation == kT1AtkStranger) ? 1 : 0;
}
/* the refused blows' lines, one per attacker and piece: 1 = this pair is not in the table (it is put there, the oldest replaced) */
struct BlowPair { unsigned long long attacker, piece; };
const int kT1BlowPairs = 64;
inline int BlowPairFirst(BlowPair* t, int cap, int* next, unsigned long long attacker, unsigned long long piece)
{
    for (int i = 0; i < cap; ++i) if (t[i].attacker == attacker && t[i].piece == piece) return 0;
    t[*next].attacker = attacker; t[*next].piece = piece;
    *next = (*next + 1) % cap;
    return 1;
}
/* WHOSE the two sides of a blow are, as policy.cpp reads them: mine = this game's player's faction; other = another player's
   (PolicyOtherPlayerFaction: a stand-in, or a saved player's faction its record names); slot = that other player's slot by the stand-in
   or the record (-1 unread, not used when mine); sameFaction = one and the same faction. mySlot -1 = this game does not know its slot yet. */
struct BlowSides
{
    int mySlot, sameFaction;
    int ownerMine, ownerOther, ownerSlot;
    int atkMine, atkOther, atkSlot;
};
inline int BlowOwnerSlot(const BlowSides& s) { return s.ownerMine != 0 ? s.mySlot : s.ownerSlot; }
inline int BlowAttackerSlot(const BlowSides& s) { return s.atkMine != 0 ? s.mySlot : s.atkSlot; }
/* the refusal from those: one player's own blow by the faction, by both being this game's player's or by one known slot; a teammate's only
   by two known slots (teamSame = the team table's answer for them), so with a slot not known a blow between two players is a stranger's,
   as at the door (DoorOpenRefuse). 1 = refused. */
inline int BlowSidesRefuse(int policy, const BlowSides& s, int teamSame)
{
    const int os = BlowOwnerSlot(s), as = BlowAttackerSlot(s);
    const int same = (s.sameFaction != 0 || (s.ownerMine != 0 && s.atkMine != 0) || (os >= 0 && os == as)) ? 1 : 0;
    const int mate = (os >= 0 && as >= 0 && teamSame != 0) ? 1 : 0;
    const int atkPlayer = (s.atkMine != 0 || s.atkOther != 0) ? 1 : 0;
    const int ownerPlayer = (s.ownerMine != 0 || s.ownerOther != 0) ? 1 : 0;
    return BlowRefuse(policy, AttackerRelation(1, atkPlayer, same, mate), ownerPlayer);
}
/* IS A DOOR LOCKED, as the engine tests it (DoorStuff::isLocked 0x2EA1E0 and the lock-test open action 0x3370B0): its DoorLock's locked
   byte is set, neither the lock nor the door is broken, and the lock has a level. No lock object = not locked. read 0 (the door or its
   lock could not be read) counts as locked. */
inline int DoorLockShuts(int read, int hasLock, int locked, int lockBroken, int doorBroken, int level)
{
    if (read == 0) return 1;
    return (hasLock != 0 && locked != 0 && lockBroken == 0 && doorBroken == 0 && level > 0) ? 1 : 0;
}
/* T-1199 fold 1 (owner 1480: "another player can still use the owner's ... doors"): A DOOR UNDER Owner only. applying: this game's
   door applier (another game's state) or the house-purchase replay is opening it; otherPlayer: OtherPlayerOwner of the door's owner;
   mate: that player is this game's teammate; openerMine: the open is made by THIS game's player - one of its characters' AI open
   actions (the opener's faction is a player faction, the engine's own test in both actions) or its door panel's Open button. Town
   people, raiders, other games' copies and the engine's other door opens (a dialogue, a purchase, a melee bash) are never refused.
   locked: DoorLockShuts at the moment of the open - only a LOCKED door is refused (the owner, 2026-12-25: "for owner only, if the doors
   aren't locked they should be able to open them"); a door that is merely shut opens as under Everyone. The lock itself stays the
   owner's: a press of its lock button asks this with locked 1 (doors.cpp detour_lockButton). */
inline int DoorOpenRefuse(int policy, int applying, int otherPlayer, int mate, int openerMine, int locked)
{
    if (applying != 0 || openerMine == 0 || locked == 0 || policy != kT1PolicyOwner) return 0;
    return (otherPlayer != 0 && mate == 0) ? 1 : 0;
}
/* the per-door repeat line: the 1st, 2nd, 4th, 8th ... refusal of one door is written (a refused open that repeats every tick shows
   as a climbing count without filling the log) */
inline int RepeatSays(long n) { return (n > 0 && (n & (n - 1)) == 0) ? 1 : 0; }
/* T-1199 fold 4 (manager, option A - parity with single player's locked door): A REFUSED DOOR ENDS THE OPENER'S ORDER. Neither engine
   open action reads openDoor's answer and the task has no timeout, so a refused open was tried again every frame (T2368: 25036
   refusals). The engine's own locked branch in the lock-test action sets the task's 'impossible' flag (FUN_140019538: +0x26D = 1) and
   the task system cancels the task on its next look (0x50CE90 -> 0x50C5F0). refused: DoorOpenRefuse said 1; fromPanel: the door panel's
   Open button (no task - nothing to end); actionMine: an AI open action of THIS game's player's character is running (its task is
   known). 1 = set that task's end flag, 0 = nothing. */
inline int DoorRefusalEndsTask(int refused, int fromPanel, int actionMine)
{
    return (refused != 0 && fromPanel == 0 && actionMine != 0) ? 1 : 0;
}
/* what the end-flag write found (doors.cpp DoorTaskEndPod); kT1DoorTaskPanel = no write asked (the panel's open) */
enum { kT1DoorTaskPanel = -1, kT1DoorTaskNoTask = 0, kT1DoorTaskEnded = 1, kT1DoorTaskAgain = 2, kT1DoorTaskDone = 3 };
/* the refusal line, once per order: a refusal that set the end flag is written (the order ends there, so this is the order's one
   line); a second refusal of the same order before the cancel (Again) or one whose task had already reported done (Done) is not; a
   refusal that ended no task (the panel's open, a task that could not be read) keeps the per-door 1st, 2nd, 4th, 8th ... rule. */
inline int DoorRefusalSays(int taskResult, long perDoorN)
{
    if (taskResult == kT1DoorTaskEnded) return 1;
    if (taskResult == kT1DoorTaskAgain || taskResult == kT1DoorTaskDone) return 0;
    return RepeatSays(perDoorN);
}
/* the repeat counter's minute: 1 = a refusal at `now` starts a new minute for the box (none yet, or the last began 60 s ago) */
inline int GateNewMinute(int haveWindow, unsigned int windowAt, unsigned int now)
{
    return (haveWindow == 0 || (unsigned int)(now - windowAt) >= 60000u) ? 1 : 0;
}
}
#endif

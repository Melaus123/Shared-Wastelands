// speech.h - P3 (read-parity3 GAP 3; the user saw it in T244): NPC speech bubbles are said by the game
// driving the character and shown on its copies; a copy no longer invents its own lines. See speech.cpp.
#pragma once

#include <string>

class Character;   /* recruit1: SayOnCopy */
namespace cooptalk { struct TalkMsg; }   /* P26 stages 1-3: src/common/talkwire.h */

namespace coop {

// Hook Dialogue::say 0x67F2F0 and (P3-b) Dialogue::sendEvent 0x683F00. Installed beside the other session
// hooks; a failure is logged in words.
void InstallSpeech();

// MAIN THREAD (the session drain): show `text` on the copy of `uid` through the ORIGINAL say(text, 0).
// Refused (counted) when there is no copy, the sender does not own it, or its Dialogue is not plausible.
void ApplyRemoteSay(unsigned int uid, const std::string& text, unsigned int fromPeer);
bool SayOnCopy(::Character* c, const std::string& text);   /* recruit1: a line said by this game's copy through the ORIGINAL say (the hire refusal). MAIN THREAD */

// An arriving MSG_SAY did not decode.
void SayNoteMalformed();

// P3-b (review-p3 LOW): a MSG_SAY arrived while EngineWritesBlocked() - dropped, never queued.
void SayNoteDroppedBlocked();

// "sent,tooLong,passOffThread,passNoUid,passReplay,localPuppetDropped,applied,unknownUid,noDialogue,malformed,
//  sendEventWouldBlock,dropClearedLine,replaySent,replayDropped,droppedBlocked sayHook=<state> sendEventHook=<state>"
std::string SayCountsString();
void ReportCrimeTest();   /* crime11: one [CRIMETEST] REPORT line - the lever's counters (P077 removed) */
/* crimetest (crime1, docs/design-crime.md s2) - a TEST-ONLY lever: `crimetest steal` arms one request (MAIN THREAD);
   CrimeTestDrain applies it at the K2 safe point (combat.cpp detour_tsRagdollUpdates, worker paused). The safe point runs
   only while a world is loaded: a request armed at the title screen waits for the next world's first safe point. */
std::string CrimeTestArm(const std::string& kind);
void CrimeTestDrain();

/* P26 stage 0 (.modding/investigations/p26-npc-dialogue.md) - MEASUREMENT ONLY. Log-only detours on the engine's two
   conversation starters (installed by InstallSpeech) log [TALK] lines and count starts by target kind and event.
   talktest [npcUid|near] [targetUid|near] [event] - a TEST-ONLY lever: armed here (MAIN THREAD), TalkTestDrain sends the
   event through Dialogue::sendEvent at the K2 safe point and logs what started. TalkCountsString: the [net] REPORT counters
   "talk[started,withCopy,withMine,windowWouldOpen,...]=... talkByEvent=[..] sendEventWouldBlockByEvent=[..] talkHooks=..". */
std::string TalkTestArm(const std::string& arg);
std::string TalkTestPeerArm(const std::string& arg);   /* `talktest nearestpeer [<radius>]` (TEST-ONLY, T-1152): the speaker is the nearest character of another player (speech.cpp) */
#ifdef SW_DEV_BUILD
/* T-978 TEST-ONLY lever npcsay (DEV build, owner 1463 a): `npcsay <Name>[#k] [| <text>]` - the NPC of that name THIS game runs (own,
   living, non-player, nearest within 5000 units of this game's first own player character) says one line as a speech bubble at the
   next K2 safe point through the engine's own Dialogue::say (detour_say then sends it as MSG_SAY, as any line of this game's NPC).
   Text default 'Test line.', at most 200 characters. [TALK] T-978 npcsay lines. MAIN THREAD (speech.cpp). */
std::string NpcSayArm(const std::string& arg);
/* TEST-ONLY lever talkstand (DEV build): `talkstand log | swallow <action number> | late <action number> | spend <cats> | off` - a second
   hook over the entries of Dialogue::_doActions and Dialogue::say, standing in for another mod: log writes one line per call and calls on;
   swallow also does not call on for a line whose only action is that number; late does the same and calls on some frames later; spend takes
   the cats inside the next told line that takes money (once) and calls on; off only calls on. MAIN THREAD (speech.cpp). */
std::string TalkStandArm(const std::string& arg);
int HireStandInHook(void* detour, void** orig);   /* hire.cpp: the _doActions half of it */
#endif
void TalkTestDrain();
std::string TalkCountsString();
/* T-831: before this mod removes character c - a conversation the dialogue window shows whose owner, target or stored
   character is c ends first through the engine's endDialogue (src/common/dlgwinguard.h). MAIN THREAD; elsewhere a no-op. */
void TalkWindowBeforeRemove(void* c);
/* T-1552 F2438 re-check fold (spawn.cpp UkRetireForCopy): 1 = the conversation this game's window shows names c (its owner, its target or
   the window's stored character - TalkWindowBeforeRemove's reads), 0 = not (or no conversation shown), -1 = not read (off the main thread) */
int TalkWindowHolds(void* c);
/* T-1230: before GameWorld::destroy destroys obj (the engine's area unload, another engine removal, or this mod's own removal -
   modRemoval 1): an open trade window whose trader is obj closes first, while obj is whole (src/common/tradewinguard.h).
   reason: the engine's debug string, for the line. MAIN THREAD acts; elsewhere the safe point's check closes it. */
void TradeWindowBeforeDestroy(void* obj, int unload, int modRemoval, const char* reason);
/* T-978 (owner 1445 a): 1 = this game's conversation window shows a conversation now (hire.cpp's NotMine line reads it; since
   T-1386 nothing votes pause from it). Any thread. */
int TalkWindowOpenNow();
/* T-978 A (owner 1445 a): the frozen NPC's hold goes when the engine destroys it (spawn.cpp NotifyDespawn), and the slot is forgotten
   at the world teardown (store.cpp, beside AiSpikeWorldTeardown). MAIN THREAD. */
void TalkFreezeForgetObject(const void* obj);
void TalkFreezeWorldTeardown();
/* P26 stage 6 talksight (TEST-ONLY levers, speech.cpp 'TALKSIGHT LEVER'). MAIN THREAD (the command channel).
   TalkSightArm: `talksight <npcUid | nearest <dialogueName>> <targetUid> [seconds] [walkover]` - checks and arms; TalkTestDrain tries
   Dialogue::sendEvent(event 3) at every K2 safe point. When the NPC is not loaded yet (the uid is not here / no carrier near the
   target) it WAITS for it to load, up to the command's own seconds (T718), instead of refusing at once.
   TalkCarriersCommand: `talkcarriers <x> <z> <radius>` (read-only).
   TalkNearPoint: `playerteleport near <uid | nearest <dialogueName>> <units> [maxdy <n>]` - 1 = the point <units> from that character toward
   (P26lvl maxdy: the point's terrain must be within n of the character's feet - the straight line first, then 16 points on
   the circle; none -> refused in words)
   this game's player (*x, *z); 0 = refused (*why); 2 = the character is not loaded yet: it WAITS up to 60 s for it to load (T718).
   command_channel.cpp moves the player there with PlayerTeleportAbs.
   TalkWaitTick: MAIN THREAD, CommandChannelTick - re-checks a pending wait every 500 ms; 1 = a near wait passed (*x, *z, the wait
   in *waitedMs): the caller teleports exactly as the command does. */
std::string TalkSightArm(const std::string& arg);
std::string TalkCarriersCommand(float x, float z, float radius);
/* The carried hand-in fixture's TEST-ONLY levers. MAIN THREAD.
   TalkCarriersActCommand: `talkcarriers <x> <z> <radius> [ev <n>] [act <type>]` (read-only) - the living non-player characters
   near (x,z) whose event-<ev> conversation list holds a line carrying dialogue action <act>; one [TALKSIGHT] line each.
   LeverNearestNamed: the nearest loaded character (2D) within maxDist of `from` (0 = this game's first own player character)
   whose display name keys as nameKey (coopsay::TalkPersonKey). kLeverPickOwnLiving: this game's own, living, non-player, with a
   uid (crimetest bountyset's person, koself name); kLeverPickAny: any (crimetest bountyset's law NPC); kLeverPickDowned: living
   and down (prone or ragdoll), either game's (capturetest carry name); kLeverPickDead: dead, either game's (capturetest carry name .. dead; cursortest
   deadname:) - T-1262: a dead character leaves the engine's update list, so this pick also walks the mod's uid table
   (SpawnedUidList / FindSpawned) and its miss words count both (leverpick::NoneCountTail). *uid (0 = not replicated), *dist, *name = its display
   name; 0 = none (*why says so in words). T-1218: only when exactly ONE such character is within maxDist, or nameKey ends in
   `#<k>` (the k-th nearest); several -> 0 with *why = the refusal naming the count and the five nearest (leverpick.h). */
const int kLeverPickOwnLiving = 0, kLeverPickAny = 1, kLeverPickDowned = 2, kLeverPickDead = 3;
/* T-1422 TEST-ONLY (koself name .. near): kLeverPickOwnLiving that also skips one already down (prone or ragdoll), so a second
   call near the same spot picks a guard still standing. */
const int kLeverPickOwnStanding = 4;
std::string TalkCarriersActCommand(float x, float z, float radius, int ev, int act);
std::string AnnounceArm(const std::string& arg);   /* T-1379 TEST-ONLY lever `announce` (speech.cpp) - command channel, MAIN THREAD */
::Character* LeverNearestNamed(const std::string& nameKey, int pick, ::Character* from, float maxDist, unsigned int* uid, float* dist,
                               std::string* name, std::string* why);
int TalkNearPoint(const std::string& arg, float* x, float* z, std::string* why);
/* T-1199 fold 2 TEST-ONLY (dooruse npc): the nearest (2D) of THIS game's own living, conscious non-player characters with a uid
   (net::IsUidMine - never another game's copy; not a player's or a stand-in's faction) within maxDist of (x, z). *count = how many
   such characters are loaded; 0 = none within maxDist. MAIN THREAD. */
::Character* LeverNearestOwnNpc(float x, float z, float maxDist, unsigned int* uid, float* dist, std::string* name, int* count);
/* T-578 (F2147 / F2149) TEST-ONLY, read-only: `tasks near <x> <z> [<r>]` (leverpick::TasksNearParse; r 10 when left out) - every
   loaded character on THIS game within r (flat x / z) of the point, nearest first, up to leverpick::kTasksNearPrintMax: one
   `[LIFE] tasks near #<i> uid=<u> mine=<0|1> dist=<d> pos=<x,height,z>` line (mine=1 this game's own, 0 another game's copy; uid 0 =
   not replicated, own) then the `[LIFE] tasks` reading (ReportTask: goal, orders, height, animation), then a `[LIFE] tasks near tally`
   line. Returns the echo (`ok tasks near ..` / `error tasks near: ..`). Creates, moves and sends nothing. MAIN THREAD. */
std::string TasksNearCommand(const std::string& rest);
int TalkWaitTick(float* x, float* z, unsigned long* waitedMs);
/* P25 T729 (TEST-ONLY): `talktest nearestname <npc name> <targetUid> [event] [copy | mine]` (P25 T729b: copy / mine = only a copy
   the other game drives / only this game's own) - the nearest living, conscious non-player character
   with that name (case-insensitive, '_' = a space) to the target, picked when the command runs (waits up to 60 s for it to load,
   re-checked by TalkWaitTick), then exactly `talktest <uid> <target> <event>`. `playerteleport near name <npc name> <units>
   [maxdy <n>]` goes through TalkNearPoint. */
std::string TalkTestNameArm(const std::string& arg);
/* T-1145 (owner 1559 a) TEST-ONLY: `talktest dialogue <dialogueSid> <npcUid | leader:<Faction_Name>> <targetUid>` - the named
   dialogue started by the engine's own Dialogue::startPlayerConversation (through its hook) and every reply of the line it opens
   logged with its conditions' answers; `talktest replies` - the same listing for that conversation now (speech.cpp). */
std::string TalkTestDialogueArm(const std::string& arg);
std::string TalkTestRepliesArm();
#ifdef SW_DEV_BUILD
/* TEST-ONLY: `talktest cond <npcUid> <targetUid>` - the five conditions about the talking player's outposts and room (common/talktown.h) asked
   for that NPC and that character at the next safe point, the engine's own answers beside the mod's; `talktest room <0..10000 | off>` -
   the room this game reports for its own player in a talk (speech.cpp). */
std::string TalkTestCondArm(const std::string& arg);
std::string TalkTestRoomSet(const std::string& arg);
#endif
std::string TalkTestCarrierArm(const std::string& arg);   /* T-858 TEST-ONLY: `talktest nearestcarrier <act> <targetUid> [event] [copy | mine]` (speech.cpp) */
std::string TalkActResultDropArm();   /* T-858 TEST-ONLY: `talktest actresultdrop` - the next paid line's ACT_RESULT dropped once on the NPC's game (speech.cpp) */

/* P26 stages 1-3 (.modding/investigations/p26-npc-dialogue.md Q3; speech.cpp 'P26 STAGES 1-3'): an NPC's conversation with the
   OTHER player's character opens THAT player's own dialogue window - MSG_TALK PROMPT / ANSWER / END.
   TalkNoteRecv: MAIN THREAD (the session drain) - queued, applied at the K2 safe point. TalkNoteBad: a MSG_TALK that did not
   decode. TalkForgetPeer: MAIN THREAD (OnPeerGone, before the peer's copies are dropped) - every open conversation ends here.
   TalkSkipDoActions: hire.cpp detour_doActions - true only for the mirrored NPC line's own actions during our apply (they ran on
   the NPC's game). TalkPromptArm: the TEST-ONLY lever `talkprompt ...` (command_channel.cpp). */
void TalkNoteRecv(const cooptalk::TalkMsg& m, unsigned int fromPeer);
void TalkNoteBad();
void TalkForgetPeer(unsigned int peer);   /* P26s1 fold 1 L7: that peer's conversations; kTalkAllPeers = every one (OnPeerGone) */
const unsigned int kTalkAllPeers = 0xFFFFFFFFu;
/* P26s1 fold 1 M3: hire.cpp's Dialogue::_doActions hook state (1 installed) - B shows a PROMPT only with it (the line's actions
   are skipped through it; without it they would run a second time). Defined in hire.cpp, namespace coop. */
int HireDoActionsHookState();
/* hire.cpp detour_doActions, its FIRST statement, ANY THREAD: true = this call is this game's own tell of a line (speech.cpp THE TELL, made so
   that other mods listening to Dialogue::_doActions hear of it) - it is noted as arrived and nothing of the line runs. */
bool TalkTellArrived(void* dlg, void* line);
/* the same hook's SECOND statement, ANY THREAD: true = a line another mod took over when it was told, called on only now - refused (logged at
   the next safe point), nothing of it runs. */
bool TalkTellLateCall(void* dlg, void* line);
int HireBuyConfirmHookState();   /* T-478 step 6 (hire.cpp): 1 = the slave and animal buying confirms are hooked and their reads are here */
bool TalkSkipDoActions(void* dlg);
/* P26 stage 4: hire.cpp detour_doActions (MAIN THREAD) - true = a line of a conversation this game forwards to the other player
   carries a TARGET-side part - P26 stage 5: THE ROUTER (cooptalk::TalkActSide): its NPC-side part runs here, its target-side part
   goes to the other game as MSG_TALK ACT; true = handled (the original must NOT run). */
bool TalkDeferTargetActs(void* dlg, void* line);
/* P26s6 S6-3 (hire.cpp detour_doActions, ANY THREAD - the thread the engine runs the line on): TalkS6LeaderTarget, BEFORE the
   original - the other player's character this line's TALK_TO_LEADER (2) would send this game's NPC's squad leader to (0 none);
   TalkS6LeaderOrder, AFTER the original - gives that order exactly as the engine does for a player target. Defined in speech.cpp. */
void* TalkS6LeaderTarget(void* dlg, void* line);
void TalkS6LeaderOrder(void* dlg, void* target);
/* hire.cpp detour_doActions, OFF THE MAIN THREAD only, before the original: counts (log-only) a line carrying an action that
   builds or opens a window (0x1 trade, 0xB character editor, 0x29/0x2A/0x2B/0x30 popup); changes nothing. Defined in speech.cpp. */
void TalkNoteOffMainActs(void* dlg, void* line);
/* hire.cpp CopyLineHandled (detour_doActions, ANY THREAD, after every other road and before the original): true = the speaker is a copy
   another game runs (coopsay::CopyLineDecide) - the original must NOT run on this line. part->run 1 = it must run once on part->line
   instead: a private copy of the line that holds only its slave actions (cooptalk::TalkCopyLineKeeps).
   Defined in speech.cpp. */
struct TalkCopyPart
{
    __declspec(align(16)) char line[0x320];   /* speech.cpp kTkLineSize */
    void* keep[32];                           /* the kept actions, line's action array points here */
    int run;
    int pad[3];   /* a multiple of 16 bytes */
};
bool TalkCopyLineRefused(void* dlg, void* line, TalkCopyPart* part);
/* hire.cpp detour_doActions, ANY THREAD, for a line TalkCopyLineRefused left alone: true = the speaker is this game's, the listener another
   game's, and the line does something to the listener. That part is noted for the listener's game (src/common/talkpart.h, sent at the safe
   point), and the original must run on own->line - a private copy of the line without it - instead of on the line. */
bool TalkListenerPartTaken(void* dlg, void* line, TalkCopyPart* own);
/* ANY THREAD: event ev is about to be raised on the copy that owns dlg because its own game cannot be told - the lines of that
   conversation run here whole (coopsay::CopyEventLocalLive). */
void TalkCopyEventRunsHere(void* dlg, int ev);
/* P26 stage 5 - defined in hire.cpp, namespace coop. HireCallDoActions: the engine's _doActions through the trampoline (1 ran,
   0 no trampoline, -1 faulted). HireForTalk: B - the other game's NPC hires itself into this game's squad through the
   owner-applied hire road (1 asked, 0 not: *why). MAIN THREAD. */
int HireCallDoActions(void* dlg, void* line);
/* talkprompt joinact - defined in hire.cpp, namespace coop: the engine's _doActions through its hooked ENTRY (the detour runs), as a
   clicked reply's line. 1 ran, 0 not available, -1 faulted. MAIN THREAD. */
int HireCallDoActionsEntry(void* dlg, void* line);
int HireForTalk(unsigned int npcUid, unsigned int hirerUid, int price, int joinType, std::string* why);
int HiresUnderWay();   /* hire.cpp, MAIN THREAD: the people this game asked another game to hire and has no answer for yet */
std::string TalkPromptArm(const std::string& arg);

/* T-737 - the talk cursor of an NPC another game drives (speech.cpp 'TALK CURSOR'). TalkCursorInstall: its two hooks (InstallSpeech).
   TalkCursorHoverEnter / Leave: policy.cpp's characterSelected and showContextMenu detours mark this thread as inside them for `who`
   (kind: a hover, a click - the click byte set - or the order menu's build) and put the previous mark back on every exit (ANY THREAD);
   TalkCursorFaultReset clears the marks and the speaker capture after a fault caught around an engine call (the scopes' destructors
   do not run then). TalkCursorCopyReady: a copy was made here (net/session.cpp OnSpawn) - one preload
   ASK; TalkCursorForgetNpc: its copy was removed (OnDespawn) - its answers go. TalkCursorShow: the TEST-ONLY read-only lever
   `talkcursor show <npcUid>` (command_channel.cpp). MAIN THREAD unless said. */
void TalkCursorInstall();
const int kTalkScopeHover = 0, kTalkScopeClick = 1, kTalkScopeMenu = 2;
void TalkCursorHoverEnter(void* who, int kind, unsigned long* prevTid, void** prevWho, int* prevKind);
void TalkCursorHoverLeave(unsigned long prevTid, void* prevWho, int prevKind);
/* T-1022 (owner 1246 a): 1 = who (a character) is another player's character as startPlayerConversation's speaker test reads it
   (TkPlayerSpeaker: a copy in a player's stand-in faction, an old save's stand-in record included), 0 = not or unreadable. policy.cpp's
   showContextMenu detour hides Talk on it when it is not a teammate's. ANY THREAD. Defined in speech.cpp. */
int TalkPlayerCharacter(void* who);
/* T-980 (speech.cpp): FreedRaiseEvent - the prisoner's owner raises the unlock event 0xD on its own prisoner (a Character*) with its
   copy of the freeing player's character (a Character*) as the freer; 1 taken, 0 refused by the engine, -1 fault, -2 no Dialogue,
   -3 not in the address table; logs one line (locks: the freed message's byte, the locks the freer's game read open, 1 shackles,
   2 cage). FreedSendReportToken - the freer's game's counters. MAIN THREAD. */
int FreedRaiseEvent(void* prisoner, void* freer, unsigned int prisonerUid, unsigned int freerUid, int locks);
std::string FreedSendReportToken();
void TalkCursorFaultReset();
void TalkCursorCopyReady(unsigned int uid);
void TalkCursorForgetNpc(unsigned int uid);
std::string TalkCursorShow(const std::string& arg);
std::string TalkCursorHover(const std::string& arg);   /* the TEST-ONLY lever `talkcursor hover <npcUid>` - one engine hover, then the show line */

} // namespace coop

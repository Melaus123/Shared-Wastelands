/* speech.cpp - P3 (read-parity3 GAP 3; the user saw it in T244): NPC SPEECH BUBBLES FOLLOW THE GAME
   DRIVING THE CHARACTER.

   The engine shows a bubble through Dialogue::say(const std::string& text, DialogLineData* line) 0x67F2F0
   (Dialogue: me +0x150, speechBubblePanel +0x228, speechTextTimer +0x230).  What is said, and when, comes
   from each game's own AI and perception, and the line and its text variant are CRT rand() draws - so a
   copy on the other game either says nothing or says a different line (read-parity3 GAP 3, Confirmed).

   THE RULE, in the one detour below (MAIN THREAD only - anything else is counted and passed through):
     - the speaker is a character THIS game authors: the engine says it, then the exact text goes to the
       peer as MSG_SAY (reliable, at most 512 bytes);
     - the speaker is a COPY driven by the other game, and the call is not our own apply: DROPPED - the
       copy must not invent lines its owner never said;
     - anything else (no uid: this game's unreplicated characters) is the engine's, untouched.
   The receiver (ApplyRemoteSay, from the session drain on the main thread) calls the ORIGINAL say(text, 0)
   on the copy's Dialogue (Character +0x280) with a flag up, so the detour lets exactly that call through.

   THE PARKED LINE.  say() parks the text in Dialogue +0x58 and returns when the predicate at 0x25C690 on
   the global 0x2133840 is set, and Dialogue::update 0x684600 says it again later (the call returning to
   0x68472E) - Read from the disassembly.  That replay is recognised by its return address, and since P3-b
   it is trusted only when the plugin handled that very text on that Dialogue (see below).

   P3-b (review-p3, 2026-09-22):
     - A COPY NEVER STARTS ITS OWN CHAT.  Dialogue::sendEvent 0x683F00 (bool, (Dialogue*, Character* who,
       EventTriggerEnum)) is detoured too: on the main thread, when `me` is a copy the other game drives (the
       same uid / IsUidMine test as say), every event except EV_PLAYER_TALK_TO_ME (1) is skipped and returns
       false (sendEventBlocked) - P3-c: NO LONGER; the event now runs and is only COUNTED (sendEventWouldBlock), see SendEventRun.
       The line it starts is dropped at say() and of its actions only what they do to a character this game runs is run
       (TalkCopyLineRefused): the character's own game raises the event on the character itself and does both. The conversation left open here is ended at the safe point (CopyOwnEndDrain).
     - THE BACKSTOP.  A copy's own say() is still dropped; when the dropped call carries the Dialogue's
       currentLine (+0x198, which sayLine 0x682F10 sets before it says), currentLine is cleared so no dead
       line is advanced from (dropClearedLine). Dialogue::update 0x684600 ends the chat on a cleared line only
       while a bubble shows; a copy's own conversation with no bubble is ended at the safe point (T-719,
       CopyOwnEndDrain).
     - REPLAYS ARE CHECKED, NOT TRUSTED.  A parked-line replay counts as already handled only if the plugin
       handled THAT text on THAT Dialogue (sent it, or applied it) - a small main-thread table.  An unhandled
       replay is a NEW line: sent on the owner (replaySent), dropped on a copy (replayDropped).
     - passThrough is split into passOffThread, passNoUid and passReplay.

   The std::string argument is only ever read by reference, and no function here that has __try holds a
   C++ object (C2712). */
#include "speech.h"
#include "../common/ownedmirror.h"   /* the copies with no reachable runner: a table any thread may read */
#include "../common/leverpick.h"   /* T-1218: TEST-ONLY name picks refuse unless exactly one matches; `#<k>` picks the k-th nearest */
#include "crime.h"   /* par20: BountyTestClearArm (crimetest bountyclear) */
#include "addresses.h"      /* P8h: the three RVAs below come from the address table */
#include "spawn.h"          /* FindSpawned / FindSpawnedUid */
#include "townver.h"        /* TvTalker / TownVerTalkerSet - whose standing a dialogue line is tested by */
#include "money.h"          /* T-478 step 5: MoneyHave - the seller's purse when the selling window opens */
#include "store.h"          /* StoreMainThreadId */
#include "build.h"          /* BuildOutpostLevelOf / BuildBestOutpostLevel */
#include "policy.h"         /* PolicyOtherPlayerSlot */
#include "team.h"           /* TeamSameAnyThread */
#include "resurrect.h"      /* OwnLivingAndLimit */
#include "items.h"          /* LeverNameUid (talktest cond) */
#include "dlgsaid.h"        /* T-1516 design B: DlgSaidOffer - the line test's hook asks the world's said table first */
#include "net/session.h"    /* IsUidMine, UidOwnedByPeer, SendSay */
#include "net/transport.h"  /* TrafficReportTick */
#include "../common/saywire.h"
#include "../common/standinpurge.h"   /* T-1145 fold 1: coopsp::PlayerCharClass (TkPeerTarget) */
#include "playerfaction.h"  /* crimetest: IsPlayerFaction / IsPeerFaction */
#include "relations.h"      /* crime7: RelationsWireSid - the optional victim-faction filter */
#include "replicate.h"      /* pvp1: AttackLocal - `crimetest attackplayer` */
#include "coop_log.h"
#include "game/Character.h"   /* crimetest: Character::getOwnerFactionDirect */
#include "game/Faction.h"     /* talktest nearestfaction: Faction::getName */
#include "game/GameWorld.h"   /* rel3 (T317): attacknear walks ou->activeCharacters() */
#include "game/hand.h"   /* crimetest: the victim's hand, rebuilt locally from its five id fields */
#include "hooks.h"   /* mig1: coop::AddHook (own MinHook) */
#include "ai_spike.h"   /* P26 stage 0 fold 1: EngineThreadNameOf - which engine thread the off-thread starts run on */
#include "../common/talkwire.h"     /* P26 stages 1-3: MSG_TALK */
#include "../common/townkeep.h"     /* kLevelMax (talktest cond) */
#include "../common/talktown.h"     /* whose outposts and room the conditions are about */
#include "../common/talkpart.h"     /* what a line does to a listener another game runs */
#include "../common/talkcursor.h"   /* T-737: the talk cursor's decisions */
#include "../common/prisonwire.h"   /* T-980: kPrisonFreed and the freeing's decisions */
#include "../common/portraitdefer.h"   /* T-804: the dialogue window's portrait refresh, held off the AI thread */
#include "../common/dlgwinguard.h"     /* T-831: the dialogue window never calls through a removed character */
#include "../common/tradewinguard.h"   /* T-1230: the trade window never calls through a freed trader */
#include "../common/talklog.h"        /* T-978 (owner 1410 c): the conversation window log's lines and cap */
#include "../common/talkonewin.h"     /* T-978 (owner 1445 a): one conversation in the window at a time (B2 / B1) */
/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
static swlogbudget::Gate s_rlBhLogged;   /* [TALK] T-978 bubble */
static swlogbudget::Gate s_rlFrzLogged;   /* [TALK] T-978 A */
static swlogbudget::Gate s_rlNpcSayLogged;   /* [TALK] npc say */
static swlogbudget::Gate s_rlOwHeldLogged;   /* [TALK] T-978 D */
static swlogbudget::Gate s_rlOwLogged;   /* [TALK] T-978 */
static swlogbudget::Gate s_rlPrLogged;   /* [TALK] portrait refresh slot */
static swlogbudget::Gate s_rlTalkMissLines, s_rlTalkStartLines, s_rlTalkOffStartLines;   /* [TALK] not-started / started / off-thread start (T-1546 e) */
static swlogbudget::Gate s_rlSayLogged;   /* [SAY] */
static swlogbudget::Gate s_rlTcSubLineRefused;   /* [TALK] caged NPC uid */
static swlogbudget::Gate s_rlTcSubPicked;   /* [TALK] caged NPC uid */
static swlogbudget::Gate s_rlTcSubSquadSkip;   /* [TALK] caged NPC uid */
static swlogbudget::Gate s_rlTwgLogged;   /* [SHOP] trade window guard */
static swlogbudget::Gate s_rlWgLogged;   /* [TALK] window guard */
static swlogbudget::Gate s_rlTkLogged;   /* [TALK] line */
static swlogbudget::Gate s_rlTkFailLogged;   /* [TALK] fail */
static swlogbudget::Gate s_rlP214Prints;   /* [SPEECHLINE] line */

#ifdef SW_DEV_BUILD
// PROBE-START: P213
#include "../common/p213trace.h"      /* PROBE P213: one tested condition, the conditions field, the print cap */

// PROBE-END: P213
#endif
#ifdef SW_DEV_BUILD
// PROBE-START: P214
namespace coop { int P214WatchList(void** out, int* freed, int cap); }   /* PROBE P214: spawn.cpp - the characters P214 watches */
// PROBE-END: P214
#endif
#include "soak.h"                     /* T-737: MainLoopFrames - the frame a hover was seen on */
#include "../common/liveenvelope.h" /* P25 fold re-check: cooplive::SamePlayer (a waiting request's owner key vs the PROMPT/END sender) */
#include "game/GameData.h"          /* P26 stages 1-3: a dialogue line's GameData string id */
#include "game/GameDataManager.h"   /* P26 stages 1-3: gamedata.getData / listRecordsOfType */
#include <mygui/MyGUI_Widget.h>   /* the dialogue window's own visible test (its root widget) before a held portrait refresh replays */
#include <Windows.h>
#include <intrin.h>
#include <algorithm>   /* P26 stage 0 fold 1: std::sort / std::lower_bound over the drain's pointers */
#include <cstdio>
#include <cstdlib>   /* crimetest sentence: std::atof */
#include <cstring>
#include <cmath>
#include <string>
#include <map>      /* P26 stages 1-3 */
#include <set>
#include <vector>   /* P26 stages 1-3 */

#pragma intrinsic(_ReturnAddress)

namespace coop {
#ifdef SW_DEV_BUILD
// PROBE-START: P214
static int TkLineActsPod(const void* line, int* types, int* values, int cap, int* items);   /* PROBE P214: defined below in namespace coop (P26 stage 4) */
// PROBE-END: P214
#endif
int GroundTerrainHeightAt(float x, float z, float* out);   /* P26lvl maxdy: combat.cpp - the terrain height at (x,z) (groundline's SEH-wrapped getTerrainHeightFast): 1 height, 0 no terrain (-99), -1 no row / faulted. MAIN THREAD */
int GroundAnimalAppPod(::Character* c);   /* P26f3: appearance.cpp - the P10 class test (appearance vtable == AppearanceAnimalVt): 1 animal, 0 not, -1 unreadable. MAIN THREAD */
void CapChainCountBegin();   /* T-478 step 4: items.cpp - count the own characters setChainedMode chains on this thread. MAIN THREAD */
int CapChainCountEnd(unsigned int* uids, int cap);   /* T-478 step 4: items.cpp - the count since Begin, up to cap (<= 8) uids; stops counting */
std::string CapChainCountSplit();   /* T-478 step 4 review fold 3: items.cpp - every chain call of the last counted run, by branch */
int CapSurrenderSkips(void* npc, void* target, const unsigned int* chained, int nChained, const std::string& head);   /* fold 2: items.cpp. MAIN THREAD */
int CombatModeNowAnyThread(const void* c);   /* combat.cpp - 1 the character's combat mode is on, 0 off, -1 unreadable. ANY THREAD */
int AiWorkerBusyNow();   /* T-804: coop.cpp - the engine's own AI-worker busy test (0x25C690 on GameWorld+0x790): 1 running, 0 idle, -1 unreadable. MAIN THREAD */
static void* WgTargetNow(void* dlg, int* named);   /* below, beside the window guard (in coop, outside the anonymous namespace, where it is defined) */
namespace {

unsigned long long kDialogueSayRva = 0; static coop::AddrReg kDialogueSayRva_reg("DialogueSay", &kDialogueSayRva);   /* Steam_1.0.65 0x67F2F0 */
unsigned long long kDialogueUpdateSayRetRva = 0; static coop::AddrReg kDialogueUpdateSayRetRva_reg("DialogueUpdateSayRet", &kDialogueUpdateSayRetRva);   /* Steam_1.0.65 0x68472E: Dialogue::update's replay of a parked line returns here */
unsigned long long kDialogueSendEventRva = 0; static coop::AddrReg kDialogueSendEventRva_reg("DialogueSendEvent", &kDialogueSendEventRva);   /* Steam_1.0.65 0x683F00: bool Dialogue::sendEvent(Character* who, EventTriggerEnum what) */
unsigned long long kDialogueStartConvRva = 0; static coop::AddrReg kDialogueStartConvRva_reg("DialogueStartConversation", &kDialogueStartConvRva);   /* Steam_1.0.65 0x683500: bool Dialogue::startConversation(Character* who, DialogLineData* line, EventTriggerEnum, bool) - P26 stage 0, log only */
unsigned long long kDialogueStartPlayerConvRva = 0; static coop::AddrReg kDialogueStartPlayerConvRva_reg("DialogueStartPlayerConversation", &kDialogueStartPlayerConvRva);   /* Steam_1.0.65 0x683890: bool Dialogue::startPlayerConversation(Character* who, DialogLineData* line) - P26 stage 0, log only */

const size_t kDlgMe         = 0x150;   /* Dialogue::me - the speaking Character */
const size_t kCharDialogue  = 0x280;   /* Character's Dialogue, as 0x5CED00 uses it (this[0x50]) */
const size_t kDlgParkedLen  = 0x68;    /* size of the parked std::string at +0x58 (update tests it, then zeroes it) */
const size_t kDlgCurLine    = 0x198;   /* Dialogue::currentLine - sayLine 0x682F10 stores its line here before saying it */

typedef void (*SayFn)(void* dlg, const std::string& text, void* line);
SayFn     orig_say = 0;
uintptr_t g_base   = 0;
int       g_sayHook = 0;              /* 0 not installed (no address), 1 installed, -1 AddHook FAILED */
typedef bool (*SendEventFn)(void* dlg, void* who, int what);
SendEventFn orig_sendEvent = 0;
int       g_sendEventHook = 0;        /* same states as g_sayHook */
coopsay::SayMarkTable g_sayMarks;     /* MAIN THREAD only: which parked text the plugin handled, per Dialogue */
volatile LONG g_sayApplying = 0;       /* set only around our own call in ApplyRemoteSay (main thread) */

/* THE TELL (src/common/talkwire.h): the call of one of the engine's public functions this game is making only so that other mods listening
   to it hear of a line. kind is set around that call (TkTellCall, MAIN THREAD); this mod's own hook of the function notes the arrival and
   returns. Another thread's call, another line or another Dialogue is never taken for it. */
const LONG kTellIdle = 0, kTellActions = 1, kTellSay = 2;
struct TellNow { volatile LONG kind; void* dlg; void* line; DWORD tid; int arrived; };
TellNow g_tellNow;   /* zero-initialised: idle */
int TellArrived(LONG kind, void* dlg, void* line)
{
    if (g_tellNow.kind != kind || dlg != g_tellNow.dlg || line != g_tellNow.line || ::GetCurrentThreadId() != g_tellNow.tid) return 0;
    ++g_tellNow.arrived;
    return 1;
}

volatile LONG64 g_saySent               = 0;   /* MSG_SAY put on the wire for a character this game authors */
volatile LONG64 g_sayTooLong            = 0;   /* an authored line longer than 512 bytes - said here, NOT sent */
volatile LONG64 g_sayPassOffThread      = 0;   /* the engine's own call off the main thread, untouched */
volatile LONG64 g_sayPassNoUid          = 0;   /* a speaker with no uid (unreplicated), untouched */
volatile LONG64 g_sayPassReplay         = 0;   /* a parked line the plugin already handled: said, not re-sent */
volatile LONG64 g_saySendEventBlocked   = 0;   /* a copy's own chat, stopped at Dialogue::sendEvent */
volatile LONG64 g_sayDropClearedLine    = 0;   /* a dropped copy line was the Dialogue's currentLine - cleared */
volatile LONG64 g_sayReplaySent         = 0;   /* owner: a parked line the plugin never handled - sent as new */
volatile LONG64 g_sayReplayDropped      = 0;   /* copy: a parked line the plugin never handled - dropped */
volatile LONG64 g_sayDroppedBlocked     = 0;   /* a MSG_SAY arriving while EngineWritesBlocked() - dropped, never queued */
volatile LONG64 g_sayLocalPuppetDropped = 0;   /* a copy's own engine-chosen line, dropped */
volatile LONG64 g_sayApplied            = 0;   /* an arriving line shown on the copy */
volatile LONG64 g_sayUnknownUid         = 0;   /* arriving: no copy here for that uid, or the sender does not own it */
volatile LONG64 g_sayNoDialogue         = 0;   /* arriving: the copy's Dialogue pointer was not plausible (or say has no address) */
volatile LONG64 g_sayMalformed          = 0;   /* arriving: the payload did not decode */
long long g_sayLogged = 0;

int SayOnMainThread()
{
    const unsigned long m = StoreMainThreadId();
    return (m != 0 && ::GetCurrentThreadId() == (DWORD)m) ? 1 : 0;
}

void* SayReadPtr(const void* base, size_t off)
{
    void* v = 0;
    if (base == 0) return 0;
    __try { v = *(void* const*)((const char*)base + off); }
    __except (EXCEPTION_EXECUTE_HANDLER) { v = 0; }
    return v;
}

int SayPlausiblePtr(const void* p)
{
    const uintptr_t v = (uintptr_t)p;
    if (v < 0x10000 || v >= 0x00007FFFFFFFFFFFull) return 0;
    if (v & 0x7) return 0;
    __try { volatile uintptr_t probe = *(const uintptr_t*)v; (void)probe; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return 1;
}

/* 1 when the write happened.  No C++ object here (C2712). */
int SayWritePtr(void* base, size_t off, void* v)
{
    if (base == 0) return 0;
    __try { *(void**)((char*)base + off) = v; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return 1;
}

/* After a say the plugin handled: if the engine parked the text instead of showing it, remember that THIS
   text on THIS Dialogue is ours, so its replay is recognised. MAIN THREAD. */
void SayMarkIfParked(void* dlg, const std::string& text)
{
    if (SayReadPtr(dlg, kDlgParkedLen) == 0) return;
    g_sayMarks.Mark(dlg, coopsay::SayTextHash(text.data(), text.size()), (unsigned int)text.size());
}

/* A copy's say was dropped. If it was saying the Dialogue's currentLine (sayLine set it just before), that
   line was never shown and must not be advanced from - clear it. Dialogue::update 0x684600 ends the chat on the
   cleared line only while a bubble shows; with no bubble the conversation stays open until CopyOwnEndDrain ends it
   (T-719). Called for a main-thread drop only (kSayActDrop); a dropped parked-line replay leaves the line. */
void SayDropClearLine(void* dlg, void* line)
{
    if (line == 0) return;
    if (SayReadPtr(dlg, kDlgCurLine) != line) return;
    if (SayWritePtr(dlg, kDlgCurLine, 0)) ::InterlockedIncrement64(&g_sayDropClearedLine);
}

void SayLog(const char* dir, unsigned int uid, const std::string& text)
{
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((sw_qd = QuietLogDecide(&s_rlSayLogged, "[SAY]", 0, 0)) == kLogGateDrop) return;
    ++g_sayLogged;
    char b[64];
    std::sprintf(b, " uid=%u len=%u text='", uid, (unsigned int)text.size());
    RateLogOut(sw_qd, std::string("[SAY] ") + dir + b + text.substr(0, 120) + "'");
}

void SaySend(unsigned int uid, const std::string& text, volatile LONG64* sentCounter)
{
    if (text.size() > (size_t)coopsay::kSayMaxText) { ::InterlockedIncrement64(&g_sayTooLong); return; }
    if (net::SendSay(uid, text.data(), text.size()))
    {
        ::InterlockedIncrement64(sentCounter);
        SayLog("->", uid, text);
    }
}

void detour_say(void* dlg, const std::string& text, void* line)
{
    if (TellArrived(kTellSay, dlg, line)) return;   /* a line only told to the mods that listen to this function: its bubble is shown already */
    const int applying = g_sayApplying != 0 ? 1 : 0;
    const int onMain = applying ? 1 : SayOnMainThread();
    unsigned int uid = 0;
    int replay = 0, handled = 0, mine = 0;
    if (!applying && onMain)
    {
        replay = (kDialogueUpdateSayRetRva != 0
                  && (uintptr_t)_ReturnAddress() == g_base + (uintptr_t)kDialogueUpdateSayRetRva) ? 1 : 0;
        void* me = SayReadPtr(dlg, kDlgMe);
        uid = (me != 0) ? FindSpawnedUid(me) : 0;
        if (uid != 0) mine = net::IsUidMine(uid) ? 1 : 0;
        if (uid != 0 && replay)
            handled = g_sayMarks.Take(dlg, coopsay::SayTextHash(text.data(), text.size()), (unsigned int)text.size());
    }
    switch (coopsay::SayClassify(applying, onMain, uid != 0 ? 1 : 0, mine, replay, handled))
    {
    case coopsay::kSayActApply:                     /* our own apply - counted and marked there */
        orig_say(dlg, text, line);
        return;
    case coopsay::kSayActPassOffThread:
        ::InterlockedIncrement64(&g_sayPassOffThread);
        orig_say(dlg, text, line);
        return;
    case coopsay::kSayActPassNoUid:
        ::InterlockedIncrement64(&g_sayPassNoUid);
        orig_say(dlg, text, line);
        return;
    case coopsay::kSayActPassReplay:                /* sent (owner) or applied (copy) when it was first said */
        ::InterlockedIncrement64(&g_sayPassReplay);
        orig_say(dlg, text, line);
        return;
    case coopsay::kSayActSend:
        orig_say(dlg, text, line);
        SayMarkIfParked(dlg, text);
        SaySend(uid, text, &g_saySent);
        return;
    case coopsay::kSayActReplaySend:
        orig_say(dlg, text, line);
        SaySend(uid, text, &g_sayReplaySent);
        return;
    case coopsay::kSayActReplayDrop:
        ::InterlockedIncrement64(&g_sayReplayDropped);
        return;
    default:                                        /* kSayActDrop */
        ::InterlockedIncrement64(&g_sayLocalPuppetDropped);
        SayDropClearLine(dlg, line);
        return;
    }
}

// ===========================================================================================
// CRIMETEST LEVER (crime1, docs/design-crime.md section 2) - a TEST-ONLY dev verb (class b), not player behaviour.
// `crimetest steal` arms one request; the K2 safe point (GameWorld::threadSafeRagdollUpdates 0x7D17E0, combat.cpp - the
// worker thread is paused there, crime2 answer 2) drains it: this game's first OWN player-faction character becomes the
// offender, the nearest character this game does NOT own (a copy), of a non-player, non-peer faction, within 500 u
// becomes the victim, and BountyManager::notifyCrimeWitnessed 0x851F40 (this = offender+0xF0; Faction* against,
// const hand& againstWho, int expiry game seconds, CrimeEnum) is called with 3 STEALING and expiry 20 - what
// assessKidnapping passes (crime2 answer 1). The offender's crime fields are read back (Character +0x148 int crime,
// +0x180 float expiry - crime2 answer 1b) and logged with every input. Witnesses then react through their own senses.
// ===========================================================================================
unsigned long long kNotifyCrimeWitnessedRva = 0; static coop::AddrReg kNotifyCrimeWitnessedRva_reg("NotifyCrimeWitnessed", &kNotifyCrimeWitnessedRva);   /* Steam_1.0.65 0x851F40 */
typedef void (*NotifyCrimeFn)(void* bountyManager, void* againstFaction, const hand& againstWho, int expirySeconds, int crime);
const size_t kCharBountyMgr   = 0xF0;    /* Character -> its BountyManager (embedded) */
const size_t kCharCrimeInt    = 0x148;   /* BountyManager +0x58: committingCrime (int CrimeEnum) */
const size_t kCharCrimeExpiry = 0x180;   /* BountyManager +0x90: crimeExpiry (float, game seconds) */
const size_t kCharHand        = 0x58;    /* the character's own hand; its five id fields at +0x8..+0x18 (H027) */
const int    kCrimeStealing   = 3;
const int    kCrimeExpirySec  = 20;
const float  kCrimeVictimMaxDist = 500.0f;
const float  kCrimeVictimMaxDistFiltered = 3000.0f;   /* crime8: T282 found no victim of any kind within 500 u on either game */
const float  kCrimeWitnessSightUnits = 400.0f;   /* T-746 (fold 3): stealnear's witness test - another character of the victim's
                                                  faction within this distance of the victim counts as in sight of it. 40 m at 10 world
                                                  units a metre (the project's Inferred scale); the engine's own sight range is not read
                                                  (a Guess to tune in a run) */
volatile LONG g_crimeTestPending = 0;    /* armed by the verb (main thread), drained at the safe point (main thread): 1 steal, 2 stealnear, 3 stealplayer, 4 attackplayer, 5 attacknear */
long long g_crimeTestArmed = 0, g_crimeTestDone = 0, g_crimeTestNoOffender = 0, g_crimeTestNoVictim = 0, g_crimeTestNoAddr = 0,
          g_crimeTestFaulted = 0, g_crimeTestBlocked = 0, g_crimeTestEffective = 0;   /* effective: the read-back shows STEALING with a fresh expiry */

int CrimeFactionOf(::Character* c, ::Faction** out)
{
    *out = 0;
    __try { *out = c->getOwnerFactionDirect(); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* rel3: `attacknear` wants a living victim. rel3 (T317): 1 dead, 0 living, -1 the read faulted - the caller still
   refuses an unreadable one (fails closed) but counts it apart from the dead, so a run can tell the two apart. */
int CrimeIsDead(::Character* c)
{
    __try { return c->hasDied() ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* T-746 (fold 3): Character +0x2F8 inSomething (1 bed, 2 cage; nonzero = in a bed, cage or building slot - spawn.cpp
   kCarryInSomethingOff); -1 the read faulted */
int CrimeInSomethingPod(::Character* c)
{
    __try { return *(const int*)((const char*)c + 0x2F8); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int CrimeReadHandFields(::Character* c, unsigned int* w7)
{
    __try { const unsigned int* w = (const unsigned int*)((const char*)c + kCharHand); for (int i = 0; i < 7; ++i) w7[i] = w[i]; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int CrimeCall(NotifyCrimeFn fn, ::Character* offender, ::Faction* f, const hand* h)
{
    __try { fn((char*)offender + kCharBountyMgr, (void*)f, *h, kCrimeExpirySec, kCrimeStealing); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int CrimeReadBack(::Character* c, int* crime, float* expiry)
{
    __try { *crime = *(const int*)((const char*)c + kCharCrimeInt); *expiry = *(const float*)((const char*)c + kCharCrimeExpiry); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}


// ===========================================================================================
// P26 STAGE 0 (.modding/investigations/p26-npc-dialogue.md, 'Staged plan' 0) - MEASUREMENT ONLY, no behaviour change.
// The engine's two conversation starters are detoured to LOG and COUNT who starts a conversation with whom, on which event,
// and whether the reply window would open. Each detour calls the ORIGINAL first, with the same arguments, and returns its
// result unchanged; only then does it read and log.
//   Dialogue::startConversation 0x683500 (bool; Dialogue*, Character* who, DialogLineData* line, EventTriggerEnum, bool) -
//     sendEvent's road for every event but 1 (683f00:100-126, Read);
//   Dialogue::startPlayerConversation 0x683890 (bool; Dialogue*, Character* who, DialogLineData* line) - event 1 only, and
//     the one starter that calls setInDialog(true), i.e. opens the reply window (the file's Q1 step 3, Confirmed call scan).
// The event of a start is the event of the sendEvent call it runs inside (detour_sendEvent keeps it, main thread); a start
// outside any sendEvent logs ev=direct. The kinds of the speaker and the target: coopsay::TalkTargetKind (saywire.h).
// Replies: Dialogue +0x238 is the std::vector of reply ids listPlayerReplies 0x67F6A0 fills (67f6a0:46 clears it, :177 tests
// begin == end, Read). After startPlayerConversation it is this start's list (its sayLine takes the GUI branch - conversation
// type 1, Read); after startConversation it is fresh only for a GUI-branch line, so there it is logged (replyVec) and not
// counted. windowWouldOpen = startPlayerConversation returned true with a current line and at least one reply - the
// condition 683890 opens the window on (Read); the distance gate inside it is already in the return value.
// ===========================================================================================
typedef unsigned long long (*StartConvFn)(void* dlg, void* who, void* line, int ev, char force);
typedef unsigned long long (*StartPlayerConvFn)(void* dlg, void* who, void* line);
StartConvFn       orig_startConv = 0;
StartPlayerConvFn orig_startPlayerConv = 0;
int g_startConvHook = 0;          /* 1 installed, -1 AddHook FAILED, -2 no table address, 0 not tried */
int g_startPlayerConvHook = 0;    /* same states */
const size_t kDlgReplyBegin = 0x238;   /* Dialogue: std::vector<std::string> reply ids - begin (67f6a0:177) */
const size_t kDlgReplyEnd   = 0x240;   /* ... end */
const float kTalkNearMax = 3000.0f;           /* talktest near: the file's lever radius */
int g_talkCurEvent = -1;          /* MAIN THREAD: the event of the sendEvent call running now (-1 none) */
int g_talkLever = 0;              /* MAIN THREAD: 1 only around talktest's own sendEvent call */
int g_talkSightCall = 0;          /* MAIN THREAD: 1 only around talksight's own sendEvent call (P26 stage 6): its STARTED lines are always logged */
long long g_talkCalls = 0, g_talkStarted = 0, g_talkWithCopy = 0, g_talkWithMine = 0, g_talkWithNpc = 0, g_talkNoTarget = 0,
          g_talkWindow = 0, g_talkBySpeakerCopy = 0, g_talkPlayerStarts = 0, g_talkDirect = 0, g_talkNotStarted = 0,
          g_talkNoLine = 0, g_talkLeverStarts = 0, g_talkStartLogged = 0, g_talkMissLogged = 0;
volatile LONG64 g_talkOffThread = 0;   /* a start off the main thread: the original ran, nothing read */
long long g_talkByEvent[coopsay::kTalkEventBuckets];     /* started conversations, by event (zero-initialised) */
long long g_copyEvByEvent[coopsay::kTalkEventBuckets];   /* sendEventWouldBlock split by event (a copy's own sendEvent) */

/* P26 stage 0 fold 1 (T631): OFF-THREAD STARTS. T631 counted ~22,000 starter calls per 10 min OFF the main thread on the host (437
   on the client) and read nothing from them, so natural play was invisible. Off the main thread the detours now record PLAIN
   VALUES only - the Dialogue, its speaker pointer (Dialogue +0x150: one SEH-guarded read of the object the engine has just used
   on this very thread), the target pointer, the line pointer, the event, the thread id - and count started / not-started by
   event with Interlocked ops. A STARTED call goes into a fixed lock-free ring (no lock, no allocation, no log). The K2 safe point
   (TalkTestDrain: main thread, worker paused) drains the ring and classifies each entry with TalkKindOf ONLY after each pointer
   checks out as a live character - the uid registry maps it back to itself (FindSpawnedUid -> FindSpawned, address compares) or
   it is a member of GameWorld's character update list - and a speaker must still own that Dialogue (Character +0x280). A pointer
   that passes neither is counted 'stale' and never dereferenced. startConversation's event is its own argument; an off-thread
   startPlayerConversation takes its event from a per-thread (TLS) slot that detour_sendEvent sets around its OFF-thread call
   (g_talkCurEvent is main-thread only). */
const LONG kTalkOffRing = 1024;                 /* ring slots; a power of two */
const int kTalkOffKinds = 7;                    /* coopsay::TalkTargetKind 0..5, then 6 = stale (not a live character at the drain) */
struct TalkOffEntry { volatile LONG state; int ev; int player; unsigned long tid; void* dlg; void* me; void* who; void* line; };   /* state: 0 free, 1 writing, 2 ready */
struct TalkOffItem { int ev; int player; unsigned long tid; void* dlg; void* me; void* who; void* line; };   /* one drained entry (MAIN THREAD) */
TalkOffEntry g_talkOffRing[kTalkOffRing];
volatile LONG g_talkOffHead = 0;                /* producers' claim counter (wraps; masked) */
volatile LONG g_talkOffPending = 0;             /* entries marked ready, not yet drained */
volatile DWORD g_talkTls = TLS_OUT_OF_INDEXES;  /* per thread: 1 + the event of this thread's running sendEvent, 0 none */
volatile LONG g_talkOffTid = 0;                 /* the first thread an off-thread start ran on */
volatile LONG64 g_talkOffStarted = 0, g_talkOffNotStarted = 0, g_talkOffNoLine = 0, g_talkOffWhoNull = 0, g_talkOffPlayerCalls = 0,
                g_talkOffOtherTid = 0, g_talkOffDropped = 0, g_talkOffStartedDirect = 0, g_talkOffNotStartedDirect = 0;
volatile LONG64 g_talkOffStartedByEvent[coopsay::kTalkEventBuckets];      /* off-thread STARTED, by event */
volatile LONG64 g_talkOffNotStartedByEvent[coopsay::kTalkEventBuckets];   /* off-thread not started, by event */
long long g_talkOffDrained = 0, g_talkOffStale = 0, g_talkOffStartLogged = 0, g_talkOffTidLogged = 0;   /* MAIN THREAD */
long long g_talkOffByTarget[kTalkOffKinds];     /* MAIN THREAD: drained off-thread starts by the target's kind */
long long g_talkOffBySpeaker[kTalkOffKinds];    /* MAIN THREAD: ... by the speaker's kind */

/* P26 stage 0 fold 1: the event of THIS thread's running sendEvent (-1 none, or no TLS slot). Keeps the thread's last error. */
int TalkOffThreadEvent()
{
    const DWORD ti = g_talkTls;
    if (ti == TLS_OUT_OF_INDEXES) return -1;
    const DWORD le = ::GetLastError();
    const uintptr_t v = (uintptr_t)::TlsGetValue(ti);
    ::SetLastError(le);
    return v == 0 ? -1 : (int)(unsigned int)(v - 1);
}

/* P26s6 ARRIVAL PROBE (T714, log-only). SEEK_AND_TALK_AND_SEND_SIGNAL (0x66; also 0x9F / 0xA1) is the action class
   Task_TalktoPlayer (Steam 1.0.65, Confirmed bytes: task factory 0x32EB90 byte table 0x3303C8[0x65] = case 0x2B -> ctor
   0x335D70, vtable 0x16BDB60 = {dtor 0x33E610, startAction 0x34C540, runAction 0x34C760, endAction ret, 0x32DEA0}).
   startAction (Read 34c540): event = the task owner's OrdersReceiver flag (+0x650 -> +0x20 -> +0x264; 0 -> 1), mapped by
   0x335DC0 (9 -> 0x11 when the target is inside), then Dialogue::sendEvent(owner +0x280, target, event) through THIS entry
   (call at 0x34C6B4); a false result ends the task. runAction (Read 34c760) sends 0x3C (give up) via 0x6845E0 and repeats
   event 9. So every arrival passes here: counted by event (any thread, Interlocked only), and the last event-1 call kept
   in one slot (g_arrBusy guards it: a writer that loses the race is only counted) for the K2 safe point to log. */
const int kArrEvN = 4;
const int kArrEvs[kArrEvN] = { 1, 9, 0x11, 0x3C };
volatile LONG64 g_arrCalls[kArrEvN], g_arrTrue[kArrEvN];
struct ArrSlot { void* dlg; void* who; unsigned long long retRva; int result; unsigned long tid; };
ArrSlot g_arrLast;                /* written / read only while holding g_arrBusy */
volatile LONG g_arrBusy = 0;      /* 0 free, 1 held */
volatile LONG g_arrSeq = 0;       /* bumped after each event-1 slot write */
/* ANY THREAD. No lock, no allocation, no log; GetCurrentThreadId does not touch the last-error value. */
static void TkArrNote(void* dlg, void* who, int what, bool r, void* ret)
{
    int i = -1;
    for (int k = 0; k < kArrEvN; ++k) if (kArrEvs[k] == what) { i = k; break; }
    if (i < 0) return;
    ::InterlockedIncrement64(&g_arrCalls[i]);
    if (r) ::InterlockedIncrement64(&g_arrTrue[i]);
    if (what != 1) return;
    if (::InterlockedCompareExchange(&g_arrBusy, 1, 0) != 0) return;
    g_arrLast.dlg = dlg; g_arrLast.who = who; g_arrLast.result = r ? 1 : 0; g_arrLast.tid = ::GetCurrentThreadId();
    g_arrLast.retRva = (g_base != 0 && (uintptr_t)ret > g_base) ? (unsigned long long)((uintptr_t)ret - g_base) : 0;
    ::InterlockedIncrement(&g_arrSeq);
    ::InterlockedExchange(&g_arrBusy, 0);
}

/* T-726: ONE TALK ORDER of this game's player - Dialogue::sendEvent event 1 with this game's own player-faction character as `who`
   (the test TkP25Intercept makes) - and what became of it. detour_sendEvent points this thread's TLS slot at a TkOrderCtx on its
   stack for the call (SendEventOrder); the road the click takes writes into it: detour_startPlayerConv (reached, with a line or not,
   started, or refused by this game's camera gate) and TkP25Intercept / TkP25Queue (taken for the NPC's game as a REQUEST, the click
   ring full, the same click already waiting). After the call the plain values go into a fixed lock-free ring (no lock, no
   allocation, no log) and the K2 safe point writes one throttled line per order (TalkOrderDrain). */
struct TkOrderCtx { void* dlg; int set; int reached; int hadLine; int started; float gateDist;   /* set: a cooptalk::kTalkOrder* the road wrote, 0 none */
#ifdef SW_DEV_BUILD
// PROBE-START: P213
    LONG p213Order;   /* PROBE P213: this order's number - its traced lines are matched on it, so a dropped order's lines never join the next one */
// PROBE-END: P213
#endif
};
#ifdef SW_DEV_BUILD
// PROBE-START: P213
volatile LONG g_p213OrderSeq = 0;   /* PROBE P213: the last talk order number given (this game's player's orders and the other player's P25 requests) */
// PROBE-END: P213
#endif
volatile DWORD g_tkOrderTls = TLS_OUT_OF_INDEXES;
const LONG kTkOrderRing = 32;   /* a power of two */
struct TkOrderEntry { volatile LONG state; void* dlg; void* me; void* who; unsigned int nuid, tuid; unsigned long tid;
                      int set, reached, hadLine, started, busyCopy, convEv; float gateDist; unsigned long long site;   /* state: 0 free, 1 writing, 2 ready */
#ifdef SW_DEV_BUILD
// PROBE-START: P213
                      LONG p213Order;   /* PROBE P213: the order's number (TkOrderCtx) */
// PROBE-END: P213
#endif
};
struct TkOrderItem { void* dlg; void* me; void* who; unsigned int nuid, tuid; unsigned long tid;
                     int set, reached, hadLine, started, busyCopy, convEv; float gateDist; unsigned long long site;   /* one drained entry (MAIN THREAD) */
#ifdef SW_DEV_BUILD
// PROBE-START: P213
                     LONG p213Order;   /* PROBE P213: the order's number (TkOrderCtx) */
// PROBE-END: P213
#endif
};
TkOrderEntry g_tkOrderRing[kTkOrderRing];
volatile LONG g_tkOrderHead = 0, g_tkOrderPending = 0;
volatile LONG64 g_tkOrders = 0, g_tkOrderDropped = 0;
/* what TkP25Drain did with the clicks of the current safe point (MAIN THREAD): kind 1 REQUEST sent (reqId), 2 not requested (why),
   3 the NPC was this game's after all - the engine's own start ran (started) */
struct TkOrderP25 { void* dlg; int kind; unsigned int reqId; int why; int started; };
const int kTkOrderP25Max = 8;
TkOrderP25 g_tkOrderP25[kTkOrderP25Max];
int g_tkOrderP25N = 0;
int TkOrderIsMine(void* who);                                     /* below, beside TkWindowDlg */
void TkOrderFinish(const TkOrderCtx* oc, void* dlg, void* who, void* ret);   /* below, beside TkWindowDlg */

/* T-726: this thread's running talk order, 0 none. ANY THREAD; the thread's last error kept. */
TkOrderCtx* TkOrderCur()
{
    const DWORD ti = g_tkOrderTls;
    if (ti == TLS_OUT_OF_INDEXES) return 0;
    const DWORD le = ::GetLastError();
    TkOrderCtx* const x = (TkOrderCtx*)::TlsGetValue(ti);
    ::SetLastError(le);
    return x;
}

/* T-726: the click's road names its outcome on the running order of this Dialogue (the first one written stands). ANY THREAD. */
void TkOrderSetFor(void* dlg, int outcome, float dist)
{
    TkOrderCtx* const oc = TkOrderCur();
    if (oc != 0 && oc->dlg == dlg && oc->set == 0) { oc->set = outcome; oc->gateDist = dist; }
}

/* T-726: TkP25Drain keeps what it did with a click, for the talk-order line of the same safe point. MAIN THREAD. */
void TkOrderP25Note(void* dlg, int kind, unsigned int reqId, int why, int started)
{
    if (g_tkOrderP25N >= kTkOrderP25Max) return;
    TkOrderP25& p = g_tkOrderP25[g_tkOrderP25N++];
    p.dlg = dlg; p.kind = kind; p.reqId = reqId; p.why = why; p.started = started;
}

/* P3-b, now P3-c below: a copy's own sendEvent runs and is counted (sendEventWouldBlock), never blocked. T-726: the body of
   detour_sendEvent; arrRet = the engine call site detour_sendEvent read. */
static bool SendEventRun(void* dlg, void* who, int what, void* arrRet)
{
    if (SayOnMainThread() != 0)
    {
        void* me = SayReadPtr(dlg, kDlgMe);
        const unsigned int uid = (me != 0) ? FindSpawnedUid(me) : 0;
        const int puppet = (uid != 0 && !net::IsUidMine(uid)) ? 1 : 0;
        /* COUNT, DO NOT BLOCK. The event runs for a copy too, because event 1 (the player's talk to the copy) and the slave
           hand-over lines need the engine's road, and which line an event starts is known only once the engine has chosen it. What a
           copy's own line would DO is decided per line at _doActions 0x67FAD0 (TalkCopyLineRefused): a guard's reaction to a
           crime committed here happens on the guard's own game, which the crime reaches as MSG_CRIME, and a prisoner freed here
           is told to its own game by FreedNoteEvent. The copy's LINE is dropped at say() (the backstop) - its current line
           cleared when the dropped say is sayLine's own main-thread call (a dropped parked-line replay leaves it) - so it
           does not invent a bubble; the conversation it leaves open is ended at the next safe point (T-719,
           CopyOwnEndDrain - the engine ends one only by a showing bubble's timers). The counter keeps its name and measures
           the events the rule WOULD block. */
        if (!coopsay::SendEventAllowed(puppet, what))
        {
            ::InterlockedIncrement64(&g_saySendEventBlocked);
            ++g_copyEvByEvent[coopsay::TalkEventBucket(what)];   /* P26 stage 0: the same count, split by event */
        }
        /* P26 stage 0: the starters below log the event they run under; nested sendEvents restore the outer one */
        const int prevEv = g_talkCurEvent;
        g_talkCurEvent = what;
        const bool r = orig_sendEvent(dlg, who, what);
        g_talkCurEvent = prevEv;
        TkArrNote(dlg, who, what, r, arrRet);   /* P26s6 arrival probe */
        return r;
    }
    /* P26 stage 0 fold 1: off the main thread only this thread's own TLS slot is set (and restored), so an off-thread
       startPlayerConversation knows its event. Same arguments, same result; the thread's last-error value is kept. */
    const DWORD ti = g_talkTls;
    if (ti == TLS_OUT_OF_INDEXES)
    {
        const bool r0 = orig_sendEvent(dlg, who, what);
        TkArrNote(dlg, who, what, r0, arrRet);   /* P26s6 arrival probe */
        return r0;
    }
    DWORD le = ::GetLastError();
    void* const prevSlot = ::TlsGetValue(ti);
    ::TlsSetValue(ti, (void*)((uintptr_t)(unsigned int)what + 1));
    ::SetLastError(le);
    const bool r = orig_sendEvent(dlg, who, what);
    le = ::GetLastError();
    ::TlsSetValue(ti, prevSlot);
    ::SetLastError(le);
    TkArrNote(dlg, who, what, r, arrRet);   /* P26s6 arrival probe (keeps the last-error value) */
    return r;
}

#ifdef SW_DEV_BUILD
// PROBE-START: P214
void P214NoteEvent(void* dlg, void* who, int what);   /* PROBE P214: below, after P213 */
void P214NoteStart(int player, void* dlg, void* who, void* line, int ev, unsigned long long ret, int off);
// PROBE-END: P214
#endif

/* T-726: a talk order of this game's player runs with this thread's order context set and ALWAYS restored (__finally: a fault inside
   the engine's call propagates exactly as before and never leaves the slot pointing at a dead stack frame); its plain values go to
   the ring after the call. ANY THREAD; no C++ object (C2712); the thread's last error kept. */
static bool SendEventOrder(void* dlg, void* who, int what, void* arrRet)
{
    TkOrderCtx oc;
    oc.dlg = dlg; oc.set = 0; oc.reached = 0; oc.hadLine = 0; oc.started = 0; oc.gateDist = -1.0f;
#ifdef SW_DEV_BUILD
// PROBE-START: P213
    oc.p213Order = ::InterlockedIncrement(&g_p213OrderSeq);   /* the order's number, given as its scope opens */
// PROBE-END: P213
#endif
    const DWORD ti = g_tkOrderTls;
    const DWORD le0 = ::GetLastError();
    void* const prevOc = ::TlsGetValue(ti);
    ::TlsSetValue(ti, &oc);
    ::SetLastError(le0);
    bool r = false;
    __try { r = SendEventRun(dlg, who, what, arrRet); }
    __finally
    {
        const DWORD le1 = ::GetLastError();
        ::TlsSetValue(ti, prevOc);
        ::SetLastError(le1);
    }
    TkOrderFinish(&oc, dlg, who, arrRet);
    return r;
}

/* T-980: A COPY FREED BY THIS GAME'S CHARACTER. The engine raises the unlock event 0xD on a prisoner when a release or a pick ends
   (the release task 0x357040, the pick task 0x359100), usually on its AI thread. The release task opens the cage's lock before it
   raises the event and takes the prisoner out of the cage after it; the event's own handling opens no lock. On a COPY (a prisoner
   another game runs) the event still runs here as before - the copy's line is dropped at say(), and the escape its line may give
   is not carried out by the copy (the copy gate skips a copy's AI decisions, ai_spike.cpp) - so without this the
   prisoner's owner never learns of the freeing. FreedNoteEvent (ANY THREAD) keeps the event, the prisoner's uid and the freer's as
   plain numbers in a ring under one leaf lock; FreedSendDrain (MAIN THREAD, the K2 safe point) sends each to the prisoner's owner as
   kPrisonFreed, and the owner raises the event on its own prisoner (spawn.cpp FreedInDrain -> FreedRaiseEvent). */
cooprison::PrisonNoteRing g_freedRing;   /* under g_freedLock */
SRWLOCK g_freedLock = SRWLOCK_INIT;
volatile LONG64 g_freedNoted = 0;
long long g_freedSent = 0, g_freedSendFailed = 0, g_freedStale = 0, g_freedBlocked = 0, g_freedLostLogged = 0;   /* MAIN THREAD */

/* ANY THREAD, from detour_sendEvent before the engine's call: address compares (FindSpawnedUid), the lock-free owned mirror and
   plain field reads of the copy under SEH (FreedCageFactsPod: whether it sits in a cage, and the hand naming the cage - the release
   task takes it out of the cage before the main thread sends) only; the thread's last error kept. */
void FreedNoteEvent(void* dlg, void* who, int what)
{
    if (what != cooprison::kPrisonEvUnlock || dlg == 0 || who == 0) return;
    const DWORD le = ::GetLastError();
    void* const spk = SayReadPtr(dlg, kDlgMe);
    const unsigned int su = (spk != 0) ? FindSpawnedUid(spk) : 0u;
    const unsigned int fu = FindSpawnedUid(who);
    if (cooprison::FreedForward(what, su, su != 0 && net::IsUidMineAnyThread(su), fu, fu != 0 && net::IsUidMineAnyThread(fu)))
    {
        cooprison::PrisonNote n;
        n.ev = what; n.uid = su; n.freerUid = fu; n.nActs = 0; n.actTotal = 0;
        n.cagedAtEvent = FreedCageFactsPod(spk, n.cageHand);   /* su != 0: spk is the copy */
        ::AcquireSRWLockExclusive(&g_freedLock);
        const bool ok = cooprison::PrisonNotePush(&g_freedRing, n);
        ::ReleaseSRWLockExclusive(&g_freedLock);
        if (ok) ::InterlockedIncrement64(&g_freedNoted);
    }
    ::SetLastError(le);
}

/* MAIN THREAD, the K2 safe point (TalkTestDrain): each noted freeing checked again on the main thread's own tables (still a copy
   here, the freer still this game's) and sent to the prisoner's owner. Every record not sent is counted and logged. Before each,
   the lock watch's check of that copy runs now (spawn.cpp RestraintCheckNow): any lock-open request it makes for the copy's
   shackles or cage goes to the owner first on the same road, so the owner applies it before it applies the freeing; the locks
   that check read open go in the message's lock byte, and the owner raises only when each of them reads open there too. A cage
   the event found the copy in, with its lock open, is added after that check (spawn.cpp FreedCageAtEventSend): by now the release
   task has taken the copy out of the cage, so the check no longer sees it. */
void FreedSendDrain()
{
    cooprison::PrisonNote batch[cooprison::kPrisonNoteCap];
    ::AcquireSRWLockExclusive(&g_freedLock);
    const int n = cooprison::PrisonNoteTake(&g_freedRing, batch, cooprison::kPrisonNoteCap);
    const long long lost = g_freedRing.lost;
    ::ReleaseSRWLockExclusive(&g_freedLock);
    if (lost != g_freedLostLogged)
    {
        char e[200];
        _snprintf_s(e, sizeof(e), _TRUNCATE, "[PRISON] freed: %lld unlock event(s) on a copy were not kept (ring full, %d) - not sent to the prisoner's owner",
                    lost - g_freedLostLogged, cooprison::kPrisonNoteCap);
        ErrorLog(std::string(e));
        g_freedLostLogged = lost;
    }
    if (n == 0) return;
    const bool blocked = EngineWritesBlocked();
    for (int i = 0; i < n; ++i)
    {
        const cooprison::PrisonNote& x = batch[i];
        char b[300];
        if (blocked)
        {
            ++g_freedBlocked;
            _snprintf_s(b, sizeof(b), _TRUNCATE, "[PRISON] freed uid=%u freer=%u NOT sent: the world is loading or tearing down", x.uid, x.freerUid);
            DebugLog(std::string(b));
            continue;
        }
        if (FindSpawned(x.uid) == 0 || net::IsUidMine(x.uid) || !net::IsUidMine(x.freerUid))
        {
            ++g_freedStale;
            _snprintf_s(b, sizeof(b), _TRUNCATE, "[PRISON] freed uid=%u freer=%u NOT sent: the prisoner is no longer another game's copy here, or the freer is no longer ours",
                        x.uid, x.freerUid);
            DebugLog(std::string(b));
            continue;
        }
        const unsigned char openNow = RestraintCheckNow(x.uid);   /* this copy's lock-open requests first, on the same road; the locks read open now */
        int cageAtEvent = cooprison::kFreedCageNone;
        const unsigned char open = FreedCageAtEventSend(x.uid, x.cagedAtEvent, x.cageHand, openNow, &cageAtEvent);   /* the cage the event found */
        cooprison::PrisonMsg m;
        m.uid = x.uid; m.kind = cooprison::kPrisonFreed; m.freerUid = x.freerUid; m.freedLocks = open;
        m.freedLeft = FreedCopyLeftCageNow(x.uid, x.cagedAtEvent);   /* T-1296 review M1: a release took the copy out; a pick left it in */
        const bool ok = net::SendPrison(m);
        if (ok) ++g_freedSent; else ++g_freedSendFailed;
        _snprintf_s(b, sizeof(b), _TRUNCATE, "[PRISON] freed uid=%u freer=%u ev=0x%X readOpen[shackles,cage]=%d,%d cageAtEvent=%s locks[shackles,cage]=%d,%d copyLeftCage=%d %s",
                    x.uid, x.freerUid, (unsigned int)x.ev, openNow & 1, (openNow >> 1) & 1, cooprison::FreedCageName(cageAtEvent), open & 1, (open >> 1) & 1, (int)m.freedLeft,
                    ok ? "sent to the prisoner's owner (the engine's unlock event on our copy)" : "NOT sent: no road to the prisoner's owner");
        if (ok) DebugLog(std::string(b)); else ErrorLog(std::string(b));
    }
}


bool detour_sendEvent(void* dlg, void* who, int what)
{
    void* const arrRet = _ReturnAddress();   /* P26s6 arrival probe: the engine call site (the thunk is a plain jmp) */
    coop::CrimeNoteWitnessEvent(what, who);   /* [CRIME] REPORT witnessEvents: the crime witness events this game's engine raises */
#ifdef SW_DEV_BUILD
    if (what == 0x11 || what == 0x3A) coop::CrimeWitnessSeenNote(what, dlg != 0 ? SayReadPtr(dlg, kDlgMe) : 0, who);
// PROBE-START: P214
    P214NoteEvent(dlg, who, what);   /* log only: event 0xD, or an event on a watched character, noted for the main thread */
// PROBE-END: P214
#endif
    FreedNoteEvent(dlg, who, what);   /* T-980: an unlock event on a copy, freed by this game's character - for the prisoner's owner */
    if (what == 1 && dlg != 0 && who != 0 && g_tkOrderTls != TLS_OUT_OF_INDEXES && TkOrderIsMine(who))   /* T-726: this game's player's talk order */
        return SendEventOrder(dlg, who, what, arrRet);
    return SendEventRun(dlg, who, what, arrRet);
}

/* P26 stage 0: the character's display name (at most 47 bytes) into out[48]; '-' no character, '?' unreadable. No C++ object
   here (C2712). */
void TalkName(::Character* c, char* out)
{
    out[0] = '-'; out[1] = 0;
    if (c == 0) return;
    out[0] = '?';
    if (SayPlausiblePtr(c) == 0) return;
    __try
    {
        const std::string& s = c->shownName;
        size_t n = s.size();
        if (n > 47) n = 47;
        std::memcpy(out, s.c_str(), n);
        out[n] = 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = '?'; out[1] = 0; }
}

/* P26 stage 0: the kind of one character (coopsay::TalkTargetKind) and its uid (0 = not replicated). MAIN THREAD. */
int TalkKindOf(::Character* c, unsigned int* uidOut)
{
    *uidOut = 0;
    if (c == 0) return coopsay::TalkTargetKind(0, 0, 0, 0, 0, 0);
    ::Faction* f = 0;
    const int fr = (SayPlausiblePtr(c) != 0 && CrimeFactionOf(c, &f) && f != 0) ? 1 : 0;
    const unsigned int u = FindSpawnedUid(c);
    *uidOut = u;
    return coopsay::TalkTargetKind(1, fr, (fr && IsPlayerFaction(f)) ? 1 : 0, (fr && IsPeerFaction(f)) ? 1 : 0,
                                   u != 0 ? 1 : 0, (u != 0 && net::IsUidMine(u)) ? 1 : 0);
}

/* P26 stage 0: the number of reply ids in Dialogue +0x238; -1 when the vector does not read as one. */
int TalkReplyCount(void* dlg)
{
    const char* b = (const char*)SayReadPtr(dlg, kDlgReplyBegin);
    const char* e = (const char*)SayReadPtr(dlg, kDlgReplyEnd);
    if (b == 0 && e == 0) return 0;
    if (b == 0 || e < b) return -1;
    const size_t bytes = (size_t)(e - b);
    if (bytes % sizeof(std::string) != 0 || bytes / sizeof(std::string) > 256) return -1;
    return (int)(bytes / sizeof(std::string));
}

/* T-719: A COPY'S OWN CONVERSATION. A copy (an NPC the other game drives, or the other player's character) that starts a conversation
   by itself - a crime witness's reaction, usually on the AI thread - has its line dropped by say() here (the owner's game shows it),
   so no bubble shows, and the engine, which ends a conversation only by the line timers of a showing bubble (Dialogue::update,
   +0x228), never ends it: the Dialogue stays busy for good, refuses every later event but 1, and refuses the owner's forwarded PROMPT.
   Each such start is queued here (MAIN THREAD: TalkNote, TalkOffDrain) and ended with the engine's own endDialogue(dlg, true) at the
   next safe point while live reads still show that conversation and nothing of ours holds it (CopyOwnEndDrain). The start itself
   always runs; its lines' actions do not (TalkCopyLineRefused) - the character's own game reacts. A refused line whose
   conversation is not waiting here is queued too (CopyLineDrain), so none stays open. */
struct CopyOwnEntry { void* dlg; void* me; unsigned int uid; int ev; unsigned int queuedMs; int bubbleSeen; };   /* queuedMs: when its start was queued (GetTickCount); bubbleSeen: already kept once for a showing bubble */
const size_t kCopyOwnCap = 64;
std::vector<CopyOwnEntry> g_copyOwn;   /* MAIN THREAD */
long long g_copyOwnQueued = 0, g_copyOwnEnded = 0, g_copyOwnNotBusy = 0, g_copyOwnBubble = 0, g_copyOwnChanged = 0, g_copyOwnHeld = 0,
          g_copyOwnGone = 0, g_copyOwnFull = 0, g_copyOwnPromptYield = 0, g_copyOwnBubbleWait = 0, g_copyOwnTeardown = 0;
/* MAIN THREAD. A newer start on a Dialogue already waiting replaces that entry (its age starts again); a full list counts the new one
   (full) and drops it. */
static void CopyOwnQueue(void* dlg, void* me, unsigned int uid, int ev)
{
    for (size_t k = 0; k < g_copyOwn.size(); ++k)
        if (g_copyOwn[k].dlg == dlg)
        {
            g_copyOwn[k].me = me; g_copyOwn[k].uid = uid; g_copyOwn[k].ev = ev;
            g_copyOwn[k].queuedMs = (unsigned int)::GetTickCount(); g_copyOwn[k].bubbleSeen = 0;
            ++g_copyOwnQueued;
            return;
        }
    if (g_copyOwn.size() >= kCopyOwnCap) { ++g_copyOwnFull; return; }
    CopyOwnEntry e;
    e.dlg = dlg; e.me = me; e.uid = uid; e.ev = ev; e.queuedMs = (unsigned int)::GetTickCount(); e.bubbleSeen = 0;
    g_copyOwn.push_back(e);
    ++g_copyOwnQueued;
}
/* MAIN THREAD (CopyOwnEndDrain). An entry kept for a showing bubble goes back on the list - unless a newer start on the same Dialogue
   was queued meanwhile (that one stands) or the list is full (counted as full, dropped). */
static void CopyOwnRequeue(const CopyOwnEntry& e)
{
    for (size_t k = 0; k < g_copyOwn.size(); ++k)
        if (g_copyOwn[k].dlg == e.dlg) return;
    if (g_copyOwn.size() >= kCopyOwnCap) { ++g_copyOwnFull; return; }
    g_copyOwn.push_back(e);
}

/* MAIN THREAD (CopyLineDrain). A refused line's conversation: queued unless its Dialogue already waits (its start's entry stands). */
static void CopyOwnQueueIfNew(void* dlg, void* me, unsigned int uid, int ev)
{
    for (size_t k = 0; k < g_copyOwn.size(); ++k)
        if (g_copyOwn[k].dlg == dlg) return;
    CopyOwnQueue(dlg, me, uid, ev);
}

/* P26 stage 0: one start, AFTER the original ran. player = startPlayerConversation. MAIN THREAD. Reads and counts; T-719: a copy's own
   start is queued for the safe point's end (CopyOwnQueue). */
void TalkNote(int player, void* dlg, void* who, void* line, int ev, unsigned long long ret)
{
#ifdef SW_DEV_BUILD
// PROBE-START: P214
    P214NoteStart(player, dlg, who, line, ev, ret, 0);   /* log only: a start on a watched character or with event 0xD */
// PROBE-END: P214
#endif
    const int started = (ret & 0xFF) != 0 ? 1 : 0;
    int sw_qdT = kLogGateWrite;   /* T-1546 e: the talktest / talksight lines are always written */
    ++g_talkCalls;
    if (!started)
    {
        ++g_talkNotStarted;
        if (line == 0) { ++g_talkNoLine; return; }   /* _chooseDialog found no line - the common case, never logged */
        if (!g_talkLever && (sw_qdT = QuietLogDecide(&s_rlTalkMissLines, "[TALK] not-started", 0, 0)) == kLogGateDrop) return;   /* T-1546 e */
    }
    ::Character* me = (::Character*)SayReadPtr(dlg, kDlgMe);
    unsigned int suid = 0, tuid = 0;
    const int sk = TalkKindOf(me, &suid);
    const int tk = TalkKindOf((::Character*)who, &tuid);
    const int replies = TalkReplyCount(dlg);
    const void* cur = SayReadPtr(dlg, kDlgCurLine);
    const int window = (player && started && cur != 0 && replies > 0) ? 1 : 0;
    if (started)
    {
        ++g_talkStarted;
        if (player) ++g_talkPlayerStarts;
        if (g_talkLever) ++g_talkLeverStarts;
        if (tk == coopsay::kTalkTargetPartnerCopy) ++g_talkWithCopy;
        else if (tk == coopsay::kTalkTargetMine) ++g_talkWithMine;
        else if (tk == coopsay::kTalkTargetNpcMine || tk == coopsay::kTalkTargetNpcCopy) ++g_talkWithNpc;
        else ++g_talkNoTarget;
        if (sk == coopsay::kTalkTargetNpcCopy) ++g_talkBySpeakerCopy;
        if (window) ++g_talkWindow;
        if (ev < 0) ++g_talkDirect; else ++g_talkByEvent[coopsay::TalkEventBucket(ev)];
        if (!player && me != 0 && (sk == coopsay::kTalkTargetNpcCopy || sk == coopsay::kTalkTargetPartnerCopy)) CopyOwnQueue(dlg, me, suid, ev);   /* T-719 */
        if (!g_talkLever && !g_talkSightCall && (sw_qdT = QuietLogDecide(&s_rlTalkStartLines, "[TALK] started", 0, 0)) == kLogGateDrop) return;   /* P26 stage 6: talksight's starts always logged */
        if (!g_talkLever && !g_talkSightCall) ++g_talkStartLogged;
    }
    else if (!g_talkLever) ++g_talkMissLogged;
    char sn[48], tn[48], evs[16], b[640];
    TalkName(me, sn);
    TalkName((::Character*)who, tn);
    if (ev < 0) std::strcpy(evs, "direct"); else std::sprintf(evs, "0x%X", (unsigned int)ev);
    std::sprintf(b, "[TALK] %s %s ev=%s speaker uid=%u %s '%s' -> target uid=%u %s '%s' line=%p %s=%d windowWouldOpen=%d host=%d%s",
                 player ? "startPlayerConversation" : "startConversation", started ? "STARTED" : "not-started", evs,
                 suid, coopsay::TalkTargetName(sk), sn, tuid, coopsay::TalkTargetName(tk), tn, line,
                 player ? "replies" : "replyVec", replies, window, net::SessionIsHost() ? 1 : 0, g_talkLever ? " (talktest)" : (g_talkSightCall ? " (talksight)" : ""));
    RateLogOut(sw_qdT, std::string(b));
}

/* P26 stage 0 fold 1: one start OFF the main thread, AFTER the original ran. Interlocked counts and plain values only - no lock,
   no allocation, no log, and no read of a game object except Dialogue::me of the Dialogue this thread has just used (SEH-guarded).
   Only a STARTED call is queued for the main thread; a full slot is counted (dropped), never waited on. */
void TalkOffNote(int player, void* dlg, void* who, void* line, int ev, unsigned long long ret)
{
#ifdef SW_DEV_BUILD
// PROBE-START: P214
    P214NoteStart(player, dlg, who, line, ev, ret, 1);   /* log only: a start on a watched character or with event 0xD */
// PROBE-END: P214
#endif
    const unsigned long tid = ::GetCurrentThreadId();
    ::InterlockedIncrement64(&g_talkOffThread);
    ::InterlockedCompareExchange(&g_talkOffTid, (LONG)tid, 0);
    if ((unsigned long)g_talkOffTid != tid) ::InterlockedIncrement64(&g_talkOffOtherTid);
    if (player) ::InterlockedIncrement64(&g_talkOffPlayerCalls);
    if (who == 0) ::InterlockedIncrement64(&g_talkOffWhoNull);
    if ((ret & 0xFF) == 0)
    {
        ::InterlockedIncrement64(&g_talkOffNotStarted);
        if (line == 0) ::InterlockedIncrement64(&g_talkOffNoLine);
        if (ev < 0) ::InterlockedIncrement64(&g_talkOffNotStartedDirect);
        else ::InterlockedIncrement64(&g_talkOffNotStartedByEvent[coopsay::TalkEventBucket(ev)]);
        return;
    }
    ::InterlockedIncrement64(&g_talkOffStarted);
    if (ev < 0) ::InterlockedIncrement64(&g_talkOffStartedDirect);
    else ::InterlockedIncrement64(&g_talkOffStartedByEvent[coopsay::TalkEventBucket(ev)]);
    void* const me = SayReadPtr(dlg, kDlgMe);
    const unsigned long slot = (unsigned long)::InterlockedIncrement(&g_talkOffHead) & (unsigned long)(kTalkOffRing - 1);
    TalkOffEntry& e = g_talkOffRing[slot];
    if (::InterlockedCompareExchange(&e.state, 1, 0) != 0) { ::InterlockedIncrement64(&g_talkOffDropped); return; }
    e.ev = ev; e.player = player; e.tid = tid; e.dlg = dlg; e.me = me; e.who = who; e.line = line;
    ::InterlockedExchange(&e.state, 2);   /* a full barrier: the fields above are visible before 'ready' */
    ::InterlockedIncrement(&g_talkOffPending);
}

// ===========================================================================================
// P26 STAGES 1-3 (.modding/investigations/p26-npc-dialogue.md Q3, 'Staged plan' 1-3) - AN NPC'S CONVERSATION WITH THE OTHER
// PLAYER'S CHARACTER OPENS THAT PLAYER'S OWN DIALOGUE WINDOW. MSG_TALK 59 (src/common/talkwire.h): PROMPT / ANSWER / END.
//
// ON THE NPC'S GAME (A). Dialogue::startPlayerConversation 0x683890 - the one starter that opens the window - toward a character
//   of a peer's stand-in faction (IsPeerFaction on RootObject +0x10: one guarded read and pointer compares, any thread) runs
//   EXACTLY as vanilla (the line, the NPC line's own _doActions, the reply list), with the Dialogue MARKED first. A mark is a
//   slot in a fixed lock-free table; Dialogue::setInDialog 0x673C10 does nothing for a marked Dialogue, on or off, called
//   directly or replayed by Dialogue::update from the engine's own off-thread queue (off the main thread setInDialog pushes op 2
//   / 3 onto Dialogue +0x80 and returns: Confirmed bytes 0x673C1D-0x673C8F). So this game's window never opens for the other
//   player's character. Then, ON THE MAIN THREAD, the said line (Dialogue +0x198), its GameData string id (DialogLineData
//   +0x1D8), the NPC text (+0x278), the reply ids (+0x238) and texts (+0x258) go to the character's owner as PROMPT, and the
//   NPC's Dialogue stays in its conversation. The engine's own enders keep working: Dialogue::endDialogue 0x673DA0 on an open
//   forwarded conversation sends END.
//   THREADING: the starters mostly run on the AI thread (T631/T636/T639). Off the main thread the detour only MARKS (Interlocked,
//   no lock, no allocation, no log) and the stage-0 ring carries the start to the K2 safe point (TalkOffDrain, main thread),
//   which checks the pointers are live characters before it reads the conversation and sends. An off-thread endDialogue on an
//   open conversation flips its mark to 'ending' (Interlocked) and the safe point sends END. Nothing touches the GUI or the
//   link off the main thread. A mark whose ring entry was lost is swept after two safe points (the conversation is ended).
//   NOT OURS TO FORWARD (the NPC is a copy or has no uid, the target has no uid or no owning peer, the link is down, the send
//   failed, no reply): the window stays shut and the conversation is ended at the next safe point - the other player's
//   character is never answered for on this game.
// ON THE ADDRESSED CHARACTER'S GAME (B), at the K2 safe point. The NPC's COPY starts the same line (DialogDataManager::getData
//   0x6AE090 on the line's GameData) with B's own character through the ORIGINAL startPlayerConversation, under an apply flag
//   (the NPC line's _doActions is skipped - A ran it: hire.cpp detour_doActions asks TalkSkipDoActions). B's engine opens its
//   OWN window (text, portraits, word swaps, number keys; T-288 keeps it from pausing the session). A reply click
//   (Dialogue::replyClicked(int) 0x683360) on that copy is NOT run: its index and reply id go back as ANSWER and the window stays
//   until END; the window's end (endDialogue, or setInDialog(false), outside our own calls) is ANSWER CLOSED. One mirrored
//   conversation at a time: another PROMPT is answered BUSY.
// STAGE 4 (P26s4). A APPLIES the ANSWER through the engine's own reply path: Dialogue::replyClicked(int) 0x683360 on the NPC's
//   Dialogue with the index of B's reply id in A's OWN list (+0x238), at the K2 safe point - the reply line's _doActions, the next
//   NPC line (replyClicked(string) 0x683170 -> sayLine 0x682F10) and its reply list run exactly as for a local player (the window
//   writers stay skipped for the marked Dialogue). The next line goes out as a new PROMPT (same convId; seq + 1 in the log); B says
//   it on the copy through sayLine under the apply flag and its window updates in place. The conversation ends on A only when the
//   engine ends it (endDialogue -> END; inside the apply END ANSWERED) or on B's CLOSED / BUSY / NO_CHAR / SHOW_FAILED. P26s5 fold 5
//   (owner decision 229): NO answer deadline - the conversation waits for the player as in single player (PROMPT deadlineMs 0);
//   only a held end waiting for an ACT_RESULT is bounded (30 s, TkTimeouts -> END TIMEOUT). A reply id not
//   in A's list, or a next line that cannot go on the wire -> END NOT_FORWARDABLE. Link loss (OnPeerGone): both sides end every
//   open conversation (while the world is blocked: at the next safe point). TARGET-SIDE ACTIONS (8 / 9 / 10 money, 57 knockout,
//   3 / 18 hire) of a line in a forwarded conversation are NOT run on A: the line is held, counted and logged 'target action
//   deferred to stage 5' (TalkDeferTargetActs from hire.cpp detour_doActions).
// P26s1 FOLD 1 - A PLAYER'S OWN VANILLA CONVERSATIONS STAY UNTOUCHED ON BOTH GAMES. A: a start on a marked Dialogue toward
//   anyone but the other player's character releases the mark before the engine runs (TkRelease); sayLine's two window
//   writers (setConversationReplyGUI 0x6736E0, setResponesGUI 0x6735E0) are skipped for a marked Dialogue like setInDialog.
//   B: a PROMPT is BUSY while this game's window shows any conversation or either Dialogue is already talking; the mirror
//   closes when the window moves to another conversation. Both: a liveness sweep at every safe point.
// ===========================================================================================
unsigned long long kDialogueSetInDialogRva = 0; static coop::AddrReg kDialogueSetInDialogRva_reg("DialogueSetInDialog", &kDialogueSetInDialogRva);   /* Steam_1.0.65 0x673C10: void Dialogue::setInDialog(bool on) */
unsigned long long kDialogueReplyClickedRva = 0; static coop::AddrReg kDialogueReplyClickedRva_reg("DialogueReplyClicked", &kDialogueReplyClickedRva);   /* Steam_1.0.65 0x683360: void Dialogue::replyClicked(int index) */
unsigned long long kDialogueSayLineRva = 0; static coop::AddrReg kDialogueSayLineRva_reg("DialogueSayLine", &kDialogueSayLineRva);   /* P26 stage 4: Steam_1.0.65 0x682F10: bool Dialogue::sayLine(DialogLineData*) - triggerNextLine 0x683C90's call for the next line (Read decomp_683c90) */
unsigned long long kTalkLogNextLineRva = 0; static coop::AddrReg kTalkLogNextLineRva_reg("DialogueTriggerNextLine", &kTalkLogNextLineRva);   /* T-978 conversation window log: Steam_1.0.65 0x683C90 / 1.0.68 0x684720: void Dialogue::triggerNextLine(DialogLineData*) - Dialogue::update 0x684600 calls it when the speech timers +0x230 / +0x234 ran out (decomp_684600:98-122) */
unsigned long long kTalkLogPauseByteRva = 0; static coop::AddrReg kTalkLogPauseByteRva_reg("PauseByte", &kTalkLogPauseByteRva);   /* T-978 conversation window log: Steam_1.0.65 0x2133969: the byte update tests before it counts the timers down (decomp_684600:100) - doors.cpp binds the same row */
unsigned long long kTkEndDialogueRva = 0; static coop::AddrReg kTkEndDialogueRva_reg("DialogueEndDialogue", &kTkEndDialogueRva);   /* Steam_1.0.65 0x673DA0: void Dialogue::endDialogue(bool) - hire.cpp binds the same row */
unsigned long long kDialogDataGetDataRva = 0; static coop::AddrReg kDialogDataGetDataRva_reg("DialogDataManagerGetData", &kDialogDataGetDataRva);   /* Steam_1.0.65 0x6AE090: static DialogLineData* DialogDataManager::getData(GameData*) - a hash lookup, 0 when absent */
unsigned long long kDlgSetConvReplyGuiRva = 0; static coop::AddrReg kDlgSetConvReplyGuiRva_reg("DialogueSetConversationReplyGUI", &kDlgSetConvReplyGuiRva);   /* P26s1 fold 1: Steam_1.0.65 0x6736E0: void Dialogue::setConversationReplyGUI() - DialogueWindow::setNPCText 0x721F00 on the ONE window (0x2132770) with +0x278; off the main thread it queues itself as op 6 (+0x80) and is replayed through the same entry (callers 0x683122 sayLine, 0x6846A0 update) */
unsigned long long kDlgSetResponsesGuiRva = 0; static coop::AddrReg kDlgSetResponsesGuiRva_reg("DialogueSetResponesGUI", &kDlgSetResponsesGuiRva);   /* P26s1 fold 1: Steam_1.0.65 0x6735E0: void Dialogue::setResponesGUI() - DialogueWindow::setResponses 0x722EB0 on the ONE window with +0x258; op 5 off the main thread (callers 0x67FA5B listPlayerReplies, 0x684696 update) */
unsigned long long kDlgClearResponsesGuiRva = 0; static coop::AddrReg kDlgClearResponsesGuiRva_reg("DialogueClearResponsesGUI", &kDlgClearResponsesGuiRva);   /* T-978 B1: Steam_1.0.65 0x6734F0 / 1.0.68 0x673F80: the Dialogue's reply-list clear (`this` only) - with the AI thread not busy it clears the ONE window's buttons (0x721FF0 on 0x2132770, button count +0x168 -> 0); otherwise it queues itself as op 4 (+0x80) and is replayed through the same entry by update (0x684600:36); runs at the start of every reply listing (0x67F6A0:47). It writes nothing of the Dialogue itself (Read, decomp_6734f0) */
unsigned long long kDialogueWindowRva = 0; static coop::AddrReg kDialogueWindowRva_reg("DialogueWindowGlobal", &kDialogueWindowRva);   /* P26s1 fold 1: Steam_1.0.65 0x2132770: DialogueWindow* - the one dialogue window (setInDialog 0x673D50 / 0x673D77 load it) */
unsigned long long kDlgWinHideRva = 0; static coop::AddrReg kDlgWinHideRva_reg("DialogueWindowHide", &kDlgWinHideRva);   /* T-831: Steam_1.0.65 0x7213F0 / 1.0.68 0x721F20: void DialogueWindow::hide(Dialogue* dlg) - when +0xD0 == dlg: +0xF0 = 0, userPause(false), +0xD0 = 0, the root widget hidden; dlg is only compared, never read */
unsigned long long kDlgWinPortraitRva = 0; static coop::AddrReg kDlgWinPortraitRva_reg("DialogueWindowRefreshPortrait", &kDlgWinPortraitRva);   /* T-804: Steam_1.0.65 0x7223C0 / 1.0.68 0x722EF0: void (DialogueWindow*, Character* who, char slot) - renders that slot's portrait at once (Ogre); reached through a jump stub from 0x6709A0 (slot 0) and 0x670EA0 (slot 1), both with the window global in rcx */

typedef void (*SetInDialogFn)(void* dlg, bool on);
typedef void (*ReplyClickedFn)(void* dlg, int index);
typedef void (*TkEndDialogueFn)(void* dlg, bool definitelyTheEnd);
typedef void* (*DlgGetDataFn)(void* gameData);
typedef unsigned long long (*SayLineFn)(void* dlg, void* line);   /* P26 stage 4: 0x682F10 returns 0 (no line) / 1 in al */
SetInDialogFn   orig_setInDialog = 0;
ReplyClickedFn  orig_replyClicked = 0;
TkEndDialogueFn orig_endDialogue = 0;
int g_setInDialogHook = 0, g_replyClickedHook = 0, g_endDialogueHook = 0;   /* 1 installed, -1 AddHook FAILED, -2 no table address */
typedef void (*DlgGuiFn)(void* dlg);   /* P26s1 fold 1: setConversationReplyGUI / setResponesGUI - `this` only (0x6736E0 / 0x6735E0, Read) */
DlgGuiFn orig_setConvReplyGui = 0, orig_setResponsesGui = 0;
int g_convReplyGuiHook = 0, g_responsesGuiHook = 0;   /* same states */
DlgGuiFn orig_clearResponsesGui = 0;   /* T-978 B1: the reply-list clear 0x6734F0 */
int g_clearResponsesGuiHook = 0;       /* same states */
/* T-978 (owner 1445 a) B2 / B1 - ONE CONVERSATION IN THE WINDOW AT A TIME (src/common/talkonewin.h). B2 refuses a second start
   toward this game's player while the window shows a live conversation and keeps the newest refused (NPC, player character) pair
   in one slot; TalkOneWinDrain sends it again at a safe point once the window is empty. B1 skips another conversation's writes
   into the window on the main thread. Counters on the [TALK] REPORT (talkOneWin[...]). */
volatile LONG64 g_owRefused = 0, g_owRefusedOrder = 0, g_owQueued = 0, g_owQueueReplaced = 0;   /* B2, any thread */
volatile LONG64 g_owSkipText = 0, g_owSkipReplies = 0, g_owSkipClear = 0;                      /* B1 (main thread; interlocked anyway) */
long long g_owResent = 0, g_owResentOpened = 0, g_owDropOld = 0, g_owDropGone = 0, g_owDropBlocked = 0, g_owLogged = 0;   /* MAIN THREAD */
/* review 2026-11-03: dropOwner = the NPC changed hands since the refusal; linePutBack / lineNewer = the walk-over's parked line put
   back for the re-send / left (the engine parked a newer one); openRefused = a second start's window open refused on the main thread
   (two starts in one frame), openEnded / openEndFull = that conversation ended at the safe point / no room to remember it;
   skipPortrait = another conversation's portrait refresh skipped (B1's fourth writer) */
long long g_owDropOwner = 0, g_owLinePutBack = 0, g_owLineNewer = 0, g_owOpenRefused = 0, g_owOpenEnded = 0, g_owOpenEndFull = 0, g_owOpenEndNewer = 0;   /* MAIN THREAD */
volatile LONG64 g_owSkipPortrait = 0;
volatile LONG g_owQLock = 0;   /* the slot's spin flag: plain stores or loads inside it - no allocation, no call */
talkonewin::Queued g_owQ = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
const size_t kDlgParkedLine = 0xC8;   /* Dialogue: the parked line a walk-over's talk starts from (67fad0:367-369 writes it; sendEvent's event 1
                                         passes it to startPlayerConversation 0x684221 and zeroes it after, started or refused, 0x684238 - Read) */
/* the newest start toward this game's player that passed B2 (two starts in one frame: its window open may yet be refused) */
void* g_owStartDlg = 0; void* g_owStartWho = 0; void* g_owStartLine = 0;   /* under g_owQLock */

/* B2: keeps the newest refused pair with both ids, the NPC's game and the parked line (0 none). ANY THREAD: the uid index and the
   any-thread owned mirror are lock-free reads. */
void OwQueueKeep(void* npc, void* who, void* line)
{
    const unsigned int ms = (unsigned int)::GetTickCount();
    const unsigned int nu = (npc != 0) ? FindSpawnedUid(npc) : 0, wu = (who != 0) ? FindSpawnedUid(who) : 0;
    const int mine = (nu != 0 && net::IsUidMineAnyThread(nu)) ? 1 : 0;
    while (::InterlockedCompareExchange(&g_owQLock, 1, 0) != 0) YieldProcessor();
    const int replaced = talkonewin::QueueKeep(&g_owQ, npc, who, line, nu, wu, mine, ms);
    ::InterlockedExchange(&g_owQLock, 0);
    ::InterlockedIncrement64(&g_owQueued);
    if (replaced) ::InterlockedIncrement64(&g_owQueueReplaced);
}

/* B2: a copy of the slot into *out; 0 = empty. With `clearIf` set instead, the slot is emptied - only if it still holds that same
   entry (a newer refusal written meanwhile stays); 1 = emptied. ANY THREAD. */
int OwQueueRead(talkonewin::Queued* out, const talkonewin::Queued* clearIf)
{
    while (::InterlockedCompareExchange(&g_owQLock, 1, 0) != 0) YieldProcessor();
    int r = 0;
    if (clearIf != 0)
    {
        if (g_owQ.set && g_owQ.npc == clearIf->npc && g_owQ.who == clearIf->who && g_owQ.ms == clearIf->ms) { g_owQ.set = 0; r = 1; }
    }
    else if (g_owQ.set && out != 0) { *out = g_owQ; r = 1; }
    ::InterlockedExchange(&g_owQLock, 0);
    return r;
}

/* B2: the window-empty clock of the slot's entry `same` (unchanged when a newer refusal replaced it). ANY THREAD. */
void OwQueueSetEmpty(const talkonewin::Queued* same, unsigned int emptyMs)
{
    while (::InterlockedCompareExchange(&g_owQLock, 1, 0) != 0) YieldProcessor();
    if (g_owQ.set && g_owQ.npc == same->npc && g_owQ.who == same->who && g_owQ.ms == same->ms) g_owQ.emptyMs = emptyMs;
    ::InterlockedExchange(&g_owQLock, 0);
}

/* B2: the slot and the start record emptied (the world's teardown or a load: the addresses belong to the freed world). */
void OwQueueForget()
{
    while (::InterlockedCompareExchange(&g_owQLock, 1, 0) != 0) YieldProcessor();
    g_owQ.set = 0; g_owStartDlg = 0; g_owStartWho = 0; g_owStartLine = 0;
    ::InterlockedExchange(&g_owQLock, 0);
}

/* Two starts in one frame: the newest start toward this game's player that passed B2, with its kept line. ANY THREAD. */
void OwStartNote(void* dlg, void* who, void* line)
{
    while (::InterlockedCompareExchange(&g_owQLock, 1, 0) != 0) YieldProcessor();
    g_owStartDlg = dlg; g_owStartWho = who; g_owStartLine = line;
    ::InterlockedExchange(&g_owQLock, 0);
}
/* 1 = the start record names dlg: *who / *line its talker and kept line. The record is emptied when it names dlg (re-check
   2026-11-03: it is used once - at that conversation's window open, let through or refused - so an old record never names a later
   conversation on a reused Dialogue). ANY THREAD. */
int OwStartTake(void* dlg, void** who, void** line)
{
    while (::InterlockedCompareExchange(&g_owQLock, 1, 0) != 0) YieldProcessor();
    const int r = (dlg != 0 && g_owStartDlg == dlg) ? 1 : 0;
    if (r) { *who = g_owStartWho; *line = g_owStartLine; g_owStartDlg = 0; g_owStartWho = 0; g_owStartLine = 0; }
    ::InterlockedExchange(&g_owQLock, 0);
    return r;
}

/* Two starts in one frame: conversations whose window open was refused, ended at the next safe point (OwEndLaterDrain). MAIN THREAD. */
struct OwEndLater { void* dlg; void* me; unsigned int tgt[5]; };   /* tgt: the refused conversation's target - that character's hand id dwords (re-check 2026-11-03) */
const int kOwEndLaterSlots = 4;
OwEndLater g_owEndLater[kOwEndLaterSlots];   /* static storage: empty */

/* T-978 D and A (owner 1445 a; src/common/talkonewin.h). D: a reply click whose press began before the conversation window showed
   that conversation is dropped (detour_dlgWinStep arms, detour_replyClicked drops). A: this game's own NPC being talked to stops
   deciding (coop::SuppressCharacter) while the window shows the conversation; every end road releases it (OwFrzRoad). */
unsigned long long kDlgWinStepRva = 0; static coop::AddrReg kDlgWinStepRva_reg("DialogueWindowStep", &kDlgWinStepRva);   /* T-978 D: Steam_1.0.65 0x726FF0 / 1.0.68 0x727B20: the dialogue window's per-frame step (`this` = the window; its only reference is a vtable slot, .rdata 0x1707F78 via the stub 0x356AC). With +0xD0 (the shown Dialogue) set: 0 buttons (+0x168) -> endDialogue(shown,1); else each button is tested for the mouse over it (0x6E2A30 on 0x2132750) and, when the left-released byte 0x2132419 is set, replyClicked(shown, i) 0x683360 runs for the hovered one (Read, decomp_726ff0) */
unsigned long long kInputLeftReleasedRva = 0; static coop::AddrReg kInputLeftReleasedRva_reg("InputLeftReleasedFlag", &kInputLeftReleasedRva);   /* T-978 D: Steam_1.0.65 0x2132419 / 1.0.68 0x2133469: byte, 1 on the frame the left mouse button was let go - its only writer 0x82AAF0 (0x82ADB4) sets it when the left-down byte 0x2132413 is 0 and last frame's copy 0x2132415 is not (0x82B4D1 copies 413 -> 415 each frame); 0x2132417 is the left-pressed edge, 0x2132414 / 416 / 418 / 41A the same for the right button (418 is the move-order click's 'Demo Limitation' test in 0x7FF6B0) - Read, disassembly of 0x82AD80-0x82ADE8 */
unsigned long long kInputLeftDownRva = 0; static coop::AddrReg kInputLeftDownRva_reg("InputLeftDownFlag", &kInputLeftDownRva);   /* T-978 D (review 2026-11-03): Steam_1.0.65 0x2132413 / 1.0.68 0x2133463: byte, the game's own 'left mouse button down now' - 0x82AAF0 reads it (0x82AD8E / 1.0.68 0x82B9AD) to make the released byte, and 0x82B4D1 copies it to last frame's 0x2132415 each frame (1.0.68 0x82C307 -> 0x2133465) - Read, disassembly of both exes */
typedef void (*DlgWinStepFn)(void* win);
DlgWinStepFn orig_dlgWinStep = 0;
int g_dlgWinStepHook = 0;   /* same states as the other hooks */
talkonewin::HeldClick g_owHeld = { 0, 0, 0 };   /* D, MAIN THREAD */
int g_owInStep = 0;                              /* D, MAIN THREAD: 1 while the window step's original runs */
volatile LONG g_owHeldNew = 0;                   /* D, any thread: the window log opened a new record (TalkLogOpen) */
long long g_owHeldArmed = 0, g_owHeldDropped = 0, g_owHeldDisarmed = 0, g_owHeldDisarmedUp = 0, g_owHeldLogged = 0;   /* D, MAIN THREAD */
volatile LONG64 g_owHeldStepOff = 0;             /* D: window steps seen off the main thread (passed unchanged) */
talkonewin::Frozen g_frz = { 0, 0, 0, 0 };      /* A, MAIN THREAD: the one frozen conversation */
void* volatile g_frzDlgAny = 0;                  /* A: g_frz.dlg for an off-main road's compare */
volatile LONG g_frzAsk = 0;                      /* A: an off-main road's ask, road + 1, for the safe point */
void* volatile g_frzAskDlg = 0;
volatile LONG64 g_frzWhy[talkonewin::kFrzWhys] = { 0 };   /* A: each freeze test's answer */
long long g_frzRel[talkonewin::kRelRoads] = { 0 };       /* A, MAIN THREAD: releases per road */
long long g_frzGateRefused = 0, g_frzForgot = 0, g_frzFreed = 0, g_frzLogged = 0;   /* A, MAIN THREAD */
volatile LONG64 g_frzAskOff = 0;
void OwFrzRoad(int road, void* dlg, const void* obj);   /* A: below, beside detour_setInDialog */
/* A, FORWARDED (review 2026-11-03): this game's own NPC talking to the other player's character stops deciding while the forwarded
   conversation is open (OwFwdAfterForward); every road that ends it releases it (OwFwdRoad; the back-stop in OwFrzDrain). */
const int kFrzFwdSlots = 8;
talkonewin::Frozen g_frzFwd[kFrzFwdSlots];   /* MAIN THREAD; static storage: empty */
volatile LONG64 g_fwdWhy[talkonewin::kFrzWhys] = { 0 };   /* each forwarded freeze test's answer */
long long g_fwdFull = 0, g_fwdGateRefused = 0, g_fwdFreed = 0, g_fwdForgot = 0, g_fwdBackstop = 0;   /* MAIN THREAD */
void OwFwdRoad(int road, void* dlg, const void* obj);   /* below, beside OwFrzRoad */
static void OwFrzLetGo(const talkonewin::Frozen& f, int road, int fwd);
void OwFwdAfterForward(void* dlg, void* npc, unsigned int uid);
/* T-978 BUBBLE (talkonewin::BubbleHold, attempt 2, run T1949): the window's conversation's bubble timer held, and the forwarded ones' (one
   slot per forwarded conversation). MAIN THREAD. */
talkonewin::BubbleHold g_bhWin = { 0, 0.0f, 0, 0 };
talkonewin::BubbleHold g_bhFwd[kFrzFwdSlots];   /* static storage: empty */
long long g_bhWinHeld = 0, g_bhWinWrites = 0, g_bhFwdHeld = 0, g_bhFwdWrites = 0, g_bhFwdFull = 0, g_bhReadFail = 0, g_bhWriteFail = 0, g_bhLogged = 0;
int g_tkOn = 0;   /* A's side runs only with startPlayerConversation, setInDialog, endDialogue and (fold 1) both window writers hooked */

const size_t kDlgReplyTextBegin = 0x258;   /* Dialogue: std::vector<std::string> reply texts (replyClicked 0x683399 reads +0x258 / +0x260) */
const size_t kDlgReplyTextEnd   = 0x260;
const size_t kDlgNpcText        = 0x278;   /* Dialogue: the NPC line's final text (sayLine 682f10:69) */
const size_t kLineGameData      = 0x1D8;   /* DialogLineData::data, GameData* */
const size_t kRootFaction       = 0x10;    /* RootObject -> Faction* (hire.cpp kCharFactionOff) */
const size_t kDlgTargetHand     = 0x158;   /* P26s1 fold 1: Dialogue's conversation target, a hand: startPlayerConversation 0x683AA4 -> hand::operator=(RootObject*) 0x791A70 copies who +0x60..+0x70 to hand +0x8..+0x18 */
const size_t kDlgSpeakerHand3   = 0x1C8;   /* T-978 re-check 2026-11-03: Dialogue's speaker hands for line speaker types 3 / 4 / 5 (the line's +0x31C): the speaker setter 0x6709A0 writes the speaker there (hand::operator= via the stub 0xA0C4 -> 0x791A70) before it refreshes the window's slot-0 portrait (Read, disassembly 0x6709A0-0x670A1F; decomp_679630:96-114) */
const size_t kDlgSpeakerHand4   = 0x1E8;
const size_t kDlgSpeakerHand5   = 0x208;
const size_t kDlgConvEvent      = 0x188;   /* P26s1 fold 1: Dialogue's current conversation event (int): the starters write it (0x683996 = 1), endDialogue clears it (0x674163) */
const size_t kDlgEnded          = 0x148;   /* P26s1 fold 2 N2: Dialogue's 'ended' flag (char) - the engine's own busy test reads it first (0x683890:25 / 0x684B30:10); +0x188 is not cleared by every end */
const size_t kDlgBubble         = 0x228;   /* T-978 BUBBLE: Dialogue's speech bubble panel (0 = none): say 0x67F2F0 makes it; endDialogue deletes it (decomp_673da0:108-114); Dialogue::update counts the timers below only while it is set (decomp_684600:95) */
const size_t kDlgBubbleTimer    = 0x230;   /* T-978 BUBBLE: float, the bubble's text timer: say writes 2.0 + 0.12 x the text's length (decomp_67f2f0:90-122); Dialogue::update subtracts the frame's step when the pause byte is clear and, with it and +0x234 both below 0, ends the conversation or advances the line (decomp_684600:96-122) */
const size_t kWinDialogue       = 0xD0;    /* P26s1 fold 1: DialogueWindow's Dialogue: show writes it (0x726D4A), hide(dlg) clears it only when it is dlg (0x7213F9 / 0x72141F) */
const size_t kWinShownChar      = 0xF0;    /* DialogueWindow's stored character: show writes the Dialogue's speaker 1 (getSpeaker(dlg, 1), 0x726CF0), the portrait refresh can set it, hide(dlg) clears it; the per-frame update 0x726FF0 calls its virtual +0x1B8 every frame while +0xD0 is set */
const size_t kTkInboundPromptCap = 64, kTkInboundCap = 256;   /* P26s1 fold 1 L4 */
const LONG kTkPromptMaxAge = 8;           /* P26s1 fold 1 L4: safe points a PROMPT may wait (it waits only while the world is blocked) */
const int kTkMarks = 32;

struct TkMark { void* volatile dlg; void* volatile me; volatile LONG state; volatile LONG gen;
                volatile LONG engEnded; };   /* P26s5 fold 4: engEnded 1 = TkConv.engineEnded (the engine ended it; this game's side still open) - any thread */   /* state 0 free, 1 starting, 2 open, 3 ending off-thread, 4 ending by us,
   5 RELEASED (P26s1 fold 1 H1: a start toward a character that is not the other player's took the Dialogue off the main thread -
   the window is no longer kept shut, the ring and 'end later' leave it alone, the safe point finishes it) */
TkMark g_tkMarks[kTkMarks];
volatile LONG g_tkGen = 0;   /* K2 safe points seen - the sweep's clock */

struct TkConv { unsigned int convId, npcUid, targetUid, peer; void* me;
                void* line; unsigned int seq; unsigned long sentTick; int ev;   /* P26 stage 4: the prompted line, PROMPTs sent, GetTickCount at the last one, the start's event */
                int engineEnded;
                void* ranLine;   /* the last line the applied answer ran here with no PROMPT after it (the reply, or the NPC's closing line): the END names it, 0 none */
                int endClock; unsigned long endTick; };   /* P26s5 fold 5: endClock 1 = a held end waits for an ACT_RESULT since endTick (GetTickCount) - TkTimeouts' only clock (decision 229) */
                /* P26s5 fold 3: 1 = the engine ended it inside the applied answer; this game's side stays open until that call returned (and a held closing-line part ran) - never ended again by us */
const unsigned int kTkHeldEndWaitMs = 30000;   /* P26s5 fold 5 (decision 229): no ANSWER deadline any more; this bounds only a held end waiting for the other game's ACT_RESULT (TkTimeouts) */
std::map<void*, TkConv> g_tkConvs;   /* A, MAIN THREAD: Dialogue -> its open forwarded conversation */
unsigned int g_tkNextConv = 0;
struct TkLater { void* dlg; void* me; };
std::vector<TkLater> g_tkEndLater;   /* A, MAIN THREAD: conversations to end at the next safe point (not forwarded) */

struct TkMirror { int active; int answered; unsigned int peer, convId, npcUid, targetUid; void* dlg; void* me; int seen; };   /* seen: fold 1 M5 - the window has shown dlg */
TkMirror g_tkMirror;                     /* B, MAIN THREAD: the one mirrored conversation (zero-initialised) */
/* B, MAIN THREAD - what of the mirrored conversation the engine's public functions were told (THE TELL). State values: cooptalk::kTalkTell*. */
struct TkTellBook
{
    unsigned int convId;
    std::string replySid; int replyState;   /* this game's last ANSWER REPLY; waits until the NPC's game has applied it */
    std::string closeSid; int closeState;   /* the closing line told after it, and what came of it */
    std::string sayText; int haveText;      /* the NPC's last bubble text since that answer: the closing line's */
    int closed;                             /* 1 = the mirrored window was closed before its closing line was told; the END is still to come */
    int shownArrived;                       /* 1 = the line the window shows came through this mod's _doActions hook when it was said */
    TkTellBook() : convId(0), replyState(cooptalk::kTalkTellNone), closeState(cooptalk::kTalkTellNone), haveText(0), closed(0), shownArrived(0) { }
};
TkTellBook g_tkTell;
cooptalk::TalkTakenBook g_tkTaken;                       /* the lines another mod took over (TalkTellLateCall) */
std::string g_tkTakenSid[cooptalk::kTalkTakenRows];      /* MAIN THREAD: their ids, for the log */
long long g_tkTellLate = 0, g_tkTellSellHeld = 0, g_tkTellClosedFirst = 0;
long long g_tkTellCalls = 0, g_tkTellReached = 0, g_tkTellTaken = 0, g_tkTellDropped = 0, g_tkTellFault = 0, g_tkTellHeldWindow = 0, g_tkTellHeldAct = 0,
          g_tkActResTaken = 0;   /* A: ACT_RESULT TAKEN */
void* volatile g_tkMirrorDlgAny = 0;     /* B: g_tkMirror.dlg for an any-thread compare */
volatile LONG g_tkMirrorClosedOff = 0;   /* B: the mirrored conversation ended off the main thread */
void* g_tkApplyDlg = 0;                  /* B, MAIN THREAD: set only around our own engine calls on the mirrored copy */
int   g_tkApplyStart = 0;                /* ... 1 only around our startPlayerConversation (its NPC-line _doActions is skipped) */
/* P26 stage 4 */
void* g_tkStartingDlg = 0;               /* P26s4 fold 1 M4: A, MAIN THREAD - the Dialogue inside startPlayerConversation now (its first line is not forwarded yet) */
unsigned int g_tkClosedPeer = 0, g_tkClosedConv = 0;   /* P26s4 fold 1 M1: B, MAIN THREAD - the last mirrored {peer, convId} whose window closed here */
void* g_tkApplyA = 0;                    /* A, MAIN THREAD: the Dialogue whose ANSWER replyClicked is applying - an end inside it is END ANSWERED */
std::vector<TkLater> g_tkLinkLaterA;     /* A: conversations of a link lost while the world was blocked (marks kept) - ended at the next safe point */
TkMirror g_tkLinkLaterB;                 /* B: the mirror of a link lost while the world was blocked (active = pending) */
long long g_tkApplied = 0, g_tkApplyFault = 0, g_tkNextPrompt = 0, g_tkNextUnfwd = 0, g_tkUnmapped = 0, g_tkTimeouts = 0,
          g_tkEndAnswered = 0, g_tkLinesDeferred = 0, g_tkActsDeferred = 0, g_tkItemLines = 0, g_tkLinkLater = 0,
          g_tkNextRecv = 0, g_tkNextShown = 0, g_tkNextFailed = 0;
/* P26 stage 5 - the router */
unsigned int g_tkActSeq = 0;             /* A, MAIN THREAD: the last ACT's seq (never 0 on the wire) */
long long g_tkActSent = 0, g_tkActSendFail = 0, g_tkActNpcRan = 0, g_tkActNpcFault = 0, g_tkActResOk = 0, g_tkActResRefused = 0,
          g_tkActRecv = 0, g_tkActApplied = 0, g_tkActRefused = 0, g_tkActFault = 0, g_tkActHires = 0, g_tkActUnsupported = 0,
          g_tkActLinesRun = 0;
long long g_tkActHoldEndOnly = 0;   /* T-1187: A, MAIN THREAD - held runs with no NPC-side action (only the line's parts and its end call 0x2732F0) */
long long g_tkActHeldRunUnrun = 0;  /* T-1187 fold 2: A, MAIN THREAD - held runs that did not happen after APPLIED (fault / unavailable), noted as unrun for the END */
void* g_tkActView[cooptalk::kTalkMaxActs];   /* MAIN THREAD: the action pointers of one viewed _doActions call */
/* P26s5 fold 1 - A, MAIN THREAD: a line's NPC-side part HELD until the other game answers its ACT (by seq) */
struct TkActHold { unsigned int seq, convId, peer, n; void* dlg; void* me; void* line; void* acts[cooptalk::kTalkMaxActs];
                   int endsTalk, endsType;
                   int endHeld, endReason; const char* endWhy;   /* P26s5 fold 2: the conversation's end held until this answer - its END reason and why (literals) */
                   int takeOrders; unsigned int npcUid, carriedUid;
                   int rankBefore, rankAfter; void* rankFac;   /* T-898 review LOW-4: the rank guess this ACT made (rankFac 0 = none), undone if its ACT_RESULT brings no rank */
                   int aiRef; };   /* T-1187 fold 1: the line's 'change AI' / 'AI contract' lists (TkLineAiRefPod: 1 one not empty, 0 none, -1 unread) */
/* takeOrders: a carried-person line (10 / 30 / 40): takeOrders 1 = after APPLIED this
                   game gives its NPC (npcUid) the take and cage orders itself, on the person (carriedUid) the other player's character carries here */
/* P26s5 fold 2: TkActHold.line is the engine's SHARED DialogLineData (DialogDataManager's, never written or freed here - endDialogue
   0x673DA0 only clears the Dialogue's +0x198); the private 0x320 copy is made at run time inside TkRunViewPod (g_tkLineCopy). */
const size_t kTkActHoldCap = 16;
std::vector<TkActHold> g_tkActHolds;
/* T-858 (talkrefund.h), A: a held line dropped at the cap never runs its NPC-side part - its seq is still listed on its
   conversation's END so the talker's game refunds what it took (bounded: the oldest goes; that peer's go with its link). MAIN THREAD. */
struct TkUnrunDrop { unsigned int peer, convId, seq; };
std::vector<TkUnrunDrop> g_tkUnrunDropped;
const size_t kTkUnrunDroppedCap = 32;
/* T-858, B: the paid ACTs this game applied (talkrefund.h) and the refunds an END made due, paid when the money may move
   (StoreMoneyReady). A booked row lives until its conversation's END or the link's end (TalkForgetPeer) - no clock. MAIN THREAD. */
cooptalk::TalkRefundBook g_tkRefundBook;
struct TkRefundDue { unsigned int convId, seq; int amount; long long base; int tries; };   /* base: StoreMoneyBaseReads when the money was taken */
const int kTkRefundTries = 600;   /* "no purse" or an unwritable pp.money at pay time: retried each tick, at most this many times */
std::vector<TkRefundDue> g_tkRefundDue;
long long g_tkPaidBooked = 0, g_tkRefunds = 0, g_tkRefundMoney = 0, g_tkRefundFailed = 0, g_tkUnrunListed = 0, g_tkRefundStale = 0;
/* T-858 review LOW 2 / 3: every drop path counted - A's dropped-line notes lost at their cap, unrun seqs past an END's 16, B's
   waiting refunds lost at kTalkRefundDueCap (the first such loss logged once) */
long long g_tkUnrunNoteLost = 0, g_tkUnrunOverflow = 0, g_tkRefundDueLost = 0;
struct TkSamePlayer { bool operator()(unsigned int a, unsigned int b) const { return cooplive::SamePlayer(a, b, coop::LinkPeerSlot()); } };
long long g_tkActHeld = 0, g_tkActHoldRefused = 0, g_tkActHoldLost = 0, g_tkActHoldDropped = 0, g_tkActCarriedNone = 0,
          g_tkAct28Refused = 0, g_tkActEndsTalk = 0, g_tkNotices = 0;
/* carried-person lines: A - sent, the engine's case run here (this game owns the person), take orders given / not given / faulted;
   B - applied (hand-over marked), the engine's case run on our own character, refused NO_CARRY */
long long g_tkCarriedSent = 0, g_tkCarriedNpcEngine = 0, g_tkTakeOrders = 0, g_tkTakeRefused = 0, g_tkTakeFault = 0,
          g_tkCarriedApplied = 0, g_tkCarriedTalkerEngine = 0, g_tkCarriedNoCarry = 0;
long long g_t478SurrRan = 0, g_t478SurrChained = 0;   /* T-478 step 4, B: surrender (47) lines run on our own characters; characters they chained */
long long g_t478SurrSkipped = 0, g_t478SurrHeld = 0;   /* review folds 2 / 3, B: characters of the talker's faction the case did not chain; chains held as copies */
long long g_t478SurrNotForwardedA = 0;   /* review fold 1: a line holding 47 the engine runs here in a conversation the router did not forward */
long long g_tkEndHeld = 0, g_tkEndHeldRan = 0, g_tkEndHeldNotRun = 0, g_tkEndHeldRepeat = 0, g_tkAnsWhileHeld = 0;   /* P26s5 fold 2 */
volatile LONG64 g_tkEndReused = 0;   /* P26s5 fold 4: a new startConversation on a Dialogue whose forwarded conversation the engine had ended (any thread) */
long long g_tkEndKept = 0, g_tkEndReEnd = 0;   /* P26s5 fold 3: engine ends inside an applied answer that kept this game's side open; the engine's later ends of it passed */
const int kTkNoticeNotAvailable = 100;   /* TkRefusalNotice: TRADE / CHARACTER_EDITOR with another player's NPC */
/* P26s5 fold 1: the private copies of a line the view hands _doActions - DialogLineData is 0x320 bytes (operator new(800) before
   the constructor 0x67A5E0: 67d340:48/73/98, 6adff0:17; the constructor's highest write +0x310). One per nesting depth (an
   action can start a conversation whose first line comes back through the router inside the outer _doActions). */
const size_t kTkLineSize = 0x320;
const int kTkViewDepthMax = 4;
__declspec(align(16)) char g_tkLineCopy[kTkViewDepthMax][kTkLineSize];
int g_tkViewDepth = 0;
struct TkIn { cooptalk::TalkMsg m; unsigned int peer; LONG gen; };   /* gen: fold 1 L4 - the safe-point clock when it arrived */
std::vector<TkIn> g_tkInbound;           /* MAIN THREAD: arrived MSG_TALK, applied at the K2 safe point */

volatile LONG64 g_tkMarked = 0, g_tkMarkFull = 0, g_tkSuppressOn = 0, g_tkSuppressOff = 0, g_tkEndingOff = 0, g_tkOffNotStarted = 0;
long long g_tkPromptSent = 0, g_tkPromptNoReply = 0, g_tkNotOurs = 0, g_tkNotStarted = 0, g_tkSendFailed = 0, g_tkRestarted = 0,
          g_tkEndSent = 0, g_tkEndedLater = 0, g_tkOrphans = 0, g_tkStale = 0, g_tkAnsReply = 0, g_tkAnsMapped = 0, g_tkAnsClosed = 0,
          g_tkAnsOther = 0, g_tkAnsUnknown = 0, g_tkLinkEnded = 0,
          g_tkPromptRecv = 0, g_tkShown = 0, g_tkShowFailed = 0, g_tkBusy = 0, g_tkNoChar = 0, g_tkAnsSent = 0, g_tkClosedSent = 0,
          g_tkEndRecv = 0, g_tkEndUnknown = 0, g_tkActsSkipped = 0, g_tkClicks = 0, g_tkMismatch = 0, g_tkBad = 0, g_tkLogged = 0;
volatile LONG64 g_tkReleasedOff = 0, g_tkRelRefused = 0, g_tkNotCreatorOff = 0, g_tkGuiSkipped = 0;   /* P26s1 fold 1, any thread */
volatile LONG64 g_tkOwnWinRefused = 0, g_tkMirrorNewStart = 0;   /* P26s1 fold 2 N1 / N3, any thread */
long long g_tkReleased = 0, g_tkNotCreator = 0, g_tkSweptConv = 0, g_tkSweptMirror = 0, g_tkWinOther = 0, g_tkInDropped = 0,
          g_tkPromptAged = 0, g_tkHandMismatch = 0, g_tkIdTooLong = 0, g_tkFailLogged = 0, g_tkEndLaterSkipped = 0;   /* P26s1 fold 1 */

// ===========================================================================================
// P25 (.modding/investigations/p25-dialogue-actions-2026-09-30.md, protocol 109) - A PLAYER'S CONVERSATION WITH AN NPC THE OTHER
// GAME OWNS RUNS ON THAT GAME, THROUGH THE P26 ROAD (manager decisions 2026-09-30 (1)-(3)).
// B (the talker's game), ANY THREAD: Dialogue::startPlayerConversation 0x683890 toward THIS game's own player-faction character on a
//   Dialogue whose speaker (+0x150) is a copy the other game drives is NOT run (it returns 0 - the engine's own "not started", as its
//   camera gate gives) when the engine's own talk gate passes here (TkP25GatePod - the same test, 683890:31-34); the click goes into
//   a fixed lock-free ring and, at the K2 safe point, out as MSG_TALK REQUEST. No local window, no local line, no local action. The
//   NPC's game answers with the P26 PROMPT (its reqId) - B's mirror shows it - or END NOT_STARTED; the link down, a request already
//   waiting, or no answer within 30 s: the click does NOTHING (decision (1): one world, no local-only conversation), counted and
//   logged. A click whose NPC turns out to be this game's after all (the any-thread ownership read can miss) runs the engine's own
//   start at the safe point.
// A (the NPC's owner), K2 safe point: a REQUEST for its own, living, conscious, idle NPC and the sender's copy of the talker within the
//   talk gate of the NPC calls Dialogue::sendEvent(npc, copy, 1) - the engine's own player-talk entry - so _chooseDialog runs over
//   the REAL NPC's package and lock map, and the P26 hook marks and forwards the start (PROMPT with the reqId). Two holes a
//   requested start hits every time are closed here:
//   - THE CAMERA GATE (683890:31-34): startPlayerConversation starts only when `who` is within the float at 0x16FF49C (9216.0,
//     StartPlayerConvGateDist) of this game's VIEW POINT - PlayerInterface::0x7F1DC0 = PlayerInterface +0x30 -> +0x58
//     Ogre::Node::getPosition, the camera centre. The talker's copy is next to the NPC, not near A's camera. Scope of the bypass:
//     ONLY the call whose return address is 0x68391C (StartPlayerConvViewRet, startPlayerConversation's own call), ONLY on a thread
//     inside a SCOPED start - a start MARKED for the P26 road (who = the other player's character, a peer copy) whose speaker is an
//     NPC THIS game drives: the P26 walk-over arrival (any thread; manager 2026-09-30 after T706) and every P25 REQUEST start - the
//     view point is answered as that NPC's position, so the engine's gate becomes "the talker is within 9216 u of the NPC" (a P25
//     request is checked for that first: why far). Never for this game's own characters, never for a copy's start. Every other
//     caller (the threaded spawn check 0x8F4200, the camera itself) gets the original, untouched. talkOrderGate[scoped, bypassed (the
//     camera alone would have refused), refused (the gate refused even so: the talker beyond 9216 u of the NPC)].
//   - THE FIRST LINE (P26's g_tkStartingDlg leftover): the start's own first line runs inside startPlayerConversation before the
//     conversation is forwarded; with any target-side part (7 player-talk first lines, incl. Seto's / agnu's instant hire, which
//     would make the NPC join the stand-in faction on A) it is HELD (its _doActions is not run there) and, once the PROMPT went out,
//     handed to the P26 router (TalkDeferTargetActs): the target-side part goes to B as ACT after the PROMPT, the NPC-side part
//     waits for B's ACT_RESULT, as for any reply line.
// Both: TRADE / CHARACTER_EDITOR (1 / 11) end the conversation with the type on the END; B opens its OWN trade window over the NPC's
//   copy / the editor for its own character (decision (2)). Class-3 lines (character hand-overs) are refused by the P26 router;
//   carried-person lines (10 / 30 / 40) are split by owner (talkwire.h TalkCarriedNpcEngine / TalkCarriedTalkerEngine).
// ===========================================================================================
unsigned long long kP25ViewPointRva = 0; static coop::AddrReg kP25ViewPointRva_reg("PlayerInterfaceViewPoint", &kP25ViewPointRva);   /* Steam_1.0.65 0x7F1DC0 (1.0.68 0x7F2960): Vector3* (PlayerInterface*, Vector3* out) - +0x30 -> +0x58 Ogre::Node::getPosition, this game's view point */
unsigned long long kP25ViewRetRva = 0; static coop::AddrReg kP25ViewRetRva_reg("StartPlayerConvViewRet", &kP25ViewRetRva);   /* Steam_1.0.65 0x68391C (1.0.68 0x6843AC): startPlayerConversation's call of the view point returns here */
unsigned long long kP25GateDistRva = 0; static coop::AddrReg kP25GateDistRva_reg("StartPlayerConvGateDist", &kP25GateDistRva);   /* Steam_1.0.65 0x16FF49C (1.0.68 0x1700514): the talk gate, float 9216.0 (comiss 0x68393A) */
unsigned long long kP25PlayerIfaceRva = 0; static coop::AddrReg kP25PlayerIfaceRva_reg("PlayerInterfaceGlobal", &kP25PlayerIfaceRva);   /* Steam_1.0.65 0x2133630 (var) - hire.cpp binds the same row */
unsigned long long kP25TradeInstRva = 0; static coop::AddrReg kP25TradeInstRva_reg("TradeWindowInstance", &kP25TradeInstRva);   /* Steam_1.0.65 0x4FDE00: the trade window's singleton getter (DA_TRADE, 67fad0:1569) */
unsigned long long kP25TradeOpenRva = 0; static coop::AddrReg kP25TradeOpenRva_reg("TradeWindowOpen", &kP25TradeOpenRva);   /* Steam_1.0.65 0x951620: (singleton, Character* npc, Character* target, bool) - DA_TRADE's open (67fad0:1570) */
unsigned long long kP25CharEditorRva = 0; static coop::AddrReg kP25CharEditorRva_reg("PlayerInterfaceCharacterEditor", &kP25CharEditorRva);   /* Steam_1.0.65 0x7F2AD0: (PlayerInterface*, Character* target) - DA_CHARACTER_EDITOR (67fad0:1722) */
typedef void* (*P25ViewPointFn)(void* pi, void* out);
typedef void* (*P25TradeInstFn)();
typedef void (*P25TradeOpenFn)(void* inst, void* npc, void* target, char flag);
typedef void (*P25CharEditorFn)(void* pi, void* target);
typedef void* (*P25GetPosFn)(void* self, void* out);   /* the character's vt +0x40 getPosition (683890:32) */
P25ViewPointFn orig_p25ViewPoint = 0;
int g_p25ViewHook = 0;           /* 1 installed, -1 AddHook FAILED, -2 no table address */
int g_p25On = 0;                 /* the P26 road is on (g_tkOn): B intercepts, A answers a REQUEST */
void* g_p25StartDlg = 0;         /* A, MAIN THREAD: the Dialogue a REQUEST's own sendEvent runs on now */
unsigned int g_p25ReqIdNow = 0;  /* A, MAIN THREAD: ... and its reqId (the PROMPT carries it) */
void* g_p25FirstLine = 0;        /* A, MAIN THREAD: that start's first line, held (it has a target-side part) */
/* A, ANY THREAD: the scoped camera gate. A start of THIS game's NPC (speaker owner 1) toward the other player's character (a peer
   copy - TkPeerTarget), marked for the P26 road - the P26 walk-over arrival (usually the AI thread) and every P25 REQUEST start -
   runs with this thread's TLS slot pointing at a P25GateCtx on detour_startPlayerConv's stack; the view-point hook answers only
   that thread's call from startPlayerConversation. Never for this game's own characters (who is a peer copy). */
struct P25GateCtx { void* dlg; void* who; float camDist; float npcDist; int subst; };
volatile DWORD g_p25GateTls = TLS_OUT_OF_INDEXES;
volatile LONG g_p25GateArmedN = 0;           /* threads inside a scoped start now - the hook's first (cheap) test */
float g_p25CamDist = -1.0f;                  /* A, MAIN THREAD: the real view point's distance from the talker at the last main-thread scoped start */
volatile LONG64 g_p25GateSubst = 0, g_p25GateScoped = 0, g_p25GateBypassed = 0, g_p25GateRefused = 0;   /* any thread */
struct TkReqSlot { volatile LONG state; void* dlg; void* me; void* who; void* line; };   /* state 0 free, 1 writing, 2 ready */
const int kTkReqSlots = 8;
TkReqSlot g_tkReqSlots[kTkReqSlots];         /* B: intercepted clicks, any thread -> the safe point */
volatile LONG64 g_p25LocalHeld = 0, g_p25RingFull = 0, g_p25Dup = 0, g_p25GateLocal = 0, g_p25GateUnread = 0;
int g_p25NoIntercept = 0;        /* B, MAIN THREAD: 1 only around the engine's own start of a click that was not a copy after all */
struct TkReqPend { int active; unsigned int reqId, peer, npcUid, targetUid; unsigned long tick; };
TkReqPend g_p25Pend;             /* B, MAIN THREAD: the one REQUEST waiting for its PROMPT / END (zero-initialised) */
unsigned int g_p25NextReq = 0;
long long g_p25ReqSent = 0, g_p25Prompted = 0, g_p25Relocal = 0, g_p25EndUnknown = 0, g_p25TradeLocal = 0, g_p25EditorLocal = 0,
          g_p25LocalFault = 0, g_p25ReqRecv = 0, g_p25StartedA = 0, g_p25FirstLineHeld = 0, g_p25FirstLineRouted = 0,
          g_p25FirstLineDropped = 0;
long long g_p25WhyA[cooptalk::kTalkWhyCount];   /* A: END NOT_STARTED sent, by why */
volatile LONG64 g_p25MineMiss = 0, g_p25StartUnwound = 0, g_p25NestedCleared = 0;   /* P25 fold 1 [p25f1-glob]: any thread */
volatile LONG g_p25MissUid = 0;   /* P25 fold 1 L2: the last talker uid the owned mirror did not list (any thread -> the drain's recheck) */
long long g_p25MineMissConfirmed = 0, g_p25StalePrompt = 0, g_p25ThirdOwner = 0;   /* P25 fold 1: MAIN THREAD */
long long g_p25WhyB[cooptalk::kTalkWhyCount];   /* B: requests that opened nothing, by why (A's END, or B's own refusal) */
long long g_p25ReqNoLine = 0;   /* P25 fold 2 [p25f2-glob]: B, MAIN THREAD - requests sent for a click whose copy found no line */
int g_p25StartSeen = 0, g_p25StartHadLine = 0;   /* P25 fold 2: A, MAIN THREAD - the REQUEST's startPlayerConversation ran / had a line */

void TkLog(const std::string& s)
{
    ++g_tkLogged;
    SW_RATELOG(s_rlTkLogged, "[TALK] line", LogKindKey(s), 0, s);
}

/* P26s1 fold 1 L5: a refusal line has its own cap, so a busy session's ordinary lines never hide why something was not done. */
void TkLogFail(const std::string& s)
{
    ++g_tkFailLogged;
    SW_RATELOG(s_rlTkFailLogged, "[TALK] fail", LogKindKey(s), 0, s);
}

/* T-726: the P25 request lines (request sent, NOT requested, NOT started on either game, no answer) - a throttle per kind (the first 5,
   then every 100th, the line saying which one it is) instead of the lifetime caps above, so a long session keeps saying what became
   of the clicks. */
const int kTkP25LogSent = 0, kTkP25LogNotRequested = 1, kTkP25LogNotStartedB = 2, kTkP25LogNotStartedA = 3, kTkP25LogNoAnswer = 4,
          kTkP25LogKinds = 5;
long long g_tkP25LogN[kTkP25LogKinds];
void TkLogP25(int kind, const std::string& s)
{
    const long long n = ++g_tkP25LogN[kind];
    if (!cooptalk::TalkLogNthDue(n)) return;
    if (n <= 5) { DebugLog(s); return; }
    char t[64];
    std::sprintf(t, " (line %lld of this kind)", n);
    DebugLog(s + t);
}

volatile LONG64 g_tkPeerSpeakerRefused = 0;   /* conversations not started: the speaker is another player's character (any thread) */
/* 1 = who is a character of a peer's stand-in faction (a copy the other player drives). ANY THREAD: one guarded read, then
   pointer compares (IsPeerFaction). No C++ object here (C2712).
   T-1145 fold 1: main's one rule (T-840, coopsp::PlayerCharClass): the stand-in table OR the faction's record id - the table is empty
   right after a load until faction lookups refill it, and the record id (StandInRecordSlot: coop-p<n> or the old two-player id)
   answers in that window. This game's own player faction is never another player's (IsPlayerFaction first); unreadable = 0. */
int TkPeerTarget(void* who)
{
    if (who == 0) return 0;
    ::Faction* f = 0;
    __try { f = *(::Faction* const*)((const char*)who + kRootFaction); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    if (f == 0 || IsPlayerFaction(f)) return 0;
    const int inTable = IsPeerFaction(f) ? 1 : 0;
    const int rec = inTable != 0 ? -1 : StandInRecordSlot(f);
    return coopsp::PlayerCharClass(0, 1, inTable, rec) == 1 ? 1 : 0;
}

/* 1 = who is a character of a player's stand-in faction as startPlayerConversation's speaker test sees it: one in the stand-in table
   or an old save's coop-peer (IsStandInFaction), or a faction whose record id names a stand-in ("coop-p<n>", or the old "coop-peer")
   that the table does not hold (an old save's stand-in record, StandInRecordSlot). An unreadable record id is not refused. ANY
   THREAD: one guarded read here, pointer compares, and StandInRecordSlot's guarded record-id read. No C++ object here (C2712). */
int TkPlayerSpeaker(void* who)
{
    if (who == 0) return 0;
    ::Faction* f = 0;
    __try { f = *(::Faction* const*)((const char*)who + kRootFaction); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    if (f == 0) return 0;
    if (IsStandInFaction(f)) return 1;
    const int r = StandInRecordSlot(f);
    return (r >= 0 || r == -2) ? 1 : 0;
}

int TkMarkFind(void* dlg)
{
    if (dlg == 0) return -1;
    for (int i = 0; i < kTkMarks; ++i) if (g_tkMarks[i].dlg == dlg) return i;
    return -1;
}

/* ANY THREAD. The Dialogue's mark (an existing one is kept as it is), -1 when the table is full (or the claim kept colliding), -2
   when the Dialogue's mark is RELEASED (5) and waits for its safe point - the new start is refused, as with a full table.
   P26s1 fold 1 M1: *created = 1 only when THIS call made the mark - only the creator may drop it for a start that did not happen.
   P26s1 fold 1 L1: after the claim every other slot is rescanned; a second slot holding the same Dialogue (another thread claimed
   between the find and the CAS) makes this claim back out and try again (both sides see each other at worst: both retry). */
int TkMarkAdd(void* dlg, int* created)
{
    *created = 0;
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        const int f = TkMarkFind(dlg);
        if (f >= 0)
        {
            if (g_tkMarks[f].state == 5) return -2;
            ::InterlockedExchange(&g_tkMarks[f].engEnded, 0);   /* P26s5 fold 4: a new forwarded start - TkAfterStart replaces the old record */
            return f;
        }
        int i = 0;
        for (; i < kTkMarks; ++i)
            if (::InterlockedCompareExchangePointer((PVOID volatile*)&g_tkMarks[i].dlg, dlg, 0) == 0) break;
        if (i == kTkMarks) return -1;
        int dup = 0;
        for (int j = 0; j < kTkMarks; ++j) if (j != i && g_tkMarks[j].dlg == dlg) { dup = 1; break; }
        if (dup) { ::InterlockedExchangePointer((PVOID volatile*)&g_tkMarks[i].dlg, 0); continue; }
        g_tkMarks[i].me = SayReadPtr(dlg, kDlgMe);
        ::InterlockedExchange(&g_tkMarks[i].engEnded, 0);   /* P26s5 fold 4 */
        ::InterlockedExchange(&g_tkMarks[i].gen, g_tkGen);
        ::InterlockedExchange(&g_tkMarks[i].state, 1);
        ::InterlockedIncrement64(&g_tkMarked);
        *created = 1;
        return i;
    }
    return -1;
}

/* P26s1 fold 1: 1 = dlg has a mark that keeps THIS game's window shut (starting, open, ending). A RELEASED mark (5) does not - the
   conversation on it is the engine's own. ANY THREAD. */
int TkMarkSuppresses(void* dlg)
{
    const int i = TkMarkFind(dlg);
    if (i < 0) return 0;
    const LONG st = g_tkMarks[i].state;
    if (g_tkMarks[i].dlg != dlg) return 0;   /* P26s1 fold 2 N4: the slot was reused between the find and the read - st is another Dialogue's */
    return (st >= 1 && st <= 4) ? 1 : 0;
}

/* P26s1 fold 2 N5: A, MAIN THREAD - move mark i to `to` (1 starting / 2 open) only from 1 or 2, by compare-and-swap: a mark an
   off-thread start released (5) or an off-thread end took (3) is never pulled back. 1 moved (or already there), 0 not. */
int TkMarkMove(int i, LONG to)
{
    if (i < 0 || i >= kTkMarks) return 0;
    const LONG st = g_tkMarks[i].state;
    if (st != 1 && st != 2) return 0;
    return (::InterlockedCompareExchange(&g_tkMarks[i].state, to, st) == st) ? 1 : 0;
}

void TkMarkDrop(int i)
{
    if (i < 0 || i >= kTkMarks) return;
    ::InterlockedExchange(&g_tkMarks[i].state, 0);
    ::InterlockedExchange(&g_tkMarks[i].engEnded, 0);   /* P26s5 fold 4 */
    g_tkMarks[i].me = 0;
    ::InterlockedExchangePointer((PVOID volatile*)&g_tkMarks[i].dlg, 0);
}

/* up to cap bytes of the std::string at p into out: the length copied, -1 unreadable. No C++ object here (C2712). */
int TkReadStrPod(const void* p, char* out, int cap)
{
    if (p == 0) return -1;
    __try
    {
        const std::string& s = *(const std::string*)p;
        size_t n = s.size();
        if (n > (size_t)cap) n = (size_t)cap;
        if (n > 0) std::memcpy(out, s.data(), n);
        return (int)n;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

std::string TkStr(const void* p, int cap)
{
    char b[cooptalk::kTalkMaxText + 1];
    if (cap > (int)cooptalk::kTalkMaxText) cap = (int)cooptalk::kTalkMaxText;
    const int n = TkReadStrPod(p, b, cap);
    return n > 0 ? std::string(b, (size_t)n) : std::string();
}

/* P26s1 fold 1 L6: the full length of the std::string at p, -1 unreadable. No C++ object here (C2712). */
int TkStrLenPod(const void* p)
{
    if (p == 0) return -1;
    __try
    {
        const size_t n = ((const std::string*)p)->size();
        return n > 0x7FFFFFFF ? 0x7FFFFFFF : (int)n;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* the std::vector<std::string> at dlg + beginOff / endOff: its first max elements, each cut to cap. Its size, -1 unreadable.
   over (P26s1 fold 1 L6, optional): set to 1 when one of the elements read is longer than cap. */
int TkReadStrVec(void* dlg, size_t beginOff, size_t endOff, std::vector<std::string>* out, int max, int cap, int* over = 0)
{
    out->clear();
    const char* b = (const char*)SayReadPtr(dlg, beginOff);
    const char* e = (const char*)SayReadPtr(dlg, endOff);
    if (b == 0 && e == 0) return 0;
    if (b == 0 || e < b || (size_t)(e - b) % sizeof(std::string) != 0) return -1;
    const int n = (int)((size_t)(e - b) / sizeof(std::string));
    if (n > 256) return -1;
    for (int i = 0; i < n && i < max; ++i)
    {
        const char* s = b + (size_t)i * sizeof(std::string);
        if (over != 0 && TkStrLenPod(s) > cap) *over = 1;
        out->push_back(TkStr(s, cap));
    }
    return n;
}

/* the GameData string id of a DialogLineData (+0x1D8 data -> stringID), at most cap bytes; -1 unreadable. No C++ object. */
int TkLineSidPod(const void* line, char* out, int cap)
{
    if (line == 0) return -1;
    __try
    {
        const ::GameData* gd = *(::GameData* const*)((const char*)line + kLineGameData);
        if (gd == 0) return -1;
        const std::string& s = gd->stringID;
        size_t n = s.size();
        if (n > (size_t)cap) return -1;   /* longer than the wire allows: not forwardable */
        if (n > 0) std::memcpy(out, s.data(), n);
        return (int)n;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

std::string TkLineSid(const void* line)
{
    char b[cooptalk::kTalkMaxId + 1];
    const int n = TkLineSidPod(line, b, (int)cooptalk::kTalkMaxId);
    return n > 0 ? std::string(b, (size_t)n) : std::string();
}

/* T-1187 review fold 1: does a DialogLineData's GameData (+0x1D8) carry a non-empty 'change AI' or 'AI contract' reference list - the
   two lists the end call 0x2732F0 / 0x272700 puts on the NPC's squad (Read, build/decomp_2732f0.txt:28-55, 127-163; F1051)? The list
   map at GameData+0x2B8 is walked as T2TownHasVersionsPod (towngen.cpp) walks it: count +0x20, first node from the buckets +0x38 at
   +0x18; node: next +0, name +0x10, entries +0x38..+0x40. 1 one is not empty, 0 neither, -1 unreadable. No C++ object (C2712). */
static int TkLineAiRefPod(const void* line)
{
    if (line == 0) return -1;
    __try
    {
        const char* gd = *(const char* const*)((const char*)line + kLineGameData);
        if (gd == 0) return -1;
        const char* m = gd + 0x2B8;
        if (*(const unsigned long long*)(m + 0x20) == 0) return 0;
        const char* node = *(const char* const*)(*(const char* const*)(m + 0x38) + *(const long long*)(m + 0x18) * 8);
        int guard = 0;
        for (; node != 0 && guard < 4096; ++guard, node = *(const char* const*)node)
        {
            const char* s = node + 0x10;
            const unsigned long long len = *(const unsigned long long*)(s + 0x10), cap = *(const unsigned long long*)(s + 0x18);
            const char* txt = (cap > 15) ? *(const char* const*)s : s;
            const int named = (len == 9 && std::memcmp(txt, "change AI", 9) == 0) || (len == 11 && std::memcmp(txt, "AI contract", 11) == 0);
            if (named && *(const char* const*)(node + 0x40) != *(const char* const*)(node + 0x38)) return 1;
        }
        return guard >= 4096 ? -1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* A Character's Dialogue when it reads as one (me == c), else 0 (TalkDialogueOf's test). */
void* TkDialogueOf(void* c)
{
    if (c == 0 || SayPlausiblePtr(c) == 0) return 0;
    void* dlg = SayReadPtr(c, kCharDialogue);
    if (dlg == 0 || SayPlausiblePtr(dlg) == 0 || SayReadPtr(dlg, kDlgMe) != c) return 0;
    return dlg;
}

/* 1 = c is a live character now: the uid registry maps it back to itself, or it is in GameWorld's character update list.
   MAIN THREAD. Address compares only - c itself is not read. */
int TkLiveChar(void* c)
{
    if (c == 0) return 0;
    const unsigned int u = FindSpawnedUid(c);
    if (u != 0 && FindSpawned(u) == (::Character*)c) return 1;
    if (coop::GameWorldPtr() == 0) return 0;
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return 0;
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
        if ((void*)*it == c) return 1;
    return 0;
}

int TkLiveOwner(void* dlg, void* me) { return (dlg != 0 && me != 0 && TkLiveChar(me) && TkDialogueOf(me) == dlg) ? 1 : 0; }

/* The engine's endDialogue(dlg, true) WITHOUT our detour (the trampoline, or the entry when not hooked). 1 called, 0 not. */
int TkEndPod(void* dlg)
{
    TkEndDialogueFn fn = orig_endDialogue;
    if (fn == 0 && g_endDialogueHook != 1 && kTkEndDialogueRva != 0 && g_base != 0) fn = (TkEndDialogueFn)(g_base + (uintptr_t)kTkEndDialogueRva);
    if (fn == 0) return 0;
    __try { fn(dlg, true); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

std::string TkU(unsigned int v) { char b[16]; std::sprintf(b, "%u", v); return std::string(b); }
std::string TkI(long long v) { char b[24]; std::sprintf(b, "%lld", v); return std::string(b); }
std::string TkNameStr(void* c) { char n[48]; TalkName((::Character*)c, n); return std::string(n); }

void TkPurseTalkEnded(unsigned int uid);   /* below, with the purse table */
void TkTalkerFill(cooptalk::TalkMsg* m, const void* npc);   /* T-898: below, with the talker table */

/* T-858, A: the ACT seqs of conversation convId whose NPC-side part has not run - its held lines (and lines dropped at the hold
   cap) - listed on its END, so the talker's game gives back what it took for them (talkrefund.h). A line whose ACT_RESULT came and
   ran is no longer held, so it is never listed; a late ACT_RESULT for a listed line finds its conversation gone and runs nothing
   (TkApplyActResult's live test). A held carried-person line (takeOrders) is never listed: a late APPLIED still takes the person
   (TkTakeCarried), so it is never both refunded and taken. MAIN THREAD. */
static std::vector<unsigned int> TkUnrunFor(unsigned int convId)
{
    std::vector<unsigned int> out;
    for (size_t k = 0; k < g_tkActHolds.size(); ++k)
        if (g_tkActHolds[k].convId == convId && g_tkActHolds[k].takeOrders == 0
            && cooptalk::TalkHoldMayListUnrun(g_tkActHolds[k].n, g_tkActHolds[k].aiRef))   /* T-1187: also n 0 with a 'change AI' / 'AI contract' (the end call 0x2732F0's hire contract has not run); a talker-only line never (fold 1) */
            cooptalk::TalkUnrunAdd(&out, g_tkActHolds[k].seq, &g_tkUnrunOverflow);   /* past 16: counted (review LOW 2) */
    for (size_t k = 0; k < g_tkUnrunDropped.size();)
    {
        if (g_tkUnrunDropped[k].convId != convId) { ++k; continue; }
        cooptalk::TalkUnrunAdd(&out, g_tkUnrunDropped[k].seq, &g_tkUnrunOverflow);
        g_tkUnrunDropped.erase(g_tkUnrunDropped.begin() + (long)k);
    }
    g_tkUnrunListed += (long long)out.size();
    return out;
}

/* A, MAIN THREAD: end THIS game's side of a forwarded (or not-forwarded) conversation. The mark is kept through the engine's
   endDialogue (so its setInDialog(false) leaves the window alone), then dropped; END goes to the peer when sendReason != 0 and
   the conversation had been forwarded. callEnd 0 = the engine has already ended it. */
/* A, MAIN THREAD: the conversation's last line did not run (refused, not split, not sent, faulted) - its END names no line. */
void TkRanForget(void* dlg)
{
    std::map<void*, TkConv>::iterator it = g_tkConvs.find(dlg);
    if (it != g_tkConvs.end()) it->second.ranLine = 0;
}

/* T-478 step 3, A: counters for the bail line (43) - the conversation ended with END endsType 43 (sent / its line id unreadable) */
long long g_t478BailEndSent = 0, g_t478BailEndNoLine = 0;
long long g_t478SellEndSent = 0, g_t478SellEndNoLine = 0;   /* T-478 step 5, A: the same for the selling line (41) */
void TkEndOwn(void* dlg, void* me, int sendReason, const char* why, int callEnd, int endsType = 0,
              const std::string& endsLine = std::string())   /* P25: endsType on the END (1 / 11); T-478 step 3: 43 and its line's id */
{
    std::map<void*, TkConv>::iterator it = g_tkConvs.find(dlg);
    TkConv c;
    std::memset(&c, 0, sizeof(c));
    int had = 0;
    if (it != g_tkConvs.end()) { c = it->second; had = 1; g_tkConvs.erase(it); }
    if (had) OwFwdRoad(talkonewin::kRelFwdEnded, dlg, 0);   /* T-978 A forwarded: the NPC decides again (END, CLOSED, the mark's release) */
    if (had) TkPurseTalkEnded(c.targetUid);   /* a later talk never judges money replies by this talk's purse */
    if (had && c.engineEnded) callEnd = 0;   /* P26s5 fold 3: the engine already ended it - not again */
    if (me == 0 && had) me = c.me;
    const int i = TkMarkFind(dlg);
    if (i >= 0) { if (me == 0) me = g_tkMarks[i].me; ::InterlockedExchange(&g_tkMarks[i].state, 4); }
    int ended = -1;
    if (callEnd) ended = (!EngineWritesBlocked() && TkLiveOwner(dlg, me)) ? TkEndPod(dlg) : 0;
    if (i >= 0) TkMarkDrop(i);
    int sent = -1;
    if (had && sendReason != 0)
    {
        cooptalk::TalkMsg e;
        e.kind = cooptalk::kTalkEnd; e.convId = c.convId; e.npcUid = c.npcUid; e.targetUid = c.targetUid; e.reason = sendReason;
        e.endsType = endsType;   /* P25 step 5: the other game opens that window itself */
        if (endsType != 0) e.lineSid = endsLine;   /* the talker's game runs that line's case itself (41 / 42 / 43 / 48), and tells other mods of the line */
        else if (c.ranLine != 0 && (sendReason == cooptalk::kTalkEndAnswered || sendReason == cooptalk::kTalkEndEngine)) e.lineSid = TkLineSid(c.ranLine);   /* the closing line, or the last reply */
        e.unrun = TkUnrunFor(c.convId);   /* T-858: the paid lines this end leaves unrun - the other game refunds them */
        sent = net::SendTalk(e) ? 1 : 0;
        if (sent) ++g_tkEndSent;
        if (sent && endsType == 43) { if (endsLine.empty()) ++g_t478BailEndNoLine; else ++g_t478BailEndSent; }
        if (sent && endsType == 41) { if (endsLine.empty()) ++g_t478SellEndNoLine; else ++g_t478SellEndSent; }
        if (endsType == 41)
            TkLog("[TALK] A sell END conv=" + TkU(c.convId) + " slaver npc uid=" + TkU(c.npcUid) + " -> seller uid=" + TkU(c.targetUid)
                  + " endsType=41 line=" + (endsLine.empty() ? std::string("(unreadable - the seller's game opens nothing)") : endsLine)
                  + (sent ? " sent: the seller's game opens its own selling window" : " NOT sent (link down): no window opens"));
    }
    if (!had && ended != 1) return;   /* a not-forwarded start whose Dialogue is gone: counted by the caller only */
    TkLog("[TALK] A end conv=" + TkU(c.convId) + " npc uid=" + TkU(c.npcUid) + " -> target uid=" + TkU(c.targetUid)
          + " why=" + why + (endsType != 0 ? " endsType=" + TkI(endsType) + (cooptalk::TalkEndCarriesLine(endsType) ? " line=" + endsLine : std::string("")) : std::string(""))
          + " endDialogue=" + TkI(ended) + " END=" + (sent < 0 ? std::string("not sent")
          : (sent ? std::string("sent ") + cooptalk::TalkEndName(sendReason) : std::string("FAILED (link down)"))));
}

/* P26s1 fold 1: A, MAIN THREAD - a not-forwarded conversation still waiting to be ended on dlg is not ended after all (a new start
   replaced it, or the Dialogue was released to a conversation of this game's own). */
void TkCancelEndLater(void* dlg)
{
    for (size_t k = 0; k < g_tkEndLater.size(); )
        if (g_tkEndLater[k].dlg == dlg) g_tkEndLater.erase(g_tkEndLater.begin() + (long)k); else ++k;
}

/* P26s1 fold 1 H1: a start on a MARKED Dialogue toward a character that is NOT the other player's (this game's own player's
   character, or anyone) releases the mark BEFORE the original runs: the new conversation is the engine's own - its window opens,
   its lines reach the window, and nothing of ours ends it. MAIN THREAD: the old forwarded conversation (if any) ends now (END
   RESTARTED; no engine call - the new start replaces it) and a pending 'end later' is cancelled. OFF THREAD: the mark flips to
   RELEASED (5) from starting / open / ending-off-thread (never from 4 - our own end is already dropping it); the safe point
   finishes it. No C++ object on the off-thread path. */
void TkRelease(void* dlg)
{
    if (SayOnMainThread())
    {
        ++g_tkReleased;
        TkCancelEndLater(dlg);
        TkEndOwn(dlg, 0, cooptalk::kTalkEndRestarted, "the NPC started a conversation with a character that is not the other player's", 0);
        return;
    }
    for (int attempt = 0; attempt < 4; ++attempt)
    {
        const int i = TkMarkFind(dlg);
        if (i < 0) return;
        const LONG st = g_tkMarks[i].state;
        if (st < 1 || st > 3) return;
        if (::InterlockedCompareExchange(&g_tkMarks[i].state, 5, st) != st) continue;
        if (g_tkMarks[i].dlg != dlg) { ::InterlockedCompareExchange(&g_tkMarks[i].state, st, 5); continue; }   /* the slot was reused: put it back */
        ::InterlockedIncrement64(&g_tkReleasedOff);
        return;
    }
}

/* T-978 re-check 2026-11-03: 1 = the hand at dlg + off names who (TkHandIs for any of the Dialogue's hands). No C++ object. */
int TkHandAtIs(void* dlg, size_t off, void* who)
{
    if (dlg == 0 || who == 0) return 0;
    __try
    {
        const unsigned int* a = (const unsigned int*)((const char*)dlg + off + 8);
        const unsigned int* b = (const unsigned int*)((const char*)who + kCharHand + 8);
        for (int k = 0; k < 5; ++k) if (a[k] != b[k]) return 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* P26s1 fold 1 L3: 1 = the Dialogue's conversation target (the hand at +0x158) names who - the five id dwords at hand +0x8..+0x18
   equal who's own hand's (Character +0x58, H027; hand::operator=(RootObject*) 0x791A70 copies who +0x60..+0x70). No C++ object. */
int TkHandIs(void* dlg, void* who)
{
    return TkHandAtIs(dlg, kDlgTargetHand, who);
}

/* T-978 re-check 2026-11-03: the five id dwords of the hand at p + off (+0x8..+0x18) copied to w; 1 = read, 0 = unreadable (w
   zeroed). No C++ object. */
int TkHandWordsPod(const void* p, size_t off, unsigned int* w)
{
    for (int k = 0; k < 5; ++k) w[k] = 0;
    if (p == 0) return 0;
    __try
    {
        const unsigned int* a = (const unsigned int*)((const char*)p + off + 8);
        for (int k = 0; k < 5; ++k) w[k] = a[k];
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { for (int k = 0; k < 5; ++k) w[k] = 0; return 0; }
}

/* P26s1 fold 1: an int at base + off, 0 when unreadable. No C++ object here (C2712). */
int TkReadIntPod(const void* base, size_t off)
{
    if (base == 0) return 0;
    __try { return *(const int*)((const char*)base + off); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* P26s1 fold 2 N2: a byte at base + off, -1 when unreadable. No C++ object here (C2712). */
int TkReadBytePod(const void* base, size_t off)
{
    if (base == 0) return -1;
    __try { return (int)*(const unsigned char*)((const char*)base + off); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* P26s1 fold 1 H3 / fold 2 N2: 1 = this Dialogue is in a conversation now - its 'ended' flag (+0x148) is 0 AND it has a current line
   (+0x198) or a conversation event (+0x188), the engine's own test (0x683890:25 / 0x684B30:10). +0x188 is not cleared by every end:
   without the flag one old conversation would keep the Dialogue busy for good. An unreadable flag counts as not busy (as before). */
int TkDlgBusy(void* dlg) { return (TkReadBytePod(dlg, kDlgEnded) == 0 && (SayReadPtr(dlg, kDlgCurLine) != 0 || TkReadIntPod(dlg, kDlgConvEvent) != 0)) ? 1 : 0; }

/* 1 = a player's talk runs on this Dialogue (cooptalk::TalkNpcConvBusy: event 1; a remark of the character's own is talked over, not
   waited on, as the game's own talk start does). 0 for no Dialogue. */
int TkNpcConvBusy(void* dlg)
{
    if (dlg == 0) return 0;
    return cooptalk::TalkNpcConvBusy(TkReadBytePod(dlg, kDlgEnded), TkReadIntPod(dlg, kDlgConvEvent));
}

/* P26s1 fold 1 H3 / M5: the Dialogue THIS game's one dialogue window shows now, 0 none; (void*)1 when the window's address is not
   in the table (nothing can be told). */
void* TkWindowDlg()
{
    if (kDialogueWindowRva == 0 || g_base == 0) return (void*)1;
    void* w = SayReadPtr((void*)(g_base + (uintptr_t)kDialogueWindowRva), 0);
    return (w != 0) ? SayReadPtr(w, kWinDialogue) : 0;
}


/* T-726: 1 = who is this game's own player-faction character - the test TkP25Intercept makes (the uid registry, the any-thread owned
   mirror, the faction's player flag). ANY THREAD: one guarded read and address compares; no C++ object. */
int TkOrderIsMine(void* who)
{
    const unsigned int wu = FindSpawnedUid(who);
    if (wu == 0 || !net::IsUidMineAnyThread(wu)) return 0;
    ::Faction* const wf = (::Faction*)SayReadPtr(who, kRootFaction);
    return (wf != 0 && IsPlayerFaction(wf)) ? 1 : 0;
}

/* T-726: one talk order's plain values into the ring, after its sendEvent returned. ANY THREAD: guarded reads of the Dialogue the
   engine has just used, address compares, Interlocked ops; no lock, no allocation, no log; the thread's last error kept. busyCopy:
   not reached while the NPC is a copy whose Dialogue reads busy (the engine's own test) - not a cause of its own (sendEvent goes
   on to startPlayerConversation for event 1 whether the Dialogue is busy or not), shown beside the refusal line; site = the engine call site (an NPC's own
   walk-over arrival, Task_TalktoPlayer, also sends event 1 toward this game's player). A full slot is counted, never waited on. */
void TkOrderFinish(const TkOrderCtx* oc, void* dlg, void* who, void* ret)
{
    const DWORD le = ::GetLastError();
    ::InterlockedIncrement64(&g_tkOrders);
    void* const me = SayReadPtr(dlg, kDlgMe);
    const unsigned int nuid = (me != 0) ? FindSpawnedUid(me) : 0;
    const int busyCopy = (!oc->reached && nuid != 0 && !net::IsUidMineAnyThread(nuid) && TkDlgBusy(dlg)) ? 1 : 0;
    const unsigned long slot = (unsigned long)::InterlockedIncrement(&g_tkOrderHead) & (unsigned long)(kTkOrderRing - 1);
    TkOrderEntry& e = g_tkOrderRing[slot];
    if (::InterlockedCompareExchange(&e.state, 1, 0) != 0) { ::InterlockedIncrement64(&g_tkOrderDropped); ::SetLastError(le); return; }
    e.dlg = dlg; e.me = me; e.who = who; e.nuid = nuid; e.tuid = FindSpawnedUid(who); e.tid = ::GetCurrentThreadId();
    e.set = oc->set; e.reached = oc->reached; e.hadLine = oc->hadLine; e.started = oc->started; e.busyCopy = busyCopy;
    e.convEv = TkReadIntPod(dlg, kDlgConvEvent); e.gateDist = oc->gateDist;
    e.site = (g_base != 0 && (uintptr_t)ret > g_base) ? (unsigned long long)((uintptr_t)ret - g_base) : 0;
#ifdef SW_DEV_BUILD
// PROBE-START: P213
    e.p213Order = oc->p213Order;
// PROBE-END: P213
#endif
    ::InterlockedExchange(&e.state, 2);   /* a full barrier: the fields above are visible before 'ready' */
    ::InterlockedIncrement(&g_tkOrderPending);
    ::SetLastError(le);
}

/* A, MAIN THREAD: the PROMPT for the conversation now on dlg. 1 built; 0 no current line (the engine already ended it); -1 a
   current line but no reply (or unreadable); -2 the line's string id is unreadable or too long; -3 (P26s1 fold 1 L6) a reply's
   string id is longer than the wire allows - the other game could not name it back. *listed = the replies the engine lists: more than
   the PROMPT carries when the list is cut (TkRepliesCut says so once it is sent). */
int TkBuildPrompt(void* dlg, const TkConv& c, int ev, cooptalk::TalkMsg* p, int* listed)
{
    *listed = 0;
    void* cur = SayReadPtr(dlg, kDlgCurLine);
    if (cur == 0) return 0;
    p->kind = cooptalk::kTalkPrompt; p->convId = c.convId; p->npcUid = c.npcUid; p->targetUid = c.targetUid;
    p->event = (ev < 0 || ev > 254) ? 255 : ev;
    p->lineSid = TkLineSid(cur);
    if (p->lineSid.empty()) return -2;
    p->npcText = TkStr((const char*)dlg + kDlgNpcText, (int)cooptalk::kTalkMaxText);
    int over = 0;
    const int n = TkReadStrVec(dlg, kDlgReplyBegin, kDlgReplyEnd, &p->replyIds, (int)cooptalk::kTalkMaxReplies, (int)cooptalk::kTalkMaxId, &over);
    if (n <= 0) return -1;
    if (over) return -3;   /* P26s1 fold 1 L6 */
    *listed = n;
    TkReadStrVec(dlg, kDlgReplyTextBegin, kDlgReplyTextEnd, &p->replyTexts, (int)cooptalk::kTalkMaxReplies, (int)cooptalk::kTalkMaxText);
    while (p->replyTexts.size() < p->replyIds.size()) p->replyTexts.push_back(std::string());
    while (p->replyTexts.size() > p->replyIds.size()) p->replyTexts.pop_back();
    p->deadlineMs = 0;   /* P26s5 fold 5 (decision 229): no answer deadline - 0 = none (talkwire.h) */
    return 1;
}

/* A, MAIN THREAD: a sent PROMPT whose list was longer than the message carries. first = the talk's first line (TalkCutText). */
void TkRepliesCut(const cooptalk::TalkMsg& p, int listed, int first)
{
    const std::string cut = cooptalk::TalkCutText((int)p.replyIds.size(), listed, first);
    if (!cut.empty()) TkLog("[TALK] A conv=" + TkU(p.convId) + " line=" + p.lineSid + ": " + cut);
}

/* A, MAIN THREAD: after a start toward a peer's character - direct (right after the original returned) or from the ring (the
   K2 safe point). mark = the Dialogue's mark. */
void TkAfterStart(void* dlg, void* who, int started, int ev, int mark, int created)
{
    std::map<void*, TkConv>::iterator old = g_tkConvs.find(dlg);
    if (!started)
    {
        ++g_tkNotStarted;
        if (!created) { ++g_tkNotCreator; return; }   /* P26s1 fold 1 M1: a mark this call did not make is not this call's to drop */
        if (old == g_tkConvs.end() && g_tkMarks[mark].state == 1) TkMarkDrop(mark);
        return;
    }
    TkCancelEndLater(dlg);   /* P26s1 fold 1: the new start replaced a not-forwarded one still waiting to be ended */
    ::InterlockedExchange(&g_tkMarks[mark].gen, g_tkGen);
    unsigned int oldTarget = 0;   /* the replaced talk's target: its purse goes once this start has ended or replaced it */
    if (old != g_tkConvs.end())
    {
        const TkConv o = old->second;
        oldTarget = o.targetUid;
        g_tkConvs.erase(old);
        OwFwdRoad(talkonewin::kRelFwdEnded, dlg, 0);   /* T-978 A forwarded: the replaced conversation's hold goes (a forwarded new start takes it again) */
        ++g_tkRestarted;
        cooptalk::TalkMsg e;
        e.kind = cooptalk::kTalkEnd; e.convId = o.convId; e.npcUid = o.npcUid; e.targetUid = o.targetUid; e.reason = cooptalk::kTalkEndRestarted;
        e.unrun = TkUnrunFor(o.convId);   /* T-858 */
        if (net::SendTalk(e)) ++g_tkEndSent;
        TkLog("[TALK] A conv=" + TkU(o.convId) + " replaced by a new start on the same Dialogue - END RESTARTED");
    }
    void* me = SayReadPtr(dlg, kDlgMe);
    const unsigned int nuid = (me != 0) ? FindSpawnedUid(me) : 0;
    const unsigned int tuid = FindSpawnedUid(who);
    unsigned int peer = 0;
    const char* why = 0;
    if (nuid == 0) why = "the NPC has no uid (the other game has no copy of it)";
    else if (!net::IsUidMine(nuid)) why = "the NPC is a copy the other game drives (its owner decides)";
    else if (tuid == 0) why = "the target has no uid";
    else if (net::IsUidMine(tuid)) why = "the target is this game's own";
    else if (!net::UidOwnerPeer(tuid, &peer)) why = "no peer has claimed the target";
    else if (!TkHandIs(dlg, who)) { why = "the Dialogue's conversation target (+0x158) is not that character"; ++g_tkHandMismatch; }   /* P26s1 fold 1 L3 */
    TkConv c;
    std::memset(&c, 0, sizeof(c));
    c.npcUid = nuid; c.targetUid = tuid; c.peer = peer; c.me = me;
    cooptalk::TalkMsg p;
    int built = 0, listed = 0;
    if (why == 0)
    {
        c.convId = ++g_tkNextConv;
        if (c.convId == 0) c.convId = ++g_tkNextConv;
        built = TkBuildPrompt(dlg, c, ev, &p, &listed);
        if (built == 1 && dlg == g_p25StartDlg) p.reqId = g_p25ReqIdNow;   /* P25: the REQUEST this start answers */
        if (built == 0)
        {
            ++g_tkPromptNoReply; TkMarkDrop(mark);
            if (oldTarget != 0) TkPurseTalkEnded(oldTarget);
            TkLog("[TALK] A start toward uid=" + TkU(tuid) + " ended inside the engine (no current line) - nothing to forward");
            return;
        }
        if (built == -1) why = "the line has no reply the target could give";
        else if (built == -2) why = "the line's string id is unreadable or longer than 128 bytes";
        else if (built == -3) why = "a reply's string id is longer than 128 bytes (the other game could not name it back)";
        if (built == -3) ++g_tkIdTooLong; else if (built < 0) ++g_tkPromptNoReply;   /* P26s1 fold 1 L6 */
    }
    else ++g_tkNotOurs;
    if (why == 0)
    {
        if (!TkMarkMove(mark, 2)) why = "the Dialogue's mark was released or taken by an off-thread end first";   /* P26s1 fold 2 N5 */
        else if (!net::SendTalk(p)) { ++g_tkSendFailed; why = "the PROMPT could not be sent (link down)"; }
    }
    if (why != 0)
    {
        if (oldTarget != 0) TkPurseTalkEnded(oldTarget);   /* the replaced talk ended and nothing took its place */
        if (!TkMarkMove(mark, 1))   /* P26s1 fold 2 N5: released (5) / ending (3) - not this start's to keep shut; the safe point finishes it */
        {
            TkLogFail("[TALK] A start npc uid=" + TkU(nuid) + " -> target uid=" + TkU(tuid) + " NOT forwarded: " + why
                      + " - the mark is no longer this start's (released or ending); the safe point finishes it");
            return;
        }
        TkLater l; l.dlg = dlg; l.me = me;
        g_tkEndLater.push_back(l);
        TkLogFail("[TALK] A start npc uid=" + TkU(nuid) + " '" + TkNameStr(me) + "' -> target uid=" + TkU(tuid) + " '" + TkNameStr(who)
              + "' NOT forwarded: " + why + " - this game's window kept shut; the conversation ends at the next safe point");
        return;
    }
    c.line = SayReadPtr(dlg, kDlgCurLine); c.seq = 1; c.sentTick = ::GetTickCount(); c.ev = p.event;   /* P26 stage 4 */
    g_tkConvs[dlg] = c;
    OwFwdAfterForward(dlg, me, nuid);   /* T-978 A forwarded: the NPC stops deciding while the other player's window shows it */
    if (oldTarget != 0 && oldTarget != c.targetUid) TkPurseTalkEnded(oldTarget);   /* after the new talk is in the table: the replaced target's purse */
    ++g_tkPromptSent;
    const std::string rs = cooptalk::TalkRepliesText(p.replyIds, p.replyTexts);
    char evs[8];
    std::sprintf(evs, "0x%X", (unsigned int)p.event);
    TkLog("[TALK] A PROMPT sent conv=" + TkU(c.convId) + " npc uid=" + TkU(nuid) + " '" + TkNameStr(me) + "' -> target uid="
          + TkU(tuid) + " '" + TkNameStr(who) + "' peer=" + TkU(peer) + " ev=" + evs + " line=" + p.lineSid + " replies="
          + TkI((long long)p.replyIds.size()) + " text='" + p.npcText.substr(0, 120) + "' [" + rs + "]" + (p.reqId != 0 ? " req=" + TkU(p.reqId) + " (the other player's own click)" : std::string(""))
          + " - this game's window kept shut; seq=1, no answer deadline");   /* P26s5 fold 5 */
    TkRepliesCut(p, listed, 1);
}

/* A: a start the stage-0 ring carried to the safe point (MAIN THREAD). live = the NPC and the target passed the drain's checks. */
/* P26s1 fold 1 H1: the ring carries EVERY off-thread startPlayerConversation, so only a live entry toward the other player's character
   may touch the mark - a start toward anyone else released it (TkRelease) and is the engine's own. A stale entry no longer drops
   the mark: an open conversation whose NPC is gone is ended by the liveness sweep (M2), a start never forwarded by the orphan sweep. */
void TkFromRing(void* dlg, void* who, int ev, int live)
{
    const int i = TkMarkFind(dlg);
    if (i < 0) return;
    if (!live) { ++g_tkStale; return; }
    if (!TkPeerTarget(who)) return;
    const LONG st = g_tkMarks[i].state;
    if (st != 1 && st != 2) return;   /* released (5) or ending (3 / 4): the safe point finishes it */
    TkAfterStart(dlg, who, 1, ev, i, 0);
}

/* B: close the mirror (MAIN THREAD). */
void TkMirrorOff()
{
    g_tkMirror.active = 0;
    g_tkMirror.dlg = 0;
    ::InterlockedExchangePointer((PVOID volatile*)&g_tkMirrorDlgAny, 0);
}

/* P26s1 fold 1 M2 / M4: 1 = the mirrored NPC copy is still that uid's character and still owns the mirrored Dialogue (TkApplyEnd's
   test). MAIN THREAD. */
int TkMirrorLive(const TkMirror& m)
{
    return (m.dlg != 0 && m.me != 0 && FindSpawned(m.npcUid) == (::Character*)m.me && TkDialogueOf(m.me) == m.dlg) ? 1 : 0;
}

/* 1 = this conversation's window was closed before its closing line was told; its END is still to come */
static int TkTellClosed(const TkMirror& mi) { return (g_tkTell.closed && g_tkTell.convId == mi.convId) ? 1 : 0; }

/* B: the mirrored window ended outside our own calls - ANSWER CLOSED (always: P26s4 fold 1 M1). Off the main thread only a
   flag is set; the safe point finishes it. A mirror whose window this mod closed itself before its closing line was told (TkTellClosed)
   stays on record until the END, which opens the line's own window (trade, selling): the copy's Dialogue is free by then, and what it
   does is no end of ours. Only a copy that left ends it (gone 1). */
void TkMirrorClosed(void* dlg, const char* why, int gone = 0)
{
    if (SayOnMainThread() == 0) { ::InterlockedExchange(&g_tkMirrorClosedOff, 1); return; }
    if (!g_tkMirror.active || dlg != g_tkMirror.dlg || dlg == g_tkApplyDlg) return;
    if (!gone && TkTellClosed(g_tkMirror)) return;
    const TkMirror m = g_tkMirror;
    TkMirrorOff();
    g_tkClosedPeer = m.peer; g_tkClosedConv = m.convId;   /* P26s4 fold 1 M1: a later PROMPT naming it is answered CLOSED, never re-opened */
    /* P26s4 fold 1 M1: CLOSED goes also after this game's reply - in stage 4 the NPC's game goes on after an ANSWER (its next line
       comes as a PROMPT), so it must learn the window closed; a CLOSED that reaches it after its side ended is ignored there. */
    cooptalk::TalkMsg a;
    a.kind = cooptalk::kTalkAnswer; a.convId = m.convId; a.npcUid = m.npcUid; a.targetUid = m.targetUid;
    a.result = cooptalk::kTalkAnsClosed; a.index = -1;
    const int sent = net::SendTalk(a) ? 1 : 0;
    if (sent) ++g_tkClosedSent;
    TkLog("[TALK] B window closed conv=" + TkU(m.convId) + " by " + why + " - ANSWER CLOSED " + (sent ? "sent" : "FAILED (link down)")
          + (m.answered ? " (after this game's reply - the NPC's game ends its side)" : ""));
}

/* A character's faction's purse - Faction (+0x10) -> Ownerships (+0x80) -> money (+0x88): hire.cpp MoneyPod's reads (Confirmed
   there), the object _doActions' TAKE_MONEY / GIVE_MONEY write (67fad0:1636, 1688) and the one the engine's money condition reads
   for the local player (0x670AA0). 1 read, 0 not. ANY THREAD, no C++ object. */
int TkPurseMoneyPod(void* c, int* out)
{
    if (c == 0) return 0;
    __try
    {
        const char* f = *(const char* const*)((const char*)c + kRootFaction);
        if (f == 0) return 0;
        const char* o = *(const char* const*)(f + 0x80);
        if (o == 0) return 0;
        *out = *(const int*)(o + 0x88);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* B, MAIN THREAD: the player clicked reply `index` in the mirrored window - ANSWER, the engine's own reply is NOT run here. */
void TkMirrorAnswer(int index)
{
    ++g_tkClicks;
    if (g_tkMirror.answered) { TkLog("[TALK] B click index=" + TkI(index) + " conv=" + TkU(g_tkMirror.convId) + " ignored - already answered, waiting for the NPC's game"); return; }
    std::vector<std::string> ids;
    TkReadStrVec(g_tkMirror.dlg, kDlgReplyBegin, kDlgReplyEnd, &ids, 256, (int)cooptalk::kTalkMaxId);
    cooptalk::TalkMsg a;
    a.kind = cooptalk::kTalkAnswer; a.convId = g_tkMirror.convId; a.npcUid = g_tkMirror.npcUid; a.targetUid = g_tkMirror.targetUid;
    a.result = cooptalk::kTalkAnsReply; a.index = index;
    a.replyId = (index >= 0 && (size_t)index < ids.size()) ? ids[(size_t)index] : std::string();
    {   /* the talker's purse: the NPC's game judges the next line's money replies by it */
        int pv = -1;
        ::Character* const me = FindSpawned(g_tkMirror.targetUid);
        a.purse = (me != 0 && TkPurseMoneyPod(me, &pv)) ? pv : -1;
    }
    TkTalkerFill(&a, FindSpawned(g_tkMirror.npcUid));   /* T-898: the talker block, read now - the NPC's game judges the next line by it */
    const int sent = net::SendTalk(a) ? 1 : 0;
    if (sent)
    {
        ++g_tkAnsSent; g_tkMirror.answered = 1;
        TkTellBook tell;   /* told once the NPC's game has applied it (TkTellReply) */
        tell.convId = a.convId; tell.replySid = a.replyId; tell.shownArrived = g_tkTell.shownArrived;
        tell.replyState = a.replyId.empty() ? cooptalk::kTalkTellNone : cooptalk::kTalkTellWaits;
        g_tkTell = tell;
    }
    TkLog("[TALK] B ANSWER " + std::string(sent ? "sent" : "FAILED (link down)") + " conv=" + TkU(a.convId) + " index=" + TkI(index)
          + " id=" + a.replyId + " - the reply runs on the NPC's game; the window stays until its next line (PROMPT) or its END");
}

/* THE CONVERSATION WINDOW LOG (owner decision 1410 c, T-978). For a report like "my character answered an NPC by itself": every
   conversation THIS game's own dialogue window shows (only this game's own player's conversations) - when it opens and by what,
   each line the game's own next-line step says in it (Dialogue::triggerNextLine, which Dialogue::update calls when the speech
   timers run out; those count down only while the pause byte is clear, decomp_684600:98-122) with the replies the window offered
   as the step began and whether a reply was clicked since the line before, each reply click and where it came from (this window,
   a window copying another game's conversation, or the mod's own call), the conversation's ends, and the close with how long the
   window was open. The update step can end the window's conversation and step the OTHER speaker's object (decomp_684600:141-148),
   and a line is said on its speaker's object (decomp_683c90:68-78): a step on this game's own character's object in the window's
   conversation prints as obj=partner; other steps while the window is up are counted (otherNextLines). Every line carries the
   pause byte. Line forms, the cap and the step sorting: src/common/talklog.h (at most 200 lines a launch, then one cap line).
   LOG ONLY: every hook calls the original unchanged; nothing is written to the game. ANY THREAD: the window record sits behind a
   spin lock held only for field copies (never across an engine call or a log write); every game read is an SEH-guarded helper.
   A record whose object the window no longer shows (freed or swapped without setInDialog(false)) closes as by=gone at the next
   step or hook that sees it, so a reused address never logs against it.
   HOOKS, each failing closed: the next-line step (row DialogueTriggerNextLine) is hooked here - no row or a failed hook = no
   NEXTLINE lines, said once in the install line, the game unaffected; OPEN / CLICK / END / CLOSE ride on the existing talk hooks
   setInDialog / replyClicked / endDialogue (their states are in the same install line). No pause byte row = paused=-1.
   COST: the next-line step runs for every conversation in the world (NPC chatter, a few a second in a crowd). With no window up
   it adds two guarded pointer reads, one uncontended interlocked lock and compares; while a window is up, a step on another
   object adds up to four guarded reads (and the owner test only when one of them matches). */
const char* TalkHookState(int s);   /* below */
typedef void (*TalkLogNextLineFn)(void* dlg, void* line);
TalkLogNextLineFn orig_talkLogNextLine = 0;
int g_talkLogNextLineHook = 0;               /* 1 installed, -1 AddHook FAILED, -2 no table address */
/* T-978 (owner 1445 a): the character a Dialogue's conversation is with is NOT a pointer field: it is the hand at +0x158
   (kDlgTargetHand; sayLine resolves it through the hand lookups, decomp_682f10:46-66; startPlayerConversation fills it through
   hand::operator=(RootObject*) 0x791A70). +0x190 (read here before) is the dialog package, which endDialogue clears - a pointer
   compare there never matched, so obj=partner never printed. TalkLogPartner compares hands (TkHandIs). */
volatile LONG g_talkLogLines = 0;            /* lines written this launch (talklog::CapStep) */
volatile LONG g_talkLogLock = 0;             /* the spin lock around g_talkLogWin */
/* the window's record: its Dialogue, when it opened, its number, its counts; clickSince = a click seen since the last line;
   lastMs = when the last line, click or the open was */
struct TalkLogWin { void* dlg; DWORD openMs; DWORD lastMs; LONG n; LONG steps; LONG partner; LONG other; LONG clicks; LONG ends; LONG clickSince; };
TalkLogWin g_talkLogWin = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
LONG g_talkLogOpens = 0;
PVOID volatile g_talkLogStartDlg = 0;        /* the newest startPlayerConversation's Dialogue and `who` (any thread): OPEN's talker */
PVOID volatile g_talkLogStartWho = 0;

void TalkLogLock() { while (::InterlockedCompareExchange(&g_talkLogLock, 1, 0) != 0) ::SwitchToThread(); }
void TalkLogUnlock() { ::InterlockedExchange(&g_talkLogLock, 0); }

/* 1 paused, 0 running, -1 unreadable / no row. No C++ object (C2712). */
int TalkLogPaused()
{
    if (kTalkLogPauseByteRva == 0 || g_base == 0) return -1;
    __try { return (*(volatile const unsigned char*)(g_base + (uintptr_t)kTalkLogPauseByteRva) != 0) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

int TalkLogMain() { return SayOnMainThread() != 0 ? 1 : 0; }

/* 1 = the mod itself is calling the engine on this Dialogue (copying another game's conversation; g_tkApplyDlg is main-thread only) */
int TalkLogByMod(void* dlg) { return (dlg != 0 && SayOnMainThread() != 0 && dlg == g_tkApplyDlg) ? 1 : 0; }

void TalkLogLine(const std::string& s)
{
    const int step = talklog::CapStep((long)::InterlockedIncrement(&g_talkLogLines));
    if (step == 0) return;
    DebugLog(s);
    if (step == 2) DebugLog(talklog::CapLine());
}

/* 1 = this game's dialogue window shows dlg now, 0 = it does not, -1 = the window's address is not in the table */
int TalkLogIsWindow(void* dlg)
{
    void* const w = TkWindowDlg();
    if (w == (void*)1) return -1;
    return (dlg != 0 && w == dlg) ? 1 : 0;
}

std::string TalkLogSince(DWORD ms) { return talklog::Sec((unsigned int)::GetTickCount(), (unsigned int)ms); }

/* the start's Dialogue and talker are forgotten once that conversation ends or closes */
void TalkLogForgetStart(void* dlg)
{
    if (dlg != 0 && ::InterlockedCompareExchangePointer(&g_talkLogStartDlg, 0, dlg) == dlg) ::InterlockedExchangePointer(&g_talkLogStartWho, 0);
}

/* the window record ends (caller holds no lock): one CLOSE line */
void TalkLogCloseLine(const TalkLogWin& w, const char* by)
{
    TalkLogForgetStart(w.dlg);
    TalkLogLine(talklog::CloseLine((long)w.n, by, TalkLogSince(w.openMs), (long)w.steps, (long)w.partner, (long)w.other, (long)w.clicks,
                                   (long)w.ends, TalkLogPaused(), TalkLogMain()));
}

/* the record of dlg (if it is the open one) ends: one CLOSE line. by: a literal. */
void TalkLogDrop(void* dlg, const char* by)
{
    TalkLogWin w; w.dlg = 0;
    TalkLogLock();
    if (dlg != 0 && g_talkLogWin.dlg == dlg) { w = g_talkLogWin; g_talkLogWin.dlg = 0; }
    TalkLogUnlock();
    if (w.dlg != 0) TalkLogCloseLine(w, by);
}

/* the window shows dlg: a new record (the one before it, if another Dialogue, is closed as replaced). by: a literal. */
void TalkLogOpen(void* dlg, const char* by)
{
    TalkLogWin old; old.dlg = 0;
    LONG n = 0;
    TalkLogLock();
    if (g_talkLogWin.dlg == dlg) { TalkLogUnlock(); return; }
    if (g_talkLogWin.dlg != 0) old = g_talkLogWin;
    n = ++g_talkLogOpens;
    g_talkLogWin.dlg = dlg; g_talkLogWin.openMs = ::GetTickCount(); g_talkLogWin.lastMs = g_talkLogWin.openMs; g_talkLogWin.n = n;
    g_talkLogWin.steps = 0; g_talkLogWin.partner = 0; g_talkLogWin.other = 0; g_talkLogWin.clicks = 0; g_talkLogWin.ends = 0;
    g_talkLogWin.clickSince = 0;
    TalkLogUnlock();
    ::InterlockedExchange(&g_owHeldNew, 1);   /* T-978 D: a new conversation in the window - the next window step judges a held button */
    if (old.dlg != 0) TalkLogCloseLine(old, "replaced");
    if (old.dlg != 0) OwFrzRoad(talkonewin::kRelReplaced, old.dlg, 0);   /* T-978 A */
    void* const npc = SayReadPtr(dlg, kDlgMe);
    void* const sd = g_talkLogStartDlg;
    void* const who = (sd == dlg) ? (void*)g_talkLogStartWho : 0;
    TalkLogLine(talklog::OpenLine((long)n, by, TkNameStr(npc), who != 0 ? TkNameStr(who) : std::string(), who != 0 ? (TkOrderIsMine(who) ? 1 : 0) : -1,
                                  TalkLogByMod(dlg), TalkLogPaused(), TalkLogMain()));
}

/* the window's record for dlg: 1 = it is the open record and the window still shows dlg (*w filled), else 0. A record whose
   object the window no longer shows is closed here (by=gone). */
int TalkLogTracked(void* dlg, TalkLogWin* w)
{
    if (dlg == 0) return 0;
    int r = 0;
    TalkLogLock();
    if (g_talkLogWin.dlg == dlg) { *w = g_talkLogWin; r = 1; }
    TalkLogUnlock();
    if (r && TalkLogIsWindow(dlg) == 0) { TalkLogDrop(dlg, "gone"); return 0; }
    return r;
}

/* the tracked window (dlg) or, when the window shows dlg with no record yet, a record opened now (by). 1 = tracked (*w). */
int TalkLogTrackOrOpen(void* dlg, TalkLogWin* w, const char* by)
{
    if (TalkLogTracked(dlg, w)) return 1;
    if (dlg == 0 || TalkLogIsWindow(dlg) != 1) return 0;
    TalkLogOpen(dlg, by);
    return TalkLogTracked(dlg, w);
}

/* 1 = dlg's owner is this game's own character in the conversation the window shows (shown): shown's target hand (+0x158)
   names dlg's owner, or dlg's target hand names shown's owner. Hand compares first (five id dwords each); the owner test only on
   a match. Any thread, guarded reads. */
int TalkLogPartner(void* dlg, void* shown)
{
    void* const me = SayReadPtr(dlg, kDlgMe);
    if (me == 0 || shown == 0) return 0;
    if (!TkHandIs(shown, me) && !TkHandIs(dlg, SayReadPtr(shown, kDlgMe))) return 0;
    return TkOrderIsMine(me) ? 1 : 0;
}

void detour_talkLogNextLine(void* dlg, void* line)
{
    void* const shown = TkWindowDlg();
    TalkLogLock();
    void* const rec = g_talkLogWin.dlg;
    TalkLogUnlock();
    int kind = talklog::StepKind(dlg, shown, rec, 0);
    if (kind == talklog::kStepOther && TalkLogPartner(dlg, shown)) kind = talklog::kStepPartner;
    if (kind == talklog::kStepGone) TalkLogDrop(rec, "gone");
    if (kind == talklog::kStepOther)
    {
        TalkLogLock();
        if (g_talkLogWin.dlg == rec) ++g_talkLogWin.other;
        TalkLogUnlock();
    }
    TalkLogWin w;
    const int partner = (kind == talklog::kStepPartner) ? 1 : 0;
    void* const win = partner ? shown : dlg;   /* the window's own object: its record and its replies */
    if ((kind != talklog::kStepWindow && !partner) || !TalkLogTrackOrOpen(win, &w, "nextLine")) { orig_talkLogNextLine(dlg, line); return; }
    const int paused = TalkLogPaused(), mod = (TalkLogByMod(win) || TalkLogByMod(dlg)) ? 1 : 0, onMain = TalkLogMain();   /* as the step began */
    std::vector<std::string> ids;
    const int offered = TkReadStrVec(win, kDlgReplyBegin, kDlgReplyEnd, &ids, 16, 8);   /* the replies the window offered as the step began */
    orig_talkLogNextLine(dlg, line);
    ids.clear();
    const int replies = TkReadStrVec(win, kDlgReplyBegin, kDlgReplyEnd, &ids, 16, 8);
    LONG clicked = 0;
    DWORD last = w.lastMs;
    int same = 0;
    TalkLogLock();
    if (g_talkLogWin.dlg == win && g_talkLogWin.n == w.n)
    {
        same = 1;
        clicked = g_talkLogWin.clickSince; last = g_talkLogWin.lastMs;
        if (partner) ++g_talkLogWin.partner; else ++g_talkLogWin.steps;
        g_talkLogWin.clickSince = 0; g_talkLogWin.lastMs = ::GetTickCount();
    }
    TalkLogUnlock();
    if (!same) return;   /* the window moved on to another conversation during the step: that one has its own record */
    TalkLogLine(talklog::NextLineLine((long)w.n, TalkLogSince(w.openMs), partner, mod, clicked != 0 ? 1 : 0, TalkLogSince(last), (long)offered,
                                      TkStr((const char*)dlg + kDlgNpcText, 80), replies, TkReadBytePod(dlg, kDlgEnded) != 0 ? 1 : 0,
                                      TalkLogIsWindow(win), paused, onMain));
}

void TalkLogClick(void* dlg, int index)
{
    TalkLogWin w;
    if (!TalkLogTrackOrOpen(dlg, &w, "click")) return;
    TalkLogLock();
    if (g_talkLogWin.dlg == dlg && g_talkLogWin.n == w.n) { ++g_talkLogWin.clicks; g_talkLogWin.clickSince = 1; g_talkLogWin.lastMs = ::GetTickCount(); }
    TalkLogUnlock();
    std::vector<std::string> texts;
    const int replies = TkReadStrVec(dlg, kDlgReplyTextBegin, kDlgReplyTextEnd, &texts, (int)cooptalk::kTalkMaxReplies, 60);
    const std::string rt = (index >= 0 && (size_t)index < texts.size()) ? texts[(size_t)index] : std::string("?");
    TalkLogLine(talklog::ClickLine((long)w.n, TalkLogSince(w.openMs), index, replies, rt, TalkLogByMod(dlg), dlg == g_tkMirrorDlgAny ? 1 : 0,
                                   TalkLogPaused(), TalkLogMain()));
}

/* T-1379 / T-1380: ANY THREAD - module+offset of a code address (the end's caller); "?+0x<address>" in no module */
std::string TalkLogPlace(void* ret)
{
    HMODULE m = 0;
    char path[MAX_PATH];
    path[0] = 0;
    if (ret != 0 && ::GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)ret, &m) && m != 0)
    {
        const DWORD n = ::GetModuleFileNameA(m, path, MAX_PATH);
        if (n == 0 || n >= MAX_PATH) path[0] = 0; else path[n] = 0;
    }
    else m = 0;
    return talklog::Place(talklog::FileNameOnly(path), m != 0 ? (unsigned long long)((uintptr_t)ret - (uintptr_t)m) : (unsigned long long)(uintptr_t)ret,
                          m != 0 ? 1 : 0);
}

volatile LONG g_talkLogEarlyLines = 0;   /* EARLY END lines this launch its gate let through (T-1546 e) */
static swlogbudget::Gate s_rlTalkLogEarlyLines;   /* [TALKLOG] EARLY END */

/* detour_endDialogue, ANY THREAD. ret: the end's caller (detour_endDialogue's return address - the engine's call site; the thunk is
   a plain jmp). The window's own conversation ending within 1 s of opening also gets one EARLY END line (T-1380: what cut it). */
void TalkLogEnd(void* dlg, bool fin, void* ret)
{
    TalkLogWin w;
    if (!TalkLogTracked(dlg, &w)) return;
    TalkLogForgetStart(dlg);   /* only the window's own conversation: a start may end the same object's earlier chatter first */
    TalkLogLock();
    if (g_talkLogWin.dlg == dlg && g_talkLogWin.n == w.n) ++g_talkLogWin.ends;
    TalkLogUnlock();
    TalkLogLine(talklog::EndLine((long)w.n, TalkLogSince(w.openMs), fin ? 1 : 0, TalkLogByMod(dlg), TalkLogPaused(), TalkLogMain()));
    if (!talklog::EarlyEnd((unsigned int)::GetTickCount(), (unsigned int)w.openMs)) return;
    const int sw_qd = QuietLogDecide(&s_rlTalkLogEarlyLines, "[TALKLOG] EARLY END", 0, 0);   /* T-1546 e: refills, about 5 a minute */
    if (sw_qd == kLogGateDrop) return;
    ::InterlockedIncrement(&g_talkLogEarlyLines);
    const DWORD le = ::GetLastError();   /* off the main thread the engine's caller may still read it */
    const unsigned long tid = (unsigned long)::GetCurrentThreadId();
    RateLogOut(sw_qd, talklog::EarlyEndLine((long)w.n, TalkLogSince(w.openMs), fin ? 1 : 0, TalkLogPlace(ret), tid, EngineThreadNameOf(tid), TalkLogPaused(),
                                   TalkLogMain()));
    ::SetLastError(le);
}

void TalkLogClose(void* dlg)
{
    TalkLogForgetStart(dlg);
    TalkLogDrop(dlg, "setInDialog(false)");
}

/* After the setInDialog / endDialogue / replyClicked hooks (InstallTalkStarters): the next-line hook and one install line. */
void TalkLogInstall()
{
    if (kTalkLogNextLineRva == 0) g_talkLogNextLineHook = -2;
    else g_talkLogNextLineHook = (coop::AddHook((void*)(g_base + kTalkLogNextLineRva), (void*)&detour_talkLogNextLine,
                                                (void**)&orig_talkLogNextLine) == coop::SUCCESS) ? 1 : -1;
    char b[400];
    std::sprintf(b, "[TALKLOG] install (log only): nextLine 0x%llX=%s setInDialog=%s replyClicked=%s endDialogue=%s pauseByte=%s"
                 " - at most %ld conversation window lines a launch",
                 kTalkLogNextLineRva, TalkHookState(g_talkLogNextLineHook), TalkHookState(g_setInDialogHook), TalkHookState(g_replyClickedHook),
                 TalkHookState(g_endDialogueHook), kTalkLogPauseByteRva != 0 ? "row" : "noAddress", talklog::kCap);
    if (g_talkLogNextLineHook == 1 && g_setInDialogHook == 1 && g_replyClickedHook == 1 && g_endDialogueHook == 1 && kTalkLogPauseByteRva != 0)
        DebugLog(std::string(b));
    else ErrorLog(std::string(b));
}


/* T-978 A: the frozen NPC's speed as the hold begins (a walk already under way is not stopped by the hold - the run shows it).
   SEH-guarded, no C++ object. -1 = unreadable. */
static float OwSpeedPod(void* c)
{
    float v = -1.0f;
    if (c == 0) return v;
    __try { v = ((::Character*)c)->currentMoveSpeed(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { v = -1.0f; }
    return v;
}

static const char* OwRoadName(int road)
{
    switch (road)
    {
    case talkonewin::kRelSetInDialogOff: return "the window closed (setInDialog(false))";
    case talkonewin::kRelEndDialogue:    return "the conversation ended (endDialogue - an attack's break-off too)";
    case talkonewin::kRelReplaced:       return "another conversation took the window";
    case talkonewin::kRelDestroyed:      return "the NPC was destroyed";
    case talkonewin::kRelLinkDropped:    return "the link to the other game dropped";
    case talkonewin::kRelTeardown:       return "the world is torn down or loading";
    case talkonewin::kRelFwdEnded:       return "the forwarded conversation ended (END, CLOSED, the mark's release or a restart)";
    default:                             return "the window no longer shows it";
    }
}

/* T-978 A: one road the frozen conversation ends by (talkonewin::ReleaseMatches / ReleaseAction). MAIN THREAD; called off it, a
   road naming the frozen conversation is asked of the next safe point (OwFrzDrain). The hold goes by the character's ADDRESS
   (ReleaseGateForObject: the object is not touched); a character handed over meanwhile (no longer this game's own) keeps its hold -
   it is the copy gate's now. */
void OwFrzRoad(int road, void* dlg, const void* obj)
{
    if (SayOnMainThread() == 0)
    {
        void* const fd = g_frzDlgAny;
        if (fd == 0) return;
        if ((road == talkonewin::kRelSetInDialogOff || road == talkonewin::kRelEndDialogue || road == talkonewin::kRelReplaced) && dlg != fd) return;
        ::InterlockedExchangePointer(&g_frzAskDlg, fd);
        ::InterlockedExchange(&g_frzAsk, (LONG)road + 1);
        ::InterlockedIncrement64(&g_frzAskOff);
        return;
    }
    OwFwdRoad(road, dlg, obj);   /* the forwarded conversations' holds: the roads that apply to them (talkonewin::FwdRoad) */
    if (!talkonewin::ReleaseMatches(&g_frz, road, dlg, obj)) return;
    const talkonewin::Frozen f = g_frz;
    g_frz.set = 0; g_frz.dlg = 0; g_frz.npc = 0; g_frz.uid = 0;
    ::InterlockedExchangePointer(&g_frzDlgAny, 0);
    OwFrzLetGo(f, road, 0);
}

/* T-978 A: a slot's hold let go by one road (the slot already emptied). By the character's ADDRESS (ReleaseGateForObject: the
   object is not touched); a character handed over meanwhile (no longer this game's own) keeps its hold - the copy gate's now.
   fwd = a forwarded conversation's slot. MAIN THREAD. */
static void OwFrzLetGo(const talkonewin::Frozen& f, int road, int fwd)
{
    int stillMine = 0;
    if (road != talkonewin::kRelTeardown && road != talkonewin::kRelDestroyed)
        stillMine = (f.uid != 0 && FindSpawnedUid(f.npc) == f.uid && net::IsUidMine(f.uid)) ? 1 : 0;
    const int act = talkonewin::ReleaseAction(road, stillMine);
    int freed = 0;
    if (act == talkonewin::kActRelease) { freed = ReleaseGateForObject(f.npc); if (fwd) g_fwdFreed += freed; else g_frzFreed += freed; }
    else if (fwd) ++g_fwdForgot; else ++g_frzForgot;
    ++g_frzRel[road];
    if (const int sw_qd = (++g_frzLogged, QuietLogDecide(&s_rlFrzLogged, "[TALK] A", 0, 0)))
    {
        char b[360];
        std::sprintf(b, "[TALK] A: the NPC (uid %u) talked to%s decides again - %s; %s", f.uid,
                     fwd ? " (its conversation forwarded to the other player)" : "", OwRoadName(road),
                     act == talkonewin::kActRelease ? (freed > 0 ? "its hold released" : "no hold was left to release")
                     : (road == talkonewin::kRelTeardown ? "the world's own teardown freed every hold" : "no longer this game's own: its hold is left to the copy gate"));
        RateLogOut(sw_qd, std::string(b));
    }
}

/* T-978 A forwarded: one road for the forwarded conversations' holds - each slot it names is released. MAIN THREAD only (off it
   the forwarded table's erase at the safe point and the back-stop cover the road). */
void OwFwdRoad(int road, void* dlg, const void* obj)
{
    if (SayOnMainThread() == 0 || !talkonewin::FwdRoad(road)) return;
    for (int k = 0; k < kFrzFwdSlots; ++k)
    {
        if (!talkonewin::ReleaseMatches(&g_frzFwd[k], road, dlg, obj)) continue;
        const talkonewin::Frozen f = g_frzFwd[k];
        g_frzFwd[k].set = 0; g_frzFwd[k].dlg = 0; g_frzFwd[k].npc = 0; g_frzFwd[k].uid = 0;
        OwFrzLetGo(f, road, 1);
    }
}

/* 1 = a forwarded conversation's slot holds obj. MAIN THREAD. */
static int OwFwdHolds(const void* obj)
{
    for (int k = 0; k < kFrzFwdSlots; ++k) if (g_frzFwd[k].set && g_frzFwd[k].npc == obj) return 1;
    return 0;
}

/* T-978 A forwarded: after a conversation of this game's own NPC with the other player's character was forwarded (g_tkConvs holds
   it) - the NPC stops deciding while it is open, as the window's own conversation does. The same test (FreezeWhy, 'shown' = the
   forwarded conversation is open). MAIN THREAD (TkAfterStart). */
void OwFwdAfterForward(void* dlg, void* npc, unsigned int uid)
{
    const int onMain = SayOnMainThread();
    /* T-978: as OwFrzAfterOpen - off the main thread the session test is not made (StoreLiveReady runs the main-thread-only LinkUp);
       FreezeWhy answers offMain */
    const int linked = !onMain ? 1 : ((net::SessionLinked() || coop::StoreLiveReady()) ? 1 : 0);   /* in a session by either road: the session link or the world server's (T1940: a world-door game has no session link) */
    const int open = (onMain && dlg != 0 && g_tkConvs.find(dlg) != g_tkConvs.end()) ? 1 : 0;
    int slotHolds = 0, freeSlot = -1;
    for (int k = 0; k < kFrzFwdSlots && onMain; ++k)
    {
        if (g_frzFwd[k].set && g_frzFwd[k].dlg == dlg) slotHolds = 1;
        else if (!g_frzFwd[k].set && freeSlot < 0) freeSlot = k;
    }
    int present = 0, mine = 0, player = 0, held = 0;
    if (linked && open && !slotHolds)
    {
        present = (npc != 0 && TkLiveChar(npc)) ? 1 : 0;
        mine = (present && uid != 0 && FindSpawnedUid(npc) == uid && net::IsUidMine(uid)) ? 1 : 0;
        player = (present && TkOrderIsMine(npc)) ? 1 : 0;
        held = (present && mine && !player && IsSuppressed((::Character*)npc)) ? 1 : 0;
    }
    const int why = talkonewin::FreezeWhy(linked, onMain, open, present, mine, player, held, slotHolds);
    ::InterlockedIncrement64(&g_fwdWhy[why]);
    if (why != talkonewin::kFrzFreeze) return;
    char nn[48];
    TalkName((::Character*)npc, nn);
    if (freeSlot < 0)
    {
        ++g_fwdFull;
        if (const int sw_qd = (++g_frzLogged, QuietLogDecide(&s_rlFrzLogged, "[TALK] A", 0, 0))) RateLogOut(sw_qd, std::string("[TALK] A: the NPC '") + nn + "' in a forwarded conversation is not held - every forwarded slot is in use; it keeps deciding");
        return;
    }
    SuppressCharacter((::Character*)npc, true);
    if (!IsSuppressed((::Character*)npc))   /* the gate refused: nothing to release later */
    {
        ++g_fwdGateRefused;
        if (const int sw_qd = (++g_frzLogged, QuietLogDecide(&s_rlFrzLogged, "[TALK] A", 0, 0))) RateLogOut(sw_qd, std::string("[TALK] A: the NPC '") + nn + "' in a forwarded conversation could not be held (the decisions gate refused) - it keeps deciding");
        return;
    }
    g_frzFwd[freeSlot].dlg = dlg; g_frzFwd[freeSlot].npc = npc; g_frzFwd[freeSlot].uid = uid; g_frzFwd[freeSlot].set = 1;
    if (const int sw_qd = (++g_frzLogged, QuietLogDecide(&s_rlFrzLogged, "[TALK] A", 0, 0)))
    {
        char b[320];
        std::sprintf(b, "[TALK] A: the NPC '%s' (uid %u) stops deciding while its conversation with the other player's character is open"
                     " (forwarded; that player's window shows it)", nn, uid);
        RateLogOut(sw_qd, std::string(b));
    }
}

/* T-978 A forwarded, MAIN THREAD at the K2 safe point: the back-stop - a slot whose conversation is no longer in the forwarded
   table (an end this file did not see), or the link gone. A blocked world waits: the teardown road forgets the slots. */
static void OwFwdDrain()
{
    if (EngineWritesBlocked()) return;
    const int linked = (net::SessionLinked() || coop::StoreLiveReady()) ? 1 : 0;   /* in a session by either road: the session link or the world server's (T1940: a world-door game has no session link) */
    for (int k = 0; k < kFrzFwdSlots; ++k)
    {
        if (!g_frzFwd[k].set) continue;
        if (!linked) { OwFwdRoad(talkonewin::kRelLinkDropped, 0, 0); return; }
        void* const d = const_cast<void*>(g_frzFwd[k].dlg);
        if (g_tkConvs.find(d) != g_tkConvs.end()) continue;
        ++g_fwdBackstop;
        OwFwdRoad(talkonewin::kRelFwdEnded, d, 0);
    }
}

/* T-978 A: after setInDialog(dlg, true) and the window log - the NPC of the conversation the window now shows stops deciding, when
   this game is in a session, the NPC is this game's own (not a player character) and nothing already holds it. MAIN THREAD. */
static void OwFrzAfterOpen(void* dlg)
{
    const int onMain = SayOnMainThread();
    /* T-978 (run T1944, offMain=4): off the main thread the session test is not made - StoreLiveReady runs LinkUp, which is main-thread
       only (store.cpp, review-p5b CRASH-2), and SessionLinked reads the transport the main thread deletes (CRASH-1). linked=1 there so
       FreezeWhy answers offMain (counted); the engine queues an off-main setInDialog(on) and replays it on the main thread, where
       the hold is taken (T1944: frozen=4 for offMain=4). */
    const int linked = !onMain ? 1 : ((net::SessionLinked() || coop::StoreLiveReady()) ? 1 : 0);   /* in a session by either road: the session link or the world server's (T1940: a world-door game has no session link) */
    const int shows = (onMain && dlg != 0 && TalkLogIsWindow(dlg) == 1) ? 1 : 0;
    const int slotHolds = (onMain && g_frz.set && g_frz.dlg == dlg) ? 1 : 0;
    void* npc = 0; unsigned int uid = 0;
    int present = 0, mine = 0, player = 0, held = 0;
    if (linked && shows && !slotHolds)
    {
        npc = SayReadPtr(dlg, kDlgMe);
        present = (npc != 0 && TkLiveChar(npc)) ? 1 : 0;
        uid = present ? FindSpawnedUid(npc) : 0;
        mine = (uid != 0 && net::IsUidMine(uid)) ? 1 : 0;
        player = (present && TkOrderIsMine(npc)) ? 1 : 0;
        held = (present && mine && !player && IsSuppressed((::Character*)npc)) ? 1 : 0;
    }
    const int why = talkonewin::FreezeWhy(linked, onMain, shows, present, mine, player, held, slotHolds);
    ::InterlockedIncrement64(&g_frzWhy[why]);
    if (why != talkonewin::kFrzFreeze) return;
    if (g_frz.set) OwFrzRoad(talkonewin::kRelReplaced, const_cast<void*>(g_frz.dlg), 0);   /* a slot whose end was not seen: released first */
    const float spd = OwSpeedPod(npc);
    SuppressCharacter((::Character*)npc, true);
    char nn[48];
    TalkName((::Character*)npc, nn);
    if (!IsSuppressed((::Character*)npc))   /* the gate refused (no slot left, or its brain did not read): nothing to release later */
    {
        ++g_frzGateRefused;
        if (const int sw_qd = (++g_frzLogged, QuietLogDecide(&s_rlFrzLogged, "[TALK] A", 0, 0))) RateLogOut(sw_qd, std::string("[TALK] A: the NPC '") + nn + "' talked to could not be held (the decisions gate refused) - it keeps deciding");
        return;
    }
    g_frz.dlg = dlg; g_frz.npc = npc; g_frz.uid = uid; g_frz.set = 1;
    ::InterlockedExchangePointer(&g_frzDlgAny, dlg);
    if (const int sw_qd = (++g_frzLogged, QuietLogDecide(&s_rlFrzLogged, "[TALK] A", 0, 0)))
    {
        char b[320];
        std::sprintf(b, "[TALK] A: the NPC '%s' (uid %u) being talked to stops deciding while the window shows the conversation"
                     " (speed as the hold began %.2f; a walk already under way is not stopped)", nn, uid, (double)spd);
        RateLogOut(sw_qd, std::string(b));
    }
}

/* T-978 A, MAIN THREAD at the K2 safe point: an off-main road's ask, then the back-stops - the link gone, or the window no longer
   showing the frozen conversation (a road this file does not see). A blocked world waits: the teardown road forgets the slot. */
static void OwFrzDrain()
{
    OwFwdDrain();   /* the forwarded conversations' back-stop */
    const LONG ask = ::InterlockedExchange(&g_frzAsk, 0);
    void* const askDlg = ::InterlockedExchangePointer(&g_frzAskDlg, 0);
    if (ask > 0 && g_frz.set && askDlg == g_frz.dlg) OwFrzRoad((int)ask - 1, askDlg, 0);
    if (!g_frz.set || EngineWritesBlocked()) return;
    if (!net::SessionLinked() && !coop::StoreLiveReady()) { OwFrzRoad(talkonewin::kRelLinkDropped, 0, 0); return; }   /* no road left to the other games */
    if (TkWindowDlg() != g_frz.dlg) OwFrzRoad(talkonewin::kRelWindowMoved, 0, 0);
}

/* T-978 BUBBLE: the bubble timer (+0x230) read (write 0) or written (write 1) under __try; 0 = unreadable. No C++ object (C2712). */
static int OwBubbleTimerPod(void* dlg, float* io, int write)
{
    if (dlg == 0 || io == 0) return 0;
    __try
    {
        float* const t = (float*)((char*)dlg + kDlgBubbleTimer);
        if (write) *t = *io; else *io = *t;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* T-978 BUBBLE: 1 = the hold applies to dlg now (talkonewin::BubbleHoldOn: a live conversation with a bubble - a player conversation
   only when needEvent1); *now = its timer, *ev = its conversation event (+0x188). shown = the window shows dlg, or its forwarded
   conversation is open. MAIN THREAD. */
static int OwBubbleOnNow(void* dlg, int shown, int inSession, int needEvent1, float* now, int* ev)
{
    *now = 0.0f;
    *ev = 0;
    if (!shown || dlg == 0) return 0;
    *ev = TkReadIntPod(dlg, kDlgConvEvent);
    const int on = talkonewin::BubbleHoldOn(inSession, SayOnMainThread(), shown, needEvent1, *ev, TkReadBytePod(dlg, kDlgEnded),
                                            (SayReadPtr(dlg, kDlgBubble) != 0) ? 1 : 0);
    if (on && !OwBubbleTimerPod(dlg, now, 0)) { ++g_bhReadFail; return 0; }
    return on;
}

/* T-978 BUBBLE: one slot's step (talkonewin::BubbleHoldStep) and its write, counted; the first write of a hold is logged. fwd = a
   forwarded conversation's slot. MAIN THREAD. */
static void OwBubbleApply(talkonewin::BubbleHold* h, void* dlg, int on, float now, int ev, int fwd)
{
    float put = 0.0f;
    if (!talkonewin::BubbleHoldStep(h, dlg, on, now, &put)) return;
    if (!OwBubbleTimerPod(dlg, &put, 1)) { ++g_bhWriteFail; return; }
    if (fwd) ++g_bhFwdWrites; else ++g_bhWinWrites;
    if (h->wrote) return;
    h->wrote = 1;
    if (fwd) ++g_bhFwdHeld; else ++g_bhWinHeld;
    if (const int sw_qd = (++g_bhLogged, QuietLogDecide(&s_rlBhLogged, "[TALK] bubble", 0, 0)))
    {
        char nn[48];
        TalkName((::Character*)SayReadPtr(dlg, kDlgMe), nn);
        char b[360];
        std::sprintf(b, "[TALK] bubble: the speech bubble '%s' said before this conversation no longer ends it - its timer (%.2f s left) is held"
                     " at %.2f s (conversation event %d) while %s", nn, (double)now, (double)put, ev,
                     fwd ? "its conversation is forwarded to the other player's window" : "this game's window shows the conversation");
        RateLogOut(sw_qd, std::string(b));
    }
}

/* T-978 BUBBLE (attempt 2, run T1949), MAIN THREAD at every K2 safe point: while this game's window shows a live conversation (any event)
   that has a speech bubble, the bubble's timer does not run out (the single-player window pause did this; T-288 skips that pause in
   a session); the same for each open forwarded conversation of this game's own NPC (the other player's window shows it, and its end
   here ends that window). Stops the moment the conversation is not shown, ended or bubble-less (its end deletes the bubble). */
static void OwBubbleHoldTick()
{
    if (SayOnMainThread() == 0 || EngineWritesBlocked()) return;
    void* const w = TkWindowDlg();
    const int shows = talkonewin::ShownReal(w);
    int anyFwd = g_tkConvs.empty() ? 0 : 1;
    for (int k = 0; k < kFrzFwdSlots && !anyFwd; ++k) if (g_bhFwd[k].set) anyFwd = 1;
    if (!shows && !g_bhWin.set && !anyFwd) return;
    const int linked = (net::SessionLinked() || coop::StoreLiveReady()) ? 1 : 0;   /* in a session by either road (as OwFrzAfterOpen) */
    /* the window: also while its opening pause was skipped (T-288) - a link dropped mid-window leaves the world running, unpaused */
    const int winSession = (linked || coop::StoreDlgPauseSkipped()) ? 1 : 0;
    float now = 0.0f;
    int ev = 0;
    const int on = OwBubbleOnNow(shows ? w : 0, shows, winSession, 0, &now, &ev);
    OwBubbleApply(&g_bhWin, shows ? w : 0, on, now, ev, 0);
    for (int k = 0; k < kFrzFwdSlots; ++k)   /* a slot whose conversation left the forwarded table: the hold stops */
    {
        if (!g_bhFwd[k].set) continue;
        void* const d = const_cast<void*>(g_bhFwd[k].dlg);
        if (g_tkConvs.find(d) == g_tkConvs.end()) OwBubbleApply(&g_bhFwd[k], d, 0, 0.0f, 0, 1);
    }
    for (std::map<void*, TkConv>::iterator it = g_tkConvs.begin(); it != g_tkConvs.end(); ++it)
    {
        void* const d = it->first;
        const int fon = OwBubbleOnNow(d, 1, linked, 1, &now, &ev);   /* a forwarded player conversation only (event 1) */
        int slot = -1, freeSlot = -1;
        for (int k = 0; k < kFrzFwdSlots; ++k)
        {
            if (g_bhFwd[k].set && g_bhFwd[k].dlg == d) slot = k;
            else if (!g_bhFwd[k].set && freeSlot < 0) freeSlot = k;
        }
        if (slot < 0 && !fon) continue;
        if (slot < 0 && freeSlot < 0) { ++g_bhFwdFull; continue; }
        OwBubbleApply(&g_bhFwd[slot >= 0 ? slot : freeSlot], d, fon, now, ev, 1);
    }
}

/* T-978 D (review 2026-11-03): 1 = the game's own 'left button down now' byte is set (InputLeftDownFlag; not GetAsyncKeyState, which
   reads the device even while the game takes no input). No row: 0 (a release on the first step still arms). Guarded read. */
static int OwLeftDown()
{
    if (kInputLeftDownRva == 0 || g_base == 0) return 0;
    return TkReadBytePod((const void*)(g_base + (uintptr_t)kInputLeftDownRva), 0) > 0 ? 1 : 0;
}

/* T-978 D: 1 = the game's 'left button released this frame' byte is set. Guarded read. */
static int OwLeftReleased()
{
    if (kInputLeftReleasedRva == 0 || g_base == 0) return 0;
    return TkReadBytePod((const void*)(g_base + (uintptr_t)kInputLeftReleasedRva), 0) > 0 ? 1 : 0;
}

/* T-978 D: the dialogue window's per-frame step. Before it: a NEW conversation in the window arms when the left button reads down
   (the game's own left-down byte, OwLeftDown) or its release lands on this step; the step's own reply click is
   dropped while armed (detour_replyClicked); after it: the release (or kHeldUpSteps steps up) disarms. Off the main thread it passes
   unchanged (counted). */
void detour_dlgWinStep(void* win)
{
    if (SayOnMainThread() == 0) { ::InterlockedIncrement64(&g_owHeldStepOff); orig_dlgWinStep(win); return; }
    void* const shown = SayReadPtr(win, kWinDialogue);
    const int down = OwLeftDown();
    const int rel = OwLeftReleased();
    const int forceNew = (::InterlockedExchange(&g_owHeldNew, 0) != 0) ? 1 : 0;
    if (talkonewin::HeldBegin(&g_owHeld, shown, forceNew, down, rel)) ++g_owHeldArmed;
    g_owInStep = 1;
    orig_dlgWinStep(win);
    g_owInStep = 0;
    const int e = talkonewin::HeldEnd(&g_owHeld, rel, down);
    if (e == 1) ++g_owHeldDisarmed;
    else if (e == 2) ++g_owHeldDisarmedUp;
}

/* T-978 two starts in one frame (review 2026-11-03): 1 = setInDialog(dlg, true), replayed on the main thread, is refused - the window
   shows ANOTHER live conversation (or the mirrored one) and dlg's is toward this game's own player character: two starts on the AI
   thread in one frame both passed B2 (the window opens only here). dlg's conversation is queued like a refused start (its kept line
   when the start record names it) and ended at the next safe point the engine's own way (OwEndLaterDrain); B1 skips its writes
   until then. MAIN THREAD. */
static int OwRefuseOpen(void* dlg)
{
    if (dlg == 0) return 0;
    void* recWho = 0; void* recLine = 0;
    const int rec = OwStartTake(dlg, &recWho, &recLine);   /* re-check 2026-11-03: used once - this open is let through or refused below */
    void* const shown = TkWindowDlg();
    if (!talkonewin::ShownReal(shown) || shown == dlg) return 0;
    void* const me = SayReadPtr(dlg, kDlgMe);
    int named = -1;
    void* who = TkLiveOwner(dlg, me) ? WgTargetNow(dlg, &named) : 0;
    if (who == 0 && rec) who = recWho;
    const int mine = (who != 0 && TkOrderIsMine(who)) ? 1 : 0;
    if (!talkonewin::RefuseOpen(dlg, shown, TkDlgBusy(shown), (shown == g_tkMirrorDlgAny) ? 1 : 0, mine, 1, (dlg == g_tkMirrorDlgAny) ? 1 : 0))
        return 0;
    ++g_owOpenRefused;
    OwQueueKeep(me, who, (rec && recWho == who) ? recLine : 0);
    int k = 0;
    for (; k < kOwEndLaterSlots; ++k) if (g_owEndLater[k].dlg == dlg || g_owEndLater[k].dlg == 0) break;
    if (k < kOwEndLaterSlots) { g_owEndLater[k].dlg = dlg; g_owEndLater[k].me = me; TkHandWordsPod(who, kCharHand, g_owEndLater[k].tgt); }
    else ++g_owOpenEndFull;
    if (const int sw_qd = (++g_owLogged, QuietLogDecide(&s_rlOwLogged, "[TALK]", 0, 0)))
    {
        char nn[48], wn[48], b[360];
        TalkName((::Character*)me, nn);
        TalkName((::Character*)who, wn);
        std::sprintf(b, "[TALK] a second conversation's window open is refused (npc '%s' -> '%s'): the window shows another live conversation"
                     " (two starts in one frame) - it is queued and %s", nn, wn,
                     k < kOwEndLaterSlots ? "ends at the next safe point" : "NOT ended (no room to remember it; keeps it out of the window)");
        RateLogOut(sw_qd, std::string(b));
    }
    return 1;
}

/* A: a start toward the other player's character keeps THIS game's window shut. */
void detour_setInDialog(void* dlg, bool on)
{
    if (g_tkOn && TkMarkSuppresses(dlg))   /* P26s1 fold 1: a RELEASED mark no longer keeps the window shut */
    {
        ::InterlockedIncrement64(on ? &g_tkSuppressOn : &g_tkSuppressOff);
        return;
    }
    if (on && SayOnMainThread() != 0 && OwRefuseOpen(dlg)) return;   /* T-978: two starts in one frame - the later one's window stays shut */
    if (!on) TalkLogClose(dlg);   /* T-978: the conversation window log */
    if (!on && SayOnMainThread() != 0) OwFrzRoad(talkonewin::kRelSetInDialogOff, dlg, 0);   /* T-978 A (off the main thread the engine queues it and replays it here) */
    if (!on && dlg != 0 && dlg == g_tkMirrorDlgAny) TkMirrorClosed(dlg, "setInDialog(false)");   /* B */
    orig_setInDialog(dlg, on);
    if (on && TalkLogIsWindow(dlg) == 1) TalkLogOpen(dlg, "setInDialog");   /* T-978: the conversation window log */
    if (on) OwFrzAfterOpen(dlg);   /* T-978 A: after the window opened and the log ran */
}

/* P26s5 fold 2 - A, MAIN THREAD: the index of the newest held line of dlg's forwarded conversation convId, -1 none; *npcParts =
   the NPC-side actions all its held lines still wait to run. */
static int TkHoldLast(void* dlg, unsigned int convId, unsigned int* npcParts)
{
    int last = -1;
    *npcParts = 0;
    for (size_t k = 0; k < g_tkActHolds.size(); ++k)
        if (g_tkActHolds[k].dlg == dlg && g_tkActHolds[k].convId == convId) { last = (int)k; *npcParts += g_tkActHolds[k].n; }
    return last;
}

/* P26s5 fold 2 - A, MAIN THREAD. SINGLE-PLAYER ORDER: _doActions runs the whole line (both halves), then the conversation ends
   (0x683170: the reply's _doActions, then sayLine 0x682F10 of the next line, which ends a player conversation at 682f10:29-35).
   A forwarded line's NPC-side part waits for the other game's ACT_RESULT (fold 1), so an end of that conversation while a held
   line still has an NPC-side part is HELD on its newest held line: TkApplyActResult runs it after the NPC-side part (APPLIED) or
   with nothing run (a refusal). Not after the end instead: endDialogue 0x673DA0 clears the dialog package +0x190, the event
   +0x188, the current line +0x198, the +0x2A0 hand and +0xC8 (its full end, +0x2C8 == 0xB - sayLine sets it, 682f10:24), and
   _doActions reads +0x190 for the line's locks and DA_LOCK_THIS_DIALOG 36 (67fad0:187, 1204) and writes +0xC8 (67fad0:367).
   The held end starts the conversation's 30 s ACT_RESULT clock (P26s5 fold 5: endClock; TkTimeouts then ends it with nothing run); link loss, the liveness
   sweep, a restart and an off-thread end still end it at once (the held line then finds no conversation and runs nothing).
   T-1187: held for EVERY held line, also one with no NPC-side action (parts 0): _doActions ends every line with 0x2732F0 (the line's
   'change AI' / 'AI contract' on the NPC's squad, the talker as the contract's party - Read, build/decomp_2732f0.txt) and the line's
   locks / unlocks, which the held run makes; ending first lost them (T1979: a hire took the money and nobody joined).
   1 = held (the caller must NOT end it now), 0 = end it as before. why: a literal (kept in the hold). */
static int TkHoldEndFor(void* dlg, int reason, const char* why, const char* whose)
{
    std::map<void*, TkConv>::iterator it = g_tkConvs.find(dlg);
    if (it == g_tkConvs.end() || SayOnMainThread() == 0) return 0;
    unsigned int parts = 0;
    const int hh = TkHoldLast(dlg, it->second.convId, &parts);
    const int decide = cooptalk::TalkHoldEndDecide(hh >= 0 ? 1 : 0, hh >= 0 ? g_tkActHolds[(size_t)hh].endHeld : 0);   /* T-1187 */
    if (decide == 0) return 0;   /* no held line: the end runs now, as before */
    TkActHold& h = g_tkActHolds[(size_t)hh];
    if (decide == 2) { ++g_tkEndHeldRepeat; return 1; }   /* asked again (Dialogue::update 0x684600:115 / 153): already held */
    h.endHeld = 1; h.endReason = reason; h.endWhy = why;
    it->second.endClock = 1; it->second.endTick = ::GetTickCount();   /* P26s5 fold 5: the held end's ACT_RESULT clock - the only clock left (decision 229) */
    ++g_tkEndHeld;
    TkLog("[TALK] A conv=" + TkU(h.convId) + " " + whose + " - end held until the answer to ACT seq=" + TkU(h.seq) + ": its NPC-side part ("
          + TkU(parts) + " action(s)) and the line's end call (0x2732F0: its AI change / contract) run first, then the conversation ends (single-player order); no ACT_RESULT within 30 s - nothing runs");   /* P26s5 fold 5, T-1187 */
    return 1;
}

/* A: an open forwarded conversation the engine ends sends END. B: the mirrored window's end is ANSWER CLOSED. */
void detour_endDialogue(void* dlg, bool fin)
{
    TalkLogEnd(dlg, fin, _ReturnAddress());   /* T-978: the conversation window log; T-1380: an early end's caller */
    OwFrzRoad(talkonewin::kRelEndDialogue, dlg, 0);   /* T-978 A: the frozen NPC decides again (an attack's break-off 0x684B30 ends it here too) */
    const int i = g_tkOn ? TkMarkFind(dlg) : -1;
    const LONG st = (i >= 0) ? g_tkMarks[i].state : 0;
    if (dlg != 0 && dlg == g_tkMirrorDlgAny) TkMirrorClosed(dlg, "endDialogue");
    if (st == 2 && SayOnMainThread())   /* P26s5 fold 3: a conversation the engine already ended (its closing line said after the end) */
    {
        std::map<void*, TkConv>::iterator ee = g_tkConvs.find(dlg);
        if (ee != g_tkConvs.end() && ee->second.engineEnded)   /* the engine's own later end (update 0x684600:115 / 153): to the engine, this side stays */
        {
            ++g_tkEndReEnd;
            orig_endDialogue(dlg, fin);
            return;
        }
    }
    /* P26s5 fold 2: a main-thread end (definitelyTheEnd) of an open forwarded conversation whose held line's NPC-side part waits */
    if (st == 2 && fin && SayOnMainThread()
        && TkHoldEndFor(dlg, dlg == g_tkApplyA ? cooptalk::kTalkEndAnswered : cooptalk::kTalkEndEngine,
                        dlg == g_tkApplyA ? "the engine ended it while applying the answer (endDialogue)" : "the engine ended it (endDialogue)",
                        dlg == g_tkApplyA ? "the engine's end inside the applied answer (endDialogue)" : "the engine's end (endDialogue)"))
        return;
    orig_endDialogue(dlg, fin);
    if (st != 2) return;
    if (SayOnMainThread())
    {
        /* P26s5 fold 3: inside the applied answer the engine's end is not this game's end yet - sayLine ends a player conversation
           whose line has no children and THEN says that closing line (682f10:33-35, :84 -> 0x682E80 -> _doActions 682e80:21):
           the conversation and its mark stay, so the router splits the closing line like a reply line; TkAfterApply ends it */
        std::map<void*, TkConv>::iterator ce = (dlg == g_tkApplyA) ? g_tkConvs.find(dlg) : g_tkConvs.end();
        if (ce != g_tkConvs.end())
        {
            ce->second.engineEnded = 1;
            if (i >= 0 && g_tkMarks[i].dlg == dlg) ::InterlockedExchange(&g_tkMarks[i].engEnded, 1);   /* P26s5 fold 4: for detour_startConv (any thread) */
            ++g_tkEndKept;
            TkLog("[TALK] A conv=" + TkU(ce->second.convId) + " the engine ended it inside the applied answer (endDialogue) - this game's side"
                  " stays open until the answer is applied: a closing line said after the end goes through the router");
        }
        else if (dlg == g_tkApplyA)   /* P26 stage 4: the engine ended it while applying B's answer */
        {
            ++g_tkEndAnswered;
            TkEndOwn(dlg, 0, cooptalk::kTalkEndAnswered, "the engine ended it while applying the answer (endDialogue)", 0);
        }
        else TkEndOwn(dlg, 0, cooptalk::kTalkEndEngine, "the engine ended it (endDialogue)", 0);
    }
    else if (::InterlockedCompareExchange(&g_tkMarks[i].state, 3, 2) == 2)
    {
        if (g_tkMarks[i].dlg != dlg) ::InterlockedCompareExchange(&g_tkMarks[i].state, 2, 3);   /* P26s1 fold 1 L2: the slot now holds another Dialogue - its state goes back */
        else ::InterlockedIncrement64(&g_tkEndingOff);
    }
}

/* B: a reply clicked in the mirrored window goes back as ANSWER instead of running here. */
void detour_replyClicked(void* dlg, int index)
{
    if (g_owInStep && SayOnMainThread() != 0 && talkonewin::HeldDrop(&g_owHeld, 1))   /* T-978 D: the window step's click of a press older than the window */
    {
        ++g_owHeldDropped;
        if (const int sw_qd = (++g_owHeldLogged, QuietLogDecide(&s_rlOwHeldLogged, "[TALK] D", 0, 0)))
        {
            char b[240];
            std::sprintf(b, "[TALK] D: a reply click (reply %d) whose press began before the conversation window showed this conversation"
                         " is ignored - the window stays open", index);
            RateLogOut(sw_qd, std::string(b));
        }
        return;
    }
    TalkLogClick(dlg, index);   /* T-978: the conversation window log (before the mirror check: its clicks are logged too) */
    if (SayOnMainThread() != 0 && g_tkMirror.active && dlg == g_tkMirror.dlg && dlg != g_tkApplyDlg && !TkTellClosed(g_tkMirror))
    {
        TkMirrorAnswer(index);
        return;
    }
    orig_replyClicked(dlg, index);
}

/* T-978 B1 (owner 1445 a; src/common/talkonewin.h): 1 = this write into the window by dlg's conversation is skipped - on the main
   thread, while the window shows ANOTHER conversation. A write while the window shows nothing passes (that is how a window opens),
   and setInDialog(other, true) is never skipped. Off the main thread the engine queues these writes and replays them through the
   same entry on the main thread, where this runs; the window state is read only there. No C++ object. */
int OwSkipWrite(void* dlg)
{
    if (SayOnMainThread() == 0) return 0;
    return talkonewin::SkipWrite(dlg, TkWindowDlg(), 1);
}

/* T-978 B1's portrait refresh (review 2026-11-03): 1 = a refresh of the window's portrait for `who` is skipped - the window shows
   `shown`, a LIVE conversation (or the mirrored one), and who is neither its NPC, nor its target, nor a speaker the shown
   conversation's speaker setter named (re-check 2026-11-03: a squad-mate or bystander speaking a line in it; talkonewin.h).
   A refresh while the shown conversation has ended passes (a new conversation is taking the window). MAIN THREAD. */
int OwSkipPortraitOn(void* shown, void* who)
{
    if (SayOnMainThread() == 0 || !talkonewin::ShownReal(shown) || who == 0) return 0;
    if (!TkDlgBusy(shown) && shown != g_tkMirrorDlgAny) return 0;
    const int speaks = (TkHandAtIs(shown, kDlgSpeakerHand3, who) || TkHandAtIs(shown, kDlgSpeakerHand4, who) || TkHandAtIs(shown, kDlgSpeakerHand5, who)) ? 1 : 0;
    return talkonewin::SkipPortrait(shown, who, SayReadPtr(shown, kDlgMe) == who ? 1 : 0, TkHandIs(shown, who), speaks);
}

/* P26s1 fold 1 H2: sayLine's setConversationReplyGUI 0x6736E0 (setNPCText on the ONE window) and listPlayerReplies'
   setResponesGUI 0x6735E0 (setResponses) do not ask whose conversation the window shows - a marked Dialogue's line would rewrite
   THIS game's own player's window (its text and replies; a click would then run the wrong reply). Skipped for a marked Dialogue,
   as setInDialog is. Off the main thread each queues itself (ops 6 / 5) and is replayed through the same entry: the skip covers
   both. ANY THREAD - no C++ object. */
void detour_setConvReplyGui(void* dlg)
{
    if (g_tkOn && TkMarkSuppresses(dlg)) { ::InterlockedIncrement64(&g_tkGuiSkipped); return; }
    if (OwSkipWrite(dlg)) { ::InterlockedIncrement64(&g_owSkipText); return; }   /* T-978 B1 */
    orig_setConvReplyGui(dlg);
}

void detour_setResponsesGui(void* dlg)
{
    if (g_tkOn && TkMarkSuppresses(dlg)) { ::InterlockedIncrement64(&g_tkGuiSkipped); return; }
    if (OwSkipWrite(dlg)) { ::InterlockedIncrement64(&g_owSkipReplies); return; }   /* T-978 B1 */
    orig_setResponsesGui(dlg);
}

/* T-978 B1: the reply-list clear (row DialogueClearResponsesGUI) - the third writer T1930 saw a second NPC's conversation run on
   the open window (its text, this clear, then its own buttons). */
void detour_clearResponsesGui(void* dlg)
{
    if (OwSkipWrite(dlg)) { ::InterlockedIncrement64(&g_owSkipClear); return; }
    orig_clearResponsesGui(dlg);
}

unsigned long long detour_startConv(void* dlg, void* who, void* line, int ev, char force)
{
    /* P26s5 fold 4: the engine already ended this Dialogue's forwarded conversation (fold 3 keeps this game's side open for a closing
       line's answer) and now starts a new one on it: that side ends FIRST (TkRelease - main thread END RESTARTED now, off the main
       thread mark -> 5 for the safe point; no C++ object on that path), so the router, the window writers and a held part never take
       the new conversation for the old one. The held part then does not run (endHeldNotRun). */
    if (g_tkOn && dlg != 0)
    {
        const int mi = TkMarkFind(dlg);
        if (mi >= 0 && g_tkMarks[mi].engEnded != 0 && g_tkMarks[mi].dlg == dlg) { ::InterlockedIncrement64(&g_tkEndReused); TkRelease(dlg); }
    }
    const unsigned long long r = orig_startConv(dlg, who, line, ev, force);   /* always, unchanged */
    if (SayOnMainThread() == 0) { TalkOffNote(0, dlg, who, line, ev, r); return r; }   /* P26 stage 0 fold 1: recorded, read later */
    TalkNote(0, dlg, who, line, ev, r);
    return r;
}

int TkS6Owner(void* c);   /* P25: P26s6's owner read (defined below) */

/* P25: A - the scoped start's view point becomes its NPC's position: the NPC (Dialogue +0x150) and the talker are read through their
   own vt +0x40 getPosition, as startPlayerConversation reads the talker (683890:32); the real view point's distance from the talker
   (camDist) and the NPC's (npcDist) are kept for the counters. ANY THREAD, no C++ object. */
void TkP25SubstPod(P25GateCtx* x, float* o)
{
    __try
    {
        void* const me = *(void* const*)((const char*)x->dlg + kDlgMe);
        if (me == 0 || x->who == 0) return;
        float n[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        float w[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        void* const* vn = *(void* const* const*)me;
        ((P25GetPosFn)vn[0x40 / sizeof(void*)])(me, n);
        void* const* vw = *(void* const* const*)x->who;
        ((P25GetPosFn)vw[0x40 / sizeof(void*)])(x->who, w);
        const float cx = o[0] - w[0], cy = o[1] - w[1], cz = o[2] - w[2];
        const float nx = n[0] - w[0], ny = n[1] - w[1], nz = n[2] - w[2];
        x->camDist = sqrtf(cx * cx + cy * cy + cz * cz);
        x->npcDist = sqrtf(nx * nx + ny * ny + nz * nz);
        o[0] = n[0]; o[1] = n[1]; o[2] = n[2];
        x->subst = 1;
        ::InterlockedIncrement64(&g_p25GateSubst);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { }
}

/* P25: A - the view point startPlayerConversation's camera gate compares against. The original always runs; ONLY its call from
   startPlayerConversation (return address StartPlayerConvViewRet) on a thread whose TLS slot holds a scoped start's context is
   answered as that start's NPC position. ANY THREAD: the armed count is read first; the thread's last error is kept; no C++ object. */
void* detour_p25ViewPoint(void* pi, void* out)
{
    void* const r = orig_p25ViewPoint(pi, out);
    if (g_p25GateArmedN != 0 && out != 0 && kP25ViewRetRva != 0 && (uintptr_t)_ReturnAddress() == g_base + (uintptr_t)kP25ViewRetRva)
    {
        const DWORD ti = g_p25GateTls;
        if (ti != TLS_OUT_OF_INDEXES)
        {
            const DWORD le = ::GetLastError();
            P25GateCtx* const x = (P25GateCtx*)::TlsGetValue(ti);
            ::SetLastError(le);
            if (x != 0) TkP25SubstPod(x, (float*)out);
        }
    }
    return r;
}

/* P25: B - the engine's own talk gate for who, as startPlayerConversation makes it (683890:31-34): who's position (vt +0x40) within
   the gate float (0x16FF49C) of this game's view point (0x7F1DC0 on the PlayerInterface). 1 passes, 0 not (the engine would not
   start either), -1 cannot be told (a fault / no row). ANY THREAD, no C++ object. T-726: *distOut (when given) = who's distance from
   the view point. */
int TkP25GatePod(void* who, float* distOut = 0)
{
    if (who == 0 || g_base == 0 || kP25ViewPointRva == 0 || kP25GateDistRva == 0 || kP25PlayerIfaceRva == 0) return -1;
    __try
    {
        void* const pi = *(void* const*)(g_base + (uintptr_t)kP25PlayerIfaceRva);
        if (pi == 0) return -1;
        float v[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        float w[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        const P25ViewPointFn vf = (orig_p25ViewPoint != 0) ? orig_p25ViewPoint : (P25ViewPointFn)(g_base + (uintptr_t)kP25ViewPointRva);
        vf(pi, v);
        void* const* vt = *(void* const* const*)who;
        ((P25GetPosFn)vt[0x40 / sizeof(void*)])(who, w);
        const float gate = *(const float*)(g_base + (uintptr_t)kP25GateDistRva);
        const float dx = w[0] - v[0], dy = w[1] - v[1], dz = w[2] - v[2];
        if (distOut != 0) *distOut = sqrtf(dx * dx + dy * dy + dz * dz);
        return (dx * dx + dy * dy + dz * dz <= gate * gate) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* P25: B - one intercepted click into the ring (a click already waiting on the same Dialogue is not queued twice). ANY THREAD:
   Interlocked only, no allocation, no log. 1 queued (or already waiting), 0 the ring is full (the click does nothing). T-726: the
   running talk order is told which. */
int TkP25Queue(void* dlg, void* me, void* who, void* line)
{
    for (int i = 0; i < kTkReqSlots; ++i)
        if (g_tkReqSlots[i].state == 2 && g_tkReqSlots[i].dlg == dlg) { ::InterlockedIncrement64(&g_p25Dup); TkOrderSetFor(dlg, cooptalk::kTalkOrderDup, -1.0f); return 1; }
    for (int i = 0; i < kTkReqSlots; ++i)
    {
        if (::InterlockedCompareExchange(&g_tkReqSlots[i].state, 1, 0) != 0) continue;
        g_tkReqSlots[i].dlg = dlg; g_tkReqSlots[i].me = me; g_tkReqSlots[i].who = who; g_tkReqSlots[i].line = line;
        ::InterlockedExchange(&g_tkReqSlots[i].state, 2);
        TkOrderSetFor(dlg, cooptalk::kTalkOrderIntercepted, -1.0f);
        return 1;
    }
    ::InterlockedIncrement64(&g_p25RingFull);
    TkOrderSetFor(dlg, cooptalk::kTalkOrderRingFull, -1.0f);
    return 0;
}

/* P25: B - 1 = this start is this game's own player's character talking to an NPC copy the other game drives: it becomes a REQUEST
   and the engine's start is NOT run here (the caller returns 0). ANY THREAD: guarded reads, pointer compares, the any-thread owned
   mirror; no C++ object. */
int TkP25Intercept(void* dlg, void* who, void* line)
{
    if (!g_p25On || dlg == 0 || who == 0) return 0;
    /* P25 fold 2 [p25f2-a]: a start with NO line (this game's copy found nothing to say) still becomes a REQUEST when it is the
       player's talk-to event (1) - the copy's out-of-date state (AI off, its own town / lock state) must not veto a conversation the
       real NPC would have, nor allow one it refuses: the NPC's owner decides. Any other no-line start stays the engine's. */
    const int onMainI = (SayOnMainThread() != 0) ? 1 : 0;
    if (!cooptalk::TalkP25ClickEvent(line != 0 ? 1 : 0, onMainI ? g_talkCurEvent : TalkOffThreadEvent())) return 0;
    if (onMainI && (g_p25NoIntercept != 0 || dlg == g_tkApplyDlg)) return 0;
    void* const me = SayReadPtr(dlg, kDlgMe);
    if (me == 0 || me == who) return 0;
    const int spk = TkS6Owner(me);
    ::Faction* const wf = (::Faction*)SayReadPtr(who, kRootFaction);
    const unsigned int wu = FindSpawnedUid(who);
    const int own = (wu != 0 && net::IsUidMineAnyThread(wu) && wf != 0 && IsPlayerFaction(wf)) ? 1 : 0;
    /* P25 fold 1 L2 [p25f1-L2a]: a talker of this game's player faction with a uid the any-thread owned mirror does not list, on a start
       that WOULD be a REQUEST were it listed: the mirror may have missed it - the start runs locally as before (the engine's call is
       already under way; no main-thread table here), but it is counted and its uid left for the drain's main-thread recheck. */
    if (own == 0 && wu != 0 && wf != 0 && IsPlayerFaction(wf) && cooptalk::TalkP25Intercept(1, 1, spk, TkPeerTarget(me), 0))
    {
        ::InterlockedIncrement64(&g_p25MineMiss);
        ::InterlockedExchange(&g_p25MissUid, (LONG)wu);
    }
    if (!cooptalk::TalkP25Intercept(1, own, spk, TkPeerTarget(me), 0)) return 0;
    float gateDist = -1.0f;
    const int gate = TkP25GatePod(who, &gateDist);
    if (gate == 0)   /* the engine's own gate refuses it here too: as before */
    {
        ::InterlockedIncrement64(&g_p25GateLocal);
        TkOrderSetFor(dlg, cooptalk::kTalkOrderGate, gateDist);   /* T-726 */
        return 0;
    }
    if (gate < 0) ::InterlockedIncrement64(&g_p25GateUnread);
    ::InterlockedIncrement64(&g_p25LocalHeld);
    TkP25Queue(dlg, me, who, line);
    return 1;
}

/* P25 fold 1 C1 + L3 [p25f1-C1h]: the engine's startPlayerConversation with this thread's start context set and ALWAYS restored.
   gx != 0 (a scoped start): this thread's TLS slot -> gx and g_p25GateArmedN + 1 for the call. gx == 0 while any start is scoped
   (ArmedN != 0): this thread's slot is CLEARED for the call when it holds an outer scoped start's context (L3: a nested unscoped start
   never answers the camera gate as the outer start's NPC). On the main thread g_tkStartingDlg = dlg for the call (P26s4 fold 1 M4).
   All three are restored in __finally, so a fault inside the engine's call cannot leave the slot pointing at a dead stack frame or
   the armed count up (C1). The fault is NOT caught here: it propagates exactly as before - TalkSendPod's __except still counts it and
   answers "faulted", a caller with no guard still sees the engine's own fault - because catching it would hand every caller a
   "not started" for a start the engine half-ran (its window / lock state partly set), which no caller expects. The unwind is counted
   (talkOrderMine startUnwound). ANY THREAD; no C++ object (C2712); the thread's last error kept. */
static unsigned long long TkP25CallStart(void* dlg, void* who, void* line, P25GateCtx* gx, int onMain)
{
    unsigned long long r = 0;
    void* const prevStarting = g_tkStartingDlg;
    const DWORD gti = g_p25GateTls;
    void* volatile prevCtx = 0;
    volatile int swapped = 0, armed = 0;
    __try
    {
        if (onMain) g_tkStartingDlg = dlg;
        if (gti != TLS_OUT_OF_INDEXES && (gx != 0 || g_p25GateArmedN != 0))
        {
            const DWORD le = ::GetLastError();
            void* const cur = ::TlsGetValue(gti);
            if (gx != 0 || cur != 0)
            {
                prevCtx = cur;
                ::TlsSetValue(gti, gx);
                swapped = 1;
                if (gx == 0) ::InterlockedIncrement64(&g_p25NestedCleared);
            }
            ::SetLastError(le);
        }
        if (gx != 0)
        {
            ::InterlockedIncrement(&g_p25GateArmedN);
            armed = 1;
            ::InterlockedIncrement64(&g_p25GateScoped);
        }
        r = orig_startPlayerConv(dlg, who, line);   /* the same arguments, the result unchanged */
    }
    __finally
    {
        if (armed) ::InterlockedDecrement(&g_p25GateArmedN);
        if (swapped)
        {
            const DWORD le = ::GetLastError();
            ::TlsSetValue(gti, prevCtx);
            ::SetLastError(le);
        }
        if (onMain) g_tkStartingDlg = prevStarting;
        if (AbnormalTermination()) ::InterlockedIncrement64(&g_p25StartUnwound);
    }
    return r;
}

unsigned long long detour_startPlayerConv(void* dlg, void* who, void* line)
{
    /* A conversation whose SPEAKER is another player's character (its copy here, in a stand-in faction) never starts: the copy still
       carries the dialogue of the NPC it was before it was recruited (a hired mercenary still offers "hire me"), so this game's
       player would be offered another player's character, and that character would speak lines this game chose. Players talk by
       chat. 0 is the engine's own "not started". Any thread: guarded reads and pointer compares, no C++ object. The talk order (T-726)
       is marked reached first, so the refusal is logged as its own outcome (kTalkOrderPlayerSpeaker). */
    ::InterlockedExchangePointer(&g_talkLogStartWho, who);   /* T-978: the conversation window log's OPEN talker */
    ::InterlockedExchangePointer(&g_talkLogStartDlg, dlg);
    TkOrderCtx* const oc = TkOrderCur();   /* T-726: this game's player's talk order on this Dialogue reached the start, with a line or not */
    if (oc != 0 && oc->dlg == dlg && !oc->reached) { oc->reached = 1; oc->hadLine = (line != 0) ? 1 : 0; }
    if (dlg != 0 && TkPlayerSpeaker(SayReadPtr(dlg, kDlgMe)))
    {
        ::InterlockedIncrement64(&g_tkPeerSpeakerRefused);
        TkOrderSetFor(dlg, cooptalk::kTalkOrderPlayerSpeaker, -1.0f);
        return 0;
    }
    /* T-978 B2 (owner 1445 a; src/common/talkonewin.h): while this game's window shows a live conversation (or the mirrored one), a
       start of ANOTHER conversation toward this game's player - an NPC's talk, or the player's own Talk order to a second NPC - is
       refused with the engine's own 'not started' before anything is written (T1930: a second NPC's talk wrote into the open window
       and took it over). A start toward the other player's character is marked below and never opens this window: not refused here.
       Checked BEFORE the mark block, so a refused start does not first release another conversation's mark. The engine's talk
       arrival ignores sendEvent's answer (decomp_34be10:43), so a refused Talk order ends as the engine's own refusals do. The
       newest refused talk with a line is kept and sent again when the window is empty (TalkOneWinDrain), with the walk-over's parked
       line (+0xC8, which sendEvent wipes after this start whatever it answers) kept to put back. Only a start toward this game's own
       player character (review 2026-11-03). Any thread: guarded reads, pointer compares, interlocked counters and the slot's spin
       flag - no allocation. */
    if (dlg != 0)
    {
        void* const shown = TkWindowDlg();
        const int other = (talkonewin::ShownReal(shown) && shown != dlg) ? 1 : 0;
        const int towardMine = TkOrderIsMine(who);
        void* const kept = const_cast<void*>(talkonewin::KeptLine(line, SayReadPtr(dlg, kDlgParkedLine)));
        if (other && talkonewin::RefuseStart(dlg, shown, TkDlgBusy(shown), (shown == g_tkMirrorDlgAny) ? 1 : 0, towardMine))
        {
            ::InterlockedIncrement64(&g_owRefused);
            if (oc != 0 && oc->dlg == dlg) ::InterlockedIncrement64(&g_owRefusedOrder);
            TkOrderSetFor(dlg, cooptalk::kTalkOrderWindowBusy, -1.0f);
            if (talkonewin::QueueWorthy(line != 0 ? 1 : 0, towardMine)) OwQueueKeep(SayReadPtr(dlg, kDlgMe), who, kept);
            return 0;
        }
        if (towardMine) OwStartNote(dlg, who, kept);   /* two starts in one frame: its window open may yet be refused (OwRefuseOpen) */
    }
    /* P26 stages 1-3: a start toward the OTHER player's character is marked FIRST (any thread), so this game's window stays shut;
       with no free mark the start is refused (the NPC simply does not start - never a window for the other player's character) */
    /* P26s1 fold 1 H1: a start on a MARKED Dialogue toward anyone else releases the mark first (TkRelease). */
    int mark = -1, created = 0;
    if (g_tkOn && dlg != 0)
    {
        if (TkPeerTarget(who))
        {
            /* P26s1 fold 2 N1: this game's own window shows dlg (its player is talking to this NPC) - a start toward the other player's
               character is refused: its mark would swallow the engine's setInDialog(dlg, 0) and freeze this game's window. TkWindowDlg
               is two SEH-guarded pointer reads, no C++ object - any thread. */
            if (TkWindowDlg() == dlg) { ::InterlockedIncrement64(&g_tkOwnWinRefused); return 0; }
            mark = TkMarkAdd(dlg, &created);
            if (mark == -2) { ::InterlockedIncrement64(&g_tkRelRefused); return 0; }
            if (mark < 0) { ::InterlockedIncrement64(&g_tkMarkFull); return 0; }
        }
        else if (TkMarkFind(dlg) >= 0) TkRelease(dlg);
    }
    /* P26s1 fold 2 N3: B - a start on the mirrored Dialogue that is not our own apply (this game's player talking to the NPC copy)
       ends the mirror first, so replyClicked stops turning that player's clicks into ANSWERs. g_tkApplyDlg is main-thread only; an
       off-thread start is never ours (TkMirrorClosed only sets a flag there). */
    if (dlg != 0 && dlg == g_tkMirrorDlgAny && (SayOnMainThread() == 0 || dlg != g_tkApplyDlg))
    {
        ::InterlockedIncrement64(&g_tkMirrorNewStart);
        TkMirrorClosed(dlg, "a new start on the mirrored Dialogue");
    }
    /* P25: B - this game's own player's character talking to an NPC copy the other game drives: the NPC's game runs the conversation
       (REQUEST at the safe point); no local window, no local line - the start returns 0, as the engine's own gate refusal does */
    if (TkP25Intercept(dlg, who, line)) return 0;
    const int onMain = (SayOnMainThread() != 0) ? 1 : 0;   /* P25 fold 1 C1 [p25f1-C1a]: g_tkStartingDlg (P26s4 fold 1 M4) is set and restored in TkP25CallStart */
    if (onMain && dlg != 0 && dlg == g_p25StartDlg && !g_p25StartSeen)   /* P25 fold 2 [p25f2-b1]: A - the REQUEST's own start ran */
    {
        g_p25StartSeen = 1;
        g_p25StartHadLine = (line != 0) ? 1 : 0;
    }
    /* P25 (manager 2026-09-30): THE SCOPED CAMERA GATE - a MARKED start (the other player's character as `who`: a peer copy) of an
       NPC THIS game drives - the P26 walk-over arrival on any thread, a P25 REQUEST start - runs with this thread's gate context, so
       startPlayerConversation's view point is its NPC (the talker must be within 9216 u of the NPC, not of this game's camera).
       Nothing else is scoped: not this game's own characters, not a copy's start, not a start the table could not mark. */
    P25GateCtx gx;
    gx.dlg = dlg; gx.who = who; gx.camDist = -1.0f; gx.npcDist = -1.0f; gx.subst = 0;
    const DWORD gti = g_p25GateTls;
    const int scoped = (mark >= 0 && g_p25ViewHook == 1 && gti != TLS_OUT_OF_INDEXES && TkS6Owner(SayReadPtr(dlg, kDlgMe)) == 1) ? 1 : 0;
    /* P25 fold 1 C1/L3 [p25f1-C1b]: the slot, the armed count and g_tkStartingDlg are set, cleared and restored in TkP25CallStart */
    const unsigned long long r = TkP25CallStart(dlg, who, line, scoped ? &gx : 0, onMain);
    if (oc != 0 && oc->dlg == dlg && oc->set == 0)   /* T-726: the start ran here - started, or (a line in hand) this game's camera gate refused it */
    {
        oc->started = (r & 0xFF) != 0 ? 1 : 0;
        float od = -1.0f;
        if (!oc->started && line != 0 && TkP25GatePod(who, &od) == 0) { oc->set = cooptalk::kTalkOrderGate; oc->gateDist = od; }
    }
    if (scoped)
    {
        const float gate = (g_base != 0 && kP25GateDistRva != 0) ? *(const float*)(g_base + (uintptr_t)kP25GateDistRva) : 0.0f;
        if (gx.subst && gx.camDist > gate) ::InterlockedIncrement64(&g_p25GateBypassed);   /* the camera gate alone would have refused this start */
        if (gx.subst && (r & 0xFF) == 0 && gx.npcDist > gate) ::InterlockedIncrement64(&g_p25GateRefused);   /* refused by the gate even with the NPC as view point */
        if (onMain) g_p25CamDist = gx.camDist;
    }
    if (SayOnMainThread() == 0)   /* P25 fold 1 C1 [p25f1-C1c]: g_tkStartingDlg was restored in TkP25CallStart */
    {
        TalkOffNote(1, dlg, who, line, TalkOffThreadEvent(), r);   /* P26 stage 0 fold 1; a marked start is forwarded from the drain */
        if (mark >= 0 && (r & 0xFF) == 0)
        {
            ::InterlockedIncrement64(&g_tkOffNotStarted);
            if (!created) ::InterlockedIncrement64(&g_tkNotCreatorOff);   /* P26s1 fold 1 M1 */
            else if (g_tkMarks[mark].state == 1) TkMarkDrop(mark);
        }
        return r;
    }
    TalkNote(1, dlg, who, line, g_talkCurEvent, r);
    if (mark >= 0) TkAfterStart(dlg, who, (r & 0xFF) != 0 ? 1 : 0, g_talkCurEvent, mark, created);   /* P26 stages 1-3 */
    return r;
}

// ===========================================================================================
// P26 STAGE 6 (P26s6) - ON THE NPC'S GAME (A): THE OTHER PLAYER'S CHARACTER COUNTS AS A PLAYER FOR THE NATURAL APPROACH.
// Single player: an NPC sees the player's character (SensoryData::assessNeutral 0x8587B0, event 3), picks a line whose conditions
// need DC_IS_PLAYER (0x24) on the target, and the line's TALK_TO_LEADER (2) sends its squad leader over (order 0x66); the arrival
// fires event 1 and startPlayerConversation opens the window. On A the other player's character is a copy in a stand-in faction
// whose Faction +0x250 (PlayerInterface* isPlayer) is 0, so every one of those steps says "not a player" (Read: 675ec0:412,
// 672160:232, 0x6823B6 - Confirmed bytes). Game data (Read, fcs parse): 113 of 251 event-3 dialogues are player-gated and 26 of
// the 27 that walk over (TALK_TO_LEADER) are - "You Stop!", "Give us your stuff!", muggers, Holy Nation / Shek / Empire gate
// checks. The stand-in's flag itself is never touched (353 inline engine tests read it: UI, AI, crime, towns, saves); instead
// three narrow gates answer "player" for the other player's character, ONLY when the speaking NPC is one THIS game drives
// (its uid is ours - an NPC the other game drives, or one with no copy there, stays vanilla):
//   S6-1 Dialogue::_checkCondition 0x675EC0 - DC_IS_PLAYER toward it answers as for a player: (0 < val) (675ec0:66, :412).
//   S6-2 Dialogue::getSpeaker 0x672160 - T_TARGET_IF_PLAYER (2) resolves to it through the same hand T_TARGET (1) reads
//        (672160:200-229 = the case-1 road without the +0x250 test, Read).
//   S6-3 hire.cpp detour_doActions (any thread) - a line with TALK_TO_LEADER toward it gives the engine's own order
//        (0x6823C4-0x682411): Character::issueOrder(ActivePlatoon::getSquadLeader(Character::getSquad(npc)), 0, 0x66, target,
//        false, true, *AddOrderArgGlobal) and *(*(*(npc+0x650)+0x20)+0x264) = 1. The target is the one _doActions acts on
//        (67fad0:280-365: the conversation hand +0x158, as T_TARGET), resolved BEFORE the line runs.
// The walk-over's event 1 then reaches detour_startPlayerConv (AI thread: mark, ring, K2 safe point - stages 1-5 unchanged).
// THREADING: all three run on the AI thread. Each is a compare first; then one guarded read (TkPeerTarget), then the uid index
// (FindSpawnedUid: address compares) and net::IsUidMineAnyThread - no lock, no allocation, no log; Interlocked counters
// only (talkPromptCond on the REPORT line). IsUidMineAnyThread answers from the owned mirror: while that may miss a uid, "not ours"
// - stage 6 then does nothing (fails closed). Deferred (LOW): enemy / ally sight events 0x42 / 0x43 (remarks only), A's camera
// gate in startPlayerConversation (9216 units), the target-side part of a spoken (non-window) line - counted as chainTgt.
// ===========================================================================================
unsigned long long kS6CheckCondRva = 0; static coop::AddrReg kS6CheckCondRva_reg("DialogueCheckCondition", &kS6CheckCondRva);   /* Steam_1.0.65 0x675EC0: bool Dialogue::_checkCondition(DialogConditionEnum, ComparisonEnum, int val, Character* target, Character* actualConversationTarget) */
unsigned long long kS6GetSpeakerRva = 0; static coop::AddrReg kS6GetSpeakerRva_reg("DialogueGetSpeaker", &kS6GetSpeakerRva);   /* Steam_1.0.65 0x672160: Character* Dialogue::getSpeaker(TalkerEnum who, DialogLineData*, bool isForWordswaps) */
unsigned long long kS6SquadLeaderRva = 0; static coop::AddrReg kS6SquadLeaderRva_reg("ActivePlatoon_leader", &kS6SquadLeaderRva);   /* Steam_1.0.65 0x791FF0: Character* ActivePlatoon::getSquadLeader() */
unsigned long long kS6GetPlatoonRva = 0; static coop::AddrReg kS6GetPlatoonRva_reg("Character_getSquad", &kS6GetPlatoonRva);   /* Steam_1.0.65 0x790F70 - gamecalls.cpp binds the same row */
unsigned long long kS6AddOrderRva = 0; static coop::AddrReg kS6AddOrderRva_reg("AddOrder", &kS6AddOrderRva);   /* Steam_1.0.65 0x5D1640 - spawn.cpp binds the same row */
unsigned long long kS6AddOrderArgRva = 0; static coop::AddrReg kS6AddOrderArgRva_reg("AddOrderArgGlobal", &kS6AddOrderArgRva);   /* Steam_1.0.65 0x2246C68 - issueOrder's 7th argument (0x6823DB) */
unsigned long long kS6ListRepliesRva = 0; static coop::AddrReg kS6ListRepliesRva_reg("DialogueListPlayerReplies", &kS6ListRepliesRva);   /* T-1145: Steam_1.0.65 0x67F6A0 / 1.0.68 0x680130: void Dialogue::listPlayerReplies() - tests every reply of the current line with the line test 0x6784A0 (decomp_67f6a0.txt:92) and fills +0x238; an empty list ends the talk (:177-178) */
typedef bool (*S6CheckCondFn)(void* dlg, int cond, int cmp, int val, void* target, void* convTarget);
typedef void (*S6ListRepliesFn)(void* dlg);
typedef void* (*S6GetSpeakerFn)(void* dlg, int who, void* line, char forWordswaps);
typedef void* (*S6GetPlatoonFn)(void* ch);
typedef void* (*S6SquadLeaderFn)(void* platoon);
typedef void (*S6AddOrderFn)(void* who, void* building, int taskType, void* target, char playerOrder, char a6, unsigned long long a7);
S6CheckCondFn  orig_s6CheckCond = 0;
S6GetSpeakerFn orig_s6GetSpeaker = 0;
int g_s6CondHook = 0, g_s6SpkHook = 0;   /* 1 installed, -1 AddHook FAILED, -2 no table address, 0 not tried */
int g_s6On = 0;                          /* both hooks and forwarding (g_tkOn) - set once at install */
const int kS6DcIsPlayer = 0x24;          /* DialogConditionEnum DC_IS_PLAYER */
const int kS6DcMoney = 2;                /* DialogConditionEnum: the money condition 0x670AA0 answers from THIS game's player's purse */
const int kS6DcRank = 10;                /* T-898 - DialogConditionEnum 10: the speaker faction's rank - THIS game's player's rank in it (675ec0:360-368) */
const int kS6DcCanAffordBounty = 0x42;   /* T-1145 - DC_CAN_AFFORD_BOUNTY: false for a target with no player faction, else (bounty <= THIS game's player's money) == (0 < val) (675ec0:207-215) */
const int kS6DcBountyAmount = 0x2F;      /* T-1145 - the target's bounty from the speaker's faction against val, the same read as 0x42 (675ec0:401-409) */
S6ListRepliesFn orig_s6ListReplies = 0;
int g_s6ListHook = 0;                    /* T-1145: 1 installed, -1 AddHook FAILED, -2 no table address, 0 not tried */
DWORD g_s6ListTls = TLS_OUT_OF_INDEXES;  /* T-1145: per thread, the Dialogue whose player replies this thread is listing now (0 none) */
/* T-1145 0x42 toward the other player's character, an NPC this game drives: answered - by its purse (known in this talk); union - no
   purse yet, while this game lists the replies (both pass); line - no purse yet, not listing (the engine's answer stands); notOurs - the
   NPC is the other game's; differs - an answer that differs from the engine's */
volatile LONG64 g_s6BountyAnswered = 0, g_s6BountyUnion = 0, g_s6BountyLine = 0, g_s6BountyNotOurs = 0, g_s6BountyDiffers = 0;
long long g_tkFirstSuperset = 0;   /* T-1145 fold 1, MAIN THREAD (B): first PROMPTs whose ids are a superset of this game's own list (TalkIdsSuperset) - the union listing; not in g_tkMismatch */
const int kS6TalkerTarget = 1, kS6TalkerTargetIfPlayer = 2;   /* TalkerEnum T_TARGET / T_TARGET_IF_PLAYER */
const int kS6ActTalkToLeader = 2;        /* DialogActionEnum DA_TALK_TO_LEADER (67fad0:1541) */
const int kS6TaskSeekTalk = 0x66;        /* SEEK_AND_TALK_AND_SEND_SIGNAL: lea r8d, [rbx + 0x64] with rbx = 2 (0x6823F6) */
const int kS6ActsCap = 32;               /* actions read per line */
const size_t kS6CharAi = 0x650, kS6AiSub = 0x20, kS6TalkFlag = 0x264;   /* 0x6823FF-0x682411 */
volatile LONG64 g_s6CondPeer = 0, g_s6CondNotOurs = 0, g_s6SpkPeer = 0, g_s6SpkNotOurs = 0, g_s6LeadSeen = 0, g_s6LeadOrdered = 0,
                g_s6LeadNotOurs = 0, g_s6LeadNoTarget = 0, g_s6LeadFault = 0, g_s6LeadNoAddr = 0, g_s6ChainTgt = 0;
/* P26s6 fold 1: noUid - the speaking NPC has no uid (the other game has no copy of it; was counted as notOurs); spkActsRefused - S6-2
   withheld the other player's character from a line that carries actions / items / relation effects; spkNoDlg - that character had
   no Dialogue; leaderNotOurs / leaderNoUid - the squad leader the order would go to is not this game's; flagFault - the +0x264
   write faulted after the order went out; orderMix - a TALK_TO_LEADER line that also carries another order-giving action (6, 16,
   17, 29, 34, 40, 52 - 67fad0 cases that call issueOrder, Read); viewLead - orders given from the router's NPC-side run. */
volatile LONG64 g_s6NoUid = 0, g_s6SpkActsRefused = 0, g_s6SpkNoDlg = 0, g_s6LeadLeaderNotOurs = 0, g_s6LeadLeaderNoUid = 0,
                g_s6LeadFlagFault = 0, g_s6OrderMix = 0, g_s6ViewLead = 0;

/* T-898 (T898RANK): THE OTHER PLAYER'S OWN VALUES - THE TALKER BLOCK (talkwire.h kTalker*). Some conditions the engine's condition
   check (0x675EC0) asks read a value the game holds once, for ITS player - the rank in the speaker's faction (condition 10: Faction
   +0x78 -> +0x10, 675ec0:362) is one: the join line's 35 runs on the talker's game (TkApplyAct) and raises its rank there only
   (Confirmed T2143), so an NPC this game drives would judge the other player by this game's player's value. The talker's game
   reads its own values live at each talk step it sends - REQUEST, CURSOR_ASK, ANSWER, ACT_RESULT (TkTalkerFill) - and this game
   keeps them per talker, with the faction of the NPC they were read for, only while a conversation with that character is open
   here (dropped with the purse, TkPurseTalkEnded); an ACT moves them by each key's rule before the ACT_RESULT replaces them
   (TkTalkerActSent). ONE row table (kTkS6Rows, below) maps a condition to its key and answer; detour_s6CheckCond asks it for every
   condition. A new value = a key (talkwire.h), a read in TkTalkerFill and a row. A talk this game's NPC starts itself has no block
   before its first line (the engine's answer there, as for money). Written on the MAIN THREAD, read from any thread: each slot is
   guarded by its own sequence number (odd while written; a reader takes a slot only when it reads the same even number before
   and after). */
const size_t kTkFacRel = 0x78, kTkFacRank = 0x10;   /* Faction +0x78 -> FactionRelations*, +0x10 the rank (675ec0:362; 67fad0:1273-1275) */
const int kTkTalkerSlots = 8;
struct TkTalkerSlot { volatile LONG seq; volatile LONG uid; void* volatile fac; volatile LONG vals[cooptalk::kTalkerKeys]; unsigned long when; };
TkTalkerSlot g_tkTalker[kTkTalkerSlots];
long long g_tkTalkerSet = 0, g_tkTalkerCleared = 0, g_tkTalkerActMoved = 0;   /* MAIN THREAD */
long long g_tkTalkerPutBack = 0, g_tkTalkerLateSkipped = 0, g_tkTalkerGuessUndone = 0;   /* MAIN THREAD: T-898 review LOW-2 / LOW-4 */

/* ANY THREAD, no C++ object (SEH): a character's faction through its own vt+0x58 - the call the rank condition makes on the speaker
   (675ec0:361) and the join line's 35 on the NPC (67fad0:1272). */
void* TkFacOfPod(const void* ch)
{
    typedef void* (*TkFacFn)(const void* self);
    if (ch == 0) return 0;
    __try
    {
        const char* vt = *(const char* const*)ch;
        if (vt == 0) return 0;
        const TkFacFn fn = *(const TkFacFn*)(vt + 0x58);
        return fn != 0 ? fn(ch) : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* ANY THREAD, no C++ object (SEH): THIS game's player's rank in the faction of the character npc. 1 read (*out), 0 not. */
int TkTalkerRankPod(const void* npc, int* out)
{
    const char* const fac = (const char*)TkFacOfPod(npc);
    if (fac == 0) return 0;
    __try
    {
        const char* rel = *(const char* const*)(fac + kTkFacRel);
        if (rel == 0) return 0;
        const int r = *(const int*)(rel + kTkFacRank);
        if (r < 0) return 0;
        *out = r;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

int g_tkRoomForced = -1;   /* TEST-ONLY `talktest room` (test builds): the room reported in place of the real one, -1 none. MAIN THREAD */

/* THE TALKER'S GAME, MAIN THREAD: this game's own values for a talk step with the NPC copy npc - every key it can read now. */
void TkTalkerFill(cooptalk::TalkMsg* m, const void* npc)
{
    int rk = -1;
    if (TkTalkerRankPod(npc, &rk)) m->talker[cooptalk::kTalkerRank] = rk;
    int living = 0, limit = 0;
    const int limitRead = OwnLivingAndLimit(&living, &limit);
    m->talker[cooptalk::kTalkerRoom] = cooptalk::TalkRoomOf(limitRead, limit, living, HiresUnderWay(), g_tkRoomForced);
}

/* MAIN THREAD: the talker uid's values from a message's block, read for faction fac. merge 0: the block replaces what is kept (an
   empty one forgets the uid); merge 1: only the keys the block holds are replaced (an empty one changes nothing). */
void TkTalkerNote(unsigned int uid, const int* vals, void* fac, int merge)
{
    if (uid == 0) return;
    int any = 0;
    for (int k = 1; k < cooptalk::kTalkerKeys; ++k) if (vals[k] != cooptalk::kTalkerAbsent) any = 1;
    int at = -1, empty = -1, oldest = 0;
    for (int i = 0; i < kTkTalkerSlots; ++i)
    {
        if ((unsigned int)g_tkTalker[i].uid == uid) { at = i; break; }
        if (g_tkTalker[i].uid == 0 && empty < 0) empty = i;
        if ((long)(g_tkTalker[i].when - g_tkTalker[oldest].when) < 0) oldest = i;
    }
    if (!any || fac == 0)
    {
        if (merge || at < 0) return;
        ::InterlockedIncrement(&g_tkTalker[at].seq);
        g_tkTalker[at].uid = 0;
        ::InterlockedIncrement(&g_tkTalker[at].seq);
        ++g_tkTalkerCleared;
        return;
    }
    const int had = (at >= 0);
    if (at < 0) at = (empty >= 0) ? empty : oldest;
    TkTalkerSlot& t = g_tkTalker[at];
    ::InterlockedIncrement(&t.seq);   /* odd: being written */
    const int keep = merge && had && t.fac == fac;
    for (int k = 0; k < cooptalk::kTalkerKeys; ++k)
        if (!keep || vals[k] != cooptalk::kTalkerAbsent) t.vals[k] = (k == 0) ? cooptalk::kTalkerAbsent : vals[k];
    t.fac = fac;
    t.uid = (LONG)uid;
    t.when = ::GetTickCount();
    ::InterlockedIncrement(&t.seq);   /* even: whole */
    ++g_tkTalkerSet;
}

/* ANY THREAD: 1 and *v / *fac = the uid's value for key and the faction it was read for; 0 none (no slot, no value for the key, or
   written while read - the engine's answer then). No C++ object. */
int TkTalkerFind(unsigned int uid, int key, int* v, void** fac)
{
    if (uid == 0 || key <= 0 || key >= cooptalk::kTalkerKeys) return 0;
    for (int i = 0; i < kTkTalkerSlots; ++i)
    {
        TkTalkerSlot& t = g_tkTalker[i];
        const LONG s1 = ::InterlockedCompareExchange(&t.seq, 0, 0);
        if ((s1 & 1) != 0 || (unsigned int)t.uid != uid) continue;
        const int val = (int)t.vals[key];
        void* const f = t.fac;
        if (::InterlockedCompareExchange(&t.seq, 0, 0) != s1) return 0;
        if (val == cooptalk::kTalkerAbsent) return 0;
        *v = val;
        *fac = f;
        return 1;
    }
    return 0;
}

/* T-898 review LOW-2, MAIN THREAD (the only writer): the block kept for uid, saved before a hover check about another NPC uses the
   slot and put back after it (TalkTalkerNoteRule kTalkerNotePutBack) - the open conversation keeps its NPC's faction and values. */
struct TkTalkerKept { int had; void* fac; int vals[cooptalk::kTalkerKeys]; };
void TkTalkerSave(unsigned int uid, TkTalkerKept* out)
{
    out->had = 0; out->fac = 0;
    for (int k = 0; k < cooptalk::kTalkerKeys; ++k) out->vals[k] = cooptalk::kTalkerAbsent;
    if (uid == 0) return;
    for (int i = 0; i < kTkTalkerSlots; ++i)
    {
        if ((unsigned int)g_tkTalker[i].uid != uid) continue;
        out->had = 1; out->fac = g_tkTalker[i].fac;
        for (int k = 1; k < cooptalk::kTalkerKeys; ++k) out->vals[k] = (int)g_tkTalker[i].vals[k];
        return;
    }
}
void TkTalkerPutBack(unsigned int uid, const TkTalkerKept& kept)
{
    if (kept.had) TkTalkerNote(uid, kept.vals, kept.fac, 0);
    else
    {
        const cooptalk::TalkMsg none;
        TkTalkerNote(uid, none.talker, 0, 0);
    }
    ++g_tkTalkerPutBack;
}

/* The other player's purse as its game last reported it (REQUEST, ANSWER REPLY, ACT_RESULT's purse after the act), moved by an ACT's
   money actions when this game sends it (TkPurseActSent) and dropped when this game's side of the talk ends (TkPurseTalkEnded): the engine's money
   condition reads only THIS game's player's purse, so an NPC this game drives judges that player's money replies by this table.
   Written on the MAIN THREAD, read from any thread (detour_s6CheckCond): a slot's uid and purse travel together in one interlocked
   64-bit value (uid high half, purse low half, 0 = empty); peer and when are main-thread only (when: the slot reused is the oldest). */
const int kTkPurseSlots = 8;
struct TkPurseSlot { volatile LONG64 v; unsigned int peer; unsigned long when; };
TkPurseSlot g_tkPurse[kTkPurseSlots];
volatile LONG64 g_s6MoneyAnswered = 0, g_s6MoneyNoPurse = 0;
volatile LONG64 g_s6MoneyDiffers = 0;   /* answers by the talker's purse that differ from the engine's own (this game's player's purse) */
long long g_tkPurseSet = 0, g_tkPurseCleared = 0;   /* MAIN THREAD */
long long g_tkPurseActMoved = 0;   /* MAIN THREAD: saved purses moved by an ACT's money actions when it was sent */

/* MAIN THREAD: the uid's purse; purse < 0 (unknown) forgets the uid's value. */
void TkPurseNote(unsigned int uid, int purse, unsigned int peer)
{
    if (uid == 0) return;
    int at = -1, empty = -1, oldest = 0;
    for (int i = 0; i < kTkPurseSlots; ++i)
    {
        const LONG64 v = ::InterlockedCompareExchange64(&g_tkPurse[i].v, 0, 0);
        if (v != 0 && (unsigned int)((unsigned long long)v >> 32) == uid) { at = i; break; }
        if (v == 0 && empty < 0) empty = i;
        if ((long)(g_tkPurse[i].when - g_tkPurse[oldest].when) < 0) oldest = i;
    }
    if (purse < 0)
    {
        if (at >= 0) { ::InterlockedExchange64(&g_tkPurse[at].v, 0); ++g_tkPurseCleared; }
        return;
    }
    if (at < 0) at = (empty >= 0) ? empty : oldest;
    g_tkPurse[at].peer = peer;
    g_tkPurse[at].when = ::GetTickCount();
    ::InterlockedExchange64(&g_tkPurse[at].v, (LONG64)(((unsigned long long)uid << 32) | (unsigned long long)(unsigned int)purse));
    ++g_tkPurseSet;
}

/* ANY THREAD: 1 and *out = the uid's last reported purse, 0 none. No C++ object. */
int TkPurseFind(unsigned int uid, int* out)
{
    if (uid == 0) return 0;
    for (int i = 0; i < kTkPurseSlots; ++i)
    {
        const LONG64 v = ::InterlockedCompareExchange64(&g_tkPurse[i].v, 0, 0);
        if (v != 0 && (unsigned int)((unsigned long long)v >> 32) == uid)
        {
            *out = (int)(unsigned int)((unsigned long long)v & 0xFFFFFFFFull);
            return 1;
        }
    }
    return 0;
}

/* MAIN THREAD: 1 = a forwarded conversation this game runs is open with the character uid. */
int TkTalkerInConv(unsigned int uid)
{
    if (uid == 0) return 0;
    for (std::map<void*, TkConv>::const_iterator it = g_tkConvs.begin(); it != g_tkConvs.end(); ++it)
        if (it->second.targetUid == uid) return 1;
    return 0;
}

/* T-898 review LOW-2, MAIN THREAD: 1 = the forwarded conversation convId with the character uid, of the game peer, is open here. */
int TkTalkerConvOpen(unsigned int convId, unsigned int peer, unsigned int uid)
{
    if (uid == 0) return 0;
    for (std::map<void*, TkConv>::const_iterator it = g_tkConvs.begin(); it != g_tkConvs.end(); ++it)
        if (it->second.targetUid == uid && it->second.convId == convId && cooplive::SamePlayer(it->second.peer, peer, coop::LinkPeerSlot())) return 1;
    return 0;
}

/* MAIN THREAD: this game's side of a talk with uid ended (or a REQUEST started nothing): its saved purse is dropped unless another
   conversation with that character is still open here - with no entry the engine's own answer applies. */
void TkPurseTalkEnded(unsigned int uid)
{
    if (uid == 0 || TkTalkerInConv(uid)) return;
    TkPurseNote(uid, -1, 0);
    const cooptalk::TalkMsg none;   /* T-898: the talker block kept for that talk goes with it */
    TkTalkerNote(uid, none.talker, 0, 0);
}

/* MAIN THREAD: an ACT with money actions just went to the talker's game, which applies them before its window shows the next line,
   while this game's engine may choose that line's money replies before the ACT_RESULT comes back: the talker's saved purse moves
   by the line's money now (TalkPurseAfterAct); the ACT_RESULT's purse after the act replaces it. Only a saved purse is moved.
   1 moved (*before / *after), 0 not. */
int TkPurseActSent(unsigned int uid, const std::vector<int>& types, const std::vector<int>& values, int* before, int* after)
{
    if (uid == 0) return 0;
    for (int i = 0; i < kTkPurseSlots; ++i)
    {
        const LONG64 v = ::InterlockedCompareExchange64(&g_tkPurse[i].v, 0, 0);
        if (v == 0 || (unsigned int)((unsigned long long)v >> 32) != uid) continue;
        *before = (int)(unsigned int)((unsigned long long)v & 0xFFFFFFFFull);
        *after = cooptalk::TalkPurseAfterAct(*before, types, values);
        if (*after == *before) return 0;
        TkPurseNote(uid, *after, g_tkPurse[i].peer);
        ++g_tkPurseActMoved;
        return 1;
    }
    return 0;
}

/* T-898, MAIN THREAD: an ACT is going to the talker's game, which applies it before its window shows the next line, while this
   game's engine may choose that line's replies first: each kept talker value moves by its key's rule (TalkTalkerAfterAct, with the
   saved purse - read BEFORE TkPurseActSent moves it - for the money refusal); the ACT_RESULT's block replaces them. Returns the
   number of keys moved; *rankBefore / *rankAfter = the rank's (-1 none). */
int TkTalkerActSent(unsigned int uid, const std::vector<int>& types, const std::vector<int>& values, int* rankBefore, int* rankAfter)
{
    *rankBefore = -1; *rankAfter = -1;
    int purse = -1;
    if (!TkPurseFind(uid, &purse)) purse = -1;
    cooptalk::TalkMsg nv;
    void* fac = 0;
    int moved = 0;
    for (int k = 1; k < cooptalk::kTalkerKeys; ++k)
    {
        int v = 0;
        void* f = 0;
        if (!TkTalkerFind(uid, k, &v, &f)) continue;
        fac = f;
        const int a = cooptalk::TalkTalkerAfterAct(k, v, purse, types, values);
        if (a == v) continue;
        nv.talker[k] = a;
        ++moved;
        if (k == cooptalk::kTalkerRank) { *rankBefore = v; *rankAfter = a; }
    }
    if (moved == 0) return 0;
    TkTalkerNote(uid, nv.talker, fac, 1);
    ++g_tkTalkerActMoved;
    return moved;
}

/* A reply-list mismatch's two id lists, about 5 a minute (T-1546 e: the gate refills; a mismatch it holds gets none). MAIN THREAD. */
int g_tkIdsLogged = 0;
static swlogbudget::Gate s_rlTkIdsLines;   /* [TALK] reply ids */
std::string TkIdsMismatch(const std::vector<std::string>& here, const std::vector<std::string>& prompt)
{
    if (!QuietLogPass(&s_rlTkIdsLines, "[TALK] reply ids", 0, 0)) return std::string();
    ++g_tkIdsLogged;
    return "; ids here [" + cooptalk::TalkIdsText(here) + "] in the PROMPT [" + cooptalk::TalkIdsText(prompt) + "]";
}

/* P26s6: 1 = the Dialogue's speaker (+0x150) is a replicated character THIS game drives. ANY THREAD: one guarded read, the uid index
   (FindSpawnedUid - address compares, spawn.h) and net::IsUidMineAnyThread (the owned mirror; "not mine" while it may miss a uid -
   stage 6 then does nothing). No C++ object. */
/* P26s6 fold 1: 1 = a character this game drives, 0 = one the other game drives (or unreadable), -1 = no uid (not replicated: the other
   game has no copy). ANY THREAD, same reads as above. */
int TkS6Owner(void* c)
{
    if (c == 0) return 0;
    const unsigned int u = FindSpawnedUid(c);
    if (u == 0) return -1;
    return net::IsUidMineAnyThread(u) ? 1 : 0;
}

int TkS6NpcOurs(void* dlg)
{
    return TkS6Owner(SayReadPtr(dlg, kDlgMe));
}

/* P26s6 fold 1: 1 = the line carries something to run - actions (+0x210 count), givesItem (+0xB0), factionRelationEffects (map size
   +0x2F0) - the fields TkLineActsPod / TkRunViewPod use; unreadable = 1 (fails closed). No C++ object. NOT covered (re-check 2026-09-30, LOW): _doActions also reads campaignTriggers +0x28, crowdTrigger +0x2C8, playerInterruptionDialog +0x310, +0x230 and the squad's said-line note +0x1D8 - a speaker-2 line carrying only those still goes to B's copy and runs them on A against the copy's Dialogue (layouts unread; see the P26 row). Line locks: since T-1429 s14 (owner 1846) the lock rows a line changes on the NPC's own game travel by the world server's DLG_LOCK table (dlglock.cpp), but a lock written on a COPY's Dialogue is not sent (counted notMine) - so (F1907 SHOULD-FIX 4) the three lock lists (+0x288 locks / +0x2A0 unlocks / +0x2B8 unlock-but-keep-me counts, the fields TkRunViewPod empties for side 1) count as something to run here too: a speaker-2 line carrying them is not given the copy (the spoken chain ends, as before stage 6) instead of locking on the copy and being dropped. Effect 0x24 'lock this dialog' is an action (+0x210). */
int TkS6LineHasActs(const void* line)
{
    if (line == 0) return 0;
    __try
    {
        const char* L = (const char*)line;
        return (*(const unsigned int*)(L + 0x210) != 0 || *(const int*)(L + 0xB0) != 0 || *(const unsigned long long*)(L + 0x2F0) != 0
            || *(const unsigned int*)(L + 0x288) != 0 || *(const unsigned int*)(L + 0x2A0) != 0 || *(const unsigned int*)(L + 0x2B8) != 0) ? 1 : 0;   /* F1907 SHOULD-FIX 4: the lock lists too */
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 1; }
}

/* The money condition toward the other player's character (the conversation target first, then the target), asked by an NPC this
   game drives: answered with that player's purse as its game last reported it (TkPurseFind); none reported = the engine's answer.
   ANY THREAD: guarded reads, the uid index, the interlocked table, Interlocked counters. No C++ object. */
bool TkS6MoneyCond(void* dlg, int cmp, int val, void* target, void* convTarget, bool engine)
{
    void* const who = TkPeerTarget(convTarget) ? convTarget : (TkPeerTarget(target) ? target : 0);
    if (who == 0 || TkS6NpcOurs(dlg) != 1) return engine;
    const unsigned int uid = FindSpawnedUid(who);
    int purse = -1;
    if (!TkPurseFind(uid, &purse)) { ::InterlockedIncrement64(&g_s6MoneyNoPurse); return engine; }
    ::InterlockedIncrement64(&g_s6MoneyAnswered);
    const bool ans = cooptalk::TalkMoneyCond(cmp, val, purse);
    if (ans != engine)
    {   /* the first 20, then every 100th; DebugLog takes the log's own lock, so a line from any thread is safe */
        const LONG64 n = ::InterlockedIncrement64(&g_s6MoneyDiffers);
        if (n <= 20 || n % 100 == 0)
        {
            char b[160];
            std::sprintf(b, "[TALK] money check uid=%u price=%d purse=%d engine=%d answered=%d", uid, val, purse, engine ? 1 : 0, ans ? 1 : 0);
            DebugLog(b);
        }
    }
    return ans;
}

/* T-898: THE ROW TABLE - a condition the engine's check answers from a value the game holds once, for ITS player, and the talker
   block key that carries the other player's own value. sameFaction 1: the value was read for the conversation NPC's faction
   (the rank), so it answers only a speaker of that faction. A new row = a key in talkwire.h, a read in TkTalkerFill, a line here
   (money 2 and DC_IS_PLAYER 0x24 keep their own roads above: the purse has its own table and ACT rule; IS_PLAYER needs no value). */
typedef bool (*TkS6AnswerFn)(int cmp, int val, int v);
struct TkS6Row { int cond; int key; int sameFaction; TkS6AnswerFn answer; const char* name; };
const TkS6Row kTkS6Rows[] = {
    { kS6DcRank, cooptalk::kTalkerRank, 1, cooptalk::TalkRankCond, "rank" },   /* 0xA FACTION_RANK (675ec0:360-368) */
};
const int kTkS6RowCount = (int)(sizeof(kTkS6Rows) / sizeof(kTkS6Rows[0]));
volatile LONG64 g_s6RowAnswered[kTkS6RowCount], g_s6RowNone[kTkS6RowCount], g_s6RowOtherFac[kTkS6RowCount], g_s6RowDiffers[kTkS6RowCount];

/* ANY THREAD: the row of condition cond, -1 none. */
int TkS6RowOf(int cond)
{
    for (int i = 0; i < kTkS6RowCount; ++i) if (kTkS6Rows[i].cond == cond) return i;
    return -1;
}

/* T-898: a row's condition asked by an NPC this game drives in a conversation with the other player's character (the conversation
   target first, then the target, as the money condition): answered with that player's own value as its game last reported it
   (TkTalkerFind) - for a sameFaction row only when it was read for the speaker's own faction (vt+0x58, the call the engine makes,
   675ec0:361); none reported, or another faction = the engine's answer. ANY THREAD: guarded reads, the uid index, the slot's
   sequence number, Interlocked counters. No C++ object. */
bool TkS6TalkerCond(int row, void* dlg, int cmp, int val, void* target, void* convTarget, bool engine)
{
    const TkS6Row& R = kTkS6Rows[row];
    void* const who = TkPeerTarget(convTarget) ? convTarget : (TkPeerTarget(target) ? target : 0);
    if (who == 0 || TkS6NpcOurs(dlg) != 1) return engine;
    const unsigned int uid = FindSpawnedUid(who);
    int v = 0;
    void* fac = 0;
    if (!TkTalkerFind(uid, R.key, &v, &fac)) { ::InterlockedIncrement64(&g_s6RowNone[row]); return engine; }
    if (R.sameFaction)
    {
        void* const spkFac = TkFacOfPod(SayReadPtr(dlg, kDlgMe));
        if (spkFac == 0 || spkFac != fac) { ::InterlockedIncrement64(&g_s6RowOtherFac[row]); return engine; }
    }
    ::InterlockedIncrement64(&g_s6RowAnswered[row]);
    const bool ans = R.answer(cmp, val, v);
    if (ans != engine)
    {   /* the first 20, then every 100th, per row; DebugLog takes the log's own lock, so a line from any thread is safe */
        const LONG64 n = ::InterlockedIncrement64(&g_s6RowDiffers[row]);
        if (n <= 20 || n % 100 == 0)
        {
            char b[320];
            std::sprintf(b, "[TALK] %s check (condition %d) uid=%u cmp=%d val=%d talker's value=%d engine=%d answered=%d (the talker's own"
                         " value, as its game reported it)", R.name, R.cond, uid, cmp, val, v, engine ? 1 : 0, ans ? 1 : 0);
            DebugLog(b);
        }
    }
    return ans;
}

/* T-980: the caged-prisoner re-pick's listener (TcCagedRepick, the talk cursor part below). While it runs on a thread, _chooseDialog
   has this game's own player character as the listener only so that a line's target-faction test sees a player's faction; every
   condition the engine asks there about that stand-in is asked about the character actually talking (detour_s6CheckCond). Set and
   cleared by TcChooseScopedPod around its one call; the thread id is written last and cleared first. Ported from the third public
   pull request (eb042a1) by MassDivide, with the listener fixed. */
volatile DWORD g_tcSubTid = 0;           /* the thread inside the re-pick now, 0 none */
void* volatile g_tcSubStandIn = 0;       /* ... this game's character given to _chooseDialog as the listener */
void* volatile g_tcSubTalker = 0;        /* ... the character actually talking (the other player's character) */
volatile LONG64 g_tcSubCondSwapped = 0;  /* conditions asked about the talker in place of the stand-in */

/* T-1516 design B (owner 2039 a; F2447): THE LINE TEST 0x6784A0 (1.0.68 0x678F30; decomp_6784a0.txt) IS HOOKED IN EVERY BUILD. The
   engine asks it whether a dialogue line may be offered (the reply lister 0x67F6A0, the line picker 0x679630, the test after a player
   conversation's start whether any reply passes and so the window opens 0x679070 - any thread); the detour asks dlgsaid.cpp
   DlgSaidOffer first, which refuses a limited line whose wait has not passed for its scope in this game's
   copy of the world's said table (the engine's own said time +0x270 is kept at 'never'), then the engine's test decides as before
   (in a DEV build through PROBE P213's log-only detour). While this game lists the replies of a line another game's NPC says, the
   sent reply list has the last word (TkForcedLineTest). */
typedef bool (*LineTestFn)(void* line, void* dlg, void* listener, char flag);
LineTestFn g_lineTestOrig = 0;
int g_lineTestHook = 0;   /* 1 = hooked */
unsigned long long kLineTestRva = 0; static coop::AddrReg kLineTestRva_reg("DialogLineTest", &kLineTestRva);   /* Steam_1.0.65 0x6784A0, 1.0.68 0x678F30: bool (DialogLineData* line, Dialogue* speakerDlg, Character* listener, bool) - hooked (T-1516 design B; PROBE P213 reads it in a DEV build) */

#ifdef SW_DEV_BUILD
// PROBE-START: P213 (T-980) - for a player's talk order on an NPC, every line the engine's line test 0x6784A0 (1.0.68 0x678F30;
// decomp_6784a0.txt) was asked about and its answer, with each condition the test asked (_checkCondition 0x675EC0, seen through
// detour_s6CheckCond) and the speaker's cage state and faction, so a talk that ends with no line shows which test refused each line.
// LOG ONLY: the detour calls the engine's test once with its own four arguments and returns its answer unchanged. Nothing here calls
// the line test or a condition itself (both write the Dialogue's state) and nothing writes game memory.
// Scope: only while this thread runs a talk order of this game's player (TkOrderCur, set by SendEventOrder around sendEvent event 1;
// who=own), or while the main thread starts the other player's P25 request on an NPC this game runs (TkApplyRequest around its
// sendEvent; who=peer); every other call passes straight through. Each order gets a number as its scope opens (g_p213OrderSeq) and
// its traced lines are matched on that number, so the lines of an order whose own record was dropped never join a later one.
// The test is handed the SPEAKER's Dialogue (_chooseDialog passes the speaker's +0x280,
// decomp_679630:58), which is the talk order's own Dialogue only when the NPC itself speaks (own=1); a line spoken by someone else
// (a squad mate, the listener) is traced too, with own=0. repick=1: inside the caged-prisoner re-pick (g_tcSubTid).
// Reading a line: the fixed tests (a-o of the read, decomp_6784a0:51-466) come before the conditions, and the first condition that
// answers 0 ends the test (:467-482). So result=0 with every listed condition answering 1 (or none asked) is a fixed test's refusal.
// ans is the answer the line test got: for another player's character the mod answers two conditions again (money 0x2,
// DC_IS_PLAYER 0x24, detour_s6CheckCond); an answer the mod changed carries '*' (the engine had said the other). ncond is the
// line's own condition count (+0x1F8): ncond>0 with no condition listed is a refusal before the conditions.
// Both hooks run on whatever thread runs the order: each tested line goes into a fixed ring there (no lock, no allocation, no log);
// the main thread writes the lines in TalkOrderDrain, beside the talk order's own line.
//   [PROBE] SPEECHHOOK install: line test 0x.. hook ON|OFF (<why>) (PROBE SPEECHHOOK)                                  once, at install
//   [PROBE] SPEECHHOOK LINE order=<n> who=own|peer sid=<line string id> kind=<speaker kind +0x31C> result=<0|1> own=<0|1> repick=<0|1>
//           afterStart=<0|1> ncond=<n, -1 unreadable> conds=<type:cmp:val:speaker|listener=ans[*],..|none>
//           speaker[cage(+0x2F8)=<n> +0x308=<n> faction=<name>] (PROBE SPEECHHOOK)
//                                one per line tested, kP213LineCap a launch
//   [PROBE] SPEECHHOOK TALK order=<n> who=own|peer talker=<uid> npc=<uid> lines=<n> passed=<n> condCalls=<n> ringLost=<n since the last
//           TALK line> (PROBE SPEECHHOOK)
//                                one per talk order that tested a line or ended with no line, kP213TalkCap a launch
//   [PROBEREPORT] REPORT probeSpeechHook[..] (PROBE SPEECHHOOK)                                                                every 30 s once a line was traced
const int   kP213Ring = 256;          /* a power of two */
const int   kP213Conds = 12;          /* conditions kept per line; the rest are counted */
const int   kP213SidCap = 95;
const long  kP213LineCap = 300, kP213TalkCap = 100;
const DWORD kP213StaleMs = 5000;      /* a traced line no talk order took by then is dropped, counted */
struct P213Work
{
    void* odlg; void* spk; unsigned long tid; DWORD t; LONG seq; LONG order;
    int own, repick, afterStart, kind, result, nc, more, cage, s308, sidLen, peer, ncond;
    char sid[kP213SidCap + 1];
    char fac[48];
    coopprobe::P213Cond c[kP213Conds];
};
struct P213Slot { volatile LONG state; P213Work w; };   /* state: 0 free, 1 a writer fills it, 2 ready for the main thread */
P213Slot g_p213Ring[kP213Ring];
volatile LONG g_p213Next = 0, g_p213Pending = 0;
volatile DWORD g_p213Tls = TLS_OUT_OF_INDEXES;   /* this thread's line being tested (a P213Work on the detour's stack), 0 none */
void* volatile g_p213PeerDlg = 0;                /* the other player's P25 request being started now (MAIN THREAD writes) ... */
volatile LONG g_p213PeerOrder = 0;               /* ... its order number ... */
volatile DWORD g_p213PeerTid = 0;                /* ... and the thread starting it, 0 none */
int g_p213On = 0;
volatile LONG64 g_p213Lines = 0, g_p213Passed = 0, g_p213CondCalls = 0, g_p213CondsLost = 0, g_p213RingLost = 0;
long long g_p213Stale = 0, g_p213LineCapped = 0, g_p213TalkCapped = 0;   /* MAIN THREAD */
long g_p213LinePrints = 0, g_p213TalkPrints = 0;                         /* MAIN THREAD */
long long g_p213LostAtTalk = 0;                                          /* MAIN THREAD: g_p213RingLost at the last TALK line */
DWORD g_p213ReportAt = 0;

/* ANY THREAD: the speaker of the line test's Dialogue (+0x150), read before the call so a condition can be told speaker or listener */
void* P213SpeakerPod(void* dlg)
{
    __try { return dlg != 0 ? *(void* const*)((const char*)dlg + kDlgMe) : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* ANY THREAD, after the engine's call: the line's speaker kind +0x31C, condition count +0x1F8 and string id, the speaker's +0x2F8 /
   +0x308 and its faction's
   name (vt+0x58, the faction the conditions read, decomp_675ec0:339). No C++ object (SEH). */
void P213ReadPod(void* line, P213Work* w)
{
    typedef void* (*P213FacFn)(void* self);
    w->kind = -1; w->cage = -1; w->s308 = -1; w->ncond = -1;
    std::strcpy(w->fac, "-");
    __try { if (line != 0) w->kind = *(const int*)((const char*)line + 0x31C); }
    __except (EXCEPTION_EXECUTE_HANDLER) { w->kind = -1; }
    __try { if (line != 0) w->ncond = *(const int*)((const char*)line + 0x1F8); }   /* the line's condition count */
    __except (EXCEPTION_EXECUTE_HANDLER) { w->ncond = -1; }
    w->sidLen = TkLineSidPod(line, w->sid, kP213SidCap);
    if (w->sidLen > 0) w->sid[w->sidLen] = 0; else std::strcpy(w->sid, "?");
    if (w->spk == 0) return;
    __try
    {
        const char* s = (const char*)w->spk;
        w->cage = *(const int*)(s + 0x2F8);
        w->s308 = *(const int*)(s + 0x308);
        ::Faction* const f = (::Faction*)(*(const P213FacFn*)(*(const char* const*)s + 0x58))(w->spk);
        if (f != 0)
        {
            const std::string& n = f->getName();
            size_t k = n.size();
            if (k > sizeof(w->fac) - 1) k = sizeof(w->fac) - 1;
            if (k > 0) std::memcpy(w->fac, n.data(), k);
            w->fac[k] = 0;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { std::strcpy(w->fac, "?"); }
}
/* ANY THREAD: the tested line into the ring (up to 8 slots tried), else counted lost */
void P213Push(const P213Work* w)
{
    for (int tries = 0; tries < 8; ++tries)
    {
        const LONG i = ::InterlockedIncrement(&g_p213Next);
        P213Slot& x = g_p213Ring[i & (kP213Ring - 1)];
        if (::InterlockedCompareExchange(&x.state, 1, 0) != 0) continue;
        x.w = *w;
        x.w.seq = i;
        ::InterlockedExchange(&x.state, 2);
        ::InterlockedIncrement(&g_p213Pending);
        return;
    }
    ::InterlockedIncrement64(&g_p213RingLost);
}
/* ANY THREAD (hot: every line test of every conversation): outside a talk order of this game's player the engine's test runs
   untouched (the other player's P25 request on the main thread too, g_p213PeerTid); inside one, the line being tested is this
   thread's for the call (the conditions land on it), then goes into the ring.
   The thread's TLS slot is always restored (__finally); the thread's last error kept. No C++ object (C2712). */
bool detour_p213LineTest(void* line, void* dlg, void* listener, char flag)
{
    TkOrderCtx* const oc = (g_p213On != 0) ? TkOrderCur() : 0;
    void* odlg = 0;
    LONG order = 0;
    int peer = 0, after = 0;
    if (oc != 0 && oc->dlg != 0) { odlg = oc->dlg; order = oc->p213Order; after = oc->reached ? 1 : 0; }
    else if (g_p213On != 0 && g_p213PeerTid != 0 && g_p213PeerTid == ::GetCurrentThreadId())
    { odlg = g_p213PeerDlg; order = g_p213PeerOrder; peer = 1; after = g_p25StartSeen ? 1 : 0; }
    if (odlg == 0) return g_lineTestOrig(line, dlg, listener, flag);
    P213Work w;
    std::memset(&w, 0, sizeof(w));
    w.odlg = odlg;
    w.order = order;
    w.peer = peer;
    w.own = (dlg == odlg) ? 1 : 0;
    w.afterStart = after;
    w.tid = ::GetCurrentThreadId();
    w.t = ::GetTickCount();
    w.repick = (g_tcSubTid != 0 && g_tcSubTid == w.tid) ? 1 : 0;
    w.spk = P213SpeakerPod(dlg);
    w.result = -1;
    const DWORD ti = g_p213Tls;
    const DWORD le0 = ::GetLastError();
    void* const prev = ::TlsGetValue(ti);
    ::TlsSetValue(ti, &w);
    ::SetLastError(le0);
    bool r = false;
    __try { r = g_lineTestOrig(line, dlg, listener, flag); }
    __finally
    {
        const DWORD le1 = ::GetLastError();
        ::TlsSetValue(ti, prev);
        ::SetLastError(le1);
    }
    const DWORD le2 = ::GetLastError();
    w.result = r ? 1 : 0;
    ::InterlockedIncrement64(&g_p213Lines);
    if (r) ::InterlockedIncrement64(&g_p213Passed);
    P213ReadPod(line, &w);
    P213Push(&w);
    ::SetLastError(le2);
    return r;
}
/* ANY THREAD, from detour_s6CheckCond with the engine's answer (raw) and the one it returns to the line test (ans, after the mod's
   own answer for another player's character): the condition onto the line this thread is testing, if any */
void P213NoteCond(int cond, int cmp, int val, void* target, bool raw, bool ans)
{
    if (g_p213On == 0) return;
    const DWORD le = ::GetLastError();
    P213Work* const w = (P213Work*)::TlsGetValue(g_p213Tls);
    ::SetLastError(le);
    if (w == 0) return;
    ::InterlockedIncrement64(&g_p213CondCalls);
    if (w->nc >= kP213Conds) { ++w->more; ::InterlockedIncrement64(&g_p213CondsLost); return; }
    coopprobe::P213Cond& c = w->c[w->nc++];
    c.type = cond; c.cmp = cmp; c.val = val; c.who = (target != 0 && target == w->spk) ? 1 : 0; c.ans = ans ? 1 : 0;
    c.rep = (raw != ans) ? 1 : 0;
}
/* MAIN THREAD, TkApplyRequest around its sendEvent: the other player's P25 request's line pick traced (who=peer); its order number */
LONG P213PeerOpen(void* dlg)
{
    if (g_p213On == 0) return 0;
    g_p213PeerDlg = dlg;
    g_p213PeerOrder = ::InterlockedIncrement(&g_p213OrderSeq);
    ::InterlockedExchange((volatile LONG*)&g_p213PeerTid, (LONG)::GetCurrentThreadId());   /* the scope opens after its fields */
    return g_p213PeerOrder;
}
void P213PeerClose()
{
    ::InterlockedExchange((volatile LONG*)&g_p213PeerTid, 0);
    g_p213PeerDlg = 0;
    g_p213PeerOrder = 0;
}
/* once, from InstallTalkStarters after the condition hook (g_base is set) */
void P213Install()
{
    char why[96];
    strcpy_s(why, sizeof(why), "no table row DialogLineTest");
    if (kLineTestRva != 0 && g_base != 0)
    {
        if (g_p213Tls == TLS_OUT_OF_INDEXES) g_p213Tls = ::TlsAlloc();
        if (g_p213Tls == TLS_OUT_OF_INDEXES) strcpy_s(why, sizeof(why), "TlsAlloc failed");
        else if (g_s6CondHook != 1) strcpy_s(why, sizeof(why), "the condition hook is not installed, so no condition would be seen");
        else if (g_lineTestHook == 1) { g_p213On = 1; strcpy_s(why, sizeof(why), "hooked"); }   /* T-1516 design B: the hook is LineTestInstall's (every build) */
        else strcpy_s(why, sizeof(why), "the line test hook is not installed");
    }
    char line[300];
    _snprintf_s(line, sizeof(line), _TRUNCATE, "[PROBE] SPEECHHOOK install: line test 0x%llX hook %s (%s) (PROBE SPEECHHOOK)",
                kLineTestRva, g_p213On != 0 ? "ON" : "OFF", why);
    DebugLog(line);
}
/* MAIN THREAD, from TalkOrderDrain for each drained talk order of this game's player (before its line throttle; peer 0) and from
   TkApplyRequest after the other player's P25 request (peer 1): the order's tested lines (matched on its number) in the order they
   were tested, then its TALK line */
void P213DrainOrder(LONG order, void* dlg, unsigned int talker, unsigned int npc, int noLine, int peer)
{
    if (g_p213On == 0 || order == 0) return;
    static int idx[kP213Ring];
    int m = 0;
    if (g_p213Pending != 0)
        for (int s = 0; s < kP213Ring; ++s)
        {
            const P213Slot& x = g_p213Ring[s];
            if (x.state != 2 || x.w.order != order || x.w.odlg != dlg) continue;
            int j = m++;
            while (j > 0 && g_p213Ring[idx[j - 1]].w.seq > x.w.seq) { idx[j] = idx[j - 1]; --j; }
            idx[j] = s;
        }
    if (m == 0 && noLine == 0) return;
    long long passed = 0, conds = 0;
    for (int k = 0; k < m; ++k)
    {
        P213Slot& x = g_p213Ring[idx[k]];
        const P213Work w = x.w;
        ::InterlockedExchange(&x.state, 0);
        ::InterlockedDecrement(&g_p213Pending);
        if (w.result == 1) ++passed;
        conds += w.nc + w.more;
        if (!coopprobe::P213PrintDue(g_p213LinePrints, kP213LineCap)) { ++g_p213LineCapped; continue; }
        ++g_p213LinePrints;
        char cs[720];
        coopprobe::P213FormatConds(w.c, w.nc, w.more, cs, (int)sizeof(cs));
        char line[1100];
        _snprintf_s(line, sizeof(line), _TRUNCATE,
                    "[PROBE] SPEECHHOOK LINE order=%ld who=%s sid=%s kind=%d result=%d own=%d repick=%d afterStart=%d ncond=%d conds=%s speaker[cage(+0x2F8)=%d +0x308=%d faction=%s] (PROBE SPEECHHOOK)",
                    (long)w.order, w.peer ? "peer" : "own", w.sid, w.kind, w.result, w.own, w.repick, w.afterStart, w.ncond, cs, w.cage, w.s308, w.fac);
        DebugLog(line);
    }
    if (!coopprobe::P213PrintDue(g_p213TalkPrints, kP213TalkCap)) { ++g_p213TalkCapped; return; }
    ++g_p213TalkPrints;
    const long long lost = (long long)g_p213RingLost;
    char sum[300];
    _snprintf_s(sum, sizeof(sum), _TRUNCATE,
                "[PROBE] SPEECHHOOK TALK order=%ld who=%s talker=%u npc=%u lines=%d passed=%lld condCalls=%lld ringLost=%lld (PROBE SPEECHHOOK)",
                (long)order, peer ? "peer" : "own", talker, npc, m, passed, conds, lost - g_p213LostAtTalk);
    g_p213LostAtTalk = lost;
    DebugLog(sum);
}
/* MAIN THREAD, at the top of TalkOrderDrain: traced lines no talk order took within kP213StaleMs are dropped (counted); the REPORT
   every 30 s once a line was traced */
void P213Tick()
{
    if (g_p213On == 0) return;
    const DWORD now = ::GetTickCount();
    if (g_p213Pending != 0)
        for (int s = 0; s < kP213Ring; ++s)
        {
            P213Slot& x = g_p213Ring[s];
            if (x.state != 2 || now - x.w.t < kP213StaleMs) continue;
            ::InterlockedExchange(&x.state, 0);
            ::InterlockedDecrement(&g_p213Pending);
            ++g_p213Stale;
        }
    if (g_p213Lines == 0) return;
    if (g_p213ReportAt == 0) { g_p213ReportAt = now; return; }
    if (now - g_p213ReportAt < 30000) return;
    g_p213ReportAt = now;
    char rep[500];
    _snprintf_s(rep, sizeof(rep), _TRUNCATE,
                "[PROBEREPORT] REPORT probeSpeechHook[hook,lines,passed,condCalls,condsNotKept,linePrints,talkPrints,lineCapped,talkCapped,ringLost,stale]"
                "=%d,%lld,%lld,%lld,%lld,%ld,%ld,%lld,%lld,%lld,%lld (PROBE SPEECHHOOK)",
                g_p213On, (long long)g_p213Lines, (long long)g_p213Passed, (long long)g_p213CondCalls, (long long)g_p213CondsLost,
                g_p213LinePrints, g_p213TalkPrints, g_p213LineCapped, g_p213TalkCapped, (long long)g_p213RingLost, g_p213Stale);
    DebugLog(rep);
}
// PROBE-END: P213
#endif

/* The other player's character whose standing a line of dlg is tested by (owner decision 2292), 0 none - this game's own player's then, as
   the engine has it. It is the listener (in the caged-prisoner re-pick the character actually talking, not its stand-in), when it is
   another player's character. Which game runs the speaker does not matter, nor a speaker with no uid: the talk is with the listener's
   player, and on that player's own game, which mirrors the talk, the listener is this player's own character (0). One speaker does
   matter: a character of this game's own player. "The player" in the remarks of one's own people is their own player, whoever they
   speak to.
   ANY THREAD: guarded reads, pointer compares. No C++ object. */
static void* LineTestTalker(void* dlg, void* listener)
{
    if (g_tcSubTid != 0 && g_tcSubTid == ::GetCurrentThreadId())
        listener = cooptalk::TalkCagedCondTarget(g_tcSubStandIn, g_tcSubTalker, listener);
    if (dlg == 0 || !TkPeerTarget(listener)) return 0;
    return IsPlayerFaction((::Faction*)TkFacOfPod(SayReadPtr(dlg, kDlgMe))) ? 0 : listener;
}
/* The engine's own line test (ANY THREAD). For its length a world state's ally / enemy terms are judged by the talker's faction
   (LineTestTalker; townver.cpp TvOutsideIsTrue). Set at every call, to none too: a test inside another one never takes over the outer
   one's talker, and the outer one's comes back at every exit. No C++ object. */
static bool LineTestEngine(void* line, void* dlg, void* listener, char flag)
{
    coop::TvTalker t;
    t.who = LineTestTalker(dlg, listener);
    t.fac = t.who != 0 ? TkFacOfPod(t.who) : 0;
    const coop::TvTalker* const prev = coop::TownVerTalkerSet(t.fac != 0 ? &t : 0);
    bool r = false;
    __try
    {
#ifdef SW_DEV_BUILD
        r = detour_p213LineTest(line, dlg, listener, flag);   /* PROBE P213: passes straight through while its scope is closed */
#else
        r = g_lineTestOrig(line, dlg, listener, flag);
#endif
    }
    __finally { coop::TownVerTalkerSet(prev); }
    return r;
}
/* T-1516 design B: the world's said table first, then the engine's own test (ANY THREAD) */
static bool LineTestAsked(void* line, void* dlg, void* listener, char flag)
{
    if (!coop::DlgSaidOffer(line, dlg, listener)) return false;
    return LineTestEngine(line, dlg, listener, flag);
}

/* THE SENT REPLY LIST (the talker's game, MAIN THREAD). The NPC's game decides which replies its line offers and sends their ids; the
   copy here says the same line and the engine lists the replies by this game's own tests, a dice roll among them (the line's
   chanceTemporary +0x23C is rolled at every test, decomp_6784a0), so the two lists can differ. While the mod runs the engine call that
   says the mirrored line, the line test is answered from the PROMPT (the rules: talkwire.h TalkForcedReply, TalkFirstList):
     kTkForceNext  a follow-up line: the sent list is the answer, inside the line's reply listing. The engine's test still runs first: for a
                   reply a squad member gives, it turns the conversation's target (+0x158) and the window's portrait to them (0x670EA0).
                   The temporary dice are thrown before that, so a reply passed here against lost dice can leave the portrait
                   on the main talker.
     kTkForceFirst the conversation's first line: this game's own tests pick and replies that were not sent are left out; a reply with dice and
                   no condition goes by the sent list alone (the portrait: as above). Whether anything would be left must be known before
                   the first answer, so the listing's first test asks every reply once, in the lister's order and through the hooked
                   entry (another mod's hook has its say). Those answers are kept until the call ends: the lister gets them, and so does
                   0x679070, which asks every reply again after the line is said and opens the window only if one passes.
   In force only for the Dialogue, on the thread that set it and while the PROMPT's line is its current line; every other line test goes the
   usual way. g_tkForceDlg is the any-thread compare (0 = off), written last when it goes on and first when it goes off. */
const int kTkForceNext = 1, kTkForceFirst = 2;
const int kTkForceKids = 128;                /* a line with more children is listed by this game's own tests */
const size_t kTkForceLineKids = 0x1E8, kTkForceLineSpeaker = 0x31C;   /* DialogLineData: its children (count +8, array +0x10), its speaker (0 = the NPC) */
const size_t kTkForceLineChance = 0x23C, kTkForceLineConds = 0x1F8;   /* its chanceTemporary (float), its condition count */
struct TkForceState
{
    int mode; DWORD tid; void* line; const cooptalk::TalkMsg* m;
    int changed;                             /* answers changed (kTkForceNext: in the last listing) */
    unsigned int passed[cooptalk::kTalkPassedWords];   /* kTkForceNext: TalkForcedReply's bits */
    int rolled, rolling, nKids;              /* kTkForceFirst: every child asked / being asked now, their count (-1: none kept) */
    void* kids[kTkForceKids]; cooptalk::TalkFirstChild child[kTkForceKids];
};
static TkForceState g_tkForce;               /* zero-initialised */
static void* volatile g_tkForceDlg = 0;

static void TkForceOn(int mode, void* dlg, void* line, const cooptalk::TalkMsg* m)
{
    std::memset(&g_tkForce, 0, sizeof(g_tkForce));
    g_tkForce.mode = mode; g_tkForce.tid = ::GetCurrentThreadId(); g_tkForce.line = line; g_tkForce.m = m;
    ::InterlockedExchangePointer((PVOID volatile*)&g_tkForceDlg, dlg);
}
/* the answers changed; *diceLost (kTkForceFirst, may be 0) = TalkFirstDiceLost, -1 when no child was asked */
static int TkForceOff(int* diceLost)
{
    ::InterlockedExchangePointer((PVOID volatile*)&g_tkForceDlg, 0);
    const int changed = g_tkForce.changed;
    if (diceLost != 0) *diceLost = g_tkForce.nKids > 0 ? cooptalk::TalkFirstDiceLost(g_tkForce.child, g_tkForce.nKids) : -1;
    std::memset(&g_tkForce, 0, sizeof(g_tkForce));
    return changed;
}
/* the forced Dialogue's reply listing starts (detour_s6ListReplies): a follow-up line's count begins; a first line's kept answers stay */
static void TkForceListStart()
{
    TkForceState& f = g_tkForce;
    if (f.tid != ::GetCurrentThreadId() || f.mode != kTkForceNext) return;
    f.changed = 0; std::memset(f.passed, 0, sizeof(f.passed));
}
/* 1 = this thread is listing dlg's replies */
static int TkForceListing(void* dlg)
{
    return (g_s6ListTls != TLS_OUT_OF_INDEXES && ::TlsGetValue(g_s6ListTls) == dlg) ? 1 : 0;
}
/* 1 = this test of the forced Dialogue is one the state has a say in (its address already matched) */
static int TkForceHere(void* dlg)
{
    const TkForceState& f = g_tkForce;
    if (f.tid != ::GetCurrentThreadId() || f.rolling) return 0;
    if (f.line == 0 || SayReadPtr(dlg, kDlgCurLine) != f.line) return 0;
    return (f.mode == kTkForceFirst || TkForceListing(dlg)) ? 1 : 0;
}
/* line's children into out: their count, -1 unreadable or more than cap. No C++ object. */
static int TkForceKidsPod(const void* line, void** out, int cap)
{
    __try
    {
        const char* const c = *(const char* const*)((const char*)line + kTkForceLineKids);
        if (c == 0) return 0;
        const unsigned int n = *(const unsigned int*)(c + 8);
        if (n > (unsigned int)cap) return -1;
        void* const* const a = *(void* const* const*)(c + 0x10);
        for (unsigned int i = 0; i < n; ++i) out[i] = a[i];
        return (int)n;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* a child's dice and conditions; unreadable = neither dice nor a dice reply. No C++ object. */
static void TkForceDicePod(const void* line, cooptalk::TalkFirstChild* c)
{
    c->rolls = 0; c->dice = 0;
    __try
    {
        const float chance = *(const float*)((const char*)line + kTkForceLineChance);
        const int conds = *(const int*)((const char*)line + kTkForceLineConds);
        c->rolls = cooptalk::TalkDiceRolled(chance);
        c->dice = cooptalk::TalkDiceReply(chance, conds);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { c->rolls = 0; c->dice = 0; }
}
static void TkForceRoll(void* dlg, void* listener, char flag)
{
    TkForceState& f = g_tkForce;
    f.rolled = 1;
    f.nKids = TkForceKidsPod(f.line, f.kids, kTkForceKids);
    const LineTestFn test = (LineTestFn)(g_base + (uintptr_t)kLineTestRva);   /* the hooked entry: comes back through detour_lineTest */
    f.rolling = 1;
    for (int k = 0; k < f.nKids; ++k)
    {
        cooptalk::TalkFirstChild& c = f.child[k];
        c.engine = test(f.kids[k], dlg, listener, flag) ? 1 : 0;
        char id[cooptalk::kTalkMaxId + 1];
        const int n = TkLineSidPod(f.kids[k], id, (int)cooptalk::kTalkMaxId);
        c.npc = TkReadIntPod(f.kids[k], kTkForceLineSpeaker) == 0 ? 1 : 0;
        c.sent = cooptalk::TalkReplySent(f.m->replyIds, f.m->lineSid, id, n, c.npc);
        TkForceDicePod(f.kids[k], &c);
    }
    f.rolling = 0;
    f.changed = cooptalk::TalkFirstList(f.child, f.nKids);
}
static bool TkForcedLineTest(void* line, void* dlg, void* listener, char flag)
{
    TkForceState& f = g_tkForce;
    if (f.mode == kTkForceFirst)
    {
        const int inListing = TkForceListing(dlg);
        if (cooptalk::TalkFirstAsk(inListing, f.rolled, -1) == cooptalk::kTalkAskRoll) TkForceRoll(dlg, listener, flag);
        const int k = cooptalk::TalkChildIndex(f.kids, f.nKids, line);
        if (cooptalk::TalkFirstAsk(inListing, f.rolled, k) == cooptalk::kTalkAskKept) return f.child[k].answer != 0;
        return LineTestAsked(line, dlg, listener, flag);
    }
    const bool offered = coop::DlgSaidOffer(line, dlg, listener);
    const bool engine = LineTestEngine(line, dlg, listener, flag);
    char id[cooptalk::kTalkMaxId + 1];
    const int n = TkLineSidPod(line, id, (int)cooptalk::kTalkMaxId);
    const bool pass = cooptalk::TalkForcedReply(f.m->replyIds, f.m->lineSid, id, n, TkReadIntPod(line, kTkForceLineSpeaker) == 0 ? 1 : 0, f.passed);
    if (pass != (offered && engine)) ++f.changed;
    return pass;
}

/* the line test's detour (ANY THREAD; one compare more than the usual way while no sent reply list is in force) */
bool detour_lineTest(void* line, void* dlg, void* listener, char flag)
{
    if (dlg == g_tkForceDlg && dlg != 0 && TkForceHere(dlg)) return TkForcedLineTest(line, dlg, listener, flag);
    return LineTestAsked(line, dlg, listener, flag);
}
/* once, from InstallTalkStarters (g_base is set) - every build */
void LineTestInstall()
{
    const char* why = "no table row DialogLineTest";
    if (kLineTestRva != 0 && g_base != 0)
    {
        if (coop::AddHook((void*)(g_base + (uintptr_t)kLineTestRva), (void*)&detour_lineTest, (void**)&g_lineTestOrig) == coop::SUCCESS && g_lineTestOrig != 0)
        { g_lineTestHook = 1; why = "hooked"; }
        else why = "AddHook failed";
    }
    coop::DlgSaidHookState(g_lineTestHook, &TkPeerTarget);   /* no hook: none of dlgsaid.cpp's mark resets run (review fold 4) */
    char line[300];
    _snprintf_s(line, sizeof(line), _TRUNCATE, "[TALK] design B: line test 0x%llX hook %s (%s) - limited dialogue lines are offered by the world's said table%s",
                kLineTestRva, g_lineTestHook == 1 ? "ON" : "OFF", why, g_lineTestHook == 1 ? "" : " - OFF: each game's own said marks decide, untouched, as in single player");
    if (g_lineTestHook == 1) DebugLog(line); else ErrorLog(line);
}

#ifdef SW_DEV_BUILD
// PROBE-START: P214
/* PROBE P214 (T-980) - the caged slave's road to joining a player: every dialogue event and conversation start on a character this
   probe watches, the line the engine picked with its actions, and every line carrying act 18 (join the squad) run off the main thread.
   Watched (P214Tick refreshes the list every second from spawn.cpp P214WatchList): watch=1 a prisoner a `locktest pick|release`
   order was given on this launch; watch=2 a replicated character seen in shackles or a cage this launch (spawn.cpp's restraint
   records). Event 0xD (the unlock event the pick task 0x359100 and the release task 0x357040 send) is traced on anyone (watch=0).
   The 'slave escaped' event's number was not found in the decompiles or the game-data notes, so EVERY event on a watch=1 character
   is printed: the escape's end event is among them.
   LOG ONLY: nothing is called or written; the engine's calls run exactly as before. Any thread: plain values into a fixed ring (no
   lock, no allocation, no log; the thread's last error kept); the main thread prints them in TalkOrderDrain, in the order they came.
     [PROBE] SPEECHEVENT EVENT ev=0x<n> speaker uid=<u> target uid=<t> own=<0|1> watch=<0|1|2> thread=main|off (PROBE SPEECHEVENT)
          sendEvent 0x683F00 with event 0xD or on a watch=1 character (noted before the engine's call); for a watch=2 character
          only when the event reaches a conversation start, printed just before that start's PICK line
     [PROBE] SPEECHEVENT PICK ev=0x<n>|direct sid=<line string id|-> acts=<type:value,..|none|?> started=<0|1> player=<0|1>
          speaker uid=<u> target uid=<t> watch=<0|1|2> thread=main|off (PROBE SPEECHEVENT)
          each conversation start (startConversation / startPlayerConversation, after the engine's call) on a watched character or
          with event 0xD; a watch=2 start with no line that did not start (the common sight-event miss) is left out
     [PROBE] SPEECHEVENT ACT18 OFF-MAIN sid=<line string id> acts=<type:value,..> speaker uid=<u> (PROBE SPEECHEVENT)
          each line carrying act 18 (DA_JOIN_SQUAD_FAST) that runs off the main thread, where the hire check is skipped
     [PROBEREPORT] REPORT probeSpeechEvent[events,starts,act18Off,watched,prints,capped,ringLost,blocked] (PROBE SPEECHEVENT)   every 30 s once one was noted
   own = the speaker is a character this game runs. kP214PrintCap lines a launch (EVENT, PICK and ACT18 together). */
const int  kP214Ring = 128;          /* a power of two */
const int  kP214Watch = 64;
const int  kP214SidCap = 95;
const int  kP214Acts = 12;
const long kP214PrintCap = 200;
const int  kP214EvUnlock = 0xD;
const int  kP214ActJoin = 18;        /* DA_JOIN_SQUAD_FAST */
const int  kP214KindEvent = 0, kP214KindStart = 1, kP214KindAct18 = 2;
struct P214Work
{
    int kind, ev, tier, started, player, off, sidLen, nActs;
    void* spk; void* tgt; LONG seq;
    char sid[kP214SidCap + 1];
    int types[kP214Acts], values[kP214Acts];
};
struct P214Slot { volatile LONG state; P214Work w; };   /* state: 0 free, 1 a writer fills it, 2 ready for the main thread */
P214Slot g_p214Ring[kP214Ring];
volatile LONG g_p214Next = 0;
void* volatile g_p214Watch[kP214Watch];          /* MAIN THREAD writes (P214Tick), any thread compares */
volatile LONG g_p214WatchTier[kP214Watch];
volatile LONG g_p214WatchN = 0;
volatile LONG64 g_p214Events = 0, g_p214Starts = 0, g_p214Act18 = 0, g_p214RingLost = 0;
long g_p214Prints = 0;                            /* MAIN THREAD */
long long g_p214Capped = 0, g_p214Blocked = 0;    /* MAIN THREAD */
DWORD g_p214WatchAt = 0, g_p214ReportAt = 0;

/* ANY THREAD: the character's watch tier (1 freed by the lever, 2 restrained), 0 not watched - pointer compares only */
int P214Tier(const void* c)
{
    if (c == 0) return 0;
    const LONG n = g_p214WatchN;
    int t = 0;
    for (LONG k = 0; k < n && k < kP214Watch; ++k)
        if (g_p214Watch[k] == c) { const int x = (int)g_p214WatchTier[k]; if (t == 0 || x < t) t = x; }
    return t;
}
int P214Best(int a, int b) { return (a == 0) ? b : ((b == 0 || a < b) ? a : b); }
/* ANY THREAD: one record into the ring (up to 8 slots tried), else counted lost */
void P214Push(const P214Work* w)
{
    for (int tries = 0; tries < 8; ++tries)
    {
        const LONG i = ::InterlockedIncrement(&g_p214Next);
        P214Slot& x = g_p214Ring[i & (kP214Ring - 1)];
        if (::InterlockedCompareExchange(&x.state, 1, 0) != 0) continue;
        x.w = *w;
        x.w.seq = i;
        ::InterlockedExchange(&x.state, 2);
        return;
    }
    ::InterlockedIncrement64(&g_p214RingLost);
}
/* ANY THREAD: the line's string id and actions ('-' / 0 actions: no line; nActs -1 unreadable). No C++ object. */
void P214ReadLine(void* line, P214Work* w)
{
    w->nActs = 0;
    std::strcpy(w->sid, "-");
    if (line == 0) return;
    w->sidLen = TkLineSidPod(line, w->sid, kP214SidCap);
    if (w->sidLen > 0) w->sid[w->sidLen] = 0; else std::strcpy(w->sid, "?");
    int items = 0;
    w->nActs = TkLineActsPod(line, w->types, w->values, kP214Acts, &items);
}
/* ANY THREAD (hot: every sendEvent), from detour_sendEvent before the engine's call */
void P214NoteEvent(void* dlg, void* who, int what)
{
    if (dlg == 0 || (what != kP214EvUnlock && g_p214WatchN == 0)) return;
    const DWORD le = ::GetLastError();
    void* const spk = SayReadPtr(dlg, kDlgMe);
    const int ts = P214Tier(spk), tw = P214Tier(who);
    if (what == kP214EvUnlock || ts == 1 || tw == 1)
    {
        P214Work w;
        std::memset(&w, 0, sizeof(w));
        w.kind = kP214KindEvent; w.ev = what; w.spk = spk; w.tgt = who; w.tier = P214Best(ts, tw);
        w.off = (SayOnMainThread() == 0) ? 1 : 0;
        ::InterlockedIncrement64(&g_p214Events);
        P214Push(&w);
    }
    ::SetLastError(le);
}
/* ANY THREAD, from TalkNote (off 0) / TalkOffNote (off 1) after the engine's start ran: ev -1 = a direct start */
void P214NoteStart(int player, void* dlg, void* who, void* line, int ev, unsigned long long ret, int off)
{
    if (dlg == 0 || (ev != kP214EvUnlock && g_p214WatchN == 0)) return;
    const DWORD le = ::GetLastError();
    void* const spk = SayReadPtr(dlg, kDlgMe);
    const int tier = P214Best(P214Tier(spk), P214Tier(who));
    const int started = (ret & 0xFF) != 0 ? 1 : 0;
    if ((ev == kP214EvUnlock || tier != 0) && !(tier == 2 && ev != kP214EvUnlock && line == 0 && started == 0))
    {
        P214Work w;
        std::memset(&w, 0, sizeof(w));
        w.kind = kP214KindStart; w.ev = ev; w.tier = tier; w.started = started; w.player = player; w.off = off; w.spk = spk; w.tgt = who;
        P214ReadLine(line, &w);
        ::InterlockedIncrement64(&g_p214Starts);
        P214Push(&w);
    }
    ::SetLastError(le);
}
/* ANY THREAD, from TalkNoteOffMainActs (a line run off the main thread) with its read actions: a line carrying act 18 noted */
void P214NoteOffAct18(void* dlg, void* line, const int* types, int n)
{
    int has = 0;
    for (int i = 0; i < n; ++i) if (types[i] == kP214ActJoin) has = 1;
    if (has == 0) return;
    const DWORD le = ::GetLastError();
    P214Work w;
    std::memset(&w, 0, sizeof(w));
    w.kind = kP214KindAct18; w.ev = -1; w.off = 1; w.spk = (dlg != 0) ? SayReadPtr(dlg, kDlgMe) : 0;
    P214ReadLine(line, &w);
    ::InterlockedIncrement64(&g_p214Act18);
    P214Push(&w);
    ::SetLastError(le);
}
void P214FormatActs(const P214Work& w, char* out, size_t cap)
{
    if (w.nActs < 0) { strcpy_s(out, cap, "?"); return; }
    if (w.nActs == 0) { strcpy_s(out, cap, "none"); return; }
    size_t at = 0;
    out[0] = 0;
    for (int i = 0; i < w.nActs && i < kP214Acts && at < cap; ++i)
    {
        const int r = _snprintf_s(out + at, cap - at, _TRUNCATE, "%s%d:%d", i != 0 ? "," : "", w.types[i], w.values[i]);
        if (r < 0) return;
        at += (size_t)r;
    }
}
void P214Print(const char* line)
{
    const int sw_qd = QuietLogDecide(&s_rlP214Prints, "[SPEECHLINE] line", LogKindKey(line), 0);
    if (sw_qd == kLogGateDrop) { ++g_p214Capped; return; }
    ++g_p214Prints;
    RateLogOut(sw_qd, line);
}
/* MAIN THREAD, at the top of TalkOrderDrain: the watch list refreshed every second, the noted records printed in order, the REPORT
   every 30 s once one was noted */
void P214Tick()
{
    const DWORD now = ::GetTickCount();
    const bool blocked = EngineWritesBlocked();
    if (g_p214WatchAt == 0 || now - g_p214WatchAt >= 1000)
    {
        g_p214WatchAt = now;
        void* list[kP214Watch];
        int freed[kP214Watch];
        const int n = blocked ? 0 : coop::P214WatchList(list, freed, kP214Watch);
        if (n < (int)g_p214WatchN) ::InterlockedExchange(&g_p214WatchN, (LONG)n);
        for (int k = 0; k < n; ++k) { g_p214Watch[k] = list[k]; g_p214WatchTier[k] = freed[k] ? 1 : 2; }
        ::InterlockedExchange(&g_p214WatchN, (LONG)n);
    }
    static int idx[kP214Ring];
    int m = 0;
    for (int s = 0; s < kP214Ring; ++s) if (g_p214Ring[s].state == 2) idx[m++] = s;
    for (int a = 1; a < m; ++a)
    {
        const int v = idx[a];
        int c = a - 1;
        while (c >= 0 && g_p214Ring[idx[c]].w.seq - g_p214Ring[v].w.seq > 0) { idx[c + 1] = idx[c]; --c; }
        idx[c + 1] = v;
    }
    for (int k = 0; k < m; ++k)
    {
        P214Slot& x = g_p214Ring[idx[k]];
        const P214Work w = x.w;
        ::InterlockedExchange(&x.state, 0);
        if (blocked) { ++g_p214Blocked; continue; }   /* loading / tearing down: the uids are not looked up */
        const unsigned int su = (w.spk != 0) ? FindSpawnedUid(w.spk) : 0;
        const unsigned int tu = (w.tgt != 0) ? FindSpawnedUid(w.tgt) : 0;
        const int own = (su != 0 && net::IsUidMine(su)) ? 1 : 0;
        const char* const th = w.off ? "off" : "main";
        char evs[16], acts[200], b[600];
        if (w.ev < 0) strcpy_s(evs, sizeof(evs), "direct"); else _snprintf_s(evs, sizeof(evs), _TRUNCATE, "0x%X", (unsigned int)w.ev);
        if (w.kind == kP214KindEvent || (w.kind == kP214KindStart && w.tier == 2 && w.ev >= 0 && w.ev != kP214EvUnlock))
        {
            _snprintf_s(b, sizeof(b), _TRUNCATE, "[PROBE] SPEECHEVENT EVENT ev=%s speaker uid=%u target uid=%u own=%d watch=%d thread=%s (PROBE SPEECHEVENT)",
                        evs, su, tu, own, w.tier, th);
            P214Print(b);
        }
        if (w.kind == kP214KindEvent) continue;
        P214FormatActs(w, acts, sizeof(acts));
        if (w.kind == kP214KindStart)
            _snprintf_s(b, sizeof(b), _TRUNCATE, "[PROBE] SPEECHEVENT PICK ev=%s sid=%s acts=%s started=%d player=%d speaker uid=%u target uid=%u watch=%d thread=%s (PROBE SPEECHEVENT)",
                        evs, w.sid, acts, w.started, w.player, su, tu, w.tier, th);
        else
            _snprintf_s(b, sizeof(b), _TRUNCATE, "[PROBE] SPEECHEVENT ACT18 OFF-MAIN sid=%s acts=%s speaker uid=%u (PROBE SPEECHEVENT)", w.sid, acts, su);
        P214Print(b);
    }
    if (g_p214Events + g_p214Starts + g_p214Act18 == 0) return;
    if (g_p214ReportAt == 0) { g_p214ReportAt = now; return; }
    if (now - g_p214ReportAt < 30000) return;
    g_p214ReportAt = now;
    char rep[400];
    _snprintf_s(rep, sizeof(rep), _TRUNCATE,
                "[PROBEREPORT] REPORT probeSpeechEvent[events,starts,act18Off,watched,prints,capped,ringLost,blocked]=%lld,%lld,%lld,%ld,%ld,%lld,%lld,%lld (PROBE SPEECHEVENT)",
                (long long)g_p214Events, (long long)g_p214Starts, (long long)g_p214Act18, (long)g_p214WatchN, g_p214Prints, g_p214Capped,
                (long long)g_p214RingLost, g_p214Blocked);
    DebugLog(rep);
}
// PROBE-END: P214
#endif

/* T-1145 (any thread): the listing detour - marks this thread as listing dlg's player replies for the call's length (nested: the outer
   one comes back); a follow-up line's sent reply list starts afresh (TkForceListStart). No C++ object. */
void detour_s6ListReplies(void* dlg)
{
    const DWORD slot = g_s6ListTls;
    if (slot == TLS_OUT_OF_INDEXES) { orig_s6ListReplies(dlg); return; }
    if (dlg == g_tkForceDlg && dlg != 0) TkForceListStart();
    void* const prev = ::TlsGetValue(slot);
    ::TlsSetValue(slot, dlg);
    __try { orig_s6ListReplies(dlg); }
    __finally { ::TlsSetValue(slot, prev); }   /* T-1145 fold 1: every exit, an engine exception too - the guard's later line choice never sees a stale mark */
}

/* T-1145 (any thread): DC_CAN_AFFORD_BOUNTY 0x42 asked by an NPC this game drives about the other player's character (the target the
   engine reads, param 5): cooptalk::TalkBountyCond with that player's purse (TkPurseFind) and the bounty this game's copy of its list
   holds for the speaker's faction - read by the engine's own bounty-amount condition 0x2F (compare 1, TalkBountyFitsAsk), the same
   reads 0x42 makes. B's refusal of an ACT whose TAKE_MONEY is over its purse (kTalkActNoMoney) stays the backstop. Guarded reads,
   the uid index, the interlocked purse table, Interlocked counters. */
bool TkS6BountyCond(void* dlg, int val, void* target, void* convTarget, bool engine)
{
    if (!TkPeerTarget(target)) return engine;
    const int own = TkS6NpcOurs(dlg);
    if (own != 1) { ::InterlockedIncrement64(own < 0 ? &g_s6NoUid : &g_s6BountyNotOurs); return engine; }
    const unsigned int uid = FindSpawnedUid(target);
    int purse = -1;
    if (!TkPurseFind(uid, &purse)) purse = -1;
    bool fits = false;
    if (purse >= 0)
    {
        const int ask = cooptalk::TalkBountyFitsAsk(purse);
        fits = ask == 0 ? true : orig_s6CheckCond(dlg, kS6DcBountyAmount, 1, ask, target, convTarget);
    }
    const bool listing = g_s6ListTls != TLS_OUT_OF_INDEXES && dlg != 0 && ::TlsGetValue(g_s6ListTls) == dlg;
    const bool ans = cooptalk::TalkBountyCond(val, purse, fits, listing, engine);
    ::InterlockedIncrement64(purse >= 0 ? &g_s6BountyAnswered : (listing ? &g_s6BountyUnion : &g_s6BountyLine));
    if (ans != engine)
    {   /* the first 20, then every 100th; DebugLog takes the log's own lock, so a line from any thread is safe */
        const LONG64 n = ::InterlockedIncrement64(&g_s6BountyDiffers);
        if (n <= 20 || n % 100 == 0)
        {
            char b[300];
            std::sprintf(b, "[TALK] bounty check (condition 66) uid=%u val=%d purse=%d bountyFits=%d listing=%d engine=%d answered=%d (%s)", uid, val,
                         purse, fits ? 1 : 0, listing ? 1 : 0, engine ? 1 : 0, ans ? 1 : 0,
                         purse >= 0 ? "the talker's purse against this game's copy of its bounty" : "no purse yet: both replies listed, the talker's own list picks");
            DebugLog(b);
        }
    }
    return ans;
}

/* The engine's average fighting skill of a character's stats object (1.0.65 0x884180: float f(const CharStats*); condition 0x4D asks it of
   the character's +0x450) */
unsigned long long kTkFightSkillRva = 0; static coop::AddrReg kTkFightSkillRva_reg("CharStatsFightSkillAverage", &kTkFightSkillRva);
const size_t kTkChrStats = 0x450, kTkChrState = 0x1A0, kTkStateType = 0xDC;   /* Character: its stats, its state record and there the NPC type (675ec0:826-834) */
const size_t kTkStateTown = 0x88, kTkTownKind = 0xD8, kTkFacPlayer = 0x250;   /* the state record (vt+0x70) -> the character's town; Town: its kind; Faction: its player */

/* the town conditions 0x1F / 0x4B (whereabouts 0: the asked character's town, vt+0x70 -> +0x88) and 0x49 (1: the speaker's, vt+0x78 then
   vt+0x268, its owner through the place itself) read, by the engine's own calls. 1 a town (*town, *fac its owner's faction, *kind,
   *engineSays the faction is this game's player's), 0 none, -1 a fault. ANY THREAD: the engine makes the same calls in the same
   check. No C++ object. */
int TkCondTownPod(void* ch, int here, void** town, void** fac, int* kind, int* engineSays)
{
    typedef void* (*TkGetFn)(void* self);
    *town = 0; *fac = 0; *kind = 0; *engineSays = 0;
    if (ch == 0) return 0;
    __try
    {
        void* place = 0;
        if (here)
        {
            place = ((TkGetFn)((*(void***)ch)[0x78 / 8]))(ch);
            if (place == 0) return 0;
            *town = ((TkGetFn)((*(void***)place)[0x268 / 8]))(place);
        }
        else
        {
            const char* const st = (const char*)((TkGetFn)((*(void***)ch)[0x70 / 8]))(ch);
            place = *(void* const*)(st + kTkStateTown);
            *town = place;
        }
        if (*town == 0) return 0;
        *fac = ((TkGetFn)((*(void***)place)[0x58 / 8]))(place);
        if (*fac == 0) return -1;
        *kind = *(const int*)((const char*)*town + kTkTownKind);
        *engineSays = *(void* const*)((const char*)*fac + kTkFacPlayer) != 0 ? 1 : 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* the asked character's average fighting skill and NPC type, as condition 0x4D reads them. 1 both, 0 not (no row, or a fault). ANY THREAD. */
int TkRecruitFactsPod(void* ch, float* skill, int* type)
{
    typedef float (*TkSkillFn)(void* stats);
    *skill = 0.0f; *type = 0;
    if (ch == 0 || kTkFightSkillRva == 0) return 0;
    __try
    {
        void* const stats = *(void* const*)((const char*)ch + kTkChrStats);
        const char* const st = *(const char* const*)((const char*)ch + kTkChrState);
        if (stats == 0 || st == 0) return 0;
        *type = *(const int*)(st + kTkStateType);
        *skill = ((TkSkillFn)coop::AddrAbs(kTkFightSkillRva))(stats);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

volatile LONG64 g_tkTownAsked = 0, g_tkTownUnread = 0, g_tkTownDiffers[5] = { 0, 0, 0, 0, 0 };   /* by cooptalk::TalkTownCondIndex */

/* The conditions about the player's outposts and room (common/talktown.h), answered for the player the line is about: another player when the
   conversation is with their character (LineTestTalker), this game's own when they talk or listen, nobody in a talk between NPCs. A
   teammate's outpost counts as the talker's own. Anything that does not read = the engine's answer. ANY THREAD: guarded reads, pointer
   compares, the outposts' table behind its own lock, the talker block. No C++ object. */
bool TkTownCond(int ix, void* dlg, int cond, int cmp, int val, void* target, void* convTarget, bool engine)
{
    const int me = MySlotForWire();
    if (me < 0 || dlg == 0 || !StandInAnyAnyThread()) return engine;
    ::InterlockedIncrement64(&g_tkTownAsked);
    void* const speaker = SayReadPtr(dlg, kDlgMe);
    void* const peer = LineTestTalker(dlg, convTarget);
    const int talker = cooptalk::TalkTownTalker(peer != 0 ? 1 : 0, peer != 0 ? PolicyOtherPlayerSlot(TkFacOfPod(peer)) : -1,
                                                IsPlayerFaction((::Faction*)TkFacOfPod(speaker)) ? 1 : 0,
                                                IsPlayerFaction((::Faction*)TkFacOfPod(convTarget)) ? 1 : 0, me);
    if (talker == cooptalk::kTalkerUnread) { ::InterlockedIncrement64(&g_tkTownUnread); return engine; }
    bool ans = engine;
    int owner = -1, level = -1, room = cooptalk::kTalkerAbsent;
    if (cond == cooptalk::kCondRecruitable)
    {
        if (peer == 0) return engine;   /* this game's own player: the engine reads their room itself */
        float skill = 0.0f;
        int type = 0;
        void* fac = 0;
        if (!TkTalkerFind(FindSpawnedUid(peer), cooptalk::kTalkerRoom, &room, &fac)) room = cooptalk::kTalkerAbsent;
        const int facts = TkRecruitFactsPod(target, &skill, &type);
        if (!facts) ::InterlockedIncrement64(&g_tkTownUnread);
        const bool listing = g_s6ListTls != TLS_OUT_OF_INDEXES && ::TlsGetValue(g_s6ListTls) == dlg;   /* this thread lists the player's replies for this talk */
        ans = cooptalk::TalkRecruitCond(0 < val, facts, skill, type, room, listing, engine);
    }
    else if (cond == cooptalk::kCondBestTownLevel)
    {
        if (talker == cooptalk::kTalkerNobody) return engine;
        level = BuildBestOutpostLevel(talker);
        const int own = (talker == me || TeamSameAnyThread(talker, me)) ? 1 : 0;
        const bool below = (own && cmp != 1 && cmp != 2) ? orig_s6CheckCond(dlg, cond, 1, val, target, convTarget) : false;
        ans = cooptalk::TalkBestLevelCond(cmp, val, level, own, engine, below);
    }
    else
    {
        const int here = cond == cooptalk::kCondTownLevelHere ? 1 : 0;
        void* town = 0;
        void* fac = 0;
        int kind = 0, engineSays = 0;
        const int rd = TkCondTownPod(here ? speaker : target, here, &town, &fac, &kind, &engineSays);
        if (rd < 0) ::InterlockedIncrement64(&g_tkTownUnread);
        if (rd <= 0) return engine;
        owner = engineSays ? me : PolicyOtherPlayerSlot(fac);
        const int players = cooptalk::TalkTownIsPlayers(talker, owner, &TeamSameAnyThread);
        if (here)
        {
            if (players && !engineSays) level = BuildOutpostLevelOf(town, owner);
            ans = cooptalk::TalkTownLevelCond(cmp, val, engineSays, players, level, engine);
        }
        else ans = cooptalk::TalkTownKindCond(cond, 0 < val, engineSays, players, kind, engine);
    }
    if (ans != engine)
    {   /* the first 20, then every 100th, per condition; DebugLog takes the log's own lock, so a line from any thread is safe */
        const LONG64 n = ::InterlockedIncrement64(&g_tkTownDiffers[ix]);
        if (n <= 20 || n % 100 == 0)
        {
            char b[320];
            std::sprintf(b, "[TALK] outpost check (condition %d) npc uid=%u talker slot=%d cmp=%d val=%d townOwner=%d level=%d room=%d engine=%d answered=%d"
                         " (the talker's own outposts and room; -1 = none or not known)", cond, FindSpawnedUid(speaker), talker, cmp, val, owner, level,
                         room == cooptalk::kTalkerAbsent ? -1 : room, engine ? 1 : 0, ans ? 1 : 0);
            DebugLog(b);
        }
    }
    return ans;
}

/* P26s6 S6-1 (any thread, hot): the original runs with the engine's arguments, except inside the T-980 re-pick on this thread, where
   the stand-in listener is replaced by the character actually talking; two conditions asked by an NPC this game drives toward the
   other player's character are answered for that player: DC_IS_PLAYER (as for a player) and the money condition (by that player's
   saved purse, TkS6MoneyCond). */
bool detour_s6CheckCond(void* dlg, int cond, int cmp, int val, void* target, void* convTarget)
{
    if (g_tcSubTid != 0 && g_tcSubTid == ::GetCurrentThreadId())
    {
        void* const standIn = g_tcSubStandIn;
        void* const talker = g_tcSubTalker;
        void* const asked = cooptalk::TalkCagedCondTarget(standIn, talker, target);
        if (asked != target) { target = asked; ::InterlockedIncrement64(&g_tcSubCondSwapped); }
        convTarget = cooptalk::TalkCagedCondTarget(standIn, talker, convTarget);
    }
    const bool r = orig_s6CheckCond(dlg, cond, cmp, val, target, convTarget);
    bool out = r;   /* one return, so the P213 note below sees the answer the line test gets */
    if (cond == kS6DcMoney && g_s6On) out = TkS6MoneyCond(dlg, cmp, val, target, convTarget, r);
    else if (cond == kS6DcCanAffordBounty && g_s6On) out = TkS6BountyCond(dlg, val, target, convTarget, r);   /* T-1145 */
    else if (cond == kS6DcIsPlayer && g_s6On && TkPeerTarget(target))
    {
        const int own = TkS6NpcOurs(dlg);   /* P26s6 fold 1: -1 no uid, counted apart */
        if (own != 1) ::InterlockedIncrement64(own < 0 ? &g_s6NoUid : &g_s6CondNotOurs);
        else
        {
            ::InterlockedIncrement64(&g_s6CondPeer);
            out = 0 < val;   /* the engine's answer for a player target: (isPlayer != 0) == (0 < val) (675ec0:66, :412) */
        }
    }
    else if (g_s6On)
    {   /* T-898: every other condition with a row - the other player's own value from the talker block */
        const int row = TkS6RowOf(cond);
        const int town = cooptalk::TalkTownCondIndex(cond);   /* the player's outposts and room */
        if (row >= 0) out = TkS6TalkerCond(row, dlg, cmp, val, target, convTarget, r);
        else if (town >= 0) out = TkTownCond(town, dlg, cond, cmp, val, target, convTarget, r);
    }
#ifdef SW_DEV_BUILD
// PROBE-START: P213
    P213NoteCond(cond, cmp, val, target, r, out);   /* the engine's answer and the one returned, onto the line this thread is testing in a traced talk order */
// PROBE-END: P213
#endif
    return out;
}

/* P26s6 S6-2 (any thread): T_TARGET_IF_PLAYER that found no player resolves to the other player's character when the conversation
   target (T_TARGET, the same hand +0x158) is that character and the NPC is this game's. */
void* detour_s6GetSpeaker(void* dlg, int who, void* line, char forWordswaps)
{
    void* const r = orig_s6GetSpeaker(dlg, who, line, forWordswaps);
    if (r != 0 || who != kS6TalkerTargetIfPlayer || !g_s6On || !StandInAnyAnyThread()) return r;   /* P26s6 fold 1: no stand-in, no retry */
    void* const t = orig_s6GetSpeaker(dlg, kS6TalkerTarget, line, 0);
    if (t == 0 || !TkPeerTarget(t)) return r;
    const int own = TkS6NpcOurs(dlg);
    if (own != 1) { ::InterlockedIncrement64(own < 0 ? &g_s6NoUid : &g_s6SpkNotOurs); return r; }
    /* P26s6 fold 1: the line is then said on THAT character's own Dialogue (triggerNextLine 0x683C90 -> sayLine on getSpeaker's
       +0x280) - never marked, so its _doActions would run here, unforwarded, against the copy. A line with anything to run is not
       given the copy: the engine gets 0, as before stage 6 (the spoken chain ends, 683c90). Word swaps are answered as before. */
    if (TkDialogueOf(t) == 0) { ::InterlockedIncrement64(&g_s6SpkNoDlg); return r; }
    if (!forWordswaps && TkS6LineHasActs(line)) { ::InterlockedIncrement64(&g_s6SpkActsRefused); return r; }
    ::InterlockedIncrement64(&g_s6SpkPeer);
    return t;
}

const char* TalkHookState(int s)
{
    return s == 1 ? "installed" : (s == -1 ? "FAILED" : (s == -2 ? "noAddress" : "notInstalled"));
}

void InstallTalkStarters()
{
    /* P26 stage 0 fold 1: the off-thread event slot, allocated before InstallSpeech hooks sendEvent */
    if (g_talkTls == TLS_OUT_OF_INDEXES) g_talkTls = ::TlsAlloc();
    if (g_p25GateTls == TLS_OUT_OF_INDEXES) g_p25GateTls = ::TlsAlloc();   /* P25: the scoped camera gate's per-thread context */
    if (g_s6ListTls == TLS_OUT_OF_INDEXES) g_s6ListTls = ::TlsAlloc();     /* T-1145: the reply listing's per-thread Dialogue */
    if (g_tkOrderTls == TLS_OUT_OF_INDEXES) g_tkOrderTls = ::TlsAlloc();   /* T-726: a talk order's per-thread outcome slot (none: orders are not recorded) */
    if (g_talkTls == TLS_OUT_OF_INDEXES)
        ErrorLog("[TALK] TlsAlloc failed - an off-thread startPlayerConversation logs ev=direct");
    if (kDialogueStartConvRva == 0) g_startConvHook = -2;
    else g_startConvHook = (coop::AddHook((void*)(g_base + kDialogueStartConvRva), (void*)&detour_startConv,
                                          (void**)&orig_startConv) == coop::SUCCESS) ? 1 : -1;
    if (kDialogueStartPlayerConvRva == 0) g_startPlayerConvHook = -2;
    else g_startPlayerConvHook = (coop::AddHook((void*)(g_base + kDialogueStartPlayerConvRva), (void*)&detour_startPlayerConv,
                                                (void**)&orig_startPlayerConv) == coop::SUCCESS) ? 1 : -1;
    char b[320];
    std::sprintf(b, "[TALK] hooks (log only - the original always runs): startConversation 0x683500=%s"
                 " startPlayerConversation 0x683890=%s", TalkHookState(g_startConvHook), TalkHookState(g_startPlayerConvHook));
    if (g_startConvHook == 1 && g_startPlayerConvHook == 1) DebugLog(std::string(b)); else ErrorLog(std::string(b));
    /* P26 stages 1-3 */
    if (kDialogueSetInDialogRva == 0) g_setInDialogHook = -2;
    else g_setInDialogHook = (coop::AddHook((void*)(g_base + kDialogueSetInDialogRva), (void*)&detour_setInDialog,
                                            (void**)&orig_setInDialog) == coop::SUCCESS) ? 1 : -1;
    if (kTkEndDialogueRva == 0) g_endDialogueHook = -2;
    else g_endDialogueHook = (coop::AddHook((void*)(g_base + kTkEndDialogueRva), (void*)&detour_endDialogue,
                                            (void**)&orig_endDialogue) == coop::SUCCESS) ? 1 : -1;
    if (kDialogueReplyClickedRva == 0) g_replyClickedHook = -2;
    else g_replyClickedHook = (coop::AddHook((void*)(g_base + kDialogueReplyClickedRva), (void*)&detour_replyClicked,
                                             (void**)&orig_replyClicked) == coop::SUCCESS) ? 1 : -1;
    TalkLogInstall();   /* T-978: the conversation window log (its next-line hook and install line) */
    /* P26s1 fold 1 H2 */
    if (kDlgSetConvReplyGuiRva == 0) g_convReplyGuiHook = -2;
    else g_convReplyGuiHook = (coop::AddHook((void*)(g_base + kDlgSetConvReplyGuiRva), (void*)&detour_setConvReplyGui,
                                             (void**)&orig_setConvReplyGui) == coop::SUCCESS) ? 1 : -1;
    if (kDlgSetResponsesGuiRva == 0) g_responsesGuiHook = -2;
    else g_responsesGuiHook = (coop::AddHook((void*)(g_base + kDlgSetResponsesGuiRva), (void*)&detour_setResponsesGui,
                                             (void**)&orig_setResponsesGui) == coop::SUCCESS) ? 1 : -1;
    if (kDlgClearResponsesGuiRva == 0) g_clearResponsesGuiHook = -2;   /* T-978 B1 */
    else g_clearResponsesGuiHook = (coop::AddHook((void*)(g_base + kDlgClearResponsesGuiRva), (void*)&detour_clearResponsesGui,
                                                  (void**)&orig_clearResponsesGui) == coop::SUCCESS) ? 1 : -1;
    if (kDlgWinStepRva == 0 || kInputLeftReleasedRva == 0) g_dlgWinStepHook = -2;   /* T-978 D: needs both rows */
    else g_dlgWinStepHook = (coop::AddHook((void*)(g_base + kDlgWinStepRva), (void*)&detour_dlgWinStep,
                                           (void**)&orig_dlgWinStep) == coop::SUCCESS) ? 1 : -1;
    g_tkOn = (g_startPlayerConvHook == 1 && g_setInDialogHook == 1 && g_endDialogueHook == 1
              && g_convReplyGuiHook == 1 && g_responsesGuiHook == 1) ? 1 : 0;
    {
        const std::string f1 = std::string("[TALK] hooks: setConversationReplyGUI 0x6736E0=") + TalkHookState(g_convReplyGuiHook)
            + " setResponesGUI 0x6735E0=" + TalkHookState(g_responsesGuiHook) + " dialogue window 0x2132770="
            + (kDialogueWindowRva != 0 ? "row" : "noAddress") + " (forwarding needs both hooks; a PROMPT is shown only with the window row"
            + " and hire.cpp's _doActions hook)";
        if (g_convReplyGuiHook == 1 && g_responsesGuiHook == 1 && kDialogueWindowRva != 0) DebugLog(f1); else ErrorLog(f1);
    }
    std::sprintf(b, "[TALK] hooks: setInDialog 0x673C10=%s endDialogue 0x673DA0=%s replyClicked 0x683360=%s"
                 " getData 0x6AE090=%s - forwarding %s", TalkHookState(g_setInDialogHook), TalkHookState(g_endDialogueHook),
                 TalkHookState(g_replyClickedHook), kDialogDataGetDataRva != 0 ? "row" : "noAddress",
                 g_tkOn ? "ON" : "OFF (an NPC's conversation with the other player's character opens THIS game's window, as before)");
    if (g_tkOn && g_replyClickedHook == 1 && kDialogDataGetDataRva != 0) DebugLog(std::string(b)); else ErrorLog(std::string(b));
    {   /* P26 stage 4 */
        const std::string s4 = std::string("[TALK] A applies an ANSWER through replyClicked 0x683360 (") + TalkHookState(g_replyClickedHook)
            + "), next-line PROMPTs, no answer deadline (a held end waits 30 s for its ACT_RESULT); B shows a next line through sayLine 0x682F10 (" + (kDialogueSayLineRva != 0 ? "row" : "noAddress")
            + "); target-side actions (money 8/9/10, knockout 57, hire 3/18) of a forwarded conversation are sent to the other game to run (ACT)";
        if (g_replyClickedHook == 1 && kDialogueSayLineRva != 0) DebugLog(s4); else ErrorLog(s4);
    }
    /* P26s6: S6-1 / S6-2 hooks; S6-3 rides hire.cpp's _doActions hook */
    if (kS6CheckCondRva == 0) g_s6CondHook = -2;
    else g_s6CondHook = (coop::AddHook((void*)(g_base + kS6CheckCondRva), (void*)&detour_s6CheckCond,
                                       (void**)&orig_s6CheckCond) == coop::SUCCESS) ? 1 : -1;
    if (kS6GetSpeakerRva == 0) g_s6SpkHook = -2;
    else g_s6SpkHook = (coop::AddHook((void*)(g_base + kS6GetSpeakerRva), (void*)&detour_s6GetSpeaker,
                                      (void**)&orig_s6GetSpeaker) == coop::SUCCESS) ? 1 : -1;
    g_s6On = (g_tkOn && g_s6CondHook == 1 && g_s6SpkHook == 1) ? 1 : 0;
    /* T-1145: the reply-listing hook - only marks the listing thread (detour_s6ListReplies); without it 0x42 with no purse keeps the engine's answer */
    if (kS6ListRepliesRva == 0) g_s6ListHook = -2;
    else if (g_s6ListTls == TLS_OUT_OF_INDEXES) g_s6ListHook = -1;
    else g_s6ListHook = (coop::AddHook((void*)(g_base + kS6ListRepliesRva), (void*)&detour_s6ListReplies,
                                       (void**)&orig_s6ListReplies) == coop::SUCCESS) ? 1 : -1;
    {
        const std::string sb = std::string("[TALK] bounty condition 0x42 toward the other player's character: listPlayerReplies 0x67F6A0=")
            + TalkHookState(g_s6ListHook) + " - with its purse known, its purse against this game's copy of its bounty; with none yet,"
            + " both pay replies are listed and its own list picks: " + (g_s6On ? "ON" : "OFF");
        if (g_s6On && g_s6ListHook == 1) DebugLog(sb); else ErrorLog(sb);
    }
    LineTestInstall();   /* T-1516 design B: the line test's hook, every build (before P213, which reads through it) */
#ifdef SW_DEV_BUILD
// PROBE-START: P213
    P213Install();   /* the line test's log-only hook; needs the condition hook above */
// PROBE-END: P213
#endif
    {
        const int rows = (kS6SquadLeaderRva != 0 && kS6GetPlatoonRva != 0 && kS6AddOrderRva != 0 && kS6AddOrderArgRva != 0) ? 1 : 0;
        const std::string s6 = std::string("[TALK] P26s6 hooks: _checkCondition 0x675EC0=") + TalkHookState(g_s6CondHook)
            + " getSpeaker 0x672160=" + TalkHookState(g_s6SpkHook) + " TALK_TO_LEADER order rows=" + (rows ? "row" : "noAddress")
            + " - the other player's character counts as a player for DC_IS_PLAYER / T_TARGET_IF_PLAYER / TALK_TO_LEADER toward this"
            + " game's NPCs: " + (g_s6On ? "ON" : "OFF");
        if (g_s6On && rows) DebugLog(s6); else ErrorLog(s6);
    }
    /* P25: the view-point hook (A's camera gate bypass for a REQUEST's own start) */
    if (kP25ViewPointRva == 0) g_p25ViewHook = -2;
    else g_p25ViewHook = (coop::AddHook((void*)(g_base + kP25ViewPointRva), (void*)&detour_p25ViewPoint,
                                        (void**)&orig_p25ViewPoint) == coop::SUCCESS) ? 1 : -1;
    g_p25On = g_tkOn;
    {
        const int rows = (kP25ViewRetRva != 0 && kP25GateDistRva != 0 && kP25PlayerIfaceRva != 0 && kP25TradeInstRva != 0
                          && kP25TradeOpenRva != 0 && kP25CharEditorRva != 0) ? 1 : 0;
        const std::string p25 = std::string("[TALK] view point 0x7F1DC0=") + TalkHookState(g_p25ViewHook) + " rows="
            + (rows ? "row" : "noAddress") + " - a click on an NPC the other game owns becomes a REQUEST and runs on that game;"
            + " a REQUEST for this game's NPC starts it here; the camera gate of a marked start (this game's NPC toward the other"
            + " player's character: walk-over arrivals and requests) is answered as the NPC: "
            + (g_p25On ? "ON" : "OFF (the road is off)");
        if (g_p25On && g_p25ViewHook == 1 && rows) DebugLog(p25); else ErrorLog(p25);
    }
}

/* T-804: THE DIALOGUE WINDOW'S PORTRAIT REFRESH, KEPT ON THE MAIN THREAD (the rule: src/common/portraitdefer.h). The engine's
   refresh renders a portrait with Ogre at once; reached from the AI thread (sendEvent -> _chooseDialog while the conversation
   window does not pause the game) that render runs beside the main thread's frame render and Direct3D 11 crashes. The detour
   lets it run only on the main thread while the AI worker is idle; otherwise it keeps the latest request per slot in g_prHeld
   (the character as its handle, not its pointer) and PortraitDrain replays it at the K2 safe point. A refresh run at once
   empties its slot's held entry, so an older held request never paints over it. */
typedef void (*DlgWinPortraitFn)(void* win, void* who, char slot);
DlgWinPortraitFn orig_dlgWinPortrait = 0;
int g_prHook = 0;                      /* 1 installed, -1 AddHook FAILED, -2 no table address */
cooppd::HeldTable g_prHeld;            /* under g_prLock; static storage, so every entry starts unused */
volatile LONG g_prLock = 0;            /* a short spin lock: the detour (any thread) and PortraitDrain (main thread) */
volatile LONG64 g_prCalledNow = 0;     /* the engine's refresh run at once: main thread, AI worker idle */
volatile LONG64 g_prHeldOff = 0;       /* held: called off the main thread */
volatile LONG64 g_prHeldBusy = 0;      /* held: called on the main thread while the AI worker ran */
volatile LONG64 g_prReplaced = 0;      /* a held refresh replaced by a newer one for its slot before the safe point */
volatile LONG64 g_prNoHandle = 0;      /* a refresh to hold whose character's handle did not read: dropped where it was */
volatile LONG64 g_prSuperseded = 0;    /* a held refresh emptied by a newer refresh for its slot run at once */
long long g_prApplied = 0, g_prDropWindow = 0, g_prDropChar = 0, g_prDropHidden = 0, g_prFaulted = 0;   /* MAIN THREAD: the replays */
long long g_prLogged = 0;

void PrLock() { while (::InterlockedCompareExchange(&g_prLock, 1, 0) != 0) YieldProcessor(); }
void PrUnlock() { ::InterlockedExchange(&g_prLock, 0); }

const size_t kWinRootWidget = 0x38;    /* DialogueWindow's root widget: its visible test (1.0.65 0x721390) is that widget's getVisible */

/* MAIN THREAD. The dialogue window's own visible test - what the engine's callers of the refresh (0x6709A0 slot 0, 0x670EA0
   slot 1) ask through 0x6E1EC0 on the ForgottenGUI (its window pointer set, then this) before they refresh. 1 visible,
   0 hidden, -1 unreadable. No C++ object. */
int DlgWinShownPod(void* win)
{
    if (win == 0) return -1;
    __try
    {
        MyGUI::Widget* const root = *(MyGUI::Widget* const*)((const char*)win + kWinRootWidget);
        if (root == 0) return -1;
        return root->getVisible() ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* ANY THREAD. Off the call-now road: guarded reads, Interlocked counters, the spin lock, no allocation, no log; the thread's
   last error kept. */
void detour_dlgWinPortrait(void* win, void* who, char slot)
{
    const int onMain = SayOnMainThread();
    if (cooppd::CallNow(onMain, onMain ? coop::AiWorkerBusyNow() : -1))
    {
        if (OwSkipPortraitOn(TkWindowDlg(), who)) { ::InterlockedIncrement64(&g_owSkipPortrait); return; }   /* T-978 B1: another conversation's portrait */
        ::InterlockedIncrement64(&g_prCalledNow);
        PrLock();
        const int superseded = cooppd::Drop(&g_prHeld, (int)(unsigned char)slot);   /* the older held request must not repaint it */
        PrUnlock();
        if (superseded) ::InterlockedIncrement64(&g_prSuperseded);
        orig_dlgWinPortrait(win, who, slot);
        return;
    }
    const DWORD le = ::GetLastError();
    cooppd::Held h;
    h.used = 1;
    h.slot = (int)(unsigned char)slot;
    h.why = onMain ? cooppd::kWhyWorkerBusy : cooppd::kWhyOffThread;
    h.hadWho = (who != 0) ? 1 : 0;
    for (int i = 0; i < 5; ++i) h.hand[i] = 0;
    if (who != 0)
    {
        unsigned int w7[7];   /* the character's own hand (+0x58): vtable, then type, container, containerStamp, index, serial */
        if (CrimeReadHandFields((::Character*)who, w7) == 0 || (w7[5] == 0 && w7[6] == 0))
        {
            ::InterlockedIncrement64(&g_prNoHandle);
            PrLock(); cooppd::Drop(&g_prHeld, h.slot); PrUnlock();   /* a newer request came for this slot: an older held one must not repaint over it */
            ::SetLastError(le);
            return;
        }
        for (int i = 0; i < 5; ++i) h.hand[i] = w7[2 + i];
    }
    void* const shown = TkWindowDlg();
    h.dlgAtHold = (shown == (void*)1) ? 0 : shown;
    ::InterlockedIncrement64(onMain ? &g_prHeldBusy : &g_prHeldOff);
    PrLock();
    const int replaced = cooppd::Put(&g_prHeld, h);
    PrUnlock();
    if (replaced) ::InterlockedIncrement64(&g_prReplaced);
    ::SetLastError(le);
}

/* MAIN THREAD (InstallSpeech). Needs the window global too: the replay passes the window as it is at the safe point. */
void InstallPortraitHold()
{
    if (kDlgWinPortraitRva == 0 || kDialogueWindowRva == 0 || g_base == 0)
    {
        g_prHook = -2;
        ErrorLog("[TALK] the address table has no DialogueWindowRefreshPortrait or DialogueWindowGlobal row - the dialogue window's"
                 " portrait refresh is NOT held off the AI thread (an unpaused conversation can crash the renderer as before)");
        return;
    }
    if (coop::AddHook((void*)(g_base + kDlgWinPortraitRva), (void*)&detour_dlgWinPortrait, (void**)&orig_dlgWinPortrait) != coop::SUCCESS)
    {
        orig_dlgWinPortrait = 0;
        g_prHook = -1;
        char e[200];
        std::sprintf(e, "[TALK] AddHook DialogueWindow portrait refresh 0x%llX FAILED - the refresh is NOT held off the AI thread",
                     kDlgWinPortraitRva);
        ErrorLog(std::string(e));
        return;
    }
    g_prHook = 1;
    char b[300];
    std::sprintf(b, "[TALK] hook installed: DialogueWindow portrait refresh 0x%llX (runs only on the main thread while the AI worker"
                 " is idle; any other call is held per slot and replayed at the safe point)", kDlgWinPortraitRva);
    DebugLog(std::string(b));
}

std::string PortraitCountsString()
{
    char b[400];
    std::sprintf(b, " portrait[calledNow,heldOffThread,heldWorkerBusy,replaced,superseded,noHandle,applied,droppedWindow,droppedHidden,"
                 "droppedChar,faulted]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld portraitHook=%s",
                 (long long)g_prCalledNow, (long long)g_prHeldOff, (long long)g_prHeldBusy, (long long)g_prReplaced,
                 (long long)g_prSuperseded, (long long)g_prNoHandle, g_prApplied, g_prDropWindow, g_prDropHidden, g_prDropChar,
                 g_prFaulted, TalkHookState(g_prHook));
    return std::string(b);
}

}   /* anonymous namespace */

void InstallSpeech()
{
    g_base = (uintptr_t)::GetModuleHandleA(0);
    InstallTalkStarters();   /* P26 stage 0: log-only starters, independent of the say / sendEvent hooks below */
    TalkCursorInstall();     /* T-737: after InstallTalkStarters, which decides whether the P25 road is on */
    InstallPortraitHold();   /* T-804: independent of every other hook here */
    if (kDialogueSayRva == 0)
    {
        ErrorLog("[SAY] the address table gave Dialogue::say no address - NPC speech bubbles are NOT carried between"
                 " the games, and a copy keeps saying its own lines");
        return;
    }
    coop::HookStatus h = coop::AddHook((void*)(g_base + kDialogueSayRva), (void*)&detour_say, (void**)&orig_say);
    if (h != coop::SUCCESS)
    {
        orig_say = 0;
        g_sayHook = -1;
        ErrorLog("[SAY] AddHook Dialogue::say 0x67F2F0 FAILED - NPC speech bubbles are NOT sent from the game driving"
                 " a character, and a copy keeps saying its own lines");
        return;
    }
    g_sayHook = 1;
    DebugLog("[SAY] hook installed: Dialogue::say 0x67F2F0 (owned speakers send MSG_SAY, copies show only what their owner said)");
    if (kDialogueSendEventRva == 0)
    {
        ErrorLog("[SAY] the address table gave Dialogue::sendEvent no address - a copy can still start its own chat"
                 " (its lines are dropped, and its currentLine cleared)");
        return;
    }
    h = coop::AddHook((void*)(g_base + kDialogueSendEventRva), (void*)&detour_sendEvent, (void**)&orig_sendEvent);
    if (h != coop::SUCCESS)
    {
        orig_sendEvent = 0;
        g_sendEventHook = -1;
        ErrorLog("[SAY] AddHook Dialogue::sendEvent 0x683F00 FAILED - a copy can still start its own chat (its lines"
                 " are dropped, and its currentLine cleared)");
        return;
    }
    g_sendEventHook = 1;
    DebugLog("[SAY] hook installed: Dialogue::sendEvent 0x683F00 (a copy starts no chat of its own; the player talking to it still does)");
}

void ApplyRemoteSay(unsigned int uid, const std::string& text, unsigned int fromPeer)
{
    ::Character* c = FindSpawned(uid);
    if (c == 0 || !net::UidOwnedByPeer(uid, fromPeer)) { ::InterlockedIncrement64(&g_sayUnknownUid); return; }
    if (g_tkMirror.active && uid == g_tkMirror.npcUid) { g_tkTell.sayText = text; g_tkTell.haveText = 1; }   /* the text a closing line is told with */
    void* dlg = SayReadPtr(c, kCharDialogue);
    if (dlg == 0 || SayPlausiblePtr(dlg) == 0 || SayReadPtr(dlg, kDlgMe) != (void*)c)
    {
        ::InterlockedIncrement64(&g_sayNoDialogue);
        return;
    }
    SayFn fn = orig_say;
    /* No detour (no address or AddHook failed): the engine's own entry IS the original. */
    if (fn == 0 && g_sayHook != 1 && kDialogueSayRva != 0 && g_base != 0) fn = (SayFn)(g_base + kDialogueSayRva);
    if (fn == 0) { ::InterlockedIncrement64(&g_sayNoDialogue); return; }
    ::InterlockedExchange(&g_sayApplying, 1);
    fn(dlg, text, 0);
    ::InterlockedExchange(&g_sayApplying, 0);
    SayMarkIfParked(dlg, text);   /* P3-b: if it parked, its replay is ours */
    ::InterlockedIncrement64(&g_sayApplied);
    SayLog("<-", uid, text);
}

/* recruit1: the refused hirer's copy says the refusal line - ApplyRemoteSay's call without its ownership gate. */
bool SayOnCopy(::Character* c, const std::string& text)
{
    if (c == 0) return false;
    void* dlg = SayReadPtr(c, kCharDialogue);
    if (dlg == 0 || SayPlausiblePtr(dlg) == 0 || SayReadPtr(dlg, kDlgMe) != (void*)c) return false;
    SayFn fn = orig_say;
    if (fn == 0 && g_sayHook != 1 && kDialogueSayRva != 0 && g_base != 0) fn = (SayFn)(g_base + kDialogueSayRva);
    if (fn == 0) return false;
    ::InterlockedExchange(&g_sayApplying, 1);
    fn(dlg, text, 0);
    ::InterlockedExchange(&g_sayApplying, 0);
    SayMarkIfParked(dlg, text);
    return true;
}

void SayNoteMalformed() { ::InterlockedIncrement64(&g_sayMalformed); }
void SayNoteDroppedBlocked() { ::InterlockedIncrement64(&g_sayDroppedBlocked); }

// crimetest: the verb (MAIN THREAD) arms one request; the K2 safe point drains it.
/* crime7: an optional victim-faction filter (a faction stringID). T281's victims were all of a faction whose guards assign no
   bounty (51646-Dialogue.mod), so a run could not repeat T280's bounty; `crimetest steal defaultEmpireFactionSID` picks the
   nearest victim of that faction. MAIN THREAD only (armed here, read at the safe point, which is also the main thread). */
static std::string g_crimeTestFactionSid;

std::string CrimeTestArm(const std::string& arg)
{
    /* crime3: `stealnear` also takes a victim this game drives - on the townspeople's owner it is the positive control */
    std::string kind = arg, sid;
    const size_t sp = arg.find(' ');
    if (sp != std::string::npos)
    {
        kind = arg.substr(0, sp);
        sid = arg.substr(sp + 1);
        while (!sid.empty() && sid[0] == ' ') sid.erase(0, 1);
    }
    /* pvp1: `stealplayer` - the victim is the nearest character of the OTHER PLAYER (coop-peer); the setCrime hook should
       refuse it (crime stays 0, `[CRIME] REPORT ... pvp[refused]` +1). */
    /* pvp1 (review-pvp1 1): `attackplayer` - this game's first own player character attacks the nearest character of the
       other player (TASK_MELEE_FOCUSED through AttackLocal), so a run can show that being attacked still brings the
       victim's and its squad's own combat response while no crime is recorded. */
    /* rel3: `attacknear <faction sid>` - the same attacker and the same TASK_MELEE_FOCUSED as attackplayer, against the
       nearest living, conscious, non-player, non-peer character of that faction (a townsperson), so a run can see whether an
       assault moves a faction standing and whose. The faction is required. */
    /* arrest3: `sentence <hours>` - TEST-ONLY: shorten the sentence of the copies this game's guard jailed (spawn.cpp) */
    if (kind == "sentence")
    {
        const float h = (float)std::atof(sid.c_str());
        const size_t sp = sid.find_first_of(" \t");   /* a second number: the start is put that many hours ahead of now */
        const double ahead = (sp != std::string::npos) ? std::atof(sid.c_str() + sp) : 0.0;
        if (!(h >= 0.01f && h <= 100.0f) || !(ahead >= 0.0 && ahead <= 10000.0)) return "error crimetest: usage crimetest sentence <hours 0.01-100> [start hours ahead]";
        const int n = PrisonTestSentence(h, ahead);
        char nb[96];
        std::sprintf(nb, "ok crimetest sentence %.2f h on %d copies", h, n);
        DebugLog(std::string("[CRIME] ") + nb);
        return nb;
    }
    /* par20: `bountyclear <uid>` - TEST-ONLY: erase every non-player bounty on character <uid> as this game sees it (crime.cpp) */
    if (kind == "bountyclear")
    {
        const unsigned long v = std::strtoul(sid.c_str(), 0, 10);
        if (v == 0 || v > 0xFFFFFFFFUL) return "error crimetest: usage crimetest bountyclear <uid>";
        return BountyTestClearArm((unsigned int)v);
    }
    /* `bountyset <personName> <lawNpcName> <amount>` - TEST-ONLY (the carried hand-in fixture): on the person's OWNER, a bounty of
       <amount> on that person under the key the law NPC's faction reads, so a carried hand-in has a bounty to pay (crime.cpp) */
    if (kind == "bountyset")
    {
        std::string pk, lk;
        int amount = 0;
        if (!coopsay::BountySetParse(sid, &pk, &lk, &amount))
            return "error crimetest: usage crimetest bountyset <personName> <lawNpcName> <amount 1..1000000> ('_' = a space in a name)";
        return BountyTestSetArm(pk, lk, amount);
    }
    if (kind != "steal" && kind != "stealnear" && kind != "stealplayer" && kind != "attackplayer" && kind != "attacknear")
        return "error crimetest: usage crimetest steal|stealnear|stealplayer|attackplayer|attacknear|sentence [<victim faction stringID> | <hours>]";
    if (kind == "attacknear" && sid.empty()) return "error crimetest: usage crimetest attacknear <victim faction stringID>";
    g_crimeTestFactionSid = sid;
    ::InterlockedExchange(&g_crimeTestPending, kind == "stealnear" ? 2 : (kind == "stealplayer" ? 3 : (kind == "attackplayer" ? 4 : (kind == "attacknear" ? 5 : 1))));
    ++g_crimeTestArmed;
    DebugLog("[CRIME] crimetest " + kind + (sid.empty() ? std::string() : " (victim faction " + sid + ")")
             + " ARMED - applied at the next safe point (threadSafeRagdollUpdates)");
    return "ok crimetest armed";
}

/* rel3: one skip line - attacknear's reads "[CRIME] crimetest attacknear NOT ORDERED: <why>", the other kinds' are unchanged */
static void CrimeTestSkip(LONG kind, const std::string& why)
{
    DebugLog(std::string(kind == 5 ? "[CRIME] crimetest attacknear NOT ORDERED: " : "[CRIME] crimetest skipped: ") + why);
}

/* T-746 (fold 3): how many other living, conscious characters of faction `f`, not in a bed, cage or furniture, stand within
   kCrimeWitnessSightUnits of `at` (the victim's position) - the registered characters the lever's own walk visits. MAIN THREAD. */
static int CrimeWitnessesNear(::Character* victim, ::Faction* f, const Ogre::Vector3& at, int cap)
{
    int n = 0;
    for (int i = 0; i < cap; ++i)
    {
        unsigned int u = 0; ::Character* c = 0; ::Faction* wf = 0; Ogre::Vector3 q;
        if (!MirrorSlot(i, &u, &c) || u == 0 || c == victim) continue;
        if (!CrimeFactionOf(c, &wf) || wf != f) continue;
        if (CrimeIsDead(c) != 0 || IsDownedCharacter(c) || CrimeInSomethingPod(c) != 0) continue;
        if (!SafeReadPosition(c, &q)) continue;
        const float dx = q.x - at.x, dz = q.z - at.z;
        if (dx * dx + dz * dz <= kCrimeWitnessSightUnits * kCrimeWitnessSightUnits) ++n;
    }
    return n;
}

// MAIN THREAD, worker paused (called from combat.cpp detour_tsRagdollUpdates, before the engine's own drain).
void CrimeTestDrain()
{
    const LONG kind = ::InterlockedExchange(&g_crimeTestPending, 0);
    if (kind == 0) return;
    if (EngineWritesBlocked()) { ++g_crimeTestBlocked; CrimeTestSkip(kind, "engine writes are blocked (world loading or tearing down)"); return; }
    if (kNotifyCrimeWitnessedRva == 0) { ++g_crimeTestNoAddr; CrimeTestSkip(kind, "NotifyCrimeWitnessed is not in the address table"); return; }
    ::Character* offender = 0; unsigned int ouid = 0; Ogre::Vector3 opos;
    const int cap = MirrorCapacity();
    for (int i = 0; i < cap && offender == 0; ++i)
    {
        unsigned int u = 0; ::Character* c = 0; ::Faction* f = 0;
        if (!MirrorSlot(i, &u, &c) || u == 0 || !net::IsUidMine(u)) continue;
        if (!CrimeFactionOf(c, &f) || f == 0 || !IsPlayerFaction(f)) continue;
        if (!SafeReadPosition(c, &opos)) continue;
        offender = c; ouid = u;
    }
    if (offender == 0) { ++g_crimeTestNoOffender; CrimeTestSkip(kind, "no own player-faction character with a readable position"); return; }
    const float maxDist = g_crimeTestFactionSid.empty() ? kCrimeVictimMaxDist : kCrimeVictimMaxDistFiltered;
    ::Character* victim = 0; unsigned int vuid = 0; ::Faction* vf = 0; float best = maxDist;
    long long nSeen = 0, nPlayer = 0, nWrongFac = 0, nDead = 0, nDeadFault = 0, nDowned = 0, nUnread = 0, nFar = 0, nNoUid = 0;
    long long nInSome = 0, nNoWit = 0; int vWit = 0;   /* T-746 (fold 3): stealnear's victim filter - in a bed / cage / furniture, no witness; the pick's witnesses */
    int walkRan = 1;
    if (kind == 5)
    {
        /* rel3 (T317): EVERY character the engine is updating - own, copies and unregistered alike - the list `census`
           and `roster full` walk (GameWorld+0x750). T315: the mirror walk found no target on either game. Each filter
           counts what it rejected, so the NOT ORDERED line names the filter. The other kinds keep the mirror walk below. */
        if (coop::GameWorldPtr() == 0) walkRan = 0;
        else
        {
            const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
            if (all.size() > 20000) walkRan = 0;
            else for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
            {
                ::Character* c = *it; ::Faction* f = 0; Ogre::Vector3 q;
                ++nSeen;
                if (SayPlausiblePtr(c) == 0 || !CrimeFactionOf(c, &f) || f == 0) { ++nUnread; continue; }
                if (IsPlayerFaction(f) || IsPeerFaction(f)) { ++nPlayer; continue; }
                if (RelationsWireSid(f) != g_crimeTestFactionSid) { ++nWrongFac; continue; }
                const int dead = CrimeIsDead(c);
                if (dead < 0) { ++nDeadFault; continue; }
                if (dead > 0) { ++nDead; continue; }
                if (IsDownedCharacter(c)) { ++nDowned; continue; }
                if (!SafeReadPosition(c, &q)) { ++nUnread; continue; }
                const float dx = q.x - opos.x, dz = q.z - opos.z;
                const float d = sqrtf(dx * dx + dz * dz);
                if (d > maxDist) { ++nFar; continue; }
                const unsigned int u = FindSpawnedUid(c);
                if (u == 0) { ++nNoUid; continue; }   /* AttackLocal orders by uid */
                if (d < best) { best = d; victim = c; vuid = u; vf = f; }
            }
        }
    }
    else for (int i = 0; i < cap; ++i)
    {
        unsigned int u = 0; ::Character* c = 0; ::Faction* f = 0; Ogre::Vector3 q;
        if (!MirrorSlot(i, &u, &c) || u == 0 || ((kind == 1 || kind == 3 || kind == 4) && net::IsUidMine(u))) continue;
        if (!CrimeFactionOf(c, &f) || f == 0) continue;
        if (kind == 3 || kind == 4) { if (!IsPeerFaction(f)) continue; }         /* pvp1: only the other player's characters */
        else if (IsPlayerFaction(f) || IsPeerFaction(f)) continue;
        if (!g_crimeTestFactionSid.empty() && RelationsWireSid(f) != g_crimeTestFactionSid) continue;   /* crime7 */
        if (!SafeReadPosition(c, &q)) continue;
        const float dx = q.x - opos.x, dz = q.z - opos.z;
        const float d = sqrtf(dx * dx + dz * dz);
        if (kind == 2)
        {
            /* T-746 (fold 3): T1154's stealnear victim was in a bed on its owner's game and the theft read crime 0->0 - stealnear
               takes only a living, conscious victim not in a bed, cage or furniture, with a witness of its faction in sight of it */
            if (d >= maxDist) continue;
            if (CrimeIsDead(c) != 0) { ++nDead; continue; }
            if (IsDownedCharacter(c)) { ++nDowned; continue; }
            if (CrimeInSomethingPod(c) != 0) { ++nInSome; continue; }
            if (d >= best) continue;
            const int wit = CrimeWitnessesNear(c, f, q, cap);
            if (wit <= 0) { ++nNoWit; continue; }
            vWit = wit;
        }
        else if (d >= best) continue;
        best = d; victim = c; vuid = u; vf = f;
    }
    if (victim == 0 && kind == 5)
    {
        /* rel3 (T317): which filter rejected them */
        ++g_crimeTestNoVictim;
        char nb[480];
        std::sprintf(nb, "no target of faction %.60s within %.0f u (seen=%lld wrongFaction=%lld player=%lld dead=%lld downed=%lld"
                     " unreadable=%lld deadUnreadable=%lld far=%lld noUid=%lld) - walk: the engine's character update list%s",
                     g_crimeTestFactionSid.c_str(), maxDist, nSeen, nWrongFac, nPlayer, nDead, nDowned, nUnread, nDeadFault, nFar, nNoUid,
                     walkRan ? "" : " DID NOT RUN (no GameWorld or an implausible list size)");
        CrimeTestSkip(kind, std::string(nb));
        return;
    }
    if (victim == 0 && kind == 2)
    {
        /* T-746 (fold 3): which filter rejected them; no theft is attempted */
        ++g_crimeTestNoVictim;
        char nb[480];
        std::sprintf(nb, "stealnear: no awake non-player%s%.60s within %.0f u (not in a bed, cage or furniture) with another character of"
                     " its faction within %.0f u - no theft attempted (rejected: dead=%lld downed=%lld inBedCageOrFurniture=%lld"
                     " noWitness=%lld)", g_crimeTestFactionSid.empty() ? "" : " of faction ", g_crimeTestFactionSid.c_str(), maxDist,
                     kCrimeWitnessSightUnits, nDead, nDowned, nInSome, nNoWit);
        CrimeTestSkip(kind, std::string(nb));
        return;
    }
    if (victim == 0)
    {
        ++g_crimeTestNoVictim;
        char nb[200];
        std::sprintf(nb, "no %s character%s%.60s within %.0f u of the offender",
                     kind == 1 ? "copy of a non-player" : ((kind == 3 || kind == 4) ? "copy of the other player's" : (kind == 5 ? "living, conscious non-player" : "non-player")),
                     g_crimeTestFactionSid.empty() ? "" : " of faction ", g_crimeTestFactionSid.c_str(), maxDist);
        CrimeTestSkip(kind, std::string(nb));
        return;
    }
    if (kind == 4 || kind == 5)
    {
        /* pvp1: no crime call - the attack itself; AttackLocal logs its own order (and, refused, its reason as an [ATTACK] line) */
        const bool ok4 = AttackLocal(ouid, vuid, 5);
        char ab[320];
        if (kind == 4)
            std::sprintf(ab, "[CRIME] crimetest attackplayer %s: attacker uid=%u victim uid=%u (the other player's) dist=%.1f (TASK_MELEE_FOCUSED)",
                         ok4 ? "ORDERED" : "FAILED", ouid, vuid, best);
        else   /* rel3 */
            std::sprintf(ab, "[CRIME] crimetest attacknear %s: attacker uid=%u victim uid=%u (%s) victim faction %.60s dist=%.1f (TASK_MELEE_FOCUSED)%s",
                         ok4 ? "ORDERED" : "NOT ORDERED", ouid, vuid, net::IsUidMine(vuid) ? "mine" : "copy", RelationsWireSid(vf).c_str(), best,
                         ok4 ? "" : " - AttackLocal refused the order (its [ATTACK] line says why)");
        DebugLog(std::string(ab));
        if (ok4) ++g_crimeTestDone; else ++g_crimeTestFaulted;
        return;
    }
    std::string vstate;   /* T-746 (fold 3): stealnear's chosen victim as this game sees it before the theft (on a copy: the copy's) */
    if (kind == 2)
    {
        char vs[200];
        std::sprintf(vs, " victimState[inSomething=%d downed=%d witnesses=%d within %.0f u] ", CrimeInSomethingPod(victim),
                     IsDownedCharacter(victim) ? 1 : 0, vWit, kCrimeWitnessSightUnits);
        vstate = std::string(vs) + BehaviourString(victim);
    }
    unsigned int w[7];
    if (!CrimeReadHandFields(victim, w)) { ++g_crimeTestFaulted; DebugLog("[CRIME] crimetest skipped: the victim's hand could not be read"); return; }
    const hand h(w[5] /*index*/, w[6] /*serial*/, (itemType)w[2] /*type*/, w[3] /*container*/, w[4] /*containerStamp*/);
    int before = -1, after = -1; float expBefore = -1.0f, expAfter = -1.0f;
    CrimeReadBack(offender, &before, &expBefore);
    const NotifyCrimeFn fn = (NotifyCrimeFn)((uintptr_t)::GetModuleHandleA(0) + (uintptr_t)kNotifyCrimeWitnessedRva);
    const int ok = CrimeCall(fn, offender, vf, &h);
    CrimeReadBack(offender, &after, &expAfter);
    if (ok) ++g_crimeTestDone; else ++g_crimeTestFaulted;
    /* review-crime2 item 4: the engine refuses silently (an unconscious or animal offender, 851f40:10-13; a victim faction equal
       to the offender's own or its squad's, 851db0:12-15) - so "called" is not "committed". Effective = the read-back shows
       STEALING with an expiry at least 19 (it was just set to 20). */
    const bool effective = ok && after == kCrimeStealing && expAfter >= (float)(kCrimeExpirySec - 1);
    if (effective) ++g_crimeTestEffective;
    char b[400];
    std::sprintf(b, "[CRIME] crimetest %s %s effective=%d: offender uid=%u victim uid=%u (%s) dist=%.1f victimFaction=%p hand[type=%u index=%u serial=%u]"
                 " crime %d->%d expiry %.1f->%.1f (notifyCrimeWitnessed 0x851F40, expiry %d, STEALING)",
                 kind == 2 ? "stealnear" : (kind == 3 ? "stealplayer" : "steal"), ok ? "CALLED" : "FAULTED", effective ? 1 : 0, ouid, vuid, net::IsUidMine(vuid) ? "mine" : "copy",
                 best, (void*)vf, w[2], w[5], w[6], before, after, expBefore, expAfter, kCrimeExpirySec);
    DebugLog(std::string(b) + vstate);   /* vstate: stealnear only */
}

std::string CrimeTestCounts()
{
    char b[200];
    std::sprintf(b, "crimetest[armed,done,effective,noOffender,noVictim,noAddr,faulted,blocked]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld",
                 g_crimeTestArmed, g_crimeTestDone, g_crimeTestEffective, g_crimeTestNoOffender, g_crimeTestNoVictim, g_crimeTestNoAddr,
                 g_crimeTestFaulted, g_crimeTestBlocked);
    return std::string(b);
}

// crime11: the lever's own REPORT line (P077 removed - H-crime-owner answered, F894/F896).
void ReportCrimeTest()
{
    DebugLog("[CRIMETEST] REPORT " + CrimeTestCounts());
}

// ===========================================================================================
// TALKTEST LEVER (P26 stage 0) - a TEST-ONLY dev verb (class b), not player behaviour.
// `talktest [npcUid|near] [targetUid|near] [event]` arms one request; the K2 safe point (combat.cpp detour_tsRagdollUpdates,
// worker paused) drains it: the engine's own event entry Dialogue::sendEvent 0x683F00 (through its hook, so the starters log
// what it starts) is called on the NPC's Dialogue (Character +0x280) with the target as `who` and the event (default 1
// EV_PLAYER_TALK_TO_ME - the only event that can open the reply window; the file's Q1 step 3). near target = the nearest
// character of the other player (a copy here, coop-peer faction) within 3000 u of this game's first own player character;
// near NPC = the nearest living, conscious, non-player, non-peer character with a Dialogue within 3000 u of the target
// (the engine's character update list, as crimetest attacknear). A uid names either one directly (a positive control: the
// target uid of this game's own character). It logs its inputs, sendEvent's result and the starts during the call. Nothing
// else: no order, no message, no write.
// `talktest nearestpeer [<radius>]` (TEST-ONLY, T-1152): the speaker is the nearest character of ANOTHER player (TkPlayerSpeaker,
// the test detour_startPlayerConv refuses by) and `who` is this game's first own player character - the click's call (TalkTestPeerArm).
// ===========================================================================================
static volatile LONG g_talkTestPending = 0;
static unsigned int g_talkTestNpcUid = 0, g_talkTestTargetUid = 0;
static int g_talkTestEvent = 1;
static int g_talkTestNearCopy = 0;   /* P25: `talktest nearcopy ...` - the near NPC must be a copy the other game drives */
static int g_talkTestPeer = 0;   /* T-1152 `talktest nearestpeer`: the speaker is the nearest character of another player (TkPlayerSpeaker) */
static float g_talkTestPeerR = kTalkNearMax;   /* nearestpeer: the search radius around this game's first own player character */
static long long g_talkTestArmed = 0, g_talkTestRan = 0, g_talkTestSkipped = 0, g_talkTestFaulted = 0;
/* talktest nearestname|nearestfaction ... walk (TEST-ONLY): 1 = the armed request gives the target (this game's own character) the
   engine's own Talk order on the NPC (issueOrder, TaskType PLAYER_TALK_TO 12 -> Task_PlayerTalkto, whose arrival step 0x34BE10
   sends event 1 itself) instead of calling sendEvent directly - the walk in loads the inside of the NPC's building, which the
   engine's indoors test needs. g_ttWalk: the watch of the NPC's "where are you?" answer while the walker goes. MAIN THREAD. */
static int g_talkTestWalk = 0;
struct TtWalkWatch { int on; unsigned int npcUid; unsigned int walkerUid; DWORD startMs; DWORD lastMs; };
static TtWalkWatch g_ttWalk = { 0, 0, 0, 0, 0 };
static const int kTtTaskPlayerTalkTo = 12;      /* TaskType PLAYER_TALK_TO: the factory 0x32EB90's index table entry 11 = 7, Task_PlayerTalkto */
static const DWORD kTtWalkWaitMs = 30000;       /* the watch gives up after 30 s */
static const DWORD kTtWalkPeriodMs = 250;       /* one read of the NPC's answer per 250 ms */

std::string TalkTestArm(const std::string& arg)
{
    unsigned int n = 0, t = 0; int ev = 1, nc = 0;
    if (!coopsay::TalkTestParse(arg, &n, &t, &ev, &nc))   /* P25: nearcopy */
        return "error talktest: usage talktest [npcUid|near|nearcopy] [targetUid|near] [event 0..255, default 1]";
    g_talkTestNpcUid = n; g_talkTestTargetUid = t; g_talkTestEvent = ev; g_talkTestNearCopy = nc; g_talkTestPeer = 0;   /* replaces a pending nearestpeer */
    g_talkTestWalk = 0;   /* a direct sendEvent; TsArmPicked sets walk after this for `... walk` */
    ::InterlockedExchange(&g_talkTestPending, 1);
    ++g_talkTestArmed;
    char b[200];
    std::sprintf(b, "[TALK] talktest npc=%u target=%u (0 = near) ev=0x%X nearcopy=%d ARMED - runs at the next safe point", n, t, (unsigned int)ev, nc);   /* P25 */
    DebugLog(std::string(b));
    return "ok talktest armed";
}

/* T-1152: `talktest nearestpeer [<radius>]` - TEST-ONLY lever. Arms one talktest whose SPEAKER is the nearest living, conscious
   character with a Dialogue that TkPlayerSpeaker reads as another player's (a copy here in a player's stand-in faction - the test
   detour_startPlayerConv refuses by) within <radius> (default 3000) of this game's first own player character, with that own
   character as `who` and event 1 (EV_PLAYER_TALK_TO_ME): the call a click on that character makes, so detour_sendEvent keeps it as
   a talk order and the speaker refusal is reached as in play. The pick runs at the K2 safe point (TalkTestDrain) and is logged
   there. MAIN THREAD (the command channel). */
std::string TalkTestPeerArm(const std::string& arg)
{
    const char* const usage = "error talktest: usage talktest nearestpeer [<radius 1..20000, default 3000>]";
    const char* p = arg.c_str();
    if (std::strncmp(p, "nearestpeer", 11) != 0) return usage;
    p += 11;
    while (*p == ' ' || *p == '\t') ++p;
    float r = kTalkNearMax;
    if (*p != 0)
    {
        char* e = 0; const double v = strtod(p, &e);
        if (e == p) return usage;
        while (*e == ' ' || *e == '\t') ++e;
        if (*e != 0 || !(v >= 1.0) || v > 20000.0) return usage;
        r = (float)v;
    }
    g_talkTestNpcUid = 0; g_talkTestTargetUid = 0; g_talkTestEvent = 1; g_talkTestNearCopy = 0; g_talkTestPeer = 1; g_talkTestPeerR = r;
    g_talkTestWalk = 0;
    ::InterlockedExchange(&g_talkTestPending, 1);
    ++g_talkTestArmed;
    char b[200];
    std::sprintf(b, "[TALK] talktest nearestpeer radius=%.0f ev=0x1 ARMED - runs at the next safe point", (double)r);
    DebugLog(std::string(b));
    return "ok talktest armed";
}

static void TalkTestSkip(const std::string& why)
{
    ++g_talkTestSkipped;
    DebugLog("[TALK] talktest skipped: " + why);
}

/* The character's Dialogue when it reads as one (me == c), else 0. */
static void* TalkDialogueOf(::Character* c)
{
    if (c == 0 || SayPlausiblePtr(c) == 0) return 0;
    void* dlg = SayReadPtr(c, kCharDialogue);
    if (dlg == 0 || SayPlausiblePtr(dlg) == 0 || SayReadPtr(dlg, kDlgMe) != (void*)c) return 0;
    return dlg;
}

/* 1 called (*result = sendEvent's bool), 0 faulted. No C++ object here (C2712). */
static int TalkSendPod(SendEventFn fn, void* dlg, void* who, int ev, int* result)
{
    __try { *result = fn(dlg, who, ev) ? 1 : 0; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* P26 stage 0 fold 1: the drain's live-character checks. MAIN THREAD. No read of the pointer itself. */
static TalkOffItem g_talkOffBatch[kTalkOffRing];     /* one drain's entries */
static void* g_talkOffUnknown[2 * kTalkOffRing];     /* pointers the registry does not know, sorted */
static char g_talkOffFound[2 * kTalkOffRing];        /* ... 1 = a member of GameWorld's character update list */

/* 1 = the uid registry knows p and still maps that uid back to p (address compares only). */
static int TalkOffInRegistry(void* p)
{
    const unsigned int u = FindSpawnedUid(p);
    return (u != 0 && FindSpawned(u) == (::Character*)p) ? 1 : 0;
}

/* Marks which of the sorted u[0..n) are in GameWorld's character update list. 0 = the list could not be walked. */
static int TalkOffMarkUpdateList(void* const* u, int n)
{
    for (int i = 0; i < n; ++i) g_talkOffFound[i] = 0;
    if (n == 0) return 1;
    if (coop::GameWorldPtr() == 0) return 0;
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return 0;
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        void* const c = (void*)*it;
        void* const* hit = std::lower_bound(u, u + n, c);
        if (hit != u + n && *hit == c) g_talkOffFound[hit - u] = 1;
    }
    return 1;
}

/* 1 = p is a live character at this drain: the registry round trip, or a member of the update list walked this drain. */
static int TalkOffLive(void* p, int blocked, int walked, int nu)
{
    if (p == 0 || blocked) return 0;
    if (TalkOffInRegistry(p)) return 1;
    if (!walked) return 0;
    void* const* hit = std::lower_bound((void* const*)g_talkOffUnknown, (void* const*)g_talkOffUnknown + nu, p);
    return (hit != (void* const*)g_talkOffUnknown + nu && *hit == p && g_talkOffFound[hit - (void* const*)g_talkOffUnknown]) ? 1 : 0;
}

static const char* TalkOffKindName(int k) { return k == kTalkOffKinds - 1 ? "stale" : coopsay::TalkTargetName(k); }

/* P26 stage 0 fold 1: drain the off-thread starts. MAIN THREAD, worker paused (the K2 safe point, via TalkTestDrain). A pointer is
   dereferenced (TalkKindOf / TalkName / TalkDialogueOf) only after TalkOffLive says it is a live character. */
static void TalkOffDrain()
{
    if (g_talkOffTid != 0 && g_talkOffTidLogged == 0)
    {
        g_talkOffTidLogged = 1;
        char tb[240];
        std::sprintf(tb, "[TALK] off-thread conversation starters run on thread %lu (%s); the main thread is %lu",
                     (unsigned long)g_talkOffTid, EngineThreadNameOf((unsigned long)g_talkOffTid), StoreMainThreadId());
        DebugLog(std::string(tb));
    }
    if (g_talkOffPending == 0) return;
    int n = 0;
    for (LONG i = 0; i < kTalkOffRing; ++i)
    {
        TalkOffEntry& e = g_talkOffRing[i];
        if (::InterlockedCompareExchange(&e.state, 2, 2) != 2) continue;
        TalkOffItem& b = g_talkOffBatch[n++];
        b.ev = e.ev; b.player = e.player; b.tid = e.tid; b.dlg = e.dlg; b.me = e.me; b.who = e.who; b.line = e.line;
        ::InterlockedExchange(&e.state, 0);
    }
    ::InterlockedExchangeAdd(&g_talkOffPending, -(LONG)n);
    if (n == 0) return;
    g_talkOffDrained += n;
    const int blocked = EngineWritesBlocked() ? 1 : 0;   /* loading / tearing down: nothing is read, every pointer is stale */
    int nu = 0;
    if (!blocked)
        for (int k = 0; k < n; ++k)
        {
            if (g_talkOffBatch[k].me != 0 && !TalkOffInRegistry(g_talkOffBatch[k].me)) g_talkOffUnknown[nu++] = g_talkOffBatch[k].me;
            if (g_talkOffBatch[k].who != 0 && !TalkOffInRegistry(g_talkOffBatch[k].who)) g_talkOffUnknown[nu++] = g_talkOffBatch[k].who;
        }
    std::sort(g_talkOffUnknown, g_talkOffUnknown + nu);
    const int walked = blocked ? 0 : TalkOffMarkUpdateList(g_talkOffUnknown, nu);
    for (int k = 0; k < n; ++k)
    {
        const TalkOffItem& b = g_talkOffBatch[k];
        const int stale = kTalkOffKinds - 1;
        int sk = coopsay::kTalkTargetNone, tk = coopsay::kTalkTargetNone;
        unsigned int suid = 0, tuid = 0;
        if (b.me != 0)
            sk = (TalkOffLive(b.me, blocked, walked, nu) && TalkDialogueOf((::Character*)b.me) == b.dlg)
                 ? TalkKindOf((::Character*)b.me, &suid) : stale;
        if (b.who != 0)
            tk = TalkOffLive(b.who, blocked, walked, nu) ? TalkKindOf((::Character*)b.who, &tuid) : stale;
        if (sk == stale || tk == stale) ++g_talkOffStale;
        ++g_talkOffBySpeaker[sk];
        ++g_talkOffByTarget[tk];
        if (!b.player && b.me != 0 && (sk == coopsay::kTalkTargetNpcCopy || sk == coopsay::kTalkTargetPartnerCopy)) CopyOwnQueue(b.dlg, b.me, suid, b.ev);   /* T-719 */
        if (b.player) TkFromRing(b.dlg, b.who, b.ev, (b.me != 0 && sk != stale && tk != stale) ? 1 : 0);   /* P26 stages 1-3 */
        const int sw_qdO = QuietLogDecide(&s_rlTalkOffStartLines, "[TALK] off-thread start", 0, 0);   /* T-1546 e */
        if (sw_qdO == kLogGateDrop) continue;
        ++g_talkOffStartLogged;
        char sn[48], tn[48], evs[16], lb[640];
        if (sk == stale) std::strcpy(sn, "stale"); else TalkName((::Character*)b.me, sn);
        if (tk == stale) std::strcpy(tn, "stale"); else TalkName((::Character*)b.who, tn);
        if (b.ev < 0) std::strcpy(evs, "direct"); else std::sprintf(evs, "0x%X", (unsigned int)b.ev);
        std::sprintf(lb, "[TALK] %s STARTED offThread=1 tid=%lu ev=%s speaker uid=%u %s '%s' -> target uid=%u %s '%s' line=%p"
                     " replies=n/a host=%d", b.player ? "startPlayerConversation" : "startConversation", b.tid, evs,
                     suid, TalkOffKindName(sk), sn, tuid, TalkOffKindName(tk), tn, b.line, net::SessionIsHost() ? 1 : 0);
        RateLogOut(sw_qdO, std::string(lb));
    }
}

// ===========================================================================================
// P26 STAGES 1-3 - THE K2 SAFE POINT (MAIN THREAD, worker paused): A's not-forwarded / off-thread-ended / orphaned conversations,
// B's off-thread window end, every arrived MSG_TALK, and the talkprompt lever. Held while the engine's writes are blocked.
// ===========================================================================================
/* the engine calls the safe point makes, each fault-guarded. No C++ object here (C2712). */
static void* TkGetLinePod(DlgGetDataFn fn, void* gd)
{
    __try { return fn(gd); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static int TkStartPod(StartPlayerConvFn fn, void* dlg, void* who, void* line, int* started)
{
    __try { *started = (fn(dlg, who, line) & 0xFF) != 0 ? 1 : 0; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static void TkRunEndLater()
{
    std::vector<TkLater> el;
    el.swap(g_tkEndLater);
    for (size_t k = 0; k < el.size(); ++k)
    {
        const int i = TkMarkFind(el[k].dlg);
        if (i < 0 || g_tkMarks[i].state != 1) { ++g_tkEndLaterSkipped; continue; }   /* P26s1 fold 1: released / ended already - not ours to end */
        ++g_tkEndedLater;
        TkEndOwn(el[k].dlg, el[k].me, 0, "not forwarded", 1);
    }
}

/* P26 stage 4: the engine calls of the apply, each fault-guarded. No C++ object here (C2712). */
static int TkSayLinePod(SayLineFn fn, void* dlg, void* line, int* said)
{
    __try { *said = (fn(dlg, line) & 0xFF) != 0 ? 1 : 0; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static int TkApplyReplyPod(ReplyClickedFn fn, void* dlg, int index)
{
    __try { fn(dlg, index); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* P26 stage 4: B - the NPC's NEXT line (a PROMPT with the mirrored convId). The copy's Dialogue says it through the engine's own
   Dialogue::sayLine 0x682F10 - the call triggerNextLine 0x683C90 makes for a local player (Read decomp_683c90) - under the apply
   flag, so the line's _doActions is skipped (A ran it). Its GUI branch (+0x190 set by the start, event +0x188 = 1) writes the text
   and the reply list into this game's window (Read decomp_682f10: setConversationReplyGUI, listPlayerReplies -> setResponesGUI):
   the window updates in place and B may answer again. The replies listed are the PROMPT's (TkForceOn); a list that still lacks some
   of them (another mod's own test) is shown, since A finds the clicked reply by its id. The copy is gone, the line does not resolve,
   the engine ends it, or the window lists a reply A did not send: ANSWER SHOW_FAILED and the window closes. MAIN THREAD, K2 safe
   point. */
static void TkApplyNextPrompt(const cooptalk::TalkMsg& m, unsigned int peer)
{
    ++g_tkNextRecv;
    const TkMirror mi = g_tkMirror;
    std::string why;
    void* line = 0;
    if (!TkMirrorLive(mi)) why = "the mirrored NPC copy is gone or its Dialogue moved";
    else if (kDialogueSayLineRva == 0 || kDialogDataGetDataRva == 0 || g_base == 0)
        why = "sayLine 0x682F10 / DialogDataManager::getData is not in this game's address table";
    else if (HireDoActionsHookState() != 1)
        why = "hire.cpp's Dialogue::_doActions hook is not installed - the NPC line's actions would run a second time here";
    else
    {
        ::GameData* gd = (coop::GameWorldPtr() != 0) ? coop::GameWorldPtr()->gamedata.getData(m.lineSid) : 0;
        if (gd == 0) why = "the line " + m.lineSid + " is not in this game's data";
        else
        {
            line = TkGetLinePod((DlgGetDataFn)(g_base + (uintptr_t)kDialogDataGetDataRva), gd);
            if (line == 0) why = "the line " + m.lineSid + " has no dialogue line object here";
        }
    }
    int called = 0, said = 0, replies = 0, forced = 0;
    void* cur = 0;
    if (why.empty())
    {
        g_tkApplyDlg = mi.dlg;
        g_tkApplyStart = 1;   /* TalkSkipDoActions: the line's _doActions ran on the NPC's game */
        TkForceOn(kTkForceNext, mi.dlg, line, &m);
        called = TkSayLinePod((SayLineFn)(g_base + (uintptr_t)kDialogueSayLineRva), mi.dlg, line, &said);
        forced = TkForceOff(0);   /* the call above returns on an engine fault too */
        g_tkApplyStart = 0;
        cur = SayReadPtr(mi.dlg, kDlgCurLine);
        replies = TalkReplyCount(mi.dlg);
        const int ended = TkReadBytePod(mi.dlg, kDlgEnded);
        if (!called || !said || cur == 0 || replies <= 0 || ended != 0)
            why = "the engine did not say the line with replies (called=" + TkI(called) + " said=" + TkI(said) + " line="
                  + (cur != 0 ? "set" : "none") + " replies=" + TkI(replies) + " ended=" + TkI(ended) + ")";
        else   /* P26s4 fold 1 M3: shown = this game's window shows the mirrored Dialogue with the PROMPT's reply ids, or some of them */
        {
            void* const win = TkWindowDlg();
            std::vector<std::string> nids;
            TkReadStrVec(mi.dlg, kDlgReplyBegin, kDlgReplyEnd, &nids, (int)cooptalk::kTalkMaxReplies, (int)cooptalk::kTalkMaxId);
            if (win != mi.dlg)
                why = std::string("this game's dialogue window does not show the mirrored conversation after the line (")
                      + (win == 0 ? "no conversation" : "another conversation") + ")";
            else if (!cooptalk::TalkListShowable(nids, m.replyIds))
                why = "the window's reply ids are not the PROMPT's (" + TkI((long long)nids.size()) + " here, "
                      + TkI((long long)m.replyIds.size()) + " in the PROMPT" + TkIdsMismatch(nids, m.replyIds) + ")";
        }
        g_tkApplyDlg = 0;
    }
    if (!why.empty())
    {
        TkMirrorOff();   /* first: the end below is ours, not the player's CLOSED */
        int closed = 0;
        if (TkMirrorLive(mi) && TkDlgBusy(mi.dlg))
        {
            g_tkApplyDlg = mi.dlg;
            closed = TkEndPod(mi.dlg);
            g_tkApplyDlg = 0;
        }
        cooptalk::TalkMsg a;
        a.kind = cooptalk::kTalkAnswer; a.convId = m.convId; a.npcUid = m.npcUid; a.targetUid = m.targetUid;
        a.result = cooptalk::kTalkAnsShowFailed; a.index = -1;
        const int sent = net::SendTalk(a) ? 1 : 0;
        ++g_tkNextFailed;
        TkLogFail("[TALK] B next PROMPT conv=" + TkU(m.convId) + " from peer " + TkU(peer) + " line=" + m.lineSid + " NOT shown: " + why
                  + " - window closed (endDialogue=" + TkI(closed) + "), ANSWER SHOW_FAILED " + (sent ? "sent" : "FAILED (link down)"));
        return;
    }
    g_tkMirror.answered = 0;   /* B may answer this line */
    std::vector<std::string> ids;
    TkReadStrVec(mi.dlg, kDlgReplyBegin, kDlgReplyEnd, &ids, (int)cooptalk::kTalkMaxReplies, (int)cooptalk::kTalkMaxId);
    const int idsMatch = (ids == m.replyIds) ? 1 : 0;
    const int sameLine = (cur == line) ? 1 : 0;
    if (!idsMatch || !sameLine) ++g_tkMismatch;
    ++g_tkNextShown;
    TkLog("[TALK] B next PROMPT shown conv=" + TkU(m.convId) + " line=" + m.lineSid + " sameLine=" + TkI(sameLine) + " replies=" + TkI(replies)
          + " (prompt " + TkI((long long)m.replyIds.size()) + ") idsMatch=" + TkI(idsMatch) + " text='" + m.npcText.substr(0, 120)
          + "' - the window updated in place; "
          + (m.deadlineMs == 0 ? std::string("no answer deadline") : "answer due within " + TkU(m.deadlineMs / 1000) + " s")   /* P26s5 fold 5 */
          + " forced=" + TkI(forced) + " missing=" + TkI(cooptalk::TalkIdsMissing(ids, m.replyIds))
          + (idsMatch ? std::string() : TkIdsMismatch(ids, m.replyIds)));
}

/* T-719: B - the owner's PROMPT finds the NPC copy's Dialogue busy with a conversation of the copy's OWN (its event is not the player's
   talk-to (1), no mark of ours, not this game's window): a leftover the engine never ends here (its bubble was dropped - the owner's
   game shows the line). It gives way - the engine's own endDialogue(dlg, true) - and the PROMPT is shown when that freed the Dialogue.
   1 freed, 0 not; *tried = 1 when the end was called. MAIN THREAD, K2 safe point, the world not blocked (TkSafePoint). */
long long g_copyOwnPromptLogN = 0;
static int TkCopyOwnYield(const cooptalk::TalkMsg& m, void* dlg, int* tried)
{
    *tried = 0;
    const int ev = TkReadIntPod(dlg, kDlgConvEvent);
    if (ev == 1 || TkMarkFind(dlg) >= 0 || TkWindowDlg() == dlg) return 0;
    const int hadLine = (SayReadPtr(dlg, kDlgCurLine) != 0) ? 1 : 0;
    *tried = 1;
    TkEndPod(dlg);
    if (TkDlgBusy(dlg)) return 0;
    ++g_copyOwnPromptYield;
    if (cooptalk::TalkLogNthDue(++g_copyOwnPromptLogN))
    {
        char b[320];
        std::sprintf(b, "[TALK] B PROMPT conv=%u npc uid=%u: the NPC copy was still in its own conversation here (ev=0x%X, currentLine %s)"
                     " - ended it; the NPC's game decides", m.convId, m.npcUid, (unsigned int)ev, hadLine ? "set" : "none");
        DebugLog(std::string(b));
    }
    return 1;
}

static void TkTellReply(const TkMirror& mi, const cooptalk::TalkMsg& m, int checksOk);   /* below: THE TELL */
static void TkTellShownNote(const cooptalk::TalkMsg& m);

/* 1 = dlg's window is still to open: the engine put its window calls off (its 0x25C690 answered so) and runs them at the
   Dialogue's next update - the ints at +0x80 .. +0x88 (setInDialog 0x673C10, Dialogue::update 0x684600). No C++ object. */
static int TkShowQueuedPod(void* dlg)
{
    __try
    {
        const int* const b = *(const int* const*)((const char*)dlg + 0x80);
        const int* const e = *(const int* const*)((const char*)dlg + 0x88);
        if (b == 0 || e < b || e - b > 256) return 0;
        return cooptalk::TalkShowQueued(b, (int)(e - b));
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* B: the PROMPT - show the NPC copy's line to this game's own character in this game's own window, or answer why not. Shown = the window
   shows the copy's Dialogue when the start returns, or its opening is queued (TkShowQueuedPod; TkSweep then sees it open). */
static void TkApplyPrompt(const cooptalk::TalkMsg& m, unsigned int peer)
{
    ++g_tkPromptRecv;
    int reqMatched = 0;   /* P25 fold 1 L1 [p25f1-L1a] */
    if (m.reqId != 0 && g_p25Pend.active && g_p25Pend.reqId == m.reqId && cooplive::SamePlayer(g_p25Pend.peer, peer, coop::LinkPeerSlot()))   /* P25: the NPC's game started it (fold re-check: the owner record is the slot key once PEER_SLOT is known, the PROMPT's sender the raw link id - compared as one player) */
    {
        reqMatched = 1;
        g_p25Pend.active = 0;
        ++g_p25Prompted;
        TkLog("[TALK] req=" + TkU(m.reqId) + " answered: the NPC's game started conv=" + TkU(m.convId) + " npc uid=" + TkU(m.npcUid)
              + " line=" + m.lineSid + " - shown here as its mirror");
    }
    /* P25 fold 1 L1 [p25f1-L1b]: a PROMPT answering a REQUEST that no longer waits here (given up after 30 s, or another one waits) is
       never opened - ANSWER CLOSED ends the NPC's game's side of it. The mirror already showing that conversation is left as before. */
    if (m.reqId != 0 && !reqMatched && !(g_tkMirror.active && cooplive::SamePlayer(g_tkMirror.peer, peer, coop::LinkPeerSlot()) && g_tkMirror.convId == m.convId))
    {
        cooptalk::TalkMsg c;
        c.kind = cooptalk::kTalkAnswer; c.convId = m.convId; c.npcUid = m.npcUid; c.targetUid = m.targetUid;
        c.result = cooptalk::kTalkAnsClosed; c.index = -1;
        const int csent = net::SendTalk(c) ? 1 : 0;
        if (csent) ++g_tkClosedSent;
        ++g_p25StalePrompt;
        TkLogFail("[TALK] PROMPT req=" + TkU(m.reqId) + " conv=" + TkU(m.convId) + " from peer " + TkU(peer) + " line=" + m.lineSid
                  + " answers no request waiting here (given up after 30 s, or another one waits) - NOT opened: ANSWER CLOSED "
                  + (csent ? "sent" : "FAILED (link down)"));
        return;
    }
    if (m.convId != 0 && g_tkClosedConv == m.convId && cooplive::SamePlayer(g_tkClosedPeer, peer, coop::LinkPeerSlot())
        && !(g_tkMirror.active && cooplive::SamePlayer(g_tkMirror.peer, peer, coop::LinkPeerSlot()) && g_tkMirror.convId == m.convId))   /* P26s4 fold 1 M1: never re-opened */
    {
        cooptalk::TalkMsg c;
        c.kind = cooptalk::kTalkAnswer; c.convId = m.convId; c.npcUid = m.npcUid; c.targetUid = m.targetUid;
        c.result = cooptalk::kTalkAnsClosed; c.index = -1;
        const int csent = net::SendTalk(c) ? 1 : 0;
        if (csent) ++g_tkClosedSent;
        TkLogFail("[TALK] B PROMPT conv=" + TkU(m.convId) + " from peer " + TkU(peer) + " line=" + m.lineSid
                  + " names a window this game's player closed - NOT re-opened: ANSWER CLOSED " + (csent ? "sent" : "FAILED (link down)"));
        return;
    }
    int res = cooptalk::kTalkAnsShowFailed;
    std::string why;
    if (g_tkMirror.active)
    {
        if (cooplive::SamePlayer(g_tkMirror.peer, peer, coop::LinkPeerSlot()) && g_tkMirror.convId == m.convId)
        {
            const TkMirror told = g_tkMirror;
            TkTellReply(told, m, 1);   /* the answer was applied: other mods hear of the reply before the next line shows, as in single player */
            if (!g_tkMirror.active || g_tkMirror.dlg != told.dlg || g_tkMirror.convId != told.convId)
            {
                TkLog("[TALK] B next PROMPT conv=" + TkU(m.convId) + " line=" + m.lineSid + " not shown: another mod closed the conversation when it was told of the reply");
                return;
            }
            g_tkTell.shownArrived = 0;   /* the line's own way through the public function says it (TalkSkipDoActions) */
            TkApplyNextPrompt(m, peer);   /* P26 stage 4: the NPC's next line - the window updates in place */
            TkTellShownNote(m);
            return;
        }
        res = cooptalk::kTalkAnsBusy; why = "another mirrored conversation is shown here";
    }
    ::Character* npc = FindSpawned(m.npcUid);
    ::Character* tgt = FindSpawned(m.targetUid);
    void* dlg = 0;
    void* line = 0;
    void* win = 0;
    void* tdlg = 0;
    int yieldTried = 0;   /* T-719 */
    if (why.empty())
    {
        if (npc == 0 || !net::UidOwnedByPeer(m.npcUid, peer)) { res = cooptalk::kTalkAnsNoChar; why = "no copy of that NPC from the sending game here"; }
        else if (tgt == 0 || !net::IsUidMine(m.targetUid)) { res = cooptalk::kTalkAnsNoChar; why = "the addressed character is not this game's"; }
        else if ((dlg = TkDialogueOf(npc)) == 0) { res = cooptalk::kTalkAnsNoChar; why = "the NPC copy's Dialogue does not read as one"; }
        /* P26s1 fold 1 H3: never over a conversation of this game's own */
        else if ((win = TkWindowDlg()) != 0 && win != (void*)1
                 && !(g_tkMirror.active && win == g_tkMirror.dlg && cooplive::SamePlayer(g_tkMirror.peer, peer, coop::LinkPeerSlot()) && g_tkMirror.convId == m.convId))   /* P26s1 fold 2: stage 4's next-line PROMPT */
        { res = cooptalk::kTalkAnsBusy; why = "this game's dialogue window already shows a conversation"; }
        else if (TkDlgBusy(dlg) && !TkCopyOwnYield(m, dlg, &yieldTried))   /* T-719: a leftover of the copy's own gives way first */
        {
            res = cooptalk::kTalkAnsBusy;
            why = "the NPC copy is already in a conversation here (currentLine " + std::string(SayReadPtr(dlg, kDlgCurLine) != 0 ? "set" : "none")
                  + ", event +0x188=" + TkI(TkReadIntPod(dlg, kDlgConvEvent)) + ")"
                  + (yieldTried ? " - ending the copy's own conversation did not free it" : "");
        }
        else if ((tdlg = TkDialogueOf(tgt)) != 0 && TkNpcConvBusy(tdlg))   /* a remark of its own does not keep the talk out */
        {
            res = cooptalk::kTalkAnsBusy;
            why = "the addressed character is already in a conversation here (currentLine " + std::string(SayReadPtr(tdlg, kDlgCurLine) != 0 ? "set" : "none")
                  + ", event +0x188=" + TkI(TkReadIntPod(tdlg, kDlgConvEvent)) + ")";
        }
    }
    if (why.empty() && (kDialogDataGetDataRva == 0 || kDialogueStartPlayerConvRva == 0 || g_replyClickedHook != 1 || g_base == 0))
        why = "DialogDataManager::getData / startPlayerConversation / the replyClicked hook is not available here";
    if (why.empty() && kDialogueWindowRva == 0)   /* P26s1 fold 1 H3 */
        why = "the dialogue window (0x2132770) is not in this game's address table - whether it shows a conversation cannot be told";
    if (why.empty() && HireDoActionsHookState() != 1)   /* P26s1 fold 1 M3 */
        why = "hire.cpp's Dialogue::_doActions hook is not installed - the NPC line's actions would run a second time here";
    if (why.empty())
    {
        ::GameData* gd = (coop::GameWorldPtr() != 0) ? coop::GameWorldPtr()->gamedata.getData(m.lineSid) : 0;
        if (gd == 0) why = "the line " + m.lineSid + " is not in this game's data";
        else
        {
            const DlgGetDataFn fn = (DlgGetDataFn)(g_base + (uintptr_t)kDialogDataGetDataRva);
            line = TkGetLinePod(fn, gd);
            if (line == 0) why = "the line " + m.lineSid + " has no dialogue line object here";
        }
    }
    int called = 0, started = 0, replies = 0, forced = 0, diceLost = -1;
    void* cur = 0;
    if (why.empty())
    {
        const StartPlayerConvFn fn = (orig_startPlayerConv != 0) ? orig_startPlayerConv
                                   : (StartPlayerConvFn)(g_base + (uintptr_t)kDialogueStartPlayerConvRva);
        g_tkTell = TkTellBook();   /* a new conversation: nothing told, its first line not arrived yet (TalkSkipDoActions) */
        g_tkTaken.Forget(dlg, 0);
        g_tkApplyDlg = dlg;
        g_tkApplyStart = 1;
        TkForceOn(kTkForceFirst, dlg, line, &m);
        called = TkStartPod(fn, dlg, tgt, line, &started);
        forced = TkForceOff(&diceLost);   /* the call above returns on an engine fault too */
        g_tkApplyStart = 0;
        cur = SayReadPtr(dlg, kDlgCurLine);
        replies = TalkReplyCount(dlg);
        if (!called || !started || cur == 0 || replies <= 0)
        {
            if (cur != 0) TkEndPod(dlg);
            why = "the engine did not open the window (called=" + TkI(called) + " started=" + TkI(started) + " line="
                  + (cur != 0 ? "set" : "none") + " replies=" + TkI(replies) + ")";
        }
        else if (TkWindowDlg() != dlg && !TkShowQueuedPod(dlg))
        {
            const int closed = TkEndPod(dlg);
            why = "the line was said with replies=" + TkI(replies) + " but this game's dialogue window did not open for it, and no opening is queued (endDialogue="
                  + TkI(closed) + ")";
        }
        g_tkApplyDlg = 0;
    }
    if (!why.empty())
    {
        cooptalk::TalkMsg a;
        a.kind = cooptalk::kTalkAnswer; a.convId = m.convId; a.npcUid = m.npcUid; a.targetUid = m.targetUid; a.result = res; a.index = -1;
        const int sent = net::SendTalk(a) ? 1 : 0;
        if (res == cooptalk::kTalkAnsBusy) ++g_tkBusy; else if (res == cooptalk::kTalkAnsNoChar) ++g_tkNoChar; else ++g_tkShowFailed;
        TkLogFail("[TALK] B PROMPT conv=" + TkU(m.convId) + " npc uid=" + TkU(m.npcUid) + " -> my uid=" + TkU(m.targetUid) + " line="
              + m.lineSid + " NOT shown: " + why + " - ANSWER " + cooptalk::TalkAnswerName(res) + (sent ? " sent" : " FAILED (link down)"));
        return;
    }
    g_tkMirror.active = 1; g_tkMirror.answered = 0; g_tkMirror.peer = peer; g_tkMirror.convId = m.convId;
    g_tkMirror.npcUid = m.npcUid; g_tkMirror.targetUid = m.targetUid; g_tkMirror.dlg = dlg; g_tkMirror.me = npc;
    g_tkMirror.seen = (TkWindowDlg() == dlg) ? 1 : 0;   /* P26s1 fold 1 M5 */
    ::InterlockedExchangePointer((PVOID volatile*)&g_tkMirrorDlgAny, dlg);
    TkTellShownNote(m);
    std::vector<std::string> ids;
    TkReadStrVec(dlg, kDlgReplyBegin, kDlgReplyEnd, &ids, (int)cooptalk::kTalkMaxReplies, (int)cooptalk::kTalkMaxId);
    const int idsMatch = (ids == m.replyIds) ? 1 : 0;
    const int sameLine = (cur == line) ? 1 : 0;
    const int superset = (sameLine && !idsMatch && cooptalk::TalkIdsSuperset(ids, m.replyIds)) ? 1 : 0;   /* T-1145 fold 1 */
    if (superset) ++g_tkFirstSuperset;
    else if (!idsMatch || !sameLine) ++g_tkMismatch;
    ++g_tkShown;
    TkLog("[TALK] B PROMPT shown conv=" + TkU(m.convId) + " npc uid=" + TkU(m.npcUid) + " '" + TkNameStr(npc) + "' -> my uid="
          + TkU(m.targetUid) + " '" + TkNameStr(tgt) + "' line=" + m.lineSid + " sameLine=" + TkI(sameLine) + " replies=" + TkI(replies)
          + " (prompt " + TkI((long long)m.replyIds.size()) + ") idsMatch=" + TkI(idsMatch) + (!superset ? "" : (diceLost == 0 ? " superset=1 (the NPC's game listed a union, e.g. both bounty replies - this game's own list picks)"
             : (diceLost > 0 ? " superset=1 (a reply with a chance of its own did not pass here)" : " superset=1")))
          + " - this game's own dialogue window is open" + (g_tkMirror.seen ? "" : " (its opening is queued)") + " forced=" + TkI(forced) + " missing=" + TkI(cooptalk::TalkIdsMissing(ids, m.replyIds))
          + (idsMatch ? std::string() : TkIdsMismatch(ids, m.replyIds)));
}

/* P26 stage 4: A, after replyClicked returned - the engine's next line goes out as the next PROMPT (same convId), or this side ends.
   An end inside the call already ran TkEndOwn from the endDialogue hook (END ANSWERED). MAIN THREAD. */
static void TkAfterApply(void* dlg, const TkConv& c, int called)
{
    std::map<void*, TkConv>::iterator it = g_tkConvs.find(dlg);
    const int gone = (it == g_tkConvs.end() || it->second.convId != c.convId) ? 1 : 0;
    if (!called)   /* P26s4 fold 1 L4: a fault is a fault, also after the conversation ended inside the call */
    {
        ++g_tkApplyFault;
        TkRanForget(dlg);
        if (gone)
        {
            TkLogFail("[TALK] A conv=" + TkU(c.convId) + " seq=" + TkU(c.seq) + " replyClicked faulted (caught) after the conversation ended inside it (END already sent)");
            return;
        }
        TkEndOwn(dlg, c.me, cooptalk::kTalkEndEngine, "replyClicked faulted (caught)", 1);
        return;
    }
    if (gone)
    {
        ++g_tkApplied;
        TkLog("[TALK] A conv=" + TkU(c.convId) + " seq=" + TkU(c.seq) + " reply applied - the conversation ended inside it (END already sent: the endDialogue hook or a held line)");
        return;
    }
    ++g_tkApplied;
    {   /* P26s5 fold 2: the engine's end inside the reply is held for a held line's NPC-side part - no next PROMPT */
        unsigned int parts = 0;
        const int hh = TkHoldLast(dlg, c.convId, &parts);
        if (hh >= 0 && g_tkActHolds[(size_t)hh].endHeld)
        {
            TkLog("[TALK] A conv=" + TkU(c.convId) + " seq=" + TkU(c.seq) + " reply applied - the conversation's end is held until the answer to ACT seq="
                  + TkU(g_tkActHolds[(size_t)hh].seq) + " (no next PROMPT)");
            return;
        }
    }
    if (it->second.engineEnded)   /* P26s5 fold 3: the engine ended it inside the reply; its closing line (if any) went through the router */
    {
        const char* whyA = "the engine ended it while applying the answer (endDialogue)";
        if (TkHoldEndFor(dlg, cooptalk::kTalkEndAnswered, whyA, "the engine's end inside the applied answer (a closing line's NPC-side part waits)")) return;
        ++g_tkEndAnswered;
        TkEndOwn(dlg, c.me, cooptalk::kTalkEndAnswered, whyA, 0);
        return;
    }
    const int i = TkMarkFind(dlg);
    if (i < 0 || g_tkMarks[i].state != 2)
    {
        TkEndOwn(dlg, c.me, cooptalk::kTalkEndEngine, "the Dialogue's mark left 'open' while the reply ran", 0);
        return;
    }
    const TkConv n = it->second;
    cooptalk::TalkMsg p;
    int listed = 0;
    const int built = TkBuildPrompt(dlg, n, n.ev, &p, &listed);
    const char* why = 0;
    int reason = cooptalk::kTalkEndEngine;
    if (built == 0) why = "no next line after the reply";
    else if (built == -1) why = "the next line has no reply the target could give";
    else if (built == -2) { why = "the next line's string id is unreadable or longer than 128 bytes"; reason = cooptalk::kTalkEndNotForwardable; }
    else if (built == -3) { why = "a next reply's string id is longer than 128 bytes"; reason = cooptalk::kTalkEndNotForwardable; }
    else if (!net::SendTalk(p)) { why = "the next PROMPT could not be sent (link down)"; reason = 0; }
    if (why != 0)
    {
        ++g_tkNextUnfwd;
        TkLog("[TALK] A conv=" + TkU(c.convId) + " seq=" + TkU(c.seq) + " reply applied; next line NOT forwarded: " + why + " - this game ends its side");
        if (g_tkConvs.find(dlg) != g_tkConvs.end()
            && (reason == 0 || !TkHoldEndFor(dlg, reason, why, "this game's end (the next line is not forwarded)")))   /* P26s5 fold 2: held unless the link is down */
            TkEndOwn(dlg, c.me, reason, why, 1);
        return;
    }
    it = g_tkConvs.find(dlg);   /* the send may not keep the map as it was */
    if (it == g_tkConvs.end() || it->second.convId != c.convId) return;
    it->second.line = SayReadPtr(dlg, kDlgCurLine);
    it->second.seq = c.seq + 1;
    it->second.ranLine = 0;   /* the PROMPT says the answer was applied, and shows this line there */
    it->second.sentTick = ::GetTickCount();
    ++g_tkNextPrompt;
    const std::string rs = cooptalk::TalkRepliesText(p.replyIds, p.replyTexts);
    TkLog("[TALK] A next PROMPT sent conv=" + TkU(c.convId) + " seq=" + TkU(c.seq + 1) + " line=" + p.lineSid + " replies="
          + TkI((long long)p.replyIds.size()) + " text='" + p.npcText.substr(0, 120) + "' [" + rs + "] - no answer deadline");   /* P26s5 fold 5 */
    TkRepliesCut(p, listed, 0);
}

/* A: the ANSWER. P26 stage 4: a REPLY is applied by the engine's own reply path on THIS game's conversation - Dialogue::replyClicked(int)
   0x683360 (Read build/decomp_683360: the reply text as the target's speech, then replyClicked(string id) 0x683170 = the reply line's
   _doActions 0x67FAD0 and sayLine 0x682F10 of the next NPC line chosen among its children, decomp_683170 / decomp_683c90) with the
   index of B's reply id in this game's reply list (+0x238): the NPC answers exactly as for a local player. A reply id that is not in
   the list (0x683170 would go on from the CURRENT line - Read) or a current line that is no longer the prompted one ends this side,
   END NOT_FORWARDABLE. CLOSED / BUSY / NO_CHAR / SHOW_FAILED end this side and send END (T-858, T1914: TALKER_CLOSED - B's window
   is gone already, but the END carries the unrun list, so B refunds a paid line whose NPC-side part never ran). MAIN THREAD, K2 safe
   point, the world not blocked. */
static void TkApplyAnswer(const cooptalk::TalkMsg& m, unsigned int peer)
{
    std::map<void*, TkConv>::iterator it = g_tkConvs.begin();
    for (; it != g_tkConvs.end(); ++it) if (it->second.convId == m.convId && cooplive::SamePlayer(it->second.peer, peer, coop::LinkPeerSlot())) break;
    if (it == g_tkConvs.end())
    {
        ++g_tkAnsUnknown;
        TkLog("[TALK] A ANSWER " + std::string(cooptalk::TalkAnswerName(m.result)) + " conv=" + TkU(m.convId) + " from peer " + TkU(peer)
              + " names no open conversation here (already ended) - ignored");
        return;
    }
    void* dlg = it->first;
    const TkConv c = it->second;
    {   /* P26s5 fold 2: the conversation's end is held for a line's NPC-side part - it ends once the ACT_RESULT came */
        unsigned int parts = 0;
        const int hh = TkHoldLast(dlg, c.convId, &parts);
        if (hh >= 0 && g_tkActHolds[(size_t)hh].endHeld)
        {
            ++g_tkAnsWhileHeld;
            TkLog("[TALK] A ANSWER " + std::string(cooptalk::TalkAnswerName(m.result)) + " conv=" + TkU(c.convId)
                  + " ignored: the conversation's end is held until the answer to ACT seq=" + TkU(g_tkActHolds[(size_t)hh].seq));
            return;
        }
    }
    if (m.result != cooptalk::kTalkAnsReply)
    {
        if (m.result == cooptalk::kTalkAnsClosed) ++g_tkAnsClosed; else ++g_tkAnsOther;
        TkLog("[TALK] A ANSWER " + std::string(cooptalk::TalkAnswerName(m.result)) + " conv=" + TkU(c.convId) + " seq=" + TkU(c.seq) + " - this game ends its side");
        /* P26s4 fold 1 M2: SHOW_FAILED for a NEXT line (seq > 1: the other game had the window open) sends END ENGINE, so that
           window closes even where its game could not close it (an END for a window already closed is ignored there).
           T-858 (T1914): every other non-REPLY answer now sends END TALKER_CLOSED with the unrun list - before, none went, and a
           paid line whose ACT_RESULT was lost stayed booked on B and was never refunded (B lost 200 cats) */
        const int endB = cooptalk::TalkEndForAnswer(m.result, c.seq);
        TkEndOwn(dlg, c.me, endB, cooptalk::TalkAnswerName(m.result), 1);
        return;
    }
    ++g_tkAnsReply;
    const int live = TkLiveOwner(dlg, c.me);
    void* cur = live ? SayReadPtr(dlg, kDlgCurLine) : 0;
    int mapped = -1;
    if (live)
    {
        std::vector<std::string> ids;
        TkReadStrVec(dlg, kDlgReplyBegin, kDlgReplyEnd, &ids, 256, (int)cooptalk::kTalkMaxId);
        for (size_t k = 0; k < ids.size(); ++k) if (!m.replyId.empty() && ids[k] == m.replyId) { mapped = (int)k; break; }
    }
    if (mapped >= 0) ++g_tkAnsMapped;
    ReplyClickedFn fn = orig_replyClicked;   /* the trampoline (the detour passes A's Dialogue through anyway) */
    if (fn == 0 && kDialogueReplyClickedRva != 0 && g_base != 0) fn = (ReplyClickedFn)(g_base + (uintptr_t)kDialogueReplyClickedRva);
    const char* why = 0;
    if (!live) why = "the NPC no longer owns its Dialogue";
    else if (cur == 0 || cur != c.line) why = "the NPC's current line is no longer the prompted one";
    else if (mapped < 0) why = "the reply id is not in this game's reply list for that line";
    else if (fn == 0) why = "replyClicked 0x683360 is not in the address table";
    const std::string head = "[TALK] A ANSWER REPLY conv=" + TkU(c.convId) + " seq=" + TkU(c.seq) + " index=" + TkI(m.index) + " id=" + m.replyId
                             + " mapsTo=" + TkI(mapped);
    if (why != 0)
    {
        ++g_tkUnmapped;
        TkLog(head + " NOT applied: " + why + " - this game ends its side");
        TkEndOwn(dlg, c.me, cooptalk::kTalkEndNotForwardable, why, 1);
        return;
    }
    TkPurseNote(c.targetUid, m.purse, peer);   /* the next line's money replies are judged by the talker's purse */
    TkTalkerNote(c.targetUid, m.talker, TkFacOfPod(c.me), 0);   /* T-898: and its row conditions by the talker block */
    TkLog(head + " - applied through the engine's replyClicked (the NPC answers as for a local player)");
    g_tkApplyA = dlg;
    const int called = TkApplyReplyPod(fn, dlg, mapped);
    g_tkApplyA = 0;
    TkAfterApply(dlg, c, called);
}

/* P26 stage 5: one line's router view (no C++ object; C2712) - its actions (lektor +0x208: count +0x210, +0x218 pointers to
   {type, value} - 67fad0:712-715), its givesItem (lektor +0xA8: count +0xB0, +0xB8 array of {GameData*, int}, 16 bytes -
   67fad0:604-613) and its factionRelationEffects (the map +0x2D0: size +0x2F0, first node *(+0x308)[+0x2E8], node {next, ?,
   GameData* key, int value} - 67fad0:371-381). The action pointers are kept for the view. -1 unreadable or over the wire's caps. */
struct TkLineView
{
    int n; int types[32]; int values[32]; void* acts[32];
    int nItems; void* itemGd[16]; int itemVal[16];
    int nRels; void* relGd[16]; int relVal[16];
};

static int TkLineViewPod(const void* line, TkLineView* v)
{
    v->n = 0; v->nItems = 0; v->nRels = 0;
    __try
    {
        const char* L = (const char*)line;
        const unsigned int n = *(const unsigned int*)(L + 0x210);
        void* const* acts = *(void* const* const*)(L + 0x218);
        if (n > cooptalk::kTalkMaxActs) return -1;
        for (unsigned int i = 0; i < n; ++i)
        {
            const int* a = (const int*)acts[i];
            if (a == 0 || SayPlausiblePtr(a) == 0) return -1;
            v->types[v->n] = a[0]; v->values[v->n] = a[1]; v->acts[v->n] = acts[i]; ++v->n;
        }
        const unsigned int ni = *(const unsigned int*)(L + 0xB0);
        if (ni > cooptalk::kTalkMaxActItems) return -1;
        const char* items = ni != 0 ? *(const char* const*)(L + 0xB8) : 0;
        for (unsigned int i = 0; i < ni; ++i)
        {
            v->itemGd[i] = *(void* const*)(items + 16 * i);
            v->itemVal[i] = *(const int*)(items + 16 * i + 8);
            ++v->nItems;
        }
        const unsigned long long nr = *(const unsigned long long*)(L + 0x2F0);
        if (nr > cooptalk::kTalkMaxActRels) return -1;
        if (nr != 0)
        {
            const unsigned long long first = *(const unsigned long long*)(L + 0x2E8);
            void* const* node = *(void* const* const*)(*(const char* const*)(L + 0x308) + first * 8);
            while (node != 0)
            {
                if (v->nRels >= (int)cooptalk::kTalkMaxActRels) return -1;
                v->relGd[v->nRels] = node[2];
                v->relVal[v->nRels] = *(const int*)&node[3];
                ++v->nRels;
                node = (void* const*)node[0];
            }
        }
        return v->n;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* P26 stage 5: a GameData's stringID (TkLineSidPod's read on the GameData itself). Its length, -1 unreadable / over cap. */
static int TkGdSidPod(const void* gd, char* out, int cap)
{
    if (gd == 0) return -1;
    __try
    {
        const std::string& s = ((const ::GameData*)gd)->stringID;
        const size_t n = s.size();
        if (n > (size_t)cap) return -1;
        if (n > 0) std::memcpy(out, s.data(), n);
        return (int)n;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

static std::string TkGdSid(const void* gd)
{
    char b[cooptalk::kTalkMaxId + 1];
    const int n = TkGdSidPod(gd, b, (int)cooptalk::kTalkMaxId);
    return n > 0 ? std::string(b, (size_t)n) : std::string();
}

/* P26 stage 5: the engine's own _doActions (hire.cpp HireCallDoActions - the trampoline) on a VIEW of the line: its action list
   swapped for keep[0..nKeep) and the other side's pre-loop parts emptied.
   P26s5 fold 1: the view is a PRIVATE COPY of the line (g_tkLineCopy, kTkLineSize) - the shared line is never written. _doActions
   only READS its line (Read: build/decomp_67fad0.txt - the 19 offsets +0x18 (its address, 698: the campaignTriggers FitnessSelector)
   +0x28 +0xB0 +0xB8 +0x1D8 +0x210 +0x218 +0x230 +0x288 +0x290 +0x2A0 +0x2A8 +0x2B8 +0x2C0 +0x2C8 +0x2E8 +0x2F0 +0x308 +0x310; the
   reloads 689 / 694 / 776 / 779 / 1525 only reload local_4a8 = the line pointer), keeps no pointer to it and never compares it, so
   the copy stands for the line; the AI thread's own _doActions (hire.cpp detour_doActions runs the original off the main thread)
   meanwhile reads the untouched shared line. Pointers inside the copy (lists, strings, the relation table) still point at the
   line's own storage - read only, never freed here.
     side 0 (A, the NPC's owner): givesItem (+0xB0) and factionRelationEffects (+0x2F0) emptied - they are the target's.
     side 2 (T-478 step 3, B: one listed action alone - the bail case run from an END): both of the above emptied.
     side 1 (B, the target's owner): the dialogue's own parts emptied - locks / unlocks (+0x288 / +0x2A0 / +0x2B8, 67fad0:158-283),
       campaignTriggers (+0x28, 67fad0:675), crowdTrigger (+0x2C8, 67fad0:577) and playerInterruptionDialog (+0x310, 67fad0:367);
       A ran them. The tail call 0x2732F0 (67fad0:1786; Read, build/decomp_2732f0.txt: the line's GameData (+0x1D8) 'change AI' and
       'AI contract' references put on the NPC squad's blackboard, the dialogue's target +0x158 as the contract's party; nothing for a
       player-faction squad) runs on B's copy of the NPC too (T1979: the copy stayed 'Aimless' - the copy's AI is A's to decide).
   MAIN THREAD. 1 ran, 0 no trampoline, -1 the engine faulted, -2 the line did not read / nesting too deep. */
static int TkRunViewPod(void* dlg, void* line, void** keep, unsigned int nKeep, int side)
{
    if (line == 0 || g_tkViewDepth < 0 || g_tkViewDepth >= kTkViewDepthMax) return -2;
    char* C = g_tkLineCopy[g_tkViewDepth];
    int copied = 0;
    __try
    {
        std::memcpy(C, line, kTkLineSize);
        *(unsigned int*)(C + 0x210) = nKeep;
        *(void**)(C + 0x218) = (void*)keep;
        if (side == 0 || side == 2) { *(unsigned int*)(C + 0xB0) = 0; *(unsigned long long*)(C + 0x2F0) = 0; }
        if (side != 0)
        {
            *(unsigned int*)(C + 0x288) = 0; *(unsigned int*)(C + 0x2A0) = 0; *(unsigned int*)(C + 0x2B8) = 0;
            *(void**)(C + 0x2C8) = 0; *(void**)(C + 0x310) = 0; *(unsigned long long*)(C + 0x28) = 0;
        }
        copied = 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { copied = 0; }
    if (!copied) return -2;
    /* P26s6 fold 1: HireCallDoActions is the trampoline (hire.cpp's detour, and so S6-3, is not re-entered): the NPC-side run of a
       forwarded line gives the TALK_TO_LEADER order here, after the NPC part ran - now, or when a held part runs at its ACT_RESULT;
       never for a refused line. The view's own action list (C +0x210 / +0x218 = keep) is what is scanned. */
    void* const s6Target = (side == 0) ? TalkS6LeaderTarget(dlg, (void*)C) : 0;
    ++g_tkViewDepth;
    const int ran = HireCallDoActions(dlg, (void*)C);
    --g_tkViewDepth;
    if (s6Target != 0 && ran == 1) { ::InterlockedIncrement64(&g_s6ViewLead); TalkS6LeaderOrder(dlg, s6Target); }
    return ran;
}

/* P26s5 fold 1 (28, 67fad0:1279-1287): 1 = the character's faction (RootObject +0x10, hire.cpp kCharFactionOff) is a player
   faction (Faction +0x250 isPlayer, items.cpp kFactionIsPlayer), 0 not, -1 unreadable. */
static int TkFactionIsPlayerPod(void* c)
{
    if (c == 0) return -1;
    __try
    {
        const char* f = *(const char* const*)((const char*)c + kRootFaction);
        if (f == 0) return -1;
        return (*(void* const*)(f + 0x250) != 0) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* P26s5 fold 1: WHAT THE PLAYER IS TOLD of a refused / unavailable line - owner decision 224 (2026-09-30): exactly what single
   player shows for the same cause, otherwise nothing but the log. No reason here has a single-player display to copy:
     NO_MONEY - single player never refuses a dialogue payment: TAKE_MONEY calls Ownerships::takeMoney (vtable slot 0) and then
       shows 'Paid c.{1}' through GameWorld 0x723EF0 whenever the amount is <= 100000 (67fad0:1687-1692; DAT_14169aea8 = 100000.0f
       in the exe), with no test of the purse, and the dialogue conditions have no money test; the
       'Paid' notice would claim a payment that did not happen. The hire road already refuses a short purse silently (hire.cpp).
     LINE_DIFFERS / NO_CONV / NO_CHAR / NO_LINE / FAULT / NOT_HERE / HIRE_NOT_ASKED / UNSUPPORTED and TRADE / CHARACTER_EDITOR
       with another player's character (kTkNoticeNotAvailable) - no single-player counterpart.
   So this only logs; it is the one place a future approved notice would go. reason: an ACT_RESULT result, or kTkNoticeNotAvailable. */
static void TkRefusalNotice(int reason, int detail, const std::string& where)
{
    ++g_tkNotices;
    TkLog("[TALK] player notice: none (no single-player equivalent) reason="
          + std::string(reason == kTkNoticeNotAvailable ? "NOT_AVAILABLE" : cooptalk::TalkActResultName(reason))
          + " detail=" + TkI(detail) + " - " + where);
}

static std::string TkActsStr(const std::vector<int>& ty, const std::vector<int>& va)
{
    std::string s;
    for (size_t i = 0; i < ty.size() && i < va.size(); ++i) s += (i ? "," : "") + TkI(ty[i]) + ":" + TkI(va[i]);
    return s;
}

static std::string TkPairsStr(const std::vector<std::string>& sid, const std::vector<int>& va)
{
    std::string s;
    for (size_t i = 0; i < sid.size() && i < va.size(); ++i) s += (i ? "," : "") + sid[i] + ":" + TkI(va[i]);
    return s;
}

/* T-858, B: pay the refunds an END made due - the talker's purse moved back by what this game took for the unrun lines, once each
   (the book forgot them when it made them due). Waits while the money may not move (StoreMoneyReady: a save, a restore, no world);
   retried from TkTimeouts. Never paid into another ledger than the one the money was taken from. MAIN THREAD. */
static void TkRefundPay()
{
    if (g_tkRefundDue.empty()) return;
    std::string why;
    if (coop::StoreMoneyReady(&why) != 1) return;
    const long long base = coop::StoreMoneyBaseReads();
    std::vector<TkRefundDue> later;
    for (size_t k = 0; k < g_tkRefundDue.size(); ++k)
    {
        const TkRefundDue& d = g_tkRefundDue[k];
        const std::string what = " conv=" + TkU(d.convId) + " ACT seq=" + TkU(d.seq) + " amount=" + TkI(d.amount);
        if (d.base != base)   /* another world, store or profile was taken since the money was taken: never paid into that one */
        {
            ++g_tkRefundStale;
            TkLog("[TALK] B refund DROPPED" + what + " - the money ledger was taken anew since (another world, store or profile)");
            continue;
        }
        /* money.cpp's order: the purse moved, then pp.money written; a write that cannot be made takes it back out and the refund
           waits for the next tick */
        const int r = coop::StoreMoneyAdjust(d.amount);
        if (r == -1 && d.tries + 1 < kTkRefundTries) { TkRefundDue w = d; ++w.tries; later.push_back(w); continue; }   /* no purse now: next tick */
        if (r != 1)
        {
            ++g_tkRefundFailed;
            TkLogFail("[TALK] B refund FAILED" + what + (r == 0 ? std::string(" - the purse would pass an int") : std::string(" - no purse, after retries")));
            continue;
        }
        unsigned long long seq = 0;
        if (!coop::StoreMoneyWriteNow(&seq))
        {
            if (coop::StoreMoneyAdjust(-d.amount) == 1)   /* nothing changed: tried again next tick, at most kTkRefundTries times */
            {
                if (d.tries + 1 < kTkRefundTries) { TkRefundDue w = d; ++w.tries; later.push_back(w); continue; }
                ++g_tkRefundFailed;
                TkLogFail("[TALK] B refund FAILED" + what + " - pp.money could not be written, after retries (the money was taken back out)");
                continue;
            }
            TkLogFail("[TALK] B refund" + what + " is in the purse but pp.money could not be written nor the money taken back - the next money write carries it");
        }
        ++g_tkRefunds; g_tkRefundMoney += d.amount;
        TkLog("[TALK] B refund" + what + " - paid back: the NPC's part of that line never ran on its game (pp.money write " + TkU((unsigned int)seq) + ")");
    }
    g_tkRefundDue.swap(later);
}
/* T-858, B: an END from the NPC's game - the paid lines it lists as unrun are refunded once; the conversation's other booked lines
   ran there and are forgotten. Before the END's window checks: a window already closed here does not lose a refund. MAIN THREAD. */
static void TkRefundOnEnd(const cooptalk::TalkMsg& m, unsigned int peer)
{
    std::vector<cooptalk::TalkPaid> due;
    g_tkRefundBook.OnEnd(peer, m.convId, m.unrun, &due, TkSamePlayer());
    for (size_t k = 0; k < due.size(); ++k)
    {
        TkRefundDue d; d.convId = due[k].convId; d.seq = due[k].seq; d.amount = due[k].amount; d.base = due[k].base; d.tries = 0;
        const long long lostBefore = g_tkRefundDueLost;
        if (cooptalk::TalkPushCapped(&g_tkRefundDue, d, cooptalk::kTalkRefundDueCap, &g_tkRefundDueLost) && lostBefore == 0)   /* review LOW 3 */
            TkLogFail("[TALK] B refund LOST: " + TkI((int)cooptalk::kTalkRefundDueCap) + " refunds were already waiting for the money to be movable - the oldest went unpaid"
                      " (logged once; talkRefund dueLost counts every one)");
    }
    if (!due.empty() || !m.unrun.empty())
        TkLog("[TALK] B END conv=" + TkU(m.convId) + " lists " + TkI((int)m.unrun.size()) + " unrun ACT seq(s); " + TkI((int)due.size())
              + " of them took money here - refunds due");
    TkRefundPay();
}

// ===========================================================================================
// THE TELL (src/common/talkwire.h) - B, MAIN THREAD, the K2 safe point: a clicked reply, once the NPC's game has applied it, and a
// closing line are told to the mods that listen to the engine's public conversation functions. Only the mirrored conversation of this
// game's own character; what other characters say to each other is never told.
// ===========================================================================================
const size_t kLineNextLines = 0x1E8;   /* DialogLineData: the lines after it, 0 = none - sayLine ends a player's conversation on such a line (Read decomp_682f10:33) */

/* Dialogue::say at its public entry. 1 returned, -1 faulted (caught). No C++ object (C2712). */
static int TkTellSayPod(void* dlg, const std::string* text, void* line)
{
    __try { ((SayFn)(g_base + (uintptr_t)kDialogueSayRva))(dlg, *text, line); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* 1 = the player's conversation of dlg ends with this line, so no window shows it. No C++ object. */
static int TkTellClosesPod(const void* dlg, const void* line)
{
    __try { return (*(const int*)((const char*)dlg + kDlgConvEvent) == 1 && *(void* const*)((const char*)line + kLineNextLines) == 0) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* the line another mod took over: its own later call of the function is refused */
static void TkTakenNote(const TkMirror& mi, void* line)
{
    const int i = g_tkTaken.Remember(mi.dlg, line, mi.npcUid, mi.convId);
    if (i >= 0) g_tkTakenSid[i] = TkLineSid(line);
}

/* One tell: the call, and whether it came to this mod's own hook (cooptalk::TalkTellVerdict). Not made without that hook - the engine's
   function would run. */
static int TkTellCall(LONG kind, const TkMirror& mi, void* line, const std::string* text)
{
    void* const dlg = mi.dlg;
    if (kind == kTellActions ? HireDoActionsHookState() != 1 : (g_sayHook != 1 || kDialogueSayRva == 0 || g_base == 0)) return cooptalk::kTalkTellNone;
    g_tellNow.dlg = dlg; g_tellNow.line = line; g_tellNow.tid = ::GetCurrentThreadId(); g_tellNow.arrived = 0;
    ::InterlockedExchange(&g_tellNow.kind, kind);
    const int ran = (kind == kTellActions) ? HireCallDoActionsEntry(dlg, line) : TkTellSayPod(dlg, text, line);
    ::InterlockedExchange(&g_tellNow.kind, kTellIdle);
    const int v = cooptalk::TalkTellVerdict(ran, g_tellNow.arrived);
    if (ran != 0) ++g_tkTellCalls;
    if (v == cooptalk::kTalkTellReached) ++g_tkTellReached;
    else if (v == cooptalk::kTalkTellTaken) ++g_tkTellTaken;
    else if (v == cooptalk::kTalkTellFault) ++g_tkTellFault;
    if (kind == kTellActions) { if (v == cooptalk::kTalkTellTaken) TkTakenNote(mi, line); else g_tkTaken.Forget(dlg, line); }
    return v;
}

/* After a PROMPT's line was shown: it passes the public function from the engine's own show; one that never came to this mod's hook was
   taken over by another mod there. */
static void TkTellShownNote(const cooptalk::TalkMsg& m)
{
    if (!g_tkMirror.active || g_tkMirror.convId != m.convId || g_tkTell.shownArrived || HireDoActionsHookState() != 1) return;
    void* const line = SayReadPtr(g_tkMirror.dlg, kDlgCurLine);
    if (line == 0 || TkLineSid(line) != m.lineSid) return;
    TkTakenNote(g_tkMirror, line);
    TkLog("[TALK] B conv=" + TkU(m.convId) + " shown line=" + m.lineSid + " actions reached=" + cooptalk::TalkTellName(cooptalk::kTalkTellTaken));
}

/* The late calls refused since the last safe point (TalkTellLateCall runs on any thread), one line for each line taken over. MAIN THREAD. */
static void TkTellLateDrain()
{
    if (g_tkTaken.used == 0) return;
    for (int i = 0; i < cooptalk::kTalkTakenRows; ++i)
    {
        const LONG n = ::InterlockedExchange(&g_tkTaken.r[i].calls, 0);
        if (n == 0) continue;
        g_tkTellLate += n;
        TkLog("[TALK] B late call refused: line=" + g_tkTakenSid[i] + " npc uid=" + TkU(g_tkTaken.r[i].npcUid) + " conv=" + TkU(g_tkTaken.r[i].convId) + " calls=" + TkI(n)
              + " - another mod took the line over and calls on only now; nothing of it runs here");
    }
}

/* 1 = the mirrored conversation is live here with this game's own character in it: the only one ever told. */
static int TkTellLive(const TkMirror& mi)
{
    ::Character* const own = FindSpawned(mi.targetUid);
    return (TkMirrorLive(mi) && own != 0 && net::IsUidMine(mi.targetUid) && TkHandIs(mi.dlg, own)) ? 1 : 0;
}

/* After a tell: 1 = still the same open conversation with the same two characters. */
static int TkTellStill(const TkMirror& mi, const void* own)
{
    return (g_tkMirror.active && g_tkMirror.convId == mi.convId && g_tkMirror.dlg == mi.dlg && (const void*)FindSpawned(mi.targetUid) == own && TkTellLive(mi)) ? 1 : 0;
}

/* 1 = the selling guard holds a line with 41 back (cooptalk::TalkTellSellHeld): no other mod is told of it. TkSellOpenLocal asks the same
   question again at the END and says who is in the way. */
static int TkTellSellHeldNow(const TkMirror& mi, const cooptalk::TalkMsg& m)
{
    ::Character* const npc = FindSpawned(mi.npcUid);
    ::Character* const own = FindSpawned(mi.targetUid);
    if (npc == 0 || own == 0 || !TkTellLive(mi)) return 0;   /* nothing is told then either */
    unsigned int listed[kSellRowsCap];
    int nListed = 0;
    unsigned int firstOut = 0;
    const Ogre::Vector3 at = npc->worldPosition();
    const int notOwn = SellRowsNotOwnNear(own, at.x, at.z, listed, kSellRowsCap, &nListed, &firstOut);
    if (!cooptalk::TalkTellSellHeld(1, notOwn)) return 0;
    ++g_tkTellSellHeld;
    TkLog("[TALK] B conv=" + TkU(m.convId) + " selling line=" + m.lineSid + " not told to other mods at " + cooptalk::TalkKindName(m.kind) + ": notOwnNear=" + TkI(notOwn)
          + " (first uid " + TkU(firstOut) + ") - the whole selling window is refused here");
    return 1;
}

/* this game's own line object of a line id, 0 none */
static void* TkTellLineObj(const std::string& sid)
{
    if (sid.empty() || kDialogDataGetDataRva == 0 || g_base == 0 || coop::GameWorldPtr() == 0) return 0;
    ::GameData* const gd = coop::GameWorldPtr()->gamedata.getData(sid);
    return gd != 0 ? TkGetLinePod((DlgGetDataFn)(g_base + (uintptr_t)kDialogDataGetDataRva), gd) : 0;
}

/* The reply this game's player clicked, at a message of its conversation: kept waiting, told, or never told (cooptalk::TalkTellReplyStep).
   checksOk 0: the reply's own ACT is refused here. */
static void TkTellReply(const TkMirror& mi, const cooptalk::TalkMsg& m, int checksOk)
{
    if (g_tkTell.replyState != cooptalk::kTalkTellWaits || g_tkTell.convId != m.convId) return;
    void* const line = TkTellLineObj(g_tkTell.replySid);
    TkLineView v;
    v.n = 0; v.nItems = 0; v.nRels = 0;
    const int reads = (line != 0 && TkLineViewPod(line, &v) >= 0) ? 1 : 0;
    const int namesReply = (m.lineSid == g_tkTell.replySid) ? 1 : 0;
    int step = cooptalk::TalkTellReplyStep(g_tkTell.replyState, m.kind, namesReply, reads ? cooptalk::TalkLineSendsAct(v.types, v.n, v.nItems, v.nRels) : 1,
                                           checksOk, m.reason, (!m.lineSid.empty() || m.endsType != 0) ? 1 : 0);
    if (step == cooptalk::kTalkTellWaits) return;
    const char* why = "the NPC's game did not apply it, or it was refused";
    if (step == cooptalk::kTalkTellReached && (!reads || !TkTellLive(mi))) { step = cooptalk::kTalkTellDropped; why = "the line or the mirrored conversation is not here"; }
    g_tkTell.replyState = step;   /* before the call: told once, whatever the call brings */
    if (step == cooptalk::kTalkTellDropped)
    {
        ++g_tkTellDropped;
        TkLog("[TALK] B conv=" + TkU(m.convId) + " reply line=" + g_tkTell.replySid + " not told to other mods at " + cooptalk::TalkKindName(m.kind) + ": " + why);
        return;
    }
    g_tkTell.replyState = TkTellCall(kTellActions, mi, line, 0);
    TkLog("[TALK] B conv=" + TkU(m.convId) + " told other mods at " + cooptalk::TalkKindName(m.kind) + ": reply line=" + g_tkTell.replySid + " actions reached="
          + cooptalk::TalkTellName(g_tkTell.replyState));
}

/* the reply is the line the selling guard holds back: it is never told */
static void TkTellDropReply(const cooptalk::TalkMsg& m)
{
    if (g_tkTell.replyState != cooptalk::kTalkTellWaits || g_tkTell.convId != m.convId || g_tkTell.replySid != m.lineSid) return;
    g_tkTell.replyState = cooptalk::kTalkTellDropped;
    ++g_tkTellDropped;
}

/* A closing line, in the engine's own order (Read decomp_682f10, 682e80): endDialogue, the line said (its bubble text), its actions. So a
   window another mod opens at the line is not closed again by the conversation's end. The Dialogue stays usable after endDialogue: it
   belongs to its character, and the call clears the event, the current line and the bubble but neither the speaker (+0x150) nor the target
   (+0x158) (Read decomp_673da0); the line belongs to the game's data; the engine itself goes on with both. The mirror stays on record
   (closed 1) until the END; what another mod ends inside a call is over already, no CLOSED goes out. What came of the actions. */
static int TkTellClosing(const TkMirror& mi, const cooptalk::TalkMsg& m, void* line)
{
    if (line == 0 || !TkTellLive(mi))
    {
        ++g_tkTellDropped;
        TkLog("[TALK] B conv=" + TkU(m.convId) + " closing line=" + m.lineSid + " not told to other mods at " + cooptalk::TalkKindName(m.kind) + ": "
              + (line == 0 ? "the line is not in this game's data" : "the mirrored conversation is not here"));
        return cooptalk::kTalkTellDropped;
    }
    const std::string text = g_tkTell.sayText;
    const int haveText = g_tkTell.haveText;
    g_tkTell.closeSid = m.lineSid; g_tkTell.closeState = cooptalk::kTalkTellDropped;   /* before the calls: told once */
    void* const was = g_tkApplyDlg;
    g_tkApplyDlg = mi.dlg;
    if (!TkTellClosed(mi) && TkEndPod(mi.dlg)) { g_tkTell.convId = mi.convId; g_tkTell.closed = 1; ++g_tkTellClosedFirst; }
    const int said = TkTellLive(mi) ? TkTellCall(kTellSay, mi, line, &text) : cooptalk::kTalkTellDropped;
    const int acts = TkTellLive(mi) ? TkTellCall(kTellActions, mi, line, 0) : cooptalk::kTalkTellDropped;
    g_tkApplyDlg = was;
    g_tkTell.closeState = acts;
    TkLog("[TALK] B conv=" + TkU(m.convId) + " told other mods at " + cooptalk::TalkKindName(m.kind) + ": closing line=" + m.lineSid + " windowClosedFirst=" + TkI(TkTellClosed(mi)) + " speech reached="
          + cooptalk::TalkTellName(said) + (haveText ? " text='" + text.substr(0, 80) + "'" : std::string(" (no bubble text came: told with none)"))
          + " actions reached=" + cooptalk::TalkTellName(acts));
    return acts;
}

/* The line an ACT / END is about, told if it is due: its state (cooptalk::TalkTellRuns: may its effects or window run here). */
static int TkTellLineState(const TkMirror& mi, const cooptalk::TalkMsg& m, void* line, int closes)
{
    const int isReply = (g_tkTell.convId == m.convId && !m.lineSid.empty() && m.lineSid == g_tkTell.replySid) ? 1 : 0;
    const int shown = (line != 0 && SayReadPtr(mi.dlg, kDlgCurLine) == line) ? 1 : 0;
    switch (cooptalk::TalkTellLineOf(m.lineSid.empty() ? 0 : 1, isReply, m.lineSid == g_tkTell.closeSid ? 1 : 0, shown, closes))
    {
    case cooptalk::kTalkTellLineReply:   TkTellReply(mi, m, 1); return g_tkTell.replyState;
    case cooptalk::kTalkTellLineTold:    return g_tkTell.closeState;
    case cooptalk::kTalkTellLineShown:   return g_tkTell.shownArrived ? cooptalk::kTalkTellReached : cooptalk::kTalkTellTaken;
    case cooptalk::kTalkTellLineClosing: return TkTellClosing(mi, m, line);
    default:
        if (m.kind == cooptalk::kTalkAct)   /* never told twice: its window tells it */
            TkLog("[TALK] B conv=" + TkU(m.convId) + " line=" + m.lineSid + " not told to other mods before its effects: a line with replies passes the public function when its window shows, after this ACT");
        return cooptalk::kTalkTellNone;
    }
}

/* At the END, before the mirror goes: the reply still waiting, then the line the END names - a line with 41 only when the selling guard
   lets its window open. 1 = the engine's own window of that line (endsType) may open here. A conversation another mod ends inside the call is this game's own end already: no CLOSED goes out. */
static int TkTellOnEnd(const TkMirror& mi, const cooptalk::TalkMsg& m)
{
    void* const was = g_tkApplyDlg;
    g_tkApplyDlg = mi.dlg;
    if (m.lineSid != g_tkTell.replySid) TkTellReply(mi, m, 1);
    int state = cooptalk::kTalkTellNone;
    if (m.endsType == 41 && TkTellSellHeldNow(mi, m)) TkTellDropReply(m);
    else state = TkTellLineState(mi, m, TkTellLineObj(m.lineSid), cooptalk::TalkTellEndCloses(m.reason));
    g_tkApplyDlg = was;
    if (cooptalk::TalkTellRuns(state)) return 1;
    if (m.endsType != 0)
    {
        ++g_tkTellHeldWindow;
        TkLog("[TALK] B END endsType=" + TkI(m.endsType) + " conv=" + TkU(m.convId) + " line=" + m.lineSid + " - another mod took the line over: the game's own window does not open here");
    }
    return 0;
}

/* P26 stage 5: B - an ACT: the TARGET-side part of one line of the mirrored conversation, applied to this game's own character with
   the engine's own code - _doActions on THIS game's copy of the same line (looked up by its string id), viewed down to exactly the
   ACT's parts (TkRunViewPod side 1), on the NPC copy's Dialogue, whose conversation target is this game's character while the
   mirrored window is open (TkHandIs) - and hire.cpp's owner-applied hire road for 3 / 18. Answered with ACT_RESULT.
   Refused (nothing applied): the NPC copy or the character is not there / not ours (NO_CHAR), no mirrored window of that
   conversation with that character (NO_CONV), the line is not in this game's data (NO_LINE), its target-side part differs from the
   ACT's (LINE_DIFFERS), the line's TAKE_MONEY total - a hire's price - is more than this game's purse (NO_MONEY: the engine's own
   takeMoney would refuse silently while _doActions still says 'Paid'). Money and items are made only here (A never ran them), so
   nothing is made twice; a refusal makes nothing. Other mods are told of a reply or a closing line after every check and before any effect
   (THE TELL): one that takes it over leaves nothing to run here, and the answer is TAKEN; after the tell the conversation, the carried
   person and the purse are checked again, since another mod's code ran. An NPC line with replies is not told here: its window comes with
   the PROMPT after this ACT and tells it then, after its effects. MAIN THREAD (the K2 drain). */
/* The checks that another mod's code can change (cooptalk::TalkActGate), read now: before the line is told and again after. carriedType: the
   line's carried-person action, 0 none. */
static void TkActGateNow(const cooptalk::TalkMsg& m, ::Character* tgt, int taken, int live, int take, int carriedType, int after, cooptalk::TalkMsg* r, std::string* why)
{
    const unsigned int carries = carriedType != 0 ? CarryingUidOf(m.targetUid) : 0u;
    int money = 0;
    const int reads = live ? TkPurseMoneyPod(tgt, &money) : 0;
    const int g = cooptalk::TalkActGate(taken, live, carriedType != 0 ? 1 : 0, cooptalk::TalkCarriedApplyOk(m.carriedUid, carries), reads, take, money);
    r->moneyBefore = (reads && g != cooptalk::kTalkActNoCarry) ? money : -1;   /* the money the line itself starts from */
    if (g == cooptalk::kTalkActApplied) return;
    r->result = g;
    if (g == cooptalk::kTalkActTaken) return;
    if (g == cooptalk::kTalkActNoConv) *why = "another mod closed the conversation when it was told of the line";
    else if (g == cooptalk::kTalkActNoCarry)
    {
        r->detail = carriedType;
        *why = "the NPC's game saw our character carry uid " + TkU(m.carriedUid) + ", here it carries " + (carries ? "uid " + TkU(carries) : std::string("nobody"));
    }
    else if (g == cooptalk::kTalkActNotHere) *why = "this game's purse does not read";
    else { r->detail = 8; *why = "the line takes " + TkI(take) + " cats and this game's purse holds " + TkI(money); }
    if (after) *why += " (after other mods were told of the line)";
}

static void TkApplyAct(const cooptalk::TalkMsg& m, unsigned int peer)
{
    ++g_tkActRecv;
    cooptalk::TalkMsg r;
    r.kind = cooptalk::kTalkActResult; r.convId = m.convId; r.npcUid = m.npcUid; r.targetUid = m.targetUid; r.seq = m.seq;
    r.result = cooptalk::kTalkActApplied;
    std::string why;
    ::Character* npc = FindSpawned(m.npcUid);
    ::Character* tgt = FindSpawned(m.targetUid);
    void* dlg = 0;
    void* line = 0;
    if (npc == 0 || !net::UidOwnedByPeer(m.npcUid, peer)) { r.result = cooptalk::kTalkActNoChar; why = "no copy of that NPC from the sending game here"; }
    else if (tgt == 0 || !net::IsUidMine(m.targetUid)) { r.result = cooptalk::kTalkActNoChar; why = "the addressed character is not this game's"; }
    else if (!g_tkMirror.active || !cooplive::SamePlayer(g_tkMirror.peer, peer, coop::LinkPeerSlot()) || g_tkMirror.convId != m.convId || g_tkMirror.me != (void*)npc
             || (dlg = TkDialogueOf(npc)) == 0 || dlg != g_tkMirror.dlg || !TkHandIs(dlg, tgt))
    { r.result = cooptalk::kTalkActNoConv; why = "no mirrored window of that conversation is open here with that character"; }
    else if (HireDoActionsHookState() != 1 || kDialogDataGetDataRva == 0 || g_base == 0)
    { r.result = cooptalk::kTalkActNotHere; why = "hire.cpp's _doActions hook or DialogDataManager::getData is not available here"; }
    const TkMirror told = g_tkMirror;
    if (why.empty() && m.lineSid != g_tkTell.replySid)   /* another line's part: the NPC's game applied the reply before it */
    {
        TkTellReply(told, m, 1);
        if (!TkTellStill(told, tgt)) { r.result = cooptalk::kTalkActNoConv; why = "another mod closed the conversation when it was told of the reply"; }
    }
    if (why.empty())
    {
        ::GameData* gd = (coop::GameWorldPtr() != 0) ? coop::GameWorldPtr()->gamedata.getData(m.lineSid) : 0;
        if (gd != 0) line = TkGetLinePod((DlgGetDataFn)(g_base + (uintptr_t)kDialogDataGetDataRva), gd);
        if (line == 0) { r.result = cooptalk::kTalkActNoLine; why = "the line " + m.lineSid + " is not in this game's dialogue data"; }
    }
    TkLineView v;
    v.n = 0; v.nItems = 0; v.nRels = 0;
    if (why.empty() && TkLineViewPod(line, &v) < 0) { r.result = cooptalk::kTalkActNoLine; why = "this game's copy of the line does not read"; }
    int hireType = 0, take = 0, unsupported = 0, firstUnsup = 0, carried = 0, noCarry = 0, carriedType = 0, carriedEngine = 0, surrender = 0;
    unsigned int nKeep = 0, ownCarried = 0;
    if (why.empty())
    {
        std::vector<int> ty, va, iv, rv;
        std::vector<std::string> is, rs;
        for (int i = 0; i < v.n; ++i)
        {
            const int side = cooptalk::TalkActSide(v.types[i]);
            if (side == cooptalk::kTalkSideNpc || cooptalk::TalkActEndsTalk(v.types[i])) continue;   /* 1 / 11: never sent (P26s5 fold 1) */
            ty.push_back(v.types[i]); va.push_back(v.values[i]);
            if (side == cooptalk::kTalkSideHire && hireType == 0) hireType = v.types[i];
        }
        for (int i = 0; i < v.nItems; ++i) { is.push_back(TkGdSid(v.itemGd[i])); iv.push_back(v.itemVal[i]); }
        for (int i = 0; i < v.nRels; ++i) { rs.push_back(TkGdSid(v.relGd[i])); rv.push_back(v.relVal[i]); }
        if (ty != m.actTypes || va != m.actValues || is != m.itemSids || iv != m.itemValues || rs != m.relSids || rv != m.relValues)
        {
            r.result = cooptalk::kTalkActLineDiffers;
            why = "this game's copy of the line has another target-side part: acts=[" + TkActsStr(ty, va) + "] items=[" + TkPairsStr(is, iv)
                  + "] rels=[" + TkPairsStr(rs, rv) + "]";
        }
    }
    if (why.empty())
    {
        for (int i = 0; i < v.n; ++i)
        {
            const int side = cooptalk::TalkActSide(v.types[i]);
            if (side == cooptalk::kTalkSideNpc || cooptalk::TalkActEndsTalk(v.types[i])) continue;   /* P26s5 fold 1 */
            if (v.types[i] == 8) { take += v.values[i]; if (hireType != 0) continue; }   /* with a hire in the line it is the price (HoldLine's rule) */
            if (side == cooptalk::kTalkSideApply)
            {
                g_tkActView[nKeep++] = v.acts[i];
                if (cooptalk::TalkActChainsTalkers(v.types[i])) ++surrender;   /* T-478 step 4: 47 runs here, on our own characters */
            }
            else if (side == cooptalk::kTalkSideRefuse) { ++unsupported; if (firstUnsup == 0) firstUnsup = v.types[i]; }
            else if (side == cooptalk::kTalkSideCarried)
            {   /* the person our own character carries must be the one the NPC's game saw it carry */
                if (carriedType == 0) { carriedType = v.types[i]; ownCarried = CarryingUidOf(m.targetUid); }
                if (!cooptalk::TalkCarriedApplyOk(m.carriedUid, ownCarried)) { noCarry = 1; continue; }
                ++carried;
                if (cooptalk::TalkCarriedTalkerEngine(v.types[i], net::IsUidMine(ownCarried) ? 1 : 0))
                { g_tkActView[nKeep++] = v.acts[i]; ++carriedEngine; }
            }
        }
        TkActGateNow(m, tgt, 0, 1, take, carriedType, 0, &r, &why);
    }
    int ran = 0, hired = 0, taken = 0;
    std::string hireWhy;
    if (why.empty() && (nKeep > 0 || v.nItems > 0 || v.nRels > 0 || hireType != 0 || carried > 0))   /* a line of unsupported parts alone is refused below, never told */
    {
        int sells = 0;
        for (int i = 0; i < v.n; ++i) if (v.types[i] == 41) sells = 1;   /* its window comes with the END; other mods hear of the line here */
        if (sells && TkTellSellHeldNow(told, m)) TkTellDropReply(m);
        else
        {
            taken = cooptalk::TalkTellRuns(TkTellLineState(told, m, line, TkTellClosesPod(dlg, line))) ? 0 : 1;
            TkActGateNow(m, tgt, taken, TkTellStill(told, tgt), take, carriedType, 1, &r, &why);
            if (taken) ++g_tkTellHeldAct;
            if (r.result == cooptalk::kTalkActNoCarry) noCarry = 1;
        }
    }
    if (why.empty() && !taken)
    {
        if (nKeep > 0 || v.nItems > 0 || v.nRels > 0)
        {
            if (surrender) CapChainCountBegin();
            ran = TkRunViewPod(dlg, line, g_tkActView, nKeep, 1);
            if (surrender)
            {   /* T-478 step 4: the engine's case chained our characters in range with this game's copy of the NPC as owner; each one's
                   MSG_SLAVE (state 1, ownerUid = the NPC) is marked by the capture hook and brings the NPC's game's copies to it */
                unsigned int su[8] = { 0 };
                const int nCh = CapChainCountEnd(su, 8);
                const std::string split = CapChainCountSplit();
                std::string list;
                for (int k = 0; k < nCh && k < 8; ++k) list += (list.empty() ? "" : ",") + TkU(su[k]);
                ++g_t478SurrRan;
                g_t478SurrChained += nCh;
                const std::string head = "[TALK] B surrender (47) line=" + m.lineSid;
                const int skipped = CapSurrenderSkips((void*)npc, (void*)tgt, su, nCh, head);   /* fold 2: one SKIPPED line each */
                if (skipped > 0) g_t478SurrSkipped += skipped;
                if (split.find(" held=0 ") == std::string::npos) ++g_t478SurrHeld;
                TkLog(head + " ran=" + TkI(ran) + " on our own characters: chained=" + TkI(nCh)
                      + " uids=[" + list + "] owner npcUid=" + TkU(m.npcUid) + " chainCalls[" + split + "] skippedListed=" + TkI(skipped)
                      + (nCh == 0 ? std::string(" - nothing of ours chained (each skipped character is listed above)") : std::string(" - MSG_SLAVE carries each to the other games")));
            }
            if (ran != 1)
            {
                r.result = cooptalk::kTalkActFault;
                why = std::string("the engine's _doActions ") + (ran == -1 ? "faulted" : (ran == 0 ? "has no trampoline" : "could not view the line"));
            }
            else ++g_tkActLinesRun;
        }
        if (why.empty() && hireType != 0)
        {
            hired = HireForTalk(m.npcUid, m.targetUid, take, hireType, &hireWhy);
            if (!hired) { r.result = cooptalk::kTalkActHireNotAsked; r.detail = hireType; why = "the hire was not asked: " + hireWhy; }
        }
        if (why.empty() && nKeep == 0 && v.nItems == 0 && v.nRels == 0 && hireType == 0 && carried == 0)
        {
            r.result = cooptalk::kTalkActUnsupported; r.detail = firstUnsup;
            why = "no part of the line is one the router applies (type " + TkI(firstUnsup) + ")";
        }
        if (why.empty() && carried > 0)
        {   /* our character gives the person to the NPC: it lets go when the NPC's own game says the NPC carries it */
            CarryHandOverNote(ownCarried, m.targetUid, m.npcUid);
            ++g_tkCarriedApplied;
            g_tkCarriedTalkerEngine += carriedEngine;
        }
    }
    if (!why.empty() && m.lineSid == g_tkTell.replySid) TkTellReply(told, m, 0);   /* refused here: the reply is never told */
    if (noCarry) ++g_tkCarriedNoCarry;
    int after = 0;
    if (r.moneyBefore >= 0 && TkPurseMoneyPod(tgt, &after)) r.moneyAfter = after;
    if (npc != 0) TkTalkerFill(&r, npc);   /* T-898: the talker block after the act (the line's 35 runs here) */
    const int parts = (ran == 1 ? (int)nKeep - carriedEngine + v.nItems + v.nRels : 0) + hired + (why.empty() && !taken ? carried : 0);
    r.anyApplied = (ran == -1) ? cooptalk::kTalkAnyUnknown : (parts > 0 ? cooptalk::kTalkAnyYes : cooptalk::kTalkAnyNone);   /* P26s5 fold 1 */
    r.applied = parts > 255 ? 255 : parts;
    r.unsupported = unsupported > 255 ? 255 : unsupported;
    if (r.result == cooptalk::kTalkActApplied) ++g_tkActApplied; else if (!taken) ++g_tkActRefused;
    if (r.result == cooptalk::kTalkActFault) ++g_tkActFault;
    if (hired) ++g_tkActHires;
    g_tkActUnsupported += unsupported;
    {   /* T-858: a line that took money is booked, so an END listing it as unrun gives it back (talkrefund.h) */
        const int owed = cooptalk::TalkRefundAmount(r.result == cooptalk::kTalkActApplied, r.moneyBefore, r.moneyAfter, m.actTypes, m.actValues);
        const int noted = owed > 0 ? g_tkRefundBook.Note(peer, m.convId, m.seq, owed, coop::StoreMoneyBaseReads(), TkSamePlayer()) : 0;
        if (noted >= 1) ++g_tkPaidBooked;
        if (noted == 2)   /* review LOW 1: an older booking with the same numbers (the other game restarted without a link end) - the newest payment wins */
            TkLog("[TALK] B ACT seq=" + TkU(m.seq) + " conv=" + TkU(m.convId) + " booked OVER an older booking with the same numbers (the other game restarted?) - the newest payment ("
                  + TkI(owed) + ") is the one refunded");
    }
    const int sent = net::SendTalk(r) ? 1 : 0;
    TkLog("[TALK] B ACT seq=" + TkU(m.seq) + " conv=" + TkU(m.convId) + " line=" + m.lineSid + " acts=[" + TkActsStr(m.actTypes, m.actValues)
          + "] items=[" + TkPairsStr(m.itemSids, m.itemValues) + "] rels=[" + TkPairsStr(m.relSids, m.relValues) + "] -> "
          + cooptalk::TalkActResultName(r.result) + (why.empty() ? std::string("") : " - " + why)
          + " applied=" + TkI(r.applied) + " unsupported=" + TkI(unsupported) + (firstUnsup ? " (first type " + TkI(firstUnsup) + ")" : std::string(""))
          + (taken ? " - another mod took the line over: none of it runs here, no money moves" : "")
          + " hire=" + TkI(hired) + (carried && !taken ? " carried person uid=" + TkU(ownCarried) + " handed to the NPC (engine case run here: "
                                               + TkI(carriedEngine) + ")" : std::string(""))
          + " anyApplied=" + TkI(r.anyApplied) + " purse " + TkI(r.moneyBefore) + " -> " + TkI(r.moneyAfter)
          + " char=" + (tgt != 0 ? TkNameStr(tgt) : std::string("?")) + "; ACT_RESULT " + (sent ? "sent" : "NOT sent (link down)"));
    if (!cooptalk::TalkActGoesOn(r.result))   /* P26s5 fold 1: this game's player is the one in the conversation */
        TkRefusalNotice(r.result, r.detail, "B: the other player's NPC's line " + m.lineSid + " was refused here");
}

/* A, a carried-person line whose engine case does not run here: the NPC's two orders from that case (67fad0:1675-1682) - take the
   person (0xD5, sixth argument 1), then cage it (0x70, sixth argument 0), both with issueOrder's own seventh argument
   (*AddOrderArgGlobal, as at 0x6823DB) - on this game's view of the person the other player's character carries. No C++ object
   (C2712). 1 given, 0 faulted. */
const int kTkTaskTakeCarried = 0xD5;
const int kTkTaskCagePerson = 0x70;
static int TkTakeOrdersPod(void* npc, void* person)
{
    const S6AddOrderFn ao = (S6AddOrderFn)(g_base + (uintptr_t)kS6AddOrderRva);
    __try
    {
        const unsigned long long a7 = *(const unsigned long long*)(g_base + (uintptr_t)kS6AddOrderArgRva);
        ao(npc, 0, kTkTaskTakeCarried, person, 0, 1, a7);
        ao(npc, 0, kTkTaskCagePerson, person, 0, 0, a7);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* A: the take of a carried-person line, after the other game answered APPLIED (it paid its player and marked the hand-over). The
   NPC must still be this game's; the person is whoever this game knows by the uid the ACT named. MAIN THREAD (the K2 drain). */
static void TkTakeCarried(unsigned int npcUid, unsigned int personUid, unsigned int convId, unsigned int seq)
{
    std::string why;
    ::Character* const npc = FindSpawned(npcUid);
    ::Character* const person = FindSpawned(personUid);
    if (g_base == 0 || kS6AddOrderRva == 0 || kS6AddOrderArgRva == 0) why = "issueOrder is not in this game's address table";
    else if (npc == 0 || !net::IsUidMine(npcUid)) why = "the NPC is not this game's any more";
    else if (person == 0) why = "the carried person is not loaded here";
    else if (!TkTakeOrdersPod(npc, person)) { ++g_tkTakeFault; why = "the engine's issueOrder faulted"; }
    if (why.empty()) ++g_tkTakeOrders; else ++g_tkTakeRefused;
    TkLog("[TALK] A conv=" + TkU(convId) + " ACT seq=" + TkU(seq) + " carried person uid=" + TkU(personUid) + " NPC uid=" + TkU(npcUid)
          + (why.empty() ? std::string(" - the NPC is ordered to take the person and cage it (the engine's own two orders)")
                         : " - NO take orders: " + why));
}

/* T-858 TEST-ONLY lever `talktest actresultdrop` (TalkActResultDropArm): 1 = the NEXT ACT_RESULT for a paid line (APPLIED, the
   talker's purse down) is thrown away here, once - its held NPC-side part stays held, so the conversation's END lists it as unrun
   and the talker's game refunds it. MAIN THREAD. */
static int g_tkActResDropArmed = 0;
static long long g_tkActResDropped = 0;
static int TkActResDropTake(const cooptalk::TalkMsg& m, unsigned int peer)
{
    if (!g_tkActResDropArmed || m.result != cooptalk::kTalkActApplied || m.moneyBefore < 0 || m.moneyAfter < 0 || m.moneyAfter >= m.moneyBefore) return 0;
    g_tkActResDropArmed = 0;
    ++g_tkActResDropped;
    TkLog("[TALK] A ACT_RESULT seq=" + TkU(m.seq) + " conv=" + TkU(m.convId) + " from peer " + TkU(peer) + " their purse " + TkI(m.moneyBefore) + " -> "
          + TkI(m.moneyAfter) + " DROPPED by talktest actresultdrop (TEST-ONLY, one-shot): the line's NPC-side part stays held - the END lists it as unrun");
    return 1;
}

/* P26 stage 5: A - the other game's answer to an ACT.
   P26s5 fold 1: the line's NPC-side part was HELD (TalkDeferTargetActs) until this answer. APPLIED runs it now through the engine's
   own _doActions (TkRunViewPod side 0) - and a line with TRADE / CHARACTER_EDITOR (1 / 11) then ends the conversation; ANY refusal
   runs none of it and ends the conversation on both games (END ENGINE): never an NPC half done (a bribe: no money taken, the guard
   does not stand down either). TAKEN (another mod on the talker's game took the line over) runs none of it and ends nothing: the
   conversation goes on, and an end the engine itself made waiting runs. A conversation already over when the answer comes runs nothing
   (logged). MAIN THREAD (K2 drain). */
static void TkApplyActResult(const cooptalk::TalkMsg& m, unsigned int peer)
{
    if (m.result == cooptalk::kTalkActApplied) ++g_tkActResOk; else if (m.result == cooptalk::kTalkActTaken) ++g_tkActResTaken; else ++g_tkActResRefused;
    ::Character* copy = FindSpawned(m.targetUid);
    int here = -1;
    if (copy != 0 && !TkPurseMoneyPod(copy, &here)) here = -1;
    if (m.moneyAfter >= 0 && net::UidOwnedByPeer(m.targetUid, peer) && TkTalkerInConv(m.targetUid))
        TkPurseNote(m.targetUid, m.moneyAfter, peer);   /* the talker's purse after the act; a talk already over keeps none */
    const int talkerOpen = (net::UidOwnedByPeer(m.targetUid, peer) && TkTalkerInConv(m.targetUid)) ? 1 : 0;
    const int ownOpen = (talkerOpen && TkTalkerConvOpen(m.convId, peer, m.targetUid)) ? 1 : 0;   /* T-898 review LOW-2: THIS result's conversation */
    if (cooptalk::TalkTalkerNoteRule(cooptalk::kTalkActResult, talkerOpen, ownOpen) == cooptalk::kTalkerNoteTake)
        TkTalkerNote(m.targetUid, m.talker, TkFacOfPod(FindSpawned(m.npcUid)), 1);   /* T-898: the block after the act replaces its keys */
    else if (talkerOpen) ++g_tkTalkerLateSkipped;   /* a late result of an earlier conversation: the open one's block stays */
    int hi = -1;
    for (size_t k = 0; k < g_tkActHolds.size(); ++k)
        if (g_tkActHolds[k].seq == m.seq && cooplive::SamePlayer(g_tkActHolds[k].peer, peer, coop::LinkPeerSlot()) && g_tkActHolds[k].convId == m.convId) { hi = (int)k; break; }
    TkActHold h;
    std::memset(&h, 0, sizeof(h));
    if (hi >= 0) { h = g_tkActHolds[(size_t)hi]; g_tkActHolds.erase(g_tkActHolds.begin() + hi); }
    if (hi >= 0 && ownOpen && h.rankFac != 0)   /* T-898 review LOW-4: a result with no rank undoes this ACT's guess */
    {
        int kept = 0;
        void* kf = 0;
        if (!TkTalkerFind(m.targetUid, cooptalk::kTalkerRank, &kept, &kf) || kf != h.rankFac) kept = cooptalk::kTalkerAbsent;
        const int back = cooptalk::TalkTalkerUndoGuess(h.rankBefore, h.rankAfter, kept, m.talker[cooptalk::kTalkerRank]);
        if (back != cooptalk::kTalkerAbsent)
        {
            cooptalk::TalkMsg nv;
            nv.talker[cooptalk::kTalkerRank] = back;
            TkTalkerNote(m.targetUid, nv.talker, h.rankFac, 1);
            ++g_tkTalkerGuessUndone;
            TkLog("[TALK] A ACT_RESULT seq=" + TkU(m.seq) + " conv=" + TkU(m.convId) + " carries no rank: the talker's saved rank goes back " + TkI(h.rankAfter)
                  + " -> " + TkI(back) + " (the ACT's guess undone)");
        }
    }
    std::map<void*, TkConv>::iterator it = (hi >= 0) ? g_tkConvs.find(h.dlg) : g_tkConvs.end();
    const int live = (it != g_tkConvs.end() && it->second.convId == h.convId && cooplive::SamePlayer(it->second.peer, peer, coop::LinkPeerSlot()) && TkLiveOwner(h.dlg, h.me)) ? 1 : 0;
    const int applied = (m.result == cooptalk::kTalkActApplied) ? 1 : 0;
    const int goesOn = cooptalk::TalkActGoesOn(m.result);   /* APPLIED or TAKEN */
    std::string what;
    if (hi < 0) what = "names no held line here (dropped at the cap, or the link was lost) - nothing runs";
    else if (goesOn && !applied) what = std::string("another mod on the other game took the line over: its NPC-side part does not run here either")
             + (live ? "; the conversation goes on" : " (the conversation is already over)");
    else if (!applied)
    {
        ++g_tkActHoldRefused;
        what = std::string("the line's NPC-side part does NOT run here")
             + (live ? "; the conversation ends on both games (END ENGINE)" : " (the conversation is already over)")
             + (m.anyApplied == cooptalk::kTalkAnyYes ? " - NOTE the other game says part of it was ALREADY applied there"
               : (m.anyApplied == cooptalk::kTalkAnyUnknown ? " - NOTE the other game's engine faulted part-way: part of it may be applied there" : ""));
    }
    else if (!live) { ++g_tkActHoldLost; what = "the conversation ended before the answer came - the line's NPC-side part did not run (the other game's part did)"; }
    else
    {
        const int ran = TkRunViewPod(h.dlg, h.line, h.acts, h.n, 0);
        if (ran == 1) ++g_tkActNpcRan; else ++g_tkActNpcFault;
        if (h.n == 0)   /* T-1187: only the line's own parts and its end call ran - a hire's contract is made here */
        {
            ++g_tkActHoldEndOnly;
            TkLog("[TALK] A conv=" + TkU(h.convId) + " ACT seq=" + TkU(h.seq) + " line=" + TkLineSid(h.line) + " held run with no NPC-side action ran here="
                  + TkI(ran) + " aiRef=" + TkI(h.aiRef) + ": the line's end call (0x2732F0: its AI change / AI contract on the NPC's squad, the talker as the contract's party) ran on this game");
        }
        std::string unrunNote;
        if (cooptalk::TalkHeldRunUnrun(ran, h.n, h.aiRef, h.takeOrders))   /* T-1187 fold 2: the run did not happen - the END lists it, the talker's game refunds */
        {
            ++g_tkActHeldRunUnrun;
            TkUnrunDrop d; d.peer = h.peer; d.convId = h.convId; d.seq = h.seq;
            unrunNote = cooptalk::TalkPushCapped(&g_tkUnrunDropped, d, kTkUnrunDroppedCap, &g_tkUnrunNoteLost)
                ? std::string(" - NOT RUN: noted as unrun for the conversation's END (the oldest dropped-line note went at its cap: that line is not refunded)")
                : std::string(" - NOT RUN: noted as unrun for the conversation's END, the other game refunds it");
        }
        what = "the held NPC-side part ran here=" + TkI(ran) + unrunNote
             + (h.endsTalk ? std::string("; TRADE / CHARACTER_EDITOR in the line: the conversation ends; the other game opens that window itself")
                           : (h.endHeld ? std::string(" - then the conversation's held end runs")   /* P26s5 fold 2 */
                                        : std::string(" - the conversation goes on")));
    }
    /* A carried person the other game has already been paid for, or handed over, is taken even when the conversation ended before
       the answer: the take belongs to the NPC, not to the conversation, and the other game's character is waiting to let go. */
    if (hi >= 0 && applied && h.takeOrders) TkTakeCarried(h.npcUid, h.carriedUid, h.convId, h.seq);
    TkLog("[TALK] A ACT_RESULT seq=" + TkU(m.seq) + " conv=" + TkU(m.convId) + " from peer " + TkU(peer) + " " + cooptalk::TalkActResultName(m.result)
          + " detail=" + TkI(m.detail) + " applied=" + TkI(m.applied) + " anyApplied=" + TkI(m.anyApplied) + " unsupported=" + TkI(m.unsupported)
          + " their purse " + TkI(m.moneyBefore) + " -> " + TkI(m.moneyAfter) + "; the copy's purse here " + TkI(here) + " - " + what);
    if (hi >= 0 && h.endHeld && (!live || !goesOn))   /* P26s5 fold 2 */
    {
        ++g_tkEndHeldNotRun;
        TkLog("[TALK] A conv=" + TkU(h.convId) + " ACT seq=" + TkU(h.seq) + " held end: " + (live
              ? std::string("runs now with nothing of the line run (the other game refused)")
              : std::string("already taken by another end (the held end's 30 s ACT_RESULT clock, link loss, the NPC gone, a restart or an off-thread end) - nothing of the line ran")));
    }
    if (hi < 0 || !live) return;
    if (!goesOn)
    {
        TkRanForget(h.dlg);   /* a refused line is not the END's */
        TkEndOwn(h.dlg, h.me, cooptalk::kTalkEndEngine, "the other game refused the line's target-side part", 1);
        return;
    }
    /* P26s5 fold 4: endHeldRan is counted below, where the held end itself runs */
    if (applied && h.endsTalk && g_tkConvs.find(h.dlg) != g_tkConvs.end())   /* not already ended by the NPC part itself */
    {
        ++g_tkActEndsTalk;   /* P25 step 5 (manager decision 2): the END carries the type - the other game opens its OWN window */
        TkEndOwn(h.dlg, h.me, cooptalk::kTalkEndEngine, "a TRADE / CHARACTER_EDITOR / BAIL / SELL SLAVES line ends the conversation (the other game opens that window)", 1, h.endsType,
                 TkLineSid(h.line));
    }
    if (h.endHeld && g_tkConvs.find(h.dlg) != g_tkConvs.end())   /* P26s5 fold 2: not already ended by the NPC part or 1 / 11 */
    {
        ++g_tkEndHeldRan;   /* P26s5 fold 4 */
        if (h.endReason == cooptalk::kTalkEndAnswered) ++g_tkEndAnswered;
        TkLog("[TALK] A conv=" + TkU(h.convId) + " ACT seq=" + TkU(h.seq) + (applied ? " held NPC-side part ran" : " line taken over on the other game, its held NPC-side part not run") + " - the held end runs now (END "
              + std::string(cooptalk::TalkEndName(h.endReason)) + "): single-player order, both halves then the end");
        TkEndOwn(h.dlg, h.me, h.endReason, h.endWhy != 0 ? h.endWhy : "the held end", 1);
    }
}

/* P25 step 5: B - the engine's own window opens, each call fault-guarded. No C++ object here (C2712). 1 opened, 0 not. */
static int TkP25TradePod(void* npc, void* own)
{
    __try
    {
        void* const inst = ((P25TradeInstFn)(g_base + (uintptr_t)kP25TradeInstRva))();
        if (inst == 0) return 0;
        ((P25TradeOpenFn)(g_base + (uintptr_t)kP25TradeOpenRva))(inst, npc, own, 1);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static int TkP25EditorPod(void* own)
{
    __try
    {
        void* const pi = *(void* const*)(g_base + (uintptr_t)kP25PlayerIfaceRva);
        if (pi == 0) return 0;
        ((P25CharEditorFn)(g_base + (uintptr_t)kP25CharEditorRva))(pi, own);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* P25 step 5 (manager decision 2): B - the NPC's game ended the conversation on a TRADE / CHARACTER_EDITOR line (END endsType 1 / 11):
   this game opens its OWN trade window over the NPC's copy with its own character (0x951620 on the 0x4FDE00 singleton, 67fad0:1567-
   1570) or the editor for its own character (0x7F2AD0 on the PlayerInterface, 1721-1722) - the engine's own calls, after the window
   closed (its order). The goods ride the shop / trade roads. MAIN THREAD (the K2 drain). */
static void TkP25OpenLocal(const TkMirror& mi, int endsType)
{
    const int kind = cooptalk::TalkEndsLocal(endsType);
    if (kind == cooptalk::kTalkLocalNone || kind == cooptalk::kTalkLocalBail || kind == cooptalk::kTalkLocalSell || kind == cooptalk::kTalkLocalBuy) return;   /* T-478 steps 3 / 5 / 6: ran before the close */
    ::Character* const npc = FindSpawned(mi.npcUid);
    ::Character* const own = FindSpawned(mi.targetUid);
    std::string why;
    if (npc == 0 || (void*)npc != mi.me) why = "the NPC copy is gone";
    else if (own == 0 || !net::IsUidMine(mi.targetUid)) why = "the addressed character is not this game's";
    else if (g_base == 0 || (kind == cooptalk::kTalkLocalTrade && (kP25TradeInstRva == 0 || kP25TradeOpenRva == 0))
             || (kind == cooptalk::kTalkLocalEditor && (kP25CharEditorRva == 0 || kP25PlayerIfaceRva == 0)))
        why = "the window's calls are not in this game's address table";
    if (why.empty())
    {
        const int ok = (kind == cooptalk::kTalkLocalTrade) ? TkP25TradePod(npc, own) : TkP25EditorPod(own);
        if (!ok) { ++g_p25LocalFault; why = "the engine's call faulted or had no window"; }
        else if (kind == cooptalk::kTalkLocalTrade) ++g_p25TradeLocal;
        else ++g_p25EditorLocal;
    }
    TkLog("[TALK] B END endsType=" + TkI(endsType) + " conv=" + TkU(mi.convId) + " npc uid=" + TkU(mi.npcUid) + " -> "
          + (kind == cooptalk::kTalkLocalTrade ? "trade window" : "character editor")
          + (why.empty() ? std::string(" OPENED here (this game's own window, own character)") : " NOT opened: " + why));
}

/* T-478 step 3 (manager 2026-11-03), B: the NPC's game ended the conversation on a line with 43 BAIL (END endsType 43 + the line's
   id). This game runs the engine's own case 43 (67fad0:959-1052) ALONE, from its own copy of that line, on its still-mirrored
   conversation - before the close, since the case reads the conversation's target (this game's own character): the engine lists the
   prisoners of its copy of the NPC's town that this character may bail and opens its own bail window (0x6AC080) here. Paying is
   the engine's confirm on this game (spawn.cpp detour_bailConfirm): the ticked rows' prices taken once from this game's money, its
   own prisoners freed by the engine, a freed copy of another game's character sent to its owner as "@bail". The single-player order
   (the window opens, then the conversation ends) is kept. Nothing opens on the NPC's game. MAIN THREAD (the K2 drain). */
/* Review fold (manager 2026-11-03; three-player bail is T-680): the window may hold only prisoners the payment can free - this
   game's own characters, and another game's character whose owner takes this game's "@bail" (prisonwire.h BailRowFreeable). The
   engine builds the list inside its own case and charges every ticked row in its confirm; no row can be dropped before the charge
   here (the list's builder and the window's constructor 0x6AC080 are not in the address table). So when a prisoner near the
   police NPC fails it, the WHOLE window is refused before the case runs (no money moves) and counted (g_t478BailRefused).
   The engine reads the NPC's town itself and opens nothing when it does not resolve (67fad0:969-975): that is not readable here,
   so the log names it unread; the confirm's own counters (bail[...calls,paid...]) show a window that was used. */
long long g_t478BailOpened = 0, g_t478BailNotOpened = 0, g_t478BailFault = 0, g_t478BailRefused = 0, g_t478BailRowsLeftOut = 0,
          g_t478BailStartSkipped = 0;   /* A: a second P25-start line with a bail action, not run (TalkDeferTargetActs) */
static void TkBailOpenLocal(const TkMirror& mi, const cooptalk::TalkMsg& m)
{
    ::Character* const npc = FindSpawned(mi.npcUid);
    ::Character* const own = FindSpawned(mi.targetUid);
    const int live = (npc != 0 && (void*)npc == mi.me && TkDialogueOf(mi.me) == mi.dlg) ? 1 : 0;
    const int handOwn = (live && own != 0 && net::IsUidMine(mi.targetUid) && TkHandIs(mi.dlg, own)) ? 1 : 0;
    std::string why;
    void* line = 0;
    void* keep[1] = { 0 };
    if (!cooptalk::TalkEndsOpenOk(m.endsType, m.lineSid, live, handOwn))
        why = m.lineSid.empty() ? "the END names no line" : (!live ? "the mirrored conversation is gone here" : "this game's own character is not the one in it");
    else if (kDialogDataGetDataRva == 0 || g_base == 0 || HireDoActionsHookState() != 1)
        why = "DialogDataManager::getData or hire.cpp's _doActions trampoline is not available here";
    else
    {
        ::GameData* gd = (coop::GameWorldPtr() != 0) ? coop::GameWorldPtr()->gamedata.getData(m.lineSid) : 0;
        if (gd != 0) line = TkGetLinePod((DlgGetDataFn)(g_base + (uintptr_t)kDialogDataGetDataRva), gd);
        TkLineView v;
        v.n = 0; v.nItems = 0; v.nRels = 0;
        if (line == 0) why = "the line " + m.lineSid + " is not in this game's dialogue data";
        else if (TkLineViewPod(line, &v) < 0) why = "this game's copy of the line does not read";
        else { for (int i = 0; i < v.n && keep[0] == 0; ++i) if (v.types[i] == 43) keep[0] = v.acts[i]; }
        if (why.empty() && keep[0] == 0) why = "this game's copy of the line has no bail action (43)";
    }
    int found = -1, leftOut = -1;
    unsigned int firstOut = 0;
    if (why.empty())
    {
        const Ogre::Vector3 at = npc->worldPosition();
        leftOut = BailRowsLeftOutNear(at.x, at.z, &found, &firstOut);
        if (!cooprison::BailWindowOk(leftOut))
        {
            ++g_t478BailRefused; g_t478BailRowsLeftOut += leftOut;
            why = TkI(leftOut) + " prisoner(s) near the police (first uid " + TkU(firstOut) + ") whose owner would refuse this game's \"@bail\""
                  " (three or more players): the whole window is refused before any money";
        }
    }
    int ran = 0;
    if (why.empty())
    {
        ran = TkRunViewPod(mi.dlg, line, keep, 1, 2);
        if (ran != 1) { ++g_t478BailFault; why = std::string("the engine's _doActions ") + (ran == -1 ? "faulted" : (ran == 0 ? "has no trampoline" : "could not view the line")); }
    }
    if (why.empty()) ++g_t478BailOpened; else ++g_t478BailNotOpened;
    TkLog("[TALK] B END endsType=43 conv=" + TkU(mi.convId) + " npc uid=" + TkU(mi.npcUid) + " line=" + m.lineSid
          + " town=unread (the engine's own lookup; it opens nothing when the town does not resolve) otherGamesPrisonersNear=" + TkI(found)
          + " leftOut=" + TkI(leftOut) + " -> bail window "
          + (why.empty() ? std::string("OPENED here (the engine's own case 43 on this game's own character; paying is this game's confirm)")
                         : "NOT opened: " + why + " - no money moves, nobody is freed"));
}

/* T-478 step 5 (design read 2026-11-04, D1), B - the seller's game: the slaver's game ended the conversation on a line with 41 SELL
   SLAVES (END endsType 41 + the line's id). This game runs the engine's own case 41 (67fad0:897-951) ALONE, from its own copy of that
   line, on its still-mirrored conversation - before the close, as bail: the engine lists this game's own character's squad members
   near its copy of the slaver and opens its own selling window (0x6A7740) here; the prices come from this game's own characters.
   The confirm is this game's (spawn.cpp detour_sellConfirm): the ticked rows' prices go into this game's purse and each one is
   chained to the slaver copy, whose capture hook marks MSG_SLAVE (state + the slaver as owner) for the slaver's game. The slaver's
   purse is never read (6a7f30, Read), so no money crosses games. The engine sells every ticked row and no row can be dropped
   before it, so the WHOLE window is refused when a squad member near the slaver is not this game's own (TalkSellWindowOk).
   MAIN THREAD (the K2 drain). */
long long g_t478SellOpened = 0, g_t478SellNotOpened = 0, g_t478SellFault = 0, g_t478SellRefused = 0;
static void TkSellOpenLocal(const TkMirror& mi, const cooptalk::TalkMsg& m)
{
    ::Character* const npc = FindSpawned(mi.npcUid);
    ::Character* const own = FindSpawned(mi.targetUid);
    const int live = (npc != 0 && (void*)npc == mi.me && TkDialogueOf(mi.me) == mi.dlg) ? 1 : 0;
    const int handOwn = (live && own != 0 && net::IsUidMine(mi.targetUid) && TkHandIs(mi.dlg, own)) ? 1 : 0;
    std::string why;
    void* line = 0;
    void* keep[1] = { 0 };
    if (!cooptalk::TalkEndsOpenOk(m.endsType, m.lineSid, live, handOwn))
        why = m.lineSid.empty() ? "the END names no line" : (!live ? "the mirrored conversation is gone here" : "this game's own character is not the one in it");
    else if (kDialogDataGetDataRva == 0 || g_base == 0 || HireDoActionsHookState() != 1)
        why = "DialogDataManager::getData or hire.cpp's _doActions trampoline is not available here";
    else if (SellConfirmHookState() != 1)
        why = "the selling confirm's hook or the trading window's address row is not here, or that row does not read (a sale could not be checked at the confirm)";
    else
    {
        ::GameData* gd = (coop::GameWorldPtr() != 0) ? coop::GameWorldPtr()->gamedata.getData(m.lineSid) : 0;
        if (gd != 0) line = TkGetLinePod((DlgGetDataFn)(g_base + (uintptr_t)kDialogDataGetDataRva), gd);
        TkLineView v;
        v.n = 0; v.nItems = 0; v.nRels = 0;
        if (line == 0) why = "the line " + m.lineSid + " is not in this game's dialogue data";
        else if (TkLineViewPod(line, &v) < 0) why = "this game's copy of the line does not read";
        else { for (int i = 0; i < v.n && keep[0] == 0; ++i) if (v.types[i] == 41) keep[0] = v.acts[i]; }
        if (why.empty() && keep[0] == 0) why = "this game's copy of the line has no selling action (41)";
    }
    unsigned int listed[kSellRowsCap];
    int nListed = 0, notOwn = -1;
    unsigned int firstOut = 0;
    if (why.empty())
    {
        const Ogre::Vector3 at = npc->worldPosition();
        notOwn = SellRowsNotOwnNear(own, at.x, at.z, listed, kSellRowsCap, &nListed, &firstOut);
        if (notOwn < 0) why = "this game's own character's squad does not read";
        else if (!cooptalk::TalkSellWindowOk(notOwn))
        {
            ++g_t478SellRefused;
            why = TkI(notOwn) + " squad member(s) near the slaver (first uid " + TkU(firstOut) + ") not this game's own character:"
                  " the whole window is refused before any sale";
        }
    }
    int ran = 0, bound = -1;
    if (why.empty())
    {
        SellWindowArm(npc, mi.npcUid, mi.targetUid, listed, nListed);   /* before the case: the window opens inside it */
        ran = TkRunViewPod(mi.dlg, line, keep, 1, 2);
        if (ran != 1)
        {
            SellWindowDisarm();
            ++g_t478SellFault; why = std::string("the engine's _doActions ") + (ran == -1 ? "faulted" : (ran == 0 ? "has no trampoline" : "could not view the line"));
        }
        else
        {
            bound = SellWindowBind(npc);   /* review fold: the note names the window the case just opened; cleared when it ends */
            if (bound == cooptalk::kTalkSellBindNoWindow)   /* re-check fold: no fall-back to the buyer's address - the open is refused */
                why = "the engine's case left no trading window selling to this slaver's copy (none current, or another buyer) - the open is refused";
            else if (bound != cooptalk::kTalkSellBindTied)
                why = "the window could not be tied to the sale note (a read of the window, its handler or its buyer faulted) - the open is refused:"
                      " every confirm of that window is refused until it ends";
        }
    }
    int purse = -1;
    if (why.empty() && !MoneyHave(&purse)) purse = -1;
    /* T2017: the confirm is enabled only when the ticked rows' total is within the slaver's squad money (0x727690) - the money as this
       game's copy reads it, the bound window's row count, its cheapest row's price and whether its buyer is that copy */
    int slaverMoney = -1, cheapest = -1, buyerIsSlaver = -1;
    long long rowsN = -1;
    const int haveSlaverMoney = (npc != 0) ? SellWindowMoneyRead(npc, &slaverMoney, &cheapest, &rowsN, &buyerIsSlaver) : 0;
    std::string uids;
    for (int i = 0; i < nListed && i < kSellRowsCap; ++i) uids += (uids.empty() ? "" : ",") + TkU(listed[i]);
    if (why.empty()) ++g_t478SellOpened; else ++g_t478SellNotOpened;
    const std::string head = "[TALK] B END endsType=41 conv=" + TkU(mi.convId) + " slaver npc uid=" + TkU(mi.npcUid) + " line=" + m.lineSid
                             + " seller uid=" + TkU(mi.targetUid) + " ownNear=" + TkI(nListed) + " [" + uids + "] notOwnNear=" + TkI(notOwn)
                             + " slaverMoney=" + (haveSlaverMoney != 0 ? TkI(slaverMoney) : std::string("unread")) + " rows=" + TkI(rowsN)
                             + " cheapestPrice=" + TkI(cheapest) + " buyerIsSlaver=" + TkI(buyerIsSlaver)
                             + " (" + cooptalk::TalkSellMoneyWord(haveSlaverMoney, slaverMoney, cheapest) + ")";
    if (why.empty())
        TkLog(head + " purse=" + TkI(purse) + " bound=" + TkI(bound) + " -> selling window OPENED here (the engine's own case 41 on this game's own characters;"
              " the prices are the engine's, from these characters; the sale is this game's confirm)");
    else
        TkLogFail(head + " -> selling window NOT opened: " + why + " - nobody is sold, no money moves");
}

/* T-478 step 6 (design C, 2026-11-05), B - the buyer's game: the trader's game ended the conversation on a line with 42 BUY SLAVES or
   48 BUY ANIMALS (END endsType 42 / 48 + the line's id). This game runs the engine's own case ALONE, from its own copy of that line, on
   its still-mirrored conversation - before the close, as bail and selling: the engine lists its view of the trader's slaves / animals
   and opens its own buying window here, for this game's own character. The confirm is this game's and is held (hire.cpp BuyConfirm):
   each ticked row another game runs is asked of that game on the hire road first; the engine's purchase (this game's purse, its
   recruit / release) runs once, only when every owner said yes and this game took them. The window does not open when the buying
   confirms are not hooked here (an unhooked confirm would charge for copies). MAIN THREAD (the K2 drain). */
long long g_t478BuyOpened = 0, g_t478BuyNotOpened = 0, g_t478BuyFault = 0, g_t478BuyNotForwarded = 0;
static void TkBuyOpenLocal(const TkMirror& mi, const cooptalk::TalkMsg& m)
{
    ::Character* const npc = FindSpawned(mi.npcUid);
    ::Character* const own = FindSpawned(mi.targetUid);
    const int live = (npc != 0 && (void*)npc == mi.me && TkDialogueOf(mi.me) == mi.dlg) ? 1 : 0;
    const int handOwn = (live && own != 0 && net::IsUidMine(mi.targetUid) && TkHandIs(mi.dlg, own)) ? 1 : 0;
    std::string why;
    void* line = 0;
    void* keep[1] = { 0 };
    if (!cooptalk::TalkEndsOpenOk(m.endsType, m.lineSid, live, handOwn))
        why = m.lineSid.empty() ? "the END names no line" : (!live ? "the mirrored conversation is gone here" : "this game's own character is not the one in it");
    else if (kDialogDataGetDataRva == 0 || g_base == 0 || HireDoActionsHookState() != 1)
        why = "DialogDataManager::getData or hire.cpp's _doActions trampoline is not available here";
    else if (HireBuyConfirmHookState() != 1)
        why = "the buying confirms' hooks or their address rows are not here (state " + TkI(HireBuyConfirmHookState()) + "): a purchase could not be asked of the owners";
    else
    {
        ::GameData* gd = (coop::GameWorldPtr() != 0) ? coop::GameWorldPtr()->gamedata.getData(m.lineSid) : 0;
        if (gd != 0) line = TkGetLinePod((DlgGetDataFn)(g_base + (uintptr_t)kDialogDataGetDataRva), gd);
        TkLineView v;
        v.n = 0; v.nItems = 0; v.nRels = 0;
        if (line == 0) why = "the line " + m.lineSid + " is not in this game's dialogue data";
        else if (TkLineViewPod(line, &v) < 0) why = "this game's copy of the line does not read";
        else { for (int i = 0; i < v.n && keep[0] == 0; ++i) if (v.types[i] == m.endsType) keep[0] = v.acts[i]; }
        if (why.empty() && keep[0] == 0) why = "this game's copy of the line has no buying action (" + TkI(m.endsType) + ")";
    }
    int ran = 0;
    if (why.empty())
    {
        ran = TkRunViewPod(mi.dlg, line, keep, 1, 2);
        if (ran != 1) { ++g_t478BuyFault; why = std::string("the engine's _doActions ") + (ran == -1 ? "faulted" : (ran == 0 ? "has no trampoline" : "could not view the line")); }
    }
    int purse = -1;
    if (why.empty() && !MoneyHave(&purse)) purse = -1;
    if (why.empty()) ++g_t478BuyOpened; else ++g_t478BuyNotOpened;
    const std::string head = "[TALK] B END endsType=" + TkI(m.endsType) + " conv=" + TkU(mi.convId) + " trader npc uid=" + TkU(mi.npcUid) + " line=" + m.lineSid
                             + " buyer uid=" + TkU(mi.targetUid);
    if (why.empty())
        TkLog(head + " purse=" + TkI(purse) + " -> " + (m.endsType == 42 ? "slave" : "animal") + " buying window OPENED here (the engine's own case on this game's"
              " own character; its confirm asks each row's owner game before any money)");
    else
        TkLogFail(head + " -> buying window NOT opened: " + why + " - nobody is bought, no money moves");
}

/* B: the END - the mirrored window closes. */
static void TkApplyEnd(const cooptalk::TalkMsg& m, unsigned int peer)
{
    if (m.reason == cooptalk::kTalkEndNotStarted)   /* P25: the NPC's game did not start what this game's click asked for */
    {
        if (g_p25Pend.active && g_p25Pend.reqId == m.reqId && cooplive::SamePlayer(g_p25Pend.peer, peer, coop::LinkPeerSlot()))   /* fold re-check: raw link id vs slot key, one player */
        {
            g_p25Pend.active = 0;
            ++g_p25WhyB[(m.why > 0 && m.why < cooptalk::kTalkWhyCount) ? m.why : 0];
            TkLogP25(kTkP25LogNotStartedB, "[TALK] req=" + TkU(m.reqId) + " npc uid=" + TkU(m.npcUid) + " NOT started on the NPC's game: "
                      + cooptalk::TalkWhyName(m.why) + " - the click does nothing here (one world: no local-only conversation)");
        }
        else
        {
            ++g_p25EndUnknown;
            TkLog("[TALK] END NOT_STARTED req=" + TkU(m.reqId) + " from peer " + TkU(peer) + " names no request waiting here - ignored");
        }
        return;
    }
    TkRefundOnEnd(m, peer);   /* T-858 */
    if (!g_tkMirror.active || !cooplive::SamePlayer(g_tkMirror.peer, peer, coop::LinkPeerSlot()) || g_tkMirror.convId != m.convId)
    {
        if (cooptalk::TalkEndExpectsNoWindow(m.reason))   /* T-858 (T1914): this game closed (or never opened) that window itself */
        {
            TkLog("[TALK] B END TALKER_CLOSED conv=" + TkU(m.convId) + " lists " + TkI((int)m.unrun.size())
                  + " unrun ACT seq(s) - this game had closed that window first; the conversation's bookings are settled");
            return;
        }
        ++g_tkEndUnknown;
        TkLog("[TALK] B END " + std::string(cooptalk::TalkEndName(m.reason)) + " conv=" + TkU(m.convId) + " names no mirrored window here - ignored");
        return;
    }
    const TkMirror mi = g_tkMirror;
    const int ownWindow = TkTellOnEnd(mi, m);   /* other mods first; a line one of them took over opens no window of the game's here */
    if (ownWindow && cooptalk::TalkEndsLocal(m.endsType) == cooptalk::kTalkLocalBail) TkBailOpenLocal(mi, m);   /* T-478 step 3: before the close */
    if (ownWindow && cooptalk::TalkEndsLocal(m.endsType) == cooptalk::kTalkLocalSell) TkSellOpenLocal(mi, m);   /* T-478 step 5: before the close */
    if (ownWindow && cooptalk::TalkEndsLocal(m.endsType) == cooptalk::kTalkLocalBuy) TkBuyOpenLocal(mi, m);     /* T-478 step 6: before the close */
    /* Review fold (MED): the end call below stays. Read: endDialogue (decomp_673da0) touches only the conversation's own state and
       its own +0x228 object; the bail window is a separate object the case builds and shows (67fad0:1043-1055) and keeps nowhere
       in the conversation, so ending the conversation does not reach it. Closing first is not an option for a
       reply: single player leaves the conversation open under the window (no end call); the run shows the rest. A closing line's window
       opens after the conversation ended, as in single player (TkTellClosing: endDialogue leaves the target the case reads). */
    TkMirrorOff();
    int ended = TkTellClosed(mi);   /* a closing line's conversation ended before the line was told: not again, another mod's window may be open since */
    if (!ended && FindSpawned(mi.npcUid) == (::Character*)mi.me && TkDialogueOf(mi.me) == mi.dlg)
    {
        g_tkApplyDlg = mi.dlg;
        ended = TkEndPod(mi.dlg);
        g_tkApplyDlg = 0;
    }
    ++g_tkEndRecv;
    TkLog("[TALK] B END " + std::string(cooptalk::TalkEndName(m.reason)) + " conv=" + TkU(m.convId) + " - window closed (endDialogue=" + TkI(ended) + ")");
    if (ownWindow && m.endsType != 0) TkP25OpenLocal(mi, m.endsType);   /* P25 step 5: this game's own trade window / editor */
}

/* T-980: the engine's own "down" for a talk start (Dialogue::sendEvent refuses event 1 for it, decomp_683f00; TkOrderGates reads the
   same two bytes): Character +0x5B9 unconscious or +0x5BC dead, either byte non-zero (cooptalk::TalkKnockedOutOrDead). 1 down, 0 not,
   -1 unreadable. No C++ object. */
static int TkKnockedOutOrDeadPod(const void* me)
{
    if (me == 0) return -1;
    __try { const unsigned char* const p = (const unsigned char*)me; return cooptalk::TalkKnockedOutOrDead(p[0x5B9], p[0x5BC]); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* P25: A - END NOT_STARTED for a REQUEST (counted by why, logged). MAIN THREAD. */
static void TkP25NotStarted(const cooptalk::TalkMsg& m, unsigned int peer, int why, const std::string& detail)
{
    ++g_p25WhyA[(why > 0 && why < cooptalk::kTalkWhyCount) ? why : 0];
    cooptalk::TalkMsg e;
    e.kind = cooptalk::kTalkEnd; e.convId = 0; e.npcUid = m.npcUid; e.targetUid = m.targetUid;
    e.reason = cooptalk::kTalkEndNotStarted; e.reqId = m.reqId; e.why = why;
    const int sent = net::SendTalk(e) ? 1 : 0;
    TkLogP25(kTkP25LogNotStartedA, "[TALK] request req=" + TkU(m.reqId) + " npc uid=" + TkU(m.npcUid) + " <- talker uid=" + TkU(m.targetUid) + " from peer "
              + TkU(peer) + " NOT started: " + cooptalk::TalkWhyName(why) + " (" + detail + ") - END NOT_STARTED " + (sent ? "sent" : "FAILED (link down)"));
}

static void* TkOrdHandChar(const void* h);   /* below, beside TkOrderGates */
volatile LONG g_tkBusyLines = 0;   /* T-1379: busy refusal lines this launch its gate let through (T-1546 e) */
static swlogbudget::Gate s_rlTkBusyLines;   /* [TALK] P25 busy refusal */

/* T-1379: one capped line for a REQUEST refused busy - which of the four tests refused it, and the NPC's current conversation: its
   event (+0x188), ended flag (+0x148), current line (+0x198), the partner its target hand (+0x158) names (this game's player, the
   other player's copy, or an NPC) and who started it (this game's player: the window shows it or it is this game's newest player
   start; the other player: its REQUEST's mark; else the NPC / the game). MAIN THREAD (the K2 drain; the hand lookup). */
static void TkBusyRefusalLine(unsigned int reqId, unsigned int npcUid, void* dlg, int npcInTalk, int winNpc, int npcMarked, int talkerInTalk)
{
    const int sw_qd = QuietLogDecide(&s_rlTkBusyLines, "[TALK] busy refusal", (unsigned long long)npcUid, SW_UIDKEY);   /* T-1546 e */
    if (sw_qd == kLogGateDrop) return;
    ::InterlockedIncrement(&g_tkBusyLines);
    unsigned int hw[5];
    void* partner = 0;
    if (dlg != 0 && TkHandWordsPod(dlg, kDlgTargetHand, hw) && (hw[0] | hw[1] | hw[2] | hw[3] | hw[4]) != 0)
        partner = TkOrdHandChar((const char*)dlg + kDlgTargetHand);
    const int partnerIs = (partner == 0) ? cooptalk::kTalkWhoNone
                        : (TkOrderIsMine(partner) ? cooptalk::kTalkWhoThisPlayer : (TkPeerTarget(partner) ? cooptalk::kTalkWhoOtherPlayer : cooptalk::kTalkWhoNpc));
    const int startedBy = (dlg == 0) ? cooptalk::kTalkWhoNone
                        : ((winNpc || g_talkLogStartDlg == dlg) ? cooptalk::kTalkWhoThisPlayer : (npcMarked ? cooptalk::kTalkWhoOtherPlayer : cooptalk::kTalkWhoNpc));
    RateLogOut(sw_qd, cooptalk::TalkBusyLine(reqId, npcUid, npcInTalk, winNpc, npcMarked, talkerInTalk, TkReadIntPod(dlg, kDlgConvEvent), TkReadBytePod(dlg, kDlgEnded),
                                    SayReadPtr(dlg, kDlgCurLine) != 0 ? 1 : 0, partner != 0 ? TkNameStr(partner) : std::string(), partnerIs, startedBy));
}

/* P25: A - the other game's player clicked this game's NPC (its copy there): start the conversation HERE on the real NPC with this
   game's copy of the talker, through the engine's own player-talk entry Dialogue::sendEvent(npc, copy, 1) - its hook, the P26
   starters' mark and forwarding (PROMPT with the reqId), the camera gate answered as the NPC (the view-point hook, armed for this
   call only), the start's first line held and routed after the PROMPT. MAIN THREAD (the K2 drain). */
static void TkApplyRequest(const cooptalk::TalkMsg& m, unsigned int peer)
{
    ++g_p25ReqRecv;
    ::Character* const npc = FindSpawned(m.npcUid);
    ::Character* const cp = FindSpawned(m.targetUid);
    void* const dlg = (npc != 0) ? TkDialogueOf(npc) : 0;
    void* const cdlg = (cp != 0) ? TkDialogueOf(cp) : 0;
    ::Faction* nf = 0;
    const int npcOurs = (npc != 0 && dlg != 0 && net::IsUidMine(m.npcUid) && !TkPeerTarget(npc) && CrimeFactionOf(npc, &nf) && nf != 0
                         && !IsPlayerFaction(nf)) ? 1 : 0;
    /* T-980: "down" is the engine's own talk-start refusal - knocked out or dead (TkKnockedOutOrDeadPod; unreadable counts as down),
       not the prone / ragdoll pose, which a caged or shackled prisoner lies in awake. Ported from the third public pull request
       (eb042a1) by MassDivide. */
    const int down = (npcOurs && (CrimeIsDead(npc) != 0 || TkKnockedOutOrDeadPod(npc) != 0)) ? 1 : 0;
    const int copyOk = (cp != 0 && cdlg != 0 && net::UidOwnedByPeer(m.targetUid, peer) && TkPeerTarget(cp)) ? 1 : 0;
    void* const win = TkWindowDlg();
    /* busy = a PLAYER is in a talk with the NPC (cooptalk::TalkNpcConvBusy, the window, the mark). A talk
       of the talker's with another NPC is kept to one by the talker's own game (TkP25Drain, TkApplyPrompt). A
       remark of the NPC's or the talker's own (an announcement, Beep's endless beeping while he follows) refuses nothing: single
       player starts a player's talk over it. */
    const int npcInTalk = TkNpcConvBusy(dlg);
    const int winNpc = (dlg != 0 && win == dlg) ? 1 : 0;
    const int npcMarked = (dlg != 0 && TkMarkFind(dlg) >= 0) ? 1 : 0;
    const int talkerInTalk = TkNpcConvBusy(cdlg);
    const int busy = (npcInTalk || winNpc || npcMarked || talkerInTalk) ? 1 : 0;
    Ogre::Vector3 np, cq;
    float dist = -1.0f;
    if (npcOurs && copyOk && SafeReadPosition(npc, &np) && SafeReadPosition(cp, &cq))
    {
        const float dx = np.x - cq.x, dy = np.y - cq.y, dz = np.z - cq.z;
        dist = sqrtf(dx * dx + dy * dy + dz * dz);
    }
    const float gate = (g_base != 0 && kP25GateDistRva != 0) ? *(const float*)(g_base + (uintptr_t)kP25GateDistRva) : 0.0f;
    const int nearNpc = (dist >= 0.0f && gate > 0.0f && dist <= gate) ? 1 : 0;
    const int on = (g_p25On && kDialogueSendEventRva != 0 && g_base != 0) ? 1 : 0;
    char d[320];
    std::sprintf(d, "npcOurs=%d down=%d copyOk=%d busy=%d dist=%.0f gate=%.0f event=%d viewHook=%s", npcOurs, down, copyOk, busy, dist,
                 gate, m.event, TalkHookState(g_p25ViewHook));
    char npcConv[96];   /* T-1379: the NPC's own conversation as the request arrived (+0x188 event, +0x148 ended, +0x198 line) */
    std::sprintf(npcConv, " npcConvBefore[ev=%d ended=%d line=%d]", TkReadIntPod(dlg, kDlgConvEvent), TkReadBytePod(dlg, kDlgEnded),
                 SayReadPtr(dlg, kDlgCurLine) != 0 ? 1 : 0);
    std::strcat(d, npcConv);
    const int why0 = cooptalk::TalkP25RequestWhy(on, npcOurs, down, copyOk, busy, nearNpc, m.event == 1 ? 1 : 0);
    if (why0 == cooptalk::kTalkWhyBusy) TkBusyRefusalLine(m.reqId, m.npcUid, dlg, npcInTalk, winNpc, npcMarked, talkerInTalk);   /* T-1379: which test, and the NPC's conversation */
    if (why0 != 0) { TkP25NotStarted(m, peer, why0, d); return; }
    const long long promptBefore = g_tkPromptSent;
    g_p25StartDlg = dlg; g_p25ReqIdNow = m.reqId; g_p25FirstLine = 0; g_p25CamDist = -1.0f;
    g_p25StartSeen = 0; g_p25StartHadLine = 0;   /* P25 fold 2 [p25f2-b2] */
    const long long gateRef0 = (long long)g_p25GateRefused;
    int res = 0;
    TkPurseNote(m.targetUid, m.purse, peer);   /* the first line's money replies are judged by the talker's purse */
    TkTalkerNote(m.targetUid, m.talker, TkFacOfPod(FindSpawned(m.npcUid)), 0);   /* T-898: and its row conditions by the talker block */
    CaptorTalkStarts(m.npcUid, m.targetUid);   /* any character of a player who caged this NPC is known as its captor when its lines are judged */
#ifdef SW_DEV_BUILD
// PROBE-START: P213
    const LONG p213n = P213PeerOpen(dlg);   /* the request's line pick traced as the other player's talk order (who=peer) */
// PROBE-END: P213
#endif
    const int called = TalkSendPod((SendEventFn)(g_base + (uintptr_t)kDialogueSendEventRva), dlg, cp, 1, &res);   /* its start is scoped (detour_startPlayerConv) */
#ifdef SW_DEV_BUILD
// PROBE-START: P213
    P213PeerClose();   /* TalkSendPod catches a fault inside, so this always runs */
// PROBE-END: P213
#endif
    g_p25StartDlg = 0; g_p25ReqIdNow = 0;
    g_talkCurEvent = -1;   /* a fault inside would have skipped detour_sendEvent's restore */
    void* const first = g_p25FirstLine;
    g_p25FirstLine = 0;
    const int subst = (g_p25CamDist >= 0.0f) ? 1 : 0;   /* this start's own substitution (main thread) */
    std::map<void*, TkConv>::iterator it = g_tkConvs.find(dlg);
    const int started = (called && g_tkPromptSent > promptBefore && it != g_tkConvs.end() && it->second.targetUid == m.targetUid) ? 1 : 0;
#ifdef SW_DEV_BUILD
// PROBE-START: P213
    P213DrainOrder(p213n, dlg, m.targetUid, m.npcUid, (!started && called && g_p25StartSeen && !g_p25StartHadLine) ? 1 : 0, 1);   /* reached with no line = noLine */
// PROBE-END: P213
#endif
    char vb[200];
    std::sprintf(vb, "view point answered as the NPC=%d (the camera was %.0f u from the talker; gate %.0f)", subst, g_p25CamDist, gate);
    if (!started)
    {
        int endLater = 0;
        for (size_t k = 0; k < g_tkEndLater.size(); ++k) if (g_tkEndLater[k].dlg == dlg) endLater = 1;
        /* P25 fold 2 [p25f2-b3]: 'engine' split - noLine (startPlayerConversation ran with no line: the NPC has nothing to say to
           the talker), engine (sendEvent returned before it: one of its own early exits), gate (a start with a line refused) */
        const int gateNo = ((!subst && g_p25ViewHook != 1) || (long long)g_p25GateRefused > gateRef0) ? 1 : 0;
        const int why = cooptalk::TalkP25NotStartedWhy(called, endLater, g_p25StartSeen, g_p25StartHadLine, gateNo);
        if (first != 0) ++g_p25FirstLineDropped;
        TkPurseTalkEnded(m.targetUid);   /* nothing started: the purse saved for it is not kept */
        TkP25NotStarted(m, peer, why, std::string(d) + "; sendEvent called=" + TkI(called) + " result=" + TkI(res)
                        + "; startPlayerConversation reached=" + TkI(g_p25StartSeen) + " with a line=" + TkI(g_p25StartHadLine) + "; " + vb
                        + (first != 0 ? "; its held first line never ran" : ""));
        return;
    }
    ++g_p25StartedA;
    const unsigned int conv = it->second.convId;
    TkLog("[TALK] request req=" + TkU(m.reqId) + " npc uid=" + TkU(m.npcUid) + " '" + TkNameStr(npc) + "' <- talker copy uid="
          + TkU(m.targetUid) + " '" + TkNameStr(cp) + "' from peer " + TkU(peer) + " -> started conv=" + TkU(conv) + ";" + npcConv + "; " + vb
          + (first != 0 ? "; its first line was held and goes to the router now" : ""));
    if (first != 0)
    {
        const bool routed = TalkDeferTargetActs(dlg, first);
        if (routed) ++g_p25FirstLineRouted; else ++g_p25FirstLineDropped;
        TkLog("[TALK] conv=" + TkU(conv) + " first line " + TkLineSid(first) + (routed
              ? std::string(" routed after the PROMPT: target-side part as ACT, NPC-side part held until the answer")
              : std::string(" NOT routed (the conversation is no longer forwarded) - none of it ran")));
    }
}

/* P25: B - the clicks the any-thread intercept queued: re-checked with the main-thread tables, then sent as REQUEST (one waiting at a
   time). A click whose NPC is this game's after all runs the engine's own start now. Anything else: the click does nothing - counted,
   logged (decision 1). MAIN THREAD (the K2 drain), the world not blocked. */
static void TkP25Drain()
{
    /* P25 fold 1 L2 [p25f1-L2b]: the main-thread recheck of the last talker the any-thread owned mirror did not list */
    const unsigned int missUid = (unsigned int)::InterlockedExchange(&g_p25MissUid, 0);
    if (missUid != 0 && net::IsUidMine(missUid))
    {
        ++g_p25MineMissConfirmed;
        TkLogFail("[TALK] my uid=" + TkU(missUid) + " clicked an NPC copy the other game drives while the any-thread owned mirror did not list"
                  " that uid - the conversation ran HERE, locally (no REQUEST)");
    }
    g_tkOrderP25N = 0;   /* T-726: this safe point's clicks, for TalkOrderDrain */
    TkReqSlot got[kTkReqSlots];
    int n = 0;
    for (int i = 0; i < kTkReqSlots; ++i)
    {
        if (::InterlockedCompareExchange(&g_tkReqSlots[i].state, 2, 2) != 2) continue;
        got[n].dlg = g_tkReqSlots[i].dlg; got[n].me = g_tkReqSlots[i].me; got[n].who = g_tkReqSlots[i].who; got[n].line = g_tkReqSlots[i].line;
        ++n;
        ::InterlockedExchange(&g_tkReqSlots[i].state, 0);
    }
    for (int k = 0; k < n; ++k)
    {
        void* const dlg = got[k].dlg;
        void* const me = got[k].me;
        void* const who = got[k].who;
        int why = 0;
        std::string detail;
        unsigned int nuid = 0, tuid = 0, peer = 0;
        if (!TkLiveChar(me) || TkDialogueOf(me) != dlg || !TkLiveChar(who)) { why = cooptalk::kTalkWhyNoCopy; detail = "the NPC copy or the talker is gone"; }
        else
        {
            nuid = FindSpawnedUid(me);
            tuid = FindSpawnedUid(who);
            if (nuid != 0 && net::IsUidMine(nuid))
            {
                int st = 0;
                g_p25NoIntercept = 1;
                const int called = (kDialogueStartPlayerConvRva != 0 && g_base != 0)
                    ? TkStartPod((StartPlayerConvFn)(g_base + (uintptr_t)kDialogueStartPlayerConvRva), dlg, who, got[k].line, &st) : 0;
                g_p25NoIntercept = 0;
                ++g_p25Relocal;
                TkOrderP25Note(dlg, 3, 0, 0, st);   /* T-726 */
                TkLog("[TALK] click on npc uid=" + TkU(nuid) + " '" + TkNameStr(me) + "': the NPC is this game's after all - the engine's own"
                      " start runs here (called=" + TkI(called) + " started=" + TkI(st) + ")");
                continue;
            }
            if (tuid == 0 || !net::IsUidMine(tuid)) { why = cooptalk::kTalkWhyNoCopy; detail = "the talker is not this game's"; }
            else if (nuid == 0 || !net::UidOwnerPeer(nuid, &peer)) { why = cooptalk::kTalkWhyNotOurs; detail = "no game has claimed the NPC"; }
            else if (coop::StorePeerHere(peer) == 0)   /* a REQUEST (SendTalk) goes to the NPC's owner: that player must be in the world here */
            {
                why = cooptalk::kTalkWhyLink; if (!net::OwnerIsSessionPeer(peer)) ++g_p25ThirdOwner;
                detail = "the NPC's game (owner key " + TkU(peer) + ") is not in the world here";
            }
            else if (g_p25Pend.active) { why = cooptalk::kTalkWhyBusy; detail = "request req=" + TkU(g_p25Pend.reqId) + " still waits for its answer"; }
            else if (g_tkMirror.active) { why = cooptalk::kTalkWhyBusy; detail = "a mirrored conversation is shown here"; }
        }
        if (why == 0)
        {
            cooptalk::TalkMsg q;
            q.kind = cooptalk::kTalkRequest; q.convId = 0; q.npcUid = nuid; q.targetUid = tuid; q.event = 1;
            {   /* the talker's purse: the NPC's game judges the first line's money replies by it */
                int pv = -1;
                q.purse = TkPurseMoneyPod(who, &pv) ? pv : -1;
            }
            TkTalkerFill(&q, me);   /* T-898: the talker block, for the first line's row conditions */
            q.reqId = ++g_p25NextReq;
            if (q.reqId == 0) q.reqId = ++g_p25NextReq;
            if (!net::SendTalk(q)) { why = cooptalk::kTalkWhyLink; detail = "the REQUEST could not be sent (link down)"; }
            else
            {
                g_p25Pend.active = 1; g_p25Pend.reqId = q.reqId; g_p25Pend.peer = peer; g_p25Pend.npcUid = nuid; g_p25Pend.targetUid = tuid;
                g_p25Pend.tick = ::GetTickCount();
                ++g_p25ReqSent;
                TkOrderP25Note(dlg, 1, q.reqId, 0, 0);   /* T-726 */
                if (got[k].line == 0) ++g_p25ReqNoLine;   /* P25 fold 2 [p25f2-b4] */
                const std::string copyLine = (got[k].line != 0) ? TkLineSid(got[k].line) : std::string();
                TkLogP25(kTkP25LogSent, "[TALK] request sent req=" + TkU(q.reqId) + " npc uid=" + TkU(nuid) + " '" + TkNameStr(me) + "' (a copy peer " + TkU(peer)
                      + " drives) <- my uid=" + TkU(tuid) + " '" + TkNameStr(who) + "' - no local window: the NPC's game runs the conversation"
                      + "; the copy's line here=" + (got[k].line == 0 ? std::string("none (the NPC's game decides)")
                                                     : (copyLine.empty() ? std::string("? (unreadable)") : copyLine)));
                continue;
            }
        }
        ++g_p25WhyB[why];
        TkOrderP25Note(dlg, 2, 0, why, 0);   /* T-726 */
        TkLogP25(kTkP25LogNotRequested, "[TALK] click on npc uid=" + TkU(nuid) + " by my uid=" + TkU(tuid) + " NOT requested: " + cooptalk::TalkWhyName(why) + " ("
                  + detail + ") - the click does nothing (one world: no local-only conversation)");
    }
}

/* P25: B - a REQUEST with no PROMPT / END within 30 s is given up: nothing opens (the NPC's game ignored it). MAIN THREAD. */
static void TkP25Timeouts()
{
    if (!g_p25Pend.active || (unsigned long)(::GetTickCount() - g_p25Pend.tick) < (unsigned long)cooptalk::kTalkReqWaitMs) return;
    g_p25Pend.active = 0;
    ++g_p25WhyB[cooptalk::kTalkWhyNoAnswer];
    TkLogP25(kTkP25LogNoAnswer, "[TALK] req=" + TkU(g_p25Pend.reqId) + " npc uid=" + TkU(g_p25Pend.npcUid) + " got no answer from the NPC's game within 30 s"
              " - the click does nothing");
}

/* TEST-ONLY talkprompt lever state (armed on the main thread by the verb, run at the safe point). */
static volatile LONG g_tkLeverPending = 0;
static int g_tkLeverMode = 0, g_tkLeverIndex = -1;
static unsigned int g_tkLeverNpc = 0, g_tkLeverTarget = 0;
static std::string g_tkLeverSid;
static long long g_tkLeverArmed = 0, g_tkLeverRan = 0, g_tkLeverSkipped = 0;

static void TkLeverSkip(const std::string& why) { ++g_tkLeverSkipped; DebugLog("[TALK] talkprompt skipped: " + why); }

/* P26f3: why the lever may not start a line (kTkLnOk = it may). */
enum { kTkLnOk = 0, kTkLnUnreadable, kTkLnSpeaker, kTkLnInterject, kTkLnCond, kTkLnAction, kTkLnGive, kTkLnNoText, kTkLnNoReply, kTkLnReasons };
static const char* const kTkLnReasonName[kTkLnReasons] = { "ok", "unreadable", "speakerNotMe", "interjection", "conditions", "actions",
                                                           "givesItem", "noText", "noUnconditionalReply" };

/* P26f3: kTkLnOk = a line the lever may start: the NPC speaks it (speaker +0x31C T_ME), not an interjection (+0x318), no condition
   (+0x1F8), no action (+0x210) and no item hand-over (+0xB0 - nothing runs on this game when it is said), at least one text
   (+0x220), and at least one child (+0x1E8, a DialogChoiceList: count +8, array +0x10) with no condition - getPlayerReplies
   0x679070 lists the children whose conditions pass, so B's window has a reply. +0x1E1 is NOT tested: the constructor 0x67A5E0
   sets it to 1 and reads "monologue" into it only for a DIALOGUE item (0x12), so it was 1 on every line (T653 usable 0). No C++ object. */
static int TkLineRejectPod(const void* line)
{
    if (line == 0) return kTkLnUnreadable;
    __try
    {
        const char* l = (const char*)line;
        if (*(const int*)(l + 0x31C) != 0) return kTkLnSpeaker;
        if (*(const char*)(l + 0x318) != 0) return kTkLnInterject;
        if (*(const int*)(l + 0x1F8) != 0) return kTkLnCond;
        if (*(const int*)(l + 0x210) != 0) return kTkLnAction;
        if (*(const int*)(l + 0xB0) != 0) return kTkLnGive;
        if (*(const int*)(l + 0x220) <= 0) return kTkLnNoText;
        const char* ch = *(const char* const*)(l + 0x1E8);
        if (ch == 0) return kTkLnNoReply;
        const unsigned int n = *(const unsigned int*)(ch + 8);
        const char* const* arr = *(const char* const* const*)(ch + 0x10);
        if (n == 0 || n > 256 || arr == 0) return kTkLnNoReply;
        for (unsigned int k = 0; k < n; ++k)
            if (arr[k] != 0 && *(const int*)(arr[k] + 0x1F8) == 0) return kTkLnOk;
        return kTkLnNoReply;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return kTkLnUnreadable; }
}

/* P26 stage 4 (lever only): 1 = one of line's unconditional replies (+0x1E8 children, condition count +0x1F8 == 0) leads to an NPC
   line (speaker +0x31C T_ME, unconditional) that has an unconditional reply itself - B's answer then brings a second NPC line with
   replies. TkLineRejectPod's reads, one and two levels down. No C++ object. */
static int TkLineTwoStepPod(const void* line)
{
    if (line == 0) return 0;
    __try
    {
        const char* ch = *(const char* const*)((const char*)line + 0x1E8);
        if (ch == 0) return 0;
        const unsigned int n = *(const unsigned int*)(ch + 8);
        const char* const* arr = *(const char* const* const*)(ch + 0x10);
        if (n == 0 || n > 256 || arr == 0) return 0;
        for (unsigned int a = 0; a < n; ++a)
        {
            const char* r = arr[a];
            if (r == 0 || *(const int*)(r + 0x1F8) != 0) continue;
            const char* rc = *(const char* const*)(r + 0x1E8);
            if (rc == 0) continue;
            const unsigned int m = *(const unsigned int*)(rc + 8);
            const char* const* ra = *(const char* const* const*)(rc + 0x10);
            if (m == 0 || m > 256 || ra == 0) continue;
            for (unsigned int b = 0; b < m; ++b)
            {
                const char* nl = ra[b];
                if (nl == 0 || *(const int*)(nl + 0x31C) != 0 || *(const int*)(nl + 0x1F8) != 0) continue;
                const char* nc = *(const char* const*)(nl + 0x1E8);
                if (nc == 0) continue;
                const unsigned int q = *(const unsigned int*)(nc + 8);
                const char* const* na = *(const char* const* const*)(nc + 0x10);
                if (q == 0 || q > 256 || na == 0) continue;
                for (unsigned int k = 0; k < q; ++k) if (na[k] != 0 && *(const int*)(na[k] + 0x1F8) == 0) return 1;
            }
        }
        return 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static int TkReplyPod(ReplyClickedFn fn, void* dlg, int index)
{
    __try { fn(dlg, index); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static int TkEndEntryPod(TkEndDialogueFn fn, void* dlg)
{
    __try { fn(dlg, true); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static bool TkLineLess(const std::pair<std::string, void*>& a, const std::pair<std::string, void*>& b) { return a.first < b.first; }

/* P26f3: the lever's own reads of the engine's dialogue objects (Read: build/decomp_6a3e70 / 671c30 / 679630 / 683890 / 67a5e0). */
const size_t kDlgConvMap = 0x1A0;       /* Dialogue: std::map<int event, DialogChoiceList*> (getConversationList 0x671C30); head +0x8, size +0x10 (= +0x1B0, startPlayerConversation's "has conversations" test) */
const size_t kTkGdType = 0x50;          /* GameData: itemType (_createData 0x6ADFF0) */
const int kTkEvPlayerTalk = 1;          /* EventTriggerEnum: the player talks to this NPC (sendEvent 0x683F00: event 1 -> startPlayerConversation) */
const int kTkTypeDialogue = 0x12, kTkTypeDialogueLine = 0x13;   /* itemType DIALOGUE / DIALOGUE_LINE (DialogDataManager::initialise 0x67D340) */
const int kTkLeverNpcCap = 8, kTkLeverTriesPerNpc = 6, kTkLeverTryCap = 12;

/* the Dialogue's conversation list for event ev, READ ONLY (the engine's lookup 0x6A3E70 inserts a missing key): an MSVC map
   node is left +0, parent +8, right +0x10, key +0x18, value +0x20, isnil +0x29. *mapSize = entries (-1 unreadable). No C++ object. */
static void* TkConvListPod(const void* dlg, int ev, long long* mapSize)
{
    *mapSize = -1;
    if (dlg == 0) return 0;
    __try
    {
        const char* d = (const char*)dlg;
        *mapSize = (long long)*(const unsigned long long*)(d + kDlgConvMap + 0x10);
        const char* head = *(const char* const*)(d + kDlgConvMap + 0x8);
        if (head == 0) return 0;
        const char* node = *(const char* const*)(head + 0x8);
        const char* res = head;
        for (int guard = 0; node != 0 && *(node + 0x29) == 0 && guard < 64; ++guard)
        {
            if (*(const int*)(node + 0x18) < ev) node = *(const char* const*)(node + 0x10);
            else { res = node; node = *(const char* const*)node; }
        }
        if (res == head || *(const int*)(res + 0x18) != ev) return 0;
        return *(void* const*)(res + 0x20);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *mapSize = -1; return 0; }
}

/* a DialogChoiceList (lektor<DialogLineData*>: count +8, array +0x10): its size (0 = none / unreadable) and element k. No C++ object. */
static int TkChoiceCountPod(const void* list)
{
    if (list == 0) return 0;
    __try
    {
        const unsigned int n = *(const unsigned int*)((const char*)list + 8);
        if (n > 4096 || (n > 0 && *(void* const*)((const char*)list + 0x10) == 0)) return 0;
        return (int)n;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static void* TkChoiceAtPod(const void* list, int k)
{
    __try { return (*(void* const* const*)((const char*)list + 0x10))[k]; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* a conversation-list entry: 1 readable. *type = its GameData's itemType, *mono = a DIALOGUE's "monologue" (+0x1E1; 0 for any
   other item - the constructor reads it only for 0x12), *conds = its conditions (+0x1F8), *kids = its children (+0x1E8). No C++ object. */
static int TkRootPod(const void* root, int* type, int* mono, int* conds, void** kids)
{
    *type = -1; *mono = 0; *conds = 0; *kids = 0;
    if (root == 0) return 0;
    __try
    {
        const char* r = (const char*)root;
        const char* gd = *(const char* const*)(r + kLineGameData);
        if (gd == 0) return 0;
        *type = *(const int*)(gd + kTkGdType);
        *mono = (*type == kTkTypeDialogue && *(const char*)(r + 0x1E1) != 0) ? 1 : 0;
        *conds = *(const int*)(r + 0x1F8);
        *kids = *(void* const*)(r + 0x1E8);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

struct TkLineTally { int seen, noSid, usable; int rej[kTkLnReasons]; };
static void TkTallyZero(TkLineTally* t) { t->seen = 0; t->noSid = 0; t->usable = 0; for (int i = 0; i < kTkLnReasons; ++i) t->rej[i] = 0; }

static std::string TkTallyStr(const TkLineTally& t)
{
    std::string s = "seen=" + TkI(t.seen) + " rejected[";
    for (int i = 1; i < kTkLnReasons; ++i) s += std::string(i > 1 ? " " : "") + kTkLnReasonName[i] + "=" + TkI(t.rej[i]);
    return s + "] noSid=" + TkI(t.noSid) + " usable=" + TkI(t.usable);
}

/* one line seen by the search: tallied, and kept (once) when the lever may start it. */
static void TkLeverTakeLine(void* line, TkLineTally* t, std::vector<std::pair<std::string, void*> >* out)
{
    ++t->seen;
    const int r = TkLineRejectPod(line);
    if (r != kTkLnOk) { ++t->rej[r]; return; }
    const std::string sid = TkLineSid(line);
    if (sid.empty()) { ++t->noSid; return; }
    for (size_t k = 0; k < out->size(); ++k) if ((*out)[k].second == line) return;   /* the same line under two conversations */
    ++t->usable;
    out->push_back(std::make_pair(sid, line));
}

/* (a) the NPC's OWN lines the way the engine picks for a player talk: event 1's conversation roots in list order (score order,
   DialogChoiceList::add 0x6AE1C0), unconditional roots first; a root that is a DIALOGUE (an empty node) gives its children,
   any other entry is a line itself; a monologue gives nothing. */
static void TkLeverOwnLines(void* evList, TkLineTally* t, int* roots, int* mono, int* condRoots, std::vector<std::pair<std::string, void*> >* out)
{
    const int n = TkChoiceCountPod(evList);
    for (int pass = 0; pass < 2; ++pass)
        for (int k = 0; k < n; ++k)
        {
            void* root = TkChoiceAtPod(evList, k);
            int ty = -1, m = 0, c = 0; void* kids = 0;
            const int ok = TkRootPod(root, &ty, &m, &c, &kids);
            if (pass == 0) { ++*roots; if (ok && m) ++*mono; if (ok && c) ++*condRoots; }
            if (!ok) { if (pass == 0) { ++t->seen; ++t->rej[kTkLnUnreadable]; } continue; }
            if (m != 0 || (c != 0) != (pass == 1)) continue;
            if (ty != kTkTypeDialogue) { TkLeverTakeLine(root, t, out); continue; }
            const int nk = TkChoiceCountPod(kids);
            for (int j = 0; j < nk; ++j) TkLeverTakeLine(TkChoiceAtPod(kids, j), t, out);
        }
}

/* (a) the fallback: every DIALOGUE_LINE in the game data (the container DialogDataManager::initialise 0x67D340 walks), in
   string-id order. *listed = items listed, *implausible = unreadable GameData, *noObj = no DialogLineData (getData 0). */
static void TkLeverGlobalLines(DlgGetDataFn gfn, TkLineTally* t, int* listed, int* implausible, int* noObj, std::vector<std::pair<std::string, void*> >* out)
{
    lektor<GameData*> list;
    coop::GameWorldPtr()->gamedata.listRecordsOfType(list, (itemType)kTkTypeDialogueLine);
    *listed = (int)list.size();
    for (lektor<GameData*>::iterator it = list.begin(); it != list.end(); ++it)
    {
        ::GameData* gd = *it;
        if (gd == 0 || SayPlausiblePtr(gd) == 0) { ++*implausible; continue; }
        void* line = TkGetLinePod(gfn, gd);
        if (line == 0) { ++*noObj; continue; }
        TkLeverTakeLine(line, t, out);
    }
    std::sort(out->begin(), out->end(), TkLineLess);
}

struct TkLeverNpc { float d; ::Character* c; unsigned int u; };
static bool TkLeverNpcLess(const TkLeverNpc& a, const TkLeverNpc& b) { return a.d < b.d || (a.d == b.d && a.u < b.u); }

/* the lever, start: the engine's startPlayerConversation ENTRY (through its hook - the stage-2 intercept) for an NPC this game
   owns toward the other player's character. P26f3: `near` tries up to 8 non-animal NPCs nearest first; `auto` takes the NPC's own
   player-talk lines (else the global list); up to 6 tries per NPC, 12 in all, until a PROMPT goes out. */
/* T-1145 (owner 1559 a) TEST-ONLY `talktest dialogue`: set by TalkTestDialogueArm (command channel, MAIN THREAD), read by TkLeverStart
   at the K2 safe point. g_ttdOn: this start may target this game's own character (its window opens here) and every reply is listed
   (TtdList); g_ttdFac: the speaker is the nearest squad leader of that faction this game drives (TtdLeaderPick). talkprompt clears
   both. g_ttdNpcUid / g_ttdTargetUid: the last start's speaker and target, for `talktest replies`. */
static int g_ttdOn = 0;
static std::string g_ttdFac;
static unsigned int g_ttdNpcUid = 0, g_ttdTargetUid = 0;
static volatile LONG g_ttdListPending = 0;
static long long g_ttdArmed = 0, g_ttdStarted = 0, g_ttdLists = 0;
static void TtdList(void* dlg, ::Character* npc, ::Character* target, const char* tag);
static ::Character* TtdLeaderPick(const std::string& facKey, ::Character* target, float* dist, std::string* why);
static void TtdListLast();

static void TkLeverStart()
{
    if (!g_tkOn || kDialogueStartPlayerConvRva == 0) { TkLeverSkip("the hooks are not installed (forwarding OFF)"); return; }
    ::Character* ref = 0; Ogre::Vector3 rpos;
    const int cap = MirrorCapacity();
    for (int i = 0; i < cap && ref == 0; ++i)
    {
        unsigned int u = 0; ::Character* c = 0; ::Faction* f = 0;
        if (!MirrorSlot(i, &u, &c) || u == 0 || !net::IsUidMine(u)) continue;
        if (!CrimeFactionOf(c, &f) || f == 0 || !IsPlayerFaction(f)) continue;
        if (!SafeReadPosition(c, &rpos)) continue;
        ref = c;
    }
    ::Character* target = 0; unsigned int tuid = 0; float tdist = -1.0f;
    if (g_tkLeverTarget != 0)
    {
        target = FindSpawned(g_tkLeverTarget);
        if (target == 0 || SayPlausiblePtr(target) == 0 || (net::IsUidMine(g_tkLeverTarget) && !g_ttdOn)) { TkLeverSkip("target uid " + TkU(g_tkLeverTarget) + (g_ttdOn ? " is not here" : " is not the other player's character here")); return; }   /* T-1145: talktest dialogue may name this game's own character */
        tuid = g_tkLeverTarget;
    }
    else
    {
        if (ref == 0) { TkLeverSkip("no own player-faction character with a readable position to search near"); return; }
        float best = kTalkNearMax;
        for (int i = 0; i < cap; ++i)
        {
            unsigned int u = 0; ::Character* c = 0; ::Faction* f = 0; Ogre::Vector3 q;
            if (!MirrorSlot(i, &u, &c) || u == 0 || net::IsUidMine(u)) continue;
            if (!CrimeFactionOf(c, &f) || f == 0 || !IsPeerFaction(f)) continue;
            if (!SafeReadPosition(c, &q)) continue;
            const float dx = q.x - rpos.x, dz = q.z - rpos.z, d = sqrtf(dx * dx + dz * dz);
            if (d < best || (d == best && target != 0 && u < tuid)) { best = d; target = c; tuid = u; }
        }
        if (target == 0) { TkLeverSkip("no character of the other player within 3000 u of this game's first own player character"); return; }
        tdist = best;
    }
    Ogre::Vector3 tpos;
    if (!SafeReadPosition(target, &tpos)) { TkLeverSkip("the target's position is unreadable"); return; }
    /* P26f3 (b): the NPCs to try. An explicit uid is taken as given; `near` ranks every living, conscious non-player character this
       game owns with a Dialogue within 3000 u of the target, animals skipped (GroundAnimalAppPod == 1), nearest first, at most 8. */
    std::vector<TkLeverNpc> pool;
    int inRange = 0, animals = 0;
    if (g_ttdOn && !g_ttdFac.empty())
    {   /* T-1145 talktest dialogue leader:<faction> */
        float ld = -1.0f; std::string lwhy;
        ::Character* lead = TtdLeaderPick(g_ttdFac, target, &ld, &lwhy);
        if (lead == 0) { TkLeverSkip("talktest dialogue: " + lwhy); return; }
        TkLeverNpc e; e.d = ld; e.c = lead; e.u = FindSpawnedUid(lead);
        pool.push_back(e);
    }
    else if (g_tkLeverNpc != 0)
    {
        ::Character* one = FindSpawned(g_tkLeverNpc);
        if (one == 0 || SayPlausiblePtr(one) == 0 || !net::IsUidMine(g_tkLeverNpc)) { TkLeverSkip("NPC uid " + TkU(g_tkLeverNpc) + " is not a character this game owns"); return; }
        TkLeverNpc e; e.d = -1.0f; e.c = one; e.u = g_tkLeverNpc;
        pool.push_back(e);
    }
    else
    {
        if (coop::GameWorldPtr() == 0) { TkLeverSkip("no GameWorld to walk"); return; }
        const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
        if (all.size() > 20000) { TkLeverSkip("the character update list has an implausible size"); return; }
        for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
        {
            ::Character* c = *it; ::Faction* f = 0; Ogre::Vector3 q;
            if (c == target || SayPlausiblePtr(c) == 0 || !CrimeFactionOf(c, &f) || f == 0) continue;
            if (IsPlayerFaction(f) || IsPeerFaction(f)) continue;
            if (CrimeIsDead(c) != 0 || IsDownedCharacter(c)) continue;
            const unsigned int u = FindSpawnedUid(c);
            if (u == 0 || !net::IsUidMine(u)) continue;   /* the other game must have a copy, and this game must own it */
            if (TkDialogueOf(c) == 0 || !SafeReadPosition(c, &q)) continue;
            const float dx = q.x - tpos.x, dz = q.z - tpos.z, d = sqrtf(dx * dx + dz * dz);
            if (!(d < kTalkNearMax)) continue;
            ++inRange;
            if (GroundAnimalAppPod(c) == 1) { ++animals; continue; }   /* P26f3 (b): T653 picked 'Bonedog' */
            TkLeverNpc e; e.d = d; e.c = c; e.u = u;
            pool.push_back(e);
        }
        std::sort(pool.begin(), pool.end(), TkLeverNpcLess);
        if (pool.size() > (size_t)kTkLeverNpcCap) pool.resize((size_t)kTkLeverNpcCap);
        if (pool.empty())
        {
            TkLeverSkip("no living, conscious, non-animal non-player character this game owns with a Dialogue within 3000 u of the target ("
                        + TkI(inRange) + " in range, " + TkI(animals) + " animals skipped)");
            return;
        }
    }
    DebugLog("[TALK] talkprompt pool=" + TkI((long long)pool.size()) + (g_tkLeverNpc != 0 ? std::string(" (explicit uid)") : (" (in range " + TkI(inRange)
             + ", animals skipped " + TkI(animals) + ", cap " + TkI(kTkLeverNpcCap) + ")")) + " target uid=" + TkU(tuid) + " '" + TkNameStr(target) + "'");
    if (kDialogDataGetDataRva == 0 || coop::GameWorldPtr() == 0) { TkLeverSkip("DialogDataManager::getData is not in the address table"); return; }
    const DlgGetDataFn gfn = (DlgGetDataFn)(g_base + (uintptr_t)kDialogDataGetDataRva);
    void* sidLine = 0;
    if (!g_tkLeverSid.empty())
    {
        ::GameData* gd = coop::GameWorldPtr()->gamedata.getData(g_tkLeverSid);
        sidLine = (gd != 0) ? TkGetLinePod(gfn, gd) : 0;
        if (sidLine == 0) { TkLeverSkip("line " + g_tkLeverSid + " has no dialogue line object in this game"); return; }
    }
    const StartPlayerConvFn entry = (StartPlayerConvFn)(g_base + (uintptr_t)kDialogueStartPlayerConvRva);   /* the engine's entry (hooked) */
    const long long p0 = g_tkPromptSent;
    std::vector<std::pair<std::string, void*> > global;   /* (a) computed once, only when an NPC's own conversations give no usable line */
    int globalDone = 0;
    int tries = 0, npcsTried = 0, lastCands = 0, lastUsable = 0;
    ::Character* npc = pool[0].c; unsigned int nuid = pool[0].u; float ndist = pool[0].d;
    std::string src = "none";
    for (size_t ni = 0; ni < pool.size() && g_tkPromptSent == p0 && tries < kTkLeverTryCap; ++ni)
    {
        npc = pool[ni].c; nuid = pool[ni].u; ndist = pool[ni].d;
        ++npcsTried;
        void* dlg = TkDialogueOf(npc);
        long long mapSize = -1;
        void* evList = (dlg != 0) ? TkConvListPod(dlg, kTkEvPlayerTalk, &mapSize) : 0;
        std::vector<std::pair<std::string, void*> > own;
        TkLineTally ot; TkTallyZero(&ot);
        int roots = 0, mono = 0, condRoots = 0;
        if (evList != 0) TkLeverOwnLines(evList, &ot, &roots, &mono, &condRoots, &own);
        const std::vector<std::pair<std::string, void*> >* cands = &own;
        std::string next;
        if (dlg == 0) { cands = 0; next = "the NPC's Dialogue does not read as one - next NPC"; }
        else if (sidLine != 0) { src = "sid"; next = "explicit line " + g_tkLeverSid; }
        else if (mapSize <= 0) { cands = 0; next = "no conversations (Dialogue+0x1B0 = " + TkI(mapSize) + ": startPlayerConversation 0x683890 ends at once) - next NPC"; }
        else if (!own.empty()) { src = "own"; next = "trying own lines"; }
        else
        {
            if (!globalDone)
            {
                globalDone = 1;
                TkLineTally gt; TkTallyZero(&gt);
                int listed = 0, implausible = 0, noObj = 0;
                TkLeverGlobalLines(gfn, &gt, &listed, &implausible, &noObj, &global);
                DebugLog("[TALK] talkprompt global DIALOGUE_LINE(19) listed=" + TkI(listed) + " implausible=" + TkI(implausible)
                         + " noLineObject=" + TkI(noObj) + " " + TkTallyStr(gt));
            }
            cands = &global;
            src = "global";
            next = global.empty() ? std::string("no own usable line and no global one - next NPC") : ("no own usable line: global fallback (" + TkI((long long)global.size()) + " usable)");
        }
        char nb[200];
        std::sprintf(nb, "[TALK] talkprompt npc #%d uid=%u dist=%.1f convMap=%lld ev1List=%s roots=%d (monologue %d, conditional %d) own: ",
                     npcsTried, nuid, ndist, mapSize, evList != 0 ? "yes" : "none", roots, mono, condRoots);
        DebugLog(std::string(nb) + TkTallyStr(ot) + " -> " + next + " npc='" + TkNameStr(npc) + "'");
        if (cands == 0) continue;
        std::vector<std::pair<std::string, void*> > one;
        if (sidLine != 0) { one.push_back(std::make_pair(g_tkLeverSid, sidLine)); cands = &one; }
        std::vector<std::pair<std::string, void*> > ordered;   /* P26 stage 4: two-step lines first (a second NPC line to answer) */
        for (size_t k = 0; k < cands->size(); ++k) if (TkLineTwoStepPod((*cands)[k].second)) ordered.push_back((*cands)[k]);
        for (size_t k = 0; k < cands->size(); ++k) if (!TkLineTwoStepPod((*cands)[k].second)) ordered.push_back((*cands)[k]);
        cands = &ordered;
        lastCands = (int)cands->size();
        lastUsable = (sidLine != 0) ? 1 : (src == "own" ? ot.usable : (int)global.size());
        int t = 0;
        for (size_t k = 0; k < cands->size() && t < kTkLeverTriesPerNpc && tries < kTkLeverTryCap; ++k)
        {
            ++t; ++tries;
            const long long before = g_tkPromptSent;
            int started = 0;
            const int called = TkStartPod(entry, dlg, target, (*cands)[k].second, &started);
            if (g_ttdOn)
            {   /* T-1145 talktest dialogue: the replies the engine offered on the line it opened, with their conditions' answers */
                if (started) ++g_ttdStarted;
                g_ttdNpcUid = nuid; g_ttdTargetUid = tuid;
                TtdList(dlg, npc, target, started ? "start" : "start refused");
            }
            TkRunEndLater();   /* a try that was not forwarded ends now, so the next try starts clean */
            DebugLog("[TALK] talkprompt try " + TkI(tries) + " npc uid=" + TkU(nuid) + " src=" + src + " line=" + (*cands)[k].first + " called="
                     + TkI(called) + " started=" + TkI(started) + " promptSent=" + TkI(g_tkPromptSent - before)
                     + " twoStep=" + TkI(TkLineTwoStepPod((*cands)[k].second)));   /* P26 stage 4 */
            if (g_tkPromptSent > before) break;
        }
    }
    ++g_tkLeverRan;
    char b[400];
    std::sprintf(b, "[TALK] talkprompt npc uid=%u dist=%.1f -> target uid=%u dist=%.1f candidates=%d (usable %d) tries=%d promptSent=%lld host=%d"
                 " src=%s npcsTried=%d pool=%d animalsSkipped=%d",
                 nuid, ndist, tuid, tdist, lastCands, lastUsable, tries, g_tkPromptSent - p0, net::SessionIsHost() ? 1 : 0,
                 src.c_str(), npcsTried, (int)pool.size(), animals);
    DebugLog(std::string(b) + " npc='" + TkNameStr(npc) + "' target='" + TkNameStr(target) + "'");
}

static int TkAnswerActPick(void* dlg, int act, int* pick, std::string* replies);   /* talkprompt answer act - defined with the TALKSIGHT scan helpers */
static int TkJoinActFind(void* dlg, int act, void** hit, int* depth, int* searched);   /* talkprompt joinact - defined with TkAnswerActPick */

static int WgWindow(void** win, void** dlg);   /* the one dialogue window and the Dialogue it shows - with the window guard below */

#ifdef SW_DEV_BUILD
static void TtcRun();   /* talktest cond - beside its arm */
static volatile LONG g_ttcPending = 0;
#endif

static void TkLeverDrain()
{
    if (::InterlockedExchange(&g_ttdListPending, 0) != 0) TtdListLast();   /* T-1145 talktest replies */
#ifdef SW_DEV_BUILD
    if (::InterlockedExchange(&g_ttcPending, 0) != 0) TtcRun();
#endif
    if (::InterlockedExchange(&g_tkLeverPending, 0) == 0) return;
    if (g_tkLeverMode == cooptalk::kTalkLeverStart) { TkLeverStart(); return; }
    /* answer / answer act / close act on the mirrored conversation while one is open; otherwise on the conversation this game's
       own window shows (this game's own player talking to an NPC here), when its owner is a live character whose Dialogue is
       still that one. close on the own window ends this game's own conversation through the same hooked endDialogue, so a test
       can clear the talk window that stays open over the character editor after joinact ran a line's actions. */
    void* ownWin = 0; void* ownDlg = 0;
    const int ownShown = g_tkMirror.active ? 0 : WgWindow(&ownWin, &ownDlg);
    const int ownLive = (ownShown == 1) ? TkLiveOwner(ownDlg, SayReadPtr(ownDlg, kDlgMe)) : 0;
    const char* why = "";
    const int use = cooptalk::LeverWindowPick(g_tkLeverMode, g_tkMirror.active ? 1 : 0, ownShown, ownLive, &why);
    if (use == cooptalk::kLeverWinNone) { TkLeverSkip(why); return; }
    if (use == cooptalk::kLeverWinMirror && !TkMirrorLive(g_tkMirror)) { TkLeverSkip("the mirrored NPC copy is gone or its Dialogue moved (TkApplyEnd's liveness check)"); return; }   /* P26s1 fold 1 M4 */
    void* const dlg = (use == cooptalk::kLeverWinMirror) ? g_tkMirror.dlg : ownDlg;
    const std::string which = (use == cooptalk::kLeverWinMirror) ? std::string("the mirrored window")
                            : ("this game's own window (npc uid=" + TkU(FindSpawnedUid(SayReadPtr(dlg, kDlgMe))) + ")");
    if (g_tkLeverMode == cooptalk::kTalkLeverJoinAct)
    {
        /* joinact <type>: the first line (fewest steps down) in the open conversation's whole line tree whose actions hold the
           type, then the engine's own _doActions on that line through its hooked entry - what the engine runs for a clicked reply's
           line, so hire.cpp's detour and the engine's recruit step run as in play. The lines on the way are not said. */
        void* hit = 0;
        int depth = -1, searched = 0;
        const std::string head = "[TALK] talkprompt joinact " + TkI(g_tkLeverIndex) + " on " + which + ": ";
        ::Faction* const meFac = (::Faction*)SayReadPtr(SayReadPtr(dlg, kDlgMe), kRootFaction);
        if (meFac != 0 && IsPlayerFaction(meFac))
        {
            ++g_tkLeverSkipped;
            DebugLog(head + "the npc is in this game's player faction already - not run (searched 0 lines)");
            return;
        }
        TkJoinActFind(dlg, g_tkLeverIndex, &hit, &depth, &searched);
        if (hit == 0)
        {
            ++g_tkLeverSkipped;
            DebugLog(head + "no line carries it (searched " + TkI(searched) + " lines)");
            return;
        }
        const std::string at = "line " + TkLineSid(hit) + " at depth " + TkI(depth) + " (searched " + TkI(searched) + " lines)";   /* read before: the line may end the conversation */
        const int ran = HireCallDoActionsEntry(dlg, hit);
        if (ran != 1)
        {
            ++g_tkLeverSkipped;
            DebugLog(head + at + " -> _doActions NOT called: " + (ran == -1 ? std::string("the engine faulted (caught)")
                                                                            : std::string("hire.cpp's _doActions hook or its address is missing")));
            return;
        }
        ++g_tkLeverRan;
        DebugLog(head + at + " -> _doActions called");
        return;
    }
    if (g_tkLeverMode == cooptalk::kTalkLeverAnswerAct)
    {
        /* answer act <type>: the reply whose line (or a line up to 3 below it) carries the action, read from the conversation's
           current line on this game - then the same click as `answer <k>` */
        int k = -1;
        std::string replies;
        TkAnswerActPick(dlg, g_tkLeverIndex, &k, &replies);
        if (k < 0)
        {
            ++g_tkLeverSkipped;
            DebugLog("[TALK] talkprompt answer act " + TkI(g_tkLeverIndex) + " on " + which + ": no reply carries it - replies [" + replies + "]");
            return;
        }
        if (kDialogueReplyClickedRva == 0) { TkLeverSkip("replyClicked is not in the address table"); return; }
        const ReplyClickedFn fn = (ReplyClickedFn)(g_base + (uintptr_t)kDialogueReplyClickedRva);   /* the engine's entry (hooked) */
        const int called = TkReplyPod(fn, dlg, k);
        ++g_tkLeverRan;
        DebugLog("[TALK] talkprompt answer act " + TkI(g_tkLeverIndex) + " on " + which + ": reply " + TkI(k) + " carries it - replies ["
                 + replies + "] called=" + TkI(called) + " (through the replyClicked hook)");
        return;
    }
    if (g_tkLeverMode == cooptalk::kTalkLeverAnswer)
    {
        if (kDialogueReplyClickedRva == 0) { TkLeverSkip("replyClicked is not in the address table"); return; }
        const ReplyClickedFn fn = (ReplyClickedFn)(g_base + (uintptr_t)kDialogueReplyClickedRva);   /* the engine's entry (hooked) */
        const int called = TkReplyPod(fn, dlg, g_tkLeverIndex);
        ++g_tkLeverRan;
        DebugLog("[TALK] talkprompt answer " + TkI(g_tkLeverIndex) + " on " + which + " called=" + TkI(called) + " (through the replyClicked hook)");
        return;
    }
    if (kTkEndDialogueRva == 0) { TkLeverSkip("endDialogue is not in the address table"); return; }
    const TkEndDialogueFn fn = (TkEndDialogueFn)(g_base + (uintptr_t)kTkEndDialogueRva);   /* the engine's entry (hooked) */
    const int called = TkEndEntryPod(fn, dlg);   /* the mirrored Dialogue, or this game's own one */
    ++g_tkLeverRan;
    DebugLog("[TALK] talkprompt close on " + which + " called=" + TkI(called) + " (through the endDialogue hook)");
}

/* P26s1 fold 1 L4: a PROMPT held too long (the world was blocked) is not shown - SHOW_FAILED, so the NPC's game ends its side.
   P26s4 fold 1 M2: a NEXT-line PROMPT of the mirrored conversation also turns the mirror off and ends the copy's conversation,
   as TkApplyNextPrompt's failure path does (mirror off first: the end is ours, not the player's CLOSED). MAIN THREAD, the world
   not blocked (TkSafePoint). */
static void TkPromptAged(const cooptalk::TalkMsg& m, unsigned int peer, LONG age)
{
    ++g_tkPromptAged;
    int closed = -1;
    if (g_tkMirror.active && cooplive::SamePlayer(g_tkMirror.peer, peer, coop::LinkPeerSlot()) && g_tkMirror.convId == m.convId)
    {
        const TkMirror mi = g_tkMirror;
        TkMirrorOff();
        closed = 0;
        if (TkMirrorLive(mi) && TkDlgBusy(mi.dlg))
        {
            g_tkApplyDlg = mi.dlg;
            closed = TkEndPod(mi.dlg);
            g_tkApplyDlg = 0;
        }
    }
    cooptalk::TalkMsg a;
    a.kind = cooptalk::kTalkAnswer; a.convId = m.convId; a.npcUid = m.npcUid; a.targetUid = m.targetUid;
    a.result = cooptalk::kTalkAnsShowFailed; a.index = -1;
    const int sent = net::SendTalk(a) ? 1 : 0;
    TkLogFail("[TALK] B PROMPT conv=" + TkU(m.convId) + " from peer " + TkU(peer) + " waited " + TkI(age)
              + " safe points (the world was blocked) - NOT shown: ANSWER SHOW_FAILED " + (sent ? "sent" : "FAILED (link down)")
              + (closed < 0 ? std::string() : " - the mirrored window closed (endDialogue=" + TkI(closed) + ")"));
}

/* P26s1 fold 1 M2 / M5: A - an open forwarded conversation whose NPC no longer owns its Dialogue ends (END ENGINE; nothing to call),
   an open mark with no conversation is dropped. B - the mirror must still be the copy's Dialogue, and once this game's window has
   shown it, the window must still show it: otherwise CLOSED (and the copy's conversation ends, which leaves another window alone -
   DialogueWindow::hide only hides its own Dialogue). MAIN THREAD, the world not blocked. */
static void TkSweep()
{
    std::vector<TkLater> gone;
    for (std::map<void*, TkConv>::iterator it = g_tkConvs.begin(); it != g_tkConvs.end(); ++it)
        if (!TkLiveOwner(it->first, it->second.me)) { TkLater l; l.dlg = it->first; l.me = it->second.me; gone.push_back(l); }
    for (size_t k = 0; k < gone.size(); ++k)
    {
        ++g_tkSweptConv;
        TkEndOwn(gone[k].dlg, gone[k].me, cooptalk::kTalkEndEngine, "its NPC is gone or its Dialogue moved (liveness sweep)", 0);
    }
    for (int i = 0; i < kTkMarks; ++i)
    {
        void* d = g_tkMarks[i].dlg;
        if (d != 0 && g_tkMarks[i].state == 2 && g_tkConvs.find(d) == g_tkConvs.end()) { ++g_tkSweptConv; TkMarkDrop(i); }
    }
    if (!g_tkMirror.active) return;
    if (!TkMirrorLive(g_tkMirror))
    {
        ++g_tkSweptMirror;
        TkMirrorClosed(g_tkMirror.dlg, "the NPC copy is gone or its Dialogue moved (liveness sweep)", 1);
        return;
    }
    if (TkTellClosed(g_tkMirror)) return;   /* its window closed before its closing line was told: the END follows */
    void* w = TkWindowDlg();
    if (w == g_tkMirror.dlg) { g_tkMirror.seen = 1; return; }
    if (w == (void*)1 || (w == 0 && !g_tkMirror.seen)) return;   /* no window row / not shown yet (a queued show) */
    const TkMirror mi = g_tkMirror;
    ++g_tkWinOther;
    TkMirrorClosed(mi.dlg, w != 0 ? "this game's window now shows another conversation" : "this game's window was closed");
    g_tkApplyDlg = mi.dlg;
    const int ended = TkEndPod(mi.dlg);
    g_tkApplyDlg = 0;
    TkLog("[TALK] B mirrored conversation conv=" + TkU(mi.convId) + " ended on the copy (endDialogue=" + TkI(ended) + ")");
}

/* P26s5 fold 5 (owner decision 229): a forwarded conversation waits for the player's ANSWER with no time limit, as in single player.
   The one bound left: a HELD END (fold 2 / 3) waiting for the other game's ACT_RESULT - a machine reply, answered at that game's
   next safe point - ends kTkHeldEndWaitMs after it was held: the engine's endDialogue (not again when the engine already ended it)
   and END TIMEOUT, nothing of the held part run (a late ACT_RESULT then finds no conversation). The clock is on the conversation
   (endClock), so dropping its hold at the 16-cap cannot lose it. MAIN THREAD, the world not blocked. */
static void TkTimeouts()
{
    const unsigned long now = ::GetTickCount();
    TkRefundPay();   /* T-858: refunds that waited for the money to be movable */
    std::vector<TkLater> late;
    for (std::map<void*, TkConv>::iterator it = g_tkConvs.begin(); it != g_tkConvs.end(); ++it)
        if (it->second.endClock && (unsigned long)(now - it->second.endTick) >= (unsigned long)kTkHeldEndWaitMs)
        { TkLater l; l.dlg = it->first; l.me = it->second.me; late.push_back(l); }
    for (size_t k = 0; k < late.size(); ++k)
    {
        ++g_tkTimeouts;
        TkEndOwn(late[k].dlg, late[k].me, cooptalk::kTalkEndTimeout,
                 "no ACT_RESULT within 30 s for the held end (a lost answer from the other game) - nothing of the held part ran", 1);
    }
}

/* P26 stage 4: a link lost while the world was blocked - A ends the conversations whose marks it kept (the window stayed shut), B
   closes the mirrored window, now that the engine may be called. A Dialogue whose mark moved on (released, restarted) or a copy that
   is gone is left alone. MAIN THREAD, the world not blocked. */
static void TkLinkLaterRun()
{
    std::vector<TkLater> a;
    a.swap(g_tkLinkLaterA);
    for (size_t k = 0; k < a.size(); ++k)
    {
        const int i = TkMarkFind(a[k].dlg);
        if (i < 0 || (g_tkMarks[i].state != 1 && g_tkMarks[i].state != 2)) continue;
        TkEndOwn(a[k].dlg, a[k].me, 0, "the link to the other game was lost (ended once the world unblocked)", 1);
    }
    if (!g_tkLinkLaterB.active) return;
    const TkMirror mi = g_tkLinkLaterB;
    g_tkLinkLaterB.active = 0;
    if (g_tkMirror.active && g_tkMirror.dlg == mi.dlg) return;   /* a new mirror owns that Dialogue now */
    if (!TkMirrorLive(mi) || (TkWindowDlg() != mi.dlg && !TkDlgBusy(mi.dlg))) return;
    g_tkApplyDlg = mi.dlg;
    const int ended = TkEndPod(mi.dlg);
    g_tkApplyDlg = 0;
    TkLog("[TALK] B mirrored window conv=" + TkU(mi.convId) + " closed once the world unblocked: the link to the NPC's game was lost (endDialogue="
          + TkI(ended) + ")");
}

/* T-737: the talk cursor ('TALK CURSOR' below) */
void TalkCursorApplyAsk(const cooptalk::TalkMsg& m, unsigned int peer);
void TalkCursorApplyAnswer(const cooptalk::TalkMsg& m, unsigned int peer);
static void TalkPartArrived(const cooptalk::TalkMsg& m, unsigned int peer);    /* below, 'THE LISTENER'S PART' */
static void TalkPartAnswered(const cooptalk::TalkMsg& m, unsigned int peer);
void TalkCursorDrain();
void TalkCursorForgetPeer(unsigned int peer);
std::string TalkCursorCountsString();

static void TkSafePoint()
{
    ::InterlockedIncrement(&g_tkGen);
    g_tkOrderP25N = 0;   /* T-726: TkP25Drain (below) writes this safe point's notes; cleared first, so a return before it leaves no note of an earlier safe point for TalkOrderDrain to match */
    if (EngineWritesBlocked()) return;   /* held: the inbound queue and the lever wait for the world */
    TkLinkLaterRun();   /* P26 stage 4 */
    TkRunEndLater();
    for (int i = 0; i < kTkMarks; ++i)
    {
        void* d = g_tkMarks[i].dlg;
        if (d == 0) continue;
        const LONG st = g_tkMarks[i].state;
        if (st == 5)   /* P26s1 fold 1 H1: released off the main thread */
        {
            /* P26s1 fold 2 N6: counted once, as releasedOff (TkRelease's off-thread flip) - not again as released */
            TkCancelEndLater(d);
            TkEndOwn(d, g_tkMarks[i].me, cooptalk::kTalkEndRestarted, "the NPC started a conversation with a character that is not the other player's (off the main thread)", 0);
        }
        else if (st == 3)
        {
            std::map<void*, TkConv>::iterator e3 = g_tkConvs.find(d);   /* P26s5 fold 4: the engine had ended it already (fold 3) - its later end off the main thread is not this side's */
            if (e3 != g_tkConvs.end() && e3->second.engineEnded && ::InterlockedCompareExchange(&g_tkMarks[i].state, 2, 3) == 3) ++g_tkEndReEnd;
            else TkEndOwn(d, g_tkMarks[i].me, cooptalk::kTalkEndEngine, "the engine ended it off the main thread", 0);
        }
        else if (st == 1 && g_tkGen - g_tkMarks[i].gen > 2 && g_tkConvs.find(d) == g_tkConvs.end())
        {
            ++g_tkOrphans;
            TkEndOwn(d, g_tkMarks[i].me, 0, "an off-thread start whose ring entry was lost", 1);
        }
    }
    if (::InterlockedExchange(&g_tkMirrorClosedOff, 0) != 0 && g_tkMirror.active) TkMirrorClosed(g_tkMirror.dlg, "an off-thread end");
    TkTellLateDrain();
    TkSweep();   /* P26s1 fold 1 M2 / M5 */
    std::vector<TkIn> in;
    in.swap(g_tkInbound);
    for (size_t k = 0; k < in.size(); ++k)
    {
        const cooptalk::TalkMsg& m = in[k].m;
        if (m.kind == cooptalk::kTalkPrompt && g_tkGen - in[k].gen > kTkPromptMaxAge) { TkPromptAged(m, in[k].peer, g_tkGen - in[k].gen); continue; }   /* P26s1 fold 1 L4 */
        if (m.kind == cooptalk::kTalkPrompt) TkApplyPrompt(m, in[k].peer);
        else if (m.kind == cooptalk::kTalkAnswer) TkApplyAnswer(m, in[k].peer);
        else if (m.kind == cooptalk::kTalkEnd) TkApplyEnd(m, in[k].peer);
        else if (m.kind == cooptalk::kTalkAct) TkApplyAct(m, in[k].peer);               /* P26 stage 5: B */
        else if (m.kind == cooptalk::kTalkPart) TalkPartArrived(m, in[k].peer);   /* the listener's game */
        else if (m.kind == cooptalk::kTalkActResult && m.convId == 0) TalkPartAnswered(m, in[k].peer);   /* the speaker's game */
        else if (m.kind == cooptalk::kTalkActResult) { if (!TkActResDropTake(m, in[k].peer)) TkApplyActResult(m, in[k].peer); }   /* P26 stage 5: A; T-858 test drop */
        else if (m.kind == cooptalk::kTalkRequest) TkApplyRequest(m, in[k].peer);       /* P25: A */
        else if (m.kind == cooptalk::kTalkCursorAsk) TalkCursorApplyAsk(m, in[k].peer);         /* T-737: the NPC's game */
        else if (m.kind == cooptalk::kTalkCursorAnswer) TalkCursorApplyAnswer(m, in[k].peer);   /* T-737: the asker */
        else ++g_tkBad;
    }
    TkP25Drain();      /* P25: B - this game's clicks on the other game's NPCs */
    TkP25Timeouts();
    TkTimeouts();   /* P26 stage 4: after the arrived ANSWERs */
    TkLeverDrain();
}

static std::string TkCountsString()
{
    char b[1200];
    std::sprintf(b, " talkPrompt[on,promptSent,noReply,notOurs,notStarted,sendFailed,restarted,endSent,endedLater,orphans,stale,markFull,marked,"
                 "suppressOn,suppressOff,endingOff,offNotStarted]=%d,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkPromptA[ansReply,ansMapped,ansClosed,ansOther,ansUnknown,linkEnded]=%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkPromptB[promptRecv,shown,showFailed,busy,noChar,ansSent,closedSent,endRecv,endUnknown,actsSkipped,clicks,mismatch]="
                 "%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld talkPromptBad=%lld"
                 " talkPromptHooks=setInDialog:%s,endDialogue:%s,replyClicked:%s,getData:%s talkprompt[armed,ran,skipped]=%lld,%lld,%lld",
                 g_tkOn, g_tkPromptSent, g_tkPromptNoReply, g_tkNotOurs, g_tkNotStarted, g_tkSendFailed, g_tkRestarted, g_tkEndSent,
                 g_tkEndedLater, g_tkOrphans, g_tkStale, (long long)g_tkMarkFull, (long long)g_tkMarked, (long long)g_tkSuppressOn,
                 (long long)g_tkSuppressOff, (long long)g_tkEndingOff, (long long)g_tkOffNotStarted,
                 g_tkAnsReply, g_tkAnsMapped, g_tkAnsClosed, g_tkAnsOther, g_tkAnsUnknown, g_tkLinkEnded,
                 g_tkPromptRecv, g_tkShown, g_tkShowFailed, g_tkBusy, g_tkNoChar, g_tkAnsSent, g_tkClosedSent, g_tkEndRecv, g_tkEndUnknown,
                 g_tkActsSkipped, g_tkClicks, g_tkMismatch, g_tkBad,
                 TalkHookState(g_setInDialogHook), TalkHookState(g_endDialogueHook), TalkHookState(g_replyClickedHook),
                 kDialogDataGetDataRva != 0 ? "row" : "noAddress", g_tkLeverArmed, g_tkLeverRan, g_tkLeverSkipped);
    char f[700];   /* P26s1 fold 1 */
    std::sprintf(f, " talkPromptRelease[released,releasedOff,relRefused,notCreator,notCreatorOff,guiSkipped,sweptConv,sweptMirror,windowOther,"
                 "endLaterSkipped,inDropped,promptAged,handMismatch,idTooLong]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkPromptReleaseHooks=setConvReplyGUI:%s,setResponesGUI:%s,window:%s,doActions:%d",
                 g_tkReleased, (long long)g_tkReleasedOff, (long long)g_tkRelRefused, g_tkNotCreator, (long long)g_tkNotCreatorOff,
                 (long long)g_tkGuiSkipped, g_tkSweptConv, g_tkSweptMirror, g_tkWinOther, g_tkEndLaterSkipped, g_tkInDropped, g_tkPromptAged,
                 g_tkHandMismatch, g_tkIdTooLong, TalkHookState(g_convReplyGuiHook), TalkHookState(g_responsesGuiHook),
                 kDialogueWindowRva != 0 ? "row" : "noAddress", HireDoActionsHookState());
    char g[160];   /* P26s1 fold 2 */
    std::sprintf(g, " talkPromptOwnWindow[ownWindowRefused,mirrorNewStart]=%lld,%lld talkPlayerSpeakerRefused=%lld", (long long)g_tkOwnWinRefused,
                 (long long)g_tkMirrorNewStart, (long long)g_tkPeerSpeakerRefused);
    char s4[640];   /* P26 stage 4: ~220 literal bytes + 14 numbers of at most 20 */
    /* P26s5 fold 5: 'timeouts' counts only held ends that got no ACT_RESULT (decision 229: no answer deadline) */
    std::sprintf(s4, " talkPromptLineA[applied,applyFault,nextPrompt,nextUnforwardable,unmapped,heldEndTimeouts,endAnswered,linesDeferred,actsDeferred,"
                 "itemLines,linkLater]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld talkPromptLineB[nextRecv,nextShown,nextFailed]=%lld,%lld,%lld"
                 " talkPromptLineHooks=sayLine:%s",
                 g_tkApplied, g_tkApplyFault, g_tkNextPrompt, g_tkNextUnfwd, g_tkUnmapped, g_tkTimeouts, g_tkEndAnswered, g_tkLinesDeferred,
                 g_tkActsDeferred, g_tkItemLines, g_tkLinkLater, g_tkNextRecv, g_tkNextShown, g_tkNextFailed,
                 kDialogueSayLineRva != 0 ? "row" : "noAddress");
    char s5[520];   /* P26 stage 5: ~200 literal bytes + 15 numbers of at most 20 */
    std::sprintf(s5, " talkPromptActA[actSent,actSendFail,npcRan,npcFault,resApplied,resRefused]=%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkPromptActB[actRecv,applied,refused,fault,hires,unsupported,linesRun]=%lld,%lld,%lld,%lld,%lld,%lld,%lld",
                 g_tkActSent, g_tkActSendFail, g_tkActNpcRan, g_tkActNpcFault, g_tkActResOk, g_tkActResRefused,
                 g_tkActRecv, g_tkActApplied, g_tkActRefused, g_tkActFault, g_tkActHires, g_tkActUnsupported, g_tkActLinesRun);
    char s5f2[640];   /* P26s5 folds 1-3: ~200 literal bytes + 15 numbers of at most 20 */
    std::sprintf(s5f2, " talkPromptActHold[held,holdRefused,holdLost,holdDropped,carriedNone,refused28,endsTalk,notices]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkPromptActEnd[endHeld,endHeldRan,endHeldNotRun,endHeldRepeat,answerWhileHeld,endKept,endReEnd]=%lld,%lld,%lld,%lld,%lld,%lld,%lld",
                 g_tkActHeld, g_tkActHoldRefused, g_tkActHoldLost, g_tkActHoldDropped, g_tkActCarriedNone, g_tkAct28Refused, g_tkActEndsTalk,
                 g_tkNotices, g_tkEndHeld, g_tkEndHeldRan, g_tkEndHeldNotRun, g_tkEndHeldRepeat, g_tkAnsWhileHeld, g_tkEndKept, g_tkEndReEnd);
    char car[300];   /* ~150 literal bytes + 8 numbers of at most 20 */
    std::sprintf(car, " talkCarriedA[sent,npcEngine,takeOrders,takeRefused,takeFault]=%lld,%lld,%lld,%lld,%lld"
                 " talkCarriedB[applied,talkerEngine,noCarry]=%lld,%lld,%lld",
                 g_tkCarriedSent, g_tkCarriedNpcEngine, g_tkTakeOrders, g_tkTakeRefused, g_tkTakeFault,
                 g_tkCarriedApplied, g_tkCarriedTalkerEngine, g_tkCarriedNoCarry);
    char s5f4[64];   /* P26s5 fold 4 */
    std::sprintf(s5f4, " talkPromptActReuse[endReused]=%lld", (long long)g_tkEndReused);
    char s6[1400];   /* ~430 literal bytes + 30 numbers of at most 20 + three hook states of at most 12 (T-1145: + talkBounty) */
    std::sprintf(s6, " talkPromptCond[condPeer,condNotOurs,spkPeer,spkNotOurs,leadSeen,leadOrdered,leadNotOurs,leadNoTarget,leadFault,leadNoAddr,chainTgt]"
                 "=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkPromptCondUid[noUid,spkActsRefused,spkNoDlg,leaderNotOurs,leaderNoUid,flagFault,orderMix,viewLead]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkPromptCondMoney[answered,noPurse,set,cleared,actMoved,differs]=%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkPromptCondHooks=cond:%s,spk:%s,on:%d"
                 " talkBounty[answered,union,line,notOurs,differs,firstSuperset]=%lld,%lld,%lld,%lld,%lld,%lld talkBountyHook=%s",
                 (long long)g_s6CondPeer, (long long)g_s6CondNotOurs, (long long)g_s6SpkPeer, (long long)g_s6SpkNotOurs,
                 (long long)g_s6LeadSeen, (long long)g_s6LeadOrdered, (long long)g_s6LeadNotOurs, (long long)g_s6LeadNoTarget,
                 (long long)g_s6LeadFault, (long long)g_s6LeadNoAddr, (long long)g_s6ChainTgt,
                 (long long)g_s6NoUid, (long long)g_s6SpkActsRefused, (long long)g_s6SpkNoDlg, (long long)g_s6LeadLeaderNotOurs,
                 (long long)g_s6LeadLeaderNoUid, (long long)g_s6LeadFlagFault, (long long)g_s6OrderMix, (long long)g_s6ViewLead,
                 (long long)g_s6MoneyAnswered, (long long)g_s6MoneyNoPurse, g_tkPurseSet, g_tkPurseCleared,
                 g_tkPurseActMoved, (long long)g_s6MoneyDiffers,
                 TalkHookState(g_s6CondHook), TalkHookState(g_s6SpkHook), g_s6On,
                 (long long)g_s6BountyAnswered, (long long)g_s6BountyUnion, (long long)g_s6BountyLine, (long long)g_s6BountyNotOurs,
                 (long long)g_s6BountyDiffers, g_tkFirstSuperset, TalkHookState(g_s6ListHook));
    char p25[2100];   /* P25: ~520 literal bytes + 42 numbers of at most 20 + a hook state; fold 1 [p25f1-rep]: ~100 + 6 numbers */
    const long long* wa = g_p25WhyA;
    const long long* wb = g_p25WhyB;
    std::sprintf(p25, " talkOrderB[localHeld,reqSent,prompted,relocal,ringFull,dup,gateLocal,gateUnread,endUnknown,tradeLocal,editorLocal,localFault,reqNoLine]"
                 "=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkOrderA[reqRecv,started,firstLineHeld,firstLineRouted,firstLineDropped,gateSubst]=%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkOrderGate[scoped,bypassed,refused]=%lld,%lld,%lld"
                 " talkOrderNotStartedA[busy,notOurs,far,gate,noCopy,link,down,engine,notForwarded,off,noAnswer,noLine]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkOrderNotStartedB[busy,notOurs,far,gate,noCopy,link,down,engine,notForwarded,off,noAnswer,noLine]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkOrderMine[mineMiss,mineMissConfirmed,stalePrompt,thirdOwner,startUnwound,nestedCleared]=%lld,%lld,%lld,%lld,%lld,%lld"   /* [p25f1-repf] */
                 " talkOrderHooks=view:%s,on:%d",
                 (long long)g_p25LocalHeld, g_p25ReqSent, g_p25Prompted, g_p25Relocal, (long long)g_p25RingFull, (long long)g_p25Dup,
                 (long long)g_p25GateLocal, (long long)g_p25GateUnread, g_p25EndUnknown, g_p25TradeLocal, g_p25EditorLocal, g_p25LocalFault, g_p25ReqNoLine,
                 g_p25ReqRecv, g_p25StartedA, g_p25FirstLineHeld, g_p25FirstLineRouted, g_p25FirstLineDropped, (long long)g_p25GateSubst,
                 (long long)g_p25GateScoped, (long long)g_p25GateBypassed, (long long)g_p25GateRefused,
                 wa[1], wa[2], wa[3], wa[4], wa[5], wa[6], wa[7], wa[8], wa[9], wa[10], wa[11], wa[12],
                 wb[1], wb[2], wb[3], wb[4], wb[5], wb[6], wb[7], wb[8], wb[9], wb[10], wb[11], wb[12],
                 (long long)g_p25MineMiss, g_p25MineMissConfirmed, g_p25StalePrompt, g_p25ThirdOwner,   /* [p25f1-repa] */
                 (long long)g_p25StartUnwound, (long long)g_p25NestedCleared,
                 TalkHookState(g_p25ViewHook), g_p25On);
    char t478[640];   /* T-478 step 3: the bail line; step 4: the surrender line; step 5: the selling line (under 250 literal bytes + 19 numbers of at most 20 + NUL) */
    _snprintf_s(t478, sizeof(t478), _TRUNCATE, " talkBail[endSentA,endNoLineA,openedB,notOpenedB,faultB,refusedB,rowsLeftOutB,startSkippedA]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkSurrender[ranB,chainedB,skippedB,heldB,notForwardedA]=%lld,%lld,%lld,%lld,%lld"
                 " talkSell[endSentA,endNoLineA,openedB,notOpenedB,faultB,refusedB]=%lld,%lld,%lld,%lld,%lld,%lld",
                 g_t478BailEndSent, g_t478BailEndNoLine, g_t478BailOpened, g_t478BailNotOpened, g_t478BailFault,
                 g_t478BailRefused, g_t478BailRowsLeftOut, g_t478BailStartSkipped, g_t478SurrRan, g_t478SurrChained,
                 g_t478SurrSkipped, g_t478SurrHeld, g_t478SurrNotForwardedA,
                 g_t478SellEndSent, g_t478SellEndNoLine, g_t478SellOpened, g_t478SellNotOpened, g_t478SellFault, g_t478SellRefused);
    char rf[512];   /* T-858: under 160 literal bytes + 12 commas + 13 numbers of at most 20 + NUL < 512 */
    _snprintf_s(rf, sizeof(rf), _TRUNCATE, " talkRefund[unrunListed,paidBooked,refunds,refundMoney,refundFailed,stale,due,linkDropped,evicted,replaced,noteLost,unrunOver,dueLost]"
                 "=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld",
                 g_tkUnrunListed, g_tkPaidBooked, g_tkRefunds, g_tkRefundMoney, g_tkRefundFailed, g_tkRefundStale, (long long)g_tkRefundDue.size(), g_tkRefundBook.dropped,
                 g_tkRefundBook.evicted, g_tkRefundBook.replaced, g_tkUnrunNoteLost, g_tkUnrunOverflow, g_tkRefundDueLost);
    char td[64];   /* T-858 TEST-ONLY lever talktest actresultdrop */
    _snprintf_s(td, sizeof(td), _TRUNCATE, " talkActResDrop[armed,dropped]=%d,%lld", g_tkActResDropArmed, g_tkActResDropped);
    std::string tr = " talkTalker[set,cleared,actMoved,putBack,lateSkipped,guessUndone]=" + TkI(g_tkTalkerSet) + "," + TkI(g_tkTalkerCleared) + "," + TkI(g_tkTalkerActMoved)
                   + "," + TkI(g_tkTalkerPutBack) + "," + TkI(g_tkTalkerLateSkipped) + "," + TkI(g_tkTalkerGuessUndone);   /* T-898 */
    tr += " talkTell[calls,reached,taken,fault,notTold,windowHeld,actHeld,actTakenA,late,sellHeld,closedFirst]=" + TkI(g_tkTellCalls) + "," + TkI(g_tkTellReached) + "," + TkI(g_tkTellTaken) + "," + TkI(g_tkTellFault)
        + "," + TkI(g_tkTellDropped) + "," + TkI(g_tkTellHeldWindow) + "," + TkI(g_tkTellHeldAct) + "," + TkI(g_tkActResTaken)
        + "," + TkI(g_tkTellLate) + "," + TkI(g_tkTellSellHeld) + "," + TkI(g_tkTellClosedFirst);
    for (int i = 0; i < kTkS6RowCount; ++i)
        tr += std::string(" talkRow") + kTkS6Rows[i].name + "[answered,none,otherFaction,differs]=" + TkI((long long)g_s6RowAnswered[i]) + ","
              + TkI((long long)g_s6RowNone[i]) + "," + TkI((long long)g_s6RowOtherFac[i]) + "," + TkI((long long)g_s6RowDiffers[i]);
    tr += " talkTown[asked,unread,outside,inside,levelHere,bestLevel,recruit]=" + TkI((long long)g_tkTownAsked) + "," + TkI((long long)g_tkTownUnread);
    for (int i = 0; i < 5; ++i) tr += "," + TkI((long long)g_tkTownDiffers[i]);   /* the answers that differ from the engine's */
    return std::string(b) + f + g + s4 + s5 + s5f2 + car + s5f4 + s6 + tr + p25 + t478 + rf + td;
}

/* M7b slice 4 fold 1 (review 2026-10-02 F1): a stored TALK sender is the id it arrived with (the session link's raw id, or the
   notebook's 0x80000000 | slot); every comparison with it - the mirror, a conversation, an ACT hold, the closed mark, the queue and
   TalkForgetPeer's cleanup - goes through cooplive::SamePlayer, so a road switch mid-conversation is still the same player. */
void TalkNoteRecv(const cooptalk::TalkMsg& m, unsigned int fromPeer)
{
    /* P26s1 fold 1 L4: the queue waits while the world is blocked - a PROMPT beyond 64 queued, anything beyond 256, is dropped */
    if (g_tkInbound.size() >= kTkInboundCap || (m.kind == cooptalk::kTalkPrompt && g_tkInbound.size() >= kTkInboundPromptCap))
    {
        ++g_tkInDropped;
        TkLogFail("[TALK] " + std::string(cooptalk::TalkKindName(m.kind)) + " conv=" + TkU(m.convId) + " from peer " + TkU(fromPeer)
                  + " dropped: " + TkI((long long)g_tkInbound.size()) + " messages already wait for the safe point");
        return;
    }
    TkIn in;
    in.m = m;
    in.peer = fromPeer;
    in.gen = g_tkGen;
    g_tkInbound.push_back(in);
}

void TalkNoteBad() { ++g_tkBad; }

bool TalkTellArrived(void* dlg, void* line) { return TellArrived(kTellActions, dlg, line) != 0; }

bool TalkTellLateCall(void* dlg, void* line)
{
    const int i = g_tkTaken.Find(dlg, line);
    if (i < 0) return false;
    if (SayOnMainThread() != 0 && g_tkApplyStart && dlg == g_tkApplyDlg) { g_tkTaken.Forget(dlg, line); return false; }   /* the line shows again: TalkSkipDoActions has it */
    void* const me = SayReadPtr(dlg, kDlgMe);
    const unsigned int uid = me != 0 ? FindSpawnedUid(me) : 0u;
    if (!cooptalk::TalkTellLateRefused(1, 0, g_tkTaken.r[i].npcUid, uid, (uid != 0 && net::IsUidMineAnyThread(uid)) ? 1 : 0)) return false;
    ::InterlockedIncrement(&g_tkTaken.r[i].calls);   /* logged at the next safe point (TkTellLateDrain) */
    return true;
}

bool TalkSkipDoActions(void* dlg)
{
    if (!g_tkApplyStart || dlg == 0 || dlg != g_tkApplyDlg || SayOnMainThread() == 0) return false;
    ++g_tkActsSkipped;
    g_tkTell.shownArrived = 1;   /* no other mod took the shown line over */
    return true;
}

/* P26 stage 4: a line's actions {type, value} (DialogLineData +0x210 count, +0x218 array of pointers - hire.cpp ReadLinePod's reads,
   Read 67fad0:712-715) and its item hand-over count (+0xB0, the lever's read). The actions read, -1 unreadable. No C++ object. */
static int TkLineActsPod(const void* line, int* types, int* values, int cap, int* items)
{
    __try
    {
        const unsigned int n = *(const unsigned int*)((const char*)line + 0x210);
        const int* const* acts = *(const int* const* const*)((const char*)line + 0x218);
        *items = *(const int*)((const char*)line + 0xB0);
        if (n > 256) return -1;
        int k = 0;
        for (unsigned int i = 0; i < n && k < cap; ++i)
        {
            const int* a = acts[i];
            if (a == 0 || SayPlausiblePtr(a) == 0) continue;
            types[k] = a[0]; values[k] = a[1]; ++k;
        }
        return k;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* P26s6 S6-3 - hire.cpp detour_doActions, ANY THREAD (the thread the engine runs the line on), BEFORE the original: the character a
   TALK_TO_LEADER (2) on this line would send this game's NPC's squad leader to, when that is the other player's character; else 0.
   The target is the one _doActions acts on (67fad0:280-365: the conversation hand +0x158, resolved as T_TARGET through the engine's
   own getSpeaker; when that is the speaker itself the engine takes the original speaker +0x2A0 - never the other player's
   character for an NPC this game drives). Also counts (log-only, S6-6 deferred) a line with a target-side part on a Dialogue
   stages 1-5 do not forward (no mark) toward that character: it runs as vanilla here (chainTgt). No C++ object. */
void* TalkS6LeaderTarget(void* dlg, void* line)
{
    if (!g_s6On || dlg == 0 || line == 0 || kS6GetSpeakerRva == 0) return 0;
    int types[kS6ActsCap], values[kS6ActsCap], items = 0;
    const int n = TkLineActsPod(line, types, values, kS6ActsCap, &items);
    if (n < 0) return 0;
    int has2 = 0, hasTgt = (items > 0) ? 1 : 0, orders = 0;
    for (int i = 0; i < n; ++i)
    {
        const int ty = types[i];
        if (ty == kS6ActTalkToLeader) { has2 = 1; continue; }
        if (ty == 6 || ty == 16 || ty == 17 || ty == 29 || ty == 34 || ty == 40 || ty == 52) orders = 1;   /* P26s6 fold 1: orderMix */
        if (cooptalk::TalkActSide(ty) != cooptalk::kTalkSideNpc) hasTgt = 1;
    }
    if (!has2 && !hasTgt) return 0;
    const S6GetSpeakerFn gs = (orig_s6GetSpeaker != 0) ? orig_s6GetSpeaker : (S6GetSpeakerFn)(g_base + (uintptr_t)kS6GetSpeakerRva);
    void* t = 0;
    __try { t = gs(dlg, kS6TalkerTarget, line, 0); }
    __except (EXCEPTION_EXECUTE_HANDLER) { t = 0; }
    if (t == 0) { if (has2) ::InterlockedIncrement64(&g_s6LeadNoTarget); return 0; }
    if (!TkPeerTarget(t)) return 0;
    const int own = TkS6NpcOurs(dlg);   /* P26s6 fold 1: -1 no uid, counted apart */
    if (own != 1) { if (has2) ::InterlockedIncrement64(own < 0 ? &g_s6NoUid : &g_s6LeadNotOurs); return 0; }
    if (hasTgt && TkMarkFind(dlg) < 0) ::InterlockedIncrement64(&g_s6ChainTgt);
    if (!has2) return 0;
    ::InterlockedIncrement64(&g_s6LeadSeen);
    if (orders) ::InterlockedIncrement64(&g_s6OrderMix);
    return t;
}

/* P26s6 S6-3 - AFTER the original, same thread: the order the engine gives a player target (0x6823C4-0x682411, Confirmed bytes).
   The engine calls without null checks; here a missing platoon or leader gives nothing (leadFault). No C++ object. */
void TalkS6LeaderOrder(void* dlg, void* target)
{
    if (dlg == 0 || target == 0) return;
    if (g_base == 0 || kS6GetPlatoonRva == 0 || kS6SquadLeaderRva == 0 || kS6AddOrderRva == 0 || kS6AddOrderArgRva == 0)
    { ::InterlockedIncrement64(&g_s6LeadNoAddr); return; }
    const S6GetPlatoonFn gp = (S6GetPlatoonFn)(g_base + (uintptr_t)kS6GetPlatoonRva);
    const S6SquadLeaderFn sl = (S6SquadLeaderFn)(g_base + (uintptr_t)kS6SquadLeaderRva);
    const S6AddOrderFn ao = (S6AddOrderFn)(g_base + (uintptr_t)kS6AddOrderRva);
    void* leader = 0;
    __try
    {
        void* const me = *(void* const*)((const char*)dlg + kDlgMe);
        void* const pl = (me != 0) ? gp(me) : 0;
        leader = (pl != 0) ? sl(pl) : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { leader = 0; }
    if (leader == 0) { ::InterlockedIncrement64(&g_s6LeadFault); return; }
    /* P26s6 fold 1: the leader who walks over must be this game's too - its arrival starts the conversation that stages 1-5 forward */
    const int lown = TkS6Owner(leader);
    if (lown != 1) { ::InterlockedIncrement64(lown < 0 ? &g_s6LeadLeaderNoUid : &g_s6LeadLeaderNotOurs); return; }
    int ordered = 0;
    __try
    {
        const unsigned long long a7 = *(const unsigned long long*)(g_base + (uintptr_t)kS6AddOrderArgRva);
        ao(leader, 0, kS6TaskSeekTalk, target, 0, 1, a7);
        ordered = 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { ordered = 0; }
    if (!ordered) { ::InterlockedIncrement64(&g_s6LeadFault); return; }
    ::InterlockedIncrement64(&g_s6LeadOrdered);   /* P26s6 fold 1: counted when the order went out */
    __try
    {
        void* const me2 = *(void* const*)((const char*)dlg + kDlgMe);   /* the engine re-reads it (0x6823FF) */
        char* const ai = *(char* const*)((const char*)me2 + kS6CharAi);
        char* const sub = *(char* const*)(ai + kS6AiSub);
        *(int*)(sub + kS6TalkFlag) = 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { ::InterlockedIncrement64(&g_s6LeadFlagFault); }
}

/* P25: 1 = the line has a part the P26 router does not run on this game as it stands - a target-side action (APPLY / HIRE / REFUSE /
   CARRIED, incl. 1 / 11 / 10 / 30 / 40), a givesItem or a factionRelationEffects entry; unreadable or over the caps = 1 (held: the router then
   fails closed). MAIN THREAD. */
/* T-478 review fold (LOW): does this line list a bail action (43) - or, T-478 step 5, a selling action (41)? Both open a window
   over the conversation's target on the game that runs them. Unreadable = no (the line then runs as before). */
static int TkLineHasBailPod(const void* line)
{
    TkLineView v;
    if (TkLineViewPod(line, &v) < 0) return 0;
    for (int i = 0; i < v.n; ++i) if (cooptalk::TalkEndCarriesLine(v.types[i])) return 1;
    return 0;
}
static int TkP25LineHasTargetPart(const void* line)
{
    TkLineView v;
    if (TkLineViewPod(line, &v) < 0) return 1;
    if (v.nItems > 0 || v.nRels > 0) return 1;
    for (int i = 0; i < v.n; ++i) if (cooptalk::TalkActSide(v.types[i]) != cooptalk::kTalkSideNpc) return 1;
    return 0;
}

/* P26 stage 5 (hire.cpp detour_doActions, MAIN THREAD): THE ROUTER. A line said or answered in a conversation this game FORWARDS
   to the other player is split by cooptalk::TalkActSide (the per-action table in src/common/talkwire.h): its NPC-side part runs HERE
   through the engine's own _doActions on a view of the line (TkRunViewPod side 0); its TARGET-side part - the actions the other
   game applies, hires or refuses, the givesItem hand-over and the factionRelationEffects - goes to the addressed character's owner
   as MSG_TALK ACT. None of the target-side part runs here (on this game the target is only a copy): money and items are made on
   the target's owner alone. A line with no target-side part runs unchanged. Fails closed - the stage-4 hold: nothing of the line
   runs and the conversation ends on both games (TkEndOwn, END ENGINE) - when the line does not read, is over the wire's caps, or
   its ACT cannot be encoded. Never the first line of a start still inside startPlayerConversation (g_tkStartingDlg - not
   forwarded yet: it runs as vanilla, a LEFTOVER), never a start not forwarded, never this game's own player's conversation (no
   mark). true = handled (the original must NOT run).
   P26s5 fold 1:
     - the NPC-side part of a line with a target-side part is HELD (g_tkActHolds) until the other game answers APPLIED
       (TkApplyActResult runs it then); a refusal, or an ACT that did not go out, runs none of it and ends the conversation.
     - 10 / 30 / 40 act on the person the other player's character carries: they go in the ACT with that person's uid as this
       game sees it carried. The engine's case runs here only for 30 / 40 when this game owns the person; otherwise this game's
       share is the NPC's take and cage orders, given after APPLIED (TkTakeCarried). When the other player's character carries
       nobody here, the WHOLE line is refused: nothing runs, nothing is sent, the conversation ends (END ENGINE).
     - 1 / 11 (TalkActEndsTalk) are never sent and never run: after the NPC part the conversation ends (END ENGINE).
     - 28 is left out when the NPC's faction is a player faction (it would act on the other player's character: 67fad0:1279-1287).
     - what the player is told: TkRefusalNotice (decision 224 - no single-player equivalent for any reason, so the log only). */
bool TalkDeferTargetActs(void* dlg, void* line)
{
    /* P25: a REQUEST's own start - its first line runs inside startPlayerConversation, before the conversation is forwarded. With a
       target-side part (Seto's / agnu's instant hire, 'Esata talk to' relations) it is HELD here and routed by TkApplyRequest right
       after the PROMPT went out; without one it runs as vanilla (NPC-side only, on the NPC's own game). */
    if (g_p25StartDlg != 0 && dlg == g_p25StartDlg && dlg == g_tkStartingDlg && line != 0 && SayOnMainThread() != 0)
    {
        if (g_p25FirstLine == 0 && TkP25LineHasTargetPart(line)) { g_p25FirstLine = line; ++g_p25FirstLineHeld; return true; }
        if (g_p25FirstLine != 0 && TkLineHasBailPod(line))
        {   /* T-478 review fold (LOW): a SECOND line of the same start would run vanilla here - its bail case would open this game's
               window for the other player's copy. Fails closed (the stage-4 hold's shape): nothing of that line runs on this game. */
            ++g_t478BailStartSkipped;
            TkLog("[TALK] A start: a second line " + TkLineSid(line) + " holds a bail (43), selling (41) or buying (42 / 48) action - not run here (nothing of it)");
            return true;
        }
        return false;
    }
    if (!g_tkOn || dlg == 0 || line == 0 || SayOnMainThread() == 0 || dlg == g_tkStartingDlg || !TkMarkSuppresses(dlg)) return false;
    std::map<void*, TkConv>::iterator it = g_tkConvs.find(dlg);
    if (it == g_tkConvs.end())
    {   /* P26s4 fold 1 M4: not a forwarded conversation - the engine runs the line. T-478 step 4 review fold 1: a surrender (47) here
           runs the engine's case over THIS game's view of the target's faction - on another player's copies each chain becomes a
           CHAIN request its owner refuses as NOT_DOWN (items.cpp CaptureApplyRequest) - counted and logged, never changed */
        TkLineView v0;
        v0.n = 0; v0.nItems = 0; v0.nRels = 0;
        if (TkLineViewPod(line, &v0) >= 0)
            for (int i = 0; i < v0.n; ++i)
                if (cooptalk::TalkActChainsTalkers(v0.types[i]))
                {
                    if (++g_t478SurrNotForwardedA <= 8)
                        TkLog("[TALK] surrender (47) line=" + TkLineSid(line) + " runs HERE in a conversation the router did not forward"
                              " (the engine's case over this game's characters; a chained copy is asked of its owner, who refuses unless it is down)");
                    break;
                }
        /* T-478 step 6: a buying line (42 / 48) here opens the engine's buying window on THIS game over its view of the trader's slaves
           / animals (another game's copies when that game runs the trader). Its confirm is the same held one as a forwarded talk's
           (hire.cpp BuyConfirm): a copy is never bought here - it is asked of its owner first, and nothing is charged unless every
           owner says yes. Counted and logged. */
        if (TkLineViewPod(line, &v0) >= 0)
            for (int i = 0; i < v0.n; ++i)
                if (cooptalk::TalkActBuys(v0.types[i]))
                {
                    if (++g_t478BuyNotForwarded <= 8)
                        TkLog("[TALK] buy (" + TkI(v0.types[i]) + ") line=" + TkLineSid(line) + " runs HERE in a conversation the router did not forward"
                              " (the engine's window opens on this game; its confirm asks each row's owner game before any money, buy hooks="
                              + TkI(HireBuyConfirmHookState()) + ")");
                    break;
                }
        return false;
    }
    if (dlg == g_tkApplyA) it->second.ranLine = line;   /* inside the applied answer: the reply, then the NPC's next line */
    const TkConv c = it->second;
    TkLineView v;
    const int k = TkLineViewPod(line, &v);
    cooptalk::TalkMsg a;
    std::string why, npcActs, ends, whole;
    void* keep[cooptalk::kTalkMaxActs];
    unsigned int nKeep = 0;
    int endsType = 0, wholeType = 0, refused28 = 0, npcPlayer = -2, carriedSeen = 0, takeOrders = 0, carriedMine = 0;
    unsigned int carried = 0;
    if (k < 0) why = "the line's actions / items / relation effects do not read or are over the router's caps";   /* fails closed */
    else
    {
        for (int i = 0; i < v.n; ++i)
        {
            const int ty = v.types[i];
            if (cooptalk::TalkActCarried(ty))
            {   /* target-side: in the ACT; the NPC's share runs here as the engine's case or as the take orders */
                if (!carriedSeen) { carriedSeen = 1; carried = CarryingUidOf(c.targetUid); carriedMine = (carried != 0 && net::IsUidMine(carried)) ? 1 : 0; }
                if (!cooptalk::TalkCarriedMaySend(carried)) { if (wholeType == 0) wholeType = ty; whole += (whole.empty() ? "" : ",") + TkI(ty); continue; }
                a.actTypes.push_back(ty); a.actValues.push_back(v.values[i]);
                if (cooptalk::TalkCarriedNpcEngine(ty, carriedMine))
                {
                    if (nKeep < cooptalk::kTalkMaxActs) keep[nKeep++] = v.acts[i];
                    npcActs += (npcActs.empty() ? "" : ",") + TkI(ty) + ":" + TkI(v.values[i]);
                }
                else takeOrders = 1;
            }
            else if (cooptalk::TalkActEndsTalk(ty)) { if (endsType == 0) endsType = ty; ends += (ends.empty() ? "" : ",") + TkI(ty); }
            else if (cooptalk::TalkActSide(ty) == cooptalk::kTalkSideNpc)
            {
                if (ty == 28)
                {
                    if (npcPlayer == -2) npcPlayer = TkFactionIsPlayerPod(c.me);
                    if (npcPlayer != 0) { ++refused28; continue; }   /* a player faction (or unreadable): it would act on the target */
                }
                if (nKeep < cooptalk::kTalkMaxActs) keep[nKeep++] = v.acts[i];
                npcActs += (npcActs.empty() ? "" : ",") + TkI(ty) + ":" + TkI(v.values[i]);
            }
            else { a.actTypes.push_back(ty); a.actValues.push_back(v.values[i]); }
        }
        if (whole.empty() && ends.empty() && refused28 == 0 && a.actTypes.empty() && v.nItems == 0 && v.nRels == 0)
            return false;   /* no target-side part: the engine runs the line unchanged */
        for (int i = 0; i < v.nItems; ++i)
        {
            const std::string sid = TkGdSid(v.itemGd[i]);
            if (sid.empty() && why.empty()) why = "a givesItem entry's item has no readable string id";
            a.itemSids.push_back(sid); a.itemValues.push_back(v.itemVal[i]);
        }
        for (int i = 0; i < v.nRels; ++i)
        {
            const std::string sid = TkGdSid(v.relGd[i]);
            if (sid.empty() && why.empty()) why = "a factionRelationEffects entry's faction has no readable string id";
            a.relSids.push_back(sid); a.relValues.push_back(v.relVal[i]);
        }
    }
    const int hasTarget = (!a.actTypes.empty() || v.nItems > 0 || v.nRels > 0) ? 1 : 0;
    if (why.empty() && whole.empty() && hasTarget)
    {
        a.kind = cooptalk::kTalkAct; a.convId = c.convId; a.npcUid = c.npcUid; a.targetUid = c.targetUid;
        a.carriedUid = carriedSeen ? carried : 0u;
        a.seq = ++g_tkActSeq;
        if (a.seq == 0) a.seq = ++g_tkActSeq;
        a.lineSid = TkLineSid(line);
        std::vector<char> probe;
        if (a.lineSid.empty()) why = "the line has no string id the other game can look it up by";
        else if (!cooptalk::EncodeTalk(&probe, a)) why = "the ACT does not fit the wire (a string id over 128 bytes)";
    }
    if (!why.empty())
    {
        ++g_tkLinesDeferred;
        g_tkActsDeferred += (long long)a.actTypes.size();
        TkLog("[TALK] A conv=" + TkU(c.convId) + " line=" + TkLineSid(line) + " HELD - " + why
              + ": none of the line's actions run on this game and the conversation ends (the router fails closed)");
        TkRanForget(dlg);
        TkEndOwn(dlg, c.me, cooptalk::kTalkEndEngine, "a line the router could not split ends the conversation", 1);
        return true;
    }
    if (!whole.empty())
    {
        ++g_tkActCarriedNone;
        TkLog("[TALK] A conv=" + TkU(c.convId) + " line=" + TkLineSid(line) + " REFUSED whole - carried-person action(s) [" + whole
              + "] but the other player's character carries nobody on this game (uid " + TkU(c.targetUid) + ")"
              + ": none of the line's actions run on either game and the conversation ends");
        TkRefusalNotice(cooptalk::kTalkActNoCarry, wholeType, "A: a carried-person line while the other player's character carries nobody here");
        TkRanForget(dlg);
        TkEndOwn(dlg, c.me, cooptalk::kTalkEndEngine, "a carried-person line (10 / 30 / 40) with nobody carried here ends the conversation", 1);
        return true;
    }
    g_tkAct28Refused += refused28;
    const std::string note28 = refused28 ? std::string(" (28 left out: the NPC's faction is a player faction - it would act on the other player's character)") : std::string("");
    if (!hasTarget)
    {
        const int ran = TkRunViewPod(dlg, line, keep, nKeep, 0);
        if (ran == 1) ++g_tkActNpcRan; else ++g_tkActNpcFault;
        TkLog("[TALK] A conv=" + TkU(c.convId) + " line=" + TkLineSid(line) + " no target-side part to send; NPC-side [" + npcActs + "] ran here=" + TkI(ran) + note28
              + (ends.empty() ? std::string(" - the conversation goes on")
                              : "; TRADE / CHARACTER_EDITOR / BAIL / SELL SLAVES [" + ends + "]: the conversation ends; the other game opens that window itself"));
        if (!ends.empty() && g_tkConvs.find(dlg) != g_tkConvs.end())
        {
            ++g_tkActEndsTalk;   /* P25 step 5 (manager decision 2): the END carries the type - the other game opens its OWN window */
            TkEndOwn(dlg, c.me, cooptalk::kTalkEndEngine, "a TRADE / CHARACTER_EDITOR / BAIL / SELL SLAVES line ends the conversation (the other game opens that window)", 1, endsType,
                     TkLineSid(line));
        }
        return true;
    }
    const int sent = net::SendTalk(a) ? 1 : 0;
    if (!sent)
    {
        ++g_tkActSendFail;
        TkLog("[TALK] A ACT seq=" + TkU(a.seq) + " conv=" + TkU(c.convId) + " line=" + a.lineSid
              + " NOT sent (link down): none of the line's actions run on either game and the conversation ends");
        TkRanForget(dlg);
        TkEndOwn(dlg, c.me, cooptalk::kTalkEndEngine, "the line's ACT did not go out (link down)", 1);
        return true;
    }
    ++g_tkActSent;
    int rkBefore = -1, rkAfter = -1;   /* T-898 review LOW-4: the rank guess, kept with the held line */
    void* rkFac = 0;
    {   /* T-898: the talker's game applies the line (its 35) before showing the next line; this game may choose that line's replies first */
        int before = -1, after = -1;
        if (TkTalkerActSent(c.targetUid, a.actTypes, a.actValues, &before, &after) && before >= 0)
        {
            int kv = 0;
            if (TkTalkerFind(c.targetUid, cooptalk::kTalkerRank, &kv, &rkFac) && kv == after) { rkBefore = before; rkAfter = after; }
            else rkFac = 0;
            TkLog("[TALK] A ACT seq=" + TkU(a.seq) + " conv=" + TkU(c.convId) + " the talker's saved rank " + TkI(before) + " -> " + TkI(after)
                  + " (the line's 35, for the next line's rank conditions; the ACT_RESULT's block replaces it, one with no rank undoes it)");
        }
    }
    {   /* the talker's game applies the line's money before showing the next line; this game may choose that line's money replies first */
        int before = -1, after = -1;
        if (TkPurseActSent(c.targetUid, a.actTypes, a.actValues, &before, &after))
            TkLog("[TALK] A ACT seq=" + TkU(a.seq) + " conv=" + TkU(c.convId) + " the talker's saved purse " + TkI(before) + " -> " + TkI(after)
                  + " (the line's TAKE_MONEY / GIVE_MONEY, for the next line's money replies; the ACT_RESULT's purse replaces it)");
    }
    TkActHold h;
    std::memset(&h, 0, sizeof(h));
    h.seq = a.seq; h.convId = c.convId; h.peer = c.peer; h.n = nKeep; h.dlg = dlg; h.me = c.me; h.line = line;
    h.takeOrders = takeOrders; h.npcUid = c.npcUid; h.carriedUid = a.carriedUid;
    h.aiRef = TkLineAiRefPod(line);   /* T-1187 fold 1: may a lost answer list it as not run (TalkHoldMayListUnrun) */
    h.rankBefore = rkBefore; h.rankAfter = rkAfter; h.rankFac = rkFac;   /* T-898 review LOW-4 */
    for (unsigned int i = 0; i < nKeep; ++i) h.acts[i] = keep[i];
    h.endsTalk = ends.empty() ? 0 : 1; h.endsType = endsType;
    {   /* P26s5 fold 2: a held end moves to the conversation's newest held line - it runs after the last NPC-side part (fold 4: before the cap drop) */
        unsigned int parts = 0;
        const int hh = TkHoldLast(dlg, c.convId, &parts);
        if (hh >= 0 && g_tkActHolds[(size_t)hh].endHeld)
        {
            h.endHeld = 1; h.endReason = g_tkActHolds[(size_t)hh].endReason; h.endWhy = g_tkActHolds[(size_t)hh].endWhy;
            g_tkActHolds[(size_t)hh].endHeld = 0;
        }
    }
    std::string dropped;
    if (g_tkActHolds.size() >= kTkActHoldCap)
    {
        ++g_tkActHoldDropped;
        dropped = " (the oldest held line, seq=" + TkU(g_tkActHolds[0].seq) + ", dropped at the cap: its NPC-side part never runs)";
        if (g_tkActHolds[0].endHeld)   /* P26s5 fold 4: another conversation's held end - that conversation ends on its 30 s clock */
        {
            ++g_tkEndHeldNotRun;
            dropped += " (it held conv=" + TkU(g_tkActHolds[0].convId) + "'s end: that conversation ends on its 30 s clock, nothing run)";
        }
        /* T-858: its END still lists it - a dropped carried-person line is never taken (TkApplyActResult finds no hold), so it is refunded too;
           T-1187: also a line with no NPC-side action (n 0) whose 'change AI' / 'AI contract' the end call (0x2732F0, a hire's contract) never
           makes either; a talker-only line is not listed (fold 1: the talker's game applies it whenever its answer comes) */
        if (cooptalk::TalkHoldMayListUnrun(g_tkActHolds[0].n, g_tkActHolds[0].aiRef))
        {
            TkUnrunDrop d; d.peer = g_tkActHolds[0].peer; d.convId = g_tkActHolds[0].convId; d.seq = g_tkActHolds[0].seq;
            if (cooptalk::TalkPushCapped(&g_tkUnrunDropped, d, kTkUnrunDroppedCap, &g_tkUnrunNoteLost))   /* review LOW 2: counted */
                dropped += " (the oldest dropped-line note went at its cap of " + TkI((int)kTkUnrunDroppedCap) + ": that line is not refunded)";
        }
        g_tkActHolds.erase(g_tkActHolds.begin());
    }
    g_tkActHolds.push_back(h);
    ++g_tkActHeld;
    if (carriedSeen)
    {
        ++g_tkCarriedSent;
        if (!takeOrders) ++g_tkCarriedNpcEngine;
    }
    TkLog("[TALK] A ACT seq=" + TkU(a.seq) + " conv=" + TkU(c.convId) + " line=" + a.lineSid + " target=[" + TkActsStr(a.actTypes, a.actValues)
          + "] items=[" + TkPairsStr(a.itemSids, a.itemValues) + "] rels=[" + TkPairsStr(a.relSids, a.relValues) + "] sent to peer " + TkU(c.peer)
          + (carriedSeen ? " carried person uid=" + TkU(carried) + (carriedMine ? " (ours)" : " (not ours)")
                           + (takeOrders ? ": the NPC's take orders follow APPLIED" : ": the engine's case runs here after APPLIED") : std::string(""))
          + "; NPC-side [" + npcActs + "] HELD until the other game answers APPLIED" + note28
          + (ends.empty() ? std::string("") : "; TRADE / CHARACTER_EDITOR [" + ends + "]: the conversation ends after it") + dropped);
    return true;
}

void TalkForgetPeer(unsigned int peer)
{
    /* P26s1 fold 1 L7: only that peer's conversations, mirror and queued messages - kTalkAllPeers (OnPeerGone: the link itself is
       gone) also ends the not-forwarded ones still waiting */
    const int blocked = EngineWritesBlocked() ? 1 : 0;
    const int all = (peer == kTalkAllPeers) ? 1 : 0;
    if (all) OwFrzRoad(talkonewin::kRelLinkDropped, 0, 0);   /* T-978 A: the link is gone - the frozen NPC decides again */
    TalkCursorForgetPeer(peer);   /* T-737: that player's talk-cursor answers */
    for (int i = 0; i < kTkPurseSlots; ++i)   /* that player's reported purses are not used again */
        if (::InterlockedCompareExchange64(&g_tkPurse[i].v, 0, 0) != 0
            && (all || cooplive::SamePlayer(g_tkPurse[i].peer, peer, coop::LinkPeerSlot())))
        {
            ::InterlockedExchange64(&g_tkPurse[i].v, 0);
            ++g_tkPurseCleared;
        }
    if (g_p25Pend.active && (all || cooplive::SamePlayer(g_p25Pend.peer, peer, coop::LinkPeerSlot())))   /* P25: the waiting REQUEST opens nothing */
    {
        g_p25Pend.active = 0;
        ++g_p25WhyB[cooptalk::kTalkWhyLink];
        TkLogFail("[TALK] req=" + TkU(g_p25Pend.reqId) + " npc uid=" + TkU(g_p25Pend.npcUid) + " dropped: the link to the NPC's game was lost - the click does nothing");
    }
    {   /* P26s5 fold 1: that peer's held NPC-side parts never run (its conversations end below) */
        std::vector<TkActHold> keepH;
        for (size_t k = 0; k < g_tkActHolds.size(); ++k)
        {
            if (!all && !cooplive::SamePlayer(g_tkActHolds[k].peer, peer, coop::LinkPeerSlot())) keepH.push_back(g_tkActHolds[k]);
            else if (g_tkActHolds[k].endHeld) ++g_tkEndHeldNotRun;   /* P26s5 fold 2: its conversation ends below, nothing run */
        }
        g_tkActHoldLost += (long long)(g_tkActHolds.size() - keepH.size());
        g_tkActHolds.swap(keepH);
    }
    {   /* T-858: that peer's conversations send no END any more - A's dropped-line notes and B's paid bookings for them go (nothing
           refunded for a lost link, owner 1404). A restart need NOT end the link first (the world server's 10 s PLAYER_GONE hold): an
           old booking meeting the new launch's numbers is overwritten by the new one (talkrefund.h Note, review LOW 1) */
        std::vector<TkUnrunDrop> keepU;
        for (size_t k = 0; k < g_tkUnrunDropped.size(); ++k)
            if (!all && !cooplive::SamePlayer(g_tkUnrunDropped[k].peer, peer, coop::LinkPeerSlot())) keepU.push_back(g_tkUnrunDropped[k]);
        g_tkUnrunDropped.swap(keepU);
        g_tkRefundBook.ForgetPeer(peer, all, TkSamePlayer());
    }
    std::vector<TkLater> own;
    for (std::map<void*, TkConv>::iterator it = g_tkConvs.begin(); it != g_tkConvs.end(); ++it)
    {
        if (!all && !cooplive::SamePlayer(it->second.peer, peer, coop::LinkPeerSlot())) continue;
        TkLater l; l.dlg = it->first; l.me = it->second.me;
        own.push_back(l);
    }
    if (all)
    {
        for (size_t k = 0; k < g_tkEndLater.size(); ++k)
        {
            const int i = TkMarkFind(g_tkEndLater[k].dlg);
            if (i >= 0 && g_tkMarks[i].state == 1) own.push_back(g_tkEndLater[k]);
        }
        g_tkEndLater.clear();
    }
    for (size_t k = 0; k < own.size(); ++k)
    {
        ++g_tkLinkEnded;
        std::map<void*, TkConv>::iterator lk = g_tkConvs.find(own[k].dlg);
        const int engEnded = (lk != g_tkConvs.end() && lk->second.engineEnded) ? 1 : 0;   /* P26s5 fold 4: nothing to call - TkEndOwn never calls the engine again */
        if (blocked && !engEnded)
        {   /* the mark stays (window shut) and TkLinkLaterRun ends it; the talk is gone from the table now, so its purse goes now */
            const unsigned int tuid = lk != g_tkConvs.end() ? lk->second.targetUid : 0;
            g_tkConvs.erase(own[k].dlg); g_tkLinkLaterA.push_back(own[k]); ++g_tkLinkLater;
            OwFwdRoad(talkonewin::kRelFwdEnded, own[k].dlg, 0);   /* T-978 A forwarded */
            if (tuid != 0) TkPurseTalkEnded(tuid);
        }
        else TkEndOwn(own[k].dlg, own[k].me, 0, "the link to the other game was lost", 1);
    }
    if (g_tkMirror.active && (all || cooplive::SamePlayer(g_tkMirror.peer, peer, coop::LinkPeerSlot())))
    {
        const TkMirror mi = g_tkMirror;
        TkMirrorOff();
        int ended = 0;
        if (!blocked && FindSpawned(mi.npcUid) == (::Character*)mi.me && TkDialogueOf(mi.me) == mi.dlg)
        {
            g_tkApplyDlg = mi.dlg;
            ended = TkEndPod(mi.dlg);
            g_tkApplyDlg = 0;
        }
        if (blocked) { g_tkLinkLaterB = mi; g_tkLinkLaterB.active = 1; ++g_tkLinkLater; }   /* P26 stage 4: TkLinkLaterRun closes the window */
        ++g_tkLinkEnded;
        TkLog("[TALK] B mirrored window conv=" + TkU(mi.convId) + " closed: the link to the NPC's game was lost (endDialogue=" + TkI(ended) + ")");
    }
    if (all || cooplive::SamePlayer(g_tkClosedPeer, peer, coop::LinkPeerSlot())) { g_tkClosedPeer = 0; g_tkClosedConv = 0; }   /* P26s4 fold 1 M1: a new link numbers its conversations afresh */
    if (all) g_tkInbound.clear();
    else
    {
        std::vector<TkIn> keep;
        for (size_t k = 0; k < g_tkInbound.size(); ++k) if (!cooplive::SamePlayer(g_tkInbound[k].peer, peer, coop::LinkPeerSlot())) keep.push_back(g_tkInbound[k]);
        g_tkInbound.swap(keep);
    }
}

/* T-478 (TEST-ONLY): `talkprompt name:<Name>[#k] ...` picks the NPC by display name now, at the command (MAIN THREAD, as talkcursor's
   TcNamePick): LeverNearestNamed, kLeverPickOwnLiving (this game's own living non-player characters with a uid - the only NPCs the
   lever takes), at any distance, measured from the talk's target when it is given by uid and loaded here, else from this game's
   first own player character (a trader walks; the run puts the target beside him); several matches without `#k` are refused in
   words. (LeverNameUid's `name:` is not used: it looks only 1000 units from this game's own player and takes copies.) The pick is
   logged with its uid, name and distance; the lever then runs with that uid as an explicit NPC uid. */
std::string TalkPromptArm(const std::string& argIn)
{
    int mode = 0, idx = -1;
    unsigned int n = 0, t = 0;
    std::string sid;
    const char* usage = "error talkprompt: usage talkprompt [npcUid|near|name:<Name>[#k]] [targetUid|near] [lineSid|auto] | talkprompt answer <0..127> | talkprompt answer act <type 0..255> | talkprompt joinact <type 0..255> | talkprompt close";
    std::string arg = argIn, nmText, nmRest;
    const int nf = cooptalk::TalkPromptNameForm(argIn, &nmText, &nmRest);
    if (nf < 0) return usage;
    if (nf > 0)
    {
        const std::string key = coopsay::TalkPersonKey(nmText);
        unsigned int nu = 0;
        float nd = -1.0f;
        std::string nn, why;
        ::Character* from = 0;
        if (cooptalk::TalkPromptParse("1 " + nmRest, &mode, &n, &t, &sid, &idx) && t != 0)
        {
            from = FindSpawned(t);
            if (from != 0 && SayPlausiblePtr(from) == 0) from = 0;
        }
        if (LeverNearestNamed(key, kLeverPickOwnLiving, from, 1.0e30f, &nu, &nd, &nn, &why) == 0 || nu == 0)
        {
            if (why.empty()) why = "the character has no uid";
            DebugLog("[TALK] talkprompt name '" + key + "' REFUSED: " + why + " - nothing armed");
            return "error talkprompt name: " + why;
        }
        char d[32];
        std::sprintf(d, "%.1f", nd);
        DebugLog("[TALK] talkprompt name '" + key + "' -> npc uid=" + TkU(nu) + " '" + nn + "' dist=" + d + " (this game's own living NPC, nearest to "
                 + (from != 0 ? "the target uid=" + TkU(t) : std::string("this game's first own player character")) + ")");
        arg = TkU(nu) + " " + nmRest;
    }
    if (!cooptalk::TalkPromptParse(arg, &mode, &n, &t, &sid, &idx))
        return usage;
    g_tkLeverMode = mode; g_tkLeverIndex = idx; g_tkLeverNpc = n; g_tkLeverTarget = t; g_tkLeverSid = sid;
    g_ttdOn = 0; g_ttdFac.clear();   /* T-1145: a talkprompt start is the other player's character only, as before */
    ::InterlockedExchange(&g_tkLeverPending, 1);
    ++g_tkLeverArmed;
    DebugLog("[TALK] talkprompt " + std::string(mode == cooptalk::kTalkLeverStart ? "start" : (mode == cooptalk::kTalkLeverAnswer ? "answer" : (mode == cooptalk::kTalkLeverAnswerAct ? "answer act" : (mode == cooptalk::kTalkLeverJoinAct ? "joinact" : "close"))))
             + " npc=" + TkU(n) + " target=" + TkU(t) + " (0 = near) line=" + (sid.empty() ? std::string("auto") : sid) + " index=" + TkI(idx)
             + " ARMED - runs at the next safe point");
    return "ok talkprompt armed";
}

// ===========================================================================================
// TALKSIGHT LEVER (P26 stage 6, owner decision 233 (a), 2026-09-30) - a TEST-ONLY dev verb (class b), not player behaviour.
// `talksight <npcUid | nearest <dialogueName>> <targetUid> [seconds] [walkover]`: the NPC "notices" the target through the SAME
// entry the engine's sight check sends its event through - Dialogue::sendEvent 0x683F00, event 3 (8587b0:212-266, Read) - once per
// K2 safe point (MAIN THREAD, worker paused), until a conversation starts (with `walkover`: until one whose said line carries
// TALK_TO_LEADER; other starts are logged and the lever goes on) or `seconds` (default 120) run out. sendEvent's own repeat timer
// (Dialogue +0xD0 per event: read first, stamped 1.0 only after a start, 683f00) is never touched; the line choice with its
// conditions and rolls (_chooseDialog 0x679630), the walk-over order and the arrival are the engine's own. NOT re-run: the sight
// trigger's gates BEFORE its call (not an ally, not the NPC's faction, not a slave, not committing a crime, NPC squad not busy -
// 8587b0:212-266); the dialogue's own conditions (IS_ALLY, IS_SLAVE, IN_COMBAT, ...) still decide. Refused, in words: no world; the
// NPC not this game's (npcMine); the target on another floor (the engine's own same-floor test, vt+0x60 getFloor, 675ec0:180-195)
// or out of talk range (3D distance^2 >= 67600, same lines).
// `talkcarriers <x> <z> <radius>` (read-only): living non-player characters within radius of (x,z) whose event-3 conversation list
// holds a walk-over dialogue (a line under it carries TALK_TO_LEADER) - owner, name, uid, dialogue, player-gated, filler line.
// `playerteleport near <uid | nearest <dialogueName>> <units>`: the point <units> from that (outdoor) character on the line toward
// this game's first own player character; command_channel.cpp moves the player there with PlayerTeleportAbs (handoff.cpp).
// ===========================================================================================
const int kTsEvSight = 3;                          /* the sight check's event (8587b0: ...(npc, seen, 3)) */
const float kTsTalkRangeSq = 67600.0f;             /* 675ec0:180-195: TARGET_IN_TALKING_RANGE - 260 units, 3D */
const size_t kTsCharClassPtr = 0x1A0, kTsClass = 0xDC;   /* Character +0x1A0 -> +0xDC: the class a line's "target is type" compares (6784a0:428-442) */
const size_t kTsLineForType = 0x1E4, kTsLineKids = 0x1E8, kTsLineCondN = 0x1F8, kTsLineConds = 0x200, kTsLineParent = 0x230;   /* DialogLineData (67a5e0) */
const size_t kTsLineActN = 0x210, kTsLineActs = 0x218;   /* actions lektor: count, array of {type, value}* (TkLineActsPod's reads) */
const int kTsScanNodeCap = 512, kTsScanDepthCap = 12, kTsDlgCap = 8, kTsCarrierLogCap = 40;

static int g_tsActive = 0;                         /* MAIN THREAD */
static unsigned int g_tsNpcUid = 0, g_tsTargetUid = 0;
static int g_tsSeconds = 0, g_tsUntilWalk = 0;
static DWORD g_tsStartMs = 0;
static long long g_tsRunTries = 0, g_tsRunStarted = 0, g_tsRunWalk = 0;
static std::string g_tsLastLine = "-";
static long long g_tsArmed = 0, g_tsRefused = 0, g_tsTries = 0, g_tsStarted = 0, g_tsWalkOver = 0, g_tsTimedOut = 0, g_tsEnded = 0,
                 g_tsFaulted = 0, g_tsCarrierRuns = 0, g_tsNearOk = 0, g_tsNearRefused = 0;
/* P26 T718 fixture waits (TEST-ONLY levers; events over timers). T714 moved the player to a town and asked 9 s later - the town's
   people had not loaded yet. Now `playerteleport near` and `talksight` WAIT when the character is not loaded yet (the uid is not
   here / no carrier within 3000 units) instead of refusing at once: ONE pending wait per lever, and TalkWaitTick (MAIN THREAD,
   CommandChannelTick - the same thread and place the commands run) re-runs the same check every 500 ms until it passes, the check
   refuses for another reason, the deadline passes (near 60 s; talksight the command's own seconds) or the world goes away. A
   re-check is quiet: the refusal counters count once, at the end. Every other refusal is immediate, as before. */
const unsigned long kTwPeriodMs = 500, kTwNearMs = 60000;
static int g_tsQuiet = 0;           /* MAIN THREAD: 1 while TalkWaitTick re-runs the talksight check - no counter, no REFUSED line */
static int g_tsNotLoaded = 0;       /* the last check failed ONLY because the character is not loaded yet */
static std::string g_tsLastWhy;     /* the last talksight check's refusal reason */
struct TsWait { int on; std::string arg; DWORD startMs; DWORD waitMs; DWORD lastTryMs; };
static TsWait g_twNear, g_twSight, g_twName;  /* MAIN THREAD; g_twName: P25 T729 talktest nearestname */
static long long g_twNearArmed = 0, g_twNearDone = 0, g_twNearTimedOut = 0, g_twSightArmed = 0, g_twSightDone = 0, g_twSightTimedOut = 0;

/* the character's floor through its own vt+0x60 (RootObjectBase::getFloor - the call 675ec0:182-183 makes). 1 read. No C++ object. */
typedef int (*TsFloorFn)(const void* self);
static int TsFloorPod(const void* ch, int* floor)
{
    *floor = -1;
    if (ch == 0) return 0;
    __try
    {
        const char* vt = *(const char* const*)ch;
        if (vt == 0) return 0;
        const TsFloorFn fn = *(const TsFloorFn*)(vt + 0x60);
        if (fn == 0) return 0;
        *floor = fn(ch);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *floor = -1; return 0; }
}

/* the character's class (CharacterTypeEnum; 9 = OT_ADVENTURER) as _checkLine compares it. 1 read. No C++ object. */
static int TsClassPod(const void* ch, int* cls)
{
    *cls = -1;
    if (ch == 0) return 0;
    __try
    {
        const char* p = *(const char* const*)((const char*)ch + kTsCharClassPtr);
        if (p == 0) return 0;
        *cls = *(const int*)(p + kTsClass);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *cls = -1; return 0; }
}

/* one DialogLineData: *type = its GameData's itemType, *forType = "target is type", *kids = its children, *conds = its condition
   count, *gate = 1 when a condition wants the target to be a player (DC_IS_PLAYER, who T_TARGET / T_TARGET_IF_PLAYER, equal, value
   != 0), *walk = 1 when an action is TALK_TO_LEADER (2). 1 readable. No C++ object. */
static int TsLinePod(const void* line, int* type, int* forType, int* gate, int* walk, int* conds, void** kids)
{
    *type = -1; *forType = 0; *gate = 0; *walk = 0; *conds = 0; *kids = 0;
    if (line == 0) return 0;
    __try
    {
        const char* L = (const char*)line;
        const char* gd = *(const char* const*)(L + kLineGameData);
        if (gd == 0) return 0;
        *type = *(const int*)(gd + kTkGdType);
        *forType = *(const int*)(L + kTsLineForType);
        *kids = *(void* const*)(L + kTsLineKids);
        const unsigned int nc = *(const unsigned int*)(L + kTsLineCondN);
        const unsigned int na = *(const unsigned int*)(L + kTsLineActN);
        if (nc > 256 || na > 256) return 0;
        *conds = (int)nc;
        const int* const* cs = *(const int* const* const*)(L + kTsLineConds);
        for (unsigned int i = 0; i < nc; ++i)
        {
            const int* k = cs[i];   /* DialogCondition {key, compareBy, who, value} */
            if (k != 0 && k[0] == kS6DcIsPlayer && k[1] == 0 && (k[2] == kS6TalkerTarget || k[2] == kS6TalkerTargetIfPlayer) && k[3] != 0) *gate = 1;
        }
        const int* const* as = *(const int* const* const*)(L + kTsLineActs);
        for (unsigned int i = 0; i < na; ++i)
        {
            const int* a = as[i];   /* DialogAction {key, value} */
            if (a != 0 && a[0] == kS6ActTalkToLeader) *walk = 1;
        }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* the GameData name of a line (+0x1D8 -> name) into out[cap], cut to cap-1. No C++ object here (C2712). */
static void TsGdNamePod(const void* line, char* out, int cap)
{
    out[0] = '-'; out[1] = 0;
    if (line == 0) return;
    __try
    {
        const ::GameData* gd = *(::GameData* const*)((const char*)line + kLineGameData);
        if (gd == 0) return;
        const std::string& s = gd->name;
        size_t n = s.size();
        if (n > (size_t)(cap - 1)) n = (size_t)(cap - 1);
        if (n > 0) std::memcpy(out, s.data(), n);
        out[n] = 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = '?'; out[1] = 0; }
}

static std::string TsName(const void* line)
{
    char b[96];
    TsGdNamePod(line, b, (int)sizeof(b));
    return std::string(b);
}

struct TsScan { int nodes; int walkLines; int gated; int types[4]; int nTypes; void* firstWalk; };
struct TsDlgInfo { void* root; int rootConds; int rootGate; int filler; TsScan scan; };

/* 1 = the subtree under line (inclusive) holds a TALK_TO_LEADER line. gatedAbove: a player gate on the path above it. */
static int TsScanLine(void* line, int depth, int gatedAbove, TsScan* s)
{
    if (line == 0 || depth > kTsScanDepthCap || s->nodes >= kTsScanNodeCap) return 0;
    ++s->nodes;
    int ty = -1, ft = 0, g = 0, w = 0, nc = 0; void* kids = 0;
    if (!TsLinePod(line, &ty, &ft, &g, &w, &nc, &kids)) return 0;
    const int gated = (gatedAbove || g) ? 1 : 0;
    int has = 0;
    if (w)
    {
        has = 1;
        ++s->walkLines;
        if (gated) ++s->gated;
        if (s->firstWalk == 0) s->firstWalk = line;
        int known = 0;
        for (int i = 0; i < s->nTypes; ++i) if (s->types[i] == ft) known = 1;
        if (!known && s->nTypes < 4) s->types[s->nTypes++] = ft;
    }
    const int nk = TkChoiceCountPod(kids);
    for (int j = 0; j < nk; ++j) if (TsScanLine(TkChoiceAtPod(kids, j), depth + 1, gated, s)) has = 1;
    return has;
}

/* one conversation root (a DIALOGUE node, or a bare line): 1 = it walks over. filler = a direct child line whose subtree does not. */
static int TsScanRoot(void* root, TsDlgInfo* d)
{
    std::memset(d, 0, sizeof(*d));
    d->root = root;
    int ty = -1, ft = 0, g = 0, w = 0, nc = 0; void* kids = 0;
    if (!TsLinePod(root, &ty, &ft, &g, &w, &nc, &kids)) return 0;
    d->rootConds = nc;
    d->rootGate = g;
    if (ty != kTkTypeDialogue) return TsScanLine(root, 0, 0, &d->scan);
    int any = 0;
    const int nk = TkChoiceCountPod(kids);
    for (int j = 0; j < nk; ++j)
    {
        if (TsScanLine(TkChoiceAtPod(kids, j), 1, g, &d->scan)) any = 1;
        else d->filler = 1;
    }
    return any;
}

/* the walk-over dialogues in the character's event-3 conversation list, at most cap; key "" = any, else TalkNameKey of the
   dialogue's name or of its string id must equal key. */
static int TsWalkOvers(::Character* ch, const std::string& key, TsDlgInfo* out, int cap)
{
    void* dlg = TalkDialogueOf(ch);
    if (dlg == 0) return 0;
    long long mapSize = 0;
    void* list = TkConvListPod(dlg, kTsEvSight, &mapSize);
    const int n = TkChoiceCountPod(list);
    int k = 0;
    for (int i = 0; i < n && k < cap; ++i)
    {
        void* root = TkChoiceAtPod(list, i);
        if (!TsScanRoot(root, &out[k])) continue;
        if (!key.empty() && coopsay::TalkNameKey(TsName(root)) != key && coopsay::TalkNameKey(TkLineSid(root)) != key) continue;
        ++k;
    }
    return k;
}

/* a living, conscious non-player character with a Dialogue (talktest near's filters). T-980: "conscious" is the engine's own
   talk-start test (TkKnockedOutOrDeadPod; unreadable counts as down), not the prone / ragdoll pose, which a caged or shackled
   prisoner lies in awake - so talkcarriers and talktest nearestname / nearestfaction find caged prisoners. */
static int TsCandidate(::Character* ch)
{
    ::Faction* f = 0;
    if (ch == 0 || SayPlausiblePtr(ch) == 0 || !CrimeFactionOf(ch, &f) || f == 0) return 0;
    if (IsPlayerFaction(f) || IsPeerFaction(f)) return 0;
    if (CrimeIsDead(ch) != 0 || TkKnockedOutOrDeadPod(ch) != 0) return 0;
    return TalkDialogueOf(ch) != 0 ? 1 : 0;
}

/* the candidate within kTalkNearMax (2D) of (x,z) carrying the walk-over dialogue `key`; 0 none. T-1218: only when exactly one
   carries it, or `key#<k>` names the k-th nearest; otherwise 0 with *amb = the refusal (the count and the first five, nearest first). */
static ::Character* TsNearestCarrier(const std::string& keyIn, float x, float z, float* dist, std::string* amb)
{
    *dist = -1.0f; amb->clear();
    std::string key; int selK = 0;
    if (leverpick::SplitSelector(keyIn, &key, &selK) < 0) { *amb = leverpick::BadSelector(keyIn); return 0; }
    if (coop::GameWorldPtr() == 0) return 0;
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return 0;
    leverpick::Picker<std::pair< ::Character*, float> > pk(selK);
    char nn[48];
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        ::Character* ch = *it; Ogre::Vector3 q;
        if (!TsCandidate(ch) || !SafeReadPosition(ch, &q)) continue;
        const float dx = q.x - x, dz = q.z - z, d = sqrtf(dx * dx + dz * dz);
        if (d >= kTalkNearMax) continue;
        TsDlgInfo one[1];
        if (TsWalkOvers(ch, key, one, 1) == 0) continue;
        TalkName(ch, nn);
        char lb[96];
        std::sprintf(lb, "'%.40s' uid=%u %.0fu", nn, FindSpawnedUid(ch), d);
        pk.Add(std::make_pair(ch, d), 0, d, lb);
    }
    std::pair< ::Character*, float> got((::Character*)0, -1.0f);
    if (pk.Decide(&got, "characters within 3000 units carrying the walk-over dialogue '" + key + "'", "nearest first", amb) != leverpick::kOne) return 0;
    *dist = got.second;
    return got.first;
}

static const char* TsOwnerName(int own) { return own == 1 ? "mine" : (own == 0 ? "copy" : "noUid"); }

static std::string TsTypes(const TsScan& s)
{
    std::string r;
    for (int i = 0; i < s.nTypes; ++i) { char b[16]; std::sprintf(b, "%s%d", i ? "," : "", s.types[i]); r += b; }
    return r.empty() ? std::string("-") : r;
}

/* one dialogue's summary: name, sid, gates, walk lines, their "target is type" values, filler. */
static std::string TsDlgString(const TsDlgInfo& d)
{
    char b[200];
    std::sprintf(b, " rootConds=%d rootPlayerGate=%d walkLines=%d playerGated=%d walkTypes=", d.rootConds, d.rootGate, d.scan.walkLines, d.scan.gated);
    return " dialogue='" + TsName(d.root) + "' key=" + coopsay::TalkNameKey(TsName(d.root)) + " sid=" + TkLineSid(d.root) + b + TsTypes(d.scan)
           + " filler=" + (d.filler ? "1" : "0");
}

/* talkcarriers ev/act and talkprompt answer act: one line's children (kTsLineKids) and whether its own actions (kTsLineActN /
   kTsLineActs) hold type act. 1 readable. No C++ object. */
static int TsLineActKidsPod(const void* line, int act, int* has, void** kids)
{
    *has = 0; *kids = 0;
    if (line == 0) return 0;
    __try
    {
        const char* L = (const char*)line;
        *kids = *(void* const*)(L + kTsLineKids);
        const unsigned int na = *(const unsigned int*)(L + kTsLineActN);
        if (na > 256) return 0;
        const int* const* as = *(const int* const* const*)(L + kTsLineActs);
        for (unsigned int i = 0; i < na; ++i)
        {
            const int* a = as[i];   /* DialogAction {key, value} */
            if (a != 0 && a[0] == act) *has = 1;
        }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *has = 0; *kids = 0; return 0; }
}

/* T-858 TEST-ONLY (talktest nearestcarrier): 1 = the line's own actions fit cooptalk::TalkCarrierLineFits (act with an NPC-side
   action, no hire or carried-person action) - read through TkLineViewPod. */
static int TsLineFits(const void* line, int act)
{
    TkLineView v;
    if (TkLineViewPod(line, &v) <= 0) return 0;
    return cooptalk::TalkCarrierLineFits(v.types, v.n, act);
}

/* talkcarriers ev/act: the first line in the subtree under line (inclusive) whose actions hold type act, 0 none - within the
   walk-over scan's depth and node caps (*nodes counts the lines read). T-858: fit = 1 (talktest nearestcarrier) only a line that
   also fits TsLineFits. */
static void* TsScanAct(void* line, int depth, int act, int* nodes, int fit = 0)
{
    if (line == 0 || depth > kTsScanDepthCap || *nodes >= kTsScanNodeCap) return 0;
    ++*nodes;
    int has = 0; void* kids = 0;
    if (!TsLineActKidsPod(line, act, &has, &kids)) return 0;
    if (has && (!fit || TsLineFits(line, act))) return line;
    const int nk = TkChoiceCountPod(kids);
    for (int j = 0; j < nk; ++j)
    {
        void* hit = TsScanAct(TkChoiceAtPod(kids, j), depth + 1, act, nodes, fit);
        if (hit != 0) return hit;
    }
    return 0;
}

/* talkprompt answer act / joinact: breadth-first from start through every line below it, any depth; each line is read once (a
   conversation can lead back to an earlier line) and at most kTkJoinActNodeCap lines are read. *hit = the first line whose actions
   hold type act (its own action list or TkLineViewPod's read), 0 none; *depth = its steps below start; *searched = the lines read.
   1 found. T-898 (T2133): answer act once looked only 3 levels down and missed the Thief Boss's 'sign me up' line. */
const int kTkJoinActNodeCap = 4096;
static int TkActFindBelow(void* start, int act, void** hit, int* depth, int* searched)
{
    *hit = 0; *depth = -1; *searched = 0;
    if (start == 0) return 0;
    std::vector<void*> seen;
    std::vector<std::pair<void*, int> > queue;
    seen.push_back(start);
    queue.push_back(std::make_pair(start, 0));
    for (size_t q = 0; q < queue.size(); ++q)
    {
        void* const line = queue[q].first;
        const int d = queue[q].second;
        ++*searched;
        int has = 0; void* kids = 0;
        if (!TsLineActKidsPod(line, act, &has, &kids)) continue;
        if (!has)
        {
            TkLineView v;
            if (TkLineViewPod(line, &v) > 0)
                for (int i = 0; i < v.n; ++i) if (v.types[i] == act) has = 1;
        }
        if (has) { *hit = line; *depth = d; return 1; }
        const int nk = TkChoiceCountPod(kids);
        for (int j = 0; j < nk && queue.size() < (size_t)kTkJoinActNodeCap; ++j)
        {
            void* const c = TkChoiceAtPod(kids, j);
            if (c == 0 || std::find(seen.begin(), seen.end(), c) != seen.end()) continue;
            seen.push_back(c);
            queue.push_back(std::make_pair(c, d + 1));
        }
    }
    return 0;
}

/* talkprompt answer act (the talker's game, MAIN THREAD, K2 safe point): the mirrored conversation's current line (kDlgCurLine),
   its child lines matched to the reply ids (kDlgReplyBegin) by string id; *pick = the reply k whose line, or a line any depth under
   it, carries act - the fewest steps down, the first such reply on a tie (TkActFindBelow), -1 none. *replies = "k=id:1@<steps>"
   (carries), ":0" (does not) or ":noLine" (no child line has that id), per reply; a continue button (the current line's own
   id) is searched from the current line. */
static int TkAnswerActPick(void* dlg, int act, int* pick, std::string* replies)
{
    *pick = -1;
    replies->clear();
    std::vector<std::string> ids;
    TkReadStrVec(dlg, kDlgReplyBegin, kDlgReplyEnd, &ids, (int)cooptalk::kTalkMaxReplies, (int)cooptalk::kTalkMaxId);
    void* cur = SayReadPtr(dlg, kDlgCurLine);
    int has = 0; void* kids = 0;
    if (cur == 0 || !TsLineActKidsPod(cur, act, &has, &kids)) kids = 0;
    const int nk = TkChoiceCountPod(kids);
    int best = 0;
    for (size_t k = 0; k < ids.size(); ++k)
    {
        void* line = 0;
        for (int j = 0; j < nk && line == 0; ++j)
        {
            void* c = TkChoiceAtPod(kids, j);
            if (c != 0 && TkLineSid(c) == ids[k]) line = c;
        }
        /* a continue button ("[...]") carries the current line's own id (T2138: the boss's 51844 -> 51845, log-A.txt:20630): the
           conversation goes on to the current line's children, so search from the current line */
        if (line == 0 && cur != 0 && TkLineSid(cur) == ids[k]) line = cur;
        void* hit = 0;
        int steps = -1, searched = 0;
        const int carries = (line != 0) ? TkActFindBelow(line, act, &hit, &steps, &searched) : 0;
        *replies += std::string(k ? "," : "") + TkI((long long)k) + "=" + ids[k]
                  + (line == 0 ? std::string(":noLine") : (carries ? ":1@" + TkI((long long)steps) : std::string(":0")));
        if (carries && (*pick < 0 || steps < best)) { *pick = (int)k; best = steps; }
    }
    if (cur == 0) *replies += " (no current line)";
    return *pick >= 0 ? 1 : 0;
}

/* talkprompt joinact (the talker's game, MAIN THREAD, K2 safe point): TkActFindBelow from the conversation's current line
   (kDlgCurLine). 1 found. */
static int TkJoinActFind(void* dlg, int act, void** hit, int* depth, int* searched)
{
    return TkActFindBelow(SayReadPtr(dlg, kDlgCurLine), act, hit, depth, searched);
}

// P26s6 ARRIVAL WATCH (T714, log-only). MAIN THREAD (K2 safe point). Armed by TalkSightTick when a walk-over line starts.
static int g_awActive = 0, g_awSeconds = 0;
static unsigned int g_awSpeakerUid = 0, g_awLeaderUid = 0, g_awTargetUid = 0;
static DWORD g_awStartMs = 0, g_awNextMs = 0;
static LONG g_awSeqSeen = 0;
static float g_awLastX = 0, g_awLastZ = 0;
static int g_awHaveLast = 0;
static long long g_awWatches = 0, g_awLines = 0, g_awArrivals = 0, g_awEndedEarly = 0;
const size_t kArrDlgParked = 0xC8;    /* Dialogue: the parked playerInterruptionDialog line (67fad0:367-369; 683f00 event 1 reads it) */

/* ANY THREAD. SEH-guarded reads, no C++ object. 1 read, 0 unreadable. */
static int TkArrIntPod(const void* p, size_t off, int* out)
{
    if (p == 0) return 0;
    __try { *out = *(const int*)((const char*)p + off); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static int TkArrBytePod(const void* p, size_t off, int* out)
{
    if (p == 0) return 0;
    __try { *out = (int)*(const unsigned char*)((const char*)p + off); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the engine's own lookups (the S6-3 rows): ActivePlatoon::getSquadLeader(Character::getSquad(c)). 0 = none / unreadable. */
static ::Character* TkArrLeaderOf(::Character* c)
{
    if (c == 0 || g_base == 0 || kS6GetPlatoonRva == 0 || kS6SquadLeaderRva == 0) return 0;
    const S6GetPlatoonFn gp = (S6GetPlatoonFn)(g_base + (uintptr_t)kS6GetPlatoonRva);
    const S6SquadLeaderFn sl = (S6SquadLeaderFn)(g_base + (uintptr_t)kS6SquadLeaderRva);
    void* lead = 0;
    __try { void* const pl = gp(c); lead = (pl != 0) ? sl(pl) : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { lead = 0; }
    return (::Character*)lead;
}
/* the talk flag the arrival turns into its event: Character +0x650 (AI) -> +0x20 (OrdersReceiver) -> +0x264. -1 unreadable. */
static int TkArrFlagOf(::Character* c)
{
    const void* ai = SayReadPtr(c, kS6CharAi);
    const void* orders = (ai != 0) ? SayReadPtr(ai, kS6AiSub) : 0;
    int v = -1;
    if (orders == 0 || !TkArrIntPod(orders, kS6TalkFlag, &v)) return -1;
    return v;
}
/* " parked=%d ended=%d convEv=%d line=%d" for one Dialogue (-1 = unreadable) */
static std::string TkArrDlgState(void* dlg)
{
    if (dlg == 0) return " dlg=none";
    int ended = -1, ev = -1;
    TkArrBytePod(dlg, kDlgEnded, &ended);
    TkArrIntPod(dlg, kDlgConvEvent, &ev);
    const void* parked = SayReadPtr(dlg, kArrDlgParked);
    const void* line = SayReadPtr(dlg, kDlgCurLine);
    char b[120];
    std::sprintf(b, " parked=%d ended=%d convEv=%d line=%d", parked != 0 ? 1 : 0, ended, ev, line != 0 ? 1 : 0);
    return std::string(b);
}
static std::string TkArrEvCounts()
{
    char b[200];
    std::sprintf(b, " tpEv[1,9,0x11,0x3C]=%lld/%lld,%lld/%lld,%lld/%lld,%lld/%lld",
                 (long long)g_arrCalls[0], (long long)g_arrTrue[0], (long long)g_arrCalls[1], (long long)g_arrTrue[1],
                 (long long)g_arrCalls[2], (long long)g_arrTrue[2], (long long)g_arrCalls[3], (long long)g_arrTrue[3]);
    return std::string(b);
}
static std::string TkArrCounts()
{
    char b[160];
    std::sprintf(b, " talkArrive[watches,lines,arrivals,endedEarly]=%lld,%lld,%lld,%lld", g_awWatches, g_awLines, g_awArrivals, g_awEndedEarly);
    return std::string(b) + TkArrEvCounts();
}
static void TkArrWatchEnd(const std::string& why, int early)
{
    if (!g_awActive) return;
    g_awActive = 0;
    if (early) ++g_awEndedEarly;
    char b[260];
    std::sprintf(b, "[TALKARRIVE] END leader=%u speaker=%u target=%u after %.1f s: arrivals=%lld lines=%lld - ",
                 g_awLeaderUid, g_awSpeakerUid, g_awTargetUid, (double)(DWORD)(::GetTickCount() - g_awStartMs) / 1000.0,
                 g_awArrivals, g_awLines);
    DebugLog(std::string(b) + why + TkArrCounts());
}
/* MAIN THREAD. Called by TalkSightTick when a walk-over line has just started on npc toward target. */
static void TkArrWatchArm(::Character* npc, ::Character* target)
{
    if (g_awActive) TkArrWatchEnd("replaced by a new walk-over", 1);
    ::Character* lead = TkArrLeaderOf(npc);
    g_awSpeakerUid = FindSpawnedUid(npc);
    g_awLeaderUid = (lead != 0) ? FindSpawnedUid(lead) : 0;
    g_awTargetUid = FindSpawnedUid(target);
    g_awSeconds = (g_tsSeconds > 0) ? g_tsSeconds : 120;
    g_awStartMs = ::GetTickCount();
    g_awNextMs = g_awStartMs;          /* the first tick logs at once */
    g_awSeqSeen = g_arrSeq;
    g_awHaveLast = 0;
    g_awActive = 1;
    ++g_awWatches;
    char b[300];
    std::sprintf(b, "[TALKARRIVE] ARMED speaker=%u leader=%u (%s) target=%u seconds=%d flagSpeaker=%d flagLeader=%d",
                 g_awSpeakerUid, g_awLeaderUid, lead == 0 ? "no leader read" : (lead == npc ? "the speaker is the leader" : "ANOTHER character"),
                 g_awTargetUid, g_awSeconds, TkArrFlagOf(npc), lead != 0 ? TkArrFlagOf(lead) : -1);
    DebugLog(std::string(b) + " speakerDlg" + TkArrDlgState(TalkDialogueOf(npc)));
}
/* MAIN THREAD, worker paused (TalkTestDrain). Every 2 s, and at once when an event-1 sendEvent landed. */
static void TkArrWatchTick()
{
    if (!g_awActive) return;
    if (EngineWritesBlocked()) { TkArrWatchEnd("the world is loading or tearing down", 1); return; }
    const DWORD now = ::GetTickCount();
    if ((DWORD)(now - g_awStartMs) >= (DWORD)g_awSeconds * 1000u) { TkArrWatchEnd("watch time over", 0); return; }
    const LONG seq = g_arrSeq;
    const int fresh = (seq != g_awSeqSeen) ? 1 : 0;
    if (!fresh && (LONG)(now - g_awNextMs) < 0) return;
    g_awNextMs = now + 2000;
    ::Character* speaker = FindSpawned(g_awSpeakerUid);
    ::Character* lead = (g_awLeaderUid != 0) ? FindSpawned(g_awLeaderUid) : 0;
    ::Character* target = FindSpawned(g_awTargetUid);
    if (lead == 0 || target == 0 || SayPlausiblePtr(lead) == 0 || SayPlausiblePtr(target) == 0)
    { TkArrWatchEnd("the leader or the target is no longer here", 1); return; }
    void* const leadDlg = TalkDialogueOf(lead);
    void* const spkDlg = (speaker != 0 && SayPlausiblePtr(speaker) != 0) ? TalkDialogueOf(speaker) : 0;
    Ogre::Vector3 lp, tp;
    float d = -1.0f, moved = -1.0f;
    const int lok = SafeReadPosition(lead, &lp) ? 1 : 0;
    float horiz = -1.0f, dy = 0.0f;   /* P26lvl: the arrival test's two parts (horizontal < radius + 21; height gap < 10, or < 35 on one floor) */
    const int tgtOk = (lok && SafeReadPosition(target, &tp)) ? 1 : 0;
    if (tgtOk)
    {
        d = sqrtf((lp.x - tp.x) * (lp.x - tp.x) + (lp.y - tp.y) * (lp.y - tp.y) + (lp.z - tp.z) * (lp.z - tp.z));
        horiz = sqrtf((lp.x - tp.x) * (lp.x - tp.x) + (lp.z - tp.z) * (lp.z - tp.z));
        dy = lp.y - tp.y;
    }
    if (lok && g_awHaveLast) moved = sqrtf((lp.x - g_awLastX) * (lp.x - g_awLastX) + (lp.z - g_awLastZ) * (lp.z - g_awLastZ));
    if (lok) { g_awLastX = lp.x; g_awLastZ = lp.z; g_awHaveLast = 1; }
    std::string arr;
    if (fresh)
    {
        g_awSeqSeen = seq;
        ArrSlot s; s.dlg = 0; s.who = 0; s.retRva = 0; s.result = -1; s.tid = 0;
        if (::InterlockedCompareExchange(&g_arrBusy, 1, 0) == 0) { s = g_arrLast; ::InterlockedExchange(&g_arrBusy, 0); }
        const int onLeader = (s.dlg != 0 && s.dlg == leadDlg) ? 1 : 0;
        const int toTarget = (s.who != 0 && s.who == (void*)target) ? 1 : 0;
        if (onLeader && toTarget) ++g_awArrivals;
        char a[260];
        std::sprintf(a, " | %s ev1 dlg=%s who=%s result=%d retRva=0x%llX tid=%lu(%s) calls-since=%ld",
                     (onLeader && toTarget) ? "ARRIVAL" : "OTHER", onLeader ? "leader" : (s.dlg != 0 && s.dlg == spkDlg ? "speaker" : "other"),
                     toTarget ? "target" : "other", s.result, s.retRva, s.tid, EngineThreadNameOf(s.tid), (long)seq);
        arr = a;
    }
    ++g_awLines;
    char b[360];
    std::sprintf(b, "[TALKARRIVE] t=%.1f leader=%u%s at %.0f,%.0f dist=%.1f horiz=%.1f dy=%.1f targetAt=%.0f,%.0f moved=%.1f flag=%d |",
                 (double)(DWORD)(now - g_awStartMs) / 1000.0, g_awLeaderUid, g_awLeaderUid == g_awSpeakerUid ? "(speaker)" : "",
                 lok ? lp.x : 0.0f, lok ? lp.z : 0.0f, d, horiz, dy, tgtOk ? tp.x : 0.0f, tgtOk ? tp.z : 0.0f, moved, TkArrFlagOf(lead));
    std::string line = std::string(b) + " leaderDlg" + TkArrDlgState(leadDlg);
    if (spkDlg != 0 && spkDlg != leadDlg) line += " | speakerDlg" + TkArrDlgState(spkDlg);
    DebugLog(line + TkArrEvCounts() + arr);
}

std::string TalkSightCounts()
{
    char b[320];
    std::sprintf(b, " talksight[armed,refused,tries,started,walkOver,timedOut,ended,faulted]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkcarriers=%lld teleportNear[ok,refused]=%lld,%lld",
                 g_tsArmed, g_tsRefused, g_tsTries, g_tsStarted, g_tsWalkOver, g_tsTimedOut, g_tsEnded, g_tsFaulted,
                 g_tsCarrierRuns, g_tsNearOk, g_tsNearRefused);
    char wb[160];   /* T718 fixture waits */
    std::sprintf(wb, " wait[nearArmed,nearDone,nearTimedOut,sightArmed,sightDone,sightTimedOut]=%lld,%lld,%lld,%lld,%lld,%lld",
                 g_twNearArmed, g_twNearDone, g_twNearTimedOut, g_twSightArmed, g_twSightDone, g_twSightTimedOut);
    return std::string(b) + TkArrCounts() + std::string(wb);   /* P26s6 arrival probe; T718 waits last */
}

static std::string TsRefuse(const std::string& why)
{
    g_tsLastWhy = why;
    if (g_tsQuiet) return "error talksight: " + why;   /* T718: a waiting re-check - TalkWaitTick decides, logs and counts */
    ++g_tsRefused;
    DebugLog("[TALKSIGHT] REFUSED: " + why);
    return "error talksight: " + why;
}

/* T718: the check failed only because the NPC is not loaded yet - TalkSightArm arms a wait (no counter, no REFUSED line). */
static std::string TsNotLoaded(const std::string& why)
{
    g_tsNotLoaded = 1;
    g_tsLastWhy = why;
    return "error talksight: " + why;
}

static void TsEnd(const std::string& why)
{
    if (!g_tsActive) return;
    g_tsActive = 0;
    ++g_tsEnded;
    char b[360];
    std::sprintf(b, "[TALKSIGHT] END npc=%u target=%u after %.1f s: tries=%lld started=%lld walkOver=%lld line=",
                 g_tsNpcUid, g_tsTargetUid, (double)(DWORD)(::GetTickCount() - g_tsStartMs) / 1000.0, g_tsRunTries, g_tsRunStarted, g_tsRunWalk);
    DebugLog(std::string(b) + g_tsLastLine + " - " + why);
    DebugLog("[TALKSIGHT] REPORT" + TalkSightCounts());
}

// MAIN THREAD (the command channel through TalkSightArm, and TalkWaitTick's re-checks).
static std::string TsSightCheck(const std::string& arg)
{
    unsigned int nu = 0, tu = 0; std::string key; int secs = 0, walk = 0;
    if (!coopsay::TalkSightParse(arg, &nu, &key, &tu, &secs, &walk))
        return "error talksight: usage talksight <npcUid | nearest <dialogueName>> <targetUid> [seconds 1..3600, default 120] [walkover]";
    if (!g_tsQuiet) ++g_tsArmed;   /* T718: a command, not a re-check */
    if (coop::GameWorldPtr() == 0 || EngineWritesBlocked()) return TsRefuse("no world (none loaded, or it is loading / tearing down)");
    if (kDialogueSendEventRva == 0 || g_base == 0) return TsRefuse("Dialogue::sendEvent is not in the address table");
    char nb[200];
    ::Character* target = FindSpawned(tu);
    if (target == 0 || SayPlausiblePtr(target) == 0) { std::sprintf(nb, "the target uid %u is not here", tu); return TsRefuse(nb); }
    Ogre::Vector3 tp;
    if (!SafeReadPosition(target, &tp)) return TsRefuse("the target's position is unreadable");
    ::Character* npc = 0; float nd = -1.0f;
    if (nu != 0)
    {
        npc = FindSpawned(nu);
        if (npc == 0 || SayPlausiblePtr(npc) == 0) { std::sprintf(nb, "the NPC uid %u is not here", nu); return TsNotLoaded(nb); }
    }
    else
    {
        std::string amb;
        npc = TsNearestCarrier(key, tp.x, tp.z, &nd, &amb);
        if (npc == 0 && !amb.empty()) return TsRefuse(amb);   /* T-1218: several carry it, or #k past them - refused, not waited for */
        if (npc == 0) return TsNotLoaded("no living non-player character within 3000 units of the target carries a walk-over dialogue keyed '" + key + "'");
    }
    const unsigned int npcUid = FindSpawnedUid(npc);
    const int own = TkS6Owner(npc);
    if (own != 1)
    {
        std::sprintf(nb, "the NPC (uid %u) is %s", npcUid, own == 0 ? "the other game's character (a copy here), not this game's own (npcMine)"
                                                                   : "not replicated (no uid), not this game's own (npcMine)");
        return TsRefuse(nb);
    }
    void* dlg = TalkDialogueOf(npc);
    if (dlg == 0) return TsRefuse("the NPC's Dialogue does not read as one");
    Ogre::Vector3 np;
    if (!SafeReadPosition(npc, &np)) return TsRefuse("the NPC's position is unreadable");
    int nf = -1, tf = -1;
    if (!TsFloorPod(npc, &nf) || !TsFloorPod(target, &tf)) return TsRefuse("a floor (indoor / outdoor state) is unreadable");
    const float dx = np.x - tp.x, dy = np.y - tp.y, dz = np.z - tp.z, d2 = dx * dx + dy * dy + dz * dz;
    if (nf != tf)
    {
        std::sprintf(nb, "the target is in a different indoor / outdoor state: NPC floor %d, target floor %d (%s)", nf, tf,
                     tf == 0 ? "the target is outdoors, the NPC indoors" : (nf == 0 ? "the target is indoors, the NPC outdoors" : "different floors"));
        return TsRefuse(nb);
    }
    if (d2 >= kTsTalkRangeSq)
    {
        std::sprintf(nb, "the target is out of talk range: %.0f units apart (the engine's range is under 260)", sqrtf(d2));
        return TsRefuse(nb);
    }
    if (g_tsActive) TsEnd("replaced by a new talksight");
    TsDlgInfo dl[kTsDlgCap];
    const int ndl = TsWalkOvers(npc, key, dl, kTsDlgCap);
    int cls = -1;
    TsClassPod(target, &cls);
    unsigned int tu2 = 0;
    const int tk = TalkKindOf(target, &tu2);
    char nn[48], tn[48];
    TalkName(npc, nn);
    TalkName(target, tn);
    g_tsNpcUid = npcUid; g_tsTargetUid = tu; g_tsSeconds = secs; g_tsUntilWalk = walk;
    g_tsStartMs = ::GetTickCount();
    g_tsRunTries = 0; g_tsRunStarted = 0; g_tsRunWalk = 0; g_tsLastLine = "-";
    g_tsActive = 1;
    char b[520];
    std::sprintf(b, "[TALKSIGHT] ARMED npc uid=%u npcMine '%s' (%s) -> target uid=%u %s '%s' class=%d dist=%.1f floor=%d seconds=%d until=%s"
                 " walkOverDialogues=%d host=%d",
                 npcUid, nn, nu != 0 ? "by uid" : "the nearest carrier to the target", tu, coopsay::TalkTargetName(tk), tn, cls,
                 sqrtf(d2), nf, secs, walk ? "a walk-over start" : "any start", ndl, net::SessionIsHost() ? 1 : 0);
    DebugLog(std::string(b));
    for (int i = 0; i < ndl; ++i) DebugLog("[TALKSIGHT]   npc carries" + TsDlgString(dl[i]));
    {   /* P26s6 arrival probe, decision 236 fixture: a TALK_TO_LEADER order goes to this NPC's squad leader (0x6823C4) */
        ::Character* lead = TkArrLeaderOf(npc);
        char lb[200];
        std::sprintf(lb, "[TALKSIGHT]   npc squad leader uid=%u npcIsLeader=%d leaderOwner=%s flagNpc=%d",
                     lead != 0 ? FindSpawnedUid(lead) : 0u, (lead != 0 && lead == npc) ? 1 : 0,
                     lead != 0 ? TsOwnerName(TkS6Owner(lead)) : "none", TkArrFlagOf(npc));
        DebugLog(std::string(lb));
    }
    return "ok talksight armed";
}

// MAIN THREAD, worker paused (TalkTestDrain at the K2 safe point): one try per safe point.
static void TalkSightTick()
{
    if (!g_tsActive) return;
    if (EngineWritesBlocked()) { TsEnd("the world is loading or tearing down"); return; }
    if ((DWORD)(::GetTickCount() - g_tsStartMs) >= (DWORD)g_tsSeconds * 1000u) { ++g_tsTimedOut; TsEnd("timed out"); return; }
    ::Character* npc = FindSpawned(g_tsNpcUid);
    ::Character* target = FindSpawned(g_tsTargetUid);
    if (npc == 0 || target == 0 || SayPlausiblePtr(npc) == 0 || SayPlausiblePtr(target) == 0) { TsEnd("the NPC or the target is no longer here"); return; }
    void* dlg = TalkDialogueOf(npc);
    if (dlg == 0) { TsEnd("the NPC's Dialogue no longer reads as one"); return; }
    const SendEventFn fn = (SendEventFn)(g_base + (uintptr_t)kDialogueSendEventRva);   /* the engine's entry (hooked: counted like any call) */
    const long long ls0 = (long long)g_s6LeadSeen, lo0 = (long long)g_s6LeadOrdered;
    int result = 0;
    g_talkSightCall = 1;
    const int called = TalkSendPod(fn, dlg, target, kTsEvSight, &result);
    g_talkSightCall = 0;
    g_talkCurEvent = -1;   /* a fault inside would have skipped detour_sendEvent's restore */
    ++g_tsTries; ++g_tsRunTries;
    if (!called) { ++g_tsFaulted; TsEnd("sendEvent FAULTED"); return; }
    if (!result) return;
    ++g_tsStarted; ++g_tsRunStarted;
    const void* line = SayReadPtr(dlg, kDlgCurLine);
    int ty = -1, ft = 0, g = 0, w = 0, nc = 0; void* kids = 0;
    TsLinePod(line, &ty, &ft, &g, &w, &nc, &kids);
    const void* root = line;
    for (int i = 0; i < 16 && root != 0; ++i)
    {
        const void* p = SayReadPtr(root, kTsLineParent);
        if (p == 0 || SayPlausiblePtr(p) == 0) break;
        root = p;
    }
    if (w) { ++g_tsWalkOver; ++g_tsRunWalk; }
    g_tsLastLine = TkLineSid(line) + " '" + TsName(line) + "' dialogue='" + TsName(root) + "' walkOver=" + (w ? "1" : "0");
    Ogre::Vector3 np, tp;
    float d = -1.0f;
    if (SafeReadPosition(npc, &np) && SafeReadPosition(target, &tp))
        d = sqrtf((np.x - tp.x) * (np.x - tp.x) + (np.y - tp.y) * (np.y - tp.y) + (np.z - tp.z) * (np.z - tp.z));
    char b[360];
    std::sprintf(b, "[TALKSIGHT] STARTED try=%lld after %.1f s npc=%u -> target=%u dist=%.1f forType=%d leadSeen+=%lld leadOrdered+=%lld line=",
                 g_tsRunTries, (double)(DWORD)(::GetTickCount() - g_tsStartMs) / 1000.0, g_tsNpcUid, g_tsTargetUid, d, ft,
                 (long long)g_s6LeadSeen - ls0, (long long)g_s6LeadOrdered - lo0);
    DebugLog(std::string(b) + g_tsLastLine);
    if (w) TkArrWatchArm(npc, target);   /* P26s6 arrival probe: follow the leader until the arrival or the watch time */
    if (w || !g_tsUntilWalk) TsEnd(w ? "a walk-over line started" : "a conversation started");
}

// MAIN THREAD (the command channel). Read-only.
std::string TalkCarriersCommand(float x, float z, float radius)
{
    ++g_tsCarrierRuns;
    if (coop::GameWorldPtr() == 0 || EngineWritesBlocked()) { DebugLog("[TALKSIGHT] talkcarriers: no world"); return "error talkcarriers: no world"; }
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return "error talkcarriers: the character update list has an implausible size";
    int nearN = 0, carriers = 0, dialogues = 0, logged = 0;
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        ::Character* ch = *it; Ogre::Vector3 q;
        if (!TsCandidate(ch) || !SafeReadPosition(ch, &q)) continue;
        const float dx = q.x - x, dz = q.z - z, d = sqrtf(dx * dx + dz * dz);
        if (d > radius) continue;
        ++nearN;
        TsDlgInfo dl[kTsDlgCap];
        const int n = TsWalkOvers(ch, "", dl, kTsDlgCap);
        if (n == 0) continue;
        ++carriers; dialogues += n;
        const unsigned int u = FindSpawnedUid(ch);
        int fl = -1;
        TsFloorPod(ch, &fl);
        char nn[48], b[200];
        TalkName(ch, nn);
        ::Character* const cl = TkArrLeaderOf(ch);   /* P26s6 arrival probe, decision 236 fixture */
        std::sprintf(b, "[TALKSIGHT] carrier uid=%u %s '%s' at %.0f,%.0f dist=%.0f floor=%d squadLeader=%d", u, TsOwnerName(TkS6Owner(ch)), nn,
                     q.x, q.z, d, fl, cl == 0 ? -1 : (cl == ch ? 1 : 0));
        for (int i = 0; i < n && logged < kTsCarrierLogCap; ++i, ++logged) DebugLog(std::string(b) + TsDlgString(dl[i]));
    }
    char s[240];
    std::sprintf(s, "[TALKSIGHT] talkcarriers x=%.0f z=%.0f r=%.0f: nearNpcs=%d carriers=%d walkOverDialogues=%d logged=%d host=%d",
                 x, z, radius, nearN, carriers, dialogues, logged, net::SessionIsHost() ? 1 : 0);
    DebugLog(std::string(s));
    return "ok talkcarriers";
}

// MAIN THREAD (the command channel). Read-only. TEST-ONLY: which NPCs near (x,z) offer dialogue action `act` through event `ev` -
// e.g. the bounty office's people with PAY_BOUNTY (10) for a carried hand-in. The walk-over scan's caps (kTsScanNodeCap and
// kTsScanDepthCap per conversation, kTsDlgCap per NPC, kTsCarrierLogCap lines).
std::string TalkCarriersActCommand(float x, float z, float radius, int ev, int act)
{
    ++g_tsCarrierRuns;
    if (coop::GameWorldPtr() == 0 || EngineWritesBlocked()) { DebugLog("[TALKSIGHT] talkcarriers: no world"); return "error talkcarriers: no world"; }
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return "error talkcarriers: the character update list has an implausible size";
    int nearN = 0, carriers = 0, dialogues = 0, logged = 0;
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        ::Character* ch = *it; Ogre::Vector3 q;
        if (!TsCandidate(ch) || !SafeReadPosition(ch, &q)) continue;
        const float dx = q.x - x, dz = q.z - z, d = sqrtf(dx * dx + dz * dz);
        if (d > radius) continue;
        ++nearN;
        long long mapSize = 0;
        void* list = TkConvListPod(TalkDialogueOf(ch), ev, &mapSize);
        const int n = TkChoiceCountPod(list);
        int found = 0;
        char nn[48];
        TalkName(ch, nn);
        const unsigned int u = FindSpawnedUid(ch);
        for (int i = 0; i < n && found < kTsDlgCap; ++i)
        {
            void* root = TkChoiceAtPod(list, i);
            int nodes = 0;
            void* hit = TsScanAct(root, 0, act, &nodes);
            if (hit == 0) continue;
            ++found; ++dialogues;
            if (logged >= kTsCarrierLogCap) continue;
            ++logged;
            char b[240];
            std::sprintf(b, "[TALKSIGHT] carrier ev=%d act=%d uid=%u %s '%s' at %.0f,%.0f dist=%.0f nodes=%d", ev, act, u,
                         TsOwnerName(TkS6Owner(ch)), nn, q.x, q.z, d, nodes);
            DebugLog(std::string(b) + " dialogue='" + TsName(root) + "' sid=" + TkLineSid(root) + " line=" + TkLineSid(hit));
        }
        if (found) ++carriers;
    }
    char s[260];
    std::sprintf(s, "[TALKSIGHT] talkcarriers x=%.0f z=%.0f r=%.0f ev=%d act=%d: nearNpcs=%d carriers=%d dialogues=%d logged=%d host=%d",
                 x, z, radius, ev, act, nearN, carriers, dialogues, logged, net::SessionIsHost() ? 1 : 0);
    DebugLog(std::string(s));
    return "ok talkcarriers";
}

/* this game's first own player-faction character with a readable position (talktest's reference), 0 none. */
static ::Character* TsOwnPlayer(Ogre::Vector3* pos)
{
    const int cap = MirrorCapacity();
    for (int i = 0; i < cap; ++i)
    {
        unsigned int u = 0; ::Character* ch = 0; ::Faction* f = 0;
        if (!MirrorSlot(i, &u, &ch) || u == 0 || !net::IsUidMine(u)) continue;
        if (!CrimeFactionOf(ch, &f) || f == 0 || !IsPlayerFaction(f)) continue;
        if (SafeReadPosition(ch, pos)) return ch;
    }
    return 0;
}

/* P25 T729 (TEST-ONLY name levers): the nearest candidate (TsCandidate: living, conscious, non-player, with a Dialogue) that has a
   uid and whose display name keys as nameKey (coopsay::TalkPersonKey), within maxDist (2D) of (x,z); 0 none. *count = how many
   loaded candidates carry the name at any distance. P25 T729b: own = 1 only this game's own, 0 only a copy the other game drives,
   -1 any (TkS6Owner). MAIN THREAD. */
/* T-1218: the pick of TsNearestNamed / TsNearestFaction - only exactly one candidate within maxDist, or `#<k>` the k-th nearest;
   otherwise 0 with *amb = the refusal (the count and the first five, nearest first). */
static ::Character* TsPickNearest(const leverpick::Picker<std::pair< ::Character*, float> >& pk, const std::string& what, float* dist, std::string* amb)
{
    std::pair< ::Character*, float> got((::Character*)0, -1.0f);
    if (pk.Decide(&got, what, "nearest first", amb) != leverpick::kOne) return 0;
    *dist = got.second;
    return got.first;
}
static ::Character* TsNearestNamed(const std::string& nameKeyIn, float x, float z, float maxDist, int own, float* dist, int* count, std::string* amb)
{
    *dist = -1.0f; *count = 0; amb->clear();
    std::string nameKey; int selK = 0;
    if (leverpick::SplitSelector(nameKeyIn, &nameKey, &selK) < 0) { *amb = leverpick::BadSelector(nameKeyIn); return 0; }
    if (coop::GameWorldPtr() == 0 || nameKey.empty()) return 0;
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return 0;
    leverpick::Picker<std::pair< ::Character*, float> > pk(selK);
    char nn[48];
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        ::Character* ch = *it; Ogre::Vector3 q;
        if (!TsCandidate(ch) || FindSpawnedUid(ch) == 0 || (own >= 0 && TkS6Owner(ch) != own)) continue;   /* P25 T729b: own */
        TalkName(ch, nn);
        if (coopsay::TalkPersonKey(nn) != nameKey || !SafeReadPosition(ch, &q)) continue;
        ++*count;
        const float dx = q.x - x, dz = q.z - z, d = sqrtf(dx * dx + dz * dz);
        if (d >= maxDist) continue;
        char lb[96];
        std::sprintf(lb, "'%.40s' uid=%u %.0fu", nn, FindSpawnedUid(ch), d);
        pk.Add(std::make_pair(ch, d), 0, d, lb);
    }
    return TsPickNearest(pk, "living, conscious non-player characters named '" + nameKey + "'", dist, amb);
}

/* TEST-ONLY (talktest nearestfaction): as TsNearestNamed, matched on the candidate's faction name (its TalkPersonKey) instead of its
   own name - bar recruits carry random names. MAIN THREAD. */
static ::Character* TsNearestFaction(const std::string& facKeyIn, float x, float z, float maxDist, int own, float* dist, int* count, std::string* amb)
{
    *dist = -1.0f; *count = 0; amb->clear();
    std::string facKey; int selK = 0;
    if (leverpick::SplitSelector(facKeyIn, &facKey, &selK) < 0) { *amb = leverpick::BadSelector(facKeyIn); return 0; }
    if (coop::GameWorldPtr() == 0 || facKey.empty()) return 0;
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return 0;
    leverpick::Picker<std::pair< ::Character*, float> > pk(selK);
    char nn[48];
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        ::Character* ch = *it; Ogre::Vector3 q; ::Faction* f = 0;
        if (!TsCandidate(ch) || FindSpawnedUid(ch) == 0 || (own >= 0 && TkS6Owner(ch) != own)) continue;
        if (!CrimeFactionOf(ch, &f) || f == 0 || SayPlausiblePtr(f) == 0) continue;
        if (coopsay::TalkPersonKey(f->getName()) != facKey || !SafeReadPosition(ch, &q)) continue;
        ++*count;
        const float dx = q.x - x, dz = q.z - z, d = sqrtf(dx * dx + dz * dz);
        if (d >= maxDist) continue;
        TalkName(ch, nn);
        char lb[96];
        std::sprintf(lb, "'%.40s' uid=%u %.0fu", nn, FindSpawnedUid(ch), d);
        pk.Add(std::make_pair(ch, d), 0, d, lb);
    }
    return TsPickNearest(pk, "living, conscious non-player characters of the faction '" + facKey + "'", dist, amb);
}

/* T-1398 (T2502: `kill name:` found no character renamed by renametest): a TEST-ONLY name pick matches the shown name (shownName) OR the
   character's current name (RootObjectBase +0x18 - the field renametest and the name sync set, NameOf), so a renamed character is
   found by its new name. MAIN THREAD. */
static bool LeverNameKeyMatches(::Character* ch, const char* shown, const std::string& nameKey)
{
    if (coopsay::TalkPersonKey(shown) == nameKey) return true;
    std::string cur;
    return NameOf(ch, &cur) && coopsay::TalkPersonKey(cur) == nameKey;
}
/* The carried hand-in fixture's TEST-ONLY name pick (crimetest bountyset, koself name, capturetest carry name) - see speech.h.
   MAIN THREAD. */
::Character* LeverNearestNamed(const std::string& nameKeyIn, int pick, ::Character* from, float maxDist, unsigned int* uid, float* dist,
                               std::string* name, std::string* why)
{
    *uid = 0; *dist = -1.0f; name->clear(); why->clear();
    if (coop::GameWorldPtr() == 0 || EngineWritesBlocked()) { *why = "no world"; return 0; }
    std::string nameKey; int selK = 0;   /* T-1218: `<name>#<k>` = the k-th nearest */
    if (leverpick::SplitSelector(nameKeyIn, &nameKey, &selK) < 0) { *why = leverpick::BadSelector(nameKeyIn); return 0; }
    if (nameKey.empty()) { *why = "an empty name"; return 0; }
    Ogre::Vector3 o;
    if (from != 0) { if (!SafeReadPosition(from, &o)) { *why = "the reference character's position does not read"; return 0; } }
    else if (TsOwnPlayer(&o) == 0) { *why = "this game has no own player character with a readable position"; return 0; }
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) { *why = "the character update list has an implausible size"; return 0; }
    ::Character* best = 0; float bd = maxDist; int named = 0, namedOff = 0;   /* T-1262: namedOff = dead ones met only in the uid table */
    std::vector< ::Character*> onList;   /* T-1262: the dead pick's matches met so far (no double count) */
    leverpick::Picker<std::pair< ::Character*, float> > pk(selK);   /* T-1218: every match within maxDist, nearest first */
    char nn[48];
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        ::Character* ch = *it; Ogre::Vector3 q;
        if (ch == 0 || ch == from || SayPlausiblePtr(ch) == 0) continue;
        TalkName(ch, nn);
        if (!LeverNameKeyMatches(ch, nn, nameKey)) continue;   /* T-1398: the shown or the current name */
        if (pick == kLeverPickOwnLiving || pick == kLeverPickOwnStanding)
        {
            const unsigned int u = FindSpawnedUid(ch);
            ::Faction* f = 0;
            if (u == 0 || !net::IsUidMine(u) || CrimeIsDead(ch) != 0) continue;
            if (!CrimeFactionOf(ch, &f) || f == 0 || IsPlayerFaction(f) || IsPeerFaction(f)) continue;
            if (pick == kLeverPickOwnStanding && IsDownedCharacter(ch)) continue;   /* T-1422: not one already down */
        }
        else if (pick == kLeverPickDowned)
        {
            if (CrimeIsDead(ch) != 0 || !IsDownedCharacter(ch)) continue;
        }
        else if (pick == kLeverPickDead)
        {
            if (CrimeIsDead(ch) == 0) continue;
        }
        if (!SafeReadPosition(ch, &q)) continue;
        ++named;
        if (pick == kLeverPickDead) onList.push_back(ch);
        const float dx = q.x - o.x, dz = q.z - o.z, d = sqrtf(dx * dx + dz * dz);
        if (d >= maxDist) continue;
        char lb[96];
        std::sprintf(lb, "'%.40s' uid=%u %.0fu", nn, FindSpawnedUid(ch), d);
        pk.Add(std::make_pair(ch, d), 0, d, lb);
    }
    if (pick == kLeverPickDead)
    {   /* T-1262 (runs T2114 / T2119): a dead character leaves the engine's character-update list, so the dead pick also walks
           the mod's uid table (FindSpawned: still live to the engine), under the same name / dead / distance / #k rules; one
           already met on the list is not counted twice */
        std::vector<unsigned int> uids;
        SpawnedUidList(&uids);
        for (size_t i = 0; i < uids.size(); ++i)
        {
            ::Character* ch = FindSpawned(uids[i]); Ogre::Vector3 q;
            if (ch == 0 || ch == from || SayPlausiblePtr(ch) == 0) continue;
            if (std::find(onList.begin(), onList.end(), ch) != onList.end()) continue;
            TalkName(ch, nn);
            if (!LeverNameKeyMatches(ch, nn, nameKey) || CrimeIsDead(ch) == 0 || !SafeReadPosition(ch, &q)) continue;   /* T-1398 */
            onList.push_back(ch);
            ++namedOff;
            const float dx = q.x - o.x, dz = q.z - o.z, d = sqrtf(dx * dx + dz * dz);
            if (d >= maxDist) continue;
            char lb[96];
            std::sprintf(lb, "'%.40s' uid=%u %.0fu", nn, uids[i], d);
            pk.Add(std::make_pair(ch, d), 0, d, lb);
        }
    }
    char dt[40];
    if (maxDist > 1.0e9f) std::strcpy(dt, "anywhere");
    else std::sprintf(dt, "within %.0f units", maxDist);
    {   /* T-1218: exactly one match within maxDist, or #k; several -> refused naming the count and the five nearest */
        std::pair< ::Character*, float> got((::Character*)0, -1.0f);
        const int v = pk.Decide(&got, std::string(pick == kLeverPickOwnLiving ? "own living non-player" : pick == kLeverPickOwnStanding ? "own standing non-player" : (pick == kLeverPickDowned ? "down (knocked-out)"
                                      : (pick == kLeverPickDead ? "dead" : "loaded"))) + " characters named '" + nameKey + "' " + dt,
                                "nearest first", why);
        if (v != leverpick::kOne && v != leverpick::kNone) return 0;
        if (v == leverpick::kOne) { best = got.first; bd = got.second; }
    }
    if (best == 0)
    {
        char b[260];
        std::sprintf(b, "no %s character named '%.60s' %s",
                     pick == kLeverPickOwnLiving ? "own living non-player" : pick == kLeverPickOwnStanding ? "own standing non-player" : (pick == kLeverPickDowned ? "down (knocked-out)"
                     : (pick == kLeverPickDead ? "dead" : "loaded")),
                     nameKey.c_str(), dt);
        *why = std::string(b) + leverpick::NoneCountTail(named, namedOff, pick == kLeverPickDead);   /* T-1262: both lists counted */
        return 0;
    }
    *uid = FindSpawnedUid(best);
    *dist = bd;
    TalkName(best, nn);
    *name = nn;
    return best;
}

/* T-1199 fold 2 TEST-ONLY (dooruse npc) - see speech.h. MAIN THREAD. */
::Character* LeverNearestOwnNpc(float x, float z, float maxDist, unsigned int* uid, float* dist, std::string* name, int* count)
{
    *uid = 0; *dist = -1.0f; name->clear(); *count = 0;
    if (coop::GameWorldPtr() == 0 || EngineWritesBlocked()) return 0;
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return 0;
    ::Character* best = 0; float bd = maxDist;
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        ::Character* ch = *it; Ogre::Vector3 q; ::Faction* f = 0;
        if (ch == 0 || SayPlausiblePtr(ch) == 0) continue;
        const unsigned int u = FindSpawnedUid(ch);
        if (u == 0 || !net::IsUidMine(u)) continue;   /* this game drives it: never another game's copy */
        if (!CrimeFactionOf(ch, &f) || f == 0 || IsPlayerFaction(f) || IsPeerFaction(f)) continue;
        if (CrimeIsDead(ch) != 0 || TkKnockedOutOrDeadPod(ch) != 0 || !SafeReadPosition(ch, &q)) continue;
        ++*count;
        const float dx = q.x - x, dz = q.z - z, d = sqrtf(dx * dx + dz * dz);
        if (d < bd) { bd = d; best = ch; }
    }
    if (best == 0) return 0;
    char nn[48];
    *uid = FindSpawnedUid(best);
    *dist = bd;
    TalkName(best, nn);
    *name = nn;
    return best;
}

/* T-578 (F2147 / F2149) TEST-ONLY, read-only `tasks near <x> <z> [<r>]` - see speech.h. MAIN THREAD. */
std::string TasksNearCommand(const std::string& rest)
{
    float x = 0.0f, z = 0.0f, r = 0.0f;
    std::string why;
    if (!leverpick::TasksNearParse(rest, &x, &z, &r, &why)) { DebugLog("[LIFE] tasks near refused: " + why); return "error tasks near: " + why; }
    if (coop::GameWorldPtr() == 0 || EngineWritesBlocked()) { DebugLog("[LIFE] tasks near refused: no world"); return "error tasks near: no world"; }
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) { DebugLog("[LIFE] tasks near refused: the loaded-character list is implausible"); return "error tasks near: the character list is implausible"; }
    std::vector<std::pair<float, ::Character*> > inR;
    int loaded = 0, noPos = 0;
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        ::Character* ch = *it; Ogre::Vector3 q;
        if (ch == 0 || SayPlausiblePtr(ch) == 0) continue;
        ++loaded;
        if (!SafeReadPosition(ch, &q)) { ++noPos; continue; }
        const float dx = q.x - x, dz = q.z - z, d = sqrtf(dx * dx + dz * dz);
        if (d <= r) inR.push_back(std::make_pair(d, ch));
    }
    std::sort(inR.begin(), inR.end());
    int own = 0, copies = 0, noUid = 0, printed = 0;
    for (size_t i = 0; i < inR.size(); ++i)
    {
        ::Character* ch = inR[i].second;
        const unsigned int u = FindSpawnedUid(ch);
        const int mine = (u == 0 || net::IsUidMine(u)) ? 1 : 0;   /* no uid = this game's own, not replicated */
        if (u == 0) ++noUid; else if (mine != 0) ++own; else ++copies;
        if (printed >= leverpick::kTasksNearPrintMax) continue;
        ++printed;
        Ogre::Vector3 q;
        SafeReadPosition(ch, &q);
        char l[300];
        _snprintf_s(l, sizeof(l), _TRUNCATE, "[LIFE] tasks near #%d uid=%u mine=%d dist=%.2f pos=%.1f,%.1f,%.1f%s", printed, u, mine,
                    inR[i].first, q.x, q.y, q.z, u == 0 ? " (no uid on this game: not replicated, no tasks reading)" : "");
        DebugLog(std::string(l));
        if (u != 0) ReportTask(u);
    }
    char t[300];
    _snprintf_s(t, sizeof(t), _TRUNCATE, "[LIFE] tasks near tally centre=%.1f,%.1f r=%.1f loaded=%d noPos=%d inRange=%d printed=%d own=%d copies=%d noUid=%d",
                x, z, r, loaded, noPos, (int)inR.size(), printed, own, copies, noUid);
    DebugLog(std::string(t));
    _snprintf_s(t, sizeof(t), _TRUNCATE, "ok tasks near %.1f %.1f r=%.1f inRange=%d printed=%d", x, z, r, (int)inR.size(), printed);
    return std::string(t);
}

// MAIN THREAD (the command channel through TalkNearPoint, and TalkWaitTick's re-checks). Counts no refusal (the callers do);
// g_tsNotLoaded = 1 when it failed only because the character is not loaded yet.
static bool TsNearCheck(const std::string& arg, float* x, float* z, std::string* why)
{
    unsigned int uid = 0; std::string key, nameKey; int units = 0, maxdy = -1;
    const int byName = coopsay::TalkTeleportNearNameParse(arg, &nameKey, &units, &maxdy);   /* P25 T729: near name <npc name> */
    if (!byName && !coopsay::TalkTeleportNearParseDy(arg, &uid, &key, &units, &maxdy)) { *why = "usage playerteleport near <uid | nearest <dialogueName> | name <npc name, '_' = a space>> <units 1..2000> [maxdy <1..500>]"; return false; }
    if (coop::GameWorldPtr() == 0 || EngineWritesBlocked()) { *why = "no world"; return false; }
    Ogre::Vector3 pp;
    ::Character* me = TsOwnPlayer(&pp);
    if (me == 0) { *why = "this game has no own player character with a readable position"; return false; }
    ::Character* ch = 0; float nd = -1.0f;
    char nb[200];
    if (uid != 0)
    {
        ch = FindSpawned(uid);
        if (ch == 0 || SayPlausiblePtr(ch) == 0) { std::sprintf(nb, "uid %u is not here", uid); *why = nb; g_tsNotLoaded = 1; return false; }
    }
    else if (byName)
    {
        /* P25 T729: the nearest character with that name within the carrier search's radius; none -> wait (not loaded yet) */
        int named = 0;
        std::string amb;
        ch = TsNearestNamed(nameKey, pp.x, pp.z, kTalkNearMax, -1, &nd, &named, &amb);
        if (ch == 0 && !amb.empty()) { *why = amb; return false; }   /* T-1218: several within 3000 units, or #k past them - refused, not waited for */
        if (ch == 0)
        {
            std::sprintf(nb, " (%d loaded with that name farther away)", named);
            *why = "no living, conscious non-player character named '" + nameKey + "' within 3000 units of this game's player" + nb;
            g_tsNotLoaded = 1;
            return false;
        }
        uid = FindSpawnedUid(ch);
    }
    else
    {
        std::string amb;
        ch = TsNearestCarrier(key, pp.x, pp.z, &nd, &amb);
        if (ch == 0 && !amb.empty()) { *why = amb; return false; }   /* T-1218: several, or #k past them - refused, not waited for */
        if (ch == 0) { *why = "no living non-player character within 3000 units of this game's player carries a walk-over dialogue keyed '" + key + "'"; g_tsNotLoaded = 1; return false; }
        uid = FindSpawnedUid(ch);
    }
    Ogre::Vector3 cp;
    int cf = -1, pf = -1;
    if (!SafeReadPosition(ch, &cp) || !TsFloorPod(ch, &cf)) { *why = "the character's position or floor is unreadable"; return false; }
    TsFloorPod(me, &pf);
    if (cf != 0) { std::sprintf(nb, "the character (uid %u) is indoors (floor %d): only an outdoor character is a teleport anchor", uid, cf); *why = nb; return false; }
    float ux = pp.x - cp.x, uz = pp.z - cp.z;
    const float len = sqrtf(ux * ux + uz * uz);
    if (len < 0.01f) { ux = 1.0f; uz = 0.0f; } else { ux /= len; uz /= len; }
    *x = cp.x + ux * (float)units;
    *z = cp.z + uz * (float)units;
    char nn[48], b[400], db[260];
    TalkName(ch, nn);
    std::sprintf(db, " anchorFeetY=%.1f", cp.y);
    if (maxdy > 0)
    {
        /* P26lvl maxdy: the walk-over arrives only when the height gap is < 10 (or < 35 on the same floor; isWithinChoppingRange
           0x59BC40) - T718 stood 44-55 units off. The destination's terrain must be within maxdy of the anchor's feet (cp.y):
           point 0 = the straight line toward the player, then 1..15 around the circle of radius units, 22.5 degrees apart. */
        const int kDirs = 16;
        const float a0 = atan2f(uz, ux);
        int pick = -1, noTerrain = 0, failed = 0;
        float pickY = 0.0f, bestGap = -1.0f;
        for (int i = 0; i < kDirs && pick < 0; ++i)
        {
            const float a = a0 + 6.2831853f * (float)i / (float)kDirs;
            const float px = (i == 0) ? *x : cp.x + cosf(a) * (float)units;
            const float pz = (i == 0) ? *z : cp.z + sinf(a) * (float)units;
            float th = 0.0f;
            const int r = GroundTerrainHeightAt(px, pz, &th);
            if (r == 0) { ++noTerrain; continue; }
            if (r < 0) { ++failed; continue; }
            const float gap = fabsf(th - cp.y);
            if (bestGap < 0.0f || gap < bestGap) bestGap = gap;
            if (gap <= (float)maxdy) { pick = i; pickY = th; *x = px; *z = pz; }
        }
        if (pick < 0)
        {
            std::sprintf(b, "no point at %d units within %d height of uid %u '%s' (feet y=%.1f at %.0f,%.0f): %d points tried, smallest gap %.1f, no terrain %d, read failed %d",
                         units, maxdy, uid, nn, cp.y, cp.x, cp.z, kDirs, bestGap, noTerrain, failed);
            *why = b;
            return false;
        }
        std::sprintf(db, " maxdy=%d point=%d/16 (0 = the straight line) terrainY=%.1f anchorFeetY=%.1f gap=%.1f", maxdy, pick, pickY, cp.y, fabsf(pickY - cp.y));
    }
    ++g_tsNearOk;
    std::sprintf(b, "[TALKSIGHT] playerteleport near: to %.0f,%.0f = %d units from uid=%u %s '%s' at %.0f,%.0f (floor %d, %s) on the line toward the player at %.0f,%.0f (floor %d)",
                 *x, *z, units, uid, TsOwnerName(TkS6Owner(ch)), nn, cp.x, cp.z, cf, byName ? "nearest named" : (key.empty() ? "by uid" : "nearest carrier"), pp.x, pp.z, pf);   /* P25 T729 */
    DebugLog(std::string(b) + (key.empty() ? std::string() : " key=" + key) + (byName ? " name='" + nameKey + "'" : std::string()) + db);   /* P25 T729 */   /* P26lvl: the chosen point's height and the anchor's feet */
    return true;
}

/* MAIN THREAD (the command channel). T718: 1 = the point is in *x, *z; 0 = refused (*why, counted); 2 = the character is not
   loaded yet - a wait is armed (logged WAITING) and TalkWaitTick finishes it. A new call replaces a pending wait (logged). */
int TalkNearPoint(const std::string& arg, float* x, float* z, std::string* why)
{
    if (g_twNear.on)
    {
        g_twNear.on = 0;
        DebugLog("[TALKSIGHT] playerteleport near: the pending wait for '" + g_twNear.arg + "' is REPLACED by a new playerteleport near");
    }
    g_tsNotLoaded = 0;
    if (TsNearCheck(arg, x, z, why)) return 1;
    if (!g_tsNotLoaded) { ++g_tsNearRefused; return 0; }
    const DWORD now = ::GetTickCount();
    g_twNear.on = 1; g_twNear.arg = arg; g_twNear.startMs = now; g_twNear.waitMs = kTwNearMs; g_twNear.lastTryMs = now;
    ++g_twNearArmed;
    DebugLog("[TALKSIGHT] playerteleport near WAITING: " + *why + " - re-checking every 500 ms for up to 60 s");
    return 2;
}

/* talktest nearestname|nearestfaction: 1 = the last word is `walk` (*rest = the argument without it), else 0 (*rest = arg). The
   word before it is a number or copy / mine, so a name never ends in it. */
static int g_tsPickWalk = 0;   /* MAIN THREAD: the walk word of the last TsNameCheck */
static int TsStripWalk(const std::string& arg, std::string* rest)
{
    size_t e = arg.find_last_not_of(" \t\r\n");
    *rest = arg;
    if (e == std::string::npos || e < 4) return 0;
    const size_t s = e - 3;
    if (arg.compare(s, 4, "walk") != 0 || (arg[s - 1] != ' ' && arg[s - 1] != '\t')) return 0;
    *rest = arg.substr(0, s);
    return 1;
}

/* The lever's verb as the command named it: nearestfaction, else nearestname. */
static const char* TsVerb(const std::string& arg)
{
    const size_t at = arg.find_first_not_of(" \t");
    return (at != std::string::npos && arg.compare(at, 14, "nearestfaction") == 0) ? "nearestfaction" : "nearestname";
}

/* P25 T729 (TEST-ONLY): `talktest nearestname <npc name> <targetUid> [event]` - the check. 1 = picked: *armArg = "<uid> <target>
   <event>" for TalkTestArm and the pick (uid, owner, where, how far from the target) is logged; 0 = refused (*why); g_tsNotLoaded
   = 1 when no such character is loaded yet. No distance limit (talktest by uid has none). MAIN THREAD (the command channel). */
static int TsNameCheck(const std::string& argIn, std::string* armArg, std::string* why)
{
    std::string arg;
    const int walk = TsStripWalk(argIn, &arg);
    g_tsPickWalk = walk;
    std::string nameKey; unsigned int tu = 0; int ev = 1, own = -1;
    const bool byFac = coopsay::TalkTestFactionParse(arg, &nameKey, &tu, &ev, &own) != 0;   /* nearestfaction: the same pick by faction name */
    if (!byFac && !coopsay::TalkTestNameParse(arg, &nameKey, &tu, &ev, &own))   /* P25 T729b: [copy | mine] */
    { *why = "usage talktest nearestname|nearestfaction <npc name | faction name: the words up to the first number, '_' = a space> <targetUid> [event 0..255, default 1] [copy | mine] [walk]"; return 0; }
    if (walk && ev != 1) { *why = "walk: the engine's own Talk order sends event 1 only - give no event or 1"; return 0; }
    if (walk && !net::IsUidMine(tu)) { *why = "walk: the target is the one who walks, so it must be this game's own character"; return 0; }
    if (coop::GameWorldPtr() == 0 || EngineWritesBlocked()) { *why = "no world"; return 0; }
    char b[400];
    ::Character* tc = FindSpawned(tu);
    Ogre::Vector3 tp;
    if (tc == 0 || SayPlausiblePtr(tc) == 0 || !SafeReadPosition(tc, &tp))
    { std::sprintf(b, "the target uid %u is not here (or its position is unreadable)", tu); *why = b; return 0; }
    float d = -1.0f; int named = 0;
    std::string amb;
    ::Character* ch = byFac ? TsNearestFaction(nameKey, tp.x, tp.z, 1.0e30f, own, &d, &named, &amb)
                            : TsNearestNamed(nameKey, tp.x, tp.z, 1.0e30f, own, &d, &named, &amb);
    if (ch == 0 && !amb.empty()) { *why = amb; return 0; }   /* T-1218: several loaded, or #k past them - refused, not waited for */
    if (ch == 0)
    {
        *why = std::string("no living, conscious non-player character ") + (byFac ? "of the faction '" : "named '") + nameKey + "'" + (own == 0 ? " that is a copy the other game drives" : (own == 1 ? " that is this game's own" : "")) + " is loaded";   /* P25 T729b */
        g_tsNotLoaded = 1;
        return 0;
    }
    const unsigned int uid = FindSpawnedUid(ch);
    Ogre::Vector3 cp;
    cp.x = 0; cp.y = 0; cp.z = 0;
    SafeReadPosition(ch, &cp);
    char nn[48];
    TalkName(ch, nn);
    std::sprintf(b, "[TALK] talktest %s: picked uid=%u %s '%s' at %.0f,%.0f = %.0f units from target uid=%u at %.0f,%.0f (%d loaded with that %s) ev=0x%X",
                 byFac ? "nearestfaction" : "nearestname", uid, TsOwnerName(TkS6Owner(ch)), nn, cp.x, cp.z, d, tu, tp.x, tp.z, named,
                 byFac ? "faction" : "name", (unsigned int)ev);
    DebugLog(std::string(b) + (byFac ? " faction='" : " name='") + nameKey + "'" + (own == 0 ? " only=copy" : (own == 1 ? " only=mine" : ""))
             + (walk ? " walk" : ""));   /* P25 T729b */
    std::sprintf(b, "%u %u %d", uid, tu, ev);
    *armArg = b;
    return 1;
}

/* MAIN THREAD. Arms the picked request (TalkTestArm); with the walk word of the pick, the request gives the engine's Talk order
   instead of the direct sendEvent (logged ARMED). */
static std::string TsArmPicked(const std::string& armArg)
{
    const int walk = g_tsPickWalk;
    const std::string r = TalkTestArm(armArg);
    if (walk && g_talkTestPending != 0)
    {
        g_talkTestWalk = 1;
        DebugLog("[TALK] talktest walk ARMED: at the next safe point the target (this game's own character) is given the engine's own Talk order"
                 " on the NPC (issueOrder PLAYER_TALK_TO 12) instead of a direct sendEvent");
        return r + " (walk)";
    }
    return r;
}

/* P25 T729: MAIN THREAD (the command channel). Picks the NPC and arms `talktest <uid> <target> <event>` (TalkTestArm, its own ARMED
   line); when no such NPC is loaded yet it WAITS (re-checked every 500 ms by TalkWaitTick, up to 60 s), then refuses in words. A
   new call replaces a pending wait (logged). */
std::string TalkTestNameArm(const std::string& arg)
{
    const std::string verb = TsVerb(arg);
    if (g_twName.on)
    {
        g_twName.on = 0;
        DebugLog("[TALK] talktest " + std::string(TsVerb(g_twName.arg)) + ": the pending wait for '" + g_twName.arg + "' is REPLACED by a new talktest " + verb);
    }
    g_tsNotLoaded = 0;
    std::string armArg, why;
    if (TsNameCheck(arg, &armArg, &why)) return TsArmPicked(armArg);
    if (!g_tsNotLoaded)
    {
        DebugLog("[TALK] talktest " + verb + " REFUSED: " + why);
        return "error talktest " + verb + ": " + why;
    }
    const DWORD now = ::GetTickCount();
    g_twName.on = 1; g_twName.arg = arg; g_twName.startMs = now; g_twName.waitMs = kTwNearMs; g_twName.lastTryMs = now;
    DebugLog("[TALK] talktest " + verb + " WAITING: " + why + " - re-checking every 500 ms for up to 60 s");
    return "ok talktest " + verb + ": waiting up to 60 s for the NPC to load";
}

/* T-858 TEST-ONLY: `talktest nearestcarrier <act> <targetUid> [event] [copy | mine]` - the nearest candidate (TsCandidate, with a uid,
   the owner filter) within kTalkNearMax of the target whose event-<event> conversation list holds a line carrying dialogue action
   <act> with an NPC-side action and no hire (TsScanAct fit = 1, TalkCarrierLineFits) is picked and `talktest <uid> <target> <event>`
   armed (TalkTestArm). Logs the pick (name, uid, dialogue, line, the line's actions) or "none in range". No wait. MAIN THREAD. */
std::string TalkTestCarrierArm(const std::string& arg)
{
    int act = -1, ev = 1, own = -1; unsigned int tu = 0;
    if (!coopsay::TalkTestCarrierParse(arg, &act, &tu, &ev, &own))
        return "error talktest nearestcarrier: usage talktest nearestcarrier <act 0..255> <targetUid> [event 0..255, default 1] [copy | mine]";
    if (coop::GameWorldPtr() == 0 || EngineWritesBlocked()) { DebugLog("[TALK] talktest nearestcarrier REFUSED: no world"); return "error talktest nearestcarrier: no world"; }
    ::Character* tc = FindSpawned(tu);
    Ogre::Vector3 tp;
    if (tc == 0 || SayPlausiblePtr(tc) == 0 || !SafeReadPosition(tc, &tp))
    {
        DebugLog("[TALK] talktest nearestcarrier REFUSED: the target uid " + TkU(tu) + " is not here (or its position is unreadable)");
        return "error talktest nearestcarrier: the target is not here";
    }
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return "error talktest nearestcarrier: the character update list has an implausible size";
    ::Character* best = 0; void* bestRoot = 0; void* bestHit = 0; float bd = kTalkNearMax; int carriers = 0, looked = 0;
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        ::Character* ch = *it; Ogre::Vector3 q;
        if (ch == tc || !TsCandidate(ch) || FindSpawnedUid(ch) == 0 || (own >= 0 && TkS6Owner(ch) != own) || !SafeReadPosition(ch, &q)) continue;
        const float dx = q.x - tp.x, dz = q.z - tp.z, d = sqrtf(dx * dx + dz * dz);
        if (d >= kTalkNearMax) continue;
        ++looked;
        long long mapSize = 0;
        void* list = TkConvListPod(TalkDialogueOf(ch), ev, &mapSize);
        const int n = TkChoiceCountPod(list);
        for (int i = 0; i < n; ++i)
        {
            void* root = TkChoiceAtPod(list, i);
            int nodes = 0;
            void* hit = TsScanAct(root, 0, act, &nodes, 1);
            if (hit == 0) continue;
            ++carriers;
            if (d < bd) { bd = d; best = ch; bestRoot = root; bestHit = hit; }
            break;
        }
    }
    char b[360];
    if (best == 0)
    {
        std::sprintf(b, "[TALK] talktest nearestcarrier act=%d ev=%d: none in range - no %sliving, conscious non-player character within %.0f units of target uid=%u"
                     " holds a line with action %d, an NPC-side action and no hire (%d looked at)", act, ev, own == 1 ? "own " : (own == 0 ? "copy " : ""),
                     (double)kTalkNearMax, tu, act, looked);
        DebugLog(std::string(b));
        return "error talktest nearestcarrier: none in range";
    }
    const unsigned int uid = FindSpawnedUid(best);
    TkLineView v;
    std::string acts;
    if (TkLineViewPod(bestHit, &v) > 0)
        for (int i = 0; i < v.n; ++i) acts += (i ? "," : "") + TkI(v.types[i]) + ":" + TkI(v.values[i]);
    char nn[48];
    TalkName(best, nn);
    std::sprintf(b, "[TALK] talktest nearestcarrier act=%d ev=%d: picked uid=%u %s '%s' %.0f units from target uid=%u (%d carrier(s) of %d in range)",
                 act, ev, uid, TsOwnerName(TkS6Owner(best)), nn, (double)bd, tu, carriers, looked);
    DebugLog(std::string(b) + " dialogue='" + TsName(bestRoot) + "' sid=" + TkLineSid(bestRoot) + " line=" + TkLineSid(bestHit) + " acts=[" + acts + "]"
             + (own == 0 ? " only=copy" : (own == 1 ? " only=mine" : "")));
    std::sprintf(b, "%u %u %d", uid, tu, ev);
    g_tsPickWalk = 0;
    return TalkTestArm(std::string(b));
}

// ===========================================================================================
// T-1145 (owner decision 1559 a, 2026-11-08) TEST-ONLY: `talktest dialogue <dialogueSid> <npcUid | leader:<Faction_Name>> <targetUid>`.
// The named dialogue (e.g. 'Bounty extortion pay' 44152-Dialogue.mod) is started by the engine's own
// Dialogue::startPlayerConversation 0x683890 (who = the target, line = the dialogue's DialogLineData from DialogDataManager::getData),
// called THROUGH its hook as talkprompt does (TkLeverStart): toward the other player's character the P26 forwarding sends the PROMPT,
// toward this game's own character the window opens here. This is the call the guard's walk-over arrival makes: the 'Small bounty'
// opener (act 2 TALK_TO_LEADER) parks its 'interrupt' dialogue at Dialogue +0xC8 (67fad0:367-369), and the arrival's event 1 runs
// sendEvent 0x683F00, which with a parked line calls 0x683890 with it and clears it (683f00:117-120). Skipped, by design: the
// guard's own decision to stop (0x856030's gates, the event-0x2C line choice and the walk). The engine picks the NPC line and
// evaluates every reply's conditions itself; TtdList logs each child reply of the opened line - offered or not, its actions and its
// conditions with the answer the engine's own check gives now (detour_s6CheckCond = the mod's answer the line test gets, so a money
// condition toward the other player's character is answered from that player's purse). `talktest replies` logs it again for that
// conversation (after a press).
// ===========================================================================================
const int kTtdCondCap = 8, kTtdKidCap = (int)cooptalk::kTalkMaxReplies;

/* the line's conditions {key, compareBy, who, value} (+0x1F8 count, +0x200 array) into c[cap][4]; *n = the full count. 1 read. No
   C++ object. */
static int TtdCondsPod(const void* line, int (*c)[4], int cap, int* n)
{
    *n = 0;
    if (line == 0) return 0;
    __try
    {
        const char* L = (const char*)line;
        const unsigned int nc = *(const unsigned int*)(L + kTsLineCondN);
        if (nc > 256) return 0;
        const int* const* cs = *(const int* const* const*)(L + kTsLineConds);
        *n = (int)nc;
        for (unsigned int i = 0; i < nc && (int)i < cap; ++i)
        {
            const int* k = cs[i];
            if (k == 0) { c[i][0] = -1; c[i][1] = 0; c[i][2] = 0; c[i][3] = 0; continue; }
            c[i][0] = k[0]; c[i][1] = k[1]; c[i][2] = k[2]; c[i][3] = k[3];
        }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *n = 0; return 0; }
}

/* one condition answered as _checkLine asks it (6784a0:468-474: who 0 = the Dialogue's own character +0x150, else the conversation
   target; the conversation target last) through the hooked check (detour_s6CheckCond - what the line test gets). 1 / 0 the answer,
   -1 faulted, -2 the check is not hooked. MAIN THREAD (K2 safe point). No C++ object. */
static int TtdCondPod(void* dlg, int key, int cmp, int who, int val, void* me, void* target)
{
    if (orig_s6CheckCond == 0) return -2;
    __try { return detour_s6CheckCond(dlg, key, cmp, val, who == 0 ? me : target, target) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* MAIN THREAD (K2 safe point). The conversation on dlg: one head line (the NPC line, the replies offered in order, the target's purse
   as this game knows it for the other player's character) and one line per child reply of the current line. Read-only apart from
   the condition checks themselves. */
static void TtdList(void* dlg, ::Character* npc, ::Character* target, const char* tag)
{
    ++g_ttdLists;
    void* const cur = SayReadPtr(dlg, kDlgCurLine);
    void* const me = SayReadPtr(dlg, kDlgMe);
    std::vector<std::string> ids, texts;
    TkReadStrVec(dlg, kDlgReplyBegin, kDlgReplyEnd, &ids, (int)cooptalk::kTalkMaxReplies, (int)cooptalk::kTalkMaxId);
    TkReadStrVec(dlg, kDlgReplyTextBegin, kDlgReplyTextEnd, &texts, (int)cooptalk::kTalkMaxReplies, (int)cooptalk::kTalkMaxText);
    const unsigned int nuid = (npc != 0) ? FindSpawnedUid(npc) : 0, tuid = (target != 0) ? FindSpawnedUid(target) : 0;
    const int peer = (target != 0 && TkPeerTarget(target)) ? 1 : 0;
    int purse = -1;
    const int havePurse = (peer && tuid != 0) ? TkPurseFind(tuid, &purse) : 0;
    std::string rs;
    for (size_t k = 0; k < ids.size(); ++k)
        rs += std::string(k ? " | " : "") + TkI((long long)k) + "=" + ids[k] + ":'" + (k < texts.size() ? texts[k].substr(0, 50) : std::string()) + "'";
    DebugLog("[TALK] talktest dialogue replies (" + std::string(tag) + ") npc uid=" + TkU(nuid) + " '" + TkNameStr(npc) + "' -> target uid=" + TkU(tuid)
             + " '" + TkNameStr(target) + "' " + (peer ? "otherPlayer" : "thisGame") + " purse=" + (peer ? (havePurse ? TkI(purse) : std::string("notReported")) : std::string("engine"))
             + " line=" + (cur != 0 ? TkLineSid(cur) : std::string("none")) + " text='" + TkStr((const char*)dlg + kDlgNpcText, 120)
             + "' offered=" + TkI((long long)ids.size()) + " [" + rs + "]");
    if (cur == 0) return;
    int has = 0; void* kids = 0;
    if (!TsLineActKidsPod(cur, -1, &has, &kids)) kids = 0;
    const int nk = TkChoiceCountPod(kids);
    for (int j = 0; j < nk && j < kTtdKidCap; ++j)
    {
        void* const c = TkChoiceAtPod(kids, j);
        const std::string sid = TkLineSid(c);
        int offered = 0;
        for (size_t k = 0; k < ids.size(); ++k) if (ids[k] == sid) offered = 1;
        std::string acts;
        TkLineView v;
        if (TkLineViewPod(c, &v) > 0)
            for (int i = 0; i < v.n; ++i) acts += std::string(i ? "," : "") + TkI(v.types[i]) + ":" + TkI(v.values[i]);
        int cs[kTtdCondCap][4];
        int ncs = 0;
        std::string conds;
        if (TtdCondsPod(c, cs, kTtdCondCap, &ncs))
            for (int i = 0; i < ncs && i < kTtdCondCap; ++i)
            {
                const int ans = (cs[i][0] < 0) ? -1 : TtdCondPod(dlg, cs[i][0], cs[i][1], cs[i][2], cs[i][3], me, target);
                conds += std::string(i ? " " : "") + "key" + TkI(cs[i][0]) + "/cmp" + TkI(cs[i][1]) + "/who" + TkI(cs[i][2]) + "/val" + TkI(cs[i][3])
                       + "=" + (ans == 1 ? "yes" : (ans == 0 ? "no" : (ans == -2 ? "notHooked" : "unreadable")));
            }
        DebugLog("[TALK] talktest dialogue reply " + TkI(j) + " " + (sid.empty() ? std::string("?") : sid) + " offered=" + TkI(offered)
                 + " acts=[" + acts + "] conds=[" + conds + "]" + (ncs > kTtdCondCap ? " (+" + TkI(ncs - kTtdCondCap) + " more)" : std::string("")));
    }
    if (nk > kTtdKidCap) DebugLog("[TALK] talktest dialogue reply list cut at " + TkI(kTtdKidCap) + " of " + TkI(nk));
}

/* MAIN THREAD (K2 safe point). The nearest living, conscious squad leader (ActivePlatoon::getSquadLeader(getSquad(c)) == c, the S6-3
   rows) of the faction keyed facKey that THIS game drives, to the target (2D, within kTalkNearMax). Logs the pick with the names of
   its event-0x2C dialogues (the bounty-stop event) or *why. */
static ::Character* TtdLeaderPick(const std::string& facKey, ::Character* target, float* dist, std::string* why)
{
    *dist = -1.0f;
    Ogre::Vector3 tp;
    if (coop::GameWorldPtr() == 0 || !SafeReadPosition(target, &tp)) { *why = "no world or the target's position is unreadable"; return 0; }
    if (kS6GetPlatoonRva == 0 || kS6SquadLeaderRva == 0) { *why = "the squad-leader lookups are not in the address table"; return 0; }
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) { *why = "the character update list has an implausible size"; return 0; }
    ::Character* best = 0; float bd = kTalkNearMax; int ofFac = 0, leaders = 0;
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        ::Character* ch = *it; ::Faction* f = 0; Ogre::Vector3 q;
        if (ch == target || !TsCandidate(ch) || FindSpawnedUid(ch) == 0 || TkS6Owner(ch) != 1) continue;
        if (!CrimeFactionOf(ch, &f) || f == 0 || SayPlausiblePtr(f) == 0 || coopsay::TalkPersonKey(f->getName()) != facKey) continue;
        ++ofFac;
        if (TkArrLeaderOf(ch) != ch || !SafeReadPosition(ch, &q)) continue;
        ++leaders;
        const float dx = q.x - tp.x, dz = q.z - tp.z, d = sqrtf(dx * dx + dz * dz);
        if (d < bd) { bd = d; best = ch; }
    }
    char b[300];
    if (best == 0)
    {
        std::sprintf(b, "no squad leader of the faction '%s' this game drives within %.0f units of the target (%d of the faction, %d leaders, loaded)",
                     facKey.c_str(), (double)kTalkNearMax, ofFac, leaders);
        *why = b;
        return 0;
    }
    *dist = bd;
    long long ms = 0;
    void* const list = TkConvListPod(TalkDialogueOf(best), 0x2C, &ms);
    const int n = TkChoiceCountPod(list);
    std::string ev2c;
    for (int i = 0; i < n && i < 8; ++i) ev2c += std::string(i ? " | " : "") + TsName(TkChoiceAtPod(list, i));
    char nn[48];
    TalkName(best, nn);
    std::sprintf(b, "[TALK] talktest dialogue leader pick: uid=%u '%s' %.0f units from target uid=%u (%d of the faction '%s', %d leaders, this game's own)",
                 FindSpawnedUid(best), nn, (double)bd, FindSpawnedUid(target), ofFac, facKey.c_str(), leaders);
    DebugLog(std::string(b) + " ev0x2C dialogues=" + TkI((long long)n) + " [" + ev2c + "]");
    return best;
}

/* MAIN THREAD (K2 safe point): `talktest replies` - TtdList for the last talktest dialogue's speaker and its Dialogue now. */
static void TtdListLast()
{
    if (EngineWritesBlocked() || coop::GameWorldPtr() == 0) { DebugLog("[TALK] talktest replies skipped: no world"); return; }
    ::Character* npc = FindSpawned(g_ttdNpcUid);
    if (npc == 0 || SayPlausiblePtr(npc) == 0) { DebugLog("[TALK] talktest replies skipped: the speaker uid " + TkU(g_ttdNpcUid) + " is not here"); return; }
    ::Character* tgt = FindSpawned(g_ttdTargetUid);
    if (tgt != 0 && SayPlausiblePtr(tgt) == 0) tgt = 0;
    void* const dlg = TkDialogueOf(npc);
    if (dlg == 0) { DebugLog("[TALK] talktest replies skipped: the speaker has no Dialogue"); return; }
    TtdList(dlg, npc, tgt, "now");
}

/* MAIN THREAD (the command channel): arms the talkprompt start lever (TkLeverStart, K2 safe point) for the named dialogue. */
std::string TalkTestDialogueArm(const std::string& arg)
{
    std::string sid, fac;
    unsigned int nu = 0, tu = 0;
    if (!coopsay::TalkTestDialogueParse(arg, &sid, &nu, &fac, &tu))
        return "error talktest dialogue: usage talktest dialogue <dialogueSid> <npcUid | leader:<Faction_Name>> <targetUid>";
    g_tkLeverMode = cooptalk::kTalkLeverStart; g_tkLeverIndex = -1; g_tkLeverNpc = nu; g_tkLeverTarget = tu; g_tkLeverSid = sid;
    g_ttdOn = 1; g_ttdFac = fac;
    ::InterlockedExchange(&g_tkLeverPending, 1);
    ++g_tkLeverArmed; ++g_ttdArmed;
    DebugLog("[TALK] talktest dialogue sid=" + sid + " speaker=" + (fac.empty() ? "uid " + TkU(nu) : "the nearest squad leader of the faction '" + fac + "' this game drives")
             + " target uid=" + TkU(tu) + " ARMED - the engine's own startPlayerConversation (through its hook) at the next safe point");
    return "ok talktest dialogue armed";
}

/* MAIN THREAD (the command channel): `talktest replies` - armed for the K2 safe point (TtdListLast). */
std::string TalkTestRepliesArm()
{
    if (g_ttdNpcUid == 0) return "error talktest replies: no talktest dialogue has started a talk yet";
    ::InterlockedExchange(&g_ttdListPending, 1);
    DebugLog("[TALK] talktest replies ARMED for npc uid=" + TkU(g_ttdNpcUid) + " target uid=" + TkU(g_ttdTargetUid));
    return "ok talktest replies armed";
}

#ifdef SW_DEV_BUILD
/* TEST-ONLY (test builds) `talktest cond <npcUid> <targetUid>`: the five conditions of common/talktown.h asked as a line of the NPC to that
   character asks them - of the NPC itself (who 0) - through the hooked check and of the engine alone, in one line. A level is the value
   the "equal" compare answers yes to: -1..townkeep::kLevelMax, "no" = none of them. Works with or without an open conversation; the
   room comes from the talker block, which only an open one holds. */
static unsigned int g_ttcNpc = 0, g_ttcTarget = 0;   /* MAIN THREAD */
static int TtcAskPod(int hooked, void* dlg, int cond, int cmp, int val, void* me, void* target)   /* 1 / 0 the answer, -1 a fault, -2 no check. No C++ object. */
{
    if (orig_s6CheckCond == 0) return -2;
    __try { return (hooked ? detour_s6CheckCond(dlg, cond, cmp, val, me, target) : orig_s6CheckCond(dlg, cond, cmp, val, me, target)) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
static std::string TtcAnswers(int hooked, void* dlg, void* me, void* target)
{
    std::string o = "outside=" + TkI(TtcAskPod(hooked, dlg, cooptalk::kCondOutsidePlayerTown, 0, 1, me, target))
                  + " inside=" + TkI(TtcAskPod(hooked, dlg, cooptalk::kCondInPlayerTown, 0, 1, me, target));
    for (int c = 0; c < 2; ++c)
    {
        std::string at = "no";
        for (int v = -1; v <= townkeep::kLevelMax && at == "no"; ++v)
            if (TtcAskPod(hooked, dlg, c == 0 ? cooptalk::kCondTownLevelHere : cooptalk::kCondBestTownLevel, 0, v, me, target) == 1) at = TkI(v);
        o += (c == 0 ? " levelHere=" : " bestLevel=") + at;
    }
    return o + " recruit=" + TkI(TtcAskPod(hooked, dlg, cooptalk::kCondRecruitable, 0, 1, me, target));
}
static void TtcRun()   /* MAIN THREAD (K2 safe point) */
{
    if (EngineWritesBlocked() || coop::GameWorldPtr() == 0) { DebugLog("[TALK] talktest cond skipped: no world"); return; }
    ::Character* const npc = FindSpawned(g_ttcNpc);
    ::Character* const tgt = FindSpawned(g_ttcTarget);
    if (npc == 0 || SayPlausiblePtr(npc) == 0 || tgt == 0 || SayPlausiblePtr(tgt) == 0)
    { DebugLog("[TALK] talktest cond skipped: npc uid=" + TkU(g_ttcNpc) + " or target uid=" + TkU(g_ttcTarget) + " is not here"); return; }
    void* const dlg = TkDialogueOf(npc);
    if (dlg == 0) { DebugLog("[TALK] talktest cond skipped: npc uid=" + TkU(g_ttcNpc) + " has no Dialogue"); return; }
    void* town = 0; void* fac = 0; int kind = 0, mine = 0, room = 0; void* rf = 0;
    const int rd = TkCondTownPod(npc, 0, &town, &fac, &kind, &mine);
    const int slot = TkPeerTarget(tgt) ? PolicyOtherPlayerSlot(TkFacOfPod(tgt)) : IsPlayerFaction((::Faction*)TkFacOfPod(tgt)) ? MySlotForWire() : -1;
    const int hasRoom = TkTalkerFind(g_ttcTarget, cooptalk::kTalkerRoom, &room, &rf);
    DebugLog("[TALK] talktest cond npc uid=" + TkU(g_ttcNpc) + " target uid=" + TkU(g_ttcTarget) + " answered " + TtcAnswers(1, dlg, npc, tgt)
             + " | engine " + TtcAnswers(0, dlg, npc, tgt) + " | target slot=" + TkI(slot) + " town=" + (rd == 1 ? "yes" : rd == 0 ? "none" : "unread")
             + " kind=" + TkI(kind) + " owner=" + TkI(rd == 1 ? (mine ? MySlotForWire() : PolicyOtherPlayerSlot(fac)) : -1)
             + " room=" + (hasRoom ? TkI(room) : std::string("notReported")));
}
/* MAIN THREAD (the command channel) */
std::string TalkTestCondArm(const std::string& arg)
{
    unsigned int u[2] = { 0, 0 };
    std::string w[2];
    if (!coopsay::TalkTestCondParse(arg, u, w)) return "error talktest cond: usage talktest cond <npcUid> <targetUid>, each also made:<label>, name:<Name> or spawned:<Template>";
    for (int i = 0; i < 2; ++i)
    {
        std::string label;
        if (u[i] == 0 && LeverNameUid(w[i], &u[i], &label) != 1) { DebugLog("[TALK] talktest cond REFUSED: " + label); return "error talktest cond: " + label; }
    }
    g_ttcNpc = u[0]; g_ttcTarget = u[1];
    ::InterlockedExchange(&g_ttcPending, 1);
    return "ok talktest cond armed";
}
std::string TalkTestRoomSet(const std::string& arg)
{
    int n = -1;
    if (!coopsay::TalkTestRoomParse(arg, &n)) return "error talktest room: usage talktest room <0..10000 | off>";
    g_tkRoomForced = n;
    int living = 0, limit = 0;
    const int limitRead = OwnLivingAndLimit(&living, &limit);
    const int real = cooptalk::TalkRoomOf(limitRead, limit, living, HiresUnderWay(), -1);
    DebugLog("[TALK] talktest room: this game reports " + (n >= 0 ? "room for " + TkI(n) + " more character(s)" : std::string("its real room")) + " in its own player's talks from now on; the real room now: "
             + (real == cooptalk::kTalkerAbsent ? std::string("unread") : TkI(real)) + " (limit " + TkI(limit) + ", living " + TkI(living) + ", hires under way " + TkI(HiresUnderWay()) + ")");
    return "ok talktest room set";
}
#endif

/* T-858 TEST-ONLY: `talktest actresultdrop` - on the NPC's game, the next ACT_RESULT for a paid line is thrown away once
   (TkActResDropTake). MAIN THREAD. */
std::string TalkActResultDropArm()
{
    const int was = g_tkActResDropArmed;
    g_tkActResDropArmed = 1;
    DebugLog(std::string("[TALK] talktest actresultdrop ARMED") + (was ? " (it already was)" : "")
             + ": the next ACT_RESULT for a paid line (APPLIED, the talker's purse down) is dropped once; dropped so far " + TkI(g_tkActResDropped));
    return "ok talktest actresultdrop armed";
}

/* MAIN THREAD (the command channel). T718: the talksight check; when it fails only because the NPC is not loaded yet, a wait of
   up to the command's own seconds is armed (its talksight window starts when it finally arms, as before). */
std::string TalkSightArm(const std::string& arg)
{
    if (g_twSight.on)
    {
        g_twSight.on = 0;
        DebugLog("[TALKSIGHT] the pending talksight wait for '" + g_twSight.arg + "' is REPLACED by a new talksight");
    }
    g_tsNotLoaded = 0;
    const std::string r = TsSightCheck(arg);
    if (!g_tsNotLoaded) return r;
    unsigned int nu = 0, tu = 0; std::string key; int secs = 0, walk = 0;
    coopsay::TalkSightParse(arg, &nu, &key, &tu, &secs, &walk);   /* parsed already inside TsSightCheck */
    const DWORD now = ::GetTickCount();
    g_twSight.on = 1; g_twSight.arg = arg; g_twSight.startMs = now; g_twSight.waitMs = (DWORD)secs * 1000u; g_twSight.lastTryMs = now;
    ++g_twSightArmed;
    char b[120];
    std::sprintf(b, " - re-checking every 500 ms for up to %d s", secs);
    DebugLog("[TALKSIGHT] WAITING: " + g_tsLastWhy + b);
    std::sprintf(b, "ok talksight: waiting up to %d s for the NPC to load", secs);
    return std::string(b);
}

static void TwLogEnd(const char* head, DWORD waited, const std::string& why)
{
    char b[160];
    std::sprintf(b, "%s after %lu ms of waiting: ", head, (unsigned long)waited);
    DebugLog(std::string(b) + why);
}

/* MAIN THREAD - CommandChannelTick, the same thread and place the commands run (never the K2 safe point: no teleport or sendEvent
   from TalkTestDrain). While a wait is pending, every 500 ms: the same check, quietly. Returns 1 when the near wait's check passed:
   the point is in *x, *z and the wait in *waitedMs - the caller moves the player with PlayerTeleportAbs exactly as the command does
   and logs DONE. A talksight wait that passes is armed exactly as the command arms (its ARMED lines) plus "ARMED after". */
int TalkWaitTick(float* x, float* z, unsigned long* waitedMs)
{
    if (!g_twNear.on && !g_twSight.on && !g_twName.on) return 0;   /* P25 T729: g_twName */
    const DWORD now = ::GetTickCount();
    if (coop::GameWorldPtr() == 0 || EngineWritesBlocked())
    {
        if (g_twNear.on) { g_twNear.on = 0; TwLogEnd("[TALKSIGHT] playerteleport near: the wait ENDED", (DWORD)(now - g_twNear.startMs), "the world is gone, loading or tearing down"); }
        if (g_twSight.on) { g_twSight.on = 0; TwLogEnd("[TALKSIGHT] talksight: the wait ENDED", (DWORD)(now - g_twSight.startMs), "the world is gone, loading or tearing down"); }
        if (g_twName.on) { g_twName.on = 0; TwLogEnd(("[TALK] talktest " + std::string(TsVerb(g_twName.arg)) + ": the wait ENDED").c_str(), (DWORD)(now - g_twName.startMs), "the world is gone, loading or tearing down"); }   /* P25 T729 */
        return 0;
    }
    int rc = 0;
    if (g_twNear.on && (DWORD)(now - g_twNear.lastTryMs) >= kTwPeriodMs)
    {
        g_twNear.lastTryMs = now;
        const DWORD waited = (DWORD)(now - g_twNear.startMs);
        std::string why;
        g_tsNotLoaded = 0;
        if (TsNearCheck(g_twNear.arg, x, z, &why)) { g_twNear.on = 0; ++g_twNearDone; *waitedMs = (unsigned long)waited; rc = 1; }
        else if (!g_tsNotLoaded) { g_twNear.on = 0; ++g_tsNearRefused; TwLogEnd("[TALKSIGHT] playerteleport near REFUSED", waited, why); }
        else if (waited >= g_twNear.waitMs)
        {
            g_twNear.on = 0; ++g_twNearTimedOut; ++g_tsNearRefused;
            TwLogEnd("[TALKSIGHT] playerteleport near REFUSED", waited, why + " (the 60 s wait ran out)");
        }
    }
    if (g_twSight.on && (DWORD)(now - g_twSight.lastTryMs) >= kTwPeriodMs)
    {
        g_twSight.lastTryMs = now;
        const DWORD waited = (DWORD)(now - g_twSight.startMs);
        g_tsNotLoaded = 0;
        g_tsQuiet = 1;
        const std::string r = TsSightCheck(g_twSight.arg);
        g_tsQuiet = 0;
        if (r.compare(0, 2, "ok") == 0)
        {
            g_twSight.on = 0; ++g_twSightDone;
            char b[96];
            std::sprintf(b, "[TALKSIGHT] ARMED after %lu ms of waiting", (unsigned long)waited);
            DebugLog(std::string(b));
        }
        else if (!g_tsNotLoaded) { g_twSight.on = 0; ++g_tsRefused; TwLogEnd("[TALKSIGHT] talksight REFUSED", waited, g_tsLastWhy); }
        else if (waited >= g_twSight.waitMs)
        {
            g_twSight.on = 0; ++g_twSightTimedOut; ++g_tsRefused;
            TwLogEnd("[TALKSIGHT] talksight REFUSED", waited, g_tsLastWhy + " (the command's wait ran out)");
        }
    }
    if (g_twName.on && (DWORD)(now - g_twName.lastTryMs) >= kTwPeriodMs)   /* P25 T729: talktest nearestname's wait */
    {
        g_twName.lastTryMs = now;
        const DWORD waited = (DWORD)(now - g_twName.startMs);
        std::string armArg, why;
        g_tsNotLoaded = 0;
        if (TsNameCheck(g_twName.arg, &armArg, &why))
        {
            g_twName.on = 0;
            char b[96];
            std::sprintf(b, "[TALK] talktest %s: picked after %lu ms of waiting", TsVerb(g_twName.arg), (unsigned long)waited);
            DebugLog(std::string(b));
            TsArmPicked(armArg);
        }
        else if (!g_tsNotLoaded) { g_twName.on = 0; TwLogEnd(("[TALK] talktest " + std::string(TsVerb(g_twName.arg)) + " REFUSED").c_str(), waited, why); }
        else if (waited >= g_twName.waitMs)
        {
            g_twName.on = 0;
            TwLogEnd(("[TALK] talktest " + std::string(TsVerb(g_twName.arg)) + " REFUSED").c_str(), waited, why + " (the 60 s wait ran out)");
        }
    }
    return rc;
}

// MAIN THREAD, worker paused (combat.cpp detour_tsRagdollUpdates).
/* PROBE-START: P114 - Dialogue::sendEvent's refusal gates, read just before talktest's call (report-only).
   Offsets from build/decomp_683f00.txt (Steam 1.0.65 0x683F00; 1.0.68 0x684990, same bytes per the P25 refusal read).
   Every read guarded; POD only (C2712). The only engine calls are the two pure hand lookups sendEvent itself makes:
   hand::getCharacter 0x7974F0 (:29) and hand::asBuilding 0x791D70 (= 0x9F8050 on HandleManager+0x20, as :81). NOT called:
   the repeat-timer lookup 0x6A3C10 (:18, it inserts), hasDied 0x620B20, the always-list 0x670860, 0x9C3CC0 (war campaign).
   P114 ext (gate 4 normal-or-not): + the NPC's 'where am I' (vt+0x1D8, 1.0.68 0x5CE020) inputs read as fields (+0x3D4, +0x2F8,
   +0x308) - the virtual itself is NOT called; the talker's building (same hand path); the interior's +0x08/+0x28 and building
   +0x1A1; the owner class via items.cpp BuildingOwnerClass (one more engine call: the building's getOwnerFaction getter). */
static int P114Rd(const void* base, size_t off, void* out, size_t n)
{
    if (base == 0) return 0;
    __try { std::memcpy(out, (const char*)base + off, n); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static void* P114HandChar(const void* h)
{
    __try { return (void*)((const ::hand*)h)->getCharacter(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static void* P114HandBuilding(const void* h)
{
    __try { return (void*)((const ::hand*)h)->asBuilding(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* conversationHasEnded 0x6711D0 replayed on a Dialogue (decomp_6711d0.txt:9-27). 1 ended, 0 running, -1 unreadable. */
static int P114Ended(const void* d)
{
    unsigned char he = 0; unsigned long long p228 = 0, b = 0, e = 0; int t2c8 = 0;
    if (!P114Rd(d, 0x148, &he, 1) || !P114Rd(d, 0x228, &p228, 8) || !P114Rd(d, 0x2C8, &t2c8, 4)) return -1;
    if (he != 0 && p228 == 0 && t2c8 == 0xB) return 1;
    if (!P114Rd(d, 0x80, &b, 8) || !P114Rd(d, 0x88, &e, 8)) return -1;
    if (e < b || e - b > 4 * 256) return -1;
    for (unsigned long long q = b; q < e; q += 4) { int v = 0; if (!P114Rd((const void*)q, 0, &v, 4)) return -1; if (v == 1) return 1; }
    return 0;
}
/* P114 ext (gate 4 normal-or-not): items.cpp's owner class (coopown::kOwn*: 1 = this game's player faction, 2 = another player's,
   0 none, 3 shared, 4 unreadable record, -1 unreadable building). Declared here so the probe block stays self-contained; the
   definition is items.cpp's (items.h:423). Its only engine call is the building's own getOwnerFaction virtual, SEH-guarded. */
int BuildingOwnerClass(void* bld, int* slot);
/* The 'where am I' building by the same path the gate-4 read uses: the hand at +0x80, type at +0x88 (0 = building),
   hand::asBuilding (row HandGetBuilding). *type = the hand type (-1 unread). 0 = not in a building / unreadable. */
static void* P114WhereBld(void* ch, int* type)
{
    *type = -1;
    if (ch == 0 || !P114Rd(ch, 0x88, type, 4) || *type != 0) return 0;
    return P114HandBuilding((const char*)ch + 0x80);
}
/* One line, named after the gate each value feeds. out >= 2048 bytes. talker = sendEvent's second argument. */
static void P114GateLine(void* dlg, void* npc, void* talker, unsigned int nuid, int ev, char* out)
{
    void* me = 0; void* cur = 0; void* intr = 0; void* lead = 0; void* leadDlg = 0;
    int leadType = -1, leadEnded = -2, inType = -1, rdOk = 0;
    unsigned char ko = 0xFF, dead = 0xFF;
    void* bld = 0; void* b1f0 = 0; void* b10 = 0;
    /* P114 ext: what 0x5CE020 (Character vt+0x1D8, 'where am I') branches on, the talker's building, the building's interior */
    unsigned int carried = 0xFFFFFFFFu; unsigned long long f2f8 = 0xFFFFFFFFFFFFFFFFull; int h300Type = -1;
    int tType = -1; void* tBld = 0;
    void* i08 = 0; float i28 = -1.0f; unsigned int i28bits = 0xFFFFFFFFu; int i28ok = 0; int b1a1 = -1;
    int ownCls = -9, ownSlot = -1;
    rdOk += P114Rd(dlg, 0x150, &me, 8);    /* :20/:63 me */
    rdOk += P114Rd(dlg, 0x190, &cur, 8);   /* :25 currentConversation */
    rdOk += P114Rd(dlg, 0xC8, &intr, 8);   /* :28/:108 parked interrupt (param_1 + 200) */
    rdOk += P114Rd(dlg, 0x2A8, &leadType, 4);   /* :29 conversationMaster hand (+0x2A0), its type at +8 */
    lead = P114HandChar((const char*)dlg + 0x2A0);   /* :29 the same lookup sendEvent makes */
    if (lead != 0 && P114Rd(lead, 0x280, &leadDlg, 8) && leadDlg != 0) leadEnded = P114Ended(leadDlg);   /* :30 */
    if (me != 0)
    {
        P114Rd(me, 0x5B9, &ko, 1);     /* :63 unconscious */
        P114Rd(me, 0x5BC, &dead, 1);   /* :64 dead */
        if (P114Rd(me, 0x88, &inType, 4) && inType == 0)   /* :77/:79 isIndoors() hand type, read as the field (RootObject +0x80) */
        {
            bld = P114HandBuilding((const char*)me + 0x80);   /* :81 */
            if (bld != 0 && P114Rd(bld, 0x1F0, &b1f0, 8) && b1f0 != 0) P114Rd(b1f0, 0x10, &b10, 8);   /* :83-84 */
        }
        { unsigned char cb = 0; if (P114Rd(me, 0x3D4, &cb, 1)) carried = cb; }        /* P114 ext: 0x5CE020's carried test - a BYTE (review fold 1) */
        { unsigned int d = 0; if (P114Rd(me, 0x2F8, &d, 4)) f2f8 = d; }              /* P114 ext: 0x5CE020's +0x2F8 test - a DWORD (review fold 1) */
        P114Rd(me, 0x308, &h300Type, 4);   /* P114 ext: the hand at +0x300, its type at +8 */
    }
    tBld = P114WhereBld(talker, &tType);   /* P114 ext: the talker's 'where am I' building, the same path */
    if (bld != 0)
    {
        unsigned char c1a1 = 0;
        if (P114Rd(bld, 0x1A1, &c1a1, 1)) b1a1 = (int)c1a1;   /* P114 ext */
        if (b1f0 != 0)
        {
            P114Rd(b1f0, 0x08, &i08, 8);   /* P114 ext */
            if (P114Rd(b1f0, 0x28, &i28bits, 4)) { std::memcpy(&i28, &i28bits, 4); i28ok = 1; }   /* P114 ext: the 10 s timer */
        }
        ownCls = BuildingOwnerClass(bld, &ownSlot);   /* P114 ext: MAIN THREAD (this line runs on it) */
    }
    const int g2 = (cur == 0 && (intr == 0 || ev != 1) && lead != 0 && leadEnded == 0) ? 1 : 0;
    const int g3 = (ko == 1 || dead == 1) ? 1 : 0;
    const int g4 = (inType != 0xB && ev != 0x27 && ev != 6 && ev != 0xB && (inType != 0 || bld == 0 || b1f0 == 0 || b10 == 0)) ? 1 : 0;
    std::sprintf(out, "[TALK] gates ev=0x%X npc uid=%u dlg=%p me=%p meIsNpc=%d reads=%d/4 | g1 repeatTimer(+0xD0)=unread (its lookup 0x6A3C10 inserts)"
                 " | g2 currentConv(+0x190)=%p parkedInterrupt(+0xC8)=%p lead(+0x2A0)=%p leadType=%d leadIsMe=%d leadEnded=%d -> g2refuse=%d (ev assumed outside the always-list)"
                 " | g3 unconscious(+0x5B9)=%d dead(+0x5BC)=%d -> g3refuse=%d (KO-exempt mask unread)"
                 " | g4 indoorsType(+0x88)=%d building=%p bld+0x1F0=%p ->+0x10=%p -> g4refuse=%d"
                 " | g5 parkedInterrupt=%d warCampaign=unread (0x9C3CC0 is a call, not decompiled)"
                 " | g4x npcWhere carried(+0x3D4)=0x%08X f2f8(+0x2F8)=0x%llX h300Type(+0x308)=%d"
                 " talker=%p talkerType(+0x88)=%d talkerBld=%p sameBld=%d"
                 " bld+0x1A1=%d int(+0x1F0)=%p int+0x08=%p int+0x10=%p int+0x28=%.3f(bits 0x%08X read=%d)"
                 " owner cls=%d slot=%d ownerIsMyPlayerFaction=%d",
                 (unsigned int)ev, nuid, dlg, me, (me == npc) ? 1 : 0, rdOk, cur, intr, lead, leadType, (lead != 0 && lead == me) ? 1 : 0, leadEnded, g2,
                 (int)ko, (int)dead, g3, inType, bld, b1f0, b10, g4, intr != 0 ? 1 : 0,
                 carried, f2f8, h300Type,
                 talker, tType, tBld, (tBld != 0 && tBld == bld) ? 1 : 0,
                 b1a1, b1f0, i08, b10, (double)i28, i28bits, i28ok,
                 ownCls, ownSlot, (ownCls == 1) ? 1 : 0);
}
/* PROBE-END: P114 */

/* T-719: the copy's-own-conversation queue, at the K2 safe point (MAIN THREAD, worker paused). Every entry is judged by live reads now
   (coopsay::CopyOwnEndAction): the copy and its Dialogue still there (TkLiveOwner), its uid still not this game's, the engine's busy
   test, +0x188 still the start's event, no bubble (+0x228), nothing of ours holding it (the P26 mirror, a P26 mark, this game's
   dialogue window). End = the engine's own endDialogue(dlg, true). An entry with a bubble showing is kept for the next safe point
   (when the bubble goes the engine can go on to the copy's next line, which is dropped here) and dropped only once
   coopsay::kCopyOwnBubbleWaitMs have passed since its start (bubbleWait counts the entries kept, bubble the ones dropped). With no
   world, or while the engine tears it down, the list is emptied (teardown: every pointer in it goes with the world); while the
   world is otherwise blocked the entries wait for the next safe point. Lines: the first 5 of each kind, then every 100th. */
long long g_copyOwnLogN[6];   /* by CopyOwnEndAction result: [kCopyOwnEnd] ended, the rest left to the engine */
static const char* CopyOwnSkipText(int a)
{
    switch (a)
    {
    case coopsay::kCopyOwnSkipBubble:  return "a bubble kept showing for 30 s after the start - no longer watched";   /* kCopyOwnBubbleWaitMs */
    case coopsay::kCopyOwnSkipChanged: return "a newer conversation";
    case coopsay::kCopyOwnSkipHeld:    return "held by a forwarded or mirrored talk";
    case coopsay::kCopyOwnSkipGone:    return "the copy is gone";
    default:                           return "no longer busy";
    }
}
static void CopyOwnEndDrain()
{
    if (g_copyOwn.empty()) return;
    if (coop::GameWorldPtr() == 0 || StoreTearingDown() != 0)   /* no world, or the engine is freeing it: every queued pointer goes with it */
    {
        g_copyOwnTeardown += (long long)g_copyOwn.size();
        g_copyOwn.clear();
        return;
    }
    if (EngineWritesBlocked()) return;   /* loading: the entries wait for the next safe point */
    const unsigned int now = (unsigned int)::GetTickCount();
    std::vector<CopyOwnEntry> q;
    q.swap(g_copyOwn);
    for (size_t k = 0; k < q.size(); ++k)
    {
        const CopyOwnEntry& e = q[k];
        const int live = TkLiveOwner(e.dlg, e.me);
        const int stillCopy = (live && (e.uid != 0 ? (FindSpawnedUid(e.me) == e.uid && !net::IsUidMine(e.uid)) : TkPeerTarget(e.me) != 0)) ? 1 : 0;
        const int busy = live ? TkDlgBusy(e.dlg) : 0;
        const int evNow = live ? TkReadIntPod(e.dlg, kDlgConvEvent) : 0;
        const int bubble = (live && SayReadPtr(e.dlg, 0x228) != 0) ? 1 : 0;   /* Dialogue::speechBubblePanel */
        const int held = (live && ((g_tkMirror.active && e.dlg == g_tkMirror.dlg) || TkMarkFind(e.dlg) >= 0 || TkWindowDlg() == e.dlg)) ? 1 : 0;
        const int act = coopsay::CopyOwnEndAction(live, stillCopy, busy, evNow, e.ev, bubble, held);
        if (act == coopsay::kCopyOwnEnd)
        {
            const int called = TkEndPod(e.dlg);
            const int freed = (called && !TkDlgBusy(e.dlg)) ? 1 : 0;
            if (called) ++g_copyOwnEnded;
            if (!cooptalk::TalkLogNthDue(++g_copyOwnLogN[coopsay::kCopyOwnEnd])) continue;
            char nb[48], b[400];
            TalkName((::Character*)e.me, nb);
            if (!called)
                std::sprintf(b, "[TALK] copy uid=%u '%s' own conversation ev=0x%X NOT ended: the engine's endDialogue could not be called (no address, or it faulted)",
                             e.uid, nb, (unsigned int)evNow);
            else
                std::sprintf(b, "[TALK] copy uid=%u '%s' own conversation ev=0x%X ended at the safe point (no bubble here; the owner's game shows its line) - %s",
                             e.uid, nb, (unsigned int)evNow, freed ? "the Dialogue is free" : "the Dialogue still reads busy");
            DebugLog(std::string(b));
            continue;
        }
        if (act == coopsay::kCopyOwnSkipGone) ++g_copyOwnGone;
        else if (act == coopsay::kCopyOwnSkipNotBusy) ++g_copyOwnNotBusy;
        else if (act == coopsay::kCopyOwnSkipBubble)
        {
            if (coopsay::CopyOwnBubbleKeep(e.queuedMs, now))   /* the bubble's own timers run: judged again at the next safe point */
            {
                if (!e.bubbleSeen) ++g_copyOwnBubbleWait;
                CopyOwnEntry r = e;
                r.bubbleSeen = 1;
                CopyOwnRequeue(r);
                continue;
            }
            ++g_copyOwnBubble;
        }
        else if (act == coopsay::kCopyOwnSkipChanged) ++g_copyOwnChanged;
        else ++g_copyOwnHeld;
        if (act < 0 || act > 5 || !cooptalk::TalkLogNthDue(++g_copyOwnLogN[act])) continue;
        char b[240];
        std::sprintf(b, "[TALK] copy uid=%u own conversation ev=0x%X left to the engine: %s", e.uid, (unsigned int)e.ev, CopyOwnSkipText(act));
        DebugLog(std::string(b));
    }
}

static std::string CopyOwnCountsString()
{
    char b[400];
    std::sprintf(b, " copyOwnEnd[queued,ended,notBusy,bubble,changed,held,gone,full,promptYield,bubbleWait,teardown]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld",
                 g_copyOwnQueued, g_copyOwnEnded, g_copyOwnNotBusy, g_copyOwnBubble, g_copyOwnChanged, g_copyOwnHeld, g_copyOwnGone,
                 g_copyOwnFull, g_copyOwnPromptYield, g_copyOwnBubbleWait, g_copyOwnTeardown);
    return std::string(b);
}

/* T-726: the engine's own refusals of event 1 before it chooses a line, in the order Dialogue::sendEvent makes them, read from the
   fields it tests (decomp_683f00): repeat = this event's repeat timer at +0xD0 (TkOrdRepeatTimer; refused while above the engine's
   constant, 0.0 in the 1.0.65 exe); died = hasDied(me), the byte +0x5BC (the Character_hasDied row's whole body is that read);
   leadBusy = no current conversation (+0x190), no parked interrupt (+0xC8), and the conversation master (hand +0x2A0) a character
   whose own Dialogue (+0x280) has not ended (conversationHasEnded 0x6711D0 replayed); down = unconscious (+0x5B9) or dead (+0x5BC);
   indoorsTest = the indoors test refuses: the engine's own "where are you?" (the speaker's vt+0x1D8 - for a caged prisoner the place
   the cage stands in, decomp_5cd590) answers a hand whose type (+8) is not 0xB, and not a building (type 0) whose interior
   +0x1F0 -> +0x10 is loaded (TkOrdWhere). busy = a current conversation (+0x190): NOT a refusal of its own - when set it only switches the lead test off. Not
   read: the war-campaign test 0x9C3CC0(who) (no address row; it runs only when +0xC8 is empty). -1 = unreadable. MAIN THREAD
   (hand lookups); no C++ object (C2712). */
static int TkOrdRd(const void* base, size_t off, void* out, size_t n)
{
    if (base == 0) return 0;
    __try { std::memcpy(out, (const char*)base + off, n); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static void* TkOrdHandChar(const void* h)
{
    __try { return (void*)((const ::hand*)h)->getCharacter(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static void* TkOrdHandBuilding(const void* h)
{
    __try { return (void*)((const ::hand*)h)->asBuilding(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* 1 = p lies inside this exe's image (the game's vtables and functions do). */
static int TkOrdInImage(const void* p)
{
    static uintptr_t s_size = 0;
    if (g_base == 0) return 0;
    if (s_size == 0)
    {
        DWORD lf = 0, sz = 0;
        if (!TkOrdRd((const void*)g_base, 0x3C, &lf, 4) || lf == 0 || lf > 0x1000 || !TkOrdRd((const void*)g_base, (size_t)lf + 0x50, &sz, 4) || sz == 0) return 0;
        s_size = (uintptr_t)sz;
    }
    return ((uintptr_t)p >= g_base && (uintptr_t)p < g_base + s_size) ? 1 : 0;
}
typedef void* (*TkWhereFn)(void* self);
static void* TkOrdCallWhere(void* fn, void* me)
{
    __try { return ((TkWhereFn)fn)(me); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* The engine's indoors test for a speaker (Dialogue::sendEvent, decomp_683f00), asked as the engine asks it: the speaker's own
   "where are you?" (vt+0x1D8; a character's is 0x5CD590, which for a caged prisoner answers the place the cage stands in) gives a
   hand; it passes when the hand's type (+8) is 0xB (no building), or 0 (a building) whose interior (+0x1F0) is loaded (its +0x10
   set). 0 = passes, 1 = refuses, -1 = unreadable (*type -1 when no answer was read). The vtable and the function must lie in the
   exe's image before the call. MAIN THREAD (the engine calls it there). No C++ object (C2712). */
static int TkOrdWhere(void* me, int* type, void** bld, void** inside, void** loaded)
{
    *type = -1; *bld = 0; *inside = 0; *loaded = 0;
    void* vt = 0; void* fn = 0;
    if (me == 0 || !TkOrdRd(me, 0, &vt, 8) || !TkOrdInImage(vt) || !TkOrdRd(vt, 0x1D8, &fn, 8) || !TkOrdInImage(fn)) return -1;
    void* const h = TkOrdCallWhere(fn, me);
    if (h == 0 || !TkOrdRd(h, 0x8, type, 4)) { *type = -1; return -1; }
    if (*type == 0)
    {
        *bld = TkOrdHandBuilding(h);
        if (*bld != 0 && TkOrdRd(*bld, 0x1F0, inside, 8) && *inside != 0) TkOrdRd(*inside, 0x10, loaded, 8);
    }
    return (*type == 0xB || (*type == 0 && *bld != 0 && *inside != 0 && *loaded != 0)) ? 0 : 1;
}
static void TkOrdWhereStr(int r, int type, const void* bld, const void* inside, const void* loaded, char* out)   /* out: 200 chars */
{
    std::sprintf(out, "where[vt+0x1D8 type=%d building=%p inside(+0x1F0)=%p loaded(+0x10)=%p indoorsTest=%d]", type, bld, inside, loaded, r);
}
static int g_tkWhereType = -1;   /* MAIN THREAD: the last TkOrderGates answer, for its refusal line */
static void* g_tkWhereBld = 0;
static void* g_tkWhereIn = 0;
static void* g_tkWhereLoaded = 0;
/* conversationHasEnded 0x6711D0 replayed on a Dialogue: 1 ended, 0 running, -1 unreadable. */
static int TkOrdEnded(const void* d)
{
    unsigned char he = 0; unsigned long long p228 = 0, b = 0, e = 0; int t2c8 = 0;
    if (!TkOrdRd(d, 0x148, &he, 1) || !TkOrdRd(d, 0x228, &p228, 8) || !TkOrdRd(d, 0x2C8, &t2c8, 4)) return -1;
    if (he != 0 && p228 == 0 && t2c8 == 0xB) return 1;
    if (!TkOrdRd(d, 0x80, &b, 8) || !TkOrdRd(d, 0x88, &e, 8)) return -1;
    if (e < b || e - b > 4 * 256) return -1;
    for (unsigned long long q = b; q < e; q += 4) { int v = 0; if (!TkOrdRd((const void*)q, 0, &v, 4)) return -1; if (v == 1) return 1; }
    return 0;
}
/* Dialogue +0xD0: the per-event repeat timer, a tree map (event int -> float) that sendEvent looks up first through 0x6A3C10 - which
   inserts a missing key, so it is never called here. Walked as that lookup walks it (Confirmed bytes, 1.0.65 0x6A3C10): the head
   node at map +0x8, the root at head +0x8; a node's left / right at +0x0 / +0x10, key at +0x18, value at +0x1C, 'is nil' byte at
   +0x21. 1 = found (*t), 0 = no entry (the engine would insert 0.0, which passes), -1 = unreadable or deeper than 64. */
static int TkOrdRepeatTimer(const void* dlg, int ev, float* t)
{
    void* head = 0; void* x = 0;
    if (!TkOrdRd(dlg, 0xD0 + 0x8, &head, 8) || head == 0 || !TkOrdRd(head, 0x8, &x, 8)) return -1;
    void* best = head;
    int k = 0;
    for (; k < 64; ++k)
    {
        unsigned char nil = 1; int key = 0; void* nx = 0;
        if (x == 0 || !TkOrdRd(x, 0x21, &nil, 1)) return -1;
        if (nil != 0) break;
        if (!TkOrdRd(x, 0x18, &key, 4)) return -1;
        if (key < ev) { if (!TkOrdRd(x, 0x10, &nx, 8)) return -1; }
        else { best = x; if (!TkOrdRd(x, 0x0, &nx, 8)) return -1; }
        x = nx;
    }
    if (k == 64) return -1;
    if (best == head) return 0;
    int bk = 0;
    if (!TkOrdRd(best, 0x18, &bk, 4)) return -1;
    if (ev < bk) return 0;
    return TkOrdRd(best, 0x1C, t, 4) ? 1 : -1;
}
static void TkOrderGates(void* dlg, void* me, int* repeat, float* repeatT, int* died, int* busy, int* leadBusy, int* down, int* indoors)
{
    *repeat = TkOrdRepeatTimer(dlg, 1, repeatT);
    void* cur = 0; void* intr = 0; void* leadDlg = 0;
    *busy = TkOrdRd(dlg, 0x190, &cur, 8) ? (cur != 0 ? 1 : 0) : -1;
    const int intrOk = TkOrdRd(dlg, 0xC8, &intr, 8);
    void* const lead = TkOrdHandChar((const char*)dlg + 0x2A0);
    const int leadEnded = (lead != 0 && TkOrdRd(lead, 0x280, &leadDlg, 8) && leadDlg != 0) ? TkOrdEnded(leadDlg) : -2;
    *leadBusy = (*busy < 0 || !intrOk) ? -1 : ((cur == 0 && intr == 0 && lead != 0 && leadEnded == 0) ? 1 : 0);
    unsigned char ko = 0xFF, dead = 0xFF;
    *down = (me != 0 && TkOrdRd(me, 0x5B9, &ko, 1) && TkOrdRd(me, 0x5BC, &dead, 1)) ? cooptalk::TalkKnockedOutOrDead(ko, dead) : -1;
    *died = (me != 0 && TkOrdRd(me, 0x5BC, &dead, 1)) ? (dead != 0 ? 1 : 0) : -1;   /* hasDied: the byte non-zero */
    *indoors = TkOrdWhere(me, &g_tkWhereType, &g_tkWhereBld, &g_tkWhereIn, &g_tkWhereLoaded);   /* event 1 is not one of the exempt events 0x27 / 6 / 0xB */
}

/* T-726: the talk orders of this game's player, at the K2 safe point after TkSafePoint (so a click sent on as a REQUEST at this safe
   point names its req). MAIN THREAD. A pointer is read only after it checks out as a live character (TkLiveOwner / TkLiveChar).
   Lines: the first 5 always, then one per NPC per 10 s with the orders skipped since (cooptalk::TalkOrderLogDue). */
struct TkOrderSeen { unsigned int lastMs; unsigned int skipped; };
std::map<unsigned int, TkOrderSeen> g_tkOrderSeen;   /* MAIN THREAD: by NPC uid (the Dialogue's address bits when unreplicated) */
unsigned int g_tkOrderLogged = 0;
long long g_tkOrderDrained = 0, g_tkOrderStale = 0, g_tkOrderBlocked = 0;
long long g_tkOrderByOutcome[cooptalk::kTalkOrderKinds];
long long g_tkOrderNotReachedBusy = 0;   /* not reached while the copy was also busy in its own conversation */
/* T-1379 sibling (B): a talk order on a copy the other game drives that the engine refused ONLY by its lead test, which read the
   copy's Dialogue and not the real NPC's (cooptalk::TalkP25CopyLeadHandOver): the click is queued as a REQUEST and the NPC's game
   decides - after the same T-978 B2 test the engine's start runs before its intercept (detour_startPlayerConv: while this game's
   window shows another live conversation, a start toward this game's player is refused), so no request leaves while that window
   is up. Decided for every click, never behind the talk-order log's throttle. MAIN THREAD (TalkOrderDrain, K2 safe point). */
const int kTkHandNone = 0, kTkHandQueued = 1, kTkHandFull = 2, kTkHandWindow = 3;
long long g_tkOrderLeadHandOver = 0, g_tkOrderLeadHandFull = 0, g_tkOrderLeadHandWindow = 0;
static int TkOrderLeadHandOver(const TkOrderItem& o, int liveNpc, int liveMine)
{
    if (!liveNpc || !liveMine || !g_p25On || o.nuid == 0 || net::IsUidMine(o.nuid) || TkPeerTarget(o.me) || !TkOrderIsMine(o.who)) return kTkHandNone;
    int gb = -1, gl = -1, gd = -1, gi = -1, gr = -1, gx = -1;
    float rt = 0.0f;
    TkOrderGates(o.dlg, o.me, &gr, &rt, &gx, &gb, &gl, &gd, &gi);
    const int repeatOk = (gr == 0 || (gr == 1 && rt <= 0.0f)) ? 1 : 0;
    if (!cooptalk::TalkP25CopyLeadHandOver(1, 1, 1, repeatOk, gx, gd, gi, gl)) return kTkHandNone;
    void* const shown = TkWindowDlg();
    if (talkonewin::ShownReal(shown) && shown != o.dlg
        && talkonewin::RefuseStart(o.dlg, shown, TkDlgBusy(shown), (shown == g_tkMirrorDlgAny) ? 1 : 0, 1))
    { ++g_tkOrderLeadHandWindow; return kTkHandWindow; }
    if (!TkP25Queue(o.dlg, o.me, o.who, 0)) { ++g_tkOrderLeadHandFull; return kTkHandFull; }
    ++g_tkOrderLeadHandOver;
    return kTkHandQueued;
}

static void TalkOrderDrain()
{
#ifdef SW_DEV_BUILD
// PROBE-START: P213
    P213Tick();   /* stale traced lines dropped, the REPORT */
// PROBE-END: P213
#endif
#ifdef SW_DEV_BUILD
// PROBE-START: P214
    P214Tick();   /* the watch list, the noted events and starts printed, the REPORT */
// PROBE-END: P214
#endif
    if (g_tkOrderPending == 0) return;
    TkOrderItem got[kTkOrderRing];
    int n = 0;
    for (LONG i = 0; i < kTkOrderRing; ++i)
    {
        TkOrderEntry& e = g_tkOrderRing[i];
        if (::InterlockedCompareExchange(&e.state, 2, 2) != 2) continue;
        TkOrderItem& o = got[n++];
        o.dlg = e.dlg; o.me = e.me; o.who = e.who; o.nuid = e.nuid; o.tuid = e.tuid; o.tid = e.tid; o.set = e.set; o.reached = e.reached;
        o.hadLine = e.hadLine; o.started = e.started; o.busyCopy = e.busyCopy; o.convEv = e.convEv; o.gateDist = e.gateDist; o.site = e.site;
#ifdef SW_DEV_BUILD
// PROBE-START: P213
        o.p213Order = e.p213Order;
// PROBE-END: P213
#endif
        ::InterlockedExchange(&e.state, 0);
    }
    ::InterlockedExchangeAdd(&g_tkOrderPending, -(LONG)n);
    if (n == 0) return;
    g_tkOrderDrained += n;
    if (EngineWritesBlocked()) { g_tkOrderBlocked += n; return; }   /* loading / tearing down: every pointer may be stale - counted only */
    const unsigned int now = (unsigned int)::GetTickCount();
    for (int k = 0; k < n; ++k)
    {
        const TkOrderItem& o = got[k];
        const int outcome = cooptalk::TalkOrderOutcome(o.set, o.reached, o.hadLine, o.started);
#ifdef SW_DEV_BUILD
// PROBE-START: P213
        P213DrainOrder(o.p213Order, o.dlg, o.tuid, o.nuid, outcome == cooptalk::kTalkOrderNoLine ? 1 : 0, 0);   /* its tested lines and TALK line, before the throttle */
// PROBE-END: P213
#endif
        if (outcome >= 0 && outcome < cooptalk::kTalkOrderKinds) ++g_tkOrderByOutcome[outcome];
        if (outcome == cooptalk::kTalkOrderNotReached && o.busyCopy) ++g_tkOrderNotReachedBusy;
        const int liveNpc = TkLiveOwner(o.dlg, o.me);
        const int liveMine = TkLiveChar(o.who);
        if (!liveNpc || !liveMine) ++g_tkOrderStale;
        const int hand = (outcome == cooptalk::kTalkOrderNotReached) ? TkOrderLeadHandOver(o, liveNpc, liveMine) : kTkHandNone;   /* every click, whatever the log throttle */
        const unsigned int key = (o.nuid != 0) ? o.nuid : (unsigned int)(uintptr_t)o.dlg;
        std::map<unsigned int, TkOrderSeen>::iterator it = g_tkOrderSeen.find(key);
        const unsigned int last = (it != g_tkOrderSeen.end()) ? it->second.lastMs : 0;
        if (!cooptalk::TalkOrderLogDue(last, now, g_tkOrderLogged)) { if (it != g_tkOrderSeen.end()) ++it->second.skipped; continue; }
        if (it == g_tkOrderSeen.end() && g_tkOrderSeen.size() >= 256) g_tkOrderSeen.clear();   /* bounded: a long session's NPCs start over */
        TkOrderSeen& seen = g_tkOrderSeen[key];
        const unsigned int more = seen.skipped;
        seen.skipped = 0;
        seen.lastMs = (now == 0) ? 1 : now;
        ++g_tkOrderLogged;
        char mn[48], nn[48];
        if (liveMine) TalkName((::Character*)o.who, mn); else std::strcpy(mn, "gone");
        if (liveNpc) TalkName((::Character*)o.me, nn); else std::strcpy(nn, "gone");
        float dist = -1.0f;
        Ogre::Vector3 pa, pb;
        if (liveNpc && liveMine && SafeReadPosition((::Character*)o.who, &pa) && SafeReadPosition((::Character*)o.me, &pb))
        {
            const float dx = pa.x - pb.x, dy = pa.y - pb.y, dz = pa.z - pb.z;
            dist = sqrtf(dx * dx + dy * dy + dz * dz);
        }
        char whose[64];
        unsigned int peer = 0;
        if (o.nuid == 0) std::strcpy(whose, "unreplicated");
        else if (net::IsUidMine(o.nuid)) std::strcpy(whose, "this game's NPC");
        else if (net::UidOwnerPeer(o.nuid, &peer)) std::sprintf(whose, "a copy game %u drives", peer);
        else std::strcpy(whose, "a copy no game has claimed");
        char res[420];
        switch (outcome)
        {
        case cooptalk::kTalkOrderStarted: std::strcpy(res, "started here (window)"); break;
        case cooptalk::kTalkOrderIntercepted:
        {
            int p = -1;
            for (int j = 0; j < g_tkOrderP25N; ++j) if (g_tkOrderP25[j].dlg == o.dlg) { p = j; break; }
            if (p < 0) std::strcpy(res, "taken for the NPC's game - no request went out for it at this safe point (see the lines)");
            else if (g_tkOrderP25[p].kind == 1) std::sprintf(res, "sent to the NPC's game as request req=%u", g_tkOrderP25[p].reqId);
            else if (g_tkOrderP25[p].kind == 2) std::sprintf(res, "NOT started: not sent to the NPC's game (%s)", cooptalk::TalkWhyName(g_tkOrderP25[p].why));
            else std::sprintf(res, "the NPC is this game's after all - the engine's own start ran here (started=%d)", g_tkOrderP25[p].started);
            break;
        }
        case cooptalk::kTalkOrderNoLine: std::strcpy(res, "NOT started: the NPC has nothing to say to this character (no line)"); break;
        case cooptalk::kTalkOrderGate:
        {
            const float gate = (g_base != 0 && kP25GateDistRva != 0) ? *(const float*)(g_base + (uintptr_t)kP25GateDistRva) : 9216.0f;
            std::sprintf(res, "NOT started: out of range of this game's camera (%.0f u, gate %.0f)", (double)o.gateDist, (double)gate);
            break;
        }
        case cooptalk::kTalkOrderRingFull: std::strcpy(res, "NOT started: the click queue was full"); break;
        case cooptalk::kTalkOrderDup: std::strcpy(res, "NOT started: the same click already waits to be sent (duplicate)"); break;
        case cooptalk::kTalkOrderLineNotStarted: std::strcpy(res, "NOT started: the NPC had a line, the camera gate passed, and the engine still did not start it"); break;
        case cooptalk::kTalkOrderPlayerSpeaker: std::strcpy(res, "NOT started: the speaker is another player's character"); break;
        case cooptalk::kTalkOrderWindowBusy: std::strcpy(res, "NOT started: the conversation window shows another conversation"); break;
        default:
        {
            int gb = -1, gl = -1, gd = -1, gi = -1, gr = -1, gx = -1;
            float rt = 0.0f;
            g_tkWhereType = -1; g_tkWhereBld = 0; g_tkWhereIn = 0; g_tkWhereLoaded = 0;
            if (liveNpc) TkOrderGates(o.dlg, o.me, &gr, &rt, &gx, &gb, &gl, &gd, &gi);
            char rs[32];
            if (gr > 0) std::sprintf(rs, "%.3g", (double)rt); else std::strcpy(rs, gr == 0 ? "none" : "?");
            std::sprintf(res, "NOT started: the engine refused before choosing a line (repeatTimer=%s died=%d leadBusy=%d down=%d indoorsTest=%d currentConv=%d warCampaign=unread)",
                         rs, gx, gl, gd, gi, gb);
            {
                char wb[200];
                TkOrdWhereStr(gi, g_tkWhereType, g_tkWhereBld, g_tkWhereIn, g_tkWhereLoaded, wb);
                if (std::strlen(res) + 1 + std::strlen(wb) < sizeof(res)) { std::strcat(res, " "); std::strcat(res, wb); }
            }
            if (o.busyCopy)
            {
                char cb[96];
                std::sprintf(cb, " (the copy is also busy in its own conversation: ev=0x%X)", (unsigned int)o.convEv);
                std::strcat(res, cb);
            }
            if (hand != kTkHandNone)   /* T-1379 sibling: decided above, before the log throttle */
            {
                const char* const hn = (hand == kTkHandQueued) ? " - the lead test read the copy, not the NPC: sent on to the NPC's game as a request"
                                     : (hand == kTkHandFull) ? " - the lead test read the copy, not the NPC: NOT sent on (the request queue is full)"
                                     : " - the lead test read the copy, not the NPC: NOT sent on (the conversation window shows another live conversation)";
                if (std::strlen(res) + std::strlen(hn) < sizeof(res)) std::strcat(res, hn);
            }
            break;
        }
        }
        char b[900];
        std::sprintf(b, "[TALK] talk order: my uid=%u '%s' -> npc uid=%u '%s' (%s) dist=%.0f -> %s", o.tuid, mn, o.nuid, nn, whose, (double)dist, res);
        std::string line(b);
        if (more != 0) { char mb[48]; std::sprintf(mb, " (%u more since)", more); line += mb; }
        { char sb[48]; std::sprintf(sb, " (call site +0x%llX)", o.site); line += sb; }
        DebugLog(line);
    }
}

static std::string TalkOrderCountsString()
{
    const long long* o = g_tkOrderByOutcome;
    char b[600];
    std::sprintf(b, " talkOrder[orders,dropped,drained,blocked,stale,logged]=%lld,%lld,%lld,%lld,%lld,%u"
                 " talkOrderBy[notReached,started,noLine,request,gate,ringFull,dup,lineNotStarted,playerSpeaker,windowBusy]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkOrderNotReachedCopyBusy=%lld talkOrderLeadHandOver[sent,queueFull,windowBusy]=%lld,%lld,%lld",
                 (long long)g_tkOrders, (long long)g_tkOrderDropped, g_tkOrderDrained, g_tkOrderBlocked, g_tkOrderStale, g_tkOrderLogged,
                 o[0], o[1], o[2], o[3], o[4], o[5], o[6], o[7], o[8], o[9], g_tkOrderNotReachedBusy,
                 g_tkOrderLeadHandOver, g_tkOrderLeadHandFull, g_tkOrderLeadHandWindow);
    return std::string(b);
}


/* T-804: the engine's portrait refresh through its own entry (the original past the detour). 1 ran, 0 faulted. */
static int PortraitCallPod(DlgWinPortraitFn fn, void* win, void* who, char slot)
{
    __try { fn(win, who, slot); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* T-804: MAIN THREAD, AI worker paused (TalkTestDrain at the K2 safe point). Each held portrait refresh runs with the window
   as it is now if that window still shows the conversation it was held for, is visible, and the character's handle still
   finds it (cooppd::ReplayVerdict); otherwise it is dropped and counted. A world loading or tearing down counts as no window. */
static void PortraitDrain()
{
    if (g_prHook != 1 || orig_dlgWinPortrait == 0) return;
    cooppd::Held got[cooppd::kSlots];
    int have[cooppd::kSlots];
    PrLock();
    for (int i = 0; i < cooppd::kSlots; ++i) have[i] = cooppd::Take(&g_prHeld, i, &got[i]);
    PrUnlock();
    for (int i = 0; i < cooppd::kSlots; ++i)
    {
        if (!have[i]) continue;
        const cooppd::Held& e = got[i];
        void* const win = EngineWritesBlocked() ? 0 : SayReadPtr((void*)(g_base + (uintptr_t)kDialogueWindowRva), 0);
        void* const dlgNow = (win != 0) ? SayReadPtr(win, kWinDialogue) : 0;
        void* whoNow = 0;
        if (e.hadWho)
        {
            const ::hand hd(e.hand[3] /*index*/, e.hand[4] /*serial*/, (itemType)e.hand[0] /*type*/, e.hand[1] /*container*/, e.hand[2] /*containerStamp*/);
            whoNow = P114HandChar(&hd);
            if (whoNow != 0 && SayPlausiblePtr(whoNow) == 0) whoNow = 0;
        }
        const int shown = (win != 0) ? DlgWinShownPod(win) : -1;
        const int v = cooppd::ReplayVerdict(win, shown, dlgNow, e.dlgAtHold, e.hadWho, whoNow);
        int ran = 0;
        if (v == cooppd::kApply && OwSkipPortraitOn(dlgNow, whoNow)) { ::InterlockedIncrement64(&g_owSkipPortrait); continue; }   /* T-978 B1 */
        if (v == cooppd::kApply)
        {
            ran = PortraitCallPod(orig_dlgWinPortrait, win, whoNow, (char)e.slot);
            if (ran) ++g_prApplied; else ++g_prFaulted;
        }
        else if (v == cooppd::kDropWindow) ++g_prDropWindow;
        else if (v == cooppd::kDropHidden) ++g_prDropHidden;
        else ++g_prDropChar;
        if (const int sw_qd = QuietLogDecide(&s_rlPrLogged, "[TALK] portrait refresh slot", 0, 0))
        {
            ++g_prLogged;
            const char* const what = (v == cooppd::kApply) ? (ran ? "replayed" : "replay FAULTED")
                                   : (v == cooppd::kDropWindow) ? "dropped (the window is closed or shows another conversation)"
                                   : (v == cooppd::kDropHidden) ? "dropped (the window is not visible)"
                                   : e.hadWho ? "dropped (the character is gone)" : "dropped (no character)";
            char b[320];
            std::sprintf(b, "[TALK] portrait refresh slot=%d npc uid=%u held (%s) -> %s at the safe point (logged %lldx;"
                         " portrait[...] on the REPORT line)",
                         e.slot, (whoNow != 0) ? FindSpawnedUid(whoNow) : 0u,
                         (e.why == cooppd::kWhyWorkerBusy) ? "main thread, AI worker running" : "off the main thread",
                         what, g_prLogged);
            RateLogOut(sw_qd, std::string(b));
        }
    }
}

/* T-831: THE DIALOGUE WINDOW NEVER CALLS THROUGH A REMOVED CHARACTER (the rule: src/common/dlgwinguard.h). The window's
   per-frame update calls a virtual of its stored character (+0xF0) every frame while it shows a conversation; in a session the
   window does not pause the game, so a character of that conversation can be removed while it shows. DlgWinGuard (each safe
   point) ends such a conversation through the engine's endDialogue; TalkWindowBeforeRemove does the same before this mod
   removes a character the shown conversation names. MAIN THREAD. */
static long long g_wgEnded = 0, g_wgEndFailed = 0, g_wgOwnerGone = 0, g_wgShownCleared = 0;
static long long g_wgGoneOwner = 0, g_wgGoneTarget = 0, g_wgGoneShown = 0, g_wgBeforeRemove = 0;
static long long g_wgHidden = 0, g_wgHideFailed = 0, g_wgNoHideRow = 0;   /* owner gone: closed through hide / hide faulted / no hide row */
static long long g_wgLogged = 0;
static const long long kWgLogCap = 10;        /* the first 10 actions are logged; the rest only counted */
static void* g_wgOwnerGoneDlg = 0;            /* the shown Dialogue last counted as owner-gone: counted once, not every frame */

/* The one window and the Dialogue it shows now: 1 = both set, 0 = no window, nothing shown, no table row or the world is
   loading or tearing down. */
static int WgWindow(void** win, void** dlg)
{
    *win = 0; *dlg = 0;
    if (kDialogueWindowRva == 0 || g_base == 0 || EngineWritesBlocked()) return 0;
    *win = SayReadPtr((void*)(g_base + (uintptr_t)kDialogueWindowRva), 0);
    *dlg = (*win != 0) ? SayReadPtr(*win, kWinDialogue) : 0;
    return (*dlg != 0) ? 1 : 0;
}

/* The Dialogue's target hand words, hand +0x8..+0x18: type, container, containerStamp, index, serial. 1 = read and names
   something, 0 = empty (index and serial 0), -1 = unreadable. No C++ object. */
static int WgTargetHandPod(const void* dlg, unsigned int* w)
{
    if (dlg == 0) return -1;
    __try
    {
        const unsigned int* a = (const unsigned int*)((const char*)dlg + kDlgTargetHand + 8);
        for (int k = 0; k < 5; ++k) w[k] = a[k];
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
    return (w[3] != 0 || w[4] != 0) ? 1 : 0;
}

/* The character the Dialogue's target hand resolves to now through the engine's handle registry (0 = gone or not a
   character); *named as WgTargetHandPod. Only for a Dialogue whose owner is live (the Dialogue is not freed). */
static void* WgTargetNow(void* dlg, int* named)
{
    unsigned int w[5];
    *named = WgTargetHandPod(dlg, w);
    if (*named != 1) return 0;
    if (w[0] != 1u && w[0] != 0x5Bu) { *named = 0; return 0; }   /* a target that is not a character (hand::getCharacter resolves types 1 and 0x5B only): not checked */
    const ::hand hd(w[3] /*index*/, w[4] /*serial*/, (itemType)w[0] /*type*/, w[1] /*container*/, w[2] /*containerStamp*/);
    void* const c = P114HandChar(&hd);
    return (c != 0 && SayPlausiblePtr(c) != 0) ? c : 0;
}

/* The window's stored character set to none - the same write the window's hide makes - so its update skips the call. 1 done. */
static int WgClearShownPod(void* win)
{
    if (win == 0) return 0;
    __try { *(void**)((char*)win + kWinShownChar) = 0; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* Ends the shown conversation through the engine's endDialogue: a forwarded conversation through TkEndOwn first (its END goes
   to the other game and its mark is dropped), then, while the window still shows it, the engine's hooked entry (the mirror's
   CLOSED and the marks are handled as for any engine end). 1 = the end ran or the window no longer shows it, 0 = not. */
static int WgEnd(void* dlg, void* me, const char* why)
{
    if (g_tkConvs.find(dlg) != g_tkConvs.end()) TkEndOwn(dlg, me, cooptalk::kTalkEndEngine, why, 1);
    if (TkWindowDlg() != dlg) return 1;
    if (kTkEndDialogueRva == 0 || g_base == 0) return 0;
    return TkEndEntryPod((TkEndDialogueFn)(g_base + (uintptr_t)kTkEndDialogueRva), dlg);
}

/* The window's own hide(dlg) - it compares dlg with the window's +0xD0 and never reads it, so a Dialogue freed with its owner
   is safe to pass. 1 called, 0 no row or it faulted. No C++ object. */
typedef void (*DlgWinHideFn)(void* win, void* dlg);
static int WgHidePod(void* win, void* dlg)
{
    if (kDlgWinHideRva == 0 || g_base == 0 || win == 0) return 0;
    const DlgWinHideFn fn = (DlgWinHideFn)(g_base + (uintptr_t)kDlgWinHideRva);
    __try { fn(win, dlg); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static int WgHideRow() { return (kDlgWinHideRva != 0 && g_base != 0) ? 1 : 0; }

static std::string WgParts(unsigned int m)
{
    std::string s;
    if (m & winguard::kGoneOwner) s += "owner";
    if (m & winguard::kGoneTarget) s += std::string(s.empty() ? "" : ",") + "target";
    if (m & winguard::kGoneShown) s += std::string(s.empty() ? "" : ",") + "storedCharacter";
    return s.empty() ? std::string("none") : s;
}

/* One action on the shown conversation: v = winguard::kEnd ends it, kHide closes the window through its own hide (nothing of
   the Dialogue read), kOwnerGone calls nothing; then the window's stored character is cleared when the window still shows the conversation and that character is gone (shownLive 0). */
static void WgAct(void* win, void* dlg, void* me, void* target, int v, unsigned int gone, int shownLive, const char* when, const char* why)
{
    int ended = -1;
    if (v == winguard::kEnd)
    {
        ended = WgEnd(dlg, me, why); if (ended) ++g_wgEnded; else ++g_wgEndFailed;
        /* endDialogue hides the window only while its widget is visible; a window still holding the conversation is closed
           through its own hide, so the end is not repeated at every safe point */
        if (TkWindowDlg() == dlg && WgHideRow() && WgHidePod(win, dlg)) ++g_wgHidden;
    }
    else
    {
        ++g_wgOwnerGone; g_wgOwnerGoneDlg = dlg;
        if (v == winguard::kHide) { ended = WgHidePod(win, dlg); if (ended) ++g_wgHidden; else ++g_wgHideFailed; }
        else ++g_wgNoHideRow;
    }
    if (gone & winguard::kGoneOwner) ++g_wgGoneOwner;
    if (gone & winguard::kGoneTarget) ++g_wgGoneTarget;
    if (gone & winguard::kGoneShown) ++g_wgGoneShown;
    const int still = (TkWindowDlg() == dlg) ? 1 : 0;
    int cleared = 0;
    if (winguard::ClearShown(still, shownLive)) { cleared = WgClearShownPod(win); if (cleared) ++g_wgShownCleared; }
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((sw_qd = QuietLogDecide(&s_rlWgLogged, "[TALK] window guard", 0, 0)) == kLogGateDrop) return;
    ++g_wgLogged;
    const char* const what = (v == winguard::kHide) ? (ended ? "the window closed through its own hide (the Dialogue, maybe freed with its owner, is not read)"
                                                             : "the window's hide FAULTED")
                           : (v != winguard::kEnd) ? "nothing called (the Dialogue may have been freed with its owner; no DialogueWindowHide row)"
                           : (ended ? "ended through the engine's endDialogue" : "endDialogue FAILED (no address row, or it faulted)");
    char b[200];
    std::sprintf(b, "; window still shows it=%d, stored character cleared=%d; npc uid=%u target uid=%u (logged %lldx of %lld;"
                 " winGuard[...] on the REPORT line)", still, cleared, (v == winguard::kEnd) ? FindSpawnedUid(me) : 0u,
                 (target != 0) ? FindSpawnedUid(target) : 0u, g_wgLogged, kWgLogCap);
    RateLogOut(sw_qd, std::string("[TALK] window guard (") + when + "): the shown conversation's " + WgParts(gone) + " gone - " + what + b);
}

/* MAIN THREAD, AI worker paused (TalkTestDrain at the K2 safe point), every safe point while the window shows a conversation.
   The owner must be a live character whose Dialogue is still this one (TkLiveOwner: address compares); the target hand must
   resolve through the engine's handle registry; the stored character is never read - only compared with the owner, the
   resolved target and the engine's character lists (TkLiveChar). */
static void DlgWinGuard()
{
    void* win = 0; void* dlg = 0;
    if (!WgWindow(&win, &dlg)) { g_wgOwnerGoneDlg = 0; return; }
    void* const me = SayReadPtr(dlg, kDlgMe);
    const int ownerLive = TkLiveOwner(dlg, me);
    int named = -1;
    void* const target = ownerLive ? WgTargetNow(dlg, &named) : 0;
    const int targetLive = (ownerLive && named == 1) ? (target != 0 ? 1 : 0) : -1;
    void* const shown = SayReadPtr(win, kWinShownChar);
    void* const ownerNow = ownerLive ? me : 0;
    const int inLists = (shown != 0 && shown != target && shown != ownerNow) ? TkLiveChar(shown) : 0;
    const int shownLive = winguard::ShownLive(shown, ownerNow, target, inLists);
    const int v = winguard::Verdict(ownerLive, targetLive, shownLive, WgHideRow());
    if (v == winguard::kKeep) { g_wgOwnerGoneDlg = 0; return; }
    if (v == winguard::kOwnerGone && dlg == g_wgOwnerGoneDlg)   /* already counted: only a newly stored gone character is cleared */
    {
        if (winguard::ClearShown(1, shownLive) && WgClearShownPod(win)) ++g_wgShownCleared;
        return;
    }
    WgAct(win, dlg, me, target, v, winguard::GoneMask(ownerLive, targetLive, shownLive), shownLive, "safe point",
          "a character of the shown conversation is gone (window guard)");
}

/* T-978 (owner 1445 a): 1 = this game's conversation window shows a conversation now (TkWindowDlg not 0 and not 'no address');
   hire.cpp's NotMine line reads it (since T-1386 it is no pause vote). Two guarded reads - any thread. */
int TalkWindowOpenNow()
{
    return talkonewin::ShownReal(TkWindowDlg());
}

/* Before this mod removes character c (DestroyLocalObject, the duplicate removal): a conversation the window shows whose
   owner, target or stored character is c ends first, while c still exists. MAIN THREAD; elsewhere nothing is done. */
/* T-978 A: the engine destroyed obj (spawn.cpp NotifyDespawn, MAIN THREAD): a frozen NPC at that address loses its hold by address. */
void TalkFreezeForgetObject(const void* obj)
{
    if (obj != 0 && ((g_frz.set && obj == g_frz.npc) || OwFwdHolds(obj))) OwFrzRoad(talkonewin::kRelDestroyed, 0, obj);   /* the window's slot and the forwarded ones */
}

/* T-978 A: the world is torn down - leaving to the title, or another load (store.cpp, beside AiSpikeWorldTeardown, MAIN THREAD): the
   slots are forgotten (the window's and the forwarded ones) - the teardown frees every hold, and the next world may reuse the
   address. D's held click is forgotten too, and B2's queued talk, its start record and the refused opens still to end (review
   2026-11-03: they name characters and Dialogues of the freed world). */
void TalkFreezeWorldTeardown()
{
    ::InterlockedExchange(&g_frzAsk, 0);
    ::InterlockedExchangePointer(&g_frzAskDlg, 0);
    OwFrzRoad(talkonewin::kRelTeardown, 0, 0);
    g_owHeld.last = 0; g_owHeld.armed = 0; g_owHeld.upSteps = 0;
    OwQueueForget();
    for (int k = 0; k < kOwEndLaterSlots; ++k) { g_owEndLater[k].dlg = 0; g_owEndLater[k].me = 0; }
    g_bhWin.set = 0; g_bhWin.dlg = 0; g_bhWin.wrote = 0;   /* T-978 BUBBLE: an address may be reused by the next world */
    for (int k = 0; k < kFrzFwdSlots; ++k) { g_bhFwd[k].set = 0; g_bhFwd[k].dlg = 0; g_bhFwd[k].wrote = 0; }
}

void TalkWindowBeforeRemove(void* c)
{
    if (c == 0 || SayOnMainThread() == 0) return;
    void* win = 0; void* dlg = 0;
    if (!WgWindow(&win, &dlg)) return;
    void* const me = SayReadPtr(dlg, kDlgMe);
    void* const shown = SayReadPtr(win, kWinShownChar);
    const int ownerHere = (me != 0 && TkDialogueOf(me) == dlg && (me == c || TkLiveChar(me))) ? 1 : 0;
    int named = -1;
    void* const target = ownerHere ? WgTargetNow(dlg, &named) : 0;
    if (!winguard::EndBeforeRemove(c, me, target, shown)) return;
    ++g_wgBeforeRemove;
    const unsigned int gone = (me == c ? (unsigned int)winguard::kGoneOwner : 0u) | (target == c ? (unsigned int)winguard::kGoneTarget : 0u)
                            | (shown == c ? (unsigned int)winguard::kGoneShown : 0u);
    WgAct(win, dlg, me, target, winguard::RemoveVerdict(ownerHere, WgHideRow()), gone, (shown == c) ? 0 : -1,
          "before this mod removes the character", "a character of the shown conversation is being removed by this mod (window guard)");
}
int TalkWindowHolds(void* c)
{
    if (c == 0) return 0;
    if (SayOnMainThread() == 0) return -1;
    void* win = 0; void* dlg = 0;
    if (!WgWindow(&win, &dlg)) return 0;
    void* const me = SayReadPtr(dlg, kDlgMe);
    void* const shown = SayReadPtr(win, kWinShownChar);
    const int ownerHere = (me != 0 && TkDialogueOf(me) == dlg && (me == c || TkLiveChar(me))) ? 1 : 0;
    int named = -1;
    void* const target = ownerHere ? WgTargetNow(dlg, &named) : 0;
    return winguard::EndBeforeRemove(c, me, target, shown) != 0 ? 1 : 0;
}

/* T-1230: THE TRADE WINDOW NEVER CALLS THROUGH A FREED TRADER (the rule: src/common/tradewinguard.h). The trade window's per-frame
   update calls through the trader its ShopTrader keeps (+0xC0); in a session the window does not pause the game, and the game's
   own area unload can destroy that trader (a copy of another game's character) while the window shows it (run T1965).
   TradeWindowBeforeDestroy closes the window when GameWorld::destroy is about to destroy that trader (before the free);
   TradeWinGuard (each safe point, beside DlgWinGuard) is the backstop: the trader is checked by ADDRESS against this mod's
   registry and the engine's character lists (TkLiveChar - the same test DlgWinGuard makes of the window's stored character), never
   read, and a trader in neither closes the window. The close: items.cpp ItTradeWinClose (before the free the cursor item is put back
   first; on the backstop road it is left to the close's own put-back; then the engine's closeAllInventories). One line per close.
   MAIN THREAD. */
int ItTradeWinRead(void** st, void** trader, int* facade, int* busy);   /* items.cpp (declared in items.h) */
int ItTradeWinClose(int putBack, int* cursorRoad, int* cursorBack);
std::string ItTradeWinCounts();
static long long g_twgClosed = 0, g_twgCloseFailed = 0, g_twgUnload = 0, g_twgEngineRemoval = 0, g_twgModRemoval = 0, g_twgBackstop = 0;
static long long g_twgCursorBack = 0, g_twgCursorKept = 0, g_twgLogged = 0;
static volatile LONG64 g_twgWaited = 0;          /* the trader doomed while the moment was wrong (off the main thread / inside a window change) */
static const long long kTwgLogCap = 200;         /* a close is rare: the first 200 are logged, the rest only counted */
static void* g_twgSeenTrader = 0;                /* the open window's trader last seen live at a check (an address, never read) */
static unsigned int g_twgSeenUid = 0;            /* ... and its uid then - the line's uid once the trader is gone */
static int g_twgIn = 0;                          /* inside a close: a destroy the close itself causes acts on nothing */

static const char* TwgRoadName(int road)
{
    return (road == tradewinguard::kRoadUnload) ? "the game's area unload is destroying the trader"
         : (road == tradewinguard::kRoadEngineRemoval) ? "the game is destroying the trader"
         : (road == tradewinguard::kRoadModRemoval) ? "this mod is removing the trader"
         : "backstop check: the trader is in neither this mod's registry nor the engine's character lists";
}

static void TwgClose(int road, unsigned int uid, const char* reason)
{
    int cur = tradewinguard::kCurNone, back = -1;
    g_twgIn = 1;
    const int closed = ItTradeWinClose((road == tradewinguard::kRoadBackstop) ? 0 : 1, &cur, &back);   /* review fold 2: no put-back of ours once the trader may be freed */
    g_twgIn = 0;
    if (closed) ++g_twgClosed; else ++g_twgCloseFailed;
    if (road == tradewinguard::kRoadUnload) ++g_twgUnload;
    else if (road == tradewinguard::kRoadEngineRemoval) ++g_twgEngineRemoval;
    else if (road == tradewinguard::kRoadModRemoval) ++g_twgModRemoval;
    else ++g_twgBackstop;
    if (back == 1) ++g_twgCursorBack; else if (back == 0) ++g_twgCursorKept;
    g_twgSeenTrader = 0; g_twgSeenUid = 0;
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((sw_qd = QuietLogDecide(&s_rlTwgLogged, "[SHOP] trade window guard", 0, 0)) == kLogGateDrop) return;
    ++g_twgLogged;
    const char* const curText = (cur == tradewinguard::kCurNone) ? "none held"
                              : (back == 1) ? ((cur == tradewinguard::kCurShopCopy) ? "returned (the shop's copy, back to the shop unbought, under the shop guard)"
                                                                                    : "returned (put back to the window it came from)")
                              : (back == -2) ? "left to closeAllInventories' own put-back (the backstop road: the trader may already be freed)"
                              : "NOT returned (still on the cursor after the put-back - the close puts it back again or destroys it)";
    char b[512];
    std::sprintf(b, " - the window %s; trader uid=%u; cursor item: %s (logged %lldx of %lld; tradeWinGuard[...] on the talk REPORT line)",
                 closed ? "closed through closeAllInventories" : "close FAILED (no CloseInventories row, or it faulted)", uid, curText,
                 g_twgLogged, kTwgLogCap);
    RateLogOut(sw_qd, std::string("[SHOP] trade window guard: ") + TwgRoadName(road)
             + ((reason != 0 && reason[0] != 0) ? std::string(" (reason='") + reason + "')" : std::string()) + b);
}

/* MAIN THREAD, AI worker paused (TalkTestDrain at the K2 safe point), every safe point while a trade window is open. */
static void TradeWinGuard()
{
    if (g_twgIn != 0 || EngineWritesBlocked()) return;
    void* st = 0; void* tr = 0;
    int facade = -1, busy = 0;
    if (!ItTradeWinRead(&st, &tr, &facade, &busy)) { g_twgSeenTrader = 0; g_twgSeenUid = 0; return; }
    const int live = (tr != 0 && TkLiveChar(tr)) ? 1 : 0;
    if (live == 1 && tr != g_twgSeenTrader) { g_twgSeenTrader = tr; g_twgSeenUid = FindSpawnedUid(tr); }
    const int v = tradewinguard::Verdict(1, facade, live, busy);
    if (v == tradewinguard::kKeep) return;
    if (v == tradewinguard::kWait) { ::InterlockedIncrement64(&g_twgWaited); return; }
    TwgClose(tradewinguard::kRoadBackstop, (tr != 0 && tr == g_twgSeenTrader) ? g_twgSeenUid : 0u, 0);
}

void TradeWindowBeforeDestroy(void* obj, int unload, int modRemoval, const char* reason)
{
    if (obj == 0 || g_twgIn != 0) return;
    void* st = 0; void* tr = 0;
    int facade = -1, busy = 0;
    if (!ItTradeWinRead(&st, &tr, &facade, &busy) || tr != obj) return;   /* the common case: no window, or another object */
    const int onMain = SayOnMainThread();
    /* review fold 3: EngineWritesBlocked is NOT a reason to wait here - waiting turns a close before the free into one after it. The
       engine's world teardown is no case of it: TeardownBroadcast -> ItemsWorldTeardown clears the record before the engine frees
       anything (store.cpp detour_worldTeardown / detour_resetGame), so ItTradeWinRead answers 0 above. */
    const int v = tradewinguard::BeforeDestroy(1, facade, obj, tr, onMain, (busy != 0) ? 1 : 0);
    if (v == tradewinguard::kKeep) return;
    if (v == tradewinguard::kWait) { ::InterlockedIncrement64(&g_twgWaited); return; }
    unsigned int uid = FindSpawnedUid(obj);
    if (uid == 0 && obj == g_twgSeenTrader) uid = g_twgSeenUid;
    TwgClose(tradewinguard::DestroyRoad(unload, modRemoval), uid, reason);
}

static std::string TradeWinGuardCountsString()
{
    char b[300];
    std::sprintf(b, " tradeWinGuard[closed,closeFailed,unload,engineRemoval,modRemoval,backstop,waited,cursorBack,cursorKept]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld",
                 g_twgClosed, g_twgCloseFailed, g_twgUnload, g_twgEngineRemoval, g_twgModRemoval, g_twgBackstop, (long long)g_twgWaited,
                 g_twgCursorBack, g_twgCursorKept);
    return std::string(b) + " tradeWinRecord[recorded,noShop,closedByEngine]=" + ItTradeWinCounts();
}

static std::string WinGuardCountsString()
{
    char b[360];
    std::sprintf(b, " winGuard[ended,endFailed,ownerGone,hidden,hideFailed,noHideRow,storedCleared,goneOwner,goneTarget,goneStored,"
                 "beforeRemove]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld",
                 g_wgEnded, g_wgEndFailed, g_wgOwnerGone, g_wgHidden, g_wgHideFailed, g_wgNoHideRow, g_wgShownCleared, g_wgGoneOwner,
                 g_wgGoneTarget, g_wgGoneShown, g_wgBeforeRemove);
    return std::string(b) + TradeWinGuardCountsString();   /* T-1230 */
}

/* ANOTHER ROAD FROM THE AI THREAD TO A WINDOW (log-only, nothing changed). Dialogue::sendEvent -> startConversation 0x683500 ->
   sayLine 0x682F10 -> _doActions 0x67FAD0 runs a line's actions on the thread that said it. Some actions build or open a window
   there: 0x29 / 0x2A / 0x2B / 0x30 build a popup (0x729D50 -> 0x729540, which renders a portrait through 0x413330), 0x1 (trade)
   opens the trade window (0x951620), 0xB (character editor) goes 0x7F2AD0 -> 0x6E2FA0. TalkNoteOffMainActs (hire.cpp
   detour_doActions, off the main thread only, before the original runs) counts each such line per action type and keeps the
   first kOffActLogCap of them for OffMainActsDrain to log at the safe point. ANY THREAD: guarded reads, Interlocked ops, no
   lock, no allocation, no log; the thread's last error kept. Whether the line then runs is decided after it (a copy's does not). */
const int kOffActKinds = 6;
const int kOffActTypes[kOffActKinds] = { 0x1, 0xB, 0x29, 0x2A, 0x2B, 0x30 };
const int kOffActLogCap = 8;
const int kOffActSidCap = 64;
struct OffActNote
{
    volatile LONG ready;          /* 1 once every field below is written (written last) */
    int logged;                   /* MAIN THREAD */
    unsigned int mask;            /* bit k = the line carries kOffActTypes[k] */
    int hadWho;                   /* 1 = hand holds the speaking character's handle words */
    unsigned int hand[5];         /* type, container, containerStamp, index, serial */
    int sidLen;                   /* -1 unreadable */
    char sid[kOffActSidCap + 1];
};
static volatile LONG64 g_offActLines = 0;                  /* lines run off the main thread carrying one of the types */
static volatile LONG64 g_offActByType[kOffActKinds] = { 0 };   /* ... per type (a line counts once per type it carries) */
static volatile LONG64 g_offActUnread = 0;                 /* lines run off the main thread whose action list did not read */
static volatile LONG g_offActNoteN = 0;                    /* notes claimed (may pass the cap; only the first kOffActLogCap are kept) */
static OffActNote g_offActNotes[kOffActLogCap];

void TalkNoteOffMainActs(void* dlg, void* line)
{
    if (line == 0) return;
    const DWORD le = ::GetLastError();
    int types[32], values[32], items = 0;
    const int n = TkLineActsPod(line, types, values, 32, &items);
#ifdef SW_DEV_BUILD
// PROBE-START: P214
    P214NoteOffAct18(dlg, line, types, n);   /* log only: a line carrying act 18 run off the main thread */
// PROBE-END: P214
#endif
    if (n < 0) { ::InterlockedIncrement64(&g_offActUnread); ::SetLastError(le); return; }
    unsigned int mask = 0;
    for (int i = 0; i < n; ++i)
        for (int k = 0; k < kOffActKinds; ++k)
            if (types[i] == kOffActTypes[k]) mask |= (1u << k);
    if (mask == 0) { ::SetLastError(le); return; }
    ::InterlockedIncrement64(&g_offActLines);
    for (int k = 0; k < kOffActKinds; ++k) if (mask & (1u << k)) ::InterlockedIncrement64(&g_offActByType[k]);
    const LONG at = ::InterlockedIncrement(&g_offActNoteN) - 1;
    if (at >= 0 && at < kOffActLogCap)
    {
        OffActNote& e = g_offActNotes[at];
        e.mask = mask;
        e.hadWho = 0;
        void* const me = (dlg != 0) ? SayReadPtr(dlg, kDlgMe) : 0;
        unsigned int w7[7];
        if (me != 0 && CrimeReadHandFields((::Character*)me, w7) != 0 && (w7[5] != 0 || w7[6] != 0))
        {
            for (int i = 0; i < 5; ++i) e.hand[i] = w7[2 + i];
            e.hadWho = 1;
        }
        e.sidLen = TkLineSidPod(line, e.sid, kOffActSidCap);
        e.sid[(e.sidLen > 0) ? e.sidLen : 0] = 0;
        ::InterlockedExchange(&e.ready, 1);
    }
    ::SetLastError(le);
}

/* MAIN THREAD, AI worker paused (TalkTestDrain): logs each kept note once, the speaking NPC found again through its handle. */
static void OffMainActsDrain()
{
    for (int i = 0; i < kOffActLogCap; ++i)
    {
        OffActNote& e = g_offActNotes[i];
        if (e.ready != 1 || e.logged) continue;
        e.logged = 1;
        std::string acts;
        for (int k = 0; k < kOffActKinds; ++k)
        {
            if (!(e.mask & (1u << k))) continue;
            char t[8];
            std::sprintf(t, "0x%X", (unsigned)kOffActTypes[k]);
            acts += (acts.empty() ? "" : ",") + std::string(t);
        }
        unsigned int uid = 0;
        if (e.hadWho)
        {
            const ::hand hd(e.hand[3] /*index*/, e.hand[4] /*serial*/, (itemType)e.hand[0] /*type*/, e.hand[1] /*container*/, e.hand[2] /*containerStamp*/);
            void* const c = P114HandChar(&hd);
            if (c != 0 && SayPlausiblePtr(c) != 0) uid = FindSpawnedUid(c);
        }
        char b[200];
        std::sprintf(b, " npc uid=%u (logged %dx of %d; offMainActs[...] on the REPORT line)", uid, i + 1, kOffActLogCap);
        DebugLog("[TALK] off-main line acts=[" + acts + "] line=" + (e.sidLen > 0 ? std::string(e.sid) : std::string("?"))
                 + " came up on a thread other than the main one;" + b);
    }
}

std::string OffMainActsCountsString()
{
    char b[300];
    std::sprintf(b, " offMainActs[lines,0x1,0xB,0x29,0x2A,0x2B,0x30,unread]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld",
                 (long long)g_offActLines, (long long)g_offActByType[0], (long long)g_offActByType[1], (long long)g_offActByType[2],
                 (long long)g_offActByType[3], (long long)g_offActByType[4], (long long)g_offActByType[5], (long long)g_offActUnread);
    return std::string(b);
}

/* A COPY'S OWN LINE CHANGES NOTHING ABOUT THE COPY HERE (coopsay::CopyLineDecide, src/common/saywire.h; the actions that still run:
   cooptalk::TalkCopyLineKeeps, talkwire.h). TalkCopyLineRefused: hire.cpp CopyLineHandled, after every other road and before the
   engine's own _doActions, on the thread that runs the line (a copy's own talk mostly runs on the AI thread). ANY THREAD: guarded
   reads, address compares (FindSpawnedUid), lock-free tables and Interlocked ops - no lock, no allocation, no log; the thread's last
   error kept.
   What the line does to a listener this game runs comes from the speaker's own game (THE LISTENER'S PART, below).
   THE KEPT PART. Its actions of TalkCopyLineKeeps stay in a private copy of the line, and the caller runs the engine's own _doActions on
   it once, at once, on the same thread. Everything else is emptied: the items, the faction effects, the lock lists, the campaign trigger,
   the crowd trigger, the interrupt line, and the GameData the tail call 0x2732F0 looks 'change AI' and 'AI contract' up in
   (g_copyLineNoAi).
   A refusal goes as plain values onto a ring that CopyLineDrain empties at the safe point; a full ring loses the log line only
   (noteLost): the line is refused and its kept part run either way. The engine does not end a conversation because its line did
   nothing, so the drain also hands the conversation to CopyOwnEndDrain (the same safe point), which ends it unless a bubble shows or a
   talk of this game's player holds it. */
const int kCopyLineRing = 64;   /* a power of two */
const int kCopyLineActs = 8;    /* actions kept for the log line */
struct CopyLineNote
{
    volatile LONG state;          /* 0 free, 1 being written, 2 ready */
    void* dlg; void* me;          /* compared by CopyOwnEndDrain with live objects before anything is read through them */
    unsigned int uid;
    int ev, offMain, n;           /* n: the line's actions, the first kCopyLineActs kept */
    int types[kCopyLineActs], values[kCopyLineActs];
    int fighting;                 /* the copy's combat mode when the line came up: 1 on, 0 off, -1 unreadable */
    unsigned int listener;        /* the listener's uid, 0 none */
    int listenerMine, nKeep;      /* nKeep: the kept actions that ran here */
};
static CopyLineNote g_copyLineRing[kCopyLineRing];
static volatile LONG g_copyLineHead = 0;
static volatile LONG64 g_copyLineBy[coopsay::kCopyLineAnswers] = { 0 };   /* lines asked, by CopyLineDecide's answer */
static volatile LONG64 g_copyLineOffMain = 0, g_copyLineNoteLost = 0, g_copyLinePart = 0, g_copyLinePartFault = 0;
const size_t kCopyLineSpeakers = 4096;   /* speakers counted for the log limit; when full the counts start again */
static std::map<unsigned int, long long> g_copyLineSpeaker;   /* MAIN THREAD: uid -> refusals logged or held back */

/* A GameData as 0x2732F0 and 0x272700 read it: only the reference table at +0x2B8 (its size at +0x2D8), and with size 0 the lookup
   0x6A550 answers "none" before it touches a bucket (Read, its first compare). All zero, never written. */
__declspec(align(16)) static char g_copyLineNoAi[0x400];
const size_t kTkLineGameData = 0x1D8;

/* The copies nobody this game can reach runs (net::UidRunnerReachable), so that any thread can ask. Usually empty; every copy while
   no road is open. MAIN THREAD writes (CopyRunnerTick). */
static coopown::OwnedMirror g_copyNoRunner;
static std::set<unsigned int> g_copyNoRunnerSet;
const DWORD kCopyRunnerMs = 1000;

static void TalkPartOutage(const char* why);   /* below, 'THE LISTENER'S PART' */
/* MAIN THREAD, every kCopyRunnerMs at the safe point: the table above brought up to date. A copy made since the last pass counts as
   having a runner (its spawn message named one). */
static void CopyRunnerTick()
{
    static DWORD last = 0;
    static int road = -1;
    static DWORD openedAt = 0;   /* the road opened then and the outage's notes still stand; 0 = none to drop */
    const DWORD now = ::GetTickCount();
    const int roadNow = net::TalkRoadOpen() ? 1 : 0;
    if (last != 0 && roadNow == road && (DWORD)(now - last) < kCopyRunnerMs) return;   /* a road that opened or closed is taken in at once */
    if (road == 1 && roadNow == 0) { TalkPartOutage("the road to the other games closed"); openedAt = 0; }
    if (road != 1 && roadNow == 1) openedAt = now != 0 ? now : 1;
    if (openedAt != 0 && (DWORD)(now - openedAt) >= cooptalk::kTalkOwnRunKeepMs) { TalkPartOutage("the outage is over and its late parts have come"); openedAt = 0; }
    road = roadNow;
    last = now != 0 ? now : 1;
    std::set<unsigned int> next;
    const int cap = MirrorCapacity();
    for (int i = 0; i < cap; ++i)
    {
        unsigned int u = 0; ::Character* c = 0;
        if (!MirrorSlot(i, &u, &c) || u == 0 || net::IsUidMine(u)) continue;
        if (!net::UidRunnerReachable(u)) next.insert(u);
    }
    for (std::set<unsigned int>::const_iterator it = g_copyNoRunnerSet.begin(); it != g_copyNoRunnerSet.end(); ++it)
        if (next.find(*it) == next.end()) coopown::OwnedMirrorErase(&g_copyNoRunner, *it);
    for (std::set<unsigned int>::const_iterator it = next.begin(); it != next.end(); ++it)
        if (g_copyNoRunnerSet.find(*it) == g_copyNoRunnerSet.end()) coopown::OwnedMirrorInsert(&g_copyNoRunner, *it);
    g_copyNoRunnerSet.swap(next);
    if (!coopown::OwnedMirrorNeedsRebuild(&g_copyNoRunner)) return;
    coopown::OwnedTable* const t = coopown::OwnedMirrorRebuildBegin(&g_copyNoRunner);
    for (std::set<unsigned int>::const_iterator it = g_copyNoRunnerSet.begin(); it != g_copyNoRunnerSet.end(); ++it)
        coopown::OwnedMirrorRebuildAdd(&g_copyNoRunner, t, *it);
    coopown::OwnedMirrorRebuildPublish(&g_copyNoRunner, t);
}

/* The conversations of events this game raised on a copy on purpose (TalkCopyEventRunsHere). ANY THREAD: dlg is taken off first and
   put on last, and a reader reads it on both sides of the other two fields. */
struct CopyEventMark { PVOID volatile dlg; volatile LONG ev; volatile LONG atMs; };
const int kCopyEventMarks = 16;   /* a power of two; the oldest is written over */
static CopyEventMark g_copyEventMark[kCopyEventMarks];
static volatile LONG g_copyEventMarkAt = 0;

void TalkCopyEventRunsHere(void* dlg, int ev)
{
    if (dlg == 0) return;
    CopyEventMark& m = g_copyEventMark[(unsigned long)::InterlockedIncrement(&g_copyEventMarkAt) & (unsigned long)(kCopyEventMarks - 1)];
    ::InterlockedExchangePointer(&m.dlg, 0);
    ::InterlockedExchange(&m.ev, (LONG)ev);
    ::InterlockedExchange(&m.atMs, (LONG)::GetTickCount());
    ::InterlockedExchangePointer(&m.dlg, dlg);
}

static int CopyEventMarked(void* dlg, int ev)
{
    const unsigned int now = (unsigned int)::GetTickCount();
    for (int i = 0; i < kCopyEventMarks; ++i)
    {
        CopyEventMark& m = g_copyEventMark[i];
        if (m.dlg != dlg) continue;
        const int markEv = (int)m.ev;
        const unsigned int at = (unsigned int)m.atMs;
        if (m.dlg == dlg && coopsay::CopyEventLocalLive(markEv, ev, at, now)) return 1;
    }
    return 0;
}

/* the conversation's event (+0x188): 1 read, 0 not. No C++ object. */
static int CopyLineEventPod(const void* dlg, int* ev)
{
    __try { *ev = *(const int*)((const char*)dlg + kDlgConvEvent); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* The character _doActions acts on (67fad0:280-365): the conversation's target hand (+0x158, type 1 a character); when that is the
   speaker itself, the conversation's starter (+0x2A0). 0 none. No C++ object. */
static void* CopyLineListenerPod(const void* dlg, const void* me)
{
    __try
    {
        const char* const D = (const char*)dlg;
        if (*(const int*)(D + kDlgTargetHand + 8) != 1) return 0;
        void* t = (void*)((const ::hand*)(D + kDlgTargetHand))->getCharacter();
        if (t != 0 && t == me && *(const int*)(D + 0x2A0 + 8) == 1)
        {
            void* const s = (void*)((const ::hand*)(D + 0x2A0))->getCharacter();
            if (s != 0) t = s;
        }
        return t;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* part->line = the line with only the kept actions, and its items and faction effects when own (what it does to a listener this game
   runs). The shared line is only read. 1 filled, 0 the line did not read. No C++ object. */
static int CopyLinePartPod(const void* line, TalkCopyPart* part, unsigned int nKeep, int own)
{
    typedef char kPartHoldsALine[(sizeof(part->line) == kTkLineSize) ? 1 : -1];
    typedef char kPartHoldsTheActions[(sizeof(part->keep) / sizeof(part->keep[0]) >= cooptalk::kTalkMaxActs) ? 1 : -1];
    __try
    {
        char* const C = part->line;
        std::memcpy(C, line, kTkLineSize);
        *(unsigned int*)(C + 0x210) = nKeep;
        *(void**)(C + 0x218) = (void*)part->keep;
        if (!own) { *(unsigned int*)(C + 0xB0) = 0; *(unsigned long long*)(C + 0x2F0) = 0; }
        *(unsigned int*)(C + 0x288) = 0; *(unsigned int*)(C + 0x2A0) = 0; *(unsigned int*)(C + 0x2B8) = 0;
        *(void**)(C + 0x2C8) = 0; *(void**)(C + 0x310) = 0; *(unsigned long long*)(C + 0x28) = 0;
        *(void**)(C + kTkLineGameData) = (void*)g_copyLineNoAi;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* own->line = the line without what it does to the listener: the actions own->keep[0..nKeep), no items, no faction effects; everything
   else of it (lock lists, triggers, 'change AI') stays the line's. 1 filled, 0 the line did not read. No C++ object. */
static int TalkOwnLinePod(const void* line, TalkCopyPart* own, unsigned int nKeep)
{
    __try
    {
        char* const C = own->line;
        std::memcpy(C, line, kTkLineSize);
        *(unsigned int*)(C + 0x210) = nKeep;
        *(void**)(C + 0x218) = (void*)own->keep;
        *(unsigned int*)(C + 0xB0) = 0; *(unsigned long long*)(C + 0x2F0) = 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* THE LISTENER'S PART (src/common/talkpart.h). Two kinds of notes leave the thread that runs a line and are taken up at the safe point
   (TalkPartDrain): what a line of this game's own speaker does to a listener another game runs, and a line a copy's talk ran whole here
   that did something to this game's own character. ANY THREAD: plain values, the item's and faction's records (game data, never freed), no
   lock, no allocation, no log. */
const int kPartRing = 64;
const int kPartNoteSend = 1, kPartNoteOwnRun = 2;
struct TalkPartNote
{
    volatile LONG state;   /* 0 free, 1 being written, 2 ready */
    LONG ticket;           /* the order the lines ran in */
    int kind;
    unsigned int speaker, listener;
    int player, ev, offMain, sidLen;
    TkLineView v;          /* the part only: its actions, items and faction effects */
    char sid[cooptalk::kTalkMaxId + 1];
};
static TalkPartNote g_partRing[kPartRing];
static volatile LONG g_partTicket = 0;
static volatile LONG64 g_partRingFull = 0, g_partUnread = 0;

/* the line's part for its listener: 0 none, else its number of actions, items and faction effects */
static int TalkPartOf(const TkLineView& v, TkLineView* out)
{
    const int hires = cooptalk::TalkLineHires(v.types, v.n);
    *out = v;
    out->n = 0;
    for (int i = 0; i < v.n; ++i)
        if (cooptalk::TalkPartTakes(v.types[i], hires))
        { out->types[out->n] = v.types[i]; out->values[out->n] = v.values[i]; out->acts[out->n] = v.acts[i]; ++out->n; }
    return out->n + out->nItems + out->nRels;
}

/* 1 noted, 0 no free place */
static int TalkPartNoteAdd(int kind, unsigned int speaker, unsigned int listener, int player, int ev, const void* line, const TkLineView& part)
{
    for (int i = 0; i < kPartRing; ++i)
    {
        TalkPartNote& e = g_partRing[i];
        if (::InterlockedCompareExchange(&e.state, 1, 0) != 0) continue;
        e.ticket = ::InterlockedIncrement(&g_partTicket);
        e.kind = kind; e.speaker = speaker; e.listener = listener; e.player = player; e.ev = (ev >= 0 && ev <= 255) ? ev : 255;
        e.offMain = (SayOnMainThread() == 0) ? 1 : 0;
        e.v = part;
        e.sidLen = TkLineSidPod(line, e.sid, (int)cooptalk::kTalkMaxId);
        ::InterlockedExchange(&e.state, 2);   /* a full barrier: the fields above are visible before 'ready' */
        return 1;
    }
    ::InterlockedIncrement64(&g_partRingFull);
    return 0;
}

bool TalkListenerPartTaken(void* dlg, void* line, TalkCopyPart* own)
{
    if (dlg == 0 || line == 0) return false;
    const DWORD le = ::GetLastError();
    bool taken = false;
    TkLineView v, part;
    v.n = 0; v.nItems = 0; v.nRels = 0;
    if (TkLineViewPod(line, &v) < 0) ::InterlockedIncrement64(&g_partUnread);
    else if (TalkPartOf(v, &part) != 0)
    {
        void* const me = SayReadPtr(dlg, kDlgMe);
        const unsigned int uid = (me != 0) ? FindSpawnedUid(me) : 0u;
        void* const to = (uid != 0 && net::IsUidMineAnyThread(uid)) ? CopyLineListenerPod(dlg, me) : 0;
        const unsigned int tu = (to != 0) ? FindSpawnedUid(to) : 0u;
        if (tu != 0 && !net::IsUidMineAnyThread(tu))   /* wrong only for a moment (an inexact table): the safe point then runs the part here */
        {
            const int hires = cooptalk::TalkLineHires(v.types, v.n);
            unsigned int nKeep = 0;
            for (int i = 0; i < v.n; ++i)
                if (!cooptalk::TalkPartTakes(v.types[i], hires) || cooptalk::TalkPartAlsoHere(v.types[i])) own->keep[nKeep++] = v.acts[i];
            int ev = 0;
            if (!CopyLineEventPod(dlg, &ev)) ev = 255;
            if (TalkOwnLinePod(line, own, nKeep))
                taken = TalkPartNoteAdd(kPartNoteSend, uid, tu, TalkPlayerCharacter(to) == 1 ? 1 : 0, ev, line, part) != 0;   /* no place: the line runs whole, counted */
        }
    }
    ::SetLastError(le);
    return taken;
}

bool TalkCopyLineRefused(void* dlg, void* line, TalkCopyPart* part)
{
    part->run = 0;
    if (dlg == 0 || line == 0) return false;
    const DWORD le = ::GetLastError();
    void* const me = SayReadPtr(dlg, kDlgMe);
    const unsigned int uid = (me != 0) ? FindSpawnedUid(me) : 0u;
    const int mine = (uid != 0 && net::IsUidMineAnyThread(uid)) ? 1 : 0;
    int ev = 0, evRead = 0, exact = 0, noRunner = 0, local = 0, n = -1;
    TkLineView v;
    v.n = 0; v.nItems = 0; v.nRels = 0;
    if (uid != 0 && !mine)
    {
        exact = net::OwnedMirrorExactAnyThread() ? 1 : 0;
        evRead = CopyLineEventPod(dlg, &ev);
        noRunner = coopown::OwnedMirrorHas(&g_copyNoRunner, uid) ? 1 : 0;
        local = CopyEventMarked(dlg, ev);
        n = TkLineViewPod(line, &v);
    }
    const int what = coopsay::CopyLineDecide(uid, mine, exact, evRead, ev, n >= 0 ? 1 : 0, noRunner, local);
    ::InterlockedIncrement64(&g_copyLineBy[what]);
    const int whole = (n >= 0 && (what == coopsay::kCopyLineNoRunner || what == coopsay::kCopyLineUnsure)) ? 1 : 0;   /* it runs whole here though the speaker is not known to be ours */
    if (what != coopsay::kCopyLineRefuse && !whole) { ::SetLastError(le); return false; }
    void* const to = CopyLineListenerPod(dlg, me);
    const unsigned int tu = (to != 0) ? FindSpawnedUid(to) : 0u;
    const int toMine = (tu != 0 && net::IsUidMineAnyThread(tu)) ? 1 : 0;
    if (whole)
    {
        TkLineView lp;
        if (toMine && TalkPartOf(v, &lp) != 0) TalkPartNoteAdd(kPartNoteOwnRun, uid, tu, 1, evRead ? ev : 255, line, lp);
        ::SetLastError(le);
        return false;
    }
    unsigned int nKeep = 0;
    for (int i = 0; i < v.n; ++i) if (cooptalk::TalkCopyLineKeeps(v.types[i])) part->keep[nKeep++] = v.acts[i];
    if (nKeep != 0)
    {
        part->run = CopyLinePartPod(line, part, nKeep, 0);
        ::InterlockedIncrement64(part->run ? &g_copyLinePart : &g_copyLinePartFault);
    }
    const int offMain = (SayOnMainThread() == 0) ? 1 : 0;
    if (offMain) ::InterlockedIncrement64(&g_copyLineOffMain);
    const unsigned long slot = (unsigned long)::InterlockedIncrement(&g_copyLineHead) & (unsigned long)(kCopyLineRing - 1);
    CopyLineNote& e = g_copyLineRing[slot];
    if (::InterlockedCompareExchange(&e.state, 1, 0) != 0) ::InterlockedIncrement64(&g_copyLineNoteLost);
    else
    {
        e.dlg = dlg; e.me = me; e.uid = uid; e.ev = ev; e.offMain = offMain; e.n = v.n;
        for (int i = 0; i < v.n && i < kCopyLineActs; ++i) { e.types[i] = v.types[i]; e.values[i] = v.values[i]; }
        e.fighting = CombatModeNowAnyThread(me);
        e.listener = tu; e.listenerMine = toMine;
        e.nKeep = part->run ? (int)nKeep : 0;
        ::InterlockedExchange(&e.state, 2);   /* a full barrier: the fields above are visible before 'ready' */
    }
    ::SetLastError(le);
    return true;
}

/* MAIN THREAD, AI worker paused (TalkTestDrain, between TalkOffDrain and CopyOwnEndDrain): each refused line's conversation queued to
   be ended, and one log line - per speaker the first 5, then every 100th. No pointer of a note is read here. */
static void CopyLineDrain()
{
    for (int i = 0; i < kCopyLineRing; ++i)
    {
        CopyLineNote& e = g_copyLineRing[i];
        if (::InterlockedCompareExchange(&e.state, 2, 2) != 2) continue;
        void* const dlg = e.dlg;
        void* const me = e.me;
        const unsigned int uid = e.uid, listener = e.listener;
        const int ev = e.ev, offMain = e.offMain, n = e.n, fighting = e.fighting, toMine = e.listenerMine;
        const int nKeep = e.nKeep;
        std::string acts, kept;
        for (int k = 0; k < n && k < kCopyLineActs; ++k)
        {
            const std::string one = TkI(e.types[k]) + ":" + TkI(e.values[k]);
            acts += (k ? "," : "") + one;
            if (nKeep > 0 && cooptalk::TalkCopyLineKeeps(e.types[k])) kept += (kept.empty() ? "" : ",") + one;
        }
        ::InterlockedExchange(&e.state, 0);
        CopyOwnQueueIfNew(dlg, me, uid, ev);
        if (g_copyLineSpeaker.size() >= kCopyLineSpeakers && g_copyLineSpeaker.find(uid) == g_copyLineSpeaker.end()) g_copyLineSpeaker.clear();
        const long long nth = ++g_copyLineSpeaker[uid];
        if (!cooptalk::TalkLogNthDue(nth)) continue;
        char b[160];
        std::sprintf(b, "[TALK] copy line REFUSED uid=%u ev=0x%X acts=[", uid, (unsigned int)ev);
        const std::string ran = ((nKeep > 0) ? "ran here for listener uid=" + TkU(listener) + ": acts=[" + kept + "] of " + TkI(nKeep) + ", nothing else of the line"
                                             : std::string("nothing of the line runs here"))
            + (toMine ? "; what it does to our uid=" + TkU(listener) + " comes from the speaker's game" : std::string());
        DebugLog(std::string(b) + acts + "] of " + TkI(n) + " offThread=" + TkI(offMain) + " fighting=" + TkI(fighting) + " runBy=slot " + TkI(net::OwnerSlotOf(uid))
                 + " (refusal " + TkI(nth) + " of this speaker) - " + ran + "; the character's own game runs it");
    }
}

static std::string CopyLineCountsString()
{
    char b[400];
    std::sprintf(b, " copyLines[refused,offThread,noteLost,ranUnsure,ranNoEvent,ranPlayerTalk,ranUnread,ranNoRunner,ranRaisedHere,partRun,partFault]"
                 "=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld copiesNoRunner=%d",
                 (long long)g_copyLineBy[coopsay::kCopyLineRefuse], (long long)g_copyLineOffMain, (long long)g_copyLineNoteLost,
                 (long long)g_copyLineBy[coopsay::kCopyLineUnsure], (long long)g_copyLineBy[coopsay::kCopyLineNoEvent],
                 (long long)g_copyLineBy[coopsay::kCopyLinePlayerTalk], (long long)g_copyLineBy[coopsay::kCopyLineUnread],
                 (long long)g_copyLineBy[coopsay::kCopyLineNoRunner], (long long)g_copyLineBy[coopsay::kCopyLineLocal],
                 (long long)g_copyLinePart, (long long)g_copyLinePartFault, (int)g_copyNoRunnerSet.size());
    return std::string(b);
}

/* ---- the listener's part, MAIN THREAD at the safe point ---- */
static std::vector<cooptalk::TalkPartEntry> g_partOut;   /* the speaker's game: not answered yet */
static cooptalk::TalkPartSeen g_partSeen;                /* the listener's game: numbers settled here */
static cooptalk::TalkOwnRuns g_partOwnRuns;              /* the listener's game: lines a copy's talk ran whole here */
static unsigned int g_partRun = 0, g_partSeq = 0;
static long long g_partNoted = 0, g_partSent = 0, g_partResent = 0, g_partSettled = 0, g_partDropped = 0, g_partRanIn = 0, g_partAgainIn = 0,
                 g_partOwnRanIn = 0, g_partNoCharIn = 0, g_partRefusedIn = 0, g_partOwnNoted = 0;

static void TalkPartOutage(const char* why)
{
    if (!g_partOwnRuns.v.empty()) DebugLog(std::string("[TALK] part: ") + why + "; " + TkI((long long)g_partOwnRuns.v.size()) + " note(s) of lines run whole here in an earlier outage are dropped");
    g_partOwnRuns.OutageBegins();
}

static std::string TalkPartWords(const cooptalk::TalkMsg& m)
{
    return "n=" + TkU(m.seq) + " speaker uid=" + TkU(m.npcUid) + " listener uid=" + TkU(m.targetUid) + " ev=" + TkI(m.event) + " line=" + m.lineSid + " acts=["
           + TkActsStr(m.actTypes, m.actValues) + "] items=[" + TkPairsStr(m.itemSids, m.itemValues) + "] rels=[" + TkPairsStr(m.relSids, m.relValues) + "] late=" + TkI(m.late);
}

static void TalkPartFill(cooptalk::TalkMsg* m, const TkLineView& v)
{
    for (int i = 0; i < v.n; ++i) { m->actTypes.push_back(v.types[i]); m->actValues.push_back(v.values[i]); }
    for (int i = 0; i < v.nItems; ++i) { m->itemSids.push_back(TkGdSid(v.itemGd[i])); m->itemValues.push_back(v.itemVal[i]); }
    for (int i = 0; i < v.nRels; ++i) { m->relSids.push_back(TkGdSid(v.relGd[i])); m->relValues.push_back(v.relVal[i]); }
}

/* The five id words of the conversation's target hand. 1 written, 0 not. No C++ object. */
static int TalkPartHandPod(void* dlg, const unsigned int* w)
{
    __try
    {
        unsigned int* const h = (unsigned int*)((char*)dlg + kDlgTargetHand + 8);
        for (int k = 0; k < 5; ++k) h[k] = w[k];
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* The part run on this game's own character by the engine's own _doActions, on a private copy of this game's own copy of the line that holds
   nothing else: money, items, standings and their messages on the screen come the engine's way. The conversation of the speaker's body here
   gets the listener as its target for the call and its own target back after it. An ACT_RESULT result; *why its reason. */
static int TalkPartRun(const cooptalk::TalkMsg& m, ::Character* npc, ::Character* tgt, std::string* why)
{
    void* const dlg = TkDialogueOf(npc);
    if (dlg == 0 || HireDoActionsHookState() != 1 || kDialogDataGetDataRva == 0 || g_base == 0 || coop::GameWorldPtr() == 0)
    { *why = "the speaker has no Dialogue here, or _doActions / getData is not available"; return cooptalk::kTalkActNotHere; }
    ::GameData* const gd = coop::GameWorldPtr()->gamedata.getData(m.lineSid);
    void* const line = (gd != 0) ? TkGetLinePod((DlgGetDataFn)(g_base + (uintptr_t)kDialogDataGetDataRva), gd) : 0;
    TkLineView v, p;
    v.n = 0; v.nItems = 0; v.nRels = 0;
    if (line == 0 || TkLineViewPod(line, &v) < 0) { *why = "the line is not in this game's dialogue data, or does not read"; return cooptalk::kTalkActNoLine; }
    TalkPartOf(v, &p);
    cooptalk::TalkMsg here;
    TalkPartFill(&here, p);
    if (here.actTypes != m.actTypes || here.actValues != m.actValues || here.itemSids != m.itemSids || here.itemValues != m.itemValues
        || here.relSids != m.relSids || here.relValues != m.relValues)
    { *why = "this game's copy of the line does something else to its listener: acts=[" + TkActsStr(here.actTypes, here.actValues) + "] items=[" + TkPairsStr(here.itemSids, here.itemValues)
             + "] rels=[" + TkPairsStr(here.relSids, here.relValues) + "]"; return cooptalk::kTalkActLineDiffers; }
    TalkCopyPart part;
    for (int i = 0; i < p.n; ++i) part.keep[i] = p.acts[i];
    unsigned int was[5], now[5];
    if (!CopyLinePartPod(line, &part, (unsigned int)p.n, 1) || !TkHandWordsPod(dlg, kDlgTargetHand, was) || !TkHandWordsPod(tgt, kCharHand, now) || !TalkPartHandPod(dlg, now))
    { *why = "the line, or the conversation's target, does not read"; return cooptalk::kTalkActNotHere; }
    const int ran = HireCallDoActions(dlg, (void*)part.line);
    if (TkHandIs(dlg, tgt)) TalkPartHandPod(dlg, was);
    if (ran != 1) { *why = "the engine's _doActions faulted"; return cooptalk::kTalkActFault; }
    return cooptalk::kTalkActApplied;
}

/* one part settled here, or not: the same for an arrived one and for one whose listener was handed to this game. peer 0 with own 1. */
static int TalkPartTake(const cooptalk::TalkMsg& m, int own)
{
    ::Character* const npc = FindSpawned(m.npcUid);
    ::Character* const tgt = net::IsUidMine(m.targetUid) ? FindSpawned(m.targetUid) : 0;
    const int what = cooptalk::TalkPartArrive(&g_partSeen, &g_partOwnRuns, m, (npc != 0 && tgt != 0) ? 1 : 0);
    const std::string head = std::string("[TALK] part ") + (own ? "of our own speaker for a listener that is ours now " : "arrived ") + TalkPartWords(m) + ": ";
    if (what == cooptalk::kPartInAgain) { ++g_partAgainIn; DebugLog(head + "NOT run again, this number is settled here"); return cooptalk::kTalkActApplied; }
    if (what == cooptalk::kPartInNoChar)
    {
        ++g_partNoCharIn;
        DebugLog(head + "NOT run now, " + (npc == 0 ? std::string("no body of the speaker is here") : std::string("the listener is not this game's or has no body here")) + "; it is tried again");
        return cooptalk::kTalkActNoChar;
    }
    if (what == cooptalk::kPartInOwnRan)
    {
        ++g_partOwnRanIn;
        DebugLog(head + "NOT run, the speaker's copy ran its line of this talk whole here - that run counts");
        return cooptalk::kTalkActOwnRan;
    }
    int before = -1, after = -1;
    if (!TkPurseMoneyPod(tgt, &before)) before = -1;
    std::string why;
    const int r = TalkPartRun(m, npc, tgt, &why);
    if (!TkPurseMoneyPod(tgt, &after)) after = -1;
    if (r == cooptalk::kTalkActApplied) ++g_partRanIn; else ++g_partRefusedIn;
    DebugLog(head + (r == cooptalk::kTalkActApplied ? "RAN once on '" + TkNameStr(tgt) + "'" : std::string("NOT run, ") + cooptalk::TalkActResultName(r) + ": " + why)
             + " purse " + TkI(before) + " -> " + TkI(after) + " dead=" + TkI(CrimeIsDead(tgt)));
    return r;
}

static void TalkPartArrived(const cooptalk::TalkMsg& m, unsigned int peer)
{
    cooptalk::TalkMsg r;
    r.kind = cooptalk::kTalkActResult; r.npcUid = m.npcUid; r.targetUid = m.targetUid; r.seq = m.seq;
    r.result = TalkPartTake(m, 0);
    if (!net::SendTalkPartAnswer(r, peer)) DebugLog("[TALK] part n=" + TkU(m.seq) + ": the answer did not leave - the other game sends the part again");
}

static void TalkPartAnswered(const cooptalk::TalkMsg& m, unsigned int peer)
{
    const int k = cooptalk::TalkPartAnswer(&g_partOut, m.seq, m.result, ::GetTickCount());
    if (k == 1) ++g_partSettled;
    if (k == 2) ++g_partDropped;
    DebugLog("[TALK] part n=" + TkU(m.seq) + " listener uid=" + TkU(m.targetUid) + " answered " + cooptalk::TalkActResultName(m.result) + " by peer " + TkU(peer)
             + (k == 1 ? " - settled" : (k == 0 ? " - it is sent again" : (k == 2 ? " - DROPPED, that game never had both characters" : " - no such part waits here"))));
}

/* The notes since the last safe point, in the order the lines ran. */
static void TalkPartNotes()
{
    for (;;)
    {
        TalkPartNote* e = 0;
        for (int i = 0; i < kPartRing; ++i)
            if (::InterlockedCompareExchange(&g_partRing[i].state, 2, 2) == 2 && (e == 0 || (LONG)(g_partRing[i].ticket - e->ticket) < 0)) e = &g_partRing[i];
        if (e == 0) return;
        if (e->kind == kPartNoteOwnRun)
        {
            const int open = net::UidRunnerReachable(e->speaker) ? 1 : 0;
            if (net::IsUidMine(e->listener) && !net::IsUidMine(e->speaker))
            {
                g_partOwnRuns.Note(e->speaker, e->listener, e->ev, open);
                ++g_partOwnNoted;
                DebugLog("[TALK] part: the copy uid=" + TkU(e->speaker) + " ran a line of ev=" + TkI(e->ev) + " whole here on our uid=" + TkU(e->listener)
                         + (open ? " although its game can be reached - the next part of this talk is left out for it" : " while its game cannot be reached - late parts of this talk are left out for it"));
            }
            ::InterlockedExchange(&e->state, 0);
            continue;
        }
        cooptalk::TalkPartEntry p;
        p.m.kind = cooptalk::kTalkPart; p.m.npcUid = e->speaker; p.m.targetUid = e->listener; p.m.event = e->ev;
        p.m.lineSid = e->sidLen > 0 ? std::string(e->sid, (size_t)e->sidLen) : std::string();
        TalkPartFill(&p.m, e->v);
        p.player = e->player;
        const int offMain = e->offMain;
        ::InterlockedExchange(&e->state, 0);
        if (g_partRun == 0)
        {   /* this launch's number; the parts count on from it, so an answer meant for an earlier launch finds none */
            FILETIME ft; ::GetSystemTimeAsFileTime(&ft);
            g_partRun = ((ft.dwLowDateTime >> 12) | (ft.dwHighDateTime << 20)) ^ (::GetCurrentProcessId() * 2654435761u);
            if (g_partRun == 0) g_partRun = 1;
            g_partSeq = g_partRun;
        }
        p.m.reqId = g_partRun;
        if (++g_partSeq == 0) ++g_partSeq;
        p.m.seq = g_partSeq;
        p.world = StoreWorldStamp();
        std::vector<char> probe;
        int sidless = p.m.lineSid.empty() ? 1 : 0;
        for (size_t k = 0; k < p.m.itemSids.size(); ++k) if (p.m.itemSids[k].empty()) sidless = 1;
        for (size_t k = 0; k < p.m.relSids.size(); ++k) if (p.m.relSids[k].empty()) sidless = 1;
        ++g_partNoted;
        const std::string head = "[TALK] part taken out of our own run " + TalkPartWords(p.m) + " player=" + TkI(p.player) + " offThread=" + TkI(offMain);
        if (sidless || !cooptalk::EncodeTalk(&probe, p.m))
        {
            ++g_partDropped;
            DebugLog(head + " DROPPED: a string id of the line, an item or a faction is missing or too long");
            continue;
        }
        {   /* the talker's values kept for a talk with a window move as an ACT moves them (the money refusal reads the purse first) */
            int b = -1, a = -1;
            TkTalkerActSent(p.m.targetUid, p.m.actTypes, p.m.actValues, &b, &a);
            TkPurseActSent(p.m.targetUid, p.m.actTypes, p.m.actValues, &b, &a);
        }
        cooptalk::TalkPartEntry lost;
        if (cooptalk::TalkPartPut(&g_partOut, p, &lost)) { ++g_partDropped; DebugLog("[TALK] part DROPPED, too many wait: " + TalkPartWords(lost.m)); }
        DebugLog(head + " - for the listener's game");
    }
}

/* Every safe point: the new notes, then each waiting part that may go. */
static void TalkPartDrain()
{
    TalkPartNotes();
    if (g_partOut.empty()) return;
    const DWORD now = ::GetTickCount();
    const std::string world = StoreWorldStamp();
    const int road = net::TalkRoadOpen() ? 1 : 0;
    for (size_t k = 0; k < g_partOut.size();)
    {
        cooptalk::TalkPartEntry& e = g_partOut[k];
        const int next = cooptalk::TalkPartNext(e, world, net::IsUidMine(e.m.targetUid) ? 1 : 0, road, net::UidRunnerReachable(e.m.targetUid) ? 1 : 0, now);
        if (next == cooptalk::kPartDropWorld || next == cooptalk::kPartDropNobody)
        {
            ++g_partDropped;
            DebugLog("[TALK] part DROPPED " + TalkPartWords(e.m) + (next == cooptalk::kPartDropWorld ? " - this game is in another world now" : " - no game runs the listener, who is no player's character"));
            g_partOut.erase(g_partOut.begin() + k);
            continue;
        }
        if (next == cooptalk::kPartWaitRoad)
        {
            cooptalk::TalkPartWaited(&e);
            if (!e.waitSaid) { e.waitSaid = 1; DebugLog("[TALK] part WAITS " + TalkPartWords(e.m) + (road ? " - the listener's player is not in the world" : " - no road to the other games")); }
        }
        else if (next == cooptalk::kPartRunHere && !EngineWritesBlocked() && !cooptalk::TalkPartBehind(g_partOut, k))
        {
            const int r = TalkPartTake(e.m, 1);
            const int done = cooptalk::TalkPartAnswer(&g_partOut, e.m.seq, r, now);
            if (done == 1) ++g_partSettled;
            if (done == 2) { ++g_partDropped; DebugLog("[TALK] part DROPPED - this game never had both characters"); }
            if (done != 0) continue;
        }
        else if (next == cooptalk::kPartSend && !cooptalk::TalkPartBehind(g_partOut, k))
        {
            if (cooptalk::TalkPartResend(e)) e.m.late = 1;
            const int left = net::SendTalkPart(e.m) ? 1 : 0;
            const int first = e.tries == 0 ? 1 : 0;
            if (left && first) ++g_partSent;
            if (left && !first) ++g_partResent;
            if (left || !e.waitSaid)
                DebugLog("[TALK] part " + std::string(left ? (first ? "SENT " : "SENT AGAIN ") : "NOT sent, that game cannot be addressed now: ") + TalkPartWords(e.m) + " runBy=slot " + TkI(net::OwnerSlotOf(e.m.targetUid)));
            if (!left) e.waitSaid = 1;
            cooptalk::TalkPartTried(&e, left, now);
        }
        ++k;
    }
}

static std::string TalkPartCountsString()
{
    char b[420];
    std::sprintf(b, " talkPart[taken,sent,again,settled,dropped,waiting,ringFull,unread]=%lld,%lld,%lld,%lld,%lld,%d,%lld,%lld"
                 " talkPartIn[ran,settledBefore,ownRan,noChar,refused,ownRunsNoted]=%lld,%lld,%lld,%lld,%lld,%lld",
                 g_partNoted, g_partSent, g_partResent, g_partSettled, g_partDropped, (int)g_partOut.size(), (long long)g_partRingFull, (long long)g_partUnread,
                 g_partRanIn, g_partAgainIn, g_partOwnRanIn, g_partNoCharIn, g_partRefusedIn, g_partOwnNoted);
    return std::string(b);
}

/* The engine's own Talk order: issueOrder(walker, no building, PLAYER_TALK_TO 12, npc, playerOrder 1, replace the walker's orders
   1, issueOrder's own seventh argument). 1 given, 0 faulted. No C++ object (C2712). */
static int TtWalkOrderPod(void* walker, void* npc)
{
    const S6AddOrderFn ao = (S6AddOrderFn)(g_base + (uintptr_t)kS6AddOrderRva);
    __try
    {
        const unsigned long long a7 = *(const unsigned long long*)(g_base + (uintptr_t)kS6AddOrderArgRva);
        ao(walker, 0, kTtTaskPlayerTalkTo, npc, 1, 1, a7);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* talktest ... walk (TEST-ONLY), MAIN THREAD at the K2 safe point (TalkTestDrain): the target walks to the NPC on the engine's
   own Talk order; the arrival's event 1 is the engine's (detour_sendEvent and the talk order line log it). Arms the watch. */
static void TalkTestWalkStart(::Character* npc, unsigned int nuid, int nk, const char* nn, ::Character* walker, unsigned int wuid, int wk,
                              const char* wn, const Ogre::Vector3& wpos)
{
    if (!net::IsUidMine(wuid)) { TalkTestSkip("walk: the target (the one who walks) is not this game's own character"); return; }
    if (g_talkTestEvent != 1) { TalkTestSkip("walk: the engine's own Talk order sends event 1 only"); return; }
    if (g_base == 0 || kS6AddOrderRva == 0 || kS6AddOrderArgRva == 0) { TalkTestSkip("walk: issueOrder is not in this game's address table"); return; }
    char b[700], wb[200];
    if (g_ttWalk.on)
    {
        g_ttWalk.on = 0;
        std::sprintf(b, "[TALK] talktest walk: the watch of npc uid=%u is REPLACED by a new walk", g_ttWalk.npcUid);
        DebugLog(std::string(b));
    }
    int ty = -1; void* bl = 0; void* in = 0; void* ld = 0;
    const int r = TkOrdWhere(npc, &ty, &bl, &in, &ld);
    TkOrdWhereStr(r, ty, bl, in, ld, wb);
    Ogre::Vector3 np;
    float d = -1.0f;
    if (SafeReadPosition(npc, &np)) { const float dx = np.x - wpos.x, dz = np.z - wpos.z; d = sqrtf(dx * dx + dz * dz); }
    const int ok = TtWalkOrderPod(walker, npc);
    ++g_talkTestRan;
    if (!ok) ++g_talkTestFaulted;
    std::sprintf(b, "[TALK] talktest walk %s: walker uid=%u %s '%s' -> npc uid=%u %s '%s' dist=%.1f (issueOrder PLAYER_TALK_TO 12 playerOrder=1"
                 " replace=1: the engine's own Talk order; its arrival sends event 1 itself) the NPC's place now %s host=%d%s",
                 ok ? "ORDERED" : "FAULTED", wuid, coopsay::TalkTargetName(wk), wn, nuid, coopsay::TalkTargetName(nk), nn, d, wb,
                 net::SessionIsHost() ? 1 : 0, ok ? " - watching it for up to 30 s" : "");
    DebugLog(std::string(b));
    if (!ok) return;
    const DWORD now = ::GetTickCount();
    g_ttWalk.on = 1; g_ttWalk.npcUid = nuid; g_ttWalk.walkerUid = wuid; g_ttWalk.startMs = now; g_ttWalk.lastMs = now;
}

/* talktest ... walk: every 250 ms at the K2 safe point while a walk runs, the NPC's "where are you?" answer (TkOrdWhere); one line
   when it passes the indoors test (LOADED), when 30 s pass (TIMEOUT), or when the world or the NPC goes (ENDED). MAIN THREAD. */
static void TalkTestWalkTick()
{
    if (!g_ttWalk.on) return;
    const DWORD now = ::GetTickCount();
    if ((DWORD)(now - g_ttWalk.lastMs) < kTtWalkPeriodMs) return;
    g_ttWalk.lastMs = now;
    const unsigned long waited = (unsigned long)(DWORD)(now - g_ttWalk.startMs);
    char b[400], wb[200];
    if (EngineWritesBlocked() || coop::GameWorldPtr() == 0)
    {
        g_ttWalk.on = 0;
        std::sprintf(b, "[TALK] talktest walk ENDED after %lu ms: the world is gone, loading or tearing down", waited);
        DebugLog(std::string(b));
        return;
    }
    ::Character* const npc = FindSpawned(g_ttWalk.npcUid);
    if (npc == 0 || SayPlausiblePtr(npc) == 0)
    {
        g_ttWalk.on = 0;
        std::sprintf(b, "[TALK] talktest walk ENDED after %lu ms: npc uid=%u is not here any more", waited, g_ttWalk.npcUid);
        DebugLog(std::string(b));
        return;
    }
    int ty = -1; void* bl = 0; void* in = 0; void* ld = 0;
    const int r = TkOrdWhere(npc, &ty, &bl, &in, &ld);
    if (r != 0 && waited < kTtWalkWaitMs) return;
    g_ttWalk.on = 0;
    TkOrdWhereStr(r, ty, bl, in, ld, wb);
    if (r == 0)
        std::sprintf(b, "[TALK] talktest walk LOADED after %lu ms: npc uid=%u walker uid=%u %s - the indoors test passes for event 1 now",
                     waited, g_ttWalk.npcUid, g_ttWalk.walkerUid, wb);
    else
        std::sprintf(b, "[TALK] talktest walk TIMEOUT after %lu ms (30 s): npc uid=%u walker uid=%u %s - the NPC's place still refuses",
                     waited, g_ttWalk.npcUid, g_ttWalk.walkerUid, wb);
    DebugLog(std::string(b));
}

/* T-980: where a character stands as Dialogue::sendEvent's building test reads it (decomp_683f00:77-84): the hand type at +0x88
   (0 = a building), the building (hand::asBuilding of the hand at +0x80), its inside (+0x1F0) and the inside's switched-on field
   (+0x10). -1 / 0 = not read. No C++ object (C2712). */
static void FreedPlaceOf(void* c, int* type, void** bld, void** inside, void** on)
{
    *type = -1; *bld = 0; *inside = 0; *on = 0;
    if (c == 0 || SayPlausiblePtr(c) == 0) return;
    __try
    {
        *type = *(const int*)((const char*)c + 0x88);
        if (*type != 0) return;
        *bld = (void*)((const ::hand*)((const char*)c + 0x80))->asBuilding();
        if (*bld == 0) return;
        *inside = *(void* const*)((const char*)*bld + 0x1F0);
        if (*inside == 0) return;
        *on = *(void* const*)((const char*)*inside + 0x10);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *type = -1; }
}

/* T-980, the prisoner's owner, MAIN THREAD at the K2 safe point (spawn.cpp FreedInDrain): the unlock event 0xD raised on this game's
   own prisoner with this game's copy of the freeing player's character as the freer, through the engine's own entry (hooked, so it
   is noted like any engine call), so this game's engine picks the prisoner's line from the prisoner's real state. The engine refuses
   the event when the prisoner stands in a building whose inside is not switched on; the line names the place so such a refusal can
   be told apart. 1 the engine took the event, 0 it refused it, -1 the call faulted, -2 no Dialogue, -3 not in the address table.
   locks (for the line): the freed message's lock byte - the locks the freer's game read open, 1 shackles, 2 cage. */
int FreedRaiseEvent(void* prisoner, void* freer, unsigned int prisonerUid, unsigned int freerUid, int locks)
{
    int rc = -3;
    if (kDialogueSendEventRva != 0 && g_base != 0)
    {
        void* const dlg = TalkDialogueOf((::Character*)prisoner);
        if (dlg == 0) rc = -2;
        else
        {
            int res = 0;
            rc = (TalkSendPod((SendEventFn)(g_base + (uintptr_t)kDialogueSendEventRva), dlg, freer, cooprison::kPrisonEvUnlock, &res) == 1) ? res : -1;
        }
    }
    int type = -1; void* bld = 0; void* inside = 0; void* on = 0;
    FreedPlaceOf(prisoner, &type, &bld, &inside, &on);
    const char* const what = (rc == 1) ? "taken by the engine" : (rc == 0) ? "REFUSED by the engine" : (rc == -1) ? "FAULT in the engine's call"
                           : (rc == -2) ? "NOT raised: no Dialogue" : "NOT raised: Dialogue::sendEvent not in the address table";
    char b[400];
    _snprintf_s(b, sizeof(b), _TRUNCATE, "[PRISON] freed raise ev=0xD uid=%u freer=%u result=%d (%s) place[type,building,inside,on]=%d,%p,%p,%p readOpen[shackles,cage]=%d,%d",
                prisonerUid, freerUid, rc, what, type, bld, inside, on, locks & 1, (locks >> 1) & 1);
    if (rc == 1) DebugLog(std::string(b)); else ErrorLog(std::string(b));
    return rc;
}

/* T-980: the freer's game's counters for the [PRISON] REPORT (spawn.cpp RestraintReportToken). MAIN THREAD. */
std::string FreedSendReportToken()
{
    char b[200];
    _snprintf_s(b, sizeof(b), _TRUNCATE, " freedOut[noted,sent,sendFailed,stale,blocked,ringLost]=%lld,%lld,%lld,%lld,%lld,%lld",
                (long long)g_freedNoted, g_freedSent, g_freedSendFailed, g_freedStale, g_freedBlocked, g_freedLostLogged);
    return std::string(b);
}

/* T-978 two starts in one frame: a conversation whose window open was refused (OwRefuseOpen) ends here the engine's own way - the
   hooked endDialogue entry, as the window guard ends one - while its owner is live, it is still in a conversation and the window
   does not show it. Re-check 2026-11-03: only while it is still THAT conversation - not forwarded (no mark) and its target hand
   still names the refused target; if the refused one finished and the NPC started another before this point, the new one is left
   alone (counted openEndNewer). MAIN THREAD, at the K2 safe point (the AI worker paused); a blocked world forgets them. */
static void OwEndLaterDrain()
{
    for (int k = 0; k < kOwEndLaterSlots; ++k)
    {
        void* const dlg = g_owEndLater[k].dlg;
        void* const me = g_owEndLater[k].me;
        if (dlg == 0) continue;
        unsigned int tgt[5], now[5];
        for (int w = 0; w < 5; ++w) tgt[w] = g_owEndLater[k].tgt[w];
        g_owEndLater[k].dlg = 0; g_owEndLater[k].me = 0;
        if (EngineWritesBlocked() || kTkEndDialogueRva == 0 || g_base == 0) continue;
        if (TkWindowDlg() == dlg || !TkLiveOwner(dlg, me) || !TkDlgBusy(dlg)) continue;   /* shown now, gone, or ended on its own */
        int same = TkHandWordsPod(dlg, kDlgTargetHand, now);
        for (int w = 0; w < 5; ++w) if (now[w] != tgt[w]) same = 0;
        if (tgt[3] == 0 && tgt[4] == 0) same = 0;   /* the refused target's hand was never read: it cannot be told */
        if (TkMarkFind(dlg) >= 0 || !same)
        { ++g_owOpenEndNewer; continue; }   /* re-check 2026-11-03: the NPC is in a newer conversation - not ended */
        if (TkEndEntryPod((TkEndDialogueFn)(g_base + (uintptr_t)kTkEndDialogueRva), dlg)) ++g_owOpenEnded;
    }
}

/* T-978 B2's queue (owner 1445 a; src/common/talkonewin.h): the newest talk refused while the window showed another conversation is
   sent again through the engine's own talk event (Dialogue::sendEvent(npc, player character, 1), as a walk-over's arrival sends it)
   once the window is empty - while both characters are here (re-found by their replicated ids; the NPC alive and conscious), the NPC
   is still run by the game that ran it at the refusal, it is not in a player's talk, and the window emptied under 30 s ago (review
   2026-11-03: the 30 s count from the window closing, so a conversation of any length waits); otherwise it waits, or is dropped. A
   walk-over's parked line is put back on the NPC's Dialogue first (sendEvent starts with it, as the refused start did), unless the
   engine parked a newer one. The engine's own checks (its distance gate) still apply. MAIN THREAD, at the K2 safe point (the AI
   worker paused). */
static void TalkOneWinDrain()
{
    OwEndLaterDrain();
    talkonewin::Queued q;
    if (!OwQueueRead(&q, 0)) return;
    if (EngineWritesBlocked() || kDialogueSendEventRva == 0 || g_base == 0) { if (OwQueueRead(0, &q)) ++g_owDropBlocked; return; }
    void* const npc = (q.npcUid != 0) ? (void*)FindSpawned(q.npcUid) : (void*)q.npc;
    void* const who = (q.whoUid != 0) ? (void*)FindSpawned(q.whoUid) : (void*)q.who;
    const int npcHere = (npc != 0 && TkLiveChar(npc) && CrimeIsDead((::Character*)npc) == 0 && TkKnockedOutOrDeadPod(npc) == 0) ? 1 : 0;
    void* const ndlg = npcHere ? TkDialogueOf(npc) : 0;
    const int whoHere = (who != 0 && TkLiveChar(who) && CrimeIsDead((::Character*)who) == 0 && TkOrderIsMine(who)) ? 1 : 0;
    const int busy = (ndlg != 0 && (TkNpcConvBusy(ndlg) || TkMarkFind(ndlg) >= 0)) ? 1 : 0;   /* a remark of the NPC's own does not hold the re-send back */
    const int same = talkonewin::OwnerSame(q.npcUid, q.npcMine, (q.npcUid != 0 && net::IsUidMine(q.npcUid)) ? 1 : 0);
    const int empty = (TkWindowDlg() == 0) ? 1 : 0;
    const unsigned int now = (unsigned int)::GetTickCount();
    const unsigned int em = talkonewin::EmptySince(q.emptyMs, empty, now);
    if (em != q.emptyMs) { OwQueueSetEmpty(&q, em); q.emptyMs = em; }
    const int step = talkonewin::ResendStep(1, now, em, empty, (npcHere && ndlg != 0) ? 1 : 0, whoHere, busy, same);
    if (step == talkonewin::kResendWait) return;
    if (!OwQueueRead(0, &q)) return;   /* a newer refusal replaced it meanwhile: that one is judged at the next safe point */
    char nn[48], wn[48];
    TalkName(npcHere ? (::Character*)npc : 0, nn);
    TalkName(whoHere ? (::Character*)who : 0, wn);
    char b[480];
    const double ago = (double)(unsigned int)(now - q.ms) / 1000.0;
    const double emptyFor = (em != 0) ? (double)(unsigned int)(now - em) / 1000.0 : 0.0;
    if (step != talkonewin::kResendNow)
    {
        if (step == talkonewin::kResendDropOld) ++g_owDropOld; else if (step == talkonewin::kResendDropOwner) ++g_owDropOwner; else ++g_owDropGone;
        std::sprintf(b, "[TALK] a talk refused while the window showed another conversation is dropped (npc '%s' uid %u -> '%s', refused %.1f s ago): %s",
                     nn, q.npcUid, wn, ago, step == talkonewin::kResendDropOld ? "the window has been empty 30 s or more"
                     : step == talkonewin::kResendDropOwner ? "the NPC changed hands since (the other game runs it now, or this one does)"
                     : "a character of it is gone, dead or knocked out");
    }
    else
    {
        const int ls = talkonewin::ParkedLineStep(q.line, SayReadPtr(ndlg, kDlgParkedLine));
        int put = 0;
        if (ls == talkonewin::kLinePutBack) { put = SayWritePtr(ndlg, kDlgParkedLine, const_cast<void*>(q.line)); if (put) ++g_owLinePutBack; }
        else if (ls == talkonewin::kLineNewer) ++g_owLineNewer;
        int res = 0;
        const int called = TalkSendPod((SendEventFn)(g_base + (uintptr_t)kDialogueSendEventRva), ndlg, who, 1, &res);
        g_talkCurEvent = -1;   /* a fault inside would have skipped detour_sendEvent's restore */
        const int opened = (called && TkWindowDlg() == ndlg) ? 1 : 0;
        ++g_owResent;
        if (opened) ++g_owResentOpened;
        std::sprintf(b, "[TALK] a talk refused while the window showed another conversation is sent again (npc '%s' uid %u -> '%s', refused %.1f s ago,"
                     " the window empty %.1f s; line=%s): sendEvent=%s window=%s", nn, q.npcUid, wn, ago, emptyFor,
                     ls == talkonewin::kLineNone ? "the engine's own choice" : ls == talkonewin::kLineNewer ? "a newer parked line (left)"
                     : ls == talkonewin::kLineThere ? "its parked line (still parked)" : (put ? "its parked line (put back)" : "its parked line (the write FAULTED)"),
                     called ? (res ? "true" : "false") : "FAULTED", opened ? "opened" : "not opened (the engine's own checks)");
    }
    if (const int sw_qd = (++g_owLogged, QuietLogDecide(&s_rlOwLogged, "[TALK] window", 0, 0))) RateLogOut(sw_qd, std::string(b));
}

static std::string TalkOneWinCountsString()
{
    char b[640];
    std::sprintf(b, " talkOneWin[refused,refusedOrder,queued,queueReplaced,resent,resentOpened,dropOld,dropGone,dropBlocked,skipText,skipReplies,skipClear]="
                 "%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld talkOneWinHooks=clear:%s",
                 (long long)g_owRefused, (long long)g_owRefusedOrder, (long long)g_owQueued, (long long)g_owQueueReplaced, g_owResent,
                 g_owResentOpened, g_owDropOld, g_owDropGone, g_owDropBlocked, (long long)g_owSkipText, (long long)g_owSkipReplies,
                 (long long)g_owSkipClear, TalkHookState(g_clearResponsesGuiHook));
    char d[1000];   /* T-978 D (talkHeldClick) and A (talkFreeze; why = talkonewin::kFrz*, rel = talkonewin::kRel* in order) */
    std::sprintf(d, ",step:%s talkHeldClick[armed,dropped,disarmed,disarmedUp,stepOffMain]=%lld,%lld,%lld,%lld,%lld"
                 " talkFreeze[frozen,notLinked,offMain,notShown,noNpc,notMine,player,alreadyHeld,alreadyFrozen,gateRefused]="
                 "%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkFreezeRel[windowClosed,ended,replaced,destroyed,linkDropped,teardown,windowMoved,freed,forgot,askedOffMain]="
                 "%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld frozenNow=%d",
                 TalkHookState(g_dlgWinStepHook), g_owHeldArmed, g_owHeldDropped, g_owHeldDisarmed, g_owHeldDisarmedUp, (long long)g_owHeldStepOff,
                 (long long)g_frzWhy[talkonewin::kFrzFreeze], (long long)g_frzWhy[talkonewin::kFrzNotLinked], (long long)g_frzWhy[talkonewin::kFrzOffMain],
                 (long long)g_frzWhy[talkonewin::kFrzNotShown], (long long)g_frzWhy[talkonewin::kFrzNoNpc], (long long)g_frzWhy[talkonewin::kFrzNotMine],
                 (long long)g_frzWhy[talkonewin::kFrzPlayer], (long long)g_frzWhy[talkonewin::kFrzAlreadyHeld],
                 (long long)g_frzWhy[talkonewin::kFrzAlreadyFrozen], g_frzGateRefused,
                 g_frzRel[talkonewin::kRelSetInDialogOff], g_frzRel[talkonewin::kRelEndDialogue], g_frzRel[talkonewin::kRelReplaced],
                 g_frzRel[talkonewin::kRelDestroyed], g_frzRel[talkonewin::kRelLinkDropped], g_frzRel[talkonewin::kRelTeardown],
                 g_frzRel[talkonewin::kRelWindowMoved], g_frzFreed, g_frzForgot, (long long)g_frzAskOff, g_frz.set ? 1 : 0);
    int fwdNow = 0;
    for (int k = 0; k < kFrzFwdSlots; ++k) if (g_frzFwd[k].set) ++fwdNow;
    char e[700];   /* review 2026-11-03: the fold's counters (talkOneWin2; talkFreezeFwd: why = talkonewin::kFrz* in order) */
    std::sprintf(e, " talkOneWin2[dropOwner,linePutBack,lineNewer,openRefused,openEnded,openEndFull,skipPortrait,openEndNewer]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
                 " talkFreezeFwd[frozen,notLinked,offMain,notOpen,noNpc,notMine,player,alreadyHeld,alreadyFrozen,full,gateRefused,fwdEnded,backstop,freed,forgot]="
                 "%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld fwdFrozenNow=%d",
                 g_owDropOwner, g_owLinePutBack, g_owLineNewer, g_owOpenRefused, g_owOpenEnded, g_owOpenEndFull, (long long)g_owSkipPortrait, g_owOpenEndNewer,
                 (long long)g_fwdWhy[talkonewin::kFrzFreeze], (long long)g_fwdWhy[talkonewin::kFrzNotLinked], (long long)g_fwdWhy[talkonewin::kFrzOffMain],
                 (long long)g_fwdWhy[talkonewin::kFrzNotShown], (long long)g_fwdWhy[talkonewin::kFrzNoNpc], (long long)g_fwdWhy[talkonewin::kFrzNotMine],
                 (long long)g_fwdWhy[talkonewin::kFrzPlayer], (long long)g_fwdWhy[talkonewin::kFrzAlreadyHeld],
                 (long long)g_fwdWhy[talkonewin::kFrzAlreadyFrozen], g_fwdFull, g_fwdGateRefused, g_frzRel[talkonewin::kRelFwdEnded], g_fwdBackstop,
                 g_fwdFreed, g_fwdForgot, fwdNow);
    int bhNow = g_bhWin.set ? 1 : 0;
    for (int k = 0; k < kFrzFwdSlots; ++k) if (g_bhFwd[k].set) ++bhNow;
    char f[400];   /* T-978 BUBBLE: holds begun (a first write) and timer writes, for the window and the forwarded conversations */
    std::sprintf(f, " talkBubbleHold[windowHeld,windowWrites,fwdHeld,fwdWrites,fwdFull,readFail,writeFail]=%lld,%lld,%lld,%lld,%lld,%lld,%lld bubbleSlotsNow=%d",
                 g_bhWinHeld, g_bhWinWrites, g_bhFwdHeld, g_bhFwdWrites, g_bhFwdFull, g_bhReadFail, g_bhWriteFail, bhNow);
    return std::string(b) + d + e + f;
}

#ifdef SW_DEV_BUILD
/* T-978 TEST-ONLY lever npcsay (DEV build, owner 1463 a): `npcsay <Name>[#k] [| <text>]` - the NPC named <Name> that THIS game runs
   (LeverNearestNamed, kLeverPickOwnLiving: this game's own, living, non-player, with a uid, within kNpcSayNear of this game's first
   own player character; `#k` = the k-th nearest) says one line as a speech bubble at the next K2 safe point, through the engine's own
   Dialogue::say (row DialogueSay, Steam_1.0.65 0x67F2F0 / 1.0.68 0x67FD80 - the call that shows an NPC's ambient lines). It is
   called at its entry, so detour_say treats it as the NPC's own line: shown here and sent to the other game as MSG_SAY, as any line
   this game's NPC says (no new message). The text defaults to kNpcSayDefault. It lets a run put a bubble on an NPC while a
   conversation window is open on it (this game's own, or the other player's forwarded one) - the premise of the T-978 bubble hold.
   One [TALK] T-978 npcsay line per arm and per say (cap kNpcSayLogCap). MAIN THREAD. */
namespace {
const float kNpcSayNear = 5000.0f;
const size_t kNpcSayMaxText = 200;
const char* const kNpcSayDefault = "Test line.";
const long long kNpcSayLogCap = 60;
unsigned int g_npcSayUid = 0;   /* armed by the verb, said at the next K2 safe point (NpcSayDrain); 0 = none. MAIN THREAD */
std::string g_npcSayText;
long long g_npcSayArmed = 0, g_npcSaid = 0, g_npcSayRefused = 0, g_npcSayLogged = 0;

void NpcSayLog(const std::string& s) { if (const int sw_qd = (++g_npcSayLogged, QuietLogDecide(&s_rlNpcSayLogged, "[TALK] npc say", LogKindKey(s), 0))) RateLogOut(sw_qd, s); }

/* the engine's own say at its entry (through the hook, so detour_say classifies the line); 1 called, 0 faulted. No C++ object
   (C2712). */
int NpcSayCallPod(void* dlg, const std::string* text)
{
    __try
    {
        ((SayFn)(g_base + (uintptr_t)kDialogueSayRva))(dlg, *text, 0);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
}   /* anonymous namespace */

std::string NpcSayArm(const std::string& arg)
{
    std::string namePart = arg, text;
    const size_t bar = arg.find('|');
    if (bar != std::string::npos)
    {
        namePart = arg.substr(0, bar);
        text = arg.substr(bar + 1);
        while (!text.empty() && (text[0] == ' ' || text[0] == '\t')) text.erase(0, 1);
        while (!text.empty() && (text[text.size() - 1] == ' ' || text[text.size() - 1] == '\t')) text.erase(text.size() - 1);
        if (text.empty()) { ++g_npcSayRefused; return "error npcsay usage: npcsay <Name>[#k] [| <text>] - the text after '|' is empty"; }
    }
    if (text.empty()) text = kNpcSayDefault;
    if (text.size() > kNpcSayMaxText) { ++g_npcSayRefused; return "error npcsay: the text is longer than 200 characters"; }
    const std::string nameKey = coopsay::TalkPersonKey(namePart);
    if (nameKey.empty()) { ++g_npcSayRefused; return "error npcsay usage: npcsay <Name>[#k] [| <text>]"; }
    if (kDialogueSayRva == 0 || g_base == 0)
    {
        ++g_npcSayRefused;
        NpcSayLog("[TALK] T-978 npcsay refused (TEST-ONLY): Dialogue::say has no address row");
        return "error npcsay: Dialogue::say has no address row";
    }
    unsigned int nu = 0;
    float nd = -1.0f;
    std::string nn, why;
    if (LeverNearestNamed(nameKey, kLeverPickOwnLiving, 0, kNpcSayNear, &nu, &nd, &nn, &why) == 0)
    {
        ++g_npcSayRefused;
        NpcSayLog("[TALK] T-978 npcsay refused (TEST-ONLY): name '" + nameKey + "': " + why);
        return "error npcsay: " + why;
    }
    const unsigned int was = g_npcSayUid;
    g_npcSayUid = nu;
    g_npcSayText = text;
    ++g_npcSayArmed;
    char b[360];
    std::sprintf(b, "[TALK] T-978 npcsay armed (TEST-ONLY): npc uid=%u '%.40s' name '%.40s' dist=%.0f, %u chars%s - said at the next safe point",
                 nu, nn.c_str(), nameKey.c_str(), (double)nd, (unsigned int)text.size(), was != 0 ? " (replaces an armed line not said yet)" : "");
    NpcSayLog(std::string(b) + " text='" + text.substr(0, 120) + "'");
    return "ok npcsay armed npc uid=" + TkU(nu) + " '" + nn + "'";
}

/* the armed line said, at the K2 safe point (TalkTestDrain, before the bubble hold's tick). MAIN THREAD. */
static void NpcSayDrain()
{
    if (g_npcSayUid == 0) return;
    const unsigned int u = g_npcSayUid;
    g_npcSayUid = 0;
    std::string why;
    ::Character* c = 0;
    void* dlg = 0;
    if (EngineWritesBlocked()) why = "engine writes are blocked (world loading or tearing down)";
    else if (kDialogueSayRva == 0 || g_base == 0) why = "Dialogue::say has no address row";
    else if ((c = FindSpawned(u)) == 0 || !TkLiveChar(c)) why = "it is not a loaded character any more";
    else if (!net::IsUidMine(u)) why = "this game no longer runs it";
    else
    {
        dlg = SayReadPtr(c, kCharDialogue);
        if (dlg == 0 || SayPlausiblePtr(dlg) == 0 || SayReadPtr(dlg, kDlgMe) != (void*)c) { dlg = 0; why = "its Dialogue does not read"; }
    }
    if (dlg == 0)
    {
        ++g_npcSayRefused;
        NpcSayLog("[TALK] T-978 npcsay NOT said (TEST-ONLY): npc uid=" + TkU(u) + " - " + why);
        return;
    }
    const int fwd = (g_tkConvs.find(dlg) != g_tkConvs.end()) ? 1 : 0;
    const int shown = (TkWindowDlg() == dlg) ? 1 : 0;
    const int ev = TkReadIntPod(dlg, kDlgConvEvent);
    const int ok = NpcSayCallPod(dlg, &g_npcSayText);
    if (ok) ++g_npcSaid; else ++g_npcSayRefused;
    const int bubble = (SayReadPtr(dlg, kDlgBubble) != 0) ? 1 : 0;
    const int parked = (SayReadPtr(dlg, kDlgParkedLen) != 0) ? 1 : 0;
    float t = 0.0f;
    char tb[32];
    if (OwBubbleTimerPod(dlg, &t, 0)) std::sprintf(tb, "%.2f s", (double)t);
    else std::strcpy(tb, "unreadable");
    char nn[48];
    TalkName(c, nn);
    char b[640];
    std::sprintf(b, "[TALK] T-978 npcsay %s (TEST-ONLY): '%s' (uid %u) - the engine's own Dialogue::say, %u chars; after it bubble=%d"
                 " timer=%s parked=%d; its conversation (event %d): forwarded to the other player's window=%d, this game's window shows"
                 " it=%d; npcSay[armed,said,refused]=%lld,%lld,%lld",
                 ok ? "said" : "FAULTED", nn, u, (unsigned int)g_npcSayText.size(), bubble, tb, parked, ev, fwd, shown,
                 g_npcSayArmed, g_npcSaid, g_npcSayRefused);
    NpcSayLog(std::string(b) + " text='" + g_npcSayText.substr(0, 120) + "'");
}
#endif

#ifdef SW_DEV_BUILD
/* TEST-ONLY lever talkstand (DEV build): `talkstand log | swallow <action number> | late <action number> | spend <cats> | off` - a second hook laid over the entries of
   Dialogue::_doActions and Dialogue::say, above this mod's own, where a mod loaded after this one sits. log: one line per main-thread call,
   then the call goes on. swallow: the same, but a line whose only action is that number is not passed on. late: as swallow, and the
   original is called kStandLateTicks safe points later (main thread, the Dialogue still its character's). spend: inside the next told line
   that takes money (action 8) the cats are taken from this player, once, and the call goes on; a minus sign gives them. off: every call goes on, nothing
   is logged (a hook is never taken off). The hooks are laid at the first use. */
namespace {
const LONG kStandOff = 0, kStandLog = 1, kStandSwallow = 2, kStandLate = 3, kStandSpend = 4;
const int kStandLateTicks = 60;
typedef void (*StandActsFn)(void* dlg, void* line, void* a3, void* a4);
volatile LONG g_standMode = 0, g_standAct = 0;
volatile LONG64 g_standOffMain = 0;
StandActsFn g_standActsOrig = 0;
SayFn g_standSayOrig = 0;
int g_standActsHook = 0, g_standSayHook = 0;   /* 1 laid, -1 not */
int g_standCats = 0;   /* MAIN THREAD: spend's amount, 0 = spent */
struct StandHeld { void* dlg; void* line; void* a3; void* a4; void* me; int ticks; };
StandHeld g_standHeld;   /* MAIN THREAD: late's one held-back call (ticks 0 = none) */

int StandCallPod(const StandHeld* h)
{
    __try { g_standActsOrig(h->dlg, h->line, h->a3, h->a4); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

void StandActsLog(void* dlg, void* line, const int* t, int n, int take)
{
    std::string acts;
    for (int i = 0; i < n; ++i) acts += (i ? "," : "") + TkI(t[i]);
    void* const me = SayReadPtr(dlg, kDlgMe);
    DebugLog("[TALK] talkstand (TEST-ONLY) actions: line=" + TkLineSid(line) + " speaker uid=" + TkU(me != 0 ? FindSpawnedUid(me) : 0u) + " acts=[" + acts + "] "
             + (take ? "SWALLOWED - not passed on" : "passed on"));
}

void StandSpend(void* dlg, void* line, const int* t, int n)
{
    int pays = 0;
    for (int i = 0; i < n; ++i) if (t[i] == 8) pays = 1;
    if (g_standCats == 0 || !pays || g_tellNow.kind != kTellActions || g_tellNow.dlg != dlg || g_tellNow.line != line) return;
    const int cats = g_standCats;
    g_standCats = 0;
    DebugLog("[TALK] talkstand (TEST-ONLY) spend: " + TkI(cats) + " cats taken inside the told line=" + TkLineSid(line) + " result=" + TkI(StoreMoneyPay(cats)));
}

void StandActs(void* dlg, void* line, void* a3, void* a4)
{
    const LONG mode = g_standMode;
    if (mode != kStandOff)
    {
        int t[32], v[32], items = 0;
        const int n = (line != 0) ? TkLineActsPod(line, t, v, 32, &items) : -1;
        const int onMain = SayOnMainThread();
        const int take = ((mode == kStandSwallow || (mode == kStandLate && onMain)) && n == 1 && t[0] == (int)g_standAct) ? 1 : 0;
        if (onMain) StandActsLog(dlg, line, t, n, take); else ::InterlockedIncrement64(&g_standOffMain);
        if (onMain && mode == kStandSpend) StandSpend(dlg, line, t, n);
        if (take && mode == kStandLate)
        {
            g_standHeld.dlg = dlg; g_standHeld.line = line; g_standHeld.a3 = a3; g_standHeld.a4 = a4;
            g_standHeld.me = SayReadPtr(dlg, kDlgMe); g_standHeld.ticks = kStandLateTicks;
        }
        if (take) return;
    }
    g_standActsOrig(dlg, line, a3, a4);
}

void StandSay(void* dlg, const std::string& text, void* line)
{
    if (g_standMode != kStandOff && SayOnMainThread())
        DebugLog("[TALK] talkstand (TEST-ONLY) speech: line=" + (line != 0 ? TkLineSid(line) : std::string("none")) + " text='" + text.substr(0, 80) + "' passed on");
    g_standSayOrig(dlg, text, line);
}

/* late's held-back call, at the safe point */
void StandLateTick()
{
    if (g_standHeld.ticks == 0 || --g_standHeld.ticks != 0) return;
    if (!TkLiveOwner(g_standHeld.dlg, g_standHeld.me)) { DebugLog("[TALK] talkstand (TEST-ONLY) late: not called on - the conversation's character is gone"); return; }
    DebugLog("[TALK] talkstand (TEST-ONLY) late: line=" + TkLineSid(g_standHeld.line) + " passed on now, " + TkI(kStandLateTicks) + " safe points later");
    if (StandCallPod(&g_standHeld) != 1) DebugLog("[TALK] talkstand (TEST-ONLY) late: the call faulted");
}
}   /* anonymous namespace */

std::string TalkStandArm(const std::string& arg)
{
    const char* const usage = "error talkstand: usage talkstand log | swallow <action number> | late <action number> | spend <cats> | off";
    LONG mode = kStandOff, act = 0;
    int cats = 0;
    const size_t sp = arg.find(' ');
    const std::string word = arg.substr(0, sp), num = sp == std::string::npos ? std::string() : arg.substr(sp + 1);
    if (word == "swallow" || word == "late" || word == "spend")
    {
        const std::string digits = (word == "spend" && !num.empty() && num[0] == '-') ? num.substr(1) : num;
        if (digits.empty() || digits.size() > (word == "spend" ? 7u : 3u) || digits.find_first_not_of("0123456789") != std::string::npos) return usage;
        if (word == "spend") { mode = kStandSpend; cats = std::atoi(num.c_str()); }
        else { mode = word == "late" ? kStandLate : kStandSwallow; act = (LONG)std::atoi(num.c_str()); }
    }
    else if (arg == "log") mode = kStandLog;
    else if (arg != "off") return usage;
    if (mode != kStandOff && (g_sayHook != 1 || HireDoActionsHookState() != 1)) return "error talkstand: this mod's own hooks of the two functions are not installed";
    if (mode != kStandOff && g_standActsHook == 0) g_standActsHook = HireStandInHook((void*)&StandActs, (void**)&g_standActsOrig) ? 1 : -1;
    if (mode != kStandOff && g_standSayHook == 0)
        g_standSayHook = (coop::AddHook((void*)(g_base + (uintptr_t)kDialogueSayRva), (void*)&StandSay, (void**)&g_standSayOrig) == coop::SUCCESS) ? 1 : -1;
    g_standCats = cats;
    ::InterlockedExchange(&g_standAct, act);
    ::InterlockedExchange(&g_standMode, mode);
    const std::string s = "talkstand " + arg + " actionsHook=" + TkI(g_standActsHook) + " speechHook=" + TkI(g_standSayHook) + " offMainCalls=" + TkI((long long)g_standOffMain);
    DebugLog("[TALK] " + s + " (TEST-ONLY)");
    return (mode != kStandOff && (g_standActsHook != 1 || g_standSayHook != 1)) ? "error " + s : "ok " + s;
}
#endif

/* T-1379 TEST-ONLY lever `announce name <Name> [peer]` | `announce <uid> [peer]` (cooptalk::TalkAnnounceArgs): this game's own,
   living NPC within 3000 u of this game's first own player character starts an announcement through the campaign arrival task's own
   entry 0x684BD0 (row StealthKoFailAlert: Steam_1.0.65 0x684BD0, 1.0.68 0x685660 - crime.cpp / effect.cpp bind the same row; its
   hook in crime.cpp passes every call but the two caught-roll sites straight through), called as 0x684CC0:15 calls it: (Dialogue,
   who 0, event 2, flag 0) - or who = the other player's nearest character copy with `peer`. With an event-2 line the engine ends a
   different-event conversation and sends event 2 (decomp_684bd0:21-27); with none it does nothing. The command channel picks and
   checks (MAIN THREAD); the call runs at the next K2 safe point (AnnounceDrain), where the NPC is checked again. One line after the
   call: the Dialogue's ended flag +0x148, event +0x188 and current line +0x198, and the outcome (cooptalk::TalkAnnounceOutcome). */
unsigned long long kAnnounceRva = 0; static coop::AddrReg kAnnounceRva_reg("StealthKoFailAlert", &kAnnounceRva);
typedef unsigned long long (*AnnounceFn)(void* dlg, void* who, unsigned int ev, char flag);
/* `with <dialogSid>`: the arrival task's whole call 0x684CC0(Dialogue, DIALOGUE record) - row CampaignArrivalAnnounce (Steam_1.0.65
   0x684CC0, 1.0.68 0x685750: the same body, only call / lea displacements differ - byte compare 2026-11-16). It adds the record to
   the NPC's event-2 list and calls 0x684BD0(dlg, 0, 2) (decomp_684cc0:7-15). The record is looked up by string id at run time. */
unsigned long long kArrivalAnnounceRva = 0; static coop::AddrReg kArrivalAnnounceRva_reg("CampaignArrivalAnnounce", &kArrivalAnnounceRva);
typedef unsigned long long (*ArrivalAnnounceFn)(void* dlg, void* record);
static int ArrivalCallPod(ArrivalAnnounceFn fn, void* dlg, void* rec, unsigned long long* r)
{
    __try { *r = fn(dlg, rec); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static std::string g_annDialogSid;   /* MAIN THREAD: the armed `with` record's string id ("" none) */
static unsigned int g_annUid = 0;
static int g_annPeer = 0;
static int g_annNearest = 0;
static int AnnounceCallPod(AnnounceFn fn, void* dlg, void* who, unsigned long long* r)
{
    __try { *r = fn(dlg, who, 2u, 0); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* this game's first own player character with a readable position (0 none) */
static ::Character* AnnounceRef(Ogre::Vector3* rpos)
{
    const int cap = MirrorCapacity();
    for (int i = 0; i < cap; ++i)
    {
        unsigned int u = 0; ::Character* c = 0; ::Faction* f = 0;
        if (!MirrorSlot(i, &u, &c) || u == 0 || !net::IsUidMine(u)) continue;
        if (!CrimeFactionOf(c, &f) || f == 0 || !IsPlayerFaction(f)) continue;
        if (SafeReadPosition(c, rpos)) return c;
    }
    return 0;
}
/* why the NPC cannot announce now ("" = it can): gone, not this game's, dead or down, no Dialogue, beyond 3000 u */
static std::string AnnounceUnfit(unsigned int uid, ::Character** out, float* dist)
{
    *out = 0; *dist = -1.0f;
    ::Character* const npc = FindSpawned(uid);
    if (npc == 0 || SayPlausiblePtr(npc) == 0) return "no character with that uid is loaded here";
    if (!net::IsUidMine(uid)) return "the character is not this game's (another game runs it)";
    if (CrimeIsDead(npc) != 0 || TkKnockedOutOrDeadPod(npc) != 0) return "the character is dead or knocked out";
    if (TalkDialogueOf(npc) == 0) return "the character's Dialogue does not read as one";
    Ogre::Vector3 rp, np;
    if (AnnounceRef(&rp) == 0 || !SafeReadPosition(npc, &np)) return "no own player character or NPC position to measure from";
    const float dx = np.x - rp.x, dz = np.z - rp.z;
    *dist = sqrtf(dx * dx + dz * dz);
    if (*dist > kTalkNearMax) return "the character is beyond 3000 u of this game's first own player character";
    *out = npc;
    return "";
}
/* the command channel, MAIN THREAD: pick, check, arm. The status line answers the harness. */
std::string AnnounceArm(const std::string& arg)
{
    std::string name, dialogSid; unsigned int uid = 0; int peer = 0, nearest = 0;
    if (!cooptalk::TalkAnnounceArgs(arg, &name, &uid, &peer, &nearest, &dialogSid))
        return "error announce usage: announce name <Name> [peer] | announce <uid> [peer] | announce nearest [peer] - or without peer: ... with <dialogSid>";
    if (kAnnounceRva == 0 || g_base == 0) { DebugLog("[TALK] announce REFUSED: the arrival entry (StealthKoFailAlert) is not in the address table"); return "error announce: no address row"; }
    if (!dialogSid.empty())
    {
        if (kArrivalAnnounceRva == 0) { DebugLog("[TALK] announce REFUSED: the arrival call (CampaignArrivalAnnounce) is not in the address table"); return "error announce: no arrival-call row"; }
        ::GameData* const gd = (coop::GameWorldPtr() != 0) ? coop::GameWorldPtr()->gamedata.getData(dialogSid) : 0;
        if (gd == 0) { DebugLog("[TALK] announce REFUSED: no game data record '" + dialogSid + "'"); return "error announce: no record " + dialogSid; }
        DebugLog("[TALK] announce record '" + dialogSid + "' = '" + gd->name + "' type=" + TkI((int)gd->type) + " (the arrival call adds it to the NPC's event-2 list)");
    }
    g_annDialogSid = dialogSid;
    if (EngineWritesBlocked()) { DebugLog("[TALK] announce REFUSED: engine writes are blocked"); return "error announce: engine writes blocked"; }
    if (nearest)
    {
        Ogre::Vector3 rp;
        if (AnnounceRef(&rp) == 0) { DebugLog("[TALK] announce nearest REFUSED: no own player character with a readable position"); return "error announce nearest: no own player character"; }
        g_annUid = 0; g_annPeer = peer; g_annNearest = 1;   /* g_annDialogSid set above */
        DebugLog(std::string("[TALK] announce nearest who=") + (peer ? "peer" : "none") + " ARMED - at the next safe point this game's own living NPCs nearest its first own player character are tried in turn until one announces");
        return "ok announce armed";
    }
    if (!name.empty())
    {
        const std::string key = coopsay::TalkPersonKey(name);
        float nd = -1.0f; std::string nn, why;
        if (LeverNearestNamed(key, kLeverPickOwnLiving, 0, kTalkNearMax, &uid, &nd, &nn, &why) == 0 || uid == 0)
        {
            DebugLog("[TALK] announce name '" + key + "' REFUSED: " + (why.empty() ? std::string("no such character with a uid") : why));
            return "error announce name: " + (why.empty() ? std::string("none") : why);
        }
    }
    ::Character* npc = 0; float dist = -1.0f;
    const std::string unfit = AnnounceUnfit(uid, &npc, &dist);
    if (!unfit.empty()) { DebugLog("[TALK] announce npc uid=" + TkU(uid) + " REFUSED: " + unfit); return "error announce: " + unfit; }
    g_annUid = uid; g_annPeer = peer; g_annNearest = 0;
    char b[200];
    std::sprintf(b, "[TALK] announce npc uid=%u '%s' dist=%.0f who=%s ARMED - runs at the next safe point", uid, TkNameStr(npc).c_str(), dist, peer ? "peer" : "none");
    DebugLog(std::string(b) + (dialogSid.empty() ? std::string() : " - through the arrival call with '" + dialogSid + "'"));
    return "ok announce armed";
}
/* TalkTestDrain, K2 safe point, MAIN THREAD: the armed call, the NPC checked again first. */
static int AnnounceOne(unsigned int uid, int peer, const std::string& dialogSid)
{
    ::Character* npc = 0; float dist = -1.0f;
    const std::string unfit = EngineWritesBlocked() ? std::string("engine writes are blocked") : AnnounceUnfit(uid, &npc, &dist);
    if (!unfit.empty()) { DebugLog("[TALK] announce npc uid=" + TkU(uid) + " NOT run: " + unfit); return cooptalk::kTalkAnnFaulted; }
    void* const dlg = TalkDialogueOf(npc);
    void* who = 0;
    if (peer)
    {
        Ogre::Vector3 np, q; float best = kTalkNearMax;
        const int cap = MirrorCapacity();
        if (SafeReadPosition(npc, &np))
            for (int i = 0; i < cap; ++i)
            {
                unsigned int u = 0; ::Character* c = 0; ::Faction* f = 0;
                if (!MirrorSlot(i, &u, &c) || u == 0 || net::IsUidMine(u)) continue;
                if (!CrimeFactionOf(c, &f) || f == 0 || !IsPeerFaction(f) || !SafeReadPosition(c, &q)) continue;
                const float dx = q.x - np.x, dz = q.z - np.z, d = sqrtf(dx * dx + dz * dz);
                if (d < best) { best = d; who = c; }
            }
        if (who == 0) { DebugLog("[TALK] announce npc uid=" + TkU(uid) + " NOT run: `peer` and no character of the other player within 3000 u"); return cooptalk::kTalkAnnFaulted; }
    }
    const int ev0 = TkReadIntPod(dlg, kDlgConvEvent), end0 = TkReadBytePod(dlg, kDlgEnded);
    unsigned long long r = 0;
    int called = 0;
    if (!dialogSid.empty())
    {   /* the arrival task's whole call: the record looked up again here (a reload between arm and drain) */
        ::GameData* const gd = (coop::GameWorldPtr() != 0) ? coop::GameWorldPtr()->gamedata.getData(dialogSid) : 0;
        if (gd == 0 || kArrivalAnnounceRva == 0) { DebugLog("[TALK] announce npc uid=" + TkU(uid) + " NOT run: the record '" + dialogSid + "' or the arrival-call row is gone"); return cooptalk::kTalkAnnFaulted; }
        called = ArrivalCallPod((ArrivalAnnounceFn)(g_base + (uintptr_t)kArrivalAnnounceRva), dlg, (void*)gd, &r);
    }
    else called = AnnounceCallPod((AnnounceFn)(g_base + (uintptr_t)kAnnounceRva), dlg, who, &r);
    const int ended = TkReadBytePod(dlg, kDlgEnded), ev = TkReadIntPod(dlg, kDlgConvEvent), line = SayReadPtr(dlg, kDlgCurLine) != 0 ? 1 : 0;
    const int o = cooptalk::TalkAnnounceOutcome(called, ended, ev);
    char b[420];
    std::sprintf(b, "[TALK] announce npc uid=%u '%s' dist=%.0f who=%s call=%s: before ended=%d ev=%d -> called=%d result=%llu after ended(+0x148)=%d ev(+0x188)=%d line(+0x198)=%d: %s",
                 uid, TkNameStr(npc).c_str(), dist, who != 0 ? TkNameStr(who).c_str() : "none", dialogSid.empty() ? "0x684BD0" : "0x684CC0+record",
                 end0, ev0, called, r & 0xFFull, ended, ev, line, cooptalk::TalkAnnounceOutcomeName(o));
    if (o == cooptalk::kTalkAnnFaulted) ErrorLog(std::string(b)); else DebugLog(std::string(b));
    return o;
}
static void AnnounceDrain()
{
    if (g_annUid == 0 && g_annNearest == 0) return;
    const unsigned int uid = g_annUid; const int peer = g_annPeer, nearest = g_annNearest;
    const std::string dialogSid = g_annDialogSid;
    g_annUid = 0; g_annPeer = 0; g_annNearest = 0; g_annDialogSid.clear();
    if (!nearest) { AnnounceOne(uid, peer, dialogSid); return; }
    /* nearest: this game's own living NPCs (uid mine, not a player faction, a Dialogue), nearest first, within 3000 u */
    Ogre::Vector3 rp;
    if (EngineWritesBlocked() || AnnounceRef(&rp) == 0) { DebugLog("[TALK] announce nearest NOT run: engine writes blocked or no own player character"); return; }
    std::vector<std::pair<float, unsigned int> > cand;
    const int cap = MirrorCapacity();
    for (int i = 0; i < cap; ++i)
    {
        unsigned int u = 0; ::Character* c = 0; ::Faction* f = 0; Ogre::Vector3 q;
        if (!MirrorSlot(i, &u, &c) || u == 0 || !net::IsUidMine(u) || SayPlausiblePtr(c) == 0) continue;
        if (!CrimeFactionOf(c, &f) || f == 0 || IsPlayerFaction(f) || IsPeerFaction(f)) continue;
        if (CrimeIsDead(c) != 0 || TkKnockedOutOrDeadPod(c) != 0 || TalkDialogueOf(c) == 0 || !SafeReadPosition(c, &q)) continue;
        const float dx = q.x - rp.x, dz = q.z - rp.z, d = sqrtf(dx * dx + dz * dz);
        if (d <= kTalkNearMax) cand.push_back(std::make_pair(d, u));
    }
    std::sort(cand.begin(), cand.end());
    int tried = 0, hit = 0;
    for (size_t k = 0; k < cand.size() && tried < cooptalk::kTalkAnnNearestTries && hit == 0; ++k)
    {
        ++tried;
        if (AnnounceOne(cand[k].second, peer, dialogSid) == cooptalk::kTalkAnnAnnouncing) hit = 1;
    }
    DebugLog("[TALK] announce nearest: " + TkI(tried) + " of " + TkI((int)cand.size()) + " own NPC(s) within 3000 u tried - "
             + (hit ? std::string("one is ANNOUNCING") : std::string("none announced")));
}

void TalkTestDrain()
{
    DlgWinGuard();     /* T-831: a shown conversation with a removed character ends before the window's next update calls through it */
    TradeWinGuard();   /* T-1230: an open trade window whose trader is gone closes before its next update calls through it */
    PortraitDrain();   /* T-804: the portrait refreshes held since the last safe point, before anything below changes the window */
    OffMainActsDrain();   /* log-only: window-opening actions run off the main thread */
    TalkOffDrain();   /* P26 stage 0 fold 1: the off-thread starts, every K2 safe point */
    FreedSendDrain();   /* T-980: a copy's unlock event, freed by this game's character, to the prisoner's owner */
    CopyRunnerTick();   /* the copies nobody this game can reach runs: their own lines run here */
    CopyLineDrain();   /* the lines of copies refused since the last safe point: logged, their conversations queued for the next line */
    CopyOwnEndDrain();   /* T-719: a copy's own conversation ends here (before an arrived PROMPT looks at its Dialogue) */
    TalkCursorDrain();   /* T-737: the talk cursor's preloads and queued ASKs (it tests teardown and a blocked world itself) */
    TalkPartDrain();   /* what our own speakers' lines do to other games' characters: sent, before the arrived answers are read */
    TkSafePoint();    /* P26 stages 1-3: every K2 safe point */
    TalkOrderDrain();   /* T-726: this game's player's talk orders (after TkP25Drain, so a click sent as a REQUEST names its req) */
    AnnounceDrain();    /* T-1379 TEST-ONLY: the `announce` lever's call */
    TalkSightTick();  /* P26 stage 6 talksight: one try per K2 safe point while armed */
    TkArrWatchTick(); /* P26s6 arrival probe: the leader's walk and the event-1 arrival */
    TalkTestWalkTick();   /* talktest ... walk: the NPC's place while the walker goes */
    TalkOneWinDrain();   /* T-978 B2: the newest talk refused while the window was busy, sent again once it is empty */
    OwFrzDrain();   /* T-978 A: an off-main end road's ask, the link gone, the window moved on */
#ifdef SW_DEV_BUILD
    NpcSayDrain();   /* T-978 TEST-ONLY npcsay: the armed line said before the hold's tick, so a forwarded or shown conversation's hold takes it at once */
    StandLateTick();   /* TEST-ONLY talkstand late: the held-back call */
#endif
    OwBubbleHoldTick();   /* T-978 BUBBLE: a bubble said before the window opened does not end its conversation */
    if (::InterlockedExchange(&g_talkTestPending, 0) == 0) return;
    if (EngineWritesBlocked()) { TalkTestSkip("engine writes are blocked (world loading or tearing down)"); return; }
    if (kDialogueSendEventRva == 0 || g_base == 0) { TalkTestSkip("DialogueSendEvent is not in the address table"); return; }
    ::Character* ref = 0; Ogre::Vector3 rpos;
    const int cap = MirrorCapacity();
    for (int i = 0; i < cap && ref == 0; ++i)
    {
        unsigned int u = 0; ::Character* c = 0; ::Faction* f = 0;
        if (!MirrorSlot(i, &u, &c) || u == 0 || !net::IsUidMine(u)) continue;
        if (!CrimeFactionOf(c, &f) || f == 0 || !IsPlayerFaction(f)) continue;
        if (!SafeReadPosition(c, &rpos)) continue;
        ref = c;
    }
    ::Character* target = 0; unsigned int tuid = 0; float tdist = -1.0f;
    ::Character* peerNpc = 0; float peerDist = -1.0f;   /* nearestpeer: the speaker picked here */
    if (g_talkTestPeer)
    {
        /* T-1152 nearestpeer (TEST-ONLY): the speaker is the nearest living, conscious character with a Dialogue that TkPlayerSpeaker
           reads as another player's within the radius of this game's first own player character; the target (`who`) is that own
           character, so the sendEvent below is the call a click on that character makes (detour_sendEvent keeps the talk order). */
        if (ref == 0) { TalkTestSkip("nearestpeer: no own player-faction character with a readable position to search near"); return; }
        float best = g_talkTestPeerR; unsigned int pu = 0;
        for (int i = 0; i < cap; ++i)
        {
            unsigned int u = 0; ::Character* c = 0; Ogre::Vector3 q;
            if (!MirrorSlot(i, &u, &c) || u == 0 || c == ref || SayPlausiblePtr(c) == 0) continue;
            if (!TkPlayerSpeaker(c)) continue;   /* the speaker test detour_startPlayerConv refuses by */
            if (CrimeIsDead(c) != 0 || IsDownedCharacter(c)) continue;
            if (TalkDialogueOf(c) == 0 || !SafeReadPosition(c, &q)) continue;
            const float dx = q.x - rpos.x, dz = q.z - rpos.z, d = sqrtf(dx * dx + dz * dz);
            if (d < best || (d == best && peerNpc != 0 && u < pu)) { best = d; peerNpc = c; pu = u; }
        }
        if (peerNpc == 0)
        {
            ++g_talkTestSkipped;
            char eb[200];
            std::sprintf(eb, "[TALK] talktest error nearestpeer: none within %.0f u of this game's first own player character", (double)g_talkTestPeerR);
            DebugLog(std::string(eb));
            return;
        }
        target = ref; tuid = FindSpawnedUid(ref); tdist = 0.0f; peerDist = best;
        char pn[48];
        TalkName(peerNpc, pn);
        char pb[320];
        std::sprintf(pb, "[TALK] talktest nearestpeer pick: npc uid=%u '%s' faction=otherPlayer mine=%d dist=%.1f (radius %.0f) -> target uid=%u (this game's first own player character)",
                     pu, pn, net::IsUidMine(pu) ? 1 : 0, (double)best, (double)g_talkTestPeerR, tuid);
        DebugLog(std::string(pb));
    }
    else if (g_talkTestTargetUid != 0)
    {
        target = FindSpawned(g_talkTestTargetUid);
        if (target == 0 || SayPlausiblePtr(target) == 0) { char nb[80]; std::sprintf(nb, "target uid %u is not here", g_talkTestTargetUid); TalkTestSkip(nb); return; }
        tuid = g_talkTestTargetUid;
    }
    else
    {
        if (ref == 0) { TalkTestSkip("no own player-faction character with a readable position to search near"); return; }
        float best = kTalkNearMax;
        for (int i = 0; i < cap; ++i)
        {
            unsigned int u = 0; ::Character* c = 0; ::Faction* f = 0; Ogre::Vector3 q;
            if (!MirrorSlot(i, &u, &c) || u == 0 || net::IsUidMine(u)) continue;
            if (!CrimeFactionOf(c, &f) || f == 0 || !IsPeerFaction(f)) continue;
            if (!SafeReadPosition(c, &q)) continue;
            const float dx = q.x - rpos.x, dz = q.z - rpos.z, d = sqrtf(dx * dx + dz * dz);
            if (d < best || (d == best && target != 0 && u < tuid)) { best = d; target = c; tuid = u; }
        }
        if (target == 0) { TalkTestSkip("no character of the other player within 3000 u of this game's first own player character"); return; }
        tdist = best;
    }
    Ogre::Vector3 tpos;
    if (!SafeReadPosition(target, &tpos)) { TalkTestSkip("the target's position is unreadable"); return; }
    ::Character* npc = 0; float ndist = -1.0f;
    if (peerNpc != 0) { npc = peerNpc; ndist = peerDist; }   /* nearestpeer: picked above */
    else if (g_talkTestNpcUid != 0)
    {
        npc = FindSpawned(g_talkTestNpcUid);
        if (npc == 0 || SayPlausiblePtr(npc) == 0) { char nb[80]; std::sprintf(nb, "NPC uid %u is not here", g_talkTestNpcUid); TalkTestSkip(nb); return; }
    }
    else
    {
        if (coop::GameWorldPtr() == 0) { TalkTestSkip("no GameWorld to walk"); return; }
        const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
        if (all.size() > 20000) { TalkTestSkip("the character update list has an implausible size"); return; }
        float best = kTalkNearMax;
        int animals = 0;   /* animals are skipped (GroundAnimalAppPod == 1), as talkprompt skips them */
        for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
        {
            ::Character* c = *it; ::Faction* f = 0; Ogre::Vector3 q;
            if (c == target || SayPlausiblePtr(c) == 0 || !CrimeFactionOf(c, &f) || f == 0) continue;
            if (IsPlayerFaction(f) || IsPeerFaction(f)) continue;
            if (g_talkTestNearCopy) { const unsigned int cu = FindSpawnedUid(c); if (cu == 0 || net::IsUidMine(cu)) continue; }   /* P25: a copy the other game drives */
            if (CrimeIsDead(c) != 0 || IsDownedCharacter(c)) continue;
            if (TalkDialogueOf(c) == 0 || !SafeReadPosition(c, &q)) continue;
            if (GroundAnimalAppPod(c) == 1) { ++animals; continue; }
            const float dx = q.x - tpos.x, dz = q.z - tpos.z, d = sqrtf(dx * dx + dz * dz);
            if (d < best) { best = d; npc = c; }
        }
        if (npc == 0)
        {
            char sb[160];
            std::sprintf(sb, "no living, conscious non-player character with a Dialogue within 3000 u of the target (%d animals skipped)", animals);
            TalkTestSkip(sb); return;
        }
        ndist = best;
    }
    void* dlg = TalkDialogueOf(npc);
    if (dlg == 0) { TalkTestSkip("the NPC's Dialogue does not read as one"); return; }
    unsigned int nuid = 0, tu2 = 0;
    const int nk = TalkKindOf(npc, &nuid);
    const int tk = TalkKindOf(target, &tu2);
    char nn[48], tn[48];
    TalkName(npc, nn);
    TalkName(target, tn);
    if (g_talkTestWalk) { g_talkTestWalk = 0; TalkTestWalkStart(npc, nuid, nk, nn, target, tuid, tk, tn, tpos); return; }   /* the engine's Talk order, no sendEvent here */
    const long long s0 = g_talkStarted, p0 = g_talkPlayerStarts, w0 = g_talkWindow, c0 = g_talkCalls;
    const SendEventFn fn = (SendEventFn)(g_base + (uintptr_t)kDialogueSendEventRva);   /* the engine's entry (hooked: counted like any call) */
    { char p114[2048]; P114GateLine(dlg, npc, target, nuid, (int)g_talkTestEvent, p114); DebugLog(std::string(p114)); }   /* PROBE P114 */
    int result = 0;
    g_talkLever = 1;
    const int called = TalkSendPod(fn, dlg, target, g_talkTestEvent, &result);
    g_talkLever = 0;
    g_talkCurEvent = -1;   /* a fault inside would have skipped detour_sendEvent's restore */
    ++g_talkTestRan;
    if (!called) ++g_talkTestFaulted;
    char b[640];
    std::sprintf(b, "[TALK] talktest %s ev=0x%X npc uid=%u %s '%s' dist=%.1f -> target uid=%u %s '%s' dist=%.1f: sendEvent=%d;"
                 " during the call starterCalls=%lld started=%lld playerStarted=%lld windowWouldOpen=%lld host=%d",
                 called ? "SENT" : "FAULTED", (unsigned int)g_talkTestEvent, nuid, coopsay::TalkTargetName(nk), nn, ndist,
                 tuid, coopsay::TalkTargetName(tk), tn, tdist, result, g_talkCalls - c0, g_talkStarted - s0,
                 g_talkPlayerStarts - p0, g_talkWindow - w0, net::SessionIsHost() ? 1 : 0);
    DebugLog(std::string(b));
}

static std::string TalkByEventString(const long long* counts)
{
    std::string s;
    for (int i = 0; i < coopsay::kTalkEventBuckets; ++i)
    {
        if (counts[i] == 0) continue;
        char b[48];
        if (i == coopsay::kTalkEventBuckets - 1) std::sprintf(b, "%sother:%lld", s.empty() ? "" : ",", counts[i]);
        else std::sprintf(b, "%s0x%X:%lld", s.empty() ? "" : ",", (unsigned int)i, counts[i]);
        s += b;
    }
    return s;
}

/* P26 stage 0 fold 1: the off-thread part of the REPORT line. */
static std::string TalkOffCountsString()
{
    long long se[coopsay::kTalkEventBuckets], ne[coopsay::kTalkEventBuckets];
    for (int i = 0; i < coopsay::kTalkEventBuckets; ++i)
    {
        se[i] = (long long)g_talkOffStartedByEvent[i];
        ne[i] = (long long)g_talkOffNotStartedByEvent[i];
    }
    const long long* t = g_talkOffByTarget;
    const long long* s = g_talkOffBySpeaker;
    char b[900];
    std::sprintf(b, " offThread[started,notStarted,drained,stale,dropped]=%lld,%lld,%lld,%lld,%lld"
                 " offThreadMore[noLine,whoNull,playerCalls,otherTid,startedDirect,notStartedDirect]=%lld,%lld,%lld,%lld,%lld,%lld"
                 " offThreadTid=%lu(%s)"
                 " offStartedByTarget[none,mine,partnerCopy,npcMine,npcCopy,unread,stale]=%lld,%lld,%lld,%lld,%lld,%lld,%lld"
                 " offStartedBySpeaker[none,mine,partnerCopy,npcMine,npcCopy,unread,stale]=%lld,%lld,%lld,%lld,%lld,%lld,%lld",
                 (long long)g_talkOffStarted, (long long)g_talkOffNotStarted, g_talkOffDrained, g_talkOffStale,
                 (long long)g_talkOffDropped, (long long)g_talkOffNoLine, (long long)g_talkOffWhoNull,
                 (long long)g_talkOffPlayerCalls, (long long)g_talkOffOtherTid, (long long)g_talkOffStartedDirect,
                 (long long)g_talkOffNotStartedDirect, (unsigned long)g_talkOffTid, EngineThreadNameOf((unsigned long)g_talkOffTid),
                 t[0], t[1], t[2], t[3], t[4], t[5], t[6], s[0], s[1], s[2], s[3], s[4], s[5], s[6]);
    return std::string(b) + " offStartedByEvent=[" + TalkByEventString(se) + "] offNotStartedByEvent=[" + TalkByEventString(ne) + "]";
}

// ===========================================================================================
// T-737 - THE TALK CURSOR (src/common/talkcursor.h). A player sees the talk cursor on another game's NPC where a single-player game
// would show it. The hover's test Dialogue 0x679FC0 (characterSelected -> 0x67A170 / 0x67A190; the same test decides the click's talk
// order) answers, for an NPC another game drives, with THAT game's last answer for this talker - never the copy's own line pick, which
// runs over the copy's out-of-date state (the click itself already goes to the NPC's game as a P25 REQUEST).
// The asker, MAIN THREAD, only while characterSelected or the order menu's build (showContextMenu) runs on this thread (policy.cpp's
//   TalkHoverScope) and only for an
//   NPC whose click would become a P25 REQUEST (the road on; another game drives it; not a player's character; a talker of this game's
//   own player faction with a uid - otherwise the click runs here and the engine's own answer stands, localKept):
//   - it never talks now (dead, a player faction - 0x679FC0's own tests, read on the copy): false, nothing sent (filteredNever).
//     T-1077: the copy's own event-1 list is NOT a refusal here (cooptalk::TalkCursorCopyMayAsk) - the engine hands a new
//     character its dialogue set by birth order in its squad, and copies are built in spawn-message order, so a trader's copy can
//     lack the greeting list the trader has on its own game; that game answers from its own NPC. (The preload below still asks
//     only for copies that have the list - the hover asks for the rest.)
//   - the talker is the speaker the engine itself picks: 0x679FC0 runs with a capture set, and its _chooseDialog call 0x679630 hands
//     the speaker back and picks nothing; a copy holding a parked line answers before that pick - then the talker the last hover
//     used (else the first own player-faction character) is asked about;
//   - the answer is the cache's (npcUid, talkerUid) entry: talk / talk(parked) = true (talk(parked) shown as the plain talk cursor:
//     s_talk is read from the copy's own parked-line field, which the engine also replays as a line); no = false; none yet, or
//     unknown (the NPC's game has no copy of the talker) = false for a hover (the ordinary cursor) and the engine's own answer for a
//     click or the order menu (as before the talk cursor: the click becomes the P25 REQUEST and the NPC's game decides);
//   - ASK on events only: a fresh hover (another character, or the same one not seen on the frame before - the mouse left and came
//     back; the mod's main-loop frame count) asks even with a cached answer, which shows meanwhile; a pair with no answer at all is
//     asked; never while an ASK for that pair is queued or waiting. A copy made here that may talk queues one preload ASK (the same
//     talker), sent at most 4 per 500 ms. An ASK that cannot be sent stays queued and the others are tried; an ASK unanswered after
//     30 s is dropped (the cache keeps what it had).
//   - the cache forgets an NPC when its copy is removed (DESPAWN), a peer's answers when that peer goes, everything at world teardown.
// The NPC's game, the K2 safe point: an ASK for its own NPC and the asker's copy of the talker is answered as a REQUEST's start would
//   decide it - the parked line, the never-talks tests, then _chooseDialog over the event-1 list with the talker's copy, under the same
//   corrections (the _checkCondition hook answers DC_IS_PLAYER and the money condition by the ASK's purse, noted as a REQUEST's is).
// A game speaking another protocol is never asked: it is refused at HELLO / WELCOME (net/session.cpp kProtocolVersion).
// ===========================================================================================
namespace {
unsigned long long kTcCanTalkRva = 0; static coop::AddrReg kTcCanTalkRva_reg("DialoguePlayerCanTalk", &kTcCanTalkRva);   /* Steam_1.0.65 0x679FC0 (1.0.68 0x67AA50): bool (Dialogue*) - the hover's talk test */
unsigned long long kTcChooseRva = 0;  static coop::AddrReg kTcChooseRva_reg("DialogueChooseDialog", &kTcChooseRva);       /* Steam_1.0.65 0x679630 (1.0.68 0x67A0C0): DialogLineData* (Dialogue*, DialogChoiceList*, Character* speaker, bool) */
const size_t kTcDlgParked = 0xC8;   /* Dialogue: the parked interrupt line - 0x679FC0's first test; characterSelected's s_talk test */
typedef bool (*TcCanTalkFn)(void* dlg);
typedef void* (*TcChooseFn)(void* dlg, void* list, void* speaker, char flag);
TcCanTalkFn orig_tcCanTalk = 0;
TcChooseFn orig_tcChoose = 0;
int g_tcCanHook = 0, g_tcChooseHook = 0, g_tcOn = 0;
volatile DWORD g_tcCsTid = 0;        /* the thread inside characterSelected now (policy.cpp's scope), 0 none */
void* volatile g_tcCsWho = 0;        /* ... and the character it is about */
void* g_tcLastHover = 0;             /* MAIN THREAD: the character the last characterSelected was about */
volatile LONG g_tcCsKind = 0;        /* ... and its kind (coop::kTalkScope*: a hover, a click, the order menu's build) */
long long g_tcLastHoverFrame = -10;  /* MAIN THREAD: the main-loop frame of the last characterSelected call (g_tcLastHover) */
int g_tcHoverFresh = 0;              /* MAIN THREAD: the hover reached g_tcLastHover and has not asked for it yet */
volatile DWORD g_tcCapTid = 0;       /* the thread whose 0x679FC0 call hands its speaker back instead of picking a line, 0 none */
void* volatile g_tcCapDlg = 0;
void* volatile g_tcCapSpeaker = 0;
volatile LONG g_tcCapHit = 0;
unsigned int g_tcLastTalker = 0;     /* MAIN THREAD: the talker uid the last hover's engine picked (the preload's talker) */
struct TcEntry { int answer; unsigned long tick; unsigned int peer; };
std::map<unsigned long long, TcEntry> g_tcCache;   /* MAIN THREAD: TalkCursorKey(npc, talker) -> the NPC's game's last answer */
struct TcAsk { unsigned int askId, npcUid, talkerUid, peer; unsigned long tick; int preload; };
std::vector<TcAsk> g_tcWaiting;      /* MAIN THREAD: ASKs sent, waiting for their ANSWER */
struct TcQueued { unsigned int npcUid, talkerUid; int preload; };
std::vector<TcQueued> g_tcQueue;     /* MAIN THREAD: ASKs not yet sent - the hover's first, then the preloads */
std::vector<unsigned int> g_tcPreload;   /* MAIN THREAD: copies made here, not yet looked at for a preload */
unsigned int g_tcNextAsk = 0;
unsigned long g_tcWinStart = 0;
int g_tcWinSent = 0;
long long g_tcAsked = 0, g_tcPreloadAsked = 0, g_tcAnswered = 0, g_tcYes = 0, g_tcNo = 0, g_tcUnknown = 0, g_tcCacheUsed = 0,
          g_tcNoAnswerYet = 0, g_tcFilteredNever = 0, g_tcQueuedMax = 0;
volatile LONG64 g_tcLocalKept = 0;
volatile LONG64 g_tcPlayerNoTalk = 0;   /* T-1468 (ANY THREAD, in the hover's scope): another player's character answered "no talk", as the click */
long long g_tcClickEngine = 0, g_tcSendSkipped = 0;   /* MAIN THREAD: a click / menu with no answer yet given the engine's own; an ASK not sent this pass */
const int kTcLogAsk = 0, kTcLogAnswer = 1, kTcLogAsked = 2, kTcLogOther = 3, kTcLogKinds = 4;
long long g_tcLogN[kTcLogKinds];

/* a throttle per kind (the first 5, then every 100th, the line saying which one it is) */
void TcLog(int kind, const std::string& s)
{
    const long long n = ++g_tcLogN[kind];
    if (!cooptalk::TalkLogNthDue(n)) return;
    if (n <= 5) { DebugLog(s); return; }
    char t[64];
    std::sprintf(t, " (line %lld of this kind)", n);
    DebugLog(s + t);
}

/* 0x679FC0's never-talks tests, read-only, in its order: the event-1 conversation list (a missing key reads as none - the engine's
   operator[] would insert an empty one), the NPC's vt +0x30 (dead), its vt +0x58 faction's +0x250 (a player faction). 1 read, 0
   unreadable. No C++ object. */
int TcNeverPod(void* dlg, void* npc, int* hasList, void** list, int* dead, int* playerFac)
{
    long long ms = 0;
    void* const l = TkConvListPod(dlg, 1, &ms);
    if (ms < 0 || npc == 0) return 0;
    *list = l;
    *hasList = (l != 0) ? 1 : 0;
    __try
    {
        void* const* vt = *(void* const* const*)npc;
        *dead = (((char (*)(void*))vt[0x30 / sizeof(void*)])(npc) != 0) ? 1 : 0;
        const char* const f = (const char*)((void* (*)(void*))vt[0x58 / sizeof(void*)])(npc);
        if (f == 0) return 0;
        *playerFac = (*(void* const*)(f + 0x250) != 0) ? 1 : 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* The NPC's game: the engine's line pick for that talker. 1 called (*line, 0 = none), 0 faulted. No C++ object. */
int TcChoosePod(void* dlg, void* list, void* who, void** line)
{
    *line = 0;
    const TcChooseFn fn = (orig_tcChoose != 0) ? orig_tcChoose : (TcChooseFn)(g_base + (uintptr_t)kTcChooseRva);
    __try { *line = fn(dlg, list, who, 0); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { *line = 0; return 0; }
}

/* T-980: THE LINE A CAGED PRISONER THIS GAME DRIVES HAS FOR ANOTHER PLAYER'S CHARACTER. A line can name the factions it is for
   (DialogLineData +0x80 count, +0x88 list): _chooseDialog gives it +2 when the listener's faction is listed (0x671120), and the line
   test 0x6784A0 refuses it unless the listener's own faction, or that of a squad mate the NPC can see, is listed (decomp_6784a0). A
   recruit-the-prisoner line is for the player's faction; the other player's character here is in its stand-in faction, so the pick
   for it finds nothing. Then the pick is made once more with this game's own player character nearest the NPC as the listener, for
   that faction test only: every condition the engine asks about it is asked about the character actually talking
   (detour_s6CheckCond, g_tcSub*), and the line found is kept only when it is one of the list's own lines and nothing else in it
   reads the listener (TcInTopListPod, TcLineListenerReadsPod). The re-pick is made only for the talk cursor's question or for a
   conversation this game passes on to the other game (TcConvPassedOn), never when a line in the list or in a list nested under one
   names the listener's squad mates (TcListSquadReadsPod), and never with a knocked-out or dead stand-in. The line is then said to
   the talker as any other (the P25 / P26 road). Ported from the third public pull
   request (eb042a1) by MassDivide, with the listener fixed: there, the whole pick read this game's nearest character. MAIN THREAD
   (MirrorSlot); any other case returns the first pick. */
long long g_tcSubTried = 0, g_tcSubPicked = 0, g_tcSubNoStandIn = 0, g_tcSubLineRefused = 0;   /* MAIN THREAD */
long long g_tcSubNotForwarded = 0, g_tcSubSquadSkip = 0;   /* MAIN THREAD: not made - a conversation not passed on / a squad-mate line */

/* 1 = the line reads the listener past its faction (decomp_6784a0): +0xF8 the characters it is for (the listener's vt+0x58), +0x158
   and +0x1B0 / +0x1C0 the listener's squad mates, +0x1E4 > 0 a value of the listener's own (+0x1A0 -> +0xDC); 0 none; -1 unreadable.
   No C++ object. */
static int TcLineListenerReadsPod(const void* line)
{
    if (line == 0) return -1;
    __try
    {
        const char* const p = (const char*)line;
        return cooptalk::TalkCagedListenerReads(*(const unsigned long long*)(p + 0xF8), *(const int*)(p + 0x158), *(const int*)(p + 0x1B0),
                                                *(const int*)(p + 0x1C0), *(const int*)(p + 0x1E4));
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* A line list as _chooseDialog walks it (decomp_679630): +0x8 the count (unsigned), +0x10 the line pointers; a line's +0x1E8 is the
   list nested under it, searched with the same listener once the line passed (decomp_679630:117). */
const size_t kTcListCount = 0x8, kTcListLines = 0x10, kTcLineNested = 0x1E8;
const int kTcWalkDepth = 16, kTcWalkLines = 4096;

/* 1 = a line in list, or in a list nested under one of its lines (any depth), names the listener's squad mates
   (cooptalk::TalkCagedSquadReads); 0 none; -1 unreadable, nested deeper than kTcWalkDepth or more than kTcWalkLines lines in all
   (*budget counts them down). No C++ object. */
static int TcListSquadReadsPod(const void* list, int depth, int* budget)
{
    if (list == 0) return 0;
    if (depth > kTcWalkDepth) return -1;
    __try
    {
        const char* const l = (const char*)list;
        const unsigned int n = *(const unsigned int*)(l + kTcListCount);
        const char* const* const a = *(const char* const* const*)(l + kTcListLines);
        if (n != 0 && a == 0) return -1;
        for (unsigned int i = 0; i < n; ++i)
        {
            if (--*budget < 0) return -1;
            const char* const p = a[i];
            if (p == 0) continue;
            if (cooptalk::TalkCagedSquadReads(*(const int*)(p + 0x158), *(const int*)(p + 0x1B0), *(const int*)(p + 0x1C0), *(const int*)(p + 0x80)) == 1) return 1;
            const int r = TcListSquadReadsPod(*(const void* const*)(p + kTcLineNested), depth + 1, budget);
            if (r != 0) return r;
        }
        return 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* 1 = line is one of list's own lines, not one from a list nested under a line (whose parent passed the engine's test with the
   stand-in as the listener); 0 not; -1 unreadable. No C++ object. */
static int TcInTopListPod(const void* list, const void* line)
{
    if (list == 0 || line == 0) return -1;
    __try
    {
        const char* const l = (const char*)list;
        const unsigned int n = *(const unsigned int*)(l + kTcListCount);
        const void* const* const a = *(const void* const* const*)(l + kTcListLines);
        if (n != 0 && a == 0) return -1;
        for (unsigned int i = 0; i < n; ++i) if (a[i] == line) return 1;
        return 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* 1 = dlg's conversation with talker is one this game passes on to the other game: its open forwarded conversation (g_tkConvs) is
   with talker, or dlg is the Dialogue a REQUEST's own start runs on now (g_p25StartDlg; that start is marked and forwarded); 0
   otherwise - a line found then would run its actions on this game only. MAIN THREAD. */
static int TcConvPassedOn(void* dlg, void* talker)
{
    if (dlg == 0 || talker == 0) return 0;
    if (dlg == g_p25StartDlg) return 1;
    std::map<void*, TkConv>::const_iterator it = g_tkConvs.find(dlg);
    if (it == g_tkConvs.end()) return 0;
    const unsigned int tu = FindSpawnedUid((::Character*)talker);
    return (tu != 0 && it->second.targetUid == tu) ? 1 : 0;
}

/* this game's own character of its player faction nearest pos that is not knocked out or dead (a knocked-out or dead stand-in has
   no squad for the line test to read), 0 none. MAIN THREAD (MirrorSlot). */
static ::Character* TcOwnPlayerCharNear(const Ogre::Vector3& pos)
{
    ::Faction* const mine = LocalPlayerFaction();
    if (mine == 0) return 0;
    ::Character* best = 0;
    float bd = 0.0f;
    const int cap = MirrorCapacity();
    for (int i = 0; i < cap; ++i)
    {
        unsigned int u = 0;
        ::Character* c = 0;
        ::Faction* f = 0;
        if (!MirrorSlot(i, &u, &c) || u == 0 || c == 0 || !net::IsUidMine(u)) continue;
        if (!CrimeFactionOf(c, &f) || f != mine) continue;
        if (TkKnockedOutOrDeadPod(c) != 0) continue;   /* down or unreadable */
        Ogre::Vector3 v;
        if (!SafeReadPosition(c, &v)) continue;
        const float dx = v.x - pos.x, dy = v.y - pos.y, dz = v.z - pos.z;
        const float d = dx * dx + dy * dy + dz * dz;
        if (best == 0 || d < bd) { best = c; bd = d; }
    }
    return best;
}

/* the one re-pick call inside its listener scope (g_tcSub*, read by detour_s6CheckCond). No C++ object. */
static void* TcChooseScopedPod(TcChooseFn fn, void* dlg, void* list, void* standIn, void* talker, char flag)
{
    void* line = 0;
    g_tcSubStandIn = standIn;
    g_tcSubTalker = talker;
    g_tcSubTid = ::GetCurrentThreadId();
    __try { line = fn(dlg, list, standIn, flag); }
    __except (EXCEPTION_EXECUTE_HANDLER) { line = 0; }
    g_tcSubTid = 0;
    g_tcSubStandIn = 0;
    g_tcSubTalker = 0;
    return line;
}

/* the pick for talker made once more (see above) when the engine's own pick (first) found nothing; else first. cursorAsk 1 = the
   talk cursor's question from the other game (a pick only), 0 = the engine's own pick (its line runs here) */
static void* TcCagedRepick(void* dlg, void* list, void* talker, char flag, void* first, int cursorAsk)
{
    if (first != 0 || dlg == 0 || talker == 0 || g_base == 0) return first;
    const TcChooseFn fn = (orig_tcChoose != 0) ? orig_tcChoose : (kTcChooseRva != 0 ? (TcChooseFn)(g_base + (uintptr_t)kTcChooseRva) : 0);
    /* read in this order so another thread pays one test */
    const int onMain = (SayOnMainThread() != 0) ? 1 : 0;
    const int talkerPeer = (onMain && TkPeerTarget(talker)) ? 1 : 0;
    void* const npc = talkerPeer ? SayReadPtr(dlg, kDlgMe) : 0;
    const int npcOwner = (npc != 0) ? TkS6Owner(npc) : 0;
    ::Faction* nf = 0;
    const int npcPlayer = (npcOwner == 1) ? ((CrimeFactionOf((::Character*)npc, &nf) && nf != 0) ? (IsPlayerFaction(nf) ? 1 : 0) : 1) : 0;
    const int inSomething = (npcOwner == 1) ? CrimeInSomethingPod((::Character*)npc) : -1;
    if (!cooptalk::TalkCagedRepickDecide(0, talkerPeer, onMain, (g_s6CondHook == 1 && fn != 0) ? 1 : 0, g_tcSubTid != 0 ? 1 : 0,
                                         npcOwner, npcPlayer, inSomething))
        return first;
    if (!cooptalk::TalkCagedRepickRoad(cursorAsk, g_tkOn ? 1 : 0, TcConvPassedOn(dlg, talker))) { ++g_tcSubNotForwarded; return first; }
    Ogre::Vector3 p;
    if (!SafeReadPosition((::Character*)npc, &p)) return first;
    ::Character* const standIn = TcOwnPlayerCharNear(p);
    if (standIn == 0) { ++g_tcSubNoStandIn; return first; }
    const unsigned int nu = FindSpawnedUid((::Character*)npc), tu = FindSpawnedUid((::Character*)talker);
    int budget = kTcWalkLines;
    const int squadReads = TcListSquadReadsPod(list, 0, &budget);
    if (squadReads != 0)
    {
        if (const int sw_qd = (++g_tcSubSquadSkip, QuietLogDecide(&s_rlTcSubSquadSkip, "[TALK] caged NPC uid", 0, 0)))
            RateLogOut(sw_qd, "[TALK] caged NPC uid=" + TkU(nu) + ": not picked again for talker uid=" + TkU(tu) + " - "
                     + (squadReads > 0 ? std::string("a line names the listener's squad mates (its test can add a character to the talker's side)")
                                       : std::string("the line lists are unreadable or too large"))
                     + " (#" + TkI(g_tcSubSquadSkip) + ")");
        return first;
    }
    ++g_tcSubTried;
    void* const line = TcChooseScopedPod(fn, dlg, list, standIn, talker, flag);
    if (line == 0) return first;
    const int reads = TcLineListenerReadsPod(line), top = TcInTopListPod(list, line);
    if (!cooptalk::TalkCagedLineKeep(reads, top))
    {
        if (const int sw_qd = (++g_tcSubLineRefused, QuietLogDecide(&s_rlTcSubLineRefused, "[TALK] caged NPC uid", 0, 0)))
            RateLogOut(sw_qd, "[TALK] caged NPC uid=" + TkU(nu) + ": line " + TkLineSid(line) + " found for talker uid=" + TkU(tu) + " - not used: "
                     + (top != 1 ? std::string("not one of the list's own lines") : std::string("it reads more of the listener than its faction"))
                     + " (refused #" + TkI(g_tcSubLineRefused) + ")");
        return first;
    }
    if (const int sw_qd = (++g_tcSubPicked, QuietLogDecide(&s_rlTcSubPicked, "[TALK] caged NPC uid", 0, 0)))
        RateLogOut(sw_qd, "[TALK] caged NPC uid=" + TkU(nu) + ": line " + TkLineSid(line) + " for talker uid=" + TkU(tu)
                 + " - its faction test answered as this game's player faction, its conditions asked about the talker (picked #"
                 + TkI(g_tcSubPicked) + ")");
    return line;
}

/* the speaker capture for one 0x679FC0 call on this thread, cleared on every exit */
struct TcCapScope
{
    explicit TcCapScope(void* dlg) { g_tcCapSpeaker = 0; g_tcCapHit = 0; g_tcCapDlg = dlg; g_tcCapTid = ::GetCurrentThreadId(); }
    ~TcCapScope() { g_tcCapTid = 0; g_tcCapDlg = 0; }
};

/* The speaker the engine's own 0x679FC0 picks for this Dialogue (its 0x7F4000 / 0x7F4B70 reads), with no line pick: 1 = it reached
   its _chooseDialog (*speaker, 0 = none), 0 = it answered before (the copy's parked line). MAIN THREAD. */
int TcEngineSpeaker(void* dlg, void** speaker)
{
    TcCapScope cap(dlg);
    orig_tcCanTalk(dlg);
    *speaker = g_tcCapSpeaker;
    return g_tcCapHit != 0 ? 1 : 0;
}

/* the uid of c when it is this game's own player-faction character with a uid (a talker whose click becomes a REQUEST), else 0 */
unsigned int TcOwnUid(void* c)
{
    if (c == 0) return 0;
    const unsigned int u = FindSpawnedUid(c);
    if (u == 0 || !net::IsUidMine(u)) return 0;
    ::Faction* const f = (::Faction*)SayReadPtr(c, kRootFaction);
    return (f != 0 && IsPlayerFaction(f)) ? u : 0;
}

/* the talker of a preload: the one the last hover's engine picked while it is still this game's, else the first own player-faction
   character with a uid; 0 none yet */
unsigned int TcPreloadTalker()
{
    if (g_tcLastTalker != 0 && TcOwnUid(FindSpawned(g_tcLastTalker)) == g_tcLastTalker) return g_tcLastTalker;
    Ogre::Vector3 p;
    const unsigned int u = TcOwnUid(TsOwnPlayer(&p));
    if (u != 0) g_tcLastTalker = u;
    return u;
}

void TcNoteQueued()
{
    const long long n = (long long)g_tcQueue.size() + (long long)g_tcPreload.size();
    if (n > g_tcQueuedMax) g_tcQueuedMax = n;
}

/* One ASK into the send queue: the hover's goes first and replaces an unsent hover ASK for another NPC; a preload goes last. A pair
   already queued is not queued twice. 0 = the preload queue is full (the caller keeps its trigger). */
int TcQueue(unsigned int nu, unsigned int tu, int preload)
{
    for (size_t i = 0; i < g_tcQueue.size(); ++i)
        if (g_tcQueue[i].npcUid == nu && g_tcQueue[i].talkerUid == tu)
        {
            if (!preload && g_tcQueue[i].preload)
            {
                g_tcQueue.erase(g_tcQueue.begin() + i);
                break;
            }
            return 1;
        }
    TcQueued q;
    q.npcUid = nu; q.talkerUid = tu; q.preload = preload;
    if (!preload)
    {
        for (size_t i = 0; i < g_tcQueue.size(); ++i)
            if (!g_tcQueue[i].preload) { g_tcQueue.erase(g_tcQueue.begin() + i); break; }
        g_tcQueue.insert(g_tcQueue.begin(), q);
    }
    else
    {
        if (g_tcQueue.size() >= (size_t)cooptalk::kTalkCursorQueueCap) return 0;
        g_tcQueue.push_back(q);
    }
    TcNoteQueued();
    return 1;
}

/* 1 = an ASK for this (NPC, talker) is queued as a hover ask or waiting for its ANSWER; a queued PRELOAD ask does not count, so a
   hover still queues its own ask, which TcQueue moves to the front in place of the preload */
int TcPending(unsigned int nu, unsigned int tu)
{
    for (size_t i = 0; i < g_tcQueue.size(); ++i) if (!g_tcQueue[i].preload && g_tcQueue[i].npcUid == nu && g_tcQueue[i].talkerUid == tu) return 1;
    for (size_t i = 0; i < g_tcWaiting.size(); ++i) if (g_tcWaiting[i].npcUid == nu && g_tcWaiting[i].talkerUid == tu) return 1;
    return 0;
}

/* An NPC another game drives, inside characterSelected or the order menu's build. MAIN THREAD. */
bool TcHover(void* dlg, void* npc)
{
    int hasList = 0, dead = 0, pf = 0;
    void* list = 0;
    if (!TcNeverPod(dlg, npc, &hasList, &list, &dead, &pf)) { ::InterlockedIncrement64(&g_tcLocalKept); return orig_tcCanTalk(dlg); }
    if (!cooptalk::TalkCursorCopyMayAsk(hasList, dead, pf)) { ++g_tcFilteredNever; return false; }   /* T-1077: the copy's list is not asked */
    void* talker = 0;
    const unsigned int tu = TcEngineSpeaker(dlg, &talker) ? TcOwnUid(talker) : TcPreloadTalker();
    if (tu == 0) { ::InterlockedIncrement64(&g_tcLocalKept); return orig_tcCanTalk(dlg); }   /* the click would run here: the engine's own answer */
    const unsigned int nu = FindSpawnedUid(npc);
    g_tcLastTalker = tu;
    const int fresh = (g_tcHoverFresh && npc == g_tcLastHover) ? 1 : 0;
    if (fresh) g_tcHoverFresh = 0;
    std::map<unsigned long long, TcEntry>::const_iterator it = g_tcCache.find(cooptalk::TalkCursorKey(nu, tu));
    const int have = (it != g_tcCache.end()) ? 1 : 0;
    if (cooptalk::TalkCursorShouldAsk(fresh, have, TcPending(nu, tu))) TcQueue(nu, tu, 0);
    const int h = cooptalk::TalkCursorHover(1, have, have ? it->second.answer : cooptalk::kTalkCursorNo);
    if (h == cooptalk::kTalkHoverNoAnswer) ++g_tcNoAnswerYet; else ++g_tcCacheUsed;
    const int use = cooptalk::TalkCursorUse(h, g_tcCsKind != coop::kTalkScopeHover ? 1 : 0);
    if (use == cooptalk::kTalkUseEngine) { ++g_tcClickEngine; return orig_tcCanTalk(dlg); }   /* a click with no answer yet: as before */
    return use == cooptalk::kTalkUseTrue;
}

/* Dialogue 0x679FC0 (ANY THREAD): passed through untouched except inside characterSelected or the order menu's build on this thread
   for another player's character (T-1468: "no talk", by the speaker test the click's start refuses by - TkPlayerSpeaker,
   detour_startPlayerConv) and for an NPC another game drives (TkS6Owner 0, not a player's character). */
bool detour_tcCanTalk(void* dlg)
{
    if (g_tcCsTid == 0 || g_tcCsTid != ::GetCurrentThreadId() || g_tcCapTid != 0) return orig_tcCanTalk(dlg);
    void* const npc = SayReadPtr(dlg, kDlgMe);
    if (npc != 0 && cooptalk::TalkCursorPlayerNoTalk(TkPlayerSpeaker(npc))) { ::InterlockedIncrement64(&g_tcPlayerNoTalk); return false; }   /* T-1468: as the click */
    if (npc == 0 || TkS6Owner(npc) != 0 || TkPeerTarget(npc)) return orig_tcCanTalk(dlg);
    if (!g_tcOn || SayOnMainThread() == 0) { ::InterlockedIncrement64(&g_tcLocalKept); return orig_tcCanTalk(dlg); }
    return TcHover(dlg, npc);
}

/* _chooseDialog 0x679630 (ANY THREAD): inside a capture on this thread for its Dialogue it hands back the speaker and picks nothing;
   every other call is the engine's, made once more by TcCagedRepick (T-980) when it found nothing for another player's character
   on a caged NPC this game drives. */
void* detour_tcChoose(void* dlg, void* list, void* speaker, char flag)
{
    if (g_tcCapTid != 0 && g_tcCapTid == ::GetCurrentThreadId() && dlg == g_tcCapDlg)
    {
        g_tcCapSpeaker = speaker;
        g_tcCapHit = 1;
        return 0;
    }
    void* const first = orig_tcChoose(dlg, list, speaker, flag);
    return TcCagedRepick(dlg, list, speaker, flag, first, 0);
}

void TcForgetAll()
{
    g_tcCache.clear(); g_tcWaiting.clear(); g_tcQueue.clear(); g_tcPreload.clear();
    g_tcLastHover = 0; g_tcHoverFresh = 0; g_tcLastTalker = 0; g_tcLastHoverFrame = -10;
}
}   /* anonymous namespace */

void TalkCursorInstall()
{
    if (kTcCanTalkRva == 0) g_tcCanHook = -2;
    else g_tcCanHook = (coop::AddHook((void*)(g_base + kTcCanTalkRva), (void*)&detour_tcCanTalk, (void**)&orig_tcCanTalk) == coop::SUCCESS) ? 1 : -1;
    if (kTcChooseRva == 0) g_tcChooseHook = -2;
    else g_tcChooseHook = (coop::AddHook((void*)(g_base + kTcChooseRva), (void*)&detour_tcChoose, (void**)&orig_tcChoose) == coop::SUCCESS) ? 1 : -1;
    g_tcOn = (g_p25On && g_tcCanHook == 1 && g_tcChooseHook == 1) ? 1 : 0;
    const std::string s = std::string("[TALK] talk cursor: 0x679FC0=") + TalkHookState(g_tcCanHook) + " _chooseDialog 0x679630="
        + TalkHookState(g_tcChooseHook) + " - the hover on another game's NPC shows that game's answer: "
        + (g_tcOn ? "ON" : "OFF (the copy's own answer stands)");
    if (g_tcOn) DebugLog(s); else ErrorLog(s);
}

/* T-1022: the speaker test the conversation start refuses by (TkPlayerSpeaker), for policy.cpp's menu filter. ANY THREAD. */
int TalkPlayerCharacter(void* who)
{
    return TkPlayerSpeaker(who);
}

void TalkCursorHoverEnter(void* who, int kind, unsigned long* prevTid, void** prevWho, int* prevKind)
{
    *prevTid = g_tcCsTid;
    *prevWho = g_tcCsWho;
    *prevKind = (int)g_tcCsKind;
    g_tcCsWho = who;
    g_tcCsKind = kind;
    g_tcCsTid = ::GetCurrentThreadId();
    if (kind != kTalkScopeMenu && SayOnMainThread() != 0)   /* a characterSelected call: is it a fresh hover? */
    {
        const long long f = MainLoopFrames();
        if (cooptalk::TalkCursorFreshHover(who == g_tcLastHover ? 1 : 0, g_tcLastHoverFrame, f)) g_tcHoverFresh = 1;
        g_tcLastHover = who;
        g_tcLastHoverFrame = f;
    }
}

void TalkCursorHoverLeave(unsigned long prevTid, void* prevWho, int prevKind)
{
    g_tcCsTid = prevTid;
    g_tcCsWho = prevWho;
    g_tcCsKind = prevKind;
}

void TalkCursorFaultReset()
{
    g_tcCsTid = 0; g_tcCsWho = 0; g_tcCsKind = 0;
    g_tcCapTid = 0; g_tcCapDlg = 0;
}

void TalkCursorCopyReady(unsigned int uid)
{
    if (uid == 0 || !g_tcOn || g_tcPreload.size() >= (size_t)cooptalk::kTalkCursorPreloadCap) return;
    for (size_t i = 0; i < g_tcPreload.size(); ++i) if (g_tcPreload[i] == uid) return;
    g_tcPreload.push_back(uid);
    TcNoteQueued();
}

void TalkCursorForgetNpc(unsigned int uid)
{
    if (uid == 0) return;
    g_tcCache.erase(g_tcCache.lower_bound(cooptalk::TalkCursorKey(uid, 0)), g_tcCache.upper_bound(cooptalk::TalkCursorKey(uid, 0xFFFFFFFFu)));
    for (size_t i = 0; i < g_tcWaiting.size();) { if (g_tcWaiting[i].npcUid == uid) g_tcWaiting.erase(g_tcWaiting.begin() + i); else ++i; }
    for (size_t i = 0; i < g_tcQueue.size();) { if (g_tcQueue[i].npcUid == uid) g_tcQueue.erase(g_tcQueue.begin() + i); else ++i; }
    for (size_t i = 0; i < g_tcPreload.size();) { if (g_tcPreload[i] == uid) g_tcPreload.erase(g_tcPreload.begin() + i); else ++i; }
}

void TalkCursorForgetPeer(unsigned int peer)
{
    const int all = (peer == kTalkAllPeers) ? 1 : 0;
    for (std::map<unsigned long long, TcEntry>::iterator it = g_tcCache.begin(); it != g_tcCache.end();)
    {
        if (all || cooplive::SamePlayer(it->second.peer, peer, coop::LinkPeerSlot())) g_tcCache.erase(it++);
        else ++it;
    }
    for (size_t i = 0; i < g_tcWaiting.size();)
    {
        if (all || cooplive::SamePlayer(g_tcWaiting[i].peer, peer, coop::LinkPeerSlot())) g_tcWaiting.erase(g_tcWaiting.begin() + i);
        else ++i;
    }
}

/* The asker, every K2 safe point: the world's teardown empties everything; the preloads become queued ASKs; the queue is sent - the
   hover's ASK at once, the preloads at the rate cap; what cannot be sent stays queued. MAIN THREAD. */
void TalkCursorDrain()
{
    if (coop::GameWorldPtr() == 0 || StoreTearingDown() != 0) { TcForgetAll(); return; }
    if (EngineWritesBlocked() || !g_tcOn) return;
    const unsigned long now = ::GetTickCount();
    for (size_t i = 0; i < g_tcWaiting.size();)
    {
        if ((unsigned long)(now - g_tcWaiting[i].tick) >= (unsigned long)cooptalk::kTalkReqWaitMs) g_tcWaiting.erase(g_tcWaiting.begin() + i);
        else ++i;
    }
    if (!g_tcPreload.empty())
    {
        const unsigned int tu = TcPreloadTalker();
        if (tu != 0)
        {
            std::vector<unsigned int> keep;
            for (size_t i = 0; i < g_tcPreload.size(); ++i)
            {
                const unsigned int uid = g_tcPreload[i];
                ::Character* const c = FindSpawned(uid);
                if (c == 0 || net::IsUidMine(uid) || TkPeerTarget(c)) continue;   /* gone, this game's own, or a player's character */
                void* const dlg = TkDialogueOf(c);
                int hasList = 0, dead = 0, pf = 0;
                void* list = 0;
                if (dlg == 0 || !TcNeverPod(dlg, c, &hasList, &list, &dead, &pf) || !cooptalk::TalkCursorMayTalk(hasList, dead, pf)) continue;
                if (!TcQueue(uid, tu, 1)) keep.push_back(uid);
            }
            g_tcPreload.swap(keep);
        }
    }
    for (size_t i = 0; i < g_tcQueue.size();)
    {
        const TcQueued q = g_tcQueue[i];
        if (FindSpawned(q.npcUid) == 0) { g_tcQueue.erase(g_tcQueue.begin() + i); continue; }   /* the copy is gone */
        unsigned int peer = 0;
        if (!net::UidOwnerPeer(q.npcUid, &peer) || coop::StorePeerHere(peer) == 0) { ++i; continue; }   /* its game is not reachable now: kept */
        if (q.preload && !cooptalk::TalkCursorPreloadMay(&g_tcWinStart, &g_tcWinSent, now)) break;
        cooptalk::TalkMsg m;
        m.kind = cooptalk::kTalkCursorAsk; m.convId = 0; m.npcUid = q.npcUid; m.targetUid = q.talkerUid;
        {
            int pv = -1;
            ::Character* const me = FindSpawned(q.talkerUid);
            m.purse = (me != 0 && TkPurseMoneyPod(me, &pv)) ? pv : -1;
        }
        TkTalkerFill(&m, FindSpawned(q.npcUid));   /* T-898: the talker block */
        m.reqId = ++g_tcNextAsk;
        if (m.reqId == 0) m.reqId = ++g_tcNextAsk;
        if (!net::SendTalk(m)) { ++g_tcSendSkipped; ++i; continue; }   /* not sent: it stays queued for the next pass; the others are tried */
        if (g_tcWaiting.size() >= (size_t)cooptalk::kTalkCursorWaitCap) g_tcWaiting.erase(g_tcWaiting.begin());
        TcAsk a;
        a.askId = m.reqId; a.npcUid = q.npcUid; a.talkerUid = q.talkerUid; a.peer = peer; a.tick = now; a.preload = q.preload;
        g_tcWaiting.push_back(a);
        ++g_tcAsked;
        if (q.preload) ++g_tcPreloadAsked;
        TcLog(kTcLogAsk, "[TALK] cursor ask npc uid=" + TkU(q.npcUid) + " talker uid=" + TkU(q.talkerUid) + " why=" + (q.preload ? "preload" : "hover"));
        g_tcQueue.erase(g_tcQueue.begin() + i);
    }
}

/* The NPC's game: an ASK answered as a REQUEST's start would decide it. MAIN THREAD (the K2 drain), the world not blocked. */
void TalkCursorApplyAsk(const cooptalk::TalkMsg& m, unsigned int peer)
{
    ::Character* const npc = FindSpawned(m.npcUid);
    ::Character* const cp = FindSpawned(m.targetUid);
    void* const dlg = (npc != 0) ? TkDialogueOf(npc) : 0;
    const int npcOurs = (npc != 0 && dlg != 0 && net::IsUidMine(m.npcUid) && !TkPeerTarget(npc)) ? 1 : 0;
    const int copyOk = (cp != 0 && net::UidOwnedByPeer(m.targetUid, peer) && TkPeerTarget(cp)) ? 1 : 0;
    int answer = cooptalk::kTalkCursorUnknown;
    void* line = 0;
    if (npcOurs && copyOk && g_p25On && kTcChooseRva != 0 && g_base != 0)
    {
        int hasList = 0, dead = 0, pf = 0;
        void* list = 0;
        const int parked = (SayReadPtr(dlg, kTcDlgParked) != 0) ? 1 : 0;
        if (TcNeverPod(dlg, npc, &hasList, &list, &dead, &pf))
        {
            int called = 1;
            if (!parked && cooptalk::TalkCursorMayTalk(hasList, dead, pf))
            {
                if (m.purse >= 0) TkPurseNote(m.targetUid, m.purse, peer);   /* the money condition is answered by the talker's purse */
                const int tkRule = cooptalk::TalkTalkerNoteRule(cooptalk::kTalkCursorAsk, TkTalkerInConv(m.targetUid), 0);   /* T-898 review LOW-2 */
                TkTalkerKept tkKept;
                TkTalkerSave(m.targetUid, &tkKept);   /* used only to put it back */
                TkTalkerNote(m.targetUid, m.talker, TkFacOfPod(npc), 1);   /* T-898: the row conditions by the talker block */
                called = TcChoosePod(dlg, list, cp, &line);
                if (called && line == 0) line = TcCagedRepick(dlg, list, cp, 0, 0, 1);   /* T-980: a caged prisoner's line for this talker */
                TkPurseTalkEnded(m.targetUid);   /* kept only while a conversation with that character is open here */
                if (tkRule == cooptalk::kTalkerNotePutBack) TkTalkerPutBack(m.targetUid, tkKept);   /* the open conversation's block, as it was */
            }
            if (called) answer = cooptalk::TalkCursorNpcAnswer(parked, hasList, dead, pf, line != 0 ? 1 : 0);
        }
    }
    cooptalk::TalkMsg a;
    a.kind = cooptalk::kTalkCursorAnswer; a.convId = 0; a.npcUid = m.npcUid; a.targetUid = m.targetUid; a.reqId = m.reqId; a.result = answer;
    const int sent = net::SendTalk(a) ? 1 : 0;
    TcLog(kTcLogAsked, "[TALK] cursor asked npc uid=" + TkU(m.npcUid) + " by talker uid=" + TkU(m.targetUid) + " -> "
          + cooptalk::TalkCursorAnswerName(answer) + " (line " + (line != 0 ? TkLineSid(line) : std::string("none")) + ")"
          + (sent ? "" : " - the ANSWER could not be sent (link down)"));
}

/* The asker: the NPC's game's answer replaces the cache's entry. MAIN THREAD. */
void TalkCursorApplyAnswer(const cooptalk::TalkMsg& m, unsigned int peer)
{
    size_t w = 0;
    while (w < g_tcWaiting.size() && !(g_tcWaiting[w].askId == m.reqId && cooplive::SamePlayer(g_tcWaiting[w].peer, peer, coop::LinkPeerSlot()))) ++w;
    if (w == g_tcWaiting.size() || g_tcWaiting[w].npcUid != m.npcUid || g_tcWaiting[w].talkerUid != m.targetUid)
    {
        TcLog(kTcLogOther, "[TALK] cursor ANSWER ask=" + TkU(m.reqId) + " npc uid=" + TkU(m.npcUid) + " from peer " + TkU(peer) + " names no ask waiting here - ignored");
        return;
    }
    const TcAsk a = g_tcWaiting[w];
    g_tcWaiting.erase(g_tcWaiting.begin() + w);
    const unsigned long now = ::GetTickCount();
    const unsigned long long key = cooptalk::TalkCursorKey(m.npcUid, m.targetUid);
    if (g_tcCache.find(key) == g_tcCache.end() && g_tcCache.size() >= (size_t)cooptalk::kTalkCursorCacheCap)
    {
        std::map<unsigned long long, TcEntry>::iterator old = g_tcCache.begin();
        for (std::map<unsigned long long, TcEntry>::iterator it = g_tcCache.begin(); it != g_tcCache.end(); ++it)
            if ((long)(it->second.tick - old->second.tick) < 0) old = it;
        g_tcCache.erase(old);
    }
    TcEntry e;
    e.answer = m.result; e.tick = now; e.peer = a.peer;
    g_tcCache[key] = e;
    ++g_tcAnswered;
    if (m.result == cooptalk::kTalkCursorTalk || m.result == cooptalk::kTalkCursorParked) ++g_tcYes;
    else if (m.result == cooptalk::kTalkCursorNo) ++g_tcNo;
    else ++g_tcUnknown;
    TcLog(kTcLogAnswer, "[TALK] cursor answer npc uid=" + TkU(m.npcUid) + " talker uid=" + TkU(m.targetUid) + " -> "
          + cooptalk::TalkCursorAnswerName(m.result) + " (asked " + TkU((unsigned int)(now - a.tick)) + " ms ago)");
}

/* TEST-ONLY: the name form of `talkcursor show|hover` - `name <Name>` picks the loaded character on this game whose name keys as
   <Name> (coopsay::TalkPersonKey: any case, '_' and a space alike; the name runs to the end of the line), nearest at any distance
   to this game's first own player character (LeverNearestNamed, kLeverPickAny), because a town NPC's uid is not known before a
   run. 0 = not the name form (arg is a uid); 1 = *nu is the picked uid, logged as `[TALK] talkcursor <verb> npc uid=<n> name
   '<Name>' -> '<display name>' dist=<d>`; -1 = refused, *err is the status line. MAIN THREAD. */
static int TcNamePick(const char* verb, const std::string& arg, unsigned int* nu, std::string* err)
{
    size_t i = 0;
    while (i < arg.size() && (arg[i] == ' ' || arg[i] == '\t')) ++i;
    if (arg.compare(i, 4, "name") != 0 || (i + 4 < arg.size() && arg[i + 4] != ' ' && arg[i + 4] != '\t')) return 0;
    const std::string nameKey = coopsay::TalkPersonKey(arg.substr(i + 4));
    if (nameKey.empty()) { *err = std::string("error talkcursor usage: talkcursor ") + verb + " name <Name>"; return -1; }
    float nd = -1.0f;
    std::string nn, why;
    *nu = 0;
    if (LeverNearestNamed(nameKey, kLeverPickAny, 0, 1.0e30f, nu, &nd, &nn, &why) == 0)
    {
        DebugLog(std::string("[TALK] talkcursor ") + verb + " name '" + nameKey + "' refused: " + why);
        *err = std::string("error talkcursor ") + verb + " name: " + why;
        return -1;
    }
    if (*nu == 0)
    {
        DebugLog(std::string("[TALK] talkcursor ") + verb + " name '" + nameKey + "' refused: the nearest such character ('" + nn
                 + "') has no uid on this game");
        *err = std::string("error talkcursor ") + verb + " name: the character has no uid";
        return -1;
    }
    char d[32];
    std::sprintf(d, "%d", (int)nd);
    DebugLog(std::string("[TALK] talkcursor ") + verb + " npc uid=" + TkU(*nu) + " name '" + nameKey + "' -> '" + nn + "' dist=" + d
             + " (nearest to this game's first own player character)");
    return 1;
}

/* TEST-ONLY, READ-ONLY lever `talkcursor show <npcUid>` (or `show name <Name>`, TcNamePick): the cache entry for that NPC with the
   talker a hover would use, and what the hover would answer now (the filter read and the cache; no engine call, nothing sent).
   MAIN THREAD. */
std::string TalkCursorShow(const std::string& arg)
{
    unsigned int nu = 0;
    char extra = 0;
    std::string nameErr;
    const int byName = TcNamePick("show", arg, &nu, &nameErr);
    if (byName < 0) return nameErr;
    if (byName == 0 && (std::sscanf(arg.c_str(), "%u %c", &nu, &extra) != 1 || nu == 0))
        return "error talkcursor usage: talkcursor show <npcUid> | talkcursor show name <Name>";
    if (EngineWritesBlocked()) return "error talkcursor: no world loaded";
    ::Character* const npc = FindSpawned(nu);
    if (npc == 0) return "error talkcursor: no character uid=" + TkU(nu) + " here";
    const int own = TkS6Owner(npc);
    const int player = TkPeerTarget(npc);
    void* const dlg = TkDialogueOf(npc);
    int hasList = 0, dead = 0, pf = 0;
    void* list = 0;
    const int read = (dlg != 0 && TcNeverPod(dlg, npc, &hasList, &list, &dead, &pf)) ? 1 : 0;
    const int may = read ? ((own == 0 && !player) ? cooptalk::TalkCursorCopyMayAsk(hasList, dead, pf) : cooptalk::TalkCursorMayTalk(hasList, dead, pf)) : 0;   /* T-1077: as TcHover */
    const unsigned int tu = TcPreloadTalker();
    std::map<unsigned long long, TcEntry>::const_iterator it = g_tcCache.find(cooptalk::TalkCursorKey(nu, tu));
    const int have = (it != g_tcCache.end()) ? 1 : 0;
    int waiting = 0, queued = 0;
    for (size_t i = 0; i < g_tcWaiting.size(); ++i) if (g_tcWaiting[i].npcUid == nu) ++waiting;
    for (size_t i = 0; i < g_tcQueue.size(); ++i) if (g_tcQueue[i].npcUid == nu) ++queued;
    std::string hover;
    if (TkPlayerSpeaker(npc)) hover = "false (another player's character: no talk, as the click)";
    else if (own != 0 || player) hover = "the engine's own (not another game's NPC)";
    else if (!g_tcOn) hover = "the engine's own (the talk cursor is off)";
    else if (!read) hover = "the engine's own (unreadable)";
    else if (tu == 0) hover = "the engine's own (no talker of this game's player)";
    else
    {
        const int h = cooptalk::TalkCursorHover(may, have, have ? it->second.answer : cooptalk::kTalkCursorNo);
        hover = std::string(cooptalk::TalkCursorHoverTrue(h) ? "true " : "false ") + cooptalk::TalkCursorHoverName(h);
    }
    char f[160];
    std::sprintf(f, "list=%d dead=%d playerFaction=%d", hasList, dead, pf);
    const std::string out = "ok talkcursor npc uid=" + TkU(nu) + " '" + TkNameStr(npc) + "' driven=" + (own == 1 ? "here" : (own == 0 ? "other" : "noUid"))
        + " playerCharacter=" + TkI(player) + " on=" + TkI(g_tcOn) + " filter=" + (read ? (may ? std::string("may ") : std::string("never ")) + f : std::string("unreadable"))
        + " talker uid=" + TkU(tu) + " cache=" + (have ? std::string(cooptalk::TalkCursorAnswerName(it->second.answer)) + " age="
        + TkU((unsigned int)(::GetTickCount() - it->second.tick)) + "ms" : std::string("none"))
        + " waiting=" + TkI(waiting) + " queued=" + TkI(queued) + " hover=" + hover;
    DebugLog("[TALK] cursor show: " + out);
    return out;
}

/* TEST-ONLY lever `talkcursor hover <npcUid>`: the engine's own characterSelected runs once as a HOVER on that character, as
   policy.cpp's OrdHoverPod makes it - through its hook, so the characterSelected scope and the 0x679FC0 detour run as for a mouse
   hover. The click byte is held at 0 for the call and put back; refused while the player interface is picking a target (there
   characterSelected hands the character to its target-picking call, which gives an order whatever the click byte says), or when the
   uid is not a loaded character. The PlayerInterface is the engine's own global (the one 0x679FC0 reads). Then the `talkcursor show`
   line for that NPC. MAIN THREAD (the command channel tick). */
namespace {
unsigned long long kTcCharSelectedRva = 0; static coop::AddrReg kTcCharSelectedRva_reg("PlayerInterface_characterSelected", &kTcCharSelectedRva);   /* Steam_1.0.65 0x7FA870 - policy.cpp binds the same row and hooks it */
const size_t kTcPiTargetMode = 0x2F1;   /* PlayerInterface: set while picking a target (policy.cpp kPiTargetMode) */
const size_t kTcPiClickByte = 0x2F3;    /* PlayerInterface: the click byte - 0 = characterSelected only picks the cursor (policy.cpp kPiClickByte) */
typedef void (*TcCharSelectedFn)(void* pi, void* who);
/* 1 made, 0 faulted, 2 not made (picking a target); the click byte is put back either way. No C++ object. */
int TcHoverPod(void* pi, void* ch)
{
    unsigned char* const clickByte = (unsigned char*)pi + kTcPiClickByte;
    unsigned char was = 0;
    __try
    {
        if (*((unsigned char*)pi + kTcPiTargetMode) != 0) return 2;
        was = *clickByte;
        *clickByte = 0;
        ((TcCharSelectedFn)(g_base + (uintptr_t)kTcCharSelectedRva))(pi, ch);
        *clickByte = was;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        __try { *clickByte = was; } __except (EXCEPTION_EXECUTE_HANDLER) {}
        TalkCursorFaultReset();   /* the characterSelected scope's destructor did not run */
        return 0;
    }
}
void* TcPlayerIfacePod()
{
    if (g_base == 0 || kP25PlayerIfaceRva == 0) return 0;
    __try { return *(void* const*)(g_base + (uintptr_t)kP25PlayerIfaceRva); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
}   /* anonymous namespace */

std::string TalkCursorHover(const std::string& arg)
{
    unsigned int nu = 0;
    char extra = 0;
    std::string nameErr;
    const int byName = TcNamePick("hover", arg, &nu, &nameErr);
    if (byName < 0) return nameErr;
    if (byName == 0 && (std::sscanf(arg.c_str(), "%u %c", &nu, &extra) != 1 || nu == 0))
        return "error talkcursor usage: talkcursor hover <npcUid> | talkcursor hover name <Name>";
    std::string why;
    int made = 0;
    if (EngineWritesBlocked()) why = "no world loaded";
    else if (kTcCharSelectedRva == 0 || g_base == 0) why = "characterSelected has no address row";
    else
    {
        ::Character* const ch = FindSpawned(nu);
        void* const pi = TcPlayerIfacePod();
        if (ch == 0 || !TkLiveChar(ch)) why = "uid " + TkU(nu) + " is not a loaded character";
        else if (pi == 0) why = "no player interface";
        else
        {
            const int h = TcHoverPod(pi, ch);
            if (h == 1) made = 1;
            else why = (h == 2) ? "the player interface is picking a target" : "characterSelected faulted";
        }
    }
    DebugLog("[TALK] talkcursor hover npc uid=" + TkU(nu) + " -> " + (made ? std::string("made") : "refused (" + why + ")"));
    const std::string show = TalkCursorShow(TkU(nu));
    return made ? "ok talkcursor hover made; " + show : "error talkcursor hover refused (" + why + "); " + show;
}

std::string TalkCursorCountsString()
{
    char b[640];
    std::sprintf(b, " talkCursor[asked,preloadAsked,answered,yes,no,unknown,cacheUsed,noAnswerYet,filteredNever,localKept,queuedMax]="
                 "%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld talkCursorHooks=canTalk:%s,choose:%s,on:%d",
                 g_tcAsked, g_tcPreloadAsked, g_tcAnswered, g_tcYes, g_tcNo, g_tcUnknown, g_tcCacheUsed, g_tcNoAnswerYet,
                 g_tcFilteredNever, (long long)g_tcLocalKept, g_tcQueuedMax, TalkHookState(g_tcCanHook), TalkHookState(g_tcChooseHook), g_tcOn);
    char c[160];
    std::sprintf(c, " talkCursor2[clickEngine,sendSkipped,playerNoTalk]=%lld,%lld,%lld", g_tcClickEngine, g_tcSendSkipped,
                 (long long)g_tcPlayerNoTalk);   /* T-1468 */
    char d[200];   /* T-980 */
    std::sprintf(d, " cagedRepick[tried,picked,noStandIn,lineRefused,condSwapped,notForwarded,squadSkip]=%lld,%lld,%lld,%lld,%lld,%lld,%lld",
                 g_tcSubTried, g_tcSubPicked, g_tcSubNoStandIn, g_tcSubLineRefused, (long long)g_tcSubCondSwapped, g_tcSubNotForwarded,
                 g_tcSubSquadSkip);
    return std::string(b) + c + d;
}

std::string TalkCountsString()
{
    char b[640];
    std::sprintf(b, "talk[started,withCopy,withMine,windowWouldOpen,withNpc,noTarget,bySpeakerCopy,playerStarted,direct,"
                 "calls,notStarted,noLine,offThread,leverStarted]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld",
                 g_talkStarted, g_talkWithCopy, g_talkWithMine, g_talkWindow, g_talkWithNpc, g_talkNoTarget, g_talkBySpeakerCopy,
                 g_talkPlayerStarts, g_talkDirect, g_talkCalls, g_talkNotStarted, g_talkNoLine, (long long)g_talkOffThread,
                 g_talkLeverStarts);
    char h[200];
    std::sprintf(h, " talkHooks=conv:%s,player:%s talktest[armed,ran,skipped,faulted]=%lld,%lld,%lld,%lld",
                 TalkHookState(g_startConvHook), TalkHookState(g_startPlayerConvHook),
                 g_talkTestArmed, g_talkTestRan, g_talkTestSkipped, g_talkTestFaulted);
    return std::string(b) + " talkByEvent=[" + TalkByEventString(g_talkByEvent) + "] sendEventWouldBlockByEvent=["
           + TalkByEventString(g_copyEvByEvent) + "]" + h + TalkOffCountsString() + TkCountsString() + TalkSightCounts()   /* P26 stage 0 fold 1; P26 stages 1-3; P26 stage 6 talksight */
           + " " + InteriorKeepToken()   /* P25 interior keep (replicate.cpp) */
           + CopyOwnCountsString()   /* T-719 */
           + CopyLineCountsString() + TalkPartCountsString()
           + TalkCursorCountsString()   /* T-737 */
           + PortraitCountsString()   /* T-804 */
           + OffMainActsCountsString()
           + WinGuardCountsString()   /* T-831 */
           + TalkOneWinCountsString();   /* T-978 B2 / B1 */
}

/* T-726: a [TALK] REPORT line every 60 s in this game's own log while a world runs (not while loading or tearing down), so a bug
   report carries the talk counters (talk[...], the P25 counters and whys, the arrival counters tpEv[...], copyOwnEnd[...]) without
   the harness's report verb. MAIN THREAD (StoreTick, 1 Hz). T-879: the release build writes it at most once per 10 minutes
   (SW_INTERVALN, kReleaseReportGapMs); the newest one held back is written at the game's exit and before a bug report. */
static ChangedLogSlot s_talkReportChanged;
void TalkReportTick()
{
    static DWORD last = 0;
    if (EngineWritesBlocked()) return;
    const DWORD now = ::GetTickCount();
    if (last != 0 && now - last < 60000) return;
    last = (now == 0) ? 1 : now;
    net::TrafficReportTick();   /* the [NET] TRAFFIC REPORT lines, on the same 60 s beat */
    const std::string line = "[TALK] REPORT " + TalkCountsString() + TalkOrderCountsString();
    if (SW_INTERVALN(s_talkReportChanged, kReleaseReportGapMs, line)) DebugLog(line);
}

std::string SayCountsString()
{
    char b[512];
    std::sprintf(b, "%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld sayHook=%s sendEventHook=%s",
                 (long long)g_saySent, (long long)g_sayTooLong, (long long)g_sayPassOffThread,
                 (long long)g_sayPassNoUid, (long long)g_sayPassReplay,
                 (long long)g_sayLocalPuppetDropped, (long long)g_sayApplied, (long long)g_sayUnknownUid,
                 (long long)g_sayNoDialogue, (long long)g_sayMalformed,
                 (long long)g_saySendEventBlocked, (long long)g_sayDropClearedLine,
                 (long long)g_sayReplaySent, (long long)g_sayReplayDropped, (long long)g_sayDroppedBlocked,
                 g_sayHook == 1 ? "installed" : (g_sayHook == -1 ? "FAILED" : "notInstalled"),
                 g_sendEventHook == 1 ? "installed" : (g_sendEventHook == -1 ? "FAILED" : "notInstalled"));
    return std::string(b);
}

}   /* namespace coop */

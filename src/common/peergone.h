/* M8 (T-197 piece 8) - PER-PLAYER LEAVE. Pure: the world server (src/coop-store/store_main.cpp), the plugin
 * (src/coop-plugin/net/session.cpp) and the offline suite (src/coop-test) compile this same header.
 *
 * THE WIRE: PLAYER_GONE (57), world server -> every remaining admitted game, {u16 slot, u32 plan number, u16 n, n x {u32 uid, u16
 * taker slot}, u8 flags} - the leaver's taker plan the world server held (leaseplan.h; plan number 0 and n 0 when it held none, world-server
 * protocol 212) after the PERMANENT slot of the player whose
 * connection the world server closed (store_main.cpp PeerGone - a clean unlink, an ENet timeout, an eviction) and did not see admitted
 * again within the hold (PlayerGoneHoldDecide below: kGraceSec, 10 s - a world-server link blip is not a leave, T240). World-server
 * protocol 62 (61 is effort/m11a's). A 60 world server never sends it and a 60 game would log it as unknown: the pair SHIPS TOGETHER.
 * The flags byte (world-server protocol 225, T-1460): kPgFlagMissed marks a row of the admission's snapshot of the players gone now
 * (store_main.cpp GoneSnapshotSend; GoneNowDecide below), not a live leave.
 *
 * THE RULE (owner decisions 53, 54): a player is an id and its SLOT is what leaves. A game removes exactly the rows of its owner
 * table (net/session.cpp g_owner: uid -> owner key) whose key is that player's key, cooplive::RelayPeerId(slot), and that this game
 * did not author - never "everything not mine", which with three games removed the third game's characters too.
 *
 * TWO ROADS, ONE REMOVAL. The session link's own peer-gone (the link to the one other game) CAPTURES, at its DOWN edge, the rows of
 * that link's peer: keyed by its slot (once PEER_SLOT said it) or still by a raw transport id (only the session link writes raw
 * keys; a relayed row is always keyed by a slot). Either road removes a row only while it still carries the key it was selected or
 * captured with (PeerGoneStillTheirs) and erases it when it does, so the road that runs second finds nothing of the same uid:
 * nothing is removed twice and nothing selected is left behind.
 */
#ifndef COOP_COMMON_PEERGONE_H
#define COOP_COMMON_PEERGONE_H

#include <map>
#include <set>
#include <vector>
#include <cstring>
#include "liveenvelope.h"
#include "areadrop.h"   /* M9f1 (M9 review LOW): kAreaSeats / kAreaMaskWords, not 256 / 8 */
#include "gamelink.h"   /* T-1586 gap 1 fold: the world-server link's timeout minimum (the lease's silent-drop base) */
#include "leaseplan.h"   /* T-1586: the taker plan PLAYER_GONE carries */

namespace cooppg {

const unsigned int kMsgPlayerGone = 57;   /* world-server message number (protocol 62) */
const size_t kPlayerGoneBytes = 9;       /* {u16 slot, u32 plan number, u16 n} - then n x {u32 uid, u16 taker slot} (leaseplan.h) - then u8 flags (protocol 225) */
const unsigned int kPgFlagMissed = 1;    /* flags bit: a row of the admission's snapshot - that player is gone now (no taker plan; the game takes no one over) */

typedef std::map<unsigned int, unsigned int> OwnerMap;   /* uid -> owner key (net/session.cpp g_owner) */
typedef std::set<unsigned int> UidSet;                   /* the uids this game authored (g_localOwned) */

/* PLAYER_GONE with the taker plan the world server held for that player (planNo 0 with an empty plan: it held none) and flags (0 on
   a live send, kPgFlagMissed on an admission's snapshot row); false (nothing appended) = a slot a u16 cannot hold, flags past a u8,
   or a plan leaseplan.h PlanListPut refuses */
inline bool PlayerGoneEncodePlan(std::vector<char>* b, unsigned int slot, unsigned int planNo, const lplan::Plan& plan, unsigned int flags = 0)
{
    if (b == 0 || slot > cooplive::kLiveSlotMax || flags > 0xFFu) return false;
    std::vector<char> t(6);
    const unsigned short s = (unsigned short)slot;
    std::memcpy(&t[0], &s, 2);
    std::memcpy(&t[2], &planNo, 4);
    if (!lplan::PlanListPut(&t, plan)) return false;
    t.push_back((char)(unsigned char)flags);
    b->insert(b->end(), t.begin(), t.end());
    return true;
}
/* PLAYER_GONE with no plan held */
inline bool PlayerGoneEncode(std::vector<char>* b, unsigned int slot)
{
    return PlayerGoneEncodePlan(b, slot, 0, lplan::Plan());
}
/* planNo / plan / flags may be 0 (the slot alone read); the whole message is checked either way - the plan list ends one byte before
   the message's end, which is the flags byte */
inline bool PlayerGoneDecodePlan(const char* p, size_t n, unsigned int* slot, unsigned int* planNo, lplan::Plan* plan, unsigned int* flags = 0)
{
    if (plan != 0) plan->clear();
    if (p == 0 || slot == 0 || n < kPlayerGoneBytes) return false;
    unsigned short s = 0;
    unsigned int no = 0;
    std::memcpy(&s, p, 2);
    std::memcpy(&no, p + 2, 4);
    if (!lplan::PlanListGet(p, n - 1, 6, plan)) return false;
    *slot = s;
    if (planNo != 0) *planNo = no;
    if (flags != 0) *flags = (unsigned int)(unsigned char)p[n - 1];
    return true;
}
inline bool PlayerGoneDecode(const char* p, size_t n, unsigned int* slot)
{
    return PlayerGoneDecodePlan(p, n, slot, 0, 0);
}

/* T-1460 - THE ADMISSION'S SNAPSHOT OF THE PLAYERS GONE NOW (world-server protocol 225). PLAYER_GONE goes once, to the games connected
   and admitted at that moment (store_main.cpp PlayerGoneTell); a game whose link was down then, or silently dead, never applied it. So
   at every admission, right after the roster, the world server sends that game one PLAYER_GONE marked kPgFlagMissed (no taker plan)
   for every slot gone now (GoneNowDecide): a slot its slot list knows (g_slotsUsed, the numbers of g_slotById, saved in slots.txt),
   not admitted (a g_peerId row, as the roster reads it), with no held leave (a slot inside its grace hold is the live send's) and not
   'not back' after a world-server restart (T-1269's g_swNotBack: still inside the restart's own grace). Nothing is numbered or
   booked: a lost row is sent again at the next admission. The game keeps the slots it applied a leave for and has not seen back on a
   roster since (GoneSet): a snapshot row for one of them is skipped (GoneMissedDecide), any other runs the leave with no one taken
   over here; the set is forgotten when the game leaves its world server, dials another, or is welcomed into another world. A row
   arriving puts its slot in a pending set that any later roster naming the slot strikes out: a row whose slot is no longer pending
   when the drain reaches it (the player came back meanwhile) is skipped. A row whose link dropped before the drain is discarded
   (GoneSnapRowMovedLinkKeeps): the next admission sends it again. */
inline int GoneNowDecide(int known, int admitted, int held, int notBack, int admittingGame)
{
    return (known != 0 && admitted == 0 && held == 0 && notBack == 0 && admittingGame == 0) ? 1 : 0;
}
typedef std::set<unsigned int> GoneSet;   /* the game's side: player slots a leave was applied for, not seen back on a roster since */
enum { kGsRun = 0, kGsSkipInSet = 1, kGsSkipBack = 2 };
/* a snapshot row (kPgFlagMissed) for slot at the drain: kGsSkipBack when its slot is no longer pending (a roster named it after the row
   arrived) or this link's roster lists it now (rosterListed 1) - the player is back, and its row would drop its live characters;
   kGsSkipInSet when its leave was applied here and it has not been seen back since; kGsRun otherwise */
inline int GoneMissedDecide(const GoneSet& s, unsigned int slot, int pending, int rosterListed)
{
    if (pending == 0 || rosterListed == 1) return kGsSkipBack;
    return s.count(slot) != 0 ? kGsSkipInSet : kGsRun;
}
/* a leave applied here (live or snapshot): the slot joins the set unless this link's roster lists it now (a player back with a new
   game life whose old life's leave ReturnedNewLifeSend sent after the roster that lists it) - 1 = added */
inline int GoneSetApplied(GoneSet* s, unsigned int slot, int rosterListed)
{
    if (s == 0 || rosterListed == 1) return 0;
    return s->insert(slot).second ? 1 : 0;
}
/* a roster lists the slot: seen back - 1 = it left the applied set (session.cpp PlayerGoneSlotBack erases the pending row's mark beside it) */
inline int GoneSetBack(GoneSet* s, unsigned int slot) { return (s != 0 && s->erase(slot) != 0) ? 1 : 0; }
/* A WORLD-SERVER RESTART'S GRACE ENDING (store_main.cpp SquadNoteSlotGone, the start's SLOT GONE): a player seeded 'not back' who did
   not come back has no PLAYER_GONE hold (a restart starts with none), so his leave is sent live here, once - wasNotBack: that SLOT GONE
   took him out of g_swNotBack (it does so once); admitted: a game of his is admitted now; held: a PLAYER_GONE hold of his waits (its
   expiry sends it); newLife: that admitted game is a new game life (ReturnedNewLifeSend, after the roster) and no hold's leave went for
   it there - its old life's people are nobody's, so the leave goes although he is admitted. 1 = send. */
inline int RestartGraceGoneSend(int wasNotBack, int admitted, int held, int newLife)
{
    return (wasNotBack != 0 && held == 0 && (admitted == 0 || newLife != 0)) ? 1 : 0;
}
/* the game's pending snapshot rows: slot -> the notebook link generation the row arrived on. A row discarded at the drain (its link
   moved) clears its slot's pending mark only when that mark is its own link's: a newer link's row for the same slot keeps its mark.
   1 = cleared. */
typedef std::map<unsigned int, long> GonePending;
inline int GonePendingDiscard(GonePending* p, unsigned int slot, long rowLinkGen)
{
    if (p == 0) return 0;
    GonePending::iterator it = p->find(slot);
    if (it == p->end() || it->second != rowLinkGen) return 0;
    p->erase(it);
    return 1;
}
/* a PLAYER_GONE whose notebook link moved before the drain: a live one is applied anyway (it names one player's rows, not the link's),
   a snapshot row is discarded - 1 = applied */
inline int GoneSnapRowMovedLinkKeeps(unsigned int flags) { return (flags & kPgFlagMissed) != 0 ? 0 : 1; }

/* PLAYER_GONE {slot}: the rows that player owns here - its key, not authored here. Appended in uid order. */
inline void PeerGoneSelect(const OwnerMap& owners, const UidSet& local, unsigned int slot, std::vector<unsigned int>* out)
{
    if (out == 0 || slot > cooplive::kLiveSlotMax) return;
    const unsigned int key = cooplive::RelayPeerId(slot);
    for (OwnerMap::const_iterator it = owners.begin(); it != owners.end(); ++it)
        if (it->second == key && local.find(it->first) == local.end()) out->push_back(it->first);
}

/* THE RULE BEFORE M8 (net/session.cpp OnPeerGone until M8): every row this game did not author. Kept only so the offline suite can
   show what it did with three games - it is not called by the plugin. */
inline void PeerGoneSelectNotMine(const OwnerMap& owners, const UidSet& local, std::vector<unsigned int>* out)
{
    if (out == 0) return;
    for (OwnerMap::const_iterator it = owners.begin(); it != owners.end(); ++it)
        if (local.find(it->first) == local.end()) out->push_back(it->first);
}

/* THE SESSION LINK'S DOWN EDGE: add to `pending` (uid -> key as it is NOW) every row not authored here that is keyed to the link
   peer - its slot's key when the slot is known (linkSlot >= 0), or a raw transport id. Returns how many rows it added. */
inline int PeerGoneSessionCapture(const OwnerMap& owners, const UidSet& local, int linkSlot, OwnerMap* pending)
{
    if (pending == 0) return 0;
    const bool slotKnown = linkSlot >= 0 && (unsigned int)linkSlot <= cooplive::kLiveSlotMax;
    const unsigned int key = slotKnown ? cooplive::RelayPeerId((unsigned int)linkSlot) : 0u;
    int n = 0;
    for (OwnerMap::const_iterator it = owners.begin(); it != owners.end(); ++it)
    {
        if (local.find(it->first) != local.end()) continue;
        if (!cooplive::IsRelayPeer(it->second) || (slotKnown && it->second == key)) { (*pending)[it->first] = it->second; ++n; }
    }
    return n;
}

/* Remove this row now? Only while it is still there, not authored here, and keyed as it was selected or captured. A row the
   other road already removed is gone; a row claimed since (a SPAWN, a hand-over) carries another key. */
inline bool PeerGoneStillTheirs(const OwnerMap& owners, const UidSet& local, unsigned int uid, unsigned int key)
{
    if (local.find(uid) != local.end()) return false;
    OwnerMap::const_iterator it = owners.find(uid);
    return it != owners.end() && it->second == key;
}

/* THE SESSION ROAD'S TAKE (net/session.cpp OnPeerGone and PeerGoneSweepPending): every captured row still keyed as it was at the DOWN
   edge goes to `uids` (uid order); every other mark is spent and counted (PLAYER_GONE removed it first, or it was re-claimed). `pending`
   is emptied either way. Returns the spent marks (peerGoneM8 alreadyGone). */
inline long long PeerGoneTake(const OwnerMap& owners, const UidSet& local, OwnerMap* pending, std::vector<unsigned int>* uids)
{
    if (pending == 0) return 0;
    long long alreadyGone = 0;
    for (OwnerMap::const_iterator it = pending->begin(); it != pending->end(); ++it)
        if (PeerGoneStillTheirs(owners, local, it->first, it->second)) { if (uids != 0) uids->push_back(it->first); } else ++alreadyGone;
    pending->clear();
    return alreadyGone;
}

/* THE LOADED-BIT RULE (zones.cpp ZonesForgetEffectiveMask) - M9 (T-197; world-server protocol 65): the effective area mask is
   coopdrop::kAreaSeats wide (areadrop.h, kAreaMaskWords u32 words; M9f1) and indexed by SEAT, not slot, so the caller names both: the departed player's slot and
   the seat its column holds in the game's seat book (-1 = no column yet). A known slot with a seat: that seat's bit only (owner
   decision 54 - every other player's carried bits stand). A known slot with no seat yet: none here (the caller arms it by slot at
   the first map that lists it). An unknown slot (-1: a session peer that never announced its number): every bit, the pre-M8 rule.
   `bits` = kAreaMaskWords words. Returns the bits armed (0, 1 or kAreaSeats). M9f1 */
inline int PeerGoneMaskBits(int slot, int seat, unsigned int* bits)
{
    int w, armed = 0;
    if (bits != 0) for (w = 0; w < coopdrop::kAreaMaskWords; ++w) bits[w] = 0u;   /* M9f1 */
    if (slot < 0) { if (bits != 0) for (w = 0; w < coopdrop::kAreaMaskWords; ++w) bits[w] = 0xFFFFFFFFu; armed = coopdrop::kAreaSeats; }
    else if (seat >= 0 && seat < coopdrop::kAreaSeats) { if (bits != 0) bits[seat >> 5] = 1u << (seat & 31); armed = 1; }
    return armed;
}

/* PER-PLAYER CLEAN-UP of a table row kept for another player (a held name or slave state, a hire request or promise, a context platoon,
   a squad handed over): rowSlot is the player the row was recorded for (-1 unknown), goneSlot the player who left. A known goneSlot takes
   only its own rows - a row recorded with no slot stays; goneSlot < 0 (the old link's peer that never announced its slot) takes every
   row, the whole-link rule that link always had. */
inline bool PlayerGoneTakesRow(int rowSlot, int goneSlot)
{
    return goneSlot < 0 || rowSlot == goneSlot;
}

/* THE SESSION PEER'S PLAYER_GONE (net/session.cpp OnPlayerGone): skipped while the session link is up and PLAYER_GONE names that
   link's peer. The world server lost that player's world-server link, but the player is still playing on the session link, whose own
   DOWN edge removes its rows (T240: a player has not left because the world server lost them). The M11 flip (the session link folded
   into the world-server road) removes this skip. */
/* M8 re-check 2a: after a session drop the RE-LINKED peer announces its slot (PEER_SLOT) only once its own world-server WELCOME has
   come, so while the link is up and the slot is still unknown (-1) the slot captured at the last DOWN edge names the session peer. */
inline bool PlayerGoneSkipsSessionPeer(unsigned int slot, int linkPeerSlot, bool sessionLinkUp, int lastCapturedSlot)
{
    if (!sessionLinkUp) return false;
    if (linkPeerSlot >= 0) return (unsigned int)linkPeerSlot == slot;
    return lastCapturedSlot >= 0 && (unsigned int)lastCapturedSlot == slot;
}

/* THE WORLD SERVER'S HOLD (store_main.cpp PlayerGoneHoldTick / PlayerGoneHoldReturned): a closed player's PLAYER_GONE waits `graceSec`
   after the close and is CANCELLED if that player (its permanent slot) is admitted again before it goes - a re-dial, or an eviction
   whose new connection is that very player, is not a leave. */
const int kPgHoldWait = 0;     /* keep holding */
const int kPgHoldSend = 1;     /* the grace ran out with the player still away: send PLAYER_GONE now */
const int kPgHoldCancel = 2;   /* the player is back: the hold is dropped and nothing is sent */
inline int PlayerGoneHoldDecide(double heldAt, double now, double graceSec, bool admittedAgain)
{
    if (admittedAgain) return kPgHoldCancel;
    return (now - heldAt >= graceSec) ? kPgHoldSend : kPgHoldWait;
}
/* T-1552 (owner decision 2108, world-server protocol 217) - A GAME THAT QUITS ON PURPOSE SAYS SO. QUIT_BYE (113), game -> world server,
   {u8 version 1, u8 route}: the last message a game puts on its world-server link before it closes it at a quit (store.cpp
   StoreSendQuitBye - the exit hook's direct link, ExitLinkPod, or the Steam link's close at a deliberate quit site, QuitSteamClose;
   never NoteQuitting itself, whose quit an ESC can still withdraw). It goes on the reliable channel and the REST line like every
   record, so it cannot pass the game's last writes. The world server takes the leave at once (store_main.cpp OnQuitBye: PeerGone
   with kHowQuit) and, once the queued record writes have landed, sends that player's PLAYER_GONE (with the taker plan) and SLOT GONE
   at once; every other close (a dropped link, an eviction, the HELLO deadline, SESSION_CLOSING's leave on a world kept running - re-check
   of fold 3) keeps the kGraceSec hold. A world server of 216 or older logs it as an
   unknown message and holds the news as before; the store protocol pin keeps such a pair from meeting. */
const unsigned int kMsgQuitBye = 113;      /* world-server message number, up only */
const size_t kQuitByeBytes = 2;            /* {u8 version, u8 route} */
const unsigned int kQuitByeVersion = 1;
const unsigned int kQuitByeExitHook = 1;   /* the exit hook closed a direct link (ExitLinkPod) */
const unsigned int kQuitByeSteamClose = 2; /* a deliberate quit site closed a link over Steam (QuitSteamClose) */
inline bool QuitByeEncode(std::vector<char>* b, unsigned int route)
{
    if (b == 0 || (route != kQuitByeExitHook && route != kQuitByeSteamClose)) return false;
    b->clear();
    b->push_back((char)(unsigned char)kQuitByeVersion);
    b->push_back((char)(unsigned char)route);
    return true;
}
inline bool QuitByeDecode(const char* p, size_t n, unsigned int* route)
{
    if (p == 0 || n != kQuitByeBytes || (unsigned char)p[0] != kQuitByeVersion) return false;
    const unsigned int r = (unsigned char)p[1];
    if (r != kQuitByeExitHook && r != kQuitByeSteamClose) return false;
    if (route) *route = r;
    return true;
}
/* the close reason PeerGone is given for a QUIT_BYE (store_main.cpp OnQuitBye) */
const char* const kHowQuit = "left (quit)";
inline int HowIsCleanQuit(const char* how) { return (how != 0 && std::strcmp(how, kHowQuit) == 0) ? 1 : 0; }
/* the leave a --keep-running world server takes at a game's SESSION_CLOSING (store_main.cpp OnLive). T-1552 re-check of fold 3: IT
   KEEPS THE kGraceSec HOLD (main's behaviour). The game sends SESSION_CLOSING at the START of NoteQuitting (store.cpp), before its last
   records are drained - behind the records put before it only (livefirst.h: the REST line) -, and at sites whose quit can still be withdrawn
   (close, tick, sleep) - so no flush here can promise its last records went first, nor that the quit is real. A QUIT_BYE comes after
   the last records on the REST line, at a final site only; on a world kept running the link is already closed at SESSION_CLOSING, so
   that game's QUIT_BYE is never read and its news waits the hold. */
const char* const kHowSessionClosing = "left (its SESSION_CLOSING)";
/* 1 = a leave whose news goes at once: only a QUIT_BYE's */
inline int HowIsCleanLeave(const char* how) { return HowIsCleanQuit(how); }
/* how long the PLAYER_GONE news and the SLOT GONE note of a close wait: 0 for a clean leave (sent at once), graceSec for every other */
inline double PlayerGoneHoldSecFor(const char* how, double graceSec) { return HowIsCleanLeave(how) != 0 ? 0.0 : graceSec; }
/* T-1552 review fold 2: what the world server does at a leave it is told of (store_main.cpp CleanLeave). A clean leave: first the
   queued record writes land (bounded - its game's last records are passed on to the others before the news), then the leave, then
   the news at once. Any other reason: the leave, its news held graceSec. */
const int kLeaveHold = 0;            /* PeerGone; PLAYER_GONE / SLOT GONE wait graceSec (PlayerGoneHoldTick, SquadNoteSlotGoneTick) */
const int kLeaveFlushThenSend = 1;   /* WriterFlushWithin, PeerGone, then PLAYER_GONE / SLOT GONE at once (CleanQuitSendNow) */
inline int LeaveNewsDecide(const char* how) { return HowIsCleanLeave(how) != 0 ? kLeaveFlushThenSend : kLeaveHold; }
/* T-1552 review folds 1 and 5: MAY THE GAME SEND QUIT_BYE NOW (store.cpp StoreSendQuitBye)? Only for a quit that is real and can no
   longer be withdrawn: the quit latched (g_quitting), the game's quit byte up (QuitFlagSet), no crash (CrashLineWritten - Kenshi's crash
   handling also ends in the exit hook) and a site whose quit no ESC release can take back (QuitSiteFinal). A crash's close keeps the
   10 s hold and the away window. */
inline int QuitByeMaySend(int quitLatched, int quitFlagUp, int crashed, int siteFinal)
{
    return (quitLatched != 0 && quitFlagUp != 0 && crashed == 0 && siteFinal != 0) ? 1 : 0;
}
/* the site that closes the link: "exit" (the exit hook - exit() is running, nothing is withdrawn), "menu" (the pause menu's EXIT GAME
   accept, after the leave save) and "title" (the title screen's exit) are final; "close" (the window close) is not - a later ESC
   release can still clear the quit byte, and a link over Steam closes right there, so that road sends no QUIT_BYE (a direct link's
   still goes from the exit hook). Any other site: not final. */
inline int QuitSiteFinal(const char* where)
{
    if (where == 0) return 0;
    return (std::strcmp(where, "exit") == 0 || std::strcmp(where, "menu") == 0 || std::strcmp(where, "title") == 0) ? 1 : 0;
}
/* T-1552 review fold 4: A BUNDLE STOPS WITH ITS CONNECTION. A message inside a bundle (a QUIT_BYE, SESSION_CLOSING's leave) may close
   its connection; the messages after it belong to a connection that no longer exists and are not handled. Handle(i) handles entry i,
   Closed() says whether the connection is gone now. Returns how many entries were handled. */
struct BundleStep
{
    virtual void Handle(size_t i) = 0;
    virtual bool Closed() = 0;
    virtual ~BundleStep() {}
};
inline size_t BundleWalk(size_t n, BundleStep* s)
{
    size_t i = 0;
    while (i < n)
    {
        s->Handle(i); ++i;
        if (s->Closed()) break;
    }
    return i;
}
/* T-1350 (design C): A PLAYER BACK WITH NO WORLD RUNNING HAS LEFT. At its admission the world server decides each hold it keeps for that
   player's slot - the PLAYER_GONE news, the SLOT GONE note and the owed-row hold (store_main.cpp PlayerGoneHoldReturned,
   SquadNoteSlotGoneReturned, RowHoldReturned). A HELLO whose clock is negative says the returning game ticks no world (the plugin's
   ClockHelloFields sends -1 whenever its main loop runs no world: at the title after a crash or a quit), so it runs none of its old
   life's people: the held news is SENT, through the hold's own expiry road, after the roster that lists that player again
   (ReturnedNewLifeSend), exactly as a leave. A real clock (a re-dial from inside the world) or no clock carried keeps the cancel.
   held: a hold of that kind waits for the slot (0 none); hasClock: the HELLO carried a clock; helloClock: its hours. */
const int kRhNone = 0;     /* no hold of that kind for the slot: nothing to decide */
const int kRhCancel = 1;   /* the same game life is back: the hold is cancelled (kept as its own), nothing sent */
const int kRhSend = 2;     /* a new game life with no world running: the hold is sent as a leave, after the roster */
inline int ReturnHoldDecide(int held, int hasClock, double helloClock)
{
    if (held == 0) return kRhNone;
    return (hasClock != 0 && helloClock < 0.0) ? kRhSend : kRhCancel;
}
/* THE HOLD AS A GAME KNOWS IT: the world server's kGraceSec (store_main.cpp), the same number. A game cannot read the world server's
   constant; it uses this one where it must judge "away longer than the hold" itself (lostcopy.h ReturnGiveUpOwnerGone). */
const double kPlayerGoneHoldSec = 10.0;
/* The margin a game adds to that hold where it judges an absence by its own clock (the return check: its own link-down, another
   player's time out of the world roster) - its reads come a little apart from the world server's own close and hold. */
const double kReturnAwayMarginSec = 10.0;

/* A FINAL LEAVE'S NPCs - PLAYER_GONE arrives only after the world server's hold (PlayerGoneHoldDecide), so a link
   blip never reaches this. For each row of the leaver's that this game holds a copy of: the leaver's own player characters and the
   people of a player faction go as before (kGtDrop); an NPC is taken over by the FIRST game of the area's receiver order - the order a
   live hand-over offers in (liveowner.h AreaReceiverOrder, asked as the leaver: every other in-world game with the area loaded whose
   engine would keep it at its spot, the area's holder first, then the lower slot). That game takes it (kGtTake); every other game keeps
   its copy and the leaver's row (kGtWait) until the taker's OWNER_MOVED re-keys it. A map that cannot say now (stale, or this game has
   no slot yet) is asked again at the next look (kGtHold); that hold ends after kGoneTakeLooksMax looks (one a second) and the copy
   goes as before. A first receiver that has not taken it within kGoneTakeLooksMax looks is passed over (kGtNext): the caller adds that
   slot to its tried list (GoneTakeTriedAdd) and asks the order again without it, as the live RELEASE walk does, so the next game in
   line takes it; the copy goes only when no untried game is left (receivers 0). No copy here, or no game with the area loaded: as
   before.
   playerChar: 1 a player character or a person of a player faction, 0 an NPC, -1 unreadable (as before: it goes); receivers:
   AreaReceiverOrder's answer asked as the leaver (-1 hold, 0 none, k >= 1); firstSlot: its first slot; mySlot: this game's slot (-1
   not known yet); looks: the looks already made at this first receiver (or in this hold). */
enum { kGtDrop = 0, kGtTake = 1, kGtWait = 2, kGtHold = 3, kGtNext = 4 };
const int kGoneTakeLooksMax = 15;
/* T-1586 gap 1 (F2563): WOULD ANOTHER GAME TAKE THIS PERSON AT ITS RUNNER'S LEAVE - the one rule both sides ask: the taker's game in
   GoneTakeOverDecide below (a stand-in leave of the return check), and the runner itself when it works out its taker plan
   (LeaseStillDecide, net/session.cpp - the plan PLAYER_GONE carries, leaseplan.h), each with the receiver order asked in
   the leaver's place. kGvNever: a player character, a person of a player faction, an unreadable one, or no copy at the taker - never
   taken; kGvUnknown: no order to read (-1); kGvNobody: no other in-world game has the area loaded; kGvTaker: the order names a game. */
enum { kGvNever = 0, kGvUnknown = 1, kGvNobody = 2, kGvTaker = 3 };
inline int GoneTakerVerdict(int playerChar, int haveCopy, int receivers)
{
    if (playerChar != 0 || haveCopy == 0) return kGvNever;
    if (receivers < 0) return kGvUnknown;
    return receivers == 0 ? kGvNobody : kGvTaker;
}
inline int GoneTakeOverDecide(int playerChar, int haveCopy, int receivers, int firstSlot, int mySlot, int looks)
{
    const int v = GoneTakerVerdict(playerChar, haveCopy, receivers);
    if (v == kGvNever) return kGtDrop;
    const bool more = looks < kGoneTakeLooksMax;
    if (mySlot < 0 || v == kGvUnknown) return more ? kGtHold : kGtDrop;
    if (v == kGvNobody) return kGtDrop;
    if (firstSlot == mySlot) return kGtTake;
    return more ? kGtWait : kGtNext;
}
/* A held or waiting row is settled once it no longer carries the leaver's key: the taker's OWNER_MOVED re-keyed it, this game took
   it, or it went. */
inline bool GoneTakeSettled(const OwnerMap& owners, const UidSet& local, unsigned int uid, unsigned int goneKey)
{
    return !PeerGoneStillTheirs(owners, local, uid, goneKey);
}
/* A passed-over receiver joins the tried list once (the order never names a tried slot again, so the walk ends). Answers 1 when it
   was added. */
inline int GoneTakeTriedAdd(std::vector<int>* tried, int slot)
{
    if (tried == 0 || slot < 0) return 0;
    for (size_t i = 0; i < tried->size(); ++i) if ((*tried)[i] == slot) return 0;
    tried->push_back(slot);
    return 1;
}
/* T-1586: A FINAL LEAVE'S NPC UNDER THE HELD PLAN (net/session.cpp, the PLAYER_GONE take): the world server's PLAYER_GONE carries the
   taker plan the leaver sent before it was cut off (leaseplan.h), and only the game it names takes the NPC - its runner stilled every
   person a plan it sent names, so nobody else may run it. planTaker: the slot the plan names (-1: none - the leaver kept running it,
   or stilled it unconfirmed and resumes it at its return: it goes here as before, kGtDrop). Named for this game: taken (kGtTake)
   whatever this game's own keep test says (keepsHere 1 kept, 0 its engine would put it away, -1 unread); *asleepOut = 1 when that
   test says put away - its engine then puts it to sleep in this game's world, so no body ends frozen. Named for another game: the copy
   and the leaver's row are kept (kGtWait) for that game's OWNER_MOVED; once kGoneTakeLooksMax looks pass without it, that game is
   passed over (kGtNext) and the row takes the road of a leave with no plan (GoneTakeOverDecide with that game tried: the next game of
   the area order, then the hold for a fresh area map) - its runner stilled it, so whoever takes it then is its only runner. The named
   game itself takes only within those looks: a row it has held past them (its slot not known yet) is passed over here too (kGtNext,
   its own slot tried), since the other games' road may already be handing it on.
   playerChar: GonePlanPlayerChar's answer; haveCopy as GoneTakeOverDecide; a player's character is never planned, never taken. */
inline int GonePlanTakeDecide(int playerChar, int haveCopy, int planTaker, int mySlot, int looks, int keepsHere, int* asleepOut)
{
    if (asleepOut != 0) *asleepOut = 0;
    if (playerChar != 0 || haveCopy == 0 || planTaker < 0) return kGtDrop;
    if (looks >= kGoneTakeLooksMax) return kGtNext;   /* past the looks the other games passed the named game over: the named game too goes the area order's road without itself */
    if (mySlot >= 0 && planTaker == mySlot)
    {
        if (asleepOut != 0) *asleepOut = keepsHere == 0 ? 1 : 0;
        return kGtTake;
    }
    return looks < kGoneTakeLooksMax ? kGtWait : kGtNext;
}
/* the taker's player test under the plan (owner 1867: a player's character is never handed to another game): 1 when its copy reads a
   player's character, a person of a player faction or unreadable (copyRead != 0: CopyIsPlayerCharacter's 1 / -1; -2 no copy) or this
   game's own records mark it a player's (recordPlayer: spawn.cpp UidAnyPlayersChar - the never-release list or the player-character
   table) */
inline int GonePlanPlayerChar(int copyRead, int recordPlayer)
{
    return (copyRead != 0 || recordPlayer != 0) ? 1 : 0;
}
/* the player test on the area order's road (GoneTakeOverDecide's playerChar) for a held plan's row whose named game was passed over
   (planPassed 1): the copy's read (CopyIsPlayerCharacter) as on main's road, or 1 when it reads an NPC and this game's own records mark
   it a player's (recordPlayer, as GonePlanPlayerChar) - owner 1867 on that road too. planPassed 0: the copy's read alone, as before. */
inline int GoneFallbackPlayerChar(int copyRead, int planPassed, int recordPlayer)
{
    if (copyRead != 0) return copyRead;
    return (planPassed != 0 && recordPlayer != 0) ? 1 : 0;
}

/* T-1586 gap 1 (F2563, owner 2089) - THE LEASE. A game cut off from the world server hears no PLAYER_GONE, yet after the world server's
   hold another in-world game takes the people it runs (GoneTakeOverDecide above). So the cut-off game judges by its own clock. A lease
   runs from each WELCOME; every message heard on the world-server link renews it, and a link-down edge fixes it. It lapses at
   LeaseLapseAt(LeaseLapseBase): the earlier of the link-down edge and the last message heard plus the link timeout's minimum (the
   earliest the world server can close a link that went silent), plus the hold, less a margin - so a link still nominally up but silent
   lapses too. At the lapse the game stills each person its taker plans name (leaseplan.h BookStillSet: the last confirmed plan and
   every plan sent after it - the world server hands on only people the plan it holds names), and keeps the rest running; a WELCOME
   before the lapse stills nobody. At its return each stilled person is settled (LeaseSettle*): given up when another game answers it runs it now,
   resumed otherwise.
   NOT SAVED: the stilled state lives only in the plugin's own tables (net/session.cpp g_leaseRows and the AI gate table, ai_spike.cpp
   g_gated - SuppressCharacter writes nothing into the character), so after a reload nobody is stilled.
   kLeaseMarginSec: the world server's hold (kPlayerGoneHoldSec) starts at the close the WORLD SERVER sees - for a close made here never
   before this game's own link-down edge, for a silent link never before the last message heard here plus the timeout minimum - and
   PLAYER_GONE goes on its 1 s tick (10-11 s after that close); a lapse 1 s before the hold stills this game's people ahead of the
   earliest PLAYER_GONE and covers a few frames of this game's own lateness (the lapse waits for a look with engine writes allowed) and
   the last message's time in flight. */
const double kLeaseMarginSec = 1.0;
const double kLeaseSilentCloseSec = coopgl::kGameLinkTimeoutMinimumMs / 1000.0;   /* the world-server link's ENet timeout minimum, both ends (gamelink.h) */
/* downSeen / downAt: a link-down edge since the WELCOME and its time; heardAt: the last message heard on the link */
inline double LeaseLapseBase(int downSeen, double downAt, double heardAt)
{
    const double silent = heardAt + kLeaseSilentCloseSec;
    return (downSeen != 0 && downAt < silent) ? downAt : silent;
}
inline double LeaseLapseAt(double base) { return base + kPlayerGoneHoldSec - kLeaseMarginSec; }
enum { kLzNone = 0, kLzWait = 1, kLzLapse = 2 };
/* armed: a lease runs (from the link's WELCOME until it lapses); linkUp: the world-server link is connected. After a link-down edge a
   link connected again waits for its WELCOME, which ends the lease; with no edge a connected link that has gone silent lapses. */
inline int LeaseLapseDecide(int armed, int downSeen, int linkUp, double downAt, double heardAt, double now)
{
    if (armed == 0) return kLzNone;
    if (downSeen != 0 && linkUp != 0) return kLzWait;
    return now >= LeaseLapseAt(LeaseLapseBase(downSeen, downAt, heardAt)) ? kLzLapse : kLzWait;
}
/* IS THE AREA MAP FRESH FOR THE LAPSE - judged against the last message heard, not against now. mapAge: the map's age when the lease's
   copy was taken (-1: no map); silence: how long nothing had been heard then; windowSec: the map's freshness window (zones.cpp's 5 s
   map clock). A map is fresh when it came within the window of the last message heard. */
inline int LeaseMapFresh(double mapAge, double silence, double windowSec)
{
    return (mapAge >= 0.0 && mapAge - (silence > 0.0 ? silence : 0.0) <= windowSec) ? 1 : 0;
}
/* A PERSON THIS GAME RUNS, IN ITS TAKER PLAN: 1 = another game takes it if this game is cut off (the plan names the order's first
   slot for it). playerChar / haveCopy / receivers as GoneTakeOverDecide takes them (this game's live read of the person; the receiver
   order asked as this game from the live map, net/session.cpp LeasePlanTick); startedServerGone: 1 when this game started the world
   server itself and that process has ended - nobody is told of this leave, so nobody takes anyone. */
inline int LeaseStillDecide(int playerChar, int haveCopy, int receivers, int startedServerGone)
{
    if (startedServerGone == 1) return 0;
    return GoneTakerVerdict(playerChar, haveCopy, receivers) == kGvTaker ? 1 : 0;
}
/* THE SETTLE AT THE RETURN. A row's owed: kLeaseAway while the link is not back; kLeaseUnlisted from the return until the return check
   lists it; k >= 1 answers still owed by the games it was listed to; kLeaseYieldOwed when a listed game answered it runs it now and the
   yield waits for engine writes (the roster asks that game again). listedAt: the answer clock's start - the return, then the listing.
   kLeaseAnswerWaitSec: a person back on the link whose answers are not all in this long after the clock's start resumes - three of the
   roster's CHECK gaps (liveowner.h kRosterSec, 5 s: the listed CHECK goes at the next one, its answer one world-server round trip
   after). It also bounds a return whose roster or players table never comes. */
const double kLeaseAnswerWaitSec = 15.0;
enum { kLsWait = 0, kLsResume = 1, kLsGiveUp = 2 };
const int kLeaseAway = -2, kLeaseUnlisted = -1, kLeaseYieldOwed = -3;
struct LeaseRow { unsigned int uid; int owed; double listedAt; };
/* the return (this link's WELCOME): the answer clock starts for every stilled person */
inline void LeaseSettleReturn(LeaseRow* r, double now)
{
    if (r == 0) return;
    r->owed = kLeaseUnlisted; r->listedAt = now;
}
/* the return check's listing ran: listedTo = the other in-world games it listed the person to (0: not listed - no other in-world game,
   no area here or no players table: it resumes now) */
inline int LeaseSettleListed(LeaseRow* r, int listedTo, double now)
{
    if (r == 0) return kLsWait;
    if (listedTo <= 0) return kLsResume;
    r->owed = listedTo; r->listedAt = now;
    return kLsWait;
}
/* one answer about the person: kLaGaveUp - another game runs it now at a higher gen and the dual-run yield ran: given up;
   kLaYieldOwed - the same answer with the yield held (engine writes blocked): it stays still until that game's next answer; kLaKept -
   this game keeps it: it resumes once every listed game has answered so (at once after a yield that was owed) */
enum { kLaKept = 0, kLaGaveUp = 1, kLaYieldOwed = 2 };
inline int LeaseSettleAnswer(LeaseRow* r, int ans)
{
    if (r == 0 || r->owed == kLeaseAway) return kLsWait;
    if (ans == kLaGaveUp) return kLsGiveUp;
    if (ans == kLaYieldOwed) { r->owed = kLeaseYieldOwed; return kLsWait; }
    if (r->owed == kLeaseYieldOwed) return kLsResume;
    if (r->owed <= 0) return kLsWait;
    return --r->owed == 0 ? kLsResume : kLsWait;
}
/* a look: a person back on the link resumes kLeaseAnswerWaitSec after its clock's start with its answers not all in; never while the
   link is not back, never with a yield owed */
inline int LeaseSettleLook(const LeaseRow& r, double now)
{
    if (r.owed == kLeaseAway || r.owed == kLeaseYieldOwed) return kLsWait;
    return now - r.listedAt >= kLeaseAnswerWaitSec ? kLsResume : kLsWait;
}

/* THE SESSION'S END (net/session.cpp SessionLeave, SessionHost, SessionJoin): which owner rows go. With the world-server link up, a
   row keyed to a world-road player (a slot key) that this game did not author stays - that player is still reached through the world
   server and only the session ended; the session peer's own rows were taken at the link's DOWN edge before this. Every other row goes
   (this game's own rows from the per-session view only: the authorship set keeps them), and with the world link down every row goes. */
inline bool SessionEndKeepsRow(bool worldLinkUp, bool authoredHere, unsigned int key)
{
    return worldLinkUp && !authoredHere && cooplive::IsRelayPeer(key);
}

}   /* namespace cooppg */

#endif

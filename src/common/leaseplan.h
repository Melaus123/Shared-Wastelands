/* T-1586 - THE TAKER PLAN. Pure: the world server (store_main.cpp), the plugin (net/session.cpp, store.cpp) and the offline suite
 * compile this same header.
 *
 * WHY: when a game's world-server link drops, two games must not both run its people. The game that runs them (the runner) and the
 * game that takes them over (the taker) each asking the take-over rule on their own inputs at the cut can disagree (the runner's live
 * squad spot seconds after the cut, the taker's copy frozen at the cut, one either side of an area's edge band). So the runner decides
 * in advance, the world server holds its decision, and the taker follows it:
 *   - THE PLAN: about once a second while linked, the runner works out, for each NPC it runs (never a player's character), the slot
 *     that takes it if this game is cut off (the take-over rule asked in this game's place, from its live map and live spots); people
 *     with no taker are not listed. Each plan carries a number, rising from 1 on each link. It is sent (LEASE_PLAN up) only when it
 *     changed.
 *   - THE WORLD SERVER holds the latest plan per player slot and confirms each (LEASE_PLAN_OK down, the plan's number). When it declares
 *     that player gone, PLAYER_GONE carries the held plan (peergone.h PlayerGoneEncodePlan); the plan is forgotten then, and when that
 *     player is admitted again (a new link sends its own).
 *   - THE RUNNER, cut off: at its lease's lapse it stills exactly the union of the last CONFIRMED plan and every plan sent after it
 *     (BookStillSet) - the world server holds one of those, so whoever it hands on was stilled here first. Everyone else keeps running
 *     here: no plan the world server can hold names a taker for them, so nobody takes them.
 *   - THE TAKER takes only the people the held plan names for it (peergone.h GonePlanTakeDecide).
 *   - THE GATE'S ROOM: a person is planned only when the AI gate (the switch that stills a person) reads its AI now and finds it not
 *     gated by another road, and only while the union the lapse would still - every person the book's plans name plus the new plan's
 *     new names - fits the gate's free slots read at that plan, less kPlanGateMargin (BookGateRoom / PlanGateFits). A person already
 *     in the union takes no new slot; once the union fills the room no new person is named. So no plan adds a person past the room
 *     counted at its making; slots the gate gives to other roads after that come out of the margin.
 *   - A DELIBERATE LEAVE (no re-dial): nobody is stilled - after a game has left the world server nothing it does reaches the shared
 *     world, so its people carrying on here harms no one. A lapse while leaving keeps everyone running, and the leave resumes anyone a
 *     lapse stilled before it (net/session.cpp LeaseLapse / LeaseTick).
 *
 * THE WIRE (world-server link):
 *   LEASE_PLAN (111) up:      {u32 plan number, u16 n, n x {u32 uid, u16 taker slot}}, uids strictly rising
 *   LEASE_PLAN_OK (112) down: {u32 plan number}
 */
#ifndef LEASEPLAN_H
#define LEASEPLAN_H

#include <map>
#include <vector>
#include <cstring>
#include "liveenvelope.h"   /* cooplive::kLiveSlotMax - a slot is a u16 */

namespace lplan {

const unsigned int kMsgLeasePlan = 111;     /* world-server message number, up */
const unsigned int kMsgLeasePlanOk = 112;   /* world-server message number, down */
const unsigned int kProtocol = 232;   /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): the world-server protocol LEASE_PLAN, LEASE_PLAN_OK and PLAYER_GONE's plan belong to */
const size_t kPlanMax = 2048;          /* people in one plan; a person past it is in no plan, so it keeps running at its runner */
const size_t kPlanEntryBytes = 6;      /* u32 uid, u16 taker slot */
const size_t kPlanListHeadBytes = 2;   /* u16 n */
const size_t kPlanHeadBytes = 4 + kPlanListHeadBytes;   /* u32 plan number, then the list */
const size_t kPlanOkBytes = 4;
const size_t kPlanUnconfirmedMax = 32;   /* plans sent and not yet confirmed; past it no plan is sent until a confirmation comes */
const double kPlanSec = 1.0;             /* how often the runner works the plan out */
const long kPlanGateMargin = 256;        /* gate slots left free beyond the plan's own, for copies built here before the lapse */

struct PlanEntry { unsigned int uid; unsigned int taker; };
typedef std::vector<PlanEntry> Plan;

/* the list's bytes {u16 n, n x {u32 uid, u16 taker}} appended; false (nothing appended) = over kPlanMax, a taker past a u16, or uids
   not strictly rising */
inline bool PlanListPut(std::vector<char>* b, const Plan& e)
{
    if (b == 0 || e.size() > kPlanMax) return false;
    for (size_t i = 0; i < e.size(); ++i)
        if (e[i].taker > cooplive::kLiveSlotMax || (i > 0 && e[i].uid <= e[i - 1].uid)) return false;
    const size_t at = b->size();
    b->resize(at + kPlanListHeadBytes + e.size() * kPlanEntryBytes);
    const unsigned short n = (unsigned short)e.size();
    std::memcpy(&(*b)[at], &n, 2);
    for (size_t i = 0; i < e.size(); ++i)
    {
        const size_t q = at + kPlanListHeadBytes + i * kPlanEntryBytes;
        const unsigned int u = e[i].uid;
        const unsigned short t = (unsigned short)e[i].taker;
        std::memcpy(&(*b)[q], &u, 4);
        std::memcpy(&(*b)[q + 4], &t, 2);
    }
    return true;
}
/* the list read from p[at..n), which it must fill exactly; out may be 0 (checked only) */
inline bool PlanListGet(const char* p, size_t n, size_t at, Plan* out)
{
    if (out != 0) out->clear();
    if (p == 0 || n < at + kPlanListHeadBytes) return false;
    unsigned short c = 0;
    std::memcpy(&c, p + at, 2);
    if ((size_t)c > kPlanMax || n != at + kPlanListHeadBytes + (size_t)c * kPlanEntryBytes) return false;
    unsigned int last = 0;
    for (size_t i = 0; i < (size_t)c; ++i)
    {
        const size_t q = at + kPlanListHeadBytes + i * kPlanEntryBytes;
        PlanEntry e;
        unsigned short t = 0;
        std::memcpy(&e.uid, p + q, 4);
        std::memcpy(&t, p + q + 4, 2);
        e.taker = t;
        if (i > 0 && e.uid <= last) { if (out != 0) out->clear(); return false; }
        last = e.uid;
        if (out != 0) out->push_back(e);
    }
    return true;
}
/* LEASE_PLAN {u32 plan number, list}; false (nothing appended) = plan number 0 or a list PlanListPut refuses */
inline bool PlanEncode(std::vector<char>* b, unsigned int no, const Plan& e)
{
    if (b == 0 || no == 0) return false;
    std::vector<char> t(4);
    std::memcpy(&t[0], &no, 4);
    if (!PlanListPut(&t, e)) return false;
    b->insert(b->end(), t.begin(), t.end());
    return true;
}
inline bool PlanDecode(const char* p, size_t n, unsigned int* no, Plan* e)
{
    if (e != 0) e->clear();
    if (p == 0 || no == 0 || n < kPlanHeadBytes) return false;
    std::memcpy(no, p, 4);
    return *no != 0 && PlanListGet(p, n, 4, e);
}
inline bool PlanOkEncode(std::vector<char>* b, unsigned int no)
{
    if (b == 0 || no == 0) return false;
    const size_t at = b->size();
    b->resize(at + kPlanOkBytes);
    std::memcpy(&(*b)[at], &no, 4);
    return true;
}
inline bool PlanOkDecode(const char* p, size_t n, unsigned int* no)
{
    if (p == 0 || no == 0 || n != kPlanOkBytes) return false;
    std::memcpy(no, p, 4);
    return *no != 0;
}
/* the slot the plan names for uid, -1 = none (the plan's uids rise, so it is a binary search) */
inline int PlanTakerOf(const Plan& e, unsigned int uid)
{
    size_t lo = 0, hi = e.size();
    while (lo < hi)
    {
        const size_t mid = lo + (hi - lo) / 2;
        if (e[mid].uid == uid) return (int)e[mid].taker;
        if (e[mid].uid < uid) lo = mid + 1; else hi = mid;
    }
    return -1;
}
/* how many people the plan names for `slot` */
inline size_t PlanNamedFor(const Plan& e, int slot)
{
    size_t c = 0;
    for (size_t i = 0; i < e.size(); ++i) if (slot >= 0 && e[i].taker == (unsigned int)slot) ++c;
    return c;
}
/* how many people two plans name differently: listed in one only, or named for another slot */
inline size_t PlanChanged(const Plan& a, const Plan& b)
{
    size_t i = 0, j = 0, c = 0;
    while (i < a.size() || j < b.size())
    {
        if (j >= b.size() || (i < a.size() && a[i].uid < b[j].uid)) { ++c; ++i; continue; }
        if (i >= a.size() || b[j].uid < a[i].uid) { ++c; ++j; continue; }
        if (a[i].taker != b[j].taker) ++c;
        ++i; ++j;
    }
    return c;
}
/* THE RUNNER'S BOOK OF ITS PLANS ON ONE LINK. confirmed: the newest plan the world server confirmed (empty before any); sent / sentNo:
   the plans sent after it, oldest first, each still unconfirmed; link: the world-server link the book is of (its own number, the
   game's StoreLiveGen; 0 none yet). A new link starts a new book (BookForLink); a world unload on the same link keeps it - the world
   server still holds that link's plan. */
struct PlanBook
{
    unsigned int nextNo, confirmedNo;
    Plan confirmed;
    std::vector<unsigned int> sentNo;
    std::vector<Plan> sent;
    long link;
    PlanBook() : nextNo(1), confirmedNo(0), link(0) {}
};
inline void BookReset(PlanBook* b) { if (b != 0) *b = PlanBook(); }
/* the book for the link numbered `link` (0: no link - kept): a different link starts a new book. Answers 1 when it started one. */
inline int BookForLink(PlanBook* b, long link)
{
    if (b == 0 || link == 0 || b->link == link) return 0;
    *b = PlanBook();
    b->link = link;
    return 1;
}
/* the newest plan sent (confirmed or not): what a new plan is compared with */
inline const Plan& BookLastSent(const PlanBook& b) { return b.sent.empty() ? b.confirmed : b.sent.back(); }
inline int BookCanSend(const PlanBook& b) { return b.sent.size() < kPlanUnconfirmedMax ? 1 : 0; }
/* the plan numbered b->nextNo went: it joins the unconfirmed ones. Answers 0 (nothing kept) for another number. */
inline int BookSent(PlanBook* b, unsigned int no, const Plan& e)
{
    if (b == 0 || no != b->nextNo) return 0;
    ++b->nextNo;
    b->sentNo.push_back(no);
    b->sent.push_back(e);
    return 1;
}
/* LEASE_PLAN_OK for plan `no`: it becomes the confirmed plan and every plan sent before it is dropped (the world server holds the
   latest it heard, and the link delivers in order, so it holds none of those). Answers 0 for a number not waiting (a repeat, or one
   of another link). */
inline int BookConfirmed(PlanBook* b, unsigned int no)
{
    if (b == 0) return 0;
    for (size_t i = 0; i < b->sentNo.size(); ++i)
    {
        if (b->sentNo[i] != no) continue;
        b->confirmed = b->sent[i];
        b->confirmedNo = no;
        b->sent.erase(b->sent.begin(), b->sent.begin() + (int)(i + 1));
        b->sentNo.erase(b->sentNo.begin(), b->sentNo.begin() + (int)(i + 1));
        return 1;
    }
    return 0;
}
/* THE UNION RULE - who the runner stills at its lapse: everyone in the confirmed plan and in every plan sent after it (uid -> the slot
   the newest of those plans that lists it names). The world server holds one of those plans, so it hands on no one outside this set.
   Accepted cost: when the world server holds less than the union (it heard a later, smaller plan whose confirmation never arrived, or
   the link is silent but up), the people only the other plans name stay still here for the whole outage - nobody runs them - until
   this game's return settles them or a reload clears the gate. */
inline void BookStillSet(const PlanBook& b, std::map<unsigned int, int>* out)
{
    if (out == 0) return;
    out->clear();
    for (size_t i = 0; i < b.confirmed.size(); ++i) (*out)[b.confirmed[i].uid] = (int)b.confirmed[i].taker;
    for (size_t k = 0; k < b.sent.size(); ++k)
        for (size_t i = 0; i < b.sent[k].size(); ++i) (*out)[b.sent[k][i].uid] = (int)b.sent[k][i].taker;
}
/* A PERSON THE RUNNER RUNS, AT ITS LAPSE: 1 = still it. playerChar: the live read (spawn.cpp CopyIsPlayerCharacter: 1 a
   player's character or a person of a player faction - never stilled, and the taker never takes one; 0 an NPC; -1 unreadable - stilled,
   since a plan names it); taker: the slot the union names for it (-1: none - nobody takes it, so this game keeps running it). */
inline int LapseStills(int playerChar, int taker)
{
    return (playerChar != 1 && taker >= 0) ? 1 : 0;
}
/* THE GATE'S ROOM: the free gate slots now less kPlanGateMargin (none below it). */
inline long PlanGateRoom(long freeSlots)
{
    return freeSlots > kPlanGateMargin ? freeSlots - kPlanGateMargin : 0;
}
/* THE ROOM LEFT FOR NEW NAMES IN THE NEXT PLAN: PlanGateRoom less the people the book's plans already name (BookStillSet's size: the
   lapse stills each of those whatever the next plan says, so each holds a slot). At or below 0: the union fills the room, and the next
   plan names nobody new. */
inline long BookGateRoom(long freeSlots, size_t bookNamed)
{
    return PlanGateRoom(freeSlots) - (long)bookNamed;
}
/* a person the rule names a taker for goes in the plan only when the lapse could still it: gate = the gate's read of it now (ai_spike.cpp
   GateCanStillNow: 0 its AI readable and not gated; 1 gated already by another road, which opens it again on its own, so it is named for
   nobody; -1 its AI unreadable, so the gate would refuse it); inBook: 1 when the book's plans name it already (its slot is counted in
   BookGateRoom, so it takes none of *room), 0 a new name - it takes one slot of *room, and goes in only while one is left. Answers 1
   when it goes in. */
inline int PlanGateFits(int gate, int inBook, long* room)
{
    if (gate != 0 || room == 0) return 0;
    if (inBook != 0) return 1;
    if (*room <= 0) return 0;
    --*room;
    return 1;
}

} // namespace lplan

#endif

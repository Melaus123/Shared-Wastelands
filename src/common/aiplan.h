/* src/common/aiplan.h - T-1482 (owner 1896, F2057 / F2067 / F2069 / F2070): THE CHARACTER'S PLAN AT A HAND-OVER.
 *
 * A character another game takes over (the normal hand-over XFER / RELEASE, or the leaving-player take after the 5 s INTENT stream)
 * came over 'Aimless': the take empties its order queue (F1558) and refills only its default goals (T-918), so a guard carrying a
 * knocked-out body to a cage held it for good (T3049, F2057). The engine's own save keeps the order queue and the held jobs (F2069);
 * the cage job of the report lived only as the current goal (F2070). So the giver sends, per character:
 *   - the order list (the order system's queue, front first) and the held jobs, each entry: task type, target, spot;
 *   - the current goal (type, target, spot) with its SOURCE: it is the front order ('order'), a held job ('job'), in one of the AI's
 *     own goal lists ('own goals' - the default lists or the squad-plan lists) or in none ('orphan').
 * A target is the mod's uid (a registered character), a building's position key (the P7n key, the same key MSG_INSIDE carries) or
 * none; anything else ('other': an item, a town, an unregistered person) is sent as such and never restored.
 *
 * The taker puts orders back as orders (the engine's order call, appended in their order) and held jobs as held jobs (the engine's
 * addJob); a current goal from the AI's own lists is NOT re-sent (the new game re-picks - T-1416 stays for those); an orphan goes back
 * as ONE order only when its type finishes by itself (kOrphanAllow: 112 'Find and put in cage' only) and only while its target holds
 * (for 112: this character carries that very body now). Every entry whose target does not resolve here is dropped, and every entry of
 * a plan that is not fresh at the take is dropped (PlanFresh below: the hand-over road by its age; the leaving-player road by the giver's
 * last word - its take comes only after the world server's 10 s hold). A queued 112 or 0xD5 'lift person' order is kept only while the
 * carry state agrees (CarryGuard). A moved-aside plan not put back within kDueKeepSec of its take is dropped whole.
 *
 * WIRE (game-to-game protocol 249): one plan block -
 *   u8 source | u8 hasCur | u8 nOrders (0..kMaxOrders) | u8 nJobs (0..kMaxJobs) | u8 ordersSeen | u8 jobsSeen | u16 ageDs |
 *   [entry cur] | nOrders x entry | nJobs x entry
 *   entry: i32 type | u8 kind | (kind 1: u32 uid) (kind 2: u8 keyLen 1..kKeyMax, key bytes) | f32 x, y, z
 * ordersSeen / jobsSeen: the lengths the giver read (capped at 255), for the log only. ageDs: how old the giver's read is at the send,
 * in tenths of a second (0 on the stream; a hand-over resend reuses its snapshot up to 120 s), capped at 65535 - the taker dates the
 * plan from the giver's read, not from its arrival. It rides MSG_INTENT after its 28 bytes (a Move order's INTENT may add the
 * walk-end block after it - protocol 253, below), and
 * the XFER / RELEASE after their fixed part as one block per member, in member order (net/session.cpp).
 *
 * Pure: no engine memory, no Windows; the offline suite hits the same bytes. C++03 (VS2010 v100).
 */
#pragma once

#include <cstring>
#include <vector>

namespace aiplan {

const int kMaxOrders = 4;          /* order entries sent per character (front first); more are counted, not sent */
const int kMaxJobs = 4;            /* held jobs sent per character */
const int kKeyMax = 47;            /* the P7n position key is at most 47 bytes (items.cpp kBoxKeyCap 48 with its closing zero) */
const unsigned int kReadCap = 64;  /* a queue or list longer than this is read as unreadable (a torn or foreign read) */
const double kMaxAgeSec = 6.0;     /* the hand-over road (XFER / RELEASE): a plan read longer ago than this at the take is dropped */
/* the stream road: the plan arrived within this of the copy's last owner MOVE here. One resend period (the INTENT goes again on the
   first stream tick more than 5 s after the last one - replicate.cpp's stream block) plus 2 s of margin: one stream tick (0.1 s) and the
   reliable INTENT landing behind the same tick's MOVE when a packet is lost and resent. The MOVE stops in the same tick as the INTENT
   (a stall or a quit's save stops both), so no stall widens this gap. */
const double kLastWordSec = 7.0;
const double kStreamOuterSec = 20.0;   /* the stream road: the take at most this after the giver's last message here - peergone.h
                                          kPlayerGoneHoldSec 10 + kReturnAwayMarginSec 10 (the server's close, its 1 s checks, the road) */
const double kDueKeepSec = 5.0;    /* a plan moved aside at the take and not put back within this (the refill uses 3 frames at most) is dropped */
const int kTypeLimit = 300;        /* a task type is 1..kTypeLimit-1: the engine's TaskType list ends at 290 (Read: a public header's enum of
                                      291 values); 300 leaves room for a later game version and refuses junk before any engine call */
const int kLiftPerson = 0xD5;      /* 'lift person': picks up the body it names */
enum { kRoadStream = 1, kRoadHand = 2 };
const int kOrphanAllow[] = { 112 };   /* goals that finish by themselves, re-sent as one order when orphaned: 112 'Find and put in cage' */
const int kOrphanCage = 112;

enum { kTgtNone = 0, kTgtUid = 1, kTgtKey = 2, kTgtOther = 3 };
enum { kSrcNone = 0, kSrcOrder = 1, kSrcJob = 2, kSrcOwn = 3, kSrcOrphan = 4 };
/* an entry's verdict at the take */
enum { kKeep = 0, kDropBadType = 1, kDropOld = 2, kDropUnresolved = 3, kDropNotAllowed = 4, kDropNotCarrying = 5, kDropNotSent = 6, kDropNoCall = 7,
       kDropLiftBusy = 8, kDropLiftTaken = 9, kDropLate = 10 };
/* addJob's read-back (JobAddCheck) */
enum { kJobAdded = 0, kJobNotAdded = 1, kJobSwapped = 2, kJobUnread = 3 };

struct Entry
{
    int type; int kind; unsigned int uid; char key[kKeyMax + 1]; float x, y, z;
};
struct Plan
{
    int source; int hasCur; Entry cur;
    int nOrders; Entry orders[kMaxOrders];
    int nJobs; Entry jobs[kMaxJobs];
    int ordersSeen, jobsSeen;
    int ageDs;   /* the giver's read, tenths of a second old at the send (wire u16) */
};

inline void EntryClear(Entry* e) { std::memset(e, 0, sizeof(*e)); }
inline void PlanClear(Plan* p) { std::memset(p, 0, sizeof(*p)); }

/* ---- the giver's decisions ---- */

/* the same target: the same kind and, for a uid, the same non-zero uid; for a key, the same key; none and none match; 'other' never */
inline int SameTarget(const Entry& a, const Entry& b)
{
    if (a.kind != b.kind) return 0;
    if (a.kind == kTgtNone) return 1;
    if (a.kind == kTgtUid) return (a.uid != 0 && a.uid == b.uid) ? 1 : 0;
    if (a.kind == kTgtKey) return (a.key[0] != 0 && std::strcmp(a.key, b.key) == 0) ? 1 : 0;
    return 0;
}
/* the current goal is that entry: the same task type and target (the idea of the engine's own match 0x506080 - type and target; its
   spot comparison for a target-less task is left out: a target-less goal of the same type matches) */
inline int SameTask(const Entry& cur, const Entry& e) { return (cur.type > 0 && cur.type == e.type && SameTarget(cur, e) != 0) ? 1 : 0; }

/* the current goal's source. inOwn: 1 its type is in one of the AI's own goal lists, 0 not, -1 the lists were unreadable (read as own:
   the safe side - nothing is re-sent for it) */
inline int ClassifySource(int hasCur, int curType, int matchesFrontOrder, int matchesJob, int inOwn)
{
    if (hasCur == 0 || curType <= 0) return kSrcNone;
    if (matchesFrontOrder != 0) return kSrcOrder;
    if (matchesJob != 0) return kSrcJob;
    if (inOwn != 0) return kSrcOwn;
    return kSrcOrphan;
}
/* a cheap word of the queue's shape, read every stream tick: a change sends the INTENT (with its plan) at once */
inline unsigned int QueueShape(unsigned int nOrders, unsigned int nJobs, int frontOrderType, int frontJobType)
{
    return ((nOrders & 0xFFu) << 24) ^ ((nJobs & 0xFFu) << 16) ^ ((unsigned int)frontOrderType * 2654435761u) ^ ((unsigned int)frontJobType * 40503u);
}

/* ---- the taker's decisions ---- */

inline int TypeOk(int type) { return (type > 0 && type < kTypeLimit) ? 1 : 0; }
/* the plan's freshness at the take: 1 fresh, 0 old (NaN is old).
   road kRoadHand (XFER / RELEASE): ageSec = take - the giver's read, at most kMaxAgeSec.
   road kRoadStream (the INTENT stream; the leaving-player take after PLAYER_GONE): that take comes only after the world server's 10 s
   hold, so the arrival age is always past 10 s there. The plan counts when it is the giver's last word: gapSec = the copy's last owner
   MOVE - the plan's arrival, at most kLastWordSec (the stream went on no longer than one resend after it), and silenceSec = the take -
   the giver's last message of any kind, at most kStreamOuterSec (the hold and its margin; measured from the giver's last word, not from
   the plan, so the plan's own 0-5 s before that word does not eat the budget). While the giver still talks, silence is ~0 and the gap
   is the arrival age. */
inline int PlanFresh(int road, double ageSec, double gapSec, double silenceSec)
{
    if (road == kRoadStream) return (gapSec <= kLastWordSec && silenceSec <= kStreamOuterSec) ? 1 : 0;
    return (ageSec <= kMaxAgeSec) ? 1 : 0;
}
/* the queue is emptied for a take only when its restore will put something back: fresh, in time, and at least one entry passing
   (passing: the orders, held jobs and the orphan goal whose verdict is kKeep before any engine call) */
inline int EmptyBeforeRestore(int fresh, int inTime, int passing) { return (fresh != 0 && inTime != 0 && passing > 0) ? 1 : 0; }
/* a moved-aside plan put back sinceTakeSec after its take: 1 still due, 0 too late */
inline int DueInTime(double sinceTakeSec) { return (sinceTakeSec >= 0.0 && sinceTakeSec <= kDueKeepSec) ? 1 : 0; }
/* an order or a held job: resolved 1 its target is found here (or it has none), 0 not found, 'other' passes 0; fresh: PlanFresh */
inline int EntryVerdict(int type, int resolved, int fresh)
{
    if (TypeOk(type) == 0) return kDropBadType;
    if (fresh == 0) return kDropOld;
    if (resolved == 0) return kDropUnresolved;
    return kKeep;
}
/* the live carry guard of a queued order. Only 112 'Find and put in cage' and 0xD5 'lift person' are guarded; every other type passes.
   kind / target: the entry's target; carrying: the uid this character carries here (0 none), read before any emptying; bodyCarried: 1
   someone here carries the entry's target (a registered carrier, or the body's own 'being carried' flag); liftKept: an earlier order of
   this restore, kept, lifts this very target.
   112: kept only when this character carries that very body now, or an earlier kept 0xD5 lifts it (a 'lift, then cage' queue).
   0xD5: kept only when this character carries nothing (a carrier cannot lift; carrying that body already, the lift is done) and no
   one here carries that body. A target that is not a registered character is never kept for either. */
inline int CarryGuard(int type, int kind, unsigned int target, unsigned int carrying, int bodyCarried, int liftKept)
{
    if (type != kOrphanCage && type != kLiftPerson) return kKeep;
    if (kind != kTgtUid || target == 0) return kDropNotCarrying;
    if (type == kOrphanCage) return (carrying == target || liftKept != 0) ? kKeep : kDropNotCarrying;
    if (carrying != 0) return kDropLiftBusy;
    if (bodyCarried != 0) return kDropLiftTaken;
    return kKeep;
}
/* addJob's read-back: the held-job list's count before / after and the newest entry's type after (-1 unreadable). The engine may swap
   the type through its task-type table (decomp_507c40:19-22); nothing is removed for it (no safe single-job remove is bound) - it is
   counted and logged. */
inline int JobAddCheck(int countBefore, int countAfter, int typeAfter, int typeAsked)
{
    if (countBefore < 0 || countAfter < 0) return kJobUnread;
    if (countAfter != countBefore + 1) return kJobNotAdded;
    if (typeAfter < 0) return kJobUnread;
    return typeAfter == typeAsked ? kJobAdded : kJobSwapped;
}
inline int OrphanAllowed(int type)
{
    for (size_t i = 0; i < sizeof(kOrphanAllow) / sizeof(kOrphanAllow[0]); ++i) if (kOrphanAllow[i] == type) return 1;
    return 0;
}
/* the current goal at the take: only an orphan is ever re-sent (as one order); the others are kDropNotSent (the order list or the held
   jobs carry an 'order' / 'job' goal; an 'own goals' goal is re-picked by the AI). carries: for the cage goal, 1 this character carries
   the goal's target body now. fresh: PlanFresh. */
inline int CurVerdict(int source, int type, int resolved, int carries, int fresh)
{
    if (source != kSrcOrphan) return kDropNotSent;
    if (OrphanAllowed(type) == 0) return kDropNotAllowed;
    if (fresh == 0) return kDropOld;
    if (resolved == 0) return kDropUnresolved;
    if (type == kOrphanCage && carries != 1) return kDropNotCarrying;
    return kKeep;
}

inline const char* SourceWord(int s)
{
    return s == kSrcOrder ? "order" : s == kSrcJob ? "job" : s == kSrcOwn ? "own goals" : s == kSrcOrphan ? "orphan" : "none";
}
inline const char* VerdictWord(int v)
{
    return v == kKeep ? "kept" : v == kDropBadType ? "no type" : v == kDropOld ? "too old" : v == kDropUnresolved ? "target not here"
         : v == kDropNotAllowed ? "not a self-ending goal" : v == kDropNotCarrying ? "not carrying that body"
         : v == kDropNotSent ? "not re-sent" : v == kDropNoCall ? "engine call failed or not bound"
         : v == kDropLiftBusy ? "already carrying" : v == kDropLiftTaken ? "that body is carried" : v == kDropLate ? "put back too late" : "?";
}

/* ---- wire ---- */

inline void PutEntry(std::vector<char>* b, const Entry& e)
{
    char t[4]; std::memcpy(t, &e.type, 4); b->insert(b->end(), t, t + 4);
    int kind = e.kind;
    size_t kl = 0;
    if (kind == kTgtKey) { kl = std::strlen(e.key); if (kl == 0 || kl > (size_t)kKeyMax) kind = kTgtOther; }
    if (kind == kTgtUid && e.uid == 0) kind = kTgtOther;
    if (kind < kTgtNone || kind > kTgtOther) kind = kTgtOther;
    b->push_back((char)(unsigned char)kind);
    if (kind == kTgtUid) { char u[4]; std::memcpy(u, &e.uid, 4); b->insert(b->end(), u, u + 4); }
    else if (kind == kTgtKey) { b->push_back((char)(unsigned char)kl); b->insert(b->end(), e.key, e.key + kl); }
    float v[3] = { e.x, e.y, e.z }; char f[12]; std::memcpy(f, v, 12); b->insert(b->end(), f, f + 12);
}
inline void Encode(std::vector<char>* b, const Plan& p)
{
    const int no = p.nOrders < 0 ? 0 : p.nOrders > kMaxOrders ? kMaxOrders : p.nOrders;
    const int nj = p.nJobs < 0 ? 0 : p.nJobs > kMaxJobs ? kMaxJobs : p.nJobs;
    b->push_back((char)(unsigned char)((p.source >= kSrcNone && p.source <= kSrcOrphan) ? p.source : kSrcNone));
    b->push_back((char)(unsigned char)(p.hasCur != 0 ? 1 : 0));
    b->push_back((char)(unsigned char)no); b->push_back((char)(unsigned char)nj);
    b->push_back((char)(unsigned char)(p.ordersSeen < 0 ? 0 : p.ordersSeen > 255 ? 255 : p.ordersSeen));
    b->push_back((char)(unsigned char)(p.jobsSeen < 0 ? 0 : p.jobsSeen > 255 ? 255 : p.jobsSeen));
    const unsigned short age = (unsigned short)(p.ageDs < 0 ? 0 : p.ageDs > 65535 ? 65535 : p.ageDs);
    char a[2]; std::memcpy(a, &age, 2); b->insert(b->end(), a, a + 2);
    if (p.hasCur != 0) PutEntry(b, p.cur);
    for (int i = 0; i < no; ++i) PutEntry(b, p.orders[i]);
    for (int i = 0; i < nj; ++i) PutEntry(b, p.jobs[i]);
}
/* one entry at p[*at..n); false = cut or malformed */
inline bool GetEntry(const char* p, size_t n, size_t* at, Entry* e)
{
    EntryClear(e);
    if (*at + 5 > n) return false;
    std::memcpy(&e->type, p + *at, 4); e->kind = (int)(unsigned char)p[*at + 4]; *at += 5;
    if (e->kind == kTgtUid) { if (*at + 4 > n) return false; std::memcpy(&e->uid, p + *at, 4); *at += 4; if (e->uid == 0) return false; }
    else if (e->kind == kTgtKey)
    {
        if (*at + 1 > n) return false;
        const size_t kl = (size_t)(unsigned char)p[*at]; *at += 1;
        if (kl == 0 || kl > (size_t)kKeyMax || *at + kl > n) return false;
        std::memcpy(e->key, p + *at, kl); e->key[kl] = 0; *at += kl;
        if (std::strlen(e->key) != kl) return false;   /* a zero byte inside the key */
    }
    else if (e->kind != kTgtNone && e->kind != kTgtOther) return false;
    if (*at + 12 > n) return false;
    float v[3]; std::memcpy(v, p + *at, 12); e->x = v[0]; e->y = v[1]; e->z = v[2]; *at += 12;
    return true;
}
/* one plan block at p[*at..n); false = cut or malformed (the plan is then cleared) */
inline bool Decode(const char* p, size_t n, size_t* at, Plan* out)
{
    PlanClear(out);
    if (p == 0 || *at + 8 > n) return false;
    const int src = (int)(unsigned char)p[*at], hc = (int)(unsigned char)p[*at + 1];
    const int no = (int)(unsigned char)p[*at + 2], nj = (int)(unsigned char)p[*at + 3];
    if (src > kSrcOrphan || hc > 1 || no > kMaxOrders || nj > kMaxJobs) return false;
    out->source = src; out->hasCur = hc; out->nOrders = no; out->nJobs = nj;
    out->ordersSeen = (int)(unsigned char)p[*at + 4]; out->jobsSeen = (int)(unsigned char)p[*at + 5];
    unsigned short age = 0; std::memcpy(&age, p + *at + 6, 2); out->ageDs = (int)age;
    *at += 8;
    if (hc != 0 && !GetEntry(p, n, at, &out->cur)) { PlanClear(out); return false; }
    for (int i = 0; i < no; ++i) if (!GetEntry(p, n, at, &out->orders[i])) { PlanClear(out); return false; }
    for (int i = 0; i < nj; ++i) if (!GetEntry(p, n, at, &out->jobs[i])) { PlanClear(out); return false; }
    if (hc == 0 && src != kSrcNone) { PlanClear(out); return false; }   /* a source with no goal */
    return true;
}
/* the XFER / RELEASE tail: exactly `count` plan blocks filling p[0..n) */
inline bool DecodeTail(const char* p, size_t n, unsigned int count, std::vector<Plan>* out)
{
    out->clear();
    size_t at = 0;
    for (unsigned int i = 0; i < count; ++i)
    {
        Plan pl;
        if (!Decode(p, n, &at, &pl)) { out->clear(); return false; }
        out->push_back(pl);
    }
    if (at != n) { out->clear(); return false; }
    return true;
}

/* ---- the walk-end block (game-to-game protocol 253, owner 1966 b; followplay.h THE OWNER'S WALK END) ----
 * After the plan block, a Move order's INTENT from the owner game's own player character carries one block:
 *   u8 kWalkEndTag ('W') | u8 flags (bit 0: an end is carried) | u32 order | f32 x, y, z        = kWalkEndBytes (18)
 * order: the order's number - the owner's clock (ms) when it first saw the order, larger for a later order (wrap-aware); x, y, z:
 * the walk end - the path agent's landed route end, world units (0 when none is carried). An INTENT without it carries no walk end. */
const unsigned char kWalkEndTag = 0x57;
const size_t kWalkEndBytes = 18;
struct WalkEnd { int have; unsigned int order; float x, y, z; };
inline void WalkEndClear(WalkEnd* w) { std::memset(w, 0, sizeof(*w)); }
inline bool WalkEndNumber(float v) { return v == v && v < 3.0e38f && v > -3.0e38f; }
inline void EncodeWalkEnd(std::vector<char>* b, const WalkEnd& w)
{
    b->push_back((char)kWalkEndTag);
    b->push_back((char)(w.have != 0 ? 1 : 0));
    char o[4]; std::memcpy(o, &w.order, 4); b->insert(b->end(), o, o + 4);
    float v[3] = { 0.0f, 0.0f, 0.0f };
    if (w.have != 0) { v[0] = w.x; v[1] = w.y; v[2] = w.z; }
    char f[12]; std::memcpy(f, v, 12); b->insert(b->end(), f, f + 12);
}
/* one walk-end block at p[*at..n); false = cut, another tag, an unknown flag or a carried end that is not a number */
inline bool DecodeWalkEnd(const char* p, size_t n, size_t* at, WalkEnd* out)
{
    WalkEndClear(out);
    if (p == 0 || *at + kWalkEndBytes > n) return false;
    const unsigned char tag = (unsigned char)p[*at], fl = (unsigned char)p[*at + 1];
    if (tag != kWalkEndTag || fl > 1) return false;
    unsigned int order = 0; std::memcpy(&order, p + *at + 2, 4);
    float v[3]; std::memcpy(v, p + *at + 6, 12);
    if (fl == 1 && !(WalkEndNumber(v[0]) && WalkEndNumber(v[1]) && WalkEndNumber(v[2]))) return false;
    out->have = (int)fl; out->order = order;
    if (fl == 1) { out->x = v[0]; out->y = v[1]; out->z = v[2]; }
    *at += kWalkEndBytes;
    return true;
}

}   /* namespace aiplan */

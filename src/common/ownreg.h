/* src/common/ownreg.h - A STOLEN MARK KEEPS ITS OWNER THROUGH A REBUILT BODY: the pure rules.
 *
 * A stolen mark on an item is the engine's owner hand of the robbed body - its slot index and serial. When this game destroys its copy
 * of another player's character and builds it again (that player restarted or crashed), the new body gets a new serial, so the hand on
 * the item names nothing any more although the person (the uid) is the same. The plugin keeps a list "hand -> uid", filled from every
 * body it registers under a uid. An entry's key is the hand's type + slot index + serial: the identity the engine itself checks when it
 * looks a hand up (its registry lookup refuses a hand whose serial does not match - the plugin's identity.h), so an old body's key
 * never names the new body. An entry is never removed while the world runs; the list is bounded by kRegCap (once full, later bodies are
 * not listed - counted, and said once per world) and emptied at world teardown. These are the rules both the plugin and the offline
 * suite use:
 *   HandUsable  - only a character or squad hand that names someone is listed.
 *   Registry    - Note (a character hand takes the newest uid; a squad hand keeps its first uid unless the body noting it leads the
 *                 squad), Find, OldHands (the hands of a uid other than its current one), a cap with a counted refusal, Clear.
 *   MarkUid     - the uid a mark carries: the live body's when the hand names one, else the list's.
 *   QueuePush   - a uid waiting for the re-point walk, once, with a cap.
 *   RepointPick - an item's mark moves to the new body only when its hand is an old hand of a waiting uid, the new hand is of the
 *                 same type, and the old one names nothing now.
 *   RepointRetry - a uid whose walk left a reason to try again waits for the next walk, up to kRepointTries walks; then given up.
 *   LiveSkipUid  - an item left alone only because its old character hand still names a live body: that uid is tried again.
 *   UidsWithOldHands - every uid listed with an earlier body's hand beside its current one (queued when an area loads).
 *   RepointWalkGate - the walk runs only while the engine loads no area (its zone manager's loading field reads 0).
 *   AddPair / EncodePairs / DecodePairs / NoteRecordPairs - the thief's own squad record carries (hand words -> uid) for every stolen
 *                 mark its members' items carry; taken back into the list before the next load (T-1575 thief marks).
 * Pure: no engine memory, no Windows. C++03 (VS2010 v100).
 */
#pragma once

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "ownerwire.h"

namespace ownreg {

const int kRegCap = 8192;   /* hands listed at once; one more is refused, counted */
const int kQueueCap = 64;   /* uids waiting for the next re-point walk; one more is refused, counted */

struct Key
{
    unsigned int type, index, serial;
    Key() : type(0), index(0), serial(0) {}
    Key(unsigned int t, unsigned int i, unsigned int s) : type(t), index(i), serial(s) {}
    bool operator<(const Key& o) const
    {
        if (type != o.type) return type < o.type;
        if (index != o.index) return index < o.index;
        return serial < o.serial;
    }
    bool operator==(const Key& o) const { return type == o.type && index == o.index && serial == o.serial; }
};

/* the five hand words are type / container / stamp / index / serial (items.cpp ItHandFromRaw) */
inline Key KeyOf(const unsigned int* w5) { return Key(w5[0], w5[3], w5[4]); }

inline bool HandUsable(const unsigned int* w5)
{
    return coopmark::RawHandIsOwner(w5) && (w5[0] == coopmark::kHandTypeCharacter || w5[0] == coopmark::kHandTypePlatoon);
}

const int kNoted = 0;      /* a new hand listed */
const int kSame = 1;       /* listed already under this uid */
const int kKept = 2;       /* a squad hand listed under another uid: that one stays */
const int kMoved = 3;      /* listed under another uid: it names this uid now */
const int kFull = 4;       /* the list is full: not listed */
const int kUnusable = 5;   /* not a character or squad hand naming someone, or uid 0 */

struct Registry
{
    std::map<Key, unsigned int> byHand;
    long long noted, moved, kept, full;
    Registry() : noted(0), moved(0), kept(0), full(0) {}
    /* overwrite: a character's own hand names only that body, so the newest uid is right; a squad hand is shared by its members, so it
       moves only to the squad's leader */
    int Note(const unsigned int* w5, unsigned int uid, bool overwrite)
    {
        if (uid == 0 || !HandUsable(w5)) return kUnusable;
        const Key k = KeyOf(w5);
        std::map<Key, unsigned int>::iterator it = byHand.find(k);
        if (it != byHand.end())
        {
            if (it->second == uid) return kSame;
            if (!overwrite) { ++kept; return kKept; }
            it->second = uid; ++moved;
            return kMoved;
        }
        if ((int)byHand.size() >= kRegCap) { ++full; return kFull; }
        byHand[k] = uid; ++noted;
        return kNoted;
    }
    unsigned int Find(const unsigned int* w5) const
    {
        if (!HandUsable(w5)) return 0;
        std::map<Key, unsigned int>::const_iterator it = byHand.find(KeyOf(w5));
        return it == byHand.end() ? 0u : it->second;
    }
    /* the hands of `type` listed under uid other than `cur` (cur 0 or unusable: every one) */
    int OldHands(unsigned int uid, unsigned int type, const unsigned int* cur, std::vector<Key>* out) const
    {
        out->clear();
        if (uid == 0) return 0;
        const bool haveCur = (cur != 0 && HandUsable(cur));
        const Key ck = haveCur ? KeyOf(cur) : Key();
        for (std::map<Key, unsigned int>::const_iterator it = byHand.begin(); it != byHand.end(); ++it)
            if (it->second == uid && it->first.type == type && !(haveCur && it->first == ck)) out->push_back(it->first);
        return (int)out->size();
    }
    /* every uid listed with two or more hands of one type - an earlier body's hand beside its current one, each uid once */
    int UidsWithOldHands(std::vector<unsigned int>* out) const
    {
        out->clear();
        std::map<std::pair<unsigned int, unsigned int>, int> n;
        std::set<unsigned int> seen;
        for (std::map<Key, unsigned int>::const_iterator it = byHand.begin(); it != byHand.end(); ++it)
            if (++n[std::make_pair(it->second, it->first.type)] == 2 && seen.insert(it->second).second) out->push_back(it->second);
        return (int)out->size();
    }
    void Clear() { byHand.clear(); }
};

/* the uid a mark carries: a hand that names a body gives that body's uid (0 when it is none of ours - the list is not asked); a hand
   that names nothing gives the uid listed for it (0 when none). *byList = 1 when the list answered. */
inline unsigned int MarkUid(int handNamesObj, unsigned int liveUid, unsigned int listedUid, int* byList)
{
    *byList = 0;
    if (handNamesObj != 0) return liveUid;
    if (listedUid != 0) *byList = 1;
    return listedUid;
}

const int kQueued = 0;          /* waits for the next walk */
const int kQueuedAlready = 1;   /* waits already (or uid 0): nothing added */
const int kQueueFull = 2;       /* no room: refused, counted */

inline int QueuePush(std::vector<unsigned int>* q, unsigned int uid)
{
    if (uid == 0) return kQueuedAlready;
    for (size_t i = 0; i < q->size(); ++i) if ((*q)[i] == uid) return kQueuedAlready;
    if ((int)q->size() >= kQueueCap) return kQueueFull;
    q->push_back(uid);
    return kQueued;
}

const int kRepointTries = 5;   /* walks a uid gets while a reason to try again stays (its new body's hand would not read, or an item's
                                  old character hand still names a live body); the last one gives it up */
const int kTryAgain = 0;       /* waits for the next walk */
const int kGiveUp = 1;         /* given up: one line, counted */

/* tries = the walks this uid has had with a reason to try again, this one counted */
inline int RepointRetry(int tries) { return tries < kRepointTries ? kTryAgain : kGiveUp; }

/* THE WALK WAITS WHILE AN AREA LOADS. loadField = the zone manager's loading field (ZoneManager+0x1681D8): 0 no load, 1..5 the steps
   of a batch of area loads (the engine's resource thread builds the new area's buildings and boxes during the batch), -1 unreadable.
   Only a read 0 walks; anything else holds the waiting uids queued until a later tick reads 0 (an unreadable field is taken as loading,
   as the area report takes it). */
const int kWalkHold = 0;       /* the queue is left as it is */
const int kWalkNow = 1;        /* the queue is walked now */
inline int RepointWalkGate(int loadField) { return loadField == 0 ? kWalkNow : kWalkHold; }

/* an old hand of a waiting uid, and the hand of that uid's new body it moves to */
struct Swap
{
    unsigned int uid;
    unsigned int w5[5];
    Swap() : uid(0) { for (int i = 0; i < 5; ++i) w5[i] = 0; }
};

/* 1 = the item's mark moves to (*out)->w5: its hand is listed as an old hand of a waiting uid, names nothing now, and the new hand is a
   usable hand of the same type */
inline int RepointPick(const unsigned int* itemW5, int handNamesObj, const std::map<Key, Swap>& swaps, const Swap** out)
{
    *out = 0;
    if (handNamesObj != 0 || !HandUsable(itemW5)) return 0;
    std::map<Key, Swap>::const_iterator it = swaps.find(KeyOf(itemW5));
    if (it == swaps.end() || it->second.w5[0] != itemW5[0] || !HandUsable(it->second.w5)) return 0;
    *out = &it->second;
    return 1;
}

/* an item left alone only because its old character hand still names a live body (that body is not destroyed yet): the uid whose walk
   is tried again, 0 otherwise. A squad hand naming a live squad is not waited for - an old squad lives on with its other members. */
inline unsigned int LiveSkipUid(const unsigned int* itemW5, int handNamesObj, const std::map<Key, Swap>& swaps)
{
    if (handNamesObj == 0 || !HandUsable(itemW5) || itemW5[0] != coopmark::kHandTypeCharacter) return 0;
    std::map<Key, Swap>::const_iterator it = swaps.find(KeyOf(itemW5));
    return it == swaps.end() ? 0u : it->second.uid;
}

/* T-1575 (thief marks): THE THIEF'S OWN SQUAD RECORD NAMES EVERY ROBBED PERSON BY UID. The engine saves a stolen mark as the robbed
   body's raw hand words, which name nothing in a later launch, and the list above is emptied with the world. So at every own write of a
   squad record the plugin puts beside the members' uid list one string field (ownrec.h kRecThiefMarksKey) holding, for every stolen mark
   its members' items carry whose hand the list names, the five hand words and the uid the list gives them (AddPair, EncodePairs). When
   the records are taken back before the next load, those pairs go into the list (DecodePairs, NoteRecordPairs) - a hand listed already
   under another uid keeps that uid (a live body's listing stands) - so the translate finds the uid and the re-point walk moves the mark
   once that uid's body is registered here. A record written before this field reads as none: its marks load as before. */
const int kRecPairCap = 1024;   /* pairs one record carries; one more is left out, counted */
struct Pair
{
    unsigned int w5[5];
    unsigned int uid;
    Pair() : uid(0) { for (int i = 0; i < 5; ++i) w5[i] = 0; }
    Pair(const unsigned int* w, unsigned int u) : uid(u) { for (int i = 0; i < 5; ++i) w5[i] = w[i]; }
};
const int kPairAdded = 0;      /* a new pair */
const int kPairSame = 1;       /* that hand is in the list already: the first pair stays */
const int kPairFull = 2;       /* kRecPairCap pairs already: left out */
const int kPairUnusable = 3;   /* not a character or squad hand naming someone, or uid 0 */
inline int AddPair(std::vector<Pair>* v, const unsigned int* w5, unsigned int uid)
{
    if (uid == 0 || !HandUsable(w5)) return kPairUnusable;
    const Key k = KeyOf(w5);
    for (size_t i = 0; i < v->size(); ++i) if (KeyOf((*v)[i].w5) == k) return kPairSame;
    if ((int)v->size() >= kRecPairCap) return kPairFull;
    v->push_back(Pair(w5, uid));
    return kPairAdded;
}
/* the field's text: "v1;" then "<type>.<container>.<stamp>.<index>.<serial>=<uid>" per pair, comma separated, in decimal */
inline std::string EncodePairs(const std::vector<Pair>& v)
{
    std::string s("v1;");
    for (size_t i = 0; i < v.size(); ++i)
    {
        if (i != 0) s += ',';
        for (int k = 0; k < 6; ++k)
        {
            const unsigned int x = k < 5 ? v[i].w5[k] : v[i].uid;
            char b[12]; int n = 0; unsigned int y = x;
            do { b[n++] = (char)('0' + y % 10u); y /= 10u; } while (y != 0 && n < 11);
            if (k != 0) s += (k == 5 ? '=' : '.');
            while (n > 0) s += b[--n];
        }
    }
    return s;
}
/* one decimal number at s[*at], up to 4294967295; *at moves past it. false: no digit, or too big */
inline bool PairNum(const std::string& s, size_t* at, unsigned int* out)
{
    unsigned long long x = 0; size_t i = *at;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9' && i - *at < 11) { x = x * 10ull + (unsigned long long)(s[i] - '0'); ++i; }
    if (i == *at || x > 0xFFFFFFFFull || (i < s.size() && s[i] >= '0' && s[i] <= '9')) return false;
    *out = (unsigned int)x; *at = i;
    return true;
}
/* the field's text back to pairs. false (out empty): another version, a malformed pair, a pair with uid 0 or a hand that names nobody,
   a repeated hand, or more than kRecPairCap pairs - the whole field is refused, as a slave block is */
inline bool DecodePairs(const std::string& s, std::vector<Pair>* out)
{
    out->clear();
    if (s.size() < 3 || s.compare(0, 3, "v1;") != 0) return false;
    size_t at = 3;
    while (at < s.size())
    {
        unsigned int w[5], uid = 0;
        for (int k = 0; k < 5; ++k)
        {
            if (!PairNum(s, &at, &w[k])) { out->clear(); return false; }
            const char want = k < 4 ? '.' : '=';
            if (at >= s.size() || s[at] != want) { out->clear(); return false; }
            ++at;
        }
        if (!PairNum(s, &at, &uid)) { out->clear(); return false; }
        if (AddPair(out, w, uid) != kPairAdded) { out->clear(); return false; }
        if (at < s.size())
        {
            if (s[at] != ',' || at + 1 >= s.size()) { out->clear(); return false; }
            ++at;
        }
    }
    return true;
}
/* the uid a write pairs with an item's mark: the list's (memory wins), else the uid the record's current field pairs with that hand - a
   load that did not read the records back (or a record that did not read) leaves the list without it, and the mark is still on the item,
   so its pair stays; a pair whose mark no item carries any more is not asked for and drops out. 0: neither names it. */
inline unsigned int WriteUid(unsigned int listed, const std::vector<Pair>& prior, const unsigned int* w5)
{
    if (listed != 0 || !HandUsable(w5)) return listed;
    const Key k = KeyOf(w5);
    for (size_t i = 0; i < prior.size(); ++i) if (KeyOf(prior[i].w5) == k) return prior[i].uid;
    return 0;
}
/* the pairs of the taken records into the list; a hand listed under another uid keeps it (Note without overwrite - a body registered
   here names its own hand). *uids: each uid a pair is now listed for, once. */
struct RecNoted { long long noted, same, kept, full, unusable; RecNoted() : noted(0), same(0), kept(0), full(0), unusable(0) {} };
inline void NoteRecordPairs(Registry* r, const std::vector<Pair>& v, RecNoted* n, std::vector<unsigned int>* uids)
{
    std::set<unsigned int> seen(uids->begin(), uids->end());
    for (size_t i = 0; i < v.size(); ++i)
    {
        const int d = r->Note(v[i].w5, v[i].uid, false);
        if (d == kNoted) ++n->noted;
        else if (d == kSame) ++n->same;
        else if (d == kKept) ++n->kept;
        else if (d == kFull) ++n->full;
        else ++n->unusable;
        if ((d == kNoted || d == kSame) && seen.insert(v[i].uid).second) uids->push_back(v[i].uid);
    }
}

}   /* namespace ownreg */

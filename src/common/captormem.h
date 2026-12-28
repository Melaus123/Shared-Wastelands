/* src/common/captormem.h - WHO CAGED A PRISONER, AS THE ENGINE REMEMBERS IT, ON EVERY GAME.
 *
 * A squad's long-term memory (ActivePlatoon +0x98) is a tree of entries: a key of five numbers and a set of tags, one bit each (bit 5:
 * "my captor"). Asked about a person, the engine's key (0x670DB0) is 1, 999, 999, 0, 0 for every character of the game's OWN player and
 * 1, <two numbers of the person's squad>, 0, 0 for everybody else; two other builders (0x673870, 0x673AC0), used when the one who
 * remembers belongs to a player's faction, take the five numbers of the other character's own handle. So an entry means something on the
 * game that wrote it only, and another player's captor is known by the one squad that did the caging.
 *
 * THE SLOT ENTRY: 1, 999, 999, <world slot + 1>, 0 - one entry per player, the same on every game of one world. It is a list of facts in
 * the squad's memory; the mod writes its tags again under the engine's own key, through the engine's own writer, for the character
 * concerned. The own player's entry on a game IS the engine's 1, 999, 999, 0, 0.
 *
 * WHAT IS BELIEVED: a memory goes with an engine save, also into another shared world, where the slot numbers are other players. So a slot
 * entry met in a memory is never believed (SlotBelieved); the players a squad remembers are those its record of THIS world names, those this
 * game was told of or read since the world was loaded, and the own player by the engine's own entry.
 *
 * THE RECORD TEXT (ownrec.h kRecCaptorsKey, one string field of the squad record): "v1;" then "<slot>:<tags>;" for each player. Only the
 * captor bit travels. A record without the field says nothing; a text that does not read is taken as none.
 *
 * THE RING: the engine's writer may run on any thread, so the hook notes (prisoner uid, captor uid) as one 64-bit number in a small fixed
 * ring with interlocked writes; the main thread reads the newest note about a prisoner when it tells the prisoner's game of the caging.
 *
 * Pure: no engine memory. C++03 (VS2010 v100). The offline suite runs the same code.
 */
#pragma once

#include <cstddef>
#include <cstdio>
#include <map>
#include <string>

extern "C" long long _InterlockedCompareExchange64(long long volatile* Destination, long long Exchange, long long Comparand);
extern "C" long _InterlockedIncrement(long volatile* Addend);
#pragma intrinsic(_InterlockedCompareExchange64, _InterlockedIncrement)

namespace captormem {

const int kTagCaptor = 5;                          /* CharacterPerceptionTags_LongTerm: "my captor" */
const unsigned int kTravelMask = 1u << kTagCaptor;   /* the only tag that is told, kept in a record or written again */
const int kKeyType = 1;
const unsigned int kKeyMark = 999;
const int kSlotMax = 9999;                         /* a world slot above it is not believed */

struct Key
{
    int type; unsigned int a, b, c, d;
    Key() : type(0), a(0), b(0), c(0), d(0) {}
    Key(int t, unsigned int x, unsigned int y, unsigned int z, unsigned int w) : type(t), a(x), b(y), c(z), d(w) {}
};
inline bool KeySame(const Key& x, const Key& y) { return x.type == y.type && x.a == y.a && x.b == y.b && x.c == y.c && x.d == y.d; }
inline bool SlotOk(int slot) { return slot >= 0 && slot <= kSlotMax; }
/* the engine's key for every character of the game's own player */
inline Key OwnPlayerKey() { return Key(kKeyType, kKeyMark, kKeyMark, 0, 0); }
/* where a game of slot `mySlot` keeps what it knows of the player `slot`: its own player under the engine's key, any other in the slot entry */
inline Key KeyOfSlot(int slot, int mySlot) { return slot == mySlot ? OwnPlayerKey() : Key(kKeyType, kKeyMark, kKeyMark, (unsigned int)slot + 1u, 0); }
/* the player a key names on a game of slot `mySlot`; -1: no player's entry (a squad's own, or this game has no slot yet) */
inline int SlotOfKey(const Key& k, int mySlot)
{
    if (k.type != kKeyType || k.a != kKeyMark || k.b != kKeyMark || k.d != 0) return -1;
    if (k.c == 0) return SlotOk(mySlot) ? mySlot : -1;
    return k.c <= (unsigned int)kSlotMax + 1u ? (int)(k.c - 1u) : -1;
}

/* the player an entry found in a memory names BY ITSELF: this game's own, by the engine's own entry; -1 for every other key - a slot entry may
   have come with a save from another world */
inline int SlotBelieved(const Key& k, int mySlot) { return KeySame(k, OwnPlayerKey()) ? SlotOfKey(k, mySlot) : -1; }

/* world slot -> the tags that travel */
typedef std::map<int, unsigned int> Slots;
/* one more fact; false: nothing new in it */
inline bool SlotsAdd(Slots* s, int slot, unsigned int tags)
{
    tags &= kTravelMask;
    if (!SlotOk(slot) || tags == 0) return false;
    unsigned int& t = (*s)[slot];
    if ((t & tags) == tags) return false;
    t |= tags;
    return true;
}
inline int SlotsMerge(Slots* s, const Slots& from)
{
    int n = 0;
    for (Slots::const_iterator i = from.begin(); i != from.end(); ++i) if (SlotsAdd(s, i->first, i->second)) ++n;
    return n;
}
inline std::string Encode(const Slots& s)   /* "" when there is nothing to say: no field is written */
{
    std::string out;
    for (Slots::const_iterator i = s.begin(); i != s.end(); ++i)
    {
        if (!SlotOk(i->first) || (i->second & kTravelMask) == 0) continue;
        char b[40];
        std::sprintf(b, "%d:%u;", i->first, i->second & kTravelMask);
        out += b;
    }
    return out.empty() ? out : "v1;" + out;
}
/* false (*out empty): not this text's shape. A tag that does not travel is dropped, with its entry when nothing else is in it. */
inline bool Decode(const std::string& t, Slots* out)
{
    out->clear();
    if (t.compare(0, 3, "v1;") != 0) return false;
    Slots s;
    size_t at = 3;
    while (at < t.size())
    {
        unsigned int v[2] = { 0, 0 };
        for (int k = 0; k < 2; ++k)
        {
            int n = 0;
            for (; at < t.size() && t[at] >= '0' && t[at] <= '9' && n < 9; ++at, ++n) v[k] = v[k] * 10u + (unsigned int)(t[at] - '0');
            if (n == 0 || at >= t.size() || t[at] != (k == 0 ? ':' : ';')) return false;
            ++at;
        }
        if (v[0] > (unsigned int)kSlotMax) return false;
        (void)SlotsAdd(&s, (int)v[0], v[1]);
    }
    out->swap(s);
    return true;
}

/* ---- the ring ---- */
const int kRingCap = 32;   /* a power of two */
struct Ring
{
    volatile long long at[kRingCap];   /* prisoner uid << 32 | captor uid (0: somebody no game replicates); 0 empty */
    volatile long next;
};   /* a file-scope object: zeroed before any code runs */
inline long long RingRead(volatile long long* p) { return _InterlockedCompareExchange64(p, 0, 0); }
/* ANY THREAD */
inline void RingNote(Ring* r, unsigned int prisoner, unsigned int captor)
{
    if (prisoner == 0) return;
    const long long v = (long long)(((unsigned long long)prisoner << 32) | captor);
    volatile long long* const p = &r->at[(unsigned long)(_InterlockedIncrement(&r->next) - 1) & (kRingCap - 1)];
    long long old = RingRead(p);
    for (;;)
    {
        const long long was = _InterlockedCompareExchange64(p, v, old);
        if (was == old) return;
        old = was;
    }
}
/* MAIN THREAD: the newest note about `prisoner`: 1 noted (*captor, 0 = nobody replicated), 0 none. forget: every note about him is taken out */
inline int RingNewest(Ring* r, unsigned int prisoner, unsigned int* captor, bool forget)
{
    *captor = 0;
    if (prisoner == 0) return 0;
    int got = 0;
    const unsigned long next = (unsigned long)r->next;
    for (int k = 1; k <= kRingCap; ++k)
    {
        volatile long long* const p = &r->at[(next - (unsigned long)k) & (kRingCap - 1)];
        const long long v = RingRead(p);
        if ((unsigned int)((unsigned long long)v >> 32) != prisoner) continue;
        if (got == 0) { got = 1; *captor = (unsigned int)((unsigned long long)v & 0xFFFFFFFFull); }
        if (!forget) return got;
        (void)_InterlockedCompareExchange64(p, 0, v);
    }
    return got;
}
inline void RingClear(Ring* r)
{
    for (int k = 0; k < kRingCap; ++k)
    {
        const long long v = RingRead(&r->at[k]);
        (void)_InterlockedCompareExchange64(&r->at[k], 0, v);
    }
}

/* ---- the caging game: the message ---- */
/* the engine writes the memory after it sets the cage: a scan that sees the cage and no captor lets one more scan pass before it sends */
inline bool SendWaits(unsigned int captor, bool waited) { return captor == 0 && !waited; }
/* cagings told with a captor, and without one still: a later send that brings him moves the caging over */
struct SendTally
{
    long long with, without;
    SendTally() : with(0), without(0) {}
    void Sent(bool captor, bool again)
    {
        if (captor) { ++with; if (again) --without; }
        else if (!again) ++without;
    }
};

/* ---- the prisoner's own game: is the captor a caging message names believed? ---- */
const int kCaptorOk = 0, kCaptorNone = 1, kCaptorSelf = 2, kCaptorNotSenders = 3;
inline int CaptorDecide(unsigned int prisoner, unsigned int captor, bool ownedBySender)
{
    if (captor == 0) return kCaptorNone;
    if (captor == prisoner) return kCaptorSelf;
    return ownedBySender ? kCaptorOk : kCaptorNotSenders;
}
/* what is written of an accepted captor now. bodyClass: his copy here - 1 a player's character, 0 nobody's player (a guard), -1 unreadable, -2 no
   copy here; knownPlayers: this game knows the number as a player's character without a body; slot: the world slot of the game that runs him.
   The slot entry needs no body, only that he is a player's character. *slotOut -1: no slot entry */
const int kWriteBoth = 0, kWriteSlotNow = 1, kWriteWaits = 2;   /* 1: the engine's own entry follows when a character of that player appears; 2: nothing yet - his copy is waited for */
const unsigned long kCaptorWaitMs = 300000;
inline int CaptorWriteStep(int bodyClass, bool knownPlayers, int slot, int* slotOut)
{
    const bool players = bodyClass == 1 || (bodyClass == -2 && knownPlayers);
    *slotOut = (players && SlotOk(slot)) ? slot : -1;
    if (bodyClass != -2) return kWriteBoth;
    return *slotOut >= 0 ? kWriteSlotNow : kWriteWaits;
}
/* one of the squad's people comes to stand in another squad: do the captors the old squad remembers go with him? The engine's own move
   (0x5CDA50) copies the memory into the new squad (memoryCopied). The split of the caged and carried (0x79B620) copies nothing: a caging
   gives him the new squad first and the captor is written there after it, so what a squad of several remembers is not about him. A person
   alone in a squad the game keeps is not split at all (its keep answer and count == 1): when the split does take him, at a wake here, he
   leaves the squad he would have kept, and what it remembers is his. others: the people of the old squad besides him, -1 not known */
inline bool CaptorsGo(bool memoryCopied, int others) { return memoryCopied || others == 0; }
/* a split that took `left` people out of a squad and left `stay` in it: how many others the squad still had when it came to number `i` of
   them (they are taken one by one, in the squad's own order) */
inline int OthersAtSplit(int i, int left, int stay) { return (i < 0 || i >= left || stay < 0) ? -1 : stay + left - 1 - i; }
inline const char* CaptorWhy(int d)
{
    switch (d)
    {
        case kCaptorOk:         return "accepted";
        case kCaptorNone:       return "the message names no captor";
        case kCaptorSelf:       return "the prisoner himself is named";
        case kCaptorNotSenders: return "the captor is not run by the game that sent it";
    }
    return "?";
}

}   /* namespace captormem */

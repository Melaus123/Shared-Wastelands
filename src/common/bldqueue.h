/* src/common/bldqueue.h - THE BUILDING EVENTS WAITING FOR THE MAIN THREAD.
 *
 * The engine's building calls (work done, taken apart, ruined, hit, removed) are noted where they happen, some on the engine's AI
 * worker threads, and handled once per tick on the main thread. The events are not worth the same: the work on a piece is said again
 * and again and only its last state counts, while a take-down, a ruin, a removal and a hit are said once and nothing says them again.
 *
 * So the list has no fixed number of places. The work on one piece takes one entry until something else happens to that piece
 * (CanFold: the newest entry of the same piece, the same flags - the last values stand), and every event that is said once gets its own
 * entry, in the order it came. The list is emptied every tick, so what bounds its memory is one entry per piece worked on plus one per
 * real take-down, ruin, removal, hit and door change between two ticks. An event that changes nothing (LogOnly) is left out while
 * kLogOnlyMax of them wait; any other event is lost only when the process has no memory left.
 *
 * No lock and no engine memory here: the caller holds its own lock around Push and Take. An entry is one malloc: the C runtime's heap
 * takes no other lock while it holds its own, so a push is safe under an engine lock. E is a plain record (no destructor runs) with the
 * fields used below. C++03; the offline suite runs the same code.
 */
#pragma once

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <new>

namespace bldq {

const int kKindProgress = 1, kKindDismantle = 2, kKindDestroy = 3, kKindLogOnly = 11, kKindRemoved = 12;   /* build.cpp BdEvent::kind */
const unsigned int kBuckets = 1024u;
const unsigned int kLogOnlyMax = 512u;
enum { kPushNoMemory = -1, kPushLeftOut = 0, kPushAdded = 1, kPushFolded = 2 };

/* 1 = the main thread does nothing with it but count or log it: a dropped blow's line, a removal that is not for good, and work,
   taking apart or a ruin whose piece has no key (nothing can be found by it) */
template <class E> inline int LogOnly(const E& e)
{
    if (e.kind == kKindLogOnly) return 1;
    if (e.kind == kKindRemoved) return (e.amount > 0.5f) ? 0 : 1;
    return (e.kind >= kKindProgress && e.kind <= kKindDestroy && e.keyOk == 0) ? 1 : 0;
}
/* 1 = `e` only brings the waiting entry `q` (the newest of the same piece) up to date: work, or a step of taking apart that did not end
   the piece, with every flag as it was. A flag that changed keeps both entries: the main thread acts on the change itself. */
template <class E> inline int CanFold(const E& q, const E& e)
{
    if (q.kind != e.kind || q.keyOk == 0 || e.keyOk == 0 || q.stateOk == 0 || e.stateOk == 0) return 0;
    if (e.kind == kKindDismantle) { if (q.dismantled != 0 || e.dismantled != 0 || q.dismBefore != e.dismBefore) return 0; }
    else if (e.kind != kKindProgress) return 0;
    return (q.self == e.self && q.recApply == e.recApply && q.complete == e.complete && q.dismantled == e.dismantled
            && q.destroyed == e.destroyed && q.broken == e.broken) ? 1 : 0;
}
/* The later reading (seq) stands; what the main thread asks of the whole stretch is kept: that some call did work (amount not 0), that a
   copy's materials are to be measured (harvest), and the last materials that could be read. */
template <class E> inline void Fold(E* q, const E& e)
{
    const E was = *q;
    const E& late = (e.seq < was.seq) ? was : e;
    const E& early = (e.seq < was.seq) ? e : was;
    *q = late;
    if (late.amount == 0.0f) q->amount = early.amount;
    if (early.harvest != 0) q->harvest = early.harvest;
    if (late.nMats < 0) { q->nMats = early.nMats; std::memcpy(q->mats, early.mats, sizeof q->mats); }
}

template <class E> struct Node
{
    E e;
    Node* next;     /* the next in arrival order */
    Node* older;    /* the next older entry in the same bucket */
    explicit Node(const E& v) : e(v), next(0), older(0) {}
};
/* No constructor: a queue with static storage is empty before any code runs. Any other is emptied by Clear first. */
template <class E> struct Queue
{
    Node<E>* head;
    Node<E>* tail;
    Node<E>* bucket[kBuckets];
    unsigned int waiting, logOnly;

    void Clear() { head = 0; tail = 0; waiting = 0; logOnly = 0; for (unsigned int i = 0; i < kBuckets; ++i) bucket[i] = 0; }
    static unsigned int BucketOf(const char* key)
    {
        unsigned int h = 2166136261u;
        for (; *key != 0; ++key) h = (h ^ (unsigned char)*key) * 16777619u;
        return h % kBuckets;
    }
    int Push(const E& e)
    {
        const int lo = LogOnly(e);
        if (lo != 0 && logOnly >= kLogOnlyMax) return kPushLeftOut;
        const unsigned int b = (e.keyOk != 0) ? BucketOf(e.key) : 0u;
        if (e.keyOk != 0)
        {   /* a bucket lists its newest entry first, so the first one of this key is the piece's newest */
            Node<E>* q = bucket[b];
            while (q != 0 && std::strcmp(q->e.key, e.key) != 0) q = q->older;
            if (q != 0 && CanFold(q->e, e) != 0) { Fold(&q->e, e); return kPushFolded; }
        }
        void* mem = std::malloc(sizeof(Node<E>));
        if (mem == 0) return kPushNoMemory;
        Node<E>* n = new (mem) Node<E>(e);
        if (tail != 0) tail->next = n; else head = n;
        tail = n;
        if (e.keyOk != 0) { n->older = bucket[b]; bucket[b] = n; }
        ++waiting;
        if (lo != 0) ++logOnly;
        return kPushAdded;
    }
    /* The whole list, oldest first; the queue is empty again. The caller ends every entry with Free. */
    Node<E>* Take()
    {
        Node<E>* h = head;
        if (h != 0) Clear();
        return h;
    }
    static Node<E>* Free(Node<E>* n) { Node<E>* next = n->next; std::free(n); return next; }   /* the one after it */
};

}   /* namespace bldq */

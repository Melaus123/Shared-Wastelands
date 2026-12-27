#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>
/* T-948 b (run T1505, Confirmed): another game's characters (copies) arrive on this game in ONE squad, as their own game has them;
   two engine roads then split them into new squads numbered as this game's own. The pure decisions of the two hooks
   (store.cpp detour_sqSplit / detour_sqMove); the offline suite tests them.
     SplitDecide - ActivePlatoon::_putTheSpecialCharactersInNewSquads 0x79B620: skipped only when the squad has members, every
       one of them was read and every one is a copy; a squad with any own or unread member, an unsure answer, or no members
       runs the engine's original.
     MoveDecide - Character::moveToNewSquad 0x5CDA50: a copy is refused unless the mod's own deliberate move is running on
       this thread (the pass depth); an own character, a character the mod does not know, or an unsure answer runs the
       original. copyTest: 1 copy, 0 not a copy, -1 unsure (treated as this game's own). */
namespace sqsplit {

const int kSplitRun = 0, kSplitSkip = 1;
const int kMoveRun = 0, kMoveRefuse = 1, kMovePass = 2;

/* members: the count read (-1 = unreadable); copies: members whose copy test answered 1; unsure: members whose test answered -1 */
inline int SplitDecide(int members, int copies, int unsure)
{
    return (members > 0 && unsure == 0 && copies == members) ? kSplitSkip : kSplitRun;
}

inline int MoveDecide(int copyTest, int passDepth)
{
    if (copyTest != 1) return kMoveRun;
    return passDepth > 0 ? kMovePass : kMoveRefuse;
}

/* THE SPLIT'S WRITE (store.cpp SqSplitNote / SqSplitDrainTick, HbSplitAhead). When the engine puts some of a squad's people into new
   squads (either road above, for this game's own people), the old squad is written first, ahead of the queue's 2 s deadline, and each
   new squad is filed with the heartbeat and waits (SplitWaits below) until the world server has stored that write of the old squad, or
   the old squad's write will not come; then it is written ahead of the queue. When this game does not write the old squad, the new
   squad is written at once. The world server keeps a person the old squad's write drops (personrec.h KeepAwayList: kept away, his
   stored part kept) until a stored record lists him present (PersonIndex::Put), so no person is in no stored record whichever write
   lands first. The member-set change the death watch sees stays the backstop. */

/* THE NEW SQUADS WAITING FOR THEIR OLD SQUAD'S WRITE (T-1552 review folds 1-3). A new squad (its Platoon address) waits for the old
   squad (its address and its id at the split) and the stamp of this game's last write of it before the split (after). Every event
   that ends the wait releases the new squads it names (out, in key order), each released once:
     Echo    - the world server stored this game's FULL write of the old squad made after the split (T3558): the old squad's first
               full write after the split - the heartbeat's or its sleep write, made from the live squad, so without the moved people -
               records its stamp in the wait (Wrote: fullAt); the echo of exactly that stamp releases, and so does the echo of a later
               full write (full 1: not a position note's - recordbuild.h PosNotes), which lists the live squad too (the recorded one
               re-sent newer at a relink, or a held sleep write's record written again). A position note's echo (no member list: the
               stored record still lists the moved people) never releases, nor an echo of a write before the recorded one, nor any echo
               while no full write was recorded. A full write's stamp is above every position stamp of its record sent before it, and
               a position stamp above the last full write's (squadevent.h WholeStampAbovePos / MovePosStamp), so the two never share a
               stamp. hasStamp 0 (a server that sends no stamp): released - the write cannot be told from a later one, and a wait
               nothing else would end is worse than the order lost.
     Refused - this game's write of the old squad's id refused by the world server.
     OldEnded- the old squad's heartbeat visit ended without a send (emptied, another game's, deleted, unchanged, a failed save or
               send), it went to another game, or it was forgotten: no write of it from this game is coming for this split. A visit
               deferred on its real size or held for its people's uids (UkWriteHold) is not an end: its write still comes. No other
               hold stops that write: a person it drops stays on the world server's stored list, away (personrec.h KeepAwayList).
     Forget  - a squad forgotten: as a new squad its entry goes (nothing released); as an old squad, OldEnded.
     Detach  - the old squad put to sleep: its sleep write is its write after the split, so its new squads stop waiting on its address
               (its forget releases nothing) and wait on its id alone - released by that write's stored echo (Echo), a refusal of it
               (Refused), or, when the sleep road sends no write, by Refused at the road's end (store.cpp SqSplitSleepEnd). *ids = the
               old squad ids they wait on.
     Sleep   - a NEW squad that waits, put to sleep or forgotten while its own held sleep write is kept (store.cpp SqSplitNewSleep,
               SqSplitForget): its waits move from its address to its record id (Slept) - its forget drops nothing - and its sleep write
               is held (its record kept) until the same releases end them (Echo / Refused / OldEnded), then sent (outSlept gets the id).
               DropSlept - its sleep road sent no write and none is held: nothing to order, the waits go. Wake - woken from its record
               while it waits: the waits move back to its address, so its awake write waits too (its held sleep write still goes first).
   A new squad may wait on more than one old squad (people of another squad joined it, or it was split again into): it is released once
   its LAST wait ends - each new squad released once. Address compares only; nothing read through. */
struct SplitWait { void* oldSq; std::string oldId; long long after; long long fullAt; SplitWait() : oldSq(0), after(0), fullAt(0) {} };   /* fullAt: the stamp of the old squad's first full write after the split (0 = none yet) */
class SplitWaits
{
public:
    void Add(void* newSq, void* oldSq, const std::string& oldId, long long after, long long fullAt = 0)
    {
        if (newSq == 0) return;
        for (std::multimap<void*, SplitWait>::iterator it = m_.lower_bound(newSq); it != m_.end() && it->first == newSq; ++it)
            if (it->second.oldSq == oldSq && it->second.oldId == oldId)
            {   /* split into again: a full write recorded before this later split still lists its people - a later one is waited for */
                if (after > it->second.after) { it->second.after = after; if (it->second.fullAt <= after) it->second.fullAt = 0; }
                if (it->second.fullAt == 0 && fullAt > it->second.after) it->second.fullAt = fullAt;
                return;
            }
        SplitWait w; w.oldSq = oldSq; w.oldId = oldId; w.after = after; w.fullAt = fullAt > after ? fullAt : 0;
        m_.insert(std::make_pair(newSq, w));
    }
    /* T3558: the old squad's full write (its live members) sent at stamp - the first after the split is recorded in each wait on it that
       has none yet: on its address (oldSq) or, asleep, its id alone (oldSq 0 in the wait); the id compared too. The count recorded */
    int Wrote(void* oldSq, const std::string& oldId, long long stamp)
    {
        if (oldId.empty() || stamp <= 0) return 0;
        return WroteIn(m_, oldSq, oldId, stamp) + WroteIn(s_, oldSq, oldId, stamp);
    }
    int Waits(void* newSq) const { return m_.count(newSq) != 0 ? 1 : 0; }
    int SleptWaits(const std::string& newId) const { return s_.count(newId) != 0 ? 1 : 0; }
    size_t Size() const { return m_.size() + s_.size(); }
    /* full: 1 = the echo of a full write, 0 = a position note's (recordbuild.h PosNotes took it) */
    int Echo(const std::string& oldId, int hasStamp, long long stamp, std::vector<void*>* out, std::vector<std::string>* outSlept = 0, int full = 1)
    {
        Match p; p.id = &oldId; p.hasStamp = hasStamp; p.stamp = stamp; p.full = full;
        return Drop(m_, p, out) + Drop(s_, p, outSlept);
    }
    int Refused(const std::string& oldId, std::vector<void*>* out, std::vector<std::string>* outSlept = 0) { return Echo(oldId, 0, 0, out, outSlept); }
    int OldEnded(void* oldSq, std::vector<void*>* out, std::vector<std::string>* outSlept = 0)
    {
        if (oldSq == 0) return 0;
        Match p; p.sq = oldSq;
        return Drop(m_, p, out) + Drop(s_, p, outSlept);
    }
    int Detach(void* oldSq, std::set<std::string>* ids)
    {
        if (oldSq == 0) return 0;
        return DetachIn(m_, oldSq, ids) + DetachIn(s_, oldSq, ids);
    }
    int Forget(void* sq, std::vector<void*>* out, std::vector<std::string>* outSlept = 0)
    {
        m_.erase(sq);   /* as a new squad: its wait goes with it (a squad with a held sleep write was moved to Slept first) */
        return OldEnded(sq, out, outSlept);
    }
    int Sleep(void* newSq, const std::string& newId)
    {
        if (newSq == 0 || newId.empty()) return 0;
        int n = 0;
        std::multimap<void*, SplitWait>::iterator it = m_.lower_bound(newSq);
        while (it != m_.end() && it->first == newSq) { s_.insert(std::make_pair(newId, it->second)); m_.erase(it++); ++n; }
        return n;
    }
    int DropSlept(const std::string& newId) { return (int)s_.erase(newId); }
    int Wake(const std::string& newId, void* newSq)
    {
        if (newSq == 0 || newId.empty()) return 0;
        int n = 0;
        std::multimap<std::string, SplitWait>::iterator it = s_.lower_bound(newId);
        while (it != s_.end() && it->first == newId) { Add(newSq, it->second.oldSq, it->second.oldId, it->second.after, it->second.fullAt); s_.erase(it++); ++n; }
        return n;
    }
    /* T-1552 review 2 fold 1: the old squad's write after the split was taken by the grant hold and dropped there (store.cpp GrantHoldDrop):
       no write of oldId is coming - the waits on its id alone (an old squad asleep, Detach) go; a wait on a live address is left to that
       squad's own visit (OldEnded) */
    int Lost(const std::string& oldId, std::vector<void*>* out, std::vector<std::string>* outSlept = 0)
    {
        Match p; p.id = &oldId; p.idOnly = 1;
        return Drop(m_, p, out) + Drop(s_, p, outSlept);
    }
    /* fold 1: a new link's re-push has run (store.cpp StoreRepushUpTick) - an echo of a write on the last link never comes. The waits on an
       id alone whose write is still coming (re-pushed on this link, or itself a held sleep write sent at its own release: stillComing)
       stay; every other id-only wait goes */
    int Relink(const std::set<std::string>& stillComing, std::vector<void*>* out, std::vector<std::string>* outSlept = 0)
    {
        Match p; p.keep = &stillComing; p.idOnly = 1;
        return Drop(m_, p, out) + Drop(s_, p, outSlept);
    }
    /* fold 3: the one gate every awake write passes (store.cpp HbPublishOne / the queue): a squad woken by any road while its waits sit on
       its record id (asleep with a held sleep write) takes them back to its address first, so its awake write waits too */
    int PublishWaits(void* sq, const std::string& id)
    {
        if (m_.empty() && s_.empty()) return 0;
        if (!id.empty() && s_.count(id) != 0) (void)Wake(id, sq);
        return Waits(sq);
    }
    /* fold 4: does the old squad's chain of waits (fromSq / fromId: what it waits on, what those wait on, ...) already reach the new squad
       (toSq or toId)? Then a wait of the new squad on it would close a loop that nothing ends: the wait is not added (the new squad is
       written ahead; the old squad still waits for it). Address and id compares only */
    int Reaches(void* fromSq, const std::string& fromId, void* toSq, const std::string& toId) const
    {
        std::vector<std::pair<void*, std::string> > todo(1, std::make_pair(fromSq, fromId));
        std::set<void*> seenSq; std::set<std::string> seenId;
        while (!todo.empty())
        {
            const std::pair<void*, std::string> at = todo.back(); todo.pop_back();
            std::vector<const SplitWait*> ws;
            if (at.first != 0 && seenSq.insert(at.first).second)
                for (std::multimap<void*, SplitWait>::const_iterator it = m_.lower_bound(at.first); it != m_.end() && it->first == at.first; ++it) ws.push_back(&it->second);
            if (!at.second.empty() && seenId.insert(at.second).second)
                for (std::multimap<std::string, SplitWait>::const_iterator it = s_.lower_bound(at.second); it != s_.end() && it->first == at.second; ++it) ws.push_back(&it->second);
            for (size_t i = 0; i < ws.size(); ++i)
            {
                if ((toSq != 0 && ws[i]->oldSq == toSq) || (!toId.empty() && ws[i]->oldId == toId)) return 1;
                todo.push_back(std::make_pair(ws[i]->oldSq, ws[i]->oldId));
            }
        }
        return 0;
    }
    void Clear() { m_.clear(); s_.clear(); }
private:
    struct Match
    {
        const std::string* id; int hasStamp; long long stamp; int full; void* sq; int idOnly; const std::set<std::string>* keep;
        Match() : id(0), hasStamp(0), stamp(0), full(1), sq(0), idOnly(0), keep(0) {}
        bool operator()(const SplitWait& w) const
        {
            if (idOnly != 0 && w.oldSq != 0) return false;   /* Lost / Relink: only the waits on an id alone */
            if (keep != 0) return keep->count(w.oldId) == 0;
            if (id == 0) return sq != 0 && w.oldSq == sq;
            if (w.oldId != *id) return false;
            if (hasStamp == 0) return true;
            return w.fullAt != 0 && (stamp == w.fullAt || (full != 0 && stamp > w.fullAt));   /* T3558: the recorded full write's echo, or a later full write's */
        }
    };
    template <class M, class K> static int Drop(M& m, const Match& p, std::vector<K>* out)
    {
        std::vector<K> hit;
        for (typename M::iterator it = m.begin(); it != m.end(); )
        {
            if (!p(it->second)) { ++it; continue; }
            if (hit.empty() || !(hit.back() == it->first)) hit.push_back(it->first);   /* a multimap keeps one squad's waits together */
            m.erase(it++);
        }
        int n = 0;
        for (size_t i = 0; i < hit.size(); ++i) if (m.count(hit[i]) == 0) { if (out != 0) out->push_back(hit[i]); ++n; }   /* its last wait ended */
        return n;
    }
    template <class M> static int WroteIn(M& m, void* oldSq, const std::string& oldId, long long stamp)
    {
        int n = 0;
        for (typename M::iterator it = m.begin(); it != m.end(); ++it)
        {
            SplitWait& w = it->second;
            if (w.oldId != oldId || (w.oldSq != 0 && w.oldSq != oldSq) || w.fullAt != 0 || stamp <= w.after) continue;
            w.fullAt = stamp; ++n;
        }
        return n;
    }
    template <class M> static int DetachIn(M& m, void* oldSq, std::set<std::string>* ids)
    {
        int n = 0;
        for (typename M::iterator it = m.begin(); it != m.end(); ++it)
        {
            if (it->second.oldSq != oldSq) continue;
            it->second.oldSq = 0; ++n;
            if (ids != 0) ids->insert(it->second.oldId);
        }
        return n;
    }
    std::multimap<void*, SplitWait> m_;          /* awake new squads, by address */
    std::multimap<std::string, SplitWait> s_;    /* new squads asleep with a held sleep write, by record id */
};

/* T-1552 review 2 fold 2: a new squad put to sleep while it waits has its sleep write held; its put-away's release (SQUAD_RELEASE) is owed,
   not sent (the world server, with no record of it yet, would drop it). At the held write's release (store.cpp SqSplitSendSlept) the
   release goes AFTER that write, only when the write was sent and the squad is still asleep (a woken squad is run here again). 1 = send */
inline int SleptReleaseNow(int owed, int sent, int asleep)
{
    return (owed != 0 && sent != 0 && asleep != 0) ? 1 : 0;
}

/* T-1552 re-check fold A: a put-away's release is owed (not sent now) while a sleep write of that squad is held for a split - this
   put-away's own (the main road) or an earlier sleep's still held (a squad woken and put away again: the off-thread road writes nothing,
   so the held record is still the newest the world server will get, and the release goes after it). 1 = owed */
inline int PutAwayReleaseOwed(int heldThisSleep, int heldEarlier)
{
    return (heldThisSleep != 0 || heldEarlier != 0) ? 1 : 0;
}

/* T-1552 re-check fold B: the owed release of a held sleep write that was NOT sent (no link, the store off, the record written over),
   the squad still asleep here and not deleted: kept with the outage's releases, sent at the relink after the re-pushed records (that
   record among them when the world server lacks it); a release of an id the world server has no record of is dropped there. 1 = keep */
inline int SleptReleaseKeep(int owed, int sent, int asleep, int deleted)
{
    return (owed != 0 && sent == 0 && asleep != 0 && deleted == 0) ? 1 : 0;
}

/* T-1552 A/B re-check: A SIDE WRITE OF A SQUAD'S RECORD (store.cpp StoreUidKeepLeft - a hire or recruit took a person out of it;
   SbRecordCommit - people placed elsewhere cut out of it) keeps the split order every write of the squad keeps. A new squad of a split
   that still waits for its old squad's stored write gets its record written here but not sent ahead of that write:
     kSideHoldSleep - its sleep write is held for the split (sleepHeld): the record written here becomes the held write (its stamp is
                      the held one), sent at the release after the old squad's write (SqSplitSendSlept) - not ahead of it, and not
                      taken there for a write over the held one (which would leave the held write unsent until a relink).
     kSideHoldAwake - awake and waiting (awakeWaits: the publish gate's own answer, PublishWaits): its next awake write is asked,
                      written even unchanged, and passes that gate - after the old squad's write; the people cut here are not in its
                      live squad, so that write leaves them out too.
     kSideSend      - no wait: sent now. A held sleep write decides first (a woken squad holding both: the held write, cut, goes first) */
const int kSideSend = 0, kSideHoldSleep = 1, kSideHoldAwake = 2;
inline int SideWriteHold(int sleepHeld, int awakeWaits)
{
    if (sleepHeld != 0) return kSideHoldSleep;
    return awakeWaits != 0 ? kSideHoldAwake : kSideSend;
}

/* the people of a squad's member list before a call that are not in it after (address compares only, never read through); out gets
   them in the before-list's order, at most cap; the count. before / after unreadable (n < 0): none */
inline int SplitLeft(void* const* before, int nb, void* const* after, int na, void** out, int cap)
{
    if (nb <= 0 || na < 0) return 0;
    int k = 0;
    for (int i = 0; i < nb && k < cap; ++i)
    {
        bool still = false;
        for (int j = 0; j < na && !still; ++j) still = (after[j] == before[i]);
        if (!still) out[k++] = before[i];
    }
    return k;
}

/* where a person who left the old squad stands now, read on the main thread from his body: in another squad (kSplitMoved - that squad
   is written, after the old squad's write as above), or in none / still the old one (kSplitNotMoved - nothing to write) */
const int kSplitNotMoved = 0, kSplitMoved = 1;
inline int SplitWhere(const void* parent, const void* now)
{
    return (parent != 0 && now != 0 && now != parent) ? kSplitMoved : kSplitNotMoved;
}

/* T-1552 F2590 (T3564): A COPY FOLLOWS ITS OWNER'S SPLIT. A game holding a copy of another game's squad never splits it itself (SplitDecide
   / MoveDecide above); the OWNER's split reaches the copy through the stored records: the squad holding a man is the NEWEST record here
   that lists him (the world server's rule, personrec::OwnerOf - the newest stamp, an equal stamp the smaller key; a record stamped 0 left
   out). store.cpp CopyApplyOwnerMoves asks, for each man of a copy whose records arrived (and the hand-over's stamp asks, HbLiftStamp):
     holder   - CopyHeldState: kCopyHeldHere the newest record listing him is the squad he is in here, kCopyHeldOther another squad's,
                kCopyHeldNone no record here lists him.
     own      - 1 = this game's own person: a person of a player's, a peer's or a stand-in's squad, or one this game runs in a squad whose
                newest record is not another game's write - never moved by another game's record.
     unsure   - 1 = his squad, or its record's list here, did not read: nothing proven.
     squadRec - 1 = the squad he is in here has a record here whose list read (with kCopyHeldNone: the owner's write no longer lists him).
     newRec   - the holder's record (kCopyHeldOther): kCopyNewStored the world server's stored copy, kCopyNewNotStored this game's own write
                whose stored echo has not come, kCopyNewDeleted deleted here (or its delete pending).
   kCopyMove - he is added to the holder's squad here (made empty with the owner's id when missing) by that squad's own add, which takes
     him out of the old squad itself; kCopyWait - not yet: the record that places him has not come (the old squad's write lands first, by
     the split's own order) or is not stored, or a read is unsure - decided again at the next arrival or hand-over; kCopyLeave - he stays
     (his record agrees, he is this game's own, no record here says anything of him, or the holder squad is deleted). */
const int kCopyLeave = 0, kCopyMove = 1, kCopyWait = 2;
const int kCopyHeldHere = 0, kCopyHeldOther = 1, kCopyHeldNone = 2;
const int kCopyNewStored = 0, kCopyNewNotStored = 1, kCopyNewDeleted = 2;
/* newestIdx: the index of the newest record listing him (-1 none), newestKey its id; squadHere: the id of the squad he is in here */
inline int CopyHeldState(int newestIdx, const std::string& newestKey, const std::string& squadHere)
{
    if (newestIdx < 0) return kCopyHeldNone;
    return newestKey == squadHere ? kCopyHeldHere : kCopyHeldOther;
}
inline int CopyMoveDecide(int holder, int own, int unsure, int squadRec, int newRec)
{
    if (own != 0) return kCopyLeave;
    if (unsure != 0) return kCopyWait;
    if (holder == kCopyHeldHere) return kCopyLeave;
    if (holder == kCopyHeldNone) return squadRec != 0 ? kCopyWait : kCopyLeave;
    if (newRec == kCopyNewDeleted) return kCopyLeave;
    return newRec == kCopyNewStored ? kCopyMove : kCopyWait;
}
/* the hand-over's stamp (squadwriter.h HbStampRunner membershipAgrees): a copy's membership agrees with the stored records when no man
   of it decides kCopyMove (moves = their count). A move still to run - or one that failed - holds the stamp, so the copy's old membership
   is never stamped current and written over the owner's split. A wait does not hold it: no record here says where he goes yet, and a
   hold that no event ends would leave the squad unwritten. 1 = agrees */
inline int CopyMembershipAgrees(int moves) { return moves == 0 ? 1 : 0; }
/* REVIEW FOLD (fdeab572e). (a) this game's own person: a squad not a world faction's (npcFaction 0) is not this road's; a man this game
   runs (runsHere) is its own unless his squad's newest record here is another game's write (a copy taken over at a hand-over). 1 = own */
inline int CopyOwnPerson(int npcFaction, int runsHere, int haveRecord, int recordOwner, int mySlot)
{
    if (npcFaction == 0) return 1;
    if (runsHere == 0) return 0;
    return (haveRecord != 0 && recordOwner >= 0 && recordOwner != mySlot) ? 0 : 1;
}
inline int CopyNewRecState(int deleted, int stored) { return deleted != 0 ? kCopyNewDeleted : stored != 0 ? kCopyNewStored : kCopyNewNotStored; }
/* D3: a record whose list did not read could be the newest holder - its stamp above the holder chosen, or equal with the smaller key
   (OwnerOf's order). 1 = it could: the move is unsure (waits) */
inline int CopyUnreadNewer(long long holderStamp, const std::string& holderKey, long long unreadStamp, const std::string& unreadKey)
{
    return (unreadStamp > holderStamp || (unreadStamp == holderStamp && unreadKey < holderKey)) ? 1 : 0;
}
/* D1 / D2: THE DEFINITE FAILURES. A move that failed for a reason that does not change by itself (the target id held by another squad here,
   the id walk not run, the bind refused, the add leaving him unlisted or faulting, a dead man, the target squad asleep here) is booked per
   (squad, man, target id) with the man's state (alive); it neither runs again at the next safe point nor holds the hand-over's stamp. A
   squad made for a target that did not take the id or the bind is removed and the target booked: no second squad is made for it. Retried
   only at an EVENT naming either squad (Event: a record of it arrived, it was bound here, it woke here - the squads to retry in *retry)
   or at a change of the man's state (Blocks compares it). */
class CopyFailBook
{
public:
    void Fail(const std::string& where, unsigned int uid, const std::string& to, int alive) { Item& i = m_[Key(where, uid, to)]; i.where = where; i.to = to; i.alive = alive; }
    int Blocks(const std::string& where, unsigned int uid, const std::string& to, int alive) const
    {
        const std::map<std::pair<std::string, std::pair<unsigned int, std::string> >, Item>::const_iterator it = m_.find(Key(where, uid, to));
        return (it != m_.end() && it->second.alive == alive) ? 1 : 0;
    }
    void MadeFailed(const std::string& to) { if (!to.empty()) made_.insert(to); }
    int MakeBlocked(const std::string& to) const { return made_.count(to) != 0 ? 1 : 0; }
    int Event(const std::string& id, std::set<std::string>* retry)
    {
        if (id.empty()) return 0;
        int n = (int)made_.erase(id);
        for (std::map<std::pair<std::string, std::pair<unsigned int, std::string> >, Item>::iterator it = m_.begin(); it != m_.end(); )
        {
            if (it->second.where != id && it->second.to != id) { ++it; continue; }
            if (retry != 0) retry->insert(it->second.where);
            m_.erase(it++); ++n;
        }
        return n;
    }
    size_t Size() const { return m_.size() + made_.size(); }
    void Clear() { m_.clear(); made_.clear(); }
private:
    struct Item { std::string where, to; int alive; Item() : alive(1) {} };
    static std::pair<std::string, std::pair<unsigned int, std::string> > Key(const std::string& where, unsigned int uid, const std::string& to)
    {
        return std::make_pair(where, std::make_pair(uid, to));
    }
    std::map<std::pair<std::string, std::pair<unsigned int, std::string> >, Item> m_;
    std::set<std::string> made_;
};
/* the hand-over's stamp counts a man as a move still to run only when his decision is a move the next safe point can run (not booked) */
inline int CopyMovePending(int decision, int blocked) { return (decision == kCopyMove && blocked == 0) ? 1 : 0; }
/* T-1552 (T3595): WHO A COPY'S MOVE REFUSES - only a truly dead man, read from the game's own death byte (Character::hasDied, +0x5BC: the
   dumps' dead=). A man knocked out (+0x5B9), lying prone or ragdolled (downPose), or being carried (+0x3D4) moves: the owner's game split
   him in that state, and the engine's own split (1.0.68 0x79C1C0) moves a carried or caged man through the same add (ActivePlatoon slot
   +0x10, 0x797240), which tests neither. A death byte that did not read (deadRead 0) refuses, as before. The answer is the state the fail
   book keys on (CopyFailBook's alive): a dead man's failure is retried when he reads alive again. 1 = he may be moved */
inline int CopyMoveManAlive(int deadRead, int dead, int knockedOut, int downPose, int carried)
{
    (void)knockedOut; (void)downPose; (void)carried;   /* none of these stops the move */
    return (deadRead != 0 && dead == 0) ? 1 : 0;
}
/* T-1552 (re-check of F2590): THE PRISONER PACKAGE OF A MAN THE COPY'S SPLIT MOVED. The engine's own split (ActivePlatoon::
   _putTheSpecialCharactersInNewSquads, 1.0.65 0x79B620 / 1.0.68 0x79C1C0) gives a caged or carried man's new squad, after the add and the
   settings, an AI package: the copy makes the same choice from the man's own state here (the package id is not sent between games).
   Special: caged (Character +0x2F8 inSomething == 2) or carried the way the engine counts it (CopyCarriedSpecial). Then the new squad
   must have an ActivePlatoon (Platoon +0x1D8; else the engine only logs). Then the slave state (getStateBroadcast vt+0x70, +0) picks the
   AI_PACKAGE record (type 0x48): 1 (a slave) "5344-gamedata.base", else "CAPTURED_NPC". The squad: the engine sets the package only on a
   squad it just made for that one man, or on his own squad when he is its only member (decomp_79b620 lines 71-75 and 123) - never on a
   squad with others in it, whose members' jobs the setter would wipe (kPkgJoined). */
enum { kPkgNone = 0, kPkgCaptured = 1, kPkgSlave = 2, kPkgNoAp = 3, kPkgUnread = 4, kPkgJoined = 5 };
/* is the squad the man was added to his alone, as the engine's is: made here for him by this move, or after the add it lists only him
   (membersAfter: its member count, -1 unread). 1 his alone, 0 others in it, -1 unread */
inline int CopySquadHisAlone(int madeHere, int membersAfter) { if (madeHere != 0) return 1; if (membersAfter < 0) return -1; return membersAfter == 1 ? 1 : 0; }
/* the engine's carried test (decomp_79b620 lines 52-66): being carried (+0x3D4) and a carrier his hand (+0x380) finds; such a man is NOT
   special only when he is the carrier's ally (Character::isAllyOf vt+0x3F0, disguises counted) and the carrier's faction is not a
   player's (Faction +0x250). 1 special, 0 not, -1 a read that decides it failed */
inline int CopyCarriedSpecial(int carried, int carrierFound, int ally, int carrierFacPlayer)
{
    if (carried < 0) return -1;
    if (carried == 0 || carrierFound == 0) return 0;
    if (ally < 0) return -1;
    if (ally == 0) return 1;
    if (carrierFacPlayer < 0) return -1;
    return carrierFacPlayer == 0 ? 0 : 1;
}
inline int CopyPrisonerPackage(int inSomething, int carriedSpecial, int hisAlone, int apPresent, int slaveState)
{
    if (inSomething != 2 && carriedSpecial != 1) return (inSomething < 0 || carriedSpecial < 0) ? kPkgUnread : kPkgNone;
    if (hisAlone == 0) return kPkgJoined;
    if (hisAlone < 0) return kPkgUnread;
    if (apPresent == 0) return kPkgNoAp;
    if (slaveState < 0) return kPkgUnread;
    return slaveState == 1 ? kPkgSlave : kPkgCaptured;
}
inline const char* CopyPrisonerPackageId(int choice) { return choice == kPkgSlave ? "5344-gamedata.base" : choice == kPkgCaptured ? "CAPTURED_NPC" : 0; }
/* the copy's settings fill (CopySettingsFromRecord) and the hand-over's (CopySettingsOwe at the lift) take a squad built for another
   game's announcement (a context squad) or one this game made for an owner's split under the owner's id, while that bind stands */
inline int CopySettingsAccepts(int contextSquad, int madeForSplit) { return (contextSquad == 1 || madeForSplit != 0) ? 1 : 0; }
/* after a successful add, CmMove fills the settings on a squad it made by this move, or on one it made earlier for the split whose add
   failed (kept bound while it listed someone or did not read - its fill never ran; the fill's own version mark skips a repeat) */
inline int CopySplitSettingsDue(int madeHere, int madeForSplit) { return (madeHere != 0 || madeForSplit != 0) ? 1 : 0; }
/* a squad CmMove made here whose add did not list the man is removed as the other failures' squads are (unbound, then removed) - only
   while it reads as listing nobody (members: its member count, -1 unread), so no body is ever removed with it */
inline int CopyAddFailUnmakes(int madeHere, int addResult, int members) { return (madeHere != 0 && addResult != 1 && members == 0) ? 1 : 0; }
/* the template a squad made here for an owner's split is made from and set up with - the one the squad's own record names, never
   the template of the squad its people stood in. sid: the record's template id; found: this game's data holds a squad template of that id.
   Anything but kTplOwners passes no template: the engine then takes its 'blank squad', the people still move, the squad has no behaviour.
   A record that itself names 'blank squad' is left as it is. */
enum { kTplOwners = 1, kTplNoRecord = 0, kTplBlank = -1, kTplNotFound = -2 };
inline int CopySquadTemplate(int haveRecord, const std::string& sid, int found)
{
    if (haveRecord == 0 || sid.empty()) return kTplNoRecord;
    if (sid == "blank squad") return kTplBlank;
    return found != 0 ? kTplOwners : kTplNotFound;
}
inline void* CopySquadTemplateGd(int choice, void* templateGd) { return choice == kTplOwners ? templateGd : 0; }
inline const char* CopySquadTemplateWord(int choice)
{
    return choice == kTplOwners ? "its record's" : choice == kTplBlank ? "its record names 'blank squad'" : choice == kTplNotFound ? "its record's template is not in this game's data" : "no record here names one";
}

}   /* namespace sqsplit */

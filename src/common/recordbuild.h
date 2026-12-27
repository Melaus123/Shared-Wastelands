/* recordbuild.h - T-1552 F2451: ONE PERSON, ONE BODY AFTER A BUILD FROM A SQUAD'S RECORD. Pure decisions, no engine calls (offline-tested).
 *
 * Every road that builds a sleeping squad from its kept record (store.cpp CreateUnknownSquad) first asks, for each person the record
 * lists, whether he is already placed (PlacedDecide):
 *  - a live registered body here, outside the record's own squad (BodyElsewhere), holds his uid and may cut the record (BodyCutOk: its
 *    squad read and is not lent here, and its squad's record here lists him - or, its squad having no record here, this game runs him),
 *    else
 *  - another record held here, not deleted, lists him AND owns him by the world server's own rule (personrec::OwnerOf: the newest stamp,
 *    an equal stamp the smaller key - OtherRecordOwns). The stamp is the record's writtenAt, the stamp the world server keeps for it; a
 *    record whose stamp is 0 here (rolled back after the world server refused this game's write) is left out of the comparison, its
 *    stamp there being unknown here until the world server's copy arrives, else
 *  - a live body that may not cut (a lent squad's visitor, a copy of another game's person that no record here lists - the squad holding
 *    a copy never lists it - a body whose squad's record here no longer lists him (cut at an arrival: he belongs to the other record), or
 *    a body whose squad did not read): placed for the build only, his record keeps him.
 * BuildDecide: all placed - no build; some - the build without them (their entries and characters cut from the bytes loaded); none, or no
 * list in the record - the build; the list does not read - held. The record itself stops listing the persons placed (RecordAfter) only by
 * the squad's registered writer (the world server's writer register, never the record's owner field, which only names its last writer):
 * this game writes it now - cut / deleted now; otherwise a pending cut (PendingCuts) runs when this game's take of the squad is
 * acknowledged, placement checked again then (the take is sent at once when this game has a basis for one - PendingTakeDue); its delete
 * drops it. A newer arrival of the record drops it and decides again (ArrivalRedecide): an id a build skipped or held goes back to the
 * build roads; a squad built here from its record (whole or partly) has its new record's placement and cut decided at once.
 * At the adoption of a body of a squad built here from its record (WakeDecide): a body whose listed uid a DIFFERENT live body here holds,
 * the same person (same template and name), is a second body and is removed - never a player's character; a body that disagrees with the
 * holder is a reused uid - kept (minted) and reported. The other way round (HolderDecide): at the adoption of a body of a squad NOT built
 * from its record whose listed uid a body of a squad built here from its record holds, and the waking body's record owns the uid by the
 * world server's rule - the built body is the second one: removed before the waking body is adopted (it waits one sweep pass for the
 * removal), never a player's character; a disagreeing holder is a reused uid - kept and reported.
 *
 * T-1575 F2456 - WRITE-AHEAD: a record that lists a person is cut or deleted only once ANOTHER record listing him is STORED on the world
 * server, never on the strength of a body alive here alone (as databases and MMO persistence write the replacement durably before the old
 * copy goes). A copy here is stored unless it is this game's own write whose RECORD_SEQ echo (the world server's "on disk" answer, with
 * the write's stamp) has not come yet (CopyStored); a copy that came from the world server is its stored copy. A body here in a squad
 * with no record here, or whose own write listing him is not echoed yet - and a newer record owning him that is such a write - places
 * him for the build and makes the cut WAIT (BodyCutOk kCutWait, kPlacedWait, CommitDecide kRecWait, CutWaits): nothing is cut then; the
 * cut is decided again at that squad's next event - its write stored (the echo), a stored record of it arriving, its record deleted - and
 * is dropped by a newer arrival or delete of the waiting record and at the world's teardown. The old record is kept meanwhile.
 */
#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>
#include "uidkeep.h"
#include "personrec.h"

namespace recbuild {

/* 1 = a record other than `self` owns uid by the world server's rule (personrec::OwnerOf over self and the others listing him; a record
   among `others` with self's key is not another record). A record stamped 0 here (its write refused, rolled back) is left out: the
   world server keeps the stamp of the record it accepted, which this game learns only when that record arrives */
inline int OtherRecordOwns(const personrec::ShellView& self, const std::vector<personrec::ShellView>& others, unsigned int uid)
{
    std::vector<personrec::ShellView> all;
    if (self.stamp > 0) all.push_back(self);
    for (size_t i = 0; i < others.size(); ++i) if (others[i].key != self.key && others[i].stamp > 0) all.push_back(others[i]);
    const int o = personrec::OwnerOf(all, uid);
    const int selfAt = self.stamp > 0 ? 0 : -1;   /* self's index in `all`, -1 left out */
    return (o >= 0 && o != selfAt) ? 1 : 0;
}
/* 1 = the record bodyKey (stamp bodyStamp; bodyLists 1 its list here names uid) owns uid over the record holderKey by the world server's
   rule. holderRead: 1 its record here read, 0 no record here (none, gone, deleted, or no list), -1 its list did not read (not proven: 0);
   holderLists 1 it names uid. A holder record that no longer lists him, or is gone, does not compete */
inline int RecordOwnsOver(const std::string& bodyKey, long long bodyStamp, int bodyLists, const std::string& holderKey, long long holderStamp, int holderRead, int holderLists, unsigned int uid)
{
    if (bodyLists != 1 || holderRead < 0 || uid == 0 || bodyKey == holderKey) return 0;
    personrec::ShellView bv; bv.key = bodyKey; bv.stamp = bodyStamp; bv.uids.push_back(uid);
    personrec::ShellView hv; hv.key = holderKey; hv.stamp = holderRead == 1 ? holderStamp : 0;
    if (holderRead == 1 && holderLists == 1) hv.uids.push_back(uid);
    return OtherRecordOwns(hv, std::vector<personrec::ShellView>(1, bv), uid);
}

/* may a live body here cut ANOTHER record that lists him: its squad read (squadRead) and is not lent here (lent), and its squad's record
   here lists him (squadRecord 1, listedBySquad 1) and is STORED on the world server (stored 1, CopyStored) - kCutOk. T-1575 F2456: the
   same record not stored yet (this game's own write still waiting for its echo), or - its squad having no record here (squadRecord 0) -
   this game runs him (mine): kCutWait, the cut waits for that squad's stored write (no record anywhere would hold him meanwhile). Else
   kCutNo - the body places him for the build only, so he is never left in no record: a copy of another game's person (its squad's
   record never lists a copy), or a body whose squad's record here does not list him (he was cut from it at an arrival because a newer
   record owns him - that record must keep him) */
enum { kCutNo = 0, kCutOk = 1, kCutWait = 2 };
inline int BodyCutOk(int squadRead, int lent, int squadRecord, int stored, int mine, int listedBySquad)
{
    if (squadRead == 0 || lent != 0) return kCutNo;
    if (squadRecord != 0) return listedBySquad == 0 ? kCutNo : stored != 0 ? kCutOk : kCutWait;
    return mine != 0 ? kCutWait : kCutNo;
}
/* T-1575 F2456: 1 = the copy of a record held here (stamp recAt) is the one the world server stores: not this game's own write (ownWrite
   1, stamped ownAt) still waiting for ITS RECORD_SEQ echo. fullEchoAt: the newest echo of a FULL write of that id (a position note's echo
   is never one - PosNotes) - only the echo of that very write (its exact stamp) confirms it: a later stamp may be a position note's, and
   the world server takes a position note for a record it does not hold, ignores a full write that is not newer and answers no write that
   failed on its disk (review fold MED 1). A copy that came from the world server has a stamp other than this game's last own write */
inline int CopyStored(int ownWrite, long long ownAt, long long recAt, long long fullEchoAt)
{
    return (ownWrite != 0 && ownAt == recAt && fullEchoAt != recAt) ? 0 : 1;
}
/* T-1575 F2456 review fold MED 1: this game's POSITION NOTES not answered yet, by record id -> their stamps. RECORD_SEQ carries no mark of a
   full write against a position note (worldId, seq, stamp alike), so each echo whose stamp matches a note sent is that note's (taken
   once each, count for count - a note and a full write of the same second each get one echo); any other echo is a full write's. A full
   write's echo at stamp S retires the notes stamped before S (the world server answers in the order it commits). At most kPosNotesMax a
   record (the oldest goes). A note whose answer never comes can only make a full write's echo be taken for a note: not stored - the safe way */
const size_t kPosNotesMax = 64;
struct PosNotes
{
    std::map<std::string, std::multiset<long long> > out;
    void Sent(const std::string& wid, long long stamp)
    {
        std::multiset<long long>& m = out[wid];
        m.insert(stamp);
        while (m.size() > kPosNotesMax) m.erase(m.begin());
    }
    /* 1 = the echo answers a position note (taken); 0 = a full write's (the notes before it retired) */
    int Echo(const std::string& wid, long long stamp)
    {
        const std::map<std::string, std::multiset<long long> >::iterator it = out.find(wid);
        if (it != out.end())
        {
            const std::multiset<long long>::iterator f = it->second.find(stamp);
            if (f != it->second.end()) { it->second.erase(f); if (it->second.empty()) out.erase(it); return 1; }
            it->second.erase(it->second.begin(), it->second.lower_bound(stamp));
            if (it->second.empty()) out.erase(it);
        }
        return 0;
    }
};
/* T-1575 F2456 review fold: a body in a PLAYER-SIDE squad (the player's own record road, its stored answer not RECORD_SEQ - not judged
   here) that has no world record here: decided as before F2456 (this game runs him - may cut); the own-record road's own write-ahead is
   listed open, not built here */
inline int OwnRoadCut(int cutOk, int squadRecord, int playerSide)
{
    return (cutOk == kCutWait && squadRecord == 0 && playerSide != 0) ? kCutOk : cutOk;
}
/* 1 = the live body holding a listed uid counts as a body elsewhere for the record decided: not in that record's own squad (a squad
   built here whose record is decided again at an arrival holds its people; his body there is his body in that record) */
inline int BodyElsewhere(int liveBody, int inOwnSquad) { return (liveBody != 0 && inOwnSquad == 0) ? 1 : 0; }
/* where a listed person is placed: liveBody 1 a live registered body here, outside the record's own squad, holds his uid; bodyCutOk
   BodyCutOk; otherOwns OtherRecordOwns; ownerStored 1 that owning record's copy here is stored on the world server (CopyStored).
   T-1575 F2456: kPlacedWait - placed for the build, and his record's cut waits for a stored record listing him (a body whose squad's
   record is not stored listing him yet, or an owning record that is this game's write not echoed yet) */
enum { kPlacedNone = 0, kPlacedBody = 1, kPlacedRecord = 2, kPlacedBodyBuildOnly = 3, kPlacedWait = 4, kPlacedHeld = 5 };   /* kPlacedHeld: PlacedByHandle kHandleHeld */
inline int PlacedDecide(int liveBody, int bodyCutOk, int otherOwns, int ownerStored)
{
    if (liveBody != 0 && bodyCutOk == kCutOk) return kPlacedBody;
    if (otherOwns != 0) return ownerStored != 0 ? kPlacedRecord : kPlacedWait;
    if (liveBody == 0) return kPlacedNone;
    return bodyCutOk == kCutWait ? kPlacedWait : kPlacedBodyBuildOnly;
}
/* 1 = the build leaves him out (any placement); 1 = the record stops listing him now (a build-only body never cuts his record; a waiting
   one not yet); 1 = his record's cut waits for a stored record listing him */
inline int PlacedForBuild(int placed) { return placed != kPlacedNone ? 1 : 0; }
inline int PlacedForCut(int placed) { return (placed == kPlacedBody || placed == kPlacedRecord) ? 1 : 0; }
inline int PlacedCutWaits(int placed) { return placed == kPlacedWait ? 1 : 0; }
inline const char* PlacedName(int p) { return p == kPlacedBody ? "body here" : p == kPlacedRecord ? "newer record" : p == kPlacedBodyBuildOnly ? "body here, build only" : p == kPlacedWait ? "body here, cut waits for a stored record" : p == kPlacedHeld ? "two or more bodies, or one whose template does not read, carry his save handle" : "none"; }
/* T-1429 (F2601: at a load the game's every-frame pass put a caged man of a kept squad alone in a new squad and he had no uid yet, so the
   build from his old squad's record made a second body of him): A LISTED PERSON NO BODY HOLDS BY UID, LOOKED FOR BY HIS SAVE HANDLE.
   bodyByUid 1 a live registered body holds the listed uid (UidBodyHere - the uid road decides, in or out of the record's own squad);
   matches the live bodies whose save handle is the entry's (uidkeep::HandleMatch) and that are his (HandleBodyVerdict kBodyYes); unread
   those whose template does not read (kBodyUnread) - or 1 when the bodies cannot be looked at (off the main thread). kHandleNotAsked the
   uid road decides; kHandleBuild none of either - built as before (a man the game deleted is built again); kHandleOne one, none unread -
   that body places him, its squad's facts give the cut (BodyCutOk: cut now, or wait for that squad's stored write); kHandleHeld two or
   more, or any unread (review fold: an unread template never builds a second body) - he is left out of the build and his record keeps
   his entry (kPlacedHeld: placed for the build, never cut). otherUid: live bodies carrying his exact save handle and template under
   ANOTHER uid (HandleBodyVerdict kBodyOtherUid - attempt 2, decision 2123 site 4): any - held, never built (he lives under that uid) */
enum { kHandleNotAsked = 0, kHandleBuild = 1, kHandleOne = 2, kHandleHeld = 3 };
inline int PlacedByHandle(int bodyByUid, int matches, int unread = 0, int otherUid = 0)
{
    if (bodyByUid != 0) return kHandleNotAsked;
    if (otherUid > 0) return kHandleHeld;
    if (matches <= 0 && unread <= 0) return kHandleBuild;
    return (matches == 1 && unread <= 0) ? kHandleOne : kHandleHeld;
}
inline const char* HandleName(int h) { return h == kHandleBuild ? "built" : h == kHandleOne ? "skipped" : h == kHandleHeld ? "held" : h == kHandleNotAsked ? "not asked" : "?"; }
/* T-1429 (F2601) review fold: what a live body carrying a listed entry's save handle is to PlacedByHandle - the man's own identity, never
   a chance serial match (F2502: 32,768 serials). inSelf 1 (in the squad being built) or sameTemplate 0 (the template the record stores
   for the entry is not the body's): kBodyNo. A NUMBERED body (a uid of its own, read when the body is asked; never the listed uid - the
   uid road asked first): matched by the entry's exact key (exact 1: an entry of K, the body's index the entry's) it is the man under
   another uid - kBodyOtherUid when sameTemplate 1, kBodyUnread when -1 (both hold the build, never build him: attempt 2, decision 2123
   site 4); matched only by serial + type (an old entry - a twin may be another person) kBodyNo. An un-numbered body: fromRecord 1 (in a
   squad made from a record - a build's own body) kBodyNo; else kBodyYes when sameTemplate 1, kBodyUnread when -1 (either template not
   read: counted as held, never built) */
enum { kBodyNo = 0, kBodyYes = 1, kBodyUnread = 2, kBodyOtherUid = 3 };
inline int HandleBodyVerdict(int numbered, int inSelf, int fromRecord, int sameTemplate, int exact = 0)
{
    if (inSelf != 0 || sameTemplate == 0) return kBodyNo;
    if (numbered != 0) return exact == 0 ? kBodyNo : sameTemplate == 1 ? kBodyOtherUid : kBodyUnread;
    if (fromRecord != 0) return kBodyNo;
    return sameTemplate == 1 ? kBodyYes : kBodyUnread;
}
/* T-1429 (F2601) re-check fold: 1 = the index of the un-numbered live bodies must be walked again before this use - never walked
   (read 0), or walked in another frame than this one (builtFrame != nowFrame: spawn.cpp MainFrameCount) */
inline int HandleIdxStale(int read, long builtFrame, long nowFrame) { return (read == 0 || builtFrame != nowFrame) ? 1 : 0; }

/* the build's decision. listRead: 1 the record's member list read, 0 the record carries no list, -1 the list does not read (the bytes or
   the list text). listed: the persons it lists; placed: how many of them are placed (PlacedForBuild) */
enum { kBuildAsBefore = 0, kBuildWithout = 1, kSkipAllHere = 2, kHeldUnread = 3 };
inline int BuildDecide(int listRead, int listed, int placed)
{
    if (listRead < 0) return kHeldUnread;
    if (listRead == 0 || listed <= 0 || placed <= 0) return kBuildAsBefore;
    return placed >= listed ? kSkipAllHere : kBuildWithout;
}
inline const char* BuildName(int d)
{
    return d == kBuildAsBefore ? "built" : d == kBuildWithout ? "built without" : d == kSkipAllHere ? "skipped" : d == kHeldUnread ? "held" : "?";
}

/* 1 = this game is the squad's registered writer now: its take acknowledged (granted), no other game runs it, the world server has not
   refused its writes (SwMaySend) */
inline int WriterNow(int granted, int otherRuns, int refused) { return (granted != 0 && otherRuns == 0 && refused == 0) ? 1 : 0; }

/* what becomes of the kept record: listed the persons it lists, cut how many of them it stops listing (PlacedForCut), squadHere 1 a squad
   of the id lives here. Nothing to cut - left; this game is not the registered writer now - a pending cut (run at its take); every person
   and no squad of it here - deleted (no squad is kept empty); some, or every person while its squad lives here (the squad's own people,
   not listed, stay its people: a record with no listed person, as a hire's left-the-squad cut leaves it) - cut */
enum { kRecKeep = 0, kRecCut = 1, kRecDelete = 2, kRecPending = 3, kRecWait = 4 };
inline int RecordAfter(int listed, int cut, int writerNow, int squadHere)
{
    if (cut <= 0 || listed <= 0) return kRecKeep;
    if (writerNow == 0) return kRecPending;
    return (cut >= listed && squadHere == 0) ? kRecDelete : kRecCut;
}
/* A SQUAD WRITE'S DROPS (store.cpp SbDropsAsk): no squad write is held for the people it drops - the world server keeps each one on
   its stored list, away, until another stored record lists him present or a gone reason names him (personrec.h KeepAwayList), so a write
   never leaves him out of every stored squad. DropAsks: a dropped person's new squad has its write asked now (so a stored list names him
   present one heartbeat pass later) when a live body of him is here in another squad (liveElsewhere) whose squad read (squadRead), that
   is not a player-side squad (the own-record road - not judged here), no record held here other than this one lists him in a STORED copy
   (storedElsewhere), and this game writes that squad (writesHere). A person with no live body here outside the squad (dead, removed, gone
   to another game) is left to the world server's keep */
inline int DropAsks(int liveElsewhere, int squadRead, int playerSide, int storedElsewhere, int writesHere)
{
    return (liveElsewhere != 0 && squadRead != 0 && playerSide == 0 && storedElsewhere == 0 && writesHere != 0) ? 1 : 0;
}
/* writesHere (WriterHere): this game writes the squad now - its heartbeat entry here (inHeartbeat), not another game's to write
   (foreign == 0), its write not refused by the world server's writer register (refused), no other game registered as its writer
   (otherRuns). A squad this game does not write gets no write asked from here; the world server keeps the dropped person on the old
   squad's stored list, away, until a stored shell lists him */
inline int WriterHere(int inHeartbeat, int foreign, int refused, int otherRuns)
{
    return (inHeartbeat != 0 && foreign == 0 && refused == 0 && otherRuns == 0) ? 1 : 0;
}
/* T-1575 F2456: the commit's decision with the waiting persons (waiting: placed, but no stored record lists them yet - PlacedCutWaits).
   None to cut or wait for - left; not the registered writer - a pending cut (all of them checked again at the take); any waiting - nothing
   cut now (kRecWait: decided again at the waited squad's next event, one write for all then); else RecordAfter */
inline int CommitDecide(int listed, int cut, int waiting, int writerNow, int squadHere)
{
    if (listed <= 0 || cut + waiting <= 0) return kRecKeep;
    if (writerNow == 0) return kRecPending;
    if (waiting > 0) return kRecWait;
    return RecordAfter(listed, cut, 1, squadHere);
}
/* 1 = a pending cut was just noted and this game sends its take of the squad now (the take's acknowledgement runs the cut): a world NPC
   squad id (npcSquad), no take of it out (takeOut), not refused here (a refused id is asked again by the area map's re-ask), the link up,
   and a basis for a take (hasBasis: SwTakeBasisOf not kBasisNone - it runs most of its people, or keeps it for its area) */
inline int PendingTakeDue(int npcSquad, int takeOut, int refused, int linkUp, int hasBasis)
{
    return (npcSquad != 0 && takeOut == 0 && refused == 0 && linkUp != 0 && hasBasis != 0) ? 1 : 0;
}
/* a newer record of an id arrived: builtHere 1 a squad built here from its record holds the id (whole or partly built) - its new record's
   placement and cut are decided now (kSbArriveCutAgain); else decidedNotBuilt 1 a build skipped or held it - back to the build roads
   (kSbArriveBuildAgain); else nothing */
enum { kSbArriveNone = 0, kSbArriveBuildAgain = 1, kSbArriveCutAgain = 2 };
inline int ArrivalRedecide(int builtHere, int decidedNotBuilt)
{
    if (builtHere != 0) return kSbArriveCutAgain;
    return decidedNotBuilt != 0 ? kSbArriveBuildAgain : kSbArriveNone;
}

/* THE PENDING CUTS: a record whose placed persons another game's write still names here, by world id -> the uids found placed and the
   record's stamp then. Noted at the build's decision; run when this game's take is acknowledged (TakeRuns - the placement is checked again
   then); dropped when a newer arrival of the record replaces it (decided again at that arrival) or the record is deleted */
struct PendingCuts
{
    struct Row { std::set<unsigned int> uids; long long stamp; Row() : stamp(0) {} };
    std::map<std::string, Row> rows;
    void Note(const std::string& wid, const std::vector<unsigned int>& uids, long long stamp)
    {
        Row& r = rows[wid];
        if (r.stamp != stamp) { r.uids.clear(); r.stamp = stamp; }
        r.uids.insert(uids.begin(), uids.end());
    }
    /* 1 = dropped: a record of wid stamped newer than the one decided on arrived */
    int Arrived(const std::string& wid, long long stamp)
    {
        const std::map<std::string, Row>::iterator it = rows.find(wid);
        if (it == rows.end() || stamp <= it->second.stamp) return 0;
        rows.erase(it);
        return 1;
    }
    int Deleted(const std::string& wid) { return rows.erase(wid) != 0 ? 1 : 0; }
    /* 1 = wid had a pending cut: *uids its persons, the row gone (the caller checks them again and cuts) */
    int TakeRuns(const std::string& wid, std::set<unsigned int>* uids)
    {
        const std::map<std::string, Row>::iterator it = rows.find(wid);
        if (it == rows.end()) return 0;
        *uids = it->second.uids;
        rows.erase(it);
        return 1;
    }
    void Clear() { rows.clear(); }
};

/* T-1575 F2456 - THE WAITING CUTS: a record whose cut waits for squads' stored writes, by world id -> the uids to decide again, the
   record's stamp then and the squads waited on. A squad's event (its write stored, a stored record of it arriving, its record deleted)
   takes every row waiting on it out (TakeDue) to be decided again - cut, wait again or left; a newer arrival of the record or its delete
   drops its row (Arrived / Deleted), and the world's teardown all of them (Clear). Never a timer */
struct CutWaits
{
    struct Row { std::set<unsigned int> uids; long long stamp; std::set<std::string> squads; Row() : stamp(0) {} };
    std::map<std::string, Row> rows;
    /* 1 = a new row (0 = it replaced the record's earlier one) */
    int Note(const std::string& wid, const std::set<unsigned int>& uids, long long stamp, const std::set<std::string>& squads)
    {
        const int fresh = rows.count(wid) == 0 ? 1 : 0;
        Row& r = rows[wid]; r.uids = uids; r.stamp = stamp; r.squads = squads;
        return fresh;
    }
    /* 1 = dropped: a record of wid stamped newer than the one decided on arrived */
    int Arrived(const std::string& wid, long long stamp)
    {
        const std::map<std::string, Row>::iterator it = rows.find(wid);
        if (it == rows.end() || stamp <= it->second.stamp) return 0;
        rows.erase(it);
        return 1;
    }
    int Deleted(const std::string& wid) { return rows.erase(wid) != 0 ? 1 : 0; }
    int Waits(const std::string& squad) const
    {
        for (std::map<std::string, Row>::const_iterator it = rows.begin(); it != rows.end(); ++it) if (it->second.squads.count(squad) != 0) return 1;
        return 0;
    }
    /* the rows waiting on squad, taken out: record id -> its uids (the caller decides each again); how many */
    int TakeDue(const std::string& squad, std::map<std::string, std::set<unsigned int> >* due)
    {
        int n = 0;
        for (std::map<std::string, Row>::iterator it = rows.begin(); it != rows.end(); )
        {
            if (it->second.squads.count(squad) == 0) { ++it; continue; }
            (*due)[it->first] = it->second.uids; ++n;
            rows.erase(it++);
        }
        return n;
    }
    void Clear() { rows.clear(); }
};

/* the second check, at the adoption of a body of a squad made from its record: madeFromRecord 1 its squad was built here from its record;
   busyWhy what holds the uid the record lists for it (uidkeep::BusyWhy, the body itself excluded); sameTemplate / sameName: the body and
   the live holder agree (1), disagree (0) or did not read (-1); playerClass the body's player-character class (1 a player's character,
   -1 unread, 0 an NPC). Only a live body counts (a sleeping row is not a body now). A player's character, or one whose class did not read,
   is never removed; anything not proven the same person is kept and reported - never dropped on an unread */
enum { kWakeNone = 0, kWakeSecondBody = 1, kWakeReusedUid = 2, kWakePlayerKept = 3, kWakeCopyDoomed = 4 };   /* kWakeCopyDoomed: TakenRemakeDecide only */
inline int WakeDecide(int madeFromRecord, int busyWhy, int sameTemplate, int sameName, int playerClass)
{
    if (madeFromRecord == 0 || busyWhy != uidkeep::kBusyLiveBody) return kWakeNone;
    if (sameTemplate != 1 || sameName != 1) return kWakeReusedUid;
    return playerClass != 0 ? kWakePlayerKept : kWakeSecondBody;
}
/* T-1586 (F2573): AN UNREGISTERED BODY THIS GAME'S ENGINE MADE (a re-wake of a squad sleeping here) OF A PERSON ANOTHER GAME RUNS - asked by
   the world sweep for every such body, in any area and before the adoption, whatever built the squad. listed: the uid this game's copy of
   the squad's record lists for the body's handle (0 none or unread); runsElsewhere: 1 another game runs that uid now (its owner recorded as
   another game's: a TAKEN or a SPAWN of it released it here); busyWhy: uidkeep::BusyWhy for it here - only a live registered body (the
   runner's copy) counts; copyDoomed: 1 the engine accepted that copy's destroy already (its removal is under way, as HolderDecide's
   holderDoomed); sameTemplate / sameName / playerClass as WakeDecide. The same person as a copy that stays is a second body: removed
   (kWakeSecondBody) - never adopted, minted a new uid or left beside the copy; a copy being removed keeps the body (kWakeCopyDoomed); never a
   player's character or one whose class did not read (kWakePlayerKept); one that disagrees with the copy, or does not read, is a reused uid
   (kWakeReusedUid). The kept cases go on to the sweep's other rules */
inline int TakenRemakeDecide(unsigned int listed, int runsElsewhere, int busyWhy, int copyDoomed, int sameTemplate, int sameName, int playerClass)
{
    if (listed == 0 || runsElsewhere != 1 || busyWhy != uidkeep::kBusyLiveBody) return kWakeNone;
    if (copyDoomed != 0) return kWakeCopyDoomed;
    if (sameTemplate != 1 || sameName != 1) return kWakeReusedUid;
    return playerClass != 0 ? kWakePlayerKept : kWakeSecondBody;
}
/* T-1586 (F2573) fold 2: THE ADOPTION'S NEW UID FOR A BODY WHOSE LISTED UID ANOTHER GAME RUNS AND ONLY A RETIRED ROW OF IT IS HERE (no live
   copy yet: AdoptDecide's kMintBusy on uidkeep::kBusyMirrorRow) - held, not minted (1): the person is that game's, as AdoptDecide's
   'another game runs the person' wait holds such a body; the sweep meets it again each tick, and once the runner's copy is live here
   TakenRemakeDecide removes it (or the copy's SPAWN takes it in place). Any other answer: 0 */
inline int TakenMintHolds(int adoptHow, int busyWhy, int runsElsewhere)
{
    return (adoptHow == uidkeep::kMintBusy && busyWhy == uidkeep::kBusyMirrorRow && runsElsewhere == 1) ? 1 : 0;
}
/* T-1586 (T3452): A BODY WHOSE OWN SQUAD'S RECORD LISTS NOTHING FOR IT WHILE ANOTHER SQUAD'S RECORD HERE LISTS ITS HANDLE. The engine
   puts a caged or carried member of a squad it wakes alone into a new squad of its own (store.cpp, the T-948 b note, road 1:
   ActivePlatoon::_putTheSpecialCharactersInNewSquads), so the record naming him is the one of the squad he was put to sleep in.
   records: how many other records here list the body's exact handle (store.cpp StoreUidListedElsewhere; 0 none, -1 not asked);
   listed: the uid the one record lists; runsElsewhere: another game runs that uid now; busyWhy: uidkeep::BusyWhy for it here (the body
   itself excluded); writer: uidkeep::WriterVerdict for the listing record; copyDoomed / sameTemplate / sameName / playerClass for the
   live body holding the uid, as TakenRemakeDecide. records counts DISTINCT uids (ElseUidsCount - two records listing the same uid are
   one answer, attempt 2, decision 2123 site 3); two or more different uids: held, nothing taken or minted (kElseTwoRecords - the records
   disagree; met again at the sweep's next tick, decided again when a record changes). A different live body here holding the uid: the same person a second time, removed as the taken case is (kElseSecondBody),
   unless that body's own removal is under way (kElseCopyDoomed: held this pass), the body is a player's character or its class did
   not read (kElsePlayerKept) or it is not the holder's person (kElseReusedUid) - those two go on to the ordinary road. Another game runs
   the uid and no live body of it is here: held, no uid (kElseHoldTaken: its copy decides, as TakenMintHolds holds). A uid table row
   of it here (a retired body that may come back): held (kElseHoldRow). Free: adopted under that uid only when this game is the listing
   record's registered writer (writer kWriterGranted), the template the record stores for his entry is the body's (recordSame 1, store.cpp
   StoreUidListedElsewhere's *memberTemplate against the body's template) and the body is no player's character (playerClass 0)
   (kElseAdopt); a template that differs or did not read, or a player's character or a class unread: not adopted (kElseNotSame) - minted as
   before, but for the template that did not read (ElseUnread); no game writes the record (kWriterNobody - the link is up; StoreUidListedElsewhere gives kWriterUnknown while it is
   down): not adopted, minted as before (kElseNoWriter); the writer not known yet: held until it is known (kElseHoldWriter - the ask
   for the listing record goes, spawn.cpp UkElseDecide); the writer another game: kElseHoldWriter too, a wait noted under the listing
   record's id (spawn.cpp UkElseWaitNote) - decided again at that record's events (its writer's answer or note, its record arriving or
   written), ended by that game's copy of the uid (retired as the person here), the sleep of the squad the body stands in, its destroy */
enum { kElseNone = 0, kElseAdopt = 1, kElseSecondBody = 2, kElseCopyDoomed = 3, kElseReusedUid = 4, kElsePlayerKept = 5, kElseHoldTaken = 6, kElseHoldRow = 7, kElseHoldWriter = 8, kElseTwoRecords = 9,
       kElseNoWriter = 10, kElseNotSame = 11, kElseHoldList = 12, kElseHoldRead = 13 };
const int kElseKinds = 14;
/* attempt 2 (decision 2123 site 3): how many DIFFERENT uids the records listing a handle give (uids: one per listing record; 0 skipped) */
inline int ElseUidsCount(const std::vector<unsigned int>& uids)
{
    int n = 0;
    for (size_t i = 0; i < uids.size(); ++i)
    {
        if (uids[i] == 0) continue;
        bool seen = false;
        for (size_t j = 0; j < i && !seen; ++j) seen = uids[j] == uids[i];
        if (!seen) ++n;
    }
    return n;
}
/* attempt 2 (decision 2123 site 2): NO OTHER RECORD HERE LISTS THE HANDLE (records 0). A new person only once the records list is whole
   (listWhole: store.cpp UkListWhole - this link's record feed finished) or the game went offline long before it did (offlineLong,
   as uidkeep::ListReadNow): kElseNone, the ordinary road mints. Otherwise a record listing him may still arrive: held, no uid
   (kElseHoldList; met again at the sweep's next tick, decided again when the list is whole). records -1 (not asked) and >= 1: kElseNone
   here (the caller asks ElseListedDecide) */
inline int ElseNotListed(int records, int listWhole, int offlineLong)
{
    return (records == 0 && listWhole == 0 && offlineLong == 0) ? kElseHoldList : kElseNone;
}
inline int ElseListedDecide(int records, unsigned int listed, int runsElsewhere, int busyWhy, int writer, int copyDoomed, int sameTemplate, int sameName, int playerClass, int recordSame)
{
    if (records >= 2) return kElseTwoRecords;
    if (records != 1 || listed == 0) return kElseNone;
    if (busyWhy == uidkeep::kBusyLiveBody)
    {
        if (copyDoomed != 0) return kElseCopyDoomed;
        if (sameTemplate != 1 || sameName != 1) return kElseReusedUid;
        return playerClass != 0 ? kElsePlayerKept : kElseSecondBody;
    }
    if (runsElsewhere != 0 || busyWhy == uidkeep::kBusyOtherOwner) return kElseHoldTaken;
    if (busyWhy == uidkeep::kBusyMirrorRow) return kElseHoldRow;
    if (writer == uidkeep::kWriterNobody) return kElseNoWriter;
    if (writer != uidkeep::kWriterGranted) return kElseHoldWriter;
    return (recordSame == 1 && playerClass == 0) ? kElseAdopt : kElseNotSame;
}
/* ElseListedDecide's answer how for a body that is no player's character while a template did not read, the record's or his own (recordSame
   -1) and the record is of his squad's faction (factionSame 1, as uidkeep::ListedOnce asks): held with no uid (kElseHoldRead) while that record
   lists his handle - he may be the listed person, and a new uid would write him twice. Met again at the sweep's next tick; ended by a template
   that reads or by the record listing him no more. Any other answer stays: a body of another faction is minted */
inline int ElseUnread(int how, int recordSame, int playerClass, int factionSame) { return (how == kElseNotSame && recordSame < 0 && playerClass == 0 && factionSame == 1) ? kElseHoldRead : how; }
/* 1 = a body with no uid that is hired is the person another squad's record lists as `listed`, so he leaves that list: his template read and
   the same, no body here holding the uid (busyWhy) and no other game running it */
inline int UnnumberedLeaves(unsigned int listed, int templateSame, int busyWhy, int runsElsewhere) { return (listed != 0 && templateSame == 1 && busyWhy == uidkeep::kBusyNone && runsElsewhere == 0) ? 1 : 0; }
/* 1 = the answer holds the body this pass: no uid is taken or minted for it (the sweep meets it again at its next tick) */
inline int ElseHolds(int how) { return (how == kElseSecondBody || how == kElseCopyDoomed || how == kElseHoldTaken || how == kElseHoldRow || how == kElseHoldWriter || how == kElseTwoRecords || how == kElseHoldList || how == kElseHoldRead) ? 1 : 0; }
/* the world sweep's answer for the answers about a live holder (spawn.cpp TakenRemakeCheck): kWakeSecondBody queues the body for the
   removal (worldsync.cpp TakenRemakeDrain); the kept answers are counted there; any other answer is not the sweep's (kWakeNone) */
inline int ElseWake(int how)
{
    return how == kElseSecondBody ? kWakeSecondBody : how == kElseCopyDoomed ? kWakeCopyDoomed : how == kElseReusedUid ? kWakeReusedUid : how == kElsePlayerKept ? kWakePlayerKept : kWakeNone;
}
inline const char* ElseName(int how)
{
    return how == kElseAdopt ? "adopted under that uid (the person comes back as himself)" : how == kElseSecondBody ? "a second body of him: removed (another body here holds that uid)"
         : how == kElseCopyDoomed ? "held: the body holding that uid is being removed" : how == kElseReusedUid ? "not that uid's person (template or name differs or did not read): minted as before"
         : how == kElsePlayerKept ? "a player's character (or its class did not read): kept, minted as before" : how == kElseHoldTaken ? "held, no uid: another game runs that uid (its copy decides)"
         : how == kElseHoldRow ? "held, no uid: a retired row of that uid is here (it may come back)" : how == kElseHoldWriter ? "held, no uid: that record's writer is another game or not known yet"
         : how == kElseTwoRecords ? "held, no uid: records here list it under different uids (they disagree)"
         : how == kElseHoldList ? "held, no uid: no record here lists it yet and the records list is not whole"
         : how == kElseHoldRead ? "held, no uid: that record's template for it, or its own, did not read"
         : how == kElseNoWriter ? "no game writes that record: not adopted, minted as before"
         : how == kElseNotSame ? "that record's template for it is not the body's, or a player's character (or its class did not read): not adopted, minted as before" : "none";
}
/* the other way round, at the adoption of a body whose listed uid a different live body here holds: bodyMade / holderMade 1 the body's /
   the holder's squad was built here from its record; bodyOwns 1 the body's squad record owns the uid by the world server's rule over the
   two records (OtherRecordOwns from the holder's record); holderDoomed 1 the holder's destroy is accepted already; sameTemplate /
   sameName as WakeDecide; holderPlayer the holder's player-character class. The holder is the stale build's second body: removed
   (kHolderRemove; the body is adopted at the next sweep pass, once the uid is free), waited on while its removal runs (kHolderWait),
   never a player's character (kHolderPlayerKept), a disagreeing or unread holder a reused uid (kHolderReusedUid) */
enum { kHolderNone = 0, kHolderRemove = 1, kHolderReusedUid = 2, kHolderPlayerKept = 3, kHolderWait = 4 };
inline int HolderDecide(int bodyMade, int holderMade, int bodyOwns, int holderDoomed, int sameTemplate, int sameName, int holderPlayer)
{
    if (bodyMade != 0 || holderMade == 0 || bodyOwns != 1) return kHolderNone;
    if (holderDoomed != 0) return kHolderWait;
    if (sameTemplate != 1 || sameName != 1) return kHolderReusedUid;
    return holderPlayer != 0 ? kHolderPlayerKept : kHolderRemove;
}

}   /* namespace recbuild */

/* src/common/zonerec.h - T-609 part 2 (H1, W): two rules for a ZONE RECORD, id zone.<X>.<Y> - one area's level data (its buildings
 * and loose items) as the world server keeps it.
 *
 * H1, THE STAMP (the game's side). The world server refuses a record whose stamp (writtenAt, whole seconds) is not newer than the
 * one it holds (store_main.cpp OnRecordFrom, `>=`), so a zone saved twice in one second used to lose its second save. A zone record
 * is stamped max(now, last + 1), `last` being the newer of the stamp this game last sent for that zone and the stamp of the record
 * it holds for it. The server's refusal of a truly older stamp is unchanged.
 *
 * W, THE WRITER (the world server's side). A zone record is taken only from the game that holds its area on the server's own area
 * map (AreaRow.ownerId - the same map GROUND and BOX records are judged against), compared by PLAYER ID rather than by slot, so a
 * holder that reconnected in another slot is still the holder before its first area report. An area nobody holds is judged by the
 * stamp rule alone (the games' own writer ladder decides it). A record held behind another write of its id (M14) is judged on the
 * sender's player id AS IT ARRIVED (kept with the held message, fold 1 F3), so a save from a game that left meanwhile is still
 * judged; only a sender with no player id at all is taken unchecked. An area row whose player slots.txt does not know (restored
 * from areas.txt, owner slot -1) holds nothing, exactly as for GROUND and BOX records (fold 1 F1, AreaRowHolderId).
 * A refused record is logged and dropped; nothing is sent back (no new message, no protocol change).
 *
 * F2, THE GAME'S SIDE OF A ZONE RECORD THAT ARRIVES (fold 1). A game whose own save was refused (it raced an area hand-over) holds
 * a record stamped newer than the new holder's next copies; the plain not-newer rule kept it, so the two games differed. The game
 * now takes a copy whose owner field (the writer's slot, which the world server stores and relays unchanged) is the area's holder
 * on the game's own AREAMAP even when it is not newer - but only over a record held here from ANOTHER writer, and never its own
 * slot's copy (ZoneRecvJudge). Anything else keeps the not-newer rule.
 *
 * A, A KEPT-IN-STEP COPY (owner decision 911 a). A game that becomes an area's holder may save its copy of that area when the copy
 * was loaded on one link - while no record of the area existed, or from a record - and stayed loaded the whole time another
 * game held it and wrote newer records; a copy loaded from the game's own old save while a record existed stays refused
 * (F480), and a record the game wrote itself never counts. ZoneKeptAdoptJudge names the first condition that fails, or adopt.
 *
 * PURE C++03 (VS2010 v100), header-only: no engine, no OS header. Swept by the offline suite (t609_zone_stamp, t609_zone_holder, t609_area_holder_rule, t609_zone_recv_holder,
 * t609_held_sender, t609_zone_kept_adopt, t1279_refused_save_fault, t1329_empty_record, t1329_read_decision, t1351_landed_time_sets). */
#ifndef ZONEREC_H_INCLUDED
#define ZONEREC_H_INCLUDED

#include <string>
#include <cstdio>
#include <cstddef>
#include <vector>

namespace zonerec {

/* H1: the stamp to send a zone record with. now: time(0); lastSent: the stamp this game last sent for the zone (0 = none);
   held: the stamp of the record held here for it (0 = none). *bumped = 1 when the answer is not `now`. */
inline long long ZoneStampNext(long long now, long long lastSent, long long held, int* bumped)
{
    const long long last = (lastSent > held) ? lastSent : held;
    long long s = now;
    if (last > 0 && last >= s) s = last + 1;
    if (bumped != 0) *bumped = (s != now) ? 1 : 0;
    return s;
}

/* W: 1 = `id` is a zone record id (zone.<X>.<Y>, the form the game's ZoneIdOfPath makes) and *sx / *sy are its area; 0 = not one. */
inline int ZoneRecIdParse(const std::string& id, int* sx, int* sy)
{
    if (id.size() < 8 || id.compare(0, 5, "zone.") != 0) return 0;
    int x = 0, y = 0;
    if (std::sscanf(id.c_str() + 5, "%d.%d", &x, &y) != 2) return 0;
    if (sx != 0) *sx = x;
    if (sy != 0) *sy = y;
    return 1;
}

/* T-1372 TEST-ONLY lever zoneownnext (DEV build): its area argument - `16.0`, `16,0` or `zone.16.0` - as the zone record id
   (`zone.16.0`); "" = not an area. */
inline std::string ZoneOwnNextArea(const std::string& arg)
{
    std::string a = arg;
    if (a.compare(0, 5, "zone.") == 0) a = a.substr(5);
    for (size_t i = 0; i < a.size(); ++i) if (a[i] == ',') a[i] = '.';
    int x = 0, y = 0; char tail = 0;
    if (a.empty() || a.size() > 24 || std::sscanf(a.c_str(), "%d.%d%c", &x, &y, &tail) != 2) return std::string();
    char b[48]; std::sprintf(b, "zone.%d.%d", x, y);
    return std::string(b);
}

const int kZrAccept = 0;               /* the sender holds the area */
const int kZrAcceptNoHolder = 1;       /* nobody holds the area: the stamp rule decides */
const int kZrAcceptSenderUnknown = 2;  /* the sender has no player id (neither as it arrived nor now): taken, never a holder's save lost */
const int kZrRefuseNotHolder = 3;      /* another game holds the area */

/* W: holderId: the area map's holder (empty = nobody, AreaRowHolderId); senderId: the sending game's player id as the message arrived
   (kept with a held message; empty = not known). */
inline int ZoneJudgeWrite(const std::string& holderId, const std::string& senderId)
{
    if (holderId.empty()) return kZrAcceptNoHolder;
    if (senderId.empty()) return kZrAcceptSenderUnknown;
    return (senderId == holderId) ? kZrAccept : kZrRefuseNotHolder;
}
inline int ZoneJudgeTakes(int why) { return (why != kZrRefuseNotHolder) ? 1 : 0; }
/* fold 1 (F3): the sender ZoneJudgeWrite is given - its id as the message arrived (kept with a held message) wins; its connection's
   id now is the fallback for a message that came with none. */
inline std::string ZoneSenderId(const std::string& idAsArrived, const std::string& idNow) { return !idAsArrived.empty() ? idAsArrived : idNow; }
inline const char* ZoneJudgeWhy(int why)
{
    return why == kZrAccept ? "the sending game holds the area"
         : why == kZrAcceptNoHolder ? "nobody holds the area"
         : why == kZrAcceptSenderUnknown ? "the sending game has no player id - taken, so a holder's last save is not lost"
         : why == kZrRefuseNotHolder ? "the sending game does not hold the area"
         : "unknown";
}

/* fold 1 (F1): WHO HOLDS AN AREA - the world server's one rule for ZONE, GROUND and BOX records. A row holds its area only when it
   names a player (ownerId) AND that player has a slot number (ownerSlot >= 0). A row restored from areas.txt whose player slots.txt
   does not know (store_main.cpp LoadAreas: owner -1) is sent to the games as "nobody holds it", and is judged so. 1 = held. */
inline int AreaRowHeld(const std::string& ownerId, int ownerSlot) { return (!ownerId.empty() && ownerSlot >= 0) ? 1 : 0; }
/* the holder's player id for ZoneJudgeWrite: empty = nobody */
inline std::string AreaRowHolderId(const std::string& ownerId, int ownerSlot) { return AreaRowHeld(ownerId, ownerSlot) != 0 ? ownerId : std::string(); }

/* fold 1 (F2), THE GAME: a zone record that arrived. haveHeld / heldStamp / heldOwner: the record held here for the zone (its owner
   field, -1 unknown); stamp / ownerSlot: the arriving copy's; holderSlot: the area's holder on this game's AREAMAP (< 0 unknown,
   nobody or frozen); mySlot: this game's slot (-1 unknown). */
const int kZvTakeNewer = 0;        /* newer than the record held here, or none held: the rule as before */
const int kZvTakeHolder = 1;       /* not newer, but the area holder's copy over a record from another writer: the holder's copy wins */
const int kZvRefuseNotNewer = 2;   /* not newer, and not the holder's copy over another writer's */
inline int ZoneRecvJudge(int haveHeld, long long heldStamp, int heldOwner, long long stamp, int ownerSlot, int holderSlot, int mySlot)
{
    if (haveHeld == 0 || stamp > heldStamp) return kZvTakeNewer;
    if (ownerSlot >= 0 && holderSlot >= 0 && ownerSlot == holderSlot && ownerSlot != mySlot && heldOwner != ownerSlot) return kZvTakeHolder;
    return kZvRefuseNotNewer;
}
inline int ZoneRecvTakes(int why) { return (why != kZvRefuseNotNewer) ? 1 : 0; }

/* T-823 fold 2 (run T1424): A ZONE READ MADE WHILE THE LINK WAS UP BUT ITS RECORD LIST WAS NOT COMPLETE YET (the player's own
   area is read during the load, before the list is even asked for) is remembered as provisional and judged when the list
   completes. recordBlocks: a record of the area is held now (for a load from a record: one newer than the copy loaded);
   readGen / linkGen: the link generation at the read / now; readTeardowns / teardownsNow: the world teardown count at the read /
   now. Tested in this order; the first that fails is the answer. kZpMadeGood = the read gets the kept mark of this link. */
const int kZpMadeGood = 0;      /* every condition holds: marked as if read after the list was complete */
const int kZpRecordHeld = 1;    /* a record of the area is held (a newer one, for a load from a record): dropped */
const int kZpLinkChanged = 2;   /* the link generation changed since the read (or none was known): dropped */
const int kZpTornDown = 3;      /* a world teardown happened since the read: dropped */
inline int ZoneProvisionalJudge(int recordBlocks, long readGen, long linkGen, long long readTeardowns, long long teardownsNow)
{
    if (recordBlocks != 0) return kZpRecordHeld;
    if (readGen < 1 || readGen != linkGen) return kZpLinkChanged;
    if (readTeardowns != teardownsNow) return kZpTornDown;
    return kZpMadeGood;
}
inline const char* ZoneProvisionalWhy(int why)
{
    switch (why)
    {
    case kZpMadeGood: return "made good";
    case kZpRecordHeld: return "dropped: a record of the area is held";
    case kZpLinkChanged: return "dropped: the link changed since the read";
    case kZpTornDown: return "dropped: the world was torn down since the read";
    }
    return "dropped: unknown";
}
/* T-823 fold 3: ZoneProvisionalJudge's recordBlocks. fromRecord: the provisional read was a load from a record; recordHeld: a record
   of the area is held now; heldIsNewer: that record is newer than the copy loaded. An area-file read is blocked by any record held;
   a load from a record only by a newer one (its own record is expected to be there). */
inline int ZoneProvisionalBlocks(int fromRecord, int recordHeld, int heldIsNewer)
{
    if (fromRecord != 0) return (recordHeld != 0 && heldIsNewer != 0) ? 1 : 0;
    return (recordHeld != 0) ? 1 : 0;
}
/* T-1391 late writer review fold (store.cpp ZoneNoRecordApply / ZoneFromRecordMarkApply): what a load or read does to the area's kept
   mark. gen: the link generation of the load (< 0: the record list not known); blocks: ZoneProvisionalBlocks (a record held blocks an
   area-file read, a NEWER record held blocks a load from a record); provGen: the link a not-yet-complete record list belongs to (>= 1).
   Set: the mark is made (or renewed) with this load's time and no landed time. Erase: the mark goes - a reload with a newer record
   held leaves no mark, so no adopt. Provisional: the mark goes and the read is remembered for the list's end (its time with it). */
const int kZmSet = 0;
const int kZmErase = 1;
const int kZmProvisional = 2;
inline int ZoneKeptMarkOnLoad(long gen, int blocks, long provGen)
{
    if (gen >= 0 && blocks == 0) return kZmSet;
    if (gen < 0 && blocks == 0 && provGen >= 1) return kZmProvisional;
    return kZmErase;
}
/* A, THE GAME: may a zone copy that was NOT loaded from the record now held be saved over it? hasMark: the copy carries the
   kept mark (loaded on this link from a record, or with no record once the record list was known); markGen / linkGen: the
   link generation the mark was taken on / the generation now; holderSlot: the
   area's holder on this game's AREAMAP (< 0 unknown, nobody or frozen); mySlot: this game's slot (-1 unknown); recordSlot: the slot
   that wrote the record now held (-1 unknown); loadedSince: when this game's own load of the copy ran - the kept mark's loadedAt (0 =
   unknown); sinceLimit: when a newer record by another slot first landed here while the mark stood (0 = none) - the load must be no
   later (same clock as loadedSince). The conditions are tested in this order and the first that fails is the answer.
   T-1391 late writer (owner 1821, F1549, design b): loadedSince was the map's 'loaded here since' (MyMapLoadedSinceTS) until 2026-11-20;
   the world server lists a loading game only after its loading period, so an old holder's unload save landing in that period refused
   every later save of the new holder (T2667: loaded seq 733 at 251.999 s, seq 768 landed, map mark 267.135 s). A reload erases or
   renews the mark, so the load time is this copy's; the holder test (this game holds the area now) is unchanged. */
const int kZaAdopt = 0;           /* every condition holds: the copy is adopted as loaded from the record now held */
const int kZaNoMark = 1;          /* no kept mark: not loaded on this link from a record, nor with no record once the record list was known */
const int kZaLinkDropped = 2;     /* the link dropped (a new generation) since the mark */
const int kZaNotHolder = 3;       /* this game does not hold the area now (or its slot or the holder is unknown) */
const int kZaOwnRecord = 4;       /* the record now held was written by this game's own slot, or its writer is unknown */
const int kZaNotLoadedSince = 5;  /* no load time, or this game's load of the copy came after the newer record landed (or sinceLimit is 0: no time to judge by) */
const int kZaWrittenSince = 6;    /* only for the last game in charge (ZoneLeaverAdoptJudge): another game's record landed after the area was given up (or no time to judge by) */
inline int ZoneKeptAdoptJudge(int hasMark, long markGen, long linkGen, int holderSlot, int mySlot, int recordSlot, double loadedSince, double sinceLimit)
{
    if (hasMark == 0) return kZaNoMark;
    if (markGen != linkGen) return kZaLinkDropped;
    if (mySlot < 0 || holderSlot < 0 || holderSlot != mySlot) return kZaNotHolder;
    if (recordSlot < 0 || recordSlot == mySlot) return kZaOwnRecord;
    if (!(loadedSince > 0.0) || loadedSince > sinceLimit) return kZaNotLoadedSince;
    return kZaAdopt;
}
inline const char* ZoneKeptAdoptWhy(int why)
{
    switch (why)
    {
    case kZaAdopt: return "adopted";
    case kZaNoMark: return "not loaded on this link from a record, nor while no record existed";
    case kZaLinkDropped: return "the link dropped since it was loaded";
    case kZaNotHolder: return "this game does not hold the area";
    case kZaOwnRecord: return "the record is this game's own (or its writer is unknown)";
    case kZaNotLoadedSince: return "this game's load of the area was not from before the record landed (or no landed time)";
    case kZaWrittenSince: return "another game wrote the area after this game gave it up (or no time to judge by)";
    }
    return "unknown";
}
/* T-1322: WHO WAS LAST IN CHARGE OF AN AREA NOBODY HOLDS. A game stops naming an area in its report when the engine starts to unload it,
   so the area map names nobody some seconds before the engine writes the area for the last time. That last save is the work of the game
   that was in charge, and it is the only one that belongs in the record.
     mapKnown  - 1 = an area map of this link, no older than the 5 s every area answer has.
     namedNow  - the slot that map names (< 0 nobody); frozen: that slot's player is not in the world.
     lastNamed - the last slot any area map of this link named for the area (groundsync.h GsHolderStep; -1 none).
     mySlot    - this game's slot (-1 unknown). */
const int kLhNotKnown = 0;      /* no fresh area map, a frozen area, or this game's slot unknown: nothing is decided from who was last */
const int kLhHeld = 1;          /* a game is in charge now */
const int kLhNobodyNever = 2;   /* nobody is, and no game was named on this link */
const int kLhNobodyMine = 3;    /* nobody is, and this game was the last one named */
const int kLhNobodyOther = 4;   /* nobody is, and another game was the last one named */
inline int ZoneLastHolderState(int mapKnown, int namedNow, int frozen, int lastNamed, int mySlot)
{
    if (mapKnown == 0 || frozen != 0) return kLhNotKnown;
    if (namedNow >= 0) return kLhHeld;
    if (lastNamed < 0) return kLhNobodyNever;
    if (mySlot < 0) return kLhNotKnown;
    return lastNamed == mySlot ? kLhNobodyMine : kLhNobodyOther;
}
inline const char* ZoneLastHolderName(int state)
{
    switch (state)
    {
    case kLhNotKnown: return "who is in charge is not known (no fresh area map, or the holder is not in the world)";
    case kLhHeld: return "a game is in charge";
    case kLhNobodyNever: return "nobody is in charge and no game was named on this link";
    case kLhNobodyMine: return "nobody is in charge and this game was the last one named";
    case kLhNobodyOther: return "nobody is in charge and another game was the last one named";
    }
    return "unknown";
}
/* when an area was given up, stepped at every area map after the last-named step: the time of the first map that names nobody after one
   that named a game; 0 = a game is named, or none was */
inline double ZoneGivenUpAt(int namedNow, int lastNamed, double givenUpAt, double now)
{
    if (namedNow >= 0 || lastNamed < 0) return 0.0;
    return givenUpAt > 0.0 ? givenUpAt : now;
}
/* May a save that is NOT behind any newer record go up? Refused only when nobody is in charge and another game was the last one named:
   that game's last save is still to come and carries the area on from the hand-over, and this one, landing between the two, would make
   that game's save the refused one. That holds only for a copy loaded while the other game was still in charge (copyLoadedAt before
   givenUpAt, one clock): a game that loads the area after it was given up is a newcomer not named yet, and nobody else saves its work.
   A time not known (0) holds nothing back. With no record held the save is the area's first copy and always goes up. 1 = it goes up. */
inline int ZoneSaveMayGoUp(int state, int recordHeld, double copyLoadedAt, double givenUpAt)
{
    if (recordHeld == 0 || state != kLhNobodyOther) return 1;
    return (copyLoadedAt > 0.0 && givenUpAt > 0.0 && copyLoadedAt < givenUpAt) ? 0 : 1;
}
/* ZoneKeptAdoptJudge for a copy that IS behind a newer record, with the last game in charge let through: while nobody holds the area and
   this game was the last one named, it is judged as the holder it was - unless another game's record landed at or after the moment the
   area was given up (that work is newer). otherLandedAt: when the newest record of another slot, newer than the loaded copy, landed here;
   givenUpAt: ZoneGivenUpAt; both on loadedSince's clock, 0 = not known. Every other state is judged as before. */
inline int ZoneLeaverAdoptJudge(int state, int hasMark, long markGen, long linkGen, int holderSlot, int mySlot, int recordSlot, double loadedSince, double sinceLimit,
                                double otherLandedAt, double givenUpAt)
{
    const int leaver = (state == kLhNobodyMine) ? 1 : 0;
    const int why = ZoneKeptAdoptJudge(hasMark, markGen, linkGen, leaver != 0 ? mySlot : holderSlot, mySlot, recordSlot, loadedSince, sinceLimit);
    if (why != kZaAdopt || leaver == 0) return why;
    return (otherLandedAt > 0.0 && givenUpAt > 0.0 && otherLandedAt < givenUpAt) ? kZaAdopt : kZaWrittenSince;
}
/* T-1351: is a record (curWrittenAt, curSeq) NEWER than the copy loaded from record (loadedWrittenAt, loadedSeq)? The save gate's own
   test (store.cpp ZoneLoadedCopyOlder calls this): a later stamp, or the same stamp and a higher notebook seq when the loaded seq is
   known (loaded seq 0 = this game's own write, never read as older). 1 = newer. */
inline int ZoneRecordNewerThanLoaded(long long loadedWrittenAt, unsigned long long loadedSeq, long long curWrittenAt, unsigned long long curSeq)
{
    if (curWrittenAt != loadedWrittenAt) return (curWrittenAt > loadedWrittenAt) ? 1 : 0;
    return (loadedSeq != 0 && curSeq > loadedSeq) ? 1 : 0;
}
/* T-1391 F1848 (run T2752): this game UPLOADS its own area save (stamp sentWrittenAt) - the link-up push, the held push at an area map,
   the resend of an own stored answer. Is the copy loaded here that same save, noted as loaded from a record with a known seq? Then the
   note becomes this game's own write (seq 0), as the outage replay does (store.cpp kZoneWriteReplay): the world server stores the upload
   under a new, higher seq and echoes it here, and with the old seq kept ZoneRecordNewerThanLoaded would read that echo - same stamp, higher
   seq - as a newer copy and refuse the area's next save. A different stamp (the loaded copy is not this save), no note, or a note already
   seq 0: untouched. 1 = set the note's seq to 0. */
inline int ZoneUploadMakesLoadedOwn(int hasFromEntry, long long loadedWrittenAt, unsigned long long loadedSeq, long long sentWrittenAt)
{
    if (hasFromEntry == 0 || loadedSeq == 0) return 0;
    return (loadedWrittenAt == sentWrittenAt) ? 1 : 0;
}
/* T-1582 (F2497, run T3359): this game's own area save, held back at world start (no fresh holder answer - an outage for the writer
   decision, store.cpp ZoneSaveApplyImpl) and queued, is resent and TAKEN by the world server, which makes the area's record from it. Is
   the copy loaded here the one that made that save, so that it is now loaded from the record just made? store.cpp ZoneMirrorCommit
   (kZoneWriteReplay). Without the note every later own save of the area is refused (the stale-copy gate, then ZoneKeptAdoptJudge's
   kZaOwnRecord) until the area is unloaded.
   afterLoadWait: the write waited for a load of the area (deferred) - the copy loaded now is that load's, and its own facts set its mark,
   as for a normal save written after a load. hasFromEntry: the copy is already noted as loaded from a record - that note moves to this
   record (the rule before T-1582). nothingLoaded: a teardown or the quit drain. hasNoRecordMark / loadedAt: the kept mark of a read that
   found no record (store.cpp ZoneKeptMark: the read's own time, performance clock, seconds); queuedAt: when this game queued the save the
   resend carries (the newest of a superseded run), same clock - 0 when not known (an entry loaded from the journal, or one queued in an
   earlier world: the times are cleared at a world teardown). The copy made the save only when it was read BEFORE the save was queued: a
   read at or after the queueing is a reload, whose copy is not the save. kZrmMade = note the copy as loaded from the record now made.
   NO LINK TEST (review fold): the mark keeps the link of its read and nothing renews it at a reconnect, so a real outage would never be
   marked. The guard is the world server's take: the resend goes up with version 0, which areafresh::ServerBaseJudge takes only when the
   world server holds no stored copy or the stored copy is this connection's own last upload - so a take proves no other game made the
   area in between; a holder change is refused there too (recNotHolder / recLease). */
const int kZrmMade = 0;
const int kZrmAlready = 1;
const int kZrmReloaded = 2;
const int kZrmNoMark = 3;
const int kZrmNoTime = 4;
const int kZrmAfterLoadWait = 5;
const int kZrmNothingLoaded = 6;
const int kZrmCount = 7;
inline int ZoneResendMakesLoadedOwn(int afterLoadWait, int hasFromEntry, int nothingLoaded, int hasNoRecordMark, double loadedAt, double queuedAt)
{
    if (afterLoadWait != 0) return kZrmAfterLoadWait;
    if (hasFromEntry != 0) return kZrmAlready;
    if (nothingLoaded != 0) return kZrmNothingLoaded;
    if (hasNoRecordMark == 0) return kZrmNoMark;
    if (!(loadedAt > 0.0) || !(queuedAt > 0.0)) return kZrmNoTime;
    if (loadedAt >= queuedAt) return kZrmReloaded;
    return kZrmMade;
}
inline const char* ZoneResendMarkWhy(int v)
{
    switch (v)
    {
    case kZrmMade: return "marked";
    case kZrmAlready: return "it was already noted as loaded from a record - that note now names the record just made";
    case kZrmReloaded: return "the area was read again at or after the save was queued - the copy loaded now is not the one that made it";
    case kZrmNoMark: return "no mark of a read that found no record (not read on this link with the record list known, or the mark was dropped)";
    case kZrmNoTime: return "no time of the read or of the queueing (an entry loaded from the journal, or queued in an earlier world)";
    case kZrmAfterLoadWait: return "the write waited for a load of the area - that load's own facts set its mark, as for a normal save";
    case kZrmNothingLoaded: return "a teardown or the quit drain - nothing is loaded";
    }
    return "unknown";
}
/* T-1351 (run T2381): may a record of a zone with a kept mark, written by ANOTHER slot, set the mark's "a newer record landed" time
   (the sinceLimit ZoneKeptAdoptJudge is given)? hasFromEntry: this game holds a loaded-from-record entry for the zone (the record its
   copy was loaded from, or adopted as); then only a record NEWER than that one sets it - a re-publish of the same record (the
   end-of-first-snapshot loop re-publishes every kept record) or of an older one leaves it unset, else the landed time lands before
   the area's own loaded mark and the kept-in-step test refuses every save for good. No entry: set (the behaviour before T-1351).
   1 = set it. */
inline int ZoneRecordLandedSets(int hasFromEntry, long long loadedWrittenAt, unsigned long long loadedSeq, long long curWrittenAt, unsigned long long curSeq)
{
    if (hasFromEntry == 0) return 1;
    return ZoneRecordNewerThanLoaded(loadedWrittenAt, loadedSeq, curWrittenAt, curSeq);
}

/* T-1279 (owner decision 1580, 2026-11-09: "a save of your own area that gets refused will be logged as a fault rather than only
   counted"; owner rule 1556: a game is in charge of an area it has loaded). Does NO OTHER game hold the area a zone save was refused
   for, and was the area in this game's charge? Refused while another game holds the area is the holder rule working (a debug line, as
   before). holderSlot: the area's holder on this game's AREAMAP (< 0 unknown, nobody or frozen); lastNamed: the last slot named for it on
   this link (-1 none); mySlot: this game's slot (-1 unknown). The counter (zoneStaleCopyRefused) counts every refusal, as before.
   T-1322: with no holder, a refusal after ANOTHER game was named last is that game's area: an ordinary line. With no game named on this
   link (a new link has no names yet), or this game's slot unknown, nothing says the area was another game's, so it stays a fault - a loss
   is never left unsaid. 1 = this game's own area, or not known to be another's.
   T-1391 (F1577, 2026-11-20): this alone no longer makes a FAULT - ZoneRefusedSaveLabel below decides from the comparison too
   (T2677: B threw away its own OLD copies after the holder left; all 9 'FAULT' lines compared 'No difference in the kinds compared'). */
inline int ZoneRefusedSaveIsFault(int holderSlot, int lastNamed, int mySlot)
{
    if (holderSlot >= 0) return (mySlot >= 0 && holderSlot == mySlot) ? 1 : 0;
    return (lastNamed < 0 || mySlot < 0 || lastNamed == mySlot) ? 1 : 0;
}
/* T-1391 (F1577 / F1578): the outcome of comparing a zone copy with a record's copy (zonediff.h CompareLine) */
const int kZcSame = 0;      /* no difference in the kinds compared */
const int kZcDiffers = 1;   /* a compared kind differs */
const int kZcUnread = 2;    /* a copy could not be read (or compared): not known */
/* T-1391 (F1577): THE LABEL of a refused zone save, from the real fact. compared: the outcome of comparing the refused copy with the
   record it was refused for (kZc*). A FAULT only when the comparison found a difference in a compared kind and no other game holds
   the area now; with no difference nothing was lost (a plain line, counted apart); a copy that could not be read is said as not known
   (an error line of its own - a loss is not ruled out). Another game holding the area is the holder rule, whatever the comparison.
   T-1391 (F1611, 2026-11-20): `compared` is now the outcome of THIS game's own work since its loaded copy (zonediff.h OwnWorkOf, via
   store.cpp ZoneOwnWorkSay): kZcDiffers = the refused copy has things added or changed since this game's loaded copy, kZcSame = none,
   kZcUnread = not known - no longer the comparison with the newest record (T2689: its extra things and engine noise read as a loss).
   T-1587 (T3476, 2026-12-14): the own work is measured one way only (added or changed) beyond the newest record this game holds, and
   from its loaded copy only when that record's copy cannot be read (zonediff.h OwnWorkBasePick): a first loaded copy older than another
   game's newer copy read that game's things as this game's work. */
const int kZrlHolderRule = 0;   /* another game holds the area, or was the last one named for it: a debug line */
const int kZrlFault = 1;        /* no other game holds it and a compared kind differs: the FAULT line */
const int kZrlNothingLost = 2;  /* no other game holds it and no difference in the kinds compared: nothing was lost */
const int kZrlUncompared = 3;   /* no other game holds it and a copy could not be read: whether anything was lost is not known */
inline int ZoneRefusedSaveLabel(int holderSlot, int lastNamed, int mySlot, int compared)
{
    if (ZoneRefusedSaveIsFault(holderSlot, lastNamed, mySlot) == 0) return kZrlHolderRule;
    if (compared == kZcDiffers) return kZrlFault;
    if (compared == kZcSame) return kZrlNothingLost;
    return kZrlUncompared;
}
/* T-1279 fold (review finding 6): the FAULT line is said ONCE PER AREA PER LOAD (the counter keeps counting every refusal). saidBefore
   = this area's line was said before; saidLoad = the load number (the world teardown count) it was said in; loadNow = this one.
   1 = say it now. */
inline int ZoneFaultLineDue(int saidBefore, long long saidLoad, long long loadNow) { return (saidBefore == 0 || saidLoad != loadNow) ? 1 : 0; }

/* T-1329 (design C; owner decision 1598 a, 2026-11-12): AN EMPTY AREA RECORD. Kenshi's one-area save (saveLevelData 0x36DCA0) writes
   the area file only when the area holds something to save; otherwise it deletes the old file and sets ZoneMap+0x24 ("has a file") to
   0 (build/decomp_36dca0.txt:263-291). The game that saved then publishes an EMPTY area record: these exact bytes in place of an area
   file, stamped as any area record. The world server stores, judges and forwards it as any area record (zonecheck::Readable takes
   it), so it replaces an older copy and answers later askers; a game holding it gives the area read a path where no file is
   (ZoneReadServe kZrdNoFile), so Kenshi builds the base area. The bytes cannot be an area file Kenshi wrote (an area file is the
   duplicate report's layout, which these do not read as). */
const char kZoneEmptyMark[] = "SWAREA-EMPTY-1\n";
const size_t kZoneEmptyMarkLen = 15;   /* the bytes of kZoneEmptyMark, without its terminating zero */
inline void ZoneEmptyEncode(std::vector<char>* out) { out->assign(kZoneEmptyMark, kZoneEmptyMark + kZoneEmptyMarkLen); }
/* 1 = exactly the EMPTY mark */
inline int ZoneEmptyIsRaw(const unsigned char* b, size_t n)
{
    if (b == 0 || n != kZoneEmptyMarkLen) return 0;
    for (size_t i = 0; i < n; ++i) if (b[i] != (unsigned char)kZoneEmptyMark[i]) return 0;
    return 1;
}
inline int ZoneEmptyIs(const std::vector<char>& v) { return v.empty() ? 0 : ZoneEmptyIsRaw((const unsigned char*)&v[0], v.size()); }
/* THE AREA READ (the game's swap, store.cpp detour_sfsReadFile): gateOn - the swap may serve at all; haveRec - a record of the area
   is held; fileNamed - it names a mirror file; empty - that record is EMPTY. kZrdOwnFile: Kenshi reads its own file (as before);
   kZrdNoFile: the read is given a path where no file is (ZoneNoFilePath) - Kenshi's load fails and it builds the base area, and its
   next own save of the area deletes any stale local file; kZrdRecord: the record's file, by the swap's own further checks. */
const int kZrdOwnFile = 0, kZrdNoFile = 1, kZrdRecord = 2;
inline int ZoneReadServe(int gateOn, int haveRec, int fileNamed, int empty)
{
    if (gateOn == 0 || haveRec == 0 || fileNamed == 0) return kZrdOwnFile;
    return empty != 0 ? kZrdNoFile : kZrdRecord;
}
/* the path an EMPTY record's read is given: the mirror file's own name inside a folder that is never made, so no file is there and
   the name Kenshi gives the area is unchanged */
inline std::string ZoneNoFilePath(const std::string& mirrorFile)
{
    const size_t slash = mirrorFile.find_last_of("\\/");
    if (slash == std::string::npos) return std::string("no-file-empty-area\\") + mirrorFile;
    return mirrorFile.substr(0, slash + 1) + "no-file-empty-area\\" + mirrorFile.substr(slash + 1);
}
/* THE HOLDER'S WRITE (AREA_FRESH WRITE round): nothing was published, and Kenshi's save set ZoneMap+0x24 (hasFile: 1 = it wrote an
   area file, 0 = it saved nothing, -1 = not read). T-1329 fold 1 (F2): either answer from the save that published nothing is a FAULT
   (it ends the asker's wait) - a written file that sent nothing, or an EMPTY area whose record a gate refused (the stale-copy gate,
   the area's read still due); only "not read" keeps the reason as it was (notPublished). T-1329 fold 2 (re-check item 4): NOT when
   the area's read is still due here (readDue = ZoneMapContent+0x108, 1): this game has nothing newer than the world server's record
   (owner 1580 a), so the round answers notPublished and the asker keeps waiting for the record - its next ask's WRITE round, after
   this game's own read ran (its own wait is answered from the world server's records: it is the area's holder), writes a file or an
   EMPTY. readDue -1 = not read: judged as not due. */
inline int ZoneNotPublishedIsFault(int hasFile, int readDue) { return (hasFile == 1 || (hasFile == 0 && readDue != 1)) ? 1 : 0; }
/* T-1329 fold 1 (F1): ZoneMap+0x24 = 0 says the area's CONTAINER was empty when Kenshi saved it - an area whose read has not run yet
   (its load still due, or held by the mod's wait - AfSetRetryPod re-arms the same flag) saves empty too. readDue: the engine's own
   "this area's read is still due" byte, ZoneMapContent+0x108 (set when a load starts - decomp_a0d6a0 / a1a330; cleared by 0x9FF730
   just before it runs the read 0x9FEC00 - decomp_9ff730.txt:19-22; set again by the mod while it holds the read). 1 = an EMPTY area
   record may be published (Kenshi saved nothing AND this area's read ran here); 0 = not (a file was written, the byte was not read,
   or the read is still due - the empty container is the unread area, not an empty one). */
inline int ZoneEmptyMayPublish(int hasFile, int readDue) { return (hasFile == 0 && readDue == 0) ? 1 : 0; }
/* T-1329 fold 1 (F4): an EMPTY queued off the main thread (an unload on a worker) is stamped only when the queue drains, so it is
   dropped when a main-thread save of the same area came after it was queued (a newer state - it must not be overwritten). queuedSeq /
   lastMainSaveSeq: one counter both draw from (0 = no main-thread save of the area). 1 = drop it. */
inline int ZoneQueuedEmptyStale(long long queuedSeq, long long lastMainSaveSeq) { return lastMainSaveSeq > queuedSeq ? 1 : 0; }

/* T-1443 (F1379 design b; fold 1, F1382 SHOULD 2): NO AREA RECORD OF THIS GAME'S OWN SAVE LEAVES WITH AN UNKNOWN OWNER. The owner field
   (storemeta.h) is the writer's slot, 0xFFFFFFFF unknown. At the send (store.cpp SendRecordAny) an unknown owner is stamped with this
   game's own owner field (myField) ONLY on a record this game's own area save produced while it had no slot (ownSlotlessSave - marked
   on the save road, ZoneOwnSaveMarked, never by the WELCOME's re-push); while this game still has none that record is not sent (kept
   here, file and record, for a later send). Any other record keeps its owner as it is - an unknown one included (another game's record
   re-pushed): its writer is not this game. */
const unsigned int kZoneOwnerUnknown = 0xFFFFFFFFu;
enum { kZsSendAsIs = 0, kZsSendStamped = 1, kZsHoldNoSlot = 2 };
inline int ZoneSendOwnerDecide(unsigned int owner, unsigned int myField, int ownSlotlessSave, unsigned int* out)
{
    if (out) *out = owner;
    if (owner != kZoneOwnerUnknown || ownSlotlessSave == 0) return kZsSendAsIs;
    if (myField == kZoneOwnerUnknown) return kZsHoldNoSlot;
    if (out) *out = myField;
    return kZsSendStamped;
}
/* the save road's mark: this game's own area save of `stamp` (its writtenAt) was made with no slot (markStamp = the stamp marked) */
inline int ZoneOwnSaveMarked(int haveMark, long long markStamp, long long stamp) { return (haveMark != 0 && markStamp == stamp) ? 1 : 0; }
/* the copy held here takes the stamped owner too only when it IS that save (unknown owner, the same stamp) - never another record */
inline int ZoneHeldRelabel(int decision, unsigned int heldOwner, long long heldWrittenAt, long long stamp)
{
    return (decision == kZsSendStamped && heldOwner == kZoneOwnerUnknown && heldWrittenAt == stamp) ? 1 : 0;
}

}   /* namespace zonerec */

#endif

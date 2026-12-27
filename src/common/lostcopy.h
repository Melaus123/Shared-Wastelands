#ifndef SW_COMMON_LOSTCOPY_H
#define SW_COMMON_LOSTCOPY_H
/* A LOST COPY AND THE ASK TO SEND IT AGAIN (game-to-game MSG_RESEND). Pure: no engine, no network - the offline suite tests every
   decision here.

   A copy is LOST when this game's engine put away its copy of another game's character (the area the copy stood in went to sleep
   here; the copy's temporary group is not saved, so the copy is gone) while the owner still runs the character, or when the owner
   streams a character this game holds no copy of. The owner's announce mark still says "sent", so nothing on the owner's side would
   send it again. This game keeps a row per lost uid (who owns it, where it last stood) and, while that spot is kept
   here (see VISIT), ASKS the owner to send the character again. The owner sends its full state (CONTEXT, SPAWN, looks, STATE, COMBATMODE,
   INTENT) to this game alone and ANSWERS with a verdict per uid. A uid whose SPAWN this game's own table refused is never booked
   (the owner was told by NOT_SHOWN; a re-send would be refused the same way).

   The asks are limited by state, not by a clock. A VISIT is an unbroken stretch in which the row's spot reads as KEPT here (its
   area loaded and not within the engine's edge strip of a side whose neighbour area is not loaded) and stays in one sector (the owner moving the character into another sector starts a new visit); the row lives for the whole
   visit, also while the copy is back (HERE). An ask goes out only while no copy is here (the same test that writes the BACK
   line), never while an earlier ask of the same visit awaits its answer (an answer not here after kLostAnswerLooks looks is taken
   as lost, and the row asks again), and inside a visit only from a row that is WAITING, or BACKING OFF for kLostBackoffLooks looks
   after an answer that sent nothing for a passing reason (HELD, NO BODY, FAILED, NO ROAD; NOT IN AREA, which this build never
   sends). An answer of SENT, NOT ANNOUNCED or NOT MINE, and a copy that came back in this visit, wait for the next visit, because a copy the engine puts away again on the same kept ground would be put away
   again at once, and the owner's own paths (the hand-over's settle re-send, the announce pass, OWNER_MOVED) send it then. The
   SPAWN that makes the copy marks the row HERE at once (LostArrived), before any look. At most kLostAsksPerVisit asks a visit, an
   ask whose send found no road counted like a sent one, once per road outage. A spot that is not kept here is never asked for:
   a copy made there would be put away again at once.

   WIRE: kind u8 (kRsAsk / kRsAnswer) | n u8 (1..kResendMax) | n x (uid u32 | verdict u8)      2 + 5n bytes, little-endian.
   In an ASK every verdict is kRvAsk (0). */
#include <vector>
#include <set>
#include <cstddef>

namespace lostcopy {

enum { kRsAsk = 1, kRsAnswer = 2 };
const unsigned int kResendMax = 32;
enum { kRvAsk = 0, kRvSent = 1, kRvHeld = 2, kRvNotAnnounced = 3, kRvNotMine = 4, kRvNoBody = 5, kRvFailed = 6, kRvNoRoad = 7, kRvNotInArea = 8, kRvMax = 8 };
enum { kRsDecodeOk = 0, kRsDecodeShort = 1, kRsDecodeBadKind = 2, kRsDecodeBadCount = 3, kRsDecodeBadUid = 4, kRsDecodeBadVerdict = 5 };

inline const char* ResendVerdictName(int v)
{
    switch (v)
    {
    case kRvAsk:          return "asked";
    case kRvSent:         return "sent again";
    case kRvHeld:         return "held (a hand-over is in flight; sent when it settles)";
    case kRvNotAnnounced: return "not announced by its owner (its announce pass decides)";
    case kRvNotMine:      return "not the answering game's character";
    case kRvNoBody:       return "no readable body on its owner";
    case kRvFailed:       return "its send failed";
    case kRvNoRoad:       return "no road to the asking game";
    case kRvNotInArea:    return "not where the asking game's engine keeps it (an older build's answer; nothing sent)";
    default:              return "?";
    }
}

/* False (nothing written) for a bad kind, 0 or more than kResendMax entries, sizes that differ, a uid 0, or a verdict that does not
   fit the kind (an ASK carries kRvAsk only; an ANSWER kRvSent..kRvMax). */
inline bool EncodeResend(std::vector<unsigned char>* out, int kind, const std::vector<unsigned int>& uids, const std::vector<int>& verdicts)
{
    if (out == 0 || (kind != kRsAsk && kind != kRsAnswer) || uids.empty() || uids.size() > kResendMax || uids.size() != verdicts.size()) return false;
    for (size_t i = 0; i < uids.size(); ++i)
    {
        if (uids[i] == 0) return false;
        if (kind == kRsAsk ? verdicts[i] != kRvAsk : (verdicts[i] < kRvSent || verdicts[i] > kRvMax)) return false;
    }
    out->clear();
    out->push_back((unsigned char)kind);
    out->push_back((unsigned char)uids.size());
    for (size_t i = 0; i < uids.size(); ++i)
    {
        for (int b = 0; b < 4; ++b) out->push_back((unsigned char)((uids[i] >> (8 * b)) & 0xFFu));
        out->push_back((unsigned char)verdicts[i]);
    }
    return true;
}
/* Nothing is written on a refusal. Bytes past the n entries are ignored. */
inline int DecodeResend(const unsigned char* p, size_t size, int* kind, std::vector<unsigned int>* uids, std::vector<int>* verdicts)
{
    if (p == 0 || kind == 0 || uids == 0 || verdicts == 0 || size < 2) return kRsDecodeShort;
    const int k = (int)p[0];
    const size_t n = (size_t)p[1];
    if (k != kRsAsk && k != kRsAnswer) return kRsDecodeBadKind;
    if (n == 0 || n > kResendMax) return kRsDecodeBadCount;
    if (size < 2 + 5 * n) return kRsDecodeShort;
    std::vector<unsigned int> u; std::vector<int> v;
    for (size_t i = 0; i < n; ++i)
    {
        const unsigned char* e = p + 2 + 5 * i;
        unsigned int x = 0;
        for (int b = 0; b < 4; ++b) x |= ((unsigned int)e[b]) << (8 * b);
        if (x == 0) return kRsDecodeBadUid;
        const int vv = (int)e[4];
        if (k == kRsAsk ? vv != kRvAsk : (vv < kRvSent || vv > kRvMax)) return kRsDecodeBadVerdict;
        u.push_back(x); v.push_back(vv);
    }
    *kind = k; uids->swap(u); verdicts->swap(v);
    return kRsDecodeOk;
}

/* THE OWNER: what an ask for one uid gets. SENT means "send its full state to the asker now"; HELD means the hand-over's settle
   sends it; every other verdict sends nothing. Where the character stands is not tested here: the asker's own SPAWN check reads its
   live engine when the state arrives and books the uid instead of making a copy that engine would not keep (SpawnKeepDecide), while
   this game's map of the asker can lag it - a keep test here would only cost the asker visits. kRvNotInArea stays decodable (an
   older build's answer); this build never gives it. */
inline int ResendOwnerVerdict(int uidMine, int handoverPending, int announced, int readsOk)
{
    if (!uidMine) return kRvNotMine;
    if (handoverPending) return kRvHeld;
    if (!announced) return kRvNotAnnounced;
    if (!readsOk) return kRvNoBody;
    return kRvSent;
}

/* THE ASKER: may this uid be booked at all? Never this game's own, never one with no owner on record, never one whose SPAWN this
   game's table refused (a re-send would be refused again). */
inline int LostNoteAllowed(int uidMine, int ownerKnown, int refusedHere)
{
    return (!uidMine && ownerKnown && !refusedHere) ? 1 : 0;
}
/* THE OWNER A ROW ASKS: this game's owner record of the uid when it has one (recordKnown, recordKey); otherwise, for a row booked from
   a held MOVE (rowFromMove: its SPAWN never reached this game, so no record exists), the key of the game that streams it (rowKey).
   Answers 1 with *key set; 0 when no owner is known (the row goes). */
inline int LostRowOwner(int recordKnown, unsigned int recordKey, int rowFromMove, unsigned int rowKey, unsigned int* key)
{
    if (recordKnown) { if (key) *key = recordKey; return 1; }
    if (rowFromMove && rowKey != 0) { if (key) *key = rowKey; return 1; }
    return 0;
}
/* THE KEEP MARGIN of the lost-copy reads (the SPAWN gate and the book's look): how far beyond the engine's own 160-unit edge strip
   (cooplo::kEngineEdgeStrip) a centre must stand from an area side whose neighbour area is not loaded here to read as kept. 0 is the
   engine's own rule. A copy made just outside the strip that walks into it is put away after the engine's 4 s grace and booked again
   with its spot (NotifyDespawn), asked for at its next visit; any margin would hide a character this engine keeps, with nothing to
   correct it while the character stands still. (The hand-over's cooplo::kKeepMarginUnits, 250, is a different question: whether a
   squad handed over stays kept while it walks on.) */
const float kLostKeepMarginUnits = 0.0f;
/* A SPAWN FOR ANOTHER GAME'S CHARACTER, ON THE RECEIVER: is the copy made, or the uid booked at the SPAWN's spot? A copy made where
   this game's engine will not keep it (its area not loaded, or within the edge strip of a side whose neighbour area is not loaded,
   widened by kLostKeepMarginUnits) is put away by that engine 4 s later, so the uid is BOOKED instead and its owner asked for it when the
   spot is kept here. spotRead (LostSpawnSpotRead): 1 kept, 0 not kept, -1 no live read - the copy is made as before and the creation
   core decides. A uid this game runs, one whose copy is here already (a repeat: the creation core's own rules), or one this game
   holds a body of its own world for (twinHere: the creation core adopts that body as the copy, spawn.cpp AdoptExistingTwin - no new
   copy is made) goes on as before. */
enum { kSkMake = 0, kSkBook = 1 };
inline int SpawnKeepDecide(int uidMine, int copyHere, int spotRead, int twinHere = 0)
{
    if (uidMine || copyHere || twinHere) return kSkMake;
    return spotRead == 0 ? (int)kSkBook : (int)kSkMake;
}
/* spotRead from the live reads a lost-copy look takes: worldUp = a running world with engine writes allowed; zoneLoaded = the engine's
   zone byte at the spot (1 / 0 / -1); engineKeeps = the engine's keep test at the spot with kLostKeepMarginUnits (1 / 0 / -1; read only
   when zoneLoaded is 1). standIn: the copy is made in a stand-in faction (T-1008, owner 1971 road b): the mod's keep-check hook keeps such
   a squad wherever it stands in its own loaded area, so its loaded area alone is kept and engineKeeps is not read. */
inline int LostSpawnSpotRead(int worldUp, int zoneLoaded, int engineKeeps, int standIn = 0)
{
    if (!worldUp) return -1;
    if (zoneLoaded == 0) return 0;
    if (zoneLoaded != 1) return -1;
    if (standIn) return 1;
    return engineKeeps == 1 ? 1 : (engineKeeps == 0 ? 0 : -1);
}

/* THE ASKER'S BOOK. */
enum { kLcWaiting = 0, kLcAsked = 1, kLcAnswered = 2, kLcRefused = 3, kLcHere = 4, kLcBackoff = 5 };
const int kLostAsksPerVisit = 3;
const int kLostAnswerLooks = 5;    /* once-a-second looks an ASKED row waits for its answer before it is taken as lost and asked again */
const int kLostBackoffLooks = 3;   /* once-a-second looks a row waits after an answer that sent nothing for a passing reason */
/* 2048 rows of 68 bytes (136 KB): every character of another game near this game's area but where this engine does not keep it can
   hold a row (its SPAWN was booked, not made); LostFind and the once-a-second look walk the rows. */
const size_t kLostBookMax = 2048;
struct LostRow
{
    unsigned int uid, ownerKey;
    float x, y, z;
    int hasPos;
    int state;            /* kLc* */
    int asksThisVisit;    /* asks made (sent or not) since the spot last became kept here */
    int loadedPrev;       /* the spot read as kept here at the last look */
    int asksTotal;        /* asks sent over the row's life */
    int noRoad;           /* the last ask found no road: further no-road asks in the same outage are not counted again */
    int hereMoves;        /* MOVEs seen for the copy since it came back (HERE) */
    int backThisVisit;    /* the copy came back during this visit: a loss in the same visit is not asked for */
    int edgeWaitLine;     /* the caller wrote its edge-strip WAIT line for this waiting stretch (no decision here reads it) */
    int ownerFromMove;    /* booked from a held MOVE: no owner record here, ownerKey is the MOVEs' sender (LostRowOwner) */
    int waitLooks;        /* once-a-second looks since the last ask went out (ASKED) or the last passing refusal (BACKOFF) */
    int standIn;          /* T-1008: the copy is made in a stand-in faction - its spot is kept wherever its own area is loaded (LostSpotKept) */
    LostRow() : uid(0), ownerKey(0), x(0.0f), y(0.0f), z(0.0f), hasPos(0), state(kLcWaiting), asksThisVisit(0), loadedPrev(0), asksTotal(0),
                noRoad(0), hereMoves(0), backThisVisit(0), edgeWaitLine(0), ownerFromMove(0), waitLooks(0), standIn(0) {}
};
struct LostBook
{
    std::vector<LostRow> rows;
    long long full;   /* rows dropped (the oldest) to make room */
    LostBook() : full(0) {}
};
/* The sector of one world coordinate: floor((147456 + c) / 4608). */
inline int LostSectorOf(float c)
{
    const float v = (147456.0f + c) / 4608.0f;
    int s = (int)v;
    if ((float)s > v) --s;
    return s;
}
/* Is the row's spot KEPT here: its area loaded (zoneLoaded, the engine's zone byte) and the engine keeping a squad at that spot
   (engineKeeps: not within the edge strip of a side whose neighbour area is not loaded). Each reads 1 yes, 0 no, -1 unreadable;
   only 1 and 1 is kept. standIn: the row's copy is made in a stand-in faction (LostRow::standIn; T-1008, owner 1971 road b) - the mod's
   keep-check hook keeps it wherever it stands in its own loaded area, so its loaded area alone is kept (engineKeeps not read). */
inline int LostSpotKept(int zoneLoaded, int engineKeeps, int standIn = 0)
{
    if (zoneLoaded != 1) return 0;
    return (standIn || engineKeeps == 1) ? 1 : 0;
}
/* T-1008 fold (MED-1): THE STAND-IN WORD of a uid - which uids' last SPAWN named a stand-in faction, so a row booked after the copy is
   gone (the engine put it away) reads its spot by the stand-in rule. Only a stand-in word is held: a SPAWN naming any other faction
   erases the uid (StandInWordNote 0), and the uid goes when its row and copy are forgotten for good - DESPAWN, UNLOAD, the owner row
   ending with the session, the withdrawal of a held MOVE's booking (StandInWordForget from session.cpp LostCopyForget) - and with the
   whole book. At `cap` uids a new stand-in word is not held and is counted in `full` (the REPORT line's lostCopy standInFull): that uid's
   later row reads by the engine's own edge rule, the old answer, not silently. */
const size_t kStandInWordMax = 8192;
struct StandInWords
{
    std::set<unsigned int> uids;
    long long full;
    StandInWords() : full(0) {}
};
/* 1 = held now (new or already), 0 = erased or not held (a SPAWN naming any other faction), -1 = the cap was reached (counted), -2 uid 0 */
inline int StandInWordNote(StandInWords* w, unsigned int uid, int standIn, size_t cap = kStandInWordMax)
{
    if (w == 0 || uid == 0) return -2;
    if (!standIn) { w->uids.erase(uid); return 0; }
    if (w->uids.count(uid) != 0) return 1;
    if (w->uids.size() >= cap) { ++w->full; return -1; }
    w->uids.insert(uid);
    return 1;
}
inline void StandInWordForget(StandInWords* w, unsigned int uid) { if (w != 0) w->uids.erase(uid); }
/* the word a booking passes to LostNote: 1 = its last SPAWN named a stand-in, -1 = not held (the row keeps its word, a new row 0) */
inline int StandInWordOf(const StandInWords& w, unsigned int uid) { return w.uids.count(uid) != 0 ? 1 : -1; }
inline int LostFind(const LostBook& b, unsigned int uid)
{
    for (size_t i = 0; i < b.rows.size(); ++i) if (b.rows[i].uid == uid) return (int)i;
    return -1;
}
/* The row that makes room when the book is full: the oldest HERE row (its copy is here, so nothing is lost - the engine putting the
   copy away books it again, with its spot), else the oldest row (a row of a uid with an owner record is booked again by its owner's
   next MOVE, at that MOVE's spot - replicate.cpp ApplyRemoteMove; one booked from held MOVEs by the next held MOVE's expiry). */
inline size_t LostEvictIndex(const LostBook& b)
{
    for (size_t i = 0; i < b.rows.size(); ++i) if (b.rows[i].state == kLcHere) return i;
    return 0;
}
/* Note (or refresh) a lost uid: its owner and, when known, where it stands now. A new row starts WAITING with no visit; a refreshed
   row keeps its visit and its count (a copy lost again on the same kept ground spends the same budget) unless its new spot is in
   another sector (the next kept look starts a new visit), and a HERE row is lost again (WAITING); a row whose owner changed
   starts again (the new owner was never asked). Past kLostBookMax a row makes room (LostEvictIndex)
   (counted in `full`). fromMove: this booking names the owner by a held MOVE's sender, not by an owner record (the row's
   ownerFromMove takes the latest booking's word). standIn: 1 / 0 = this booking knows whether the copy is made in a stand-in faction
   (the row's standIn takes it); -1 = it does not know (a refreshed row keeps its word, a new row starts 0, the engine's own rule).
   Answers 1 for a new row, 0 for a refreshed one, -1 for uid 0. */
inline int LostNote(LostBook* b, unsigned int uid, unsigned int ownerKey, int hasPos, float x, float y, float z, int fromMove = 0, int standIn = -1)
{
    if (b == 0 || uid == 0) return -1;
    const int i = LostFind(*b, uid);
    if (i >= 0)
    {
        LostRow& r = b->rows[(size_t)i];
        if (r.ownerKey != ownerKey) { r.ownerKey = ownerKey; r.state = kLcWaiting; r.asksThisVisit = 0; r.loadedPrev = 0; r.backThisVisit = 0; r.waitLooks = 0; }
        if (r.state == kLcHere) r.state = kLcWaiting;
        r.ownerFromMove = fromMove ? 1 : 0;
        if (standIn >= 0) r.standIn = standIn ? 1 : 0;
        if (hasPos)
        {
            if (r.hasPos && (LostSectorOf(r.x) != LostSectorOf(x) || LostSectorOf(r.z) != LostSectorOf(z))) r.loadedPrev = 0;
            r.x = x; r.y = y; r.z = z; r.hasPos = 1;
        }
        return 0;
    }
    if (b->rows.size() >= kLostBookMax) { b->rows.erase(b->rows.begin() + (std::ptrdiff_t)LostEvictIndex(*b)); ++b->full; }
    LostRow r;
    r.uid = uid; r.ownerKey = ownerKey; r.x = hasPos ? x : 0.0f; r.y = hasPos ? y : 0.0f; r.z = hasPos ? z : 0.0f;
    r.hasPos = hasPos ? 1 : 0; r.state = kLcWaiting; r.asksThisVisit = 0; r.loadedPrev = 0; r.asksTotal = 0; r.noRoad = 0; r.hereMoves = 0;
    r.backThisVisit = 0; r.edgeWaitLine = 0; r.ownerFromMove = fromMove ? 1 : 0; r.standIn = standIn > 0 ? 1 : 0;
    b->rows.push_back(r);
    return 1;
}

/* One look at a row: DROP it, KEEP it while the copy is here, WAIT, or ASK. `haveCopy`: the copy exists here now; `ownerOk`: its
   owner is on record and is not this game; `loadedHere`: the row's spot reads as KEPT here now (LostSpotKept; a row with no spot is
   never kept). A copy that is here keeps its row until the visit ends (HERE); the row goes when the copy is here and the visit
   is over, or when the owner record is gone. With no copy here on kept ground: a new visit asks; inside a visit, within the
   budget and not after the copy came back in this visit, a WAITING row asks, an ASKED row asks again once kLostAnswerLooks
   once-a-second looks passed without its answer (taken as lost), a BACKOFF row once kLostBackoffLooks passed; ANSWERED (SENT) and
   REFUSED (NOT ANNOUNCED, NOT MINE) wait for the next visit. The caller then applies LostLookApply to a row it did not drop. */
enum { kLaWait = 0, kLaAsk = 1, kLaDrop = 2, kLaHere = 3 };
inline int LostLookDecide(int haveCopy, int ownerOk, int loadedHere, const LostRow& r)
{
    const int loaded = (loadedHere && r.hasPos) ? 1 : 0;
    if (!ownerOk) return kLaDrop;
    if (haveCopy) return (loaded && r.loadedPrev) ? kLaHere : kLaDrop;
    if (!loaded) return kLaWait;
    if (!r.loadedPrev) return kLaAsk;                                    /* a new visit: every earlier answer is history */
    if (r.backThisVisit || r.asksThisVisit >= kLostAsksPerVisit) return kLaWait;
    if (r.state == kLcAsked) return r.waitLooks >= kLostAnswerLooks ? kLaAsk : kLaWait;     /* the answer is owed until then */
    if (r.state == kLcBackoff) return r.waitLooks >= kLostBackoffLooks ? kLaAsk : kLaWait;
    return r.state == kLcWaiting ? kLaAsk : kLaWait;                     /* ANSWERED, REFUSED: the next visit */
}
/* The row after a look that did not drop it. A sent ASK counts against the visit (ASKED) and starts its wait from 0. An ASK that
   found no road leaves the row's state for the next look and counts once per road outage: the first no-road ask of an outage is
   counted, the ones after it are not, until an ask goes out again. A copy that comes back (HERE) starts counting its MOVEs from 0
   and marks the visit. A new visit starts the count and the mark again; an ask that awaits its answer stays ASKED. `loadedHere`: as
   LostLookDecide's (kept here). `tick`: the once-a-second look (LostCopyTick) - only those run down an ASKED row's wait and a
   BACKOFF row's back-off (a look at a MOVE is not a second). */
inline void LostLookApply(LostRow* r, int loadedHere, int action, int sent, int tick = 0)
{
    if (r == 0) return;
    const int loaded = (loadedHere && r->hasPos) ? 1 : 0;
    if (action == kLaHere) { if (r->state != kLcHere) r->hereMoves = 0; r->state = kLcHere; r->backThisVisit = 1; r->loadedPrev = loaded; return; }
    if (loaded && !r->loadedPrev) { r->asksThisVisit = 0; r->backThisVisit = 0; if (r->state != kLcAsked) r->state = kLcWaiting; }
    r->loadedPrev = loaded;
    if (action == kLaAsk)
    {
        if (sent) { ++r->asksThisVisit; r->state = kLcAsked; ++r->asksTotal; r->noRoad = 0; r->waitLooks = 0; }
        else if (!r->noRoad) { ++r->asksThisVisit; r->noRoad = 1; }
    }
    else if (tick && (r->state == kLcAsked || r->state == kLcBackoff)) ++r->waitLooks;
}
/* Did this no-road ask start an outage (the first of it - the one worth a line)? Read BEFORE LostLookApply. */
inline int LostNoRoadFirst(const LostRow& r) { return r.noRoad ? 0 : 1; }
/* A copy that has stayed back is trusted again: after kLostHereMovesReset MOVEs of its owner seen while it is HERE (the owner's
   own stream, not a clock), the visit's count and its came-back mark start again, so a real loss much later in the same stay is
   asked for. n: the MOVEs this one stands for (somebody who stands still is reported once a second, followplay::ReportsLeftOut).
   Answers 1 when the count was reset. */
const int kLostHereMovesReset = 600;
inline int LostHereMoveSeen(LostRow* r, int n = 1)
{
    if (r == 0 || r->state != kLcHere || n < 1) return 0;
    r->hereMoves += n;
    if (r->hereMoves < kLostHereMovesReset) return 0;
    r->hereMoves = 0; r->asksThisVisit = 0; r->noRoad = 0; r->backThisVisit = 0;
    return 1;
}
/* An answer counts only from the game the row names as the owner. */
inline int LostAnswerFromOwner(unsigned int rowOwnerKey, unsigned int senderKey)
{
    return (rowOwnerKey != 0 && rowOwnerKey == senderKey) ? 1 : 0;
}
/* The owner's answer for one row (only when LostAnswerFromOwner said so). Only a row that awaits it (ASKED) takes it; a row whose
   copy is already back (HERE) or that was booked again keeps its state. SENT: ANSWERED (its state is on the way; the next visit asks
   if no copy came). NOT ANNOUNCED or NOT MINE (LostAnswerParks): REFUSED for the rest of the visit - the owner's announce pass, or
   the roster's MOVED word, decides. Any other (a hand-over in flight, no body, a failed send, no road, an older build's NOT IN AREA):
   BACKOFF - asked again after kLostBackoffLooks once-a-second looks, within the visit's kLostAsksPerVisit asks. */
/* T-1178 fold 3 (L-a): a NO BODY answer (the owner's body unreadable now - e.g. a recruit read at the world origin during the character
   editor's pause, worldsync.cpp CatchupCharReads) does not use up the visit: the ask it answered is given back, so a long pause
   backs off and asks again instead of spending the visit's kLostAsksPerVisit asks (asksTotal still counts it) */
inline int LostAnswerRefunds(int verdict) { return verdict == kRvNoBody ? 1 : 0; }
inline int LostAnswerParks(int verdict) { return (verdict == kRvNotAnnounced || verdict == kRvNotMine) ? 1 : 0; }
inline void LostAnswerApply(LostRow* r, int verdict)
{
    if (r == 0 || r->state != kLcAsked) return;
    if (verdict == kRvSent) r->state = kLcAnswered;
    else if (LostAnswerParks(verdict)) r->state = kLcRefused;
    else { r->state = kLcBackoff; r->waitLooks = 0; if (LostAnswerRefunds(verdict) && r->asksThisVisit > 0) --r->asksThisVisit; }
}
/* A SPAWN made the copy of a booked uid (or found it live): the row is HERE at once and the visit is marked, so no look after it
   asks while the copy is here or after it is put away again in the same visit. Answers 1 when the row was not HERE (the copy is
   BACK - the line is written for every booked uid that comes back, asked for or not), 0 otherwise. */
inline int LostArrived(LostRow* r)
{
    if (r == 0 || r->state == kLcHere) return 0;
    r->state = kLcHere; r->hereMoves = 0; r->backThisVisit = 1;
    return 1;
}
/* The per-uid log budget: every line for one uid is written for its first kLostLogPerUid events, then every 100th. */
const long long kLostLogPerUid = 12;
inline int LostUidLogThis(long long n)
{
    return (n >= 1 && (n <= kLostLogPerUid || (n % 100) == 0)) ? 1 : 0;
}

/* THE COPY'S TABLE: which refusals of a SPAWN would repeat on a re-send. Only those keep a uid from being booked: a template not in
   this game's data, a faction name that is not a player faction and did not resolve (a player faction, "@...", may appear later),
   the TEST-ONLY table cap. Everything else (no world yet, no reference character, the table really full, the engine's create
   answering nothing) passes, and the uid is booked and asked for within the visit's budget. */
enum { kCrNone = 0, kCrNoTemplate = 1, kCrFactionUnknown = 2, kCrTableTestCap = 3 };
inline int CreateRefusalLasting(int why) { return (why == kCrNoTemplate || why == kCrFactionUnknown || why == kCrTableTestCap) ? 1 : 0; }
inline int WireFactionMayAppear(const char* name) { return (name != 0 && name[0] == '@') ? 1 : 0; }

/* THE COPY'S TABLE: a SPAWN for a uid whose old row this game still keeps. The old row is STALE - it gives way, so the SPAWN makes
   a copy - only when all hold: the SPAWN answers this game's own RESEND ask for the uid, the uid is another game's, the row is
   retired (FindSpawned no longer answers it), its handle does not resolve to its object now, its object is not in the engine's
   list of running characters (the second witness), and the SPAWN's spot is loaded here (the engine's own "zone loaded" byte; an
   area awake here would have brought a merely streamed-out copy back). Otherwise the SPAWN repeats a copy this game has, or will
   restore, and is ignored. */
inline int StaleRowGivesWay(int askedForIt, int uidMine, int rowRetired, int handleResolves, int inRunningList, int spawnSpotLoaded)
{
    return (askedForIt && !uidMine && rowRetired && !handleResolves && !inRunningList && spawnSpotLoaded) ? 1 : 0;
}
/* T-1318 attempt 5 (owner 1626, D1-R2): does a remote SPAWN run the squad context step (spawn.cpp PrepareContextForSpawn) before the copy
   is made? rowExists: this game has a row for the uid; rowStale: that row names no copy (CreateAt's own test - another game's uid,
   FindSpawned 0, WorldsyncCopyRowStale), so CreateAt retires it and makes the copy; tmplOk: the template resolved. A copy made over a stale
   row is placed as every fresh copy is - in its own context squad, never one the engine picks (T2359: a returning given person's copy went
   into this game's refused wake of the given squad). False assumption fixed: 'a person with a row here has a copy here'. 1 = run it. */
inline int SpawnContextRuns(int rowExists, int rowStale, int tmplOk)
{
    if (rowExists == 0) return 1;
    return (rowStale != 0 && tmplOk != 0) ? 1 : 0;
}

/* THE RETURN CHECK. While this game was off the world-server link, an owner's withdrawal of a character (its UNLOAD when the
   character's area went away from this game) reached nobody, and the roster check on return answers only "I run it": the copy stays
   standing where the owner left it. At the first welcomed link after a drop (ReturnEdge: a new link generation after an earlier one)
   every copy here of a world-road player's character is booked. Each look (once a second): a copy its owner has streamed to this game
   since the return is KEPT (the owner still announces it here); a silent copy is ASKED of its owner (MSG_RESEND, as a lost copy is);
   the answer decides - NOT ANNOUNCED withdraws it (the owner runs it but has not told this game: the withdrawal was missed), SENT keeps
   it (the owner sent its state again; the stale-copy rule places or retires it), NOT MINE keeps it (another game runs it; the roster's
   MOVED word re-keys it). Any other answer, or none within kReturnAnswerLooks looks with the road up, asks again; after
   kReturnAsksMax sent asks (or kReturnUnsentMax asks that found no road - those are not counted as asks) the row ends and the copy is
   KEPT (logged): a copy that may be live is never taken on silence. The one exception at that end: an owner absent from this link's
   world roster for longer than the world server's hold plus a margin (ReturnGiveUpOwnerGone) left while this game was away - its
   PLAYER_GONE went only to the games connected then - and the caller handles that player's leave here as PLAYER_GONE would, without
   taking any NPC here (the games connected then made the take). A copy no longer here, or
   one whose owner record changed or went, ends its row. */
enum { kRtWaiting = 0, kRtAsked = 1, kRtAnswered = 2 };
enum { kRtaWait = 0, kRtaAsk = 1, kRtaDrop = 2, kRtaKeepHeard = 3, kRtaKeepAnswered = 4, kRtaWithdraw = 5, kRtaGiveUp = 6 };
const int kReturnAsksMax = 3;
const int kReturnAnswerLooks = 5;
const int kReturnUnsentMax = 10;
const size_t kReturnBookMax = 1024;
struct ReturnRow { unsigned int uid, ownerKey; int state, asks, looksWaiting, verdict, unsent; };
inline bool ReturnEdge(long prevGen, long nowGen) { return prevGen != 0 && nowGen != 0 && nowGen != prevGen; }
inline int ReturnLookDecide(int haveCopy, int ownerSame, int heardSinceReturn, int roadUp, const ReturnRow& r)
{
    if (!haveCopy || !ownerSame) return kRtaDrop;
    if (heardSinceReturn) return kRtaKeepHeard;
    if (r.state == kRtAnswered) return r.verdict == kRvNotAnnounced ? kRtaWithdraw : kRtaKeepAnswered;
    if (!roadUp) return kRtaWait;
    if (r.state == kRtAsked && r.looksWaiting < kReturnAnswerLooks) return kRtaWait;
    return (r.asks < kReturnAsksMax && r.unsent < kReturnUnsentMax) ? kRtaAsk : kRtaGiveUp;
}
/* A sent ask counts and awaits its answer; an ask whose send found no road is not an ask - it is counted apart (kReturnUnsentMax
   bounds those) and the row asks again at the next look. A look while an answer is owed counts toward its wait only with the road up. */
inline void ReturnLookApply(ReturnRow* r, int action, int sent, int roadUp)
{
    if (r == 0) return;
    if (action == kRtaAsk) { if (sent) { ++r->asks; r->state = kRtAsked; } else { ++r->unsent; r->state = kRtWaiting; } r->looksWaiting = 0; return; }
    if (action == kRtaWait && r->state == kRtAsked && roadUp) ++r->looksWaiting;
}
/* The owner's answer (only from the owner on record - LostAnswerFromOwner): only a row that awaits it takes it. A deciding answer is
   kept; any other asks again. */
inline void ReturnAnswerApply(ReturnRow* r, int verdict)
{
    if (r == 0 || r->state != kRtAsked) return;
    if (verdict == kRvNotAnnounced || verdict == kRvSent || verdict == kRvNotMine) { r->state = kRtAnswered; r->verdict = verdict; }
    else r->state = kRtWaiting;
}
/* At the end of a row's asks: has its owner left while this game was away? ownerInWorld: StoreRosterSlotInWorld of the owner's slot
   (1 in the world, 0 not, -1 no roster of this link); absentSec: how long this link's roster has read it absent, without a break. Only
   an owner absent for at least holdSec has left by the world server's own rule (the caller passes the world server's hold plus
   peergone.h kReturnAwayMarginSec). */
inline int ReturnGiveUpOwnerGone(int ownerInWorld, double absentSec, double holdSec)
{
    return (ownerInWorld == 0 && absentSec >= holdSec) ? 1 : 0;
}
/* THE RETURN CHECK'S OWN PEOPLE: does a person this game runs go to another game? answerLive: that game answers it runs the person
   now (LIVE); dualRunYields: the dual-run rule (liveowner.h DualRunResolve) gives it to that game - the higher generation. Only a LIVE
   answer gives a person up: a NOT-LIVE answer (that game took it and put it away) or a MOVED one (that game records another owner)
   never takes a person this game runs - this game runs it, and the roster's own check settles the record. */
inline int ReturnOwnYield(int answerLive, int dualRunYields)
{
    return (answerLive != 0 && dualRunYields != 0) ? 1 : 0;
}

}   /* namespace lostcopy */

#endif

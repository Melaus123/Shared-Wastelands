#pragma once
/* src/common/keptpiece.h - A RESET THAT KEEPS THE BUILDINGS READS THE PIECE RECORDS TOO.

   The world server takes the kept pieces out of the world's AREA records (zonekeep.h ExtractKeptPieces). An area record is as new as the
   area's last save; a piece's own record (piecerec.h, piece.<...>.platoon in the same folder) is stored within a second of a purchase, a
   placement or a dismantle. So a game that ends without saving its areas leaves the newer fact in the piece record alone. Apply() works
   those records into the kept rows, before the boxes' contents are joined (keptbox.h):

   - NEWER: each stored record carries the world server's own number (.meta `seq`, one counter for every record of the world), so a piece
     record and an area record compare directly. A row counts as old as the area record it was read from (rowSeq). A piece record changes
     a row only when its number is higher; it adds a row only when its number is above that of its sector's area record, or that sector
     has none. An area record whose number cannot be read is older than nothing: its rows and its sector are left alone.
   - THE SAME PIECE (FindRow): the same template, x and z within one tenth of a unit, the height within kHeightTenths; WHOSE it is is not
     compared - a piece that changed hands is one piece, and the newer record names its owner. A turret on a house's ground floor sinks at
     every load while its record keeps its key: with no row at the record's height, the only row of that template straight above or below
     it (kSunkTenths) is the piece, unless a live record stands at that row's own height (FindRowFor).
   - A LIVE RECORD: a row of its own when none stands for the piece, else the row takes its owner. Furniture after the pieces that stand
     free: its building must be a kept row, else it is left out and named (never laid as a free-standing piece).
   - A REMOVAL MARK: the row it matches is dropped, and the furniture rows inside it with it. 'Replaced' (a wall upgraded in place) is no
     removal: the row becomes the piece that stands there now, what is mounted on it stays on it; with no such record the row stays.
   - A piece record always names a player as the owner, so 'no player's any more' is never said by one.
   - WHERE (RowOf): the position is the KEY's (tenths of a unit): the PLACE part's own height is above the ground (or a wall), and a
     furniture's position is in its building's frame. The rotation is the PLACE part's; furniture's is turned by its building's row.
   - THE TOWN: a bought house must not get an outpost made from it (townkeep.h InWorldTown). The LIVE part names a world town; else the
     building's own entry in the area record (a town's building until it was bought) gives its town handle; else a piece nobody placed
     (placement number 0 - how a bought house is registered) counts as standing in a town (inTown). A placed piece is not held back.
   - NOT IN A PIECE RECORD, so left empty (the game keeps what the building has as it is made): its name, its layout names, its own lock,
     its doors' state and locks, a crafting bench's list. Its box contents come from its box record (keptbox.h).
   Pure: no Windows, no files. Header-only. No C++11. */
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include "zonekeep.h"
#include "piecerec.h"
#include "buildwire.h"

namespace keptpiece {

const long kHeightTenths = 5;   /* two heights this near are one piece's (stacked furniture stands more than a unit apart) */
const long kSunkTenths = 300;   /* how far a sunk turret is looked for: less than half a floor */
const unsigned long long kSeqUnknown = ~0ULL;   /* an area record that is there with a number that cannot be read: newer than any piece record */

/* one stored piece record, read */
struct Rec
{
    std::string id;
    unsigned long long seq;
    int why;                       /* piecerec::kPrOk, or why it cannot be used */
    piecerec::PieceHeader h;
    piecerec::PieceLive live;
    unsigned int reason;           /* a removal mark's */
    coopbuild::BuildMsg place, state;
    coopbrec::BoxKeyParts at;      /* the header key's parts */
    int used;                      /* Apply: it added, changed or dropped a row */
    Rec() : seq(0ULL), why(piecerec::kPrShort), reason(0u), used(0) {}
    bool Removed() const { return (h.flags & piecerec::kPrFlagRemoved) != 0; }
};
/* the bytes of record file `id` with its .meta number; false = not usable (r->why) */
inline bool ReadRec(const std::string& id, const char* p, size_t n, unsigned long long seq, Rec* r)
{
    *r = Rec();
    r->id = id;
    r->seq = seq;
    piecerec::PieceBody b;
    r->why = piecerec::DecodePieceRecord(n == 0 ? "" : p, n, &r->h, &b);
    if (r->why != piecerec::kPrOk) return false;
    r->why = piecerec::kPrBadHeader;
    if (piecerec::MakePieceRecId(r->h.key) != id) return false;   /* another piece's bytes under this name */
    if (coopbrec::BoxKeyParse(r->h.key, &r->at) == 0 || r->at.haveY == 0) return false;
    r->reason = b.reason;
    r->live = b.live;
    if (!r->Removed())
    {
        r->why = piecerec::kPrBadBody;
        if (coopbuild::DecodeBuildSaved(b.place.data(), b.place.size(), &r->place) != coopbuild::kBuildDecodeOk) return false;
        if (coopbuild::DecodeBuild(b.state.data(), b.state.size(), &r->state) != coopbuild::kBuildDecodeOk) return false;
    }
    r->why = piecerec::kPrOk;
    return true;
}

inline long Apart(long a, long b) { return a > b ? a - b : b - a; }
/* 1 = template `tmpl` standing at pos is the piece at key parts `k`; *off = how far apart they are, in tenths */
inline int SameSpotWithin(const std::string& tmpl, const float* pos, const coopbrec::BoxKeyParts& k, long high, long* off)
{
    int ox = 0, oy = 0, oz = 0;
    const long x = poskey::TenthsOfAUnit(pos[0], &ox), y = poskey::TenthsOfAUnit(pos[1], &oy), z = poskey::TenthsOfAUnit(pos[2], &oz);
    if (ox == 0 || oy == 0 || oz == 0) return 0;
    const long dx = Apart(x, k.x10), dy = Apart(y, k.y10), dz = Apart(z, k.z10);
    if (dx > 1 || dz > 1 || dy > high) return 0;
    if (poskey::SidFieldsSame(tmpl.c_str(), k.sid.c_str()) == 0) return 0;
    if (off != 0) *off = dx + dy + dz;
    return 1;
}
inline int SameSpot(const std::string& tmpl, const float* pos, const coopbrec::BoxKeyParts& k, long* off) { return SameSpotWithin(tmpl, pos, k, kHeightTenths, off); }
/* the row that is the piece at `k`, the nearest first; -1 = none */
inline int FindRow(const std::vector<zonekeep::KeptPiece>& rows, const coopbrec::BoxKeyParts& k)
{
    int best = -1;
    long bestOff = 0;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        long off = 0;
        if (SameSpot(rows[i].tmpl, rows[i].pos, k, &off) == 0) continue;
        if (best < 0 || off < bestOff) { best = (int)i; bestOff = off; }
    }
    return best;
}
inline int FindRowFor(const std::vector<zonekeep::KeptPiece>& rows, const std::vector<Rec>& recs, const coopbrec::BoxKeyParts& k)
{
    const int at = FindRow(rows, k);
    if (at >= 0) return at;
    int one = -1;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (SameSpotWithin(rows[i].tmpl, rows[i].pos, k, kSunkTenths, 0) == 0) continue;
        if (one >= 0) return -1;
        one = (int)i;
    }
    for (size_t i = 0; one >= 0 && i < recs.size(); ++i)
        if (recs[i].why == piecerec::kPrOk && !recs[i].Removed() && SameSpot(rows[(size_t)one].tmpl, rows[(size_t)one].pos, recs[i].at, 0) != 0) return -1;
    return one;
}
/* a * b (w, x, y, z), as a unit quaternion: b's rotation, given inside a's frame, seen from the world - the inverse of keptwire.h QuatConjMul */
inline void QuatMul(const float* a, const float* b, float* out)
{
    const float w = a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3];
    const float x = a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2];
    const float y = a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1];
    const float z = a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0];
    const float n = (float)::sqrt((double)(w * w + x * x + y * y + z * z));
    if (!(n > 1.0e-6f)) { out[0] = 1.0f; out[1] = out[2] = out[3] = 0.0f; return; }
    out[0] = w / n; out[1] = x / n; out[2] = y / n; out[3] = z / n;
}
/* the kept row a live record gives; host = its building's row (0 = it stands free). false = the kept list cannot carry it */
inline bool RowOf(const Rec& r, const zonekeep::KeptPiece* host, zonekeep::KeptPiece* out)
{
    zonekeep::KeptPiece p;
    char key[poskey::kKeyCap];
    if (poskey::WireForm(r.h.key.c_str(), key, poskey::kKeyCap) == 0) return false;
    p.key = key;
    p.ownerSlot = r.h.ownerSlot;
    p.tmpl = r.place.sid;
    p.pos[0] = (float)((double)r.at.x10 / 10.0); p.pos[1] = (float)((double)r.at.y10 / 10.0); p.pos[2] = (float)((double)r.at.z10 / 10.0);
    if (host != 0) { QuatMul(host->rot, r.place.rot, p.rot); p.hostKey = host->key; }
    else for (int i = 0; i < 4; ++i) p.rot[i] = r.place.rot[i];
    p.floor = r.place.floor;
    p.progress = r.state.progress;
    p.complete = r.state.complete; p.destroyed = r.state.destroyed; p.broken = r.state.broken;
    for (int i = 0; i < (int)r.state.nMats; ++i) { zonekeep::KeptMat m; m.index = i; m.count = r.state.mats[i]; p.mats.push_back(m); }
    const piecerec::PieceLive& l = r.live;
    if (l.have != 0)
    {
        if (l.hasPower != 0)
        {
            p.has |= zonekeep::kHasPower; p.getsBattery = l.gets; p.powerOn = l.on; p.battery = l.battery;
            for (int i = 0; i < l.n && i < zonekeep::kMaxInputs; ++i) { zonekeep::KeptStock s; s.index = i; s.amount = l.stock[i]; p.inputs.push_back(s); }
            if (l.hasBar != 0) { p.has |= zonekeep::kHasProduction; p.production = l.bar; }
        }
        if (l.hasFarm != 0) { p.has |= zonekeep::kHasFarm; p.growth = l.farmGrowth; p.death = l.farmDeath; p.start = l.farmStart; p.harvested = l.farmHarvested; }
        if (l.hasPause != 0) { p.has |= zonekeep::kHasPause; p.pause = l.paused; }
    }
    if (!zonekeep::ZkTextOk(p.tmpl) || p.tmpl.empty() || zonekeep::IsWorldNodeTemplate(p.tmpl)) return false;
    zonekeep::KeepStats fit;
    zonekeep::FitPiece(&p, &fit);
    *out = p;
    return true;
}

struct Stats
{
    int read, unreadable;          /* records used; records skipped (each named) */
    int older;                     /* live records that added nothing: the area record is newer and holds no such piece, or its number cannot be read */
    int same;                      /* live records whose piece is a row already, of the same owner */
    int added, owner, changed, dropped, inside, noHost, notCarried;   /* rows added; owners changed; rows that became the piece that replaced them; rows dropped; furniture dropped with its building; not added */
    int townSaid, townByArea, townNotSaid;   /* free-standing rows added that stand in a world town: its record names it; the area record does; neither, and nobody placed it */
    std::vector<std::string> lines;   /* one per row added, changed, dropped or left out */
    std::vector<coopbrec::BoxKeyParts> gone;   /* the pieces removal marks name where no row stands: an earlier reset's list is not to bring them back (SettleOldList) */
    Stats() : read(0), unreadable(0), older(0), same(0), added(0), owner(0), changed(0), dropped(0), inside(0), noHost(0), notCarried(0), townSaid(0), townByArea(0), townNotSaid(0) {}
};
inline std::string SeqText(unsigned long long s) { return s == kSeqUnknown ? std::string("not known") : zonekeep::ZkNum((long long)s); }
struct SeqLess
{
    const std::vector<Rec>* r;
    explicit SeqLess(const std::vector<Rec>* v) : r(v) {}
    bool operator()(size_t a, size_t b) const { return (*r)[a].seq != (*r)[b].seq ? (*r)[a].seq < (*r)[b].seq : (*r)[a].id < (*r)[b].id; }
};
inline int SectorOf(int sx, int sy) { return sy * 64 + sx; }

/* a piece replaced in place (a wall upgraded): its row becomes the newest piece of another template that a live record newer than the row
   puts on the same spot, and what is mounted on it goes along. No such record (it was not stored yet): the row stays as it is */
inline void ReplaceFor(size_t at, const std::vector<Rec>& recs, std::vector<zonekeep::KeptPiece>* rows, std::vector<unsigned long long>* rowSeq, Stats* st)
{
    const Rec* by = 0;
    for (size_t i = 0; i < recs.size(); ++i)
    {
        const Rec& n = recs[i];
        if (n.why != piecerec::kPrOk || n.Removed() || n.seq <= (*rowSeq)[at] || poskey::SidFieldsSame((*rows)[at].tmpl.c_str(), n.at.sid.c_str()) != 0) continue;
        if (SameSpot(n.at.sid, (*rows)[at].pos, n.at, 0) == 0) continue;
        if (by == 0 || n.seq > by->seq) by = &n;
    }
    if (by == 0) return;
    const std::string was = (*rows)[at].key;
    std::string now;
    const int have = FindRow(*rows, by->at);
    if (have >= 0) now = (*rows)[(size_t)have].key;
    else
    {
        const zonekeep::KeptPiece* host = 0;
        for (size_t i = 0; i < rows->size() && host == 0 && !(*rows)[at].hostKey.empty(); ++i)
            if (poskey::KeysSamePiece((*rows)[i].key.c_str(), (*rows)[at].hostKey.c_str()) != 0) host = &(*rows)[i];
        zonekeep::KeptPiece p;
        if ((host == 0) != by->place.hostKey.empty() || !RowOf(*by, host, &p)) return;
        p.hasTown = (*rows)[at].hasTown; p.inTown = (*rows)[at].inTown;
        for (int j = 0; j < 5; ++j) p.townHand[j] = (*rows)[at].townHand[j];
        (*rows)[at] = p;
        (*rowSeq)[at] = by->seq;
        now = p.key;
    }
    for (size_t i = 0; i < rows->size(); ++i)
        if (!(*rows)[i].hostKey.empty() && poskey::KeysSamePiece((*rows)[i].hostKey.c_str(), was.c_str()) != 0) (*rows)[i].hostKey = now;
    if (have >= 0) { rows->erase(rows->begin() + at); rowSeq->erase(rowSeq->begin() + at); }
    ++st->changed;
    st->lines.push_back("key=" + was + " is " + now + " now: replaced in place, its piece record " + SeqText(by->seq));
}
/* one removal mark on the rows */
inline void DropFor(Rec* r, const std::vector<Rec>& recs, std::vector<zonekeep::KeptPiece>* rows, std::vector<unsigned long long>* rowSeq, Stats* st)
{
    const int at = FindRowFor(*rows, recs, r->at);
    if (at < 0 || (*rowSeq)[(size_t)at] >= r->seq) return;
    const int back = piecerec::PieceGivenBack(r->h.flags, (unsigned int)r->reason, r->h.placement);   /* a camp's piece again: no player's row */
    if (r->reason == coopbuild::kBuildReasonReplaced && back == 0) { ReplaceFor((size_t)at, recs, rows, rowSeq, st); return; }
    const std::string key = (*rows)[(size_t)at].key;
    st->lines.push_back("dropped key=" + key + " owner slot " + zonekeep::ZkNum((*rows)[(size_t)at].ownerSlot) + ": its piece record " + SeqText(r->seq) + " says it is "
        + (back != 0 ? "a camp's, given back to it" : r->reason == coopbuild::kBuildReasonDismantled ? "dismantled" : "destroyed")
        + ", newer than the record it was read from (" + SeqText((*rowSeq)[(size_t)at]) + ")");
    rows->erase(rows->begin() + at);
    rowSeq->erase(rowSeq->begin() + at);
    ++st->dropped;
    r->used = 1;
    for (size_t i = rows->size(); i-- > 0; )
    {
        if ((*rows)[i].hostKey.empty() || poskey::KeysSamePiece((*rows)[i].hostKey.c_str(), key.c_str()) == 0) continue;
        st->lines.push_back("dropped key=" + (*rows)[i].key + ": it stands in " + key + ", which is gone");
        rows->erase(rows->begin() + i);
        rowSeq->erase(rowSeq->begin() + i);
        ++st->inside;
    }
}
/* one live record on the rows. areaSeq: sector (SectorOf) -> its area record's number (kSeqUnknown: not readable); a sector with no area record is not in it.
   houses: the buildings no player owns that the area records link to a world town */
inline void TakeLive(Rec* r, const std::vector<Rec>& recs, const std::map<int, unsigned long long>& areaSeq, const std::vector<zonekeep::TownHouse>& houses,
                     std::vector<zonekeep::KeptPiece>* rows, std::vector<unsigned long long>* rowSeq, Stats* st)
{
    const std::string who = zonekeep::ZkNum(r->h.ownerSlot);
    const int at = FindRowFor(*rows, recs, r->at);
    if (at >= 0)
    {
        zonekeep::KeptPiece& k = (*rows)[(size_t)at];
        if (k.ownerSlot == r->h.ownerSlot) { ++st->same; return; }
        if ((*rowSeq)[(size_t)at] >= r->seq) { ++st->older; return; }
        st->lines.push_back("owner of key=" + k.key + " is slot " + who + ", not slot " + zonekeep::ZkNum(k.ownerSlot) + ": its piece record " + SeqText(r->seq)
            + " is newer than the record it was read from (" + SeqText((*rowSeq)[(size_t)at]) + ")");
        for (size_t i = 0; i < k.doors.size(); ++i) if (k.doors[i].ownerSlot == k.ownerSlot) k.doors[i].ownerSlot = r->h.ownerSlot;
        k.ownerSlot = r->h.ownerSlot;
        (*rowSeq)[(size_t)at] = r->seq;
        ++st->owner;
        r->used = 1;
        return;
    }
    const std::map<int, unsigned long long>::const_iterator a = areaSeq.find(SectorOf(r->at.sx, r->at.sy));
    if (a != areaSeq.end() && a->second >= r->seq) { ++st->older; return; }
    const std::string area = a == areaSeq.end() ? std::string("its area has no record") : "newer than its area's record (" + SeqText(a->second) + ")";
    const zonekeep::KeptPiece* host = 0;
    if (!r->place.hostKey.empty())
    {
        coopbrec::BoxKeyParts hk;
        const int hi = (coopbrec::BoxKeyParse(r->place.hostKey, &hk) != 0 && hk.haveY != 0) ? FindRow(*rows, hk) : -1;
        if (hi < 0 || !(*rows)[(size_t)hi].hostKey.empty())
        {
            ++st->noHost;
            st->lines.push_back("NOT added key=" + r->h.key + " owner slot " + who + ": the building it stands in (" + r->place.hostKey + ") is not among the kept pieces");
            return;
        }
        host = &(*rows)[(size_t)hi];
    }
    zonekeep::KeptPiece p;
    if (!RowOf(*r, host, &p))
    {
        ++st->notCarried;
        st->lines.push_back("NOT added key=" + r->h.key + " owner slot " + who + ": the kept list cannot carry it");
        return;
    }
    std::string town;
    if (host == 0)
    {
        const piecerec::PieceTownFact f = piecerec::PieceTownFactOf(r->live);
        if (f.kind == piecerec::kPtfWorld) { p.inTown = 1; ++st->townSaid; town = ", in world town " + f.sid; }
        else if (f.kind == piecerec::kPtfNone)
        {
            for (size_t i = 0; i < houses.size() && p.hasTown == 0; ++i)
            {
                if (SameSpot(houses[i].tmpl, houses[i].pos, r->at, 0) == 0) continue;
                p.hasTown = 1;
                for (int j = 0; j < 5; ++j) p.townHand[j] = houses[i].townHand[j];
                ++st->townByArea;
                town = ", a world town's building in its area's record";
            }
            if (p.hasTown == 0 && r->h.placement == 0u) { p.inTown = 1; ++st->townNotSaid; town = ", nobody placed it: taken as a town's building"; }
        }
    }
    st->lines.push_back("added key=" + p.key + " owner slot " + who + (host != 0 ? " in " + p.hostKey : std::string()) + town + ": its piece record " + SeqText(r->seq) + ", " + area);
    rows->push_back(p);
    rowSeq->push_back(r->seq);
    ++st->added;
    r->used = 1;
}
/* THE PIECE RECORDS WORKED INTO THE KEPT ROWS (*rows with *rowSeq, one number per row), oldest record first: the marks and the
   free-standing pieces, then the marks and the furniture (a mark of a furniture piece added meanwhile takes it out again) */
inline void Apply(std::vector<Rec>* recs, const std::map<int, unsigned long long>& areaSeq, const std::vector<zonekeep::TownHouse>& houses,
                  std::vector<zonekeep::KeptPiece>* rows, std::vector<unsigned long long>* rowSeq, Stats* st)
{
    rowSeq->resize(rows->size(), kSeqUnknown);
    std::vector<size_t> order;
    for (size_t i = 0; i < recs->size(); ++i)
    {
        if ((*recs)[i].why != piecerec::kPrOk) { ++st->unreadable; continue; }
        ++st->read;
        order.push_back(i);
    }
    std::sort(order.begin(), order.end(), SeqLess(recs));
    for (int pass = 0; pass < 2; ++pass)
        for (size_t n = 0; n < order.size(); ++n)
        {
            Rec& r = (*recs)[order[n]];
            if (r.Removed()) DropFor(&r, *recs, rows, rowSeq, st);
            else if (r.place.hostKey.empty() == (pass == 0)) TakeLive(&r, *recs, areaSeq, houses, rows, rowSeq, st);
        }
    for (size_t n = 0; n < order.size(); ++n)
    {
        const Rec& r = (*recs)[order[n]];
        if (r.Removed() && (r.reason != coopbuild::kBuildReasonReplaced || piecerec::PieceGivenBack(r.h.flags, (unsigned int)r.reason, r.h.placement) != 0) && FindRow(*rows, r.at) < 0) st->gone.push_back(r.at);
    }
}
/* AN EARLIER RESET'S LIST (kept-pieces.txt of the world being reset) before zonekeep.h MergeUndone, which tells pieces apart by owner
   too: a row whose piece is a kept row now of another owner takes that owner (so it is matched, never laid beside it), and a row whose
   piece a removal mark took away is left out. *owners / *left count them */
inline void SettleOldList(const std::vector<zonekeep::KeptPiece>& rows, const std::vector<coopbrec::BoxKeyParts>& gone,
                          std::vector<zonekeep::KeptPiece>* oldList, std::vector<zonekeep::KeptState>* oldState, int* owners, int* left)
{
    *owners = 0; *left = 0;
    oldState->resize(oldList->size());
    for (size_t i = oldList->size(); i-- > 0; )
    {
        zonekeep::KeptPiece& o = (*oldList)[i];
        int at = -1;
        coopbrec::BoxKeyParts k;
        if (coopbrec::BoxKeyParse(o.key, &k) != 0 && k.haveY != 0) at = FindRow(rows, k);
        if (at >= 0)
        {
            if (rows[(size_t)at].ownerSlot != o.ownerSlot) { o.ownerSlot = rows[(size_t)at].ownerSlot; ++*owners; }
            continue;
        }
        for (size_t g = 0; g < gone.size(); ++g)
        {
            if (SameSpot(o.tmpl, o.pos, gone[g], 0) == 0) continue;
            oldList->erase(oldList->begin() + i);
            oldState->erase(oldState->begin() + i);
            ++*left;
            break;
        }
    }
}

}   /* namespace keptpiece */

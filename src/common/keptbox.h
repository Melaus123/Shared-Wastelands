#pragma once
/* src/common/keptbox.h - T-1533 O5 (gap 3): A KEPT CHEST'S CONTENTS FROM ITS OWN RECORD (owner decision 1969 a, 2026-12-01: "a keep-buildings
   reset lays each chest's contents from its own chest record; the area record only for a chest with none").

   At RESET WORLD with the players' buildings kept, the world server reads every piece players own out of the world's area records
   (zonekeep.h ExtractKeptPieces) - a chest with the contents its AREA record holds, which is only as new as the area's last save. The
   chest's own BOX RECORD (boxrec.h, box.<...>.platoon in the same world folder) is the newer fact: its writer sends it on every change.
   So, once, at the reset, on the world server (the one place that holds both copies; the reset world's games never see the old world's
   box records), each kept piece is matched to its own box record and, when one is found and reads whole, its contents replace the
   area copy before kept-pieces.txt is written. The games lay the kept list as before.

   - THE MATCH (KbPick): a player's box record (kind box, an owner slot) of the piece's sector and record, within the game's own box
     matcher window (kNearTenths, items.cpp kBoxKeyTenthsWindow) in x, z and height - the record's id is made from the live box's
     position, the piece's key from the area record's, and the two may differ by a tenth. Exact first, then the nearest; two equally
     near, or a record another piece already took, is AMBIGUOUS. A record read from its header's key; an unreadable one from its file
     name's id (a height-less legacy id that does not read is not matched: its height is not known).
   - NO RECORD: the area copy (decision 1969: the area record only for a chest with none).
   - UNREADABLE (the nearest match did not read whole, or its file could not be read) and AMBIGUOUS: the area copy too, counted and
     named in the reset log. Why: the area record is the world server's other stored copy of that same chest, and a chest emptied for
     want of a readable record would be the loss this change exists to end; a copy one save older is the best fact left.
   - STALE (owner decision 2052 a): a record its writer marked out of date (<id>.stale, boxrec.h BOX_STALE) whose generation is not above
     the mark's base, and a record written by a build that never marks (no kBrFlagMarksStale) whose .meta seq is below its area record's:
     the area copy, counted and named - the area copy is then the newer fact.
   - THE MATCH IN TWO PASSES (JoinKept): every chest takes its EXACT record first; only then do the chests left take a record a tenth off,
     and a record within reach of two chests still without one goes to neither (both keep their area copy, named ambiguous).
   - THE ITEMS (ItemsOfRecord): each record item, its pack's rows (bagwire.h, at every depth) as its inner items; its uniform when the
     record names a world faction by its record id (a player faction's '@slot:' wire name is no record id a game can find - left out,
     counted); its crafter. THE STOLEN MARK: a record carries the owner as (kind, uid, faction) while a kept item lays the save's raw
     ticket, so a marked box item takes the ticket of the area copy's item of the same template in the same section and cell when that
     one holds a ticket; otherwise it is laid unmarked (counted). Then fitted to the KEPT row exactly as an area copy is (zonekeep.h
     FitItems).
   Pure: no Windows, no files. Header-only. No C++11. */
#include <string>
#include <vector>
#include <map>
#include <set>
#include "zonekeep.h"   /* the kept piece and its items; FitItems */
#include "boxrec.h"     /* the box record: its id, header, items (paritywire.h) and packs (bagwire.h) */

namespace keptbox {

/* a kept row carries every item a box record can hold, each pack's every row, to the same depth */
typedef char KbCapsAgree[((size_t)zonekeep::kMaxBoxItems >= (size_t)coopbrec::kBrMaxRows && (size_t)zonekeep::kMaxPackItems >= (size_t)coopbrec::kBrBagMaxRows
                          && zonekeep::kMaxPackDepth >= coopbrec::kBrBagMaxDepth && (size_t)zonekeep::kMaxText >= (size_t)coopbrec::kBrTextMax) ? 1 : -1];

const long kNearTenths = 1;   /* the game's box matcher window (items.cpp kBoxKeyTenthsWindow) */

/* one box record file of the world as it was */
struct Cand
{
    std::string id;                          /* the record id (its file name less .platoon) */
    int readable;                            /* 1 = decoded whole (h and items hold it) */
    int why;                                 /* not readable: the decode result (coopbrec::kBr*), or kWhyNotRead */
    coopbrec::BoxHeader h;
    std::vector<cooppar::ParityItem> items;
    int stale;                               /* 1 = its <id>.stale mark was read (staleBase: the generation it names) */
    unsigned int staleBase;
    unsigned long long seq;                  /* its .meta seq (0 for none, or a .meta older than v7) */
    int haveAreaSeq;                         /* 1 = its area record's .meta was read: areaSeq is that record's seq */
    unsigned long long areaSeq;
    Cand() : readable(0), why(0), stale(0), staleBase(0), seq(0ULL), haveAreaSeq(0), areaSeq(0ULL) {}
};
const int kWhyNotRead = -1;                  /* the file could not be read */

/* where a kept piece's contents come from */
const int kKbNone = 0;          /* no record of its own: the area copy */
const int kKbOwn = 1;           /* its own record */
const int kKbUnreadable = 2;    /* its own record does not read: the area copy */
const int kKbAmbiguous = 3;     /* two records equally near, the nearest taken by another piece, or one within reach of two chests: the area copy */
const int kKbStale = 4;         /* its own record is marked out of date (<id>.stale): the area copy */
const int kKbOlder = 5;         /* its own record, of a build that never marks, is older than its area's record (seq): the area copy */
inline const char* KbName(int k)
{
    return k == kKbOwn ? "own record" : k == kKbUnreadable ? "record unreadable" : k == kKbAmbiguous ? "ambiguous" : k == kKbStale ? "record marked stale"
         : k == kKbOlder ? "record older than its area's" : "no record";
}
/* what a chest does with the record it took */
inline int KbRecordUse(const Cand& c)
{
    if (c.readable == 0) return kKbUnreadable;
    if (coopbrec::BoxStaleStands(c.stale, c.staleBase, c.h.generation) != 0) return kKbStale;
    if ((c.h.flags & coopbrec::kBrFlagMarksStale) == 0 && c.haveAreaSeq != 0 && c.seq < c.areaSeq) return kKbOlder;
    return kKbOwn;
}

/* the spot a record names: from its header's key when it read, else from its id (a height-less id: none) */
struct Spot { int ok, sx, sy, haveY; std::string sid; long x10, z10, y10; Spot() : ok(0), sx(0), sy(0), haveY(0), x10(0), z10(0), y10(0) {} };
inline Spot SpotOfCand(const Cand& c)
{
    Spot s;
    if (c.readable != 0)
    {
        if (coopbrec::BoxIsPlayerRec(c.h.kind, c.h.ownerSlot) == 0) return s;   /* only a player's box is a kept piece */
        coopbrec::BoxKeyParts k;
        if (coopbrec::BoxKeyParse(c.h.key, &k) == 0 || k.haveY == 0) return s;
        s.ok = 1; s.sx = k.sx; s.sy = k.sy; s.sid = k.sid; s.x10 = k.x10; s.z10 = k.z10; s.y10 = k.y10; s.haveY = 1;
        return s;
    }
    std::string sid;
    long x10 = 0, z10 = 0, y10 = 0;
    int sx = 0, sy = 0, haveY = 0;
    if (coopbrec::BoxRecIdParse(c.id, &sx, &sy, &sid, &x10, &z10, &y10, &haveY) == 0 || haveY == 0) return s;
    s.ok = 1; s.sx = sx; s.sy = sy; s.sid = sid; s.x10 = x10; s.z10 = z10; s.y10 = y10; s.haveY = 1;
    return s;
}
inline long KbAbs(long v) { return v < 0 ? -v : v; }
/* the distance in tenths (the largest of the three) when the record names the piece's spot within kNearTenths; -1 = not this piece's */
inline long KbNear(const Spot& s, const coopbrec::BoxKeyParts& k)
{
    if (s.ok == 0 || k.haveY == 0 || s.sx != k.sx || s.sy != k.sy) return -1;
    if (poskey::SidFieldsSame(s.sid.c_str(), k.sid.c_str()) == 0) return -1;
    const long dx = KbAbs(s.x10 - k.x10), dz = KbAbs(s.z10 - k.z10), dy = KbAbs(s.y10 - k.y10);
    if (dx > kNearTenths || dz > kNearTenths || dy > kNearTenths) return -1;
    long d = dx; if (dz > d) d = dz; if (dy > d) d = dy;
    return d;
}

/* The candidates by sector (y * 64 + x), each with its spot - built once for the whole reset. */
struct Index
{
    std::vector<Cand> cands;
    std::vector<Spot> spots;
    std::map<int, std::vector<size_t> > bySector;
    std::vector<int> taken;   /* 1 = a piece took this record */
};
inline void IndexBuild(Index* ix)
{
    ix->spots.assign(ix->cands.size(), Spot());
    ix->taken.assign(ix->cands.size(), 0);
    ix->bySector.clear();
    for (size_t i = 0; i < ix->cands.size(); ++i)
    {
        ix->spots[i] = SpotOfCand(ix->cands[i]);
        if (ix->spots[i].ok != 0) ix->bySector[ix->spots[i].sy * 64 + ix->spots[i].sx].push_back(i);
    }
}
/* KbPick: the record of piece p (kKbOwn / kKbUnreadable: *pick names it; kKbAmbiguous: *pick the nearest; kKbNone: no record). A record
   an earlier piece took (KbTake) is never given to a second piece. */
inline int KbPick(const Index& ix, const zonekeep::KeptPiece& p, size_t* pick)
{
    coopbrec::BoxKeyParts k;
    if (coopbrec::BoxKeyParse(p.key, &k) == 0 || k.haveY == 0) return kKbNone;
    const std::map<int, std::vector<size_t> >::const_iterator s = ix.bySector.find(k.sy * 64 + k.sx);
    if (s == ix.bySector.end()) return kKbNone;
    long best = -1;
    size_t bi = 0;
    int ties = 0;
    for (size_t j = 0; j < s->second.size(); ++j)
    {
        const size_t i = s->second[j];
        const long d = KbNear(ix.spots[i], k);
        if (d < 0) continue;
        if (best < 0 || d < best) { best = d; bi = i; ties = 0; }
        else if (d == best) ++ties;
    }
    if (best < 0) return kKbNone;
    *pick = bi;
    if (ties > 0 || ix.taken[bi] != 0) return kKbAmbiguous;
    return ix.cands[bi].readable != 0 ? kKbOwn : kKbUnreadable;
}

/* THE RESET'S BOX FILE FILTER: the sectors (y * 64 + x) holding a kept piece, built from the kept list before the box files are read;
   a box record file is read only when its id carries a height (a player's box: only those are kept pieces) and names one of them. */
inline void KeptSectors(const std::vector<zonekeep::KeptPiece>& kept, std::set<int>* out)
{
    out->clear();
    for (size_t i = 0; i < kept.size(); ++i)
    {
        coopbrec::BoxKeyParts k;
        if (coopbrec::BoxKeyParse(kept[i].key, &k) != 0 && k.haveY != 0) out->insert(k.sy * 64 + k.sx);
    }
}
inline int KeptFileWanted(const std::string& id, const std::set<int>& sectors)
{
    int sx = 0, sy = 0, haveY = 0;
    long y10 = 0;
    if (coopbrec::BoxRecIdParse(id, &sx, &sy, 0, 0, 0, &y10, &haveY) == 0 || haveY == 0) return 0;
    return sectors.count(sy * 64 + sx) != 0 ? 1 : 0;
}
/* ---- the record's items as kept items ---- */
struct ItemStats
{
    int uniformsLeft;   /* uniforms naming a player faction by its wire name: left out */
    int marksLeft;      /* stolen marks with no ticket of the area copy's same item to carry: laid unmarked */
    int marksKept;      /* stolen marks carried from the area copy's same item */
    ItemStats() : uniformsLeft(0), marksLeft(0), marksKept(0) {}
};
inline std::string KbUniform(const std::string& wire, ItemStats* st)
{
    if (wire.empty()) return std::string();
    if (wire[0] == '@') { ++st->uniformsLeft; return std::string(); }   /* "@slot:<n>[:<name>]": no record id */
    return wire;
}
inline void KbFields(zonekeep::KeptItem* o, const std::string& section, int x, int y, int qty, const std::string& base, const std::string& company,
                     const std::string& material, const std::string& color, float quality, float charges, int fn, int level, int unique,
                     const gearwire::GearMarks& gear, ItemStats* st)
{
    o->tmpl = base; o->company = company; o->material = material; o->color = color; o->section = section;
    o->slotX = x; o->slotY = y; o->quantity = qty; o->quality = quality; o->charges = charges;
    o->function = fn; o->level = level; o->unique = unique != 0 ? 1 : 0;
    o->uniform = KbUniform(gear.uniformSid, st);
    o->crafter = gear.crafter;
}
/* a pack's rows (each pack's own rows after its row; parent 0 = the outer pack, else the 1-based earlier row) as the inner tree of out */
inline void KbInner(const std::vector<coopbag::BagRow>& rows, unsigned int parent, zonekeep::KeptItem* out, ItemStats* st, int depth)
{
    for (size_t r = 0; r < rows.size(); ++r)
    {
        if (rows[r].parent != parent) continue;
        const coopbag::BagRow& b = rows[r];
        zonekeep::KeptItem it;
        KbFields(&it, b.section, (int)b.x, (int)b.y, (int)b.qty, b.baseSid, b.companySid, b.materialSid, b.colorSid, b.quality, b.charges,
                 b.functionKind, b.level, b.unique, b.gear, st);
        if (b.owner.kind != coopmark::kOwnNone) ++st->marksLeft;   /* an inner item's raw ticket is not in the area copy's top level */
        if (depth < zonekeep::kMaxPackDepth) KbInner(rows, (unsigned int)(r + 1), &it, st, depth + 1);
        out->inner.push_back(it);
    }
}
/* the record's items as the kept piece's items; areaItems: the area copy's (for the stolen marks' tickets) */
inline void ItemsOfRecord(const std::vector<cooppar::ParityItem>& items, const std::vector<zonekeep::KeptItem>& areaItems,
                          std::vector<zonekeep::KeptItem>* out, ItemStats* st)
{
    out->clear();
    std::vector<int> used(areaItems.size(), 0);
    for (size_t i = 0; i < items.size(); ++i)
    {
        const cooppar::ParityItem& r = items[i];
        zonekeep::KeptItem it;
        KbFields(&it, r.section, r.x, r.y, r.quantity, r.baseSid, r.companySid, r.materialSid, r.colorSid, r.quality, r.charges,
                 r.functionKind, r.level, r.unique, r.gear, st);
        if (r.owner.kind != coopmark::kOwnNone)
        {
            int got = 0;
            for (size_t a = 0; a < areaItems.size() && got == 0; ++a)
            {
                const zonekeep::KeptItem& z = areaItems[a];
                if (used[a] != 0 || z.hasOwner == 0 || z.tmpl != it.tmpl || z.section != it.section || z.slotX != it.slotX || z.slotY != it.slotY) continue;
                used[a] = 1; got = 1;
                it.hasOwner = 1;
                for (int w = 0; w < 5; ++w) it.owner[w] = z.owner[w];
            }
            if (got != 0) ++st->marksKept; else ++st->marksLeft;
        }
        KbInner(r.bag, 0u, &it, st, 1);
        out->push_back(it);
    }
}

/* ---- the whole reset ---- */
struct JoinStats
{
    int own, area, unreadable, ambiguous;   /* chests by where their contents came from (area: no record of their own) */
    int stale, older;                       /* chests whose own record is marked out of date / older than its area's record: the area copy */
    int ownItems;                           /* items the own records gave */
    std::vector<std::string> unreadableIds, ambiguousKeys, staleIds, olderIds;   /* named in the reset log */
    ItemStats items;
    zonekeep::KeepStats fit;                /* the own records' items fitted to the KEPT row (fieldsFixed, packSplit, itemsOverCap) */
    JoinStats() : own(0), area(0), unreadable(0), ambiguous(0), stale(0), older(0), ownItems(0) {}
};
/* Each kept piece's contents from its own box record where one is found and reads whole; every other piece keeps its area copy.
   A piece with no record and no area items is no chest (a building, a wall, an empty chest never written) and is not counted. */
/* KbMatch: each piece's record (how: kKbNone, kKbAmbiguous, or what KbRecordUse says of the record it took; pick names it). Pass 1 gives
   each piece the one record at its exact spot; pass 2 the pieces left the nearest record within reach - two equally near, the nearest
   taken, or a record within reach of two pieces still without one: ambiguous (neither takes it). */
inline void KbMatch(Index* ix, const std::vector<zonekeep::KeptPiece>& kept, std::vector<int>* how, std::vector<size_t>* pick)
{
    const size_t n = kept.size();
    std::vector<coopbrec::BoxKeyParts> keys(n);
    std::vector<int> keyOk(n, 0), claimed(n, 0);
    how->assign(n, kKbNone);
    pick->assign(n, 0);
    for (size_t i = 0; i < n; ++i) keyOk[i] = (coopbrec::BoxKeyParse(kept[i].key, &keys[i]) != 0 && keys[i].haveY != 0) ? 1 : 0;
    for (size_t i = 0; i < n; ++i)
    {   /* pass 1: exact spots only */
        if (keyOk[i] == 0) continue;
        const std::map<int, std::vector<size_t> >::const_iterator s = ix->bySector.find(keys[i].sy * 64 + keys[i].sx);
        if (s == ix->bySector.end()) continue;
        int exact = 0;
        size_t at = 0;
        for (size_t j = 0; j < s->second.size(); ++j)
            if (KbNear(ix->spots[s->second[j]], keys[i]) == 0) { if (exact == 0) at = s->second[j]; ++exact; }
        if (exact > 1) { (*how)[i] = kKbAmbiguous; (*pick)[i] = at; continue; }
        if (exact == 1 && ix->taken[at] == 0)
        {
            ix->taken[at] = 1; claimed[i] = 1;
            (*pick)[i] = at; (*how)[i] = KbRecordUse(ix->cands[at]);
        }
    }
    for (size_t i = 0; i < n; ++i)
    {   /* pass 2: the pieces left, the nearest record within reach */
        if (keyOk[i] == 0 || claimed[i] != 0 || (*how)[i] != kKbNone) continue;
        const std::map<int, std::vector<size_t> >::const_iterator s = ix->bySector.find(keys[i].sy * 64 + keys[i].sx);
        if (s == ix->bySector.end()) continue;
        long best = -1;
        size_t bi = 0;
        int ties = 0;
        for (size_t j = 0; j < s->second.size(); ++j)
        {
            const size_t c = s->second[j];
            const long d = KbNear(ix->spots[c], keys[i]);
            if (d < 0) continue;
            if (best < 0 || d < best) { best = d; bi = c; ties = 0; }
            else if (d == best) ++ties;
        }
        if (best < 0) continue;
        (*pick)[i] = bi;
        if (ties > 0 || ix->taken[bi] != 0) { (*how)[i] = kKbAmbiguous; continue; }
        int reach = 0;   /* pieces still without a record that this record is within reach of (this one included) */
        for (size_t k = 0; k < n; ++k)
            if (keyOk[k] != 0 && claimed[k] == 0 && KbNear(ix->spots[bi], keys[k]) >= 0) ++reach;
        if (reach > 1) { (*how)[i] = kKbAmbiguous; continue; }
        ix->taken[bi] = 1; claimed[i] = 1;
        (*how)[i] = KbRecordUse(ix->cands[bi]);
    }
}
inline void JoinKept(Index* ix, std::vector<zonekeep::KeptPiece>* kept, JoinStats* js)
{
    std::vector<int> hows;
    std::vector<size_t> picks;
    KbMatch(ix, *kept, &hows, &picks);
    for (size_t i = 0; i < kept->size(); ++i)
    {
        zonekeep::KeptPiece& p = (*kept)[i];
        const size_t pick = picks[i];
        const int how = hows[i];
        if (how == kKbOwn)
        {
            std::vector<zonekeep::KeptItem> mine;
            ItemsOfRecord(ix->cands[pick].items, p.items, &mine, &js->items);
            zonekeep::FitItems(&mine, &js->fit);
            js->ownItems += (int)mine.size();
            p.items.swap(mine);
            ++js->own;
            continue;
        }
        if (how == kKbUnreadable) { ++js->unreadable; js->unreadableIds.push_back(ix->cands[pick].id); continue; }
        if (how == kKbStale) { ++js->stale; js->staleIds.push_back(ix->cands[pick].id); continue; }
        if (how == kKbOlder) { ++js->older; js->olderIds.push_back(ix->cands[pick].id); continue; }
        if (how == kKbAmbiguous) { ++js->ambiguous; js->ambiguousKeys.push_back(p.key); continue; }
        if (!p.items.empty()) ++js->area;
    }
}

}   /* namespace keptbox */

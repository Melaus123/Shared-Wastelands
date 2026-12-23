#ifndef KC_SHOPSALE_H
#define KC_SHOPSALE_H
/* T-965 (owner decisions 2132, 2174, 2175): AN AWAY OWNER'S COUNTER SELLS. The pure half of what the area's writer keeps while such a
   sale is on its way to the world server (items.cpp ShopHeld*). PURE: no Windows, no engine, no clock.

   An NPC buys from a player's counter whose owner's game has not got the area loaded. The game that writes the area takes the unit off
   the counter and HOLDS it: nobody has it yet and nobody has paid. The counter's next record carries the counter without the unit and
   its sale total raised by the price (boxrec.h BoxSaleForWrite) - one fact in one write. The world server's answer to that write decides:
     stored  -> SOLD: the unit is the NPC's, the NPC pays, the owner's money is booked by the world server;
     refused -> BACK: the counter is what the stored record says, so the unit goes back and the NPC is refused.
   A sale is never decided by time. While it is held the unit counts as still on the counter wherever the counter's change is measured
   (RowsInto), so no item is ever asked of another game for it.
   A BACK unit goes back on the counter; with no room there it goes on the ground at the counter, once, and the counter is written without
   it - never two items on one cell. Until it is on one of the two, no write of the loaded counter goes out (BackOpen). A copy of a counter
   that left this game's ground holds the unit when its cell is free in that copy (CopyInto); else the copy goes without it and its
   answer decides: stored - the unit falls to the ground when that ground is here again; refused - the stored record has it. */
#include <vector>
#include <cstddef>
#include "boxrec.h"

namespace shopsale {

const int kHeld = 0, kSold = 1, kBack = 2;
const int kOff = 0, kLaid = 1, kDown = 2;   /* Sale::laid */
struct Sale
{
    unsigned long long seq;            /* the box read counter when the unit was taken: a write whose contents were read at or after it carries the sale */
    unsigned int price;
    int state;                         /* kHeld until the record decides */
    int laid;                          /* kOff: the unit is off the counter; kLaid: a stored record was laid over the counter since - the counter is that record, the unit
                                          is not put back on it; kDown: this game took the counter down - a unit not sold falls to the ground with its contents */
    int away;                          /* 1: the counter left this game's ground since - the counter loaded next is its stored record, the unit is not put on it */
    int inCopy;                        /* CopyInto's last answer: 1 = that copy holds the unit */
    std::vector<unsigned int> gens;    /* the generations of the sent writes that carry it, not refused (kBack: of the sent copies that lack the unit) */
    cooppar::ParityItem row;           /* the unit as one item in its own cell */
    int whole;                         /* what lay in that cell before it was taken, and the rest of the counter then */
    std::vector<cooppar::ParityItem> others;
    Sale() : seq(0ULL), price(0u), state(kHeld), laid(kOff), away(0), inCopy(0), whole(0) {}
};
typedef std::vector<Sale> Sales;

inline int GenIn(const Sale& s, unsigned int gen)
{
    for (size_t i = 0; i < s.gens.size(); ++i) if (s.gens[i] == gen) return 1;
    return 0;
}
/* the money a write adds to its base's total: every held sale its contents were read after, less those the base (this game's own
   write baseGen, not answered yet) carries already */
inline unsigned long long SumFor(const Sales& v, unsigned long long readSeq, int baseHave, unsigned int baseGen)
{
    unsigned long long n = 0ULL;
    for (size_t i = 0; i < v.size(); ++i)
        if (v[i].state == kHeld && v[i].laid == 0 && v[i].seq <= readSeq && (baseHave == 0 || GenIn(v[i], baseGen) == 0)) n += v[i].price;
    return n;
}
/* a write of generation gen went out. The number of sales it carries */
inline int Wrote(Sales* v, unsigned int gen, unsigned long long readSeq)
{
    int n = 0;
    for (size_t i = 0; i < v->size(); ++i)
    {
        Sale& s = (*v)[i];
        if (s.state != kHeld || s.laid != 0 || s.seq > readSeq) continue;
        s.gens.push_back(gen);   /* a number a refused write used is used again by the next one: each write has its own entry, answered in order */
        ++n;
    }
    return n;
}
/* a copy of the counter went out as generation gen: the BACK units it lacks wait for its answer. Their number */
inline int WroteCopy(Sales* v, unsigned int gen, unsigned long long readSeq)
{
    int n = 0;
    for (size_t i = 0; i < v->size(); ++i)
    {
        Sale& s = (*v)[i];
        if (s.state != kBack || s.laid != kOff || s.seq > readSeq || s.inCopy != 0) continue;
        s.gens.push_back(gen); ++n;
    }
    return n;
}
/* the write of generation gen is stored: the sales it carries are SOLD (their number); a BACK unit it lacks belongs on the ground now */
inline int Taken(Sales* v, unsigned int gen)
{
    int n = 0;
    for (size_t i = 0; i < v->size(); ++i)
    {
        Sale& s = (*v)[i];
        if (GenIn(s, gen) == 0) continue;
        if (s.state == kHeld) { s.state = kSold; ++n; }
        else if (s.state == kBack) { s.gens.clear(); s.laid = kDown; }
    }
    return n;
}
/* the write of generation gen was refused: a sale no other sent write carries goes BACK (a BACK unit's copy: the stored record has it) */
inline int Refused(Sales* v, unsigned int gen)
{
    int n = 0;
    for (size_t i = 0; i < v->size(); ++i)
    {
        Sale& s = (*v)[i];
        if (s.state == kSold || GenIn(s, gen) == 0) continue;
        std::vector<unsigned int> left;
        int one = 0;
        for (size_t k = 0; k < s.gens.size(); ++k) { if (s.gens[k] == gen && one == 0) { one = 1; continue; } left.push_back(s.gens[k]); }
        s.gens.swap(left);
        if (s.gens.empty() && s.state == kHeld) { s.state = kBack; ++n; }
    }
    return n;
}
/* the answer to "which of my writes of this counter is the newest stored" after a lost link (BOX_ASKED): every write from the first
   that carried a sale on carries it, so a stored one at or above that first is the sale stored. pending: the world server still has a
   write of it on its way - nothing is decided. askHave / askGen: the newest write sent when the question went - a write sent after it
   gets its own answer. The number decided */
inline int Asked(Sales* v, unsigned int storedGen, int pending, int askHave, unsigned int askGen)
{
    int n = 0;
    for (size_t i = 0; i < v->size(); ++i)
    {
        Sale& s = (*v)[i];
        if (s.state == kSold || s.gens.empty()) continue;
        unsigned int lo = s.gens[0];
        for (size_t k = 1; k < s.gens.size(); ++k) if (s.gens[k] < lo) lo = s.gens[k];
        if (lo <= storedGen) { if (s.state == kHeld) s.state = kSold; else { s.gens.clear(); s.laid = kDown; } ++n; continue; }
        if (pending != 0 || askHave == 0) continue;
        std::vector<unsigned int> left;
        for (size_t k = 0; k < s.gens.size(); ++k) if (s.gens[k] > askGen) left.push_back(s.gens[k]);
        s.gens.swap(left);
        if (s.gens.empty() && s.state == kHeld) { s.state = kBack; ++n; }
    }
    return n;
}
/* the counter's write is not owed any more (another game writes it now, or it cannot be written) and no sent write carries the sale:
   BACK. owed: 1 = the counter is still marked to be written by this game */
inline int NotOwed(Sales* v, int owed)
{
    int n = 0;
    if (owed != 0) return 0;
    for (size_t i = 0; i < v->size(); ++i) if ((*v)[i].state == kHeld && (*v)[i].gens.empty()) { (*v)[i].state = kBack; ++n; }
    return n;
}
/* a stored record was laid over the counter: a sale no sent write carries is BACK, and no unit of these is put on the counter again (the
   record's contents are the counter's). how kDown: this game took the counter down */
inline int Laid(Sales* v, int how = kLaid)
{
    int n = 0;
    for (size_t i = 0; i < v->size(); ++i)
    {
        Sale& s = (*v)[i];
        if (s.state == kSold || (s.state == kBack && !s.gens.empty())) continue;   /* a sent copy's answer decides that unit */
        if (s.laid == kOff) s.laid = how;
        if (s.state == kHeld && s.gens.empty()) { s.state = kBack; ++n; }
    }
    return n;
}

/* an ask of the world server still stands: sent and not older than the wait before it is sent again. An ask it never answered (it answers
   none that comes too soon after the last) is sent again, like the box journal's; an answer "still on its way" starts the wait anew */
inline int AskStands(int asked, unsigned int ageMs, unsigned int againMs) { return (asked != 0 && ageMs <= againMs) ? 1 : 0; }
/* 1 = a sale of the counter was sent and is not answered */
inline int SentOpen(const Sales& v)
{
    for (size_t i = 0; i < v.size(); ++i) if (v[i].state != kSold && !v[i].gens.empty()) return 1;
    return 0;
}
/* THE REMOVAL OF A COUNTER TAKEN DOWN WHILE A SALE OF IT IS SENT AND NOT ANSWERED waits for that answer, for the removal ends what the world
   server can answer from. 1 = it waits. pendAnswers: how often it answered "stored or on its way, not told yet" - twice in a row, an ask
   apart, is money that cannot be booked, and there the removal itself brings the answer (store_main.cpp SaleOwedLetGo). forced: the
   ground or the world leaves this game now */
const int kGonePendAnswers = 2;
inline int GoneWaits(int sentOpen, int pendAnswers, int forced) { return (sentOpen != 0 && forced == 0 && pendAnswers < kGonePendAnswers) ? 1 : 0; }
/* 1 = a unit not sold is neither back on the loaded counter nor on the ground yet: the counter is not written before it is */
inline int BackOpen(const Sales& v)
{
    for (size_t i = 0; i < v.size(); ++i) if (v[i].state == kBack && v[i].laid == kOff && v[i].away == 0 && v[i].gens.empty()) return 1;
    return 0;
}
/* what becomes of a decided sale's unit now. here: the counter is loaded; copyOwed: a copy of the counter read before it left is still to
   go; noRoom: the counter did not take the unit; settled: this game writes the counter, and the counter is its stored record - so a unit
   put on the ground is a change of the counter this game writes at once. Else it waits: for the record that is laid (kLaid), or the role */
const int kEndWait = 0, kEndSold = 1, kEndLetGo = 2, kEndGround = 3, kEndPutBack = 4;
inline int UnitEnd(const Sale& s, int here, int copyOwed, int noRoom, int settled)
{
    if (s.state == kHeld) return kEndWait;
    if (s.state == kSold) return kEndSold;
    if (!s.gens.empty()) return kEndWait;     /* a copy without it is sent */
    if (s.laid == kLaid) return kEndLetGo;    /* the record laid over the counter holds it */
    if (s.laid == kDown) return kEndGround;
    if (here != 0 && s.away == 0) return noRoom == 0 ? kEndPutBack : settled != 0 ? kEndGround : kEndWait;
    return (copyOwed != 0) ? kEndWait : kEndLetGo;   /* the counter went out of this game: its stored record holds the unit */
}

inline int SameCell(const cooppar::ParityItem& a, const cooppar::ParityItem& b)
{
    return (a.x == b.x && a.y == b.y && a.section == b.section && a.baseSid == b.baseSid) ? 1 : 0;
}
/* one unit onto / off a list of rows: its own stack's quantity, else a row of its own */
inline void RowInto(std::vector<cooppar::ParityItem>* items, const cooppar::ParityItem& row)
{
    for (size_t i = 0; i < items->size(); ++i) if (SameCell((*items)[i], row) != 0) { (*items)[i].quantity += row.quantity; return; }
    items->push_back(row);
}
inline int RowOutOf(std::vector<cooppar::ParityItem>* items, const cooppar::ParityItem& row)
{
    for (size_t i = 0; i < items->size(); ++i)
    {
        if (SameCell((*items)[i], row) == 0) continue;
        if ((*items)[i].quantity > row.quantity) (*items)[i].quantity -= row.quantity;
        else items->erase(items->begin() + (std::ptrdiff_t)i);
        return 1;
    }
    return 0;
}
/* the counter's rows with every unit held off it and not decided (or neither back nor on the ground yet): the counter as its stored record
   has it */
inline int RowsInto(const Sales& v, std::vector<cooppar::ParityItem>* items)
{
    int n = 0;
    for (size_t i = 0; i < v.size(); ++i) if (v[i].state == kHeld ? v[i].laid == kOff : (v[i].state == kBack && v[i].laid == kOff && v[i].away == 0 && v[i].gens.empty())) { RowInto(items, v[i].row); ++n; }
    return n;
}
inline int InRows(const std::vector<cooppar::ParityItem>& v, const cooppar::ParityItem& r)
{
    for (size_t i = 0; i < v.size(); ++i) if (SameCell(v[i], r) != 0) return 1;
    return 0;
}
/* 1 = the unit's place is free in `items`: every row of its section is its own stack with the unit gone, lay beside it when it was taken, or
   is a unit just put in (`in`) that lay beside it. A row's size is not in the record, so any other row may lie over the place */
inline int PlaceFree(const Sales& v, size_t at, const std::vector<size_t>& in, const std::vector<cooppar::ParityItem>& items)
{
    const Sale& s = v[at];
    for (size_t i = 0; i < items.size(); ++i)
    {
        const cooppar::ParityItem& r = items[i];
        if (r.section != s.row.section) continue;
        if (SameCell(r, s.row) != 0) { if (r.quantity + s.row.quantity > s.whole) return 0; continue; }
        int beside = InRows(s.others, r);
        for (size_t k = 0; k < in.size() && beside == 0; ++k) if (SameCell(r, v[in[k]].row) != 0 && InRows(v[in[k]].others, s.row) != 0) beside = 1;
        if (beside == 0) return 0;
    }
    return 1;
}
/* A COPY OF THE COUNTER (read at readSeq, the counter gone from this game's ground since) takes the BACK units whose place is free in it, the
   last taken first; the others are noted as not in it (Sale::inCopy). The number put in */
inline int CopyInto(Sales* v, unsigned long long readSeq, std::vector<cooppar::ParityItem>* items)
{
    std::vector<size_t> in;
    for (size_t i = v->size(); i > 0; --i)
    {
        Sale& s = (*v)[i - 1];
        s.inCopy = 0;
        if (s.state != kBack || s.laid != kOff || !s.gens.empty() || s.seq > readSeq || PlaceFree(*v, i - 1, in, *items) == 0) continue;
        RowInto(items, s.row);
        s.inCopy = 1; in.push_back(i - 1);
    }
    return (int)in.size();
}
/* those contents as this game's journal keeps them: with the units of the sales that very write (generation gen) carries */
inline int WroteInto(const Sales& v, unsigned int gen, std::vector<cooppar::ParityItem>* items)
{
    int n = 0;
    for (size_t i = 0; i < v.size(); ++i) if (v[i].state == kHeld && v[i].laid == kOff && GenIn(v[i], gen) != 0) { RowInto(items, v[i].row); ++n; }
    return n;
}
/* the one unit that left between two reads of the counter, as a row of one in its own cell. 0 = not exactly one unit of one row */
inline int UnitOf(const std::vector<cooppar::ParityItem>& before, const std::vector<cooppar::ParityItem>& after, cooppar::ParityItem* row)
{
    int found = 0;
    for (size_t i = 0; i < before.size(); ++i)
    {
        int left = 0;
        for (size_t k = 0; k < after.size(); ++k) if (SameCell(before[i], after[k]) != 0) { left = after[k].quantity; break; }
        const int gone = before[i].quantity - left;
        if (gone == 0) continue;
        if (gone != 1 || found != 0) return 0;
        *row = before[i]; row->quantity = 1; found = 1;
    }
    return found;
}

}   /* namespace shopsale */

#endif

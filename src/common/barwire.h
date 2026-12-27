#pragma once
// refill1 (docs/design-refill1.md sections 2-4, user-approved 2026-09-26): BARS REFILL EVERY 5 IN-GAME DAYS.
// The pure half: the shared per-town bar record the notebook keeps in town_bars.txt (store protocol 50, TOWN_BAR 47),
// its wire form, its merge rule, and the two refill decisions (is a town due; how many squads each hire list is asked
// for). ONE header compiled into the plugin (towngen.cpp, store.cpp), the notebook (store_main.cpp) and the offline
// suite, so the three cannot hold different ideas of one record.
//
// A ROW, keyed by the town's FCS stringID:
//   usualSet     1 once the bar's usual size is recorded (the holder's first check-up after the town's first roll, or,
//                for a town first seen already rolled, its live count)
//   usualPeople  max(the free recruits counted then, the list's expected roll - BarUsualFromRoll below); the roll
//                already includes the host's recruit multiplier
//   usualSquads  hire squads with a free member counted then (the expected squads when the expected roll is larger)
//   lastFilled   absolute in-game hours of the last fill (the first roll or a top-up); < 0 = never.
//   generation   T-1590 piece 2 (c), F2530 (owner 2078): the row's write number - the world server stores a write only at its
//                stored generation + 1 (0 = a row from a v1 file line, never written under this rule)
//   writer       the slot of the game that wrote it (-1 = not known: a v1 line)
//   sx, sy       the town's area square (poskey's 64 x 64 cells; -1 = not known): the world server's holder test
// THE RULE (BarJudgeWrite, as townpop.h TownPopJudgeWrite and townverwire.h TvJudgeWrite): only the game the area map names as the
//   holder of the town's area writes its row, naming itself, at the stored generation + 1; the row is then stored WHOLE (no
//   larger-wins or later-wins merge: the holder's row is the fact). A refused row is answered with the stored row (to the writer
//   only; the empty row when none is stored), which every game takes (BarTakeStored: the server always wins). A town keeps the square
//   its stored row names (kBarRefuseSquare).
// WIRE (TOWN_BAR, both ways; store protocol 206, 204 on its branch): {u32 count 1..256, count x [u32 sidLen 1..128, sid bytes, u32 usualSet,
//   u32 usualPeople, u32 usualSquads, f64 lastFilled, u32 generation, i32 writer, i32 sx, i32 sy]}, little-endian as every store
//   message.
// FILE LINE: v2<TAB>sid<TAB>usualSet<TAB>usualPeople<TAB>usualSquads<TAB>lastFilled<TAB>generation<TAB>writer<TAB>sx<TAB>sy;
//   a v1 line (the first five fields) still reads, at generation 0 with writer and square unknown.
#include <string>
#include <vector>
#include <map>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include "clockmath.h"   /* DateNotOfThisClock */

namespace coopbar {

const double kRefillPeriodHours = 120.0;   // 5 in-game days (design s2 step 3)
const float  kRefillNearUnits = 250.0f;    // the nearby rule: a player character within this of the bar building (design s3)
const unsigned kBarMaxRows = 256, kBarMaxSid = 128, kBarMaxPeople = 10000, kBarMaxSquads = 1000;
const int kBarMaxWriter = 4095;
const size_t kBarRowFixedBytes = 36;       // a wire row's bytes after its sid

struct BarRow
{
    unsigned usualSet, usualPeople, usualSquads;
    double lastFilled;
    unsigned generation;
    int writer, sx, sy;
    BarRow() : usualSet(0), usualPeople(0), usualSquads(0), lastFilled(-1.0), generation(0), writer(-1), sx(-1), sy(-1) {}
};
typedef std::map<std::string, BarRow> BarTable;
struct BarWireRow { std::string sid; BarRow row; };

inline bool BarSidOk(const std::string& s)
{
    if (s.empty() || s.size() > kBarMaxSid) return false;
    for (size_t i = 0; i < s.size(); ++i) if ((unsigned char)s[i] < 0x20) return false;   /* no tab, no newline: the file line stays one line */
    return true;
}
inline bool BarRowOk(const BarRow& r)
{
    if (r.usualSet > 1 || r.usualPeople > kBarMaxPeople || r.usualSquads > kBarMaxSquads) return false;
    if (!(r.lastFilled == r.lastFilled) || r.lastFilled > 1.0e9 || r.lastFilled < -1.0e9) return false;   /* NaN and absurd clocks refused */
    if (r.writer < -1 || r.writer > kBarMaxWriter || r.sx < -1 || r.sx > 63 || r.sy < -1 || r.sy > 63) return false;
    return true;
}

// T-1590 piece 2 (c) (#33, F2530, owner 2078): THE WORLD SERVER'S RULE, which replaces the old larger / later-wins merge. One
// write of town `sid`'s row `in` from slot senderSlot; holderSlot: the slot the area map names as the holder of the row's area
// square (-1 nobody); exists / stored: the stored row. As townpop.h TownPopJudgeWrite: the writer names itself, only the holder
// writes, and only at the stored generation + 1 (1 when none is stored); the very same row again is a harmless repeat.
enum { kBarAccept = 0, kBarRepeat, kBarRefuseBad, kBarRefuseWriter, kBarRefuseNotHolder, kBarRefuseOlder, kBarRefuseSameGen, kBarRefuseNotNext, kBarRefuseSquare };
inline const char* BarJudgeName(int v)
{
    return v == kBarAccept ? "accept" : v == kBarRepeat ? "repeat" : v == kBarRefuseBad ? "bad" : v == kBarRefuseWriter ? "writer" : v == kBarRefuseNotHolder ? "notHolder"
         : v == kBarRefuseOlder ? "older" : v == kBarRefuseSameGen ? "sameGen" : v == kBarRefuseSquare ? "square" : "notNext";
}
inline int BarSame(const BarRow& a, const BarRow& b)
{
    return (a.usualSet == b.usualSet && a.usualPeople == b.usualPeople && a.usualSquads == b.usualSquads && a.lastFilled == b.lastFilled
            && a.generation == b.generation && a.writer == b.writer && a.sx == b.sx && a.sy == b.sy) ? 1 : 0;
}
inline int BarJudgeWrite(const std::string& sid, int exists, const BarRow& stored, const BarRow& in, int senderSlot, int holderSlot)
{
    if (!BarSidOk(sid) || !BarRowOk(in) || in.sx < 0 || in.sy < 0) return kBarRefuseBad;
    if (senderSlot < 0 || in.writer != senderSlot) return kBarRefuseWriter;
    /* review M2 (2026-12-09): the holder is looked up at the row's own square, so a town keeps the square its stored row names (a v1
       row's unknown square is taken over) - a writer naming another square to pass the holder test is refused */
    if (exists != 0 && stored.sx >= 0 && stored.sy >= 0 && (in.sx != stored.sx || in.sy != stored.sy)) return kBarRefuseSquare;
    if (holderSlot < 0 || senderSlot != holderSlot) return kBarRefuseNotHolder;
    const unsigned base = (exists != 0) ? stored.generation : 0u;
    if (exists != 0 && in.generation == stored.generation && BarSame(stored, in) != 0) return kBarRepeat;
    if (in.generation == base + 1u) return kBarAccept;
    if (in.generation < base) return kBarRefuseOlder;
    if (in.generation == base) return kBarRefuseSameGen;
    return kBarRefuseNotNext;
}
// THE GAME'S WRITE: the holder's values as the next row - the generation one above the last the world server sent (serverGen,
// 0 = none known), this game as the writer, the town's area square.
inline BarRow BarNextWrite(unsigned serverGen, const BarRow& vals, int writerSlot, int sx, int sy)
{
    BarRow n = vals;
    n.generation = serverGen + 1u; n.writer = writerSlot; n.sx = sx; n.sy = sy;
    return n;
}
// Review L1 (2026-12-09): THE EMPTY ROW - the world server's answer to a refused write of a town it holds no row for (BarRow(): never a
// stored row, which always carries its area square); the writer takes it as "no row" and drops its own guess (BarTakeStored).
inline int BarIsNone(const BarRow& r) { return BarSame(r, BarRow()); }
// Review check (i) (2026-12-09): THIS GAME'S WRITES IN FLIGHT for one town - lo..hi the generations it sent that the world server has
// not answered yet (0 = none). A second write before the answer goes one above the write in flight, not one above the server's last
// row (that one would be refused as the same generation and its values lost).
struct BarInflight { unsigned lo, hi; BarInflight() : lo(0), hi(0) {} };
// the generation the next write is made one above: the server's last row's, or this game's own write in flight when higher
inline unsigned BarWriteBase(unsigned serverGen, const BarInflight& f) { return f.hi > serverGen ? f.hi : serverGen; }
inline void BarInflightSent(BarInflight* f, unsigned gen) { if (f == 0 || gen == 0) return; if (f->hi == 0) f->lo = gen; if (gen > f->hi) f->hi = gen; }
// a row from the world server for the town at generation g (the world server answers in order): at or above hi, every write in flight
// is answered; from lo up, this game's earlier writes are stored and the later stay in flight; below lo, a refusal (or a row stored
// before them) - the chain is broken and nothing is in flight
inline void BarInflightOnArrive(BarInflight* f, unsigned g)
{
    if (f == 0 || f->hi == 0) return;
    if (g >= f->hi || g < f->lo) { f->lo = 0; f->hi = 0; return; }
    f->lo = g + 1u;
}
// THE GAME TAKES A ROW THE WORLD SERVER SENT (stored there: its WELCOME push, a stored row's broadcast, or the answer to a refused
// write): the server always wins - the row replaces this game's, except this game's own write not yet sent at a higher generation
// (pendingGen: its generation, 0 = none), which is kept until it is written. *serverGen (may be 0) gets the row's generation.
// 1 = the table now holds the server's row.
inline int BarTakeStored(BarTable* t, unsigned* serverGen, const std::string& sid, const BarRow& in, unsigned pendingGen)
{
    if (t == 0 || !BarSidOk(sid) || !BarRowOk(in)) return 0;
    if (serverGen != 0) *serverGen = in.generation;
    if (pendingGen > in.generation) return 0;
    if (BarIsNone(in) != 0) { t->erase(sid); return 1; }   /* review L1: the server holds no row - this game's guess is dropped */
    (*t)[sid] = in;
    return 1;
}
inline void BarPutU32(std::vector<char>* b, unsigned v) { char c[4]; std::memcpy(c, &v, 4); b->insert(b->end(), c, c + 4); }
inline void BarPutF64(std::vector<char>* b, double v) { char c[8]; std::memcpy(c, &v, 8); b->insert(b->end(), c, c + 8); }
inline bool EncodeBarRows(std::vector<char>* out, const std::vector<BarWireRow>& rows)
{
    if (out == 0 || rows.empty() || rows.size() > kBarMaxRows) return false;
    std::vector<char> b;
    BarPutU32(&b, (unsigned)rows.size());
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (!BarSidOk(rows[i].sid) || !BarRowOk(rows[i].row)) return false;
        BarPutU32(&b, (unsigned)rows[i].sid.size()); b.insert(b.end(), rows[i].sid.begin(), rows[i].sid.end());
        BarPutU32(&b, rows[i].row.usualSet); BarPutU32(&b, rows[i].row.usualPeople); BarPutU32(&b, rows[i].row.usualSquads);
        BarPutF64(&b, rows[i].row.lastFilled);
        BarPutU32(&b, rows[i].row.generation); BarPutU32(&b, (unsigned)rows[i].row.writer); BarPutU32(&b, (unsigned)rows[i].row.sx); BarPutU32(&b, (unsigned)rows[i].row.sy);
    }
    out->swap(b);
    return true;
}
// 1 = decoded (every row valid, nothing trailing), 0 = malformed (nothing is taken from it)
inline int DecodeBarRows(const char* p, size_t n, std::vector<BarWireRow>* out)
{
    if (out == 0) return 0;
    out->clear();
    if (p == 0 || n < 4) return 0;
    size_t at = 0; unsigned count = 0;
    std::memcpy(&count, p, 4); at = 4;
    if (count == 0 || count > kBarMaxRows) return 0;
    std::vector<BarWireRow> v;
    for (unsigned i = 0; i < count; ++i)
    {
        unsigned len = 0;
        if (n - at < 4) return 0;
        std::memcpy(&len, p + at, 4); at += 4;
        if (len == 0 || len > kBarMaxSid || n - at < (size_t)len + kBarRowFixedBytes) return 0;
        BarWireRow w; w.sid.assign(p + at, len); at += len;
        std::memcpy(&w.row.usualSet, p + at, 4); std::memcpy(&w.row.usualPeople, p + at + 4, 4); std::memcpy(&w.row.usualSquads, p + at + 8, 4);
        std::memcpy(&w.row.lastFilled, p + at + 12, 8);
        std::memcpy(&w.row.generation, p + at + 20, 4); std::memcpy(&w.row.writer, p + at + 24, 4); std::memcpy(&w.row.sx, p + at + 28, 4); std::memcpy(&w.row.sy, p + at + 32, 4);
        at += kBarRowFixedBytes;
        if (!BarSidOk(w.sid) || !BarRowOk(w.row)) return 0;
        v.push_back(w);
    }
    if (at != n) return 0;
    out->swap(v);
    return 1;
}
inline std::string BarLine(const std::string& sid, const BarRow& r)
{
    char b[160];
    _snprintf(b, 159, "\t%u\t%u\t%u\t%.6f\t%u\t%d\t%d\t%d\n", r.usualSet, r.usualPeople, r.usualSquads, r.lastFilled, r.generation, r.writer, r.sx, r.sy); b[159] = 0;
    return "v2\t" + sid + b;
}
// a whole number field of a file line: digits, a leading '-' only when neg is allowed
inline bool BarIntField(const std::string& f, bool neg)
{
    if (f.empty()) return false;
    size_t k = (neg && f[0] == '-') ? 1 : 0;
    if (k == f.size() || f.size() > 11) return false;
    for (; k < f.size(); ++k) if (f[k] < '0' || f[k] > '9') return false;
    return true;
}
// 1 = a row was read into the table (stored whole), 0 = the line is not a v1 or v2 row
inline int BarParseLine(const std::string& line0, BarTable* t)
{
    std::string line(line0);
    while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == '\n')) line.erase(line.size() - 1);
    const int v2 = line.compare(0, 3, "v2\t") == 0 ? 1 : 0;
    if (v2 == 0 && line.compare(0, 3, "v1\t") != 0) return 0;
    std::vector<std::string> f;
    size_t s = 3;
    for (;;) { const size_t e = line.find('\t', s); if (e == std::string::npos) { f.push_back(line.substr(s)); break; } f.push_back(line.substr(s, e - s)); s = e + 1; }
    if (f.size() != (v2 != 0 ? 9u : 5u)) return 0;
    for (size_t i = 1; i < 4; ++i) { if (f[i].empty()) return 0; for (size_t k = 0; k < f[i].size(); ++k) if (f[i][k] < '0' || f[i][k] > '9') return 0; }
    if (f[4].empty()) return 0;
    char* end = 0;
    BarRow r;
    r.usualSet = (unsigned)std::strtoul(f[1].c_str(), 0, 10); r.usualPeople = (unsigned)std::strtoul(f[2].c_str(), 0, 10); r.usualSquads = (unsigned)std::strtoul(f[3].c_str(), 0, 10);
    r.lastFilled = std::strtod(f[4].c_str(), &end);
    if (end == 0 || *end != 0) return 0;
    if (v2 != 0)
    {
        if (!BarIntField(f[5], false) || !BarIntField(f[6], true) || !BarIntField(f[7], true) || !BarIntField(f[8], true)) return 0;
        r.generation = (unsigned)std::strtoul(f[5].c_str(), 0, 10);
        r.writer = (int)std::strtol(f[6].c_str(), 0, 10); r.sx = (int)std::strtol(f[7].c_str(), 0, 10); r.sy = (int)std::strtol(f[8].c_str(), 0, 10);
    }
    if (!BarSidOk(f[0]) || !BarRowOk(r)) return 0;
    if (t != 0) (*t)[f[0]] = r;
    return 1;
}

// THE DUE DECISION (design s2 step 3; the nearby rule and the owed-list test are the caller's, they need the engine).
// 1 = due, 0 = not yet, -1 = no world clock. `forced` is the TEST verb `refill now`: it skips the timer only.
// A last fill is always stamped as now, so on the world's clock none lies ahead (bound 0, coopclock::DateNotOfThisClock): one that
// does was stamped on a faster clock, and the bar is due - its next top-up stamps it right. clockIsWorlds 0 = that is not judged.
inline int RefillDue(double nowHours, double lastFilled, int forced, int clockIsWorlds = 0)
{
    if (nowHours < 0.0) return -1;
    if (forced != 0) return 1;
    if (lastFilled < 0.0) return 1;   /* recorded but never stamped: nothing to wait for */
    if (coopclock::DateNotOfThisClock(clockIsWorlds, lastFilled, nowHours, 0.0) != 0) return 1;
    return (nowHours - lastFilled >= kRefillPeriodHours) ? 1 : 0;
}
// refill3 (T382): the rate limit of a forced town's "skipped at its check-up" line - the first is shown at once, then one per
// kForcedSkipLineMs of the tick clock (compared as a difference, so a wrapped GetTickCount is fine).
const unsigned kForcedSkipLineMs = 30000;
inline int ForcedSkipLineDue(unsigned nowMs, unsigned lastMs, int logged)
{
    if (logged == 0) return 1;
    return (nowMs - lastMs >= kForcedSkipLineMs) ? 1 : 0;
}
// missing -> hire squads wanted: ceil(missing / (usual people / usual squads)) = ceil(missing x squads / people).
inline int RefillSquadsWanted(int usualPeople, int usualSquads, int freeNow)
{
    if (usualPeople <= 0 || usualSquads <= 0) return 0;
    const int missing = usualPeople - (freeNow < 0 ? 0 : freeNow);
    if (missing <= 0) return 0;
    const long long w = ((long long)missing * usualSquads + usualPeople - 1) / usualPeople;
    return (w > 100000) ? 100000 : (int)w;
}
// The wanted squads SPREAD over the hire entries in list order, each at most its own original count x the multiplier;
// every non-hire entry (and a hire entry with no count of its own) is 0, so uniques and other bar squads are never
// rolled. Returns the squads asked for in total (<= wanted).
inline int RefillEntryCounts(int wanted, const int* orig, const unsigned char* hire, int n, int mult, int* out)
{
    int left = wanted < 0 ? 0 : wanted;
    if (mult < 1) mult = 1;
    for (int i = 0; i < n; ++i)
    {
        out[i] = 0;
        if (hire[i] == 0 || orig[i] <= 0 || left <= 0) continue;
        const int cap = orig[i] * mult;
        const int c = (left < cap) ? left : cap;
        out[i] = c; left -= c;
    }
    return (wanted < 0 ? 0 : wanted) - left;
}
// The nearby rule's geometry: 1 = (px,pz) is within r of any of the nb bar positions (ground plane).
inline int RefillNearAny(const float* bx, const float* bz, int nb, float px, float pz, float r)
{
    for (int i = 0; i < nb; ++i) { const float dx = px - bx[i], dz = pz - bz[i]; if (dx * dx + dz * dz <= r * r) return 1; }
    return 0;
}

// THE EXPECTED ROLL of one bar list entry (review-refill1 item 3; recruit-refill-read R4; decomp 9fbe50:71-96), count c
// and chance p %: a floor g = int(p x 0.5 x 0.01 x c) squads when c > 2 (else 0), then one more squad per d100 at or under
// p, STOPPING AT THE FIRST MISS or at c. Expected squads = g + (q + q^2 + ... + q^(c-g)), q = p / 100 - not g + (c-g) x q,
// because the roll stops at the first miss.
inline double BarExpectedSquads(int count, int chance)
{
    if (count <= 0) return 0.0;
    if (count > 10000) count = 10000;
    if (chance < 0) chance = 0;
    if (chance > 100) chance = 100;
    int g = 0;
    if (count > 2) g = (int)((double)chance * 0.5 * 0.01 * (double)count);
    if (g >= count) return (double)count;
    const double q = (double)chance / 100.0;
    double sum = 0.0, qk = 1.0;
    for (int k = g; k < count; ++k) { qk *= q; sum += qk; }
    return (double)g + sum;
}
// THE USUAL SIZE the holder reports (review-refill1 item 3): people = max(the roll's own count, the expected roll), the
// expected roll = expected squads x people per squad (the roll's people / squads, or 3 when it made no squad). When the
// expected roll is the larger, the squads are the expected squads rounded (at least 1), so the people-per-squad ratio the
// top-up divides by stays the roll's own. expectedSquads < 0 = not known: the count as it stands.
inline void BarUsualFromRoll(int rollPeople, int rollSquads, double expectedSquads, unsigned* people, unsigned* squads)
{
    if (rollPeople < 0) rollPeople = 0;
    if (rollSquads < 0) rollSquads = 0;
    *people = (unsigned)rollPeople; *squads = (unsigned)rollSquads;
    if (!(expectedSquads > 0.0)) return;
    if (expectedSquads > (double)kBarMaxSquads) expectedSquads = (double)kBarMaxSquads;
    const double pps = (rollSquads > 0 && rollPeople > 0) ? (double)rollPeople / (double)rollSquads : 3.0;
    double epd = expectedSquads * pps + 0.5;
    if (epd > (double)kBarMaxPeople) epd = (double)kBarMaxPeople;
    const int ep = (int)epd;
    if (ep <= rollPeople) return;
    int es = (int)(expectedSquads + 0.5);
    if (es < 1) es = 1;
    *people = (unsigned)ep; *squads = (unsigned)es;
}

// THE USUAL SIZE FROM A LIVE COUNT (refill2; T374: The Hub recorded usual=1 from=live with no expected-roll floor because
// its bar list was not known yet). expectedSquads < 0 = the list is not known: 0, nothing recorded - a later check-up asks
// again (usualWaitList). Otherwise 1 and *people / *squads = BarUsualFromRoll: max(the live count, the expected roll).
inline int BarUsualFromLive(int livePeople, int liveSquads, double expectedSquads, unsigned* people, unsigned* squads)
{
    *people = 0; *squads = 0;
    if (!(expectedSquads >= 0.0)) return 0;
    BarUsualFromRoll(livePeople, liveSquads, expectedSquads, people, squads);
    return 1;
}

}   // namespace coopbar

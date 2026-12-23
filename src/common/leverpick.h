/* src/common/leverpick.h - T-1218 (owner decision 1440 a, 2026-11-03): the one-target rule for every TEST-ONLY command that picks
 * its target by name, key or template.
 *
 * A pick by name or key used to take the nearest or the first-loaded match, so a request that named "Dust Bandit" or a key fragment
 * shared by two buildings acted on whichever one the walk met first (runs T1421, T1555, T1801: the wrong object). Now:
 *   0 matches          - refused by the caller in its own "no such ..." words (kNone);
 *   exactly 1 match    - picked (kOne);
 *   several matches    - refused (kSeveral), naming the count and the first kShowMax matches in the resolver's order;
 *   `<text>#<k>`       - (manager's decision 2026-11-03) picks the k-th match (1-based) in the resolver's stable order: nearest first
 *                        for a pick by a character's name, load order (the walk's own order) for a pick by key; a k beyond the
 *                        matches is refused naming the count (kOutOfRange).
 * Tiers: a resolver may rank its matches (Add's tier: lower wins). Only the lowest tier present is counted, so an EXACT key match
 * (tier 0) wins over substring matches (tier 1) and a request naming a full key keeps working however many keys contain it.
 *
 * Pure: no engine memory, no Windows; the offline suite runs the same functions. C++03 (VS2010 v100).
 */
#pragma once

#include <algorithm>
#include <cstdio>
#include <cstdlib>   /* T-578: TasksNearNumber's strtod */
#include <string>
#include <vector>

namespace leverpick {

const int kShowMax = 5;     /* matches named in a refusal */
const int kSelMax  = 999;   /* the largest #k */

const int kNone       = 0;  /* nothing matched: the caller's own words */
const int kOne        = 1;  /* exactly one match, or #k within the matches: picked */
const int kSeveral    = 2;  /* several matches and no #k: refused */
const int kOutOfRange = 3;  /* #k beyond the matches: refused */

/* `<text>#<k>` -> *base = <text> (trailing spaces / tabs cut), *k = k. 0 = no selector (*base = sel, *k = 0; a '#' followed by
   anything but digits is part of the text); 1 = a selector; -1 = a malformed one: "#" with no digits, k = 0, k > kSelMax, or no
   text before it (*base = sel, *k = 0). */
inline int SplitSelector(const std::string& sel, std::string* base, int* k)
{
    *k = 0; *base = sel;
    const std::string::size_type h = sel.rfind('#');
    if (h == std::string::npos) return 0;
    const std::string digits = sel.substr(h + 1);
    if (digits.empty()) return -1;
    for (size_t i = 0; i < digits.size(); ++i) if (digits[i] < '0' || digits[i] > '9') return 0;
    if (digits.size() > 3) return -1;
    int v = 0;
    for (size_t i = 0; i < digits.size(); ++i) v = v * 10 + (digits[i] - '0');
    std::string b = sel.substr(0, h);
    while (!b.empty() && (b[b.size() - 1] == ' ' || b[b.size() - 1] == '\t')) b.erase(b.size() - 1);
    if (v < 1 || v > kSelMax || b.empty()) return -1;
    *base = b; *k = v;
    return 1;
}

/* The rule: count = the matches counted (the lowest tier's), k = the #k (0 = none). */
inline int Verdict(long count, int k)
{
    if (count <= 0) return kNone;
    if (k <= 0) return (count == 1) ? kOne : kSeveral;
    return (k <= count) ? kOne : kOutOfRange;
}

inline std::string Num(long v) { char b[24]; std::sprintf(b, "%ld", v); return b; }

/* "a, b, c" - the first kShowMax names, then " and N more" when count is larger. */
inline std::string ShowList(const std::vector<std::string>& names, long count)
{
    std::string r;
    long shown = 0;
    for (size_t i = 0; i < names.size() && shown < kShowMax; ++i, ++shown) { if (i) r += ", "; r += names[i]; }
    if (count > shown) r += " and " + Num(count - shown) + " more";
    return r;
}

/* The refusal words (the caller prefixes its `error <verb>: ` or its module's own line head). what = the matches' description
   ("characters named 'dust bandit' within 1000 units"), order = the order words ("nearest first", "load order").
   kSeveral:    "3 characters named 'x' ... match (nearest first): a, b, c - exactly one must match; add #1..#3 to pick one"
   kOutOfRange: "#5 asked but only 3 characters named 'x' ... match (nearest first): a, b, c" */
inline std::string Refusal(int verdict, long count, int k, const std::string& what, const char* order, const std::vector<std::string>& firstNames)
{
    const std::string tail = std::string(" match (") + order + "): " + ShowList(firstNames, count);
    if (verdict == kSeveral) return Num(count) + " " + what + tail + " - exactly one must match; add #1..#" + Num(count) + " to pick one";
    if (verdict == kOutOfRange) return "#" + Num(k) + " asked but only " + Num(count) + " " + what + tail;
    return std::string();
}

/* T-1262: the count tail of a name pick's "no ... named ..." words. onList = the matches on the engine's character-update list (any
   distance); offList = the dead matches found only through the mod's uid table (a dead character leaves the update list);
   offWalked = the pick walked the uid table (the dead pick). Without the walk " (N such loaded at any distance)"; with it
   " (N such loaded at any distance: A on the character update list + B dead off it in the uid table)", N = A + B. It holds one
   " (" only: a caller keeps the tail from its last " (" (items.cpp P105NameUid). */
inline std::string NoneCountTail(long onList, long offList, bool offWalked)
{
    if (!offWalked) return " (" + Num(onList) + " such loaded at any distance)";
    return " (" + Num(onList + offList) + " such loaded at any distance: " + Num(onList) + " on the character update list + "
           + Num(offList) + " dead off it in the uid table)";
}

inline std::string BadSelector(const std::string& sel)
{
    return "a malformed #<k> in '" + sel + "' (#1..#" + Num(kSelMax) + " after the name or key)";
}

/* The matches of one pick. Add every candidate that matches; Decide applies the rule over the lowest tier present, the rows sorted
   by `order` ascending (equal orders keep the order they were added in). T is copied: a pointer, an index or a std::pair. */
template <class T>
class Picker
{
public:
    struct Row { int tier; double order; unsigned long seq; T item; std::string name; };
    explicit Picker(int k) : k_(k), seq_(0) {}
    void Add(const T& item, int tier, double order, const std::string& name)
    {
        Row r; r.tier = tier; r.order = order; r.seq = seq_++; r.item = item; r.name = name;
        rows_.push_back(r);
    }
    /* the matches counted: those of the lowest tier present */
    long Count() const
    {
        long n = 0; const int t = BestTier();
        for (size_t i = 0; i < rows_.size(); ++i) if (rows_[i].tier == t) ++n;
        return n;
    }
    long Total() const { return (long)rows_.size(); }
    /* kOne: *out = the pick (*outRow, when given, its row). kSeveral / kOutOfRange: *why = the refusal. kNone: nothing set. */
    int Decide(T* out, const std::string& what, const char* order, std::string* why, Row* outRow = 0) const
    {
        std::vector<Row> use;
        const int t = BestTier();
        for (size_t i = 0; i < rows_.size(); ++i) if (rows_[i].tier == t) use.push_back(rows_[i]);
        std::stable_sort(use.begin(), use.end(), Less());
        const int v = Verdict((long)use.size(), k_);
        if (v == kOne)
        {
            const Row& r = use[(k_ > 0) ? (size_t)(k_ - 1) : 0];
            *out = r.item;
            if (outRow != 0) *outRow = r;
        }
        else if (v != kNone)
        {
            std::vector<std::string> names;
            for (size_t i = 0; i < use.size() && (int)i < kShowMax; ++i) names.push_back(use[i].name);
            *why = Refusal(v, (long)use.size(), k_, what, order, names);
        }
        return v;
    }
private:
    struct Less { bool operator()(const Row& a, const Row& b) const { return a.order < b.order; } };
    int BestTier() const
    {
        int t = 0x7FFFFFFF;
        for (size_t i = 0; i < rows_.size(); ++i) if (rows_[i].tier < t) t = rows_[i].tier;
        return t;
    }
    int k_;
    unsigned long seq_;
    std::vector<Row> rows_;
};

/* T-578 (F2147 / F2149) TEST-ONLY `tasks near <x> <z> [<r>]` (speech.cpp TasksNearCommand): every loaded character within r (flat
   x / z distance) of the point. TasksNearParse reads the words after "near": 1 = parsed (*r = kTasksNearR when left out); 0 = refused
   with *why: x or z missing or not a number, r not above 0 or above kTasksNearRMax, a word after r. A number is a whole word that
   strtod reads to its end, within +-1e7. kTasksNearPrintMax characters are printed per call, nearest first; the tally counts all. */
const float kTasksNearR = 10.0f;
const float kTasksNearRMax = 500.0f;
const int kTasksNearPrintMax = 32;
inline int TasksNearNumber(const std::string& w, float* v)
{
    if (w.empty()) return 0;
    char* end = 0;
    const double d = std::strtod(w.c_str(), &end);
    if (end == 0 || *end != 0 || end == w.c_str() || !(d > -1.0e7 && d < 1.0e7)) return 0;
    *v = (float)d;
    return 1;
}
inline int TasksNearParse(const std::string& rest, float* x, float* z, float* r, std::string* why)
{
    *x = 0.0f; *z = 0.0f; *r = kTasksNearR; why->clear();
    std::vector<std::string> w;
    std::string cur;
    for (std::string::size_type i = 0; i <= rest.size(); ++i)
    {
        const char c = (i < rest.size()) ? rest[i] : ' ';
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { if (!cur.empty()) { w.push_back(cur); cur.clear(); } }
        else cur += c;
    }
    if (w.size() < 2 || !TasksNearNumber(w[0], x) || !TasksNearNumber(w[1], z)) { *why = "usage tasks near <x> <z> [<r>]"; return 0; }
    if (w.size() > 3) { *why = "usage tasks near <x> <z> [<r>] (a word after r)"; return 0; }
    if (w.size() == 3 && (!TasksNearNumber(w[2], r) || !(*r > 0.0f) || *r > kTasksNearRMax))
    {
        char b[96];
        std::sprintf(b, "the radius must be a number above 0 and at most %.0f", (double)kTasksNearRMax);
        *why = b; *r = kTasksNearR;
        return 0;
    }
    return 1;
}

/* T-1557 TEST-ONLY (capturetest; owner 2026-12-01 "lets make the test command place the way a player does"): the lever's words
   `<victimUid> [squadTemplateSid] [taskType]`. The slaver comes from a SQUAD template (a record id such as 3387-gamedata.base: one
   word with a '-'), made by the engine's own squad maker; a last word of 1-4 digits is the task type (default 182).
   1 = read, 0 = usage, -1 = task type out of 1..1000, -2 = the template word is not a record id (e.g. a character template name). */
const char* const kCaptSquadDefault = "3387-gamedata.base";   /* SQUAD_TEMPLATE 'Slaver caravan' (its faction: Slave Traders 1084-gamedata.base) */
inline std::string CaptTrim(const std::string& s)
{
    const std::string::size_type a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return std::string();
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
inline int CaptureArgParse(const std::string& arg, unsigned int* victim, std::string* tplSid, int* type)
{
    *victim = 0; tplSid->clear(); *type = 182;
    unsigned int v = 0; int used = 0;
    if (std::sscanf(arg.c_str(), "%u%n", &v, &used) < 1 || v == 0) return 0;
    std::string rest = CaptTrim(arg.substr((size_t)used));
    const std::string::size_type sp = rest.find_last_of(' ');
    const std::string tail = (sp == std::string::npos) ? rest : rest.substr(sp + 1);
    if (!tail.empty() && tail.size() <= 4 && tail.find_first_not_of("0123456789") == std::string::npos)
    {
        *type = std::atoi(tail.c_str());
        rest = (sp == std::string::npos) ? std::string() : CaptTrim(rest.substr(0, sp));
    }
    *victim = v;
    *tplSid = rest.empty() ? std::string(kCaptSquadDefault) : rest;
    if (tplSid->find_first_of(" \t") != std::string::npos || tplSid->find('-') == std::string::npos) return -2;
    if (*type <= 0 || *type > 1000) return -1;
    return 1;
}
inline std::string CaptUidText(unsigned int u) { char b[16]; std::sprintf(b, "%u", u); return b; }
/* the step-1 line, once the engine-made slaver has its uid - with its lasting key, or key=none when none came within the wait */
inline std::string CaptureStep1Line(unsigned int slaver, const std::string& key, const std::string& tplSid, const std::string& faction,
                                    int members, int leader, long adoptWaitMs, unsigned int victim)
{
    return "[CAPT] capturetest step 1 spawned: slaver uid=" + CaptUidText(slaver) + " key=" + (key.empty() ? std::string("none") : key)
         + " squad template='" + tplSid + "' faction='" + faction + "' members=" + Num(members) + " leader=" + Num(leader)
         + " adoptWaitMs=" + Num(adoptWaitMs) + " - made by the engine's createRandomSquad, adopted by this game's sweep and sent to the"
           " other game as its world characters are, 3 u from victim uid=" + CaptUidText(victim);
}
/* T-1557 TEST-ONLY: `kill uid:<n>` - the exact character by its uid. 0 = not this form, 1 = read (*uid > 0), -1 = malformed. */
inline int KillUidForm(const std::string& w, unsigned int* uid)
{
    *uid = 0;
    if (w.compare(0, 4, "uid:") != 0) return 0;
    const std::string d = w.substr(4);
    if (d.empty() || d.size() > 10 || d.find_first_not_of("0123456789") != std::string::npos) return -1;
    unsigned long long v = 0;
    for (size_t i = 0; i < d.size(); ++i) v = v * 10ULL + (unsigned long long)(d[i] - '0');
    if (v == 0 || v > 0xFFFFFFFFULL) return -1;
    *uid = (unsigned int)v;
    return 1;
}

/* T-1549 TEST-ONLY (DEV build): `packbuytest <ghost|own> [sid=<baseSid>] [trader=spawned|<uid>] open` - the trade window opened through
   the buy's own road (PbProbeTrader: the player's trade window with a pack-backed trader) and LEFT OPEN: no buy, no close, the buyer not
   put back. It buys nothing, so any word that shapes a trade (stack / sell, match, all, fit, packfill=, cats=) or a goto with it is
   refused. 1 = refused. */
inline int PbOpenComboBad(const std::string& kind, int fill, int all, int match, int fit, int cats)
{
    return (!kind.empty() || fill >= 0 || all != 0 || match != 0 || fit != 0 || cats >= 0) ? 1 : 0;
}
/* its one line: the window and the trader it shows */
inline std::string PbOpenLine(const std::string& which, unsigned int trader, unsigned int buyer, const std::string& dist,
                              const std::string& shopSection, int tries)
{
    return "[STORE] packbuytest open " + which + " trader=" + CaptUidText(trader) + " buyer=" + CaptUidText(buyer) + " dist=" + dist
         + " window=trade (the player's money trade window, pack-backed; shop side section " + (shopSection.empty() ? std::string("?") : shopSection)
         + ") tries=" + Num(tries) + " - left open: no buy, no close";
}

/* TEST-ONLY `itemtest fill <me|name> <section> <sid> [<sid> ...]` (DEV build; items.cpp ItemTestFillCommand): one section of a
   character THIS game owns filled through the engine's own section add, one record after another (each until the section refuses
   it), so a later item finds no room there; the free squares left are counted. Up to kSecFillSids records. 1 = parsed. */
const size_t kSecFillSids = 4;
inline int SecFillParse(const std::string& rest, std::string* who, std::string* section, std::vector<std::string>* sids, std::string* why)
{
    std::vector<std::string> t;
    std::string cur;
    for (size_t i = 0; i <= rest.size(); ++i)
    {
        const char c = (i < rest.size()) ? rest[i] : ' ';
        if (c == ' ' || c == '\t') { if (!cur.empty()) { t.push_back(cur); cur.clear(); } }
        else cur += c;
    }
    who->clear(); section->clear(); sids->clear(); why->clear();
    if (t.size() < 3) { *why = "name a character, a section and at least one record"; return 0; }
    if (t.size() > 2 + kSecFillSids) { *why = "at most " + Num((long)kSecFillSids) + " records"; return 0; }
    *who = t[0]; *section = t[1];
    for (size_t i = 2; i < t.size(); ++i) sids->push_back(t[i]);
    return 1;
}
/* one record's part of the fill: its footprint, the units per filler, how many fillers the section took, and why it stopped
   (refused = the section had no room for one more; merged = a filler went onto an existing stack; nosize = the footprint read unread
   or under 1x1, nothing added; cap; nomake; FAULT) */
/* 1 = the record is not filled: its footprint did not read, or reads under 1x1 (it would take no square) */
inline int SecFillSizeBad(int sized, int w, int h) { return (sized == 0 || w < 1 || h < 1 || w > 64 || h > 64) ? 1 : 0; }
struct SecFillPart { std::string sid; int w; int h; int lim; int placed; std::string stop; SecFillPart() : w(0), h(0), lim(0), placed(0) {} };
inline std::string SecFillLine(const std::string& name, unsigned int uid, const std::string& section, int cw, int ch,
                               const std::vector<SecFillPart>& parts, int freeN, int unread, const std::string& firstFree)
{
    std::string p;
    for (size_t i = 0; i < parts.size(); ++i)
        p += std::string(i == 0 ? "" : "; ") + parts[i].sid + " " + Num((long)parts[i].w) + "x" + Num((long)parts[i].h) + " units=" + Num((long)parts[i].lim)
           + " placed=" + Num((long)parts[i].placed) + " stop=" + parts[i].stop;
    const int full = (freeN == 0 && unread == 0) ? 1 : 0;
    return "[STORE] itemtest fill (TEST-ONLY) '" + name + "' uid=" + CaptUidText(uid) + " section=" + section + " grid=" + Num((long)cw) + "x" + Num((long)ch)
         + " records=[" + p + "] free=" + Num((long)freeN) + (unread != 0 ? " unread=" + Num((long)unread) : std::string())
         + (firstFree.empty() ? std::string() : " firstFree=" + firstFree) + " full=" + Num((long)full);
}

}   /* namespace leverpick */

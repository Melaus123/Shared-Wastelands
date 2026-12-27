/* src/common/powerwire.h - P47. A base's POWER (switches, generators, batteries) belongs to ONE game per piece: the production
 * machines' writer (items.cpp ProdWriterDecide - the owner's game while it is online and holds the area, else the area holder).
 * Every game runs its towns' grids itself (0x92C980 -> 0x92BE90: each frame ONE town of the grid-update set TownList+0x180B8 runs
 * its grid step through vt+0x2B8, the set's members taking turns - not every loaded town every frame) and recomputes the power a piece receives from the
 * switches, the battery levels and the fuel state, so the received power is NOT carried - only what the grid reads:
 *
 *   kind u8 (16 POWER_STATE, writer -> every game) | u8 len + P7n key | u8 flags (bit 0 power on +0x3B5, bit 1 gets battery +0x3B4)
 *   | f32 battery level (+0x3C4) | u8 n | n x f32 input stock (ProductionBuilding input records +0x488, stride 0x20, stock +0)
 *     = the writer's piece as its grid reads it: the switch (set through setPowerOn 0x2973B0, vt+0x318, which also joins / leaves
 *     the town's grid), the battery level the battery charge 0x299460 raises, and the fuel stock the input step 0x29A330 lowers
 *     as it takes fuel items out of the generator's inventory (the items themselves move as ordinary box moves). n = 0 for a
 *     piece with no input records.
 *   kind u8 (17 POWER_ASK, a game that does not write the piece -> its writer) | u8 len + P7n key | u8 what | f32 value
 *     what 1 = the switch (value 0 or 1): a player on another game switched the piece; once the ask is sent that game puts its
 *     own switch back and the writer switches its piece once - its POWER_STATE then carries the result to every game. With no
 *     road to the writer the ask is not sent and the switch stays as the player set it until the writer's next POWER_STATE.
 *
 * Kinds 1-15 are taken (buildwire.h 1-5, 8, 9, 12; farmwire.h 6, 7, 10, 11, 13-15); session.cpp OnBuild peeks IsPowerKind before
 * the farm peek and DecodeBuild (test t_p47_kind_tables_apart walks every kind byte through all three).
 *
 * Pure: no engine memory, no Windows; the offline suite hits the same bytes and the same decisions. C++03 (VS2010 v100).
 */
#pragma once

#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "piecerec.h"   /* T-1587 (F2593): the band rule a bench's work drift is held to (PieceLiveBandLeftOf) and the box's work (coopbrec::BoxCraftWork) */

namespace powerwire {

const unsigned char kPowerState = 16;        /* pieces no player owns: a player's power piece rides its piece record (piecerec.h format 2) */
const unsigned char kPowerAsk = 17;
const unsigned char kAskSwitch = 1;          /* POWER_ASK's what: a power piece's switch */
const unsigned char kAskPause = 2;           /* T-1429 s3 (game-to-game 239): a building's construction pause, asked of its piece record's writer
                                                (value 0 / 1) by a game that is not the writer - an older game refuses what 2 as a bad value */
const unsigned char kAskPauseDone = 3;       /* T-1429 s3 fold 2: the writer's answer to every pause ask - done, value = the pause it now holds */
const unsigned char kAskPauseRefused = 4;    /* T-1429 s3 fold 2: the writer's answer - refused, value = the pause it holds (the asker lays it) */
/* T-1192 (game-to-game protocol 193): A RECIPE ASKED OF A CRAFTING BENCH'S WRITER. The crafting window's add (0x2B9730 -> CraftQueueAdd
   0x2B5C60) on a game that does not write the bench adds nothing there: it is asked of the writer's game (CRAFT_ASK, to that slot alone),
   which adds it through its own CraftQueueAdd - the list then reaches every game on the bench's piece record (piecerec.h craft part). The
   writer answers the asker alone (CRAFT_ANSWER): accepted, or refused with a reason. An ask with no answer after kCraftAskLapseMs has
   lapsed. The same road carries the window's other two changes to the list (review fold): an entry removed (kCraftOpRemove - the
   window's entry click / drop, removeCraft 0x2B69E0 - named by its place AND its product and row ids, refused when the writer's entry
   there is another) and the repeat flag (kCraftOpRepeat - the window's repeat button 0x2B4FC0 - the value wanted, not a toggle).
   CRAFT_ASK: kind | key | u32 seq | u8 op 0..kCraftOpMax | u8 n + the product's record id | u8 n + the row record's id | u8 mode | u32 index
   (CraftAskShapeOk: add - product 1..kCraftSidMax, row 0..kCraftSidMax, mode 0..2, index 0; remove - product and row as add, mode 0,
   index 0..kCraftIndexMax; repeat - no ids, mode = the repeat wanted 0 / 1, index 0). CRAFT_ANSWER: kind | key | u32 seq | u8 verdict
   0..kCraftVerdictMax. */
const unsigned char kCraftAsk = 19;
const unsigned char kCraftAnswer = 20;
const unsigned int  kCraftSidMax = 64;
const unsigned char kCraftModeMax = 2;
const unsigned char kCraftOpAdd = 0, kCraftOpRemove = 1, kCraftOpRepeat = 2, kCraftOpMax = 2;
const unsigned int  kCraftIndexMax = 65535;   /* a removed entry's place (piecerec.h kPrCraftTotalMax) */
/* review fold: kCraftRefusedListChanged - the writer's entry at the removed place is not the one named (its list moved first);
   kCraftRefusedNotRecipe - the product (with its row record) is not in the bench's own recipe list there, as its window lists it */
const unsigned char kCraftAccepted = 0, kCraftRefusedNotWriter = 1, kCraftRefusedNoBench = 2, kCraftRefusedNoRecord = 3,
                    kCraftRefusedNotAllowed = 4, kCraftRefusedFault = 5, kCraftRefusedListChanged = 6, kCraftRefusedNotRecipe = 7,
                    kCraftVerdictMax = 7;
const unsigned int  kCraftAskLapseMs = 10000; /* an ask unanswered this long has lapsed (the writer answers within one drain) */
const unsigned int  kCraftAskCap = 32;        /* asks waiting for an answer here; and asks waiting at the writer */
const unsigned char kFlagOn = 1, kFlagGets = 2;
const unsigned int  kPowerMaxKey = 63;
const unsigned int  kPowerMaxStocks = 16;    /* a piece's input records; a bigger message is refused, never truncated */
const float         kPowerValueLimit = 1000000.0f;   /* battery and stock: [0, 1e6] (bldset's own range) */
const unsigned int  kPowerLevelGapMs = 5000;  /* the battery level and the stocks go out at most this often while they change */
const float         kPowerLevelEps = 0.0001f; /* a level or stock change smaller than this is not a change */

const int kPowerDecodeOk = 0, kPowerDecodeTooShort = 1, kPowerDecodeBadKind = 2, kPowerDecodeBadKey = 3, kPowerDecodeBadValue = 4;

struct PowerMsg
{
    unsigned char kind;
    std::string key;
    unsigned char on, gets;     /* POWER_STATE */
    float battery;
    std::vector<float> stock;
    unsigned char what;         /* POWER_ASK */
    float value;
    unsigned int seq;           /* T-1192 CRAFT_ASK / CRAFT_ANSWER: the asker's number for the ask */
    std::string sid, extra;     /* CRAFT_ASK: the product's and the row record's ids */
    unsigned char mode, verdict;   /* CRAFT_ASK's mode (kCraftOpRepeat: the repeat wanted); CRAFT_ANSWER's verdict */
    unsigned char op;           /* CRAFT_ASK: kCraftOp* */
    unsigned int index;         /* CRAFT_ASK kCraftOpRemove: the entry's place in the list */
    PowerMsg() : kind(0), on(0), gets(0), battery(0.0f), what(0), value(0.0f), seq(0), mode(0), verdict(0), op(0), index(0) {}
};

/* MSG_BUILD's kind byte: 1 = a power kind (decoded here), 0 = not */
inline int IsPowerKind(const char* p, size_t size)
{
    if (p == 0 || size < 1) return 0;
    const unsigned char k = (unsigned char)p[0];
    return (k == kPowerState || k == kPowerAsk || k == kCraftAsk || k == kCraftAnswer) ? 1 : 0;
}

inline bool PowerValueOk(float v) { return v == v && v >= 0.0f && v <= kPowerValueLimit; }
/* T-1192 review fold: a CRAFT_ASK's fields in range for its op (the wire comment above) */
inline bool CraftAskShapeOk(unsigned int op, size_t sidLen, size_t extraLen, unsigned int mode, unsigned int index)
{
    if (op == kCraftOpAdd) return sidLen >= 1 && sidLen <= kCraftSidMax && extraLen <= kCraftSidMax && mode <= kCraftModeMax && index == 0;
    if (op == kCraftOpRemove) return sidLen >= 1 && sidLen <= kCraftSidMax && extraLen <= kCraftSidMax && mode == 0 && index <= kCraftIndexMax;
    if (op == kCraftOpRepeat) return sidLen == 0 && extraLen == 0 && mode <= 1 && index == 0;
    return false;
}

inline bool PowerEncodable(const PowerMsg& m)
{
    if (m.key.empty() || m.key.size() > kPowerMaxKey) return false;
    if (m.kind == kPowerState)
    {
        if (!PowerValueOk(m.battery) || m.stock.size() > kPowerMaxStocks) return false;
        for (size_t i = 0; i < m.stock.size(); ++i) if (!PowerValueOk(m.stock[i])) return false;
        return true;
    }
    if (m.kind == kPowerAsk) return m.what >= kAskSwitch && m.what <= kAskPauseRefused && (m.value == 0.0f || m.value == 1.0f);
    if (m.kind == kCraftAsk) return CraftAskShapeOk(m.op, m.sid.size(), m.extra.size(), m.mode, m.index);
    if (m.kind == kCraftAnswer) return m.verdict <= kCraftVerdictMax;
    return false;
}

inline void PowerPutF(std::vector<char>* b, float v) { char t[4]; std::memcpy(t, &v, 4); b->insert(b->end(), t, t + 4); }
inline float PowerGetF(const char* p) { float v; std::memcpy(&v, p, 4); return v; }

inline bool EncodePower(std::vector<char>* b, const PowerMsg& m)
{
    b->clear();
    if (!PowerEncodable(m)) return false;
    b->push_back((char)m.kind);
    b->push_back((char)(unsigned char)m.key.size());
    b->insert(b->end(), m.key.begin(), m.key.end());
    if (m.kind == kPowerAsk) { b->push_back((char)m.what); PowerPutF(b, m.value); return true; }
    if (m.kind == kCraftAsk || m.kind == kCraftAnswer)
    {   /* T-1192 */
        char t[4]; std::memcpy(t, &m.seq, 4); b->insert(b->end(), t, t + 4);
        if (m.kind == kCraftAnswer) { b->push_back((char)m.verdict); return true; }
        b->push_back((char)m.op);
        b->push_back((char)(unsigned char)m.sid.size()); b->insert(b->end(), m.sid.begin(), m.sid.end());
        b->push_back((char)(unsigned char)m.extra.size()); b->insert(b->end(), m.extra.begin(), m.extra.end());
        b->push_back((char)m.mode);
        std::memcpy(t, &m.index, 4); b->insert(b->end(), t, t + 4);
        return true;
    }
    b->push_back((char)(unsigned char)((m.on != 0 ? kFlagOn : 0) | (m.gets != 0 ? kFlagGets : 0)));
    PowerPutF(b, m.battery);
    b->push_back((char)(unsigned char)m.stock.size());
    for (size_t i = 0; i < m.stock.size(); ++i) PowerPutF(b, m.stock[i]);
    return true;
}

/* exactly one message: a byte short, a byte over, an unknown flag bit, a value out of range - each refused whole */
inline int DecodePower(const char* p, size_t size, PowerMsg* out)
{
    if (p == 0 || size < 2) return kPowerDecodeTooShort;
    if (IsPowerKind(p, size) == 0) return kPowerDecodeBadKind;
    PowerMsg m;
    m.kind = (unsigned char)p[0];
    const unsigned int kl = (unsigned char)p[1];
    size_t off = 2;
    if (kl == 0 || kl > kPowerMaxKey) return kPowerDecodeBadKey;
    if (size - off < kl) return kPowerDecodeTooShort;
    m.key.assign(p + off, kl); off += kl;
    if (m.kind == kCraftAsk || m.kind == kCraftAnswer)
    {   /* T-1192: exactly one ask or answer */
        if (size - off < 4) return kPowerDecodeTooShort;
        std::memcpy(&m.seq, p + off, 4); off += 4;
        if (m.kind == kCraftAnswer)
        {
            if (size - off < 1) return kPowerDecodeTooShort;
            if (size - off > 1) return kPowerDecodeBadValue;
            m.verdict = (unsigned char)p[off];
            if (m.verdict > kCraftVerdictMax) return kPowerDecodeBadValue;
            *out = m;
            return kPowerDecodeOk;
        }
        if (size - off < 1) return kPowerDecodeTooShort;
        m.op = (unsigned char)p[off]; ++off;
        if (m.op > kCraftOpMax) return kPowerDecodeBadValue;
        for (int part = 0; part < 2; ++part)
        {
            if (size - off < 1) return kPowerDecodeTooShort;
            const unsigned int n = (unsigned char)p[off]; ++off;
            if (n > kCraftSidMax) return kPowerDecodeBadValue;
            if (size - off < n) return kPowerDecodeTooShort;
            (part == 0 ? m.sid : m.extra).assign(p + off, n); off += n;
        }
        if (size - off < 5) return kPowerDecodeTooShort;
        if (size - off > 5) return kPowerDecodeBadValue;
        m.mode = (unsigned char)p[off]; ++off;
        std::memcpy(&m.index, p + off, 4);
        if (!CraftAskShapeOk(m.op, m.sid.size(), m.extra.size(), m.mode, m.index)) return kPowerDecodeBadValue;
        *out = m;
        return kPowerDecodeOk;
    }
    if (m.kind == kPowerAsk)
    {
        if (size - off < 5) return kPowerDecodeTooShort;
        if (size - off > 5) return kPowerDecodeBadValue;
        m.what = (unsigned char)p[off]; m.value = PowerGetF(p + off + 1);
        if (m.what < kAskSwitch || m.what > kAskPauseRefused || !(m.value == 0.0f || m.value == 1.0f)) return kPowerDecodeBadValue;
        *out = m;
        return kPowerDecodeOk;
    }
    if (size - off < 6) return kPowerDecodeTooShort;
    const unsigned char fl = (unsigned char)p[off];
    if ((fl & ~(kFlagOn | kFlagGets)) != 0) return kPowerDecodeBadValue;
    m.on = (fl & kFlagOn) != 0 ? 1 : 0; m.gets = (fl & kFlagGets) != 0 ? 1 : 0;
    m.battery = PowerGetF(p + off + 1);
    const unsigned int n = (unsigned char)p[off + 5];
    off += 6;
    if (!PowerValueOk(m.battery) || n > kPowerMaxStocks) return kPowerDecodeBadValue;
    if (size - off < (size_t)n * 4) return kPowerDecodeTooShort;
    if (size - off > (size_t)n * 4) return kPowerDecodeBadValue;
    for (unsigned int i = 0; i < n; ++i)
    {
        const float v = PowerGetF(p + off + (size_t)i * 4);
        if (!PowerValueOk(v)) return kPowerDecodeBadValue;
        m.stock.push_back(v);
    }
    *out = m;
    return kPowerDecodeOk;
}

/* T-1192: WHERE THE CRAFTING WINDOW'S ADD GOES on the game it was clicked on. A lone game (single) and the bench's writer add it there
   (kCraftRouteRun); a game another game writes the bench for asks that game (kCraftRouteAsk); with no writer named nothing is added and
   nothing asked (kCraftRouteNone - the click ends there, said in the log). writer: coopfarm::kProdWriterHere / Other / None (1 / 2 / 0). */
const int kCraftRouteRun = 0, kCraftRouteAsk = 1, kCraftRouteNone = 2;
inline int CraftClickRoute(int single, int writer)
{
    if (single != 0 || writer == 1) return kCraftRouteRun;
    return writer == 2 ? kCraftRouteAsk : kCraftRouteNone;
}
/* THE CRAFT STEP'S FINISHED ORDER: the bench's list head before the step (n0 entries, head item h0, its progress p0) and after it (n1, h1,
   p1). 1 = an order finished in the step: the list got shorter, its head is another item, or the same head's progress fell (a repeated
   order started again). An empty list before finishes nothing */
inline int CraftOrderFinished(long long n0, const void* h0, float p0, long long n1, const void* h1, float p1)
{
    if (n0 <= 0) return 0;
    if (n1 < n0 || h1 != h0) return 1;
    return (p1 + 0.0001f < p0) ? 1 : 0;
}
/* the bench's look notes its craft section (build.cpp PwLook -> TbLiveNoteCraft): at once at a mark (a player's change, a served ask, a
   finished order), on its first look, else at most once per kCraftNoteGapMs - the list read and the record compare are not made at every
   update pass */
const unsigned int kCraftNoteGapMs = 250;
inline int CraftNoteDue(int marked, int noted, unsigned int sinceNoteMs) { return (marked != 0 || noted == 0 || sinceNoteMs >= kCraftNoteGapMs) ? 1 : 0; }
/* T-1587: THE CRAFT FINISH COUNT (build.cpp PccFinNote / PccListStep / PccCountStep). Each finished order raises one count per bench; the
   box write that carries the made item carries it (boxrec.h kBlFlagCraft), the bench's list record carries the count of its list
   (piecerec.h kPrCraftCount), and the box always goes first.
   The box record of a crafting bench is not written while (stepping) the bench's craft step runs with an order at its head - the engine
   puts the made item in the box inside that step - or (finWaiting) a finished order's count is not recorded for the box yet */
inline int CraftBoxHolds(int stepping, int finWaiting) { return (stepping != 0 || finWaiting != 0) ? 1 : 0; }
/* the bench's list is not noted for its record while its step runs, a finish is not taken, or the box's STORED record does not hold the
   finish's count yet (pend: that count, 0 none) */
inline int CraftListHolds(int stepping, int finWaiting, unsigned int boxStored, unsigned int pend)
{
    return (stepping != 0 || finWaiting != 0 || (pend != 0u && boxStored < pend)) ? 1 : 0;
}
/* a craft step with an order at its head runs only where its finish can be counted: a slot is claimed (claimed), no finish waits for
   the bench's look (finWaiting), no earlier finish's count waits for the stored box and the stored list (pending), and this game's
   runner has compared the bench's stored box and stored list since it took the bench and since each stored lay (cleared:
   CraftLaidClear). Else the step waits - the order is not shortened and nothing is made. 1 = run */
inline int CraftStepGo(int claimed, int finWaiting, int pending, int cleared)
{
    return (claimed != 0 && finWaiting == 0 && pending == 0 && cleared != 0) ? 1 : 0;
}
/* the runner's check before a bench's steps run (a new runner after a crash, a quit or a hand-off, and after each stored lay): the
   bench's stored box (boxLaid) and its stored list (listLaid) are both laid on this game - a record that does not exist counts 0 once
   its area's records are laid - and the box's count is no higher than the list's (a higher box count is settled first by the count
   compare, CraftCountStep). 1 = the steps may run */
inline int CraftLaidClear(int boxLaid, int listLaid, unsigned int boxCount, unsigned int listCount)
{
    return (boxLaid != 0 && listLaid != 0 && boxCount <= listCount) ? 1 : 0;
}
/* a main-thread read of a bench's box or list is kept only when no craft step began on the bench while it read: the bench's step
   number (raised as each step starts, CraftStepSeqs) is the same after the read as at its check. 1 = keep the read */
inline int CraftReadKept(unsigned long long seqAtCheck, unsigned long long seqAfterRead) { return (seqAtCheck == seqAfterRead) ? 1 : 0; }
/* T-1587 (T3554): THE BENCH'S BOX IS MARKED FOR ITS WRITE AT EACH CHANGE OF ITS WORK A CRASH MUST NOT LOSE. The work (order progress, bar,
   input amounts) rides only inside the box's write, and a craft step marks only the bench's piece record - so the box is marked on the
   change itself, never on a timer: the order list changed (an order added, removed or finished) or, the same order at the head, its
   progress crossed a tenth (0.1, 0.2, ...) in this step. A runner's crash then loses at most the progress since the last tenth stored.
   p0 / p1: the head order's progress before / after the step (the bar: T3554 B '[POWER] craft work emptied ... bar 0.176 head 0.176') */
inline int CraftTenthCrossed(float p0, float p1)
{
    if (!(p0 - p0 == 0.0f) || !(p1 - p1 == 0.0f) || !(p1 > p0)) return 0;   /* not a finite number, or no progress */
    const float a = (p0 < 0.0f) ? 0.0f : (p0 > 1.0f ? 1.0f : p0);
    const float b = (p1 < 0.0f) ? 0.0f : (p1 > 1.0f ? 1.0f : p1);
    return ((int)(b * 10.0f) > (int)(a * 10.0f)) ? 1 : 0;
}
inline int CraftBoxMarkDue(int listChanged, int sameOrder, float p0, float p1)
{
    return (listChanged != 0 || (sameOrder != 0 && CraftTenthCrossed(p0, p1) != 0)) ? 1 : 0;
}
/* T-1587 (F2593): THE BENCH'S BOX IS MARKED WHEN ITS WORK DRIFTS A BAND FROM THE WORK LAST SAVED. An input's partly-used amount falls with
   each craft step and the bar rises, yet neither is an item or order-list change, and the tenth rule above sees only the head order's
   progress in one step - so a box saved at a full input kept it full while the bench drained it (T3577: the take-over laid fuel 1.000 /
   bar 0 over A's 0.985 / 0.036). Each input amount, the bar and the head order's progress (full 1) are held to the band of
   kPieceLiveCraftBands they were saved in, by the band rule with its half-band margin (piecerec::PieceLiveBandLeftOf: reaching empty or
   full marks at once, a value hovering on an edge never) - the stored work stays within one and a half twentieths of the bench's. The
   input count or the parts carried changing (an input record added, the bar or a head order appearing) marks; nothing saved with work
   now marks; work not read now, or a value that is no number or below 0, never marks. The tenth rule is kept. 1 = mark */
inline int CraftWorkValueOk(float v) { return (v - v == 0.0f && v >= 0.0f) ? 1 : 0; }
inline int CraftWorkDriftDue(const coopbrec::BoxCraftWork& saved, const coopbrec::BoxCraftWork& now)
{
    if (now.have == 0 || !coopbrec::BoxCraftWorkValid(now)) return 0;
    if (((now.flags & coopbrec::kBwBar) != 0u && CraftWorkValueOk(now.bar) == 0) || ((now.flags & coopbrec::kBwHead) != 0u && CraftWorkValueOk(now.head) == 0)) return 0;
    for (unsigned int i = 0; i < now.n; ++i) if (CraftWorkValueOk(now.amt[i]) == 0) return 0;
    if (saved.have == 0 || !coopbrec::BoxCraftWorkValid(saved)) return 1;   /* nothing (or nothing readable) saved: the work now is saved */
    if (saved.flags != now.flags || saved.n != now.n) return 1;
    const int bands = piecerec::kPieceLiveCraftBands;
    if ((now.flags & coopbrec::kBwBar) != 0u && piecerec::PieceLiveBandLeftOf(saved.bar, now.bar, 1.0f, bands) != 0) return 1;
    if ((now.flags & coopbrec::kBwHead) != 0u && piecerec::PieceLiveBandLeftOf(saved.head, now.head, 1.0f, bands) != 0) return 1;
    for (unsigned int i = 0; i < now.n; ++i) if (piecerec::PieceLiveBandLeftOf(saved.amt[i], now.amt[i], 1.0f, bands) != 0) return 1;
    return 0;
}
/* review fold 2: WHICH SAVED WORK the drift is measured from. This game's own last work (written, copied or marked) stands only while no
   stored record newer than the one kept when it was set has come - the box's mark rule (BoxRecW::markKeptGen: a record above the
   generation kept at the mark is newer). A newer stored record (another game's write after a take-over, or this game's own write
   answered) is the saved work then. ownKeptGen / keptGenNow: the stored generation kept when the own work was set / now (0 none).
   1 = measure from this game's own work */
inline int CraftDriftOwnCurrent(int ownHave, unsigned int ownKeptGen, unsigned int keptGenNow)
{
    return (ownHave != 0 && keptGenNow <= ownKeptGen) ? 1 : 0;
}
/* review fold 1: the runner's drift read is taken only while no craft step holds the bench's box (BdCraftFinishAny / BdCraftFinishHolds:
   a step running or a finish not counted - the test the box's copy and write make) and no step began across the read (the step number
   at the check and after the read the same). 1 = the read is kept */
inline int CraftDriftLookGo(int holds, unsigned long long seqAtCheck, unsigned long long seqAfterRead)
{
    return (holds == 0 && CraftReadKept(seqAtCheck, seqAfterRead) != 0) ? 1 : 0;
}
/* EACH BENCH'S STEP NUMBER, kept per bench (its id: the bench object) for as long as the bench runs here - never with the bench's
   finish slot, which is let go when idle and claimed by another bench: a step that begins and ends between a read's check and its end,
   finish or not (a step takes ingredients and moves amounts even when it makes nothing), changes the number. Numbers come from one
   counter and are never given twice, a forgotten bench's included (Of 0 = no step since it was forgotten) */
struct CraftStepSeqs
{
    std::map<unsigned long long, unsigned long long> seq;
    std::map<unsigned long long, std::string> box;   /* each bench's box key, kept when the bench is cleared: a box is matched on it, the
                                                        bench's object is never read to find it (it may be gone) */
    unsigned long long last;
    CraftStepSeqs() : last(0ULL) {}
    unsigned long long Begin(unsigned long long bench) { ++last; seq[bench] = last; return last; }
    unsigned long long Of(unsigned long long bench) const
    {
        std::map<unsigned long long, unsigned long long>::const_iterator it = seq.find(bench);
        return (it != seq.end()) ? it->second : 0ULL;
    }
    void BoxSet(unsigned long long bench, const std::string& key) { box[bench] = key; }
    /* 1 = the bench's kept box key is key */
    int BoxIs(unsigned long long bench, const std::string& key) const
    {
        std::map<unsigned long long, std::string>::const_iterator it = box.find(bench);
        return (!key.empty() && it != box.end() && it->second == key) ? 1 : 0;
    }
    /* the step numbers of bench self and of every bench whose kept box key is key, summed (0 = no step on any) */
    unsigned long long SumFor(const std::string& key, unsigned long long self) const
    {
        unsigned long long sum = 0ULL;
        for (std::map<unsigned long long, unsigned long long>::const_iterator it = seq.begin(); it != seq.end(); ++it)
            if ((self != 0ULL && it->first == self) || BoxIs(it->first, key) != 0) sum += it->second;
        return sum;
    }
    void Forget(unsigned long long bench) { seq.erase(bench); box.erase(bench); }
    void Clear() { seq.clear(); box.clear(); }
};
/* a finish's count is settled once the stored box and the stored list both hold it */
inline int CraftPendDone(unsigned int boxStored, unsigned int listStored, unsigned int pend)
{
    return (pend != 0u && boxStored >= pend && listStored >= pend) ? 1 : 0;
}
/* the next finish's count: above the stored box's and the list's */
inline unsigned int CraftCountNext(unsigned int boxCount, unsigned int listCount)
{
    const unsigned int m = (boxCount > listCount) ? boxCount : listCount;
    return (m < 0xFFFFFFFFu) ? m + 1u : m;
}
/* THE RUNNER'S COMPARE (listKnown: the list's count is known from its record or this game's own finishes). kCcRemove: the stored box's
   count is above the list's and the list's head order makes the box's last finished product - that order finished and its item is in the
   box: it leaves the head. kCcAdopt: above, but the head is not that product (the list changed) or the list is empty: nothing is removed,
   the list takes the box's count. kCcWait: above, but the box names no product - nothing is removed or taken and the bench's steps keep
   waiting (an adopt would run the finished order again). kCcNone: nothing */
const int kCcNone = 0, kCcRemove = 1, kCcAdopt = 2, kCcWait = 3;
inline int CraftCountStep(int listKnown, unsigned int boxCount, unsigned int listCount, int headHave, unsigned int headProd, unsigned int boxProd)
{
    if (listKnown == 0 || boxCount <= listCount) return kCcNone;
    if (boxProd == 0u) return kCcWait;
    return (headHave != 0 && headProd == boxProd) ? kCcRemove : kCcAdopt;
}
/* the list's count is known to the compare: once the bench's stored list is laid here (listLaid) a list with no stored craft record
   counts 0, as does a list record with no count; before that, only from a record or this game's own finishes */
inline int CraftListKnown(int listLaid, int countKnown, int storedHave) { return (listLaid != 0 || countKnown != 0 || storedHave != 0) ? 1 : 0; }
/* AFTER A COMPARE THAT CHANGED THE LIST (kCcRemove or kCcAdopt: the list now holds the box's count): that count is pending, as a finish's
   is - the bench is not cleared and its steps wait until the stored list holds it (CraftPendDone), so a crash before the changed list is
   stored cannot leave a later finish's count in the box over a stored list that still holds the removed order. The count pending, 0 none */
inline unsigned int CraftComparePend(int step, unsigned int boxCount) { return (step == kCcRemove || step == kCcAdopt) ? boxCount : 0u; }
/* THE LIST'S RECORD ROAD (listRoad 1: a town bench's building record, or a player's bench whose piece record carries its live values).
   A laid area counts a missing list record as 0 only on a bench whose list has such a road, and a compare's count is pending only there
   (and only with a world-server link): a bench with no list record road has no stored list to settle a pending count, and a 0 count would
   let every new runner remove the head order again */
inline int CraftListKnownOnRoad(int listRoad, int listLaid, int countKnown, int storedHave) { return CraftListKnown(listRoad != 0 ? listLaid : 0, countKnown, storedHave); }
inline unsigned int CraftComparePendOnRoad(int linked, int listRoad, int step, unsigned int boxCount) { return (linked != 0 && listRoad != 0) ? CraftComparePend(step, boxCount) : 0u; }
/* a town bench whose list with a new count is not stored yet notes it again even when the compare finds no change - once no write of its
   record waits for the world server's answer (a refused or dropped write leaves none waiting). 1 = note now */
inline int CraftListRenote(int unstored, int writePending) { return (unstored != 0 && writePending == 0) ? 1 : 0; }
/* T-1192: the writer's verdict on a CRAFT_ASK: it writes the bench, the bench is here and is a crafting bench, the product's record (and a
   row record named) exists here, and the asker is the bench owner's game or a teammate's (POWER_ASK's rule) */
inline unsigned char CraftAskVerdict(int writerHere, int benchHere, int recordsHere, int askerOk)
{
    if (writerHere == 0) return kCraftRefusedNotWriter;
    if (benchHere == 0) return kCraftRefusedNoBench;
    if (askerOk == 0) return kCraftRefusedNotAllowed;
    if (recordsHere == 0) return kCraftRefusedNoRecord;
    return kCraftAccepted;
}
/* T-1192: an answer ends the asker's ask only when it names a waiting ask's number and comes from the slot it was asked of */
inline int CraftAnswerMatches(int waiting, unsigned int askSeq, int askSlot, unsigned int seq, int fromSlot)
{
    return (waiting != 0 && askSeq == seq && askSlot >= 0 && askSlot == fromSlot) ? 1 : 0;
}
inline int CraftAskLapsed(unsigned int ageMs) { return ageMs >= kCraftAskLapseMs ? 1 : 0; }
/* T-1192 review fold: WHAT THE WRITER'S SERVE OF AN ACCEPTED ASK ENDED IN (items.cpp CraftAskServe) as the answer's verdict */
const int kCraftServeNoBench = 0, kCraftServeDone = 1, kCraftServeNoRecord = 2, kCraftServeNotRecipe = 3, kCraftServeListChanged = 4,
          kCraftServeFault = -1;
inline unsigned char CraftServeVerdict(int served)
{
    switch (served)
    {
    case kCraftServeDone:        return kCraftAccepted;
    case kCraftServeNoBench:     return kCraftRefusedNoBench;
    case kCraftServeNoRecord:    return kCraftRefusedNoRecord;
    case kCraftServeNotRecipe:   return kCraftRefusedNotRecipe;
    case kCraftServeListChanged: return kCraftRefusedListChanged;
    default:                     return kCraftRefusedFault;
    }
}
/* T-1192 review fold: 1 = an ask like this one already waits for its answer here (the same bench key and op; for an add the same
   product, for a removal the same product at the same place; any repeat ask), so a repeated click is not sent again until that ask
   ends (accepted / refused / lapsed) */
inline int CraftAskDuplicate(const std::string& waitKey, unsigned int waitOp, const std::string& waitSid, unsigned int waitIndex,
                             const std::string& key, unsigned int op, const std::string& sid, unsigned int index)
{
    if (waitKey != key || waitOp != op) return 0;
    if (op == kCraftOpRepeat) return 1;
    if (waitSid != sid) return 0;
    return (op != kCraftOpRemove || waitIndex == index) ? 1 : 0;
}
/* T-1192 review fold (finding 4): the writer adds a product only when the bench's own recipe list - the pairs (product, row record) its
   window lists, read through the engine's own 0x2BBCE0 - holds that exact pair. read = 1 when the list was read; hits = pairs matched */
inline int CraftRecipeAllowed(int read, int hits) { return (read != 0 && hits > 0) ? 1 : 0; }
/* T-1192 crash T1884: A COPY'S CURRENT-ORDER SLOT (bench +0x448, its first float the progress) against its list (count +0x4B8). The
   engine's window update (vt+0x598, 1.0.68 0x2B6110) reads the list's entry 0 unchecked when the slot is set with progress < 1.0, so a slot
   left so over an empty list reads nothing (the crash). The engine never leaves it: a finished order sets the slot's progress 1.0 (0x2BCA80)
   and its next update frees the slot. Leave: as it is. Close: write progress 1.0 (the engine's finished state; vt+0x598 takes its no-order
   path). Set: hand entry 0 to setProductionItem (a different record, no slot, or a closed slot over a list filled again) */
const int kCraftSlotLeave = 0, kCraftSlotClose = 1, kCraftSlotSet = 2;
inline int CraftSlotPlan(int slotSet, float slotProg, long long listCount, int sameRecord)
{
    if (listCount <= 0) return (slotSet != 0 && slotProg < 1.0f) ? kCraftSlotClose : kCraftSlotLeave;
    return (slotSet != 0 && sameRecord != 0 && slotProg < 1.0f) ? kCraftSlotLeave : kCraftSlotSet;
}
/* T-1587 review fold: A BAR WRITTEN ONTO A CRAFTING BENCH by any road but the stored box's own lay (build.cpp PccWorkLay) - the take-over
   (PwBarTakeNow), the kept lay (BdKeptExtras), a record's apply (PwLiveApply). The bar IS the slot's progress (above), so it is written
   only over a list the read found holding an order (listRead 1, listCount > 0) - an open slot over an empty list is the T1884 crash
   shape - and only as a finite number (a NaN slot is never closed: CraftSlotPlan's NaN < 1.0 is false). boxOnly 1 (the world-server
   link is up: the stored box's work is the bench's one source, PwLiveApply's craftBoxWins) refuses it whatever the list. Any piece that
   is no crafting bench: 1 (its bar is its own) */
inline int CraftBarFinite(float v)
{
    unsigned int u = 0u;
    std::memcpy(&u, &v, sizeof u);
    return ((u & 0x7F800000u) != 0x7F800000u) ? 1 : 0;   /* the bits: never folded away as v == v can be */
}
inline int CraftBarWriteOk(int craftBench, int boxOnly, int listRead, long long listCount, float bar)
{
    if (craftBench == 0) return 1;
    if (boxOnly != 0 || listRead == 0 || listCount <= 0) return 0;
    return CraftBarFinite(bar);
}
inline const char* CraftVerdictWhy(unsigned char v)
{
    switch (v)
    {
    case kCraftAccepted:          return "accepted";
    case kCraftRefusedNotWriter:  return "refused: that game does not write the bench";
    case kCraftRefusedNoBench:    return "refused: no crafting bench at that key there";
    case kCraftRefusedNoRecord:   return "refused: the product's or row's record is not there";
    case kCraftRefusedNotAllowed: return "refused: the asker is not the bench owner's game or a teammate's";
    case kCraftRefusedFault:      return "refused: the change faulted there";
    case kCraftRefusedListChanged: return "refused: the writer's entry at that place is another (its list changed first)";
    case kCraftRefusedNotRecipe:  return "refused: the product is not in that bench's recipe list there";
    default:                      return "?";
    }
}

/* the writer's send rule for one piece: the first look, a switch or gets-battery change, or countDiffers (a change in the number
   of input records, a stock that rose - PowerStockRose - or a stock that reached 0 - PowerStockEmptied) goes now; the battery level and a stock that fell wait until
   kPowerLevelGapMs after the last send. 1 = send now */
inline int PowerSendDue(int everSent, int switchDiffers, int countDiffers, int levelDiffers, unsigned int msSinceSent)
{
    if (everSent == 0 || switchDiffers != 0 || countDiffers != 0) return 1;
    return (levelDiffers != 0 && msSinceSent >= kPowerLevelGapMs) ? 1 : 0;
}
inline int PowerLevelDiffers(float a, float b) { const float d = a - b; return (d > kPowerLevelEps || d < -kPowerLevelEps) ? 1 : 0; }
/* a stock that rose: the input step 0x29A330 lowers a stock every frame and raises it when it takes a fuel item out of the
   generator's inventory. Sent at once, so a game that becomes the writer starts from the stock that already holds that item and
   does not take a second one. A stock that fell waits for the gap: a new writer that starts from a higher stock burns a little
   longer and takes no item. */
inline int PowerStockRose(float now, float sent) { return (now - sent > kPowerLevelEps) ? 1 : 0; }
/* a stock that reached 0 from a sent stock above 0: the engine stops a generator's fuel step once its stock is 0, so this is the
   last change that step makes - sent at once, as a count change, not held for the level gap */
inline int PowerStockEmptied(float now, float sent) { return (now <= kPowerLevelEps && sent > kPowerLevelEps) ? 1 : 0; }

/* THE LOOKS (build.cpp PwPaceRun): every row is looked at once per round, a part of them each frame, in the order of their addresses.
   PowerPaceDue: how many of `count` are looked at now, `step` ms after the last call, in a round of `roundMs`. The time that went by is
   added to what is owed (*owed, looks x roundMs), and one part in `spread` of the looks owed is made: frames of one length make the same
   number each and keep the round, and a long frame's share is spread over the frames after it instead of being made in one. Never owed
   more than every row once, so one frame makes at most count / spread (rounded up); frames so long that this is less than their share
   stretch the round to spread x kPowerStepMaxMs at most, which with a start from nothing owed stays under kPowerRowStaleMs.
   PowerPaceNext: the one after `after` in an ordered table, from the start again past the last - a row added or dropped in between
   moves nothing. */
const unsigned int kPowerRoundMs = 1000;    /* a row's look */
const unsigned int kPowerMarkGapMs = 250;   /* a crafting bench's look; also the least time between two reads of a battery's town grid flag */
const unsigned int kPowerStepMaxMs = 250;   /* the looks' clock moves on by at most this in one frame: a long frame or a pause ages no row */
const unsigned int kPowerRowSpread = 8;     /* one frame makes at most an eighth of the rows' looks */
const unsigned int kPowerBenchSpread = 2;   /* and at most half of the crafting benches': few of them, with a short round */
inline int PowerPaceDue(int count, unsigned int step, unsigned int roundMs, unsigned int spread, unsigned long long* owed)
{
    if (count <= 0 || roundMs == 0 || spread == 0) { *owed = 0; return 0; }
    const unsigned long long all = (unsigned long long)count * roundMs;
    *owed += (unsigned long long)count * step;
    if (*owed > all) *owed = all;
    const unsigned long long whole = *owed / roundMs;
    const unsigned long long n = (whole + spread - 1) / spread;
    *owed -= n * roundMs;
    return (int)n;
}
template <class M, class K> typename M::iterator PowerPaceNext(M& m, const K& after)
{
    typename M::iterator it = m.upper_bound(after);
    return (it != m.end()) ? it : m.begin();
}
/* what the main thread published about a piece (build.cpp PwPub) and how long it stands, in ms of the looks' clock:
   kPowerPubRow - it has a row and is looked at by the round; kPowerPubQuiet - it needs none (PowerRowQuiet); kPowerPubMissing - its key
   found no piece here; kPowerPubAsk - ask again now. A piece whose answer stands is not queued for a look by its engine steps. */
const int kPowerPubAsk = 0, kPowerPubRow = 1, kPowerPubQuiet = 2, kPowerPubMissing = 3;
const unsigned int kPowerRowStaleMs = 3000;    /* three rounds */
const unsigned int kPowerQuietMs = 30000;
const unsigned int kPowerMissingMs = 5000;
inline int PowerPubStands(int kind, unsigned int age)
{
    if (kind == kPowerPubRow) return (age <= kPowerRowStaleMs) ? 1 : 0;
    if (kind == kPowerPubQuiet) return (age <= kPowerQuietMs) ? 1 : 0;
    if (kind == kPowerPubMissing) return (age <= kPowerMissingMs) ? 1 : 0;
    return 0;
}
/* 1 = a piece needs no row: off the power network for certain (onNet: 1 on, 0 off, below 0 not read), no production, and for certain
   nobody's (ownerNone; a shared, unknown or unread owner keeps its row). No game sends or writes anything for such a piece. */
inline int PowerRowQuiet(int onNet, int prod, int ownerNone) { return (onNet == 0 && prod == 0 && ownerNone != 0) ? 1 : 0; }
/* one number for the piece at an address and what a player sets on it: the object's own handle (index and serial), the switch, whether it is
   on the power network and its "use battery" setting. Another number than the published one = a setting moved, or another object stands at
   the address: looked at now. Never 0. */
inline unsigned long long PowerPieceMark(unsigned int index, unsigned int serial, int on, int onNet, int gets)
{
    const unsigned long long h = (((unsigned long long)index << 32) | serial) * 0x9E3779B97F4A7C15ull;
    return (h & ~15ull) | (on != 0 ? 1ull : 0ull) | (onNet != 0 ? 2ull : 0ull) | 4ull | (gets != 0 ? 8ull : 0ull);
}
/* one number for the values that move by themselves: the battery level, the input stocks, the production bar and the work state. The low 16
   bits say which stocks are empty (kPowerMaxStocks of them); never 0 (0 = not read, nothing to compare). */
inline unsigned long long PowerValuesMix(unsigned long long h, const void* four)
{
    unsigned int w = 0;
    std::memcpy(&w, four, sizeof w);
    h = (h ^ w) * 0x9E3779B97F4A7C15ull;
    return h ^ (h >> 29);
}
inline unsigned long long PowerValuesMark(float battery, const float* stock, int n, int hasBar, float bar, int state)
{
    unsigned long long h = PowerValuesMix(1ull, &battery), empty = 0;
    if (n > (int)kPowerMaxStocks) n = (int)kPowerMaxStocks;
    for (int i = 0; i < n; ++i)
    {
        h = PowerValuesMix(h, &stock[i]);
        if (stock[i] <= kPowerLevelEps) empty |= 1ull << i;
    }
    if (hasBar != 0) { h = PowerValuesMix(h, &bar); h = PowerValuesMix(h, &state); }
    return (h & ~0x1FFFFull) | 0x10000ull | empty;
}
/* an engine step finds the values at `now`, the main thread's last look published `pub`, `age` ms ago: 2 = a stock ran out since (looked at
   now), 1 = a value moved and the last look is kPowerMarkGapMs old (looked at now), 0 = nothing to do. A piece whose values move is so looked
   at every kPowerMarkGapMs, one at rest once per kPowerRoundMs. */
inline int PowerValuesDue(unsigned long long pub, unsigned long long now, unsigned int age)
{
    if (pub == 0 || now == 0 || pub == now) return 0;
    if ((now & ~pub & 0xFFFFull) != 0) return 2;
    return (age >= kPowerMarkGapMs) ? 1 : 0;
}
/* a POWER_STATE lands on a piece whose switch a player here has moved since the writer's last one (held, live and writerOn: PowerAskDue's
   inputs) before a look saw it: the player's switch stays (and is asked of the writer), else the message's is written */
inline int PowerSwitchToWrite(int held, int liveOn, int writerOn, int msgOn)
{
    return (held != 0 && (liveOn != 0) != (writerOn != 0)) ? (liveOn != 0 ? 1 : 0) : (msgOn != 0 ? 1 : 0);
}
/* what one due off-main mark becomes in build.cpp PwMark. blocked = EngineWritesBlocked() (a pause, a load,
   a teardown: the K2 drain is skipped then, so nothing is queued - the piece comes again at a later step);
   hasKey = the piece's position key read; room = the queue has a free record. Each outcome has its own counter, so a full queue
   (kPowerMarkFull) is a real overflow, never a skipped drain */
const int kPowerMarkQueued = 0, kPowerMarkBlocked = 1, kPowerMarkNoKey = 2, kPowerMarkFull = 3;
inline int PowerMarkOutcome(int blocked, int hasKey, int room)
{
    if (blocked != 0) return kPowerMarkBlocked;
    if (hasKey == 0) return kPowerMarkNoKey;
    return room != 0 ? kPowerMarkQueued : kPowerMarkFull;
}

/* which budget a [POWER] line spends (build.cpp PwSay; kPowerSayCap lines each per process, the REPORT not counted).
   changed = the line tells of a change or an exchange (the switch or gets-battery changed, a stock reached 0, an ask sent or done,
   a POWER_STATE refused or dropped) -> kPowerSayEvent, its own budget, so the first looks never use it up. first = the first send
   or first apply of a piece with nothing changed -> kPowerSayFirst, and only for a piece a player owns (owned: this game's player
   or another player); a world piece's first look prints nothing (it is counted, as before). */
const int kPowerSayNone = 0, kPowerSayFirst = 1, kPowerSayEvent = 2;
const int kPowerSayCap = 64;
inline int PowerSayKind(int first, int changed, int owned)
{
    if (changed != 0) return kPowerSayEvent;
    return (first != 0 && owned != 0) ? kPowerSayFirst : kPowerSayNone;
}

/* T-1455 diagnostics (build.cpp PwDiag*, log only - nothing decides on them). Each power piece's writer verdict is followed by its
   key across row resets. kPowerDiag* = the line budgets per launch: a line kind prints its first `cap` lines, then every `every`th
   (PowerDiagSay; n = the 1-based number of the line due, counted whether printed or not). */
const long long kPowerDiagVerdictCap = 40, kPowerDiagFirstCap = 16, kPowerDiagFrozenCap = 40, kPowerDiagEvery = 100;
inline int PowerDiagSay(long long n, long long cap, long long every)
{
    if (n <= 0) return 0;
    if (n <= cap) return 1;
    return (every > 0 && (n - cap) % every == 0) ? 1 : 0;
}
/* a freeze (the verdict "another game": this game neither burns nor charges the piece) starts anew when the verdict turns to it
   (had = the piece was followed before, oldWriter its last verdict) or when the piece comes back after unseenMs > forgetMs (an
   unload: the time away was no freeze). 1 = the freeze clock starts now */
inline int PowerFreezeStarts(int had, int oldWriter, int newWriter, unsigned int unseenMs, unsigned int forgetMs)
{
    if (newWriter != 2) return 0;
    return (had == 0 || oldWriter != 2 || unseenMs > forgetMs) ? 1 : 0;
}
/* THE FROZEN-TOO-LONG RULE: a piece frozen (writer 2) for over kPowerFrozenQuietMs while no value from its writer (a POWER_STATE
   applied, or its piece record's LIVE values applied or found the same) came in that long - none ever (haveValue 0) or the last
   sinceValueMs ago. 1 = say it (once per freeze, build.cpp) */
const unsigned int kPowerFrozenQuietMs = 60000;
inline int PowerFrozenQuiet(int writer, unsigned int frozenMs, int haveValue, unsigned int sinceValueMs)
{
    if (writer != 2 || frozenMs <= kPowerFrozenQuietMs) return 0;
    return (haveValue == 0 || sinceValueMs > kPowerFrozenQuietMs) ? 1 : 0;
}

/* the writer verdict (coopfarm::kProdWriter*: 0 none, 1 this game, 2 another game) -> what this game does with one piece */
inline int PowerGateRuns(int single, int writer) { return (single != 0 || writer != 2) ? 1 : 0; }   /* 0 = the burn / charge is the writer's */
inline int PowerStateAccept(int writer) { return writer == 2 ? 1 : 0; }    /* a POWER_STATE is written only on a game another game writes for */
/* a POWER_STATE's sender, by the MINE_STATE rule (farmwire.h coopfarm::FarmFromWriter): written only when it came from the game
   this game names the writer; the writer's slot or the sender's below 0 = not known now. -1 wait (kept), 0 refuse, 1 write */
inline int PowerStateFrom(int writer, int writerSlot, int senderSlot)
{
    if (PowerStateAccept(writer) == 0) return 0;
    if (writerSlot < 0 || senderSlot < 0) return -1;
    return writerSlot == senderSlot ? 1 : 0;
}
inline int PowerAskAccept(int writer) { return writer == 1 ? 1 : 0; }      /* a POWER_ASK is done only by the writer */
/* the asker's side: the live switch differs from the writer's last state written here -> 1 ask (and put the switch back) */
inline int PowerAskDue(int haveWriterState, int liveOn, int writerOn) { return (haveWriterState != 0 && (liveOn != 0) != (writerOn != 0)) ? 1 : 0; }
/* the writer's side: a teammate's ask. asker / owner = slots (-1 unknown); same = the two are one team. 1 = done here */
inline int PowerAskFromOk(int asker, int owner, int same) { return (asker >= 0 && owner >= 0 && (asker == owner || same != 0)) ? 1 : 0; }

/* H-P47a: the writer verdict an engine step OFF the main thread uses (build.cpp detour_pwCharge / detour_pwInputs). live =
   ProdStepWriterHere's answer there (0 none: the owner check cannot answer off the main thread for a player's piece); have / pub =
   the verdict the main thread published for the piece (build.cpp PwPublish, from PwRowFor's ProdWriterDecide) and age = ms since
   the main thread last looked at the piece. The live answer wins when it knows; else the published one while its row is live
   (age <= staleMs, build.cpp kPwStaleMs: a pointer not looked at that long starts a new row) and it names a writer; else none -
   the step runs, as before. Which one decided (kPowerFrom*): */
const int kPowerFromNone = 0, kPowerFromLive = 1, kPowerFromPublished = 2;
inline int PowerStepSource(int live, int have, int pub, unsigned int age, unsigned int staleMs)
{
    if (live != 0) return kPowerFromLive;
    if (have != 0 && pub != 0 && age <= staleMs) return kPowerFromPublished;
    return kPowerFromNone;
}
/* the verdict PowerStepSource picked (0 none) */
inline int PowerStepWriter(int source, int live, int pub) { return source == kPowerFromLive ? live : (source == kPowerFromPublished ? pub : 0); }

/* H-P47b: the mod's own completion apply (build.cpp BdApplyOne: vt+0x230 FLT_MAX, the engine's complete-now path, which switches
   the piece on). On a game another game writes the piece for (writer 2) that holds the writer's last switch (have, writerOn), the
   copy's switch is put back to the writer's, so the copy mirrors the writer and its look (PowerAskDue) asks nothing. afterOn = the
   switch read after the call (-1 unreadable). The switch to write, or -1 = leave it */
inline int PowerCompletionSwitch(int writer, int have, int writerOn, int afterOn)
{
    if (PowerStateAccept(writer) == 0 || have == 0 || afterOn < 0) return -1;
    const int w = writerOn != 0 ? 1 : 0;
    return ((afterOn != 0 ? 1 : 0) != w) ? w : -1;
}

/* a piece on the power network: a power output (+0x3BC) below 0 (a consumer) or above 0 (a producer), or a battery capacity (+0x3C8)
   above 0 - the three tests setPowerOn 0x2973B0 hands the town grid's add 0x92CBB0. A piece with neither (a campfire, a torch post)
   draws and makes nothing, and setPowerOn would still switch its effects and lights. A NaN output is taken as on (the switch written
   as for any power piece). 1 = on, 0 = off */
inline int PowerOnNetwork(float output, float capacity) { return (output != 0.0f || capacity > 0.0f) ? 1 : 0; }
/* the writer's POWER_STATE is sent for a piece on the network, or for one off it that carries input stocks (stocks > 0: the
   message's stocks are its only use there). 1 = send */
inline int PowerStateCarries(int onNetwork, int stocks) { return (onNetwork != 0 || stocks > 0) ? 1 : 0; }

} // namespace powerwire

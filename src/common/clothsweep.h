/* src/common/clothsweep.h - T-1570 (owner decision 2027, design D; F2422 / F2426): THE CLOTHING SWEEP'S PURE DECISIONS AND ITS WORDS.
 *
 * When the game dresses a newly made human character, CharacterHuman::setupInventorySections (1.0.68 0x62C4E0) reads the character
 * record's 'clothing' list through 0x5815A0 -> 0x580390 (once per slot 8, 3, 9, 5, 6, 14). 0x580390 skips an entry only when its first
 * number is 0 or its second (the weight) is <= 0; every other entry is looked up (0x6BEE10: the entry's own pointer when set, else the
 * game data container's lookup by the entry's name, 0x6BD4E0, kept in the entry) and the found record's int table (+0x178) is read
 * with no null test - an entry naming a record this game has not loaded crashes there.
 *
 * The plugin walks every loaded record's 'clothing' list once, after the game's data has loaded (clothing.cpp ClothingSweepAfterData),
 * and gives each entry that would be looked up and names no loaded record the engine's own skip: its first number set to 0.
 *
 * Pure: no global, no operating-system call, no engine header. C++03 (VS2010 v100).
 */
#ifndef COOP_COMMON_CLOTHSWEEP_H
#define COOP_COMMON_CLOTHSWEEP_H

#include <string>
#include <cstdio>
#include <map>
#include <utility>

namespace clothsweep {

const char* const kClothingList = "clothing";   /* the reference list 0x62C4E0 hands 0x5815A0 */
const size_t kListMax = 4096;                   /* a list longer than this is not read (not a real record's) */
const long long kClearedLinesMax = 20;          /* cleared entries named in full per sweep; the rest are counted (no log flood, T-1024) */

/* the n-th cleared entry of this sweep (1 = the first) gets its own line */
inline bool ClearedLineDue(long long n) { return n >= 1 && n <= kClearedLinesMax; }

/* ONE ENTRY: v0 / v1 = its first two numbers, resolves = the engine's lookup finds a record for its name */
enum EntryVerdict
{
    kEntryKeep         = 0,   /* looked up by the engine and found: left as it is */
    kEntrySkipZero     = 1,   /* first number 0: the engine already skips it */
    kEntrySkipWeight   = 2,   /* weight <= 0: the engine already skips it */
    kEntryClear        = 3    /* the engine would look it up and find nothing: set its first number to 0 */
};
inline int EntryDecide(int v0, int v1, bool resolves)
{
    if (v0 == 0) return kEntrySkipZero;     /* 0x580390: *(int*)(entry + 0) != 0 */
    if (v1 <= 0) return kEntrySkipWeight;   /* 0x580390: 0 < *(int*)(entry + 4) */
    return resolves ? kEntryKeep : kEntryClear;
}

/* the file a record was first made in, from its string id ("<number>-<file>", e.g. "917-gamedata.base"); "an unknown mod" when the
   id has no such part. A mod that only changed the record (added the entry) is not named by the id. */
inline std::string ModOfSid(const std::string& sid)
{
    const size_t d = sid.find('-');
    if (d == std::string::npos || d == 0 || d + 1 >= sid.size()) return "an unknown mod";
    for (size_t i = 0; i < d; ++i) if (sid[i] < '0' || sid[i] > '9') return "an unknown mod";
    return sid.substr(d + 1);
}

/* THE KEPT FIRST NUMBERS: (record string id, entry name) -> the entry's first number before the first sweep cleared it. A later sweep
   never replaces a kept value (a load that did not read the record again finds it already 0): insert only when absent. */
typedef std::map<std::pair<std::string, std::string>, int> Kept;
inline bool KeepFirst(Kept* m, const std::string& rec, const std::string& entry, int first)
{
    return m->insert(std::make_pair(std::make_pair(rec, entry), first)).second;
}
/* the mod's own record writer (store.cpp OwnPutRefs): the first number it writes for a 'clothing' entry - the live one, unless the live
   one is 0 and the entry is a kept clear (known), then the kept original */
inline int OwnPutFirst(int live, int known, int kept) { return (live == 0 && known) ? kept : live; }

/* the log line per cleared entry (log only, no player-facing words) */
inline std::string ClearedLine(const std::string& sid, const std::string& missing)
{
    return "[MODS] clothing entry cleared: '" + sid + "' (" + ModOfSid(sid) + ") lists '" + missing
         + "' - no such item is loaded; the entry is skipped so making this character cannot crash";
}

struct Counts
{
    long long records;       /* records walked */
    long long lists;         /* records with a 'clothing' list */
    long long entries;       /* entries read */
    long long kept;          /* looked up and found */
    long long skipped;       /* already skipped by the engine (first number 0 or weight <= 0) */
    long long cleared;       /* set to the engine's skip here */
    long long badRecords;    /* records or lists not read (implausible pointer or size, or a fault) */
    long long knownZero;     /* already 0 and a kept clear (an earlier sweep cleared it and the load did not read it again) */
    Counts() : records(0), lists(0), entries(0), kept(0), skipped(0), cleared(0), badRecords(0), knownZero(0) {}
};
inline void CountVerdict(Counts* c, int v)
{
    ++c->entries;
    if (v == kEntryKeep) ++c->kept;
    else if (v == kEntryClear) ++c->cleared;
    else ++c->skipped;
}
/* the summary line, once per sweep; `pass` = the sweep's number this process (the game's data loads at the start and at every load) */
inline std::string SummaryLine(const Counts& c, long long pass)
{
    char b[480];
    const long long named = c.cleared < kClearedLinesMax ? c.cleared : kClearedLinesMax;
    std::sprintf(b, "[MODS] clothing sweep %lld: %lld records, %lld with a clothing list, %lld entries - %lld found, %lld already skipped by the game, %lld cleared (named no loaded item; %lld named above, %lld not named), %lld already 0 from an earlier sweep, %lld records not read",
                 pass, c.records, c.lists, c.entries, c.kept, c.skipped, c.cleared, named, c.cleared - named, c.knownZero, c.badRecords);
    return b;
}

}   /* namespace clothsweep */

#endif

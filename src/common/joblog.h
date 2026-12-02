/* src/common/joblog.h - T-1429 (owner 1972, LOG ONLY, every build): THE [JOBS] LINES' PURE PARTS.
 *
 * After a joiner's Exit Game rejoin a player still had to give some workers their jobs again (F2320 / F2321). The lines say, for
 * each of this game's own player characters, its STANDING jobs (the order system's list +0x90 count / +0x98 array, the jobs a
 * Shift order keeps) and the building each job points to: at the leave save (`leave`), the first time the character is seen after
 * a world load (`rejoin`, with found / missing per target), once kJobsLaterMs after that load (`later`, with the character's goal),
 * and each job order the player gives one of them (`order`). These helpers only word the lines and pace them; they read nothing.
 */
#ifndef COOP_COMMON_JOBLOG_H
#define COOP_COMMON_JOBLOG_H

#include <cstdio>
#include <string>

namespace coopjobs {

const int kJobsPerCharCap = 8;              /* standing jobs read and worded per character (more: ",.." on the lists) */
const int kJobsCharsPerPass = 64;           /* characters said per pass (leave, each rejoin walk, later) */
const long long kJobsOrderLineCap = 200;    /* order lines a launch; the rest counted (REPORT T-1429 jobs[..]) */
const unsigned int kJobsLaterMs = 180000;   /* the `later` pass: this long after the world load */

/* A job's target, from its hand's five fields (type, container, containerStamp, index, serial) and the engine's building lookup:
   none (an empty hand), building (resolved), missing (a BUILDING hand, type 0, that resolves to nothing now), other (a hand of
   another kind - a character, an item), unread (the job could not be read). */
const int kJobTgtNone = 0, kJobTgtBuilding = 1, kJobTgtMissing = 2, kJobTgtOther = 3, kJobTgtUnread = 4;
inline int JobTargetKind(int read, unsigned int handType, unsigned int index, unsigned int serial, int resolved)
{
    if (read == 0) return kJobTgtUnread;
    if (index == 0 && serial == 0) return kJobTgtNone;
    if (handType != 0) return kJobTgtOther;
    return (resolved != 0) ? kJobTgtBuilding : kJobTgtMissing;
}
/* The target's word: the building's key (its name and area - "nokey" when none was built), with ":found" when withFound;
   "missing#<index>.<serial>"; "obj<type>#<index>.<serial>"; "unread"; "none". */
inline std::string JobTargetWord(int kind, const char* key, unsigned int handType, unsigned int index, unsigned int serial, int withFound)
{
    char t[120];
    if (kind == kJobTgtBuilding)
        _snprintf_s(t, sizeof(t), _TRUNCATE, "%.80s%s", (key != 0 && key[0] != 0) ? key : "nokey", withFound != 0 ? ":found" : "");
    else if (kind == kJobTgtMissing) _snprintf_s(t, sizeof(t), _TRUNCATE, "missing#%u.%u", index, serial);
    else if (kind == kJobTgtOther) _snprintf_s(t, sizeof(t), _TRUNCATE, "obj%u#%u.%u", handType, index, serial);
    else if (kind == kJobTgtUnread) _snprintf_s(t, sizeof(t), _TRUNCATE, "unread");
    else _snprintf_s(t, sizeof(t), _TRUNCATE, "none");
    return std::string(t);
}
/* n words joined by ','; ",.." when the list held more (total > n); "-" when empty */
inline std::string JobsListWord(const std::string* words, int n, int total)
{
    if (n <= 0) return (total > 0) ? std::string("..") : std::string("-");
    std::string s;
    for (int i = 0; i < n; ++i) { if (i != 0) s += ","; s += words[i]; }
    if (total > n) s += ",..";
    return s;
}
/* 1 = the n-th order line (1-based) is written; past the cap it is counted only */
inline int JobsOrderSayDue(long long n) { return (n >= 1 && n <= kJobsOrderLineCap) ? 1 : 0; }
/* 1 = the `later` pass is due: not said yet this load, and the load is kJobsLaterMs old */
inline int JobsLaterDue(int said, unsigned int msSinceLoad) { return (said == 0 && msSinceLoad >= kJobsLaterMs) ? 1 : 0; }
/* the load-age step: 1 = a NEW world load began (no load before, or the age went back - a later load's clock restarted) */
inline int JobsNewLoad(int had, unsigned int lastAge, unsigned int age) { return (had == 0 || age < lastAge) ? 1 : 0; }

}   /* namespace coopjobs */

#endif

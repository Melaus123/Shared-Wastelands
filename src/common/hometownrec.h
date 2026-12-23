#pragma once
/* src/common/hometownrec.h - AN NPC SQUAD'S HOME TOWN ON ITS WORLD-SERVER RECORD (T-1590 piece 2 (b), F2530), the pure rules.
 * The engine keeps a squad's home town (Ownerships+0x30) only in the separate state record (type 0x22) its own save writes, as a
 * number valid only in the game that wrote it (build/decomp_623690.txt:170-181). The squad's world-server record carries it as a key
 * every game can resolve: the string field coopown::kRecHomeTownKey ("mp hometown", ownrec.h) of the record's squad record (type
 * 0x1E) holds the town population id `townpop.<sx>.<sy>.<sid>` (townpop.h MakeTownPopId) of the squad's home town. It is put in at
 * each write of the record and taken out after it, as the slave block is. No field: the squad had no home town, or the record was
 * written before this field - today's behaviour. The engine's squad load and older readers skip a string field they do not know.
 *
 * WRITE (HtPutDecide): the home town read live. A town with a key: the field set. No town while this game still owes the squad its
 * record's home town: the owed key. No town otherwise, or a town with no key (T-1590 T3414, F2537): KEPT - a game that does not know
 * the squad's home town never erases the key the world server holds; the record file's key goes on, else the squad record's own field
 * (HtKeptFrom; store.cpp HtPut). The home town not readable (no squad object at that write): the same. A town with no key while the
 * kept key names another town found here (review MED-2, HtKeptStale): no key goes on.
 * LAY (HtLayDecide), on every game, when a squad is made from its record (store.cpp GiveHomeOnCreate), before its home building is
 * given. A key naming a town found here whose own id is that key: set (Ownerships::setHomeTown, read back - HtAfterSet). A key whose
 * town is not found here, or whose id is not readable, or whose set did not read back: OWED, given at that town's next check-up
 * (towngen.cpp TpEvent, an engine event). A key that does not parse, or names a town found here with another id: nothing.
 * The engine's setHomeBuilding also sets the home town to the building's town (build/decomp_7ebe40.txt:11-26, F2535), so a home
 * building the MOD sets (store.cpp HtAfterBuilding: at a create, an owed give, a LOAD-OVERRIDE give-back, a re-home, an owed copy
 * home) is followed by the squad's intended home town set again and read back (T3408): the record's key resolved here; with no key
 * (T3414) the building's town stays - the engine's own result (HtIntended, HtReapplyDecide). An owed home town is dropped, not given, when the squad's home
 * town changed since the entry (the engine's own building moves set it), or - when that town was not read - when it has a home building
 * by then (HtOwedDecide); the mod's own building sets move the entry's noted town with them.
 */
#include <string>
#include "townpop.h"

namespace hometown {

enum { kPutCarry = 0, kPutSet = 1, kPutNone = 2, kPutOwed = 3, kPutKept = 4 };
/* read: the squad's home town was read (0 = no squad object or a fault); hasTown: it has one; key: that town's id ("" none);
   owedKey: the home town this game still owes the squad from its record ("" none) - a squad with no home town yet keeps the owed key.
   T3414: no town and nothing owed, or a town with no readable key - kPutKept (the record's key stays; kPutNone is no longer returned) */
inline int HtPutDecide(int read, int hasTown, const std::string& key, const std::string& owedKey)
{
    if (read == 0) return kPutCarry;
    if (hasTown == 0) return townpop::TownPopIdParse(owedKey, 0, 0, 0) != 0 ? kPutOwed : kPutKept;
    if (townpop::TownPopIdParse(key, 0, 0, 0) == 0) return kPutKept;
    return kPutSet;
}
/* T3414: at a kept or carried write, the key that goes on. fileHas: the existing record file's squad record carries a key that parses
   (the world server's latest, as SbPut keeps the slave list); stHas: the squad record being written holds one. The file wins, else the
   record's own field, else nothing - never an erase */
enum { kKeptNone = 0, kKeptFile = 1, kKeptOwn = 2 };
inline int HtKeptFrom(int fileHas, int stHas) { return fileHas != 0 ? kKeptFile : stHas != 0 ? kKeptOwn : kKeptNone; }
/* review LOW-3: the key itself. fileCarried: the record file's squad record carries the field (coopown::RecordHomeTownOf's kRecHomeTownCarried),
   fileKey its text; stHas / stKey: the squad record being written holds the field, its text. *out: the key that goes on ("" none) */
inline int HtKeptKey(int fileCarried, const std::string& fileKey, int stHas, const std::string& stKey, std::string* out)
{
    const int from = HtKeptFrom((fileCarried != 0 && townpop::TownPopIdParse(fileKey, 0, 0, 0) != 0) ? 1 : 0, (stHas != 0 && !stKey.empty()) ? 1 : 0);
    *out = from == kKeptFile ? fileKey : from == kKeptOwn ? stKey : std::string();
    return from;
}
/* review MED-2: a kept key is STALE when the squad has a home town here (hasTown; its id did not read) and the key names another town found
   here (keyTownFound, sameTown 0) - the writer's home town changed since the key; it is not kept (the write carries no key). A key whose
   town is not found here, or names the squad's own town, or a squad with no town: kept. 1 = stale */
inline int HtKeptStale(int hasTown, int keyTownFound, int sameTown) { return (hasTown != 0 && keyTownFound != 0 && sameTown == 0) ? 1 : 0; }

enum { kLayNone = 0, kLaySet = 1, kLayOwed = 2, kLayBad = 3, kLayKept = 4 };
/* found: a town of the key's sid is found here; idRead: that town's own id was read; idSame: that id is the key */
inline int HtLayDecide(const std::string& key, int found, int idRead, int idSame)
{
    if (key.empty()) return kLayNone;
    if (townpop::TownPopIdParse(key, 0, 0, 0) == 0) return kLayBad;
    if (found == 0 || idRead == 0) return kLayOwed;
    return idSame != 0 ? kLaySet : kLayBad;
}
/* after the engine's set: the home town read back as the town = set, else owed; 2 (T-1590 H-T1590-obsolete, HtResidentDecide): not set -
   a resident the engine would retire with that town - kept as the engine has it, not owed */
inline int HtAfterSet(int readBack) { return readBack == 1 ? kLaySet : readBack == 2 ? kLayKept : kLayOwed; }

enum { kOwedKeep = 0, kOwedGive = 1, kOwedDrop = 2 };
/* at a town's check-up, one owed entry. bound: the squad is still bound to its world id under the same bind stamp; townKey: the
   checked town's id; hasBuilding: 1 the squad has a home building, 0 none, -1 unreadable; townChanged (review HT-M1): 1 the squad's
   home town is not the one it had when the entry was made (a town set since, with no building), 0 the same, -1 unreadable - a town set
   since wins over the owed one, as a home building does */
inline int HtOwedDecide(const std::string& owedKey, const std::string& townKey, int bound, int hasBuilding, int townChanged = 0, int townTracked = 0)
{   /* townTracked (T3408): the squad's home town was read when the entry was made - a home building alone then no longer drops it */
    if (bound == 0) return kOwedDrop;
    if (owedKey.empty() || owedKey != townKey) return kOwedKeep;
    if (townChanged > 0 || (hasBuilding > 0 && townTracked == 0)) return kOwedDrop;
    if (hasBuilding < 0 || townChanged < 0) return kOwedKeep;
    return kOwedGive;
}

/* T-1590 piece 2 (b), T3408 (F2535): AFTER A HOME BUILDING THE MOD SETS, the town the squad is meant to have. keyTown: the record's
   home-town key names a town found here with that id (HtLayDecide kLaySet); beforeTown: a town was read live just before the set.
   The key wins; no key (T3414): nothing - the building's own town stays, as the engine sets it (0x7EBE40); the town before is no
   longer put back (beforeTown is not used; kReBefore is no longer returned). keyFresh 0 (T3408 fold,
   review HIGH): the record file is older than the home-building entry the set came from (HtKeyFresh) - nothing either: neither its
   key nor the town before, so the newer building's town, the engine's own result, stays. */
enum { kReNone = 0, kReKey = 1, kReBefore = 2 };
inline int HtIntended(int keyTown, int beforeTown, int keyFresh = 1) { (void)beforeTown; return keyFresh == 0 ? kReNone : keyTown != 0 ? kReKey : kReNone; }
/* T3408 fold (review HIGH / LOW): the record file's home-town key may be used after a home building only when the file is at least as
   new as the home-building entry: fileAt - the file's own stamp (Record::writtenAt, 0 no file); homeAt - the stamp of the push that last
   changed the entry (a position-only push notes a home and writes no file), 0 none noted. 1 = fresh */
inline int HtKeyFresh(long long fileAt, long long homeAt) { return (homeAt <= 0 || fileAt >= homeAt) ? 1 : 0; }
/* T3408 fold (review MED): an owed home town of the same squad after a home building the mod set. took: the intended town is the
   squad's now; src: HtIntended's answer; keyFresh: as HtIntended; sameKey: the owed entry's key is the record's key. Given: the record's
   key set now, the same key; erased: the record's key named another town, or the file was stale (the owed key is no newer than it);
   else the entry's noted town moves with the mod's own set */
enum { kOwedAfterMove = 0, kOwedAfterGiven = 1, kOwedAfterErase = 2 };
inline int HtOwedAfterBuilding(int took, int src, int keyFresh, int sameKey)
{
    if (keyFresh == 0) return kOwedAfterErase;
    if (src != kReKey) return kOwedAfterMove;
    if (sameKey == 0) return kOwedAfterErase;
    return took != 0 ? kOwedAfterGiven : kOwedAfterMove;
}
/* then: nowRead - the home town was read after the set; nowIsIt - it is the intended town already. Set again unless it is */
enum { kReSkip = 0, kReAlready = 1, kReSetAgain = 2 };
inline int HtReapplyDecide(int intended, int nowRead, int nowIsIt)
{
    if (intended == kReNone) return kReSkip;
    return (nowRead != 0 && nowIsIt != 0) ? kReAlready : kReSetAgain;
}

/* T-1590 H-T1590-obsolete (F2536): THE ENGINE'S OWN WAKE CHECK. Its first wake-up setup of a squad with a home town and role 0xB (a
   town's resident) takes the town through the home town's vtable slot +0x268 (0 for the wilderness town 'Nowhere': no check then)
   and compares the town version the squad was made for (basetown, Platoon+0xE0) with the town's own entry (+0x40) and its replacement
   (+0x338): a basetown of 0 or the own entry keeps the squad only while the town has no replacement; any other basetown keeps it only
   when it is the replacement (0x4FFAD0:121-134, 0x4FF040:123-134). Else it marks the squad obsolete, builds nobody and its clean-up
   deletes the squad - the vanilla rule that retires a replaced town's residents. The game never gives a resident a home town that
   check would retire it with, so neither does the mod: every home-town set it makes is skipped then, and the engine's own result
   stands (the home building decides). townWild: the town is 'Nowhere' (the engine skips the check); roleRead / verRead: the live
   reads (spawn.cpp HtResidentReadPod); a resident whose versions did not read is not set either */
const int kRoleResident = 0xB;
enum { kResSet = 0, kResKept = 1, kResUnread = 2 };
inline int HtResidentDecide(int townWild, int roleRead, int role, int verRead, unsigned long long baseTown, unsigned long long town40, unsigned long long town338)
{
    if (townWild != 0) return kResSet;
    if (roleRead == 0) return kResUnread;
    if (role != kRoleResident) return kResSet;
    if (verRead == 0) return kResUnread;
    const bool keeps = (baseTown == 0 || baseTown == town40) ? town338 == 0 : baseTown == town338;
    return keeps ? kResSet : kResKept;
}
/* the TEST-ONLY lever `hometown set` (store.cpp HomeTownLever) moves a home town the way the game does: a squad that is not a resident
   is homed to a building of the target town through the engine's home-building set, which moves its home town with it (0x7EBE40); a
   resident is refused (the game would retire it), and so is a squad whose role did not read; `from <town>` skips both and picks among the rest */
enum { kLeverBuilding = 0, kLeverResident = 1, kLeverUnread = 2 };
inline int HtLeverForm(int roleRead, int role) { return roleRead == 0 ? kLeverUnread : role == kRoleResident ? kLeverResident : kLeverBuilding; }
/* `set any to <town>` (T3411): a squad is a candidate when its home town read (1) and is not the target town - no home town counts as
   another town; residents and squads of unreadable role are still skipped by HtLeverForm after this */
inline bool HtLeverAnyCandidate(int homeRead, const void* home, const void* target) { return homeRead == 1 && target != 0 && home != target; }

}   /* namespace hometown */

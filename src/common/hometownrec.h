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
 * Which town a key names is decided by HtTownPick (below): the record carries the town's placed key beside the id (ownrec.h
 * kRecHomePlaceKey), written whenever this game can read it off a town of the engine's list, kept as the record has it otherwise, never
 * replaced by nothing for the same id. The id holds the record the town showed when it was written, so a town that changed is found by the
 * placed key alone. A record without it (an older world's) goes by name and square.
 * A key naming a NEST OR CAMP (its kind and area square) is resolved by the camp's own list key the record carries beside it (ownrec.h
 * kRecHomeCampKey), without that field through the world's camp list (campgame.h CampHomePick), never the
 * engine's town list, which holds none: its camp standing here is set, one not built here is OWED until that camp is built or matched
 * (camp.cpp CpRegSet) or the squad wakes; a nest has no town check-up. The entry ends when the camp leaves the world's list. A camp the
 * whole list lacks (campgame.h CampOnList) is neither set nor owed (kLayGone), on every road that lays a record's home town; the record
 * keeps its key. While the list is arriving the key is owed, and the list's end drops the entries whose camp it lacks.
 * LOAD (HtLoadDecide): a squad that reads its record over the save's own copy (store.cpp HomeTownLoadRecord) is laid that home town the
 * same way, unless the save's town is the better one (below). A squad not bound to its record yet is owed nothing.
 * The engine's setHomeBuilding also sets the home town to the building's town (build/decomp_7ebe40.txt:11-26, F2535), so a home
 * building the MOD sets (store.cpp HtAfterBuilding: at a create, an owed give, a LOAD-OVERRIDE give-back, a re-home, an owed copy
 * home) is followed by the squad's intended home town set again and read back (T3408): the record's key resolved here; with no key
 * (T3414) the building's town stays - the engine's own result (HtIntended, HtReapplyDecide). An owed home town is dropped, not given, when the squad's home
 * town changed since the entry (the engine's own building moves set it), or - when that town was not read - when it has a home building
 * by then (HtOwedDecide); the mod's own building sets move the entry's noted town with them.
 */
#include <string>
#include "townpop.h"
#include <cstring>
#include <vector>
#include "townrefill.h"   /* PlacedTown, TownId, TownsNamed: the towns of one name */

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

enum { kLayNone = 0, kLaySet = 1, kLayOwed = 2, kLayBad = 3, kLayKept = 4, kLayGone = 5 };   /* kLayGone: its camp has left the world - not set, not owed */
/* found: a town of the key's sid is found here; idRead: that town's own id was read; idSame: that id is the key */
inline int HtLayDecide(const std::string& key, int found, int idRead, int idSame)
{
    if (key.empty()) return kLayNone;
    if (townpop::TownPopIdParse(key, 0, 0, 0) == 0) return kLayBad;
    if (found == 0 || idRead == 0) return kLayOwed;
    return idSame != 0 ? kLaySet : kLayBad;
}
/* T-1657 (F2845): a copy of another game's squad that got its record's settings (store.cpp CopySettingsFromRecord: made for an announcement,
   made for its owner's split, a record's arrival, a take-over) is laid that record's home town too, by HtLayDecide - when it has none here.
   bound: the copy stands under the record's id; read / hasTown: its home town was read, and it has one (the announcement's or a home
   building's: it stays); owed: a home town or a home camp is owed to it already (that entry stays). 1 = lay the record's */
inline int HtCopyLayDue(int bound, int read, int hasTown, int owed) { return (bound != 0 && read != 0 && hasTown == 0 && owed == 0) ? 1 : 0; }
/* WHICH TOWN IS MEANT. One town record is placed many times (Hive Village) and a town can show another record than its own, so a name does
   not say which town it is: the first town of a name is never taken because it is the first. Every road that gives a home town asks
   HtTownPick - a copy made for an announcement (spawn.cpp PrepareContextForSpawn), a squad's record (store.cpp HtKeyResolve), a kept key
   that may be stale (store.cpp HtPut), a player squad's current town (store.cpp OwnSqJobLayErase):
     1. the town of the placed key (`<own record>@<x>,<z>`, townverwire.h TvKey), whatever record it shows now: the key is written and
        sent only for a home the running game's engine gave or a key named, so the building never overrules it - the engine homes a squad
        to another town of its faction when its own has given up, and its home building stays in the old one;
     2. the town the loaded home building stands in, when it has the name and has not given up;
     3. the one town of the name in the area square the record holds; with no square known, the only town of the name;
     4. of several, the one nearest to the home building's spot, while no town of another name stands nearer;
     5. the building's own town, for a road that takes it (elseBuilding: a copy, whose building the engine homes it to); else none. */
struct HtAsk
{
    std::string name;              /* the town's name as the announcement or the record gives it: the record it showed then */
    std::string placed;            /* its placed key, "" not known */
    townrefill::TownId building;   /* the town of the home building loaded here; an empty key: none, not loaded, or not read */
    int squareRead, sx, sy;        /* the area square the record holds */
    int spotRead; float x, z;      /* the home building's spot */
    int buildingDead;              /* the building's town has given up (the engine rehomes its squads), or did not read as living */
    int elseBuilding;
    HtAsk() : squareRead(0), sx(-1), sy(-1), spotRead(0), x(0.0f), z(0.0f), buildingDead(0), elseBuilding(0) {}
};
enum { kIsNone = 0, kIsBuilding = 1, kIsKey = 2, kIsSquare = 3, kIsOnly = 4, kIsNearest = 5, kIsBuildingElse = 6 };
struct HtPick { int from, named; std::string key; HtPick() : from(kIsNone), named(0) {} };   /* named: how many towns here have the name */
inline const char* HtPickWord(int from)
{
    return from == kIsBuilding ? "its home building's town" : from == kIsKey ? "its placed key" : from == kIsSquare ? "its name and square"
         : from == kIsOnly ? "the only town of the name" : from == kIsNearest ? "the town of the name nearest to its home building"
         : from == kIsBuildingElse ? "its home building's town, no other known" : "none";
}
/* 1 = the town is a guess among several of the name: the squad's home is then noted as given by name (store.cpp StoreHomeGiven) */
inline int HtByName(int from, int named) { return (named > 1 && (from == kIsSquare || from == kIsNearest)) ? 1 : 0; }
/* the note of such a home after the mod set the squad's home building (store.cpp HtAfterBuilding). took: the squad has the resolved town,
   which it may have had before - noted as it was resolved; else moved: the building's set gave it another town than it had - no guess;
   else the note stays as it is */
enum { kNoteKeep = 0, kNoteResolved = 1, kNoteNone = 2 };
inline int HtNoteAfterBuilding(int took, int nowRead, int moved) { return took != 0 ? kNoteResolved : ((nowRead != 0 && moved != 0) ? kNoteNone : kNoteKeep); }
/* WHAT THE LOADED HOME BUILDING SAYS OF A SQUAD'S PRESENT HOME TOWN. byName: this game gave that very town by a name several towns share.
   Any other home stands, wherever the building is: the engine set it, or a placed key named it. For one given by name the building
   decides: buildingTown 1 = it is loaded here and stands in a town of the list; same: that town is the home - proved, no guess any more;
   dead: that town has given up, so the squad may have been homed away from it - the home stands; namesMeet: it is another town of the
   name - the home is wrong, and the building's town is right */
enum { kHomeStands = 0, kHomeProved = 1, kHomeWrong = 2 };
inline int HtBuildingSays(int byName, int buildingTown, int same, int dead, int namesMeet)
{
    if (byName == 0 || buildingTown == 0) return kHomeStands;
    if (same != 0) return kHomeProved;
    return (dead == 0 && namesMeet != 0) ? kHomeWrong : kHomeStands;
}
/* 1 = the two towns share a name: an own record's or the one shown now */
inline int HtNamesMeet(const townrefill::TownId& a, const townrefill::TownId& b)
{
    return (townrefill::TownNamed(a, townrefill::KeyName(b.key)) != 0 || townrefill::TownNamed(a, b.shown) != 0 || townrefill::TownNamed(b, townrefill::KeyName(a.key)) != 0) ? 1 : 0;
}
/* the nearest of `of` to (x, z); "" when a town that is not among them stands nearer: the spot is then that town's */
inline std::string HtNearest(const std::vector<townrefill::PlacedTown>& towns, const std::vector<townrefill::PlacedTown>& of, float x, float z)
{
    std::string key; float best = -1.0f;
    for (size_t i = 0; i < of.size(); ++i)
    {
        const float dx = of[i].x - x, dz = of[i].z - z, d = dx * dx + dz * dz;
        if (best < 0.0f || d < best) { best = d; key = of[i].key; }
    }
    if (key.empty()) return key;
    for (size_t i = 0; i < towns.size(); ++i)
    {
        const float dx = towns[i].x - x, dz = towns[i].z - z;
        if (dx * dx + dz * dz < best) return std::string();
    }
    return key;
}
inline HtPick HtTownPick(const std::vector<townrefill::PlacedTown>& towns, const HtAsk& a)
{
    HtPick k; townrefill::NamedTowns n;
    townrefill::TownsNamed(towns, a.name, &n);
    k.named = (int)n.of.size();
    for (size_t i = 0; i < towns.size() && !a.placed.empty(); ++i) if (towns[i].key == a.placed) { k.from = kIsKey; k.key = a.placed; return k; }
    if (a.buildingDead == 0 && !a.building.key.empty() && (townrefill::TownNamed(a.building, a.name) != 0 || townrefill::TownNamed(a.building, townrefill::KeyName(a.placed)) != 0))
    {
        k.from = kIsBuilding; k.key = a.building.key;
        return k;
    }
    std::vector<townrefill::PlacedTown> of;
    for (size_t i = 0; i < n.of.size(); ++i) if (a.squareRead != 0 && n.of[i].sx == a.sx && n.of[i].sy == a.sy) of.push_back(n.of[i]);
    if (of.size() == 1) { k.from = kIsSquare; k.key = of[0].key; return k; }
    if (a.squareRead == 0 && n.of.size() == 1) { k.from = kIsOnly; k.key = n.of[0].key; return k; }
    if (of.empty()) of = n.of;
    if (a.spotRead != 0) k.key = HtNearest(towns, of, a.x, a.z);
    if (!k.key.empty()) { k.from = kIsNearest; return k; }
    if (a.elseBuilding != 0 && !a.building.key.empty()) { k.from = kIsBuildingElse; k.key = a.building.key; }
    return k;
}
/* 1 = the town of this placed key is the first of the engine's list that a name gives: the first that shows it now (the engine's own
   lookup, 0x928330), or the first that shows it or is of that record. towns: in the list's order, the same on every game */
inline int HtFirstOfName(const std::vector<townrefill::PlacedTown>& towns, const std::string& name, const std::string& key)
{
    size_t s = 0, n = 0;
    while (s < towns.size() && (name.empty() || towns[s].shown != name)) ++s;
    while (n < towns.size() && townrefill::PlacedNamed(towns[n], name) == 0) ++n;
    return ((s < towns.size() && towns[s].key == key) || (n < towns.size() && towns[n].key == key)) ? 1 : 0;
}
/* A SQUAD JUST READ FROM ITS RECORD: the record's home town, or the one the squad has (the save's)? Release 0.5.1 wrote no placed key, and
   gave a copy the first town of the name: a record without one that names that town says nothing against another town of the name. A home
   the squad was given in play is told by the two ways the engine moves one: with its home building (a home entry newer than the record), or
   away from a town that has given up. */
struct HtLoad
{
    int found;       /* the record's town is here */
    int same;        /* the squad has it already */
    int fresh;       /* the record is no older than the squad's last noted change of home building (HtKeyFresh) */
    int gaveUp;      /* the record's town has given up, and the squad's own is another that has not */
    int certain;     /* the record holds the town's placed key or its camp's, or the loaded home building told the town */
    int first;       /* the record's town is the first of its name (HtFirstOfName) */
    int namesMeet;   /* the squad's own town is another of that name */
    HtLoad() : found(0), same(0), fresh(1), gaveUp(0), certain(0), first(0), namesMeet(0) {}
};
enum { kLoadLay = 0, kLoadKeepMoved = 1, kLoadKeepFirst = 2 };   /* lay: HomeTownLay, which also answers for a town not here or already had */
inline int HtLoadDecide(const HtLoad& l)
{
    if (l.same != 0) return kLoadLay;
    if (l.fresh == 0 || l.gaveUp != 0) return kLoadKeepMoved;
    return (l.found != 0 && l.certain == 0 && l.first != 0 && l.namesMeet != 0) ? kLoadKeepFirst : kLoadLay;
}
/* THE PLACED KEY ON THE WIRE: an announcement (CONTEXT) ends with u32 length + the key, after the character's lock key and its index.
   Length 0: the sender does not know it, or its home is a camp or none. off = where the squad's id ends, as dlglk::ContextLockKey takes it.
   A message that ends before the field, one that is cut, and a text that is no placed key read as "not known" (0, *key ""): the rest of
   the message holds, and the name decides as above. */
const unsigned int kPlaceKeyMax = 160u;
inline int HtPlaceKeyOk(const std::string& key)
{
    if (key.empty() || key.size() > (size_t)kPlaceKeyMax || townrefill::KeyPlaced(key) == 0 || key[0] == '@') return 0;
    for (size_t i = 0; i < key.size(); ++i) if ((unsigned char)key[i] < 0x20) return 0;
    return 1;
}
inline void HtCtxPlacePut(std::vector<char>* b, const std::string& key)
{
    const std::string k = HtPlaceKeyOk(key) != 0 ? key : std::string();
    townrefill::PutU32(b, (unsigned)k.size());
    b->insert(b->end(), k.begin(), k.end());
}
inline int HtCtxPlaceOf(const char* p, size_t n, size_t off, std::string* key)
{
    key->clear();
    if (p == 0 || n < off + 16) return 0;
    unsigned int kl = 0, len = 0; std::memcpy(&kl, p + off + 12, 4);
    if (kl > 512u) return 0;
    const size_t at = off + 28 + (size_t)kl;
    if (n < at + 4) return 0;
    std::memcpy(&len, p + at, 4);
    if (len == 0 || len > kPlaceKeyMax || n < at + 4 + (size_t)len) return 0;
    const std::string k(p + at + 4, len);
    if (HtPlaceKeyOk(k) == 0) return 0;
    *key = k;
    return 1;
}
/* the owed key a town at its check-up answers to: the entry's own when the placed keys of both are known and the same; the town's id when
   one of them is not known; "" (nobody's) when they differ - another town of the name in the same square */
inline std::string HtOwedAnswer(const std::string& owedKey, const std::string& owedPlaced, const std::string& townId, const std::string& townPlaced)
{
    if (owedPlaced.empty() || townPlaced.empty()) return townId;
    return owedPlaced == townPlaced ? owedKey : std::string();
}
/* an owed home town belongs to a squad while it is bound to the same world id under the same bind stamp as at the entry: a freed address
   used again by another squad is owed nothing (store.cpp HtOwedTo) */
inline int HtOwedStands(int sameId, int sameStamp) { return (sameId != 0 && sameStamp != 0) ? 1 : 0; }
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
/* the town a home building brought stays when its own id is the record's key: of two camps of one kind in a square the building tells which */
inline int HtKeepBuildingTown(int keyFresh, const std::string& buildingTownId, const std::string& key) { return (keyFresh != 0 && !key.empty() && buildingTownId == key) ? 1 : 0; }
/* the home camp's own list key for a record that is written with the home-town key `written` ("" none): the one known here now (the squad's
   camp, or the camp it is owed), else the one a record with that same home-town key carries, else none. The town's placed key beside it
   goes by the same rule */
inline std::string HtCampPut(const std::string& written, const std::string& hereCamp, const std::string& recordKey, const std::string& recordCamp)
{
    if (written.empty()) return std::string();
    return !hereCamp.empty() ? hereCamp : recordKey == written ? recordCamp : std::string();
}
/* then: nowRead - the home town was read after the set; nowIsIt - it is the intended town already. Set again unless it is */
enum { kReSkip = 0, kReAlready = 1, kReSetAgain = 2 };
inline int HtReapplyDecide(int intended, int nowRead, int nowIsIt)
{
    if (intended == kReNone) return kReSkip;
    return (nowRead != 0 && nowIsIt != 0) ? kReAlready : kReSetAgain;
}

/* THE ENGINE'S OWN WAKE CHECK (F2536). Its first wake-up setup of a squad with a home town asks that object for its town through vtable
   slot +0x268 (1.0.65 0x4FF211, 1.0.68 0x4FFCA1): a Town answers with itself; a nest or camp, the wilderness town 'Nowhere' and the base class
   answer 0, and the check is over - no replacement rule applies to them. Only the class Town has a replacement (+0x338): a nest ends at
   0x340 with a one-byte flag of its own there and bytes nobody sets, 'Nowhere' ends before it, so the field is read only from the town
   the question answered. For a squad of role 0xB (a resident) the check then compares the town version it was made for (basetown,
   Platoon+0xE0) with that town's own entry (+0x40) and its replacement: a basetown of 0 or the own entry keeps the squad only while the
   town has no replacement; any other basetown keeps it only when it is the replacement (0x4FFAD0:121-134, 0x4FF040:123-134). Else it
   marks the squad obsolete, builds nobody and its clean-up deletes the squad - the game's rule that retires a replaced town's residents.
   The game never gives a resident a home town that check would retire it with, so neither does the mod: such a set is skipped, and the
   engine's own result stands (the home building decides). roleRead / verRead: the live reads (spawn.cpp HtResidentReadPod); verRead is
   kVerNoRule when the question answered 0; a resident whose question or versions did not read is not set either */
const int kRoleResident = 0xB;
enum { kResSet = 0, kResKept = 1, kResUnread = 2 };
enum { kAskUnread = -1, kAskNone = 0, kAskTown = 1 };       /* the engine's question: it faulted / no town of its own (nest, camp, 'Nowhere') / a town */
enum { kVerUnread = 0, kVerRead = 1, kVerNoRule = 2 };
inline int HtVerOf(int asked, int fieldsRead) { return asked == kAskNone ? kVerNoRule : (asked == kAskTown && fieldsRead != 0) ? kVerRead : kVerUnread; }
inline int HtResidentDecide(int roleRead, int role, int verRead, unsigned long long baseTown, unsigned long long town40, unsigned long long town338)
{
    if (verRead == kVerNoRule) return kResSet;
    if (roleRead == 0) return kResUnread;
    if (role != kRoleResident) return kResSet;
    if (verRead != kVerRead) return kResUnread;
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

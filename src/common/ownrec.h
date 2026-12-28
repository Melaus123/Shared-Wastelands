/* ownrec.h - mmo1 (e47-mmo-design.md sections 1, 2, 5 and 7 item 1). THE OWN-SQUAD RECORD WRITER'S PURE PARTS.
 *
 * Everything here is a decision or an encoding with no clock, no disk, no engine and no global, so the offline suite
 * (src/coop-test) sweeps the same code the plugin compiles:
 *   - the file names  (one file per squad: pp.squad.<name>.rec, its temp and its kept previous version, the index);
 *   - the index line  (o1 <key> <seq> <len> <crc> <writtenAt> <chars>, tab-separated, one per squad);
 *   - the write decision (a record whose bytes CRC-match the last committed one is not written - skippedSame);
 *   - the commit verdict (the written file is read back; length + CRC must match or it is verifyFail);
 *   - the heartbeat pacing (the 30 s cursor, the 2 s dirty gap, the 16-per-second cap, the slow-squad 5x rule).
 *
 * THE INDEX LINE IS NOT the notebook's STORE-FILE v7 line (storemeta.h). v7 carries owner/position/faction/world
 * fields that have no meaning for a player's own record and whose validators (MetaOwnerFieldValid, the world id)
 * would refuse or invent them. It carries the three things v7's commit rule needs - length, CRC-32, sequence - so a
 * later converter (mmo9, the server backend) is a field copy. Named in the mmo1 report as a deviation from section 1.
 *
 * C++03. Header-only (inline) so it needs no build-line change in either program. CRC-32 comes from storemeta.cpp,
 * which both programs already link.
 */
#ifndef COOP_OWNREC_H
#define COOP_OWNREC_H

#include <string>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cstring>   /* mmo1c: memcpy for PodPutBytes */
#include <algorithm>   /* mmo2: std::sort for a character's hand keys */
#include <set>         /* mmo2: the roster check's after-load roster */
#include <map>         /* mmo2 fold: the roster's per-character count, a record's hands by prefix */
#include "spimport.h"   /* TemplateOfRaceCopy */
#include "storemeta.h"
#include "queuejournal.h"   /* mmo6: the ledger line is the outage journal's q1 shape */
#include "townverwire.h"   /* TvKeyPos: the place in a town key of the map record */
#include "uidkeep.h"        /* T-1429: the members' list a strip keeps in step with the records (GdcStripMember) */

namespace coopown {

/* THE NUMBERS, in one place. */
const unsigned int kPeriodMs     = 30000;   /* the heartbeat: every owned squad is visited once per 30 s */
const unsigned int kDirtyGapMs   = 2000;    /* a squad an event marked is written at most once per 2 s per key */
const unsigned int kMaxPerSec    = 16;      /* at most 16 squad serialises in any one second, whatever the clock */
const unsigned int kSlowUs       = 4000;    /* a squad whose serialise took longer than 4 ms is a SLOW squad ... */
const unsigned int kSlowMul      = 5;       /* ... and its heartbeat runs at 5x the period (design 5.2) */
const unsigned int kKeyPartMax   = 64;      /* the longest squad-name part of a file name */

/* ---- names ------------------------------------------------------------------------------------------------ */

inline std::string Hex8(unsigned int v)
{
    char b[16]; std::sprintf(b, "%08x", v); return std::string(b);
}
/* T-251: THE PLAYER'S RECORDS STORE NAME - one store per world + profile. Made from the same two things that pick the
   profile's save folder (its key file's world key and profile id - SaveFolderScanChoose), not from the folder's shown name,
   which the owner-168 rename can change: "mp-" + the world key LOWER-CASED (fold item 5) with every character outside [A-Za-z0-9_-] as '_' (at most 30
   of them) + "-" + 8 hex digits of FNV-1a over "<world key>\t<profile id>". 42 characters at most - always a store name the
   wire accepts (restoreguard::OwnStoreNameOk). "" = no world key or no profile. T-490: with a world id the hash is over
   "<world key>\t<profile id>\t<world id>", so two worlds of one name keep apart stores; no id = the name above. */
inline std::string PlayerStoreName(const std::string& worldKey, const std::string& profileId, const std::string& worldId = std::string())
{
    if (worldKey.empty() || profileId.empty()) return std::string();
    std::string part;
    for (std::string::size_type i = 0; i < worldKey.size() && part.size() < 30; ++i)
    {
        const char c = worldKey[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        part += ok ? ((c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c) : '_';   /* T-251 fold item 5: lower case - store folders, like save folders, ignore case */
    }
    const std::string all = worldKey + "\t" + profileId + (worldId.empty() ? std::string() : "\t" + worldId);
    unsigned int h = 2166136261u;
    for (std::string::size_type i = 0; i < all.size(); ++i) { h ^= (unsigned char)all[i]; h *= 16777619u; }
    return "mp-" + part + "-" + Hex8(h);
}
/* Every records store name for these world spellings and these profile ids (PlayerStoreName of each pair), each once and never "" -
   the stores a deleted world leaves on this computer (swdel::WorldDeleteFind gives the two lists). */
inline std::vector<std::string> PlayerStoreNamesFor(const std::vector<std::string>& worldKeys, const std::vector<std::string>& profileIds,
                                                    const std::string& worldId = std::string())
{
    std::vector<std::string> out;
    for (size_t w = 0; w < worldKeys.size(); ++w)
        for (size_t p = 0; p < profileIds.size(); ++p)
        {
            const std::string s = PlayerStoreName(worldKeys[w], profileIds[p], worldId);
            if (!s.empty() && std::find(out.begin(), out.end(), s) == out.end()) out.push_back(s);
        }
    return out;
}
/* T-36: THIS WORLD'S STORE UNDER AN EARLIER NAME OF THE WORLD. A world keeps its id when its name changes (the world as it was before
   a reset), and a records store keeps the name it was made under. The names to look for, in order, when the store named for the
   current name (currentKey) is not there: PlayerStoreName of each other name this world had (otherKeys) with this profile and the
   world's id - each once, never the current name's store, never "". No id = none (a store named before ids carries no id). The id is
   in every one of them, so any that exists is this world's and this profile's. */
inline std::vector<std::string> PlayerStoreNamesById(const std::string& currentKey, const std::vector<std::string>& otherKeys,
                                                     const std::string& profileId, const std::string& worldId)
{
    std::vector<std::string> out;
    if (worldId.empty()) return out;
    const std::string cur = PlayerStoreName(currentKey, profileId, worldId);
    for (size_t i = 0; i < otherKeys.size(); ++i)
    {
        const std::string s = PlayerStoreName(otherKeys[i], profileId, worldId);
        if (!s.empty() && s != cur && std::find(out.begin(), out.end(), s) == out.end()) out.push_back(s);
    }
    return out;
}
/* T-36: THE RECORDS STORE OF THE WORLD AS IT WAS, FOR THE RESET WORLD'S CARRY - named for the earlier id oldId under the name it was
   made under. The names to look for, in order: the one named for carriedKey (the world name the carried save folder's key file holds -
   the name that save, and so its store, was last made under), then for each of otherKeys (the other names a save folder of oldId
   carried, the world's current name, the name before " - before reset <n>"), each once, never "". No oldId = none. */
inline std::vector<std::string> CarryOldStoreNames(const std::string& carriedKey, const std::vector<std::string>& otherKeys,
                                                   const std::string& profileId, const std::string& oldId)
{
    std::vector<std::string> out;
    if (oldId.empty()) return out;
    const std::string first = PlayerStoreName(carriedKey, profileId, oldId);
    if (!first.empty()) out.push_back(first);
    const std::vector<std::string> more = PlayerStoreNamesById(carriedKey, otherKeys, profileId, oldId);
    out.insert(out.end(), more.begin(), more.end());
    return out;
}
inline std::string StoreNameFold(const std::string& s)
{
    std::string o(s);
    for (size_t i = 0; i < o.size(); ++i) if (o[i] >= 'A' && o[i] <= 'Z') o[i] = (char)(o[i] - 'A' + 'a');
    return o;
}
/* T-36: THE STORE A SAVE'S MARK NAMES (multiplayer.mark: the store its last save's records went to), taken for world id worldId when
   the save folder is that world's and profile's (found by its key file's id): only a player's own store ("mp-"), the mark's own
   profile, never the current name's store (looked for first) and never the store named before world ids (named / legacy, case
   ignored) - and only a store named for this world: PlayerStoreName of one of worldKeys (the names this world's id was saved under)
   with this profile and worldId, or with no id when the world was upgraded to an id (upgraded: the rule that lets such a world take
   its store from before ids). */
inline bool MarkStoreTakeById(const std::string& store, const std::string& markProfile, const std::string& profileId,
                              const std::string& named, const std::string& legacy, const std::vector<std::string>& worldKeys,
                              const std::string& worldId, bool upgraded)
{
    if (store.size() < 4 || store.compare(0, 3, "mp-") != 0 || profileId.empty() || markProfile != profileId) return false;
    const std::string s = StoreNameFold(store);
    if (s == StoreNameFold(named) || s == StoreNameFold(legacy)) return false;
    for (size_t i = 0; i < worldKeys.size(); ++i)
    {
        if (!worldId.empty() && s == StoreNameFold(PlayerStoreName(worldKeys[i], profileId, worldId))) return true;
        if (upgraded && s == StoreNameFold(PlayerStoreName(worldKeys[i], profileId))) return true;
    }
    return false;
}
/* T-251: OPEN THE PLAYER'S STORE NOW? The cfg lever on (the default), the profile's save folder decided (SaveRedirectWanted:
   multiplayer, a picked profile, its folder), nothing holding the records off (this store refused,
   a writer fault), a name to open - and either no store open yet, or the open store is one this opened by itself for another
   world or profile. A store a test chose with `ownsave <name>` is never replaced.
   T-251 fold item 1: NO LIVE WORLD IS NEEDED. The store opens at the title as soon as the folder is decided (the WELCOME that
   admits the pick) - BEFORE the automatic load, whose overlay step (OwnOverlayPrepare) lays the records over the save it
   loads. Only WRITING needs the live world (OwnTick's OwnWorldLive). */
inline bool AutoStoreOpenWanted(bool cfgOn, bool folderDecided, bool heldOff, const std::string& want,
                                const std::string& current, bool currentIsAuto)
{
    if (!cfgOn || !folderDecided || heldOff || want.empty()) return false;
    if (current.empty()) return true;
    return currentIsAuto && current != want;
}
/* T-251 fold item 3: CLOSE THE PLAYER'S STORE? It was opened by itself, no folder is decided any more (the game left the
   multiplayer world, or its profile is gone), and nothing it owes is still in flight (the writer queue and the leave
   checkpoint drained, no leave save running). A test's store is never closed here. */
inline bool AutoStoreCloseWanted(bool currentIsAuto, const std::string& current, const std::string& want, bool writerIdle, bool leaveIdle)
{
    return currentIsAuto && !current.empty() && want.empty() && writerIdle && leaveIdle;
}
/* T-251 fold 2 (re-check item 1): THE LOAD-TIME HOLD. When the open at the load (OwnAutoStoreBeforeLoad) fails while a profile
   folder is decided, that load goes on with the save as it is - so the store must NOT open later in that world (its writer
   would lay the loaded, OLDER state over the newer records). The failed store's name is held; while anything is held the
   automatic open (OwnAutoStoreTick) opens nothing. The hold ends when the next load begins (the load-time open is tried
   again there) or when no folder is decided any more (the game left the world - back to the title). */
inline std::string AutoStoreHoldAfterLoadOpen(bool tried, bool opened, const std::string& want)
{
    return (tried && !opened) ? want : std::string();
}
inline bool AutoStoreLoadHeld(const std::string& held)
{
    return !held.empty();
}
inline std::string AutoStoreHoldKept(const std::string& held, const std::string& want, bool loadBegins)
{
    return (loadBegins || want.empty()) ? std::string() : held;
}
/* T-251 fold item 3: multiplayer.mark is written only for a save made in a multiplayer world with a records store open. */
inline bool MarkWanted(bool singlePlayer, const std::string& store)
{
    return !singlePlayer && !store.empty();
}

/* THE KEY OF ONE SQUAD'S RECORD. The squad's engine id (a platoon sid such as "Holy Nation Outlaws_28") may hold spaces
   and characters a file name must not; every character outside [A-Za-z0-9_-] becomes '_' and the part is cut at
   kKeyPartMax. When ANYTHING was changed, ".<crc32 of the raw id>" is appended, so two ids that clean to the same text
   ("a b" / "a_b") never share a file. An empty id is refused (returns ""). */
inline std::string SquadKey(const std::string& sid)
{
    if (sid.empty()) return std::string();
    std::string part; bool changed = false;
    for (std::string::size_type i = 0; i < sid.size(); ++i)
    {
        const char c = sid[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (part.size() >= kKeyPartMax) { changed = true; break; }
        part += ok ? c : '_';
        if (!ok) changed = true;
    }
    std::string key = "pp.squad." + part;
    if (changed) key += "." + Hex8(coopstore::Crc32(sid.data(), sid.size()));
    return key;
}

inline std::string RecFile(const std::string& key)  { return key + ".rec"; }
inline std::string PrevFile(const std::string& key) { return key + ".rec.prev"; }
inline std::string TmpFile(const std::string& key, unsigned long pid)
{
    char b[24]; std::sprintf(b, "%lu", pid); return key + ".rec." + b + ".tmp";
}
inline const char* IndexFile() { return "own.index"; }

/* ---- the index line --------------------------------------------------------------------------------------- */

struct IndexLine
{
    std::string        key;
    unsigned long long seq;        /* ownSeq: +1 per committed record, never reused */
    long long          len;        /* bytes of <key>.rec */
    unsigned int       crc;        /* CRC-32 (storemeta's) of those bytes */
    long long          writtenAt;  /* unix seconds, this PC's clock */
    int                chars;      /* characters in the squad when it was written */
    bool               stamped;    /* o2 - the epoch and notebook seq stamped at the write by the builds that had the world repair (removed in T-716); read and kept, used by nothing */
    unsigned int       epoch;
    unsigned long long nbSeq;
    IndexLine() : seq(0), len(0), crc(0), writtenAt(0), chars(0), stamped(false), epoch(0), nbSeq(0) {}
};

/* "o1\t<key>\t<seq>\t<len>\t<crc hex8>\t<writtenAt>\t<chars>\n". Refuses (false, *out untouched) a key that is empty
   or carries a TAB, CR, LF or space - a key comes from SquadKey, which cannot produce one, so a refusal is a defect. */
inline bool EncodeIndexLine(const IndexLine& l, std::string* out)
{
    if (l.key.empty() || l.len < 0) return false;
    for (std::string::size_type i = 0; i < l.key.size(); ++i)
    {
        const char c = l.key[i];
        if (c == '\t' || c == '\r' || c == '\n' || c == ' ') return false;
    }
    char b[160];
    std::sprintf(b, "\t%llu\t%lld\t%08x\t%lld\t%d\n", l.seq, l.len, l.crc, l.writtenAt, l.chars);
    if (l.stamped)   /* restore1c: o2 = o1 + {epoch, nbSeq}; an unstamped line stays o1 */
    {
        char e[64]; std::sprintf(e, "%u\t%llu\n", l.epoch, l.nbSeq);
        std::string body(b); body.erase(body.size() - 1); body += "\t"; body += e;
        *out = "o2\t" + l.key + body;
        return true;
    }
    *out = "o1\t" + l.key + b;
    return true;
}

inline bool ParseULL(const std::string& s, unsigned long long* v)
{
    if (s.empty() || s.size() > 20) return false;
    unsigned long long r = 0;
    for (std::string::size_type i = 0; i < s.size(); ++i)
    {
        if (s[i] < '0' || s[i] > '9') return false;
        r = r * 10ULL + (unsigned long long)(s[i] - '0');
    }
    *v = r; return true;
}

/* The inverse. A trailing CR/LF is tolerated. false for anything that is not exactly seven fields of the right kind. */
inline bool ParseIndexLine(const std::string& lineIn, IndexLine* out)
{
    std::string line = lineIn;
    while (!line.empty() && (line[line.size() - 1] == '\n' || line[line.size() - 1] == '\r')) line.erase(line.size() - 1);
    std::vector<std::string> f;
    std::string::size_type at = 0;
    for (;;)
    {
        const std::string::size_type t = line.find('\t', at);
        if (t == std::string::npos) { f.push_back(line.substr(at)); break; }
        f.push_back(line.substr(at, t - at)); at = t + 1;
    }
    if (!((f.size() == 7 && f[0] == "o1") || (f.size() == 9 && f[0] == "o2")) || f[1].empty()) return false;   /* restore1c: o2 */
    IndexLine l; unsigned long long u = 0;
    l.key = f[1];
    if (!ParseULL(f[2], &l.seq)) return false;
    if (!ParseULL(f[3], &u)) return false; l.len = (long long)u;
    if (f[4].size() != 8) return false;
    unsigned int crc = 0;
    for (int i = 0; i < 8; ++i)
    {
        const char c = f[4][i]; unsigned int d;
        if (c >= '0' && c <= '9') d = (unsigned int)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (unsigned int)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (unsigned int)(c - 'A' + 10);
        else return false;
        crc = (crc << 4) | d;
    }
    l.crc = crc;
    if (!ParseULL(f[5], &u)) return false; l.writtenAt = (long long)u;
    if (!ParseULL(f[6], &u) || u > 100000ULL) return false; l.chars = (int)u;
    if (f.size() == 9)   /* restore1c */
    {
        if (!ParseULL(f[7], &u) || u > 0xFFFFFFFFULL || !ParseULL(f[8], &l.nbSeq)) return false;
        l.epoch = (unsigned int)u; l.stamped = true;
    }
    *out = l; return true;
}

/* mmo2 fold (review-mmo2 item 5): THE STORE'S IDENTITY - the first line of own.index, "oh1\t<world key>\t<profile id>\n"
   (the profile may be empty). The overlay refuses the whole store unless both match the loading game's. */
inline bool IdentityFieldOk(const std::string& s)
{
    for (std::string::size_type i = 0; i < s.size(); ++i)
        if (s[i] == '\t' || s[i] == '\r' || s[i] == '\n') return false;
    return true;
}
inline bool IsIndexHeader(const std::string& line) { return line.compare(0, 4, "oh1\t") == 0; }
inline bool EncodeIndexHeader(const std::string& world, const std::string& profile, std::string* out)
{
    if (world.empty() || !IdentityFieldOk(world) || !IdentityFieldOk(profile)) return false;
    *out = "oh1\t" + world + "\t" + profile + "\n";
    return true;
}
inline bool ParseIndexHeader(const std::string& lineIn, std::string* world, std::string* profile)
{
    std::string line = lineIn;
    while (!line.empty() && (line[line.size() - 1] == '\n' || line[line.size() - 1] == '\r')) line.erase(line.size() - 1);
    if (!IsIndexHeader(line)) return false;
    const std::string rest = line.substr(4);
    const std::string::size_type tb = rest.find('\t');
    if (tb == std::string::npos || tb == 0 || rest.find('\t', tb + 1) != std::string::npos) return false;
    *world = rest.substr(0, tb); *profile = rest.substr(tb + 1);
    return true;
}
/* T-1505: THE STORE'S WORLD ID - own.index's second line, right after the identity line, at every index rewrite:
   "oh1<TAB><TAB>worldid<TAB><world id>\n" (the id world.txt line 2 holds, as the WELCOME carries it). A world keeps its id when it is
   renamed (RENAME WORLD) or kept as it was before a reset, but the identity line names the world's CURRENT name, so this line is how a
   store is found again by its world (StoreByRecordedIdPick). AN OLDER BUILD READING IT: IsIndexHeader is true, so MaxSeqOf skips it
   without counting it bad; ParseIndexHeader refuses it (its first field is empty), so the readers take the identity line as before and
   pass this one over as a line that is no record (ParseIndexLine refuses its four fields); its next index write drops it. An index
   without it (an older build's) reads as before, with no recorded id. */
inline bool EncodeIndexWorldId(const std::string& worldId, std::string* out)
{
    if (worldId.empty() || !IdentityFieldOk(worldId)) return false;
    *out = "oh1\t\tworldid\t" + worldId + "\n";
    return true;
}
inline bool ParseIndexWorldId(const std::string& lineIn, std::string* worldId)
{
    std::string line = lineIn;
    while (!line.empty() && (line[line.size() - 1] == '\n' || line[line.size() - 1] == '\r')) line.erase(line.size() - 1);
    const std::string p = "oh1\t\tworldid\t";
    if (line.compare(0, p.size(), p) != 0) return false;
    const std::string id = line.substr(p.size());
    if (id.empty() || id.find('\t') != std::string::npos) return false;
    *worldId = id;
    return true;
}
/* The head of an own.index (its first lines, as many as were read): the identity line's world and profile and the recorded world id
   ("" = none: an index written before T-1505). False = no identity line first. */
inline bool IndexHeadRead(const std::string& head, std::string* world, std::string* profile, std::string* worldId)
{
    worldId->clear();
    const std::string::size_type n1 = head.find('\n');
    if (!ParseIndexHeader(head.substr(0, n1), world, profile)) return false;
    if (n1 == std::string::npos) return true;
    const std::string::size_type n2 = head.find('\n', n1 + 1);
    if (n2 == std::string::npos) return true;   /* the second line cut short by the read: not taken */
    std::string id;
    if (ParseIndexWorldId(head.substr(n1 + 1, n2 - n1 - 1), &id)) *worldId = id;
    return true;
}
/* T-1505: THE WORLD ID WRITTEN WHEN THE STORE IS OPENED, not only at its next record write, so a store an older build last wrote records
   its world in the first session after an update even when that session writes no record. Only an index that is there with its
   identity line (haveHead) of this profile, and only with a world and a world id to write (an index rewrite with no world would drop
   the identity line). No recorded id: written - the store was opened for this world. Another id: replaced ONLY when the store's own
   name is built from this world's id (namedForThisId: PlayerStoreName of its world, profile and id - the name proves whose it is); a
   store reached another way (a save's mark, an earlier name of the world, the id search) keeps the id it records, since it may be
   another world's - the world as it was before a reset keeps the old id under a name of the same family. */
inline bool IndexIdWriteAtOpen(bool haveHead, const std::string& headProfile, const std::string& recordedId, const std::string& world,
                               const std::string& profile, const std::string& worldId, bool namedForThisId)
{
    if (!haveHead || world.empty() || worldId.empty() || headProfile != profile || recordedId == worldId) return false;
    return recordedId.empty() || namedForThisId;
}
/* T-1505: own.index's head as every index write puts it (ownstore.cpp WriteIndex): the identity line, then the world id line when there
   is an id. "" = no world (no head at all: the overlay then refuses the store, as before). */
inline std::string IndexHeadText(const std::string& world, const std::string& profile, const std::string& worldId)
{
    std::string head, idLine;
    if (!EncodeIndexHeader(world, profile, &head)) return std::string();
    if (EncodeIndexWorldId(worldId, &idLine)) head += idLine;
    return head;
}
/* T-1505: THE OPEN'S DECISION ON THE INDEX AS READ (ownstore.cpp OwnStoreOpen): its head read (IndexHeadRead), then IndexIdWriteAtOpen.
   True = the open rewrites the index (WriteIndex: IndexHeadText and the record lines); *recorded = the id the index held ("" = none). */
inline bool IndexIdAtOpen(const std::string& indexText, const std::string& world, const std::string& profile, const std::string& worldId,
                          bool idReplace, std::string* recorded)
{
    std::string hw, hp;
    recorded->clear();
    const bool haveHead = !indexText.empty() && IndexHeadRead(indexText, &hw, &hp, recorded);
    return IndexIdWriteAtOpen(haveHead, hp, *recorded, world, profile, worldId, idReplace);
}
/* T-1505: A RECORDS STORE FOUND BY THE WORLD ID ITS own.index RECORDS - the last way the store pick looks, after every store named
   for a name the world had (a world renamed since the store was made). Taken only when the recorded id is worldId and the identity
   line's profile is profileId, and only a player's own store ("mp-"); a store with no recorded id is never taken. Of several, the
   one whose index was written last (a tie: the first). -1 = none, else its index in c. */
struct StoreIdSeen
{
    std::string        store, profile, worldId;
    unsigned long long when;   /* own.index's last write (compared only) */
    StoreIdSeen() : when(0ULL) {}
};
inline int StoreByRecordedIdPick(const std::vector<StoreIdSeen>& c, const std::string& worldId, const std::string& profileId)
{
    if (worldId.empty() || profileId.empty()) return -1;
    int best = -1;
    for (size_t i = 0; i < c.size(); ++i)
    {
        if (c[i].store.size() < 4 || c[i].store.compare(0, 3, "mp-") != 0 || c[i].worldId != worldId || c[i].profile != profileId) continue;
        if (best < 0 || c[i].when > c[(size_t)best].when) best = (int)i;
    }
    return best;
}
/* both identities known and equal (an empty world key is never a match) */
inline bool IdentityMatches(const std::string& aw, const std::string& ap, const std::string& bw, const std::string& bp)
{
    return !aw.empty() && aw == bw && ap == bp;
}
/* T-36: THE SAME, FOR A STORE NAMED FOR THIS WORLD'S ID (byId): the profile must match; the world name may differ - the store's own
   name carries the id, and its own.index or a save's mark may name the world by the name it had then (the world as it was before a
   reset keeps its id under a new name). */
inline bool IdentityMatchesWorld(const std::string& aw, const std::string& ap, const std::string& bw, const std::string& bp, bool byId)
{
    return IdentityMatches(aw, ap, bw, bp) || (byId && !aw.empty() && ap == bp);
}

/* THE SEQUENCE COUNTER SURVIVES A CRASH WITHOUT A FILE OF ITS OWN: at open it is the highest seq in the index. Lines
   that do not parse are counted into *bad (may be 0) and skipped. */
inline unsigned long long MaxSeqOf(const std::vector<std::string>& lines, int* bad)
{
    unsigned long long m = 0;
    for (std::vector<std::string>::size_type i = 0; i < lines.size(); ++i)
    {
        if (lines[i].empty() || lines[i] == "\r") continue;
        if (IsIndexHeader(lines[i])) continue;   /* mmo2 fold: the identity line is not a record line */
        IndexLine l;
        if (!ParseIndexLine(lines[i], &l)) { if (bad) ++*bad; continue; }
        if (l.seq > m) m = l.seq;
    }
    return m;
}

/* ---- the atomic-write decisions ---------------------------------------------------------------------------- */

enum { kSkipSame = 0, kWrite = 1 };
/* A record whose fresh bytes match the last COMMITTED record (length and CRC) is not written, unless `force` (the TEST
   poke). A squad never committed in this process (haveLast false) is always written. */
inline int WriteDecision(bool force, bool haveLast, unsigned int lastCrc, long long lastLen, unsigned int crc, long long len)
{
    if (force || !haveLast) return kWrite;
    return (crc == lastCrc && len == lastLen) ? kSkipSame : kWrite;
}
/* THE RECORD FRESH BYTES ARE COMPARED AGAINST: the one that will stand on the disk once the writer is done - the job still queued for the
   key, else the job the writer has in hand, else the last committed record. Compared against the committed one while another is in hand, a
   change undone at once would read as "nothing changed" and the record in hand would stay the last word. */
struct HandedRec
{
    int have; long long len; unsigned int crc; unsigned long long seq;
    HandedRec() : have(0), len(0), crc(0), seq(0) {}
    HandedRec(long long l, unsigned int c, unsigned long long s) : have(1), len(l), crc(c), seq(s) {}
};
inline HandedRec LastHanded(const HandedRec& queued, const HandedRec& inHand, const HandedRec& committed)
{
    return queued.have != 0 ? queued : (inHand.have != 0 ? inHand : committed);
}

enum { kCommitOk = 0, kCommitWriteFail = 1, kCommitVerifyFail = 2 };
/* After temp write + rename, the committed file is READ BACK. The index line (the commit point) is written only on
   kCommitOk. A file that could not be written or renamed is a write failure; one that reads back with the wrong
   length or CRC is a verify failure - the previous version (.rec.prev) and the old index line stay authoritative. */
inline int CommitVerdict(bool written, bool readBack, long long readLen, unsigned int readCrc, long long wantLen, unsigned int wantCrc)
{
    if (!written) return kCommitWriteFail;
    if (!readBack || readLen != wantLen || readCrc != wantCrc) return kCommitVerifyFail;
    return kCommitOk;
}

/* mmo1b (review-mmo1 item 3): the live <key>.rec is moved onto <key>.rec.prev ONLY when it is the version the index
   names (it read back, and its length and CRC match that squad's index line). Anything else - no index line yet, or a
   file left behind by a failed verify/index step - is simply replaced by the new record, and .rec.prev (which then
   still holds the indexed version) is kept as it is. */
inline bool RotateToPrev(bool haveIndexLine, bool liveRead, long long liveLen, unsigned int liveCrc, long long idxLen, unsigned int idxCrc)
{
    return haveIndexLine && liveRead && liveLen == idxLen && liveCrc == idxCrc;
}

/* ---- pacing ------------------------------------------------------------------------------------------------ */

/* HOW MANY CURSOR TURNS `elapsedMs` OF WALL TIME EARNS over a ring of `n` squads, so that every squad is visited
   EXACTLY once per `periodMs` - not at least once. The fraction a call does not spend is carried in *credit (units:
   squad-milliseconds), so n turns are paid out per period whatever the call rate. WHY NOT P8f's ceil(): a per-call
   round-up visits a 5-squad ring once a SECOND, i.e. every squad every 5 s - six times the designed cost - and it gets
   worse the faster it is called. Called once per wall-clock second (StoreTick's 1 Hz gate is a frame count, so the
   caller passes measured milliseconds). `cap` bounds one call's turns (a long stall cannot burst); the credit is also
   capped at one whole cycle, so a stall is caught up by at most one extra lap. 0 for n == 0 or period == 0 (and the
   credit is cleared, so a ring that empties does not bank turns). */
inline unsigned int CursorTurns(unsigned int n, unsigned int periodMs, unsigned int elapsedMs, unsigned long long* credit,
                                unsigned int cap)
{
    if (n == 0 || periodMs == 0) { *credit = 0; return 0; }
    const unsigned long long full = (unsigned long long)n * (unsigned long long)periodMs;
    *credit += (unsigned long long)n * (unsigned long long)elapsedMs;
    if (*credit > full) *credit = full;
    unsigned long long q = *credit / (unsigned long long)periodMs;
    if (cap != 0 && q > (unsigned long long)cap) q = (unsigned long long)cap;
    *credit -= q * (unsigned long long)periodMs;
    return (unsigned int)q;
}

/* ON A CURSOR TURN, IS THIS SQUAD WRITTEN (serialised and CRC-compared)? THE RING'S OWN CYCLE IS THE PERIOD, so an
   ordinary squad is always due on its turn; the 2 s gap only stops a squad the dirty arm has just written from being
   serialised twice in a moment. A SLOW squad (its last serialise > kSlowUs) is due only every period * slowMul. */
inline bool TurnDue(bool slow, unsigned int sinceLastMs, unsigned int periodMs, unsigned int slowMul, unsigned int gapMs)
{
    if (slow && slowMul > 1)
    {
        const unsigned long long w = (unsigned long long)periodMs * (unsigned long long)slowMul;
        return (unsigned long long)sinceLastMs >= w;
    }
    return sinceLastMs >= gapMs;
}

/* AN EVENT MARKED THIS SQUAD. dirtyNow (a completed hand-over; the TEST poke) jumps the gap; an ordinary mark waits
   out the 2 s gap so a burst of item moves is one write. The slow rule does NOT gag an event. */
inline bool DirtyDue(bool dirtyNow, unsigned int sinceLastMs, unsigned int gapMs)
{
    return dirtyNow || sinceLastMs >= gapMs;
}

/* May one more serialise run inside the current one-second window? */
inline bool PerSecondAllows(unsigned int doneThisSecond, unsigned int cap)
{
    return cap == 0 || doneThisSecond < cap;
}

inline bool IsSlow(long long serUs, unsigned int slowUs) { return serUs > (long long)slowUs; }

/* bytes per second over a window, rounded; 0 for an empty window. */
inline unsigned long long BytesPerSec(unsigned long long bytes, unsigned long long windowMs)
{
    if (windowMs == 0) return 0;
    return (bytes * 1000ULL + windowMs / 2ULL) / windowMs;
}

/* min / average / max of a measured quantity (microseconds or bytes). */
struct CostStat
{
    long long n, sum, mn, mx;
    CostStat() : n(0), sum(0), mn(0), mx(0) {}
    void Add(long long v) { if (n == 0 || v < mn) mn = v; if (n == 0 || v > mx) mx = v; sum += v; ++n; }
    long long Avg() const { return n ? (sum + n / 2) / n : 0; }
};

/* ---- mmo1c: GameDataContainer::save 0x6BD220's BYTES, WRITTEN TO MEMORY ------------------------------------------
   The engine writes through a std::ostream: an int is 4 bytes little-endian; a string is its length as a 4-byte int,
   then that many bytes (no terminator); a map is its entry count, then per entry the key string and the value (bool
   1 byte, float/int 4, Vector3 12, Quaternion 16, a string value as a string) - the six writers 0x6C7050..0x6C7550.
   PodBuf is a caller-owned buffer. len counts EVERY byte asked for, also past cap, so one pass over a too-small
   buffer gives the exact size to retry with (len > cap = overflow; nothing is ever written past cap).
   POD only, no allocation, nothing that unwinds: the plugin calls these inside __try (C2712). */
struct PodBuf { char* p; size_t cap; size_t len; unsigned int shape; };   /* shape: mmo1c fold, the kShape* bits the walk saw */
inline void PodInit(PodBuf* b, char* p, size_t cap) { b->p = p; b->cap = cap; b->len = 0; b->shape = 0; }
inline bool PodOverflow(const PodBuf* b) { return b->len > b->cap; }
inline void PodPutBytes(PodBuf* b, const void* src, size_t n)
{
    if (n != 0 && b->len <= b->cap && n <= b->cap - b->len) std::memcpy(b->p + b->len, src, n);
    b->len += n;
}
inline void PodPutI32(PodBuf* b, int v)
{
    const unsigned int u = (unsigned int)v;
    char e[4];
    e[0] = (char)(u & 0xFFu); e[1] = (char)((u >> 8) & 0xFFu); e[2] = (char)((u >> 16) & 0xFFu); e[3] = (char)((u >> 24) & 0xFFu);
    PodPutBytes(b, e, 4);
}
/* a string as the engine writes it: (int)length, then that many bytes (a length <= 0 writes no bytes). */
inline void PodPutStr(PodBuf* b, const char* s, size_t n)
{
    const int len = (int)n;
    PodPutI32(b, len);
    if (len > 0) PodPutBytes(b, s, (size_t)len);
}
/* one map entry: the key string, then the value's raw bytes (0x6C7050/7150/7250/7350/7450) or a string (0x6C7550). */
inline void PodPutKeyRaw(PodBuf* b, const char* k, size_t kn, const void* v, size_t vn) { PodPutStr(b, k, kn); PodPutBytes(b, v, vn); }
inline void PodPutKeyStr(PodBuf* b, const char* k, size_t kn, const char* v, size_t vn) { PodPutStr(b, k, kn); PodPutStr(b, v, vn); }
/* the file header: the save version 15, the container's own id (+0x08), its record count. */
const int kGdcSaveVersion = 15;
inline void PodPutGdcHeader(PodBuf* b, int containerId, int records)
{
    PodPutI32(b, kGdcSaveVersion); PodPutI32(b, containerId); PodPutI32(b, records);
}
/* the first offset where two byte strings differ (the shorter length when one is a prefix of the other); -1 = equal. */
inline long long FirstDiff(const char* a, size_t an, const char* b, size_t bn)
{
    const size_t n = an < bn ? an : bn;
    for (size_t i = 0; i < n; ++i) if (a[i] != b[i]) return (long long)i;
    return an == bn ? -1 : (long long)n;
}

/* ---- mmo1c fold (review-mmo1c MED2): WHICH WRITES ALSO RUN THE ENGINE COMPARE ----------------------------------------
   Our writer records the SHAPE of what it walked: bit i (0..6) = map i non-empty, in 0x6BD220's order (boolFields, floatFields,
   intFields, vectorFields, rotationFields, stringFields, fileFields); then reference lists with entries, instances present, instance string
   arrays with entries, an inline string (capacity <= 15), a heap string, and >= 2 records of type 0x1E or >= 2 of a
   character type. A write compares when it is one of the first firstN of the process, when its shape has a bit no
   earlier compare saw (the seen mask is cleared on a world reset), or when it is every `every`-th write since then. */
const unsigned int kShapeMap0        = 0x1u;
const unsigned int kShapeRefEntries  = 0x80u;
const unsigned int kShapeInstances   = 0x100u;
const unsigned int kShapeInstStrings = 0x200u;
const unsigned int kShapeInlineStr   = 0x400u;
const unsigned int kShapeHeapStr     = 0x800u;
const unsigned int kShapeTwoRecords  = 0x1000u;
const unsigned int kCompareEvery     = 128;
inline unsigned int ShapeMapBit(int i) { return (i >= 0 && i < 7) ? (kShapeMap0 << i) : 0u; }
inline unsigned int ShapeStrBit(size_t capacity) { return capacity > 15 ? kShapeHeapStr : kShapeInlineStr; }
/* writeNo: this write's 1-based number since the last re-arm; comparesDone: compares so far this process. */
inline bool CompareDue(unsigned int shape, unsigned int seen, unsigned long long writeNo, unsigned int comparesDone,
                       unsigned int firstN, unsigned int every)
{
    if (comparesDone < firstN) return true;
    if ((shape & ~seen) != 0) return true;
    return every != 0 && writeNo != 0 && writeNo % every == 0;
}


/* ---- mmo2 + fold (e47-mmo-design.md 3.2, 3.3, 4.2; owner ruling 2026-09-27 "records win"; review-mmo2): THE SAVE'S
   OWN MARK, THE OVERLAY RULE, A .platoon FILE'S CHARACTERS AND ITEMS, THE CONTAINER NAME CHECK AND THE ROSTER CHECK.
   All pure: no disk, no clock, no engine. The fold marker: GdcScanOut. ------------------------------------------ */

/* The mark is ONE line in the save folder:
   "om2\t<records store>\t<ownSeq at the save's request>\t<unix s>\t<world key>\t<profile id>\n" (profile may be empty).
   At a save REQUEST an existing mark is overwritten with MarkPending() - a line no parser accepts - so a save that
   then fails cannot leave the previous save's mark behind (review-mmo2 item 4). */
inline const char* MarkFile() { return "multiplayer.mark"; }
inline const char* MarkPending() { return "om2-pending"; }
/* T-1303 item (1), design B: "om3" - the same five fields, then the keys of the records that had NOT caught up with the game when the
   save was asked for (dirty or held back, or not kept by this game's writer), as a count, the keys, and a closing "end" field:
   "om3\t<store>\t<seq>\t<unix s>\t<world>\t<profile>\t<n>\t<key 1>...\t<key n>\tend\n". A cut file has no "end" (or the wrong
   count) and is refused - the caller treats it as no mark. ver 2 = an "om2" line (older worlds; dirty is empty). */
struct MarkInfo
{
    std::string        store, world, profile;
    unsigned long long seq;
    long long          at;
    int                ver;     /* T-1303: 2 = om2, 3 = om3 (dirty holds the list, maybe empty) */
    std::vector<std::string> dirty;
    MarkInfo() : seq(0), at(0), ver(2) {}
};
inline bool EncodeMarkLine(const MarkInfo& m, std::string* out)
{
    if (m.store.empty() || m.world.empty() || m.at < 0 || !IdentityFieldOk(m.store) || !IdentityFieldOk(m.world) || !IdentityFieldOk(m.profile)) return false;
    char b[80];
    std::sprintf(b, "\t%llu\t%lld\t", m.seq, m.at);
    if (m.ver == 3)
    {   /* T-1303: om3 - the list; a key that is empty or holds a tab / line break is refused (it could not be read back) */
        for (size_t i = 0; i < m.dirty.size(); ++i) if (m.dirty[i].empty() || !IdentityFieldOk(m.dirty[i])) return false;
        char nb[24]; std::sprintf(nb, "%lu", (unsigned long)m.dirty.size());
        std::string t = "om3\t" + m.store + b + m.world + "\t" + m.profile + "\t" + nb;
        for (size_t i = 0; i < m.dirty.size(); ++i) t += "\t" + m.dirty[i];
        *out = t + "\tend\n";
        return true;
    }
    *out = "om2\t" + m.store + b + m.world + "\t" + m.profile + "\n";
    return true;
}
/* The inverse, over the file's whole text (the first line counts; a trailing CR/LF is tolerated). */
inline bool ParseMarkLine(const std::string& textIn, MarkInfo* out)
{
    std::string line = textIn;
    const std::string::size_type nl = line.find('\n');
    if (nl != std::string::npos) line.erase(nl);
    while (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
    std::vector<std::string> f;
    std::string::size_type from = 0;
    for (;;)
    {
        const std::string::size_type tb = line.find('\t', from);
        if (tb == std::string::npos) { f.push_back(line.substr(from)); break; }
        f.push_back(line.substr(from, tb - from)); from = tb + 1;
    }
    std::vector<std::string> dl;
    int ver = 2;
    if (f.size() >= 8 && f[0] == "om3")
    {   /* T-1303: the count, exactly that many non-empty keys, then "end" - anything else (a cut file) is no mark */
        unsigned long long n = 0;
        if (!ParseULL(f[6], &n) || n > 100000ULL || f.size() != (size_t)(8 + n) || f[f.size() - 1] != "end") return false;
        for (size_t i = 0; i < (size_t)n; ++i) { if (f[7 + i].empty()) return false; dl.push_back(f[7 + i]); }
        ver = 3;
    }
    else if (f.size() != 6 || f[0] != "om2") return false;
    if (f[1].empty() || f[4].empty()) return false;
    unsigned long long s = 0, a = 0;
    if (!ParseULL(f[2], &s) || !ParseULL(f[3], &a)) return false;
    out->store = f[1]; out->seq = s; out->at = (long long)a; out->world = f[4]; out->profile = f[5];
    out->ver = ver; out->dirty.swap(dl);
    return true;
}
inline bool IsMarkPending(const std::string& text) { return text.compare(0, 11, "om2-pending") == 0; }

/* THE OVERLAY RULE - T-1578 A1 (owner, 2026-12-09: "the server always wins"): a record of this player's own fact that the world
   server holds is laid at every load, whatever the save's age; the save is used only for a fact with no record. The rule below no
   longer decides anything: it only NAMES what the load knew about the save (a mark om2 / om3, quick.save's file time, the played
   flag) for the load's lines and for OwnOverlayMarkRule (the hand records read the mark's number as what the save holds).
   played: 1 played, 0 never played, -1 not known. */
enum { kRuleMark = 0, kRuleSaveTime = 1, kRuleAll = 2, kRuleMarkList = 3, kRulePlayed = 4 };
inline int OverlayRule(bool haveMark, bool haveSaveTime, bool markList = false, int played = -1)
{
    if (haveMark) return markList ? kRuleMarkList : kRuleMark;
    if (played == 1) return kRulePlayed;
    return haveSaveTime ? kRuleSaveTime : kRuleAll;
}
/* the rule's name for the load's lines (g_ownOvRule; OwnOverlayMarkRule reads "mark" and "mark+list") */
inline const char* OverlayRuleName(int rule)
{
    return rule == kRuleMark ? "mark" : rule == kRuleMarkList ? "mark+list" : rule == kRuleSaveTime ? "quicksave-time" : rule == kRulePlayed ? "played" : "all";
}
/* a Windows FILETIME (100 ns since 1601) as unix seconds; 0 before 1970 */
inline long long FileTimeToUnix(unsigned long long ft)
{
    const unsigned long long k1970 = 116444736000000000ULL;
    return ft <= k1970 ? 0 : (long long)((ft - k1970) / 10000000ULL);
}

/* review-mmo2 item 6: the container being loaded must be this squad's own save file: its name ends with
   "platoon" + a slash (either) + "<sid>.platoon", and "platoon" is a whole path part. */
inline bool NameMatchesSquadFile(const std::string& name, const std::string& sid)
{
    if (sid.empty()) return false;
    const std::string tail = sid + ".platoon";
    if (name.size() < tail.size() + 8) return false;
    if (name.compare(name.size() - tail.size(), tail.size(), tail) != 0) return false;
    const std::string::size_type sep = name.size() - tail.size() - 1;
    if (name[sep] != '/' && name[sep] != '\\') return false;
    if (name.compare(sep - 7, 7, "platoon") != 0) return false;
    const std::string::size_type before = sep - 7;
    return before == 0 || name[before - 1] == '/' || name[before - 1] == '\\';
}

/* A bounds-checked reader over 0x6BD220's layout (F983: little-endian int32; a string is int32 length + bytes). */
struct GdcCur { const unsigned char* p; size_t n; size_t at; bool bad; };
inline int GdcI32(GdcCur* c)
{
    if (c->bad || c->at > c->n || c->n - c->at < 4) { c->bad = true; return 0; }
    const unsigned char* q = c->p + c->at;
    c->at += 4;
    return (int)((unsigned int)q[0] | ((unsigned int)q[1] << 8) | ((unsigned int)q[2] << 16) | ((unsigned int)q[3] << 24));
}
inline void GdcSkip(GdcCur* c, size_t k)
{
    if (c->bad || c->at > c->n || k > c->n - c->at) { c->bad = true; return; }
    c->at += k;
}
inline void GdcStr(GdcCur* c, std::string* out)
{
    const int len = GdcI32(c);
    if (c->bad) return;
    if (len < 0) { c->bad = true; return; }
    if ((size_t)len > c->n - c->at) { c->bad = true; return; }
    if (out) out->assign((const char*)(c->p + c->at), (size_t)len);
    c->at += (size_t)len;
}
/* a count that the remaining bytes could hold at `minEach` bytes an entry */
inline int GdcCount(GdcCur* c, size_t minEach)
{
    const int k = GdcI32(c);
    if (c->bad) return 0;
    if (k < 0 || (minEach != 0 && (size_t)k > (c->n - c->at) / minEach)) { c->bad = true; return 0; }
    return k;
}

/* WHAT ONE .platoon FILE HOLDS (the save's squad file or an own record - both are 0x6BD220's bytes).
   A HAND is written by 0x6BC730 into a record's intFields as five ints: "<prefix>handle" + TYPE / C / CS / I / S (type,
   container, container serial, index, serial; decomp_6bc730, the suffix strings read from .rdata). The engine keeps no
   other character uid (F793).
   chars:     per record of type 0x24 (Character::serialise's main record, decomp_627610) its OWN hand (prefix "")
              as "S=<serial>;T=<type>;I=<index>" (T-1575 F2495: HandIdFull - was serial + type only; a hand without its index
              keeps "S=<serial>;T=<type>") (review-mmo2 item 7: the container fields are not part of the
              identity). A 0x24 record without S and TYPE is counted in noHandle and gets "?<src>#<record>" (item 8).
   charsFull: the same characters, every hand field, "C=..;CS=..;I=..;S=..;TYPE=..;" (logged, never compared).
   items:     every OTHER hand in the file whose type is not 1 (CHARACTER) - a record's own hand when it is not a 0x24
              record, and any prefixed hand inside any record - as "S=..;T=..". A diagnostic count only (itemsOnlyIn*).
   false = the bytes do not parse. */
struct GdcScanOut
{
    std::vector<std::string> chars, charsFull;
    std::set<std::string>    items;
    int                      noHandle;
    int                      squadRecs;   /* T-1303 item (2) fold: the type-0x1E (squad) records the bytes hold */
    GdcScanOut() : noHandle(0), squadRecs(0) {}
};
inline std::string HandId(int serial, int type)
{
    char b[48]; std::sprintf(b, "S=%d;T=%d", serial, type); return std::string(b);
}
/* T-1575 F2495 (design D3): THE FULL PERSON ID "S=<serial>;T=<type>;I=<index>" - the engine gave two members of one squad one serial and
   type and told them apart by the handle's index (T3357), so a character in a squad file is named by K = (serial, type, index). HandId
   (no index) stays for older text: a stored id without the index matches by rule 1 (WhoAt). Container fields stay out (review-mmo2 7). */
inline std::string HandIdFull(int serial, int type, int index)
{
    char b[64]; std::sprintf(b, "S=%d;T=%d;I=%d", serial, type, index); return std::string(b);
}
/* the id of a hand's fields: the full id when the index is there, else HandId (a hand written without its index) */
inline std::string HandIdOf(int serial, int type, bool haveIndex, int index) { return haveIndex ? HandIdFull(serial, type, index) : HandId(serial, type); }
/* 1 = the id carries the index */
inline bool HandIdHasIndex(const std::string& h) { return h.find(";I=") != std::string::npos; }
/* the id without its index ("S=..;T=..") */
inline std::string HandIdBase(const std::string& h) { const std::string::size_type p = h.find(";I="); return p == std::string::npos ? h : h.substr(0, p); }
/* an id's parts: true = "S=<int>;T=<int>" or "S=<int>;T=<int>;I=<int>" (*hasIndex which) */
inline bool HandIdParse(const std::string& h, int* serial, int* type, int* index, bool* hasIndex)
{
    int s = 0, t = 0, i = 0;
    char tail = 0;
    *hasIndex = false; *index = 0;
    if (std::sscanf(h.c_str(), "S=%d;T=%d;I=%d%c", &s, &t, &i, &tail) == 3) { *serial = s; *type = t; *index = i; *hasIndex = true; return HandIdFull(s, t, i) == h; }
    if (std::sscanf(h.c_str(), "S=%d;T=%d%c", &s, &t, &tail) == 2) { *serial = s; *type = t; return HandId(s, t) == h; }
    return false;
}
/* the id a list entry names (uidkeep.h): the full id for an entry of K, HandId for an old entry */
inline std::string EntryHandId(const uidkeep::Entry& e) { return HandIdOf((int)e.serial, (int)e.type, e.hasIndex != 0, (int)e.index); }
/* the entry of a squad's list that names the person whose saved handle is `hand`: the full id's own entry, or an old entry (no index)
   that is the only one of its serial + type; a handle saved without its index matches only the single entry of its serial + type. 0 =
   not listed, or it cannot be told which person is meant */
inline const uidkeep::Entry* EntryOfHand(const std::vector<uidkeep::Entry>& e, const std::string& hand)
{
    int s = 0, t = 0, ix = 0; bool has = false;
    if (!HandIdParse(hand, &s, &t, &ix, &has) || s == 0) return 0;
    const uidkeep::Entry k = uidkeep::Keyed((unsigned int)s, (unsigned int)t, (unsigned int)ix, 0);
    if (has) return uidkeep::ElseFind(e, k);
    const uidkeep::Entry* one = 0; int same = 0;
    for (size_t i = 0; i < e.size(); ++i) if (uidkeep::SameST(e[i], k)) { ++same; one = &e[i]; }
    return (same == 1 && one->uid != 0 && one->placeholder == 0) ? one : 0;
}
/* T-1429 (F2601): THE TEMPLATE A SQUAD RECORD STORES FOR LIST ENTRY x's PERSON, from its characters' ids -> templates (GdcCharTemplates).
   An entry of K: its own full id's, else the id without the index (a record naming him without it) - never a twin's under another index.
   An old entry (serial + type): its id's, else the one template the record stores for that serial + type's people. "" none or two
   different (the caller reads "" as not read) */
inline std::string EntryTemplateIn(const std::map<std::string, std::string>& byHand, const uidkeep::Entry& x)
{
    const std::map<std::string, std::string>::const_iterator f = byHand.find(EntryHandId(x));
    if (f != byHand.end() && !f->second.empty()) return f->second;
    const std::string base = HandId((int)x.serial, (int)x.type);
    if (x.hasIndex != 0)
    {
        const std::map<std::string, std::string>::const_iterator b = byHand.find(base);
        return b != byHand.end() ? b->second : std::string();
    }
    std::string one;
    for (std::map<std::string, std::string>::const_iterator h = byHand.begin(); h != byHand.end(); ++h)
    {
        if (HandIdBase(h->first) != base || h->second.empty()) continue;
        if (!one.empty() && one != h->second) return std::string();
        one = h->second;
    }
    return one;
}
/* RULE 1 FOR IDS: where `who` stands in `ids`. Its exact id when it is there once; an id without the index matches the one id of its serial
   + type (an id with the index or without) - none when two or more have it (*twins 1: twins, never a pick). -1 = none (also: the exact id
   twice). */
inline int WhoAt(const std::vector<std::string>& ids, const std::string& who, int* twins = 0)
{
    if (twins != 0) *twins = 0;
    if (who.empty() || who[0] == '?') return -1;
    int at = -1, n = 0;
    for (size_t i = 0; i < ids.size(); ++i) if (ids[i] == who) { at = (int)i; ++n; }
    if (n == 1) return at;
    if (n > 1 || HandIdHasIndex(who)) return -1;
    at = -1; n = 0;
    for (size_t i = 0; i < ids.size(); ++i) if (!ids[i].empty() && ids[i][0] != '?' && HandIdBase(ids[i]) == who) { at = (int)i; ++n; }
    if (n > 1) { if (twins != 0) *twins = 1; return -1; }
    return at;
}
/* A SLEEPING SQUAD'S RECORD HANDS AS THE LIVE BODIES NAME THE SAME PEOPLE (live: full ids, read from their handles). A record's full id stays
   as it is. One written without its index is the one live person of its serial + type, when the records name that serial + type once; where
   two people could be meant it reads as no hand (""): never a pick between twins. Nobody live of its serial + type: as it is. */
inline std::vector<std::string> HandsNamedAs(const std::vector<std::string>& recs, const std::set<std::string>& live)
{
    std::vector<std::string> out(recs);
    for (size_t i = 0; i < recs.size(); ++i)
    {
        if (recs[i].empty() || HandIdHasIndex(recs[i])) continue;
        std::string one; int nLive = 0, nRec = 0;
        for (std::set<std::string>::const_iterator l = live.begin(); l != live.end(); ++l) if (HandIdBase(*l) == recs[i]) { ++nLive; one = *l; }
        for (size_t j = 0; j < recs.size(); ++j) if (HandIdBase(recs[j]) == recs[i]) ++nRec;
        if (nLive != 0) out[i] = (nLive == 1 && nRec == 1) ? one : std::string();
    }
    return out;
}
/* 1 = who is in ids: its exact id (once or more), else an id without the index by rule 1 (WhoAt) */
inline bool WhoIn(const std::vector<std::string>& ids, const std::string& who)
{
    if (!who.empty() && std::find(ids.begin(), ids.end(), who) != ids.end()) return true;
    return WhoAt(ids, who) >= 0;
}
inline bool GdcScan(const char* data, size_t n, const std::string& src, GdcScanOut* out)
{
    out->chars.clear(); out->charsFull.clear(); out->items.clear(); out->noHandle = 0; out->squadRecs = 0;
    GdcCur c; c.p = (const unsigned char*)data; c.n = data ? n : 0; c.at = 0; c.bad = false;
    GdcI32(&c); GdcI32(&c);
    const int recs = GdcCount(&c, 40);
    if (c.bad) return false;
    static const int kWidth[7] = { 1, 4, 4, 12, 16, 0, 0 };   /* boolFields, floatFields, intFields, vectorFields, rotationFields, stringFields, fileFields */
    for (int r = 0; r < recs; ++r)
    {
        GdcI32(&c);
        const int type = GdcI32(&c);
        if (type == 0x1E) ++out->squadRecs;
        GdcI32(&c);
        GdcStr(&c, 0); GdcStr(&c, 0);
        GdcI32(&c);
        std::map<std::string, std::map<std::string, int> > hands;   /* prefix -> suffix -> value */
        for (int m = 0; m < 7; ++m)
        {
            const int cnt = GdcCount(&c, 4);
            for (int e = 0; e < cnt && !c.bad; ++e)
            {
                std::string k;
                GdcStr(&c, &k);
                if (kWidth[m] == 0) { GdcStr(&c, 0); continue; }
                const std::string::size_type hp = (m == 2) ? k.rfind("handle") : std::string::npos;
                if (hp != std::string::npos)
                {
                    const int v = GdcI32(&c);
                    hands[k.substr(0, hp)][k.substr(hp + 6)] = v;
                }
                else GdcSkip(&c, (size_t)kWidth[m]);
            }
            if (c.bad) return false;
        }
        const int lists = GdcCount(&c, 8);
        for (int l = 0; l < lists && !c.bad; ++l)
        {
            GdcStr(&c, 0);
            const int ne = GdcCount(&c, 16);
            for (int e = 0; e < ne && !c.bad; ++e) { GdcStr(&c, 0); GdcSkip(&c, 12); }
        }
        const int inst = GdcCount(&c, 40);
        for (int i = 0; i < inst && !c.bad; ++i)
        {
            GdcStr(&c, 0); GdcStr(&c, 0); GdcSkip(&c, 12); GdcSkip(&c, 16);
            const int ns = GdcCount(&c, 4);
            for (int s = 0; s < ns && !c.bad; ++s) GdcStr(&c, 0);
        }
        if (c.bad) return false;
        for (std::map<std::string, std::map<std::string, int> >::const_iterator h = hands.begin(); h != hands.end(); ++h)
        {
            const std::map<std::string, int>& f = h->second;
            std::map<std::string, int>::const_iterator s = f.find("S"), ty = f.find("TYPE");
            const bool own = h->first.empty();
            if (type == 0x24 && own) continue;   /* the character itself: below */
            if (s != f.end() && ty != f.end() && ty->second != 1) out->items.insert(HandId(s->second, ty->second));
        }
        if (type == 0x24)
        {
            std::map<std::string, std::map<std::string, int> >::const_iterator h = hands.find(std::string());
            const bool ok = h != hands.end() && h->second.count("S") != 0 && h->second.count("TYPE") != 0;
            std::string full;
            if (h != hands.end())
                for (std::map<std::string, int>::const_iterator f = h->second.begin(); f != h->second.end(); ++f)
                {
                    char b[32]; std::sprintf(b, "=%d;", f->second);
                    full += f->first + b;
                }
            if (ok)
            {   /* T-1575 F2495: the full id (serial, type, index); a hand written without its index keeps HandId */
                const std::map<std::string, int>::const_iterator hi = h->second.find("I");
                out->chars.push_back(HandIdOf(h->second.find("S")->second, h->second.find("TYPE")->second, hi != h->second.end(), hi != h->second.end() ? hi->second : 0));
            }
            else
            {
                ++out->noHandle;
                char b[24]; std::sprintf(b, "#%d", r);
                out->chars.push_back("?" + src + b);
            }
            out->charsFull.push_back(full.empty() ? std::string("-") : full);
        }
    }
    return !c.bad;
}

/* ONE CHARACTER OUT OF A SQUAD FILE (T-802): the copy the overlay loads for a squad a person left after the save.
   The layout (0x6BD220's writer; checked on 104 squad files copied from a save): the squad's 0x1E record holds an int
   field "char count" and ONE INSTANCE PER CHARACTER whose state list names that character's own records (its 0x24 main
   record, 0x43, its 0x29 inventory, 0x39, 0x19, 0x42); an inventory record's instances name its item records (the
   instance target). char count = the instance count = the number of 0x24 records.
   GdcSpans: every record's byte span, sid, own hand (a 0x24 record's, as GdcScan forms it), "char count", reference-list
   entries and instances (span, target, states). false = the bytes do not parse.
   GdcStripChar: drops the instance naming the person's 0x24 record, every record that instance names, every record those
   name as an instance target, state or list entry (transitively), and lowers "char count" by one; every other byte is
   copied unchanged. The result is scanned again (GdcScan): it must parse and hold the same characters less this one.
   Refused (out untouched) when anything does not fit: a record a kept record still names, a second character among the
   records to drop, a kept record holding the person's hand (any handle field, as GdcScan reads them), a "char count" that
   is not both the instance count and the 0x24 count, any layout but the verified one (one 0x1E record whose only field is
   "char count" and which has no reference list, and no byte after the records), or no character at all. The last person
   strips too: the copy's squad record then has char count 0 and no instance, every other byte of it unchanged - the shape
   the engine itself writes for a squad with nobody in it (its member loader makes no one from it). */
const int kStripOk = 0, kStripParse = 1, kStripNoChar = 2, kStripNoInstance = 3, kStripShared = 4, kStripCount = 5, kStripEmpty = 6, kStripCheck = 7,
          kStripHandRef = 8, kStripLayout = 9, kAddSidClash = 10, kAddPresent = 11;
inline const char* StripWhyName(int w)
{
    switch (w)
    {
    case kStripOk:         return "ok";
    case kStripParse:      return "parse";
    case kStripNoChar:     return "no-such-character";
    case kStripNoInstance: return "no-instance";
    case kStripShared:     return "shared-record";
    case kStripCount:      return "char-count";
    case kStripEmpty:      return "would-be-empty";
    case kStripCheck:      return "strip-selfcheck";
    case kStripHandRef:    return "hand-reference";
    case kStripLayout:     return "layout";
    case kAddSidClash:     return "record-name-clash";
    case kAddPresent:      return "already-present";
    default:               return "?";
    }
}
struct GdcInstSpan
{
    size_t                   from, to;
    std::string              name, target;   /* name: the entry's own name (the first string of the instance) */
    std::vector<std::string> states;
    GdcInstSpan() : from(0), to(0) {}
};
/* T-799 D2, THE RECORD'S MONEY: the int field a group's money rides in, inside its record's squad record (type 0x1E). It is the
   engine's own key for a squad's money in its state record (0x623690 writes it, 0x623BB0 reads it), so the state record store.cpp
   builds from a record's squad record (StateMake22 copies every field) hands it to the engine's own read. The engine writes no field
   of this name into a .platoon file; a record without it does not carry the money (never "0"). */
const char* const kRecMoneyKey = "money";
/* T-1385 (F1142 / F1143): THE RECORD'S PEOPLE ANCHOR - the vector field a sleeping squad's record carries in its squad record (type 0x1E): its
   sleeping object's RAW anchor (UnloadedPlatoon +0x80) at the moment of the save, and beside it kRecAnchorSpotKey: the sleeping spot
   (+0x64) read with it. The engine wakes a sleeping squad by moving its people by spot minus anchor (F456), and the people in the record's
   bytes stand around that anchor, not around the record's spot (the squad travelled on asleep). A game that wakes the record treating
   point W as where the record's people stand sets its anchor to anchor + (W - saved spot) (raidsq::AnchorPick), so its wake moves them
   by (its spot - W) + (saved spot - anchor): the engine's own wake of the writer's copy at the save, whatever the record's position says
   later (T-1385 fold 1: the record's position moves to the sleeping spot later - PublishSleepingPositions - and a value relative to it
   shifted every later wake). The engine writes no vector field into a squad record (the verified layout: "char count" only), so an older
   record has neither field - never read as 0,0,0. */
const char* const kRecAnchorKey = "people anchor";
const char* const kRecAnchorSpotKey = "people anchor spot";
/* T-1429 s17 (uidkeep.h): THE MEMBERS' IDENTITY NUMBERS - one string field of the squad record (type 0x1E) listing each
   member's engine handle, its uid and, when known, its dialogue lock key (uidkeep::Encode's text - the key part is optional, so a list
   without it reads as before), put in at each write of the record and taken out after it, as the anchor is.
   The engine writes no string field of this name, so an older record has none. */
const char* const kRecUidKeepKey = "mp uid keep";
/* T-1557 (slaveblock.h): THE SLAVE BLOCK - one string field of the squad record (type 0x1E) listing each slave member's handle, slave
   state, chained mark and owner key (slaveblk::Encode's text), put in at each write of the record and taken out after it, as the uid list is.
   The engine writes no string field of this name, so an older record has none. slaveblk::kRecSlaveKey holds the same name. */
const char* const kRecSlaveBlockKey = "mp slaves";
/* T-1590 piece 2 (b) (hometownrec.h): THE SQUAD'S HOME TOWN - one string field of the squad record (type 0x1E): the town population
   id (townpop.h) of the squad's home town, put in at each write of the record and taken out after it, as the slave block is.
   The engine writes no string field of this name, so an older record has none. */
const char* const kRecHomeTownKey = "mp hometown";
/* and beside it, when that home is a camp or nest of the world's list: the camp's own list key (campwire.h CampKey, the kind and the spot).
   The id above holds the kind and the area square only, and two camps of one kind can stand in one square. Put in and taken out with it;
   a record without it names its camp by the id alone. */
const char* const kRecHomeCampKey = "mp hometown camp";
/* and, when that home is a town of the engine's list: its placed key (townverwire.h TvKey: the town's own record and its spot), the same on
   every game and in every session. The id above names the record the town showed when it was written, and several towns share a record.
   Put in and taken out with it; a record without it names its town by the id alone. */
const char* const kRecHomePlaceKey = "mp hometown place";
/* T-1575 (thief marks, ownreg.h EncodePairs): THE ROBBED PEOPLE OF THE SQUAD'S STOLEN MARKS - one string field of the squad record (type
   0x1E) listing, for every stolen mark its members' items carry whose robbed body the plugin knows by uid, the mark's five hand words and
   that uid ("v1;" text), put in at each own write of the record beside the uid list and read when the records are taken before a load.
   The engine writes no string field of this name, so an older record has none (its marks load as before). */
const char* const kRecThiefMarksKey = "mp thief marks";
/* THE SQUAD'S FORMER MEMBERS (uidkeep.h FormerForWrite): one string field of an own squad record (type 0x1E) in the uid list's text form
   (uidkeep::Encode) - the handle each person had in this squad when he left it, and his uid - put in at each own write of the record beside
   the uid list and read when the records are taken before a load (RosterLoadsElsewhere). The engine writes no string field of this name,
   so an older record has none. */
const char* const kRecFormerKey = "mp former members";
/* the person holder field (src/common/personholder.h Stamp): present only in a squad record with a member who has a holder row or an
   unanswered transfer, or with a kept copy of somebody who left */
const char* const kRecHolderKey = "mp holder";
/* THE SQUAD'S CAPTORS (captormem.h Encode): one string field of the squad record (type 0x1E) naming, by world slot, the players that
   the squad's people remember as their captor - put in at each write of the record and taken out after it, as the uid list is. The
   engine writes no string field of this name, so a record without it says nothing. */
const char* const kRecCaptorsKey = "mp captors";
/* T-1429 s10 (F1433, design A): THE RECORD'S SQUAD SETTINGS - six fields a group's record carries in its squad record (type 0x1E) under
   the ENGINE'S OWN keys and kinds, read LIVE off the group (Platoon) at the record's write and taken out after it as its money is
   (recsettings.h). The state record store.cpp CreateUnknownSquad builds from a record's squad record (StateMake22 copies every field)
   hands them to the engine's own squad load (0x7EC550), which sets them before the squad's people are built. Save 0x372DB0 / load
   0x7EC550 (build/decomp_372db0.txt, decomp_7ec550.txt):
     "sqt"                    int    Platoon +0xA8, the squad type (save :260-262 writes (int)+0xA8; load :308-310 hands it to the setter 0x9C35E0)
     "basetown"               string Platoon +0xE0, the base town: its GameData stringID (+0x58), "" for none (save :206-216); the load
                                     (:334-337) looks the stringID up among the TOWN records (gamedata lookup, type 0xD) - a static
                                     record of the game's data, so the same id names the same town in every game; "" or an id the
                                     game does not know leaves +0xE0 empty
     "is resident"            bool   Platoon +0x116 (save :161-163; load :393-395)
     "imprisoned"             bool   Platoon +0x1F1 (save :198-200; load :299-301)
     "squad index"            int    Platoon +0x1F2, a short (save :429-431; load :416-435 takes it ONLY when the key is there)
     "inventory refresh time" float  Platoon +0x1F8, a double (save :448-452 and load :443-455 only for a squad whose template's
                                     "is trader" is set; written here for every group, the load reads it only for a trader)
   The engine writes none of them into a .platoon file's squad record (the verified layout: "char count" only), so a record without
   them is an older record (or one written where the group could not be read) and builds as before. */
const char* const kRecSetTypeKey = "sqt";
const char* const kRecSetTownKey = "basetown";
const char* const kRecSetResidentKey = "is resident";
const char* const kRecSetPrisonKey = "imprisoned";
const char* const kRecSetIndexKey = "squad index";
const char* const kRecSetRestockKey = "inventory refresh time";
const int kRecSetType = 1, kRecSetTown = 2, kRecSetResident = 4, kRecSetPrison = 8, kRecSetIndex = 16, kRecSetRestock = 32, kRecSetAll = 63;
/* a group's settings: has = which of the six are there (kRecSet* bits); the values of the others are 0 / "" */
struct RecSettings
{
    int         has, type, resident, prison, index;
    float       restock;
    std::string town;
    RecSettings() : has(0), type(0), resident(0), prison(0), index(0), restock(0.0f) {}
};
/* how many of the six a mask holds (each is one field of the squad record) */
inline int RecSetCount(int has)
{
    int n = 0;
    for (int b = 1; b <= kRecSetRestock; b <<= 1) if ((has & b) != 0) ++n;
    return n;
}
/* 1 = the same fields with the same values */
/* T-1429 s10 log fold (F1438 / F1443): the verdict on a group built from a record - the settings the record carried (rec) against the
   ones read off the group after the engine's load (got): "same" when every field the record carried reads back with its value;
   "DIFFERS(<field>,...)" naming each that does not (a field the record carried that the group's read lacks counts as differing);
   "DIFFERS(unread)" when the group could not be read; "norecord" when the record carried none of the six (nothing to judge). Fields
   the record does not carry are not judged (the engine keeps its own value). Exact compare, the restock too (the load reads the
   record's float into a double, so a carried value comes back exact). */
inline std::string RecSetVerdict(const RecSettings& rec, const RecSettings& got)
{
    if (rec.has == 0) return "norecord";
    if (got.has == 0) return "DIFFERS(unread)";
    std::string d;
    const int h = rec.has, g = got.has;
    if ((h & kRecSetType) != 0 && ((g & kRecSetType) == 0 || rec.type != got.type)) d += ",type";
    if ((h & kRecSetTown) != 0 && ((g & kRecSetTown) == 0 || rec.town != got.town)) d += ",basetown";
    if ((h & kRecSetResident) != 0 && ((g & kRecSetResident) == 0 || rec.resident != got.resident)) d += ",resident";
    if ((h & kRecSetPrison) != 0 && ((g & kRecSetPrison) == 0 || rec.prison != got.prison)) d += ",imprisoned";
    if ((h & kRecSetIndex) != 0 && ((g & kRecSetIndex) == 0 || rec.index != got.index)) d += ",squadIndex";
    if ((h & kRecSetRestock) != 0 && ((g & kRecSetRestock) == 0 || rec.restock != got.restock)) d += ",restock";
    return d.empty() ? std::string("same") : "DIFFERS(" + d.substr(1) + ")";
}
inline int RecSetSame(const RecSettings& a, const RecSettings& b)
{
    if (a.has != b.has) return 0;
    if ((a.has & kRecSetType) != 0 && a.type != b.type) return 0;
    if ((a.has & kRecSetTown) != 0 && a.town != b.town) return 0;
    if ((a.has & kRecSetResident) != 0 && a.resident != b.resident) return 0;
    if ((a.has & kRecSetPrison) != 0 && a.prison != b.prison) return 0;
    if ((a.has & kRecSetIndex) != 0 && a.index != b.index) return 0;
    if ((a.has & kRecSetRestock) != 0 && a.restock != b.restock) return 0;
    return 1;
}
struct GdcRecSpan
{
    size_t                   from, to, instCountAt, charCountAt;
    int                      type, charCount;
    bool                     hasCharCount;
    std::string              charName;   /* a 0x24 record's string field "name" - the person's name; empty = no such field */
    std::string              sid, hand;   /* hand: a 0x24 record's own id (GdcScan's id: serial, type and index - T-1575 F2495), else empty */
    std::vector<std::string> listRefs;
    std::vector<std::string> handIds;   /* every whole hand in the record's int fields, any prefix (GdcScan's rule), as HandIdOf (T-1575 F2495: with the index) */
    std::vector<GdcInstSpan> inst;
    int                      fields, lists;   /* how many fields (all seven kinds) and reference lists the record has */
    bool                     hasMoney;   /* the record holds kRecMoneyKey (T-799 D2) - money its value */
    int                      money;
    int                      dead;   /* T-1318 a4 fold 2: the record's bool field "dead" (a 0x39 medical record's - worldstate.cpp WsMemberDeadPod's field): 1 true, 0 false, -1 no such field */
    bool                     hasAnchor;   /* T-1385: the record holds the vector field kRecAnchorKey - anchor its value */
    float                    anchor[3];
    bool                     hasAnchorSpot;   /* T-1385 fold 1: the record holds the vector field kRecAnchorSpotKey - anchorSpot its value */
    float                    anchorSpot[3];
    RecSettings              set;   /* T-1429 s10: the settings fields among the record's (set.has: which, each at the engine's kind) */
    bool                     hasUidKeep;   /* T-1429 s17: the record holds the string field kRecUidKeepKey - uidKeep its text */
    bool                     hasSlaves;   /* T-1557: the record holds the string field kRecSlaveBlockKey - slaves its text */
    std::string              slaves;
    bool                     hasHomeTown;   /* T-1590 piece 2 (b): the record holds the string field kRecHomeTownKey - homeTown its text */
    std::string              homeTown;
    bool                     hasHomeCamp;   /* the record holds the string field kRecHomeCampKey - homeCamp its text */
    std::string              homeCamp;
    bool                     hasHomePlace;   /* the record holds the string field kRecHomePlaceKey - homePlace its text */
    std::string              homePlace;
    bool                     hasThief;   /* T-1575 thief marks: the record holds the string field kRecThiefMarksKey - thief its text */
    std::string              thief;
    bool                     hasFormer;   /* the record holds the string field kRecFormerKey - former its text */
    std::string              former;
    bool                     hasHolder;   /* the record holds the string field kRecHolderKey - holder its text */
    std::string              holder;
    bool                     hasCaptors;   /* the record holds the string field kRecCaptorsKey - captors its text */
    std::string              captors;
    std::string              uidKeep;
    size_t                   uidKeepAt;   /* the offset of the field's value (its int32 length, then its bytes) */
    size_t                   handSAt, handIAt;   /* T-1629 TEST-ONLY lever squadrec plant: the offsets of the record's own "handleS" / "handleI" values (0 = not there) */
    GdcRecSpan() : hasUidKeep(false), uidKeepAt(0), handSAt(0), handIAt(0), hasSlaves(false), hasHomeTown(false), hasHomeCamp(false), hasHomePlace(false), hasThief(false), hasFormer(false), hasHolder(false), hasCaptors(false), from(0), to(0), instCountAt(0), charCountAt(0), type(0), charCount(0), hasCharCount(false), fields(0), lists(0), hasMoney(false), money(0), dead(-1), hasAnchor(false), hasAnchorSpot(false)
    { anchor[0] = anchor[1] = anchor[2] = 0.0f; anchorSpot[0] = anchorSpot[1] = anchorSpot[2] = 0.0f; }
};
/* T-1385: three little-endian floats at p (a vector field's value) */
inline void GdcVec3At(const unsigned char* p, float* out)
{
    for (int a = 0; a < 3; ++a)
    {
        const unsigned int u = (unsigned int)p[4 * a] | ((unsigned int)p[4 * a + 1] << 8) | ((unsigned int)p[4 * a + 2] << 16) | ((unsigned int)p[4 * a + 3] << 24);
        std::memcpy(&out[a], &u, 4);
    }
}
/* T-1429 s10: one little-endian float at p (a float field's value) */
inline float GdcF32At(const unsigned char* p)
{
    const unsigned int u = (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
    float f = 0.0f;
    std::memcpy(&f, &u, 4);
    return f;
}
inline void GdcPutI32(std::vector<char>* v, int x)
{
    const unsigned int u = (unsigned int)x;
    v->push_back((char)(u & 0xFFu)); v->push_back((char)((u >> 8) & 0xFFu)); v->push_back((char)((u >> 16) & 0xFFu)); v->push_back((char)((u >> 24) & 0xFFu));
}
inline bool GdcSpans(const char* data, size_t n, size_t* recsEnd, std::vector<GdcRecSpan>* out)
{
    out->clear();
    GdcCur c; c.p = (const unsigned char*)data; c.n = data ? n : 0; c.at = 0; c.bad = false;
    GdcI32(&c); GdcI32(&c);
    const int recs = GdcCount(&c, 40);
    if (c.bad) return false;
    static const int kWidth[7] = { 1, 4, 4, 12, 16, 0, 0 };   /* as GdcScan */
    for (int r = 0; r < recs; ++r)
    {
        GdcRecSpan s;
        s.from = c.at;
        GdcI32(&c);
        s.type = GdcI32(&c);
        GdcI32(&c);
        GdcStr(&c, 0); GdcStr(&c, &s.sid);
        GdcI32(&c);
        int hs = 0, ht = 0, hidx = 0;
        bool haveS = false, haveT = false, haveI = false;
        std::map<std::string, std::map<std::string, int> > hands;   /* prefix -> suffix -> value */
        for (int m = 0; m < 7; ++m)
        {
            const int cnt = GdcCount(&c, 4);
            if (!c.bad) s.fields += cnt;
            for (int e = 0; e < cnt && !c.bad; ++e)
            {
                std::string k;
                GdcStr(&c, &k);
                if (kWidth[m] == 0)
                {
                    if (m == 5 && k == kRecSetTownKey && !c.bad) { GdcStr(&c, &s.set.town); if (!c.bad) s.set.has |= kRecSetTown; }   /* T-1429 s10: the base town's stringID */
                    else if (m == 5 && k == kRecUidKeepKey && !c.bad) { s.uidKeepAt = c.at; GdcStr(&c, &s.uidKeep); if (!c.bad) s.hasUidKeep = true; }   /* T-1429 s17: the members' identity numbers (uidKeepAt: its length's offset) */
                    else if (m == 5 && k == kRecSlaveBlockKey && !c.bad) { GdcStr(&c, &s.slaves); if (!c.bad) s.hasSlaves = true; }   /* T-1557: the slave block (slaveblock.h) */
                    else if (m == 5 && k == kRecHomeTownKey && !c.bad) { GdcStr(&c, &s.homeTown); if (!c.bad) s.hasHomeTown = true; }   /* T-1590 piece 2 (b): the home town's key (hometownrec.h) */
                    else if (m == 5 && k == kRecHomeCampKey && !c.bad) { GdcStr(&c, &s.homeCamp); if (!c.bad) s.hasHomeCamp = true; }   /* the home camp's own list key */
                    else if (m == 5 && k == kRecHomePlaceKey && !c.bad) { GdcStr(&c, &s.homePlace); if (!c.bad) s.hasHomePlace = true; }   /* the home town's placed key */
                    else if (m == 5 && k == kRecThiefMarksKey && !c.bad) { GdcStr(&c, &s.thief); if (!c.bad) s.hasThief = true; }   /* T-1575 thief marks: (hand words -> uid) of the squad's stolen marks (ownreg.h) */
                    else if (m == 5 && s.type == 0x24 && k == "name" && !c.bad) GdcStr(&c, &s.charName);
                    else if (m == 5 && k == kRecFormerKey && !c.bad) { GdcStr(&c, &s.former); if (!c.bad) s.hasFormer = true; }   /* the squad's former members (uidkeep.h FormerForWrite) */
                    else if (m == 5 && k == kRecHolderKey && !c.bad) { GdcStr(&c, &s.holder); if (!c.bad) s.hasHolder = true; }   /* who its members belong to (personholder.h) */
                    else if (m == 5 && k == kRecCaptorsKey && !c.bad) { GdcStr(&c, &s.captors); if (!c.bad) s.hasCaptors = true; }   /* the players its people remember as their captor (captormem.h) */
                    else GdcStr(&c, 0);
                    continue;
                }
                if (m == 0 && k == "dead" && !c.bad && c.at < c.n) s.dead = c.p[c.at] != 0 ? 1 : 0;   /* T-1318 a4 fold 2: read in place, skipped below */
                if (m == 0 && k == kRecSetResidentKey && !c.bad && c.at < c.n) { s.set.resident = c.p[c.at] != 0 ? 1 : 0; s.set.has |= kRecSetResident; }   /* T-1429 s10: read in place, skipped below */
                if (m == 0 && k == kRecSetPrisonKey && !c.bad && c.at < c.n) { s.set.prison = c.p[c.at] != 0 ? 1 : 0; s.set.has |= kRecSetPrison; }
                if (m == 1 && k == kRecSetRestockKey && !c.bad && c.at + 4 <= c.n) { s.set.restock = GdcF32At(c.p + c.at); s.set.has |= kRecSetRestock; }
                if (m == 3 && k == kRecAnchorKey && !c.bad && c.at + 12 <= c.n) { GdcVec3At(c.p + c.at, s.anchor); s.hasAnchor = true; }   /* T-1385: the people anchor, read in place (skipped below) */
                if (m == 3 && k == kRecAnchorSpotKey && !c.bad && c.at + 12 <= c.n) { GdcVec3At(c.p + c.at, s.anchorSpot); s.hasAnchorSpot = true; }   /* T-1385 fold 1: the spot read with it */
                if (m != 2) { GdcSkip(&c, (size_t)kWidth[m]); continue; }
                const size_t at = c.at;
                const int v = GdcI32(&c);
                if (c.bad) break;
                if (k == "char count") { s.hasCharCount = true; s.charCountAt = at; s.charCount = v; }
                if (k == kRecMoneyKey) { s.hasMoney = true; s.money = v; }
                if (k == kRecSetTypeKey) { s.set.type = v; s.set.has |= kRecSetType; }   /* T-1429 s10 */
                if (k == kRecSetIndexKey) { s.set.index = v; s.set.has |= kRecSetIndex; }
                const std::string::size_type hp = k.rfind("handle");
                if (hp != std::string::npos) hands[k.substr(0, hp)][k.substr(hp + 6)] = v;
                if (k.rfind("handle") == 0)   /* the record's own hand: no prefix (GdcScan's rule) */
                {
                    const std::string suf = k.substr(6);
                    if (suf == "S") { hs = v; haveS = true; s.handSAt = at; }
                    else if (suf == "I") { hidx = v; haveI = true; s.handIAt = at; }   /* T-1575 F2495: the index is part of the person's id */
                    else if (suf == "TYPE") { ht = v; haveT = true; }
                }
            }
            if (c.bad) return false;
        }
        if (s.type == 0x24 && haveS && haveT) s.hand = HandIdOf(hs, ht, haveI, hidx);   /* T-1575 F2495: the full id (GdcScan's chars) */
        for (std::map<std::string, std::map<std::string, int> >::const_iterator h = hands.begin(); h != hands.end(); ++h)
        {
            std::map<std::string, int>::const_iterator hS = h->second.find("S"), hT = h->second.find("TYPE");
            const std::map<std::string, int>::const_iterator hI = h->second.find("I");
            if (hS != h->second.end() && hT != h->second.end()) s.handIds.push_back(HandIdOf(hS->second, hT->second, hI != h->second.end(), hI != h->second.end() ? hI->second : 0));   /* T-1575 F2495: full ids */
        }
        const int lists = GdcCount(&c, 8);
        if (!c.bad) s.lists = lists;
        for (int l = 0; l < lists && !c.bad; ++l)
        {
            GdcStr(&c, 0);
            const int ne = GdcCount(&c, 16);
            for (int e = 0; e < ne && !c.bad; ++e)
            {
                std::string ref;
                GdcStr(&c, &ref); GdcSkip(&c, 12);
                if (!c.bad) s.listRefs.push_back(ref);
            }
        }
        if (c.bad) return false;
        s.instCountAt = c.at;
        const int inst = GdcCount(&c, 40);
        for (int i = 0; i < inst && !c.bad; ++i)
        {
            GdcInstSpan is;
            is.from = c.at;
            GdcStr(&c, &is.name); GdcStr(&c, &is.target); GdcSkip(&c, 12); GdcSkip(&c, 16);
            const int ns = GdcCount(&c, 4);
            for (int k = 0; k < ns && !c.bad; ++k)
            {
                std::string st;
                GdcStr(&c, &st);
                if (!c.bad) is.states.push_back(st);
            }
            is.to = c.at;
            s.inst.push_back(is);
        }
        if (c.bad) return false;
        s.to = c.at;
        out->push_back(s);
    }
    *recsEnd = c.at;
    return !c.bad;
}
/* T-1318 a4 fold 2 (re-check LOW-B): each 0x24 record's death, in record order (as SleepersHandsRead lists their hands), from the bytes the
   engine holds: the squad record's (0x1E) instance naming the 0x24 record among its states names the person's own records, its 0x39
   medical record among them; that record's "dead" field 1 -> 1 (a corpse); "dead" false or no such field -> 0 (alive - the engine's own
   load reads it so, WsMemberDeadPod); not readable -> -1: a 0x24 record with no name, no instance or more than one naming it, or no 0x39
   record (or two) among its states. */
inline void GdcCharDeadOf(const std::vector<GdcRecSpan>& rs, std::vector<int>* out)
{
    out->clear();
    std::map<std::string, size_t> bySid;
    std::set<std::string> twice;
    for (size_t i = 0; i < rs.size(); ++i)
    {
        if (rs[i].sid.empty()) continue;
        if (bySid.count(rs[i].sid) != 0) twice.insert(rs[i].sid); else bySid[rs[i].sid] = i;
    }
    for (size_t i = 0; i < rs.size(); ++i)
    {
        if (rs[i].type != 0x24) continue;
        int d = -1;
        if (!rs[i].sid.empty() && twice.count(rs[i].sid) == 0)
        {
            int hits = 0; const GdcInstSpan* own = 0;
            for (size_t r = 0; r < rs.size(); ++r)
            {
                if (rs[r].type != 0x1E) continue;
                for (size_t k = 0; k < rs[r].inst.size(); ++k)
                    for (size_t j = 0; j < rs[r].inst[k].states.size(); ++j)
                        if (rs[r].inst[k].states[j] == rs[i].sid) { ++hits; own = &rs[r].inst[k]; }
            }
            if (hits == 1 && own != 0)
            {
                int med = 0; size_t at = 0;
                for (size_t j = 0; j < own->states.size(); ++j)
                {
                    const std::map<std::string, size_t>::const_iterator f = bySid.find(own->states[j]);
                    if (f == bySid.end() || twice.count(own->states[j]) != 0 || rs[f->second].type != 0x39) continue;
                    ++med; at = f->second;
                }
                if (med == 1) d = rs[at].dead == 1 ? 1 : 0;
            }
        }
        out->push_back(d);
    }
}
/* is list entry x's person stored dead in a squad file (GdcCharDeadOf)? 1 a corpse, 0 alive, -1 not known: the bytes or his death do not read, the
   file holds none or two people of his serial + type, or the one it holds has another index than x */
inline int RecordEntryDead(const char* data, size_t n, const uidkeep::Entry& x)
{
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return -1;
    std::vector<int> dead;
    GdcCharDeadOf(rs, &dead);
    const std::string base = HandId((int)x.serial, (int)x.type);
    int hits = 0, d = -1;
    for (size_t i = 0, c = 0; i < rs.size(); ++i)
    {
        if (rs[i].type != 0x24) continue;
        const size_t at = c++;
        if (rs[i].hand.empty() || HandIdBase(rs[i].hand) != base) continue;
        ++hits;
        d = (x.hasIndex != 0 && HandIdHasIndex(rs[i].hand) && rs[i].hand != EntryHandId(x)) || at >= dead.size() ? -1 : dead[at];
    }
    return hits == 1 ? d : -1;
}
/* T-1586 (T3452) review fold 1: EACH CHARACTER'S TEMPLATE AS A SQUAD FILE NAMES IT. The engine writes no template record for a character
   (Character::serialise 0x627610); the squad record's (0x1E) instance naming the character's own records among its states carries the
   template's stringID as its target (0x6c2af0: the placement entry's refID from the template's stringID). *out: per 0x24 record's own id
   (its hand, as GdcScan forms it) the target of the one instance naming that record's sid; a hand met twice, a record with no hand or no
   sid, and a record no instance or two instances name are left out. false = the bytes do not parse. */
inline bool GdcCharTemplates(const char* data, size_t n, std::map<std::string, std::string>* out)
{
    out->clear();
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return false;
    std::set<std::string> twice;
    for (size_t i = 0; i < rs.size(); ++i)
    {
        if (rs[i].type != 0x24 || rs[i].hand.empty() || rs[i].sid.empty()) continue;
        if (twice.count(rs[i].hand) != 0) continue;
        if (out->count(rs[i].hand) != 0) { out->erase(rs[i].hand); twice.insert(rs[i].hand); continue; }
        int hits = 0; std::string target;
        for (size_t r = 0; r < rs.size(); ++r)
        {
            if (rs[r].type != 0x1E) continue;
            for (size_t k = 0; k < rs[r].inst.size(); ++k)
                for (size_t j = 0; j < rs[r].inst[k].states.size(); ++j)
                    if (rs[r].inst[k].states[j] == rs[i].sid) { ++hits; target = rs[r].inst[k].target; }
        }
        if (hits == 1 && !target.empty()) (*out)[rs[i].hand] = target;
    }
    return true;
}
/* each character's name as its 0x24 record carries it, by hand (as GdcCharTemplates); a hand met twice, a record with no hand and one with
   no name are left out. false = the bytes do not parse. */
inline bool GdcCharNames(const char* data, size_t n, std::map<std::string, std::string>* out)
{
    out->clear();
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return false;
    std::map<std::string, int> met;
    for (size_t i = 0; i < rs.size(); ++i) if (rs[i].type == 0x24 && !rs[i].hand.empty()) ++met[rs[i].hand];
    for (size_t i = 0; i < rs.size(); ++i)
        if (rs[i].type == 0x24 && !rs[i].charName.empty() && !rs[i].hand.empty() && met[rs[i].hand] == 1) (*out)[rs[i].hand] = rs[i].charName;
    return true;
}
/* does a squad file hold a LIVING person of template sid (a named character's own id), or of a race look-alike of it, which a bring-back is
   often made on? 1 yes, 0 no (nobody of it, or a corpse), -1 the bytes
   or that person's death do not read */
inline int GdcTemplateLives(const char* data, size_t n, const std::string& sid)
{
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return -1;
    std::vector<int> dead;
    GdcCharDeadOf(rs, &dead);
    const std::string want = spimport::TemplateOfRaceCopy(sid);
    int r = 0;
    size_t at = 0;
    for (size_t i = 0; i < rs.size(); ++i)
    {
        if (rs[i].type != 0x24) continue;
        const int d = at < dead.size() ? dead[at] : -1;
        ++at;
        if (rs[i].sid.empty()) continue;
        bool his = false;
        for (size_t q = 0; q < rs.size() && !his; ++q)
        {
            if (rs[q].type != 0x1E) continue;
            for (size_t k = 0; k < rs[q].inst.size() && !his; ++k)
                if (spimport::TemplateOfRaceCopy(rs[q].inst[k].target) == want && std::find(rs[q].inst[k].states.begin(), rs[q].inst[k].states.end(), rs[i].sid) != rs[q].inst[k].states.end()) his = true;
        }
        if (!his) continue;
        if (d == 0) return 1;
        if (d < 0) r = -1;
    }
    return r;
}
/* the people of a squad file who are not known dead: hand serial and character template (the target of the squad record's instance naming the
   person's record). A person whose hand or template does not read is left out. false = the bytes do not parse */
inline bool GdcLivingKinds(const char* data, size_t n, std::vector<std::pair<int, std::string> >* out)
{
    out->clear();
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return false;
    std::vector<int> dead;
    GdcCharDeadOf(rs, &dead);
    size_t at = 0;
    for (size_t i = 0; i < rs.size(); ++i)
    {
        if (rs[i].type != 0x24) continue;
        const int d = at < dead.size() ? dead[at] : -1;
        ++at;
        int s = 0;
        if (d == 1 || rs[i].sid.empty() || std::sscanf(rs[i].hand.c_str(), "S=%d;", &s) != 1) continue;
        for (size_t q = 0; q < rs.size(); ++q)
        {
            if (rs[q].type != 0x1E) continue;
            for (size_t k = 0; k < rs[q].inst.size(); ++k)
                if (!rs[q].inst[k].target.empty() && std::find(rs[q].inst[k].states.begin(), rs[q].inst[k].states.end(), rs[i].sid) != rs[q].inst[k].states.end())
                    out->push_back(std::make_pair(s, rs[q].inst[k].target));
        }
    }
    return true;
}
/* T-1616: WHERE A SAVED PERSON SITS. A person record (type 0x24, Character::serialise 0x627610) carries the int field "in something"
   (2 = inside a cage, F2623) and the hand of what it is in as five int fields "in whatTYPE" / "in whatC" / "in whatCS" / "in whatI" /
   "in whatS" (decomp_627610:330-340), written as signed ints. GdcInPlaces: every 0x24 record's place, in record order (cagerec.h
   CageSavedInCage / CageHandOfSaved judge it). false = the bytes do not parse. */
struct GdcInPlace { int inSomething; int haveWhat; int what[5]; };   /* haveWhat 1 = all five "in what" fields read; what: TYPE, C, CS, I, S */
inline bool GdcInPlaceAt(const char* data, size_t n, size_t from, GdcInPlace* out)
{
    out->inSomething = 0; out->haveWhat = 0;
    for (int i = 0; i < 5; ++i) out->what[i] = 0;
    GdcCur c; c.p = (const unsigned char*)data; c.n = data ? n : 0; c.at = from; c.bad = false;
    GdcI32(&c); GdcI32(&c); GdcI32(&c);
    GdcStr(&c, 0); GdcStr(&c, 0);
    GdcI32(&c);
    static const int kWidth[7] = { 1, 4, 4, 12, 16, 0, 0 };   /* as GdcSpans */
    static const char* const kWhat[5] = { "in whatTYPE", "in whatC", "in whatCS", "in whatI", "in whatS" };
    int have = 0;
    for (int m = 0; m < 7 && !c.bad; ++m)
    {
        const int cnt = GdcCount(&c, 4);
        for (int e = 0; e < cnt && !c.bad; ++e)
        {
            std::string k;
            GdcStr(&c, &k);
            if (kWidth[m] == 0) { GdcStr(&c, 0); continue; }
            if (m != 2) { GdcSkip(&c, (size_t)kWidth[m]); continue; }
            const int v = GdcI32(&c);
            if (c.bad) break;
            if (k == "in something") out->inSomething = v;
            for (int w = 0; w < 5; ++w) if (k == kWhat[w]) { out->what[w] = v; have |= (1 << w); }
        }
    }
    if (c.bad) return false;
    out->haveWhat = (have == 31) ? 1 : 0;
    return true;
}
inline bool GdcInPlaces(const char* data, size_t n, std::vector<GdcInPlace>* out)
{
    out->clear();
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return false;
    for (size_t i = 0; i < rs.size(); ++i)
    {
        if (rs[i].type != 0x24) continue;
        GdcInPlace p;
        if (!GdcInPlaceAt(data, n, rs[i].from, &p)) return false;
        out->push_back(p);
    }
    return true;
}
/* T-799 D2: the money a record file carries - kRecMoneyCarried (*money its value, 0 included), kRecMoneyNone (an older record: the
   squad record has no kRecMoneyKey - never read as 0), kRecMoneyUnread (the bytes do not parse, or not exactly one squad record). */
const int kRecMoneyUnread = -1, kRecMoneyNone = 0, kRecMoneyCarried = 1;
inline int RecordMoneyOf(const char* data, size_t n, int* money)
{
    *money = 0;
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return kRecMoneyUnread;
    size_t at = 0;
    int squads = 0;
    for (size_t i = 0; i < rs.size(); ++i) if (rs[i].type == 0x1E) { ++squads; at = i; }
    if (squads != 1) return kRecMoneyUnread;
    if (!rs[at].hasMoney) return kRecMoneyNone;
    *money = rs[at].money;
    return kRecMoneyCarried;
}
/* T-1590 piece 2 (b), review HT-H1: the home town's key (kRecHomeTownKey) a record file's squad record carries, for a LOAD-OVERRIDE -
   kRecHomeTownCarried (*key its text), kRecHomeTownNone (no field), kRecHomeTownUnread (the bytes do not parse, or not exactly one
   squad record). *camp, when asked for: the home camp's own list key; *place: the home town's placed key ("" none carried) */
const int kRecHomeTownUnread = -1, kRecHomeTownNone = 0, kRecHomeTownCarried = 1;
inline int RecordHomeTownOf(const char* data, size_t n, std::string* key, std::string* camp = 0, std::string* place = 0)
{
    key->clear();
    if (camp != 0) camp->clear();
    if (place != 0) place->clear();
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return kRecHomeTownUnread;
    size_t at = 0;
    int squads = 0;
    for (size_t i = 0; i < rs.size(); ++i) if (rs[i].type == 0x1E) { ++squads; at = i; }
    if (squads != 1) return kRecHomeTownUnread;
    if (!rs[at].hasHomeTown) return kRecHomeTownNone;
    *key = rs[at].homeTown;
    if (camp != 0 && rs[at].hasHomeCamp) *camp = rs[at].homeCamp;
    if (place != 0 && rs[at].hasHomePlace) *place = rs[at].homePlace;
    return kRecHomeTownCarried;
}
/* T-1385: the people anchor a record file carries - kRecAnchorCarried (a[] the raw anchor, spot[] the sleeping spot read with it - both
   fields there, no NaN), kRecAnchorNone (an older record, or one written where the anchor could not be read: the squad record has neither
   field, or its anchor is exactly 0,0,0 - an empty squad's, never set - a[] and spot[] untouched), kRecAnchorUnread (the bytes do not parse,
   not exactly one squad record, only one of the two fields, or a NaN) */
const int kRecAnchorUnread = -1, kRecAnchorNone = 0, kRecAnchorCarried = 1;
inline int RecordAnchorOf(const char* data, size_t n, float* a, float* spot)
{
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return kRecAnchorUnread;
    size_t at = 0;
    int squads = 0;
    for (size_t i = 0; i < rs.size(); ++i) if (rs[i].type == 0x1E) { ++squads; at = i; }
    if (squads != 1) return kRecAnchorUnread;
    const GdcRecSpan& o = rs[at];
    if (!o.hasAnchor && !o.hasAnchorSpot) return kRecAnchorNone;
    if (!o.hasAnchor || !o.hasAnchorSpot) return kRecAnchorUnread;   /* half a pair is no anchor */
    for (int i = 0; i < 3; ++i) if (o.anchor[i] != o.anchor[i] || o.anchorSpot[i] != o.anchorSpot[i]) return kRecAnchorUnread;   /* a NaN is no point */
    if (o.anchor[0] == 0.0f && o.anchor[1] == 0.0f && o.anchor[2] == 0.0f) return kRecAnchorNone;   /* T-1385 fold 3 (T2485): an empty squad's +0x80 is never set - 0,0,0 is no anchor (records written so before the fix) */
    for (int i = 0; i < 3; ++i) { a[i] = o.anchor[i]; spot[i] = o.anchorSpot[i]; }
    return kRecAnchorCarried;
}
/* T-1429 s17: the members' identity numbers a record file carries - kRecUidKeepCarried (*text the field's text, uidkeep::Decode's
   input), kRecUidKeepNone (no such field: an older record, or one written with nobody numbered; *text empty), kRecUidKeepUnread (the bytes
   do not parse, or not exactly one squad record). *captors, when asked for: the captors' text beside it (kRecCaptorsKey; "" none, whatever
   the answer about the list) */
const int kRecUidKeepUnread = -1, kRecUidKeepNone = 0, kRecUidKeepCarried = 1;
inline int RecordUidKeepOf(const char* data, size_t n, std::string* text, std::string* captors = 0)
{
    text->clear();
    if (captors != 0) captors->clear();
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return kRecUidKeepUnread;
    size_t at = 0;
    int squads = 0;
    for (size_t i = 0; i < rs.size(); ++i) if (rs[i].type == 0x1E) { ++squads; at = i; }
    if (squads != 1) return kRecUidKeepUnread;
    if (captors != 0) *captors = rs[at].captors;
    if (!rs[at].hasUidKeep) return kRecUidKeepNone;
    *text = rs[at].uidKeep;
    return kRecUidKeepCarried;
}
/* DEV lever `squadrec damage`: a record file's bytes damaged so that its list does not read (RecordUidKeepOf: the record count turns
   negative - GdcCount refuses it) and the engine's load refuses the file (its version field turns negative): the top bit of bytes 3 and 11
   flipped. false = fewer than 12 bytes (nothing changed) */
inline bool DamageRecordBytes(std::vector<char>* b)
{
    if (!b || b->size() < 12) return false;
    (*b)[3] = (char)((unsigned char)(*b)[3] ^ 0x80u);
    (*b)[11] = (char)((unsigned char)(*b)[11] ^ 0x80u);
    return true;
}
/* DEV lever `squadrec damage ... server|both`: 1 = this game's folder for the world IS the world server's own folder, so the server's
   stored file of a squad is on this computer to damage - this game hosts (roleHost), its folder for the world is not a joined one (a
   joiner's, or a host's whose world server keeps the world in another folder: only this game's queue and mirror are there) and the
   folder is known. 0 = the lever refuses its server side; nothing is looked for in a joined folder */
inline bool SquadRecServerFileHere(bool roleHost, bool joined, bool dirKnown) { return roleHost && !joined && dirKnown; }
/* DEV lever `squadrec damage id <worldId> local|server|both`: the text after `id` read - its last word is the side (*server 0 local,
   1 server, 2 both) and everything before it is the squad's world id, inner spaces kept ('United Cities_1'), outer spaces trimmed.
   false = no id, or a last word that is not a side (nothing written) */
inline bool ParseSquadRecDamageId(const std::string& rest, std::string* wid, int* server)
{
    static const char* const ws = " \t\r\n";
    if (!wid || !server) return false;
    const size_t b = rest.find_first_not_of(ws);
    if (b == std::string::npos) return false;
    const std::string t = rest.substr(b, rest.find_last_not_of(ws) - b + 1);
    const size_t sp = t.find_last_of(ws);
    if (sp == std::string::npos) return false;
    const std::string side = t.substr(sp + 1);
    const int s = side == "local" ? 0 : side == "server" ? 1 : side == "both" ? 2 : -1;
    const size_t we = t.find_last_not_of(ws, sp);
    if (s < 0 || we == std::string::npos) return false;
    *wid = t.substr(0, we + 1);
    *server = s;
    return true;
}
/* T-1629 TEST-ONLY lever `squadrec plant <squad> from <other squad>`: the text after `plant` read - the squad's world id before the word
   " from ", the other squad's after it, inner spaces kept ('United Cities_1'), outer spaces trimmed. false = either id missing, no
   " from ", or the same id twice (nothing written) */
inline bool ParseSquadRecPlant(const std::string& rest, std::string* q, std::string* w)
{
    static const char* const ws = " \t\r\n";
    if (!q || !w) return false;
    const size_t f = rest.find(" from ");
    if (f == std::string::npos) return false;
    const std::string a = rest.substr(0, f), b = rest.substr(f + 6);
    const size_t a0 = a.find_first_not_of(ws), b0 = b.find_first_not_of(ws);
    if (a0 == std::string::npos || b0 == std::string::npos) return false;
    const std::string qa = a.substr(a0, a.find_last_not_of(ws) - a0 + 1), wb = b.substr(b0, b.find_last_not_of(ws) - b0 + 1);
    if (qa == wb) return false;
    *q = qa; *w = wb;
    return true;
}
/* T-1629 TEST-ONLY lever `squadrec plant` (F2634's shape): a squad record's bytes with person `who`'s (a 0x24 record's full id, HandIdOf
   with the index) own handle serial and index rewritten in place to s / i - the same length, nothing else changes (a record holds no
   offsets). Refused (false, *out empty): the bytes do not parse, no 0x24 record or two of that id, its own "handleS" / "handleI" not
   both read, or another record names his hand (a leader or owner field would point at nobody) */
inline bool GdcRehandChar(const char* data, size_t n, const std::string& who, unsigned int s, unsigned int i, std::vector<char>* out)
{
    out->clear();
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || who.empty() || !GdcSpans(data, n, &end, &rs)) return false;
    size_t at = 0;
    int hits = 0;
    for (size_t r = 0; r < rs.size(); ++r)
    {
        if (rs[r].type == 0x24 && rs[r].hand == who) { ++hits; at = r; continue; }
        for (size_t h = 0; h < rs[r].handIds.size(); ++h) if (rs[r].handIds[h] == who) return false;
    }
    if (hits != 1 || rs[at].handSAt == 0 || rs[at].handIAt == 0 || rs[at].handSAt + 4 > n || rs[at].handIAt + 4 > n) return false;
    out->assign(data, data + n);
    const unsigned int v[2] = { s, i };
    const size_t o[2] = { rs[at].handSAt, rs[at].handIAt };
    for (int k = 0; k < 2; ++k)
        for (int b = 0; b < 4; ++b) (*out)[o[k] + (size_t)b] = (char)((v[k] >> (8 * b)) & 0xFFu);
    return true;
}
/* T-1557: the slave block a record file carries - kRecUidKeepCarried (*text the field's text, slaveblk::Decode's input), kRecUidKeepNone
   (no such field: an older record, or one written with no slave in it), kRecUidKeepUnread (the bytes do not parse, or not exactly one squad
   record) - the uid list's answers, the same reader */
inline int RecordSlaveBlockOf(const char* data, size_t n, std::string* text)
{
    text->clear();
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return kRecUidKeepUnread;
    size_t at = 0;
    int squads = 0;
    for (size_t i = 0; i < rs.size(); ++i) if (rs[i].type == 0x1E) { ++squads; at = i; }
    if (squads != 1) return kRecUidKeepUnread;
    if (!rs[at].hasSlaves) return kRecUidKeepNone;
    *text = rs[at].slaves;
    return kRecUidKeepCarried;
}
/* T-1575 thief marks: the (hand words -> uid) pairs a record file carries - kRecUidKeepCarried (*text the field's text, ownreg::DecodePairs'
   input), kRecUidKeepNone (no such field: an older record, or one written with no stolen mark the plugin could name), kRecUidKeepUnread
   (the bytes do not parse, or not exactly one squad record) - the uid list's answers, the same reader */
inline int RecordThiefMarksOf(const char* data, size_t n, std::string* text)
{
    text->clear();
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return kRecUidKeepUnread;
    size_t at = 0;
    int squads = 0;
    for (size_t i = 0; i < rs.size(); ++i) if (rs[i].type == 0x1E) { ++squads; at = i; }
    if (squads != 1) return kRecUidKeepUnread;
    if (!rs[at].hasThief) return kRecUidKeepNone;
    *text = rs[at].thief;
    return kRecUidKeepCarried;
}
/* the former members a record file carries (kRecFormerKey) - kRecUidKeepCarried (*text the field's text, uidkeep::DecodeFormer's input),
   kRecUidKeepNone (no such field: an older record, or one written when nobody had left), kRecUidKeepUnread (the bytes do not parse, or not
   exactly one squad record) - the uid list's answers, the same reader */
inline int RecordFormerOf(const char* data, size_t n, std::string* text)
{
    text->clear();
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return kRecUidKeepUnread;
    size_t at = 0;
    int squads = 0;
    for (size_t i = 0; i < rs.size(); ++i) if (rs[i].type == 0x1E) { ++squads; at = i; }
    if (squads != 1) return kRecUidKeepUnread;
    if (!rs[at].hasFormer) return kRecUidKeepNone;
    *text = rs[at].former;
    return kRecUidKeepCarried;
}
/* the holder field a record file carries (kRecHolderKey) - the former members' answers, the same reader */
inline int RecordHolderOf(const char* data, size_t n, std::string* text)
{
    text->clear();
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return kRecUidKeepUnread;
    size_t at = 0;
    int squads = 0;
    for (size_t i = 0; i < rs.size(); ++i) if (rs[i].type == 0x1E) { ++squads; at = i; }
    if (squads != 1) return kRecUidKeepUnread;
    if (!rs[at].hasHolder) return kRecUidKeepNone;
    *text = rs[at].holder;
    return kRecUidKeepCarried;
}
/* 1 = the bytes can carry the field at all (its name stands in them): a record without it is not walked */
inline int RecordHolderMay(const std::vector<char>& b)
{
    const std::string k(kRecHolderKey);
    return std::search(b.begin(), b.end(), k.begin(), k.end()) != b.end() ? 1 : 0;
}
/* T-1429: the record's bytes with the squad record's list text replaced by `text`: the field stays, its length and bytes are written
   anew and the bytes after it follow unchanged (a record holds no offsets). kRecUidKeepCarried = *out the new bytes; kRecUidKeepNone =
   no such field; kRecUidKeepUnread = as RecordUidKeepOf. *out is empty unless carried. */
inline int RecordUidKeepReplace(const char* data, size_t n, const std::string& text, std::vector<char>* out)
{
    out->clear();
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return kRecUidKeepUnread;
    size_t at = 0;
    int squads = 0;
    for (size_t i = 0; i < rs.size(); ++i) if (rs[i].type == 0x1E) { ++squads; at = i; }
    if (squads != 1) return kRecUidKeepUnread;
    if (!rs[at].hasUidKeep) return kRecUidKeepNone;
    const size_t from = rs[at].uidKeepAt, past = from + 4 + rs[at].uidKeep.size();
    if (past > n || text.size() > 0x7FFFFFFFu) return kRecUidKeepUnread;
    out->assign(data, data + from);
    GdcPutI32(out, (int)text.size());
    out->insert(out->end(), text.begin(), text.end());
    out->insert(out->end(), data + past, data + n);
    return kRecUidKeepCarried;
}
inline const char* RecordAnchorWord(int k) { return k == kRecAnchorCarried ? "carried" : k == kRecAnchorNone ? "missing" : k == kRecAnchorUnread ? "unread" : "?"; }
/* T-1429 s10 (OFFLINE TESTS and record checks only - the plugin reads the six off the state record it builds, recsettings.h recset::Of):
   the settings a record file carries - kRecSetCarried (*out: the fields there, out->has which), kRecSetAbsent (an older
   record, or one written where the group could not be read: none of the six fields; *out empty), kRecSetUnread (the bytes do not parse,
   or not exactly one squad record) */
const int kRecSetUnread = -1, kRecSetAbsent = 0, kRecSetCarried = 1;
inline int RecordSettingsOf(const char* data, size_t n, RecSettings* out)
{
    *out = RecSettings();
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return kRecSetUnread;
    size_t at = 0;
    int squads = 0;
    for (size_t i = 0; i < rs.size(); ++i) if (rs[i].type == 0x1E) { ++squads; at = i; }
    if (squads != 1) return kRecSetUnread;
    if (rs[at].set.has == 0) return kRecSetAbsent;
    *out = rs[at].set;
    return kRecSetCarried;
}
/* HOW MANY FIELDS OF A SQUAD RECORD ARE KNOWN HERE: its char count and every optional field GdcSpans reads into the span. Both layout checks
   (GdcStripChar, GdcSquadLayout) compare a record's field count with this one number, so a record with a field nobody here knows is refused
   and goes whole. A field added to GdcSpans is added here in the same step. All of them belong to the squad record and are copied as they
   are when a member is cut out or added: the group's money, its people anchor and spot, its settings, its home town with that town's camp key and placed key, and three lists - the
   former members, the slave block and the stolen marks' owners, whose lines name a person by his handle and match nobody while he is
   away - and the holder field, which names people by uid and counts only for one the record holds. listToo 0: the members' list is not counted - a cut that would leave him on the list is refused. */
inline int RecKnownFields(const GdcRecSpan& s, bool listToo)
{
    return 1 + (s.hasMoney ? 1 : 0) + (s.hasAnchor ? 1 : 0) + (s.hasAnchorSpot ? 1 : 0) + RecSetCount(s.set.has) + ((listToo && s.hasUidKeep) ? 1 : 0)
         + (s.hasFormer ? 1 : 0) + (s.hasHolder ? 1 : 0) + (s.hasCaptors ? 1 : 0) + (s.hasSlaves ? 1 : 0) + (s.hasHomeTown ? 1 : 0) + (s.hasHomeCamp ? 1 : 0) + (s.hasHomePlace ? 1 : 0) + (s.hasThief ? 1 : 0);
}
inline const char* RecordSettingsWord(int k) { return k == kRecSetCarried ? "carried" : k == kRecSetAbsent ? "absent" : k == kRecSetUnread ? "unread" : "?"; }
inline int GdcStripChar(const char* data, size_t n, const std::string& whoIn, std::vector<char>* out, bool listStays = false, bool twin = false)   /* listStays: the squad record may carry the members' list (kRecUidKeepKey) - the caller has written it without the person (RecordMemberOut, GdcStripMember) */
{
    std::vector<GdcRecSpan> rs;
    size_t end = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return kStripParse;
    if (end != n) return kStripLayout;   /* bytes after the records: not the verified layout */
    std::string who = whoIn;   /* T-1575 F2495: the full id; an id without the index (older text) names the one character of its serial + type
                                  (WhoAt, rule 1) - twins: none (kStripNoChar below), never a pick. Refused as "the same person twice" only on a
                                  true repeat of the full id */
    if (!twin && !who.empty() && who[0] != '?' && !HandIdHasIndex(who))
    {
        std::vector<std::string> ids;
        for (size_t i = 0; i < rs.size(); ++i) if (rs[i].type == 0x24) ids.push_back(rs[i].hand);
        int twins = 0;
        const int at = WhoAt(ids, who, &twins);
        if (at >= 0) who = ids[(size_t)at];
        else if (twins != 0) return kStripNoChar;
    }
    std::map<std::string, size_t> bySid;
    for (size_t i = 0; i < rs.size(); ++i)
    {
        if (rs[i].sid.empty()) continue;
        if (bySid.count(rs[i].sid) != 0) return kStripShared;   /* two records under one name: what names what is unclear */
        bySid[rs[i].sid] = i;
    }
    size_t mainRec = rs.size();
    int chars = 0, met = 0;
    for (size_t i = 0; i < rs.size(); ++i)
    {
        if (rs[i].type != 0x24) continue;
        ++chars;
        if (rs[i].hand != who || who.empty()) continue;
        if (mainRec != rs.size() && !twin) return kStripNoChar;   /* the same person twice in one file */
        mainRec = i;
        ++met;
    }
    if (twin && met < 2) return kStripNoChar;   /* GdcStripTwin: nobody of that hand stands here twice */
    if (mainRec == rs.size() || rs[mainRec].sid.empty()) return kStripNoChar;
    if (chars < 1) return kStripEmpty;   /* no character in the file (the last one strips to an empty squad record) */
    size_t ownRec = rs.size(), ownInst = 0;
    int hits = 0;
    for (size_t i = 0; i < rs.size(); ++i)
        for (size_t k = 0; k < rs[i].inst.size(); ++k)
            for (size_t j = 0; j < rs[i].inst[k].states.size(); ++j)
                if (rs[i].inst[k].states[j] == rs[mainRec].sid) { ++hits; ownRec = i; ownInst = k; }
    if (hits != 1 || rs[ownRec].type != 0x1E) return kStripNoInstance;
    const GdcRecSpan& own = rs[ownRec];
    int squads = 0;
    for (size_t i = 0; i < rs.size(); ++i) if (rs[i].type == 0x1E) ++squads;
    if (squads != 1 || own.fields != RecKnownFields(own, listStays) || own.lists != 0) return kStripLayout;   /* per-member data the strip would not adjust (the group's money, T-799 D2, its people anchor and its spot, T-1385, and its settings, T-1429 s10, are not per member and stay) */
    if (!own.hasCharCount || own.charCount != (int)own.inst.size() || own.charCount != chars || own.charCountAt + 4 > own.instCountAt) return kStripCount;
    /* the records to drop: the instance's states, then whatever they name, transitively */
    std::set<size_t> gone;
    std::vector<size_t> todo;
    std::vector<std::string> names = own.inst[ownInst].states;
    for (size_t j = 0; j < names.size(); ++j)
    {
        std::map<std::string, size_t>::const_iterator f = bySid.find(names[j]);
        if (f == bySid.end() || f->second == ownRec) return kStripShared;   /* a state that is no record of this file */
        if (gone.insert(f->second).second) todo.push_back(f->second);
    }
    while (!todo.empty())
    {
        const GdcRecSpan& g = rs[todo.back()];
        todo.pop_back();
        std::vector<std::string> refs = g.listRefs;
        for (size_t k = 0; k < g.inst.size(); ++k)
        {
            refs.push_back(g.inst[k].target);
            refs.insert(refs.end(), g.inst[k].states.begin(), g.inst[k].states.end());
        }
        for (size_t j = 0; j < refs.size(); ++j)
        {
            std::map<std::string, size_t>::const_iterator f = bySid.find(refs[j]);
            if (f == bySid.end()) continue;   /* a game-data name (a template, a race): not in this file */
            if (f->second == ownRec) return kStripShared;
            if (gone.insert(f->second).second) todo.push_back(f->second);
        }
    }
    for (std::set<size_t>::const_iterator g = gone.begin(); g != gone.end(); ++g)
        if (rs[*g].type == 0x24 && *g != mainRec) return kStripShared;   /* another character would go with it */
    for (size_t i = 0; i < rs.size(); ++i)   /* no kept record may name a dropped one, or hold the person's hand */
    {
        if (gone.count(i) != 0) continue;
        for (size_t h = 0; h < rs[i].handIds.size() && !twin; ++h) if (rs[i].handIds[h] == who) return kStripHandRef;   /* twin: the copy that stays holds it */
        std::vector<std::string> refs = rs[i].listRefs;
        for (size_t k = 0; k < rs[i].inst.size(); ++k)
        {
            if (i == ownRec && k == ownInst) continue;
            refs.push_back(rs[i].inst[k].target);
            refs.insert(refs.end(), rs[i].inst[k].states.begin(), rs[i].inst[k].states.end());
        }
        for (size_t j = 0; j < refs.size(); ++j)
        {
            std::map<std::string, size_t>::const_iterator f = bySid.find(refs[j]);
            if (f != bySid.end() && gone.count(f->second) != 0) return kStripShared;
        }
    }
    std::vector<char> o;
    o.insert(o.end(), data, data + 8);
    GdcPutI32(&o, (int)(rs.size() - gone.size()));
    for (size_t i = 0; i < rs.size(); ++i)
    {
        if (gone.count(i) != 0) continue;
        const GdcRecSpan& g = rs[i];
        if (i != ownRec) { o.insert(o.end(), data + g.from, data + g.to); continue; }
        o.insert(o.end(), data + g.from, data + g.charCountAt);
        GdcPutI32(&o, g.charCount - 1);
        o.insert(o.end(), data + g.charCountAt + 4, data + g.instCountAt);
        GdcPutI32(&o, (int)g.inst.size() - 1);
        for (size_t k = 0; k < g.inst.size(); ++k)
            if (k != ownInst) o.insert(o.end(), data + g.inst[k].from, data + g.inst[k].to);
    }
    o.insert(o.end(), data + end, data + n);
    /* the copy must parse and hold the same characters less this one (a no-hand id names its record number, which moved) */
    GdcScanOut before, after;
    if (!GdcScan(data, n, "strip", &before) || !GdcScan(&o[0], o.size(), "strip", &after) || after.chars.size() + 1 != before.chars.size())
        return kStripCheck;
    std::vector<std::string> want, got;
    bool dropped = false;
    size_t dropAt = before.chars.size();   /* which of them went: the one, or the later of the twins */
    for (size_t j = 0; j < before.chars.size(); ++j) if (before.chars[j] == who && (twin || dropAt == before.chars.size())) dropAt = j;
    for (size_t j = 0; j < before.chars.size(); ++j)
    {
        if (j == dropAt) { dropped = true; continue; }
        if (before.chars[j].empty() || before.chars[j][0] != '?') want.push_back(before.chars[j]);
    }
    for (size_t j = 0; j < after.chars.size(); ++j)
    {
        if (after.chars[j] == who && !twin) return kStripCheck;
        if (after.chars[j].empty() || after.chars[j][0] != '?') got.push_back(after.chars[j]);
    }
    if (!dropped || want != got) return kStripCheck;
    out->swap(o);
    return kStripOk;
}
/* ONE PERSON WHO STANDS TWICE IN ONE SQUAD RECORD: the later copy of `who` (a full id) taken out with the records only it names; the first
   copy, the hands kept records name him by and the members' list stay. kStripNoChar: he does not stand here twice. *out is written only on
   kStripOk. */
inline int GdcStripTwin(const char* data, size_t n, const std::string& who, std::vector<char>* out) { return GdcStripChar(data, n, who, out, true, true); }

/* T-1429: A PERSON WHO LEFT THE SQUAD CUT OUT OF ITS RECORD (store.cpp StoreUidKeepLeft). The squad record's list text is replaced by
   `text` (RecordUidKeepReplace - the caller's list without the person), then the character `who` (HandId of the handle the list gave the
   person) is dropped with every record it names and "char count" one lower (GdcStripChar with the list field allowed). kRecLeftOut =
   *out both; kRecLeftListOnly = *out the list replaced only - the record holds no such character (who empty, or *stripWhy kStripNoChar)
   or the strip refused it (*stripWhy its code: the character's data stays); kRecUidKeepNone / kRecUidKeepUnread as RecordUidKeepReplace
   (*out empty). The last person strips too: the squad record then has char count 0 and no instance, the shape the engine writes for a
   squad with nobody in it (its member loader makes no one from it). */
const int kRecLeftOut = 10, kRecLeftListOnly = 11;
inline int GdcSquadLayout(const std::vector<GdcRecSpan>& rs, size_t* sqAt);   /* below */
/* the members' hands (GdcScan's id) in member order: the order of the squad record's entries (personrec.h MemberHands - T-1575 F2495
   review fold 4: the strip ranks twins in this order, as the split does) */
inline int GdcMemberHands(const char* data, size_t n, std::vector<std::string>* hands)
{
    hands->clear();
    std::vector<GdcRecSpan> rs;
    size_t end = 0, sq = 0;
    if (!data || !GdcSpans(data, n, &end, &rs)) return kStripParse;
    if (end != n) return kStripLayout;
    const int lay = GdcSquadLayout(rs, &sq);
    if (lay != kStripOk) return lay;
    std::map<std::string, size_t> bySid;
    for (size_t i = 0; i < rs.size(); ++i) if (!rs[i].sid.empty()) bySid[rs[i].sid] = i;
    for (size_t k = 0; k < rs[sq].inst.size(); ++k)
    {
        std::string h;
        for (size_t j = 0; j < rs[sq].inst[k].states.size(); ++j)
        {
            std::map<std::string, size_t>::const_iterator f = bySid.find(rs[sq].inst[k].states[j]);
            if (f == bySid.end() || rs[f->second].type != 0x24) continue;
            if (!h.empty()) return kStripShared;   /* two characters under one entry */
            h = rs[f->second].hand;
            if (h.empty()) return kStripNoChar;   /* a character with no hand cannot be named */
        }
        if (h.empty()) return kStripNoInstance;
        hands->push_back(h);
    }
    return kStripOk;
}
/* the members' keys (uidkeep) from their ids, one per id: an entry of K for a full id, an old entry for an id without the index, an empty
   entry (serial 0: never matched) for an id that does not parse */
inline void GdcMemberKeys(const std::vector<std::string>& ids, std::vector<uidkeep::Entry>* members)
{
    members->clear();
    for (size_t j = 0; j < ids.size(); ++j)
    {
        int ps = 0, pt = 0, pi = 0; bool hi = false;
        if (!HandIdParse(ids[j], &ps, &pt, &pi, &hi)) { members->push_back(uidkeep::Entry()); continue; }
        members->push_back(hi ? uidkeep::Keyed((unsigned int)ps, (unsigned int)pt, (unsigned int)pi, 0) : uidkeep::Entry((unsigned int)ps, (unsigned int)pt, 0));
    }
}
/* T-1575 F2495: the member a listed id names when the id itself is not one member of the file - the member the list's entry of that id is
   matched to (uidkeep::MatchMembers: the bind's match - exact, an old entry to the first twin in member order (review fold 6), the one person
   whose index shifted (re-check L1)), so the strip and the split agree. who: an id the list carries (an old entry's id, or a full id). -1 none
   (the list carries no entry of that id, or its uid is matched to no one member) */
inline int GdcListedMember(const std::vector<uidkeep::Entry>& members, const std::vector<uidkeep::Entry>& listed, const std::string& who)
{
    int ws = 0, wt = 0, wi = 0; bool whi = false;
    if (!HandIdParse(who, &ws, &wt, &wi, &whi) || ws == 0) return -1;
    const uidkeep::Entry* old = 0;
    for (size_t i = 0; i < listed.size(); ++i)
        if (listed[i].serial == (unsigned int)ws && listed[i].type == (unsigned int)wt && (whi ? (listed[i].hasIndex != 0 && listed[i].index == (unsigned int)wi) : listed[i].hasIndex == 0)) old = &listed[i];
    if (old == 0 || old->uid == 0) return -1;
    const std::vector<uidkeep::Entry> m = uidkeep::MatchMembers(members, listed);
    int at = -1;
    for (size_t i = 0; i < m.size(); ++i) if (m[i].uid == old->uid) { if (at >= 0) return -1; at = (int)i; }
    return at;
}
inline int RecordMemberOut(const char* data, size_t n, const std::string& text, const std::string& who, std::vector<char>* out, int* stripWhy)
{
    *stripWhy = kStripNoChar;
    std::vector<char> listed;
    const int r = RecordUidKeepReplace(data, n, text, &listed);
    out->clear();
    if (r != kRecUidKeepCarried || listed.empty()) return r == kRecUidKeepCarried ? kRecUidKeepUnread : r;
    std::string w = who;
    if (!who.empty() && who[0] != '?')
    {   /* the leaving entry's id names no one member (an old id of twins - review fold 6; an index that shifted - re-check L1): the member the
           record's list (before the removal) matched that entry to, as the bind and the split match it */
        std::vector<std::string> ids; std::string orig; std::vector<uidkeep::Entry> oe, members;
        int twins = 0;
        if (GdcMemberHands(data, n, &ids) == kStripOk && WhoAt(ids, who, &twins) < 0 && RecordUidKeepOf(data, n, &orig) == kRecUidKeepCarried && uidkeep::Decode(orig, &oe))
        {
            GdcMemberKeys(ids, &members);
            const int at = GdcListedMember(members, oe, who);
            if (at >= 0) w = ids[(size_t)at];
        }
    }
    std::vector<char> cut;
    if (!w.empty()) *stripWhy = GdcStripChar(&listed[0], listed.size(), w, &cut, true);
    if (*stripWhy == kStripOk && !cut.empty()) { out->swap(cut); return kRecLeftOut; }
    out->swap(listed);
    return kRecLeftListOnly;
}

/* T-1429: ONE CHARACTER OUT OF A SQUAD FILE THAT MAY CARRY THE MEMBERS' LIST (store.cpp: the pending-move strip, the save's file
   stripped for a move, the died-after-the-record strip). The character `who` (HandId) is dropped as GdcStripChar drops it; when the
   squad record carries the list (kRecUidKeepKey), the entry the list gives that character (T-1575 F2495: uidkeep::Find, rule 1 - one
   twin's entry only; was: every entry of its serial and type) leaves the list in the
   same rewrite (RecordUidKeepReplace), so the list never names a person the file no longer holds. Returns GdcStripChar's code; *out is
   empty unless kStripOk. *listWas (when given): kStripListNone - no list (or the bytes are not one squad record: the strip says why);
   kStripListIn - the person was listed (his entry is out of *out); kStripListNotIn - the list does not name him (left as it is);
   kStripListBad - the list's text is not a whole list (uidkeep::Decode refuses it, so nothing is adopted from it: left as it is). */
const int kStripListNone = 0, kStripListIn = 1, kStripListNotIn = 2, kStripListBad = 3;
inline int GdcStripMember(const char* data, size_t n, const std::string& who, std::vector<char>* out, int* listWas = 0)
{
    out->clear();
    int was = kStripListNone;
    std::string text;
    std::string whoAt = who;   /* review fold 6: the member stripped - an old id of twins resolved through the list (GdcOldEntryMember) */
    int r = kStripParse;
    if (RecordUidKeepOf(data, n, &text) != kRecUidKeepCarried) r = GdcStripChar(data, n, who, out);
    else
    {
        std::vector<uidkeep::Entry> e, kept;
        if (!uidkeep::Decode(text, &e)) was = kStripListBad;
        else
        {   /* T-1575 F2495: only the one entry the list gives this member (uidkeep::Find, rule 1) - twins ranked in the squad record's member
               order (GdcMemberHands, as the split ranks them - review fold 4; the character records' order only when the members do not read) */
            const uidkeep::Entry* drop = 0;
            std::vector<std::string> ids;
            if (GdcMemberHands(data, n, &ids) != kStripOk)
            {
                ids.clear();
                GdcScanOut sc;
                if (GdcScan(data, n, "strip", &sc)) ids = sc.chars;
            }
            std::vector<uidkeep::Entry> members;
            GdcMemberKeys(ids, &members);
            int whoTwins = 0;
            int at = WhoAt(ids, who, &whoTwins);
            if (at < 0 && whoTwins != 0)
            {   /* review fold 6: an old id of twins - the twin the list's old entry is matched to (the split's answer), else none */
                at = GdcListedMember(members, e, who);
                if (at >= 0) { whoAt = ids[(size_t)at]; whoTwins = 0; }
            }
            if (at >= 0 && members[(size_t)at].serial != 0)
            {
                size_t rivals = 0;
                const size_t pos = uidkeep::TwinPos(members, (size_t)at, &rivals);
                drop = uidkeep::Find(e, members[(size_t)at], pos, rivals);
            }
            else if (at < 0 && whoTwins == 0)
            {   /* a person the file holds no character of: the list still says whether it names him (his own id, rule 1 on the list) -
                   the strip itself is refused below (GdcStripChar: kStripNoChar) and nothing is written */
                int ws = 0, wt = 0, wi = 0; bool whi = false;
                if (HandIdParse(who, &ws, &wt, &wi, &whi) && ws != 0)
                    drop = uidkeep::Find(e, whi ? uidkeep::Keyed((unsigned int)ws, (unsigned int)wt, (unsigned int)wi, 0) : uidkeep::Entry((unsigned int)ws, (unsigned int)wt, 0), 0, 1);
            }
            for (size_t i = 0; i < e.size(); ++i) if (&e[i] != drop) kept.push_back(e[i]);
            was = kept.size() == e.size() ? kStripListNotIn : kStripListIn;
        }
        if (was != kStripListIn) r = GdcStripChar(data, n, whoAt, out, true);
        else
        {
            std::vector<char> listed;
            if (RecordUidKeepReplace(data, n, uidkeep::Encode(kept), &listed) == kRecUidKeepCarried && !listed.empty())
                r = GdcStripChar(&listed[0], listed.size(), whoAt, out, true);
        }
    }
    if (listWas != 0) *listWas = was;
    if (r != kStripOk) out->clear();
    return r;
}

/* THE MEMBER A RECORD'S OWN LIST GIVES uid (uidkeep::MatchMembers over the squad record's members): *who his person id, *entry his line of
   the list. false = the list does not name him, or it matches him to no one member the record holds */
inline bool RecordMemberOfUid(const char* data, size_t n, unsigned int uid, std::string* who, uidkeep::Entry* entry)
{
    std::string text; std::vector<uidkeep::Entry> listed, members; std::vector<std::string> ids;
    who->clear();
    if (uid == 0 || RecordUidKeepOf(data, n, &text) != kRecUidKeepCarried || !uidkeep::Decode(text, &listed) || !uidkeep::HasUid(listed, uid)) return false;
    if (GdcMemberHands(data, n, &ids) != kStripOk) return false;
    GdcMemberKeys(ids, &members);
    const std::vector<uidkeep::Entry> m = uidkeep::MatchMembers(members, listed);
    size_t at = ids.size();
    for (size_t i = 0; i < m.size() && i < ids.size(); ++i)
        if (m[i].uid == uid) { if (at != ids.size()) return false; at = i; }
    if (at == ids.size()) return false;
    *who = ids[at];
    for (size_t i = 0; i < listed.size(); ++i) if (listed[i].uid == uid) { *entry = listed[i]; break; }
    return true;
}
/* ONE CHARACTER BACK INTO A RECORD'S LOAD COPY (T-1062, owner decision 1091 a): the reverse of GdcStripChar. src = the file
   holding the person: the newest record that holds him when one does (his items, stats and wounds come from the server's record -
   T-1578, owner 2074 over decision 1097; store.cpp NewestHolder; when the record's copy cannot be built, his copy is taken from the save's file for him alone), else the
   save's file of the same squad; dst = the record's copy, without him. His instance (from src's squad record) is added
   after dst's own instances, every record that instance names, transitively (GdcStripChar's walk), just before dst's squad
   record (the engine writes a squad's member records first and its squad record last), and "char count" rises by one; every
   other byte of dst is copied unchanged. A record of his whose name dst already uses for another record is given a name
   neither file uses (GdcFreshName), and every reference to it in the copied bytes follows (GdcRenamedRec, GdcRenamedInst):
   the engine names records from a per-process counter, so a record and a save of different sessions can share names. His entry in
   the squad record is renamed the same way when dst's squad record already has an entry of its name.
   Refused (out untouched) when anything does not fit: src or dst not the verified layout (GdcSquadLayout), no hand, the person
   not exactly once in src or already in dst (kAddPresent), his records naming another character or the squad record, or no
   fresh name found (kAddSidClash). Self-check: stripping him from the result (GdcStripMember) gives dst back byte for byte, and the result scans
   as dst's characters plus him once.
   T-1429 s17: either squad record may carry the members' list (kRecUidKeepKey). dst's list is copied through unchanged and src's is
   not read: he gets no entry - the squad's next record write lists him (uidkeep.h ForWrite), and until then a wake gives him a new
   number. A dst whose list already names him is refused by the self-check (kStripCheck: the strip takes that entry out, so the result
   less him is not dst). */
/* A RECORD OR INSTANCE COPIED WITH NAMES REPLACED: the bytes of one record (or one instance) of 0x6BD220's layout, walked as
   GdcSpans walks them, copied to `o` with every name in `ren` replaced where it names a record - the record's own name, its
   reference lists' entries, its instances' targets and states. Every other byte is copied as it is (a replaced name changes its
   length prefix only). false = the bytes from `from` do not parse as exactly one record (instance) ending at `to`. */
inline void GdcCopyBytes(GdcCur* c, size_t k, std::vector<char>* o)
{
    const size_t at = c->at;
    GdcSkip(c, k);
    if (!c->bad) o->insert(o->end(), (const char*)c->p + at, (const char*)c->p + at + k);
}
inline int GdcCopyCount(GdcCur* c, size_t minEach, std::vector<char>* o)
{
    const int k = GdcCount(c, minEach);
    if (!c->bad) GdcPutI32(o, k);
    return k;
}
inline void GdcCopyName(GdcCur* c, const std::map<std::string, std::string>& ren, bool rename, std::vector<char>* o)
{
    std::string s;
    GdcStr(c, &s);
    if (c->bad) return;
    if (rename)
    {
        std::map<std::string, std::string>::const_iterator f = ren.find(s);
        if (f != ren.end()) s = f->second;
    }
    GdcPutI32(o, (int)s.size());
    o->insert(o->end(), s.begin(), s.end());
}
/* own (optional): the entry's own name is written as *own instead of the name it has */
inline void GdcCopyInst(GdcCur* c, const std::map<std::string, std::string>& ren, std::vector<char>* o, const std::string* own = 0)
{
    if (own == 0) GdcCopyName(c, ren, false, o);
    else
    {
        GdcStr(c, 0);
        if (c->bad) return;
        GdcPutI32(o, (int)own->size());
        o->insert(o->end(), own->begin(), own->end());
    }
    GdcCopyName(c, ren, true, o);   /* the target */
    GdcCopyBytes(c, 28, o);
    const int ns = GdcCopyCount(c, 4, o);
    for (int k = 0; k < ns && !c->bad; ++k) GdcCopyName(c, ren, true, o);
}
inline bool GdcRenamedInst(const char* data, size_t from, size_t to, const std::map<std::string, std::string>& ren, std::vector<char>* o,
                           const std::string* own = 0)
{
    GdcCur c; c.p = (const unsigned char*)data; c.n = data ? to : 0; c.at = from; c.bad = false;
    GdcCopyInst(&c, ren, o, own);
    return !c.bad && c.at == to;
}
inline bool GdcRenamedRec(const char* data, size_t from, size_t to, const std::map<std::string, std::string>& ren, std::vector<char>* o)
{
    static const int kWidth[7] = { 1, 4, 4, 12, 16, 0, 0 };   /* as GdcSpans */
    GdcCur c; c.p = (const unsigned char*)data; c.n = data ? to : 0; c.at = from; c.bad = false;
    GdcCopyBytes(&c, 12, o);
    GdcCopyName(&c, ren, false, o);
    GdcCopyName(&c, ren, true, o);   /* the record's own name */
    GdcCopyBytes(&c, 4, o);
    for (int m = 0; m < 7 && !c.bad; ++m)
    {
        const int cnt = GdcCopyCount(&c, 4, o);
        for (int e = 0; e < cnt && !c.bad; ++e)
        {
            GdcCopyName(&c, ren, false, o);
            if (kWidth[m] == 0) GdcCopyName(&c, ren, false, o);
            else GdcCopyBytes(&c, (size_t)kWidth[m], o);
        }
    }
    const int lists = GdcCopyCount(&c, 8, o);
    for (int l = 0; l < lists && !c.bad; ++l)
    {
        GdcCopyName(&c, ren, false, o);
        const int ne = GdcCopyCount(&c, 16, o);
        for (int e = 0; e < ne && !c.bad; ++e) { GdcCopyName(&c, ren, true, o); GdcCopyBytes(&c, 12, o); }
    }
    const int inst = GdcCopyCount(&c, 40, o);
    for (int i = 0; i < inst && !c.bad; ++i) GdcCopyInst(&c, ren, o);
    return !c.bad && c.at == to;
}
/* a name no name in `used` is: "<digits><rest>" (the engine's "<n>--INGAME") takes the next number above every name of the
   same rest in `used`; any other name gets "-<k>" added. The new name joins `used`; empty = none found. */
inline size_t GdcLeadDigits(const std::string& s)
{
    size_t d = 0;
    while (d < s.size() && d < 18 && s[d] >= '0' && s[d] <= '9') ++d;
    return (d < s.size() && s[d] >= '0' && s[d] <= '9') ? 0 : d;
}
inline std::string GdcFreshName(const std::string& old, std::set<std::string>* used)
{
    std::string fresh;
    const size_t d = GdcLeadDigits(old);
    if (d > 0)
    {
        const std::string rest = old.substr(d);
        unsigned long long top = 0;
        for (std::set<std::string>::const_iterator u = used->begin(); u != used->end(); ++u)
        {
            const size_t e = GdcLeadDigits(*u);
            unsigned long long v = 0;
            if (e == 0 || u->compare(e, std::string::npos, rest) != 0 || !ParseULL(u->substr(0, e), &v)) continue;
            if (v > top) top = v;
        }
        for (unsigned long long k = top + 1; k < top + 100000ULL && fresh.empty(); ++k)
        {
            char b[32];
            std::sprintf(b, "%llu", k);
            fresh = std::string(b) + rest;
            if (used->count(fresh) != 0) fresh.clear();
        }
    }
    else
        for (int k = 1; k < 100000 && fresh.empty(); ++k)
        {
            char b[32];
            std::sprintf(b, "-%d", k);
            fresh = old + b;
            if (used->count(fresh) != 0) fresh.clear();
        }
    if (!fresh.empty()) used->insert(fresh);
    return fresh;
}
inline int GdcSquadLayout(const std::vector<GdcRecSpan>& rs, size_t* sqAt)
{
    size_t at = rs.size();
    int squads = 0, chars = 0;
    for (size_t i = 0; i < rs.size(); ++i)
    {
        if (rs[i].type == 0x1E) { ++squads; at = i; }
        if (rs[i].type == 0x24) ++chars;
    }
    if (squads != 1) return kStripLayout;
    const GdcRecSpan& o = rs[at];
    if (o.fields != RecKnownFields(o, true) || o.lists != 0) return kStripLayout;   /* T-1385: the people anchor and its spot are the group's, not per member; T-1429 s10: so are its settings; T-1429 s17: so is the members' list (GdcAddChar copies dst's through unchanged) */
    if (!o.hasCharCount || o.charCount != (int)o.inst.size() || o.charCount != chars || o.charCountAt + 4 > o.instCountAt) return kStripCount;
    *sqAt = at;
    return kStripOk;
}
/* PEOPLE PUT INTO ONE SQUAD FILE, THE FILE READ ONCE. Begin reads the file (dst, which must stay as it is until Write); Add puts one
   person into it with GdcAddChar's rules, answers and renames, and reads only the bytes that hold him; Write gives the file with everybody
   added. A refused person leaves nothing behind. What the file holds is kept as sets and grows with each person: the records' names, every
   name a record or an entry refers to, every hand, the characters, the entries' own names.
   GdcAddChar's check that the result less him is the file before is asked of those sets: taking him out again fails exactly when his hand
   stands in a record of the file, when something in the file names one of his records, or when one of his records names one of the
   file's (kStripCheck). */
struct GdcAdder
{
    const char*                   dst;
    size_t                        dn, end, dAt, dupAt;   /* end: the offset after the last record; dAt: the squad record; dupAt: the first record under a name met before (ds.size() none) */
    bool                          parsed;
    int                           lay;                   /* GdcSquadLayout's answer for the file */
    std::vector<GdcRecSpan>       ds;
    std::map<std::string, size_t> charAt;                /* a character's hand -> its record */
    std::set<std::string>         sids, refs, hands, entries, used;   /* used: sids and refs together, made at the first name clash */
    bool                          usedMade;
    std::vector<char>             recs, ents;            /* the bytes added: records before the squad record, entries at its end */
    int                           addedRecs, added;
    GdcAdder() : dst(0), dn(0), end(0), dAt(0), dupAt(0), parsed(false), lay(kStripParse), usedMade(false), addedRecs(0), added(0) {}

    static const std::string& Named(const std::map<std::string, std::string>& ren, const std::string& s)
    {
        const std::map<std::string, std::string>::const_iterator f = ren.find(s);
        return f != ren.end() ? f->second : s;
    }
    void Ref(const std::string& s) { refs.insert(s); if (usedMade) used.insert(s); }
    void RefsOf(const GdcRecSpan& g, const std::map<std::string, std::string>& ren)
    {
        for (size_t i = 0; i < g.listRefs.size(); ++i) Ref(Named(ren, g.listRefs[i]));
        for (size_t k = 0; k < g.inst.size(); ++k)
        {
            Ref(Named(ren, g.inst[k].target));
            for (size_t j = 0; j < g.inst[k].states.size(); ++j) Ref(Named(ren, g.inst[k].states[j]));
        }
        hands.insert(g.handIds.begin(), g.handIds.end());
    }
    void Begin(const char* data, size_t n)
    {
        *this = GdcAdder();
        dst = data; dn = n;
        parsed = data != 0 && GdcSpans(data, n, &end, &ds);
        if (!parsed) return;
        lay = GdcSquadLayout(ds, &dAt);
        dupAt = ds.size();
        const std::map<std::string, std::string> none;
        for (size_t i = 0; i < ds.size(); ++i)
        {
            if (ds[i].type == 0x24) charAt.insert(std::make_pair(ds[i].hand, i));
            if (!ds[i].sid.empty() && !sids.insert(ds[i].sid).second && dupAt == ds.size()) dupAt = i;
            RefsOf(ds[i], none);
        }
        if (lay != kStripOk) return;
        for (size_t k = 0; k < ds[dAt].inst.size(); ++k) entries.insert(ds[dAt].inst[k].name);
    }
    /* the names his records take where the file has a record of the same name (*ren); kStripOk, or why not. *temp: the names put into `used`
       for him alone (his own file's), taken out again by the caller */
    int Renames(const std::vector<GdcRecSpan>& ss, const std::set<size_t>& take, size_t mainRec, std::map<std::string, std::string>* ren, std::vector<std::string>* temp)
    {
        for (std::set<size_t>::const_iterator g = take.begin(); g != take.end(); ++g)
        {
            if (ss[*g].type == 0x24 && *g != mainRec) return kStripShared;   /* another character would come with him */
            if (sids.count(ss[*g].sid) == 0) continue;
            if (!usedMade) { used = sids; used.insert(refs.begin(), refs.end()); usedMade = true; }
            if (ren->empty())
            {   /* a fresh name is none of either file's, a game-data name his records refer to included */
                std::vector<std::string> his;
                for (size_t i = 0; i < ss.size(); ++i)
                {
                    if (!ss[i].sid.empty()) his.push_back(ss[i].sid);
                    his.insert(his.end(), ss[i].listRefs.begin(), ss[i].listRefs.end());
                    for (size_t k = 0; k < ss[i].inst.size(); ++k) { his.push_back(ss[i].inst[k].target); his.insert(his.end(), ss[i].inst[k].states.begin(), ss[i].inst[k].states.end()); }
                }
                for (size_t i = 0; i < his.size(); ++i) if (used.insert(his[i]).second) temp->push_back(his[i]);
            }
            const std::string fresh = GdcFreshName(ss[*g].sid, &used);
            if (fresh.empty()) return kAddSidClash;
            temp->push_back(fresh);
            (*ren)[ss[*g].sid] = fresh;
        }
        return kStripOk;
    }
    int Add(const char* src, size_t sn, const std::string& who)
    {
        if (who.empty() || who[0] == '?') return kStripNoChar;
        std::vector<GdcRecSpan> ss;
        size_t send = 0, sAt = 0;
        if (!src || !parsed || !GdcSpans(src, sn, &send, &ss)) return kStripParse;
        if (send != sn || end != dn) return kStripLayout;   /* bytes after the records: not the verified layout */
        const int sl = GdcSquadLayout(ss, &sAt);
        if (sl != kStripOk) return sl;
        if (lay != kStripOk) return lay;
        std::map<std::string, size_t> sBySid;
        for (size_t i = 0; i < ss.size(); ++i)
        {
            if (ss[i].sid.empty()) continue;
            if (sBySid.count(ss[i].sid) != 0) return kStripShared;
            sBySid[ss[i].sid] = i;
        }
        const std::map<std::string, size_t>::const_iterator here = charAt.find(who);
        if (here != charAt.end() && here->second <= dupAt) return kAddPresent;
        if (dupAt != ds.size()) return kStripShared;
        size_t mainRec = ss.size();
        for (size_t i = 0; i < ss.size(); ++i)
        {
            if (ss[i].type != 0x24 || ss[i].hand != who) continue;
            if (mainRec != ss.size()) return kStripNoChar;   /* the same person twice in one file */
            mainRec = i;
        }
        if (mainRec == ss.size() || ss[mainRec].sid.empty()) return kStripNoChar;
        size_t inst = ss[sAt].inst.size();
        int hits = 0;
        for (size_t i = 0; i < ss.size(); ++i)
            for (size_t k = 0; k < ss[i].inst.size(); ++k)
                for (size_t j = 0; j < ss[i].inst[k].states.size(); ++j)
                    if (ss[i].inst[k].states[j] == ss[mainRec].sid) { ++hits; if (i == sAt) inst = k; }
        if (hits != 1 || inst == ss[sAt].inst.size()) return kStripNoInstance;
        const GdcInstSpan& his = ss[sAt].inst[inst];
        std::set<size_t> take;
        std::vector<size_t> todo;
        for (size_t j = 0; j < his.states.size(); ++j)
        {
            const std::map<std::string, size_t>::const_iterator f = sBySid.find(his.states[j]);
            if (f == sBySid.end() || f->second == sAt) return kStripShared;   /* a state that is no record of this file */
            if (take.insert(f->second).second) todo.push_back(f->second);
        }
        std::vector<std::string> loose;   /* names his records refer to that are no record of his file: game data, or a record that is gone */
        while (!todo.empty())
        {
            const GdcRecSpan& g = ss[todo.back()];
            todo.pop_back();
            std::vector<std::string> named = g.listRefs;
            for (size_t k = 0; k < g.inst.size(); ++k)
            {
                named.push_back(g.inst[k].target);
                named.insert(named.end(), g.inst[k].states.begin(), g.inst[k].states.end());
            }
            for (size_t j = 0; j < named.size(); ++j)
            {
                const std::map<std::string, size_t>::const_iterator f = sBySid.find(named[j]);
                if (f == sBySid.end()) { loose.push_back(named[j]); continue; }
                if (f->second == sAt) return kStripShared;
                if (take.insert(f->second).second) todo.push_back(f->second);
            }
        }
        /* his entry in the squad record: its own name comes from the engine's per-process counter as record names do, so it can be the name
           of an entry the file's squad record already has - it then takes a name no entry of either squad record has */
        std::string entryName = his.name;
        bool entryRenamed = false;
        if (entries.count(entryName) != 0)
        {
            std::set<std::string> both(entries);
            for (size_t k = 0; k < ss[sAt].inst.size(); ++k) both.insert(ss[sAt].inst[k].name);
            entryName = GdcFreshName(entryName, &both);
            if (entryName.empty()) return kAddSidClash;
            entryRenamed = true;
        }
        std::map<std::string, std::string> ren;   /* a record of his whose name the file uses -> a name neither file uses */
        std::vector<std::string> temp;
        const int rn = Renames(ss, take, mainRec, &ren, &temp);
        for (size_t i = 0; i < temp.size(); ++i) used.erase(temp[i]);
        if (rn != kStripOk) return rn;
        if (hands.count(who) != 0) return kStripCheck;
        for (std::set<size_t>::const_iterator t = take.begin(); t != take.end(); ++t) if (refs.count(Named(ren, ss[*t].sid)) != 0) return kStripCheck;
        for (size_t i = 0; i < loose.size(); ++i) if (sids.count(loose[i]) != 0) return kStripCheck;
        std::vector<char> r, e;
        for (std::set<size_t>::const_iterator t = take.begin(); t != take.end(); ++t)
        {
            if (ren.empty()) r.insert(r.end(), src + ss[*t].from, src + ss[*t].to);
            else if (!GdcRenamedRec(src, ss[*t].from, ss[*t].to, ren, &r)) return kStripCheck;
        }
        if (ren.empty() && !entryRenamed) e.insert(e.end(), src + his.from, src + his.to);
        else if (!GdcRenamedInst(src, his.from, his.to, ren, &e, entryRenamed ? &entryName : 0)) return kStripCheck;
        recs.insert(recs.end(), r.begin(), r.end());
        ents.insert(ents.end(), e.begin(), e.end());
        for (std::set<size_t>::const_iterator t = take.begin(); t != take.end(); ++t)
        {
            const std::string& sid = Named(ren, ss[*t].sid);
            sids.insert(sid);
            if (usedMade) used.insert(sid);
            RefsOf(ss[*t], ren);
        }
        Ref(Named(ren, his.target));
        for (size_t j = 0; j < his.states.size(); ++j) Ref(Named(ren, his.states[j]));
        entries.insert(entryName);
        charAt.insert(std::make_pair(who, (size_t)0));
        addedRecs += (int)take.size(); ++added;
        return kStripOk;
    }
    /* the file with everybody added: their records just before the squad record (the engine writes a squad's member records first and its
       squad record last), their entries after its own, its two counts and the record count raised; every other byte as it was. Only after a
       Begin whose file reads (parsed, lay kStripOk) */
    void Write(std::vector<char>* out) const
    {
        out->clear();
        if (!parsed || lay != kStripOk) return;
        const GdcRecSpan& g = ds[dAt];
        out->reserve(dn + recs.size() + ents.size());
        out->insert(out->end(), dst, dst + 8);
        GdcPutI32(out, (int)ds.size() + addedRecs);
        out->insert(out->end(), dst + 12, dst + g.from);
        out->insert(out->end(), recs.begin(), recs.end());
        out->insert(out->end(), dst + g.from, dst + g.charCountAt);
        GdcPutI32(out, g.charCount + added);
        out->insert(out->end(), dst + g.charCountAt + 4, dst + g.instCountAt);
        GdcPutI32(out, (int)g.inst.size() + added);
        out->insert(out->end(), dst + g.instCountAt + 4, dst + g.to);
        out->insert(out->end(), ents.begin(), ents.end());
        out->insert(out->end(), dst + g.to, dst + dn);
    }
};
inline int GdcAddChar(const char* src, size_t sn, const char* dst, size_t dn, const std::string& who, std::vector<char>* out)
{
    GdcAdder a;
    a.Begin(dst, dn);
    const int r = a.Add(src, sn, who);
    if (r != kStripOk) return r;
    std::vector<char> o;
    a.Write(&o);
    /* the result less him must be dst exactly, and must scan as dst's people plus him */
    std::vector<char> back;
    if (GdcStripChar(&o[0], o.size(), who, &back, true) != kStripOk || back != std::vector<char>(dst, dst + dn)) return kStripCheck;   /* dst's members' list carried through unchanged (an entry already naming him stays: he belongs to this squad) */
    GdcScanOut before, after;
    if (!GdcScan(dst, dn, "add", &before) || !GdcScan(&o[0], o.size(), "add", &after) || after.chars.size() != before.chars.size() + 1) return kStripCheck;
    if (std::count(after.chars.begin(), after.chars.end(), who) != 1) return kStripCheck;
    out->swap(o);
    return kStripOk;
}

/* T-1139: a person the roster check copies back (addBack) may have a NEWER copy than the save's - in the record of a squad the save
   does not have (made after the save; the load cannot rebuild that squad yet, so he goes back into his old squad - design 3.3,
   decisions 1091 a / 1092 a). HeldRec = one such record: its key, seq, written-at time and people. NewestHolder = the one that holds
   who, the highest seq when several do (the last place he was recorded); every record counts, whatever the save's age (T-1578 A1);
   v.size() = none - his copy comes from the save, as before. Nobody, or a person with no hand ('?'), never matches. */
struct HeldRec
{
    std::string              key;
    unsigned long long       seq;
    long long                writtenAt;
    std::vector<std::string> chars;
    HeldRec() : seq(0), writtenAt(0) {}
};
inline size_t NewestHolder(const std::vector<HeldRec>& v, const std::string& who)
{
    size_t best = v.size();
    if (who.empty() || who[0] == '?') return best;
    for (size_t i = 0; i < v.size(); ++i)
    {
        if (std::find(v[i].chars.begin(), v[i].chars.end(), who) == v[i].chars.end()) continue;
        if (best == v.size() || v[i].seq > v[best].seq) best = i;
    }
    return best;
}
/* T-1139: what the records store's own.index says at a load. No index file, or an empty one, and no record file beside it:
   kIdxNoRecords - no records yet for this world and profile, nothing to lay over (NOT a refusal). The refusals (identityRefused):
   kIdxLost = record files but no index (or an empty one), kIdxUnreadable = the index is there but could not be read, kIdxNoHead =
   an index with no identity line, kIdxOtherWorld = its identity line names another world or profile. kIdxOk = this world's.
   probeFailed (review fold): looking for the index or the record files failed for a reason other than "not found" (access denied) -
   with no index read, that is kIdxUncheckable, a refusal: missing and unreadable are never one answer. */
const int kIdxOk = 0, kIdxNoRecords = 1, kIdxLost = 2, kIdxUnreadable = 3, kIdxNoHead = 4, kIdxOtherWorld = 5, kIdxUncheckable = 6;
inline int StoreIndexVerdict(bool exists, bool read, size_t bytes, bool recFiles, bool haveHead, bool matches, bool probeFailed = false)
{
    if (!exists || (read && bytes == 0)) return probeFailed ? kIdxUncheckable : recFiles ? kIdxLost : kIdxNoRecords;
    if (!read) return kIdxUnreadable;
    if (!haveHead) return kIdxNoHead;
    return matches ? kIdxOk : kIdxOtherWorld;
}
/* the verdict in words, for the overlay's REFUSED line and the pending-strips line */
inline const char* StoreIndexVerdictName(int v)
{
    return v == kIdxOk ? "this world's own.index" : v == kIdxNoRecords ? "no records yet for this world and profile"
         : v == kIdxLost ? "the store holds record files but no own.index (or an empty one)"
         : v == kIdxUnreadable ? "the store's own.index is there but could not be read"
         : v == kIdxNoHead ? "the store's own.index has no identity line"
         : v == kIdxOtherWorld ? "the store's own.index names another world or profile"
         : v == kIdxUncheckable ? "the store's own.index or record files could not be looked for (not a 'not found')" : "unknown";
}
/* THE ROSTER CHECK (design 3.3; review-mmo2 items 2 and 5). One squad the overlay may apply: its characters in the
   save's version and in the record. apply: in = 1 for a candidate; out = 1 when the record is laid over the save.
   conflict / empty: why it was refused (conflict: the save's version is kept; empty: a rebuilt squad with nobody left in it).
   movedIn / movedFrom (T-802): people this record took, since the save, from a squad that is not a candidate (and that
   squad's sid), for the log. stripped = 1: not a record but that other squad's save file without those people (recChars =
   the copy's characters); it is checked like any candidate, so it stands only together with the record that took them.
   restore = 1: a squad the save does not have (made or split off after the save), rebuilt from its head record (pp.sqhead,
   SquadHeadKey) and its squad record: saveChars is empty, recChars its people (RestoreVerdict decides who is one).
   fenced = 1 (T-710, savesquadforeign.h): the save's file of this squad id holds only another player's characters
   (fileChars), so saveChars is the record's own people - what is checked when the record is applied; refused, the squad
   loads that file, so the roster counts fileChars for it, never the record's people.
   T-1062 (owner decisions 1091 a, 1092 a; manager ruling: in a doubling the record's copy wins) - the check settles PER PERSON:
   addBack = people of the save's version in no squad after the load and with no left note: the caller copies each back into
   the record's load copy (GdcAddChar) and the record is applied with them (nobody is deleted: a person moved to a squad made
   after the save, which the load cannot rebuild yet, stays in his old squad - design 3.3). leftOut / leftWhy = such people
   whose left note (LeftNote: a death) keeps them out. dupSave = people of the record who stand in the load more than once (another record
   that proves another person, a save copy nobody could prove to be him, a strip that could not be made): the record is applied, every
   copy stays where it is and the caller says it. noAdd (in) = people whose copy-back the caller could not make: one of them in
   no squad refuses this squad (conflict). refusedFor (out) = the people a refused squad was refused for: they stand nowhere in the load
   with its record laid, and in the save's version they do.
   RosterCounts.moved = people applied as moved after the save; stripped = stripped squads applied; restored = restore
   candidates applied; addBack / leftOut / dupSave = people settled each way in applied squads. */
enum { kLeftDied = 1, kLeftHolder = 2 };   /* why a person of a save version is left out: a died note; he belongs to another holder now (never a note: this load only) */
struct RosterSquad
{
    std::string              key;
    std::vector<std::string> saveChars, recChars, movedIn, movedFrom, fileChars;
    std::vector<std::string> addBack, leftOut, dupSave, noAdd, refusedFor;
    std::vector<std::string> goneBack;   /* T-1578 C1 (a) fold MED 1/2: a gone squad's record people not in its save version - settled like its save people (store.cpp copies them from the record) */
    std::vector<std::string> dropRec;   /* T-1578 B1: people a NEWER record holds - taken out of this record's load copy (RosterResolve) */
    std::vector<uidkeep::Entry> uidList, uidFormer;   /* (in) the squad's own record's uid list and former members (kRecFormerKey); a stripped squad: RosterFixedSquad's; empty: none */
    std::vector<std::string>  movedAway, movedAwayAs, movedAwayIn;   /* (out) people not copied back because they load under another handle (RosterLoadsElsewhere): the handle, the squad key */
    std::vector<unsigned int> movedAwayUid;   /* (out) their uids */
    std::vector<int>         leftWhy;
    std::vector<std::string> holderOut;   /* (in) people of this squad's save version who belong to another holder now (personholder.h): never copied back into it */
    int                      apply, conflict, empty, stripped, restore, fenced;
    unsigned long long       seq;   /* the record's write number: of two records holding one person the higher keeps him */
    RosterSquad() : apply(0), conflict(0), empty(0), stripped(0), restore(0), fenced(0), seq(0) {}
};
struct RosterCounts
{
    int conflict, empty, moved, stripped, restored, addBack, leftOut, dupSave, movedAway;
    RosterCounts() : conflict(0), empty(0), moved(0), stripped(0), restored(0), addBack(0), leftOut(0), dupSave(0), movedAway(0) {}
};
inline bool RosterHas(const std::vector<std::string>& v, const std::string& p)
{
    for (std::vector<std::string>::size_type k = 0; k < v.size(); ++k) if (v[k] == p) return true;
    return false;
}
/* THE UID A LIST GIVES PERSON ID p (a full id "S=;T=;I="): the entry of p's exact id, else an entry without the index of p's serial + type
   when it is the one entry of that serial + type. 0 = none. */
inline unsigned int RosterUidIn(const std::vector<uidkeep::Entry>& v, const std::string& p)
{
    if (p.empty() || p[0] == '?') return 0;
    for (size_t i = 0; i < v.size(); ++i) if (v[i].placeholder == 0 && v[i].uid != 0 && EntryHandId(v[i]) == p) return v[i].uid;
    const std::string base = HandIdBase(p);
    unsigned int u = 0;
    int n = 0;
    for (size_t i = 0; i < v.size(); ++i)
        if (v[i].placeholder == 0 && HandId((int)v[i].serial, (int)v[i].type) == base) { ++n; u = v[i].hasIndex == 0 ? v[i].uid : 0; }
    return n == 1 ? u : 0;
}
/* THE UID A SQUAD'S OWN RECORD GIVES PERSON ID p: its uid list's, else its former members' (uidkeep.h FormerForWrite). 0 = none. */
inline unsigned int RosterUidOf(const RosterSquad& s, const std::string& p)
{
    const unsigned int u = RosterUidIn(s.uidList, p);
    return u != 0 ? u : RosterUidIn(s.uidFormer, p);
}
/* two uids of one person id: two different people? Only two known uids that differ prove it; a uid not known (0) proves nothing. The id
   leaves the squad out, so two people of two squads can share one. */
inline bool RosterOthers(unsigned int a, unsigned int b) { return a != 0 && b != 0 && a != b; }
/* are the copies with these uids and names all different people? Not when any uid is not known, two agree, or two copies of the one id bear
   one name (a clone: one person whose second body was given a uid of its own), or a name could not be read */
inline bool RosterAllOthers(const std::vector<unsigned int>& u, const std::vector<std::string>& names)
{
    for (size_t i = 0; i < u.size(); ++i)
    {
        if (i >= names.size() || names[i].empty()) return false;
        for (size_t j = 0; j < i; ++j) if (!RosterOthers(u[i], u[j]) || names[i] == names[j]) return false;
    }
    return u.size() > 1;
}
/* THE IDS TWO PEOPLE SHARE: every copy of an id met with the uid its squad's list gives him there (0: not known, says nothing); shared = the
   ids met with two uids that differ. A copy of such an id with no uid can be either of them, or a third. */
struct RosterIds
{
    std::map<std::string, unsigned int> first;
    std::set<std::string>               shared;
    RosterIds() {}
    void See(const std::string& p, unsigned int u)
    {
        if (u == 0 || p.empty() || p[0] == '?') return;
        const unsigned int was = first.insert(std::make_pair(p, u)).first->second;
        if (was != u) shared.insert(p);
    }
};
/* DOES A PERSON STAND among the copies of his id that load? at: their uids. A known uid: only a copy with that uid proves him (one whose uid
   is not known may be someone else). No uid: any copy, unless two people share the id - then none proves him. */
inline bool RosterStands(const std::vector<unsigned int>& at, unsigned int u, bool shared)
{
    if (u != 0) return std::find(at.begin(), at.end(), u) != at.end();
    return !at.empty() && !shared;
}
/* THE ORDER OF TWO RECORDS that hold one person: the higher write number first; equal numbers: the squad key that sorts first. The store
   gives every write its own number, so equal ones come only from two stores or a damaged index; any fixed order then keeps him once. */
inline bool RosterNewer(const RosterSquad& a, const RosterSquad& b) { return a.seq != b.seq ? a.seq > b.seq : a.key < b.key; }
/* people with no hand ('?' ids): their id names the file and the record in it, so it never matches between a save file and a record - only
   how many there are can be compared */
inline size_t RosterNoIds(const std::vector<std::string>& v)
{
    size_t n = 0;
    for (size_t k = 0; k < v.size(); ++k) if (!v[k].empty() && v[k][0] == '?') ++n;
    return n;
}
/* who stands more than once in one squad's people, once each ('?' ids never) */
inline std::vector<std::string> RosterTwice(const std::vector<std::string>& v)
{
    std::vector<std::string> out;
    for (size_t k = 0; k < v.size(); ++k)
        if (!v[k].empty() && v[k][0] != '?' && std::count(v.begin(), v.end(), v[k]) > 1 && !RosterHas(out, v[k])) out.push_back(v[k]);
    return out;
}
/* A PERSON WHO LOADS UNDER ANOTHER HANDLE: person id p of squad i (the caller has found him in no squad after the load)
   is the uid squad i's own record gives him (RosterUidOf), and an applied record's uid list (any squad's, squad i's too) gives that uid a
   handle that loads with that uid (count: the uids of the copies of each id that load) and that the save alone does not hold (base == 0: a handle a squad move drew after the save, F2509) - he
   is in the load already, so a copy-back would make him twice. A handle the save holds is a body of the save: two bodies sharing a uid
   are not taken for one, and p is copied back. true: *at the index of that squad, *as that handle, *uid. A record that does not load
   (apply 0) places nobody. */
inline bool RosterLoadsElsewhere(const std::vector<RosterSquad>& sq, std::vector<RosterSquad>::size_type i, const std::string& p,
                                 const std::map<std::string, std::vector<unsigned int> >& count, const std::map<std::string, int>& base,
                                 std::vector<RosterSquad>::size_type* at, std::string* as, unsigned int* uid)
{
    const unsigned int u = RosterUidOf(sq[i], p);
    if (u == 0) return false;
    for (std::vector<RosterSquad>::size_type j = 0; j < sq.size(); ++j)
    {
        if (!sq[j].apply || sq[j].stripped) continue;
        for (size_t k = 0; k < sq[j].uidList.size(); ++k)
        {
            const uidkeep::Entry& e = sq[j].uidList[k];
            if (e.uid != u || e.placeholder != 0) continue;
            const std::string h = EntryHandId(e);
            if (h == p) continue;
            std::map<std::string, std::vector<unsigned int> >::const_iterator c = count.find(h);
            if (c == count.end() || !RosterStands(c->second, u, false)) continue;
            std::map<std::string, int>::const_iterator s = base.find(h);
            if (s != base.end() && s->second > 0) continue;
            *at = j; *as = h; *uid = u;
            return true;
        }
    }
    return false;
}
/* THE ROSTER AFTER THE LOAD is every squad file of the save: `fixed` holds the characters of every squad that is not a
   candidate (their save versions), and each candidate adds what it loads: applied, its record plus the people copied back
   into it (addBack); refused, its save version, or for a fenced squad the save file's characters (fileChars - another
   player's), never the record's. The save alone (`base`) is the same with every candidate refused.
   Per person, in an applied squad that is not a restore candidate: a person of its save version in no squad after the load is
   settled - left out by a left note (`left`: person id -> LeftNote kind), else, when the uid his squad's own record gives him
   (its list or its former members) is given by an applied record's list to a handle that loads and that the save does not hold,
   not copied back (movedAway: he is in the load already under that handle - RosterLoadsElsewhere), else copied back (addBack): no record places him, so
   he stays where the save has him. A stripped squad's person in no squad is left out by his left note like anyone's (a mover who
   died after the move stays dead); with no note (the record that took him no longer loads with him) he refuses that stripped squad: no strip stands without the record that took him, and the squad loads the save's own file with him
   in it - where the save has him, his members'-list entry kept (a copy-back would lose it).
   A RECORD IS LAID (owner 2078: the world's newer records win over a save) - and NOBODY IS LOST BY IT. One exception follows from the second:
   a person of the save's version who would stand nowhere and whose copy-back could not be made (noAdd), or whom no copy-back can bring (no
   hand: '?' ids of whom the record holds fewer than the save), refuses his squad; the save's version, with him in it, is loaded.
   WHO STANDS is judged by the uid (RosterStands): a person with a known uid stands only where a copy with that uid loads.
   A PERSON TWO RECORDS HOLD (T-1578 B1): the newer record (RosterNewer) keeps him. An older copy is taken out (dropRec; a restore candidate
   left with nobody is refused, empty) only against a copy that stays: one with a known uid only when a copy with that same uid stays, one
   with no uid only when nothing shows two people under the id (RosterIds). So a copy whose uid is known is never taken out for one whose uid
   is not: both stay. seq is the records store's ONE write counter (store.cpp g_ownSeq: +1 for every own record this game writes,
   whatever its key), so the higher seq is the later write. Two-PC risk (Inferred): the counter is re-derived from THIS PC's own.index at
   open, so a player whose game wrote records from two PCs can have two counters that do not agree.
   A person who still stands more than once after that refuses nobody: he is listed (dupSave) and every copy stays - in doubt a doubled
   person, never a lost one. A squad whose save version has no character (an empty squad, or a save file that could not be read) is laid
   over like any other. A restore candidate has no save version by nature and is refused only when its record holds nobody (left). ONE
   squad is refused at a time and everything is settled again, since refusing one changes the roster. fixedUid (may be 0): the uid of each
   person of `fixed`, 0 where not known. Returns the number refused. */
inline int RosterResolve(std::vector<RosterSquad>* sq, const std::vector<std::string>& fixed, RosterCounts* rc,
                         const std::map<std::string, int>* left = 0, const std::vector<unsigned int>* fixedUid = 0)
{
    RosterCounts local;
    RosterCounts* out = rc ? rc : &local;
    *out = RosterCounts();
    int refused = 0;
    std::vector<std::vector<RosterSquad>::size_type> drained;   /* rebuilt squads refused because newer records hold everybody of theirs: judged again when a squad is refused, which may have been that keeper */
    std::vector<std::vector<std::string> > origRec;   /* T-1578 fold H1: each record's people as given - every pass starts from them */
    for (std::vector<RosterSquad>::size_type i = 0; i < sq->size(); ++i) origRec.push_back((*sq)[i].recChars);
    std::map<std::string, int> base;
    RosterIds ids;
    for (std::vector<std::string>::size_type k = 0; k < fixed.size(); ++k)
    {
        ++base[fixed[k]];
        if (fixedUid != 0 && k < fixedUid->size()) ids.See(fixed[k], (*fixedUid)[k]);
    }
    for (std::vector<RosterSquad>::size_type i = 0; i < sq->size(); ++i)
    {
        RosterSquad& s = (*sq)[i];
        s.refusedFor.clear();
        for (size_t k = 0; k < s.saveChars.size(); ++k) ids.See(s.saveChars[k], RosterUidOf(s, s.saveChars[k]));
        for (size_t k = 0; k < s.recChars.size(); ++k) ids.See(s.recChars[k], RosterUidOf(s, s.recChars[k]));
        for (size_t k = 0; k < s.goneBack.size(); ++k) ids.See(s.goneBack[k], RosterUidOf(s, s.goneBack[k]));
        const std::vector<std::string>& v = s.fenced ? s.fileChars : s.saveChars;
        for (std::vector<std::string>::size_type k = 0; k < v.size(); ++k) ++base[v[k]];
        if (s.apply && s.restore && s.recChars.empty()) { s.apply = 0; s.empty = 1; ++out->empty; ++refused; }   /* T-1578 B1: an empty save version is laid over */
    }
    for (;;)
    {
        {   /* T-1578 B1 + fold H1: A PERSON TWO APPLIED RECORDS HOLD - every pass rebuilds each record's people from its ORIGINAL list and
               drops a person only against the records still applied in this pass: the newest keeps him, every other record's copy that a
               kept copy proves to be him loses him (dropRec; not one who stands twice in that record: no one copy can be named). A keeper refused later frees him again in the older record, so nobody is dropped for a
               record that does not load. A restore candidate left with nobody is refused (empty) and the pass starts again. */
            std::map<std::string, std::vector<std::vector<RosterSquad>::size_type> > holders;
            for (std::vector<RosterSquad>::size_type i = 0; i < sq->size(); ++i)
            {
                const RosterSquad& s = (*sq)[i];
                if (!s.apply || s.stripped) continue;
                std::set<std::string> seen;
                for (std::vector<std::string>::size_type k = 0; k < origRec[i].size(); ++k)
                    if (!origRec[i][k].empty() && origRec[i][k][0] != '?' && seen.insert(origRec[i][k]).second) holders[origRec[i][k]].push_back(i);
            }
            for (std::vector<RosterSquad>::size_type i = 0; i < sq->size(); ++i) { (*sq)[i].recChars = origRec[i]; (*sq)[i].dropRec.clear(); }
            for (std::map<std::string, std::vector<std::vector<RosterSquad>::size_type> >::const_iterator h = holders.begin(); h != holders.end(); ++h)
            {
                if (h->second.size() < 2) continue;
                std::vector<std::vector<RosterSquad>::size_type> at(h->second), kept;
                for (size_t a = 1; a < at.size(); ++a)   /* the newest first */
                    for (size_t m = a; m > 0 && RosterNewer((*sq)[at[m]], (*sq)[at[m - 1]]); --m) std::swap(at[m], at[m - 1]);
                for (size_t m = 0; m < at.size(); ++m)
                {
                    RosterSquad& o = (*sq)[at[m]];
                    const unsigned int u = RosterUidOf(o, h->first);
                    std::vector<unsigned int> stay;
                    for (size_t j = 0; j < kept.size(); ++j) stay.push_back(RosterUidOf((*sq)[kept[j]], h->first));
                    if (!RosterStands(stay, u, ids.shared.count(h->first) != 0) || std::count(o.recChars.begin(), o.recChars.end(), h->first) > 1) { kept.push_back(at[m]); continue; }
                    o.recChars.erase(std::remove(o.recChars.begin(), o.recChars.end(), h->first), o.recChars.end());
                    o.dropRec.push_back(h->first);
                }
            }
            bool emptied = false;
            for (std::vector<RosterSquad>::size_type i = 0; i < sq->size(); ++i)
            {
                RosterSquad& o = (*sq)[i];
                if (o.apply && o.restore && !o.dropRec.empty() && o.recChars.empty()) { o.apply = 0; o.empty = 1; ++out->empty; ++refused; emptied = true; drained.push_back(i); }
            }
            if (emptied) continue;
        }
        std::map<std::string, std::vector<unsigned int> > count;   /* every copy that loads: person id -> the uid of each */
        for (std::vector<std::string>::size_type k = 0; k < fixed.size(); ++k) count[fixed[k]].push_back(fixedUid != 0 && k < fixedUid->size() ? (*fixedUid)[k] : 0);
        for (std::vector<RosterSquad>::size_type i = 0; i < sq->size(); ++i)
        {
            RosterSquad& s = (*sq)[i];
            s.addBack.clear(); s.leftOut.clear(); s.leftWhy.clear(); s.dupSave.clear();
            s.movedAway.clear(); s.movedAwayAs.clear(); s.movedAwayIn.clear(); s.movedAwayUid.clear();
            const std::vector<std::string>& v = s.apply ? s.recChars : s.fenced ? s.fileChars : s.saveChars;   /* refused: what the squad loads */
            for (std::vector<std::string>::size_type k = 0; k < v.size(); ++k) count[v[k]].push_back(!s.apply && s.fenced ? 0 : RosterUidOf(s, v[k]));
        }
        /* settle each person of an applied squad's save version who is in no squad after the load */
        std::vector<std::pair<size_t, std::string> > open;   /* squad, person: neither standing nor settled when his squad was judged */
        for (std::vector<RosterSquad>::size_type i = 0; i < sq->size(); ++i)
        {
            RosterSquad& s = (*sq)[i];
            if (!s.apply || s.restore) continue;   /* a stripped squad keeps the left-note step (a mover who died stays out); only its copy-back is skipped */
            std::vector<std::string> cand(s.saveChars);   /* T-1578 C1 (a) fold: a gone squad's record people beside its save's */
            for (size_t g = 0; g < s.goneBack.size(); ++g) if (!RosterHas(cand, s.goneBack[g])) cand.push_back(s.goneBack[g]);
            const size_t noIdHere = RosterNoIds(origRec[i]);
            size_t noId = 0;
            std::set<std::string> judged;
            for (std::vector<std::string>::size_type k = 0; k < cand.size(); ++k)
            {
                const std::string& p = cand[k];
                if (p.empty()) continue;
                if (p[0] == '?')
                {   /* as many as the record holds are its own; the rest cannot be found nor copied back */
                    if (++noId > noIdHere) open.push_back(std::make_pair((size_t)i, p));
                    continue;
                }
                if (!judged.insert(p).second || RosterHas(s.recChars, p)) continue;
                const unsigned int u = RosterUidOf(s, p);
                if (RosterStands(count[p], u, ids.shared.count(p) != 0)) continue;
                if (RosterHas(s.noAdd, p)) { open.push_back(std::make_pair((size_t)i, p)); continue; }
                if (RosterHas(s.holderOut, p)) { s.leftOut.push_back(p); s.leftWhy.push_back(kLeftHolder); continue; }
                if (left != 0)
                {
                    std::map<std::string, int>::const_iterator ln = left->find(p);
                    if (ln != left->end()) { s.leftOut.push_back(p); s.leftWhy.push_back(ln->second); continue; }
                }
                if (s.stripped) { open.push_back(std::make_pair((size_t)i, p)); continue; }   /* T-1578 re-check 2: no copy-back into a stripped copy - an unsettled mover refuses it (the save's file, him in it) */
                {   /* the person loads already under another handle a record gives his uid: not copied back */
                    std::vector<RosterSquad>::size_type at = 0;
                    std::string as;
                    unsigned int uid = 0;
                    if (RosterLoadsElsewhere(*sq, i, p, count, base, &at, &as, &uid))
                    {
                        s.movedAway.push_back(p); s.movedAwayAs.push_back(as); s.movedAwayIn.push_back((*sq)[at].key); s.movedAwayUid.push_back(uid);
                        continue;
                    }
                }
                s.addBack.push_back(p);
                count[p].push_back(u);
            }
        }
        std::vector<RosterSquad>::size_type bad = sq->size();   /* the first squad with a person of its save version who still stands nowhere (a later squad may have copied him back) */
        for (size_t k = 0; k < open.size(); ++k)
        {
            const std::string& p = open[k].second;
            if (bad != sq->size() && open[k].first != bad) break;
            if (p[0] != '?' && RosterStands(count[p], RosterUidOf((*sq)[open[k].first], p), ids.shared.count(p) != 0)) continue;
            bad = open[k].first;
            (*sq)[bad].refusedFor.push_back(p);
        }
        if (bad == sq->size())
        {
            for (std::vector<RosterSquad>::size_type i = 0; i < sq->size(); ++i)
            {
                RosterSquad& s = (*sq)[i];
                if (!s.apply) continue;
                if (s.stripped) ++out->stripped; else out->moved += (int)s.movedIn.size();
                if (s.restore) ++out->restored;
                for (std::vector<std::string>::size_type k = 0; k < s.recChars.size(); ++k)
                    if (count[s.recChars[k]].size() > 1 && !RosterHas(s.dupSave, s.recChars[k])) s.dupSave.push_back(s.recChars[k]);
                for (std::vector<std::string>::size_type k = 0; k < s.addBack.size(); ++k)   /* copied back beside a copy that does not prove him */
                    if (count[s.addBack[k]].size() > 1 && !RosterHas(s.dupSave, s.addBack[k])) s.dupSave.push_back(s.addBack[k]);
                out->addBack += (int)s.addBack.size(); out->leftOut += (int)s.leftOut.size(); out->dupSave += (int)s.dupSave.size(); out->movedAway += (int)s.movedAway.size();
            }
            return refused;
        }
        RosterSquad& b = (*sq)[bad];
        b.apply = 0;
        b.conflict = 1; ++out->conflict;
        ++refused;
        for (std::vector<std::vector<RosterSquad>::size_type>::size_type d = 0; d < drained.size(); ++d) { (*sq)[drained[d]].apply = 1; (*sq)[drained[d]].empty = 0; --out->empty; --refused; }
        drained.clear();
    }
}

/* MOVED AFTER THE SAVE (T-802; owner rule: records win). A squad that is not a candidate loads its save file (part of `fixed`); a person of
   it whom a candidate's record holds left it after the save. Each such person is one move: cand = the candidate that takes him (index into
   sq), from = the squad he left (index into fx). The caller loads that squad from a copy of its save file without him (GdcStripMember) and
   adds it to sq as a stripped candidate. Which save copies are him:
     - ONE taker per person: the newest applying record that holds him (RosterNewer), whatever other records hold him - the older ones lose
       him in the roster check, and a stale record of a rebuilt squad never blocks the newer one;
     - a copy whose squad's list (the save file's own, else the world server's record) gives him the uid a record that holds him gives (uidList) is him: a move, from every
       such squad;
     - a copy with a uid that differs from every record's is another person: it stays;
     - with no proof he is moved only when that is the ONE copy it can be: no copy is proven to be him, a single save squad outside the
       candidates holds one, no candidate's save version holds him, and nothing shows two people under the id (RosterIds). Any other copy
       with no proof stays, and the roster check lists him (dupSave): in doubt a doubled person, never a lost one.
   A person with no hand ('?' id) is never a move. The caller sets every record's seq, uidList and uidFormer. */
struct RosterFixedSquad
{
    std::string              key;
    std::vector<std::string> chars;
    std::vector<uidkeep::Entry> uidList;   /* (in) the members' list the save file carries, else that of the squad's record on the world server; empty: none, nothing proven */
    RosterFixedSquad() {}
};
struct RosterMove
{
    std::vector<RosterSquad>::size_type cand;
    std::vector<RosterFixedSquad>::size_type from;
    std::string who;
    RosterMove() : cand(0), from(0) {}
};
inline void RosterFindMoves(const std::vector<RosterSquad>& sq, const std::vector<RosterFixedSquad>& fx, std::vector<RosterMove>* moves)
{
    moves->clear();
    std::set<std::string> inCandSave;
    RosterIds ids;
    std::map<std::string, std::vector<std::vector<RosterSquad>::size_type> > holders;   /* the applying records that hold him, the newest first */
    std::map<std::string, std::vector<std::vector<RosterFixedSquad>::size_type> > at;   /* the save squads outside the candidates that hold him */
    for (std::vector<RosterSquad>::size_type i = 0; i < sq.size(); ++i)
    {
        inCandSave.insert(sq[i].saveChars.begin(), sq[i].saveChars.end());
        for (size_t k = 0; k < sq[i].saveChars.size(); ++k) ids.See(sq[i].saveChars[k], RosterUidOf(sq[i], sq[i].saveChars[k]));
        for (size_t k = 0; k < sq[i].recChars.size(); ++k) ids.See(sq[i].recChars[k], RosterUidOf(sq[i], sq[i].recChars[k]));
        if (!sq[i].apply || sq[i].stripped) continue;
        std::set<std::string> seen;
        for (std::vector<std::string>::size_type k = 0; k < sq[i].recChars.size(); ++k)
        {
            const std::string& p = sq[i].recChars[k];
            if (p.empty() || p[0] == '?' || !seen.insert(p).second) continue;
            std::vector<std::vector<RosterSquad>::size_type>& h = holders[p];
            size_t pos = h.size();
            while (pos > 0 && RosterNewer(sq[i], sq[h[pos - 1]])) --pos;
            h.insert(h.begin() + (long)pos, i);
        }
    }
    for (std::vector<RosterFixedSquad>::size_type f = 0; f < fx.size(); ++f)
        for (std::vector<std::string>::size_type k = 0; k < fx[f].chars.size(); ++k)
        {
            const std::string& p = fx[f].chars[k];
            if (holders.find(p) == holders.end()) continue;
            ids.See(p, RosterUidIn(fx[f].uidList, p));
            std::vector<std::vector<RosterFixedSquad>::size_type>& a = at[p];
            if (a.empty() || a.back() != f) a.push_back(f);
        }
    for (std::vector<RosterSquad>::size_type i = 0; i < sq.size(); ++i)   /* the takers in order, each one's people in its record's order */
    {
        if (!sq[i].apply || sq[i].stripped) continue;
        std::set<std::string> done;
        for (std::vector<std::string>::size_type k = 0; k < sq[i].recChars.size(); ++k)
        {
            const std::string& p = sq[i].recChars[k];
            if (at.find(p) == at.end() || !done.insert(p).second) continue;
            const std::vector<std::vector<RosterSquad>::size_type>& h = holders[p];
            const std::vector<std::vector<RosterFixedSquad>::size_type>& a = at[p];
            std::vector<unsigned int> hu;
            for (size_t m = 0; m < h.size(); ++m) hu.push_back(RosterUidOf(sq[h[m]], p));
            std::vector<std::vector<RosterFixedSquad>::size_type> unproven;
            bool found = false;   /* a copy proven to be him */
            for (size_t m = 0; m < a.size(); ++m)
            {
                const unsigned int u = RosterUidIn(fx[a[m]].uidList, p);
                size_t same = h.size();
                bool open = false;
                for (size_t j = 0; j < h.size(); ++j)
                {
                    if (u != 0 && hu[j] == u && same == h.size()) same = j;
                    if (!RosterOthers(u, hu[j])) open = true;
                }
                if (same < h.size()) { found = true; if (h[same] == i) { RosterMove mv; mv.cand = i; mv.from = a[m]; mv.who = p; moves->push_back(mv); } }
                else if (open) unproven.push_back(a[m]);
            }
            if (h[0] == i && unproven.size() == 1 && !found && ids.shared.count(p) == 0 && inCandSave.count(p) == 0)
            {
                RosterMove mv; mv.cand = i; mv.from = unproven[0]; mv.who = p;
                moves->push_back(mv);
            }
        }
    }
}

/* THE LEFT NOTES (T-1062). Why a person of this game left his squad, kept in the records store (LeftNoteFile(), a local file
   beside the records; never sent anywhere) so that a load whose newer record no longer holds him knows: a death is noted when
   this game snapshots its own dead (resurrect.cpp TakeSnapshot), before the squad write that drops him (OwnWriteSquad waits
   for the snapshot). One line per person: "pl1\t<person id (serial + type)>\t<kind>\t<unix time>\n"; a newer note of the same
   person replaces the older. T-1398: a note made with the store's write counter at the death known is
   "pl2\t<id>\t<kind>\t<unix time>\t<counter>\n" (the last record number handed out when he died - every record written before the
   death has one at or below it); pl1 still reads (seq 0 = not known, judged by its time). pl2 is for this version only: an older
   build reads a pl2 line as a bad line and drops it (review LOW 3, not pursued). The store's counter is raised at each open to at
   least the highest pl2 counter in its notes (LeftNoteMaxSeq), so no later record ever has a number at or below an older death's.
   A note counts only for a save older than it (LeftNoteHonoured): a load of a save made before the death brings the person back
   with the same hand, and a later save of that world holds him alive - a note older than the loaded save says nothing of him.
   A landed save drops no note: any older named save may be loaded next, and for it the note still counts. The file is bounded by
   one note per person and the count cap kLeftNoteHardCap, past which the oldest note goes (its drops counted and logged). Pure:
   no disk. */
struct LeftNote
{
    std::string who;
    int         kind;
    long long   at;
    unsigned long long seq;   /* T-1398: the store's write counter at the death; 0 = not known (a pl1 line) */
    unsigned int uid;   /* T-1575 F2495: the person's uid (a pl3 line); 0 = not known (pl1 / pl2) */
    LeftNote() : kind(0), at(0), seq(0), uid(0) {}
};
/* The died note a 0.4.6 game wrote (its OwnLeftNoteDeath): the person id without the handle index (HandId), no uid, and the store's
   write counter at the death - LeftNoteFormat makes it a pl2 line, or pl1 when the counter is 0. The DEV test lever
   `resurrect old046` writes it (store.cpp OwnLeftNoteDeathOld046). */
inline LeftNote LeftNoteOld046(int serial, int type, long long at, unsigned long long seq)
{
    LeftNote e; e.who = HandId(serial, type); e.kind = kLeftDied; e.at = at; e.seq = seq; e.uid = 0;
    return e;
}
inline bool LeftFieldOk(const std::string& s)
{
    if (s.empty()) return false;
    for (std::string::size_type i = 0; i < s.size(); ++i) if (s[i] == '\t' || s[i] == '\r' || s[i] == '\n') return false;
    return true;
}
inline const char* LeftNoteFile() { return "pp.left.notes"; }
const size_t kLeftNoteHardCap = 4096;
inline const char* LeftKindName(int k) { return k == kLeftDied ? "died" : k == kLeftHolder ? "with another holder" : "?"; }
inline bool LeftNoteFormat(const LeftNote& e, std::string* out)
{
    if (!LeftFieldOk(e.who) || e.kind != kLeftDied || e.at < 0) return false;
    char b[80];
    if (e.uid != 0 && HandIdHasIndex(e.who))   /* T-1575 F2495: "pl3\tU=<uid>\t<full id>\t<kind>\t<unix time>\t<counter>\n" - matched by uid through the records' lists */
    {
        char u[24]; std::sprintf(u, "U=%u", e.uid);
        std::sprintf(b, "\t%d\t%lld\t%llu\n", e.kind, e.at, e.seq);
        *out = std::string("pl3\t") + u + "\t" + e.who + b;
        return true;
    }
    if (e.seq > 0) { std::sprintf(b, "\t%d\t%lld\t%llu\n", e.kind, e.at, e.seq); *out = "pl2\t" + e.who + b; return true; }   /* T-1398 */
    std::sprintf(b, "\t%d\t%lld\n", e.kind, e.at);
    *out = "pl1\t" + e.who + b;
    return true;
}
inline bool LeftNoteParse(const std::string& lineIn, LeftNote* e)
{
    std::string line = lineIn;
    while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == '\n')) line.erase(line.size() - 1);
    std::vector<std::string> f;
    std::string::size_type from = 0;
    for (;;)
    {
        const std::string::size_type tb = line.find('\t', from);
        if (tb == std::string::npos) { f.push_back(line.substr(from)); break; }
        f.push_back(line.substr(from, tb - from)); from = tb + 1;
    }
    unsigned long long k = 0, t = 0, q = 0;
    if (f.size() == 6 && f[0] == "pl3")   /* T-1575 F2495: the uid and the full id */
    {
        unsigned long long u = 0;
        if (f[1].size() < 3 || f[1].compare(0, 2, "U=") != 0 || !ParseULL(f[1].substr(2), &u) || u == 0 || u > 0xFFFFFFFFULL) return false;
        if (!LeftFieldOk(f[2]) || !HandIdHasIndex(f[2]) || !ParseULL(f[3], &k) || k != (unsigned long long)kLeftDied || !ParseULL(f[4], &t) || !ParseULL(f[5], &q)) return false;
        e->who = f[2]; e->kind = (int)k; e->at = (long long)t; e->seq = q; e->uid = (unsigned int)u;
        return true;
    }
    const bool v2 = f.size() == 5 && f[0] == "pl2";   /* T-1398: the write counter at the death */
    if (!v2 && (f.size() != 4 || f[0] != "pl1")) return false;
    if (!LeftFieldOk(f[1]) || !ParseULL(f[2], &k) || k != (unsigned long long)kLeftDied || !ParseULL(f[3], &t)) return false;
    if (v2 && (!ParseULL(f[4], &q) || q == 0)) return false;
    e->who = f[1]; e->kind = (int)k; e->at = (long long)t; e->seq = q; e->uid = 0;
    return true;
}
/* a newer note of the same person replaces the older; past the hard cap the oldest goes. Returns the notes the cap dropped. */
inline int LeftNoteAdd(std::vector<LeftNote>* v, const LeftNote& e)
{
    for (std::vector<LeftNote>::iterator it = v->begin(); it != v->end(); )
        if (it->who == e.who || (e.uid != 0 && it->uid == e.uid)) it = v->erase(it); else ++it;   /* T-1575 F2495: one note per uid too */
    v->push_back(e);
    int dropped = 0;
    while (v->size() > kLeftNoteHardCap) { v->erase(v->begin()); ++dropped; }
    return dropped;
}
/* every line that parses, in order (LeftNoteAdd's rule); returns the lines that did not; *capDropped (optional) = notes the
   hard cap dropped */
inline int LeftNoteParseAll(const std::string& text, std::vector<LeftNote>* out, int* capDropped = 0)
{
    out->clear();
    int bad = 0, cap = 0;
    if (capDropped) *capDropped = 0;
    std::string::size_type from = 0;
    while (from < text.size())
    {
        std::string::size_type nl = text.find('\n', from);
        if (nl == std::string::npos) nl = text.size();
        const std::string line = text.substr(from, nl - from);
        from = nl + 1;
        if (line.empty() || line == "\r") continue;
        LeftNote e;
        if (LeftNoteParse(line, &e)) cap += LeftNoteAdd(out, e); else ++bad;
    }
    if (capDropped) *capDropped = cap;
    return bad;
}
inline std::string LeftNoteText(const std::vector<LeftNote>& v)
{
    std::string t, l;
    for (size_t i = 0; i < v.size(); ++i) if (LeftNoteFormat(v[i], &l)) t += l;
    return t;
}
/* saveAt: the loaded save's unix time (its mark's, else its quick.save file's); < 0 = unknown, every note counts. A death in the
   save's own second counts: a save made after the death does not hold him, so the question does not arise for it. */
inline bool LeftNoteHonoured(const LeftNote& e, long long saveAt) { return saveAt < 0 || e.at >= saveAt; }
/* the roster check's view: person id -> kind, the notes honoured for this save only; *stale (optional) = notes older than it */
inline void LeftNoteMap(const std::vector<LeftNote>& v, std::map<std::string, int>* m, long long saveAt = -1, int* stale = 0)
{
    m->clear();
    int st = 0;
    for (size_t i = 0; i < v.size(); ++i)
    {
        if (LeftNoteHonoured(v[i], saveAt)) (*m)[v[i].who] = v[i].kind;
        else ++st;
    }
    if (stale) *stale = st;
}
/* T-1575 F2495: THE NOTES AS ONE LOAD JUDGES THEM (StaleHolders, LeftNoteMap): each note's id resolved against `scope`, the full ids of
   the characters in that load's save and records. A pl3 note goes by its uid through the records' lists (uidFull: uid -> the full id
   a list gives it; its own full id when the lists do not name the uid or name one not in scope). A pl1 / pl2 note (no index) counts
   only when exactly one character in scope has its serial + type (WhoAt) and then names that character; with twins it counts for
   neither (left out, *twins counted); with none it is kept as it is (it matches nobody). The stored notes are not changed. */
inline std::vector<LeftNote> LeftNotesResolve(const std::vector<LeftNote>& v, const std::vector<std::string>& scope,
                                              const std::map<unsigned int, std::string>& uidFull, int* twins = 0)
{
    std::vector<LeftNote> out;
    int tw = 0;
    for (size_t i = 0; i < v.size(); ++i)
    {
        LeftNote n = v[i];
        if (n.uid != 0)
        {
            const std::map<unsigned int, std::string>::const_iterator f = uidFull.find(n.uid);
            if (f != uidFull.end() && std::find(scope.begin(), scope.end(), f->second) != scope.end()) n.who = f->second;
        }
        else if (!HandIdHasIndex(n.who))
        {
            int t = 0;
            const int at = WhoAt(scope, n.who, &t);
            if (t != 0) { ++tw; continue; }
            if (at >= 0) n.who = scope[(size_t)at];
        }
        out.push_back(n);
    }
    if (twins != 0) *twins = tw;
    return out;
}
/* T-1398 fold (review MED 1): the highest write counter any note carries (0 = none) - the records store's counter is raised to at least
   this at its open, since a counter carried from another store, or records queued but lost when the game was killed, can leave the
   index's highest number below a note's */
inline unsigned long long LeftNoteMaxSeq(const std::vector<LeftNote>& v)
{
    unsigned long long m = 0;
    for (size_t i = 0; i < v.size(); ++i) if (v[i].seq > m) m = v[i].seq;
    return m;
}
/* T-1398 (F1169): THE PEOPLE A SQUAD RECORD HOLDS WHO DIED AFTER IT WAS WRITTEN - stripped from the record's load copy, so the left
   note then keeps them out (RosterResolve). A death that empties a squad writes no record (the squad leaves the writer), so its last
   record holds him alive; laid over a save older than the death, it brought him back. A person counts when a died note of his counts
   for this save (LeftNoteHonoured) and the note is not older than the record: by the write counter when the note has one (note seq at
   or above the record's - the record was handed out before the death), else by time (note at or after the record's write second - a
   squad write after a death waits for the note and no longer holds him, so a tie is a record from before it). recChars order, once
   each; ids with no hand ('?') never match. Pure. */
inline std::vector<std::string> StaleHolders(const std::vector<LeftNote>& notes, const std::vector<std::string>& recChars,
                                             unsigned long long recSeq, long long recAt, long long saveAt)
{
    std::vector<std::string> out;
    for (size_t k = 0; k < recChars.size(); ++k)
    {
        const std::string& p = recChars[k];
        if (p.empty() || p[0] == '?' || std::find(out.begin(), out.end(), p) != out.end()) continue;
        for (size_t i = 0; i < notes.size(); ++i)
        {
            const LeftNote& n = notes[i];
            if (n.who != p || n.kind != kLeftDied || !LeftNoteHonoured(n, saveAt)) continue;
            if (n.seq > 0 ? n.seq >= recSeq : n.at >= recAt) { out.push_back(p); break; }
        }
    }
    return out;
}
/* T-1578 (owner 2078: the server always wins): THE WORLD SERVER'S FALLEN ROWS AS THE STRIP'S SECOND SOURCE (StaleHolders, the died
   notes, stays the first). A person a laid record lists whose death the world server's fallen list holds with its own-record write number
   (recSeq, fallenwire.h form 5) at or above the record's number - the record was handed out before the death - is stripped from its load
   copy like a died-note holder. No clock is read. A row of recSeq 0 (unknown) counts for nobody; a row's uid names its person through the
   records' lists (uidFull: uid -> full id, as LeftNotesResolve); a uid the lists do not name, or an id with no hand ('?'), matches nobody.
   recChars order, once each. Pure. */
struct FallenSeqRow { unsigned int uid; unsigned long long recSeq; FallenSeqRow() : uid(0), recSeq(0) {} FallenSeqRow(unsigned int u, unsigned long long s) : uid(u), recSeq(s) {} };
inline std::vector<std::string> FallenStaleHolders(const std::vector<FallenSeqRow>& rows, const std::map<unsigned int, std::string>& uidFull,
                                                   const std::vector<std::string>& recChars, unsigned long long recSeq)
{
    std::vector<std::string> named;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (rows[i].uid == 0 || rows[i].recSeq == 0 || rows[i].recSeq < recSeq) continue;
        const std::map<unsigned int, std::string>::const_iterator f = uidFull.find(rows[i].uid);
        if (f == uidFull.end() || f->second.empty() || f->second[0] == '?') continue;
        named.push_back(f->second);
    }
    std::vector<std::string> out;
    for (size_t k = 0; k < recChars.size(); ++k)
    {
        const std::string& p = recChars[k];
        if (p.empty() || p[0] == '?' || std::find(out.begin(), out.end(), p) != out.end()) continue;
        if (std::find(named.begin(), named.end(), p) != named.end()) out.push_back(p);
    }
    return out;
}
/* THE DEAD OF A SQUAD'S SAVE VERSION THE WORLD SERVER'S FALLEN LIST PROVES (used when the died notes cannot be read): the people of s's save
   version whose uid (RosterUidOf: his squad's own record or its former members) has a fallen row. Not one whom a record this load does not
   lay (held) holds after that death - its number above the row's, or a row with no number (0): he was brought back, or it cannot be told.
   saveChars order. Pure. */
inline std::vector<std::string> FallenSaveDead(const std::vector<FallenSeqRow>& rows, const RosterSquad& s, const std::vector<HeldRec>& held)
{
    std::vector<std::string> out;
    for (size_t k = 0; k < s.saveChars.size(); ++k)
    {
        const std::string& p = s.saveChars[k];
        const unsigned int u = RosterUidOf(s, p);
        if (u == 0) continue;
        const size_t h = NewestHolder(held, p);
        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i].uid == u && (h >= held.size() || (rows[i].recSeq != 0 && held[h].seq <= rows[i].recSeq))) { out.push_back(p); break; }
    }
    return out;
}
/* T-1578 review fold 3: DOES A RECORD'S PEOPLE LIST NAME THE PERSON OF HAND (serial, type, index)? 1 = by his full id, or by an id written
   without the index (HandId(serial, type) - an older record); -1 = not named, but the list has a person whose hand did not read ('?') who
   could be him; 0 = not named. A full id of the same serial and type with another index is another person (a twin). Pure. */
inline int RecordListsHand(const std::vector<std::string>& chars, int serial, int type, int index)
{
    const std::string full = HandIdFull(serial, type, index), base = HandId(serial, type);
    bool noHand = false;
    for (size_t k = 0; k < chars.size(); ++k)
    {
        if (chars[k] == full || chars[k] == base) return 1;
        if (!chars[k].empty() && chars[k][0] == '?') noHand = true;
    }
    return noHand ? -1 : 0;
}
/* 1 = the person of hand (serial, type, index) is among `people`: those this load copied back from the save's file, his id -> the squad he was
   put back into (full ids; an id without the index only where the save's own hand has none). haveIndex 0: no handle of his is known here (he is
   not loaded, or two loaded people share his serial and type), so a second person with the same two, whom his own squad's record laid, could be
   the one asked for. Then 1 only for the one of them he can be (WhoAt; none when two were put back) and only when the asked line names, in
   squadKey, the squad he was put back into */
inline int FromSaveHas(const std::map<std::string, std::string>& people, int serial, int type, bool haveIndex, int index, const std::string& squadKey)
{
    if (people.empty()) return 0;
    std::vector<std::string> ids;
    for (std::map<std::string, std::string>::const_iterator p = people.begin(); p != people.end(); ++p) ids.push_back(p->first);
    if (haveIndex) return RecordListsHand(ids, serial, type, index) == 1 ? 1 : 0;
    const int at = WhoAt(ids, HandId(serial, type));
    return (at >= 0 && !squadKey.empty() && people.find(ids[(size_t)at])->second == squadKey) ? 1 : 0;
}
/* T-1578 review folds 1-3: THE COPIES ONE LOAD MADE OF THIS PLAYER'S SQUADS, as the fallen list's load rule asks them (store.cpp
   OwnLaidNewestWith): each copy's own-record number, its people, laid (1: the engine loaded it; 0: refused, failed or never loaded) and
   rebuilt (1: a squad the load rebuilt from its record - built after the load, so not known to be in the world) and unread (1: a record
   the load refused before its people could be read - its check value or its decode failed - so it could list anyone of this player's). */
/* T-1578 (a row with no write number): fromServer - 1 = this copy is the world server's own copy of its key (the last clean take's index
   row for the key has this very write number: taken, or the same as the folder's); 0 = this folder's copy the world server does not hold
   (a newer local copy kept and sent, or a key the world holds nothing for); -1 = not known (a copy refused before the roster check, or a
   rebuilt squad: its key is not kept beside it). srvAt - with fromServer 1, the world server's stored write time of that copy (its index row's at: the record's own write
   time, unix seconds on the clock of the PC that wrote it; 0 = the world server holds no time for it). */
struct LaidCopy { unsigned long long seq; std::vector<std::string> chars; int laid, rebuilt, unread, fromServer; unsigned long long srvAt;
                  LaidCopy() : seq(0), laid(0), rebuilt(0), unread(0), fromServer(-1), srvAt(0) {} };
const int kLaidWaitNotLaid = -2;   /* a copy numbered after the death that could list him was not laid (refused, failed): unknown, not older */
const int kLaidWaitRebuilt = -3;   /* a squad rebuilt at this load from a record numbered after the death could hold him */
const int kLaidWaitNoHand  = -4;   /* a laid copy numbered after the death has a person whose hand did not read */
const int kLaidWaitUnread  = -5;   /* a record of this player's refused at this load whose people did not read: it waits for every death */
const int kLaidWaitTime    = -6;   /* T-1578 (a row with no write number): a copy that could list him whose time cannot be set against the death's -
                                      not known to be the world server's, the world server holds no time for it, or saved within kDeathClockMargin of the death */
/* A squad record this load refused before the roster check (store.cpp OwnOverlayPrepare: a record whose check value or decode failed, one
   past the load's squad cap, one whose load copy was not written, a squad the save lacks whose rebuild was refused): never laid. chars =
   its people when they read - the judge then waits when its index number is after the death and it could list him; 0 = its people did not
   read (unread) - the judge waits for every death of this player's at this load, whatever its number. Pure. */
inline LaidCopy LaidEarlyRefusal(unsigned long long seq, const std::vector<std::string>* chars)
{
    LaidCopy c; c.seq = seq; c.laid = 0; c.rebuilt = 0;
    if (chars != 0) c.chars = *chars; else c.unread = 1;
    return c;
}
/* 1 = *w the newest LAID copy that names him (rebuilt copies numbered at or before the death count as laid); 0 = none names him; a
   kLaidWait* code when a copy numbered after the death (seq > recSeq) could list him and is not a plain laid copy naming him;
   kLaidWaitUnread when any copy's people did not read, whatever its number. Pure. */
inline int LaidNewestJudge(const std::vector<LaidCopy>& copies, int serial, int type, int index, unsigned long long recSeq, unsigned long long* w)
{
    *w = 0;
    int found = 0;
    for (size_t i = 0; i < copies.size(); ++i)
    {
        const LaidCopy& c = copies[i];
        if (c.unread != 0) return kLaidWaitUnread;
        const int m = RecordListsHand(c.chars, serial, type, index);
        if (m == 0) continue;
        if (c.seq > recSeq)
        {
            if (c.laid == 0) return kLaidWaitNotLaid;
            if (c.rebuilt != 0) return kLaidWaitRebuilt;
            if (m < 0) return kLaidWaitNoHand;
        }
        if (m == 1 && c.laid != 0)
        {
            if (found == 0 || c.seq > *w) *w = c.seq;
            found = 1;
        }
    }
    return found;
}
/* T-1578 (a fallen row with no write number - recSeq 0, every row of a 0.4.6 world): DOES A WORLD SERVER COPY SAVED AFTER THE DEATH LIST
   HIM? Only the world server's own copies speak (fromServer 1); this folder's copies the world server does not hold are passed over. The
   copy's time is its srvAt (the world server's stored write time of the record), set against diedUnix (the death's wall time in the row).
   Both are player-side clocks: diedUnix the dying player's game's clock at the snapshot, srvAt the clock of the PC whose game wrote that
   record - possibly another PC, so the two may disagree; a copy within kDeathClockMargin seconds of the death either side is not ordered
   against it (it waits). 1 = *at the latest such copy that is laid and names him by his id (saved more than the margin after the death);
   0 = none (every world server copy naming him was saved more than the margin before the death, or none names him); a kLaidWait* code when
   it cannot be told: any copy's people did not read (kLaidWaitUnread); a copy that could list him is not known to be the world server's,
   has no stored time, or was saved within the margin of the death (kLaidWaitTime); a world
   server copy saved after the death that could list him was not laid (kLaidWaitNotLaid), was a squad rebuilt at this load
   (kLaidWaitRebuilt) or has a person whose hand did not read (kLaidWaitNoHand). Pure. */
const unsigned long long kDeathClockMargin = 120;   /* seconds: the left note's own file margin (kLeftNoteFileMargin) - two player clocks, two PCs */
inline int LaidServerAfterJudge(const std::vector<LaidCopy>& copies, int serial, int type, int index, unsigned long long diedUnix, unsigned long long* at)
{
    *at = 0;
    int found = 0;
    for (size_t i = 0; i < copies.size(); ++i)
    {
        const LaidCopy& c = copies[i];
        if (c.unread != 0) return kLaidWaitUnread;
        const int m = RecordListsHand(c.chars, serial, type, index);
        if (m == 0 || c.fromServer == 0) continue;
        if (c.fromServer < 0) return c.laid == 0 ? kLaidWaitNotLaid : c.rebuilt != 0 ? kLaidWaitRebuilt : kLaidWaitTime;
        if (c.srvAt == 0) return kLaidWaitTime;
        const unsigned long long gap = c.srvAt > diedUnix ? c.srvAt - diedUnix : diedUnix - c.srvAt;
        if (gap <= kDeathClockMargin) return kLaidWaitTime;   /* review fold (finding 2): too close to order across two clocks */
        if (c.srvAt < diedUnix) continue;
        if (c.laid == 0) return kLaidWaitNotLaid;
        if (c.rebuilt != 0) return kLaidWaitRebuilt;
        if (m < 0) return kLaidWaitNoHand;
        if (found == 0 || c.srvAt > *at) *at = c.srvAt;
        found = 1;
    }
    return found;
}
/* THE LOADED SAVE'S TIME the notes are judged against (LeftNoteHonoured): its mark's time when it has a mark of this store (taken
   at the save's request, before the world is captured); else its quick.save file's last write time less kLeftNoteFileMargin
   seconds, since the file is written after the world was captured and a death while the save ran is not in it; else -1 (unknown,
   every note counts). The margin is the mark's own slow-save bound (120 s, kOwnMarkWaitMs): a save still going after that is
   reported slow. A death up to that long before the save began then counts too: that save was made after it, so it holds him
   dead or not at all, and keeping him out agrees with it. */
const long long kLeftNoteFileMargin = 120;
inline long long LeftNoteSaveAt(bool haveMark, long long markAt, bool haveFileTime, long long fileTime)
{
    if (haveMark) return markAt;
    if (!haveFileTime) return -1;
    return fileTime > kLeftNoteFileMargin ? fileTime - kLeftNoteFileMargin : 0;
}
/* THE ALIVE RULE'S EXCEPTION (resurrect.cpp Reconcile): a fallen-list row of this game whose character is alive in the loaded
   world is reported ALIVE (the save predates the death) - unless a died note of that hand serial counts for the loaded save
   (LeftNoteHonoured): the death came after the save, and the save's older version brought him back only because his squad's
   newer record was refused at this load (or he had none). The death then stands: no ALIVE, the world server keeps the row.
   serial 0 = unknown: the exception does not apply. T-1575 F2495 review fold 5: uid the row's uid (0 unknown) - a pl3 note (it carries
   its uid) counts by uid, so a twin's death never holds the other twin's row; a pl1 / pl2 note (no uid, no index) by its hand serial as before. */
inline bool LeftNoteHoldsDeath(const std::vector<LeftNote>& v, unsigned int serial, long long saveAt, unsigned int uid = 0)
{
    if (serial == 0) return false;
    char b[24];
    std::sprintf(b, "S=%d;", (int)serial);
    const std::string pre(b);
    for (size_t i = 0; i < v.size(); ++i)
    {
        if (v[i].kind != kLeftDied || !LeftNoteHonoured(v[i], saveAt)) continue;
        if (v[i].uid != 0 && uid != 0) { if (v[i].uid == uid) return true; continue; }   /* a pl3 note: by uid */
        if (v[i].who.compare(0, pre.size(), pre) == 0) return true;
    }
    return false;
}
/* THE ROSTER CHECK WITH NOBODY SETTLED (the rule before T-1062): every person of every squad's save version is marked
   noAdd, so a lost person refuses his squad and nobody is copied back or kept out by a note - a fixed point that needs no copy-back made.
   The load's last resort when its copy-back rounds do not settle. */
inline void RosterNoSettle(std::vector<RosterSquad>* sq)
{
    for (size_t i = 0; i < sq->size(); ++i)
    {
        RosterSquad& s = (*sq)[i];
        for (size_t k = 0; k < s.saveChars.size(); ++k)
            if (!RosterHas(s.noAdd, s.saveChars[k])) s.noAdd.push_back(s.saveChars[k]);
        for (size_t k = 0; k < s.goneBack.size(); ++k)   /* T-1578 C1 (a) fold: a gone squad's record people too */
            if (!RosterHas(s.noAdd, s.goneBack[k])) s.noAdd.push_back(s.goneBack[k]);
    }
}

/* THE PENDING STRIPS (T-802 fold). A stripped old squad that is not loaded while the overlay window is open (a far or
   sleeping squad, read from its file only when it wakes) would load its save version later with the person still in it.
   The records store keeps one line per applied move in PendStripFile():
   "ps1\t<old squad sid>\t<person id (serial + type)>\t<seq of the record that took him>\t<sid of the squad that took him>\n".
   Every later load of the old squad's file that still holds the person reads a stripped copy instead. An entry goes when a
   load of that file no longer holds the person (an engine save rewrote it after a stripped load: PendStripDropGone), and at
   each world load unless the loaded save already holds the move (its mark >= the entry's seq; no mark: dropped -
   PendStripKeepAtLoad); a load that applies the record again adds the entry again. One entry per old squad + person (the
   newer seq kept), at most kPendStripCap. Pure: no disk. */
struct PendStrip
{
    std::string        oldSid, who, newSid;
    unsigned long long seq;
    PendStrip() : seq(0) {}
};
inline const char* PendStripFile() { return "pp.strip.pending"; }
const size_t kPendStripCap = 64;
inline bool PendFieldOk(const std::string& s)
{
    if (s.empty()) return false;
    for (std::string::size_type i = 0; i < s.size(); ++i) if (s[i] == '\t' || s[i] == '\r' || s[i] == '\n') return false;
    return true;
}
inline bool PendStripFormat(const PendStrip& e, std::string* out)
{
    if (!PendFieldOk(e.oldSid) || !PendFieldOk(e.who) || !PendFieldOk(e.newSid)) return false;
    char b[32];
    std::sprintf(b, "%llu", e.seq);
    *out = "ps1\t" + e.oldSid + "\t" + e.who + "\t" + b + "\t" + e.newSid + "\n";
    return true;
}
inline bool PendStripParse(const std::string& lineIn, PendStrip* e)
{
    std::string line = lineIn;
    while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == '\n')) line.erase(line.size() - 1);
    std::vector<std::string> f;
    std::string::size_type from = 0;
    for (;;)
    {
        const std::string::size_type tb = line.find('\t', from);
        if (tb == std::string::npos) { f.push_back(line.substr(from)); break; }
        f.push_back(line.substr(from, tb - from)); from = tb + 1;
    }
    unsigned long long s = 0;
    if (f.size() != 5 || f[0] != "ps1" || !PendFieldOk(f[1]) || !PendFieldOk(f[2]) || !PendFieldOk(f[4]) || !ParseULL(f[3], &s)) return false;
    e->oldSid = f[1]; e->who = f[2]; e->seq = s; e->newSid = f[4];
    return true;
}
/* false = a bad field or the list is full */
inline bool PendStripAdd(std::vector<PendStrip>* v, const PendStrip& e)
{
    if (!PendFieldOk(e.oldSid) || !PendFieldOk(e.who) || !PendFieldOk(e.newSid)) return false;
    for (std::vector<PendStrip>::size_type i = 0; i < v->size(); ++i)
        if ((*v)[i].oldSid == e.oldSid && (*v)[i].who == e.who)
        {
            if (e.seq >= (*v)[i].seq) (*v)[i] = e;
            return true;
        }
    if (v->size() >= kPendStripCap) return false;
    v->push_back(e);
    return true;
}
/* the file's text -> the list; returns the number of lines refused (an empty line is no line) */
inline int PendStripParseAll(const std::string& text, std::vector<PendStrip>* out)
{
    out->clear();
    int bad = 0;
    std::string::size_type from = 0;
    while (from < text.size())
    {
        const std::string::size_type nl = text.find('\n', from);
        const std::string line = text.substr(from, nl == std::string::npos ? std::string::npos : nl - from);
        from = nl == std::string::npos ? text.size() : nl + 1;
        if (line.empty() || line == "\r") continue;
        PendStrip e;
        if (!PendStripParse(line, &e) || !PendStripAdd(out, e)) ++bad;
    }
    return bad;
}
inline std::string PendStripText(const std::vector<PendStrip>& v)
{
    std::string all, ln;
    for (std::vector<PendStrip>::size_type i = 0; i < v.size(); ++i) if (PendStripFormat(v[i], &ln)) all += ln;
    return all;
}
/* at a world load: an entry stays only when the loaded save already holds the move; returns the number dropped */
inline int PendStripKeepAtLoad(std::vector<PendStrip>* v, bool haveMark, unsigned long long markSeq)
{
    int dropped = 0;
    for (std::vector<PendStrip>::iterator it = v->begin(); it != v->end(); )
        if (!haveMark || markSeq < it->seq) { it = v->erase(it); ++dropped; }
        else ++it;
    return dropped;
}
/* a load of oldSid's file holding fileChars: its entries whose person is not in it go; returns the number dropped */
inline int PendStripDropGone(std::vector<PendStrip>* v, const std::string& oldSid, const std::vector<std::string>& fileChars)
{
    int dropped = 0;
    for (std::vector<PendStrip>::iterator it = v->begin(); it != v->end(); )
        if (it->oldSid == oldSid && !WhoIn(fileChars, it->who)) { it = v->erase(it); ++dropped; }   /* T-1575 F2495: an older entry's id (no index) by rule 1 */
        else ++it;
    return dropped;
}

/* ROOM IN THE LIST (T-802 fold 2): how many entries a load's moves from oldSid would add (an old squad + person already
   listed is replaced, not added); PendStripFits: they fit beside `have` entries and `reserved` already promised this load.
   A move that does not fit is refused (its record is refused as before), never dropped silently. */
inline size_t PendStripNewCount(const std::vector<PendStrip>& v, const std::string& oldSid, const std::vector<std::string>& who)
{
    size_t more = 0;
    for (std::vector<std::string>::size_type k = 0; k < who.size(); ++k)
    {
        bool have = false;
        for (std::vector<PendStrip>::size_type i = 0; i < v.size() && !have; ++i) if (v[i].oldSid == oldSid && v[i].who == who[k]) have = true;
        for (std::vector<std::string>::size_type j = 0; j < k && !have; ++j) if (who[j] == who[k]) have = true;
        if (!have) ++more;
    }
    return more;
}
inline bool PendStripFits(size_t have, size_t reserved, size_t more) { return have + reserved + more <= kPendStripCap; }
/* THE STRIP DECISION (T-802 fold 2; manager rule 2026-10-15: never strip a person from the old squad unless the taking squad's
   record is CONFIRMED loaded with him - in doubt a doubled person and an ERROR line, never a lost one). For one pending entry
   at a load of its old squad's file: fileHolds = that file holds the person; takerAppliedSeq = the seq of THIS load's overlay
   record of the taking squad when the engine loaded it and it holds the person (0 = not); takerHolds = the taking squad's
   current record holds him (1), does not (0), cannot be read (-1).
   kPendApply: strip (the entry goes once the engine loaded the stripped copy). kPendGone: the file no longer holds him (entry
   goes). kPendTakerLost: the taking squad's current record no longer holds him - he moved back or on (no strip, entry goes).
   kPendTakerNotLoaded / kPendTakerUnread: not confirmed (no strip, entry kept: the taking record may load or read later). */
const int kPendApply = 0, kPendGone = 1, kPendTakerLost = 2, kPendTakerNotLoaded = 3, kPendTakerUnread = 4;
inline int PendStripDecide(bool fileHolds, unsigned long long takerAppliedSeq, unsigned long long entrySeq, int takerHolds)
{
    if (!fileHolds) return kPendGone;
    if (takerHolds == 0) return kPendTakerLost;
    if (takerAppliedSeq == 0 || takerAppliedSeq < entrySeq) return kPendTakerNotLoaded;
    if (takerHolds < 0) return kPendTakerUnread;
    return kPendApply;
}
inline bool PendStripKeepAfter(int d) { return d == kPendApply || d == kPendTakerNotLoaded || d == kPendTakerUnread; }
inline const char* PendDecideName(int d)
{
    switch (d)
    {
    case kPendApply:          return "applied";
    case kPendGone:           return "the old squad's file no longer holds him";
    case kPendTakerLost:      return "the taking squad's current record no longer holds him (he moved back or on)";
    case kPendTakerNotLoaded: return "the taking squad's record is not loaded with him in this load";
    case kPendTakerUnread:    return "the taking squad's current record cannot be read";
    default:                  return "?";
    }
}
/* one entry out (true = it was there) */
inline bool PendStripDropOne(std::vector<PendStrip>* v, const std::string& oldSid, const std::string& who)
{
    for (std::vector<PendStrip>::iterator it = v->begin(); it != v->end(); ++it)
        if (it->oldSid == oldSid && it->who == who) { v->erase(it); return true; }
    return false;
}

/* ---- mmo4 (e47-mmo-design.md 4.1, 7 item 4, decision M5; fold review-mmo4): the one engine save at leave / Exit ----
   The leave save runs as a small phase machine on the main thread: drain the writer -> request the save -> wait for the
   completion edge -> finished (then the leave or the quit continues). Every phase has a bounded give-up that logs. */
const int kLsIdle = 0, kLsDrain = 1, kLsRequest = 2, kLsWait = 3, kLsFinished = 4;
const int kLsContLeave = 1, kLsContQuit = 2;   /* what continues at the completion edge (bits) */
const int kLsWhyNone = 0, kLsWhyCompleted = 1, kLsWhyDrainSlow = 2, kLsWhyNotAccepted = 3, kLsWhyRefused = 4, kLsWhyTimeout = 5,
          kLsWhyFailed = 6, kLsWhyWorldChanged = 7, kLsWhyStopping = 8, kLsWhyStale = 9;
const unsigned int kLsDrainMs = 5000, kLsRequestMs = 30000, kLsWaitMs = 90000;

inline const char* LeaveSaveWhyName(int why)
{
    switch (why)
    {
    case kLsWhyCompleted:    return "completed";
    case kLsWhyDrainSlow:    return "drain-slow";
    case kLsWhyNotAccepted:  return "not-accepted";
    case kLsWhyRefused:      return "refused";
    case kLsWhyTimeout:      return "not-finished";
    case kLsWhyFailed:       return "failed-no-quick.save";
    case kLsWhyWorldChanged: return "world-changed";
    case kLsWhyStopping:     return "stopping";
    case kLsWhyStale:        return "quick.save-older-than-request";
    default:                 return "none";
    }
}
/* WHEN (T-251): a multiplayer world, the profile's save folder is decided (SaveRedirectWanted - PP5 sends every save there),
   a world is loaded and running, and the game is not already quitting. No name rule: a real player's folder is saved. */
/* T-251 part 2 (manager 2026-09-29 decision 3): and the character editor is not open - there is no character to save yet
   (the engine's own SAVE button is greyed then). */
inline bool LeaveSaveWanted(bool coopWorld, const std::string& profileFolder, bool worldRunning, bool quitting, bool editorOpen = false)
{
    return coopWorld && !profileFolder.empty() && worldRunning && !quitting && !editorOpen;
}
/* WHICH SLOT: the profile's save folder under its own name - never the loaded slot's name when the two differ. "" = none. */
inline std::string LeaveSaveTarget(const std::string& profileFolder)
{
    return profileFolder;
}
/* ---- T-251 part 2 (owner design: the MMO save - one save moment is RIGHT AFTER A NEW CHARACTER IS MADE; manager decisions
   2026-09-29) ----
   THE EDGE, each main-thread tick: win = the character editor window (ForgottenGUI+0x1C0, 0 = none), mode = the window's byte
   +0x1C0 (1 = an in-game editor: recruit etc.; 0 = the new-game editor), aiOff = PlayerInterface+0x2F0 (the character-edit
   byte; 0 once the window's destructor ran), world = the world load/reset count. The character was made when the editor goes
   from open to closed, it was the new-game kind, no world load came between its opening and its close (another window is a
   new opening), and the AI is back on: the save is ARMED. A deferred trigger is never consumed by a gate: while armed it waits
   until the leave save is wanted, then starts (or joins) it; it is dropped only on a world change or when the game is stopping. */
struct CreatedSave
{
    int open, mode, pending, running, waitLogged, tries;   /* tries (T-251 review fold L1): not-accepted give-ups since the arm */
    int fresh;   /* T-1135 review fold 4: armed by a give - it starts a save of its own, never joins one already running */
    unsigned long long win;
    long worldAtOpen, worldArmed;
    long long endSeen;   /* the leave save's end count when this trigger started or joined a save */
    CreatedSave() : open(0), mode(0), pending(0), running(0), waitLogged(0), tries(0), fresh(0), win(0ULL), worldAtOpen(0), worldArmed(0), endSeen(0) {}
};
/* T-251 review fold L2: aiOff is 1 / 0, or -1 when the AI-off byte could not be read (the PlayerInterface pointer unreadable
   while the editor window read fine). An unknown AI-off at a new-game close in the same world is NOT YET: the close is not
   consumed and is decided again next frame. The in-game and world-change outcomes do not need the byte. */
const int kCrEdgeNone = 0, kCrEdgeArm = 1, kCrEdgeInGame = 2, kCrEdgeWorldChanged = 3, kCrEdgeAiOff = 4, kCrEdgeNotYet = 5;
inline int CreatedEdge(CreatedSave* s, unsigned long long win, int mode, int aiOff, long world)
{
    if (win != 0ULL)
    {
        if (s->open == 0 || win != s->win) { s->open = 1; s->win = win; s->worldAtOpen = world; }
        s->mode = mode;
        return kCrEdgeNone;
    }
    if (s->open == 0) return kCrEdgeNone;
    if (s->mode == 0 && world == s->worldAtOpen && aiOff < 0) return kCrEdgeNotYet;   /* L2: kept open, decided next frame */
    s->open = 0; s->win = 0ULL;
    if (s->mode != 0) return kCrEdgeInGame;
    if (world != s->worldAtOpen) return kCrEdgeWorldChanged;
    if (aiOff != 0) return kCrEdgeAiOff;
    s->pending = 1; s->worldArmed = world; s->waitLogged = 0; s->tries = 0;
    return kCrEdgeArm;
}
/* T-1665: DOES THE EDITOR WINDOW BELONG TO THIS WORLD - the area report's new-game screen bit asks it. win = the window open now, s = the
   edge's own record of it (CreatedEdge, each frame), world = the load/reset count now. 0 = the record says this very window was opened
   before a world load or teardown: it was left behind and is not this world's screen. A window the edge has not recorded yet is opening
   now: 1. */
inline int EditorOpenedHere(const CreatedSave& s, unsigned long long win, long world)
{
    return (s.open != 0 && s.win == win && s.worldAtOpen != world) ? 0 : 1;
}
/* THE ARMED TRIGGER, each tick: dropped only on a world change or when stopping; started when the leave save is wanted;
   otherwise it waits (stays armed) and is tried again next frame. */
const int kCrWait = 0, kCrStartNow = 1, kCrDropWorld = 2, kCrDropStopping = 3;
inline int CreatedPendingStep(const CreatedSave& s, long world, bool stopping, bool wanted)
{
    if (world != s.worldArmed) return kCrDropWorld;
    if (stopping) return kCrDropStopping;
    return wanted ? kCrStartNow : kCrWait;
}
/* T-1135 review fold 4: an arm that must be saved by a save STARTED after it (a character given or received - fresh) does not join a
   leave save already running: that save's records may be older than the hand-over. It waits for that save to end, then starts its
   own. 1 wait, 0 start (or join) now. */
inline int CreatedJoinWaits(const CreatedSave& s, int saveRunning) { return (s.fresh != 0 && saveRunning != 0) ? 1 : 0; }
/* THE END of the save it started or joined (why = the leave save's reason): completed -> done; another save held the
   engine's save slot past the 30 s bound (not-accepted) -> RE-ARMED (manager 2026-09-29 decision 1); world-changed /
   stopping -> dropped; any other give-up (refused, not-finished, failed, stale) ends it - a re-arm there would repeat a save
   that cannot land, each round with a checkpoint. */
/* T-251 review fold L1: AT MOST kCrTries TRIES - the third not-accepted give-up since the arm ENDS the trigger
   (kCrOutTriesSpent) instead of re-arming it again; a new arm starts the count again. */
const int kCrOutDone = 0, kCrOutRearmed = 1, kCrOutDropped = 2, kCrOutGaveUp = 3, kCrOutTriesSpent = 4;
const int kCrTries = 3;
inline int CreatedSaveEnded(CreatedSave* s, int why)
{
    s->running = 0;
    if (why == kLsWhyCompleted) return kCrOutDone;
    if (why == kLsWhyNotAccepted)
    {
        if (++s->tries >= kCrTries) { s->pending = 0; return kCrOutTriesSpent; }
        s->pending = 1; s->waitLogged = 0; return kCrOutRearmed;
    }
    if (why == kLsWhyWorldChanged || why == kLsWhyStopping) return kCrOutDropped;
    return kCrOutGaveUp;
}
/* THE TIMED AUTOSAVE: skipped only when it is an autosave call NAMED "autosave..." (updateAutoSave passes "autosave" +
   index; F5 passes "quicksave" with isAutosave 0; the unidentified caller 0x47B530 is never skipped), in a co-op world,
   with the records writer on - and never for our own request (the save verb and the leave save pass isAutosave = 1). */
inline bool AutosaveSkip(bool isAutosave, const std::string& name, bool coopWorld, bool recordsOn, bool ourRequest)
{
    return isAutosave && name.compare(0, 8, "autosave") == 0 && coopWorld && recordsOn && !ourRequest;
}
/* T-251 fold item 4: THE RECORDS WRITER IS FAILING - kWriterFailN writes/verifies/index updates failed with no commit
   between them, or work has been queued with nothing committed for two heartbeats. While it is, the engine's timed autosave
   is allowed again (AutosaveSkip's recordsOn is false); a commit ends it. */
const unsigned int kWriterFailN = 3;
inline bool WriterFailing(unsigned int consecFails, bool pending, unsigned int msSinceProgress)
{
    return consecFails >= kWriterFailN || (pending && msSinceProgress >= 2u * kPeriodMs);
}
/* T-251 fold item 2: StoreRequestTestSave's answer. before/after = the request code around the call; refused = our save
   detour refused the save (the profile-folder redirect: the open save is another folder). 1 accepted, 0 another save pending
   (retry), -1 unreadable, kReqRefused REFUSED - never retried: LeaveSaveStep ends the leave save at once (kLsWhyRefused). */
const int kReqRefused = -3;
inline int TestSaveRequestResult(int before, bool refused, int after)
{
    if (before != 0) return before < 0 ? -1 : 0;
    if (refused) return kReqRefused;
    return after == 1 ? 1 : (after < 0 ? -1 : 0);
}
/* THE DRAIN (fold item 7): done once no record the leave was asked about is still queued or in flight - oldestPending is
   the lowest seq queued or being written (0 = none), beginSeq the engine half's counter at the begin. */
inline bool LeaveDrainDone(unsigned long long oldestPending, unsigned long long beginSeq)
{
    return oldestPending == 0 || oldestPending > beginSeq;
}
/* NO CANCELS A HELD EXIT (fold item 4): the pending resume is dropped; the save itself still finishes. */
inline int LeaveCancelQuit(int cont) { return cont & ~kLsContQuit; }
/* THE CONTINUATION (fold items 1, 2): the leave only for the session link it was asked about; the quit only when the
   world is the one it was asked in and the game is not already stopping. */
inline void LeaveContinue(int cont, int why, long genAtBegin, long genNow, int* doLeave, int* doQuit)
{
    *doLeave = ((cont & kLsContLeave) != 0 && genAtBegin == genNow) ? 1 : 0;
    *doQuit = ((cont & kLsContQuit) != 0 && why != kLsWhyWorldChanged && why != kLsWhyStopping) ? 1 : 0;
}
/* ONE STEP. drainDone: LeaveDrainDone; req: this frame's request result (1 accepted, 0 not yet, < 0 refused/unreadable;
   kLsRequest only); done: the completion check (1 finished with a fresh quick.save, 2 without one, 3 quick.save older than
   the request, 0 running, -1 unreadable; kLsWait only); worldSame: no load/reset since the begin; stopping: quitting or
   the engine is tearing the world down (drain and request phases only - a requested save is still watched). *why names
   a give-up or the completion (kLsWhyDrainSlow is a note: the save is still requested). Returns the next phase. */
inline int LeaveSaveStep(int phase, unsigned int msInPhase, int drainDone, int req, int done, bool worldSame, bool stopping, int* why)
{
    *why = kLsWhyNone;
    if (phase != kLsDrain && phase != kLsRequest && phase != kLsWait) return phase;
    if (!worldSame) { *why = kLsWhyWorldChanged; return kLsFinished; }
    if (stopping && phase != kLsWait) { *why = kLsWhyStopping; return kLsFinished; }
    if (phase == kLsDrain)
    {
        if (drainDone) return kLsRequest;
        if (msInPhase >= kLsDrainMs) { *why = kLsWhyDrainSlow; return kLsRequest; }
        return kLsDrain;
    }
    if (phase == kLsRequest)
    {
        if (req == 1) return kLsWait;
        if (req < 0) { *why = kLsWhyRefused; return kLsFinished; }
        if (msInPhase >= kLsRequestMs) { *why = kLsWhyNotAccepted; return kLsFinished; }
        return kLsRequest;
    }
    if (done == 1) { *why = kLsWhyCompleted; return kLsFinished; }
    if (done == 2) { *why = kLsWhyFailed; return kLsFinished; }
    if (done == 3) { *why = kLsWhyStale; return kLsFinished; }
    if (msInPhase >= kLsWaitMs) { *why = kLsWhyTimeout; return kLsFinished; }
    return kLsWait;
}

/* ---- mmo5 (e47-mmo-design.md 6, 7 item 5; owner rulings 2026-09-26): WHEN THE HOST LEAVES -------------------------
   A JOINER (never the host) whose host is gone runs the leave save, pauses, and shows one window whose one button exits the
   game. THE TWO WAYS TO KNOW IT: the host's SESSION_CLOSING (a deliberate leave or exit), or the game link staying down
   through link1's whole backoff (the 2, 4, 8 and 16 s re-dials, gamelink.h) after the host was seen in this world. */
const int kHlNone = 0, kHlAnnounced = 1, kHlLost = 2;
const int kHlWorldStopped = 3;   /* a kept world's server said it is stopping (WORLD_STOPPING, keeprunning.h): DISCONNECTED as announced, its own sentence */
const int kHlKicked = 4, kHlBanned = 5;   /* an admin removed this player (REFUSE reason 15) or banned them (16): DISCONNECTED as announced, its own sentence */
const int kHlSaveFailed = 6;   /* T-1573 D3: this game's saving to the world server gave up (savefault.h): DISCONNECTED, its own sentence, one EXIT GAME */
/* T-1573 D3: the save-failed box's ONE sentence */
/* owner 2043 (2026-12-04) approved wording */
const char* const kHlSaveFailedSentence = "Saving failed, you were disconnected to avoid losing progress.";
const int kHlLoadFailed = 7;   /* the world went back and the people here are not the ones it holds (wentback.h): DISCONNECTED, the load box's sentence, nothing saved */
const char* const kHlLoadFailedSentence = "Couldn't load your game.";   /* coopui::kLoadFailText's words */
/* a running world's REFUSE that removed this player: the box's kind (banned = reason 16, else 15) */
inline int HostLeftRemovedKind(bool banned) { return banned ? kHlBanned : kHlKicked; }
/* a box the world server ended this game's place in the world for - saved first, closed after 20 s on the fallback */
inline bool HostLeftDeliberate(int kind) { return kind == kHlAnnounced || kind == kHlWorldStopped || kind == kHlKicked || kind == kHlBanned || kind == kHlSaveFailed || kind == kHlLoadFailed; }
const unsigned int kHlLostRedials = 4;      /* link1's backoff steps; after them link1 only re-dials every 30 s, for ever */
const unsigned int kHlAutoExitMs = 20000;   /* the fallback's automatic exit, counted from the moment the save settled */
const int kHlSaveNone = 0, kHlSaving = 1, kHlSaved = 2, kHlSaveGaveUp = 3;

inline int HostLeftDecide(bool joiner, bool worldRunning, bool hostSeenInWorld, bool stopping, bool closingSeen, bool linkUp,
                          bool dialing, unsigned int redialAttempts)
{
    if (!joiner || !worldRunning || !hostSeenInWorld || stopping) return kHlNone;
    if (closingSeen) return kHlAnnounced;
    (void)dialing; (void)redialAttempts;   /* ui1 (owner 2026-09-27): logged only - the link DOWN is the CONNECTION LOST edge at once */
    return linkUp ? kHlNone : kHlLost;
}
/* A KEPT WORLD STOPPED (WORLD_STOPPING from the world server this game is linked to): every game in the running world - a joiner, the
   steward, the owner - saves, pauses and shows DISCONNECTED / "The world was stopped.", the announced host-left's road with its own
   sentence. Held while the world is not running (a game still loading shows it once it runs); never during this game's own exit. */
inline bool WorldStoppedShows(bool stoppedSeen, bool worldRunning, bool stopping)
{
    return stoppedSeen && worldRunning && !stopping;
}
/* M11a S3 (T-197; manager decisions 4(a), 6(a), 7(a), 2026-09-30) - WHICH ROAD FEEDS HostLeftDecide, AND THE SOURCE OF AN EDGE.
   ROAD SESSION (this game is a session-link joiner): today's inputs exactly - the session link, link1's re-dials, its
   SESSION_CLOSING latch - and they keep priority while that link is up, so a game with both roads never takes a second edge from
   the copy of the close that came through the world server. Only with the session link DOWN is that copy read (the edge is then
   announced instead of lost). ROAD WORLD (no session link as joiner or host, not the world's operator): the world-server link is
   the link - down = lost, today's lost branch (on link1's timeout terms since S3); the roster's operator absent (PLAYER_GONE for its
   slot after the world server's 10 s hold) = lost; the operator's SESSION_CLOSING through the world server = announced. Either
   road reaches the same kinds, so the same window and the same sentences. Neither road: not a joiner (nothing). */
const int kHlRoadNone = 0, kHlRoadSession = 1, kHlRoadWorld = 2;
const int kHlSrcNone = 0, kHlSrcClosingSession = 1, kHlSrcClosingLive = 2, kHlSrcOperatorAbsent = 3, kHlSrcWorldLinkLost = 4,
          kHlSrcSessionLinkLost = 5, kHlSrcCount = 6;
struct HostLeftFeed
{
    int road, joiner, linkUp, dialing, closingSeen, closingSrc;   /* closingSrc: the latch closingSeen came from, kHlSrcNone when 0 */
    unsigned int redials;
    HostLeftFeed() : road(0), joiner(0), linkUp(0), dialing(0), closingSeen(0), closingSrc(0), redials(0) {}
};
inline HostLeftFeed HostLeftFeedPick(bool sJoiner, bool sUp, bool sDialing, unsigned int sRedials, bool sClosing,
                                     bool worldRoad, bool wUp, bool wOpAbsent, bool wClosingLive)
{
    HostLeftFeed f;
    if (sJoiner)
    {
        f.road = kHlRoadSession; f.joiner = 1; f.linkUp = sUp ? 1 : 0; f.dialing = sDialing ? 1 : 0; f.redials = sRedials;
        if (sClosing) { f.closingSeen = 1; f.closingSrc = kHlSrcClosingSession; }
        else if (!sUp && wClosingLive) { f.closingSeen = 1; f.closingSrc = kHlSrcClosingLive; }
        return f;
    }
    if (!worldRoad) return f;
    f.road = kHlRoadWorld; f.joiner = 1; f.linkUp = (wUp && !wOpAbsent) ? 1 : 0;
    if (wClosingLive) { f.closingSeen = 1; f.closingSrc = kHlSrcClosingLive; }
    return f;
}
inline int HostLeftSourceOf(const HostLeftFeed& f, int kind, bool wUp)
{
    if (kind == kHlAnnounced) return f.closingSrc;
    if (kind != kHlLost || f.road == kHlRoadNone) return kHlSrcNone;
    if (f.road == kHlRoadSession) return kHlSrcSessionLinkLost;
    return wUp ? kHlSrcOperatorAbsent : kHlSrcWorldLinkLost;
}
/* M11a S3 review fold (F1, F2, F8, 2026-09-30). HostSeenAcrossRoad: "the host was seen" belongs to the road it was seen on - when
   the host-left feed's road changes (a session joiner that left, a game that moved to the other road) it starts over, so a game
   never shows a host-left window for a host it saw on another road. ClosingLiveHolds: the operator's SESSION_CLOSING that came
   through the world server (the relayed close latch) holds only for the SESSION EPISODE it arrived in - the episode moves when the
   session link comes UP and when the session is left, the same events that clear the session's own close flag
   (coopgl::HostClosingFlagStep) - so a later ordinary session drop reads as reconnecting, never as the host ending the game. */
inline int HostSeenAcrossRoad(int sawHost, int roadBefore, int roadNow) { return roadNow != roadBefore ? 0 : sawHost; }
inline bool ClosingLiveHolds(int latch, long latchEpisode, long episodeNow) { return latch != 0 && latchEpisode == episodeNow; }
inline const char* HostLeftSourceName(int s)
{
    if (s == kHlSrcClosingSession) return "closingSession";
    if (s == kHlSrcClosingLive) return "closingLive";
    if (s == kHlSrcOperatorAbsent) return "operatorAbsent";
    if (s == kHlSrcWorldLinkLost) return "worldLinkLost";
    if (s == kHlSrcSessionLinkLost) return "sessionLinkLost";
    return "none";
}
/* ui1 (ui-polish-audit 3.1; owner rulings 2026-09-27): THE DISCONNECTED DIALOG - Kenshi's message-box look, title
   DISCONNECTED, ONE line saying what happened, ONE button EXIT GAME: greyed while the leave save runs (and while the exit is
   under way), enabled once the save settles WHATEVER the outcome. The save's outcome is never shown (owner: if it fails,
   say nothing - the player cannot act on it). */
/* ui1 (owner 2026-09-27, 02-project-rules "Connection trouble in three steps"): a deliberate leave (SESSION_CLOSING) is
   DISCONNECTED / "The host has ended the game." with no reconnecting; the link declared dead (HostLeftDecide: link DOWN,
   ENet's 30-60 s timeout) is CONNECTION LOST / "Reconnecting to host..." while link1 keeps re-dialling - a
   reconnect closes it (HostLeftCameBack). */
inline const char* HostLeftTitle(int kind) { return kind == kHlLost ? "CONNECTION LOST" : "DISCONNECTED"; }
inline const char* HostLeftSentence(int kind)
{
    if (kind == kHlAnnounced) return "The host has ended the game.";
    if (kind == kHlWorldStopped) return "The world was stopped.";
    if (kind == kHlKicked) return "An admin removed you from the world.";
    if (kind == kHlBanned) return "You are banned from this world.";
    if (kind == kHlSaveFailed) return kHlSaveFailedSentence;   /* T-1573 D3 */
    if (kind == kHlLoadFailed) return kHlLoadFailedSentence;
    if (kind == kHlLost) return "Reconnecting to host...";
    return "";
}
inline bool HostLeftButtonEnabled(int saveState, bool exiting) { return saveState != kHlSaving && !exiting; }
/* ui1 follow-up: only DISCONNECTED (a deliberate leave) saves at once. CONNECTION LOST starts NO leave save - a reconnect
   resumes with everything running (the records writer on); its EXIT GAME, enabled from the start, goes through mmo4's
   held exit, which saves first on the way out. */
inline bool HostLeftStartsSave(int kind) { return HostLeftDeliberate(kind); }
/* The fallback's message line when no dialog can be built - never the save's outcome; only a DISCONNECTED game closes on
   its own (a lost one keeps re-dialling). */
inline std::string HostLeftFallbackLine(int kind, int saveState, bool exiting, bool harnessDriven)
{
    std::string s = kind == kHlLost ? std::string("Connection lost. Reconnecting to host...") : std::string(HostLeftSentence(kind));
    if (exiting) s += " Closing the game...";
    else if (saveState == kHlSaving) s += " Saving your game...";
    else if (HostLeftDeliberate(kind) && !harnessDriven) s += " Kenshi will close in 20 seconds.";
    return s;
}
/* ui1 review MED: with no dialog (the fallback), a LOST host's line is shown again every 30 s while the pause holds, so the
   way out stays on screen. `exiting`: any exit under way - our EXIT GAME, or (ui1c) the engine's quit from the Escape menu. */
const unsigned int kHlLineRepeatMs = 30000;
inline bool HostLeftLineRepeatDue(bool fallback, bool lost, bool exiting, unsigned int msSinceLine)
{
    return fallback && lost && !exiting && msSinceLine >= kHlLineRepeatMs;
}
/* The host came back before EXIT GAME was clicked (a lost host only): the dialog closes and this line is shown. */
inline const char* HostLeftBackLine() { return "Reconnected to the host."; }
/* STEP 2: the host silent for kHostQuietMs while the link is still up - a small notice that does not pause or block, gone
   as soon as the host is heard. THE STEP DECISION for one joiner tick (the host never shows any of these). */
const unsigned int kHostQuietMs = 10000;
const int kCtNothing = 0, kCtQuietNotice = 1, kCtDisconnected = 2, kCtConnectionLost = 3;
inline const char* HostQuietLine() { return "Connection problem - waiting for the host..."; }
inline int ConnTroubleStep(bool joiner, bool worldRunning, bool hostSeenInWorld, bool stopping, bool closingSeen, bool linkUp,
                           unsigned int silenceMs)
{
    const int k = HostLeftDecide(joiner, worldRunning, hostSeenInWorld, stopping, closingSeen, linkUp, false, 0);
    if (k == kHlAnnounced) return kCtDisconnected;
    if (k == kHlLost) return kCtConnectionLost;
    if (joiner && worldRunning && hostSeenInWorld && !stopping && linkUp && silenceMs >= kHostQuietMs) return kCtQuietNotice;
    return kCtNothing;
}
/* THE FALLBACK'S AUTOMATIC EXIT: the fallback path only, once the save settled (or none ran) and 20 s have passed since -
   and never in a harness-driven game (a command-channel verb has run in this process): the harness reads it afterwards. */
inline bool HostLeftAutoExitDue(bool fallback, bool settled, unsigned int msSinceSettled, bool harnessDriven, bool announced = true)
{
    return fallback && settled && msSinceSettled >= kHlAutoExitMs && !harnessDriven && announced;   /* ui1: a LOST host is re-dialled, never auto-exited */
}
/* mmo5 LOW (the mmo4 re-check): a confirm result != 2 from the SAME sender that raised the held quit does not cancel it. */
/* mmo5 fold item 5: a hold raised by sender 0 - the Exit button, the fallback's automatic exit, the quitmenu lever - ignores
   every cancel (no dialog of its own can answer No). */
inline bool LeaveCancelIgnored(bool holdSenderSet, const void* holdSender, const void* sender)
{
    return holdSenderSet && (holdSender == 0 || holdSender == sender);
}
/* mmo5 fold item 1: SESSION_CLOSING is acted on only in a running world where the host was seen; otherwise it is dropped. */
inline bool HostLeftClosingActionable(bool worldRunning, bool hostSeenInWorld) { return worldRunning && hostSeenInWorld; }
/* mmo5 fold item 2: a LOST host whose game link is up again before Exit was clicked is back - the window closes, the game
   resumes. An announced leave is final. */
inline bool HostLeftCameBack(int kind, bool exiting, bool linkUp) { return kind == kHlLost && !exiting && linkUp; }
/* mmo5 fold item 5: an exit that has not happened 10 s after the leave save went idle (and the quit byte is not up) - the
   button comes back (the fallback tries again 20 s later). */
const unsigned int kHlExitStallMs = 10000;
inline bool HostLeftExitStalled(bool exiting, bool saveIdleSeen, bool quitRaised, unsigned int msSinceSaveIdle)
{
    return exiting && saveIdleSeen && !quitRaised && msSinceSaveIdle >= kHlExitStallMs;
}

/* ---- mmo3 (e47-mmo-design.md 1.1 rows B-E, 7 item 3; owner rule: records always win over any save) ----------------
   Four more records in the same store, index and writer thread: pp.money, pp.research, pp.map, pp.faction. Each payload
   is OUR small encoding in the GdcCur layout (int32 little-endian; a string is int32 length + bytes; a float is its 4 bit
   bytes), opening with a 4-letter tag string. Pure: no disk, no clock, no engine. */
const int kCatMoney = 0, kCatResearch = 1, kCatMap = 2, kCatFaction = 3, kCatCount = 4;   /* also the restore order */
const unsigned int kCatMoneyMs = 1000;   /* money: a 1 Hz compare (no setter has callers - F696) */
const unsigned int kCatSlowMs  = 30000;  /* research (only while a queue is non-empty), map, faction: the 30 s compare */
const unsigned int kCatGapMs   = 2000;   /* an event (a tech completed, a standing moved) writes at most once per 2 s */
inline const char* CatName(int c)
{
    switch (c) { case kCatMoney: return "money"; case kCatResearch: return "research"; case kCatMap: return "map"; case kCatFaction: return "faction"; default: return "?"; }
}
inline const char* CatKey(int c)
{
    switch (c) { case kCatMoney: return "pp.money"; case kCatResearch: return "pp.research"; case kCatMap: return "pp.map"; case kCatFaction: return "pp.faction"; default: return ""; }
}
/* the mmo2 squad overlay only ever looks at squad records */
inline bool IsSquadKey(const std::string& k) { return k.compare(0, 9, "pp.squad.") == 0; }
/* a squad key up to its first '_': the engine names a squad's file after its faction ("Nameless_2"), so one player's squads share this
   part and the world's own squads have others */
inline std::string SquadKeyFamily(const std::string& key) { return key.substr(0, key.find('_')); }

inline void RecPutI32(std::vector<char>* v, int x)
{
    const unsigned int u = (unsigned int)x;
    v->push_back((char)(u & 0xFFu)); v->push_back((char)((u >> 8) & 0xFFu)); v->push_back((char)((u >> 16) & 0xFFu)); v->push_back((char)((u >> 24) & 0xFFu));
}
inline void RecPutF32(std::vector<char>* v, float f) { unsigned int u = 0; std::memcpy(&u, &f, 4); RecPutI32(v, (int)u); }
inline void RecPutStr(std::vector<char>* v, const std::string& s) { RecPutI32(v, (int)s.size()); v->insert(v->end(), s.begin(), s.end()); }
inline float GdcF32(GdcCur* c) { const unsigned int u = (unsigned int)GdcI32(c); float f = 0.0f; std::memcpy(&f, &u, 4); return f; }
inline unsigned char GdcU8(GdcCur* c)
{
    if (c->bad || c->at >= c->n) { c->bad = true; return 0; }
    return c->p[c->at++];
}
inline void RecCur(GdcCur* c, const std::vector<char>& b) { c->p = b.empty() ? 0 : (const unsigned char*)&b[0]; c->n = b.size(); c->at = 0; c->bad = false; }
inline bool RecTag(GdcCur* c, const char* tag) { std::string s; GdcStr(c, &s); return !c->bad && s == tag; }
inline bool RecEnd(const GdcCur* c) { return !c->bad && c->at == c->n; }

/* B money: "om3m" + int32 - version 1 of pp.money; the plugin now writes version 2, the balance and the T-810 money ledger
   (src/common/moneywire.h EncodeRec / DecodeRec, which reads both versions) */
inline void EncodeMoney(int m, std::vector<char>* out) { out->clear(); RecPutStr(out, "om3m"); RecPutI32(out, m); }
inline bool DecodeMoney(const std::vector<char>& b, int* m)
{
    GdcCur c; RecCur(&c, b);
    if (!RecTag(&c, "om3m")) return false;
    const int v = GdcI32(&c);
    if (!RecEnd(&c)) return false;
    *m = v; return true;
}

/* THE SQUAD'S HEAD RECORD (pp.sqhead.<part>, one per squad of this player beside its pp.squad.<part>): what makes the squad
   EXIST, which its squad record does not carry. The squad record holds its people only (0x4FE980); the squad itself - its
   template, base town, flags, position, content file, the money of its pot - is the platoon's state record, the type-0x22
   GameData at Platoon+0x40, which the engine fills at its own save (0x372DB0, the pot's part through 0x623690) and reads at
   a load (0x7EC550, the pot's part through 0x623BB0). A squad made or split off after the last engine save is in no save,
   so this record is the copy that lets a load rebuild it - once the record is filled (HeadFilled). Kept: the record's own id
   (sid) and type and its value maps - bools, floats, ints, vectors, rotations, strings, file names - by key. Never kept
   (HeadFieldKept): the pot's "money"; an int whose key holds "handle" - 0x6BC730 writes a hand as five ints "<prefix>" + TYPE /
   C / CS / I / S, and only the squad's OWN hand has a prefix holding "handle"; the counts of the pot's hand lists ("slave
   count", "owned stuff count"); the reference lists and placed instances (pointers into the game's data). The pot's LINK hands
   ("separated", "hometown", "homebuilding", "occupied", "owned<i>", "slave<i>" + C / CS / I / S / TYPE) hold no "handle" and
   ARE kept, as the engine wrote them (F2465): numbers of one running world that nothing lays back - a load uses only the head's
   id, template, position, content file and marks. T-1580 piece 3 writes the "separated" link by shared id beside them (HeadSetSeparated,
   below; the pot's links by shared id retired, owner decision 2070). Layout: "osh1", sid, int32 type, then per map in the order above a count and its (key, value) pairs sorted by key -
   a bool one byte, a vector 3 floats, a rotation 4 floats. */
inline std::string SquadHeadKey(const std::string& sid)
{
    const std::string k = SquadKey(sid);
    return k.empty() ? std::string() : "pp.sqhead." + k.substr(9);
}
inline bool IsSquadHeadKey(const std::string& k) { return k.size() > 10 && k.compare(0, 10, "pp.sqhead.") == 0; }
/* the squad record's key for a head record's key ("" when it is not one) */
inline std::string SquadKeyOfHead(const std::string& headKey)
{
    return IsSquadHeadKey(headKey) ? "pp.squad." + headKey.substr(10) : std::string();
}
/* the head record's key for a squad record's key ("" when it is not one) */
inline std::string HeadKeyOfSquad(const std::string& squadKey)
{
    return (IsSquadKey(squadKey) && squadKey.size() > 9) ? "pp.sqhead." + squadKey.substr(9) : std::string();
}
const int kHeadBool = 0, kHeadFloat = 1, kHeadInt = 2, kHeadVec = 3, kHeadRot = 4, kHeadStr = 5, kHeadFile = 6, kHeadMaps = 7;
const int kHeadMaxFields = 4096;           /* per map: a state record holds a few dozen */
const unsigned int kHeadMaxStr = 4096;     /* one key or string value */
/* Never kept in any map: the squad's money (kRecMoneyKey). The state record's value dates from the last engine save and says
   nothing of whether the pot's money is known; the squad's money travels by T-799's own rule (coopsquad::RecordCarriesMoney
   on the squad record), so a head can never hand an unknown 0 back as a known value. */
inline bool HeadFieldKept(int map, const std::string& key)
{
    if (key.empty() || key.size() > kHeadMaxStr || key == kRecMoneyKey) return false;
    if (map != kHeadInt) return true;
    return key.find("handle") == std::string::npos && key != "slave count" && key != "owned stuff count";
}
struct SquadHead
{
    std::string                                                sid;
    int                                                        type;
    std::vector<std::pair<std::string, int> >                  b, i;      /* bools as 0 / 1 */
    std::vector<std::pair<std::string, float> >                f;
    std::vector<std::pair<std::string, std::vector<float> > >  v, r;      /* 3 and 4 floats */
    std::vector<std::pair<std::string, std::string> >          s, file;
    SquadHead() : type(0) {}
};
template <class T> inline bool HeadPairLess(const std::pair<std::string, T>& a, const std::pair<std::string, T>& b) { return a.first < b.first; }
inline void SortSquadHead(SquadHead* h)
{
    std::sort(h->b.begin(), h->b.end(), HeadPairLess<int>);
    std::sort(h->f.begin(), h->f.end(), HeadPairLess<float>);
    std::sort(h->i.begin(), h->i.end(), HeadPairLess<int>);
    std::sort(h->v.begin(), h->v.end(), HeadPairLess<std::vector<float> >);
    std::sort(h->r.begin(), h->r.end(), HeadPairLess<std::vector<float> >);
    std::sort(h->s.begin(), h->s.end(), HeadPairLess<std::string>);
    std::sort(h->file.begin(), h->file.end(), HeadPairLess<std::string>);
}
/* false = nothing to write (no sid, or a map over kHeadMaxFields, which DecodeSquadHead would refuse). The maps are written in
   key order whatever order they arrive in; the caller filters them with HeadFieldKept (a field it drops would make the bytes
   unreadable to DecodeSquadHead). */
inline bool EncodeSquadHead(const SquadHead& in, std::vector<char>* out)
{
    out->clear();
    if (in.sid.empty() || in.sid.size() > kHeadMaxStr) return false;
    const size_t mx = (size_t)kHeadMaxFields;
    if (in.b.size() > mx || in.f.size() > mx || in.i.size() > mx || in.v.size() > mx || in.r.size() > mx || in.s.size() > mx
        || in.file.size() > mx) return false;
    SquadHead h(in);
    SortSquadHead(&h);
    RecPutStr(out, "osh1"); RecPutStr(out, h.sid); RecPutI32(out, h.type);
    RecPutI32(out, (int)h.b.size());
    for (size_t k = 0; k < h.b.size(); ++k) { RecPutStr(out, h.b[k].first); out->push_back((char)(h.b[k].second ? 1 : 0)); }
    RecPutI32(out, (int)h.f.size());
    for (size_t k = 0; k < h.f.size(); ++k) { RecPutStr(out, h.f[k].first); RecPutF32(out, h.f[k].second); }
    RecPutI32(out, (int)h.i.size());
    for (size_t k = 0; k < h.i.size(); ++k) { RecPutStr(out, h.i[k].first); RecPutI32(out, h.i[k].second); }
    RecPutI32(out, (int)h.v.size());
    for (size_t k = 0; k < h.v.size(); ++k)
    {
        RecPutStr(out, h.v[k].first);
        for (size_t j = 0; j < 3; ++j) RecPutF32(out, j < h.v[k].second.size() ? h.v[k].second[j] : 0.0f);
    }
    RecPutI32(out, (int)h.r.size());
    for (size_t k = 0; k < h.r.size(); ++k)
    {
        RecPutStr(out, h.r[k].first);
        for (size_t j = 0; j < 4; ++j) RecPutF32(out, j < h.r[k].second.size() ? h.r[k].second[j] : 0.0f);
    }
    RecPutI32(out, (int)h.s.size());
    for (size_t k = 0; k < h.s.size(); ++k) { RecPutStr(out, h.s[k].first); RecPutStr(out, h.s[k].second); }
    RecPutI32(out, (int)h.file.size());
    for (size_t k = 0; k < h.file.size(); ++k) { RecPutStr(out, h.file[k].first); RecPutStr(out, h.file[k].second); }
    return true;
}
/* false (and *h untouched) on ANY bad field - never half-read: the tag, an empty sid, a count over kHeadMaxFields, keys not
   strictly in order within a map (so no key twice), a field HeadFieldKept drops, a bool not 0 / 1, trailing bytes */
inline bool DecodeSquadHead(const std::vector<char>& b, SquadHead* h)
{
    GdcCur c; RecCur(&c, b);
    if (!RecTag(&c, "osh1")) return false;
    SquadHead o;
    GdcStr(&c, &o.sid);
    o.type = GdcI32(&c);
    if (c.bad || o.sid.empty() || o.sid.size() > kHeadMaxStr) return false;
    static const int kMin[kHeadMaps] = { 5, 8, 8, 16, 20, 8, 8 };   /* the key's length field + the smallest value */
    for (int m = 0; m < kHeadMaps; ++m)
    {
        const int n = GdcCount(&c, (size_t)kMin[m]);
        if (c.bad || n > kHeadMaxFields) return false;
        std::string prev;
        for (int k = 0; k < n; ++k)
        {
            std::string key;
            GdcStr(&c, &key);
            if (c.bad || !HeadFieldKept(m, key) || (k > 0 && !(prev < key))) return false;
            prev = key;
            if (m == kHeadBool) { const unsigned char u = GdcU8(&c); if (u > 1) return false; o.b.push_back(std::make_pair(key, (int)u)); }
            else if (m == kHeadFloat) o.f.push_back(std::make_pair(key, GdcF32(&c)));
            else if (m == kHeadInt) o.i.push_back(std::make_pair(key, GdcI32(&c)));
            else if (m == kHeadVec || m == kHeadRot)
            {
                std::vector<float> x;
                for (int j = 0; j < (m == kHeadVec ? 3 : 4); ++j) x.push_back(GdcF32(&c));
                (m == kHeadVec ? o.v : o.r).push_back(std::make_pair(key, x));
            }
            else
            {
                std::string val;
                GdcStr(&c, &val);
                if (val.size() > kHeadMaxStr) return false;
                (m == kHeadStr ? o.s : o.file).push_back(std::make_pair(key, val));
            }
            if (c.bad) return false;
        }
    }
    if (!RecEnd(&c)) return false;
    *h = o; return true;
}
/* A FILLED HEAD: one a squad can be rebuilt from. The engine fills a squad's state record at its own save (0x372DB0): the file
   field "content file" = "platoon/" + the squad file's name part (the file platoon/<sid>.platoon; whether the part carries the
   ".platoon" ending is not settled, so both are taken) and the string "squad template". A squad made since the last engine save
   can have a state record with neither (one the engine has not saved, or one the mod built), and such a head names no template
   to build the squad from. h.sid is the state record's own id, so the content file must name that id's file. */
inline bool HeadFilled(const SquadHead& h)
{
    if (h.sid.empty()) return false;
    bool file = false, tmpl = false;
    for (size_t k = 0; k < h.file.size(); ++k)
        if (h.file[k].first == "content file")
            file = h.file[k].second == "platoon/" + h.sid || h.file[k].second == "platoon/" + h.sid + ".platoon";
    for (size_t k = 0; k < h.s.size(); ++k)
        if (h.s[k].first == "squad template") tmpl = !h.s[k].second.empty();
    return file && tmpl;
}
/* T-1429 s12 (owner 1788: "everything comes from the server means everything also needs to be saved to the server"): A GONE HEAD -
   the head record a squad's game writes at the moment the squad is emptied (its last member left it: moved into another squad, merged
   away, left the faction) so a load after a crash never rebuilds it from the head it had before. It is an ordinary head - the same
   "osh1" bytes DecodeSquadHead reads, so the world server stores and sends it as any head (no new message, no protocol change) -
   whose bool map holds only kHeadGoneKey = 1. It names no content file, so a game built before s12 reads it as unfilled
   (kRestoreHeadUnfilled) and does not rebuild from it either. A squad that gets people again writes its full head over it on its next
   write (a different CRC). */
const char* const kHeadGoneKey = "#gone";
/* h as the head of another squad id: the id itself and the two fields that repeat it (HeadFilled reads the content file) */
inline void HeadUnderOtherId(SquadHead* h, const std::string& sid)
{
    for (size_t k = 0; k < h->file.size(); ++k)
        if (h->file[k].first == "content file") h->file[k].second = "platoon/" + sid + (h->file[k].second == "platoon/" + h->sid + ".platoon" ? ".platoon" : "");
    for (size_t k = 0; k < h->s.size(); ++k) if (h->s[k].first == "platoon stringID") h->s[k].second = sid;
    h->sid = sid;
}
inline SquadHead GoneHead(const std::string& sid)
{
    SquadHead h; h.sid = sid; h.type = 0x22;
    h.b.push_back(std::make_pair(std::string(kHeadGoneKey), 1));
    return h;
}
inline bool HeadGone(const SquadHead& h)
{
    for (size_t k = 0; k < h.b.size(); ++k) if (h.b[k].first == kHeadGoneKey) return h.b[k].second != 0;
    return false;
}
/* T-1578 C1 (a) (owner 2078: the server always wins): A SQUAD THE SAVE HAS IS GONE at a load when the world server's head for it reads as
   the gone head and was written after the squad's record (headSeq above recSeq - the store's one write counter: the later write
   decides). Its record's load copy then holds nobody (store.cpp overlay), so the save's version never loads; every person its record
   lists (RosterSquad.goneBack, beside the save version's people - a recruit after the save, a fenced squad's people) in no squad after
   the load is settled as anyone's (RosterResolve): left out by his death note, else copied back into the squad from the record (from
   the save only for one the record lacks) - a person who moved to a squad whose record had not landed before a crash never vanishes. A head that does not read, is not
   the gone one, or is not newer than the record leaves the record to decide. Pure. */
inline bool HeadGoneOverRecord(bool headRead, const SquadHead& head, unsigned long long headSeq, unsigned long long recSeq)
{
    return headRead && HeadGone(head) && headSeq > recSeq;
}
/* T-1429 s12 fold 5 (manager decision, parity; T2652 F1523): THE PLAYER'S DEAD-BODY SQUAD. The engine's death step for a player
   character (declareDead 0x7A5660:244-248) moves the body into the squad 0x7F3DC0 returns: the squad the hand at PlayerInterface+0x2C8
   names (Hand_getSquad 0x791CF0), or - when it names none - a new empty squad (spawnEmptySquad), named "__DEAD_SQUAD__", made not
   permanent (setPersistentSquad 0), whose hand is then stored at +0x2C8 (0x7F3DC0:19-35). Single player keeps the bodies there until they
   rot (corpsedecay.h:5-8). A head written for the squad that hand names carries kHeadDeadSquadKey = 1 (the engine's fact, read at every
   head write - never a member count, a name or a template); a head without it is an ordinary squad's, so a record written by a build
   before fold 5 is rebuilt as an ordinary squad, as before. Like the gone key it is an ordinary bool field: the world server stores it as
   any head, and a game built before fold 5 reads it as a field it does not know. */
const char* const kHeadDeadSquadKey = "#deadsquad";
inline bool HeadDeadSquad(const SquadHead& h)
{
    for (size_t k = 0; k < h.b.size(); ++k) if (h.b[k].first == kHeadDeadSquadKey) return h.b[k].second != 0;
    return false;
}
/* the mark follows the fact at each write: set when the stored hand names this squad, removed when it does not */
inline void HeadSetDeadSquad(SquadHead* h, bool dead)
{
    for (size_t k = 0; k < h->b.size(); ++k)
        if (h->b[k].first == kHeadDeadSquadKey) { if (dead) h->b[k].second = 1; else h->b.erase(h->b.begin() + k); return; }
    if (dead) h->b.push_back(std::make_pair(std::string(kHeadDeadSquadKey), 1));
}
/* A REBUILT SQUAD WHOSE HEAD IS MARKED is made the player's real dead squad after its build (store.cpp OwnDeadSquadAdopt), by 0x7F3DC0's
   own steps: storedRead = the hand at +0x2C8 was read (Hand_getSquad, no fault); storedOther = it names a live squad that is not this
   one. Returns:
     kDsOrdinary - not marked: an ordinary squad (and every record written before fold 5);
     kDsNoRows   - the address table lacks a row the steps call (decided before the build: not built, its records stay owed);
     kDsUnread   - the hand could not be read: left as built, said;
     kDsBecome   - the engine has no dead squad (or it is this one): this squad becomes it - named "__DEAD_SQUAD__", not permanent, its
                   hand stored at +0x2C8 (0x7F3DC0's making steps, on the squad the records rebuilt instead of a new empty one);
     kDsJoin     - the engine has one: fold 6 (H-T1429-s12-ghost, F1539) - the rebuilt squad is woken with nobody (its people are made
                   later by the engine's own per-frame load, _NV_loadCharacters via setupCheck 0x4FF040), so at the build it is only
                   marked pending with its record's people list; each expected body moves into the engine's dead squad at the move
                   drain that sees it arrive (DeadSquadBodyDecide / DeadSquadPendDecide). */
const int kDsOrdinary = 0, kDsNoRows = 1, kDsUnread = 2, kDsBecome = 3, kDsJoin = 6;
inline int DeadSquadRebuildDecide(bool marked, bool rows, bool storedRead, bool storedOther)
{
    if (!marked) return kDsOrdinary;
    if (!rows) return kDsNoRows;
    if (!storedRead) return kDsUnread;
    if (!storedOther) return kDsBecome;
    return kDsJoin;
}
inline const char* DeadSquadVerdictName(int v)
{
    return v == kDsOrdinary ? "ordinary" : v == kDsNoRows ? "rows-missing" : v == kDsUnread ? "hand-unread" : v == kDsBecome ? "became-the-dead-squad"
         : v == kDsJoin ? "join-pending" : "?";
}
/* T-1429 s12 fold 6: ONE PERSON SEEN IN A PENDING REBUILT DEAD SQUAD at a move drain (store.cpp OwnDsPendDrain). join = the engine had
   another dead squad at the build (else the squad became it); expected = the person is in the record's people list; alreadySeen = handled
   at an earlier drain; dead = the person's own dead flag (1 dead, 0 living, -1 unread). Returns:
     kDsBodyNotExpected - not one of the record's people: left where it is (counted);
     kDsBodyAlready     - handled at an earlier drain;
     kDsBodyArrived     - became road: the body is in the squad that is the engine's dead squad (the engine's own load put it there);
     kDsBodyMove        - join road: a dead expected body - moved into the engine's dead squad (remove, then the dead squad's add);
     kDsBodyLiving      - join road: a living person in a squad marked dead - never moved (said), counted as handled;
     kDsBodyUnread      - join road: its dead flag could not be read - not moved, not handled (tried again at the next drain). */
const int kDsBodyNotExpected = 0, kDsBodyAlready = 1, kDsBodyArrived = 2, kDsBodyMove = 3, kDsBodyLiving = 4, kDsBodyUnread = 5;
/* T-1575 F2495: is the body (who: its full id, HandIdFull) one of the record's people (expect: the record's GdcScan chars)? The exact full id
   only - a body whose index shifted reads "not expected" (said and left where it is), never another person's */
inline bool DeadSquadExpected(const std::vector<std::string>& expect, const std::string& who)
{
    return !who.empty() && std::find(expect.begin(), expect.end(), who) != expect.end();
}
inline int DeadSquadBodyDecide(bool join, bool expected, bool alreadySeen, int dead)
{
    if (!expected) return kDsBodyNotExpected;
    if (alreadySeen) return kDsBodyAlready;
    if (!join) return kDsBodyArrived;
    if (dead < 0) return kDsBodyUnread;
    if (dead == 0) return kDsBodyLiving;
    return kDsBodyMove;
}
/* T-1429 s12 fold 6: THE PENDING SQUAD'S STEP after a drain's moves. squadOk = the squad still reads as itself (its own id); storedOther =
   the engine's dead-squad hand names a live squad that is not this one (join road: no body is moved while it does not); expected = the
   record's people; handled = of them, those moved, arrived or kept living; left = the squad's people now (-1 unread). Returns:
     kDsPendGone    - the squad no longer reads as itself: dropped;
     kDsPendNoHand  - join road, the engine's dead squad is not another live squad now: nothing moved, still pending;
     kDsPendWait    - an expected body has not arrived yet: still pending (no timer - a body that never arrives keeps it pending until
                      the world's teardown, said there);
     kDsPendDeclare - join road, every expected body handled and the squad empty: declared dead as the engine declares an emptied squad
                      (declareDead) and its gone head queued;
     kDsPendDone    - every expected body handled and the squad not empty (a living person kept, or the became road): done;
     kDsPendNoList  - join road with an empty people list: never armed, never declared dead (nothing says the squad's bodies have come -
                      review of fold 6, SHOULD 2: handled 0 >= expected 0 would declare the squad dead before any body arrived). */
const int kDsPendGone = 0, kDsPendNoHand = 1, kDsPendWait = 2, kDsPendDeclare = 3, kDsPendDone = 4, kDsPendNoList = 5;
inline int DeadSquadPendDecide(bool join, bool squadOk, bool storedOther, int expected, int handled, int left)
{
    if (!squadOk) return kDsPendGone;
    if (join && expected <= 0) return kDsPendNoList;
    if (join && !storedOther) return kDsPendNoHand;
    if (handled < expected) return kDsPendWait;
    if (join && left == 0) return kDsPendDeclare;
    return kDsPendDone;
}
inline const char* DeadSquadPendName(int v)
{
    return v == kDsPendGone ? "squad-gone" : v == kDsPendNoHand ? "no-other-dead-squad" : v == kDsPendWait ? "waiting" : v == kDsPendDeclare ? "emptied-declared-dead"
         : v == kDsPendDone ? "done" : v == kDsPendNoList ? "no-people-list" : "?";
}
/* T-1429 s12 fold 1 (review BLOCKER): IS AN OWN SQUAD GONE? Only at one of two positive events - never because it left the live list
   (a squad the engine puts to sleep or unloads leaves that list with its people still in it):
     kGoneEvDestroy  - the engine destroyed the squad (Faction's destroy, on the main thread, not the mod's own destroy, a world
                       teardown or the quit): gone when its own id still reads as the one its records were written under and it has no
                       living member (people = the living count; -1 unread). One with nobody at all in it (kLivingEmpty) is gone only when
                       it is the player's dead-body squad (deadSquad).
     kGoneEvLastLeft - a person left it (the remove-member step) and at the next frame it is still awake (its active part there, no
                       unloaded part) with nobody in it (people = the active part's count).
   Anything else writes nothing. */
const int kGoneEvDestroy = 1, kGoneEvLastLeft = 2;
/* the living count's two markers (store.cpp LivingMembersPod): -1 the members not readable; -2 read whole, no awake members (empty) */
const int kLivingUnread = -1, kLivingEmpty = -2;
const int kGoneYes = 0, kGoneUnread = 1, kGoneHasPeople = 2, kGoneOtherSquad = 3, kGoneNoEvent = 4, kGoneAsleep = 5, kGoneLeaverElsewhere = 6,
          kGoneEmptyOther = 7;
/* fold 2 (re-check SHOULD): the last-member event is positive too. people = the active part's count, living = the squad's living
   members (LivingMembersPod; below 0 = unread). kGoneEvLastLeft is gone only when the squad is awake (its active part, no unloaded
   part), empty, its living count reads 0, AND the person who left is accounted for (leaverAccounted): dead, or in another squad of
   this player (a merge, a split). A person who left for no squad of this player (an unload, a region change, a faction change) never
   makes it gone - the engine's destroy decides then. kGoneEvDestroy is gone when the living count reads 0.
   deadSquad = its stored head carries the dead-squad mark, or the engine's own dead-squad hand names it now. That squad is not
   permanent: the engine never puts it to sleep, it destroys it once no body is left in it (each body decayed, or its area no longer
   loaded), and the plain game keeps neither. So its destroy with nobody in it and no unloaded part is its end - without a gone head every
   later load would build the same bodies again. Any other squad destroyed empty stays not gone, under its own name (kGoneEmptyOther). */
inline int SquadGoneDecide(int event, bool read, bool activePlaus, int people, int living, bool unloadedPart, bool leaverAccounted,
                           const std::string& keyNow, const std::string& keyStored, bool deadSquad)
{
    if (event != kGoneEvDestroy && event != kGoneEvLastLeft) return kGoneNoEvent;
    if (!read) return kGoneUnread;
    if (keyNow.empty() || keyNow != keyStored) return kGoneOtherSquad;
    if (event == kGoneEvLastLeft)
    {
        if (!activePlaus || unloadedPart) return kGoneAsleep;
        if (people != 0) return people > 0 ? kGoneHasPeople : kGoneUnread;
        if (!leaverAccounted) return kGoneLeaverElsewhere;
        /* fold 4 (T2652 F1523): the active part read with nobody in it, the leaver dead or in another own squad - the engine's facts.
           The living count's kLivingEmpty (-2, 'read whole, no awake members') says the same empty squad, so it is not unread here;
           only kLivingUnread (-1, the members not readable) stays unread */
        if (living == kLivingEmpty) return kGoneYes;
    }
    else if (living == kLivingEmpty)
    {
        if (people != 0) return people > 0 ? kGoneHasPeople : kGoneUnread;
        if (unloadedPart) return kGoneAsleep;
        return deadSquad ? kGoneYes : kGoneEmptyOther;
    }
    if (living < 0) return kGoneUnread;
    if (living > 0) return kGoneHasPeople;
    return kGoneYes;
}
inline const char* GoneVerdictName(int v)
{
    return v == kGoneYes ? "gone" : v == kGoneUnread ? "unread" : v == kGoneHasPeople ? "has-people" : v == kGoneOtherSquad ? "other-squad"
         : v == kGoneNoEvent ? "no-event" : v == kGoneAsleep ? "asleep" : v == kGoneLeaverElsewhere ? "leaver-elsewhere"
         : v == kGoneEmptyOther ? "empty-not-dead-squad" : "?";
}
/* T-1429 s12 fold 1 (review SHOULD 3): a queued gone head's write obeys T-1062's death-wait hold as a squad record does (a death's
   left note goes to the store first, held at most waitMs); dropped when the squad's key is in the live list again. */
const int kGoneFlushWrite = 0, kGoneFlushHold = 1, kGoneFlushDrop = 2;
inline int GoneFlushDecide(bool keyLiveAgain, bool deathsWaiting, unsigned int waitedMs, unsigned int waitMs)
{
    if (keyLiveAgain) return kGoneFlushDrop;
    if (deathsWaiting && waitedMs < waitMs) return kGoneFlushHold;
    return kGoneFlushWrite;
}
/* WHO IS A RESTORE CANDIDATE at a load: a squad record (pp.squad.<part>) the overlay rule takes whose squad the save does not
   have, and whose head record is stored, reads, names a squad of that same key (its state record's own id) and is filled
   (HeadFilled). Any other such record is dropped as before (squadMissing). */
const int kRestoreYes = 0, kRestoreInSave = 1, kRestoreNoHead = 2, kRestoreHeadBad = 3, kRestoreHeadOther = 4, kRestoreHeadUnfilled = 5,
          kRestoreHeadGone = 6;   /* T-1429 s12: the squad was emptied or merged away (GoneHead) */
inline int RestoreVerdict(bool squadInSave, bool haveHead, bool headRead, const SquadHead& head, const std::string& squadKey)
{
    if (squadInSave) return kRestoreInSave;
    if (!haveHead) return kRestoreNoHead;
    if (!headRead) return kRestoreHeadBad;
    if (HeadGone(head)) return kRestoreHeadGone;   /* T-1429 s12: never rebuilt from the head it had before it was emptied */
    if (squadKey.empty() || SquadKey(head.sid) != squadKey) return kRestoreHeadOther;
    if (!HeadFilled(head)) return kRestoreHeadUnfilled;
    return kRestoreYes;
}
inline const char* RestoreVerdictName(int v)
{
    return v == kRestoreYes ? "candidate" : v == kRestoreInSave ? "in-save" : v == kRestoreNoHead ? "no-head"
         : v == kRestoreHeadBad ? "head-unreadable" : v == kRestoreHeadOther ? "head-names-another-squad"
         : v == kRestoreHeadUnfilled ? "head-unfilled" : v == kRestoreHeadGone ? "head-gone" : "?";
}
/* a head's string field ("" when it has none) and its vector field (false when it has none) */
inline std::string HeadString(const SquadHead& h, const std::string& key)
{
    for (size_t k = 0; k < h.s.size(); ++k) if (h.s[k].first == key) return h.s[k].second;
    return std::string();
}
inline bool HeadVector(const SquadHead& h, const std::string& key, float* x, float* y, float* z)
{
    for (size_t k = 0; k < h.v.size(); ++k)
        if (h.v[k].first == key && h.v[k].second.size() == 3) { *x = h.v[k].second[0]; *y = h.v[k].second[1]; *z = h.v[k].second[2]; return true; }
    return false;
}
/* T-1303 item (2): THE HEAD FILLED AT WRITE. A squad made since the last engine save (a split, a hire) has a state record the engine
   has not saved, with no "content file" and often no "squad template" (F1014, T1242 head-unfilled; the engine writes both only at its
   own save, 0x372DB0:231-245 and :316), so its head names nothing to rebuild it from. The head COPY is filled from the live squad -
   the engine's own state record is never written: "squad template" = the stringID of the template the engine built the squad from
   (Platoon+0x108, the field 0x372DB0:241 and 0x7EC550:158 take it from), "content file" = "platoon/" + the head's id, and, when the
   head has none, "position" = the squad's live position (the field the load places a sleeping squad at, 0x7EC550:239). Only an empty
   or missing field is filled; nothing the record holds is replaced. Returns:
   kHeadFillEngine     - already filled (the engine's save filled it): kept as it is, unchanged;
   kHeadFillLive       - filled now from the live squad;
   kHeadFillNoTemplate - no live template could be read: left unfilled, unchanged (never a guessed template);
   kHeadFillOther      - the head's id is not the live squad's, or it names another squad's content file, or a field is too long:
                         left unfilled, unchanged. */
const int kHeadFillEngine = 0, kHeadFillLive = 1, kHeadFillNoTemplate = 2, kHeadFillOther = 3;
inline int HeadFillLive(SquadHead* h, const std::string& liveSid, const std::string& liveTemplate, bool havePos, float x, float y, float z)
{
    if (HeadFilled(*h)) return kHeadFillEngine;
    /* fold (review LOW): a state record that already names a template keeps it, so an unreadable Platoon+0x108 still fills the rest */
    const bool stateTmpl = !HeadString(*h, "squad template").empty();
    if (!stateTmpl && (liveTemplate.empty() || liveTemplate.size() > kHeadMaxStr)) return kHeadFillNoTemplate;
    if (h->sid.empty() || h->sid != liveSid || h->sid.size() + 8 > kHeadMaxStr) return kHeadFillOther;
    SquadHead o(*h);
    bool tmpl = false, file = false, pos = false;
    for (size_t k = 0; k < o.s.size(); ++k)
        if (o.s[k].first == "squad template") { tmpl = true; if (o.s[k].second.empty()) o.s[k].second = liveTemplate; }
    if (!tmpl) o.s.push_back(std::make_pair(std::string("squad template"), liveTemplate));
    for (size_t k = 0; k < o.file.size(); ++k)
        if (o.file[k].first == "content file") { file = true; if (o.file[k].second.empty()) o.file[k].second = "platoon/" + o.sid; }
    if (!file) o.file.push_back(std::make_pair(std::string("content file"), "platoon/" + o.sid));
    /* fold (review M3): the state record's own position dates from where the squad was made (the engine refreshes it only at its
       save), so a head the engine has not filled always carries the live position when one is read */
    std::vector<float> p; p.push_back(x); p.push_back(y); p.push_back(z);
    for (size_t k = 0; k < o.v.size(); ++k) if (o.v[k].first == "position") { pos = true; if (havePos) o.v[k].second = p; }
    if (!pos && havePos) o.v.push_back(std::make_pair(std::string("position"), p));
    if (!HeadFilled(o)) return kHeadFillOther;
    SortSquadHead(&o);
    *h = o;
    return kHeadFillLive;
}
inline const char* HeadFillName(int v)
{
    return v == kHeadFillEngine ? "engine" : v == kHeadFillLive ? "live" : v == kHeadFillNoTemplate ? "no-live-template"
         : v == kHeadFillOther ? "other-squad" : "?";
}
/* T-1580 piece 3 (F2468 / F2470): THE SQUAD'S "SEPARATED" LINK BY SHARED ID - a text field of the head COPY (never the engine's state
   record), read off the live squad at the head's write (Platoon+0xB8, the squad's own field - not the pot), naming the linked squad by
   the id every game shares (not in this build: nothing reads it at a load). Values: "squad:<world id>"; "none" (no link); "unknown"
   (a link that could not be named by a shared id - never a game-local number).
   Owner decision 2070 (F2512 / F2513): the home town, home building, occupied town and owned list ("mp link hometown",
   "mp link homebuilding", "mp link occupied", "mp link owned", "mp link owned NNN", "mp link owned over") are no longer written: a
   player squad's pot (Platoon+0x148) is never used by the engine - the player faction keeps them in one faction-wide record the game
   rebuilds from the owned buildings - so they were always empty. A head that still carries them reads as before (DecodeSquadHead
   keeps any string field; nothing reads them); the next write of that head drops them (HeadSetSeparated). */
const char* const kHeadLinkSeparatedKey = "mp link separated";
const char* const kLinkNone = "none";
const char* const kLinkUnknown = "unknown";
/* a shared id a field can hold: not empty, no tab / line end / NUL, short enough for its prefix within kHeadMaxStr */
inline bool LinkIdOk(const std::string& s)
{
    if (s.empty() || s.size() + 16 > kHeadMaxStr) return false;
    for (size_t i = 0; i < s.size(); ++i) if (s[i] == '\t' || s[i] == '\r' || s[i] == '\n' || s[i] == 0) return false;
    return true;
}
/* a squad link: present 0 = none, 1 = a squad found (worldId its id, "" = not read), other = not named */
inline std::string SquadLinkText(int present, const std::string& worldId)
{
    if (present == 0) return kLinkNone;
    return (present == 1 && LinkIdOk(worldId)) ? "squad:" + worldId : std::string(kLinkUnknown);
}
inline bool HeadLinkKeyOurs(const std::string& k) { return k.compare(0, 8, "mp link ") == 0; }
/* the "separated" link into the head copy: every earlier "mp link " field dropped (a retired link of an older head included, owner
   decision 2070), then "mp link separated" written ("" = not named = "unknown"). Returns 1 when it was written as unknown, else 0. */
inline int HeadSetSeparated(SquadHead* h, const std::string& separated)
{
    std::vector<std::pair<std::string, std::string> > s;
    for (size_t k = 0; k < h->s.size(); ++k) if (!HeadLinkKeyOurs(h->s[k].first)) s.push_back(h->s[k]);
    const std::string v = separated.empty() ? std::string(kLinkUnknown) : separated;
    s.push_back(std::make_pair(std::string(kHeadLinkSeparatedKey), v));
    h->s.swap(s);
    std::sort(h->s.begin(), h->s.end(), HeadPairLess<std::string>);
    return v == kLinkUnknown ? 1 : 0;
}
/* T-1580 squad rename (F2555 / F2556): THE SQUAD'S NAME - a text field of the head COPY (never the engine's state record: the engine
   keeps the name as that record's title, written only at its own save, decomp_372db0:70), read off the live squad at every head write
   (Platoon+0x18, RootObjectBase's shown name - the text the squad screen's name box writes straight in, 0x48D470, with no routine a
   hook could catch), so a rename alone changes the head's bytes and the squad's next write turn writes it. A head string is length-
   prefixed (RecPutStr), so a tab, a line end or any other byte is kept as typed - no escaping. A name that could not be read, or one
   longer than kHeadMaxStr (which DecodeSquadHead refuses), leaves the field out, and a load lays nothing for a head without it (every
   head written before this field). An ordinary string field: the world server's content check (ownrecw::ContentReadable ->
   DecodeSquadHead) takes any string key, so no protocol change; a game built before it reads the field as one it does not use. */
const char* const kHeadNameKey = "mp squad name";
/* the name into the head copy, replacing any earlier one; read = false (or a name over kHeadMaxStr) leaves the field out. 1 = written */
inline int HeadSetName(SquadHead* h, bool read, const std::string& name)
{
    std::vector<std::pair<std::string, std::string> > s;
    for (size_t k = 0; k < h->s.size(); ++k) if (h->s[k].first != kHeadNameKey) s.push_back(h->s[k]);
    const bool put = read && name.size() <= kHeadMaxStr;
    if (put) s.push_back(std::make_pair(std::string(kHeadNameKey), name));
    h->s.swap(s);
    std::sort(h->s.begin(), h->s.end(), HeadPairLess<std::string>);
    return put ? 1 : 0;
}
/* the head's name field: true (and *out) when the head carries one - an empty name is a name */
inline bool HeadName(const SquadHead& h, std::string* out)
{
    for (size_t k = 0; k < h.s.size(); ++k) if (h.s[k].first == kHeadNameKey) { *out = h.s[k].second; return true; }
    return false;
}
/* THE LAY RULE at a load (owner 2078: the server always wins): a squad's live name is set to its head's name only when the head is this
   player's OWN record (a team record is never laid on this game's squads), carries the field, and the live name was read and differs.
   kSnFailed is the store's outcome when the set (or its read-back) failed; this rule never returns it. Pure. */
const int kSnLay = 0, kSnSame = 1, kSnNoField = 2, kSnTeam = 3, kSnLiveUnread = 4, kSnFailed = 5;
inline int SquadNameLayDecide(bool ownRecord, bool haveField, const std::string& recName, bool liveRead, const std::string& liveName)
{
    if (!ownRecord) return kSnTeam;
    if (!haveField) return kSnNoField;
    if (!liveRead) return kSnLiveUnread;
    return recName == liveName ? kSnSame : kSnLay;
}
inline const char* SquadNameLayName(int v)
{
    return v == kSnLay ? "laid" : v == kSnSame ? "same" : v == kSnNoField ? "no-name-field" : v == kSnTeam ? "team-record"
         : v == kSnLiveUnread ? "live-name-unread" : v == kSnFailed ? "set-failed" : "?";
}
/* T3424 (F2559): AN ARMED NAME WAITS FOR ITS SQUAD - a load's edge can run before the game has read a squad the save has, so each
   armed name is judged when its squad is first seen (store.cpp OwnSqNameLayFirst) and its entry is dropped once decided: laid, the same,
   or a set that failed (no retry). Only a live name that did not read keeps it - the squad's next head write tries again, up to
   kSqNameUnreadMax tries (SquadNameUnreadSettle). Pure. */
inline bool SquadNameArmDrop(int outcome) { return outcome != kSnLiveUnread; }
/* the entry for sid settled after outcome: dropped when SquadNameArmDrop says so. Returns 1 when it was dropped */
inline int SquadNameArmedSettle(std::map<std::string, std::string>* armed, const std::string& sid, int outcome)
{
    if (!SquadNameArmDrop(outcome)) return 0;
    return armed->erase(sid) != 0 ? 1 : 0;
}
/* T-1580 re-check fold 2: AN UNREAD LIVE NAME IS TRIED A BOUNDED NUMBER OF TIMES - each try holds the squad's head, so the entry is
   kept for tries below kSqNameUnreadMax and settled as failed at kSqNameUnreadMax (first sight plus two regular write turns; tries are
   counted, there is no timer). tries = this squad's unread tries so far, this one included. Returns kSnLiveUnread (keep the entry) or
   kSnFailed (settle it: SquadNameArmedSettle drops it and the head goes out). Pure. */
const int kSqNameUnreadMax = 3;
inline int SquadNameUnreadSettle(int tries) { return tries < kSqNameUnreadMax ? kSnLiveUnread : kSnFailed; }
/* T-1580 job group (F2566): A PLAYER SQUAD'S CURRENT TOWN AND ITS ARRIVAL TIME - two fields of the head COPY
   (never the engine's state record, whose "currenttown" / "towntime" date from the engine's last save), read off the live squad's AI
   object (Platoon+0xF8) at every head write: the current town (+0x138, a town pointer the town checker 0x2688D0 rewrites on every town
   entry and exit - written here by the town's shared string id, never a game-local number) and the arrival time (+0x140, a double the
   checker stamps when the slot was empty and a town is found; the engine saves it as the float "towntime" and loads it back as that
   float, decomp_272c20:121, so it is kept here as a float). The arrival reaches the record at the squad's next head write (the same
   write turn the squad name uses), not at the town checker. Town values: a shared id, or "none" (no current town). A head without the
   fields (every head written before them) lays nothing. Ordinary string / number fields with mod-own keys (an engine key such as
   "towntime" or "currenttown" here would make the head unreadable, F2470): no protocol change. */
const char* const kHeadJobTownKey = "mp job town";
const char* const kHeadJobTimeKey = "mp job towntime";
/* both fields into the head copy, replacing earlier ones; read = false (or a town that is neither "none" nor a shared id a field can
   hold) leaves both out, so the head keeps no stale value. 1 = written */
inline int HeadSetJob(SquadHead* h, bool read, const std::string& town, double time)
{
    std::vector<std::pair<std::string, std::string> > s;
    for (size_t k = 0; k < h->s.size(); ++k) if (h->s[k].first != kHeadJobTownKey) s.push_back(h->s[k]);
    std::vector<std::pair<std::string, float> > f;
    for (size_t k = 0; k < h->f.size(); ++k) if (h->f[k].first != kHeadJobTimeKey) f.push_back(h->f[k]);
    const bool put = read && (town == kLinkNone || LinkIdOk(town));
    if (put)
    {
        s.push_back(std::make_pair(std::string(kHeadJobTownKey), town));
        f.push_back(std::make_pair(std::string(kHeadJobTimeKey), (float)time));
    }
    h->s.swap(s); h->f.swap(f);
    std::sort(h->s.begin(), h->s.end(), HeadPairLess<std::string>);
    std::sort(h->f.begin(), h->f.end(), HeadPairLess<float>);
    return put ? 1 : 0;
}
/* the head's job fields: true (and *town, *time) only when the head carries both */
inline bool HeadJob(const SquadHead& h, std::string* town, float* time)
{
    bool ht = false, hf = false;
    for (size_t k = 0; k < h.s.size(); ++k) if (h.s[k].first == kHeadJobTownKey) { *town = h.s[k].second; ht = true; }
    for (size_t k = 0; k < h.f.size(); ++k) if (h.f[k].first == kHeadJobTimeKey) { *time = h.f[k].second; hf = true; }
    return ht && hf;
}
/* the arrival time compared at the precision the head keeps (a float): the engine saves it as a float and loads it back as that
   float, so after an ordinary relaunch the live value and the stored one are the same here. Pure. */
inline bool SquadJobTimeSame(float rec, double live) { return (float)live == rec; }
/* THE LAY RULE at a load (the server always wins), for this player's own squads only (the armed map holds only this
   player's own records): nothing without both fields; a record of "none" is kSjRecNone, judged on by SquadJobNoneDecide (below) from
   the live slot alone; a live value that did not read lays nothing yet; the same town and time (at the stored precision) are left as
   they are; a town not known here leaves the engine's values; otherwise the town and then the time are written. kSjFailed is the
   store's outcome when the write (or its read-back) failed, or an unread live value past its tries; kSjLayNone comes only from
   SquadJobNoneDecide, kSjMoved only from the store on SquadJobMovedOn's verdict; this rule returns none of the three. Pure. */
const int kSjLay = 0, kSjSame = 1, kSjNoField = 2, kSjRecNone = 3, kSjLiveUnread = 4, kSjTownUnknown = 5, kSjFailed = 6;
const int kSjLayNone = 7, kSjMoved = 8;
inline int SquadJobLayDecide(bool haveField, const std::string& recTown, float recTime, bool liveRead, const std::string& liveTown,
                             double liveTime, bool townFound)
{
    if (!haveField) return kSjNoField;
    if (recTown == kLinkNone) return kSjRecNone;
    if (!liveRead) return kSjLiveUnread;
    if (recTown == liveTown && SquadJobTimeSame(recTime, liveTime)) return kSjSame;
    return townFound ? kSjLay : kSjTownUnknown;
}
/* A RECORD OF "none" (the world server's record says the squad is in no town, and the record wins): a live slot holding a town is
   cleared - kSjLayNone: the current town (+0x138) set to 0 and the arrival time (+0x140) left, so the engine's own town checker stamps
   a fresh arrival on its next tick if the squad stands in a town; an empty live slot is kSjSame; a slot that did not read waits
   (kSjLiveUnread). Only the slot counts, never the town's id. Pure. */
inline int SquadJobNoneDecide(bool slotRead, bool slotHoldsTown)
{
    if (!slotRead) return kSjLiveUnread;
    return slotHoldsTown ? kSjLayNone : kSjSame;
}
inline const char* SquadJobLayName(int v)
{
    return v == kSjLay ? "laid" : v == kSjSame ? "same" : v == kSjNoField ? "no-job-fields" : v == kSjRecNone ? "record-none"
         : v == kSjLiveUnread ? "live-job-unread" : v == kSjTownUnknown ? "town-unknown-here" : v == kSjFailed ? "set-failed"
         : v == kSjLayNone ? "laid-none" : v == kSjMoved ? "moved-on" : "?";
}
/* an armed job entry is dropped once decided; only a live value that did not read keeps it, for kSqNameUnreadMax tries (the name's
   bound), and is settled as failed at the last - and only while its squad stays where it was (SquadJobMovedOn, below). Pure. */
inline int SquadJobUnreadSettle(int tries) { return tries < kSqNameUnreadMax ? kSjLiveUnread : kSjFailed; }
/* WHETHER A KEPT ENTRY'S SQUAD HAS MOVED ON: at the first failed try whose raw slots read (the town pointer +0x138 and the arrival time
   +0x140 - they can read when the town's id does not), the store keeps them; at each later try, raw slots that read and differ from the
   kept ones mean the squad entered or left a town in this session after the load, so the record's town and time are older than the
   squad's own move - true: the entry is settled as kSjMoved and nothing is laid. Nothing kept, or raw slots that did not read now:
   false (the try goes on, its unread tries bounded by SquadJobUnreadSettle). The pointers are compared, never followed. Pure. */
inline bool SquadJobMovedOn(bool haveFirst, const void* firstTown, double firstTime, bool liveRaw, const void* liveTown, double liveTime)
{
    return haveFirst && liveRaw && (firstTown != liveTown || firstTime != liveTime);
}
/* T-1303 item (2), design C: WHETHER A SQUAD THE SAVE LACKS IS REBUILT at this load - from its records, after the load, under its own
   id. Every check that can fail before the engine's load is made here, BEFORE the roster check lays the squad its people left (P)
   without them: a restore candidate (RestoreVerdict: its head stored, read, of that squad, filled), its squad record read and parsed,
   the head's position, its template found in the game's data, and the record's load copy written and read back. Only a squad that
   passes all of them joins the roster check as a squad (restore = 1), so P passes without the people now in it; any other keeps
   today's road (P is settled as before - its people copied back or P refused). Returns kNsBuild, or the first check that failed. */
/* fold (review H1 a): also the engine rows the build calls (addresses found) and a squad (0x1E) record in the record's bytes - the
   build's other failures (the player faction, which the load itself makes, and the engine calls) cannot be known before the load */
const int kNsBuild = 0, kNsNotCandidate = 1, kNsRecordBad = 2, kNsNoPosition = 3, kNsNoTemplate = 4, kNsCopyFail = 5, kNsNoSquadRecord = 6,
          kNsNoEngineRows = 7;
inline int NewSquadDecide(int restoreVerdict, bool recordRead, bool haveSquadRecord, bool havePosition, bool templateFound, bool engineRows,
                          bool copyWritten)
{
    if (restoreVerdict != kRestoreYes) return kNsNotCandidate;
    if (!recordRead) return kNsRecordBad;
    if (!haveSquadRecord) return kNsNoSquadRecord;
    if (!havePosition) return kNsNoPosition;
    if (!templateFound) return kNsNoTemplate;
    if (!engineRows) return kNsNoEngineRows;
    if (!copyWritten) return kNsCopyFail;
    return kNsBuild;
}
inline const char* NewSquadWhyName(int v)
{
    return v == kNsBuild ? "build" : v == kNsNotCandidate ? "not-a-candidate" : v == kNsRecordBad ? "record-unreadable"
         : v == kNsNoSquadRecord ? "record-holds-no-squad-record" : v == kNsNoPosition ? "head-has-no-position" : v == kNsNoTemplate ? "template-not-found"
         : v == kNsNoEngineRows ? "engine-rows-missing" : v == kNsCopyFail ? "load-copy-not-written" : "?";
}
/* WHAT A REFUSED REBUILD LEAVES FOR LATER LOADS, for a brought-back character its record may hold (fallenwire.h PendRec): can this record
   still be laid one day? headBytes / recBytes: the head's / the record's stored bytes are the ones its index line names; headServer /
   recServer: the world server lists that key, so the take before the next load brings a good copy back.
     kNsLaterNever  the same bytes are refused at every load, or do not read with no other copy to come
     kNsLaterNext   the next load tries again: a copy comes back, the load copy could not be written, this game's address table lacks a row
     kNsLaterClose  the bytes are good and only the squad's template is missing: putting its mod back would let a load lay it */
enum { kNsLaterNever = 0, kNsLaterNext = 1, kNsLaterClose = 2 };
inline int NewSquadLater(int restoreVerdict, int why, bool headBytes, bool headServer, bool recBytes, bool recServer)
{
    if (restoreVerdict == kRestoreHeadBad) return !headBytes && headServer ? kNsLaterNext : kNsLaterNever;
    if (restoreVerdict != kRestoreYes) return kNsLaterNever;
    if (why == kNsRecordBad) return !recBytes && recServer ? kNsLaterNext : kNsLaterNever;
    if (why == kNsNoTemplate) return kNsLaterClose;
    return (why == kNsNoEngineRows || why == kNsCopyFail) ? kNsLaterNext : kNsLaterNever;
}
/* the squads of the save that pass the roster check only because the rebuilt squads are counted (a split's source, P): applied in
   `with` (the check with the rebuilt squads) and refused in `without` (the same roster, resolved with them left out); i runs over
   `without`'s squads, which are `with`'s first squads in the same order */
inline int RosterSourcePass(const std::vector<RosterSquad>& without, const std::vector<RosterSquad>& with)
{
    int n = 0;
    for (size_t i = 0; i < without.size() && i < with.size(); ++i) if (with[i].apply && !with[i].restore && !without[i].apply) ++n;
    return n;
}
/* THE RESTORE DRY RUN at a load: the roster check run again with the restore candidates added, on a copy of the roster as it
   was BEFORE this load's own check (`unmarked`) - the live check refuses squads in place (apply = 0), and a squad refused there
   would stay refused in any copy made after it, so a split's source could never be seen to pass. *shadow = unmarked + restores
   after the check, *rc its counts; `live` = the roster after this load's own check (same order as unmarked). Returns the squads
   of the save the live check refused that the dry run would apply (a split's source). */
inline int RosterShadowRun(const std::vector<RosterSquad>& unmarked, const std::vector<RosterSquad>& live,
                           const std::vector<RosterSquad>& restores, const std::vector<std::string>& fixed,
                           std::vector<RosterSquad>* shadow, RosterCounts* rc, const std::map<std::string, int>* left = 0)
{
    *shadow = unmarked;
    shadow->insert(shadow->end(), restores.begin(), restores.end());
    RosterResolve(shadow, fixed, rc, left);
    int sourceWouldPass = 0;
    for (size_t i = 0; i < unmarked.size() && i < live.size(); ++i) if ((*shadow)[i].apply && !live[i].apply) ++sourceWouldPass;
    return sourceWouldPass;
}

/* C research: the floatFields and stringFields maps Research::save 0x8301E0 writes into a 0x15 record ("num currents", "num finished",
   "current prog<i>" / "current<i>", "finished<i>" and the paid list), sorted by key: "om3r", count, (key, float)...,
   count, (key, string)... */
struct ResearchRec
{
    std::vector<std::pair<std::string, float> >       f;
    std::vector<std::pair<std::string, std::string> > s;
};
inline bool ResFLess(const std::pair<std::string, float>& a, const std::pair<std::string, float>& b) { return a.first < b.first; }
inline bool ResSLess(const std::pair<std::string, std::string>& a, const std::pair<std::string, std::string>& b) { return a.first < b.first; }
inline void SortResearch(ResearchRec* r) { std::sort(r->f.begin(), r->f.end(), ResFLess); std::sort(r->s.begin(), r->s.end(), ResSLess); }
inline void EncodeResearch(const ResearchRec& r, std::vector<char>* out)
{
    out->clear(); RecPutStr(out, "om3r");
    RecPutI32(out, (int)r.f.size());
    for (size_t i = 0; i < r.f.size(); ++i) { RecPutStr(out, r.f[i].first); RecPutF32(out, r.f[i].second); }
    RecPutI32(out, (int)r.s.size());
    for (size_t i = 0; i < r.s.size(); ++i) { RecPutStr(out, r.s[i].first); RecPutStr(out, r.s[i].second); }
}
inline bool DecodeResearch(const std::vector<char>& b, ResearchRec* r)
{
    GdcCur c; RecCur(&c, b);
    if (!RecTag(&c, "om3r")) return false;
    ResearchRec o;
    const int nf = GdcCount(&c, 8);
    for (int i = 0; i < nf && !c.bad; ++i) { std::string k; GdcStr(&c, &k); const float v = GdcF32(&c); o.f.push_back(std::make_pair(k, v)); }
    const int ns = GdcCount(&c, 8);
    for (int i = 0; i < ns && !c.bad; ++i) { std::string k, v; GdcStr(&c, &k); GdcStr(&c, &v); o.s.push_back(std::make_pair(k, v)); }
    if (!RecEnd(&c)) return false;
    *r = o; return true;
}
/* THE TRAP (decomp_835220.txt:157-183, 267-271): Research::load resolves "finished<i>" for i < "num finished"; if none
   resolves it calls setResearched("_Default Start") - a toast. The restore is REFUSED unless this is >= 1: the number of
   i < num finished whose "finished<i>" is present and non-empty. */
inline int ResearchFinishedUsable(const ResearchRec& r)
{
    float nf = 0.0f;
    for (size_t i = 0; i < r.f.size(); ++i) if (r.f[i].first == "num finished") nf = r.f[i].second;
    if (!(nf >= 1.0f)) return 0;
    const int n = nf > 100000.0f ? 100000 : (int)nf;
    std::set<std::string> have;
    for (size_t i = 0; i < r.s.size(); ++i)
        if (r.s[i].first.compare(0, 8, "finished") == 0 && !r.s[i].second.empty()) have.insert(r.s[i].first);
    int k = 0;
    for (int i = 0; i < n; ++i) { char b[32]; std::sprintf(b, "finished%d", i); if (have.count(b) != 0) ++k; }
    return k;
}

/* D map knowledge: per town the discovered (+0x180), explored (+0x181) and recently discovered (+0x182) bytes, sorted by the town's name.
   "om3j": count, (key, byte, byte, byte)... - key = the placed-town key (townverwire.h TvKey: the town's OWN record and its place in
   whole metres). Many towns share one record (eight Hive Villages), and a town that changed to another version (new leader, destroyed)
   keeps its own record and its place, so its mark stays with it. A town whose place does not read has its record's id alone.
   Player towns are not in it: they all share one record and their centre moves. A player's own outposts are marked by the save that
   holds them, or by the founding when they are made again; the other players' outposts it found are in pp.outposts by id.
   A row whose town is not in this game stays in the record (MapPlan kept), so its mark comes back when the town does.
   Older records still read. "om3e": (sid, byte, byte, byte)... sid = the record the town SHOWED (its version's, if it had one), one row
   per town and no place - rows of one sid do not say which town each is of (MapLayPlan). "om3d": the same without the third byte: its
   rows' recent is -1 (not recorded) and the lay-back leaves that town's live byte as it is (MapRecentLay).
   A build that does not know om3j refuses the record as unreadable (DecodeMap): the marks of its own save stay, and its next write
   replaces the record with one of its own form. */
struct MapRow
{
    std::string   sid;      /* placed 1: the town's key; 0: the record it showed */
    unsigned char disc, expl;
    int           recent;   /* T-1580: Town+0x182 'recently discovered' 0..255 as read; -1 = not recorded (an om3d row) */
    int           placed;   /* 1 = a row of an om3j record */
    MapRow() : disc(0), expl(0), recent(-1), placed(0) {}
};
inline bool MapRowLess(const MapRow& a, const MapRow& b)
{
    if (a.sid != b.sid) return a.sid < b.sid;
    if (a.disc != b.disc) return a.disc < b.disc;
    if (a.expl != b.expl) return a.expl < b.expl;
    return a.recent < b.recent;
}
/* T-1580: 1 = every row carries its recently-discovered byte (the record is written as om3j or om3e); a row without one (-1, or a value no
   byte holds) makes the record om3d, as before this piece - never a made-up byte */
inline int MapAllRecent(const std::vector<MapRow>& rows)
{
    for (size_t i = 0; i < rows.size(); ++i) if (rows[i].recent < 0 || rows[i].recent > 255) return 0;
    return 1;
}
/* 1 = there are rows and every one is placed (the record is om3j) */
inline int MapAllPlaced(const std::vector<MapRow>& rows)
{
    for (size_t i = 0; i < rows.size(); ++i) if (rows[i].placed == 0) return 0;
    return rows.empty() ? 0 : 1;
}
inline void EncodeMap(const std::vector<MapRow>& rowsIn, std::vector<char>* out)
{
    std::vector<MapRow> rows = rowsIn;
    std::sort(rows.begin(), rows.end(), MapRowLess);
    const int withRecent = MapAllRecent(rows);
    out->clear(); RecPutStr(out, withRecent == 0 ? "om3d" : MapAllPlaced(rows) != 0 ? "om3j" : "om3e");
    RecPutI32(out, (int)rows.size());
    for (size_t i = 0; i < rows.size(); ++i)
    {
        RecPutStr(out, rows[i].sid); out->push_back((char)rows[i].disc); out->push_back((char)rows[i].expl);
        if (withRecent != 0) out->push_back((char)(unsigned char)rows[i].recent);   /* T-1580 */
    }
}
inline bool DecodeMap(const std::vector<char>& b, std::vector<MapRow>* rows)
{
    GdcCur c; RecCur(&c, b);
    std::string tag; GdcStr(&c, &tag);
    const bool v3 = tag == "om3j", v2 = v3 || tag == "om3e";   /* om3e = om3d plus the recently-discovered byte; om3j = om3e with placed keys */
    if (c.bad || (!v2 && tag != "om3d")) return false;
    std::vector<MapRow> o;
    const int n = GdcCount(&c, v2 ? 7 : 6);
    for (int i = 0; i < n && !c.bad; ++i)
    {
        MapRow r; GdcStr(&c, &r.sid); r.disc = GdcU8(&c); r.expl = GdcU8(&c);
        if (v2) r.recent = (int)GdcU8(&c);
        r.placed = v3 ? 1 : 0;
        o.push_back(r);
    }
    if (!RecEnd(&c)) return false;
    rows->swap(o); return true;
}
/* T-1580 (F2548 b): the lay-back of the recently-discovered byte - EXACT, as the record gives it (it is cleared in play, 0x48F110:51,
   so the never-lower rule of discovered / explored (MapMergeByte) does not apply); a row with none recorded (-1) keeps the live byte */
inline unsigned char MapRecentLay(int rec, unsigned char live) { return (rec >= 0 && rec <= 255) ? (unsigned char)rec : live; }
/* ONE TOWN OF THIS GAME'S TOWN LIST: its key, its own record, the record it shows now (its version's when it has one) and its marks */
struct MapTown
{
    std::string   key, own, shown;
    int           player;   /* 1 = a player's town (its own or a copy of another player's) */
    unsigned char disc, expl;
    int           recent;
    MapTown() : player(0), disc(0), expl(0), recent(-1) {}
};
const char* const kMapPlayerTown = "player_town_template";   /* the one record every player town is founded from */
/* placedKey: the town's placed-town key (TvKey), empty when its place does not read */
inline void MapTownName(MapTown* t, const std::string& shown, const std::string& placedKey)
{
    const size_t at = placedKey.rfind('@');
    const bool placed = at != std::string::npos && at != 0;
    t->shown = shown;
    t->own = placed ? placedKey.substr(0, at) : shown;
    t->player = t->own == kMapPlayerTown ? 1 : 0;
    t->key = (placed && t->player == 0) ? placedKey : t->own;
}
/* the record's rows: every town but the players' by its key; oldForm 1 (a test lever's): the om3e rows, every town by the record it shows */
inline std::vector<MapRow> MapRowsOf(const std::vector<MapTown>& towns, int oldForm)
{
    std::vector<MapRow> rows;
    for (size_t i = 0; i < towns.size(); ++i)
    {
        if (oldForm == 0 && towns[i].player != 0) continue;
        MapRow r;
        r.sid = oldForm != 0 ? towns[i].shown : towns[i].key; r.placed = oldForm != 0 ? 0 : 1;
        r.disc = towns[i].disc; r.expl = towns[i].expl; r.recent = towns[i].recent;
        rows.push_back(r);
    }
    return rows;
}
/* a town key's parts: its own record and, when the key has one, its place */
struct MapSpot
{
    std::string own;
    int         has;   /* 1 = x / z are the place */
    float       x, z;
    explicit MapSpot(const std::string& key) : own(key), has(0), x(0), z(0)
    {
        const size_t at = key.rfind('@');
        if (at == std::string::npos || at == 0 || cooptv::TvKeyPos(key, &x, &z) == 0) return;
        own = key.substr(0, at); has = 1;
    }
};
/* THE LAY-BACK OF A MAP RECORD.
   A key names one town (two only when a mod puts two towns of one record on one spot): its row is laid on it.
   Rows and towns left over (a town moved by a mod or a game update, a place that did not read at the write or now) meet by their own
   record: the pairs of the nearest places first, none farther apart than kMapMovedMax; then the rows and towns without a place, by the
   count rule, with the rows and towns still left. A placed row and a placed town farther apart are two different towns and never meet.
   The rows of an older record name no place: every row of a name and every town that shows it - or whose own record it is, when no row
   names the version it shows - are taken together by the count rule. A row that names a version no town shows now counts for the town
   record that lists it (versions).
   THE COUNT RULE: the rows say how many of the towns were found, not which. When the loaded save is of this very record (saveOurs) and
   holds as many marks, those are the found ones and none is added; otherwise every one of the towns gets the mark: one too many rather
   than one lost. One row and one town: exactly that row. Discovered and explored each by their own count.
   A mark is never lowered. Recently discovered: as recorded; rows taken together that differ do not say whose it is: the live bytes stay.
   A row that finds no town is kept for the next write; of more rows than towns the most marked ones over the number. */
struct MapLay
{
    int           had;      /* 1 = a row was laid on the town; 0 = none, or a player's town */
    int           unsure;   /* 1 = a mark is added here though the rows do not say it was this town */
    int           moved;    /* 1 = the row has another key of the same own record */
    unsigned char disc, expl;
    int           recent;   /* -1 = the live byte stays */
    MapLay() : had(0), unsure(0), moved(0), disc(0), expl(0), recent(-1) {}
};
struct MapPlan
{
    std::vector<MapLay> lay;    /* one per live town */
    std::vector<MapRow> kept;   /* the rows with no town here, as rows of an om3j record */
};
const size_t kMapKeptMax = 1024;
const double kMapMovedMax = 500.0;   /* game units: the farthest a town can have moved and still be the same one; the closest two of one name stand 1,270 apart */
inline int MapMarks(const MapRow& r) { return (r.disc != 0 ? 1 : 0) + (r.expl != 0 ? 1 : 0); }
/* n of these rows kept, the most marked first; a row with no recently-discovered byte is kept as not recently discovered */
inline void MapKeep(const std::vector<MapRow>& rec, const std::vector<size_t>& rows, size_t n, std::vector<MapRow>* kept)
{
    for (int marks = 2; marks >= 0; --marks)
        for (size_t i = 0; i < rows.size() && n > 0; ++i)
        {
            if (MapMarks(rec[rows[i]]) != marks) continue;
            MapRow r = rec[rows[i]];
            r.placed = 1; if (r.recent < 0) r.recent = 0;
            kept->push_back(r); --n;
        }
}
/* the count rule on these rows and these towns; keep 1: the rows over the number of towns are kept */
inline void MapLayGroup(const std::vector<MapRow>& rec, const std::vector<size_t>& rows, const std::vector<MapTown>& live, const std::vector<size_t>& towns,
                        int saveOurs, int moved, int keep, MapPlan* p)
{
    size_t found = 0, expl = 0, liveFound = 0, liveExpl = 0;
    unsigned char discMax = 0, explMax = 0;
    int recent = -1;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const MapRow& r = rec[rows[i]];
        if (r.disc != 0) ++found;
        if (r.expl != 0) ++expl;
        if (r.disc > discMax) discMax = r.disc;
        if (r.expl > explMax) explMax = r.expl;
        recent = (i == 0 || recent == r.recent) ? r.recent : -1;
    }
    for (size_t i = 0; i < towns.size(); ++i)
    {
        if (live[towns[i]].disc != 0) ++liveFound;
        if (live[towns[i]].expl != 0) ++liveExpl;
    }
    const bool addDisc = !(saveOurs != 0 && liveFound >= found), addExpl = !(saveOurs != 0 && liveExpl >= expl);
    const size_t most = rows.size() > towns.size() ? rows.size() : towns.size();
    for (size_t i = 0; i < towns.size(); ++i)
    {
        const MapTown& t = live[towns[i]];
        MapLay& l = p->lay[towns[i]];
        l.had = 1; l.moved = moved; l.disc = t.disc; l.expl = t.expl; l.recent = recent;
        if (addDisc && l.disc < discMax) { l.disc = discMax; if (found < most) l.unsure = 1; }
        if (addExpl && l.expl < explMax) { l.expl = explMax; if (expl < most) l.unsure = 1; }
    }
    if (keep != 0 && rows.size() > towns.size()) MapKeep(rec, rows, rows.size() - towns.size(), &p->kept);
}
/* the leftover rows and towns of one own record: the nearest places first, then by the count rule a town without a place with every row
   left, and a placed town with the rows without a place */
inline void MapLayLeft(const std::vector<MapRow>& rec, const std::vector<size_t>& rows, const std::vector<MapTown>& live, const std::vector<size_t>& towns,
                       int saveOurs, MapPlan* p)
{
    std::vector<MapSpot> rs, ts;
    for (size_t i = 0; i < rows.size(); ++i) rs.push_back(MapSpot(rec[rows[i]].sid));
    for (size_t i = 0; i < towns.size(); ++i) ts.push_back(MapSpot(live[towns[i]].key));
    std::vector<std::pair<double, std::pair<size_t, size_t> > > near2;
    for (size_t i = 0; i < rows.size(); ++i)
        for (size_t k = 0; k < towns.size(); ++k)
            if (rs[i].has != 0 && ts[k].has != 0)
            {
                const double dx = (double)rs[i].x - ts[k].x, dz = (double)rs[i].z - ts[k].z;
                if (dx * dx + dz * dz <= kMapMovedMax * kMapMovedMax) near2.push_back(std::make_pair(dx * dx + dz * dz, std::make_pair(i, k)));
            }
    std::sort(near2.begin(), near2.end());
    std::vector<int> rowDone(rows.size(), 0), townDone(towns.size(), 0);
    for (size_t n = 0; n < near2.size(); ++n)
    {
        const size_t i = near2[n].second.first, k = near2[n].second.second;
        if (rowDone[i] != 0 || townDone[k] != 0) continue;
        rowDone[i] = 1; townDone[k] = 1;
        MapLayGroup(rec, std::vector<size_t>(1, rows[i]), live, std::vector<size_t>(1, towns[k]), saveOurs, 1, 0, p);
    }
    std::vector<size_t> rAll, rPlaced, rBare, tPlaced, tBare;
    for (size_t i = 0; i < rows.size(); ++i)
        if (rowDone[i] == 0) { rAll.push_back(rows[i]); (rs[i].has != 0 ? rPlaced : rBare).push_back(rows[i]); }
    for (size_t k = 0; k < towns.size(); ++k)
        if (townDone[k] == 0) (ts[k].has != 0 ? tPlaced : tBare).push_back(towns[k]);
    if (!rAll.empty() && !tBare.empty()) MapLayGroup(rec, rAll, live, tBare, saveOurs, 1, 0, p);
    if (!rBare.empty() && !tPlaced.empty()) MapLayGroup(rec, rBare, live, tPlaced, saveOurs, 1, 0, p);
    /* the rows over: the placed ones over the towns without a place, the others over the towns then left */
    const size_t bareLeft = tBare.size() > rPlaced.size() ? tBare.size() - rPlaced.size() : 0;
    if (rPlaced.size() > tBare.size()) MapKeep(rec, rPlaced, rPlaced.size() - tBare.size(), &p->kept);
    if (rBare.size() > tPlaced.size() + bareLeft) MapKeep(rec, rBare, rBare.size() - tPlaced.size() - bareLeft, &p->kept);
}
inline void MapLiveNames(const std::vector<MapTown>& live, int placed, std::set<std::string>* names)
{
    for (size_t i = 0; i < live.size(); ++i)
    {
        if (live[i].player != 0) continue;
        names->insert(live[i].own);
        if (placed == 0) names->insert(live[i].shown);
    }
}
/* 1 = a row names a town record no town here has or shows: MapLayPlan's versions can say whose version it is */
inline int MapNeedsVersions(const std::vector<MapRow>& rec, const std::vector<MapTown>& live)
{
    std::set<std::string> names;
    MapLiveNames(live, MapAllPlaced(rec), &names);
    for (size_t i = 0; i < rec.size(); ++i)
        if (rec[i].sid != kMapPlayerTown && names.count(rec[i].placed != 0 ? MapSpot(rec[i].sid).own : rec[i].sid) == 0) return 1;
    return 0;
}
/* versions: a version's record -> the one town record of this game that lists it; saveOurs 1: the loaded save was made in this record's
   world by this player, with this record's store (its multiplayer.mark names it) */
inline void MapLayPlan(const std::vector<MapRow>& rec, const std::vector<MapTown>& live, const std::map<std::string, std::string>& versions, int saveOurs, MapPlan* out)
{
    typedef std::map<std::string, std::vector<size_t> > ByName;
    out->lay.assign(live.size(), MapLay()); out->kept.clear();
    const int placed = MapAllPlaced(rec);
    std::set<std::string> names;
    MapLiveNames(live, placed, &names);
    ByName rows, towns, leftRows, leftTowns;
    for (size_t i = 0; i < rec.size(); ++i)
    {
        if (rec[i].sid == kMapPlayerTown) continue;
        std::string name = rec[i].sid;
        if (placed == 0 && names.count(name) == 0) { const std::map<std::string, std::string>::const_iterator v = versions.find(name); if (v != versions.end()) name = v->second; }
        rows[name].push_back(i);
    }
    for (size_t i = 0; i < live.size(); ++i)
    {
        if (live[i].player != 0) continue;
        const std::string& name = placed != 0 ? live[i].key : rows.count(live[i].shown) != 0 ? live[i].shown : live[i].own;
        if (rows.count(name) != 0) towns[name].push_back(i);
        else leftTowns[live[i].own].push_back(i);
    }
    for (ByName::const_iterator it = rows.begin(); it != rows.end(); ++it)
    {
        const ByName::const_iterator t = towns.find(it->first);
        if (t != towns.end()) { MapLayGroup(rec, it->second, live, t->second, saveOurs, 0, 1, out); continue; }
        std::string own = placed != 0 ? MapSpot(it->first).own : it->first;
        if (names.count(own) == 0) { const std::map<std::string, std::string>::const_iterator v = versions.find(own); if (v != versions.end()) own = v->second; }
        std::vector<size_t>& l = leftRows[own];
        l.insert(l.end(), it->second.begin(), it->second.end());
    }
    for (ByName::const_iterator it = leftRows.begin(); it != leftRows.end(); ++it)
    {
        const ByName::const_iterator t = leftTowns.find(it->first);
        MapLayLeft(rec, it->second, live, t != leftTowns.end() ? t->second : std::vector<size_t>(), saveOurs, out);
    }
    if (out->kept.size() > kMapKeptMax)
    {
        std::vector<size_t> all; std::vector<MapRow> most;
        for (size_t i = 0; i < out->kept.size(); ++i) all.push_back(i);
        MapKeep(out->kept, all, kMapKeptMax, &most);
        out->kept.swap(most);
    }
}
/* the kept rows put into the rows of a write: a row of a key a town here has raises that town's marks in the record (it is laid at the
   next load), any other is added */
inline void MapKeptJoin(std::vector<MapRow>* rows, const std::vector<MapRow>& kept)
{
    std::map<std::string, size_t> at;
    for (size_t i = 0; i < rows->size(); ++i) at[(*rows)[i].sid] = i;
    for (size_t i = 0; i < kept.size(); ++i)
    {
        const std::map<std::string, size_t>::const_iterator it = at.find(kept[i].sid);
        if (it == at.end()) { rows->push_back(kept[i]); continue; }
        MapRow& r = (*rows)[it->second];
        if (kept[i].disc > r.disc) r.disc = kept[i].disc;
        if (kept[i].expl > r.expl) r.expl = kept[i].expl;
    }
}

/* E the player faction row: its name, platoonIDs (Faction+0x260), and per NPC faction (stringID) this faction's standing
   with it (relation, trust, trustNeg) and its standing with this faction (the *Back fields): "om3f", name, platoonIDs,
   count, (sid, 6 floats)... sorted by sid. */
struct FacRow
{
    std::string sid;
    float       rel, trust, trustNeg, relBack, trustBack, trustNegBack;
    int         flags, flagsBack;   /* mmo3 fold 7: ally (1) / atWar (2) bits as WriteEntry keeps them; -1 = not recorded (an om3f record) */
    int         rank;   /* T-1580 (F2548 a): this player's rank in that faction (its FactionRelations +0x10, raised only by dialogue
                           action 35); -1 = not recorded (a record older than om3i, or the value could not be read) */
    FacRow() : rel(0), trust(0), trustNeg(0), relBack(0), trustBack(0), trustNegBack(0), flags(-1), flagsBack(-1), rank(-1) {}
};
struct FactionRec
{
    std::string         name;
    int                 platoonIds;
    std::vector<FacRow> rows;
    /* T-1580 piece 2 (a world server of protocol 200 or older refuses an om3h record's PUT in its content check, so the pair
       SHIPS TOGETHER - the bump to 201 is owed on this branch): the player faction's own PlayerFactionRelations values the engine keeps only in the
       player's save (F2518) - 'global trust' (+0x14) and 'known' (+0x68, the factions met, by stringID). hasPlayer = recorded
       (an om3h record); a team record (RecordOfFaction) never carries them and still encodes as om3g. */
    bool                     hasPlayer;
    float                    globalTrust;
    std::vector<std::string> known;   /* sorted, no repeats */
    /* T-1580 (F2548 a, world-server protocol 210): hasRank = the rows carry this player's rank (an om3i record: the om3g rows each
       with its rank, then a byte saying whether the player block follows). Only this game's own pp.faction record sets it; a team
       record (RecordOfFaction) never does - the rank is the one player's of each game - and still encodes as om3g / om3h. */
    bool                     hasRank;
    FactionRec() : platoonIds(0), hasPlayer(false), globalTrust(0), hasRank(false) {}
};
/* T-1580: a rank the lay-back takes - one a game can hold (the engine only adds 1 to it, 0x680560:1271-1277; the save loader copies it):
   0..kRankLimit. Anything else, and -1 (not recorded), is never laid. */
const int kRankLimit = 1000000;
inline bool RankUsable(int v) { return v >= 0 && v <= kRankLimit; }
/* T-1580: 1 = lay the record's rank `rec` over the live `live` (EXACT: the record's value, higher or lower); 0 = leave it (not recorded,
   not usable, or already the same) */
inline int RankLayStep(int rec, int live) { return (RankUsable(rec) && rec != live) ? 1 : 0; }
inline bool FacRowLess(const FacRow& a, const FacRow& b) { return a.sid < b.sid; }
inline std::vector<std::string> KnownSorted(const std::vector<std::string>& in)
{
    std::set<std::string> s;
    for (size_t i = 0; i < in.size(); ++i) if (!in[i].empty()) s.insert(in[i]);
    return std::vector<std::string>(s.begin(), s.end());
}
/* the lay-back's union rule: the recorded known factions the live set lacks, sorted - the live set is never shrunk */
inline std::vector<std::string> KnownToAdd(const std::vector<std::string>& rec, const std::set<std::string>& live)
{
    const std::vector<std::string> r = KnownSorted(rec);
    std::vector<std::string> out;
    for (size_t i = 0; i < r.size(); ++i) if (live.count(r[i]) == 0) out.push_back(r[i]);
    return out;
}
/* review fold (MED): the player block's read result decides the record's version. Read (1) = om3h with the block; anything else
   = the record WITHOUT the block (om3g, as before this piece), so the standings rows keep syncing. Never an om3h with an empty
   block: the union rule would make one harmless at the lay-back (it adds nothing and never shrinks the live set), but it would
   stand for "no known factions". */
inline void FactionSetPlayerBlock(FactionRec* f, int readResult, float trust, const std::vector<std::string>& known)
{
    f->hasPlayer = readResult == 1;
    f->globalTrust = f->hasPlayer ? trust : 0.0f;
    f->known = f->hasPlayer ? KnownSorted(known) : std::vector<std::string>();
}
/* review fold (LOW): no engine range for 'global trust' was found - nothing writes +0x14 but the save loader 0x6B5190, which copies
   the saved float unchecked (F2518) - so only a value no game could hold is refused at the lay-back: not a number, infinite, or
   beyond a million either way */
const float kGlobalTrustLimit = 1.0e6f;
inline bool GlobalTrustUsable(float v) { return v == v && v <= kGlobalTrustLimit && v >= -kGlobalTrustLimit; }
/* T-1580 TEST-ONLY `globaltrust set <value>`: the typed value is taken only when it is a number with nothing after it and the
   lay-back would take it (GlobalTrustUsable) - so the lever never writes a value the proving run could not see laid back */
inline bool GlobalTrustSetValue(const std::string& text, float* v)
{
    if (text.empty()) return false;
    char* end = 0;
    const double d = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || *end != 0 || !(d == d) || d > (double)kGlobalTrustLimit || d < -(double)kGlobalTrustLimit) return false;
    *v = (float)d;
    return GlobalTrustUsable(*v);
}
inline void EncodeFaction(const FactionRec& f, std::vector<char>* out)
{
    std::vector<FacRow> rows = f.rows;
    std::sort(rows.begin(), rows.end(), FacRowLess);
    out->clear(); RecPutStr(out, f.hasRank ? "om3i" : f.hasPlayer ? "om3h" : "om3g"); RecPutStr(out, f.name); RecPutI32(out, f.platoonIds);   /* mmo3 fold 7: om3g = with the flags; T-1580 piece 2: om3h = with the player block; T-1580 (F2548 a): om3i = with the rank */
    RecPutI32(out, (int)rows.size());
    for (size_t i = 0; i < rows.size(); ++i)
    {
        RecPutStr(out, rows[i].sid);
        RecPutF32(out, rows[i].rel); RecPutF32(out, rows[i].trust); RecPutF32(out, rows[i].trustNeg);
        RecPutF32(out, rows[i].relBack); RecPutF32(out, rows[i].trustBack); RecPutF32(out, rows[i].trustNegBack);
        RecPutI32(out, rows[i].flags); RecPutI32(out, rows[i].flagsBack);   /* mmo3 fold 7 */
        if (f.hasRank) RecPutI32(out, RankUsable(rows[i].rank) ? rows[i].rank : -1);   /* T-1580: -1 = not read */
    }
    if (f.hasRank) out->push_back((char)(f.hasPlayer ? 1 : 0));   /* T-1580: om3i - whether the player block follows */
    if (!f.hasPlayer) return;
    const std::vector<std::string> known = KnownSorted(f.known);   /* T-1580 piece 2: the player block */
    RecPutF32(out, f.globalTrust);
    RecPutI32(out, (int)known.size());
    for (size_t i = 0; i < known.size(); ++i) RecPutStr(out, known[i]);
}
inline bool DecodeFaction(const std::vector<char>& b, FactionRec* f)
{
    GdcCur c; RecCur(&c, b);
    std::string tag; GdcStr(&c, &tag);
    const bool v4 = tag == "om3i";   /* T-1580 (F2548 a): om3i = om3g rows each with this player's rank, then a byte: the player block follows (1) or not (0) */
    const bool v3 = tag == "om3h";   /* T-1580 piece 2: om3h = om3g plus the player block; om3g / om3f still read (hasPlayer false) */
    const bool v2 = v4 || v3 || tag == "om3g";   /* mmo3 fold 7: om3g carries the flags; an om3f record (mmo3) still reads, flags -1 */
    if (c.bad || (!v2 && tag != "om3f")) return false;
    FactionRec o;
    GdcStr(&c, &o.name);
    o.platoonIds = GdcI32(&c);
    const int n = GdcCount(&c, v4 ? 40 : v2 ? 36 : 28);   /* mmo3 fold 7; T-1580: + the rank */
    for (int i = 0; i < n && !c.bad; ++i)
    {
        FacRow r; GdcStr(&c, &r.sid);
        r.rel = GdcF32(&c); r.trust = GdcF32(&c); r.trustNeg = GdcF32(&c);
        r.relBack = GdcF32(&c); r.trustBack = GdcF32(&c); r.trustNegBack = GdcF32(&c);
        if (v2) { r.flags = GdcI32(&c); r.flagsBack = GdcI32(&c); }   /* mmo3 fold 7 */
        if (v4) { const int k = GdcI32(&c); r.rank = RankUsable(k) ? k : -1; }   /* T-1580: a value no game holds reads as not recorded */
        o.rows.push_back(r);
    }
    bool block = v3;
    if (v4 && !c.bad)
    {   /* T-1580: the player block's byte - 0 or 1, nothing else */
        o.hasRank = true;
        const unsigned int pb = GdcU8(&c);
        if (pb > 1u) return false;
        block = pb == 1u;
    }
    if (block && !c.bad)   /* T-1580 piece 2 */
    {
        o.hasPlayer = true;
        o.globalTrust = GdcF32(&c);
        const int k = GdcCount(&c, 4);
        for (int i = 0; i < k && !c.bad; ++i) { std::string s; GdcStr(&c, &s); o.known.push_back(s); }
    }
    if (!RecEnd(&c)) return false;
    *f = o; return true;
}
/* platoonIDs is also decision 31(a)'s number-block counter: never stepped back, or a group number is reused */
inline int PlatoonIdsAfterRestore(int live, int rec) { return rec > live ? rec : live; }

/* T-810 re-check fold (finding 3): A SAVE'S MARK ROW - and with it the money hold (no money moves while a save request has a row) -
   STAYS AS LONG AS THE ENGINE SAYS THE SAVE IS STILL GOING, however long that is: its request code (SaveManager+0xA0) not yet seen back
   at 0 (kSaveRequestNone), or, once it has been, the save thread's busy flag (SaveFileSystem+0x1E0) up. requestCode < 0 = it could not
   be read: only that, for the backstop's length, gives the row up (kMarkGiveUp) - a fixed time never releases a save the engine still
   reports. busy < 0 (unreadable) after the request cleared lands it, as before. */
enum { kMarkWait = 0, kMarkLanded = 1, kMarkGiveUp = 2 };
inline int MarkWaitDecide(int requestCleared, int requestCode, int busy, unsigned long waitedMs, unsigned long backstopMs)
{
    if (requestCleared != 0 || requestCode == 0) return busy > 0 ? kMarkWait : kMarkLanded;
    if (requestCode > 0) return kMarkWait;
    return waitedMs < backstopMs ? kMarkWait : kMarkGiveUp;
}

/* THE RESTORE GATE, per category: a record there is laid whatever the save's age (T-1578 A1), once its bytes pass the index line's
   length + CRC. kRsOlder / kRsDirtyAtSave are no longer given (their names stay for older logs). */
const int kRsRestore = 0, kRsAbsent = 1, kRsOlder = 2, kRsBad = 3, kRsDecode = 4, kRsNoFinished = 5, kRsNoResolvable = 6;   /* 6: mmo3 fold 4 */
const int kRsDirtyAtSave = 7;   /* T-1303: an om3 mark lists the key and the record is not newer than the mark - the save's copy stays */
inline int RestoreGate(bool haveLine, bool bytesOk)
{
    if (!haveLine) return kRsAbsent;
    if (!bytesOk) return kRsBad;
    return kRsRestore;
}
inline const char* RestoreWhyName(int w)
{
    switch (w)
    {
    case kRsRestore:    return "restore";
    case kRsAbsent:     return "no-record";
    case kRsOlder:      return "older-than-save";
    case kRsBad:        return "record-crc";
    case kRsDecode:     return "decode";
    case kRsNoFinished: return "no-finished-tech";
    case kRsNoResolvable: return "no-resolvable-tech";   /* mmo3 fold 4 */
    case kRsDirtyAtSave: return "dirty-at-save";   /* T-1303 */
    default:            return "?";
    }
}

/* T-1303 item (1), design B: THE LIST AN om3 MARK CARRIES, decided when the save is asked for (SaveManager::save fills the request
   only; execute's saveGame reads the world on a later pump). The deciding fact is the heartbeat's own comparison, run then on the main
   thread with no write: the live state's bytes against the record the writer would compare with (the queued job, else the last
   committed one). CompareAtSave: 1 = differs (or no record yet), 0 = the same bytes, -1 = could not be read (counts as behind).
   A squad is behind when it is flagged (dirty / write-now / poke / a hand-over not yet written - every held-back write) or its
   comparison is not 0. A category is behind when its writer is off for the process or its comparison is not 0 - every category has a
   timer-only road (money's 1 s compare, research's 30 s queue read, faction's and the map's 30 s heartbeat) - but NOT when its writes
   are held after a refused restore (the record is the newer one then). storeKeys: every key the records store holds. Listed: each
   behind squad, each squad record of the store that no live squad keeps up as the same (gone, given away, not seen by the writer),
   each behind category. Sorted, each once. */
inline int CompareAtSave(bool bytesOk, bool haveLast, unsigned int lastCrc, long long lastLen, unsigned int crc, long long len)
{
    if (!bytesOk) return -1;
    if (!haveLast) return 1;
    return (lastCrc == crc && lastLen == len) ? 0 : 1;
}
inline int SquadBehindAtSave(int flagged, int cmp) { return (flagged != 0 || cmp != 0) ? 1 : 0; }
/* T-1027 (F2410): THE RELEASE LINES THAT NAME AN OWN SQUAD'S STATE WHEN A SAVE IS ASKED FOR, WHEN THE RECORD WRITER FINDS IT EMPTY,
   AND THE KEYS A LOAD KEPT FROM THE SAVE. Text only - no decision reads them. */
enum { kMarkReadInNotLooked = 0, kMarkReadInYes = 1, kMarkReadInNoTarget = 2, kMarkReadInNo = 3, kMarkReadInUnreadable = 4, kMarkReadInAsleep = 5 };
inline const char* MarkReadInName(int r)
{
    return r == kMarkReadInYes ? "yes" : r == kMarkReadInNoTarget ? "noTarget" : r == kMarkReadInNo ? "NO" : r == kMarkReadInUnreadable ? "unreadable"
         : r == kMarkReadInAsleep ? "asleep" : "-";
}
enum { kMarkCmpNotRun = -2 };       /* the compare was not run (the squad was flagged, or the world not live) */
enum { kMarkListedNoList = -1 };    /* no om3 list was made at this request (an om2 mark) */
/* one save request's line for one own squad: chars < 0 = the squad's Pod could not be read ('unread') */
inline std::string MarkSquadLine(int i, int n, const std::string& key, int chars, int readIn, int cmp, int flagged, int behind, int listed, int live)
{
    char b[160];
    std::string s = "[OWNSAVE] save request: own squad ";
    std::sprintf(b, "%d/%d key=", i, n); s += b;
    s += key.empty() ? std::string("(none)") : key;
    if (chars < 0) s += " chars=unread"; else { std::sprintf(b, " chars=%d", chars); s += b; }
    s += " readIn="; s += MarkReadInName(readIn);
    if (cmp == kMarkCmpNotRun) s += " cmp=notRun"; else { std::sprintf(b, " cmp=%d", cmp); s += b; }
    std::sprintf(b, " flagged=%d behind=%d", flagged, behind); s += b;
    if (listed == kMarkListedNoList) s += " listed=noList"; else { std::sprintf(b, " listed=%d", listed); s += b; }
    std::sprintf(b, " live=%d", live); s += b;
    return s;
}
/* the record writer's empty own squad: why it holds no characters, and when its line is due - once per key a minute, or at once when
   the reason changes. seen = a line for this key was written before (lastMs / lastWhy are then that line's). GetTickCount's wrap is safe. */
enum { kEmptySqUnread = 1, kEmptySqAsleep = 2, kEmptySqNoChars = 3 };
const unsigned int kEmptySqLineGapMs = 60000u;
inline const char* EmptySquadWhyName(int why)
{
    return why == kEmptySqUnread ? "the squad could not be read" : why == kEmptySqAsleep ? "no active record (asleep)"
         : why == kEmptySqNoChars ? "zero characters in its active record" : "?";
}
inline bool EmptySquadLineDue(bool seen, unsigned int lastMs, int lastWhy, unsigned int nowMs, int why)
{
    if (!seen || lastWhy != why) return true;
    return (unsigned int)(nowMs - lastMs) >= kEmptySqLineGapMs;
}
/* keys for a line: at most cap of them, comma-separated, then " +n more"; "-" when there are none */
inline std::string KeysCapped(const std::vector<std::string>& keys, size_t cap)
{
    if (keys.empty()) return "-";
    std::string s;
    for (size_t i = 0; i < keys.size() && i < cap; ++i) { if (i) s += ","; s += keys[i]; }
    if (keys.size() > cap)
    {
        char b[48];
        std::sprintf(b, " +%u more", (unsigned int)(keys.size() - cap));
        s += b;
    }
    return s;
}
/* T-1027 D2 (F2417 / F2418): THE ENGINE'S OWN RULE FOR A SQUAD WHOSE CHARACTERS WERE NEVER READ, APPLIED TO AN AWAKE SQUAD TOO.
   The sleeping-squad save 0x36B990 writes a squad's file only when its 'loaded' byte (+8) is set (decomp_36b990.txt:26); the awake
   squad's save 0x4FEB10 (-> 0x4FE980 rebuild, -> 0x36BB50 file writer) and the put-away 0x7EE910 (-> 0x4FE980) have no such check, so
   an unread squad is rebuilt empty, marked loaded and its file repointed. KEEP = return without the engine's call: the squad's stored
   data (+0x10) and its byte (+8) stay as loaded, and the disk read 0x36B490 still reads it later. On the save road the file path
   (+0x18) stays too (the file writer 0x36BB50 does not run). On the put-away road the path is NOT handed over: the put-away's
   0x7EE4A0:82-83 overwrites the sleeping squad's +0x18 with the save's 'content file' entry (review R3, 2026-12-04).
   Facts: readOk (the guarded read of the three fields), loaded (+8 != 0), dataSet (+0x10 != 0), people (+0x58), mpWorld (the mod's
   multiplayer-world save gate; single player stays the base game - manager decision 2026-12-04: named only). ANY THREAD: the hooks
   decide on whichever thread runs the engine's call (review R1, manager decision 2026-12-04 - put-aways run off the main thread too);
   the facts are the squad's own fields, read on that thread inside that call, and the gate the main thread publishes. */
enum { kSqSaveRun = 0, kSqSaveKeep = 1, kSqSaveSpWouldKeep = 2, kSqSaveRunPeopleUnread = 3, kSqSaveRunUnreadable = 4 };
struct SqSaveFacts { int readOk; int loaded; int dataSet; int people; int mpWorld; };
/* the multiplayer-world gate a decision reads: the main thread's own live answer, any other thread the answer the main thread last
   published (its live gate reads the profile's folder text, which only the main thread may read). */
inline int SquadSaveMpWorldFor(int onMain, int liveOnMain, long published) { return onMain != 0 ? (liveOnMain != 0 ? 1 : 0) : (published != 0 ? 1 : 0); }
inline int SquadSaveDecide(const SqSaveFacts& f)
{
    if (f.readOk == 0) return kSqSaveRunUnreadable;
    if (f.loaded != 0) return kSqSaveRun;                  /* read (or built) - the engine's save as always */
    if (f.people != 0) return kSqSaveRunPeopleUnread;      /* byte clear with people present (the store.cpp:39121 doubt): let through, named */
    if (f.dataSet == 0) return kSqSaveRun;                 /* no stored data: 0x36B490 would read nothing either */
    return f.mpWorld != 0 ? kSqSaveKeep : kSqSaveSpWouldKeep;
}
/* the release lines. road 0 = the squad save (0x4FEB10), 1 = the put-away (0x4FE980 from 0x7EE910 or its table slot) */
inline const char* SquadSaveRoadName(int road) { return road == 0 ? "the squad save 0x4FEB10" : "the rebuild 0x4FE980 (put-away / other caller)"; }
inline std::string SquadSaveKeptLine(const std::string& who, int road, long long kept)
{
    char b[64];
    std::sprintf(b, " kept=%lld", kept);
    return "[OWNSAVE] engine save: kept unread squad " + (who.empty() ? std::string("?") : who)
         + " (loaded=0, people=0, data set) - its stored data and file left as loaded; road: " + SquadSaveRoadName(road) + b;
}
inline std::string SquadSaveSpLine(const std::string& who, int road)
{
    return "[OWNSAVE] engine save: single player - unread squad " + (who.empty() ? std::string("?") : who)
         + " (loaded=0, people=0, data set) would be kept in a multiplayer world; the engine's save runs as before; road: " + SquadSaveRoadName(road);
}
inline std::string SquadSavePeopleLine(const std::string& who, int road, int people)
{
    char b[32];
    std::sprintf(b, "%d", people);
    return "[OWNSAVE] engine save: squad " + (who.empty() ? std::string("?") : who) + " has loaded=0 with people=" + b
         + " - let through to the engine's save; road: " + SquadSaveRoadName(road);
}
inline int CatBehindAtSave(int off, int held, int cmp)
{
    if (held != 0) return 0;
    return (off != 0 || cmp != 0) ? 1 : 0;
}
struct MarkSquadFact { std::string key; int flagged; MarkSquadFact() : flagged(0) {} };
/* T-1303 item (2) fold (review H1 b): `owed` = squads armed for a rebuild at the last load and not built yet (its build failed, the world
   changed under it, or the player faction never came). Such a squad has no live squad, but its record is the only copy of its people
   (the squad they left was laid without them): it is left OFF the list, so the next load takes its record again and rebuilds it. */
inline void MarkDirtyKeys(const std::vector<MarkSquadFact>& squads, const std::vector<std::string>& storeKeys, const int catBehind[kCatCount],
                          std::vector<std::string>* out, const std::set<std::string>* owed = 0)
{
    std::vector<std::string> clean, v;
    for (size_t i = 0; i < squads.size(); ++i)
    {
        if (squads[i].key.empty()) continue;
        if (squads[i].flagged != 0) v.push_back(squads[i].key); else clean.push_back(squads[i].key);
    }
    for (size_t i = 0; i < storeKeys.size(); ++i)
        if (IsSquadKey(storeKeys[i]) && std::find(clean.begin(), clean.end(), storeKeys[i]) == clean.end()
            && (owed == 0 || owed->count(storeKeys[i]) == 0)) v.push_back(storeKeys[i]);
    for (int c = 0; c < kCatCount; ++c) if (catBehind[c] != 0) v.push_back(CatKey(c));
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    /* a squad flagged in one row and clean in another (two pointers, one key) stays listed: behind wins */
    out->swap(v);
}
/* T-1303 fold 2 (review M1): a key left OFF the list because its live state matched a record - the queued job, which the writer takes
   off its queue before it commits it - is a promise only once that record is committed. At the mark's write: comparedSeq = the seq it
   was compared against at the request; committedSeq / haveCommitted = the store's last COMMITTED record for it now. A key whose
   committed record is older than what was compared (a failed or unfinished write) goes on the list - its stored record is older than
   the save. Returns the number added; the list stays sorted, each once. */
struct MarkSameAt
{
    std::string key; unsigned long long comparedSeq, committedSeq; int haveCommitted;
    MarkSameAt() : comparedSeq(0), committedSeq(0), haveCommitted(0) {}
};
inline int MarkListUncommitted(std::vector<std::string>* dirty, const std::vector<MarkSameAt>& same)
{
    int added = 0;
    for (size_t i = 0; i < same.size(); ++i)
    {
        if (same[i].key.empty()) continue;
        if (same[i].haveCommitted != 0 && same[i].committedSeq >= same[i].comparedSeq) continue;
        if (std::find(dirty->begin(), dirty->end(), same[i].key) != dirty->end()) continue;
        dirty->push_back(same[i].key); ++added;
    }
    std::sort(dirty->begin(), dirty->end());
    dirty->erase(std::unique(dirty->begin(), dirty->end()), dirty->end());
    return added;
}
/* two requests for one folder: each key's compared seq is the higher of the two (the committed record must reach both) */
inline void MarkSameUnion(std::vector<MarkSameAt>* into, const std::vector<MarkSameAt>& more)
{
    for (size_t i = 0; i < more.size(); ++i)
    {
        size_t j = 0;
        for (; j < into->size(); ++j) if ((*into)[j].key == more[i].key) break;
        if (j == into->size()) into->push_back(more[i]);
        else if (more[i].comparedSeq > (*into)[j].comparedSeq) (*into)[j].comparedSeq = more[i].comparedSeq;
    }
}
/* two requests for the same save folder: the earlier number stands, so the list is both lists */
inline void MarkDirtyUnion(std::vector<std::string>* into, const std::vector<std::string>& more)
{
    into->insert(into->end(), more.begin(), more.end());
    std::sort(into->begin(), into->end());
    into->erase(std::unique(into->begin(), into->end()), into->end());
}

/* ---- mmo3 fold (review-mmo3) ---------------------------------------------------------------------------------------
   1. A category whose restore was refused for a TRANSIENT reason keeps its (newer) record: its writes are HELD. The first
      read after the refusal is the baseline (the save's value); after a 60 s grace a read that differs from it is a real
      change and releases the hold (it is newer progress); the next load decides again. A FINAL refusal (the record is not
      newer, absent, of another world, a lone game, or a research record naming no usable tech) writes as before.
      F2578 / owner 2107 ("the server always wins"): a record the world server holds that this load could not use is NOT final when
      the server's own copy is good - the save's older value must never be written up over it, so its writes are held, and held
      without the 60 s release (RestoreHoldNoRelease): only the next load ends the hold (money: or the record laid, OwnMoneyHoldArm).
      record-crc: this PC's copy is damaged (the take before the next load replaces it, ownrecwire.h). identity: the
      whole load's records were not laid. claim-busy (a squad-file read of the previous load still held its claim when the
      prepare's wait ran out) is FINAL. decode stays FINAL: a record that passes its check value and still does not decode is the
      server's own copy, so a hold would repeat at every load - the save's readable copy may replace it. */
const unsigned int kHoldGraceMs = 60000;
/* T-1240: the reason a whole load's restore is armed with when the records store has no record yet for this world and profile
   (OwnRestoreArmAll: the overlay at a load, the import of a reset world) - the same word the edge reports per category */
const char* const kRsWhyAllNoRecord = "no-record";
/* F2578 re-check fold: a world-reset import whose store index fails the identity check - FINAL (the import writes as before), so an import
   never freezes money / research / map / faction (a load's "identity" holds them until the next load) */
const char* const kRsWhyAllImportIdentity = "import-identity";
/* a load whose prepare waited kClaimWaitBoundMs while a squad-file read of the previous load still held its claim on the overlay entries:
   the whole load's records are refused FINAL - the save loads as it is and is written as before; nothing is held for the session */
const char* const kRsWhyAllClaimBusy = "claim-busy";
inline bool RestoreRefusalFinal(const std::string& why)
{
    return why == "older-than-save" || why == "no-record" || why == "single" || why == "decode" || why == kRsWhyAllImportIdentity || why == kRsWhyAllClaimBusy
        || why == "no-finished-tech" || why == "no-resolvable-tech";   /* F2578: record-crc and identity hold, they are not final */
}
/* F2578 fold: the holds only the next load ends - no real change after the grace releases them */
inline bool RestoreHoldNoRelease(const std::string& why) { return why == "record-crc" || why == "identity"; }
/* F2578: a squad whose record this load refused for good (keys), or every own squad when the whole load's records were not laid
   (holdAll: identity), is not written and gives or takes no item (the hand-over is refused) until the next load */
/* F2578 fold (a): a hold is kept only where the world server has a copy to win. One record (a failed check value, a squad refused for
   good): held when the clean take's index lists its key. The whole load (identity): held when the take ended clean with
   rows. Otherwise the refusal is final (the save's copy is written, as before). */
enum { kSwWrite = 0, kSwHold = 1 };
/* F2578 re-check fold (owner 1858: no working-behaviour change unasked): WHICH squad refusals hold. A roster refusal (rosterConflict)
   and the load's squad cap stay FINAL, as before T-1580: the squad's first write replaces the record, which nothing else
   would ever rewrite (the world server's copy is that same record - held, it would be refused at every load). A roster refusal can have a
   reason that never goes away (a squadmate's record names the hand of the person to copy back): held, the player would keep the old squad for
   ever and nothing they do with it would be saved. The refused record is kept aside. A record that passes
   its check value but does not parse is final too (kept aside, not held: OwnKeepRefused is called with hold 0). A failed check value,
   an empty save file, a strip that failed and a load copy that could not be written hold. why: OwnKeepRefused's reason text. */
inline bool SqRefusalHolds(const std::string& why)
{
    return why != "rosterConflict" && why != "copyFail: past the load's squad cap";
}
inline int ServerWinsHoldDecide(bool wholeLoad, bool serverListsKey, bool takeCleanWithRows)
{
    return (wholeLoad ? takeCleanWithRows : serverListsKey) ? (int)kSwHold : (int)kSwWrite;
}
inline int SqServerWinsHeld(const std::set<std::string>& keys, int holdAll, const std::string& key)
{
    return (holdAll != 0 || (!key.empty() && keys.count(key) != 0)) ? 1 : 0;
}
/* THE CLAIM WAIT AT A LOAD'S PREPARE (OwnOverlayPrepare): a squad-file read of the previous load (the engine's read, on any thread)
   holds a claim on the overlay entries until the read ends, and the prepare must not rewrite the entries under it. It waits for the
   last claim's release (an event the release sets), at most kClaimWaitBoundMs. claiming: the claims in progress; waitedMs: how long it
   has waited. kClaimGiveUp: the load's records are refused FINAL (kRsWhyAllClaimBusy). */
const unsigned int kClaimWaitBoundMs = 10000;
enum { kClaimClear = 0, kClaimWait = 1, kClaimGiveUp = 2 };
inline int ClaimWaitStep(long claiming, unsigned int waitedMs, unsigned int boundMs)
{
    if (claiming <= 0) return kClaimClear;
    return waitedMs >= boundMs ? (int)kClaimGiveUp : (int)kClaimWait;
}
/* a held squad's own engine item moves (SqServerWinsHeld): 1 = refused. A take of one unit off a box by its haul or medic task would put
   the unit into a squad whose record is not written (lost at the next load); a drop out of its own inventory onto the ground would leave
   the item in the squad's record too (doubled). A take off an inventory of a held squad (fromHeld) moves nothing between written records
   and runs. applying: the mod's own apply of a change (never refused); inOwnInv: the dropped item is
   listed in the dropper's own inventory (an item in no inventory goes to the engine's drop - refused, it would be left nowhere). */
inline int HeldTakeRefused(int applying, int takerHeld, int fromHeld) { return (applying == 0 && takerHeld != 0 && fromHeld == 0) ? 1 : 0; }
inline int HeldDropRefused(int applying, int dropperHeld, int inOwnInv) { return (applying == 0 && dropperHeld != 0 && inOwnInv != 0) ? 1 : 0; }
/* TEST lever `ownsave damage <key|squad N>`: the record key it names - a key the store's index lists (pp.money), or "squad N": the Nth
   distinct squad key (counted from 0) in the index's order. "" = none. */
inline std::string DamageLeverKey(const std::string& what, const std::vector<std::string>& indexKeys)
{
    if (what.compare(0, 6, "squad ") == 0)
    {
        const std::string n = what.substr(6);
        if (n.empty() || n.size() > 4 || n.find_first_not_of("0123456789") != std::string::npos) return std::string();
        size_t want = 0;
        for (size_t i = 0; i < n.size(); ++i) want = want * 10 + (size_t)(n[i] - '0');
        std::vector<std::string> seen;
        for (size_t i = 0; i < indexKeys.size(); ++i)
        {
            if (!IsSquadKey(indexKeys[i]) || std::find(seen.begin(), seen.end(), indexKeys[i]) != seen.end()) continue;
            if (seen.size() == want) return indexKeys[i];
            seen.push_back(indexKeys[i]);
        }
        return std::string();
    }
    for (size_t i = 0; i < indexKeys.size(); ++i) if (!what.empty() && indexKeys[i] == what) return what;
    return std::string();
}
/* the byte the lever flips: the one at the middle of the file (offset size / 2), every bit inverted, so the file's check value fails.
   The offset, or -1 for an empty file (nothing changed). */
inline long long DamageLeverFlip(std::vector<char>* bytes)
{
    if (bytes->empty()) return -1;
    const size_t at = bytes->size() / 2;
    (*bytes)[at] = (char)(~(unsigned char)(*bytes)[at]);
    return (long long)at;
}
enum { kHoldSetBase = 0, kHoldSkip = 1, kHoldRelease = 2 };
inline int HeldWriteDecision(bool haveBase, unsigned int sinceHoldMs, unsigned int graceMs, unsigned int baseCrc, long long baseLen,
                             unsigned int crc, long long len, bool noRelease = false)
{
    if (!haveBase) return kHoldSetBase;
    if (noRelease) return kHoldSkip;   /* F2578 fold: RestoreHoldNoRelease - only the next load ends it */
    if (sinceHoldMs < graceMs) return kHoldSkip;
    return (crc == baseCrc && len == baseLen) ? kHoldSkip : kHoldRelease;
}
/* 2. a town's discovered / explored byte after the restore: never lower than it is live */
inline unsigned char MapMergeByte(unsigned char live, unsigned char rec) { return rec > live ? rec : live; }
/* 3. the restore runs only into a newly loaded world: the generation moved since the restore was armed at loadGame */
inline bool RestoreWorldChanged(long genAtArm, long genNow) { return genAtArm != genNow; }
/* 4. the tech stringIDs Research::load would try (finished<i>, i < num finished, non-empty), in order */
inline std::vector<std::string> ResearchFinishedSids(const ResearchRec& r)
{
    std::vector<std::string> out;
    float nf = 0.0f;
    for (size_t i = 0; i < r.f.size(); ++i) if (r.f[i].first == "num finished") nf = r.f[i].second;
    if (!(nf >= 1.0f)) return out;
    const int n = nf > 100000.0f ? 100000 : (int)nf;
    std::map<std::string, std::string> s;
    for (size_t i = 0; i < r.s.size(); ++i) s[r.s[i].first] = r.s[i].second;
    for (int i = 0; i < n; ++i)
    {
        char b[32]; std::sprintf(b, "finished%d", i);
        std::map<std::string, std::string>::const_iterator it = s.find(b);
        if (it != s.end() && !it->second.empty()) out.push_back(it->second);
    }
    return out;
}
/* restore only when at least one of them resolves to a RESEARCH record in this game (else the engine would fall back to
   setResearched("_Default Start") and toast) */
inline int ResearchRestoreVerdict(const ResearchRec& r, const std::set<std::string>& resolvable)
{
    const std::vector<std::string> sids = ResearchFinishedSids(r);
    if (sids.empty()) return kRsNoFinished;
    for (size_t i = 0; i < sids.size(); ++i) if (resolvable.count(sids[i]) != 0) return kRsRestore;
    return kRsNoResolvable;
}

/* decision M7, TEST only: "poke money <n>" (n a 32-bit signed integer) */
inline bool ParsePokeMoney(const std::string& arg, int* out)
{
    const std::string p = "poke money ";
    if (arg.size() <= p.size() || arg.compare(0, p.size(), p) != 0) return false;
    const std::string n = arg.substr(p.size());
    std::string::size_type i = 0;
    bool neg = false;
    if (n[0] == '-') { neg = true; i = 1; }
    if (i >= n.size() || n.size() - i > 10) return false;
    long long v = 0;
    for (; i < n.size(); ++i) { if (n[i] < '0' || n[i] > '9') return false; v = v * 10 + (long long)(n[i] - '0'); }
    if (neg) v = -v;
    if (v > 2147483647LL || v < -2147483647LL - 1LL) return false;
    *out = (int)v; return true;
}

/* ---- mmo6 (e47-mmo-design.md 1.3, 7 item 6): THE HAND-OVER LEDGER pp.ledger --------------------------------------------
   One line per completed cross-player hand-over, appended by each side BEFORE its squad is marked write-now, in the outage
   journal's line shape (queuejournal.h):  q1 <TAB> 16 <TAB> <peer> <TAB> <message id> <TAB> <unix time> <TAB> <payload-hex>
   <peer> is the other player's notebook slot ("p<n>", "p?" when unknown); the payload is "h1|in|<uid>|<qty>|<item sid>" or
   "h1|out|..." (our own character's uid; qty 0 = not known on this side). Family 16 is NOT an outage-queue family, so the queue's
   parser refuses a ledger line and this one refuses a queue line. The file keeps the last kLedgerCap lines. inv7c reads it. */
const int          kLedgerFamily = 16;
const unsigned int kLedgerCap = 512;
inline std::string LedgerFile() { return "pp.ledger"; }
/* mmo6 fold (review-mmo6): the line's direction and the writer's role. rev = the giver cancelled a give this game had built
   (the same message id as its IN line); the role lets inv7c pair the two sides' lines (message ids restart per launch). */
const int kLedgerOut = 0, kLedgerIn = 1, kLedgerRev = 2;
const int kLedgerRoleUnknown = 0, kLedgerRoleRequester = 1, kLedgerRoleOwner = 2;
struct LedgerEntry
{
    std::string  peer;      /* "p<slot>" of the other player, "p?" unknown */
    unsigned int msgId;     /* the hand-over's request id (the one both messages carry) */
    long long    atUnix;
    int          dirIn;     /* kLedgerIn the item came IN to our character, kLedgerOut it went OUT, kLedgerRev a cancelled IN */
    int          role;      /* mmo6 fold: kLedgerRole* - requester or owner of the hand-over (unknown on an h1 line) */
    unsigned int uid;       /* our own character */
    int          qty;       /* 0 = not known on this side */
    std::string  itemSid;   /* "" = not known on this side (the owner of a TAKE) */
    LedgerEntry() : msgId(0), atUnix(0), dirIn(0), role(0), uid(0), qty(0) {}   /* mmo6 fold: role */
};
inline std::string LedgerPeerKey(int slot)
{
    if (slot < 0) return "p?";
    std::string s = "p";
    coopqueue::QueueAppendUnsigned(&s, (unsigned long long)slot);
    return s;
}
/* 0 (and *out untouched) for an empty peer, a peer carrying TAB/CR/LF, a negative time or quantity. The newline IS included. */
inline int LedgerLineFormat(const LedgerEntry& e, std::string* out)
{
    if (out == 0 || e.peer.empty() || e.atUnix < 0 || e.qty < 0) return 0;
    for (std::string::size_type i = 0; i < e.peer.size(); ++i)
        if (e.peer[i] == '\t' || e.peer[i] == '\r' || e.peer[i] == '\n') return 0;
    if (e.dirIn < kLedgerOut || e.dirIn > kLedgerRev || e.role < kLedgerRoleUnknown || e.role > kLedgerRoleOwner) return 0;
    std::string p = "h2|";   /* mmo6 fold: h2 = direction, then role */
    p += (e.dirIn == kLedgerIn) ? "in|" : ((e.dirIn == kLedgerRev) ? "rev|" : "out|");
    p += (e.role == kLedgerRoleRequester) ? "req|" : ((e.role == kLedgerRoleOwner) ? "own|" : "unk|");
    coopqueue::QueueAppendUnsigned(&p, (unsigned long long)e.uid);
    p += '|';
    coopqueue::QueueAppendUnsigned(&p, (unsigned long long)e.qty);
    p += '|';
    p += e.itemSid;
    std::string s = "q1\t";
    coopqueue::QueueAppendUnsigned(&s, (unsigned long long)kLedgerFamily);
    s += '\t';
    s += e.peer;
    s += '\t';
    coopqueue::QueueAppendUnsigned(&s, (unsigned long long)e.msgId);
    s += '\t';
    coopqueue::QueueAppendUnsigned(&s, (unsigned long long)e.atUnix);
    s += '\t';
    for (std::string::size_type b = 0; b < p.size(); ++b)
    {
        const int byte = (int)(unsigned char)p[b];
        s += coopqueue::QueueHexDigit((byte >> 4) & 0x0F);
        s += coopqueue::QueueHexDigit(byte & 0x0F);
    }
    s += '\n';
    *out = s;
    return 1;
}
/* 0 on ANY malformed field (never half-read): the tag, six fields, family 16, a non-empty peer, the numbers, even hex, the
   payload's h1 tag and direction, and its two numbers. A trailing CR/LF is stripped. */
inline int LedgerLineParse(const std::string& line, LedgerEntry* out)
{
    if (out == 0) return 0;
    std::vector<std::string> f;
    std::string::size_type at = 0;
    for (;;)
    {
        const std::string::size_type tb = line.find('\t', at);
        if (tb == std::string::npos) { f.push_back(line.substr(at)); break; }
        f.push_back(line.substr(at, tb - at));
        at = tb + 1;
    }
    if (f.size() != 6 || f[0] != "q1") return 0;
    std::string& hx = f[5];
    while (!hx.empty() && (hx[hx.size() - 1] == '\r' || hx[hx.size() - 1] == '\n')) hx.erase(hx.size() - 1);
    unsigned long long fam = 0ULL, id = 0ULL, when = 0ULL;
    if (coopqueue::QueueParseUnsigned(f[1], &fam) == 0 || fam != (unsigned long long)kLedgerFamily) return 0;
    if (f[2].empty()) return 0;
    if (coopqueue::QueueParseUnsigned(f[3], &id) == 0 || id > 0xFFFFFFFFULL) return 0;
    if (coopqueue::QueueParseUnsigned(f[4], &when) == 0 || when > 0x7FFFFFFFFFFFFFFFULL) return 0;
    if (hx.empty() || (hx.size() % 2) != 0) return 0;
    std::string p;
    for (std::string::size_type i = 0; i + 1 < hx.size(); i += 2)
    {
        const int hi = coopqueue::QueueHexValue(hx[i]), lo = coopqueue::QueueHexValue(hx[i + 1]);
        if (hi < 0 || lo < 0) return 0;
        p += (char)((hi << 4) | lo);
    }
    int dirIn = kLedgerOut, role = kLedgerRoleUnknown;
    std::string::size_type k = 0;
    if (p.compare(0, 6, "h1|in|") == 0) { dirIn = kLedgerIn; k = 6; }          /* mmo6 (T440) lines: no role */
    else if (p.compare(0, 7, "h1|out|") == 0) { dirIn = kLedgerOut; k = 7; }
    else if (p.compare(0, 3, "h2|") == 0)                                          /* mmo6 fold */
    {
        const std::string::size_type d = p.find('|', 3);
        if (d == std::string::npos) return 0;
        const std::string dir = p.substr(3, d - 3);
        if (dir == "in") dirIn = kLedgerIn; else if (dir == "out") dirIn = kLedgerOut; else if (dir == "rev") dirIn = kLedgerRev; else return 0;
        const std::string::size_type rr = p.find('|', d + 1);
        if (rr == std::string::npos) return 0;
        const std::string ro = p.substr(d + 1, rr - d - 1);
        if (ro == "req") role = kLedgerRoleRequester; else if (ro == "own") role = kLedgerRoleOwner; else if (ro == "unk") role = kLedgerRoleUnknown; else return 0;
        k = rr + 1;
    }
    else return 0;
    const std::string::size_type b1 = p.find('|', k);
    if (b1 == std::string::npos) return 0;
    const std::string::size_type b2 = p.find('|', b1 + 1);
    if (b2 == std::string::npos) return 0;
    unsigned long long uid = 0ULL, qty = 0ULL;
    if (coopqueue::QueueParseUnsigned(p.substr(k, b1 - k), &uid) == 0 || uid > 0xFFFFFFFFULL) return 0;
    if (coopqueue::QueueParseUnsigned(p.substr(b1 + 1, b2 - b1 - 1), &qty) == 0 || qty > 0x7FFFFFFFULL) return 0;
    LedgerEntry e;
    e.peer = f[2]; e.msgId = (unsigned int)id; e.atUnix = (long long)when; e.dirIn = dirIn;
    e.uid = (unsigned int)uid; e.qty = (int)qty; e.itemSid = p.substr(b2 + 1); e.role = role;   /* mmo6 fold: role */
    *out = e;
    return 1;
}
/* THE CAP: only the last `cap` lines are kept (oldest dropped first). Returns how many were dropped. */
inline int LedgerKeepLast(std::vector<std::string>* lines, unsigned int cap)
{
    if (lines == 0 || lines->size() <= (size_t)cap) return 0;
    const size_t drop = lines->size() - (size_t)cap;
    lines->erase(lines->begin(), lines->begin() + (std::vector<std::string>::difference_type)drop);
    return (int)drop;
}
/* The file's text -> its lines that parse (without their newline); an empty line is skipped, a malformed one counted. */
inline int LedgerSplit(const std::string& text, std::vector<std::string>* good)
{
    int bad = 0;
    std::string cur;
    for (std::string::size_type i = 0; i <= text.size(); ++i)
    {
        if (i < text.size() && text[i] != '\n') { cur += text[i]; continue; }
        while (!cur.empty() && cur[cur.size() - 1] == '\r') cur.erase(cur.size() - 1);
        if (!cur.empty())
        {
            LedgerEntry e;
            if (LedgerLineParse(cur, &e) != 0) { if (good != 0) good->push_back(cur); } else ++bad;
        }
        cur.clear();
    }
    return bad;
}

/* mmo6 fold (review-mmo6 MED 4). THE APPEND'S VIEW OF THE FILE: every non-empty line is KEPT AS IT IS - a line this build
   cannot parse may be a later format, and dropping it at the next rewrite would lose it; *bad counts them. */
inline void LedgerSplitKeep(const std::string& text, std::vector<std::string>* all, int* bad)
{
    if (bad != 0) *bad = 0;
    std::string cur;
    for (std::string::size_type i = 0; i <= text.size(); ++i)
    {
        if (i < text.size() && text[i] != '\n') { cur += text[i]; continue; }
        while (!cur.empty() && cur[cur.size() - 1] == '\r') cur.erase(cur.size() - 1);
        if (!cur.empty())
        {
            LedgerEntry e;
            if (LedgerLineParse(cur, &e) == 0 && bad != 0) ++*bad;
            if (all != 0) all->push_back(cur);
        }
        cur.clear();
    }
}
/* ---- mmo8a (mmo8-buildings-read.md 5): pp.build - THE BUILDINGS THIS PLAYER OWNS ----------------------------------------
   One record for all of this profile's own pieces: every build-registry row with own=1, via!=3 (not a copy) and not
   removed. Per row: the piece's P7n key, its PLACE bytes and its STATE bytes exactly as buildwire.h EncodeBuild writes them
   (owner slot 0xFF = "the sender's own", the placement's nonce). help1 (protocol 90): the STATE bytes carry their optional helper tail
   (the last HELP_WORK seq applied per helper slot, the refused materials), so the confirmation survives in this record unchanged in form. "om8b" + int32 count + per row three strings (key, PLACE,
   STATE), sorted by key. The key is carried beside the PLACE so this header merges rows without the wire decoder.
   THE RECORD IS MERGED, NOT REWRITTEN FROM THE REGISTRY: the registry only knows the pieces of the zones this process has
   seen, so a row stays until its key is retired (its piece was taken down here). Pure: no disk, no clock, no engine. */
inline std::string BuildRecKey() { return "pp.build"; }
const unsigned int kBuildRecMaxKey = 63;        /* build.cpp kKeyCap less its NUL (buildwire.h kBuildMaxKey) */
const unsigned int kBuildRecMaxBytes = 4096;    /* one PLACE / STATE is a few hundred bytes */
struct BuildRow { std::string key, place, state; };
inline bool BuildRowLess(const BuildRow& a, const BuildRow& b) { return a.key < b.key; }
inline void EncodeBuildRec(const std::vector<BuildRow>& rows, std::vector<char>* out)
{
    std::vector<BuildRow> s(rows);
    std::sort(s.begin(), s.end(), BuildRowLess);
    out->clear(); RecPutStr(out, "om8b");
    RecPutI32(out, (int)s.size());
    for (size_t i = 0; i < s.size(); ++i) { RecPutStr(out, s[i].key); RecPutStr(out, s[i].place); RecPutStr(out, s[i].state); }
}
/* false (and *rows empty) on ANY bad field - never half-read: the tag, the count, an empty or over-long key / PLACE / STATE,
   a key twice, trailing bytes */
inline bool DecodeBuildRec(const std::vector<char>& b, std::vector<BuildRow>* rows)
{
    rows->clear();
    GdcCur c; RecCur(&c, b);
    if (!RecTag(&c, "om8b")) return false;
    const int n = GdcCount(&c, 12);
    if (c.bad) return false;
    std::set<std::string> seen;
    for (int i = 0; i < n; ++i)
    {
        BuildRow r;
        GdcStr(&c, &r.key); GdcStr(&c, &r.place); GdcStr(&c, &r.state);
        if (c.bad || r.key.empty() || r.key.size() > kBuildRecMaxKey || r.place.empty() || r.state.empty()
            || r.place.size() > kBuildRecMaxBytes || r.state.size() > kBuildRecMaxBytes || !seen.insert(r.key).second) { rows->clear(); return false; }
        rows->push_back(r);
    }
    if (!RecEnd(&c)) { rows->clear(); return false; }
    return true;
}
/* THE MERGE: out = the file's rows less every key in `retired`, with each live row replacing (or adding) its key. A key both
   live and retired is live (a new piece placed where a removed one stood). *retiredN = file rows dropped. Sorted by key. */
inline void MergeBuildRows(const std::vector<BuildRow>& file, const std::vector<BuildRow>& live, const std::set<std::string>& retired,
                           std::vector<BuildRow>* out, int* retiredN)
{
    std::set<std::string> liveKeys;
    for (size_t i = 0; i < live.size(); ++i) liveKeys.insert(live[i].key);
    std::map<std::string, BuildRow> m;
    int dropped = 0;
    for (size_t i = 0; i < file.size(); ++i)
    {
        if (retired.find(file[i].key) != retired.end() && liveKeys.find(file[i].key) == liveKeys.end()) { ++dropped; continue; }
        m[file[i].key] = file[i];
    }
    for (size_t i = 0; i < live.size(); ++i) m[live[i].key] = live[i];
    out->clear();
    for (std::map<std::string, BuildRow>::const_iterator it = m.begin(); it != m.end(); ++it) out->push_back(it->second);
    if (retiredN != 0) *retiredN = dropped;
}

/* ---- help1 fold (review MED 5/6): pp.help - THE HELPER'S OWN COUNTS --------------------------------------------------------
   One record for this player's help on OTHER players' pieces in this world: per owner key the owner's slot, the next HELP_WORK seq
   and, per material, the whole items already handed back (the owner's refused amounts). Kept here, not only in the loose owed file,
   so a lost or unreadable owed file never hands items back twice nor re-uses a seq. "omh1" + int32 count + per row: key, int32
   slot, int32 nextSeq, 16 x int32 given; sorted by key. Pure: no disk, no clock, no engine.
   help1 fold 2 (re-check LOW 5 / HIGH 1): written "omh2" - each row also int32 goneSeq (the entries at or below it were settled by a
   HELP_GONE and their materials handed back: an owed file read later never hands them back again) and int32 nonce (the owner's
   placement the row helped; 0 = unknown). An "omh1" record still reads (goneSeq 0, nonce 0).
   help1 fold 3 (finding 2): a key may carry one row per placement nonce (the rows of a replaced placement settle apart) - (key, nonce)
   is what must not repeat. */
inline std::string HelpRecKey() { return "pp.help"; }
/* THE RECORDS CARRIED INTO A RESET WORLD (store.cpp ResetCarryRekey copies the player's store): every record but the player's buildings
   (pp.build) and help rows (pp.help) - in the reset world a player's buildings come only from the world server's area records.
   outpostsToo: a reset did not keep the buildings (worldreset::ResetBoxNotKept) - its world numbers the outposts from 1 again, so the
   numbers of the other players' outposts this player has found (pp.outposts, which holds nothing else) are left behind too. */
inline std::string OutpostsRecKey();   /* below */
inline bool CarryKeyDropped(const std::string& key, bool outpostsToo = false) { return key == BuildRecKey() || key == HelpRecKey() || (outpostsToo && key == OutpostsRecKey()); }
/* A file of the store, by name (any case): <key>.rec, <key>.rec.prev or <key>.rec.<pid>.tmp of a record left behind. */
inline bool CarryFileDropped(const std::string& name, bool outpostsToo = false)
{
    std::string l(name);
    for (std::string::size_type i = 0; i < l.size(); ++i) if (l[i] >= 'A' && l[i] <= 'Z') l[i] = (char)(l[i] - 'A' + 'a');
    const std::string keys[3] = { BuildRecKey(), HelpRecKey(), OutpostsRecKey() };
    for (int k = 0; k < (outpostsToo ? 3 : 2); ++k)
    {
        const std::string r = RecFile(keys[k]);
        if (l == r || (l.size() > r.size() && l.compare(0, r.size(), r) == 0 && l[r.size()] == '.')) return true;
    }
    return false;
}
/* own.index without the lines of the records left behind, so the copy's index names only records it holds: the identity line and every
   other line byte for byte (a line that does not parse is kept). *dropped (may be 0) = the keys left out, each once, in order seen. */
inline std::string CarryIndexText(const std::string& text, std::vector<std::string>* dropped, bool outpostsToo = false)
{
    std::string out;
    std::string::size_type from = 0;
    while (from < text.size())
    {
        const std::string::size_type nl = text.find('\n', from);
        const std::string seg = text.substr(from, nl == std::string::npos ? std::string::npos : nl - from + 1);
        from = (nl == std::string::npos) ? text.size() : nl + 1;
        IndexLine l;
        std::string carriedId;
        if (ParseIndexWorldId(seg, &carriedId)) continue;   /* T-1505: the old world's id stays with it - the copy's first index write records its own */
        if (!IsIndexHeader(seg) && ParseIndexLine(seg, &l) && CarryKeyDropped(l.key, outpostsToo))
        {
            if (dropped != 0 && std::find(dropped->begin(), dropped->end(), l.key) == dropped->end()) dropped->push_back(l.key);
            continue;
        }
        out += seg;
    }
    return out;
}
const unsigned int kHelpRecMats = 16;   /* buildwire.h kBuildMaxMats */
const int kHelpRecSlotMax = 1023;        /* the notebook's slots 0..1023 (buildwire.h kBuildOwnerSlotMax) */
struct HelpRecRow
{
    std::string key;
    int slot;
    unsigned int nextSeq;
    int given[kHelpRecMats];
    unsigned int goneSeq;   /* help1 fold 2 (omh2) */
    unsigned int nonce;     /* help1 fold 2 (omh2) */
    HelpRecRow() : slot(-1), nextSeq(1), goneSeq(0), nonce(0) { for (unsigned int i = 0; i < kHelpRecMats; ++i) given[i] = 0; }
};
inline bool HelpRecRowLess(const HelpRecRow& a, const HelpRecRow& b) { return a.key < b.key; }
inline void EncodeHelpRec(const std::vector<HelpRecRow>& rows, std::vector<char>* out)
{
    std::vector<HelpRecRow> s(rows);
    std::sort(s.begin(), s.end(), HelpRecRowLess);
    out->clear(); RecPutStr(out, "omh2");
    RecPutI32(out, (int)s.size());
    for (size_t i = 0; i < s.size(); ++i)
    {
        RecPutStr(out, s[i].key); RecPutI32(out, s[i].slot); RecPutI32(out, (int)s[i].nextSeq);
        for (unsigned int k = 0; k < kHelpRecMats; ++k) RecPutI32(out, s[i].given[k]);
        RecPutI32(out, (int)s[i].goneSeq); RecPutI32(out, (int)s[i].nonce);   /* help1 fold 2 */
    }
}
/* false (and *rows empty) on ANY bad field: the tag, the count, an empty or over-long key, a key twice, a slot outside -1..1023,
   seq 0, a negative count, trailing bytes */
inline bool DecodeHelpRec(const std::vector<char>& b, std::vector<HelpRecRow>* rows)
{
    rows->clear();
    GdcCur c; RecCur(&c, b);
    GdcCur c2; RecCur(&c2, b);
    const bool v2 = RecTag(&c2, "omh2");   /* help1 fold 2: omh2 carries goneSeq + nonce; omh1 still reads */
    if (v2) c = c2;
    else if (!RecTag(&c, "omh1")) return false;
    const int n = GdcCount(&c, (size_t)(4 + 4 + 4 + 4 * kHelpRecMats + (v2 ? 8 : 0)));
    if (c.bad) return false;
    std::set<std::pair<std::string, unsigned int> > seen;   /* help1 fold 3: one row per (key, nonce) */
    for (int i = 0; i < n; ++i)
    {
        HelpRecRow r;
        GdcStr(&c, &r.key);
        r.slot = GdcI32(&c);
        r.nextSeq = (unsigned int)GdcI32(&c);
        bool neg = false;
        for (unsigned int k = 0; k < kHelpRecMats; ++k) { r.given[k] = GdcI32(&c); if (r.given[k] < 0) neg = true; }
        if (v2) { r.goneSeq = (unsigned int)GdcI32(&c); r.nonce = (unsigned int)GdcI32(&c); }
        if (c.bad || r.key.empty() || r.key.size() > kBuildRecMaxKey || r.slot < -1 || r.slot > kHelpRecSlotMax || r.nextSeq == 0 || neg
            || !seen.insert(std::make_pair(r.key, r.nonce)).second) { rows->clear(); return false; }
        rows->push_back(r);
    }
    if (!RecEnd(&c)) { rows->clear(); return false; }
    return true;
}
/* a row from elsewhere (the record, the owed file, memory) joins a row: the higher nextSeq and given counts win - never lower. A row of
   ANOTHER owner slot at the same key (both slots known and different) is not joined: 0. 1 = joined. */
inline int HelpRecJoin(HelpRecRow* into, const HelpRecRow& from)
{
    if (into->slot >= 0 && from.slot >= 0 && into->slot != from.slot) return 0;
    if (into->nonce != 0 && from.nonce != 0 && into->nonce != from.nonce) return 0;   /* help1 fold 2: another placement at the key */
    if (into->slot < 0) into->slot = from.slot;
    if (into->nonce == 0) into->nonce = from.nonce;
    if (from.goneSeq > into->goneSeq) into->goneSeq = from.goneSeq;
    if (from.nextSeq > into->nextSeq) into->nextSeq = from.nextSeq;
    for (unsigned int k = 0; k < kHelpRecMats; ++k) if (from.given[k] > into->given[k]) into->given[k] = from.given[k];
    return 1;
}

/* ---- T-1580 piece 1 (F2468 (d)): pp.outposts - THE OUTPOSTS THIS PLAYER HAS FOUND ---------------------------------------------
   One record per player and world: the world server's numbers (townkeep.h outpost id) of the other players' outposts this player
   has discovered - the set build.cpp keeps (g_tlDiscovered, baseshow::NoteDiscovered) and the save keeps beside itself
   (multiplayer.outposts, which stays: the save is the backup). Written when the set gains an id; read at a load and joined to the
   set as a union - no id is ever removed by either road. A world with no record yet (a game of 0.4.6) has it written from the set
   as loaded. "omo1" + int32 count + the ids as int32, ascending, no repeats, 1..kOutpostsRecIdMax, at most kOutpostsRecCap. Pure. */
inline std::string OutpostsRecKey() { return "pp.outposts"; }
const size_t kOutpostsRecCap = 4096;                 /* baseshow::kDiscoveredCap (the offline suite checks they agree) */
const unsigned int kOutpostsRecIdMax = 0x7FFFFFFFu;  /* townkeep::kOutpostIdMax */
inline void EncodeOutpostsRec(const std::set<unsigned int>& ids, std::vector<char>* out)
{
    std::vector<unsigned int> v;
    for (std::set<unsigned int>::const_iterator it = ids.begin(); it != ids.end() && v.size() < kOutpostsRecCap; ++it)
        if (*it != 0 && *it <= kOutpostsRecIdMax) v.push_back(*it);
    out->clear(); RecPutStr(out, "omo1");
    RecPutI32(out, (int)v.size());
    for (size_t i = 0; i < v.size(); ++i) RecPutI32(out, (int)v[i]);
}
/* false (and *out cleared) on any bad byte: the tag, a count over the cap, an id out of range, ids not strictly ascending, trailing bytes */
inline bool DecodeOutpostsRec(const std::vector<char>& b, std::set<unsigned int>* out)
{
    out->clear();
    GdcCur c; RecCur(&c, b);
    if (!RecTag(&c, "omo1")) return false;
    const int n = GdcCount(&c, 4);
    if (c.bad || (size_t)n > kOutpostsRecCap) return false;
    std::set<unsigned int> s;
    unsigned int prev = 0;
    for (int i = 0; i < n; ++i)
    {
        const unsigned int id = (unsigned int)GdcI32(&c);
        if (c.bad || id == 0 || id > kOutpostsRecIdMax || id <= prev) return false;
        prev = id;
        s.insert(id);
    }
    if (!RecEnd(&c)) return false;
    out->swap(s);
    return true;
}
/* THE UNION. *out = the record's ids, then the live set's valid ids, up to kOutpostsRecCap (an id is never taken out). 1 = a write is
   due: no record is held yet (haveRecord 0 - the 0.4.6 move: written from the set as loaded, empty too), or the live set holds an id
   the record lacks */
inline int OutpostsWriteDue(int haveRecord, const std::set<unsigned int>& rec, const std::set<unsigned int>& live, std::set<unsigned int>* out)
{
    std::set<unsigned int> u;
    for (std::set<unsigned int>::const_iterator it = rec.begin(); it != rec.end() && u.size() < kOutpostsRecCap; ++it)
        if (*it != 0 && *it <= kOutpostsRecIdMax) u.insert(*it);
    const size_t had = u.size();
    for (std::set<unsigned int>::const_iterator it = live.begin(); it != live.end() && u.size() < kOutpostsRecCap; ++it)
        if (*it != 0 && *it <= kOutpostsRecIdMax) u.insert(*it);
    const int due = (haveRecord == 0 || u.size() != had) ? 1 : 0;
    out->swap(u);
    return due;
}
/* T-1580 fold A: A RECORD'S BASE IS CURRENT when it was read for this store + world + profile (baseId, as idNow makes it) AND for this
   world generation. A flush is due only for a marked record whose base is current at the generation the flush judges - so a flush
   that runs after StoreWorldLoadBegan has raised the generation judges the NEW world and is refused: the teardown flush of pp.help /
   pp.outposts therefore runs above StoreWorldLoadBegan (store.cpp OwnTeardownFlushOutgoing), while genNow is still the outgoing
   world's. storeOk: the records store is on, not faulted off, and named. */
inline bool OwnBaseCurrent(const std::string& baseId, const std::string& idNow, long baseGen, long genNow)
{
    return !baseId.empty() && baseId == idNow && baseGen == genNow;
}
inline bool OwnFlushDue(int dirty, bool storeOk, const std::string& baseId, const std::string& idNow, long baseGen, long genNow)
{
    return dirty != 0 && storeOk && OwnBaseCurrent(baseId, idNow, baseGen, genNow);
}
/* the record's ids joined to the live set (cap: the live set's own cap): returns how many were not there before */
inline size_t OutpostsJoin(std::set<unsigned int>* live, const std::set<unsigned int>& rec, size_t cap)
{
    size_t added = 0;
    for (std::set<unsigned int>::const_iterator it = rec.begin(); it != rec.end() && live->size() < cap; ++it)
        if (*it != 0 && *it <= kOutpostsRecIdMax && live->insert(*it).second) ++added;
    return added;
}

/* mmo8a2 (review-mmo8a H1, M1, M2): the pure halves of build.cpp's world-scoped rows, the restore's settle and the retired keys
   owed to the record - swept by the offline suite. */
const int kBuildRowSkip = 0, kBuildRowLive = 1, kBuildRowRetire = 2;
/* H1: a registry row goes into pp.build only when it was registered (or last touched live) in the CURRENT world generation;
   an own row kept across a world unload names the world before's piece and is neither live nor retired in this one */
inline int BuildRowEmit(int own, int via, int removed, int dismantled, long rowGen, long curGen)
{
    if (own == 0 || via == 3 || rowGen != curGen) return kBuildRowSkip;
    if (removed != 0 || dismantled != 0) return kBuildRowRetire;
    return kBuildRowLive;
}
/* M2: own keys retired here and owed to the record (key -> the world generation of the removal). The registry's 60 s sweep
   does not clear it; a key leaves when the writer has taken a record that drops it (BuildRetireTaken), or with its world. */
inline void BuildRetireNote(std::map<std::string, long>* owed, const std::string& key, long gen) { (*owed)[key] = gen; }
inline void BuildRetireEmit(const std::map<std::string, long>& owed, long curGen, std::vector<std::string>* out)
{
    for (std::map<std::string, long>::const_iterator it = owed.begin(); it != owed.end(); ++it)
        if (it->second == curGen) out->push_back(it->first);
}
inline void BuildRetireTaken(std::map<std::string, long>* owed, const std::vector<std::string>& taken, long curGen)
{
    for (size_t i = 0; i < taken.size(); ++i)
    {
        std::map<std::string, long>::iterator it = owed->find(taken[i]);
        if (it != owed->end() && it->second == curGen) owed->erase(it);
    }
}

/* mmo6 fold (review-mmo6 MED 4): ONLY a ledger that does not exist is empty; one that exists and cannot be read REFUSES the
   append, because rewriting it from nothing would truncate every line it holds. */
const int kLedgerLoadEmpty = 0, kLedgerLoadUse = 1, kLedgerLoadRefuse = 2;
inline int LedgerLoadVerdict(bool notFound, bool readOk)
{
    if (notFound) return kLedgerLoadEmpty;
    return readOk ? kLedgerLoadUse : kLedgerLoadRefuse;
}

/* T-251 (H-OVL-COLD) - THE OWN OVERLAY'S CLAIM WINDOW CLOSES ON AN EVENT, WITH ONE CAP. At once when every published entry
   has been claimed AND its load has returned (done), else at a hard cap from the first gameplay frame, so a game left
   paused, or a squad that never comes through loadFromDisk, still closes it and is still logged BROKEN. The cap only runs
   while a first frame has been seen. entries <= done also covers entries == 0 (nothing to wait for). The old rule - a fixed
   10 s from the first frame - closed before a COLD load's squads came in (T596 life 3: close +10.0 s, squads +14.1 s). */
/* T-251 review fold M1: worldChanged = the store's world-reset count moved since the window's first gameplay frame (a new
   game or a quit to the title - only a LOAD's prepare reopens the window): the window closes SILENTLY (world-changed), ahead
   of every other rule - no BROKEN and no late check, because that load's squads say nothing about the new world. */
/* THE TIME A LOAD'S PEOPLE ARE WAITED FOR, from the world's first frame: only the time in which no areas are loading counts, as a squad's
   people come with their area and a slow computer or a busy disk takes minutes for its areas. kLoadWaitMostMs is the most in all, loading
   or not. Tick once a frame; its answer is held against the waiter's own limit. */
const unsigned long kLoadWaitMostMs = 600000;
struct LoadWaitClock
{
    unsigned long first, last, idle; int on;
    LoadWaitClock() : first(0), last(0), idle(0), on(0) {}
    void Reset() { first = last = idle = 0; on = 0; }
    unsigned long Tick(unsigned long now, bool areasLoading, unsigned long limitMs)
    {
        now &= 0xFFFFFFFFul;
        if (on == 0) { on = 1; first = last = now; idle = 0; return 0; }
        const unsigned long step = (now - last) & 0xFFFFFFFFul, all = (now - first) & 0xFFFFFFFFul;
        last = now;
        if (!areasLoading) idle += step;
        return all >= kLoadWaitMostMs && idle < limitMs ? limitMs : idle;
    }
};
const int kOvWinOpen = 0, kOvWinAllClaimed = 1, kOvWinCap = 2, kOvWinWorldChanged = 3;
inline int OverlayWindowDecide(long entries, long done, bool firstFrameSeen, unsigned long sinceFirstFrameMs, unsigned long capMs,
                               bool worldChanged = false)
{
    if (worldChanged) return kOvWinWorldChanged;
    if (entries <= done) return kOvWinAllClaimed;
    if (firstFrameSeen && sinceFirstFrameMs >= capMs) return kOvWinCap;
    return kOvWinOpen;
}
inline const char* OverlayWindowReason(int r)
{
    return r == kOvWinWorldChanged ? "world-changed" : r == kOvWinAllClaimed ? "allClaimed" : r == kOvWinCap ? "cap" : "open";
}
/* T-251 review fold M2: an entry's state (OwnOvEntry::claimed, set once from Free by compare-exchange). A squad load that
   matches an entry's key but is TURNED DOWN (the engine would not read it: notLoading; the container's file name is not the
   squad's: nameMismatch) SETTLES the entry: never claimable again (a later reload cannot take the old record late) and done
   for the all-claimed close, its reason counted in the close lines (a settled squad was not laid over: BROKEN). */
const int kOvEntryFree = 0, kOvEntryClaimed = 1, kOvEntrySettledNotLoading = 2, kOvEntrySettledNameMismatch = 3;
inline bool OverlayEntryClaimable(long state) { return state == kOvEntryFree; }
inline bool OverlayEntryDone(long state, bool logged)
{
    return state == kOvEntrySettledNotLoading || state == kOvEntrySettledNameMismatch || (state == kOvEntryClaimed && logged);
}
/* The engine's load pause, for the window's log line: the pause flag RISES just after the first gameplay frame (T596 life 3:
   first frame 43.272, stopped 0->1 at 43.326), so a 0 read before any 1 is NOT the end of the load. The end is the first 0
   after a 1; -1 (not sampled this frame) changes nothing. True on that one edge only. */
inline bool OverlayLoadPauseEnded(int stopped, int* stopSeen, int* ended)
{
    if (stopped == 1) { *stopSeen = 1; return false; }
    if (stopped == 0 && *stopSeen != 0 && *ended == 0) { *ended = 1; return true; }
    return false;
}

}   /* namespace coopown */

#endif

/* src/common/townprices.h - ONE TOWN'S PRICE TABLE AS ONE WORLD-SERVER RECORD (townprice.<sx>.<sy>.<sid>) AND THE HOLDER'S
   PRICE-LEG TEST. Pure: no engine, no Windows, no globals. C++03 (VS2010 v100).
   Each town's per-item local trade multiplier table (Town+0x4B0, item -> multiplier, read by Town::getLocalTradePriceMult 0x92C6C0)
   is rolled at random by each game's engine when its world is new, and the engine saves it in each player's own main save
   (quick.save), never in an area record. The world's copy is the townprice record. It has the town population record's id form
   and area square (townpop.h MakeTownPopId): sx / sy the town's own area square (0..63, from the town's position), sid the town's
   string id. The square is in the name only so the world server sends the record with its area's records; one record names one
   town. The record's bytes, little-endian (the TPR1 table):
     u32 tag 'TPR1' | u32 0 (unused: always written 0, any other value is refused) | u8 len + the town's stringID | u16 n
     | n x { u8 len + the item's stringID | u32 the f32's bits }. Nothing follows.
   THE WORLD SERVER'S RULE (TownPriceCheckWrite, TownPriceJudgeWrite): FIRST WRITER WINS - no holder test, no generation. A
   well-formed write when none is stored is taken; the very same bytes again are a repeat (nothing is written; the writer is sent
   the stored record); any other write is refused with boxrec.h's BOX_REFUSE (kTprRefuseReason) and answered with the stored
   record. The record is never removed.
   THE GAME'S RULE: once a town's area records are in and this game holds no record for the town, it writes its own engine table
   for the town once (WriteDecide); a refusal's stored copy, like every record that arrives, is taken as the record (the server
   always wins; the save is a backup only); a refusal sent with no stored copy lets it write again at the town's next event
   (TownPriceRefuseRetries). Every game, the writer included, answers 0x92C6C0 from the held record of that Town object's id (noted
   at its engine event) and the item, else with the engine's own number (Choose). */
#ifndef TOWNPRICES_H
#define TOWNPRICES_H
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include "townpop.h"   /* the town's id form and area square (TpSidOk, TpSquareOk) and boxrec.h's refusal reasons */

namespace townprice {

const unsigned int kProtocol = 232;   /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. */
const unsigned int kTag = 0x31525054u;   /* 'TPR1' little-endian */
const int kMaxRows = 4096;               /* items in one town's table */
const int kMaxSid = 255;                 /* a stringID's bytes (u8 length) */
const size_t kMaxBytes = 4u + 4u + 1u + (size_t)kMaxSid + 2u + (size_t)kMaxRows * (1u + (size_t)kMaxSid + 4u);   /* the largest table */

struct Table
{
    std::string town;                                     /* the town's stringID */
    std::vector<std::pair<std::string, float> > rows;     /* item stringID -> the multiplier */
};

inline void PutU32(std::vector<char>* b, unsigned int v) { for (int i = 0; i < 4; ++i) b->push_back((char)(unsigned char)((v >> (8 * i)) & 0xFFu)); }
inline int GetU32(const char* p, size_t size, size_t* at, unsigned int* v)
{
    if (p == 0 || *at + 4 > size) return 0;
    unsigned int r = 0;
    for (int i = 0; i < 4; ++i) r |= ((unsigned int)(unsigned char)p[*at + i]) << (8 * i);
    *v = r; *at += 4;
    return 1;
}
inline int PutSid(std::vector<char>* b, const std::string& s)
{
    if (s.empty() || s.size() > (size_t)kMaxSid) return 0;
    b->push_back((char)(unsigned char)s.size());
    b->insert(b->end(), s.begin(), s.end());
    return 1;
}
inline int GetSid(const char* p, size_t size, size_t* at, std::string* s)
{
    if (p == 0 || *at + 1 > size) return 0;
    const size_t n = (unsigned char)p[*at];
    if (n == 0 || *at + 1 + n > size) return 0;
    s->assign(p + *at + 1, n);
    *at += 1 + n;
    return 1;
}
inline unsigned int FloatBits(float f) { unsigned int u = 0; std::memcpy(&u, &f, 4); return u; }
inline float BitsFloat(unsigned int u) { float f = 0.0f; std::memcpy(&f, &u, 4); return f; }
/* a multiplier an engine could hold: a number, above 0 and below 100 */
inline int ValueOk(float v) { return (v == v && v > 0.0f && v < 100.0f) ? 1 : 0; }

/* 1 = appended; 0 = refused (no town, no rows, too many rows, a bad stringID or value) and nothing appended */
inline int Encode(std::vector<char>* b, const Table& t)
{
    if (t.rows.empty() || t.rows.size() > (size_t)kMaxRows) return 0;
    std::vector<char> w;
    PutU32(&w, kTag); PutU32(&w, 0u);
    if (!PutSid(&w, t.town)) return 0;
    w.push_back((char)(unsigned char)(t.rows.size() & 0xFFu)); w.push_back((char)(unsigned char)((t.rows.size() >> 8) & 0xFFu));
    for (size_t i = 0; i < t.rows.size(); ++i)
    {
        if (!PutSid(&w, t.rows[i].first) || !ValueOk(t.rows[i].second)) return 0;
        PutU32(&w, FloatBits(t.rows[i].second));
    }
    b->insert(b->end(), w.begin(), w.end());
    return 1;
}
/* 1 = the whole payload is exactly one table; 0 = cut, trailing bytes, another tag, an unused field that is not 0, a bad count /
   stringID / value (refused whole) */
inline int Decode(const char* p, size_t size, Table* t)
{
    size_t a = 0; unsigned int tag = 0, unused = 0;
    if (!GetU32(p, size, &a, &tag) || tag != kTag || !GetU32(p, size, &a, &unused) || unused != 0u) return 0;
    Table out;
    if (!GetSid(p, size, &a, &out.town) || a + 2 > size) return 0;
    const size_t n = (size_t)(unsigned char)p[a] | ((size_t)(unsigned char)p[a + 1] << 8);
    a += 2;
    if (n == 0 || n > (size_t)kMaxRows) return 0;
    for (size_t i = 0; i < n; ++i)
    {
        std::string sid; unsigned int bits = 0;
        if (!GetSid(p, size, &a, &sid) || !GetU32(p, size, &a, &bits)) return 0;
        const float v = BitsFloat(bits);
        if (!ValueOk(v)) return 0;
        out.rows.push_back(std::make_pair(sid, v));
    }
    if (a != size) return 0;
    *t = out;
    return 1;
}

/* ---- the id ---- */
/* "" when the square or the sid is not valid (the town population record's rules) */
inline std::string MakeTownPriceId(int sx, int sy, const std::string& sid)
{
    if (!townpop::TpSquareOk(sx) || !townpop::TpSquareOk(sy) || !townpop::TpSidOk(sid)) return std::string();
    char b[32];
    std::sprintf(b, "townprice.%d.%d.", sx, sy);
    return std::string(b) + sid;
}
/* any spelling of the prefix counts (file names ignore case); only the spelling MakeTownPriceId makes parses */
inline bool IsTownPriceId(const std::string& id)
{
    static const char kPrefix[] = "townprice.";
    if (id.size() < 10) return false;
    for (size_t i = 0; i < 10; ++i) { char c = id[i]; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); if (c != kPrefix[i]) return false; }
    return true;
}
/* 1 = exactly a spelling MakeTownPriceId makes (its square and sid into the pointers that are not 0); 0 = not a town price id */
inline int TownPriceIdParse(const std::string& id, int* sx, int* sy, std::string* sid)
{
    if (id.size() < 10 || id.compare(0, 10, "townprice.") != 0) return 0;
    size_t at = 10;
    int v[2] = { 0, 0 };
    for (int k = 0; k < 2; ++k)
    {
        const size_t s = at;
        int n = 0;
        while (at < id.size() && id[at] >= '0' && id[at] <= '9' && at - s < 2) { n = n * 10 + (id[at] - '0'); ++at; }
        if (at == s || at >= id.size() || id[at] != '.') return 0;
        v[k] = n;
        ++at;
    }
    const std::string rest = id.substr(at);
    if (MakeTownPriceId(v[0], v[1], rest) != id) return 0;   /* no leading zero, square in range, sid valid */
    if (sx) *sx = v[0];
    if (sy) *sy = v[1];
    if (sid) *sid = rest;
    return 1;
}

/* ---- the world server ---- */
/* One write of town price record `id`: coopbrec::kBrAccept = well formed (the id parses, the bytes are exactly one table no larger
   than kMaxBytes, and the table names the id's town); else kBrRefuseBadId, kBrRefuseUnreadable or kBrRefuseWrongBox. *out (when not
   0) gets the table when it read. */
inline int TownPriceCheckWrite(const std::string& id, const char* p, size_t size, Table* out)
{
    std::string sid;
    if (TownPriceIdParse(id, 0, 0, &sid) == 0) return coopbrec::kBrRefuseBadId;
    Table t;
    if (p == 0 || size == 0 || size > kMaxBytes || Decode(p, size, &t) == 0) return coopbrec::kBrRefuseUnreadable;
    if (out != 0) *out = t;
    return (t.town == sid) ? coopbrec::kBrAccept : coopbrec::kBrRefuseWrongBox;
}
/* WHAT THE STORED FILE SAYS: townpop.h's rule (TpStoredVerdict), the same for both kinds of town record. None = no file, or a file
   that does not read as a table; Yes = a readable table; Unknown = the file is there and could not be read now - not kept, asked
   again at the next write, which is refused with no stored copy (kBrRefuseHeld). */
const int kTprStoredNone = townpop::kTpStoredNone, kTprStoredYes = townpop::kTpStoredYes, kTprStoredUnknown = townpop::kTpStoredUnknown;
inline int TownPriceStoredVerdict(int fileAbsent, int fileReadable, int decodes) { return townpop::TpStoredVerdict(fileAbsent, fileReadable, decodes); }
inline int TownPriceStoredCaches(int verdict) { return townpop::TpStoredCaches(verdict); }
/* FIRST WRITER WINS, for a well-formed write: haveStored = a readable record is stored (or was taken and is not yet on disk);
   sameBytes = the write's bytes equal the stored file. kTprTake = store it; kTprRepeat = the very same bytes, nothing is written;
   kTprRefuse = refused (BOX_REFUSE with kTprRefuseReason), answered with the stored record. */
const int kTprTake = 0, kTprRepeat = 1, kTprRefuse = 2;
const int kTprRefuseReason = coopbrec::kBrRefuseSeedExists;   /* "the first writer won" */
inline int TownPriceJudgeWrite(int haveStored, int sameBytes)
{
    if (haveStored == 0) return kTprTake;
    return (sameBytes != 0) ? kTprRepeat : kTprRefuse;
}
/* A REFUSAL's BOX_REFUSE stored-generation field says whether the stored record is sent with it (1) or not (0). The game, on a
   refusal with none sent because the stored file could not be read (kBrRefuseHeld) or the first write is not on disk yet
   (kTprRefuseReason), forgets that it wrote the town, so it writes again at the town's next event; with a copy sent, the copy is taken
   when it arrives; a refused malformed write is not written again (it would be refused again). */
inline unsigned int TownPriceRefuseStoredField(int sendsStored) { return (sendsStored != 0) ? 1u : 0u; }
inline int TownPriceRefuseRetries(unsigned int storedField, int reason)
{
    return (storedField == 0u && (reason == coopbrec::kBrRefuseHeld || reason == kTprRefuseReason)) ? 1 : 0;
}

/* ---- the game ---- */
/* THE WRITE DECISION at a town's engine event: 1 = write this game's engine table for the town now - the town's area records are in
   (a stored record would have arrived with them), this game holds no record for the town, and it has not written one since this
   world load or the last new link (tried) */
inline int WriteDecide(int recordsIn, int haveRecord, int tried)
{
    return (recordsIn != 0 && haveRecord == 0 && tried == 0) ? 1 : 0;
}
/* THE ANSWER for one (town, item), on every game: the record's number when the held record for that town names the item, else the
   engine's own */
const int kUseEngine = 0, kUseRecord = 1;
inline int Choose(int haveTown, int haveItem) { return (haveTown != 0 && haveItem != 0) ? kUseRecord : kUseEngine; }
/* THE HOOK'S CHOICE on each call of Town::getLocalTradePriceMult: the held records are asked only with the world running (no load,
   no teardown) and at least one record held. 1 = ask them; 0 = the engine's own number. */
inline int HookUsesRecords(int engineBlocked, int heldHave) { return (engineBlocked == 0 && heldHave != 0) ? 1 : 0; }

/* THE HELD RECORDS of a game: one table per record id (two towns that share a stringID have two ids, so two tables), and the
   record id of each Town object, noted at the town's engine event (MapTown). The price lookup finds a Town object's table through
   that note; an object never noted has no record here. A record taken for an id replaces that id's table; Clear empties both (world
   teardown). Version moves on every change (the hook's answer memo is kept per version). */
class Held
{
public:
    Held() : version_(0) {}
    /* 1 = an id not held before; 0 = that id's table replaced */
    int Put(const std::string& id, const Table& t)
    {
        const int fresh = towns_.count(id) == 0 ? 1 : 0;
        std::map<std::string, float>& m = towns_[id];
        m.clear();
        for (size_t i = 0; i < t.rows.size(); ++i) m[t.rows[i].first] = t.rows[i].second;
        ++version_;
        return fresh;
    }
    /* the Town object `town` is the town of record id `id`; 1 = a new or changed note */
    int MapTown(const void* town, const std::string& id)
    {
        if (town == 0 || id.empty()) return 0;
        std::map<const void*, std::string>::iterator o = objs_.find(town);
        if (o != objs_.end() && o->second == id) return 0;
        objs_[town] = id;
        ++version_;
        return 1;
    }
    void Clear() { towns_.clear(); objs_.clear(); ++version_; }
    /* 1 = the item is in record `id` (*v its number); *haveTown = record `id` is held */
    int Lookup(const std::string& id, const std::string& item, int* haveTown, float* v) const
    {
        *haveTown = 0;
        std::map<std::string, std::map<std::string, float> >::const_iterator t = towns_.find(id);
        if (t == towns_.end()) return 0;
        *haveTown = 1;
        std::map<std::string, float>::const_iterator i = t->second.find(item);
        if (i == t->second.end()) return 0;
        *v = i->second;
        return 1;
    }
    /* the same by Town object: *haveTown = the object was noted and its id's record is held */
    int LookupTown(const void* town, const std::string& item, int* haveTown, float* v) const
    {
        *haveTown = 0;
        std::map<const void*, std::string>::const_iterator o = objs_.find(town);
        if (o == objs_.end()) return 0;
        return Lookup(o->second, item, haveTown, v);
    }
    /* the same, checked against the stringID read from the Town object now (townSid): a note whose id names another stringID - the
       address now holds another town - is dropped (*dropped = 1, the version moves) and answers no record; an empty townSid (unread)
       answers no record and drops nothing */
    int LookupTownChecked(const void* town, const std::string& townSid, const std::string& item, int* haveTown, float* v, int* dropped)
    {
        *haveTown = 0; *dropped = 0;
        if (townSid.empty()) return 0;
        std::map<const void*, std::string>::iterator o = objs_.find(town);
        if (o == objs_.end()) return 0;
        std::string sid;
        if (TownPriceIdParse(o->second, 0, 0, &sid) == 0 || sid != townSid) { objs_.erase(o); ++version_; *dropped = 1; return 0; }
        return Lookup(o->second, item, haveTown, v);
    }
    size_t Towns() const { return towns_.size(); }
    size_t Objects() const { return objs_.size(); }
    unsigned long Version() const { return version_; }
private:
    unsigned long version_;
    std::map<std::string, std::map<std::string, float> > towns_;
    std::map<const void*, std::string> objs_;
};

/* THE HOLDER'S PRICE-LEG TEST. The requester priced `unit` with its culture and local multipliers (cultAsked, localAsked); the holder
   reads the same two legs on its real keeper. The rest of the price (base value, trader and stolen multipliers, the buy / sell side) is
   common to both, so the unit price the holder's legs give is unit x (cultHere x localHere) / (cultAsked x localAsked); more than one
   cat away from `unit` is beyond the engine's rounding. *expected = that price rounded (-1 when unread). */
const int kLegsAgree = 0, kLegsDisagree = 1, kLegsUnread = 2;
inline int LegsVerdict(int unit, float cultAsked, float localAsked, float cultHere, float localHere, int* expected)
{
    *expected = -1;
    if (unit < 0 || ValueOk(cultAsked) == 0 || ValueOk(localAsked) == 0 || ValueOk(cultHere) == 0 || ValueOk(localHere) == 0) return kLegsUnread;
    const double e = (double)unit * ((double)cultHere * (double)localHere) / ((double)cultAsked * (double)localAsked);
    *expected = (int)(e + 0.5);
    const double d = e - (double)unit;
    return (d > 1.0 || d < -1.0) ? kLegsDisagree : kLegsAgree;
}

}   /* namespace townprice */
#endif

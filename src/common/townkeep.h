#pragma once
/* THE PLAYERS' OUTPOSTS CARRIED INTO A RESET WORLD (TOWNS, world-server kind 70). Compiled into the world server (store_main.cpp), the
   game (build.cpp, store.cpp) and the offline suite (test_main.cpp). Pure: no disk, no clock, no engine. Header-only. No C++11.

   A player's outpost is a Town the game founds when the player places a building away from any town (0x4DA6F0 -> 0x933F40); each
   placed top-level building is linked to it (the town's handle words at Building +0x1D8) and its area record names that town by five handle words (townTYPE, townC, townCS,
   townI, townS). The world server holds no save of the games, so:
   - EACH GAME SAYS ITS OWN OUTPOSTS (SAY): name, centre and handle words of every player town of its player's faction, and the
     position keys of the registered pieces linked to it (the engine's BuildingGetTown reads that town). A player town's handle words as the game
     reads them are not the words the engine's save writes for that town, so a kept piece is tied to its outpost by their keys, not
     by a town handle. The world server keeps the said outposts per player slot in player-towns.txt (ReplaceSlotTowns: a SAY replaces
     that slot's rows; a row whose key list is cut keeps the keys its outpost had on file, and a SAY whose town list was not read
     whole keeps the slot's outposts it does not name).
   - A RESET THAT KEEPS THE BUILDINGS gives each kept piece to the said outpost of its owner one of whose keys is the same piece
     (KeptTownsOf; TownKeysSame: the same text, the two texts of one key, or the same record in the same sector within a tenth of a
     unit). Never by a town handle and never by distance alone (a bought house in a world town is on no player town's key list). An
     owner with no row in player-towns.txt is matched against the outposts the world's own earlier reset carried, with their keys
     (its kept-towns.txt; SaidWithCarried), and each of those carries on the kept pieces of its owner its keys name that no outpost
     took (CarryKeptKeys). The matched outposts, each with the keys of its kept pieces, are written to the reset world's
     kept-towns.txt. A kept piece no key names goes to the nearest said outpost of its owner within kOutpostTakeRadius of its
     centre (NearOutpostsTake); the owner's pieces still left with no outpost of theirs near get outposts made from them, by town and
     distance (OutpostsFromPieces). Neither step touches a piece in a world town (a town a building no player owns names: a bought
     house and its furniture; InWorldTown). A said outpost with no kept piece is not carried.
   - THE WORLD SERVER SENDS THE KEPT OUTPOSTS (LIST) to each game at its link's first AREAS report, before its first kept rows (an
     empty list too: the game drops any list it holds). Every game takes or founds the outpost (TownLayStep) for each kept piece of it
     loaded there and links the piece to it, whatever town the engine gave it (a bought or handed-back house is on no outpost's key
     list); a piece standing inside a building keeps its host's town. A SAY with
     no outposts, while that slot has rows on file, is taken only as the kEmptyWholeToClear-th SAY in a row on one link with no
     outposts and its town list read whole (EmptyWholeRun, EmptySayIgnored); a game says its outposts only once its load has
     finished, and marks the SAY whole when that list was read without a cut and every town on it was read (TownListWhole).
   WIRE (little-endian, as every world-server message): u32 op (SAY 1 up, LIST 2 down, SHOW KEYS 3 down - protocol 101, HEARD 4 down -
   protocol 137), u32 flags,
   u32 count 0..kMaxTownsMsg, count x TOWN
     flags LIST: 1 = the list starts again with this message (0 or 1). SAY: kSayFirst (this message starts a SAY), kSayMore (more
           messages of this SAY follow), kSayWhole (the game read its whole town list); a SAY that would pass kTownsMsgBytes is
           split between its rows (EncodeTownsSay). SHOW KEYS: kSayFirst (the key list starts again with this message), kSayMore
           (more messages of it follow); split as a SAY is (EncodeShowKeys). LIST: split as a SAY is too (ListParts, protocol 137)
     HEARD (T-1158 step 6, protocol 137): sent after every SAY the world server took (the SAY's last message read), after any LIST and
           SHOW that SAY caused, so it comes behind them on the one ordered road; no rows; flags: kSayWhole when that SAY was read whole.
           The game counts the whole SAYs answered (build.cpp g_townSaysHeard; townkeep.h RestoredWaitStep)
     SHOW KEYS (owner 936 / 937, 2026-10-17): sent right after every SHOW (baseshow.h) - per teammate outpost the SHOW carries, its
           owner slot, centre, name, size level and the said keys of its linked pieces with the cut flag, and (T-924) the handle
           words its owner's game said for it - an identity a game matches its copy by, never a town on another game (until T-924
           all 0; the same five words, no wire change); the game links its copies of those pieces to the town it shows for
           the outpost (baseshow.h KeyRowsFor / LinkStep)
     TOWN  i32 owner slot (SAY: -1, the sender), 5 x i32 handle words, f32 x, f32 y (height), f32 z, str name (0..128 bytes, no control
           characters), u32 keys 0..kMaxTownKeys (with kKeysCut set: the outpost has pieces the list does not name), keys x str
           (1..47 bytes, each once), u32 size level 0..kLevelMax (T-811, protocol 100: the outpost's plevel, Town+0x388 - which outpost
           icon the map draws), i32 open to public (T-1580 F2548 c, world-server protocol 210: Town+0x380, the outpost panel's
           checkbox 0x721E50 - 0 or 1 as the owner's game reads it; -1 = not said), f32 radius (T-1440, world-server protocol 223: the
           outpost's radius as its owner's game reads it with the town's own getter vt+0x2A0 - 0 < r <= kRadiusMax; -1 = not said; every
           other game's keep-away for wandering groups measures its copy of the outpost with it, baseshow.h KeepAwayRadius); a LIST
           row ends with u32 outpost id (T-1724, world-server protocol 231: 0 = none), so a game holds a row to the marks of the SHOW
           (onebase.h ListRowStands)
     str = u32 length, the bytes.
   FILES (player-towns.txt, kept-towns.txt): TAB-separated, LF line ends (a CR before it is read as nothing); line 1 "<header><TAB>4"
   (player-towns / kept-towns; the header's format is 8), then per outpost
     T <owner slot> <type> <container> <container stamp> <index> <serial> <x> <y> <z> <name> <cut 0 or 1> <size level 0..3> <outpost id>
       <anchor x> <anchor z> <open to public -1, 0 or 1> <radius> <stands in for>   (format 5, T-940: the outpost's fixed anchor - THE FIXED ANCHOR below;
       format 6, T-1580: open to public as its owner's game last said it, -1 = not said; format 7, T-1440: the radius as its owner's
       game last said it, a float, -1 = not said; format 8, T-1724: the id of the outpost this one stands in for - onebase.h, 0 = none)
     K <key>     (after its outpost's T line: one key of that outpost - a said piece in player-towns, a kept piece in kept-towns)
     N <next id> (format 4, at most once, before the outposts: the next new outpost id - T-1047 step 5 fold 1, so an id is never
                 minted twice, even after its outpost was removed and the world server started again; absent = one past the
                 highest id on file)
   Formats 1 (no cut field), 2 (no size level: read as 0), 3 (no outpost id: read as 0, given one at load - GiveMissingIds), 4 (no
   anchor: the row's centre at that read becomes its anchor), 5 (no open-to-public field: read as -1, not said - no game lays
   anything for it until the owner's game says it), 6 (no radius field: read as -1, not said) and 7 (no stands-in-for field: read as
   0, none) are still read.
   THE OUTPOST ID (T-1047 step 5, owner 1043 / 1102 a): the world server's own stable number for one player outpost, 1..kOutpostIdMax
   (0 = none yet). Never a town handle (they differ between games) nor a centre (it drifts). Minted in ReplaceSlotTowns: a said row
   that inherits a row on file (T-1391 B1: its own town handle, else a shared key, else - a row with no handle - its centre within kTownSameRadius) keeps that row's id; one that inherits none takes
   the id of an outpost a reset carried for its owner by the same rule (kept-towns.txt), else a new id (NextOutpostId: one past the
   highest on file, or the file's N line when higher - NextIdAtLoad - and never lower afterwards). Sent to every game with the outposts (baseshow.h SHOW); a piece's record names its outpost by it (piecerec.h).
   On the TOWNS wire only a LIST row carries it.
   THE FIXED ANCHOR (T-940, owner 1107 b, 2026-10-25): each outpost row's zone centre - the spot it was first said at (its founding
   spot), set once when the row is new and never moved by the centre's later drift (the engine moves a player town's centre toward its
   buildings, 0x547E60). A said row that inherits a row on file (or a carried outpost, by the id rule above) keeps that row's anchor
   (ReplaceSlotTowns / SaidRowId); a row of an older file takes its centre at that read. Kept in both files and sent to every game with
   the outposts (baseshow.h SHOW, since world-server protocol 119); the game's building zones (buildnear.h ZoneVerdict) measure from it.
   The TOWNS wire does not carry it either. A float is the 8 lower-case hex digits of its IEEE bits, an int decimal, text escaped as
   zonekeep.h's list (\\ \t \n \r). */
#include <string>
#include <vector>
#include <map>
#include <set>
#include <algorithm>
#include <cstring>
#include "keptwire.h"   /* PutU32 / PutStr / TextOk / FloatOk / NearXZ, the key and text caps; zonekeep.h: the kept piece, the file helpers */

namespace townkeep {

const unsigned kMsgTowns = 70;
const unsigned kOpSay = 1, kOpList = 2, kOpShowKeys = 3;   /* SHOW KEYS (3): world-server protocol 101 */
const unsigned kOpHeard = 4;   /* T-1158 step 6 (world-server protocol 137): HEARD down - the world server took a SAY (no rows; flags: its kSayWhole) */
const size_t kMaxTownsMsg = 32;        /* outposts in one TOWNS */
const size_t kMaxTownsHeld = 64;       /* outposts of one player a whole SAY names and the file holds at most, with those their game no longer says while live pieces name them (KeepLostRows); a marked row (into) is not counted */
const size_t kMaxTownKeys = 512;       /* kept pieces one outpost row names */
const int kOwnerMax = (int)keptwire::kClaimMax - 1;   /* an owner slot: a claim field is slot + 1 */
const char* const kPlayerTownsFile = "player-towns.txt";
const char* const kPlayerTownsHeader = "player-towns";
const char* const kKeptTownsFile = "kept-towns.txt";
const char* const kKeptTownsHeader = "kept-towns";
const int kTownsFormat = 8;   /* the outpost list files' format this build writes (8: with the outpost a row stands in for, T-1724) */
const int kTownsFormatRadius = 7;   /* the format before it (with the radius, T-1440; no stands-in-for field: read as 0) */
const int kTownsFormatPublic = 6;   /* the format before it (with the open-to-public mark, T-1580; no radius field: read as -1) */
const float kRadiusMax = 20000.0f;   /* T-1440: a said radius is 0 < r <= this; -1 = not said */
const int kTownsFormatAnchor = 5;   /* the format before it (with the fixed anchor, T-940; no open-to-public field: read as -1) */
const int kTownsFormatId = 4;   /* the format before it (with the outpost id, T-1047 step 5; no anchor: the centre at the read) */
const int kTownsFormatLevel = 3;   /* the format before it (with the size level, T-811; no outpost id: read as 0) */
const unsigned kOutpostIdMax = 0x7FFFFFFFu;   /* an outpost id: 1..this (0 = none) */
const int kTownsFormatCut = 2;   /* the format before it (no size level): still read, as level 0 */
const int kLevelMax = 3;   /* an outpost's size level (Town+0x388 'plevel', set by the engine 0x48B770 from the buildings near it): 0..3 */
const int kTownsFormatKeyless = 1;   /* the format before it (no cut field): still read */
const unsigned kSayFirst = 1, kSayMore = 2, kSayWhole = 4;   /* a SAY's flags word */
const unsigned kKeysCut = 0x80000000u;   /* on a TOWN's key count: the outpost has pieces its list does not name */
const size_t kTownsMsgBytes = 60000;   /* one TOWNS message at most: small enough that live messages do not wait behind it */
const float kTownSameRadius = 50.0f;    /* Guess: a town of the owner's faction whose centre is this close (x, z) to a kept outpost's centre is that outpost */
const float kOutpostTakeRadius = 1000.0f;   /* Guess: a kept piece no key names this close (x, z) to an outpost's centre is of that outpost (NearOutpostsTake, OutpostsFromPieces) */

struct TownRow
{
    int owner;                       /* the player's slot; -1 in a SAY (the sender) */
    int hand[5];                     /* type, container, container stamp, index, serial */
    float pos[3];                    /* the centre: x, height, z */
    std::string name;
    std::vector<std::string> keys;   /* SAY and player-towns.txt: the pieces linked to the outpost; LIST and kept-towns.txt: its kept pieces */
    int cut;                         /* 1 = the outpost has pieces keys does not name (its game's list was cut, or not every piece could be read) */
    int level;                       /* T-811: the outpost's size level 0..kLevelMax as its owner's game reads it (0 in a LIST and kept-towns.txt) */
    unsigned id;                     /* T-1047 step 5: the world server's outpost id (0 = none yet; on the TOWNS wire only in a LIST row) */
    float anchor[2];                 /* T-940: the fixed anchor x, z (valid when anchored is 1; never on the TOWNS wire) */
    int anchored;                    /* T-940: 1 = anchor is set (a row on file or inherited); 0 = not yet (a said row before ReplaceSlotTowns) */
    int pub;                         /* T-1580 (F2548 c): open to public (Town+0x380) as its owner's game reads it: 0 / 1; -1 = not said */
    float radius;                    /* T-1440: the outpost's radius (its town's getter vt+0x2A0) as its owner's game reads it: 0 < r <= kRadiusMax; -1 = not said */
    unsigned into;                   /* T-1724 (onebase.h): the id of the outpost this row stands in for - always the final one, never a chain; 0 = none (never on the TOWNS wire) */
    TownRow() : owner(-1), cut(0), level(0), id(0), anchored(0), pub(-1), radius(-1.0f), into(0) { for (int i = 0; i < 5; ++i) hand[i] = 0; pos[0] = pos[1] = pos[2] = 0.0f; anchor[0] = anchor[1] = 0.0f; }
};
/* T-1724 (onebase.h): the radius an outpost counts with when two are measured against each other: the said one, else this (the radius
   the engine gives a new outpost) */
const float kOneBaseUnsaid = 1250.0f;
inline float OneBaseRadius(float said) { return (said > 0.0f && said <= kRadiusMax) ? said : kOneBaseUnsaid; }
/* T-940: the row's fixed anchor (x, z): its anchor when set, else its centre */
inline void AnchorOf(const TownRow& t, float* ax, float* az)
{
    if (t.anchored != 0) { *ax = t.anchor[0]; *az = t.anchor[1]; }
    else { *ax = t.pos[0]; *az = t.pos[2]; }
}
inline void SetAnchor(TownRow* t, float ax, float az) { t->anchor[0] = ax; t->anchor[1] = az; t->anchored = 1; }
/* T-1440: a radius as a game says it (0 < r <= kRadiusMax; NaN and infinity are not) */
inline bool RadiusSaid(float r) { return keptwire::FloatOk(r) && r > 0.0f && r <= kRadiusMax; }
/* T-1440: a radius a row may carry: a said one, or -1 (not said) */
inline bool RadiusOk(float r) { return r == -1.0f || RadiusSaid(r); }

inline bool HandSame(const int* a, const int* b) { for (int i = 0; i < 5; ++i) if (a[i] != b[i]) return false; return true; }
/* a handle a game read (an outpost made from kept pieces has none: all five words 0) */
inline bool HandKnown(const int* a) { for (int i = 0; i < 5; ++i) if (a[i] != 0) return true; return false; }
/* a town name as the wire carries it: each control byte becomes '?', cut to 128 bytes */
inline std::string NameFit(const std::string& s)
{
    std::string o(s.size() > keptwire::kStrMax ? s.substr(0, keptwire::kStrMax) : s);
    for (size_t i = 0; i < o.size(); ++i) { const unsigned char c = (unsigned char)o[i]; if (c < 0x20 || c == 0x7F) o[i] = '?'; }
    return o;
}
/* a row the op may carry: SAY - owner -1; LIST, SHOW KEYS (and both files) - a real owner slot; at most kMaxTownKeys keys, cut 0 or 1, every float
   in range, the name and each key valid, no key twice */
inline bool RowOk(const TownRow& t, unsigned op)
{
    if (op == kOpSay) { if (t.owner != -1) return false; }
    else if (op == kOpList || op == kOpShowKeys) { if (t.owner < 0 || t.owner > kOwnerMax) return false; }
    else return false;   /* HEARD carries no rows */
    if (t.keys.size() > kMaxTownKeys || (t.cut != 0 && t.cut != 1) || t.level < 0 || t.level > kLevelMax || t.id > kOutpostIdMax || t.into > kOutpostIdMax) return false;
    if (t.pub < -1 || t.pub > 1) return false;   /* T-1580 */
    if (!RadiusOk(t.radius)) return false;   /* T-1440 */
    for (int j = 0; j < 3; ++j) if (!keptwire::FloatOk(t.pos[j])) return false;
    if (t.anchored != 0 && (!keptwire::FloatOk(t.anchor[0]) || !keptwire::FloatOk(t.anchor[1]))) return false;   /* T-940 */
    if (!keptwire::TextOk(t.name, keptwire::kStrMax, true)) return false;
    std::set<std::string> seen;
    for (size_t k = 0; k < t.keys.size(); ++k) if (!keptwire::TextOk(t.keys[k], keptwire::kKeyMax, false) || !seen.insert(t.keys[k]).second) return false;
    return true;
}

/* ---- the wire ---- */
/* the flags word: LIST 0 or 1; SAY any of kSayFirst, kSayMore, kSayWhole; SHOW KEYS any of kSayFirst, kSayMore; HEARD kSayWhole or 0 */
inline bool FlagsOk(unsigned op, unsigned f)
{
    if (op == kOpSay) return (f & ~(kSayFirst | kSayMore | kSayWhole)) == 0;
    if (op == kOpShowKeys) return (f & ~(kSayFirst | kSayMore)) == 0;
    if (op == kOpHeard) return (f & ~kSayWhole) == 0;
    return f <= 1;
}
inline bool OpKnown(unsigned op) { return op == kOpSay || op == kOpList || op == kOpShowKeys || op == kOpHeard; }
struct TkReader
{
    const unsigned char* p; size_t n, at; bool bad;
    TkReader(const char* q, size_t len) : p((const unsigned char*)q), n(len), at(0), bad(q == 0 && len != 0) {}
    void Take(void* out, size_t k) { if (bad || n - at < k) { bad = true; return; } std::memcpy(out, p + at, k); at += k; }
    unsigned U32() { unsigned v = 0; Take(&v, 4); return v; }
    int I32() { int v = 0; Take(&v, 4); return v; }
    float F32() { float v = 0.0f; Take(&v, 4); return v; }
    std::string Str(size_t cap, bool mayBeEmpty)
    {
        const unsigned len = U32();
        if (bad || len > cap || (size_t)len > n - at) { bad = true; return std::string(); }
        std::string s((const char*)p + at, (size_t)len);
        at += len;
        if (!keptwire::TextOk(s, cap, mayBeEmpty)) bad = true;
        return s;
    }
    bool Done() const { return !bad && at == n; }
};
/* SAY, LIST, SHOW KEYS or HEARD: 0..kMaxTownsMsg rows, every one valid for the op (HEARD: none; nothing written for a refused one) */
inline bool EncodeTowns(std::vector<char>* out, unsigned op, int first, const std::vector<TownRow>& rows)
{
    out->clear();
    if (!OpKnown(op) || first < 0 || !FlagsOk(op, (unsigned)first) || rows.size() > kMaxTownsMsg) return false;
    keptwire::PutU32(out, op); keptwire::PutU32(out, (unsigned)first); keptwire::PutU32(out, (unsigned)rows.size());
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const TownRow& t = rows[i];
        if (!RowOk(t, op)) { out->clear(); return false; }
        keptwire::PutI32(out, t.owner);
        for (int j = 0; j < 5; ++j) keptwire::PutI32(out, t.hand[j]);
        for (int j = 0; j < 3; ++j) keptwire::PutF32(out, t.pos[j]);
        keptwire::PutStr(out, t.name);
        keptwire::PutU32(out, (unsigned)t.keys.size() | (t.cut != 0 ? kKeysCut : 0u));
        for (size_t k = 0; k < t.keys.size(); ++k) keptwire::PutStr(out, t.keys[k]);
        keptwire::PutU32(out, (unsigned)t.level);
        keptwire::PutI32(out, t.pub);   /* T-1580 */
        keptwire::PutF32(out, t.radius);   /* T-1440 */
        if (op == kOpList) keptwire::PutU32(out, t.id);   /* T-1724 */
    }
    return true;
}
/* 1 = decoded (every row valid for its op, nothing trailing), 0 = malformed (nothing is taken from it) */
inline int DecodeTowns(const char* p, size_t n, unsigned* op, int* first, std::vector<TownRow>* rows)
{
    rows->clear(); *op = 0; *first = 0;
    TkReader r(p, n);
    const unsigned o = r.U32(), f = r.U32(), c = r.U32();
    if (r.bad || !OpKnown(o) || !FlagsOk(o, f) || c > kMaxTownsMsg) return 0;
    std::vector<TownRow> v;
    for (unsigned i = 0; i < c; ++i)
    {
        TownRow t;
        t.owner = r.I32();
        for (int j = 0; j < 5; ++j) t.hand[j] = r.I32();
        for (int j = 0; j < 3; ++j) t.pos[j] = r.F32();
        t.name = r.Str(keptwire::kStrMax, true);
        const unsigned nkw = r.U32(), nk = nkw & ~kKeysCut;
        t.cut = (nkw & kKeysCut) != 0 ? 1 : 0;
        if (r.bad || nk > kMaxTownKeys || (size_t)nk > (r.n - r.at) / 5) return 0;   /* a key takes 5 bytes at least */
        for (unsigned k = 0; k < nk && !r.bad; ++k) t.keys.push_back(r.Str(keptwire::kKeyMax, false));
        const unsigned lv = r.U32();
        t.level = lv > (unsigned)kLevelMax ? -1 : (int)lv;   /* -1: refused by RowOk */
        t.pub = r.I32();   /* T-1580: past -1..1 refused by RowOk */
        t.radius = r.F32();   /* T-1440: anything but -1 or 0 < r <= kRadiusMax refused by RowOk */
        if (o == kOpList) t.id = r.U32();   /* T-1724: past kOutpostIdMax refused by RowOk */
        if (r.bad || !RowOk(t, o)) return 0;
        v.push_back(t);
    }
    if (!r.Done()) return 0;
    *op = o; *first = (int)f; rows->swap(v);
    return 1;
}
/* one row's bytes on the wire (op: a LIST row has its outpost id too) */
inline size_t TownBytes(const TownRow& t, unsigned op = kOpSay)
{
    size_t b = 4 + 20 + 12 + 4 + t.name.size() + 4 + 4 + 4 + 4;   /* ... the key count, the size level, open to public (T-1580) and the radius (T-1440) */
    for (size_t k = 0; k < t.keys.size(); ++k) b += 4 + t.keys[k].size();
    if (op == kOpList) b += 4;
    return b;
}
/* A SAY AS MESSAGES: the rows in order, a message closed before a row that would take it past kTownsMsgBytes or kMaxTownsMsg rows;
   the first carries kSayFirst, every one but the last kSayMore, every one kSayWhole when whole != 0; no rows: one message. False = a
   row not valid for a SAY or too big for a message alone (msgs then holds nothing) */
inline bool EncodeTownsSay(std::vector<std::vector<char> >* msgs, const std::vector<TownRow>& rows, int whole)
{
    msgs->clear();
    std::vector<std::vector<TownRow> > parts(1);
    size_t bytes = 12;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const size_t b = TownBytes(rows[i]);
        if (!RowOk(rows[i], kOpSay) || 12 + b > kTownsMsgBytes) return false;
        if (!parts.back().empty() && (parts.back().size() >= kMaxTownsMsg || bytes + b > kTownsMsgBytes)) { parts.push_back(std::vector<TownRow>()); bytes = 12; }
        parts.back().push_back(rows[i]);
        bytes += b;
    }
    for (size_t p = 0; p < parts.size(); ++p)
    {
        const unsigned f = (p == 0 ? kSayFirst : 0u) | (p + 1 < parts.size() ? kSayMore : 0u) | (whole != 0 ? kSayWhole : 0u);
        std::vector<char> m;
        if (!EncodeTowns(&m, kOpSay, (int)f, parts[p])) { msgs->clear(); return false; }
        msgs->push_back(m);
    }
    return true;
}
/* SHOW KEYS AS MESSAGES (the world server, after each SHOW): split as a SAY is - the first carries kSayFirst, every one but the last
   kSayMore; no rows: one message (the game then holds no keys). At most kMaxShowKeyRows rows. False = too many rows, a row not valid
   for SHOW KEYS or too big for a message alone (msgs then holds nothing) */
const size_t kMaxShowKeyRows = 256;   /* = baseshow::kMaxShowRows: one key row per shown outpost */
inline bool EncodeShowKeys(std::vector<std::vector<char> >* msgs, const std::vector<TownRow>& rows)
{
    msgs->clear();
    if (rows.size() > kMaxShowKeyRows) return false;
    std::vector<std::vector<TownRow> > parts(1);
    size_t bytes = 12;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const size_t b = TownBytes(rows[i]);
        if (!RowOk(rows[i], kOpShowKeys) || 12 + b > kTownsMsgBytes) return false;
        if (!parts.back().empty() && (parts.back().size() >= kMaxTownsMsg || bytes + b > kTownsMsgBytes)) { parts.push_back(std::vector<TownRow>()); bytes = 12; }
        parts.back().push_back(rows[i]);
        bytes += b;
    }
    for (size_t p = 0; p < parts.size(); ++p)
    {
        const unsigned f = (p == 0 ? kSayFirst : 0u) | (p + 1 < parts.size() ? kSayMore : 0u);
        std::vector<char> m;
        if (!EncodeTowns(&m, kOpShowKeys, (int)f, parts[p])) { msgs->clear(); return false; }
        msgs->push_back(m);
    }
    return true;
}
/* T-1158 step 6 (protocol 137): A LIST AS PARTS - the rows in order, a part closed before a row that would take its message past
   kTownsMsgBytes or kMaxTownsMsg rows (as EncodeTownsSay splits a SAY); no rows: one empty part (the first LIST message starts the
   game's list again even when it names nothing). A row too big for a message alone is left out and counted in *tooBig (a LIST row
   holds at most kMaxTownKeys keys of at most kKeyMax bytes: one always fits) */
inline std::vector<std::vector<TownRow> > ListParts(const std::vector<TownRow>& rows, size_t* tooBig)
{
    std::vector<std::vector<TownRow> > parts(1);
    if (tooBig) *tooBig = 0;
    size_t bytes = 12;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const size_t b = TownBytes(rows[i], kOpList);
        if (12 + b > kTownsMsgBytes) { if (tooBig) ++*tooBig; continue; }
        if (!parts.back().empty() && (parts.back().size() >= kMaxTownsMsg || bytes + b > kTownsMsgBytes)) { parts.push_back(std::vector<TownRow>()); bytes = 12; }
        parts.back().push_back(rows[i]);
        bytes += b;
    }
    return parts;
}
/* THE WORLD SERVER'S SIDE OF A SPLIT SAY, one per link: kSayFirst starts it again, each message's rows are added (at most
   kMaxTownsHeld; past it the SAY is taken as not read whole), and the message without kSayMore ends it */
struct SayAssembly
{
    std::vector<TownRow> rows;
    int open, over;
    SayAssembly() : open(0), over(0) {}
};
const int kSayPart = 0, kSayDone = 1, kSayOrphan = 2;
/* kSayDone: *done holds the whole SAY's rows and *whole whether its town list was read whole; kSayPart: more messages follow;
   kSayOrphan: a message that does not start a SAY while none is open (nothing taken) */
inline int SayTake(SayAssembly* a, unsigned flags, const std::vector<TownRow>& rows, std::vector<TownRow>* done, int* whole)
{
    if ((flags & kSayFirst) != 0) { a->rows.clear(); a->open = 1; a->over = 0; }
    else if (a->open == 0) return kSayOrphan;
    for (size_t i = 0; i < rows.size(); ++i) { if (a->rows.size() < kMaxTownsHeld) a->rows.push_back(rows[i]); else a->over = 1; }
    if ((flags & kSayMore) != 0) return kSayPart;
    done->swap(a->rows);
    a->rows.clear();
    *whole = ((flags & kSayWhole) != 0 && a->over == 0) ? 1 : 0;
    a->open = 0; a->over = 0;
    return kSayDone;
}
/* THE GAME'S SIDE OF SPLIT SHOW KEYS: kSayFirst starts the list again, each message's rows are added, the message without kSayMore
   ends it. kSayDone: *done holds the whole list; kSayPart: more follow; kSayOrphan: a message that does not start a list while none is
   open, or a list past kMaxShowKeyRows rows (nothing taken: the keys held stay) */
struct ShowKeysAssembly
{
    std::vector<TownRow> rows;
    int open, over;
    ShowKeysAssembly() : open(0), over(0) {}
};
inline int ShowKeysTake(ShowKeysAssembly* a, unsigned flags, const std::vector<TownRow>& rows, std::vector<TownRow>* done)
{
    if ((flags & kSayFirst) != 0) { a->rows.clear(); a->open = 1; a->over = 0; }
    else if (a->open == 0) return kSayOrphan;
    for (size_t i = 0; i < rows.size(); ++i) { if (a->rows.size() < kMaxShowKeyRows) a->rows.push_back(rows[i]); else a->over = 1; }
    if ((flags & kSayMore) != 0) return kSayPart;
    const int over = a->over;
    if (over == 0) done->swap(a->rows);
    a->rows.clear();
    a->open = 0; a->over = 0;
    return over == 0 ? kSayDone : kSayOrphan;
}

/* ---- the files ---- */
/* nextId: the N line's next new outpost id (0 = none written: kept-towns.txt) */
inline std::string EncodeTownsFile(const char* header, const std::vector<TownRow>& rows, bool withKeys, unsigned nextId = 0)
{
    std::string o = std::string(header) + "\t" + zonekeep::ZkNum(kTownsFormat) + "\n";
    if (nextId != 0) o += "N\t" + zonekeep::ZkNum((long long)nextId) + "\n";   /* T-1047 step 5 fold 1 */
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const TownRow& t = rows[i];
        o += "T\t" + zonekeep::ZkNum(t.owner);
        for (int j = 0; j < 5; ++j) o += "\t" + zonekeep::ZkNum(t.hand[j]);
        for (int j = 0; j < 3; ++j) o += "\t" + zonekeep::FloatHex(t.pos[j]);
        float ax = 0.0f, az = 0.0f;
        AnchorOf(t, &ax, &az);   /* T-940: a row with no anchor yet is written with its centre - fixed from then on */
        o += "\t" + zonekeep::Esc(t.name) + "\t" + zonekeep::ZkNum(t.cut) + "\t" + zonekeep::ZkNum(t.level) + "\t" + zonekeep::ZkNum((long long)t.id)
             + "\t" + zonekeep::FloatHex(ax) + "\t" + zonekeep::FloatHex(az) + "\t" + zonekeep::ZkNum(t.pub) + "\t" + zonekeep::FloatHex(t.radius) + "\t" + zonekeep::ZkNum((long long)t.into) + "\n";   /* T-1580: format 6; T-1440: format 7; T-1724: format 8 */
        if (withKeys) for (size_t k = 0; k < t.keys.size(); ++k) o += "K\t" + zonekeep::Esc(t.keys[k]) + "\n";
    }
    return o;
}
/* The rows back, of format kTownsFormat or kTownsFormatKeyless. False = not a list this build reads (*why names the line); *out then
   holds nothing. withKeys: K lines allowed; every row must be valid as a LIST row. nextId (when not 0): the N line's next new outpost
   id (0 = no N line) */
inline bool DecodeTownsFile(const std::string& text, const char* header, bool withKeys, std::vector<TownRow>* out, std::string* why, unsigned* nextId = 0)
{
    out->clear();
    if (nextId != 0) *nextId = 0;
    unsigned nNext = 0;
    int nSeen = 0;
    int fmt = kTownsFormat;
    std::vector<TownRow> rows;
    std::vector<std::string> f;
    size_t at = 0;
    int lineNo = 0;
    while (at < text.size())
    {
        size_t e = text.find('\n', at);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(at, e - at);
        at = e + 1;
        ++lineNo;
        if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
        const std::string where = "line " + zonekeep::ZkNum(lineNo) + ": ";
        zonekeep::SplitTabs(line, &f);
        if (lineNo == 1)
        {
            int v = 0;
            if (f.size() != 2 || f[0] != header || !zonekeep::DecInt(f[1], &v) || (v != kTownsFormat && v != kTownsFormatRadius && v != kTownsFormatPublic && v != kTownsFormatAnchor && v != kTownsFormatId && v != kTownsFormatLevel && v != kTownsFormatCut && v != kTownsFormatKeyless))
            { *why = where + "not a " + header + " list of format " + zonekeep::ZkNum(kTownsFormatKeyless) + ", " + zonekeep::ZkNum(kTownsFormatCut) + ", " + zonekeep::ZkNum(kTownsFormatLevel) + ", " + zonekeep::ZkNum(kTownsFormatId) + ", " + zonekeep::ZkNum(kTownsFormatAnchor) + ", " + zonekeep::ZkNum(kTownsFormatPublic) + ", " + zonekeep::ZkNum(kTownsFormatRadius) + " or " + zonekeep::ZkNum(kTownsFormat); return false; }
            fmt = v;
            continue;
        }
        if (line.empty()) continue;
        if (f[0] == "T")
        {
            TownRow t;
            bool ok = f.size() == (fmt == kTownsFormatKeyless ? 11u : fmt == kTownsFormatCut ? 12u : fmt == kTownsFormatLevel ? 13u : fmt == kTownsFormatId ? 14u : fmt == kTownsFormatAnchor ? 16u : fmt == kTownsFormatPublic ? 17u : fmt == kTownsFormatRadius ? 18u : 19u) && zonekeep::DecInt(f[1], &t.owner);
            for (int j = 0; ok && j < 5; ++j) ok = zonekeep::DecInt(f[(size_t)(2 + j)], &t.hand[j]);
            for (int j = 0; ok && j < 3; ++j) ok = zonekeep::HexFloat(f[(size_t)(7 + j)], &t.pos[j]);
            if (ok && fmt != kTownsFormatKeyless) ok = zonekeep::DecInt(f[11], &t.cut);
            if (ok && (fmt == kTownsFormat || fmt == kTownsFormatRadius || fmt == kTownsFormatPublic || fmt == kTownsFormatAnchor || fmt == kTownsFormatId || fmt == kTownsFormatLevel)) ok = zonekeep::DecInt(f[12], &t.level);
            if (ok && (fmt == kTownsFormat || fmt == kTownsFormatRadius || fmt == kTownsFormatPublic || fmt == kTownsFormatAnchor || fmt == kTownsFormatId)) { int id = -1; ok = zonekeep::DecInt(f[13], &id) && id >= 0; t.id = ok ? (unsigned)id : 0u; }   /* T-1047 step 5 */
            if (ok && (fmt == kTownsFormat || fmt == kTownsFormatRadius || fmt == kTownsFormatPublic || fmt == kTownsFormatAnchor)) { float ax = 0.0f, az = 0.0f; ok = zonekeep::HexFloat(f[14], &ax) && zonekeep::HexFloat(f[15], &az); if (ok) SetAnchor(&t, ax, az); }   /* T-940 */
            else if (ok) SetAnchor(&t, t.pos[0], t.pos[2]);   /* T-940: an older file - the centre at this read is the anchor */
            if (ok && (fmt == kTownsFormat || fmt == kTownsFormatRadius || fmt == kTownsFormatPublic)) ok = zonekeep::DecInt(f[16], &t.pub);   /* T-1580: format 6; older: -1 (not said); RowOk refuses past -1..1 */
            if (ok && (fmt == kTownsFormat || fmt == kTownsFormatRadius)) ok = zonekeep::HexFloat(f[17], &t.radius);   /* T-1440: format 7; older: -1 (not said); RowOk refuses anything but -1 or 0 < r <= kRadiusMax */
            if (ok && fmt == kTownsFormat) { int in = -1; ok = zonekeep::DecInt(f[18], &in) && in >= 0; t.into = ok ? (unsigned)in : 0u; }   /* T-1724: format 8; older: 0 (none) */
            ok = ok && zonekeep::Unesc(f[10], &t.name) && RowOk(t, kOpList);
            if (!ok) { *why = where + "an outpost line this build cannot read"; return false; }
            rows.push_back(t);
        }
        else if (f[0] == "K")
        {
            std::string k;
            bool ok = withKeys && !rows.empty() && f.size() == 2 && zonekeep::Unesc(f[1], &k);
            if (ok) { rows.back().keys.push_back(k); ok = RowOk(rows.back(), kOpList); }
            if (!ok) { *why = where + "a kept piece line this build cannot read (or one with no outpost line before it, or twice)"; return false; }
        }
        else if (f[0] == "N")
        {   /* T-1047 step 5 fold 1: the next new outpost id */
            int v = 0;
            const bool ok = (fmt == kTownsFormat || fmt == kTownsFormatRadius || fmt == kTownsFormatPublic || fmt == kTownsFormatAnchor || fmt == kTownsFormatId) && nSeen == 0 && f.size() == 2 && zonekeep::DecInt(f[1], &v) && v >= 1;
            if (!ok) { *why = where + "a next-id line this build cannot read (or a second one)"; return false; }
            nSeen = 1; nNext = (unsigned)v;
        }
        else { *why = where + "a line of a kind this build does not know"; return false; }
    }
    if (lineNo == 0) { *why = "the list is empty (no header line)"; return false; }
    out->swap(rows);
    if (nextId != 0) *nextId = nNext;
    return true;
}

/* ---- the decisions ---- */
/* A KEY'S SPOT, read once (poskey.h ParseKeySpot); ok 0 = not a position key (it then matches by its text only) */
struct TkSpot
{
    int ok, sx, sy;
    long x10, z10;
    char sid[poskey::kSidRoom];
    TkSpot() : ok(0), sx(0), sy(0), x10(0), z10(0) { sid[0] = 0; }
};
inline TkSpot SpotOfKey(const std::string& k)
{
    TkSpot s;
    s.ok = poskey::ParseKeySpot(k.c_str(), s.sid, (int)sizeof(s.sid), &s.sx, &s.sy, &s.x10, &s.z10);
    return s;
}
/* ONE PIECE, the project's same-piece rule: the same text, the two texts of one key (poskey.h KeysSamePiece), or the same record in
   the same sector within kTwinDrift tenths of a unit on x and z (SameSpotSameRecord) */
inline int KeySpotsSame(const std::string& a, const TkSpot& sa, const std::string& b, const TkSpot& sb)
{
    if (poskey::KeysSamePiece(a.c_str(), b.c_str()) != 0) return 1;
    if (sa.ok == 0 || sb.ok == 0) return 0;
    return poskey::SameSpotSameRecord(sa.sid, sa.sx, sa.sy, sa.x10, sa.z10, sb.sid, sb.sx, sb.sy, sb.x10, sb.z10, poskey::kTwinDrift);
}
inline int TownKeysSame(const std::string& a, const std::string& b) { return KeySpotsSame(a, SpotOfKey(a), b, SpotOfKey(b)); }
/* KEYS OF THEIR OWNERS, looked up by the same-piece rule: Add(owner, key, tag); Find gives the lowest tag of a key of that owner that
   is the same piece (1 = found; tag may be 0) */
class TownKeyFinder
{
public:
    void Add(int owner, const std::string& key, size_t tag)
    {
        E e;
        e.owner = owner; e.key = key; e.spot = SpotOfKey(key); e.tag = tag;
        const size_t at = all_.size();
        all_.push_back(e);
        byText_[key].push_back(at);
        if (e.spot.ok != 0) bySector_[Sector(owner, e.spot)].push_back(at);
    }
    int Find(int owner, const std::string& key, size_t* tag) const
    {
        int found = 0;
        size_t best = 0;
        std::map<std::string, std::vector<size_t> >::const_iterator t = byText_.find(key);
        if (t != byText_.end())
            for (size_t i = 0; i < t->second.size(); ++i)
            {
                const E& e = all_[t->second[i]];
                if (e.owner == owner && (found == 0 || e.tag < best)) { best = e.tag; found = 1; }
            }
        const TkSpot s = SpotOfKey(key);
        if (s.ok != 0)
        {
            std::map<SectorKey, std::vector<size_t> >::const_iterator b = bySector_.find(Sector(owner, s));
            if (b != bySector_.end())
                for (size_t i = 0; i < b->second.size(); ++i)
                {
                    const E& e = all_[b->second[i]];
                    if ((found == 0 || e.tag < best) && KeySpotsSame(key, s, e.key, e.spot) != 0) { best = e.tag; found = 1; }
                }
        }
        if (found != 0 && tag != 0) *tag = best;
        return found;
    }
private:
    struct E { int owner; std::string key; TkSpot spot; size_t tag; };
    typedef std::pair<int, std::pair<int, int> > SectorKey;
    static SectorKey Sector(int owner, const TkSpot& s) { return std::make_pair(owner, std::make_pair(s.sx, s.sy)); }
    std::vector<E> all_;
    std::map<std::string, std::vector<size_t> > byText_;
    std::map<SectorKey, std::vector<size_t> > bySector_;
};
/* a town standing at (livePos) is the kept outpost t (its faction is checked by the caller) */
inline int TownStands(const float* livePos, const TownRow& t) { return keptwire::NearXZ(livePos[0], livePos[2], t.pos[0], t.pos[2], kTownSameRadius); }
/* A SAY from `slot` (whole: its game read its whole town list): that slot's rows become the said ones (owner set to the slot, at most
   kMaxTownsHeld). A said row is the slot's row on file whose centre it stands at (TownStands) or that names one of its pieces
   (TownKeysSame); a said row whose list is cut takes that row's keys it does not name (up to kMaxTownKeys), so keys the game could
   not say are not dropped. A SAY not read whole keeps the slot's rows it does not name (up to kMaxTownsHeld with the said ones). Every other slot's rows stay as they are, in
   their order. */
/* ---- T-1047 step 5: THE OUTPOST ID ---- */
/* one past the highest id in a and b (1 when none): the next new id */
inline unsigned NextOutpostId(const std::vector<TownRow>& a, const std::vector<TownRow>& b)
{
    unsigned m = 0;
    for (size_t i = 0; i < a.size(); ++i) if (a[i].id > m) m = a[i].id;
    for (size_t i = 0; i < b.size(); ++i) if (b[i].id > m) m = b[i].id;
    return m >= kOutpostIdMax ? kOutpostIdMax : m + 1;
}
/* T-1047 step 5 fold 1: the next new id at the world server's start - the file's N line (fileNext; 0 = none) or one past the highest
   id on file, whichever is higher: an id once minted is never minted again, even when its outpost was removed before the restart */
inline unsigned NextIdAtLoad(unsigned fileNext, const std::vector<TownRow>& a, const std::vector<TownRow>& b)
{
    const unsigned onFile = NextOutpostId(a, b);
    const unsigned n = fileNext > onFile ? fileNext : onFile;
    return n > kOutpostIdMax ? kOutpostIdMax : n;
}
/* a new id from *next (0 when the ids are used up - 2^31 outposts) */
inline unsigned MintOutpostId(unsigned* next)
{
    if (next == 0 || *next == 0 || *next > kOutpostIdMax) return 0;
    const unsigned id = *next;
    *next = (id >= kOutpostIdMax) ? 0u : id + 1;
    return id;
}
/* every row with no id (a file of format 1..3) given a new one, in order; also a second row carrying an id already given (a
   hand-edited file) - an id names one outpost. taken: the ids already in use (filled as ids are given). The number given */
inline int GiveMissingIds(std::vector<TownRow>* rows, unsigned* next, std::set<unsigned>* taken)
{
    int n = 0;
    for (size_t i = 0; i < rows->size(); ++i)
    {
        TownRow& t = (*rows)[i];
        if (t.id != 0 && taken->insert(t.id).second) continue;
        t.id = MintOutpostId(next);
        if (t.id != 0) { taken->insert(t.id); ++n; }
    }
    return n;
}
/* T-1391 B1 (F1804 / F1807): HOW A SAID ROW FINDS ITS ROW ON FILE. First the owner game's own town handle (hand[5]) within the same
   slot: a player town's handle survives reloads and centre moves (F1804, T-924 notes) but not a re-founding, and the engine moves a
   player town's centre onto its new buildings (run T2742: ~400 units, past kTownSameRadius) - so a centre is only a stand-in for it.
   Then a shared piece key (TownKeysSame); then the centre within kTownSameRadius, only for a row with no handle on file (one made
   from kept pieces, or an older row). A re-founded town (a new handle at the same centre) therefore takes a new id unless it shares a
   key. Handles of different slots never match (each game numbers its own towns). A said row with NO handle (all five words 0) keeps
   the old rule: the centre (any row, handled or not), then a shared key. Rows a reset CARRIED (kept-towns.txt, SaidRowId) also keep
   the old rule and are never matched by a handle: they hold the old world's handles, and a game reuses handle words after a reset
   (05-findings.md T-924 notes) - as the reset's own match never uses a handle (KeptTownsOf). */
const int kInheritNone = 0, kInheritHand = 1, kInheritKey = 2, kInheritCentre = 3;
/* T-1724: 1 = a row that stands in for another outpost and whose town the player's loaded world has lost (gone: its outpost id is
   in the set, onebase.h SayMarkStep) */
inline int MarkedRowGone(const TownRow& onFile, const std::set<unsigned>* gone) { return (onFile.into != 0 && gone != 0 && gone->count(onFile.id) != 0) ? 1 : 0; }
/* T-1724: 1 = a row that stands in for another outpost may be taken over by a said row at this centre - only within its own radius, so
   a reused handle or a piece moved into an outpost elsewhere never gives that one the mark (a row with no mark: always 1). gone (when
   not 0): the outposts whose town the player's loaded world has lost already (onebase.h SayMarkStep): only another world load brings
   such a town back (an older save), so in this one a said row is never it, whatever handle or piece it names */
inline int MarkedRowNear(const TownRow& t, const TownRow& onFile, const std::set<unsigned>* gone = 0)
{
    if (MarkedRowGone(onFile, gone) != 0) return 0;
    return (onFile.into == 0 || keptwire::NearXZ(t.pos[0], t.pos[2], onFile.pos[0], onFile.pos[2], OneBaseRadius(onFile.radius)) != 0) ? 1 : 0;
}
/* the row of `slot` (used[j] 0) whose handle on file is the said row's own; -1 none (or the said row has no handle) */
inline int HandRow(const TownRow& t, int slot, const std::vector<TownRow>& rows, const std::vector<int>& used, const std::set<unsigned>* gone = 0)
{
    if (!HandKnown(t.hand)) return -1;
    for (size_t j = 0; j < rows.size(); ++j)
        if (rows[j].owner == slot && used[j] == 0 && HandKnown(rows[j].hand) && HandSame(rows[j].hand, t.hand) && MarkedRowNear(t, rows[j], gone) != 0) return (int)j;
    return -1;
}
/* the row of `slot` (used[j] 0) with NO handle on file whose centre the said row stands at (TownStands); -1 none */
inline int CentreRowNoHand(const TownRow& t, int slot, const std::vector<TownRow>& rows, const std::vector<int>& used, const std::set<unsigned>* gone = 0)
{
    for (size_t j = 0; j < rows.size(); ++j)
        if (rows[j].owner == slot && used[j] == 0 && !HandKnown(rows[j].hand) && MarkedRowGone(rows[j], gone) == 0 && TownStands(t.pos, rows[j]) != 0) return (int)j;
    return -1;
}
/* T-1724: the row of `slot` (used[j] 0) the world server sent back to this game (sentBack: the outpost ids of this link's last LIST,
   until a whole SAY holds them) whose centre the said row stands at, whatever handle and keys either names; -1 none. The game founds a
   sent row's town at the row's own centre, under a new handle and often before any piece is linked to it, and a town of its player that
   stands there already is taken for the row (TownLayStep, kStepStanding): there the said town is that outpost. A row that
   stands in for another one is never sent back */
inline int SentBackRow(const TownRow& t, int slot, const std::vector<TownRow>& rows, const std::vector<int>& used, const std::set<unsigned>* sentBack)
{
    if (sentBack == 0 || sentBack->empty()) return -1;
    for (size_t j = 0; j < rows.size(); ++j)
        if (rows[j].owner == slot && used[j] == 0 && rows[j].into == 0 && rows[j].id != 0 && sentBack->count(rows[j].id) != 0 && TownStands(t.pos, rows[j]) != 0) return (int)j;
    return -1;
}
/* the old rule's centre step: the row of `slot` (used[j] 0), handled or not, whose centre the said row stands at; -1 none */
inline int CentreRowAny(const TownRow& t, int slot, const std::vector<TownRow>& rows, const std::vector<int>& used, const std::set<unsigned>* gone = 0)
{
    for (size_t j = 0; j < rows.size(); ++j) if (rows[j].owner == slot && used[j] == 0 && MarkedRowGone(rows[j], gone) == 0 && TownStands(t.pos, rows[j]) != 0) return (int)j;
    return -1;
}
/* the outpost a said row of `slot` inherits among rows (only rows of that owner whose used[j] is 0): the same handle (HandRow), else
   one sharing a key (TownKeysSame), else a row with no handle whose centre is within kTownSameRadius (CentreRowNoHand); -1 none.
   carriedRule (rows a reset carried) or a said row with no handle: the old rule - its centre within kTownSameRadius (any row), else
   a shared key; never a handle. *how (when not 0): kInheritHand / kInheritKey / kInheritCentre / kInheritNone */
inline int InheritRow(const TownRow& t, int slot, const std::vector<TownRow>& rows, const std::vector<int>& used, int* how = 0, int carriedRule = 0)
{
    if (how != 0) *how = kInheritNone;
    const int oldRule = (carriedRule != 0 || !HandKnown(t.hand)) ? 1 : 0;
    if (oldRule == 0)
    {
        const int h = HandRow(t, slot, rows, used);
        if (h >= 0) { if (how != 0) *how = kInheritHand; return h; }
    }
    else
    {
        const int c = CentreRowAny(t, slot, rows, used);
        if (c >= 0) { if (how != 0) *how = kInheritCentre; return c; }
    }
    for (size_t j = 0; j < rows.size(); ++j)
    {
        if (rows[j].owner != slot || used[j] != 0) continue;
        for (size_t k = 0; k < t.keys.size(); ++k)
            for (size_t m = 0; m < rows[j].keys.size(); ++m) if (TownKeysSame(t.keys[k], rows[j].keys[m]) != 0) { if (how != 0) *how = kInheritKey; return (int)j; }
    }
    if (oldRule != 0) return -1;
    const int c = CentreRowNoHand(t, slot, rows, used);
    if (c >= 0 && how != 0) *how = kInheritCentre;
    return c;
}
/* T-1391 B1: a row on file a said row took over by its handle although its centre moved past kTownSameRadius (the world server logs it) */
struct HandMove
{
    std::string name;
    unsigned id, into;   /* into: the outpost it stands in for (0 = none) */
    float oldX, oldZ, newX, newZ;
    HandMove() : id(0), into(0), oldX(0.0f), oldZ(0.0f), newX(0.0f), newZ(0.0f) {}
};
/* T-1047 step 5: the id a said row takes - the row on file it inherits (at >= 0, its id when it has one), else an outpost a reset
   carried for its owner (carried: kept-towns.txt) by the same rule whose id no row of the slot holds, else a new one (MintOutpostId) */
/* T-940: *anchor (when not 0; two floats x, z) = the fixed anchor the row takes with it - the inherited row's (at >= 0), the carried
   outpost's whose id it takes, else its own centre (a new outpost: its founding spot) */
inline unsigned SaidRowId(const TownRow& t, int slot, int at, const std::vector<TownRow>& old, const std::vector<TownRow>* carried,
                          std::vector<int>* carriedUsed, const std::set<unsigned>& holds, unsigned* next, float* anchor = 0)
{
    if (anchor != 0)
    {
        if (at >= 0) AnchorOf(old[(size_t)at], &anchor[0], &anchor[1]);
        else { anchor[0] = t.pos[0]; anchor[1] = t.pos[2]; }
    }
    if (at >= 0 && old[(size_t)at].id != 0) return old[(size_t)at].id;
    if (carried != 0)
    {
        if (carriedUsed->size() != carried->size()) carriedUsed->assign(carried->size(), 0);
        for (size_t j = 0; j < carried->size(); ++j) if ((*carried)[j].id == 0 || holds.count((*carried)[j].id) != 0) (*carriedUsed)[j] = 1;
        const int c = InheritRow(t, slot, *carried, *carriedUsed, 0, 1);   /* T-1391 B1 review: carried rows keep the old rule, never a handle */
        if (c >= 0)
        {
            (*carriedUsed)[(size_t)c] = 1;
            if (anchor != 0 && at < 0) AnchorOf((*carried)[(size_t)c], &anchor[0], &anchor[1]);   /* T-940: the carried outpost's anchor */
            return (*carried)[(size_t)c].id;
        }
    }
    return MintOutpostId(next);
}
/* T-1047 step 5: nextId (one past the highest id on file, NextOutpostId) mints the id of a said row that inherits no outpost (SaidRowId;
   0 = no minting: such a row keeps id 0); carried: the outposts a reset carried (kept-towns.txt), whose ids a row of their owner takes
   before a new one is minted. T-1158 step 6 (Lost Post): took (when not 0) gets one flag per row of *all as passed - 1 = a row of the
   slot a said row took over (at its centre or, failing that, by one of its keys); a row a said row only names a key of while taking
   over another is not taken. T-1391 B1: a said row takes over the row of its own handle first (every said row's handle before any
   key or centre, so a key a said row names cannot take another said town's row), else by a key, else a handle-less row at its
   centre (InheritRow's order; a said row with no handle: its centre at any row, else a key). T-1724: the row that takes a row over
   takes its stands-in-for mark (into) with it, and a marked row keeps the keys on file its SAY no longer names (its pieces stand in
   the other outpost now); a marked row is taken over by a handle or a key only when the said centre lies within the marked
   row's radius and its town is not one the player's loaded world has lost already (gone; MarkedRowNear); a row sent back to this game
   (sentBack) is taken over by the said town at its centre after the handles and before any key (SentBackRow). moved (when not 0) gets each
   row taken by its handle whose centre moved past kTownSameRadius */
inline void ReplaceSlotTowns(std::vector<TownRow>* all, int slot, const std::vector<TownRow>& said, int whole = 1, unsigned* nextId = 0,
                             const std::vector<TownRow>* carried = 0, std::vector<int>* took = 0, std::vector<HandMove>* moved = 0,
                             const std::set<unsigned>* gone = 0, const std::set<unsigned>* sentBack = 0)
{
    std::vector<TownRow> o, old;
    std::vector<size_t> oldAt;   /* old[j]'s place in *all */
    for (size_t i = 0; i < all->size(); ++i) { if ((*all)[i].owner != slot) o.push_back((*all)[i]); else { old.push_back((*all)[i]); oldAt.push_back(i); } }
    TownKeyFinder oldKeys;
    for (size_t j = 0; j < old.size(); ++j) for (size_t k = 0; k < old[j].keys.size(); ++k) oldKeys.Add(slot, old[j].keys[k], j);
    std::vector<int> used(old.size(), 0), carriedUsed;
    std::set<unsigned> holds;   /* T-1047 step 5: the ids the slot's rows hold now (a carried outpost's id is never taken twice) */
    for (size_t j = 0; j < old.size(); ++j) if (old[j].id != 0) holds.insert(old[j].id);
    if (moved != 0) moved->clear();
    const size_t nSaid = said.size() < kMaxTownsHeld ? said.size() : kMaxTownsHeld;
    std::vector<int> atOf(nSaid, -1), byHand(nSaid, 0);
    for (size_t i = 0; i < nSaid; ++i)
    {   /* T-1391 B1, pass 1: the owner game's own town handle */
        const int j = HandRow(said[i], slot, old, used, gone);
        if (j >= 0) { atOf[i] = j; byHand[i] = 1; used[(size_t)j] = 1; }
    }
    for (size_t i = 0; i < nSaid; ++i)
    {   /* T-1724: then the outposts sent back to this game, before any said town takes one of their rows by a key */
        const int j = atOf[i] < 0 ? SentBackRow(said[i], slot, old, used, sentBack) : -1;
        if (j >= 0) { atOf[i] = j; used[(size_t)j] = 1; }
    }
    for (size_t i = 0; i < nSaid; ++i)
    {   /* pass 2: a shared key, else a row with no handle on file at its centre; a said row with no handle: the old rule (its centre at
           any row, else a shared key) */
        if (atOf[i] >= 0) continue;
        const int noHand = HandKnown(said[i].hand) ? 0 : 1;
        int at = noHand != 0 ? CentreRowAny(said[i], slot, old, used, gone) : -1;
        for (size_t k = 0; k < said[i].keys.size() && at < 0; ++k)
        {
            size_t j = 0;
            if (oldKeys.Find(slot, said[i].keys[k], &j) == 0 || used[j] != 0) continue;
            if (MarkedRowNear(said[i], old[j], gone) == 0) continue;   /* T-1724 */
            at = (int)j;
        }
        if (at < 0 && noHand == 0) at = CentreRowNoHand(said[i], slot, old, used, gone);
        if (at >= 0) { atOf[i] = at; used[(size_t)at] = 1; }
    }
    size_t mine = 0;
    for (size_t i = 0; i < nSaid; ++i)
    {
        TownRow t = said[i];
        t.owner = slot;
        const int at = atOf[i];
        if (t.pub < 0 && at >= 0) t.pub = old[(size_t)at].pub;   /* an unread open-to-public mark keeps the one on file */
        if (!RadiusSaid(t.radius) && at >= 0) t.radius = old[(size_t)at].radius;   /* T-1440: an unsaid radius keeps the one on file */
        if (at >= 0 && byHand[i] != 0 && moved != 0 && TownStands(t.pos, old[(size_t)at]) == 0)
        {
            HandMove m;
            m.name = t.name; m.id = old[(size_t)at].id; m.into = old[(size_t)at].into;
            m.oldX = old[(size_t)at].pos[0]; m.oldZ = old[(size_t)at].pos[2]; m.newX = t.pos[0]; m.newZ = t.pos[2];
            moved->push_back(m);
        }
        float an[2] = { 0.0f, 0.0f };
        t.id = SaidRowId(t, slot, at, old, carried, &carriedUsed, holds, nextId, an);
        SetAnchor(&t, an[0], an[1]);   /* T-940: kept from the row it inherits, else its founding spot - never moved by the centre's drift */
        if (t.id != 0) holds.insert(t.id);
        if (at >= 0)
        {
            used[(size_t)at] = 1;
            t.into = old[(size_t)at].into;   /* T-1724 */
            if (t.cut != 0 || t.into != 0)
            {
                TownKeyFinder now;
                for (size_t k = 0; k < t.keys.size(); ++k) now.Add(slot, t.keys[k], k);
                const std::vector<std::string>& ok = old[(size_t)at].keys;
                for (size_t k = 0; k < ok.size() && t.keys.size() < kMaxTownKeys; ++k)
                    if (now.Find(slot, ok[k], 0) == 0) { now.Add(slot, ok[k], t.keys.size()); t.keys.push_back(ok[k]); }
            }
        }
        o.push_back(t);
        ++mine;
    }
    if (whole == 0)
        for (size_t j = 0; j < old.size(); ++j)
        {   /* T-1724: a marked row takes none of the slot's places */
            if (used[j] != 0 || (old[j].into == 0 && mine >= kMaxTownsHeld)) continue;
            o.push_back(old[j]);
            if (old[j].into == 0) ++mine;
        }
    if (took != 0)
    {
        took->assign(all->size(), 0);
        for (size_t j = 0; j < old.size(); ++j) if (used[j] != 0) (*took)[oldAt[j]] = 1;
    }
    all->swap(o);
}
struct KeptTownStats
{
    /* byKey: kept pieces a said key named; piecesLeft: kept pieces of a player no said key named (piecesLeftTown of them name a town in
       their area record); saidCut: said outposts whose key list was cut */
    int towns, keys, byKey, piecesLeft, piecesLeftTown, saidUnused, keysOver, saidCut;
    KeptTownStats() : towns(0), keys(0), byKey(0), piecesLeft(0), piecesLeftTown(0), saidUnused(0), keysOver(0), saidCut(0) {}
};
/* THE RESET'S MATCH: each kept piece of a player goes to the first said outpost of that player one of whose keys is the same piece
   (TownKeysSame); the said outposts come out each with the keys of its kept pieces (sorted, each once, at most kMaxTownKeys), and said
   outposts no kept piece went to are left out. A town handle never matches (a player town's handle as its game reads it is not the
   handle its pieces' area records hold), nor does distance: a piece no said key names (a bought house, a piece its game never said)
   gets no outpost here (NearOutpostsTake and OutpostsFromPieces come after it). */
inline void KeptTownsOf(const std::vector<TownRow>& said, const std::vector<zonekeep::KeptPiece>& pieces, std::vector<TownRow>* out, KeptTownStats* st)
{
    *st = KeptTownStats();
    std::vector<TownRow> rows(said);
    TownKeyFinder f;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        for (size_t k = 0; k < rows[i].keys.size(); ++k) f.Add(rows[i].owner, rows[i].keys[k], i);
        if (rows[i].cut != 0) ++st->saidCut;
        rows[i].keys.clear();
        rows[i].cut = 0;
    }
    for (size_t i = 0; i < pieces.size(); ++i)
    {
        const zonekeep::KeptPiece& p = pieces[i];
        if (p.ownerSlot < 0) continue;
        size_t at = 0;
        if (f.Find(p.ownerSlot, p.key, &at) == 0) { ++st->piecesLeft; if (p.hasTown != 0) ++st->piecesLeftTown; continue; }
        ++st->byKey;
        rows[at].keys.push_back(p.key);
    }
    out->clear();
    for (size_t i = 0; i < rows.size(); ++i)
    {
        TownRow t = rows[i];
        std::sort(t.keys.begin(), t.keys.end());
        t.keys.erase(std::unique(t.keys.begin(), t.keys.end()), t.keys.end());
        if (t.keys.empty()) { ++st->saidUnused; continue; }
        if (t.keys.size() > kMaxTownKeys) { st->keysOver += (int)(t.keys.size() - kMaxTownKeys); t.keys.resize(kMaxTownKeys); }
        if (!RowOk(t, kOpList)) { ++st->saidUnused; continue; }
        st->keys += (int)t.keys.size();
        ++st->towns;
        out->push_back(t);
    }
}
/* each kept piece's key -> its outpost's place in rows (the first outpost naming it) */
inline std::map<std::string, size_t> KeyIndex(const std::vector<TownRow>& rows)
{
    std::map<std::string, size_t> m;
    for (size_t i = 0; i < rows.size(); ++i) for (size_t k = 0; k < rows[i].keys.size(); ++k) m.insert(std::make_pair(rows[i].keys[k], i));
    return m;
}
/* THE LAY STEP for a kept piece of an outpost, before the piece is laid: the town this world already holds for it (still in the
   player-town list with the owner's faction), else one of the owner's standing at its centre, else a new one when founding is possible */
const int kStepNone = 0, kStepCached = 1, kStepStanding = 2, kStepFound = 3;
inline int TownLayStep(int cachedOk, int standing, int mayFound)
{
    if (cachedOk != 0) return kStepCached;
    if (standing != 0) return kStepStanding;
    return mayFound != 0 ? kStepFound : kStepNone;
}
/* owner 938: THE TEAM GATE of a kept outpost after a RESET WORLD - a game takes, founds or links a town for it only when its owner is
   this game's own player or a teammate on this game's copy of the team table (as a new outpost is shown only to teammates). Without a
   table yet the outpost WAITS (not settled: looked at again once the table comes); a non-teammate's outpost gets no town (its pieces
   are laid as they are) and is not settled either, so a later join gives it its town. ownFaction = the piece's faction is this game's
   own player's (an own outpost whatever the slots say); else mySlot < 0 or owner < 0: wait. */
const int kTeamGateTown = 0, kTeamGateWait = 1, kTeamGateNotMate = 2;
inline int KeptTownTeamGate(int owner, int mySlot, int ownFaction, int tableKnown, int sameTeam)
{
    if (ownFaction != 0) return kTeamGateTown;
    if (owner < 0 || mySlot < 0) return kTeamGateWait;
    if (owner == mySlot) return kTeamGateTown;
    if (tableKnown == 0) return kTeamGateWait;
    return sameTeam != 0 ? kTeamGateTown : kTeamGateNotMate;
}

/* THE GAME'S SIDE (build.cpp BdTownsSayTick, run only with the load finished): 1 = the walk of its town list was not cut - the engine
   fills that list inside the load, so no time has to pass; a walk that reached its cap may have left towns out */
inline int TownListWhole(int listed, int cap) { return (listed >= 0 && listed < cap) ? 1 : 0; }
/* THE GAME'S SIDE (build.cpp BdTownsLoadedTick): 1 = a look that found no piece at a kept outpost's key counts against that key - its
   area's buildings are loaded here (areaLoaded 1; 0 not, -1 not askable), that area's building records were laid on this load and link
   (recordsLaid) and no make of the key's piece still waits (makeWaits); else the piece may still come and the key stays open */
inline int KeyLookCounts(int areaLoaded, int recordsLaid, int makeWaits) { return (areaLoaded == 1 && recordsLaid != 0 && makeWaits == 0) ? 1 : 0; }
const int kEmptyWholeToClear = 3;   /* SAYs in a row on one link, each with no outposts and read whole, before a player's outposts on file are cleared */
/* the run of SAYs in a row with no outposts and the town list read whole, after one more SAY: any other SAY ends it (0); the world
   server keeps it per link and starts a new link at 0 */
inline int EmptyWholeRun(int run, size_t saidCount, int whole)
{
    if (saidCount != 0 || whole == 0) return 0;
    return run < kEmptyWholeToClear ? run + 1 : kEmptyWholeToClear;
}
/* A SAY WITH NO OUTPOSTS while `slot` has rows on file is not taken (1 = ignore it: a game whose town list is not read yet or is still
   loading says none) until it is the kEmptyWholeToClear-th of a run (emptyWholeRun, EmptyWholeRun); then, or with outposts, it is
   taken (ReplaceSlotTowns), so a player who gave up every outpost clears them */
inline int EmptySayIgnored(const std::vector<TownRow>& all, int slot, size_t saidCount, int emptyWholeRun = 0)
{
    if (saidCount != 0 || emptyWholeRun >= kEmptyWholeToClear) return 0;
    for (size_t i = 0; i < all.size(); ++i) if (all[i].owner == slot) return 1;
    return 0;
}
/* THE SAID OUTPOSTS A RESET MATCHES AGAINST: player-towns.txt's rows, then for each owner with no row there, that owner's outposts the
   world's own earlier reset carried (oldKept, its kept-towns.txt), with their keys (at most kMaxTownsHeld an owner).
   *added = the rows taken from oldKept. */
inline std::vector<TownRow> SaidWithCarried(const std::vector<TownRow>& said, const std::vector<TownRow>& oldKept, int* added)
{
    std::vector<TownRow> o(said);
    std::set<int> saidOwners;
    for (size_t i = 0; i < said.size(); ++i) saidOwners.insert(said[i].owner);
    std::map<int, size_t> per;
    int n = 0;
    for (size_t i = 0; i < oldKept.size(); ++i)
    {
        const TownRow& t = oldKept[i];
        if (t.owner < 0 || saidOwners.count(t.owner) != 0 || per[t.owner] >= kMaxTownsHeld) continue;
        TownRow c(t);
        if (!RowOk(c, kOpList)) continue;
        o.push_back(c);
        ++per[t.owner];
        ++n;
    }
    if (added != 0) *added = n;
    return o;
}
struct CarryStats
{
    int keys, joined, rows, over;   /* keys carried on; old outposts joined to an outpost matched now; carried as they were; keys past kMaxTownKeys */
    CarryStats() : keys(0), joined(0), rows(0), over(0) {}
};
/* AFTER THE MATCH (KeptTownsOf wrote out): each outpost the world's earlier reset carried (oldKept) carries on the kept pieces of its
   own owner its keys name (TownKeysSame; the piece's own key is written) that no outpost in out names - an absent player's outpost
   and its unfinished carried pieces survive a second reset. They join the outpost of out of the same owner with the same handle (an
   old outpost with no handle - one made from kept pieces - joins by its centre alone) or standing at its centre (TownStands), else the old outpost is added to out as it was, with those keys. A key is never named twice. */
inline void CarryKeptKeys(const std::vector<TownRow>& oldKept, const std::vector<zonekeep::KeptPiece>& pieces, std::vector<TownRow>* out, CarryStats* st)
{
    *st = CarryStats();
    TownKeyFinder piecesOf;
    for (size_t i = 0; i < pieces.size(); ++i) if (pieces[i].ownerSlot >= 0) piecesOf.Add(pieces[i].ownerSlot, pieces[i].key, i);
    std::set<std::string> taken;
    for (size_t i = 0; i < out->size(); ++i) for (size_t k = 0; k < (*out)[i].keys.size(); ++k) taken.insert((*out)[i].keys[k]);
    for (size_t i = 0; i < oldKept.size(); ++i)
    {
        const TownRow& o = oldKept[i];
        std::vector<std::string> carry;
        for (size_t k = 0; k < o.keys.size(); ++k)
        {
            size_t pi = 0;
            if (piecesOf.Find(o.owner, o.keys[k], &pi) == 0) continue;
            const std::string& pk = pieces[pi].key;
            if (taken.count(pk) != 0) continue;
            carry.push_back(pk);
            taken.insert(pk);
        }
        if (carry.empty()) continue;
        int at = -1;
        for (size_t j = 0; j < out->size() && at < 0; ++j)
            if ((*out)[j].owner == o.owner && ((HandKnown(o.hand) && HandSame((*out)[j].hand, o.hand)) || TownStands(o.pos, (*out)[j]) != 0)) at = (int)j;
        if (at >= 0) ++st->joined;
        else
        {
            TownRow t(o);
            t.keys.clear();
            t.cut = 0;
            out->push_back(t);
            at = (int)out->size() - 1;
            ++st->rows;
        }
        TownRow& t = (*out)[(size_t)at];
        for (size_t k = 0; k < carry.size(); ++k)
        {
            if (t.keys.size() >= kMaxTownKeys) { ++st->over; continue; }
            t.keys.push_back(carry[k]);
            ++st->keys;
        }
        std::sort(t.keys.begin(), t.keys.end());
    }
}
/* the keys the outposts in out name */
inline std::set<std::string> OutpostKeys(const std::vector<TownRow>& out)
{
    std::set<std::string> s;
    for (size_t i = 0; i < out.size(); ++i) for (size_t k = 0; k < out[i].keys.size(); ++k) s.insert(out[i].keys[k]);
    return s;
}
inline float DistSqXZ(const float* a, const float* b) { const float dx = a[0] - b[0], dz = a[2] - b[2]; return dx * dx + dz * dz; }
/* THE WORLD TOWNS A RESET SPARES: the towns buildings no player owns name (named: zonekeep::KeepStats::worldTowns over every area
   record read), less every town a player's game said it holds (said, by its handle) - a player's own outpost is never one */
inline std::set<std::string> WorldTownsOf(const std::set<std::string>& named, const std::vector<TownRow>& said)
{
    std::set<std::string> s(named);
    for (size_t i = 0; i < said.size(); ++i) if (HandKnown(said[i].hand)) s.erase(zonekeep::TownHandText(said[i].hand));
    return s;
}
/* each kept piece's key -> its place in pieces (the first piece with that key) */
inline std::map<std::string, size_t> PieceIndex(const std::vector<zonekeep::KeptPiece>& pieces)
{
    std::map<std::string, size_t> m;
    for (size_t i = 0; i < pieces.size(); ++i) m.insert(std::make_pair(pieces[i].key, i));
    return m;
}
/* 1 = a kept piece stands in a world town: its row says so itself (inTown, a row made from a piece record), or its area record names one
   of worldTowns (WorldTownsOf), or it is furniture whose
   building (a kept piece, found through byKey) names it - a bought house and the furniture in it. Furniture takes its host's town
   only: the engine copies the host's handle words into furniture as it is made, so after the host is linked to an outpost the
   furniture's own words can still name the old town. */
inline int InWorldTown(const zonekeep::KeptPiece& k, const std::vector<zonekeep::KeptPiece>& pieces, const std::map<std::string, size_t>& byKey,
                       const std::set<std::string>& worldTowns)
{
    if (k.hostKey.empty() && k.inTown != 0) return 1;
    if (k.hostKey.empty()) return (k.hasTown != 0 && worldTowns.count(zonekeep::TownHandText(k.townHand)) != 0) ? 1 : 0;
    const std::map<std::string, size_t>::const_iterator h = byKey.find(k.hostKey);
    if (h == byKey.end()) return 0;
    const zonekeep::KeptPiece& b = pieces[h->second];
    return (b.inTown != 0 || (b.hasTown != 0 && worldTowns.count(zonekeep::TownHandText(b.townHand)) != 0)) ? 1 : 0;
}
/* kept pieces' places in pieces, ordered by their keys */
struct PieceKeyLess
{
    const std::vector<zonekeep::KeptPiece>* p;
    explicit PieceKeyLess(const std::vector<zonekeep::KeptPiece>* v) : p(v) {}
    bool operator()(size_t a, size_t b) const { return (*p)[a].key < (*p)[b].key; }
};
struct NearStats
{
    int took;   /* kept pieces no key named taken by their owner's nearest said outpost within kOutpostTakeRadius of its centre */
    int rows;   /* said outposts no kept piece went to by key, carried for the pieces they took here */
    int over;   /* pieces past kMaxTownKeys of the outpost that reached them: left to OutpostsFromPieces (overKeys) */
    std::set<std::string> overKeys;   /* those pieces' keys */
    NearStats() : took(0), rows(0), over(0) {}
};
/* AFTER THE MATCH AND THE CARRY (KeptTownsOf, CarryKeptKeys wrote out): each kept piece of a player that no outpost in out names and
   that stands within kOutpostTakeRadius (x, z) of the centre of a said outpost of its own owner goes to the nearest such outpost -
   whether its key list is empty (its game said it while none of its buildings were loaded there), cut, or whole (a piece built after
   the last say, or one an older reset gave a world town's outpost). A said outpost not in out (no kept piece went to it by key) is
   added to out, with no keys of its own, when it takes a piece here. Another owner's piece and a piece in a world town (InWorldTown)
   are never taken; a piece past its outpost's kMaxTownKeys is left to OutpostsFromPieces (st->overKeys). */
inline void NearOutpostsTake(const std::vector<TownRow>& said, const std::vector<zonekeep::KeptPiece>& pieces, const std::set<std::string>& worldTowns,
                             std::vector<TownRow>* out, NearStats* st)
{
    *st = NearStats();
    std::set<std::string> taken = OutpostKeys(*out);
    const std::map<std::string, size_t> byKey = PieceIndex(pieces);
    std::vector<int> at(said.size(), -2);   /* -2: takes nothing here; -1: takes, not in out yet; else its place in out */
    for (size_t i = 0; i < said.size(); ++i)
    {
        const TownRow& s = said[i];
        if (s.owner < 0 || s.owner > kOwnerMax) continue;
        at[i] = -1;
        for (size_t j = 0; j < out->size() && at[i] < 0; ++j)
        {
            const TownRow& o = (*out)[j];
            if (o.owner == s.owner && o.name == s.name && HandSame(o.hand, s.hand) && o.pos[0] == s.pos[0] && o.pos[1] == s.pos[1] && o.pos[2] == s.pos[2]) at[i] = (int)j;
        }
    }
    std::set<size_t> grown;
    for (size_t p = 0; p < pieces.size(); ++p)
    {
        const zonekeep::KeptPiece& k = pieces[p];
        if (k.ownerSlot < 0 || taken.count(k.key) != 0 || !keptwire::TextOk(k.key, keptwire::kKeyMax, false)) continue;
        if (InWorldTown(k, pieces, byKey, worldTowns) != 0) continue;
        int best = -1;
        float bestD = 0.0f;
        for (size_t i = 0; i < said.size(); ++i)
        {
            if (at[i] == -2 || said[i].owner != k.ownerSlot || keptwire::NearXZ(k.pos[0], k.pos[2], said[i].pos[0], said[i].pos[2], kOutpostTakeRadius) == 0) continue;
            const float d = DistSqXZ(k.pos, said[i].pos);
            if (best < 0 || d < bestD) { best = (int)i; bestD = d; }
        }
        if (best < 0) continue;
        const size_t b = (size_t)best;
        if (at[b] == -1)
        {
            TownRow t(said[b]);
            t.keys.clear();
            t.cut = 0;
            if (!RowOk(t, kOpList)) { at[b] = -2; continue; }
            out->push_back(t);
            at[b] = (int)out->size() - 1;
            ++st->rows;
        }
        TownRow& t = (*out)[(size_t)at[b]];
        if (t.keys.size() >= kMaxTownKeys) { ++st->over; st->overKeys.insert(k.key); continue; }
        t.keys.push_back(k.key);
        taken.insert(k.key);
        grown.insert((size_t)at[b]);
        ++st->took;
    }
    for (std::set<size_t>::const_iterator g = grown.begin(); g != grown.end(); ++g) std::sort((*out)[*g].keys.begin(), (*out)[*g].keys.end());
}
struct MadeStats
{
    int pieces;      /* kept pieces in the outposts made */
    int nearOther;   /* kept pieces no outpost names within kOutpostTakeRadius of an outpost of their owner that did not take them: no outpost */
    int split;       /* outposts made past the first of one group: a group of more than kMaxTownKeys pieces goes on in a further outpost */
    int refused;     /* pieces whose owner slot or key a LIST row cannot carry: no outpost */
    int worldTown;   /* kept pieces no outpost names in a world town (InWorldTown): no outpost, as the game left them */
    std::vector<size_t> made;   /* the made outposts' places in out */
    MadeStats() : pieces(0), nearOther(0), split(0), refused(0), worldTown(0) {}
};
/* one group of kept pieces OutpostsFromPieces makes outposts from: its owner, the town its pieces name (hasTown, hand), its pieces */
struct MadeGroup
{
    int owner, hasTown;
    int hand[5];
    std::vector<size_t> m;
    MadeGroup() : owner(-1), hasTown(0) { for (int i = 0; i < 5; ++i) hand[i] = 0; }
};
/* LAST: the kept pieces of a player that no outpost in out names, that stand in no world town (InWorldTown) and that stand within
   kOutpostTakeRadius of no outpost of their owner (said, or in out; a piece NearOutpostsTake left past an outpost's kMaxTownKeys,
   nearLeft, is not held back by that) get outposts made from them - for an owner whose game never said the outpost, or said it while
   its buildings were far away. The pieces go in key order, those whose area record names a town first, then the rest. A piece joins
   every group of its owner with a member within kOutpostTakeRadius of it - naming a town, only groups of that town; naming none, the
   group of its nearest such member and each other one whose town agrees with it - and the groups it joins become one, so a base strung
   out in a line is one group whatever order its pieces come in. Each group gives one outpost added to out per kMaxTownKeys of its
   pieces (in key order): its owner, no name, no handle, the mean of those pieces' positions as its centre, their keys sorted. */
inline void OutpostsFromPieces(const std::vector<TownRow>& said, const std::vector<zonekeep::KeptPiece>& pieces, const std::set<std::string>& worldTowns,
                               const std::set<std::string>& nearLeft, std::vector<TownRow>* out, MadeStats* st)
{
    *st = MadeStats();
    const std::set<std::string> taken = OutpostKeys(*out);
    const std::map<std::string, size_t> byKey = PieceIndex(pieces);
    std::vector<size_t> withTown, noTown;
    std::set<std::string> seen;
    for (size_t p = 0; p < pieces.size(); ++p)
    {
        const zonekeep::KeptPiece& k = pieces[p];
        if (k.ownerSlot < 0 || taken.count(k.key) != 0) continue;
        if (k.ownerSlot > kOwnerMax || !keptwire::TextOk(k.key, keptwire::kKeyMax, false)) { ++st->refused; continue; }
        if (!seen.insert(k.key).second) continue;
        if (InWorldTown(k, pieces, byKey, worldTowns) != 0) { ++st->worldTown; continue; }
        if (nearLeft.count(k.key) == 0)
        {
            int inReach = 0;
            for (size_t i = 0; i < said.size() && inReach == 0; ++i)
                if (said[i].owner == k.ownerSlot && keptwire::NearXZ(k.pos[0], k.pos[2], said[i].pos[0], said[i].pos[2], kOutpostTakeRadius) != 0) inReach = 1;
            for (size_t i = 0; i < out->size() && inReach == 0; ++i)
                if ((*out)[i].owner == k.ownerSlot && keptwire::NearXZ(k.pos[0], k.pos[2], (*out)[i].pos[0], (*out)[i].pos[2], kOutpostTakeRadius) != 0) inReach = 1;
            if (inReach != 0) { ++st->nearOther; continue; }
        }
        if (k.hasTown != 0) withTown.push_back(p); else noTown.push_back(p);
    }
    const PieceKeyLess byKeyText(&pieces);
    std::sort(withTown.begin(), withTown.end(), byKeyText);
    std::sort(noTown.begin(), noTown.end(), byKeyText);
    std::vector<MadeGroup> gs;   /* a group joined into another is left with no pieces */
    for (int pass = 0; pass < 2; ++pass)
    {
        const std::vector<size_t>& list = (pass == 0) ? withTown : noTown;
        for (size_t n = 0; n < list.size(); ++n)
        {
            const size_t pi = list[n];
            const zonekeep::KeptPiece& k = pieces[pi];
            std::vector<size_t> reach;   /* the groups with a member within kOutpostTakeRadius */
            int anchor = -1;
            float anchorD = 0.0f;
            for (size_t j = 0; j < gs.size(); ++j)
            {
                const MadeGroup& g = gs[j];
                if (g.m.empty() || g.owner != k.ownerSlot) continue;
                if (k.hasTown != 0 && (g.hasTown == 0 || !HandSame(g.hand, k.townHand))) continue;
                float d = -1.0f;
                for (size_t q = 0; q < g.m.size(); ++q)
                {
                    const zonekeep::KeptPiece& a = pieces[g.m[q]];
                    if (keptwire::NearXZ(k.pos[0], k.pos[2], a.pos[0], a.pos[2], kOutpostTakeRadius) == 0) continue;
                    const float e = DistSqXZ(k.pos, a.pos);
                    if (d < 0.0f || e < d) d = e;
                }
                if (d < 0.0f) continue;
                reach.push_back(j);
                if (anchor < 0 || d < anchorD) { anchor = (int)j; anchorD = d; }
            }
            if (anchor < 0)
            {
                MadeGroup g;
                g.owner = k.ownerSlot; g.hasTown = k.hasTown;
                for (int i = 0; i < 5; ++i) g.hand[i] = k.townHand[i];
                g.m.push_back(pi);
                gs.push_back(g);
                continue;
            }
            int hasTown = gs[(size_t)anchor].hasTown;
            int hand[5];
            for (int i = 0; i < 5; ++i) hand[i] = gs[(size_t)anchor].hand[i];
            std::vector<size_t> join(1, (size_t)anchor);
            for (size_t q = 0; q < reach.size(); ++q)
            {
                const MadeGroup& g = gs[reach[q]];
                if ((int)reach[q] == anchor) continue;
                if (g.hasTown != 0 && hasTown != 0 && !HandSame(g.hand, hand)) continue;
                if (g.hasTown != 0 && hasTown == 0) { hasTown = 1; for (int i = 0; i < 5; ++i) hand[i] = g.hand[i]; }
                join.push_back(reach[q]);
            }
            std::sort(join.begin(), join.end());
            MadeGroup& into = gs[join[0]];
            into.hasTown = hasTown;
            for (int i = 0; i < 5; ++i) into.hand[i] = hand[i];
            for (size_t q = 1; q < join.size(); ++q)
            {
                MadeGroup& from = gs[join[q]];
                into.m.insert(into.m.end(), from.m.begin(), from.m.end());
                from.m.clear();
            }
            into.m.push_back(pi);
        }
    }
    for (size_t j = 0; j < gs.size(); ++j)
    {
        std::vector<size_t> m(gs[j].m);
        if (m.empty()) continue;
        std::sort(m.begin(), m.end(), byKeyText);
        for (size_t from = 0; from < m.size(); from += kMaxTownKeys)
        {
            const size_t to = (m.size() - from > kMaxTownKeys) ? from + kMaxTownKeys : m.size();
            TownRow t;
            t.owner = gs[j].owner;
            double sx = 0.0, sy = 0.0, sz = 0.0;
            for (size_t n = from; n < to; ++n)
            {
                const zonekeep::KeptPiece& k = pieces[m[n]];
                sx += k.pos[0]; sy += k.pos[1]; sz += k.pos[2];
                t.keys.push_back(k.key);
            }
            const double c = (double)(to - from);
            t.pos[0] = (float)(sx / c); t.pos[1] = (float)(sy / c); t.pos[2] = (float)(sz / c);
            std::sort(t.keys.begin(), t.keys.end());
            if (!RowOk(t, kOpList)) { st->refused += (int)(to - from); continue; }
            out->push_back(t);
            st->made.push_back(out->size() - 1);
            st->pieces += (int)(to - from);
            if (from > 0) ++st->split;
        }
    }
}

/* ---- THE TOWN A KEPT OUTPOST TAKES ON A GAME - BY ITS PIECES' OWN TOWN LINKS FIRST, NEVER BY DISTANCE ALONE ----
   A kept row's centre is a snapshot from the reset and a player town's centre moves during a session (hundreds of units), so the
   town is chosen in this order (KeptTownChoose): (1) of the live towns of the owner's faction at least one of the row's LOADED keyed
   pieces links to (their own town words, Building +0x1D8), the one the most of the owner's loaded top-level pieces within the row's
   reach link to, keyed or not (OwnedInReach; whichever kept row holds it - two rows may share one town) - the town holding the base's other buildings wins over a town holding more of the keyed ones (LinksMajority, MajorityBetter:
   a tie to the more keyed pieces, then the town with the row's handle, then the nearer centre, then the earlier in the list); (2) the
   town this world already holds for the outpost; (3) the nearest live town of the owner's faction within ChooseRadius of the row's
   centre - the largest of that town's own radius (vt+0x2A0, the radius the engine's duplicate-town cleanup 0x929FB0 measures with),
   the farthest loaded keyed piece's distance plus kTownCoverMargin, and kTownSameRadius; a town held for another kept row
   (CandOpen 0) is taken by this step only when no other town stands within its radius (the two rows then share it). A town is
   founded only when none of the three holds - so never beside a live own town, whichever row holds it - and never while the choice
   is unsure (refused, looked at again later): the links or the town list could not all be read, a town's own radius did not read
   (RadiusRead), or no town of the faction stands while keyed pieces of the row are loaded. */
struct TownCand
{
    int hand[5];     /* the live town's handle words (Town+0x60) */
    float pos[3];    /* its centre */
    float radius;    /* its own radius (vt+0x2A0); below 0 or not finite = not read (RadiusRead) */
    int links;       /* the row's loaded keyed pieces whose own town words are this town's */
    int owned;       /* the owner faction's loaded top-level pieces within the row's reach, keyed or not, whose own town words are this town's (OwnedInReach) */
    int cached;      /* 1 = the town this world already holds for the row */
    int otherRow;    /* 1 = the town this world holds for ANOTHER kept row */
    TownCand() : radius(0.0f), links(0), owned(0), cached(0), otherRow(0) { for (int i = 0; i < 5; ++i) hand[i] = 0; pos[0] = pos[1] = pos[2] = 0.0f; }
};
const float kTownCoverMargin = 250.0f;   /* Guess: past the farthest loaded keyed piece, a town centre this much farther still covers the base */
const int kChoseNone = 0, kChoseLinks = 1, kChoseCache = 2, kChoseRadius = 3, kChoseFound = 4, kChoseRefused = 5;
/* the radius town c must stand within of the row's centre to be taken (coverR: the farthest loaded keyed piece + margin, 0 = none) */
inline float ChooseRadius(const TownCand& c, float coverR)
{
    float r = kTownSameRadius;
    if (c.radius == c.radius && c.radius < 1.0e7f && c.radius > r) r = c.radius;
    if (coverR == coverR && coverR < 1.0e7f && coverR > r) r = coverR;
    return r;
}
/* 1 = a wins a links tie with b: the town with the row's handle, else the nearer centre */
inline int TieBetter(const TownCand& a, const TownCand& b, const TownRow& row)
{
    if (HandKnown(row.hand))
    {
        const int ah = HandSame(a.hand, row.hand) ? 1 : 0, bh = HandSame(b.hand, row.hand) ? 1 : 0;
        if (ah != bh) return ah;
    }
    return DistSqXZ(a.pos, row.pos) < DistSqXZ(b.pos, row.pos) ? 1 : 0;
}
/* 1 = town c is open to the row: it is not the town held for another kept row, unless it is also the one held for this row. An
   open town is taken by the radius step before a town held for another row and may be counted as the row's duplicate; the links
   step takes a town whichever row holds it */
inline int CandOpen(const TownCand& c) { return (c.otherRow == 0 || c.cached != 0) ? 1 : 0; }
/* 1 = a beats b for the majority: more of the owner's loaded top-level pieces link to it, then more of the row's loaded keyed
   pieces, then TieBetter */
inline int MajorityBetter(const TownCand& a, const TownCand& b, const TownRow& row)
{
    if (a.owned != b.owned) return a.owned > b.owned ? 1 : 0;
    if (a.links != b.links) return a.links > b.links ? 1 : 0;
    return TieBetter(a, b, row);
}
/* the kept town by its pieces' links (-1 = no loaded keyed piece of the row links to a candidate): of the towns at least one loaded
   keyed piece of the row links to, whichever kept row holds them (two rows may share one town), the MajorityBetter one - a big town
   nearby wins only by the owner's pieces within this row's reach (OwnedInReach); also the duplicate repair's kept town */
inline int LinksMajority(const std::vector<TownCand>& c, const TownRow& row)
{
    int best = -1;
    for (size_t i = 0; i < c.size(); ++i)
    {
        if (c[i].links <= 0) continue;   /* no keyed piece of this row links to it */
        if (best < 0 || MajorityBetter(c[i], c[(size_t)best], row) != 0) best = (int)i;
    }
    return best;
}
/* 1 = a town's own radius read: 0 or more and finite */
inline int RadiusRead(float r) { return (r == r && r >= 0.0f && r <= 3.0e38f) ? 1 : 0; }
/* THE CHOICE: kChoseLinks / kChoseCache / kChoseRadius with *pick the town; kChoseFound (found one now), kChoseRefused (none holds
   but the choice is unsure: no founding now), kChoseNone (founding not possible) with *pick -1. Unsure only when something did not
   read: `unsure` (the links or the town list did not all read) or a candidate's own radius did not read (RadiusRead). A town list
   read whole that holds no town for the row is SURE - right after a keep reset no own town stands and the row's pieces are loaded,
   and the outpost is founded (T-937 fold 5, run T1507). The radius step takes the nearest open town (CandOpen) within its ChooseRadius of the row's centre;
   if none, the nearest town held for another kept row within its OWN radius (kChoseRadius: the two rows share it) - only when the
   choice is sure, else kChoseRefused; only when neither stands within its radius is the result Found, Refused or None */
inline int KeptTownChoose(const std::vector<TownCand>& c, const TownRow& row, float coverR, int unsure, int mayFound, int* pick)
{
    *pick = -1;
    const int m = LinksMajority(c, row);
    if (m >= 0) { *pick = m; return kChoseLinks; }
    for (size_t i = 0; i < c.size(); ++i) if (c[i].cached != 0) { *pick = (int)i; return kChoseCache; }
    int sure = (unsure == 0) ? 1 : 0;   /* the town list and the links read whole: no town of them holding the row means none does */
    float best = 0.0f, heldD2 = 0.0f;
    int held = -1;   /* the nearest town held for another kept row within its radius */
    for (size_t i = 0; i < c.size(); ++i)
    {
        if (RadiusRead(c[i].radius) == 0) sure = 0;   /* its own radius may reach the row's centre */
        const float r = ChooseRadius(c[i], coverR), d2 = DistSqXZ(c[i].pos, row.pos);
        if (CandOpen(c[i]) == 0)
        {   /* another kept row's town: taken below only when no open town stands within its radius and every town read */
            const float rh = ChooseRadius(c[i], 0.0f);   /* its own radius only (the engine refuses a second town that close), never the reach */
            if (d2 <= rh * rh && (held < 0 || d2 < heldD2)) { held = (int)i; heldD2 = d2; }
            continue;
        }
        if (d2 <= r * r && (*pick < 0 || d2 < best)) { *pick = (int)i; best = d2; }
    }
    if (*pick < 0 && held >= 0)
    {   /* no open town within its radius: the nearest town another kept row holds within its OWN radius - shared only when every
           town read (an unread one may be this row's own town) */
        if (sure == 0) return kChoseRefused;
        *pick = held;
    }
    if (*pick >= 0) return kChoseRadius;
    if (sure == 0) return kChoseRefused;
    return mayFound != 0 ? kChoseFound : kChoseNone;
}
/* 1 = the choice is to found (kChoseFound) and its links came from a walk made before this call (walksNow == walksBefore: no walk
   ran during it): the caller walks once more and chooses again before founding. Every other choice (links, cache, radius, refused,
   none) is used as made, from the walk on hand (up to kTownLookMs old) */
inline int ChooseAgain(int how, long long walksBefore, long long walksNow) { return (how == kChoseFound && walksNow == walksBefore) ? 1 : 0; }
/* 1 = the walk again did not run whole (the candidates did not read, no walk was made, or it stopped part way): the choice is unsure */
inline int RewalkUnsure(int candsRead, long long walksBefore, long long walksNow, int tallyOk) { return (candsRead == 0 || walksNow == walksBefore || tallyOk == 0) ? 1 : 0; }
/* the row's loaded keyed pieces counted per town handle words */
struct HandCount { int hand[5]; int n; };
inline void HandCountAdd(std::vector<HandCount>* v, const int* h)
{
    for (size_t i = 0; i < v->size(); ++i) if (HandSame((*v)[i].hand, h)) { ++(*v)[i].n; return; }
    HandCount c;
    for (int i = 0; i < 5; ++i) c.hand[i] = h[i];
    c.n = 1;
    v->push_back(c);
}
inline int HandCountOf(const std::vector<HandCount>& v, const int* h)
{
    for (size_t i = 0; i < v.size(); ++i) if (HandSame(v[i].hand, h)) return v[i].n;
    return 0;
}
/* a loaded top-level piece of a row owner's faction: its own town words and its spot */
struct OwnPiece { int hand[5]; float pos[3]; };
/* the pieces of pcs within the row's reach - reachD (its farthest loaded keyed piece from its centre) plus kTownCoverMargin - counted
   per town into *out (cleared first): a big town nearby, e.g. the player's main base, counts only its pieces in the outpost's reach */
inline void OwnedInReach(const std::vector<OwnPiece>& pcs, const TownRow& row, float reachD, std::vector<HandCount>* out)
{
    out->clear();
    const float r = reachD + kTownCoverMargin;
    if (!(r >= 0.0f) || r > 3.0e38f) return;
    for (size_t i = 0; i < pcs.size(); ++i) if (DistSqXZ(pcs[i].pos, row.pos) <= r * r) HandCountAdd(out, pcs[i].hand);
}
/* WHICH PIECE MAY BE RELINKED into the chosen town. linkKind: what its own town words name - kLinkNone (no live town: none, a dead or
   taken-down town, the wilderness), kLinkOtherLive (another live town: a world town, e.g. a bought house's), kLinkOwnLive (a live town
   of the row owner's faction); -1 = not read. Relinked only a piece of the row owner's faction whose key is on the row and whose link
   names no live town - or, for a piece this game just made for the row (madeHere: the engine gave it a town of its own choosing),
   no live town of the owner's faction. A piece in a live own town is left to the duplicate repair. */
const int kLinkNone = 0, kLinkOtherLive = 1, kLinkOwnLive = 2;
const int kRelinkAlready = 0, kRelinkYes = 1, kRelinkSkipLive = 2, kRelinkSkipNotOwn = 3, kRelinkUnread = 4;
inline int RelinkVerdict(int sameAsChosen, int linkKind, int ownerIsRowFaction, int keyOnOwnRow, int madeHere)
{
    if (sameAsChosen != 0) return kRelinkAlready;
    if (linkKind < 0) return kRelinkUnread;
    if (ownerIsRowFaction == 0 || keyOnOwnRow == 0) return kRelinkSkipNotOwn;
    if (linkKind == kLinkOwnLive) return kRelinkSkipLive;
    if (linkKind == kLinkOtherLive && madeHere == 0) return kRelinkSkipLive;
    return kRelinkYes;
}
/* THE DUPLICATE REPAIR: the towns other than the kept one (LinksMajority) holding loaded keyed pieces of the row, never a town held
   only for another kept row (CandOpen). A town held for this row and another may be one: this row's pieces in it are moved into the
   kept town, but it is never removed while any kept row holds it (BdKtDupRemove: kRemoveChosen) and the other row's pieces stay */
inline int IsDuplicate(const std::vector<TownCand>& c, size_t i, int keep) { return ((int)i != keep && c[i].links > 0 && CandOpen(c[i]) != 0) ? 1 : 0; }
inline int DuplicateCount(const std::vector<TownCand>& c, int keep)
{
    int k = 0;
    for (size_t i = 0; i < c.size(); ++i) if (IsDuplicate(c, i, keep) != 0) ++k;
    return k;
}
/* a duplicate is removed (kRemoveYes) only when it is no kept outpost's chosen town, the loaded pieces and waiting placements were all
   read and none names it, every area of the row's keys is loaded, every area around it is loaded (aroundLoaded: 1 = every area
   overlapping the DupAroundHalf square around its centre is loaded here, 0 = one is not, -1 = its own radius did not read) - a piece
   of it in an area not loaded is not seen and would keep a dead link - its model-piece store is empty (baseshow::StoreKeep) and the
   engine's TownDestroy is in the address table; else the first reason it is held */
const int kRemoveYes = 0, kRemoveUnread = 1, kRemoveLinked = 2, kRemoveStore = 3, kRemoveNoCall = 4, kRemoveChosen = 5, kRemoveAreaOut = 6,
          kRemoveAroundOut = 7, kRemoveNoRadius = 8;
const float kDupAroundMin = 250.0f;   /* Guess: the least reach of a duplicate town past its centre, before the kept pieces' reach */
/* the half-size of the square around a duplicate's centre whose areas must all be loaded before it is removed: the larger of its own
   radius and kDupAroundMin, plus farD (the farthest of the row's keyed pieces from that centre); -1 = its radius did not read */
inline float DupAroundHalf(float radius, float farD)
{
    if (RadiusRead(radius) == 0) return -1.0f;
    float h = radius > kDupAroundMin ? radius : kDupAroundMin;
    if (farD == farD && farD > 0.0f && farD <= 3.0e38f) h += farD;
    return h;
}
inline int DuplicateRemoveStep(int unread, int linked, int storeKeep, int chosenTown, int areasLoaded, int aroundLoaded, int canDestroy)
{
    if (chosenTown != 0) return kRemoveChosen;
    if (unread != 0) return kRemoveUnread;
    if (areasLoaded == 0) return kRemoveAreaOut;
    if (aroundLoaded < 0) return kRemoveNoRadius;
    if (aroundLoaded == 0) return kRemoveAroundOut;
    if (linked != 0) return kRemoveLinked;
    if (storeKeep != 0) return kRemoveStore;
    return canDestroy != 0 ? kRemoveYes : kRemoveNoCall;
}
/* one duplicate waiting for removal; BdKtRepairStep steps EVERY waiting duplicate at each look (each kPendTry one is tried for
   removal that look, BdKtDupRemove): kPendGone (no town has its handle words now, or its row is gone: dropped), kPendDead (the town
   still stands on the list but is dead, state 8 - the game removed it: dropped, not removed again), kPendTry */
const int kPendTry = 0, kPendGone = 1, kPendDead = 2;
inline int PendingStep(int standing, int dead, int rowOk)
{
    if (standing == 0) return kPendGone;
    if (dead != 0) return kPendDead;
    return rowOk != 0 ? kPendTry : kPendGone;
}

/* ---- T-1158 step 6 (owner 1272: crash-safe towns on hosted worlds too): AN OUTPOST IS NOT LOST WITH A GAME THAT DIED BEFORE IT SAVED ----
   A player founds an outpost and builds in it; the world server holds the outpost's row (player-towns.txt, with its outpost id) and
   every piece's record, and each record names its outpost by that id (piecerec.h PieceTownOf). The game is killed before Kenshi saves:
   on reload its save has no such town, the pieces are rebuilt from their records with no town, and the game's first whole SAY leaves
   the outpost out - which would let the row go. Instead, a row of the slot no said row took over (ReplaceSlotTowns) is KEPT while its
   outpost id still has live pieces of that player (OutpostPieces: the world server's registry, fed by every stored piece record, a
   removal mark too), and sent back to that game on the LIST it already reads (ListWithOwn), so the game takes or founds the town at the
   row's centre and its rebuilt pieces are linked to it. A row whose id has no live piece of its player left is let go as before (the
   player really gave it up, or removed every building). No distance enters the decision (07-bug-classes.md "matched by distance"): a
   piece counts for an outpost only when its own record names that outpost's id; a record with no id yet counts for none. One road
   whatever the world (hosted, kept running) and the player count: there is no switch. */
/* THE REGISTRY: piece record id -> its owner slot and the outpost id its record names, for live records that name one; the count of
   such pieces per (owner, outpost id), and (T-1158 step 6, D2) their piece keys (the record header's key; empty: none kept). Note is
   called for each stored record (a removal mark, a record naming no outpost or a record that does not read takes the piece out) and
   once for each record on disk at the world server's start. */
class OutpostPieces
{
public:
    void Note(const std::string& recId, int owner, unsigned outpost, int live, const std::string& key = std::string())
    {
        std::map<std::string, std::pair<int, unsigned> >::iterator was = byPiece_.find(recId);
        if (was != byPiece_.end())
        {
            std::map<std::pair<int, unsigned>, int>::iterator c = count_.find(was->second);
            if (c != count_.end() && --c->second <= 0) count_.erase(c);
            std::map<std::string, std::string>::iterator wk = keyOf_.find(recId);
            if (wk != keyOf_.end())
            {
                std::map<std::pair<int, unsigned>, std::set<std::string> >::iterator ks = keys_.find(was->second);
                if (ks != keys_.end()) { ks->second.erase(wk->second); if (ks->second.empty()) keys_.erase(ks); }
                keyOf_.erase(wk);
            }
            byPiece_.erase(was);
        }
        if (live == 0 || owner < 0 || outpost == 0) return;
        const std::pair<int, unsigned> at(owner, outpost);
        byPiece_[recId] = at;
        ++count_[at];
        if (!key.empty()) { keyOf_[recId] = key; keys_[at].insert(key); }
    }
    /* the live pieces of `owner` whose records name outpost id `outpost` */
    int Count(int owner, unsigned outpost) const
    {
        std::map<std::pair<int, unsigned>, int>::const_iterator c = count_.find(std::make_pair(owner, outpost));
        return c == count_.end() ? 0 : c->second;
    }
    /* T-1724: the live pieces of every owner whose records name outpost id `outpost` */
    int CountAll(unsigned outpost) const
    {
        int n = 0;
        for (std::map<std::pair<int, unsigned>, int>::const_iterator c = count_.begin(); c != count_.end(); ++c) if (c->first.second == outpost) n += c->second;
        return n;
    }
    /* T-1158 step 6 (D2): the keys of those pieces, in key order, at most cap */
    std::vector<std::string> KeysOf(int owner, unsigned outpost, size_t cap) const
    {
        std::vector<std::string> o;
        std::map<std::pair<int, unsigned>, std::set<std::string> >::const_iterator ks = keys_.find(std::make_pair(owner, outpost));
        if (ks == keys_.end()) return o;
        for (std::set<std::string>::const_iterator k = ks->second.begin(); k != ks->second.end() && o.size() < cap; ++k) o.push_back(*k);
        return o;
    }
    size_t Pieces() const { return byPiece_.size(); }
private:
    std::map<std::string, std::pair<int, unsigned> > byPiece_;
    std::map<std::pair<int, unsigned>, int> count_;
    std::map<std::string, std::string> keyOf_;   /* piece record id -> its key (live pieces with a key only) */
    std::map<std::pair<int, unsigned>, std::set<std::string> > keys_;
};
/* 1 = the said rows hold on-file row t: a said outpost stands at its centre (TownStands) or names one of its pieces (TownKeysSame) */
inline int SaidHolds(const std::vector<TownRow>& said, const TownRow& t)
{
    for (size_t i = 0; i < said.size(); ++i) if (TownStands(said[i].pos, t) != 0) return 1;
    TownKeyFinder keys;
    for (size_t j = 0; j < t.keys.size(); ++j) keys.Add(0, t.keys[j], j);
    for (size_t i = 0; i < said.size(); ++i)
        for (size_t k = 0; k < said[i].keys.size(); ++k) if (keys.Find(0, said[i].keys[k], 0) != 0) return 1;
    return 0;
}
/* the slot's rows on file a whole SAY (said) does not hold - 0 = none (the caller then needs no registry look) */
inline size_t RowsUnheld(const std::vector<TownRow>& all, int slot, const std::vector<TownRow>& said)
{
    size_t n = 0;
    for (size_t i = 0; i < all.size(); ++i) if (all[i].owner == slot && SaidHolds(said, all[i]) == 0) ++n;
    return n;
}
/* THE ROWS KEPT FOR THE SLOT: its rows on file the whole SAY does not hold while their outpost id still has live pieces of the slot
   (live.Count), in their order (owner = slot); *counts (when not 0) gets each kept row's live piece count beside it. A row with no id
   (none minted yet) is never kept. Empty = the SAY is taken as it always was. took (when not 0, T-1158 step 6 Lost Post): the rows of
   `all` a said row took over (ReplaceSlotTowns) - only they are held by the SAY, a said row naming a row's key holds nothing.
   T-1724: a row that stands in for another outpost, and a row another one stands in for, counts the live pieces of every owner (a
   joined base's pieces are several players'; JoinedRow) */
inline int JoinedRow(const std::vector<TownRow>& all, const TownRow& t)
{
    if (t.into != 0) return 1;
    for (size_t i = 0; i < all.size(); ++i) if (t.id != 0 && all[i].into == t.id) return 1;
    return 0;
}
inline std::vector<TownRow> LostWhileLinked(const std::vector<TownRow>& all, int slot, const std::vector<TownRow>& said, const OutpostPieces& live,
                                            std::vector<int>* counts, const std::vector<int>* took = 0)
{
    std::vector<TownRow> o;
    if (counts != 0) counts->clear();
    for (size_t i = 0; i < all.size(); ++i)
    {
        if (all[i].owner != slot || all[i].id == 0) continue;
        if (took != 0 ? (i < took->size() && (*took)[i] != 0) : SaidHolds(said, all[i]) != 0) continue;
        const int n = JoinedRow(all, all[i]) != 0 ? live.CountAll(all[i].id) : live.Count(slot, all[i].id);
        if (n <= 0) continue;
        o.push_back(all[i]);
        if (counts != 0) counts->push_back(n);
    }
    return o;
}
/* after ReplaceSlotTowns took the SAY: the kept rows back on file (their ids with them), behind the said ones, while the slot has
   fewer than kMaxTownsHeld (live pieces still name each of them, and with its row gone no game
   could found their outpost again); a kept row whose id is on file already is not put on file twice. One another outpost stands at the
   centre of is kept as well: its pieces' records name its id, so an id never loses its row to a neighbour. A said row that only names one of its pieces does not hold it (T-1158 step 6, Lost Post:
   a piece moved into another outpost; the kept row stays while live pieces name its id). T-1724: a marked row (into) takes none of
   the slot's places. It keeps its handle words though its owner's game holds no town for
   it: an older save of that player still holds the town, and only the handle tells it from a new outpost (its centre has moved
   since, its pieces are in the other outpost before the first SAY). Not when a said outpost carries that handle now: it is that
   one's */
inline void KeepLostRows(std::vector<TownRow>* all, int slot, const std::vector<TownRow>& lost)
{
    size_t mine = 0;
    for (size_t i = 0; i < all->size(); ++i) if ((*all)[i].owner == slot && (*all)[i].into == 0) ++mine;
    for (size_t i = 0; i < lost.size(); ++i)
    {
        const int marked = lost[i].into != 0 ? 1 : 0;
        if (marked == 0 && mine >= kMaxTownsHeld) continue;
        int same = 0;
        for (size_t j = 0; j < all->size() && same == 0; ++j)
        {
            if ((*all)[j].owner == slot && lost[i].id != 0 && (*all)[j].id == lost[i].id) same = 1;
        }
        if (same != 0) continue;
        TownRow t = lost[i]; t.owner = slot;
        for (size_t j = 0; j < all->size() && marked != 0; ++j)
            if ((*all)[j].owner == slot && HandSame((*all)[j].hand, t.hand)) for (int h = 0; h < 5; ++h) t.hand[h] = 0;
        all->push_back(t);
        if (marked == 0) ++mine;
    }
}
/* THE LIST A GAME IS SENT: the reset's kept outposts, then the kept rows of its own player (owner = its slot, size level 0 as a LIST
   row carries it) that no kept outpost already stands for; rows a LIST cannot carry are counted in *bad */
inline std::vector<TownRow> ListWithOwn(const std::vector<TownRow>& kept, const std::vector<TownRow>& own, int slot, size_t* bad)
{
    std::vector<TownRow> o;
    if (bad) *bad = 0;
    for (size_t i = 0; i < kept.size(); ++i) { if (RowOk(kept[i], kOpList)) o.push_back(kept[i]); else if (bad) ++*bad; }
    const size_t keptN = o.size();
    for (size_t i = 0; i < own.size(); ++i)
    {
        TownRow t = own[i]; t.owner = slot; t.level = 0;
        int dup = 0;
        for (size_t j = 0; j < keptN && dup == 0; ++j) if (o[j].owner == slot && TownStands(t.pos, o[j]) != 0) dup = 1;
        if (dup != 0) continue;
        if (RowOk(t, kOpList)) o.push_back(t); else if (bad) ++*bad;
    }
    return o;
}
/* THE WORLD SERVER'S ORDER FOR ONE SAY OF `slot` (store_main.cpp OnTowns), one pure step. said = the rows on file; rows = the SAY;
   emptyRun = EmptyWholeRun after it; live = the registry; lastSent = the outpost ids this link was last sent back. The whole SAY
   holds a row only when a said row took it over (ReplaceSlotTowns' took - T-1158 step 6, Lost Post: a new outpost naming a moved
   piece's key held the piece's old row by that key, so the row was neither kept nor let go and was dropped with no line). held: the
   slot's rows the whole SAY does not hold while live pieces name their ids (LostWhileLinked; heldN their counts); unheld: the slot's
   rows the whole SAY does not hold and nothing keeps (let go). ignored = 1: an empty SAY not taken (EmptySayIgnored) - the file
   stays as it is, the held rows on it. Else next = the file after ReplaceSlotTowns and KeepLostRows. back: the held rows the file keeps after
   this SAY (by id - KeepLostRows stops at kMaxTownsHeld; capped counts the held rows it left out), the only rows sent back;
   send = 1 when their ids differ from lastSent (a list that reads the same is not sent again); forget = 1: a whole SAY that leaves
   nothing to send back - the link's sent record is cleared, so a later loss is sent again */
struct SayKeep
{
    std::vector<TownRow> held, unheld, next, back;
    std::vector<HandMove> handMoved;   /* T-1391 B1: rows taken over by their handle whose centre moved past kTownSameRadius (logged) */
    std::vector<int> heldN;
    std::set<unsigned> backIds;
    int ignored, send, forget;
    size_t capped;
    SayKeep() : ignored(0), send(0), forget(0), capped(0) {}
};
/* what goes back to the slot's game after the SAY: the held rows `next` keeps (back, backIds), send, forget and capped as said above.
   T-1724: a held row whose row in `next` stands in for another outpost is never sent back (and is not counted as left out) */
inline void SayBackStep(SayKeep* o, int slot, int whole, const std::set<unsigned>& lastSent)
{
    o->back.clear(); o->backIds.clear(); o->capped = 0;
    for (size_t i = 0; i < o->held.size(); ++i)
    {
        int on = 0, marked = 0;
        for (size_t j = 0; j < o->next.size() && on == 0; ++j) if (o->next[j].owner == slot && o->next[j].id == o->held[i].id) { on = 1; marked = o->next[j].into != 0 ? 1 : 0; }
        if (marked != 0) continue;
        if (on != 0) { o->back.push_back(o->held[i]); o->backIds.insert(o->held[i].id); }
        else ++o->capped;
    }
    o->send = (!o->backIds.empty() && o->backIds != lastSent) ? 1 : 0;
    o->forget = (whole != 0 && o->backIds.empty()) ? 1 : 0;
}
inline void SayKeepStep(SayKeep* o, const std::vector<TownRow>& said, int slot, const std::vector<TownRow>& rows, int whole, int emptyRun,
                        const OutpostPieces& live, const std::set<unsigned>& lastSent, unsigned* nextId, const std::vector<TownRow>* carried,
                        const std::set<unsigned>* gone = 0)
{   /* T-1724: gone: MarkedRowNear; lastSent: also SentBackRow */
    *o = SayKeep();
    std::vector<TownRow> after(said);
    std::vector<int> took;
    unsigned mint = nextId != 0 ? *nextId : 0;   /* the ids minted count only when the SAY is taken */
    ReplaceSlotTowns(&after, slot, rows, whole, nextId != 0 ? &mint : 0, carried, &took, &o->handMoved, gone, &lastSent);   /* T-1391 B1: handMoved */
    if (whole != 0)
    {
        o->held = LostWhileLinked(said, slot, rows, live, &o->heldN, &took);
        for (size_t i = 0; i < said.size(); ++i)
        {
            const TownRow& t = said[i];
            if (t.owner != slot || took[i] != 0) continue;
            int kept = 0;
            for (size_t j = 0; j < o->held.size() && kept == 0; ++j) if (t.id != 0 && o->held[j].id == t.id) kept = 1;
            if (kept == 0) o->unheld.push_back(t);
        }
    }
    o->next = said;
    o->ignored = EmptySayIgnored(said, slot, rows.size(), emptyRun);
    if (o->ignored != 0) o->unheld.clear();   /* nothing is let go by a SAY not taken */
    else
    {
        o->next.swap(after);
        if (nextId != 0) *nextId = mint;
        if (!o->held.empty()) KeepLostRows(&o->next, slot, o->held);
    }
    SayBackStep(o, slot, whole, lastSent);
}
/* T-1158 step 6 (D2, run T1823): A KEPT ROW SENT BACK WITH ITS LIVE PIECES' KEYS. A row the world server keeps for a game that died
   can name no keys (the outpost was founded and built in before the game's next SAY): the game's kept-outpost look then has nothing to
   found it by. At send time only (player-towns.txt is not changed), each row of `slot` with an id gets the keys of the live pieces
   whose own records name that id (keysById: OutpostPieces::KeysOf, asked for kMaxTownKeys + 1 so a longer list shows), each once in
   its wire form (poskey::WireForm - a key of kKeyCap..63 characters by its hash, as a SAY names it), behind the keys it has, while it
   has fewer than kMaxTownKeys. A row that had to leave a key out (the cap, a key with no wire form) is marked cut. Returns the keys
   added */

inline size_t FillKeptKeys(std::vector<TownRow>* rows, int slot, const std::map<unsigned, std::vector<std::string> >& keysById)
{
    size_t added = 0;
    for (size_t i = 0; i < rows->size(); ++i)
    {
        TownRow& t = (*rows)[i];
        if (t.owner != slot || t.id == 0) continue;
        std::map<unsigned, std::vector<std::string> >::const_iterator ks = keysById.find(t.id);
        if (ks == keysById.end()) continue;
        std::set<std::string> have(t.keys.begin(), t.keys.end());
        for (size_t k = 0; k < ks->second.size(); ++k)
        {   /* review MED-1: a record header's key is up to 63 characters; the wire names a long one by its hashed form, as a SAY does */
            char wf[poskey::kKeyCap];
            if (poskey::WireForm(ks->second[k].c_str(), wf, poskey::kKeyCap) == 0) { t.cut = 1; continue; }
            const std::string key(wf);
            if (have.count(key) != 0) continue;
            if (!keptwire::TextOk(key, keptwire::kKeyMax, false)) { t.cut = 1; continue; }
            if (t.keys.size() >= kMaxTownKeys) { t.cut = 1; break; }
            t.keys.push_back(key); have.insert(key); ++added;
        }
    }
    return added;
}
/* the player's rows on file (said) a link was last sent back (ids), in file order - what that link's next LIST carries again */
inline std::vector<TownRow> HeldRowsOf(const std::vector<TownRow>& said, int slot, const std::set<unsigned>& ids)
{
    std::vector<TownRow> o;
    for (size_t i = 0; i < said.size(); ++i) if (said[i].owner == slot && said[i].id != 0 && ids.count(said[i].id) != 0) o.push_back(said[i]);
    return o;
}
/* THE GAME'S SIDE (build.cpp TlRestoredTick): A REBUILT PIECE'S WAIT FOR ITS LOST OUTPOST ENDS. While a piece rebuilt from its own
   record waits, its record keeps the outpost id it names (TlOwnMark and PcrTownFill hold it), so it must not wait for a town that
   will not come here (the row's key matched no piece, its founding failed, or the look took another town of the player). keysSettled
   = every key of the kept row that stands for the id is settled here (linked, failed or given up), or no kept row of this player is
   open when none stands for it - counted only once a whole SAY has been answered on this link (heardWhole > 0; run T1835: armed at
   sent 0 before any LIST row came, then released on SAY 1's answer before the next SAY's SHOW named the rebuilt outpost; the world
   server sends a SAY's LIST and SHOW before its HEARD, so by then the kept rows and the ids are read). Settled with no town of the id
   here ARMS the wait at sentWhole, the count of whole SAYs this game has SENT on this link. Sending a SAY is not its answer (run
   T1823: a SAY sent, then the release in the same drain, 13 ms before the kept row came back): the wait ends only when heardWhole - the whole SAYs the world server has ANSWERED with HEARD (protocol 137), each
   after any LIST that SAY caused - passes the armed count, so a whole SAY sent after the arm has been answered and still no town of
   that id stands here; the piece's record then follows the town the game really put it in. A SAY lost on the way leaves heardWhole
   one behind: the release comes one answered SAY later. Keys open again, or no SAY answered yet: the arm is dropped (and every LIST
   read drops all arms: build.cpp BuildTownsNote). A town of the id here: the look links the piece (no step). No timer. All three
   counts are of one link (a new link starts them again). */
const int kRsWait = 0, kRsArm = 1, kRsDisarm = 2, kRsRelease = 3;
inline int RestoredWaitStep(int townHere, int keysSettled, long long sentWhole, long long heardWhole, long long armedAt)
{
    if (townHere != 0) return kRsWait;
    if (keysSettled == 0 || heardWhole <= 0) return armedAt >= 0 ? kRsDisarm : kRsWait;   /* no SAY answered yet: no row is settled */
    if (armedAt < 0) return kRsArm;
    if (heardWhole > sentWhole) return kRsWait;   /* counts of two links: not read as an answer */
    return heardWhole > armedAt ? kRsRelease : kRsWait;
}
/* T-1078 (owner 1475 b): THE GAME'S [BUILD] town mismatch LINE (build.cpp BdTwm*) - a piece of this player's own base whose town is not
   one of its owner's own towns. top: 1 a top-level building, 0 one standing inside a building (it keeps its host's town), -1 unread
   (looked at as top-level). linkKind: what its own town words name (kLinkNone / kLinkOtherLive / kLinkOwnLive, -1 unread); linkNull:
   its words are the null handle (0xB). lookupOwn: the engine's town lookup (the name the game shows - a piece whose own link names no
   live town takes the nearest town's) reads a live town of the owner's faction. Answer: kTmNone, or which mismatch (the line's link=
   word comes from TmLinkWord). A link that did not read with an own lookup is not a mismatch (a read fault is not the bug). */
const int kTmNone = 0, kTmNullLink = 1, kTmDeadLink = 2, kTmOtherLink = 3, kTmLookup = 4, kTmHostLookup = 5;
inline int TmMismatch(int top, int linkKind, int linkNull, int lookupOwn)
{
    if (top == 0) return lookupOwn != 0 ? kTmNone : kTmHostLookup;
    if (linkNull != 0) return kTmNullLink;
    if (linkKind == kLinkNone) return kTmDeadLink;
    if (linkKind == kLinkOtherLive) return kTmOtherLink;
    return lookupOwn != 0 ? kTmNone : kTmLookup;   /* an own link (or an unread one) with a foreign / no lookup town */
}
inline const char* TmLinkWord(int linkKind, int linkNull)
{
    if (linkNull != 0) return "null";
    if (linkKind == kLinkNone) return "dead";
    if (linkKind == kLinkOtherLive) return "other";
    if (linkKind == kLinkOwnLive) return "own";
    return "unread";
}
/* the line's session cap: kTmSay = print it, kTmSayLast = print it and then the cap line, kTmHold = only counted. said = lines printed
   before this one */
const int kTmSay = 0, kTmSayLast = 1, kTmHold = 2;
const long long kTmCap = 60;
inline int TmCapStep(long long said, long long cap)
{
    if (said >= cap) return kTmHold;
    return said + 1 == cap ? kTmSayLast : kTmSay;
}
/* once per piece per state change: a piece is printed again only when its state (mismatch, lookup town, link town) differs from the
   one it was last printed with; a piece back in an own town forgets its state, so going wrong again prints again */
inline bool TmChanged(const std::map<std::string, unsigned long long>& last, const std::string& key, unsigned long long sig)
{
    std::map<std::string, unsigned long long>::const_iterator it = last.find(key);
    return it == last.end() || it->second != sig;
}

}   /* namespace townkeep */

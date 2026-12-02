#pragma once
// T-1429 s14 (owner decision 1846 a, 2026-11-21; F1833, F1853): A USED CONVERSATION LINE STAYS USED FOR EVERY PLAYER.
// The pure half: the world server's table of per-NPC dialogue lock rows (dlglocks.txt, world-server protocol 180, DLG_LOCK 107),
// its wire form, its merge rule and its file line. ONE header compiled into the plugin (dlglock.cpp, store.cpp), the world server
// (store_main.cpp) and the offline suite, so the three cannot hold different ideas of one row. Shaped like worldrelwire.h.
//
// WHAT IS KEPT. The engine keeps, per character, a sorted table (the character's Dialogue object Character+0x280, the
// std::map<DialogLineData*, bool> at +0x30) that the offer check 0x6A52E0 reads: a conversation with a row 1 is refused, a row 0
// overrides the line's own 'locked' setting (T2755 Confirmed "[8914-Dialogue.mod=0;8912-Dialogue.mod=1]"). Dialogue::_doActions
// writes it (the line's lock / unlock / unlock-but-keep-me lists and effect 0x24 'lock this dialog'). The table survives the game's
// own save (F1853 Confirmed) and was lost when control of the NPC moved to another game (T2755 Confirmed). NOT kept here: the
// world-wide said-time (+0x270 on the line object - reset on every load even in single player, Inferred) and the once-only byte
// (+0x1E0 - no reader found); both stay plain game behaviour.
//
// A ROW: {npc, conv, val}. npc = the character's KEY (ChooseKey). A NAMED (one-of-a-kind) character's is "U=<stringID>": its
// game-data template's stringID (Character+0x40 -> +0x58), the same in every language (templatekey.h) and on every game, worked
// out by each game from the body it holds - so an unload, a re-adoption from a game's own area file, a hand-over and a relaunch
// keep it, and nothing travels (the engine keeps one entry per named character by its template and the mod keeps one living body
// of it in a world: uniqslot.h). Any other character's is its LASTING KEY "S=<serial>;T=<type>" (ownrec.h HandId's form): the
// handle serial + type of the body the character's world gave it, which travels with the character from game to game in CONTEXT
// (KeyBook below) - a character loaded from a save or an area record carries the handle from the file on every game (identity.h),
// a uid is minted fresh per load. A character with no key gets no row (plain game behaviour, counted). conv = the locked
// conversation's GameData stringID (the line object's +0x1D8 -> stringID, the id the T2755 probe printed). val 0 / 1 as the engine's table holds it.
//
// AUTHORITY (Design B, owner 1846): the WORLD SERVER's table is the record, newest change wins. A game pushes a row (CHANGE) only
// for an NPC its own game runs (net::IsUidMine) and only when the engine's table changed; the world server takes it, answers the
// sender with ECHO (the table's row after the merge) and sends the row to every other linked game. Every row is pushed to a game
// at its WELCOME (ROWS). A game offers its own save's rows (SEED) after its areas load: the first offer of a row wins, so the first
// game into the world sets the starting table (worldrelwire.h's first-writer rule; its operator-hold S2-62 is NOT copied - a lock
// row is one NPC's history, not the world's starting standings). The game writes each row into the character's table (owned or
// copy) through the engine's own row insert (0x6A3AA0 / 1.0.68 0x6A32B0, the call effect 0x24 makes) - when the row arrives,
// when this game takes control of the NPC, and after an area load.
//
// WIRE (DLG_LOCK 107, both ways): {u8 kind, u32 count 1..256, count x [u32 nLen 1..97, npc, u32 cLen 1..128, conv, u8 val 0..1
//   (kind 5 only: u8 from 0..2)]}.
//   kind 1 SEED (up: rows of this game's save; broadcast as 1), 2 CHANGE (up: this game's engine changed the row; broadcast as 2),
//   3 ROWS (down: the WELCOME push), 4 ECHO (down, the sender only: its own CHANGE rows answered with the table's row),
//   5 CHANGE_IF (up: a change kept while the link was down, with the value the row held before it - 0, 1 or 2 no row; the world
//   server takes it only while its row still holds that value or it holds no row (MergeIf), broadcast as 2 and answered ECHO),
//   6 REFUSED (down, the sender only: a CHANGE_IF row the world server did not take, with the table's row - the sender writes it).
// FILE LINE: v1<TAB>npc<TAB>conv<TAB>val
#include <string>
#include <vector>
#include <map>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include "templatekey.h"   /* kMaxSid, SidUsable: a named character's template key */

namespace dlglk {

const unsigned int kMsgDlgLock = 107;     // the world-server message number (store_main.cpp MSG_DLG_LOCK, store.cpp kStoreMsgDlgLock)
const unsigned int kProtocol = 187;       // 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries DLG_LOCK with CHANGE_IF / REFUSED (and whose CONTEXT carries the lasting key)
const unsigned kMaxRows = 256;            // per message
const unsigned kMaxNpc = 2 + templatekey::kMaxSid;   // 97: "U=" and a stringID of up to 95 bytes (an "S=<serial>;T=<type>" key is at most 27)
const unsigned kMaxConv = 128;
const unsigned kMaxTable = 200000;        // the whole table
enum { kSeed = 1, kChange = 2, kRows = 3, kEcho = 4, kChangeIf = 5, kRefused = 6 };
inline bool KindOk(int k) { return k >= kSeed && k <= kRefused; }
const int kFromNone = 2;                  // a CHANGE_IF's 'from' when the sender's table held no row

typedef std::map<std::string, int> Table;   // key: npc + "|" + conv -> 0 / 1
/* from: the row's value before the change (0 / 1 / kFromNone) - on the wire in CHANGE_IF only. uid: the NPC's network id on the
   sending game - never on the wire; a kept row carries it so it is dropped at send time when that game no longer runs the NPC */
struct WireRow { std::string npc, conv; int val, from; unsigned int uid; WireRow() : val(0), from(kFromNone), uid(0) {} };

/* the NPC key: "S=<serial>;T=<type>" with the serial and type as the engine's handle holds them (signed, as ownrec.h HandId) */
inline std::string NpcKey(int serial, int type)
{
    char b[48]; _snprintf(b, 47, "S=%d;T=%d", serial, type); b[47] = 0; return std::string(b);
}
/* 1 = an integer with an optional '-' and 1..11 digits, *out its value */
inline int ParseInt(const std::string& s, long long* out)
{
    if (s.empty() || s.size() > 12) return 0;
    size_t i = (s[0] == '-') ? 1 : 0;
    if (i >= s.size()) return 0;
    long long v = 0;
    for (; i < s.size(); ++i) { if (s[i] < '0' || s[i] > '9') return 0; v = v * 10 + (s[i] - '0'); }
    *out = (s[0] == '-') ? -v : v;
    return 1;
}
/* 1 = a well-formed NPC key; the serial 0 (no handle) is refused: such a character has no row */
inline int NpcKeyParse(const std::string& k, int* serial, int* type)
{
    if (k.size() < 7 || k.size() > kMaxNpc || k.compare(0, 2, "S=") != 0) return 0;
    const size_t t = k.find(";T=");
    if (t == std::string::npos) return 0;
    long long s = 0, ty = 0;
    if (ParseInt(k.substr(2, t - 2), &s) == 0 || ParseInt(k.substr(t + 3), &ty) == 0) return 0;
    if (s < -2147483648LL || s > 2147483647LL || ty < -2147483648LL || ty > 2147483647LL || s == 0) return 0;
    if (NpcKey((int)s, (int)ty) != k) return 0;   /* one spelling per character */
    if (serial != 0) *serial = (int)s;
    if (type != 0) *type = (int)ty;
    return 1;
}
/* a named character's key: "U=" and a usable stringID (templatekey.h SidUsable) holding no '|' (the table key's separator) */
inline bool TemplateKeyOk(const std::string& k)
{
    if (k.size() < 3 || k.size() > kMaxNpc || k.compare(0, 2, "U=") != 0) return false;
    const std::string sid = k.substr(2);
    return templatekey::SidUsable(sid) && sid.find('|') == std::string::npos;
}
/* named: 1 the character's template is flagged unique (a named character), else not. The template key, "" = none (not named, or
   its stringID cannot be a key) */
inline std::string TemplateKeyFor(int named, const std::string& sid)
{
    if (named != 1) return std::string();
    const std::string k = "U=" + sid;
    return TemplateKeyOk(k) ? k : std::string();
}
/* THE KEY CHOICE: a named character's template key when it has one, else its lasting key ("" = no key: no row) */
inline std::string ChooseKey(const std::string& templateKey, const std::string& lastingKey) { return templateKey.empty() ? lastingKey : templateKey; }
/* 1 = a well-formed NPC key of either form */
inline int NpcKeyOk(const std::string& k) { return (TemplateKeyOk(k) || NpcKeyParse(k, 0, 0) != 0) ? 1 : 0; }
inline bool ConvOk(const std::string& c)
{
    if (c.empty() || c.size() > kMaxConv) return false;
    for (size_t i = 0; i < c.size(); ++i) { const unsigned char ch = (unsigned char)c[i]; if (ch < 0x20 || ch == '|' || ch == 0x7F) return false; }
    return true;
}
inline bool RowOk(const std::string& npc, const std::string& conv, int val)
{
    return NpcKeyOk(npc) != 0 && ConvOk(conv) && (val == 0 || val == 1);
}
inline std::string Key(const std::string& npc, const std::string& conv) { return npc + "|" + conv; }
inline bool SplitKey(const std::string& k, std::string* npc, std::string* conv)
{
    const size_t p = k.find('|');
    if (p == std::string::npos) return false;
    *npc = k.substr(0, p); *conv = k.substr(p + 1);
    return NpcKeyOk(*npc) != 0 && ConvOk(*conv);
}

// The merge. 1 = the table changed, 0 = nothing to do (a SEED for a row already held, an identical row), -1 = refused (a bad row,
// a bad kind, or a NEW row while the table is full). SEED: first writer wins. CHANGE / ROWS / ECHO: the row replaces what is held.
inline int Merge(Table* t, const std::string& npc, const std::string& conv, int val, int kind)
{
    if (t == 0 || !RowOk(npc, conv, val) || !KindOk(kind)) return -1;
    const std::string k = Key(npc, conv);
    Table::iterator it = t->find(k);
    if (it == t->end())
    {
        if (t->size() >= kMaxTable) return -1;
        (*t)[k] = val;
        return 1;
    }
    if (kind == kSeed) return 0;
    if (it->second == val) return 0;
    it->second = val;
    return 1;
}
// CHANGE_IF (the world server): the row is taken only while the table holds no row of it (no game wrote it since) or still holds
// `from` - the value the sender's row held before its change. -2 = refused: another game changed the row after the sender's change
// was made (the sender is answered REFUSED with the table's row). Otherwise as Merge with CHANGE.
inline int MergeIf(Table* t, const std::string& npc, const std::string& conv, int val, int from)
{
    if (t == 0 || !RowOk(npc, conv, val) || from < 0 || from > kFromNone) return -1;
    Table::const_iterator it = t->find(Key(npc, conv));
    if (it != t->end() && it->second != from) return -2;
    return Merge(t, npc, conv, val, kChange);
}

inline void PutU32(std::vector<char>* b, unsigned v) { char c[4]; std::memcpy(c, &v, 4); b->insert(b->end(), c, c + 4); }
inline bool Encode(std::vector<char>* out, int kind, const std::vector<WireRow>& rows)
{
    if (out == 0 || rows.empty() || rows.size() > kMaxRows || !KindOk(kind)) return false;
    std::vector<char> b;
    b.push_back((char)(unsigned char)kind);
    PutU32(&b, (unsigned)rows.size());
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const WireRow& w = rows[i];
        if (!RowOk(w.npc, w.conv, w.val)) return false;
        PutU32(&b, (unsigned)w.npc.size()); b.insert(b.end(), w.npc.begin(), w.npc.end());
        PutU32(&b, (unsigned)w.conv.size()); b.insert(b.end(), w.conv.begin(), w.conv.end());
        b.push_back((char)(unsigned char)w.val);
        if (kind == kChangeIf) { if (w.from < 0 || w.from > kFromNone) return false; b.push_back((char)(unsigned char)w.from); }
    }
    out->swap(b);
    return true;
}
// 1 = decoded (every row valid, nothing trailing), 0 = malformed (nothing is taken from it)
inline int Decode(const char* p, size_t n, int* kind, std::vector<WireRow>* out)
{
    if (out == 0 || kind == 0) return 0;
    out->clear();
    if (p == 0 || n < 5) return 0;
    const int k = (int)(unsigned char)p[0];
    if (!KindOk(k)) return 0;
    unsigned count = 0; std::memcpy(&count, p + 1, 4);
    size_t at = 5;
    if (count == 0 || count > kMaxRows) return 0;
    std::vector<WireRow> v;
    for (unsigned i = 0; i < count; ++i)
    {
        WireRow w;
        for (int s = 0; s < 2; ++s)
        {
            unsigned len = 0;
            if (n - at < 4) return 0;
            std::memcpy(&len, p + at, 4); at += 4;
            if (len == 0 || len > (s == 0 ? kMaxNpc : kMaxConv) || n - at < (size_t)len) return 0;
            (s == 0 ? w.npc : w.conv).assign(p + at, len); at += len;
        }
        if (n - at < 1) return 0;
        w.val = (int)(unsigned char)p[at]; at += 1;
        if (k == kChangeIf) { if (n - at < 1) return 0; w.from = (int)(unsigned char)p[at]; at += 1; if (w.from > kFromNone) return 0; }
        if (!RowOk(w.npc, w.conv, w.val)) return 0;
        v.push_back(w);
    }
    if (at != n) return 0;
    *kind = k;
    out->swap(v);
    return 1;
}
/* rows into messages of at most kMaxRows each (every chunk encodes, or none is returned) */
inline bool EncodeChunks(std::vector<std::vector<char> >* out, int kind, const std::vector<WireRow>& rows)
{
    out->clear();
    std::vector<WireRow> chunk;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        chunk.push_back(rows[i]);
        if (chunk.size() >= kMaxRows || i + 1 == rows.size())
        {
            std::vector<char> m;
            if (!Encode(&m, kind, chunk)) { out->clear(); return false; }
            out->push_back(m);
            chunk.clear();
        }
    }
    return true;
}
inline std::string Line(const std::string& npc, const std::string& conv, int val)
{
    return "v1\t" + npc + "\t" + conv + "\t" + (val ? "1" : "0") + "\n";
}
// 1 = a row was read into the table, 0 = the line is not a usable v1 row
inline int ParseLine(const std::string& line0, Table* t)
{
    std::string line(line0);
    while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == '\n')) line.erase(line.size() - 1);
    if (line.compare(0, 3, "v1\t") != 0) return 0;
    std::vector<std::string> f;
    size_t s = 3;
    for (;;) { const size_t e = line.find('\t', s); if (e == std::string::npos) { f.push_back(line.substr(s)); break; } f.push_back(line.substr(s, e - s)); s = e + 1; }
    if (f.size() != 3 || f[2].size() != 1 || (f[2][0] != '0' && f[2][0] != '1')) return 0;
    return Merge(t, f[0], f[1], f[2][0] - '0', kChange) >= 0 ? 1 : 0;
}

// THE CHANGE TEST (the game side, MAIN THREAD): the engine's table of one character before and after a line's actions ran, as
// {line object -> 0/1}. Every key whose value is new or different is a changed row (the engine never erases a row - none of its
// writers does; a key gone from 'after' is counted by the caller, not sent).
template <class K>
inline void Changed(const std::map<K, int>& before, const std::map<K, int>& after, std::vector<std::pair<K, int> >* out, int* gone)
{
    out->clear();
    if (gone != 0) *gone = 0;
    for (typename std::map<K, int>::const_iterator a = after.begin(); a != after.end(); ++a)
    {
        typename std::map<K, int>::const_iterator b = before.find(a->first);
        if (b == before.end() || b->second != a->second) out->push_back(*a);
    }
    if (gone != 0)
        for (typename std::map<K, int>::const_iterator b = before.begin(); b != before.end(); ++b) if (after.find(b->first) == after.end()) ++*gone;
}

// THE WRITE TEST (the game side): may the world server's row be written into this game's engine now? Not while this game has a
// CHANGE of that row the world server has not answered (its ECHO): the row could be older than this game's own change.
// Echo book: key -> unanswered sends.
struct SendBook
{
    std::map<std::string, int> n;
    void Sent(const std::string& k) { ++n[k]; }
    /* true = that was the last unanswered send of k (or k had none: an echo of a send made before a reset) */
    bool Echo(const std::string& k)
    {
        std::map<std::string, int>::iterator it = n.find(k);
        if (it == n.end()) return true;
        if (--it->second > 0) return false;
        n.erase(it);
        return true;
    }
    bool Waiting(const std::string& k) const { return n.find(k) != n.end(); }
    void Clear() { n.clear(); }
};
// F1907 SHOULD-FIX 3: the CHANGE rows this game made while the world-server link was down - kept (the newest value per row) and
// sent when the link is up, instead of being counted and forgotten while the shadow already held them (the world's older row then
// overwrote the change at the next write). While a row is kept, the world's row is never written over it (dlglock.cpp ApplyNpc /
// DlgLockNoteRows). world = the world the rows were made in (store.cpp StoreWorldStamp): rows of another world are dropped, never
// sent into this one.
const unsigned kMaxPending = 4096;
struct PendingBook
{
    std::map<std::string, WireRow> rows;   // Key(npc, conv) -> the row
    std::string world;
    /* 1 kept (a row already kept takes the newer value and keeps the value from before the first kept change - the world's
       row the CHANGE_IF compares with), 0 not kept (the book holds kMaxPending other rows) */
    int Add(const WireRow& r)
    {
        const std::string k = Key(r.npc, r.conv);
        std::map<std::string, WireRow>::iterator it = rows.find(k);
        if (it != rows.end()) { const int from = it->second.from; it->second = r; it->second.from = from; return 1; }
        if (rows.size() >= kMaxPending) return 0;
        rows[k] = r;
        return 1;
    }
    bool Has(const std::string& k) const { return rows.find(k) != rows.end(); }
    void All(std::vector<WireRow>* out) const
    {
        out->clear();
        for (std::map<std::string, WireRow>::const_iterator it = rows.begin(); it != rows.end(); ++it) out->push_back(it->second);
    }
    /* sameWorld 0: every row dropped (their count returned); 1: kept */
    size_t KeepIf(int sameWorld) { if (sameWorld != 0) return 0; const size_t n = rows.size(); rows.clear(); world.clear(); return n; }
    void Clear() { rows.clear(); world.clear(); }
};
// THE HOLD BOOK (dlglock.cpp KeepForTemplate): CHANGE rows of an NPC this game runs, held while its template does not read - whether
// it is a named character is not known, and a named character's rows never go under its lasting key. Per uid and conversation; a
// row held already takes the newer value and keeps the value from before the first held change (the world's row the CHANGE_IF
// compares with); at most kMaxPending rows; the rows of one world. Released under the NPC's key once its template reads.
struct HoldBook
{
    std::map<unsigned int, std::map<std::string, WireRow> > rows;   // uid -> conversation -> the row (npc not set)
    std::string world;
    size_t Count() const
    {
        size_t n = 0;
        for (std::map<unsigned int, std::map<std::string, WireRow> >::const_iterator it = rows.begin(); it != rows.end(); ++it) n += it->second.size();
        return n;
    }
    /* 1 held, 0 refused (no uid, a bad conversation or value), -1 not held (the book holds kMaxPending other rows) */
    int Add(const WireRow& r)
    {
        if (r.uid == 0 || !ConvOk(r.conv) || (r.val != 0 && r.val != 1)) return 0;
        std::map<unsigned int, std::map<std::string, WireRow> >::iterator u = rows.find(r.uid);
        if (u != rows.end())
        {
            std::map<std::string, WireRow>::iterator h = u->second.find(r.conv);
            if (h != u->second.end()) { const int from = h->second.from; h->second = r; h->second.from = from; return 1; }
        }
        if (Count() >= kMaxPending) return -1;
        rows[r.uid][r.conv] = r;
        return 1;
    }
    bool Has(unsigned int uid) const { return rows.find(uid) != rows.end(); }
    bool Holds(unsigned int uid, const std::string& conv) const
    {
        std::map<unsigned int, std::map<std::string, WireRow> >::const_iterator u = rows.find(uid);
        return u != rows.end() && u->second.find(conv) != u->second.end();
    }
    /* the uid's rows dropped (not mine any more, destroyed, no key); their count returned */
    size_t Drop(unsigned int uid)
    {
        std::map<unsigned int, std::map<std::string, WireRow> >::iterator u = rows.find(uid);
        if (u == rows.end()) return 0;
        const size_t n = u->second.size();
        rows.erase(u);
        return n;
    }
    /* the uid's rows as CHANGE_IF rows under `npc` (its 'from' kept), out of the book. 0 = none held, or `npc` is not a usable key
       (they stay held) */
    size_t Release(unsigned int uid, const std::string& npc, std::vector<WireRow>* out)
    {
        out->clear();
        std::map<unsigned int, std::map<std::string, WireRow> >::iterator u = rows.find(uid);
        if (u == rows.end() || NpcKeyOk(npc) == 0) return 0;
        for (std::map<std::string, WireRow>::const_iterator it = u->second.begin(); it != u->second.end(); ++it) { WireRow w = it->second; w.npc = npc; out->push_back(w); }
        rows.erase(u);
        return out->size();
    }
    /* sameWorld 0: every row dropped (their count returned); 1: kept */
    size_t KeepIf(int sameWorld) { if (sameWorld != 0) return 0; const size_t n = Count(); rows.clear(); world.clear(); return n; }
    void Clear() { rows.clear(); world.clear(); }
};
// What one row does to a character's engine table: 0 nothing (the table already holds it), 1 write it (absent or different)
inline int ApplyStep(int haveRow, int haveVal, int rowVal) { return (haveRow != 0 && haveVal == rowVal) ? 0 : 1; }

// THE NPC KEY TRAVELS WITH THE CHARACTER (F1907 SHOULD-FIX 2, design C, 2026-11-29). A character's handle on one game need not be
// its handle on another (a character the world made during play, a copy the mod built with a fresh serial), so a game does not key
// a character's rows by the handle of the body it holds. It holds one lasting key per uid (the mod's network id, which every linked
// game uses to name the character) and keys every row of that character by it:
//   - a body this game took from its own world (spawn.cpp AdoptExisting: the save, an area file or the engine's own population):
//     the key its squad's stored record lists beside the body's handle (uidkeep.h's key part), else the body's own handle serial +
//     type (WorldBodyKey, NoteWorld). A character loaded from a save or an area file carries the file's handle,
//     the same on every game that loaded the same world (identity.h);
//   - a character another game runs: the key the owner's CONTEXT carried (NoteTravelled, net/session.cpp OnContext). The copy
//     here keys its rows by it whatever handle the copy got; after a hand-over the new owner keeps it, and the CONTEXT it sends
//     carries the same key on;
//   - none: a character this game's mod made during play (spawn.cpp CreateAt - its uid never went through AdoptExisting), a copy
//     whose owner sent no key, or a uid never noted. No row of it is read, written or sent (counted skippedNoKey); its engine table
//     is plain game behaviour. Once its owner saves and that save is loaded, the character comes back from the file and is taken
//     from the world (AdoptExisting): its key is then the handle the save gave it (Inferred - the save keeps the handle).
// A travelled key never replaces the key of a uid this game runs (this game's own key goes first); a travelled "none" removes the
// key held for a copy. A NoteWorld replaces whatever the uid held: the uid was minted here for that body just now.
// A NAMED character's key is its template key (tmpl below), worked out by each game from its own body the first time the uid is
// looked at; it stands over the lasting key (still held, and sent in CONTEXT). A travelled "none" or a world note never changes it: a uid names one character, and its template never changes.
const size_t kMaxKeys = 131072;   // uids held at once; a new uid past it gets no key (counted)
struct KeyBook
{
    struct K { unsigned int serial, type; };
    std::map<unsigned int, K> keys;
    std::string world;            // the world the keys are of (a uid names a character only within one world)
    long long full;
    std::map<unsigned int, std::string> tmpl;   // uid -> a named character's template key; "" = looked at: not named (or no usable stringID)
    KeyBook() : full(0) {}
    /* the uid's template looked at (key "" = not named). 1 noted, 0 not (no uid, already looked at, a bad key, or the book is full) */
    int NoteTemplate(unsigned int uid, const std::string& key)
    {
        if (uid == 0 || tmpl.find(uid) != tmpl.end() || (!key.empty() && !TemplateKeyOk(key))) return 0;
        if (tmpl.size() >= kMaxKeys) { ++full; return 0; }
        tmpl[uid] = key;
        return 1;
    }
    bool TemplateKnown(unsigned int uid) const { return tmpl.find(uid) != tmpl.end(); }
    /* 1 the uid is known here to be a named character (a template key held), 0 not (looked at: not named, or not looked at yet) */
    int Named(unsigned int uid) const
    {
        std::map<unsigned int, std::string>::const_iterator it = tmpl.find(uid);
        return (it != tmpl.end() && !it->second.empty()) ? 1 : 0;
    }
    /* the key the uid's rows are kept under (ChooseKey): its template key when named, else its lasting key; "" none */
    std::string KeyOf(unsigned int uid) const
    {
        std::map<unsigned int, std::string>::const_iterator it = tmpl.find(uid);
        return ChooseKey(it != tmpl.end() ? it->second : std::string(), Of(uid));
    }
    int Put(unsigned int uid, unsigned int serial, unsigned int type)
    {
        std::map<unsigned int, K>::iterator it = keys.find(uid);
        if (it == keys.end() && keys.size() >= kMaxKeys) { ++full; return 0; }
        K k; k.serial = serial; k.type = type;
        keys[uid] = k;
        return 1;
    }
    /* 1 noted, 0 not (no uid, no handle, or the book is full) */
    int NoteWorld(unsigned int uid, unsigned int serial, unsigned int type)
    {
        if (uid == 0 || serial == 0) return 0;
        return Put(uid, serial, type);
    }
    /* the key a CONTEXT carried (serial 0 = the owner has none). 1 noted, 2 a held key removed, 0 nothing changed */
    int NoteTravelled(unsigned int uid, unsigned int serial, unsigned int type, int mine)
    {
        if (uid == 0) return 0;
        std::map<unsigned int, K>::iterator it = keys.find(uid);
        if (mine != 0 && it != keys.end()) return 0;
        if (serial == 0)
        {
            if (mine != 0 || it == keys.end()) return 0;
            keys.erase(it);
            return 2;
        }
        if (it != keys.end() && it->second.serial == serial && it->second.type == type) return 0;
        return Put(uid, serial, type);
    }
    /* 1 the uid's key (serial / type), 0 none */
    int Raw(unsigned int uid, unsigned int* serial, unsigned int* type) const
    {
        *serial = 0; *type = 0;
        std::map<unsigned int, K>::const_iterator it = keys.find(uid);
        if (it == keys.end()) return 0;
        *serial = it->second.serial; *type = it->second.type;
        return 1;
    }
    /* the uid's NPC key, "" none */
    std::string Of(unsigned int uid) const
    {
        unsigned int s = 0, t = 0;
        return Raw(uid, &s, &t) == 1 ? NpcKey((int)s, (int)t) : std::string();
    }
    /* the uid's character is destroyed (uids never repeat in a world): its key goes. 1 removed, 0 none held */
    int Forget(unsigned int uid) { const size_t a = keys.erase(uid), b = tmpl.erase(uid); return (a + b) != 0 ? 1 : 0; }
    void Clear() { keys.clear(); tmpl.clear(); world.clear(); }
};

// THE KEY A WORLD BODY'S ADOPTION NOTES (dlglock.cpp DlgLockNoteWorldBody, from spawn.cpp AdoptExisting). The squad's stored record
// lists, per member, the key the member's lock rows are filed under (uidkeep.h's key part: the handle of the body the person's first
// game took from its world). A body whose handle the record lists WITH a key gets that key back, whichever uid it is given (the listed
// one or a new one) - the key belongs to the person, and a taker's copy has its own handle, under which the rows the first game filed
// would not be found. A body not listed, or listed without a key, keys by its own handle, as before. A NAMED character's rows stay
// under its template key whatever lasting key is noted (KeyBook::KeyOf); one known here to be named keeps its own handle as before.
// bodySerial / bodyType: the body's own handle (serial 0 = not read); listedSerial / listedType: the key the record lists beside it
// (serial 0 = none); named: KeyBook::Named. *serial / *type: the key to note (0 / 0 = none).
enum { kWorldKeyNone = 0, kWorldKeyOwn = 1, kWorldKeyListed = 2, kWorldKeyListedSame = 3, kWorldKeyNamed = 4 };
inline int WorldBodyKey(unsigned int bodySerial, unsigned int bodyType, unsigned int listedSerial, unsigned int listedType, int named,
                        unsigned int* serial, unsigned int* type)
{
    *serial = 0; *type = 0;
    if (bodySerial == 0) return kWorldKeyNone;   /* no handle read: nothing to look up or to key by */
    if (named == 1 || listedSerial == 0) { *serial = bodySerial; *type = bodyType; return named == 1 ? kWorldKeyNamed : kWorldKeyOwn; }
    *serial = listedSerial; *type = listedType;
    return (listedSerial == bodySerial && listedType == bodyType) ? kWorldKeyListedSame : kWorldKeyListed;
}

// The lasting key in a CONTEXT (net/session.cpp OnContext): `off` is where the load age starts (after the platoon id); then the
// birth flag, the origin, the camp key {u32 kl <= 512, kl bytes} and the key {u32 serial, u32 type}. 1 = read (*serial / *type;
// 0 / 0 = the owner holds none), 0 = absent - an older sender without the camp key or without the key reads as no key.
inline int ContextLockKey(const char* p, size_t n, size_t off, unsigned int* serial, unsigned int* type)
{
    *serial = 0; *type = 0;
    if (p == 0 || n < off + 16) return 0;
    unsigned int kl = 0; std::memcpy(&kl, p + off + 12, 4);
    if (kl > 512u || n < off + 24 + (size_t)kl) return 0;
    std::memcpy(serial, p + off + 16 + kl, 4); std::memcpy(type, p + off + 20 + kl, 4);
    return 1;
}

}   // namespace dlglk

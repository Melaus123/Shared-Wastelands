#pragma once
/* src/common/raidcamprec.h - ONE RAID CAMPAIGN AS ONE WORLD-SERVER RECORD (T-1555, F2386 design A with C's claim-first step, manager
 * 2026-12-02), modelled on raidrollrec.h (the stand-in roller's record) and towntime.h.
 *
 * A raid campaign (a faction war manager's campaign object: kind, target, phase +0xC0, times +0x18 / +0x20, squads) lived only in the
 * memory and save of the game whose war manager started it (F2386, Read): a restart reloaded it unchecked, a crash lost every change
 * since that game's save, and another game could not see it - a rejoining player's own war manager rolled a second raid at a base
 * another game's raid already targeted (F2201 Confirmed, F2202 Read). Each campaign is now one record on the world server, written by
 * its starting game at each change (start, phase change, a squad joining or taken out, removal), read by every game.
 *
 * THE ID: raidcamp.<starter slot>.<serial>.<start hour, 16 hex digits>.<faction sid>
 *   - starter slot: the player slot of the game whose war manager started it (a profile keeps its slot for good - profiles.h);
 *   - serial: the campaign's number +0x08, taken from its war manager's counter at the start (decomp_9c8960:56-57). The save keeps the
 *     counter ('fwc id', decomp_9c59c0:36-38; load decomp_9c8ef0:86-90) and the load matches the squads' map to campaigns by this
 *     number (decomp_9c8ef0:427-430) - so it is the campaign's own number across its game's save and load (Read);
 *   - start hour: the raw bits of the in-game hour the start hook saw. A crash reload rewinds the counter (Inferred), so a number can
 *     be given again to a new campaign; the start hour makes that a new id, never a revived old record (manager 2026-12-02, item 3).
 *     The campaign's own times +0x18 / +0x20 are NOT used: the update rewrites both at every phase change (decomp_9c6220:89-90, 126-127);
 *   - faction sid: the raiding faction's GameData string id (last: a sid may hold dots).
 *
 * THE BYTES (the `.platoon` file on the world server, message 28 RECORD, sent at position 0,0,0 so it is placed in no area and goes
 * to every game), little-endian:
 *   u32 'RCM1' | u32 format | u32 generation | i32 writer slot | i32 starter slot | str faction | u32 serial | u64 start (raw f64) |
 *   str kind (the campaign kind's GameData sid) | str target (the target town's GameData sid) | i32 target owner slot (-1 = not a
 *   player's) | f32 tx | f32 tz (the target's ground spot) | i32 phase (0 travelling, 1 assault, 2 over) | f64 t18 | f64 t20 |
 *   u32 n (0..kRcSquadsMax) | n x str squad | (format 2 only) key targetKey. Each str = u32 length (1..kRcSidMax) + bytes, no
 *   control byte; the key = u32 length (0..kRcKeyMax) + bytes, no control byte. Nothing follows. Format 1 (no key) is still read, its
 *   key empty; every write is format 2.
 *   Cut short, unknown marker / format, a field out of range or bytes after the last field = REFUSED.
 *
 * THE TARGET'S KEY (targetKey), fixed when the campaign is claimed and never changed after: the town's data-record name alone does not
 *   tell towns apart - every player town is founded from one record and NPC town names repeat. A player's town: "outpost:<id>" with the
 *   world server's outpost id; any other town: the placed-town key (townverwire.h TvKey: record name + whole-metre position); EMPTY
 *   when not known (a player town whose outpost id is not known yet, a format-1 record). Two records hold the same target by
 *   RcSameTarget: both keys known - the keys equal; a key missing on a player's town - the same owner (the per-owner rule); otherwise
 *   the record name.
 *
 * THE WORLD SERVER'S RULE (RaidCampJudgeWrite) - one writer per campaign, compare-and-set:
 *   - the record names the sender as its writer, and its own fields make its id;
 *   - FIRST WRITE (no stored record): only from the starter; a live one (phase 0 / 1) is refused while another LIVE record holds the
 *     same faction and target (RcSameTarget) - THE CLAIM: the first live record per (faction, target base) wins (kBrRefuseSeedExists);
 *   - LATER WRITES: only from the stored writer - the starting game (review fold B: no hand-over; a record stays live while its
 *     starter's game is away, as single player keeps the raid in the save, and the starter's load resumes it); the kind and the target
 *     (its name and its key) never change; a generation above the stored one (the same bytes at the stored generation = a repeat); an OVER record is final.
 *   - THE STAND-IN CLOSE (T-1555 re-check fold): a STAND-IN record (its starter is not its target base's owner - the stand-in roller on
 *     the starter's game raided an offline player's base) may be closed by the TARGET BASE'S OWNER while the starter's game is not
 *     connected (RcOwnerMayClose): an over write naming the owner as writer, above the stored generation, nothing else changed. In
 *     single-player terms the owner's own war manager owns raids on its bases; a stand-in raid exists only while the owner was away -
 *     a starter that left for good would otherwise hold that faction off the owner's bases for ever. A starter that is its target's
 *     owner is never closed by another game (a raid paused in its own save, as single player).
 *   - never removed by a game. A refused write is answered with BOX_REFUSE; a refusal as older, at the stored generation or not the
 *     writer is also answered with the stored record (the game learns who writes it, or that it is over).
 *
 * THE GAME (src/coop-plugin/towngen.cpp, the RAIDREC block): the start hook skips the engine's start only while a live record of
 * another campaign holds (faction, target); before the records are all in it lets the start go (review fold A: the engine moved its
 * 6 h timer already - a skip would lose that raid) and the records-in check claims it then. A campaign's first write is its claim -
 * refused, the campaign goes through the engine's own removal. Every busy test reads the live records. At load, a campaign of the save
 * is matched to the record of its (faction, number) with the latest start hour AT OR BEFORE the loaded clock (review fold C); over or
 * written by another game = removed through the engine's own removal; none = claimed; this game's live records of that faction not
 * matched - started after the loaded clock (dead before a crash), or whose campaign the save does not hold - are closed.
 *
 * Pure: no engine memory, no Windows, no globals. C++03 (VS2010 v100).
 */

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "boxrec.h"   /* the byte helpers and the refusal reasons */

namespace raidcamprec {

const unsigned int kProtocol = 187;            /* 187: the world-server protocol (187 carried the raid campaign target key first; 185 raid campaign records; 184 on its branch before T-1547 merged) */

const unsigned int kRcMarker = 0x314D4352u;    /* 'R','C','M','1' little-endian */
const unsigned int kRcFormat = 2u;             /* written: the target key at the end */
const unsigned int kRcFormatNoKey = 1u;        /* still read: no target key */
const unsigned int kRcSidMax = 96u;
const unsigned int kRcKeyMax = 128u;           /* a record name (kRcSidMax) and "@x,z" in whole metres fit */
const unsigned int kRcSquadsMax = 64u;
const unsigned int kRcMaxBytes = 16384u;
const double kRcTimeMax = 1e9;
enum { kPhTravel = 0, kPhAssault = 1, kPhOver = 2 };
const int kRcOk = 0, kRcShort = 1, kRcBadMarker = 2, kRcBadFormat = 3, kRcBadRecord = 4, kRcTrailing = 5, kRcTooBig = 6;

struct RaidCampRec
{
    unsigned int generation;
    int writerSlot, starterSlot;
    std::string faction;
    unsigned int serial;
    unsigned long long startRaw;     /* the start hour's raw f64 bits */
    std::string kind, target;
    int targetOwner;                 /* the target's player slot; -1 = not a player's */
    float tx, tz;
    int phase;
    double t18, t20;
    std::vector<std::string> squads;
    std::string targetKey;           /* the target's key fixed at the claim (THE TARGET'S KEY above); empty = not known */
    RaidCampRec() : generation(0), writerSlot(0), starterSlot(0), serial(0), startRaw(0), targetOwner(-1), tx(0.0f), tz(0.0f), phase(kPhTravel), t18(0.0), t20(0.0) {}
};

inline double RcRawD(unsigned long long r) { double d; std::memcpy(&d, &r, 8); return d; }
inline unsigned long long RcDRaw(double d) { unsigned long long r; std::memcpy(&r, &d, 8); return r; }
inline bool RcSidOk(const std::string& s)
{
    if (s.empty() || s.size() > kRcSidMax) return false;
    for (size_t i = 0; i < s.size(); ++i) if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] == 0x7F) return false;
    return true;
}
/* a target key: empty, or up to kRcKeyMax bytes with no control byte */
inline bool RcKeyOk(const std::string& s)
{
    if (s.size() > kRcKeyMax) return false;
    for (size_t i = 0; i < s.size(); ++i) if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] == 0x7F) return false;
    return true;
}
/* a player's town's key: its world-server outpost id; 0 (not known) = empty */
inline std::string RcOutpostKey(unsigned int outpostId)
{
    if (outpostId == 0) return std::string();
    char b[32];
    std::sprintf(b, "outpost:%u", outpostId);
    return std::string(b);
}
inline bool RcHourOk(double h) { return h == h && h >= 0.0 && h <= kRcTimeMax; }
inline bool RcTimeOk(double t) { return t == t && t >= -kRcTimeMax && t <= kRcTimeMax; }
inline bool RcPosOk(float v) { return v == v && v > -1.0e7f && v < 1.0e7f; }

/* ---- the id ---- */
inline std::string MakeRaidCampId(int starterSlot, unsigned int serial, unsigned long long startRaw, const std::string& factionSid)
{
    if (!coopbrec::BrSlotOk(starterSlot) || !RcSidOk(factionSid) || !RcHourOk(RcRawD(startRaw))) return std::string();
    char b[80];
    std::sprintf(b, "raidcamp.%d.%u.%08X%08X.", starterSlot, serial, (unsigned int)(startRaw >> 32), (unsigned int)(startRaw & 0xFFFFFFFFull));
    return std::string(b) + factionSid;
}
inline std::string RaidCampIdOf(const RaidCampRec& r) { return MakeRaidCampId(r.starterSlot, r.serial, r.startRaw, r.faction); }
/* any spelling of the prefix counts (file names ignore case); only the spelling MakeRaidCampId makes parses */
inline bool IsRaidCampId(const std::string& id)
{
    static const char kPrefix[] = "raidcamp.";
    if (id.size() < 9) return false;
    for (size_t i = 0; i < 9; ++i) { char c = id[i]; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); if (c != kPrefix[i]) return false; }
    return true;
}
/* 1 = exactly a spelling MakeRaidCampId makes (its parts into the pointers that are not 0); 0 = not one */
inline int RaidCampIdParse(const std::string& id, int* starterSlot, unsigned int* serial, unsigned long long* startRaw, std::string* factionSid)
{
    if (id.size() < 9 || id.compare(0, 9, "raidcamp.") != 0) return 0;
    size_t at = 9;
    unsigned long long n[2] = { 0, 0 };
    for (int f = 0; f < 2; ++f)
    {
        const size_t s = at;
        while (at < id.size() && id[at] >= '0' && id[at] <= '9' && at - s < 10) { n[f] = n[f] * 10 + (unsigned)(id[at] - '0'); ++at; }
        if (at == s || at >= id.size() || id[at] != '.') return 0;
        ++at;
    }
    if (id.size() < at + 17 || id[at + 16] != '.') return 0;
    unsigned long long raw = 0;
    for (size_t i = 0; i < 16; ++i)
    {
        const char c = id[at + i];
        const int v = (c >= '0' && c <= '9') ? c - '0' : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
        if (v < 0) return 0;
        raw = (raw << 4) | (unsigned long long)v;
    }
    const std::string rest = id.substr(at + 17);
    if (n[0] > (unsigned long long)coopbrec::kBrMaxSlot || n[1] > 0xFFFFFFFFull) return 0;
    if (MakeRaidCampId((int)n[0], (unsigned int)n[1], raw, rest) != id) return 0;   /* no leading zero, slot and hour valid, sid valid */
    if (starterSlot) *starterSlot = (int)n[0];
    if (serial) *serial = (unsigned int)n[1];
    if (startRaw) *startRaw = raw;
    if (factionSid) *factionSid = rest;
    return 1;
}

/* ---- validity and bytes ---- */
inline bool RaidCampRecValid(const RaidCampRec& r)
{
    if (!coopbrec::BrSlotOk(r.writerSlot) || RaidCampIdOf(r).empty()) return false;
    if (!RcSidOk(r.kind) || !RcSidOk(r.target)) return false;
    if (r.targetOwner < -1 || r.targetOwner > (int)coopbrec::kBrMaxSlot) return false;
    if (!RcPosOk(r.tx) || !RcPosOk(r.tz) || r.phase < kPhTravel || r.phase > kPhOver || !RcTimeOk(r.t18) || !RcTimeOk(r.t20)) return false;
    if (r.squads.size() > kRcSquadsMax) return false;
    for (size_t i = 0; i < r.squads.size(); ++i) if (!RcSidOk(r.squads[i])) return false;
    return RcKeyOk(r.targetKey);
}
inline void RcPutF64(std::vector<char>* b, double d) { coopbrec::BrPutU64(b, RcDRaw(d)); }
inline void RcPutF32(std::vector<char>* b, float f) { unsigned int u = 0; std::memcpy(&u, &f, 4); coopbrec::BrPutU32(b, u); }
inline bool RcGetF64(const char* p, size_t size, size_t* off, double* d) { unsigned long long u = 0; if (!coopbrec::BrGet8(p, size, off, &u)) return false; *d = RcRawD(u); return true; }
inline bool RcGetF32(const char* p, size_t size, size_t* off, float* f) { unsigned int u = 0; if (!coopbrec::BrGet4(p, size, off, &u)) return false; std::memcpy(f, &u, 4); return true; }
inline bool RcGetStr(const char* p, size_t size, size_t* off, std::string* s, int* bad)
{
    unsigned int len = 0;
    if (!coopbrec::BrGet4(p, size, off, &len)) return false;
    if (len == 0 || len > kRcSidMax) { *bad = 1; return false; }
    if (size - *off < (size_t)len) return false;
    s->assign(p + *off, len);
    *off += len;
    return true;
}
/* false = nothing written (*out emptied): the record breaks RaidCampRecValid */
inline bool EncodeRaidCampRec(std::vector<char>* out, const RaidCampRec& r)
{
    if (out == 0) return false;
    out->clear();
    if (!RaidCampRecValid(r)) return false;
    coopbrec::BrPutU32(out, kRcMarker);
    coopbrec::BrPutU32(out, kRcFormat);
    coopbrec::BrPutU32(out, r.generation);
    coopbrec::BrPutU32(out, (unsigned int)r.writerSlot);
    coopbrec::BrPutU32(out, (unsigned int)r.starterSlot);
    coopbrec::BrPutStr(out, r.faction);
    coopbrec::BrPutU32(out, r.serial);
    coopbrec::BrPutU64(out, r.startRaw);
    coopbrec::BrPutStr(out, r.kind);
    coopbrec::BrPutStr(out, r.target);
    coopbrec::BrPutU32(out, (unsigned int)r.targetOwner);
    RcPutF32(out, r.tx);
    RcPutF32(out, r.tz);
    coopbrec::BrPutU32(out, (unsigned int)r.phase);
    RcPutF64(out, r.t18);
    RcPutF64(out, r.t20);
    coopbrec::BrPutU32(out, (unsigned int)r.squads.size());
    for (size_t i = 0; i < r.squads.size(); ++i) coopbrec::BrPutStr(out, r.squads[i]);
    coopbrec::BrPutU32(out, (unsigned int)r.targetKey.size());   /* the key may be empty: its length alone */
    out->insert(out->end(), r.targetKey.begin(), r.targetKey.end());
    return true;
}
/* kRcOk: *out holds the record; anything else: refused, *out untouched */
inline int DecodeRaidCampRec(const char* p, size_t size, RaidCampRec* out)
{
    if (p == 0 || size < 8u) return kRcShort;
    if (size > (size_t)kRcMaxBytes) return kRcTooBig;
    size_t off = 0;
    unsigned int marker = 0, format = 0;
    RaidCampRec r;
    coopbrec::BrGet4(p, size, &off, &marker);
    if (marker != kRcMarker) return kRcBadMarker;
    coopbrec::BrGet4(p, size, &off, &format);
    if (format != kRcFormat && format != kRcFormatNoKey) return kRcBadFormat;
    if (!coopbrec::BrGet4(p, size, &off, &r.generation) || !coopbrec::BrGet4(p, size, &off, &r.writerSlot) || !coopbrec::BrGet4(p, size, &off, &r.starterSlot))
        return kRcShort;
    int bad = 0;
    if (!RcGetStr(p, size, &off, &r.faction, &bad)) return bad ? kRcBadRecord : kRcShort;
    if (!coopbrec::BrGet4(p, size, &off, &r.serial) || !coopbrec::BrGet8(p, size, &off, &r.startRaw)) return kRcShort;
    if (!RcGetStr(p, size, &off, &r.kind, &bad)) return bad ? kRcBadRecord : kRcShort;
    if (!RcGetStr(p, size, &off, &r.target, &bad)) return bad ? kRcBadRecord : kRcShort;
    if (!coopbrec::BrGet4(p, size, &off, &r.targetOwner) || !RcGetF32(p, size, &off, &r.tx) || !RcGetF32(p, size, &off, &r.tz)
        || !coopbrec::BrGet4(p, size, &off, &r.phase) || !RcGetF64(p, size, &off, &r.t18) || !RcGetF64(p, size, &off, &r.t20)) return kRcShort;
    unsigned int n = 0;
    if (!coopbrec::BrGet4(p, size, &off, &n)) return kRcShort;
    if (n > kRcSquadsMax) return kRcBadRecord;
    for (unsigned int i = 0; i < n; ++i)
    {
        std::string s;
        if (!RcGetStr(p, size, &off, &s, &bad)) return bad ? kRcBadRecord : kRcShort;
        r.squads.push_back(s);
    }
    if (format == kRcFormat)
    {
        unsigned int klen = 0;
        if (!coopbrec::BrGet4(p, size, &off, &klen)) return kRcShort;
        if (klen > kRcKeyMax) return kRcBadRecord;
        if (size - off < (size_t)klen) return kRcShort;
        r.targetKey.assign(p + off, klen);
        off += klen;
    }
    if (off != size) return kRcTrailing;
    if (!RaidCampRecValid(r)) return kRcBadRecord;
    if (out) *out = r;
    return kRcOk;
}
inline const char* RaidCampDecodeWhy(int why)
{
    return why == kRcOk ? "ok" : why == kRcShort ? "cut short" : why == kRcBadMarker ? "not a raid campaign record (wrong marker)"
         : why == kRcBadFormat ? "an unknown format" : why == kRcBadRecord ? "a field out of range" : why == kRcTrailing ? "bytes after the last field"
         : why == kRcTooBig ? "larger than the byte cap" : "malformed";
}
inline int RcLive(const RaidCampRec& r) { return (r.phase == kPhTravel || r.phase == kPhAssault) ? 1 : 0; }
/* THE SAME TARGET - the busy test (the game) and the claim (the world server) ask the same question: 1 = raiders fa at target (ta
   record name, ka key, oa owner slot) and raiders fb at (tb, kb, ob) are the same raiders at the same town. Both keys known: the keys
   equal. A key missing and a player's town on either side: the same owner (the per-owner rule - a player's base is never told apart by
   its record name, which every player town shares). Otherwise (no key, no player's town): the record name. */
inline int RcSameTarget(const std::string& fa, const std::string& ta, const std::string& ka, int oa,
                        const std::string& fb, const std::string& tb, const std::string& kb, int ob)
{
    if (fa != fb) return 0;
    if (!ka.empty() && !kb.empty()) return ka == kb ? 1 : 0;
    if (oa >= 0 || ob >= 0) return oa == ob ? 1 : 0;
    return ta == tb ? 1 : 0;
}
inline int RcSameTargetOf(const RaidCampRec& a, const RaidCampRec& b) { return RcSameTarget(a.faction, a.target, a.targetKey, a.targetOwner, b.faction, b.target, b.targetKey, b.targetOwner); }
/* THE STAND-IN CLOSE (T-1555 re-check fold): 1 = slot `closer` may close the live record `r` - a stand-in record (its starter is not the
   target base's owner, the target is a player's), `closer` is that owner, the record still written by its starter, and the starter's
   game is not connected (starterPresent 0). The world server's judge and the owner's game ask the same question. */
inline int RcOwnerMayClose(const RaidCampRec& r, int closer, int starterPresent)
{
    return (RcLive(r) != 0 && r.targetOwner >= 0 && r.targetOwner != r.starterSlot && closer == r.targetOwner && r.writerSlot == r.starterSlot
            && starterPresent == 0) ? 1 : 0;
}

/* ---- the world server ---- */
/* One write of raid campaign record `id` from slot senderSlot. exists / storedGen / stored: a stored record, its generation and its
   decoded fields (stored may be 0 when exists is 0); sameBytes: the bytes equal the stored file; claimHeld: another LIVE record (not
   this id) holds the same faction and target (RcSameTarget); starterPresent: the stored record's starter's game is connected now (the stand-in close).
   coopbrec::kBrAccept, kBrRepeat (nothing to write) or a refusal reason. *out (when not 0) gets the decoded record when it read. */
inline int RaidCampJudgeWrite(const std::string& id, const char* p, size_t size, int senderSlot, int exists, unsigned int storedGen,
                              const RaidCampRec* stored, int sameBytes, int claimHeld, RaidCampRec* out, int starterPresent = 1)
{
    if (RaidCampIdParse(id, 0, 0, 0, 0) == 0) return coopbrec::kBrRefuseBadId;
    RaidCampRec r;
    if (DecodeRaidCampRec(p, size, &r) != kRcOk) return coopbrec::kBrRefuseUnreadable;
    if (out != 0) *out = r;
    if (RaidCampIdOf(r) != id) return coopbrec::kBrRefuseWrongBox;
    if (senderSlot < 0 || r.writerSlot != senderSlot) return coopbrec::kBrRefuseWriter;
    if (exists == 0 || stored == 0)
    {
        if (exists != 0) return coopbrec::kBrRefuseUnreadable;   /* a stored record that cannot be read is never written over blind */
        if (senderSlot != r.starterSlot) return coopbrec::kBrRefuseNotWriter;   /* only the starting game makes the record */
        if (RcLive(r) != 0 && claimHeld != 0) return coopbrec::kBrRefuseSeedExists;   /* THE CLAIM: the first live record per (faction, target) won */
        return coopbrec::kBrAccept;
    }
    if (stored->kind != r.kind || stored->target != r.target || stored->targetKey != r.targetKey) return coopbrec::kBrRefuseKindChange;
    if (RcLive(*stored) == 0) return (sameBytes != 0 && r.generation == storedGen) ? coopbrec::kBrRepeat : coopbrec::kBrRefuseNotWriter;   /* over is final */
    if (senderSlot != stored->writerSlot)
    {   /* one writer (review fold B: no hand-over) - but a stand-in record whose starter is absent may be CLOSED by its target base's
           owner (compare-and-set: over, above the stored generation, the target owner unchanged) */
        if (RcOwnerMayClose(*stored, senderSlot, starterPresent) == 0 || r.phase != kPhOver || r.targetOwner != stored->targetOwner) return coopbrec::kBrRefuseNotWriter;
        if (r.generation <= storedGen) return coopbrec::kBrRefuseOlder;
        return coopbrec::kBrAccept;
    }
    if (r.generation < storedGen) return coopbrec::kBrRefuseOlder;
    if (r.generation == storedGen) return (sameBytes != 0) ? coopbrec::kBrRepeat : coopbrec::kBrRefuseSameGen;
    return coopbrec::kBrAccept;
}
/* 1 = a refusal the world server answers with its stored record too (when one is stored) */
inline int RcRefusalSendsStored(int why)
{
    return (why == coopbrec::kBrRefuseOlder || why == coopbrec::kBrRefuseSameGen || why == coopbrec::kBrRefuseNotWriter || why == coopbrec::kBrRefuseKindChange) ? 1 : 0;
}

/* ---- the game: what it knows of one record (one write in flight; the latest wanted state kept to send after it) ---- */
const long long kRcInFlightMs = 60000;   /* a write unanswered this long is given up and sent again (raidrollrec.h review fold 3) */
struct RcKeep
{
    int haveAcc; RaidCampRec acc;     /* the last record the world server accepted or sent */
    int inflight; long long stamp; long long sentAtMs; RaidCampRec sent;   /* this game's write in flight */
    int pending; RaidCampRec want;    /* this game's latest state, not yet sent */
    unsigned int floorGen;            /* the stored generation a refusal named */
    int stopped;                      /* an always-failing refusal: nothing more sent until a record arrives */
    RcKeep() : haveAcc(0), inflight(0), stamp(0), sentAtMs(0), pending(0), floorGen(0), stopped(0) {}
};
/* this game's new state of the campaign: sent at the next RcTakeSend (the generation is set there) */
inline void RcQueue(RcKeep* k, const RaidCampRec& want) { k->want = want; k->pending = 1; }
/* 1 = a write is to be sent now: *out = the wanted state at one above every generation known (the accepted, a refusal's floor, the one
   in flight); 0 = nothing (none pending, one in flight, or stopped) */
inline int RcTakeSend(const RcKeep& k, RaidCampRec* out)
{
    if (k.pending == 0 || k.inflight != 0 || k.stopped != 0) return 0;
    unsigned int g = k.floorGen;
    if (k.haveAcc != 0 && k.acc.generation > g) g = k.acc.generation;
    if (k.sent.generation > g) g = k.sent.generation;
    *out = k.want;
    out->generation = g + 1u;
    return 1;
}
inline void RcOnSent(RcKeep* k, const RaidCampRec& sent, long long stamp, long long nowMs) { k->inflight = 1; k->sent = sent; k->stamp = stamp; k->sentAtMs = nowMs; k->pending = 0; }
/* the write could not be sent (no link, does not encode): it stays pending */
inline void RcOnNotSent(RcKeep* k, const RaidCampRec& want) { k->want = want; k->pending = 1; }
/* the world server stored this game's write sent with `stamp`. 1 = it was the write in flight */
inline int RcOnEcho(RcKeep* k, long long stamp)
{
    if (k->inflight == 0 || stamp != k->stamp) return 0;
    k->haveAcc = 1; k->acc = k->sent; k->inflight = 0;
    return 1;
}
/* a stored record arrived. 0 = older than the accepted one (ignored). The write in flight coming back (its generation and writer) is
   its acceptance; a record from another writer ends a stop */
inline int RcOnArrive(RcKeep* k, const RaidCampRec& a)
{
    if (k->haveAcc != 0 && (a.generation < k->acc.generation || (a.generation == k->acc.generation && a.writerSlot == k->acc.writerSlot))) return 0;
    k->haveAcc = 1; k->acc = a; k->stopped = 0;
    if (k->inflight != 0 && a.generation == k->sent.generation && a.writerSlot == k->sent.writerSlot) k->inflight = 0;
    else if (k->inflight != 0 && a.generation >= k->sent.generation) { k->inflight = 0; k->want = k->sent; k->pending = 1; }   /* overtaken: written again above it */
    return 1;
}
/* the refusal classes: written again above the stored generation / the claim lost (the campaign goes) / another game writes it or it
   is over (the campaign goes) / stopped */
enum { kRfStale = 0, kRfResend = 1, kRfClaimLost = 2, kRfForeign = 3, kRfStop = 4 };
inline const char* RcRefuseClassName(int c)
{
    return c == kRfResend ? "resend" : c == kRfClaimLost ? "claim lost" : c == kRfForeign ? "not this game's (another writer, or over)" : c == kRfStop ? "stopped" : "stale";
}
/* the world server refused a write. Acted on only when it answers the write in flight (its sent generation, or 0 for a reason that
   could not read the write). Returns the class. */
inline int RcOnRefuse(RcKeep* k, int why, unsigned int storedGen, unsigned int sentGen)
{
    if (k->inflight == 0 || !(sentGen == k->sent.generation || sentGen == 0u)) return kRfStale;
    k->inflight = 0;
    if (storedGen > k->floorGen) k->floorGen = storedGen;
    if (why == coopbrec::kBrRefuseOlder || why == coopbrec::kBrRefuseSameGen || why == coopbrec::kBrRefuseHeld)
    {
        if (k->pending == 0) { k->want = k->sent; k->pending = 1; }
        return kRfResend;
    }
    if (why == coopbrec::kBrRefuseSeedExists) { k->pending = 0; return kRfClaimLost; }
    if (why == coopbrec::kBrRefuseNotWriter || why == coopbrec::kBrRefuseWriter || why == coopbrec::kBrRefuseKindChange) { k->pending = 0; return kRfForeign; }
    k->stopped = 1;
    return kRfStop;
}
/* a new link, or the write in flight unanswered for kRcInFlightMs: given up and sent again. 1 = a write was in flight */
inline int RcGiveUpInFlight(RcKeep* k)
{
    if (k->inflight == 0) return 0;
    k->inflight = 0;
    if (k->pending == 0) { k->want = k->sent; k->pending = 1; }
    return 1;
}
inline int RcInFlightTimedOut(const RcKeep& k, long long nowMs, long long ms = kRcInFlightMs) { return (k.inflight != 0 && nowMs - k.sentAtMs >= ms) ? 1 : 0; }
/* the record as every game reads it: this game's own state when it writes the record (in flight or pending), else the accepted one.
   0 = nothing known */
inline const RaidCampRec* RcView(const RcKeep& k)
{
    if (k.pending != 0) return &k.want;
    if (k.inflight != 0) return &k.sent;
    return k.haveAcc != 0 ? &k.acc : 0;
}

/* ---- the game's decisions ---- */
/* THE START (the hooked engine start 0x9C8960): skipped only while a live record of ANOTHER campaign holds (faction, target). Review fold
   A: with the world server's records not all in it GOES unclaimed (kStGoLater) - the engine has moved its 6 h timer before the start
   (decomp_9ca440:180-185), so a skip would lose the raid; the records-in check claims it (a refused claim removes it) */
enum { kStGo = 0, kStGoLater = 1, kStHeld = 2 };
inline int RcStartDecide(int recordsIn, int heldLive) { return recordsIn == 0 ? kStGoLater : heldLive != 0 ? kStHeld : kStGo; }
/* REVIEW FOLD C - THE LOAD'S MATCH: a record of this game's (faction, number) matches a campaign of the loaded save only when it started
   at or before the loaded clock; one started after it was made before a crash and is dead (a crash takes the clock and the counter back
   together, so a new campaign can carry its number at an earlier hour) - never matched, closed */
inline int RcStartedByClock(double startHour, double clock) { return (startHour == startHour && clock == clock && startHour <= clock) ? 1 : 0; }
/* THE LOAD (a campaign found in this game's war manager after a load, not made here since): haveRecord / live / writerIsMe of its
   record. kLdClaim: no record - claimed as at a start; kLdKeep: this game's live record - it runs on; kLdHold: over, or written by
   another game - held back (the engine's own removal) */
enum { kLdClaim = 0, kLdKeep = 1, kLdHold = 2 };
inline int RcLoadDecide(int haveRecord, int live, int writerIsMe)
{
    if (haveRecord == 0) return kLdClaim;
    if (live == 0 || writerIsMe == 0) return kLdHold;
    return kLdKeep;
}
/* A LOST CAMPAIGN: a live record this game started and writes whose number is at or above its war manager's reloaded counter was made
   after the save that was loaded (the counter only grows within a run) and is in no war manager any more - closed (phase over) */
inline int RcLostAtLoad(int live, int starterIsMe, int writerIsMe, unsigned int serial, unsigned int counter)
{
    return (live != 0 && starterIsMe != 0 && writerIsMe != 0 && serial >= counter) ? 1 : 0;
}
/* REVIEW FOLD B: a live record is closed only by its starter - the engine's end (phase over / removal) or the starter's load not
   finding its campaign in the save; while the starter's game is away it stays live and keeps the base busy. 1 = this game closes it */
inline int RcCloseAtLoad(int live, int starterIsMe, int writerIsMe, int matched) { return (live != 0 && starterIsMe != 0 && writerIsMe != 0 && matched == 0) ? 1 : 0; }
/* THE STAND-IN CLOSE (T-1555 re-check fold), the owner's game: the over write it sends for a stand-in record of its own base whose
   starter's game is not connected - the stored record with phase over and this game as writer (the generation is set at the send).
   0 = not this game's to close (RcOwnerMayClose) */
inline int RcOwnerCloseWrite(const RaidCampRec& stored, int me, int starterPresent, RaidCampRec* out)
{
    if (RcOwnerMayClose(stored, me, starterPresent) == 0) return 0;
    *out = stored;
    out->phase = kPhOver;
    out->writerSlot = me;
    return 1;
}

}  // namespace raidcamprec

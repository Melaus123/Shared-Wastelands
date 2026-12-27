#pragma once
/* inv5 (docs: .modding/investigations/inv5-ground-items-design.md section 2) - THE GROUND KEY.
   A ground item has no instance id and its hand is minted per process, so neither names it across two games.
   It is named by content, the way P7n's box key names a box:

       G|<base sid>@<sector x>,<sector y>@<x*10>,<z*10>,<y*10>        (tenths of a world unit)

   x, y, z are RootObjectBase::pos +0x48/+0x4C/+0x50 (y is height). Quantity and quality are NOT in the key (a partial
   pickup changes quantity in place and must keep the name); they ride beside it as a cross-check.
   Same key twice (two identical drops from one spot) = a small bag of interchangeable items, matched by quantity
   first, then quality rounded to 0.01, then any (GroundBagPick). A near miss (no exact key) = the nearest item of the
   same sid within 0.5 units (GroundKeyNear) and is counted as `fuzzy`.
   PURE: no CRT, no locale, no allocation - callable from a detour on any thread, and swept by src/coop-test.
   The sector is the CALLER's (zones.cpp SectorOf) so this header needs nothing from the plugin. */

namespace coopground {

const int kGroundKeyCap = 160;          /* room for any NAME (a key and its id tail, below); T-1533 D1: was 128, the key alone */
const int kGroundKeyBodyCap = 128;      /* room for any KEY this header composes (the sid is hashed past kGroundSidRoom-ish) - unchanged by
                                           T-1533 D1, so every key composes exactly as before and an old record's names still match */
const int kGroundSidRoom = 96;
const long kGroundNearTenths = 5;       /* 0.5 world units */

/* Tenths of a unit, rounded half away from zero. *ok 0 = not a plausible world coordinate (NaN included). */
inline long GroundTenths(float v, int* ok)
{
    if (!(v > -1.0e7f && v < 1.0e7f)) { *ok = 0; return 0; }
    const double t = (double)v * 10.0;
    *ok = 1;
    return (long)(t >= 0.0 ? (t + 0.5) : (t - 0.5));
}
/* FNV-1a 32 over the sid's bytes - used only when the whole key would not fit. */
inline unsigned int GroundSidHash32(const char* s)
{
    unsigned int h = 2166136261u;
    for (; *s != 0; ++s) { h ^= (unsigned int)(unsigned char)*s; h *= 16777619u; }
    return h;
}
/* Appenders: return the new length or -1 (carried forward), so one test at the end covers a compose. */
inline int GroundAppendStr(char* out, int cap, int at, const char* s)
{
    if (at < 0) return -1;
    while (*s != 0) { if (at >= cap - 1) return -1; out[at++] = *s++; }
    out[at] = 0;
    return at;
}
inline int GroundAppendLong(char* out, int cap, int at, long v)
{
    if (at < 0) return -1;
    char tmp[24];
    int n = 0;
    unsigned long u = (v < 0) ? (unsigned long)(0 - (unsigned long)v) : (unsigned long)v;
    if (v < 0) { at = GroundAppendStr(out, cap, at, "-"); if (at < 0) return -1; }
    do { tmp[n++] = (char)('0' + (int)(u % 10u)); u /= 10u; } while (u != 0 && n < 20);
    while (n > 0) { if (at >= cap - 1) return -1; out[at++] = tmp[--n]; }
    out[at] = 0;
    return at;
}
inline int GroundAppendHex8(char* out, int cap, int at, unsigned int v)
{
    if (at < 0) return -1;
    const char* const hex = "0123456789abcdef";
    for (int i = 7; i >= 0; --i) { if (at >= cap - 1) return -1; out[at++] = hex[(v >> (i * 4)) & 0xFu]; }
    out[at] = 0;
    return at;
}

struct GroundKeyParts
{
    char sid[kGroundSidRoom];   /* the base record sid, or "#<8 hex>" when it had to be hashed */
    int sx, sy;
    long x10, z10, y10;
};

inline void GroundCopySid(char* dst, int cap, const char* src)
{
    int i = 0;
    for (; src[i] != 0 && i < cap - 1; ++i) dst[i] = src[i];
    dst[i] = 0;
}

/* Compose the key. 1 = composed with the sid as is, 2 = composed with the sid hashed ("#" + 8 hex), 0 = not
   composable (implausible position, empty sid, or no room at all). `parts` (optional) receives the pieces. */
inline int GroundKeyCompose(char* out, int cap, const char* sid, int sx, int sy, float x, float y, float z,
                            GroundKeyParts* parts)
{
    if (out == 0 || cap <= 0) return 0;
    out[0] = 0;
    if (cap > kGroundKeyBodyCap) cap = kGroundKeyBodyCap;   /* T-1533 D1: a key never grows past the room it had, whatever the buffer */
    if (sid == 0 || sid[0] == 0) return 0;
    int okx = 0, oky = 0, okz = 0;
    GroundKeyParts p;
    p.x10 = GroundTenths(x, &okx);
    p.y10 = GroundTenths(y, &oky);
    p.z10 = GroundTenths(z, &okz);
    if (okx == 0 || oky == 0 || okz == 0) return 0;
    p.sx = sx; p.sy = sy;
    int result = 1;
    char hashed[16];
    const char* use = sid;
    int len = 0;
    while (sid[len] != 0 && len < kGroundSidRoom) ++len;
    int pass = 0;
    if (len >= kGroundSidRoom)
    {   /* a sid the parts cannot hold is hashed at once, so every key this composes parses back */
        int hat = 0;
        hat = GroundAppendStr(hashed, (int)sizeof hashed, hat, "#");
        hat = GroundAppendHex8(hashed, (int)sizeof hashed, hat, GroundSidHash32(sid));
        if (hat < 0) return 0;
        use = hashed; result = 2; pass = 1;
    }
    for (; pass < 2; ++pass)
    {
        int at = 0;
        at = GroundAppendStr(out, cap, at, "G|");
        at = GroundAppendStr(out, cap, at, use);
        at = GroundAppendStr(out, cap, at, "@");
        at = GroundAppendLong(out, cap, at, (long)sx);
        at = GroundAppendStr(out, cap, at, ",");
        at = GroundAppendLong(out, cap, at, (long)sy);
        at = GroundAppendStr(out, cap, at, "@");
        at = GroundAppendLong(out, cap, at, p.x10);
        at = GroundAppendStr(out, cap, at, ",");
        at = GroundAppendLong(out, cap, at, p.z10);
        at = GroundAppendStr(out, cap, at, ",");
        at = GroundAppendLong(out, cap, at, p.y10);
        if (at >= 0)
        {
            GroundCopySid(p.sid, kGroundSidRoom, use);
            if (parts != 0) *parts = p;
            return result;
        }
        if (use == hashed) break;
        int hat = 0;
        hat = GroundAppendStr(hashed, (int)sizeof hashed, hat, "#");
        hat = GroundAppendHex8(hashed, (int)sizeof hashed, hat, GroundSidHash32(sid));
        if (hat < 0) break;
        use = hashed;
        result = 2;
    }
    out[0] = 0;
    return 0;
}

/* Parse a key back into its pieces. 1 = parsed, 0 = malformed. */
inline int GroundParseLong(const char* s, int* i, long* out, char stop)
{
    int neg = 0;
    if (s[*i] == '-') { neg = 1; ++(*i); }
    if (s[*i] < '0' || s[*i] > '9') return 0;
    unsigned long long v = 0;
    int digits = 0;
    while (s[*i] >= '0' && s[*i] <= '9') { v = v * 10u + (unsigned long long)(s[*i] - '0'); ++(*i); if (++digits > 10) return 0; }
    if (s[*i] != stop) return 0;
    /* review-inv5p0 LOW: `long` is 32 bits on this compiler - a number outside it is MALFORMED, never wrapped */
    if (v > (neg ? 2147483648ULL : 2147483647ULL)) return 0;
    *out = neg ? (long)(0 - (long long)v) : (long)v;
    return 1;
}
/* ---- T-1533 D1: THE GROUND ITEM'S OWN ID ----
   Every ground item a game drops gets its own 64-bit id at the drop, minted by the dropping game from a block of numbers the world
   server granted it (src/common/groundid.h): (the game's seat << 32) | a counter from 1 - never 0. The item's NAME (groundname.h) is
   then its first published key with the id as a tail - "<key>^<16 lower-case hex>" - and every message, record row, gone row and
   hand-over line that carries the name carries the id. Matching is by the id; the key part only routes (its sector), places the item
   (its tenths) and checks the sid. A name with no tail is an item named before ids (an old record's row, an old gone row) or never
   named (world loot its area's holder has not yet published): only those are matched by key and by quantity / quality. */
const char kGroundIdMark = '^';
const int kGroundIdHex = 16;
inline int GroundHexVal(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    return -1;
}
inline int GroundStrLen(const char* s) { int n = 0; if (s != 0) while (s[n] != 0) ++n; return n; }
/* the length of the name's key part: the whole text when it carries no well-formed id tail ('^' + 16 lower-case hex, not all zero) */
inline int GroundNameBaseLen(const char* n)
{
    const int len = GroundStrLen(n);
    if (len < kGroundIdHex + 2 || n[len - kGroundIdHex - 1] != kGroundIdMark) return len;
    int nonZero = 0;
    for (int i = len - kGroundIdHex; i < len; ++i) { const int v = GroundHexVal(n[i]); if (v < 0) return len; if (v != 0) nonZero = 1; }
    return nonZero != 0 ? len - kGroundIdHex - 1 : len;
}
/* the name's id, 0 = it carries none */
inline unsigned long long GroundNameIdOf(const char* n)
{
    const int len = GroundStrLen(n);
    if (GroundNameBaseLen(n) == len) return 0;
    unsigned long long v = 0;
    for (int i = len - kGroundIdHex; i < len; ++i) v = (v << 4) | (unsigned long long)GroundHexVal(n[i]);
    return v;
}
/* "^" + 16 hex appended at `at`; the new length or -1 (id 0 is never written) */
inline int GroundNameAppendId(char* out, int cap, int at, unsigned long long id)
{
    if (at < 0 || id == 0) return -1;
    at = GroundAppendStr(out, cap, at, "^");
    at = GroundAppendHex8(out, cap, at, (unsigned int)(id >> 32));
    return GroundAppendHex8(out, cap, at, (unsigned int)(id & 0xFFFFFFFFull));
}
/* ONE ITEM? Two names with ids: the same id. Otherwise (one or both from before ids): the same key part - the carry-over match of an
   old name to the name its item was given an id under. 1 same, 0 not. */
inline int GroundNameSame(const char* a, const char* b)
{
    if (a == 0 || b == 0) return 0;
    const unsigned long long ia = GroundNameIdOf(a), ib = GroundNameIdOf(b);
    if (ia != 0 && ib != 0) return ia == ib ? 1 : 0;
    const int la = GroundNameBaseLen(a), lb = GroundNameBaseLen(b);
    if (la != lb || la == 0) return 0;
    for (int i = 0; i < la; ++i) if (a[i] != b[i]) return 0;
    return 1;
}
inline int GroundKeyParse(const char* key, GroundKeyParts* out)
{
    if (key == 0 || out == 0 || key[0] != 'G' || key[1] != '|') return 0;
    const char endAt = (key[GroundNameBaseLen(key)] != 0) ? kGroundIdMark : (char)0;   /* T-1533 D1: a name's id tail ends the key part */
    int i = 2, n = 0;
    while (key[i] != 0 && key[i] != '@') { if (n >= kGroundSidRoom - 1) return 0; out->sid[n++] = key[i++]; }
    out->sid[n] = 0;
    if (n == 0 || key[i] != '@') return 0;
    ++i;
    long sx = 0, sy = 0;
    if (!GroundParseLong(key, &i, &sx, ',')) return 0; ++i;
    if (!GroundParseLong(key, &i, &sy, '@')) return 0; ++i;
    if (!GroundParseLong(key, &i, &out->x10, ',')) return 0; ++i;
    if (!GroundParseLong(key, &i, &out->z10, ',')) return 0; ++i;
    if (!GroundParseLong(key, &i, &out->y10, endAt)) return 0;
    out->sx = (int)sx; out->sy = (int)sy;
    return 1;
}

inline int GroundSidEqual(const char* a, const char* b)
{
    int i = 0;
    for (; a[i] != 0 && b[i] != 0; ++i) if (a[i] != b[i]) return 0;
    return a[i] == b[i] ? 1 : 0;
}
/* the key text of `p` (GroundKeyCompose's form); 1 = it fits */
inline int GroundKeyText(const GroundKeyParts& p, char* out, int cap)
{
    if (out == 0 || cap <= 0) return 0;
    out[0] = 0;
    if (cap > kGroundKeyBodyCap) cap = kGroundKeyBodyCap;
    int at = GroundAppendStr(out, cap, 0, "G|");
    at = GroundAppendStr(out, cap, at, p.sid);
    at = GroundAppendStr(out, cap, at, "@");
    at = GroundAppendLong(out, cap, at, (long)p.sx);
    at = GroundAppendStr(out, cap, at, ",");
    at = GroundAppendLong(out, cap, at, (long)p.sy);
    at = GroundAppendStr(out, cap, at, "@");
    at = GroundAppendLong(out, cap, at, p.x10);
    at = GroundAppendStr(out, cap, at, ",");
    at = GroundAppendLong(out, cap, at, p.z10);
    at = GroundAppendStr(out, cap, at, ",");
    at = GroundAppendLong(out, cap, at, p.y10);
    if (at >= 0 && p.sid[0] != 0) return 1;
    out[0] = 0;
    return 0;
}
/* 1 = the same key (every component equal). */
inline int GroundKeySame(const GroundKeyParts& a, const GroundKeyParts& b)
{
    return (GroundSidEqual(a.sid, b.sid) && a.sx == b.sx && a.sy == b.sy && a.x10 == b.x10 && a.z10 == b.z10 && a.y10 == b.y10) ? 1 : 0;
}
/* WHICH OBJECT: the five words of an object's own hand (type, container, stamp, index, serial - the engine gives a new object new ones).
   An item that slides stays the same object at the same address however far it goes; an address given to another object carries other
   words. ok 0 = not read, or the object has no hand of its own: then only the address and the place can tell. */
struct ObjId { unsigned int w[5]; int ok; ObjId() : ok(0) { for (int i = 0; i < 5; ++i) w[i] = 0; } };
inline ObjId ObjIdOf(int readOk, const unsigned int* w5)
{
    ObjId o;
    if (readOk == 0 || w5[0] == 0xBu || (w5[1] | w5[2] | w5[3] | w5[4]) == 0) return o;   /* 0xB: the hand type of an empty hand */
    for (int i = 0; i < 5; ++i) o.w[i] = w5[i];
    o.ok = 1;
    return o;
}
/* 1 = both known and not the same: two objects, whatever address and place say */
inline int ObjIdDiffer(const ObjId& a, const ObjId& b)
{
    if (a.ok == 0 || b.ok == 0) return 0;
    for (int i = 0; i < 5; ++i) if (a.w[i] != b.w[i]) return 1;
    return 0;
}
/* 1 = both known and the same */
inline int ObjIdSame(const ObjId& a, const ObjId& b)
{
    if (a.ok == 0 || b.ok == 0) return 0;
    for (int i = 0; i < 5; ++i) if (a.w[i] != b.w[i]) return 0;
    return 1;
}
/* The squared distance in tenths when the sid is the same, else -1. The sector is NOT compared: two items either
   side of a sector line 0.1 units apart are near. */
inline long long GroundKeyDist2(const GroundKeyParts& a, const GroundKeyParts& b)
{
    if (!GroundSidEqual(a.sid, b.sid)) return -1;
    const long long dx = (long long)a.x10 - b.x10, dz = (long long)a.z10 - b.z10, dy = (long long)a.y10 - b.y10;
    return dx * dx + dz * dz + dy * dy;
}
/* ground5 fold 2 (T629): the HORIZONTAL distance squared in tenths (x, z) between two keys of the same sid, -1 for another sid. A
   dropped item's height changes as it falls and settles (T629: a dismantle refund placed at its piece's height 3065.5 landed at
   1532.9), so the drop road's address match does not compare heights. */
inline long long GroundKeyDist2XZ(const GroundKeyParts& a, const GroundKeyParts& b)
{
    if (!GroundSidEqual(a.sid, b.sid)) return -1;
    const long long dx = (long long)a.x10 - b.x10, dz = (long long)a.z10 - b.z10;
    return dx * dx + dz * dz;
}
/* The height difference in tenths between two keys (their y components), never negative. */
inline long long GroundKeyDy(const GroundKeyParts& a, const GroundKeyParts& b)
{
    const long long d = (long long)a.y10 - (long long)b.y10;
    return d < 0 ? -d : d;
}
/* 1 = a near miss: same sid, NOT the same key, within kGroundNearTenths (0.5 units). */
inline int GroundKeyNear(const GroundKeyParts& a, const GroundKeyParts& b)
{
    if (GroundKeySame(a, b)) return 0;
    const long long d2 = GroundKeyDist2(a, b);
    return (d2 >= 0 && d2 <= (long long)kGroundNearTenths * kGroundNearTenths) ? 1 : 0;
}
/* Quality to hundredths, for the bag match (quality is a float in 0..~1.x). */
inline int GroundQ100(float q)
{
    if (!(q > -1.0e6f && q < 1.0e6f)) return -1;
    const double t = (double)q * 100.0;
    return (int)(t >= 0.0 ? (t + 0.5) : (t - 0.5));
}
/* THE MATCH RANK of a candidate against a wanted quantity and quality (hundredths): 0 = both equal, 1 = the quantity equal,
   2 = the quality equal, 3 = neither. */
inline int GroundBagRank(int qty, int q100, int wantQty, int wantQ100)
{
    const int sq = (qty == wantQty) ? 1 : 0, sl = (q100 == wantQ100) ? 1 : 0;
    return (sq && sl) ? 0 : sq ? 1 : sl ? 2 : 3;
}
/* THE BAG MATCH under one key: among n candidates (already known to share the key), the index of the one to use -
   first equal quantity AND quality, then equal quantity, then equal quality, then the first; -1 when n <= 0.
   `taken[i]` != 0 skips a candidate already matched (0 = none taken). */
inline int GroundBagPick(const int* qty, const int* q100, const int* taken, int n, int wantQty, int wantQ100)
{
    int best = -1, bestRank = 99;
    for (int i = 0; i < n; ++i)
    {
        if (taken != 0 && taken[i] != 0) continue;
        const int rank = GroundBagRank(qty[i], q100[i], wantQty, wantQ100);
        if (rank < bestRank) { bestRank = rank; best = i; }
    }
    return best;
}
/* THE NEAR ORDER among items of one sid lying within kGroundNearTenths of a wanted key measured flat: 1 = candidate A (match
   rank, height difference, flat distance squared) is a better match than B - the better match rank (GroundBagRank) first, then
   the smaller height difference (GroundKeyDy), then the smaller flat distance. */
inline int GroundNearBetter(int rankA, long long dyA, long long d2A, int rankB, long long dyB, long long d2B)
{
    if (rankA != rankB) return rankA < rankB ? 1 : 0;
    if (dyA != dyB) return dyA < dyB ? 1 : 0;
    return d2A < d2B ? 1 : 0;
}
/* T-1129: THE DROP RECORD'S PICK - 1 = candidate A (flat distance squared, height difference) is a better match for one of this
   game's own drop records than B. A drop record's key is taken as the item leaves the hand, before it falls (T629: placed at 3065.5,
   landed at 1532.9), so its height is no evidence on its own: the smaller flat distance first, as the drop road's match; the height
   difference decides only when the flat distances tie - a pile's items lie at one flat spot at different heights. */
inline int GroundDropPickBetter(long long d2A, long long dyA, long long d2B, long long dyB)
{
    if (d2A != d2B) return d2A < d2B ? 1 : 0;
    return dyA < dyB ? 1 : 0;
}
/* T-1129: among n candidate keys (taken[i] != 0 skipped; taken 0 = none taken) the index of the one a drop record `rec` matches by
   nearness: the same sid within kGroundNearTenths flat of rec, in GroundDropPickBetter order with each candidate's height compared
   to refY10 (the item's last-seen height here when known, else the record's own); a full tie keeps the first listed. -1 = none. */
inline int GroundDropPick(const GroundKeyParts* cand, const unsigned char* taken, int n, const GroundKeyParts& rec, long refY10)
{
    const long long nearMax = (long long)kGroundNearTenths * kGroundNearTenths;
    int best = -1;
    long long bD = 0, bDy = 0;
    for (int i = 0; i < n; ++i)
    {
        if (taken != 0 && taken[i] != 0) continue;
        const long long d2 = GroundKeyDist2XZ(cand[i], rec);
        if (d2 < 0 || d2 > nearMax) continue;
        const long long dy0 = (long long)cand[i].y10 - (long long)refY10;
        const long long dy = dy0 < 0 ? -dy0 : dy0;
        if (best < 0 || GroundDropPickBetter(d2, dy, bD, bDy) != 0) { best = i; bD = d2; bDy = dy; }
    }
    return best;
}

/* inv5 phase 1: the position a receiver places a created ground item at - the key's own tenths. No float rides on the wire;
   a float rebuilt from its tenths rounds back to the same tenths for any plausible world coordinate (offline test), so both
   games name the item the same. */
inline void GroundKeyPos(const GroundKeyParts& p, float* xyz)
{
    xyz[0] = (float)((double)p.x10 / 10.0);
    xyz[1] = (float)((double)p.y10 / 10.0);
    xyz[2] = (float)((double)p.z10 / 10.0);
}
/* inv5 phase 1 (protocol 72): ITEM_CONFIRM ok 0 may end with {u32 kGroundReasonTag, u8 reason} - why a ground request was
   refused. The tag is the bytes 'G','N','D','1' as a little-endian u32. */
const unsigned int kGroundReasonTag = 0x31444E47u;
const int kGroundReasonNotHolder = 1, kGroundReasonNotFound = 2;
/* inv5p1 fold (review-inv5p1 6/7): 3 = the holder is handing that item over (or picking it up) right now - ask again later;
   4 = the holder has the item but cannot read its fields or pack. Neither ever destroys the requester's copy: asked again, and at the
   bound the item goes back on the requester's ground where it lay (groundshow.h). */
const int kGroundReasonBusy = 3, kGroundReasonUnreadable = 4;
/* 5 = no item on the holder's ground carries the TAKE's name and the holder does not know that name left (a game started
   again keeps no names) - the requester asks again and then keeps its copy; it never removes it (coopgshow::SettleAction). */
const int kGroundReasonUnknownName = 5;

/* P2/P3/P4 (inv5 phase 2): every engine road that puts an item on the ground goes through the ONE drop road (items.cpp GrNoteDrop ->
   the drain's GrOnDropFound). `from` names the road, for the counters and the log; the route is the same for all of them. */
const int kGroundFromPlayer = 0, kGroundFromAnimal = 1, kGroundFromSpill = 2, kGroundFromRefund = 3, kGroundFromOverflow = 4;
const int kGroundFromCount = 5;
const int kGroundRouteIgnore = 0, kGroundRouteAdd = 1, kGroundRoutePut = 2, kGroundRouteRemoveLocal = 3;
/* a building source (box/building spill 0x54DBA0, dismantle refund 0x29DBD0): 0 this game's own piece (its player faction owns it),
   1 a copy of another game's piece (a stand-in faction owns it), 2 a copy while the mod itself applies another game's change to it
   (a REMOVE / STATE), 3 (ground5 fold 1, F2) anything else - an NPC's box, a town building, a piece nobody owns: every game runs it,
   so only the area holder's own spill of it is announced */
const int kGroundSrcOwn = 0, kGroundSrcCopy = 1, kGroundSrcCopyApplying = 2, kGroundSrcWorld = 3;
inline int GroundFromBuilding(int from) { return (from == kGroundFromSpill || from == kGroundFromRefund) ? 1 : 0; }
inline int GroundBuildingSource(int isCopy, int isOwn, int modApplying)
{
    if (isCopy != 0) return modApplying != 0 ? kGroundSrcCopyApplying : kGroundSrcCopy;
    return isOwn != 0 ? kGroundSrcOwn : kGroundSrcWorld;
}
/* ground5 fold 1 (F5): the spill detour's source - an items apply (the mod applying another game's item change) marks only a COPY's
   spill as the mod's own; this game's own box, or an NPC's, keeps its source */
inline int GroundSpillSource(int bldSrc, int itemsApplying) { return (bldSrc == kGroundSrcCopy && itemsApplying != 0) ? kGroundSrcCopyApplying : bldSrc; }
/* ground5 fold 1 (F3): ANY copy's spill is removed here (its owner's game spills the real items) - a wall run's deferred flush, or the
   engine taking a copy apart, spills outside the mod's own REMOVE apply too */
inline int GroundSrcRemovedHere(int bldSrc) { return (bldSrc == kGroundSrcCopy || bldSrc == kGroundSrcCopyApplying) ? 1 : 0; }
/* T-1615 review fold 1: a copy this game dismantles as the copy's writer (a member's dismantle while the owner's game is away, this game
   the area's holder - build.cpp BdDismantleAskDrain) drops its refund and spill as this game's own: announced to every game, the one drop
   of those items (the other games' copies and the owner's later take-down go by the removal road, which empties the materials first) */
inline int GroundCopyDismantledHereSource(int bldSrc, int writerDismantles) { return (writerDismantles != 0 && bldSrc == kGroundSrcCopy) ? kGroundSrcOwn : bldSrc; }
/* T-1615 re-check fold A: this game's own piece taken down under a removal mark (build.cpp's REMOVE road, PcaOwnRemoveQueue) - the mark's
   writer dropped its contents when it dismantled the piece (its refund and box spill announced as that game's own), so this game's
   spill of it is removed here, as its delivered materials are zeroed first: the items are never dropped twice */
inline int GroundOwnMarkRemovalSource(int bldSrc, int markRemoval) { return (markRemoval != 0 && bldSrc == kGroundSrcOwn) ? kGroundSrcCopyApplying : bldSrc; }
/* the character roads (CharacterHuman::dropItem 0x5C9CB0, CharacterAnimal::dropItem 0x5C9A10): an item that was NOT listed in
   the dropper's own inventory before the drop is the full-inventory overflow - giveItem (vt +0x168, 0x5CA970) with dropOnFail ->
   Inventory::addItem 0x745140 -> Inventory::dropItem 0x745250 -> the owner's dropItem (build/decomp_5ca970.txt, decomp_745140.txt) */
inline int GroundCharDropFrom(int animal, int wasInOwnInv)
{
    if (wasInOwnInv == 0) return kGroundFromOverflow;
    return animal != 0 ? kGroundFromAnimal : kGroundFromPlayer;
}
/* T-931: a drag out of a box / cart / machine / campfire window onto the ground. The window's Inventory::dropItem 0x745250 calls the
   building's dropItem 0x54DBA0 (the spill road) FIRST and removes the item (0x749E10, which clears "in an inventory" +0xD8) AFTER
   (decomp_745250:6,10). 1 = the spill left the item physical in the world but still flagged in an inventory: it waits for that
   removal; 0 = noted at once, as before. */
inline int GroundSpillWaitsRemoval(int physical, int inInv) { return (physical == 1 && inInv != 0) ? 1 : 0; }
/* F2629 re-check fold (b): the mod's own call of a building's spill (items.cpp GrBuildingSpillPod) notes the drop itself only when the
   engine's call noted none - the spill may hand the item to its owner's drop (a trader's building: a character's dropItem, hooked), whose
   note already announced it; each note names the item anew, so a second would be a second ground add. notedInCall: the drop-seen count
   rose during the call. 1 = note it here. */
inline int SpillNoteHere(int notedInCall) { return (notedInCall == 0) ? 1 : 0; }
/* the one spill waiting for its removal (main thread; one window drop at a time). Take: 1 = the removal of THE waiting item - the slot
   is emptied, so the drop is noted once; any other item leaves it waiting. Clear: 1 = an entry was waiting and is given up (the next
   spill, or the next ground drain, came before its removal). */
struct GroundSpillWait { unsigned long long item; int set; };
inline void GroundSpillWaitPut(GroundSpillWait* w, unsigned long long item) { w->item = item; w->set = (item != 0) ? 1 : 0; }
inline int GroundSpillWaitTake(GroundSpillWait* w, unsigned long long item)
{
    if (w->set == 0 || item == 0 || w->item != item) return 0;
    w->set = 0; w->item = 0;
    return 1;
}
inline int GroundSpillWaitClear(GroundSpillWait* w)
{
    const int was = w->set;
    w->set = 0; w->item = 0;
    return was;
}
/* the one route. holderMine: this game holds the item's area. own: the source is this game's own (its own character; a building
   its player faction owns). selfApply: the item was spilled by a copy (ground5 fold 1 F3: during the mod's own apply of another
   game's change or not) - the owner's game spills the real one and routes it, so this game's spill is removed here and never
   announced or PUT. world (ground5 fold 1 F2): an NPC's / the world's building. worldRemovable (ground5 fold 2, the re-check of
   fold 1 HIGH a/b): the holder spills that same item too - ANOTHER game definitely holds the area AND it is the engine taking the
   building apart (the spill road, the piece dismantled or destroyed); only then is this game's spill removed. Every other world
   spill - a player's drag out of an NPC box or mine node that no hold names (not paired yet, not nameable, an item in a pack, no
   ground hooks), a full NPC box's overflow (the same spill road, the piece whole), a world piece's dismantle refund, ground nobody
   holds or no answer - is one only this game made: PUT with no taker (worst case a duplicate, never a loss). A drag a box hold names
   makes no spill here (F2629: items.cpp HdGroundReleaseSkip) - the writer drops it on its ground for a ground LAND. */
inline int GroundNewItemRoute(int holderMine, int own, int selfApply, int world, int worldRemovable)
{
    if (selfApply != 0) return kGroundRouteRemoveLocal;
    if (holderMine != 0) return kGroundRouteAdd;
    if (world != 0) return worldRemovable != 0 ? kGroundRouteRemoveLocal : kGroundRoutePut;
    return own != 0 ? kGroundRoutePut : kGroundRouteIgnore;
}
/* ground5 fold 2: the area verdict as items.cpp's ItAreaVerdictAt gives it (kBoxMine 1, kBoxHeld 2, kBoxUnowned 3, kBoxNoAnswer 4;
   items.cpp asserts that the values match) */
const int kGroundAreaMine = 1, kGroundAreaHeld = 2, kGroundAreaUnowned = 3, kGroundAreaNoAnswer = 4;
/* ground5 fold 2: the drop road's whole decision from the verdict. fromSpill: the box / building spill road (0x54DBA0); takenApart:
   the piece was dismantled or destroyed around that spill (its +0x162 / +0x1A1, read before and after the engine's drop) */
inline int GroundDropRoute(int area, int own, int selfApply, int world, int fromSpill, int takenApart)
{
    const int removable = (area == kGroundAreaHeld && fromSpill != 0 && takenApart != 0) ? 1 : 0;
    return GroundNewItemRoute(area == kGroundAreaMine ? 1 : 0, own, selfApply, world, removable);
}
/* ground5 fold 1 (F1): the holder's request handler. A ground PUT (dir 1) naming NO taker comes from a building's spill / refund on a
   game that does not hold the area - it skips the taker-ownership check (uid 0 is nobody's, so that check refused it every time)
   and the area test in the serve decides. A ground request that names a taker keeps the check. */
inline int GroundPutNamesNoTaker(int dir, unsigned int takerUid) { return (dir == 1 && takerUid == 0) ? 1 : 0; }
/* A granted ground TAKE that is undone (the taker refused it or never answered) puts the item back on the holder's ground. The
   other games hear GROUND ADD for it only when they were told GROUND GONE at the grant, the item is back on the ground, and this
   game still holds the area - a game never told GONE still shows the item, and an ADD there would make a second one. 1 = send. */
inline int GroundUndoTell(int goneTold, int putBack, int holderNow) { return (goneTold != 0 && putBack != 0 && holderNow != 0) ? 1 : 0; }
/* A RECEIVER'S SHORT MEMORY OF GROUND KEYS IT APPLIED - one for keys added by GROUND ADD, one for keys removed by GROUND GONE -
   so a repeat from a second announcer (the area's holder changed between the two) neither builds a second copy nor removes a
   neighbour. An entry counts for kGroundRecentMs; the oldest entry is overwritten past kGroundRecentCap (counted overwritten when
   it was still inside the window). Times are GetTickCount values (unsigned differences, so the wrap is harmless). */
const unsigned int kGroundRecentMs = 30000;
const int kGroundRecentCap = 128;
struct GroundRecentKeys
{
    char key[kGroundRecentCap][kGroundKeyCap];
    unsigned int at[kGroundRecentCap];
    int used[kGroundRecentCap];
    long long overwritten;
};
inline void GroundRecentClear(GroundRecentKeys* r)
{
    for (int i = 0; i < kGroundRecentCap; ++i) { r->used[i] = 0; r->at[i] = 0; r->key[i][0] = 0; }
    r->overwritten = 0;
}
inline int GroundRecentFind(const GroundRecentKeys& r, const char* key)
{
    for (int i = 0; i < kGroundRecentCap; ++i) if (r.used[i] != 0 && GroundSidEqual(r.key[i], key)) return i;
    return -1;
}
/* 1 = `key` was noted within kGroundRecentMs of `now` */
inline int GroundRecentHas(const GroundRecentKeys& r, const char* key, unsigned int now)
{
    const int i = GroundRecentFind(r, key);
    return (i >= 0 && now - r.at[i] < kGroundRecentMs) ? 1 : 0;
}
inline void GroundRecentForget(GroundRecentKeys* r, const char* key)
{
    const int i = GroundRecentFind(*r, key);
    if (i >= 0) { r->used[i] = 0; r->key[i][0] = 0; }
}
/* `key` noted at `now`: its own entry renewed, else a free or expired entry, else the oldest overwritten. A key too long to keep
   whole is not noted. */
inline void GroundRecentNote(GroundRecentKeys* r, const char* key, unsigned int now)
{
    int n = 0;
    while (key[n] != 0) { if (++n >= kGroundKeyCap) return; }
    int i = GroundRecentFind(*r, key);
    if (i < 0)
    {
        int oldest = 0;
        for (int k = 0; k < kGroundRecentCap && i < 0; ++k)
            if (r->used[k] == 0 || now - r->at[k] >= kGroundRecentMs) i = k;
            else if (now - r->at[k] > now - r->at[oldest]) oldest = k;
        if (i < 0) { i = oldest; ++r->overwritten; }
        for (int c = 0; c <= n; ++c) r->key[i][c] = key[c];
    }
    r->used[i] = 1;
    r->at[i] = now;
}
/* What a receiver does with an arriving GROUND ADD (op 0) / GONE (op 1). addedRecently: its exact key was applied here by an ADD
   within the window; present: an item of that key still lies here (the flat match - it settles at its own height); removedRecently:
   its exact key was removed here by a GONE within the window. */
enum { kGroundRecentApply = 0, kGroundRecentKeepAdd = 1, kGroundRecentIgnoreGone = 2 };
inline int GroundRecentDecide(int op, int addedRecently, int present, int removedRecently)
{
    if (op == 0) return (addedRecently != 0 && present != 0) ? kGroundRecentKeepAdd : kGroundRecentApply;
    if (op == 1) return removedRecently != 0 ? kGroundRecentIgnoreGone : kGroundRecentApply;
    return kGroundRecentApply;
}

}   /* namespace coopground */

/* src/common/garmentdetail.h - quality1 (investigations/items-loot-quality.md 1; F907): THE PER-ITEM DETAILS OF A COPY'S KIT.
 *
 * MSG_CLOTHING (clothing.cpp, sent once when a copy settles) rebuilt the copy's whole inventory from five fields per item -
 * section, base sid, company sid, material sid, level - so every item on a copy had the factory's default quality,
 * charges and colour and a stack size of 1 (Read, clothing.cpp; F530(i)). The live item moves (ITEM_MOVE / REQUEST /
 * CONFIRM) already carry these fields. This block rides AFTER the existing item list, one entry per item in the same
 * order:
 *
 *   marker u32 'QLT1' | per item { quality f32 | charges f32 | quantity u32 (1..kGarmentMaxQuantity) |
 *                                  functionKind i32 | unique u8 | len u32 (0..kGarmentMaxColor) + color sid }
 *
 * inv6 phase 2 (protocol 73): an optional 'OWNL' owner tail (ownerwire.h) follows the entries, naming the marked items by index.
 * A reader that predates it stops after the list (nothing followed the list before), so the block is optional on the
 * wire; the session protocol still moves with it (mixed pairs refused, as for every behaviour change). Pure: no engine
 * memory, no Windows; the offline suite hits the same bytes. C++03 (VS2010 v100).
 */
#pragma once

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "ownerwire.h"   /* inv6 phase 2: the kit's owner tail */
#include "gearwire.h"    /* the kit's gear tail */
#include "gameid.h"     /* kGarmentMaxColor */

namespace coopgarment {

const unsigned int kGarmentDetailMarker = 0x31544C51u;   /* 'Q','L','T','1' little-endian */
const unsigned int kGarmentMaxQuantity = 1000000u;
const unsigned int kGarmentMaxColor = gameid::kGameIdMax;   /* T-1579: a colour id up to 255 characters; a longer one is written empty (refused, counted) */

const size_t kEntryFixed = 21;   /* quality 4 + charges 4 + quantity 4 + functionKind 4 + unique 1 + len 4 */

const int kDetailOk      = 0;
const int kDetailAbsent  = 1;   /* nothing after the list, or a different marker: an older sender */
const int kDetailBadOwner = 3;  /* inv6 phase 2: the entries are whole but the OWNL tail after them is cut or out of range - the
                                   details are KEPT (the quality1 rule protects them), only the marks are dropped */
const int kDetailBadGear = 4;   /* the entries and their owners are whole but the GEML tail after them is cut or out of range - the
                                   details and owners are KEPT, every uniform and crafter is dropped, and `*end` is past the tail
                                   (gearwire::GearTailSkip) so the kit's packs and cells after it are still read; a tail whose
                                   shape itself is cut or out of range sets `*end` to the end of the bytes (nothing after it is read) */
const int kDetailBad     = 2;   /* the marker is there but an entry is cut short or out of range - the block is refused */

struct GarmentDetail
{
    float quality;
    float charges;
    unsigned int quantity;
    int functionKind;          /* Item +0x124 (review-quality1 3: ItCreateItem writes it too) */
    unsigned char unique;      /* Item +0x12A */
    std::string colorSid;
    coopmark::OwnerId owner;   /* inv6 phase 2 (R6): the item's stolen mark - in the OWNL tail, not in the entry */
    gearwire::GearMarks gear;  /* the item's uniform and crafter - in the GEML tail after the owner tail, not in the entry */
    GarmentDetail() : quality(0.0f), charges(0.0f), quantity(1), functionKind(0), unique(0), colorSid() {}
};

inline bool DetailFloatOk(float f)
{
    unsigned int b = 0;
    std::memcpy(&b, &f, 4);
    return (b & 0x7F800000u) != 0x7F800000u;   /* not NaN, not infinite (by the bits: /fp:fast) */
}

/* Appends the block. An entry out of range is written clamped (quantity 1.., a non-finite float as 0), so the block always decodes;
   a colour id over kGarmentMaxColor is never cut: it is written empty (the item goes without its colour) and counted in
   *colourRefused (may be 0). */
inline void EncodeGarmentDetails(std::vector<char>* b, const std::vector<GarmentDetail>& d, unsigned int* colourRefused = 0)
{
    if (b == 0) return;
    const size_t at0 = b->size();
    b->resize(at0 + 4);
    std::memcpy(&(*b)[at0], &kGarmentDetailMarker, 4);
    for (size_t i = 0; i < d.size(); ++i)
    {
        const float q = DetailFloatOk(d[i].quality) ? d[i].quality : 0.0f;
        const float c = DetailFloatOk(d[i].charges) ? d[i].charges : 0.0f;
        unsigned int n = d[i].quantity;
        if (n < 1) n = 1;
        if (n > kGarmentMaxQuantity) n = kGarmentMaxQuantity;
        const bool colLong = d[i].colorSid.size() > kGarmentMaxColor;
        if (colLong && colourRefused != 0) ++*colourRefused;
        const std::string col = colLong ? std::string() : d[i].colorSid;
        const unsigned int len = (unsigned int)col.size();
        const size_t at = b->size();
        b->resize(at + kEntryFixed + len);
        std::memcpy(&(*b)[at], &q, 4);
        std::memcpy(&(*b)[at + 4], &c, 4);
        std::memcpy(&(*b)[at + 8], &n, 4);
        std::memcpy(&(*b)[at + 12], &d[i].functionKind, 4);
        (*b)[at + 16] = (char)(d[i].unique ? 1 : 0);
        std::memcpy(&(*b)[at + 17], &len, 4);
        if (len > 0) std::memcpy(&(*b)[at + kEntryFixed], col.data(), len);
    }
    std::vector<coopmark::OwnerId> own(d.size());
    for (size_t i = 0; i < d.size(); ++i) own[i] = d[i].owner;
    coopmark::EncodeOwnerTail(b, own, 0);   /* inv6 phase 2 (R6): nothing when no item is marked */
    std::vector<gearwire::GearMarks> gear(d.size());
    for (size_t i = 0; i < d.size(); ++i) gear[i] = d[i].gear;
    gearwire::EncodeGearTail(b, gear, 0);   /* nothing when no item has a uniform or a crafter */
}

/* Reads the block at `at` for `count` items. Every test is `size - off < n` with off already <= size.
   bag23 part 1 (inv3 phase 2): `*end` is the offset just after the block AND its OWNL tail on kDetailOk, and `at` itself on
   kDetailAbsent (the kit's packs block then follows the item list directly); on kDetailBad / kDetailBadOwner the end is not
   known and `*end` stays `at` - a caller must not look for anything after a block it could not read. On kDetailBadGear `*end` is
   past the gear tail it dropped (see kDetailBadGear). */
inline int DecodeGarmentDetailsEnd(const char* p, size_t size, size_t at, size_t count, std::vector<GarmentDetail>* out, size_t* end)
{
    if (end) *end = at;
    if (p == 0 || at > size || size - at < 4) return kDetailAbsent;
    unsigned int marker = 0;
    std::memcpy(&marker, p + at, 4);
    if (marker != kGarmentDetailMarker) return kDetailAbsent;
    size_t off = at + 4;
    std::vector<GarmentDetail> d;
    for (size_t i = 0; i < count; ++i)
    {
        if (size - off < kEntryFixed) return kDetailBad;
        GarmentDetail g;
        unsigned int len = 0;
        std::memcpy(&g.quality, p + off, 4);
        std::memcpy(&g.charges, p + off + 4, 4);
        std::memcpy(&g.quantity, p + off + 8, 4);
        std::memcpy(&g.functionKind, p + off + 12, 4);
        g.unique = (unsigned char)(p[off + 16] ? 1 : 0);
        std::memcpy(&len, p + off + 17, 4);
        off += kEntryFixed;
        if (!DetailFloatOk(g.quality) || !DetailFloatOk(g.charges)) return kDetailBad;
        if (g.quantity < 1 || g.quantity > kGarmentMaxQuantity) return kDetailBad;
        if (len > kGarmentMaxColor || size - off < (size_t)len) return kDetailBad;
        g.colorSid.assign(p + off, len);
        off += len;
        d.push_back(g);
    }
    if (count != 0 && off < size && coopmark::OwnerTailAt(p, size, off))   /* inv6 phase 2 (R6): the owner tail */
    {
        std::vector<coopmark::OwnerId> own; size_t oe = 0;
        if (coopmark::DecodeOwnerTail(p, size, off, d.size(), &own, &oe) != coopmark::kOwnOk) { if (out) out->swap(d); return kDetailBadOwner; }
        for (size_t i = 0; i < own.size(); ++i) d[i].owner = own[i];
        off = oe;
    }
    if (count != 0 && off < size && gearwire::GearTailAt(p, size, off))   /* the gear tail, after the owner tail */
    {
        std::vector<gearwire::GearMarks> gear; size_t ge = 0;
        if (gearwire::DecodeGearTail(p, size, off, d.size(), &gear, &ge) != gearwire::kGearOk)
        {   /* the details and the owners are kept, the uniforms and crafters dropped, and what follows the tail is still read */
            for (size_t i = 0; i < d.size(); ++i) d[i].gear = gearwire::GearMarks();
            size_t se = 0;
            if (end) *end = gearwire::GearTailSkip(p, size, off, &se) ? se : size;
            if (out) out->swap(d);
            return kDetailBadGear;
        }
        for (size_t i = 0; i < gear.size(); ++i) d[i].gear = gear[i];
        off = ge;
    }
    if (out) out->swap(d);
    if (end) *end = off;
    return kDetailOk;
}

/* The original reader (no end offset), unchanged in what it answers. */
inline int DecodeGarmentDetails(const char* p, size_t size, size_t at, size_t count, std::vector<GarmentDetail>* out)
{
    size_t e = 0;
    return DecodeGarmentDetailsEnd(p, size, at, count, out, &e);
}

/* inv6 phase 2: how many entries would travel marked (the OWNL tail's entry count). */
inline unsigned int GarmentMarked(const std::vector<GarmentDetail>& d)
{
    std::vector<coopmark::OwnerId> own(d.size());
    for (size_t i = 0; i < d.size(); ++i) own[i] = d[i].owner;
    return coopmark::OwnerTailMarked(own);
}
/* review-inv6p2 LOW: how many of those travel as "owner unknown" (ownerSenderUnknown). */
inline unsigned int GarmentUnknown(const std::vector<GarmentDetail>& d)
{
    std::vector<coopmark::OwnerId> own(d.size());
    for (size_t i = 0; i < d.size(); ++i) own[i] = d[i].owner;
    return coopmark::OwnerTailUnknown(own);
}

/* T-1119 (F-T2356-COLOURDROP): a copy's freshly made item takes the colour its holder sent. The engine's item maker 0x5825F0 never
 * reads a "color sid"; the engine's own item loader 0x760A10 does (build/decomp_760a10.txt:203-212): it looks the sid up as a colour
 * record (GdcGetDataTyped 0x6BFB10 on the base container 0x21330D0, type 0x37) and writes the item's colour field +0xD0 only when the
 * record is found. What the mod's colour step does with one made item:
 *   kColourNone       - no colour was sent: the item keeps what the engine gave it (its base item's own colour, or none);
 *   kColourApply      - the record was found: written, as the loader writes it;
 *   kColourUnknownSid - sent, but this game has no such colour record: left alone, as the loader leaves it;
 *   kColourNoField    - the field or the lookup cannot be reached here (no address row, a fault, no item): left alone. */
const int kColourNone = 0, kColourApply = 1, kColourUnknownSid = 2, kColourNoField = 3;
inline int GarmentColourDecide(bool sent, bool fieldOk, bool sidFound)
{
    if (!sent) return kColourNone;
    if (!fieldOk) return kColourNoField;
    if (!sidFound) return kColourUnknownSid;
    return kColourApply;
}

/* T-1382 (owner 1702): ONE LOG LINE FOR A COLOUR THAT DID NOT GO ON. The REPORT line counts the failures (itemColour / kitColour);
 * this names each one, at most kColourFailLineCap a launch, then ColourFailCapLine once:
 *   [ITEMS] colour not applied #<n> road=<live|kit> item='<name>' sid=<base sid> colour='<colour sid>' holder='<name>' (<whose>)
 *           - <cause>: the item keeps its own colour
 * whose: this game's character / another game's character / an NPC / no character (a box, shop or ground item) / unreadable. */
const int kColourWhyNoItem = 1, kColourWhyNoRow = 2, kColourWhyLookupFault = 3, kColourWhyUnknownSid = 4, kColourWhyBadRecord = 5,
          kColourWhyWriteFault = 6;
const int kColourWhoNone = 0, kColourWhoMine = 1, kColourWhoOther = 2, kColourWhoNpc = 3, kColourWhoUnread = 4;
const long kColourFailLineCap = 40;

/* k = this line's number this launch, counted before it is written (1 = the first): 0 drop it, 1 write it, 2 write it and then
   the cap line (the last one allowed). */
inline int ColourFailCapStep(long k)
{
    if (k < 1 || k > kColourFailLineCap) return 0;
    return (k == kColourFailLineCap) ? 2 : 1;
}
inline const char* ColourWhyWords(int why)
{
    switch (why)
    {
    case kColourWhyNoItem:      return "the made item could not be read, so no colour was looked up";
    case kColourWhyNoRow:       return "this game version has no address for the colour lookup, so no colour was looked up";
    case kColourWhyLookupFault: return "looking the colour up crashed and was caught";
    case kColourWhyUnknownSid:  return "this game has no colour by that id (most likely a mod the other game has and this one lacks)";
    case kColourWhyBadRecord:   return "the lookup's answer does not look like a colour record";
    case kColourWhyWriteFault:  return "the colour was found but writing it onto the item crashed and was caught";
    default:                    return "unknown cause";
    }
}
inline const char* ColourWhoWords(int who)
{
    switch (who)
    {
    case kColourWhoNone:  return "no character: a box, shop or ground item";
    case kColourWhoMine:  return "this game's character";
    case kColourWhoOther: return "another game's character";
    case kColourWhoNpc:   return "an NPC";
    default:              return "whose could not be read";
    }
}
/* a game string on the line: line breaks, tabs and other control bytes become spaces, a quote becomes a backtick, at most maxLen;
   empty prints as ? */
inline std::string ColourClean(const std::string& s, size_t maxLen)
{
    std::string r = s.substr(0, maxLen);
    for (size_t i = 0; i < r.size(); ++i)
    {
        if ((unsigned char)r[i] < 0x20 || r[i] == 0x7F) r[i] = ' ';
        else if (r[i] == '\'') r[i] = '`';
    }
    return r.empty() ? std::string("?") : r;
}
inline std::string ColourFailLine(long n, int road, const std::string& baseSid, const std::string& itemName, const std::string& colorSid,
                                  const std::string& holderName, int who, int why)
{
    char num[24];
    std::sprintf(num, "%ld", n);
    return std::string("[ITEMS] colour not applied #") + num + " road=" + (road != 0 ? "kit" : "live") + " item='" + ColourClean(itemName, 64)
         + "' sid=" + ColourClean(baseSid, 64) + " colour='" + ColourClean(colorSid, kGarmentMaxColor) + "' holder='"
         + (who == kColourWhoNone ? std::string("-") : ColourClean(holderName, 64)) + "' (" + ColourWhoWords(who) + ") - "
         + ColourWhyWords(why) + ": the item keeps its own colour";
}
inline std::string ColourFailCapLine()
{
    char num[24];
    std::sprintf(num, "%ld", kColourFailLineCap);
    return std::string("[ITEMS] colour not applied: line cap reached (") + num
         + ") - further ones are counted on the REPORT itemColour / kitColour tokens only";
}

/* T-1413 (F1209): ONE LINE PER GARMENT PUT ON ANOTHER PLAYER'S CHARACTER'S COPY, written in the release build too (log only):
 *   [COLOUR] #<n> road=<live|kit> char='<name>' (<whose>) item='<name>' sid=<base sid> sent='<colour sid>'|none -> <result> now=<...>
 * result: what the colour step did (ColourSeenResultWords); now: the colour record the garment holds right after the step, read back
 * off the item (its sid, 'none' = no colour record on it, 'unread' = the read failed). Cap: the first kColourSeenFirst lines a
 * launch, then every kColourSeenEvery-th (the number counts every such garment, written or not). */
const long kColourSeenFirst = 200, kColourSeenEvery = 100;
const int kColourSeenNoDetail = -1;   /* the result for a kit row that carried no garment details (no colour sent) */
const int kColourNowUnread = 0, kColourNowNone = 1, kColourNowSid = 2;
/* k = this garment's number this launch (1 = the first): true = write its line */
inline bool ColourSeenCapPass(long k)
{
    return k >= 1 && (k <= kColourSeenFirst || k % kColourSeenEvery == 0);
}
/* d: the colour step's answer (kColourNone / kColourApply / kColourUnknownSid / kColourNoField, or kColourSeenNoDetail); why: its
   cause (kColourWhy*) when not applied */
inline std::string ColourSeenResultWords(int d, int why)
{
    if (d == kColourSeenNoDetail) return "skipped: the kit row carried no garment details, so no colour was sent";
    if (d == kColourNone) return "no colour in the record: the garment keeps the engine's own colour";
    if (d == kColourApply) return "applied";
    return std::string("not applied: ") + ColourWhyWords(why);
}
inline std::string ColourSeenLine(long n, int road, const std::string& charName, int who, const std::string& itemName,
                                  const std::string& baseSid, const std::string& sent, int d, int why, int nowState, const std::string& nowSid)
{
    char num[24];
    std::sprintf(num, "%ld", n);
    std::string r = std::string("[COLOUR] #") + num + " road=" + (road != 0 ? "kit" : "live") + " char='" + ColourClean(charName, 64)
                  + "' (" + ColourWhoWords(who) + ") item='" + ColourClean(itemName, 64) + "' sid=" + ColourClean(baseSid, 64)
                  + " sent=" + (sent.empty() ? std::string("none") : "'" + ColourClean(sent, kGarmentMaxColor) + "'")
                  + " -> " + ColourSeenResultWords(d, why) + " now="
                  + (nowState == kColourNowSid ? "'" + ColourClean(nowSid, kGarmentMaxColor) + "'"
                                               : std::string(nowState == kColourNowNone ? "none" : "unread"));
    if (n == kColourSeenFirst)
    {
        char every[24];
        std::sprintf(every, "%ld", kColourSeenEvery);
        r += std::string(" (line cap: from here only every ") + every + "th garment's line is written)";
    }
    return r;
}

} // namespace coopgarment

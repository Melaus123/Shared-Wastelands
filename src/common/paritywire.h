/* src/common/paritywire.h - par1 (docs/design-loot2.md rev 2, section 0.4 "Step B - pull"; T345: the two games' indoor boxes
 * held different loot - Scraphouse A 513 items / B 23). Box parity, PULL half: the first time a game that does NOT hold an area
 * sees its boxes, it sends MSG_PARITY_REQ (53) with one {position key, digest, item count} row per box; the holder answers one
 * MSG_PARITY_BOX (54) per box - EQUAL, NOT FOUND, NOT HOLDER, UNREADABLE, or the box's whole contents (the ITEM_MOVE add fields
 * plus section / x / y / quantity), which the asker swaps in for its own. Both reliable.
 *
 *   PARITY_REQ  i32 sx | i32 sy | u16 n (<= kParityMaxBoxes) | n x (u8 len + key, u32 digest, u32 itemCount)
 *               | ['PRQK' u8 kind - absent for a plain ask; 3 = a character check (T-1463, charparity.h)]
 *               | ['PRQG' u16 m (<= kParityMaxGroundKeys) | u16 left | m x (u8 len + ground key, i32 quantity, i32 quality in
 *                  hundredths, u8 road) - the asker's ground items in the sector, for the holder's catch-up (ParityGroundPlan);
 *                  road 1 = an item the ground road put down there, 0 = any other; left = items the asker left out at the cap
 *                  (the holder then sends no ADD); absent = not a ground ask, m may be 0]
 *   PARITY_BOX  u8 status | u8 len + key | u32 holder digest | u16 n (<= kParityMaxItems; 0 unless status CONTENTS)
 *               | n x (u8 len + section, i32 x, i32 y, i32 quantity, u8 len + base sid, u8 len + company sid,
 *                      u8 len + material sid, u8 len + color sid, f32 quality, f32 charges, i32 item function,
 *                      i32 level, u8 unique)
 *               | [inv6 phase 2, protocol 73: an 'OWNL' owner tail (ownerwire.h) naming the marked items by index; absent when none is]
 *
 * THE DIGEST (section 0.4): an ORDER-FREE hash - the 32-bit SUM of one hash per item over (section, x, y, base sid, quantity,
 * quality to 0.01), the fields ITEM_MOVE already carries. An empty box is 0. Both games compute it with ParityItemHash, so the
 * digest of the same contents is the same number on both.
 * THE STOLEN MARK IS NOT IN THE DIGEST (inv6 phase 2 decision): an owner difference alone never makes a box read different, so a
 * box whose items differ only by their marks is answered EQUAL and the asker keeps its own marks (phase 3 may add OwnerDigestTerm).
 *
 * Pure: no engine memory, no Windows; the offline suite hits the same bytes. C++03 (VS2010 v100).
 */
#pragma once

#include <cmath>
#include <cstring>
#include <string>
#include <vector>
#include <utility>
#include "ownerwire.h"   /* inv6 phase 2: the owner tail after the items */
#include "gearwire.h"    /* the gear tail after the owner tail */
#include "bagwire.h"    /* bag23 part 2: packs' contents after the owner tail (the BAGK form) */
#include "groundkey.h"  /* the ground listing's keys, paired by ParityGroundPlan */

namespace cooppar {

const size_t       kParityStrMax   = 255;    /* every string rides behind a u8 length */
const unsigned int kParityMaxBoxes = 1024;   /* rows in one REQ; the sender splits a larger sector */
const unsigned int kParityMaxItems = 1024;   /* items in one BOX; a larger box is answered UNREADABLE */
const unsigned int kParityMaxGroundKeys = 256;   /* ground keys in one REQ's PRQG listing; the asker leaves the rest out (counted) */
/* THE LIMITS A BOX'S ITEM LIST IS HELD TO. The defaults are a PARITY_BOX answer's; a box record passes its own (boxrec.h BoxLimits).
   maxItems is at most 65535 (the u16 count); every string rides behind a u8 length, so kParityStrMax bounds the item names in both. The
   items' owner, uniform and crafter names are held to bag.markMax / bag.crafterMax. */
struct ParityLimits
{
    unsigned int maxItems, tailMax;
    coopbag::BagLimits bag;
    ParityLimits() : maxItems(kParityMaxItems), tailMax(coopmark::kOwnTailMax), bag() {}
};

const int kParityStatusContents   = 0;   /* the digests differ: the holder's whole contents follow */
const int kParityStatusEqual      = 1;   /* the holder's digest and count match the asker's */
const int kParityStatusNotFound   = 2;   /* the holder could not resolve the key: the asker keeps its own */
const int kParityStatusNotHolder  = 3;   /* the answering game does not hold that box's area */
const int kParityStatusUnreadable = 4;   /* an item could not be read, or the box is over kParityMaxItems */
const int kParityStatusMax        = 4;
/* P109 (game-to-game protocol 116): WHAT AN ASK IS FOR, carried by an optional PRQK tail on MSG_PARITY_REQ (absent = plain,
   so a plain ask is byte for byte the 113 ask). The decoder stamps the ask's kind on every row it returns. */
const int kParityAskPlain = 0;   /* an arrival listing or a re-ask: only the holder answers it */
const int kParityAskOpen  = 1;   /* the box is on screen at the asker: the holder may lift research items first (R5) */
const int kParityAskPull  = 2;   /* the asker HOLDS the box but never had its contents: the previous holder answers it (R1/R4) */
const int kParityAskChar  = 3;   /* T-1463 (game-to-game protocol 247): a CHARACTER check - one row "C|<uid>" with the asker's kit digest,
                                    sx = its scope (src/common/charparity.h); the game that runs the character answers it */

const int kParityDecodeOk        = 0;
const int kParityDecodeTooShort  = 1;   /* the bytes end inside a field */
const int kParityDecodeBadStatus = 2;
const int kParityDecodeTooMany   = 3;   /* n above the cap */
const int kParityDecodeTrailing  = 4;   /* bytes left over after the last field */
const int kParityDecodeBadKey    = 5;   /* an empty key */
const int kParityDecodeBadOwner  = 6;   /* inv6 phase 2: an OWNL owner tail that is there but cut or out of range */
const int kParityDecodeBadKind   = 8;   /* P109: a PRQK tail naming no known kind */
const int kParityDecodeBadBag    = 7;   /* bag23 part 2: a BAGK packs block that is there but cut, out of range or naming no item */
const int kParityDecodeBadFlag   = 9;   /* a PRQG listing row whose road flag is neither 0 nor 1 */
const int kParityDecodeBadNest   = 11;  /* a pack's rows in the BAGK block whose BAGN tail is cut, out of range or too deep */
const int kParityDecodeBadGear   = 10;  /* a GEML gear tail (the items', or a pack's rows' in the BAGK block) that is there but cut or out of range */

/* the answer's reason for a BAGK block whose pack rows were refused: a bad gear tail and a bad pack-inside-pack tail have their own */
inline int ParityBagRowWhy(int rowWhy)
{
    return rowWhy == coopbag::kBagBadGear ? kParityDecodeBadGear : rowWhy == coopbag::kBagBadNest ? kParityDecodeBadNest : kParityDecodeBadBag;
}

struct ParityBoxRow { std::string key; unsigned int digest; unsigned int items; int kind; ParityBoxRow() : digest(0), items(0), kind(0) {} };   /* P109: kind is not on the wire per row - the decoder stamps the ask's */
/* THE HOLDER'S BOX-CHECK QUEUE (rows asked of it, answered a budget per tick): ONE ENTRY PER BOX AND ASKER. A row for a box the same
   game already has waiting replaces that row (its newer digest) and adds nothing; only a new box takes a place, and only while the
   queue has room - so the cap counts distinct boxes, never repeats. found: that box and asker already wait. */
const int kSqAdd = 0, kSqReplace = 1, kSqFull = 2;
inline int ServeQueueStep(int found, size_t queued, size_t cap)
{
    if (found != 0) return kSqReplace;
    return (queued >= cap) ? kSqFull : kSqAdd;
}
/* THE ASKED GAME'S STEP FOR ONE BOX ROW, before it answers. "Not holder" is final for the asker (nothing asks again while its map names the
   same holder), so it is said only by a game that knows who writes the box. mine 1 = this game writes it; mapFresh 1 = this game's area map
   is fresh; settled = ParityVerdictSettled of its writer verdict. kPswDecide: the row is answered now. kPswWait: the writer cannot be told
   yet - the row keeps its place and is looked at again when an area map arrives. kPswEnd: nobody waits for the answer any more, so none is
   sent: away >= kServeWaitAwayMaps, or gone 1 (the asker's own limit for a pull has passed: a late answer would settle its next pull). */
const int kPswDecide = 0, kPswWait = 1, kPswEnd = 2;
const int kServeWaitAwayMaps = 5;
inline int ParityServeWriterStep(int mapFresh, int mine, int settled, int away, int gone)
{
    if (gone != 0) return kPswEnd;
    if (mine != 0 || (mapFresh != 0 && settled != 0)) return kPswDecide;
    return (away >= kServeWaitAwayMaps) ? kPswEnd : kPswWait;
}
/* the fresh area maps in a row that show the asker without the box's area (loaded: 1 / 0 / -1 not known). More than one, as this game's
   map can be older than the one the asker asked by */
inline int ParityServeAwayNext(int away, int mapFresh, int loaded)
{
    if (mapFresh == 0 || loaded < 0) return away;
    return (loaded != 0) ? 0 : away + 1;
}
/* 1 = a waiting row is looked at now: a new area map was applied, or this game's picture of the areas changed, since its last look */
inline int ParityServeLookNow(int waiting, unsigned int seqThen, unsigned int seqNow, int picThen, int picNow)
{
    return (waiting == 0 || seqThen != seqNow || picThen != picNow) ? 1 : 0;
}
/* THE HOLDER'S ANSWER TO A GROUND LISTING, one look at a waiting request. The asker asks once per load of the area, so an answer read from a
   ground the stored record is not laid on yet would leave it without those items for that whole load. mine / heldByOther: who holds the area
   by this game's map (both 0 = nobody named, or no map now); loaded / settled: the area and its ground on this game; recordOpen 1 = the stored record is still to be applied here (not given up);
   unlaid 1 = items built here a moment ago are not in the engine's list yet; heldMs: how long another game has been the holder; readyMs:
   how long this game has been the holder with the area loaded. Another holder: dropped after kGroundAskHeldMs - the asker asks a holder its
   map names newly by itself, and this game's own map may be the one behind until then. Nobody named, or the area not loaded here: kept, as
   the asker does not ask again when the same holder is named again. Past kGroundAskMaxMs a held, loaded area answers as it stands
   (kGakAsIs: nothing the asker lists is called gone). */
const int kGakAnswer = 0, kGakAsIs = 1, kGakDrop = 2, kGakWaitHolder = 3, kGakWaitGround = 4, kGakWaitRecord = 5, kGakWaitLaid = 6;
const unsigned int kGroundAskHeldMs = 10000u, kGroundAskMaxMs = 120000u;
inline int GroundAskWaits(int step) { return (step >= kGakWaitHolder) ? 1 : 0; }
/* 1 = the answer may call a listed item gone: only from a whole ground with the area's stored record applied (applied 0: given up, or no link) */
inline int GroundAskRemoves(int step, int applied) { return (step == kGakAnswer && applied != 0) ? 1 : 0; }
inline int GroundAskStep(int mine, int heldByOther, int loaded, int settled, int recordOpen, int unlaid, unsigned int heldMs, unsigned int readyMs)
{
    if (heldByOther != 0) return (heldMs < kGroundAskHeldMs) ? kGakWaitHolder : kGakDrop;
    if (mine == 0) return kGakWaitHolder;
    if (loaded == 0) return kGakWaitGround;
    if (settled != 0 && recordOpen == 0 && unlaid == 0) return kGakAnswer;
    if (readyMs >= kGroundAskMaxMs) return kGakAsIs;
    return settled == 0 ? kGakWaitGround : recordOpen != 0 ? kGakWaitRecord : kGakWaitLaid;
}
/* one ground item in a sector (a `G|` key): a row of the asker's listing, or one of the holder's own items for ParityGroundPlan.
   q100 = quality in hundredths (coopground::GroundQ100); road 1 = an item the ground road put down there, 0 = the world's own
   loot or anything else the game cannot show came by the road. */
struct ParityGroundRow { std::string key; int qty; int q100; int road; ParityGroundRow() : qty(0), q100(0), road(0) {} };
struct ParityReq
{
    int sx, sy; int kind; std::vector<ParityBoxRow> boxes;   /* P109: kind = kParityAsk* (the PRQK tail) */
    int ground; std::vector<ParityGroundRow> groundKeys;     /* 1 = a ground ask (the PRQG listing, which may hold no key) */
    unsigned int groundLeft;                                 /* ground items the asker left out of the listing at its cap */
    ParityReq() : sx(0), sy(0), kind(0), ground(0), groundLeft(0) {}
};
struct ParityItem
{
    std::string section; int x, y, quantity;
    std::string baseSid, companySid, materialSid, colorSid;
    float quality, charges; int functionKind, level, unique;
    coopmark::OwnerId owner;   /* inv6 phase 2 (R4): the stolen mark - in the OWNL tail, NOT in the digest */
    gearwire::GearMarks gear;  /* the uniform and crafter - in the GEML tail after the owner tail, NOT in the digest */
    std::vector<coopbag::BagRow> bag;   /* bag23 part 2: a pack's contents - in the trailing BAGK block, NOT in the digest; empty = none */
    ParityItem() : x(0), y(0), quantity(0), quality(0.0f), charges(0.0f), functionKind(0), level(0), unique(0) {}
};
struct ParityBox { int status; std::string key; unsigned int digest; std::vector<ParityItem> items; ParityBox() : status(0), digest(0) {} };

/* Quality to 0.01, as an integer both games round the same way. A NaN or an absurd value reads as 0. */
inline int ParityQuality100(float q)
{
    if (!(q == q) || q > 1.0e6f || q < -1.0e6f) return 0;
    return (int)std::floor((double)q * 100.0 + 0.5);
}
inline unsigned int ParityFnv(unsigned int h, const void* p, size_t n)
{
    const unsigned char* b = (const unsigned char*)p;
    for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 16777619u; }
    return h;
}
/* One item's term. The final mix spreads the FNV state so that a SUM of terms does not cancel on near-equal inputs. */
inline unsigned int ParityItemHash(const std::string& section, int x, int y, const std::string& baseSid, int quantity, float quality)
{
    unsigned int h = 2166136261u;
    const char bar = '|';
    const int q100 = ParityQuality100(quality);
    h = ParityFnv(h, section.data(), section.size()); h = ParityFnv(h, &bar, 1);
    h = ParityFnv(h, &x, 4); h = ParityFnv(h, &y, 4);
    h = ParityFnv(h, baseSid.data(), baseSid.size()); h = ParityFnv(h, &bar, 1);
    h = ParityFnv(h, &quantity, 4); h = ParityFnv(h, &q100, 4);
    h ^= h >> 16; h *= 0x85EBCA6Bu; h ^= h >> 13; h *= 0xC2B2AE35u; h ^= h >> 16;
    return h;
}
/* inv6 phase 2: the items' marks as one list, index for index (the owner tail's input). */
inline std::vector<coopmark::OwnerId> ParityOwners(const std::vector<ParityItem>& items)
{
    std::vector<coopmark::OwnerId> o(items.size());
    for (size_t i = 0; i < items.size(); ++i) o[i] = items[i].owner;
    return o;
}
inline unsigned int ParityMarkedCount(const std::vector<ParityItem>& items) { return coopmark::OwnerTailMarked(ParityOwners(items)); }
/* the items' uniforms and crafters as one list, index for index (the gear tail's input) */
inline std::vector<gearwire::GearMarks> ParityGear(const std::vector<ParityItem>& items)
{
    std::vector<gearwire::GearMarks> g(items.size());
    for (size_t i = 0; i < items.size(); ++i) g[i] = items[i].gear;
    return g;
}
/* P94 / P109 (owner 219): MAY THE HOLDER ANSWER AN ASKED BOX FROM ITS OWN CONTENTS? Not a non-player box of a sector this
   game once had loaded as the NON-holder (the engine never stocked its copy there) when it has neither received the holder's
   contents of that box nor stocked it itself since. 1 = answer from the contents, 0 = the contents are unknown here. */
inline int ParityServeTrusted(int playerBox, int wasNonHolder, int received, int filledHere)
{
    if (playerBox != 0 || wasNonHolder == 0) return 1;
    return (received != 0 || filledHere != 0) ? 1 : 0;
}
/* P109 R5: only an OPEN ask (the box on screen at the asker) lifts research items at the holder - an arrival row, a re-ask or
   a pull never does (P94 review F6: with the arrival ask on, every arrival row lifted every box in town). */
inline int ParityLiftOnServe(int kind) { return (kind == kParityAskOpen) ? 1 : 0; }
/* P109 R1/R4: a game that does NOT write the box answers it from its own contents only for the holder's PULL, only when the
   asker holds the box's area (heldByOtherArea: the area rule, never a player box) and only from a trusted copy
   (ParityServeTrusted). Every other ask to a non-writer stays `not holder`. */
inline int ParityPullAnswer(int kind, int heldByOtherArea, int trusted)
{
    return (kind == kParityAskPull && heldByOtherArea != 0 && trusted != 0) ? 1 : 0;
}
/* P109: a refusal (ParityServeTrusted said no) pulls the contents from the asker - unless the refused ask was itself a pull,
   so two games that both think they hold a box never pull from each other back and forth. */
inline int ParityPullOnRefusal(int refusedKind) { return (refusedKind != kParityAskPull) ? 1 : 0; }
/* P109: an answer for a box this game writes now is not swapped in (ours stands) - unless it answers this game's own pull. */
inline int ParityApplyOverOwn(int writerMine, int pulling) { return (writerMine == 0 || pulling != 0) ? 1 : 0; }
/* AN ANSWER'S ITEMS ARE MADE IN A BORROWED SCRATCH CONTAINER (an active character's squad container) BY THE GAME'S ITEM
   MAKER (the world's object factory). canMake = both are there now. With either missing - a game still loading - an answer
   that carries items is HELD whole: nothing leaves the box, and its mismatch retry is not spent. An empty answer makes
   nothing and applies. */
const int kParityGateApply = 0;
const int kParityGateHold  = 1;
inline int ParityApplyGate(long long itemsN, int canMake)
{
    return (itemsN > 0 && canMake == 0) ? kParityGateHold : kParityGateApply;
}
/* A held box is asked again only on a pass that can make items (tested afresh each pass), outside the closed-box re-ask cap -
   holding never spends a re-ask. Every other deferred box is re-asked as before, whether or not items can be made. */
inline int ParityHeldReask(int canMake) { return (canMake != 0) ? 1 : 0; }
/* WHERE A HOLDER'S FINISHED FILL GOES. peerState = this game's map of the other games' loaded areas for the box's sector (1 a
   game has it loaded, 0 none, -1 no fresh map); askersOffMap = the games that asked this game for that sector and that the
   map does not show there (ParityAskerCaughtUp ended the records of those it shows). A game whose ask was answered before
   the fill ended holds the pre-fill contents, and the map can lag its load: such a game gets an addressed copy - also when
   the map shows another game there (three or more games). */
const int kParityPushPeer         = 0;   /* by area, to every game covering the sector */
const int kParityPushAsker        = 1;   /* to each asker, addressed (the map shows nobody there) */
const int kParityPushDrop         = 2;   /* nobody has it loaded and nobody asked: its first-sight ask covers it */
const int kParityPushWait         = 3;   /* the map is stale: the box waits a drain */
const int kParityPushPeerAndAsker = 4;   /* by area, and addressed to each asker the map does not show there */
inline int ParityPushTarget(int peerState, int askersOffMap)
{
    if (peerState < 0) return kParityPushWait;
    if (peerState > 0) return (askersOffMap > 0) ? kParityPushPeerAndAsker : kParityPushPeer;
    return (askersOffMap > 0) ? kParityPushAsker : kParityPushDrop;
}
/* AN ASKER RECORD'S END (the holder's record of a game that asked it for a sector).
   ParityAskerCaughtUp, read where the fill push reads the map: recordedSlot = that game's player slot when it asked (-1 not
   known); slotLoaded = that slot's bit in this game's FRESH map of the loaded areas for the sector (1 set, 0 clear, -1 no
   fresh map); peerState as ParityPushTarget. A game the map shows there gets the push by area from now on, so its record
   ends - only when the same read also says some game has the sector (peerState > 0), so a map update landing between the
   two reads never ends a record before the push it was kept for; a record with no slot cannot be found on the map and ends
   once the map shows any other game there.
   ParityAskerForget: a player's link ended (goneSlot, -1 not known) - that game's records end; every record when the slot
   is not known, and any record whose own slot was not known. */
inline int ParityAskerCaughtUp(int recordedSlot, int slotLoaded, int peerState)
{
    if (recordedSlot >= 0) return (slotLoaded > 0 && peerState > 0) ? 1 : 0;
    return (peerState > 0) ? 1 : 0;
}
inline int ParityAskerForget(int goneSlot, int recordedSlot)
{
    return (goneSlot < 0 || recordedSlot < 0 || recordedSlot == goneSlot) ? 1 : 0;
}
/* P109 R3: A SECTOR'S MARK (this game's copies there are the non-holder's, never stocked by the engine). Owned = this game had
   the sector as its own (verdict mine) at an arrival before any arrival marked it - its copies there are real, and a later
   return as the non-holder keeps them trusted. Holding a sector after it was marked never makes its copies real. */
inline int ParitySectorOwned(int wasOwned, int wasMarked, int mine)
{
    if (wasOwned != 0) return 1;
    return (wasMarked == 0 && mine != 0) ? 1 : 0;
}
/* 1 = marked: kept for the world; an arrival held by another game marks; a sector owned before is never marked. T-1268 (F1053 (2),
   decision 1556 / 1563): an arrival whose verdict has not settled is never marked - it waits for a real naming
   (ParityArrivalStep), and this rule then decides from that naming. */
inline int ParitySectorMark(int wasMarked, int ownedBefore, int held)
{
    if (wasMarked != 0) return 1;
    if (ownedBefore != 0) return 0;
    return (held != 0) ? 1 : 0;
}
/* T-1268 (F1053 (2)): ONE DRAIN OF A SECTOR'S ARRIVAL. settled = the verdict is mine or another game's (not loading, no answer,
   no notebook or nobody named yet). An unsettled arrival waits for the naming, however long; the drain its wait first passes `limit` is said
   once (longSaid: already said) - only a line and a counter, never a mark and never an end of the wait. */
const int kParityArrWait     = 0;   /* keep waiting */
const int kParityArrWaitLong = 1;   /* keep waiting; the wait passed the limit now (count, say it once) */
const int kParityArrDecide   = 2;   /* the verdict settled: mark by ParitySectorMark and ask */
inline int ParityArrivalStep(int settled, int ticks, int limit, int longSaid)
{
    if (settled != 0) return kParityArrDecide;
    return (ticks > limit && longSaid == 0) ? kParityArrWaitLong : kParityArrWait;
}
/* T-1587 (F2575, T3476, 2026-12-14): THE CATCH-UP FOLLOWS THE MAP THAT NAMES THE HOLDER. An arrival is decided once, from the area map
   of that moment; after a link drop the re-arm (ARRIVAL) can run before the map naming the new holder lands (T3476: 0.6 s before), so a
   sector another game now held was decided 'mine' and never asked. On each new area map: a sector loaded here (active), not waiting to
   be decided (pending), whose last verdict the catch-up decided or a map showed was not 'another game holds it' (heldSeen 0), and which
   the map now names held by another game (heldNow) is queued for the catch-up again (1). A decided arrival sets heldSeen from its own
   verdict and each map drain from the map.
   Review fold (2026-12-14): what was seen is kept per sector as THE HOLDER NAMED (ParitySeenCode: kSeenNone nothing yet, kSeenMine,
   else 3 + the holder's slot, 2 = held by a slot not known), so a hand-over B -> C while the sector is loaded here re-asks C (B would
   answer 'not holder'); a map with no answer or nobody named yet (kPmvUnsettled) changes nothing, so the next naming of the same holder
   does not ask it again. A sector a map queued and decided shortly before a re-arm is asked twice (the map's ask, then the re-arm's) -
   harmless per the review: the holder's answer matches items by id. */
const int kPmvMine = 0, kPmvHeld = 1, kPmvUnsettled = 2;   /* a verdict: this game holds it / another game does / no answer, nobody named, loading */
const int kSeenNone = 0, kSeenMine = 1;
inline int ParitySeenCode(int verdict, int holderSlot)
{
    if (verdict == kPmvMine) return kSeenMine;
    if (verdict == kPmvHeld) return holderSlot < 0 ? 2 : 3 + holderSlot;
    return -1;   /* unsettled: nothing to record */
}
inline int ParitySeenNext(int seen, int verdict, int holderSlot) { const int c = ParitySeenCode(verdict, holderSlot); return c < 0 ? seen : c; }
inline int ParityMapRequeue(int active, int pending, int seen, int verdict, int holderSlot)
{
    if (active == 0 || pending != 0 || verdict != kPmvHeld) return 0;
    return (seen != ParitySeenCode(verdict, holderSlot)) ? 1 : 0;
}
/* P109 R1: a marked sector this game has loaded pulls its never-received boxes ONCE per holding - when its verdict reads
   mine and this LOAD of the sector has not pulled yet (pulled is cleared only when the sector leaves; a re-holding within the
   same load is left to the refusal pull, ParityPullOnRefusal - P109 fold 1, F3). */
inline int ParityPullSector(int marked, int inZone, int pulled, int mine)
{
    return (marked != 0 && inZone != 0 && pulled == 0 && mine != 0) ? 1 : 0;
}
/* T-1268 (F1053 (3)): WHOM A PULL GOES TO - never this game (a pull addressed to the area's holder reached this game itself and went
   nowhere). askerSlot = the game whose ask this game refused (-1: none - the pull starts a holding or follows a land); mySlot = this
   game's slot (-1 not known); slots / bits = the n seated slots of this game's map of the loaded areas for the box's area and each
   one's loaded bit; mapFresh = that map is fresh (1) or not (0 / -1). The asker when it is another game; else the first other game
   the map shows with the area loaded; kParityPullNoTarget when the fresh map shows none (this game is alone there); and
   kParityPullMapStale when this game's own slot or the map is not known (asked again on the next trigger). */
const int kParityPullNoTarget = -1;
const int kParityPullMapStale = -2;
const int kParityPullAllTried = -3;   /* T-1268 fold (review MED 3): every other game with the area loaded was asked once for this need */
/* T-1268 fold 2: WHAT ONE PULL CALL DID (ItParityPullOne), beside the three endings above. Busy = a pull of the box is in flight;
   NotOut = the ask did not go out (no box read, no link, list full); Owed = this game's own rows on the box are not sent yet (the
   hand-back safety net), so no pull runs now - re-check NEW LOW: it was Busy before and a refused or lost pull's need was dropped. */
const int kParityPullBusy   = 0;
const int kParityPullSent   = 1;
const int kParityPullNotOut = 2;
const int kParityPullOwed   = 3;
/* a refused or lost pull's need after one pull call r: 1 = it stays on the retry list and the next area map asks again (map stale,
   ask not out, hand-back owed); 0 = asked or in flight, or ended with its own line and counter (noTarget / allTried) */
inline int ParityPullNeedStays(int r)
{
    return (r == kParityPullSent || r == kParityPullBusy || r == kParityPullNoTarget || r == kParityPullAllTried) ? 0 : 1;
}
inline int ParityPullSlotIn(int slot, const int* list, int n)
{
    for (int i = 0; i < n; ++i) if (list != 0 && list[i] == slot) return 1;
    return 0;
}
/* T-1268 fold 2 (re-check LOW 4): A LOST PULL FROM A GAME STILL IN THE WORLD IS ASKED AGAIN - at most kParityPullLostAsks asks of
   one game per need. Bound 2: one lost answer from a game still in the world is most likely one late or dropped message, so it is
   asked once more; a second loss in a row means it does not answer for this box, and asking on every area map would repeat the
   kOpenAskLostMs wait without end. The tried list then holds, beside each game asked and done, one mark per lost answer
   (ParityPullLostMark: -100 and below, never a seat, so ParityPullSlotIn on a seat never matches a mark). After a lost pull to
   `slot`: 1 = the game now counts as asked (it is out of the world, or this is its kParityPullLostAsks-th lost answer) - the slot
   itself is added; 0 = one mark is added and the next area map asks it again. */
const int kParityPullLostAsks = 2;
inline int ParityPullLostMark(int slot) { return -100 - slot; }
inline int ParityPullLostTried(int slot, int inWorld, const int* tried, int nTried)
{
    if (inWorld == 0 || slot < 0) return 1;
    int lost = 0;
    for (int i = 0; i < nTried; ++i) if (tried != 0 && tried[i] == ParityPullLostMark(slot)) ++lost;
    return (lost + 1 >= kParityPullLostAsks) ? 1 : 0;
}
/* T-1268 fold (review MED 3 / LOW 4): the same choice, past the games already asked for this need (tried: nTried slots - one that
   refused from an untrusted copy, or whose pull was lost) and past a game the roster shows out of the world now (gone[i] = 1 for
   slots[i]; askerGone = 1 for the asker) - the loaded map counts as fresh for 5 s, so a game that just left can still show there.
   A game in tried is not asked again for this need (a lost-answer mark, ParityPullLostMark, does not count - fold 2: such a game
   is asked again, at most kParityPullLostAsks times); with games tried and none left -> kParityPullAllTried (the need ends: a
   line and a counter). */
inline int ParityPullTarget(int askerSlot, int mySlot, const int* slots, const int* bits, int n, int mapFresh,
                            const int* gone, const int* tried, int nTried, int askerGone)
{
    if (askerSlot >= 0 && mySlot >= 0 && askerSlot != mySlot && askerGone == 0 && ParityPullSlotIn(askerSlot, tried, nTried) == 0)
        return askerSlot;
    if (mySlot < 0 || mapFresh <= 0) return kParityPullMapStale;
    for (int i = 0; i < n; ++i)
        if (slots != 0 && bits != 0 && slots[i] >= 0 && slots[i] != mySlot && bits[i] != 0 && (gone == 0 || gone[i] == 0)
            && ParityPullSlotIn(slots[i], tried, nTried) == 0) return slots[i];
    return (nTried > 0) ? kParityPullAllTried : kParityPullNoTarget;
}
inline int ParityPullTarget(int askerSlot, int mySlot, const int* slots, const int* bits, int n, int mapFresh)
{
    return ParityPullTarget(askerSlot, mySlot, slots, bits, n, mapFresh, 0, 0, 0, 0);
}
/* T-1268 fold (review LOW 4 / MED 3): A PULL STILL WANTED AFTER IT WAS LOST OR REFUSED - read on the next area map (lost) or at the
   refusal. loading: the area picture is loading; resolved: the box is found here; settled: ParityVerdictSettled; mine: this game
   holds it; neverRecv: its copy here is still untrusted. Keep = ask again on the next map; Pull = ask the next game now; End = no
   longer wanted (the box gone, another game holds it now, or the copy is received). */
const int kParityPullRetryKeep = 0;
const int kParityPullRetryPull = 1;
const int kParityPullRetryEnd  = 2;
inline int ParityPullRetryAction(int loading, int resolved, int settled, int mine, int neverRecv)
{
    if (loading != 0) return kParityPullRetryKeep;
    if (resolved == 0) return kParityPullRetryEnd;
    if (settled == 0) return kParityPullRetryKeep;
    return (mine != 0 && neverRecv != 0) ? kParityPullRetryPull : kParityPullRetryEnd;
}
/* T-1268 fold (review LOW 8): IS AN AREA VERDICT SETTLED - a game named (this one or another), or the area going? 0 while the area
   picture is loading, and for 'nobody named yet', 'no answer' (no fresh map) and 'no notebook' (the last map is an old one, or the
   link is down). */
inline int ParityVerdictSettled(int loading, int unowned, int noAnswer, int noNotebook)
{
    return (loading != 0 || unowned != 0 || noAnswer != 0 || noNotebook != 0) ? 0 : 1;
}
/* T-1268 fold (review MED 2): ONE WAIT OF A FILL PUSH (loading, no answer, or the other game's map stale). ticks = the drains it
   has waited, counted now. Past the limit the box is not dropped: it goes on the wait list (WaitBoxAdd), and the next area map
   decides it again - its whole contents still go out once this game can push. */
const int kFillWaitKeep = 0;
const int kFillWaitList = 1;
inline int FillWaitStep(int ticks, int limit) { return (ticks > limit) ? kFillWaitList : kFillWaitKeep; }
/* T-1268 fold 2 (re-check, the no-notebook drop): a fill push whose verdict cannot be read now WAITS (FillWaitStep, then the wait
   list): the area picture loading, no answer (linked, no fresh map) or no notebook (the world-server link down - it was dropped
   before). The wait list's drain keeps all three (ParityVerdictSettled 0) until an area map names the holder. */
inline int FillPushWaits(int loading, int noAnswer, int noNotebook) { return (loading != 0 || noAnswer != 0 || noNotebook != 0) ? 1 : 0; }
/* T-1268 (F1053 (1), decision 1563 a): THE BOXES CHANGED WHILE NOBODY IS NAMED FOR THEIR AREA. A lone change (no paired half on a
   character) the drain reads as 'nobody holds it yet' puts the box's key on a bounded list; the next area map empties it, each box
   read live: this game holds it -> its whole contents go to the other games (the fill push); another game holds it -> that game is
   asked and its answer replaces this game's copy (a non-holder's own change in the wait is lost - decision 1563 a); still nobody
   -> stays listed; the box gone or its area going -> leaves the list. */
const int kWaitBoxAdded   = 0;
const int kWaitBoxAlready = 1;
const int kWaitBoxFull    = 2;
inline int WaitBoxAdd(int listed, size_t size, size_t cap)
{
    if (listed != 0) return kWaitBoxAlready;
    return (size >= cap) ? kWaitBoxFull : kWaitBoxAdded;
}
const int kWaitBoxKeep   = 0;   /* still nobody named (or the verdict cannot be read now): stays listed */
const int kWaitBoxPush   = 1;   /* this game holds it: its whole contents to the other games */
const int kWaitBoxReask  = 2;   /* another game holds it: ask it; its answer replaces this copy */
const int kWaitBoxForget = 3;   /* the box no longer resolves here, or its area is going */
/* loading: the area picture is loading here (T-1268 fold, review LOW 5: read FIRST - a box not found while its area loads stays
   listed); resolved: the key finds the box; settled (ParityVerdictSettled) 0 = no answer, nobody named yet or no notebook; mine /
   held: the verdict */
inline int WaitBoxAction(int loading, int resolved, int settled, int mine, int held)
{
    if (loading != 0) return kWaitBoxKeep;
    if (resolved == 0) return kWaitBoxForget;
    if (settled == 0) return kWaitBoxKeep;
    if (mine != 0) return kWaitBoxPush;
    if (held != 0) return kWaitBoxReask;
    return kWaitBoxForget;
}
inline unsigned int ParityUnknownCount(const std::vector<ParityItem>& items) { return coopmark::OwnerTailUnknown(ParityOwners(items)); }   /* review-inv6p2 LOW */
/* The whole box, from its items - the same sum the plugin builds while walking a live inventory. */
inline unsigned int ParityDigestOf(const std::vector<ParityItem>& items)
{
    unsigned int d = 0;
    for (size_t i = 0; i < items.size(); ++i)
        d += ParityItemHash(items[i].section, items[i].x, items[i].y, items[i].baseSid, items[i].quantity, items[i].quality);
    return d;
}

/* ---- bytes ---- */
inline void ParityPut(std::vector<char>* b, const void* p, size_t n) { const char* c = (const char*)p; b->insert(b->end(), c, c + n); }
inline void ParityPutU32(std::vector<char>* b, unsigned int v) { ParityPut(b, &v, 4); }
inline void ParityPutI32(std::vector<char>* b, int v) { ParityPut(b, &v, 4); }
inline void ParityPutF32(std::vector<char>* b, float v) { ParityPut(b, &v, 4); }
inline bool ParityPutStr(std::vector<char>* b, const std::string& s)
{
    if (s.size() > kParityStrMax) return false;
    b->push_back((char)(unsigned char)s.size());
    b->insert(b->end(), s.begin(), s.end());
    return true;
}
struct ParityCur
{
    const char* p; size_t size; size_t at;
    ParityCur(const char* p_, size_t s_) : p(p_), size(s_), at(0) {}
    bool Get(void* out, size_t n) { if (p == 0 || size - at < n || at > size) return false; std::memcpy(out, p + at, n); at += n; return true; }
    bool U8(int* v) { unsigned char c = 0; if (!Get(&c, 1)) return false; *v = (int)c; return true; }
    bool U16(unsigned int* v) { unsigned short s = 0; if (!Get(&s, 2)) return false; *v = s; return true; }
    bool U32(unsigned int* v) { return Get(v, 4); }
    bool I32(int* v) { return Get(v, 4); }
    bool F32(float* v) { return Get(v, 4); }
    bool Str(std::string* s) { int n = 0; if (!U8(&n) || size - at < (size_t)n) return false; s->assign(p + at, (size_t)n); at += (size_t)n; return true; }
};

/* false (nothing appended) when a box or ground key is empty or too long, or there are more than kParityMaxBoxes rows or
   kParityMaxGroundKeys ground keys. The ground listing's left-out count is sent capped at 65535. */
inline bool EncodeParityReq(std::vector<char>* b, const ParityReq& r)
{
    if (b == 0 || r.boxes.size() > kParityMaxBoxes) return false;
    std::vector<char> o;
    ParityPutI32(&o, r.sx); ParityPutI32(&o, r.sy);
    const unsigned short n = (unsigned short)r.boxes.size();
    ParityPut(&o, &n, 2);
    for (size_t i = 0; i < r.boxes.size(); ++i)
    {
        if (r.boxes[i].key.empty() || !ParityPutStr(&o, r.boxes[i].key)) return false;
        ParityPutU32(&o, r.boxes[i].digest); ParityPutU32(&o, r.boxes[i].items);
    }
    if (r.kind != kParityAskPlain)   /* P109: the PRQK kind tail - absent for a plain ask */
    {
        if (r.kind != kParityAskOpen && r.kind != kParityAskPull && r.kind != kParityAskChar) return false;
        o.push_back('P'); o.push_back('R'); o.push_back('Q'); o.push_back('K'); o.push_back((char)(unsigned char)r.kind);
    }
    if (r.ground != 0)   /* the PRQG ground listing, after the kind tail - absent for an ask that is not a ground ask */
    {
        if (r.groundKeys.size() > kParityMaxGroundKeys) return false;
        o.push_back('P'); o.push_back('R'); o.push_back('Q'); o.push_back('G');
        const unsigned short gn = (unsigned short)r.groundKeys.size();
        ParityPut(&o, &gn, 2);
        const unsigned short gl = (unsigned short)(r.groundLeft > 0xFFFFu ? 0xFFFFu : r.groundLeft);
        ParityPut(&o, &gl, 2);
        for (size_t i = 0; i < r.groundKeys.size(); ++i)
        {
            if (r.groundKeys[i].key.empty() || !ParityPutStr(&o, r.groundKeys[i].key)) return false;
            ParityPutI32(&o, r.groundKeys[i].qty);
            ParityPutI32(&o, r.groundKeys[i].q100);
            o.push_back((char)(r.groundKeys[i].road != 0 ? 1 : 0));
        }
    }
    b->insert(b->end(), o.begin(), o.end());
    return true;
}
/* Nothing is written on a refusal. */
inline int DecodeParityReq(const char* p, size_t size, ParityReq* out)
{
    if (out == 0) return kParityDecodeTooShort;
    ParityCur c(p, size);
    ParityReq r;
    unsigned int n = 0;
    if (!c.I32(&r.sx) || !c.I32(&r.sy) || !c.U16(&n)) return kParityDecodeTooShort;
    if (n > kParityMaxBoxes) return kParityDecodeTooMany;
    for (unsigned int i = 0; i < n; ++i)
    {
        ParityBoxRow row;
        if (!c.Str(&row.key) || !c.U32(&row.digest) || !c.U32(&row.items)) return kParityDecodeTooShort;
        if (row.key.empty()) return kParityDecodeBadKey;
        r.boxes.push_back(row);
    }
    if (c.at < size && size - c.at >= 5 && std::memcmp(p + c.at, "PRQK", 4) == 0)   /* P109: the kind tail (any other trailing bytes stay refused) */
    {
        const int k = (int)(unsigned char)p[c.at + 4];
        if (k != kParityAskOpen && k != kParityAskPull && k != kParityAskChar) return kParityDecodeBadKind;
        r.kind = k; c.at += 5;
        for (size_t i = 0; i < r.boxes.size(); ++i) r.boxes[i].kind = k;
    }
    if (c.at < size && size - c.at >= 8 && std::memcmp(p + c.at, "PRQG", 4) == 0)   /* the ground listing, after the kind tail */
    {
        c.at += 4;
        unsigned int gn = 0, gl = 0;
        if (!c.U16(&gn) || !c.U16(&gl)) return kParityDecodeTooShort;
        if (gn > kParityMaxGroundKeys) return kParityDecodeTooMany;
        for (unsigned int i = 0; i < gn; ++i)
        {
            ParityGroundRow g;
            int rf = 0;
            if (!c.Str(&g.key) || !c.I32(&g.qty) || !c.I32(&g.q100) || !c.U8(&rf)) return kParityDecodeTooShort;
            if (g.key.empty()) return kParityDecodeBadKey;
            if (rf > 1) return kParityDecodeBadFlag;
            g.road = rf;
            r.groundKeys.push_back(g);
        }
        r.ground = 1;
        r.groundLeft = gl;
    }
    if (c.at != size) return kParityDecodeTrailing;
    *out = r;
    return kParityDecodeOk;
}

/* THE GROUND CATCH-UP PLAN (holder side). `holder`: the holder's ground items in the sector (road 1 = an item the ground road
   put down there, 0 = the world's own loose loot, which each game places for itself); `asked`: the asker's listing - every ground
   item it has there, each flagged road or not (a game started again knows none of its earlier road items, so an item it got by
   the road and saved is listed with road 0). Pairing, the listed road rows before the other listed rows at each step: (1) the same
   key, with any unpaired holder item - among several, the better quantity and quality match (coopground::GroundBagRank), then a
   road item; (2) an unpaired holder ROAD item of the same sid within coopground::kGroundNearTenths measured flat (a dropped item
   settles at a different height on each game), the best by coopground::GroundNearBetter - quantity and quality match, then the
   smaller height difference, then the flat distance; (3) the same, with the holder's other items. *add: the holder's road items
   nothing listed pairs with (each is sent as a GROUND ADD; world loot never is) - left empty when `listingCut` != 0 (the asker
   left items out at its cap, so an unpaired holder item may be one it has); *gone: the listed ROAD rows nothing of the holder's
   pairs with (each is sent as a GROUND GONE; a listed row that is not road never is). A key that does not parse as a ground key
   is in neither list. Returns the holder road items left unpaired that were kept out of *add because the listing was cut.
   *pairsOut (may be 0): every pair made, (holder index, asked index) - the holder tells the asker the name of a pair whose ids differ.
   holderWhole != 0 (the holder's walk of the sector was whole - not cut, not truncated - and its ground there is settled, loaded
   and has had the area's stored record applied; the caller decides): the holder's ground is the authority for the sector, so
   (1) a listed row that is NOT road and pairs with nothing of the holder's is a GONE too (also in *goneUnmarked, may be 0; never
   when `listingCut` != 0 - the holder's copy of it may be paired with nothing because the asker left it out, and no ADD goes) - a
   restarted asker has forgotten which items came by the road, so an item it lists unmarked that the holder lacks (one picked
   before the asker's restart, or loot only the asker placed) leaves; and (2) the holder's WORLD LOOT that nothing listed pairs with
   goes in *addWorld (may be 0; never when `listingCut` != 0). World loot is kept out of *add because each game places its own: an
   unpaired holder copy usually means the asker's copy lies elsewhere, and while unmarked rows never left that copy stayed, so an
   ADD made a double. With (1) every unpaired listed copy in the sector leaves, so the holder's copy is what makes both games the
   same - the caller sends *addWorld only once all of this answer's GONEs went out. A holder world-loot item within
   kParityWorldAddEdgeTenths of its sector's edge is never in *addWorld: the asker's copy may lie across the edge, in another
   sector's listing this answer cannot remove. With holderWhole 0 an unmarked row is never a GONE and *addWorld stays empty. The
   asker leaves its own unconfirmed drops OUT of its listing. */
/* The count an asker sends as its listing's `groundLeft` (0 = the listing is whole): the items left out at the cap, plus the keyless
   items lying in the sector (they cannot be listed, yet the holder's copy of one would come back as a world ADD beside it), and at
   least 1 when the ground walk itself was cut (a missing item is not known to be absent). Clamped to the wire's 16 bits. */
inline unsigned int ParityListingLeft(unsigned int cappedOut, unsigned int keylessHere, int walkCut)
{
    unsigned long long n = (unsigned long long)cappedOut + (unsigned long long)keylessHere;
    if (walkCut != 0 && n == 0) n = 1;
    return (n > 0xFFFFull) ? 0xFFFFu : (unsigned int)n;
}
const long kParityWorldAddEdgeTenths = 50;          /* 5 world units */
const long kParitySectorTenths = 46080;             /* poskey.h kSectorSize (4608 units) in tenths */
const long kParitySectorOriginTenths = 1474560;     /* poskey.h kSectorOrigin (147456 units) in tenths */
/* 1 = the key's flat position lies within `margin` tenths of an edge of the key's own sector (or outside it) */
inline int ParityGroundNearEdge(const coopground::GroundKeyParts& p, long margin)
{
    const long left = (long)p.sx * kParitySectorTenths - kParitySectorOriginTenths;
    const long top = (long)p.sy * kParitySectorTenths - kParitySectorOriginTenths;
    const long dx0 = p.x10 - left, dx1 = left + kParitySectorTenths - p.x10;
    const long dz0 = p.z10 - top, dz1 = top + kParitySectorTenths - p.z10;
    return (dx0 < margin || dx1 < margin || dz0 < margin || dz1 < margin) ? 1 : 0;
}
inline size_t ParityGroundPlan(const std::vector<ParityGroundRow>& holder, const std::vector<ParityGroundRow>& asked, int listingCut,
                               std::vector<size_t>* add, std::vector<size_t>* gone, std::vector<std::pair<size_t, size_t> >* pairsOut = 0,
                               int holderWhole = 0, std::vector<size_t>* goneUnmarked = 0, std::vector<size_t>* addWorld = 0)
{
    if (addWorld != 0) addWorld->clear();
    if (goneUnmarked != 0) goneUnmarked->clear();
    if (pairsOut != 0) pairsOut->clear();
    if (add == 0 || gone == 0) return 0;
    add->clear(); gone->clear();
    const size_t hn = holder.size(), an = asked.size();
    std::vector<coopground::GroundKeyParts> hp(hn), ap(an);
    std::vector<int> hOk(hn, 0), aOk(an, 0), hUsed(hn, 0), aUsed(an, 0);
    for (size_t i = 0; i < hn; ++i) { std::memset(&hp[i], 0, sizeof hp[i]); hOk[i] = (coopground::GroundKeyParse(holder[i].key.c_str(), &hp[i]) == 1) ? 1 : 0; }
    for (size_t j = 0; j < an; ++j) { std::memset(&ap[j], 0, sizeof ap[j]); aOk[j] = (coopground::GroundKeyParse(asked[j].key.c_str(), &ap[j]) == 1) ? 1 : 0; }
    /* T-1533 D1: a listed name carrying an id (groundkey.h GroundNameIdOf) is that one item: paired with the holder's item of the same id
       first; two items that both carry ids are never paired by key or by nearness - only rows with no id are (by quantity / quality) */
    std::vector<unsigned long long> hId(hn, 0ull), aId(an, 0ull);
    for (size_t i = 0; i < hn; ++i) hId[i] = coopground::GroundNameIdOf(holder[i].key.c_str());
    for (size_t j = 0; j < an; ++j) aId[j] = coopground::GroundNameIdOf(asked[j].key.c_str());
    for (size_t j = 0; j < an; ++j)
    {
        if (aOk[j] == 0 || aId[j] == 0) continue;
        for (size_t i = 0; i < hn; ++i)
            if (hOk[i] != 0 && hUsed[i] == 0 && hId[i] == aId[j]) { hUsed[i] = 1; aUsed[j] = 1; if (pairsOut != 0) pairsOut->push_back(std::make_pair(i, j)); break; }
    }
    std::vector<size_t> order;   /* the listed road rows first, then the others, each in listing order */
    order.reserve(an);
    for (size_t j = 0; j < an; ++j) if (asked[j].road != 0) order.push_back(j);
    for (size_t j = 0; j < an; ++j) if (asked[j].road == 0) order.push_back(j);
    const long long nearMax = (long long)coopground::kGroundNearTenths * (long long)coopground::kGroundNearTenths;
    for (int step = 0; step < 3; ++step)   /* 0: the same key, any holder item; 1: near, the holder's road items; 2: near, the rest */
    {
        for (size_t o = 0; o < order.size(); ++o)
        {
            const size_t j = order[o];
            if (aOk[j] == 0 || aUsed[j] != 0) continue;
            size_t best = hn;
            int bestRank = 0, bestRoad = 0;
            long long bestDy = 0, bestD = 0;
            for (size_t i = 0; i < hn; ++i)
            {
                if (hOk[i] == 0 || hUsed[i] != 0) continue;
                if (hId[i] != 0 && aId[j] != 0) continue;   /* T-1533 D1: two ids that differ are two items */
                const int rk = coopground::GroundBagRank(holder[i].qty, holder[i].q100, asked[j].qty, asked[j].q100);
                const int isRoad = (holder[i].road != 0) ? 1 : 0;
                if (step == 0)
                {
                    if (coopground::GroundKeySame(hp[i], ap[j]) == 0) continue;
                    if (best == hn || rk < bestRank || (rk == bestRank && isRoad > bestRoad)) { best = i; bestRank = rk; bestRoad = isRoad; }
                    continue;
                }
                if ((step == 1) != (isRoad != 0)) continue;
                const long long d = coopground::GroundKeyDist2XZ(hp[i], ap[j]);   /* -1 = another sid */
                if (d < 0 || d > nearMax) continue;
                const long long dy = coopground::GroundKeyDy(hp[i], ap[j]);
                if (best == hn || coopground::GroundNearBetter(rk, dy, d, bestRank, bestDy, bestD) != 0) { best = i; bestRank = rk; bestDy = dy; bestD = d; }
            }
            if (best < hn) { hUsed[best] = 1; aUsed[j] = 1; if (pairsOut != 0) pairsOut->push_back(std::make_pair(best, j)); }
        }
    }
    size_t held = 0;
    for (size_t i = 0; i < hn; ++i)
    {
        if (hOk[i] == 0 || hUsed[i] != 0) continue;
        if (holder[i].road != 0) { if (listingCut != 0) ++held; else add->push_back(i); }
        else if (addWorld != 0 && holderWhole != 0 && listingCut == 0 && ParityGroundNearEdge(hp[i], kParityWorldAddEdgeTenths) == 0) addWorld->push_back(i);
    }
    for (size_t j = 0; j < an; ++j)
    {
        if (aOk[j] == 0 || aUsed[j] != 0) continue;
        if (asked[j].road != 0) gone->push_back(j);
        else if (holderWhole != 0 && listingCut == 0) { gone->push_back(j); if (goneUnmarked != 0) goneUnmarked->push_back(j); }
    }
    return held;
}

/* TEST-ONLY (`groundtest unhookedtwin`, T-1636): how many of a listing's rows with no id lie at the very key in the name of a listed
   row that carries an id - the clash of T3754 */
inline int ParityBareAtSharedKey(const std::vector<ParityGroundRow>& rows)
{
    int c = 0;
    for (size_t j = 0; j < rows.size(); ++j)
    {
        if (coopground::GroundNameIdOf(rows[j].key.c_str()) != 0) continue;
        for (size_t i = 0; i < rows.size(); ++i)
            if (coopground::GroundNameIdOf(rows[i].key.c_str()) != 0 && coopground::GroundNameSame(rows[i].key.c_str(), rows[j].key.c_str()) != 0) { ++c; break; }
    }
    return c;
}

/* false (nothing appended) for a bad status, an empty or long key, a long string, too many items, or items on a
   status other than CONTENTS. */
inline bool EncodeParityBox(std::vector<char>* b, const ParityBox& m, const ParityLimits& L = ParityLimits())
{
    if (b == 0 || m.status < 0 || m.status > kParityStatusMax || m.key.empty()) return false;
    if (m.items.size() > L.maxItems || m.items.size() > 65535u) return false;
    if (m.status != kParityStatusContents && !m.items.empty()) return false;
    std::vector<char> o;
    o.push_back((char)(unsigned char)m.status);
    if (!ParityPutStr(&o, m.key)) return false;
    ParityPutU32(&o, m.digest);
    const unsigned short n = (unsigned short)m.items.size();
    ParityPut(&o, &n, 2);
    for (size_t i = 0; i < m.items.size(); ++i)
    {
        const ParityItem& it = m.items[i];
        if (!ParityPutStr(&o, it.section)) return false;
        ParityPutI32(&o, it.x); ParityPutI32(&o, it.y); ParityPutI32(&o, it.quantity);
        if (!ParityPutStr(&o, it.baseSid) || !ParityPutStr(&o, it.companySid)
            || !ParityPutStr(&o, it.materialSid) || !ParityPutStr(&o, it.colorSid)) return false;
        ParityPutF32(&o, it.quality); ParityPutF32(&o, it.charges);
        ParityPutI32(&o, it.functionKind); ParityPutI32(&o, it.level);
        o.push_back((char)(unsigned char)(it.unique != 0 ? 1 : 0));
    }
    coopmark::EncodeOwnerTail(&o, ParityOwners(m.items), 0, L.tailMax, L.bag.markMax);   /* inv6 phase 2: nothing when no item is marked */
    gearwire::EncodeGearTail(&o, ParityGear(m.items), 0, L.tailMax, L.bag.markMax, L.bag.crafterMax);   /* the items' uniforms and crafters after the owner tail: nothing when none has one */
    {   /* bag23 part 2 (protocol 81): packs' contents LAST, in the kit's BAGK form keyed by item index - nothing when no pack holds
           anything. A block that will not encode (a pack over the cap, a bad row) refuses the whole answer: a box whose pack would
           be rebuilt EMPTY is the loss this block exists to end. The digest is unchanged (packs' rows are not in it). */
        std::vector<coopbag::KitBag> kb;
        for (size_t i = 0; i < m.items.size(); ++i)
            if (!m.items[i].bag.empty()) { coopbag::KitBag k; k.kitIndex = (unsigned int)i; k.rows = m.items[i].bag; kb.push_back(k); }
        if (!coopbag::EncodeKitBags(&o, kb, m.items.size(), L.bag)) return false;
    }
    b->insert(b->end(), o.begin(), o.end());
    return true;
}
/* Nothing is written on a refusal. An item with an empty base sid is refused as short: nothing can be made from it. */
inline int DecodeParityBox(const char* p, size_t size, ParityBox* out, const ParityLimits& L = ParityLimits())
{
    if (out == 0) return kParityDecodeTooShort;
    ParityCur c(p, size);
    ParityBox m;
    unsigned int n = 0;
    if (!c.U8(&m.status)) return kParityDecodeTooShort;
    if (m.status > kParityStatusMax) return kParityDecodeBadStatus;
    if (!c.Str(&m.key) || !c.U32(&m.digest) || !c.U16(&n)) return kParityDecodeTooShort;
    if (m.key.empty()) return kParityDecodeBadKey;
    if (n > L.maxItems) return kParityDecodeTooMany;
    if (m.status != kParityStatusContents && n != 0) return kParityDecodeTooMany;
    for (unsigned int i = 0; i < n; ++i)
    {
        ParityItem it; int u = 0;
        if (!c.Str(&it.section) || !c.I32(&it.x) || !c.I32(&it.y) || !c.I32(&it.quantity)
            || !c.Str(&it.baseSid) || !c.Str(&it.companySid) || !c.Str(&it.materialSid) || !c.Str(&it.colorSid)
            || !c.F32(&it.quality) || !c.F32(&it.charges) || !c.I32(&it.functionKind) || !c.I32(&it.level) || !c.U8(&u))
            return kParityDecodeTooShort;
        if (it.baseSid.empty()) return kParityDecodeTooShort;
        it.unique = u;
        m.items.push_back(it);
    }
    if (n != 0 && c.at < size && coopmark::OwnerTailAt(p, size, c.at))   /* inv6 phase 2: the owner tail */
    {
        std::vector<coopmark::OwnerId> own; size_t oe = 0;
        if (coopmark::DecodeOwnerTail(p, size, c.at, m.items.size(), &own, &oe, L.tailMax, L.bag.markMax) != coopmark::kOwnOk) return kParityDecodeBadOwner;
        for (size_t i = 0; i < own.size(); ++i) m.items[i].owner = own[i];
        c.at = oe;
    }
    if (n != 0 && c.at < size && gearwire::GearTailAt(p, size, c.at))   /* the gear tail, after the owner tail */
    {
        std::vector<gearwire::GearMarks> gear; size_t ge = 0;
        if (gearwire::DecodeGearTail(p, size, c.at, m.items.size(), &gear, &ge, L.tailMax, L.bag.markMax, L.bag.crafterMax) != gearwire::kGearOk) return kParityDecodeBadGear;
        for (size_t i = 0; i < gear.size(); ++i) m.items[i].gear = gear[i];
        c.at = ge;
    }
    if (n != 0 && c.at < size)   /* bag23 part 2: the optional BAGK packs block, LAST (absent = no pack holds anything) */
    {
        size_t o2 = c.at;
        unsigned int mk = 0;
        if (coopbag::BagGetU32(p, size, &o2, &mk) && mk == coopbag::kKitBagMarker)
        {
            std::vector<coopbag::KitBag> kb;
            size_t ke = 0;
            int rowWhy = coopbag::kBagOk;
            if (coopbag::DecodeKitBags(p, size, c.at, m.items.size(), &kb, &ke, &rowWhy, L.bag) != coopbag::kKitBagOk)
                return ParityBagRowWhy(rowWhy);   /* a pack's rows' bad gear tail or bad BAGN tail has its own reason */
            for (size_t i = 0; i < kb.size(); ++i) m.items[kb[i].kitIndex].bag.swap(kb[i].rows);
            c.at = ke;
        }
    }
    if (c.at != size) return kParityDecodeTrailing;
    *out = m;
    return kParityDecodeOk;
}

/* A BOX answer longer than `limit` that carries uniforms / crafters (the items' GEML tail, or a pack's rows' in the BAGK block),
   encoded again WITHOUT them when that brings it within `limit`. The world server's road refuses a message over its limit
   (cooplive::kLiveInnerMax) whole; this keeps the contents arriving with the marks left off. 1 = *out is the shorter answer and
   *fields the fields left off; 0 = within the limit already, not a readable answer, no marks, or still over the limit without them
   (*out and *fields untouched). The digest is unchanged (the marks are not in it). */
inline int ParityBoxFitWithoutGear(const char* p, size_t size, size_t limit, std::vector<char>* out, unsigned int* fields)
{
    if (p == 0 || out == 0 || size <= limit) return 0;
    ParityBox m;
    if (DecodeParityBox(p, size, &m) != kParityDecodeOk) return 0;
    unsigned int n = 0;
    for (size_t i = 0; i < m.items.size(); ++i)
    {
        ParityItem& it = m.items[i];
        n += (it.gear.uniformSid.empty() ? 0u : 1u) + (it.gear.crafter.empty() ? 0u : 1u);
        it.gear = gearwire::GearMarks();
        for (size_t k = 0; k < it.bag.size(); ++k)
        {
            n += (it.bag[k].gear.uniformSid.empty() ? 0u : 1u) + (it.bag[k].gear.crafter.empty() ? 0u : 1u);
            it.bag[k].gear = gearwire::GearMarks();
        }
    }
    if (n == 0) return 0;
    std::vector<char> b;
    if (!EncodeParityBox(&b, m) || b.size() > limit) return 0;
    out->swap(b);
    if (fields) *fields = n;
    return 1;
}

/* THE GROUND SETTLE STEP: one zone poll's ground item count for a sector into its settle record. *state: 0 = not counted since
   the sector became active here, 1 = counted once (*last holds the count), 2 = settled (the same count on two consecutive polls;
   it stays settled until the record is cleared). A zone's saved ground items are placed some time after the sector appears, so a
   ground listing or a catch-up answer read before the count holds still misses some of them. Returns 1 when settled. */
inline int GroundSettleStep(int* last, unsigned char* state, int count)
{
    if (last == 0 || state == 0) return 0;
    if (*state == 2) return 1;
    if (*state == 1 && *last == count) { *state = 2; return 1; }
    *last = count; *state = 1;
    return 0;
}

} // namespace cooppar

// clothing.cpp - replicate worn items. See clothing.h for the contract and why it differs
// in shape from the appearance fix.

#include "clothing.h"
#include "spawn.h"
#include "../common/copykeep.h"   /* copy1: KitPlacement */
#include "../common/kitdelta.h"   /* T-1449 fix (design (a)): the copy re-dressed by changes only */
#include "items.h"   /* inv6 phase 2: ItemOwnerOf / ItemOwnerApplyTo - the worn kit's stolen marks */
#include "appearance.h"   /* LIMBS: CopyRebuildInFlightAny */
#include "hooks.h"   /* LIMBS: coop::AddHook - the amputate gate */
#include "net/session.h"   /* LIMBS: net::IsUidMine / IsUidMineAnyThread */
#include "medical.h"       /* StatePush: an owned character's limb change goes out at once */
#include <set>
#include <vector>
#include "../common/limbwire.h"   /* LIMBS: the limb block and the copy's plan per limb */
#include "../common/limbevent.h"   /* T-1442 step 2: the amputate hook's note list and the drain's rule */
#include <map>   /* LIMBS: the copy limbs whose owner sid made no item here */
#include "store.h"   /* LIMBS: EngineWritesBlocked, StoreIsDeadPod */
#include "policy.h"   /* LIMBS: PolicyVtableRvaPod / PolicyClassNamePod - the made limb item's RTTI class */
#include "combat.h"   /* copy3: ReadAnimalAge01 - the animal test (CharacterAnimal getter offset) */
#include "stats.h"    /* LIMBS: StatsRecalcCopy - a copy's stats recalculated after its limb changes */
#include "../common/clothsweep.h"   /* T-1570 (owner 2027): the clothing sweep's decisions and lines */

#include "coop_log.h"
#include <stdint.h>   /* mig3: what <core/Functions.h> also brought in */
#include "game/Character.h"
#include "addresses.h"   /* mig3: coop::GameWorldPtr() / OptionsPtr() - our rows for what `ou` / `options` imported */
#include "game/GameWorld.h"
#include "game/GameData.h"
#include "game/GameDataManager.h"
#include "game/RootObjectFactory.h"
#include "game/Inventory.h"
#include "game/Item.h"
#include "game/hand.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include <sstream>
#include <locale>
#include <cstring>
#include <cstdio>   /* quality1: the summary's quality */

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
static swlogbudget::Gate s_rlLimbEvLogged;   /* [LIMBS] event uid */
static swlogbudget::Gate s_rlLimbOwnLogged;   /* [LIMBS] owned uid */
static swlogbudget::Gate s_rlToolOtherClassLogged;   /* [POSE] work tool */

namespace coop {

namespace {

const size_t kInventoryOff = 0x2E8;   // Character -> Inventory*
const size_t kSectionsOff  = 0x028;   // Inventory -> unordered_map<string, InventorySection*>
const size_t kPlatoonContainerOff = 0x10;   // ActivePlatoon -> GameDataContainer*

// F183: the item-state record type, taken from Item::serialiseInInventory, which is a
// one-line forwarder calling the virtual at vtable+0x258 with this value.
const int kItemStateType = 0x2A;

// F183: the only key that has to be set. The other three (`company sid`, `material sid`,
// `level`) are read by createItem too, and every one of them is null-checked downstream with
// a default substituted - verified in the decompile, not assumed.
const char* kBaseSidKey     = "base data sid";
const char* kCompanySidKey  = "company sid";
const char* kMaterialSidKey = "material sid";
const char* kLevelKey       = "level";
const char* kColorSidKey    = "color sid";   /* quality1: the colour the live item moves carry too */

// Read a string value out of a GameData's `stringFields`, or "" if absent. `find` rather than
// operator[] so a missing key is not silently INSERTED into the engine's own record.
std::string SData(::GameData* gd, const char* key)
{
    typedef boost::unordered::unordered_map<std::string, std::string,
        boost::hash<std::string>, std::equal_to<std::string>,
        Ogre::STLAllocator<std::pair<std::string const, std::string>,
        Ogre::GeneralAllocPolicy> > M;
    const M& m = gd->stringFields;
    M::const_iterator it = m.find(std::string(key));
    return it == m.end() ? std::string() : it->second;
}

int IData(::GameData* gd, const char* key)
{
    typedef boost::unordered::unordered_map<std::string, int,
        boost::hash<std::string>, std::equal_to<std::string>,
        Ogre::STLAllocator<std::pair<std::string const, int>,
        Ogre::GeneralAllocPolicy> > M;
    const M& m = gd->intFields;
    M::const_iterator it = m.find(std::string(key));
    return it == m.end() ? 0 : it->second;
}

struct Counters
{
    int captured;      // characters whose garments were read
    int itemsCaptured;
    int applied;       // characters rebuilt
    int itemsCreated;
    int itemsUnresolved;   // base sid did not resolve on this instance
    int itemsAddFailed;    // created but the inventory refused it
    int noContainer;       // could not obtain a data container
    int detailsRead, detailsReadFault, detailsWritten, detailsWriteFault, detailsAbsent, detailsBad;   // quality1
    int addPlacedBySection, addFailedDestroyed, addSectionFault;   // copy1 (COPY2): after a whole-inventory refusal
    int addEnabledForAdd, addDestroyRefused, addDestroyFault, addEnabledRestoreFault;   // copy2: section switched on for the add; the guarded destroy's answer
    int addPlacedEngineRoute, addEngineRouteNoCell;   // copy3: animal copies - placed through the engine's own animal route / no free cell
    int kitPlacedExact, kitRelocated, kitLost;   // kit2: at the owner's section and cell / that section's first free cell / no room there
    Counters() : captured(0), itemsCaptured(0), applied(0), itemsCreated(0),
                 itemsUnresolved(0), itemsAddFailed(0), noContainer(0),
                 detailsRead(0), detailsReadFault(0), detailsWritten(0), detailsWriteFault(0), detailsAbsent(0), detailsBad(0),
                 addPlacedBySection(0), addFailedDestroyed(0), addSectionFault(0),
                 addEnabledForAdd(0), addDestroyRefused(0), addDestroyFault(0), addEnabledRestoreFault(0),
                 addPlacedEngineRoute(0), addEngineRouteNoCell(0), kitPlacedExact(0), kitRelocated(0), kitLost(0) {}
};
Counters g_c;
/* bag23 part 1 (inv3 phase 2): the packs' contents on the kit - bagRows[captured,applied,relocated,lost] on the REPORT line */
long long g_bagRowsCaptured = 0, g_bagRowsApplied = 0, g_bagRowsRelocated = 0, g_bagRowsLost = 0;
long long g_bagPacksRefused = 0, g_bagKitBad = 0, g_bagKitEncodeRefused = 0;
/* T-1463: 1 while CaptureGarmentsForDigest reads a kit only to compare it (the character check, items.cpp) - nothing is sent, so the
   kit's send counters and the refused-pack line (which says the COPY's pack will be empty) are not touched. MAIN THREAD. */
static int g_captureForDigest = 0;
/* kit2 (owner 102, protocol 83): the kit's cells block - kitCells[absent,bad,encodeRefused] on the REPORT line */
long long g_kitCellsAbsent = 0, g_kitCellsBad = 0, g_kitCellsEncodeRefused = 0;
/* T-1449 fix (design (a), F1799): the re-dress by changes only - kitDelta[...] on the REPORT line (kept counts every kept item;
   changedInPlace and moved are among them; removeFault = a take-out or destroy that faulted or was refused) */
long long g_kdKept = 0, g_kdChangedInPlace = 0, g_kdMoved = 0, g_kdRemoved = 0, g_kdAdded = 0, g_kdNotKeptMark = 0, g_kdPacksRefilled = 0,
          g_kdRemoveFault = 0;
long long g_kdSameSlot = 0, g_kdSameSlotLines = 0;   /* review fold 1: a removed item and an added row of the same section and base */

bool Ptr(const void* p)
{
    uintptr_t v = (uintptr_t)p;
    if (v < 0x10000 || v >= 0x00007FFFFFFFFFFFull) return false;
    if (v & 0x7) return false;
    __try { volatile uintptr_t probe = *(uintptr_t*)v; (void)probe; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return true;
}

/* quality1: the same Item fields the live item moves read and write (items.cpp kItemCharges 0x118 / kItemQuality 0x11C /
   kItemQuantity 0x12C). POD helpers: no object with a destructor in a __try function (C2712). */
const size_t kItemCharges  = 0x118;   // chargesLeft (float)
const size_t kItemQuality  = 0x11C;   // quality (float)
const size_t kItemQuantity = 0x12C;   // quantity (int)
const size_t kItemFunction = 0x124;   // functionKind (int)
const size_t kItemUnique   = 0x12A;   // isUnique (bool)
int ReadItemDetailPod(const void* item, float* quality, float* charges, int* quantity, int* function, unsigned char* unique)
{
    __try
    {
        *quality = *(const float*)((const char*)item + kItemQuality);
        *charges = *(const float*)((const char*)item + kItemCharges);
        *quantity = *(const int*)((const char*)item + kItemQuantity);
        *function = *(const int*)((const char*)item + kItemFunction);
        *unique = *(const unsigned char*)((const char*)item + kItemUnique);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int WriteItemDetailPod(void* item, float quality, float charges, int quantity, int function, unsigned char unique, float* readBack)
{
    __try
    {
        *(int*)((char*)item + kItemQuantity) = quantity;
        *(float*)((char*)item + kItemQuality) = quality;
        *(float*)((char*)item + kItemCharges) = charges;
        *(int*)((char*)item + kItemFunction) = function;
        *(unsigned char*)((char*)item + kItemUnique) = unique ? 1 : 0;
        *readBack = *(const float*)((const char*)item + kItemQuality);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

bool Obj(const void* p)
{
    if (!Ptr(p)) return false;
    uintptr_t vtable = *(uintptr_t*)p;
    uintptr_t base = (uintptr_t)::GetModuleHandleA(0);
    return vtable > base && vtable < base + 0x4000000;
}

std::string S(long long v)
{
    std::stringstream ss;
    ss.imbue(std::locale::classic());
    ss << v;
    return ss.str();
}

typedef boost::unordered::unordered_map<std::string, InventorySection*,
    boost::hash<std::string>, std::equal_to<std::string>,
    Ogre::STLAllocator<std::pair<std::string const, InventorySection*>,
    Ogre::GeneralAllocPolicy> > SecMap;

Inventory* GetInventory(::Character* c)
{
    if (c == 0 || !Obj(c)) return 0;
    void* inv = *(void**)((char*)c + kInventoryOff);
    return Obj(inv) ? (Inventory*)inv : 0;
}

void PutU32(std::vector<char>* b, unsigned int v)
{
    size_t at = b->size();
    b->resize(at + 4);
    std::memcpy(&(*b)[at], &v, 4);
}

void PutStr(std::vector<char>* b, const std::string& s)
{
    PutU32(b, (unsigned int)s.size());
    b->insert(b->end(), s.begin(), s.end());
}

bool GetU32(const std::vector<char>& b, size_t* at, unsigned int* out)
{
    if (b.size() < *at + 4) return false;
    std::memcpy(out, &b[*at], 4);
    *at += 4;
    return true;
}

const unsigned int kMaxStrLen = 4096;
const unsigned int kMaxItems  = 256;

bool GetStr(const std::vector<char>& b, size_t* at, std::string* out)
{
    unsigned int len = 0;
    if (!GetU32(b, at, &len)) return false;
    if (len > kMaxStrLen || b.size() < *at + len) return false;
    out->assign(len ? &b[*at] : "", len);
    *at += len;
    return true;
}

// A container to create the item-state record in.
//
// F065's caveat still stands and is repeated here rather than quietly inherited: the P007
// spike parked its records in the PLATOON's container, and those are dropped whenever the
// engine next serialises that platoon. That is acceptable for a record we consume
// immediately - createItem reads it and we never look at it again - and it is NOT acceptable
// as a long-term home. A real sync layer must own its own container.
GameDataContainer* GetScratchContainer(::Character* c)
{
    ActivePlatoon* ap = c->getSquad();
    if (!Obj(ap)) return 0;
    GameDataContainer* container = *(GameDataContainer**)((char*)ap + kPlatoonContainerOff);
    return Obj(container) ? container : 0;
}

} // namespace

/* quality1: the item's quality / charges / quantity (live fields) and its colour (from the engine's own item-state record). */
static coopgarment::GarmentDetail CaptureDetail(Item* item, const std::string& colorSid)
{
    coopgarment::GarmentDetail d;
    float q = 0.0f, ch = 0.0f; int n = 1, fn = 0; unsigned char un = 0;
    if (ReadItemDetailPod(item, &q, &ch, &n, &fn, &un))
    {
        if (g_captureForDigest == 0) ++g_c.detailsRead;
        d.quality = q; d.charges = ch; d.quantity = (n >= 1) ? (unsigned int)n : 1u;
        d.functionKind = fn; d.unique = un ? 1 : 0;
    }
    else if (g_captureForDigest == 0) ++g_c.detailsReadFault;
    d.colorSid = colorSid;
    coop::ItemOwnerOf((void*)item, &d.owner);   /* inv6 phase 2 (R6): MAIN THREAD (appearance.cpp's settle send) */
    coop::ItemGearOf((void*)item, &d.gear);   /* a gear item's uniform and crafter (the kit's GEML tail): MAIN THREAD */
    return d;
}

/* bag23 part 1 (inv3 phase 2, D3(b)): the contents of the kit item just pushed, when it is a pack - depth 1, read by items.cpp's own
   pack reader (ItBagRowsOf: the +0x290 back-pointer test, the ItReadFields fields, each row's stolen mark). MAIN THREAD (the
   settle send). A pack holding nothing is not listed. A pack whose contents cannot travel WHOLE (unreadable, too many levels
   of packs) is not listed either - counted and logged: that copy's pack is empty, never partly filled. */
static void CaptureBag(Item* item, GarmentSet* out)
{
    if (out->Count() == 0) return;
    coopbag::KitBag kb;
    kb.kitIndex = (unsigned int)(out->Count() - 1);
    int why = 0, overLong = 0;   /* T-1579 T3636 fold: coopbag::kBagReadKit - an item whose id is over 255 is left out alone, as the pack's ADD leaves it */
    const int r = coop::ItemBagRowsOf((void*)item, &kb.rows, &why, coopbag::kBagReadKit, &overLong);
    if (r == 0 || (r == 1 && kb.rows.empty())) return;
    if (r < 0)
    {
        if (g_captureForDigest != 0) return;   /* T-1463: a digest read - the pack is left out as the kit's send leaves it out */
        ++g_bagPacksRefused;
        ErrorLog("[DEADLOOK] kit pack " + out->baseSids.back() + " in '" + out->sections.back() + "': its contents cannot ride the kit ("
                 + coop::ItemBagWhyName(why) + ") - the copy's pack will be EMPTY (bagPacksRefused)");
        return;
    }
    if (g_captureForDigest == 0) g_bagRowsCaptured += (long long)kb.rows.size();
    out->bags.push_back(kb);
}

bool CaptureGarments(::Character* c, GarmentSet* out)
{
    Inventory* inv = GetInventory(c);
    if (inv == 0 || out == 0) return false;

    // F185: the four keys are read from the ENGINE'S OWN serialiser, not from guessed member
    // offsets on Item. `serialiseInInventory` is a one-line forwarder to the virtual that
    // writes an item-state record (type 0x2A), so whatever the engine considers the item's
    // identity is exactly what comes back - including the `company sid` a weapon needs.
    GameDataContainer* container = GetScratchContainer(c);
    if (container == 0) { if (g_captureForDigest == 0) ++g_c.noContainer; return false; }

    const SecMap& secs = *(const SecMap*)((char*)inv + kSectionsOff);
    if (secs.size() > 64) return false;

    for (SecMap::const_iterator it = secs.begin(); it != secs.end(); ++it)
    {
        InventorySection* sec = it->second;
        if (!Ptr(sec)) continue;
        const Ogre::vector<InventorySection::SectionItem>::type& si = sec->items;
        if (si.size() > 256) continue;
        for (size_t k = 0; k < si.size(); ++k)
        {
            Item* item = si[k].item;
            if (!Obj(item)) continue;

            ::GameData* st = item->saveIntoInventoryRecord(container, 0);
            if (!Obj(st))
            {
                // Fall back to the base record alone rather than dropping the item silently.
                // A garment that arrives without its company sid still appears; a garment that
                // is never sent cannot.
                ::GameData* gd = item->getRecordDirect();
                if (!Obj(gd)) continue;
                out->sections.push_back(it->first);
                out->cells.push_back(coopkitcell::KitCell((unsigned int)si[k].x, (unsigned int)si[k].y));   /* kit2: its cell */
                out->baseSids.push_back(gd->stringID);
                out->companySids.push_back(std::string());
                out->materialSids.push_back(std::string());
                out->levels.push_back(0);
                out->details.push_back(CaptureDetail(item, std::string()));
                CaptureBag(item, out);   /* bag23 part 1 */
                continue;
            }

            out->sections.push_back(it->first);
            out->cells.push_back(coopkitcell::KitCell((unsigned int)si[k].x, (unsigned int)si[k].y));   /* kit2 (owner 102): the owner's cell */
            out->baseSids.push_back(SData(st, kBaseSidKey));
            out->companySids.push_back(SData(st, kCompanySidKey));
            out->materialSids.push_back(SData(st, kMaterialSidKey));
            out->levels.push_back(IData(st, kLevelKey));
            out->details.push_back(CaptureDetail(item, SData(st, kColorSidKey)));
            CaptureBag(item, out);   /* bag23 part 1 */
        }
    }
    if (g_captureForDigest == 0)
    {
        ++g_c.captured;
        g_c.itemsCaptured += (int)out->Count();
    }
    return true;
}

bool CaptureGarmentsForDigest(::Character* c, GarmentSet* out)
{
    g_captureForDigest = 1;
    const bool ok = CaptureGarments(c, out);
    g_captureForDigest = 0;
    return ok;
}

// deadlook1 fold (manager decision 2026-09-25): the WORN sections a dead copy's apply replaces. KEPT: shirt, legs, armour,
// head, boots (the section names MSG_CLOTHING carries - the owner's own inventory section names, seen in the P021/P022 lines).
// SKIPPED, left exactly as they are: every other section - backpack_attach, the weapon sections, main, belt, hip, flat,
// and any name not in this list. The engine drops a corpse's backpack and equipped weapons after death (F530(d));
// re-creating them would duplicate them. Compared without case.
static bool IsWornSection(const std::string& name)
{
    static const char* const kWorn[] = { "shirt", "legs", "armour", "head", "boots" };
    for (size_t k = 0; k < sizeof(kWorn) / sizeof(kWorn[0]); ++k)
        if (_stricmp(name.c_str(), kWorn[k]) == 0) return true;
    return false;
}

// deadlook1 fold 3: the same list, for appearance.cpp's looted mark (only a move in a worn section counts).
bool ClothingIsWornSection(const std::string& name) { return IsWornSection(name); }

// copy1 (COPY2): the section of `inv` with exactly this name, or 0. Walked the way ReadCopyItems walks the map; the
// names are the ones the owner's CaptureGarments read from the same map on its side.
static InventorySection* SectionNamed(Inventory* inv, const std::string& name)
{
    const SecMap& secs = *(const SecMap*)((char*)inv + kSectionsOff);
    if (secs.size() > 64) return 0;
    for (SecMap::const_iterator it = secs.begin(); it != secs.end(); ++it)
        if (it->first == name) return Ptr(it->second) ? it->second : 0;
    return 0;
}

// copy2: InventorySection +0xD0 `enabled` - the byte InventorySection::addItem 0x74BD70 refuses on at its first line and
// InventorySection::setEnabled 0x745360 writes (animal-copy-items.md A2; Inventory.h `bool enabled; // 0xD0`).
static const int kSectionEnabledOff = 0xD0;


// copy1 (COPY2) + copy2: that section's own add. `sec->addItem` is the virtual call (vtable +0x10), which lands at
// InventorySection::addItem 0x74BD70 (Steam_1.0.65.br slot 4218) - the call items.cpp
// ItPlace makes to put an item anywhere in one named section. It may merge a stackable item into a stack there and
// destroy the incoming object, so the item is never touched after a yes. 0x74BD70 refuses a section whose `enabled`
// byte is 0, and a living animal's `main` is off, so the section is switched ON for this one add with the engine's own
// InventorySection::setEnabled 0x745360 (Steam_1.0.65.br slot 4251; the engine fills `main` first and sets the flag after,
// CharacterAnimal::setupInventorySections 0x6296A0) and the value READ is put back afterwards - never forced off.
// 1 placed, 0 refused, -1 faulted (the add is not atomic: the caller never destroys a faulted item). *switchedOn = 1
// when the flag was switched for the add; the restore runs after a fault too, in its own guard (*restoreFault = 1 when
// it faulted). No C++ object with a destructor in this frame (C2712).
static int SectionAddEnabledPod(InventorySection* sec, Item* item, int* switchedOn, int* restoreFault)
{
    int was = 1, rc = -1;
    *switchedOn = 0;
    *restoreFault = 0;
    __try
    {
        was = *((const unsigned char*)sec + kSectionEnabledOff) != 0 ? 1 : 0;
        if (coopkeep::KitSwitchOnForAdd(was) != 0) { *switchedOn = 1; sec->setEnabled(true); }
        rc = sec->addItem(item, 1) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { rc = -1; }
    if (*switchedOn != 0)
    {
        __try { sec->setEnabled(coopkeep::KitFlagToRestore(was) != 0); }
        __except (EXCEPTION_EXECUTE_HANDLER) { *restoreFault = 1; }
    }
    return rc;
}

// copy2 (review copy1 MINOR): the destroy of a created item both adds refused, guarded the way items.cpp ItDestroyPod
// guards it (that one has internal linkage in items.cpp) and with the engine's answer read: GameWorld::destroy returns
// false and frees nothing while the item is still marked in an inventory (F536(b)). 1 destroyed, 0 the engine refused
// (or no GameWorld), -1 the call faulted. No C++ object with a destructor in this frame (C2712).
// copy3 (H-copy2; copykeep.h KitSectionRoute): an ANIMAL copy's kit item goes into the owner's section the way the engine
// filled that section before its slot filter existed (CharacterAnimal::setupInventorySections 0x6296A0 adds the filter
// only after the fill, decomp_6296a0.txt:216). The section is switched ON as copy2 does (the engine's fill ran with `main`
// ON; the value read is put back), the first free cell is found with the engine's own
// InventorySection::itemInArea 0x745BB0 (Steam_1.0.65.br slot 4237) in 0x74BD70's order (coopkeep::KitFirstFreeCell),
// and the item is placed with `sec->_addItem(item, x, y)` - the virtual call (vtable +0x18; Steam_1.0.65.br slot 4219 =
// 0x748BE0) that 0x74BD70:146 and Inventory::loadFrom's 0x74B5A0 make. Nothing is written by hand. 1 placed, 0 no free
// cell (*noCell = 1; the add was not called), -1 faulted or unknown (never destroyed). No C++ object with a destructor
// in these frames (C2712).
struct KitCellCtx { InventorySection* sec; Item* item; };

static int KitCellTakenEngine(void* ctx, int x, int y)
{
    const KitCellCtx* k = (const KitCellCtx*)ctx;
    return k->sec->itemInArea(k->item, x, y) ? 1 : 0;
}

// The section's item rows: begin +0x40, end +0x48, 16 bytes a row (decomp_745bb0.txt:19-21). A read only.
static long long KitSectionRowCount(const InventorySection* sec)
{
    const char* b = (const char*)sec;
    return (long long)(*(const char* const*)(b + 0x48) - *(const char* const*)(b + 0x40)) >> 4;
}

// kit2 (owner 102): the owner's cell (px,py) is tried first (coopkitcell::KitPlaceCell; -1,-1 = no cell known: the first free
// cell, as before). Placed = coopkitcell::kKitCellExact (1) or kKitCellRelocated (2).
static int SectionAddAnimalEnginePod(InventorySection* sec, Item* item, int px, int py, int* switchedOn, int* restoreFault, int* noCell)
{
    int was = 1, rc = -1;
    *switchedOn = 0;
    *restoreFault = 0;
    *noCell = 0;
    __try
    {
        was = *((const unsigned char*)sec + kSectionEnabledOff) != 0 ? 1 : 0;
        if (coopkeep::KitSwitchOnForAdd(was) != 0) { *switchedOn = 1; sec->setEnabled(true); }
        const char* sb = (const char*)sec;
        const char* ib = (const char*)item;
        KitCellCtx ctx;
        ctx.sec = sec;
        ctx.item = item;
        int x = -1, y = -1;
        // section grid +0x30 w / +0x34 h, item footprint +0x130 w / +0x134 h (0x74BD70 lines 104-105, 0x745BB0 lines 14-17)
        const int kind = coopkitcell::KitPlaceCell(*(const int*)(sb + 0x30), *(const int*)(sb + 0x34), *(const int*)(ib + 0x130),
                                                   *(const int*)(ib + 0x134), px, py, &KitCellTakenEngine, &ctx, &x, &y);   /* kit2 */
        if (kind == coopkitcell::kKitCellNone)
        {
            *noCell = 1;
            rc = 0;
        }
        else
        {
            const long long before = KitSectionRowCount(sec);
            sec->_addItem(item, x, y);
            rc = (coopkeep::KitEngineRouteResult(before, KitSectionRowCount(sec)) == 1) ? kind : -1;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { rc = -1; }
    if (*switchedOn != 0)
    {
        __try { sec->setEnabled(coopkeep::KitFlagToRestore(was) != 0); }
        __except (EXCEPTION_EXECUTE_HANDLER) { *restoreFault = 1; }
    }
    return rc;
}

/* kit2 (owner 102): a kit item at the owner's cell in the owner's section - items.cpp's placement (ItPlace: cell1's one cell test,
   ItCellAccepts, then that same section's first free cell, never a merge: the object passed is the object placed). The section is
   switched ON for the add as copy2 does and the value read is put back. coopkitcell::kKitCellExact 1, kKitCellRelocated 2, 0 no
   room in the section, -1 faulted (never destroyed). No C++ object with a destructor in this frame (C2712). */
static int SectionPlaceExactPod(InventorySection* sec, Item* item, int x, int y, int* switchedOn, int* restoreFault)
{
    int was = 1, rc = -1;
    *switchedOn = 0;
    *restoreFault = 0;
    __try
    {
        was = *((const unsigned char*)sec + kSectionEnabledOff) != 0 ? 1 : 0;
        if (coopkeep::KitSwitchOnForAdd(was) != 0) { *switchedOn = 1; sec->setEnabled(true); }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { rc = -2; }
    if (rc != -2)
    {
        const int r = coop::ItemPlaceInSection((void*)sec, (void*)item, x, y);   /* 1 exact, 2 same section elsewhere, 0 none, -1 fault */
        rc = (r == 1) ? coopkitcell::kKitCellExact : (r == 2 ? coopkitcell::kKitCellRelocated : (r == 0 ? coopkitcell::kKitCellNone : -1));
    }
    else rc = -1;
    if (*switchedOn != 0)
    {
        __try { sec->setEnabled(coopkeep::KitFlagToRestore(was) != 0); }
        __except (EXCEPTION_EXECUTE_HANDLER) { *restoreFault = 1; }
    }
    return rc;
}

static int KitDestroyPod(Item* item, const char* why)
{
    __try { return (coop::GameWorldPtr() != 0 && coop::GameWorldPtr()->destroy(item, false, why)) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* bag23 part 1 (inv3 phase 2): the kit's rows for kit item i, or 0 when it is not a pack holding anything. */
static const coopbag::KitBag* KitBagFor(const GarmentSet& set, size_t i)
{
    for (size_t k = 0; k < set.bags.size(); ++k) if ((size_t)set.bags[k].kitIndex == i) return &set.bags[k];
    return 0;
}

/* bag23 part 1: kit item i could not be made here - a pack's rows go with it, counted and said. */
static int KitBagLostWith(const GarmentSet& set, size_t i)
{
    const coopbag::KitBag* kb = KitBagFor(set, i);
    if (kb == 0) return 0;
    ErrorLog("[DEADLOOK] kit pack " + set.baseSids[i] + " could not be created here - its " + S((long long)kb->rows.size())
             + " row(s) are LOST on this copy (bagRows lost)");
    return (int)kb->rows.size();
}

/* bag23 part 1 (inv3 phase 2, D3(b)): FILL BEFORE PLACE - the fresh pack is in no inventory yet (items.cpp ItemBagFillCopy). */
static void FillKitBag(Item* item, const GarmentSet& set, size_t i, ::Character* c, int* applied, int* relocated, int* lost)
{
    *applied = 0; *relocated = 0; *lost = 0;
    const coopbag::KitBag* kb = KitBagFor(set, i);
    if (kb == 0) return;
    coop::ItemBagFillCopy((void*)item, kb->rows, (void*)c, applied, relocated, lost, "kit");
}

/* T-1449 fix (design (a), F1799): the guarded take-out of one item (items.cpp's ITEM_MOVE remove on a ghost: takeItemOut(item, -1,
   true)); the item taken out, 0 when the call faulted or took nothing. No C++ object with a destructor in this frame (C2712). */
static Item* KitTakeOutPod(Inventory* inv, Item* item)
{
    __try { return inv->takeItemOut(item, -1, true); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* T-1449 fix: one of the copy's current items in the apply's scope, read as CaptureGarments reads the owner's - its identity from the
   engine's own item-state record, its details, stolen mark, uniform and crafter. The pointer is used only inside this one apply. */
struct KitCurItem { Item* item; coopkitdelta::KitKey key; coopgarment::GarmentDetail detail; };

static void ReadCopyItems(Inventory* inv, GameDataContainer* container, bool wornOnly, std::vector<KitCurItem>* out)
{
    const SecMap& secs = *(const SecMap*)((char*)inv + kSectionsOff);
    if (secs.size() > 64) return;
    for (SecMap::const_iterator it = secs.begin(); it != secs.end(); ++it)
    {
        if (wornOnly && !IsWornSection(it->first)) continue;
        InventorySection* sec = it->second;
        if (!Ptr(sec)) continue;
        const Ogre::vector<InventorySection::SectionItem>::type& si = sec->items;
        if (si.size() > 256) continue;
        for (size_t k = 0; k < si.size(); ++k)
        {
            Item* item = si[k].item;
            if (!Obj(item)) continue;
            bool seen = false;
            for (size_t j = 0; j < out->size(); ++j) if ((*out)[j].item == item) { seen = true; break; }
            if (seen) continue;
            KitCurItem ci;
            ci.item = item;
            ci.key.section = it->first;
            ci.key.x = (unsigned int)si[k].x;
            ci.key.y = (unsigned int)si[k].y;
            ::GameData* st = item->saveIntoInventoryRecord(container, 0);
            if (Obj(st))
            {
                ci.key.base = SData(st, kBaseSidKey);
                ci.key.maker = SData(st, kCompanySidKey);
                ci.key.material = SData(st, kMaterialSidKey);
                ci.key.level = IData(st, kLevelKey);
                ci.key.colour = SData(st, kColorSidKey);
            }
            else ci.key.usable = 0;   /* identity unreadable: never kept - rebuilt from the kit as before */
            float q = 0.0f, ch = 0.0f; int n = 1, fn = 0; unsigned char un = 0;
            if (ReadItemDetailPod(item, &q, &ch, &n, &fn, &un))
            {
                ci.detail.quality = q; ci.detail.charges = ch; ci.detail.quantity = (n >= 1) ? (unsigned int)n : 1u;
                ci.detail.functionKind = fn; ci.detail.unique = un ? 1 : 0;
            }
            else ci.key.usable = 0;
            coop::ItemOwnerOf((void*)item, &ci.detail.owner);
            coop::ItemGearPeek((void*)item, &ci.detail.gear);
            ci.key.ownerMark = (unsigned char)(ci.detail.owner.kind != coopmark::kOwnNone ? 1 : 0);
            ci.key.gearMark = (unsigned char)(gearwire::GearEmpty(ci.detail.gear) ? 0 : 1);
            out->push_back(ci);
        }
    }
}

/* T-1449 fix: kit row i as the compare sees it (its colour and marks only when the kit carried details) */
static coopkitdelta::KitKey KitRowKey(const GarmentSet& set, size_t i, bool haveDetail)
{
    coopkitdelta::KitKey r;
    r.section = i < set.sections.size() ? set.sections[i] : std::string();
    r.base = set.baseSids[i];
    r.maker = i < set.companySids.size() ? set.companySids[i] : std::string();
    r.material = i < set.materialSids.size() ? set.materialSids[i] : std::string();
    r.level = i < set.levels.size() ? set.levels[i] : 0;
    if (i < set.cells.size()) { r.x = set.cells[i].x; r.y = set.cells[i].y; }
    if (haveDetail)
    {
        r.colour = set.details[i].colorSid;
        r.ownerMark = (unsigned char)(set.details[i].owner.kind != coopmark::kOwnNone ? 1 : 0);
        r.gearMark = (unsigned char)(gearwire::GearEmpty(set.details[i].gear) ? 0 : 1);
    }
    return r;
}

/* T-1449 fix: a KEPT pack's old contents - every item in the pack's own inventory taken out and destroyed (the REMOVE calls); the
   kit's rows then go in through FillKitBag as into a new pack. false = the item is not a pack (nothing done). */
static bool EmptyKeptPack(Item* item, int* emptied)
{
    *emptied = 0;
    Inventory* pinv = (Inventory*)coop::ItemBagInventoryOf((void*)item);
    if (pinv == 0 || !Ptr(pinv)) return false;
    std::vector<Item*> doomed;
    const SecMap& secs = *(const SecMap*)((char*)pinv + kSectionsOff);
    if (secs.size() > 64) return true;
    for (SecMap::const_iterator it = secs.begin(); it != secs.end(); ++it)
    {
        InventorySection* sec = it->second;
        if (!Ptr(sec)) continue;
        const Ogre::vector<InventorySection::SectionItem>::type& si = sec->items;
        if (si.size() > 256) continue;
        for (size_t k = 0; k < si.size(); ++k)
        {
            Item* in = si[k].item;
            if (!Obj(in)) continue;
            bool seen = false;
            for (size_t j = 0; j < doomed.size(); ++j) if (doomed[j] == in) { seen = true; break; }
            if (!seen) doomed.push_back(in);
        }
    }
    for (size_t k = 0; k < doomed.size(); ++k)
    {
        Item* gone = KitTakeOutPod(pinv, doomed[k]);
        if (Obj(gone) && KitDestroyPod(gone, "coop copy kit: a kept pack's old contents") == 1) ++*emptied;
    }
    return true;
}

/* T-1449 fix: the placement counters of one apply (the added and the moved items) */
struct KitPlaceTally
{
    int addFailed, placedBySection, destroyed, sectionFault, enabledForAdd, destroyRefused, destroyFault, restoreFault;
    int placedEngineRoute, engineRouteNoCell, kitExact, kitRelocated, kitLost;
    KitPlaceTally() : addFailed(0), placedBySection(0), destroyed(0), sectionFault(0), enabledForAdd(0), destroyRefused(0), destroyFault(0),
                      restoreFault(0), placedEngineRoute(0), engineRouteNoCell(0), kitExact(0), kitRelocated(0), kitLost(0) {}
};
static void PlaceKitItem(Inventory* inv, const GarmentSet& set, size_t i, Item* item, bool haveCells, bool isAnimal, KitPlaceTally* t,
                         int* packA, int* packR, int* packL);   /* defined after ApplyGarmentsBody */

static __declspec(noinline) bool ApplyGarmentsBody(::Character* c, const GarmentSet& set, bool wornOnly)
{
    Inventory* inv = GetInventory(c);
    if (inv == 0) return false;

    GameDataContainer* container = GetScratchContainer(c);
    if (container == 0)
    {
        ++g_c.noContainer;
        ErrorLog("[DEADLOOK] apply refused: no data container reachable for this character");
        return false;
    }
    // RootObjectFactory is NON-polymorphic (F073), so the vtable guard must not be used
    // on it - that exact mistake made T018 stage 1 refuse a valid factory.
    if (coop::GameWorldPtr() == 0 || !Ptr(coop::GameWorldPtr()->objectFactory)) return false;
    RootObjectFactory* factory = coop::GameWorldPtr()->objectFactory;

    /* T-1449 fix (design (a), F1799): RE-DRESS BY CHANGES ONLY. The apply no longer empties the copy (clearAll) and builds every
       item new: an item destroyed while its look still waited for its colour texture left that look on the engine's black stand-in,
       handed to every later item of that look name (F1782 / F1784; T2741 F1798). The copy's own items are read as CaptureGarments
       reads the owner's and matched one to one against the kit (src/common/kitdelta.h PlanKit): a match is KEPT - its details
       written in place, a pack's contents replaced in place, moved when only the cell differs; an item no row keeps is REMOVED; a
       row no item matches is ADDED, built new exactly as before. A dead copy (deadlook1 fold) works the same inside its WORN
       sections only - shirt, legs, armour, head, boots; every other item and row is left as it is (skippedNotWorn).
       Every item pointer below is read in this call and used only in it (MAIN THREAD, one frame). */
    /* kit2 (owner 102): THE KIT APPLY IS THE MOD'S OWN WRITE. The removals and moves (takeItemOut -> InventorySection::removeItem,
       hooked) and the adds (_addItem, hooked) run with items.cpp's applying-thread marker up, so none is booked as an unpaired
       request nor published. The marker READ is put back at the end (a caller may already hold it); it is raised again after every
       call into items.cpp that may lower it. */
    const long kitPrevApplying = coop::ItemApplyingEnter();
    const bool haveCells = set.cells.size() == set.Count() && set.sections.size() == set.Count();   /* kit2: the owner's cells rode the kit */
    const bool haveDetail = set.details.size() == set.Count();
    float animalAge = 0.0f;
    const bool isAnimal = ReadAnimalAge01(c, &animalAge);   /* copy3: CharacterAnimal (getter offset +0x708), read-only */
    std::vector<KitCurItem> cur;
    ReadCopyItems(inv, container, wornOnly, &cur);
    std::vector<coopkitdelta::KitKey> curKeys, rowKeys;
    std::vector<unsigned char> inScope;
    for (size_t k = 0; k < cur.size(); ++k) curKeys.push_back(cur[k].key);
    for (size_t i = 0; i < set.Count(); ++i)
    {
        rowKeys.push_back(KitRowKey(set, i, haveDetail));
        inScope.push_back((unsigned char)((!wornOnly || (i < set.sections.size() && IsWornSection(set.sections[i]))) ? 1 : 0));
    }
    const coopkitdelta::KitPlan plan = coopkitdelta::PlanKit(curKeys, rowKeys, inScope, haveCells);
    coop::ItemApplyingEnter();   /* the reads above called into items.cpp (the owner and gear readers) */
    /* review fold 1: a removed item and an added row of the SAME section and base is a real change of that slot - say which part of
       the identity differed (a joining game that rolled its own variant of the NPC's item, or a failure of the compare); 40 lines a
       life, every one counted (kitSameSlot on the REPORT) */
    {
        const std::vector<std::pair<int, int> > same = coopkitdelta::SameSlotPairs(curKeys, rowKeys, plan);
        for (size_t q = 0; q < same.size(); ++q)
        {
            ++g_kdSameSlot;
            if (g_kdSameSlotLines >= coopkitdelta::kSameSlotLineCap) continue;
            ++g_kdSameSlotLines;
            const coopkitdelta::KitKey& h = curKeys[(size_t)same[q].first];
            const coopkitdelta::KitKey& w = rowKeys[(size_t)same[q].second];
            char qb[64];
            std::sprintf(qb, " quality have=%.3f kit=%.3f", cur[(size_t)same[q].first].detail.quality,
                         haveDetail ? set.details[(size_t)same[q].second].quality : -1.0f);
            DebugLog("[DEADLOOK] kit slot changed uid=" + S((long long)FindSpawnedUid((const void*)c)) + " section=" + w.section + " base=" + w.base
                     + " differs=" + coopkitdelta::DiffWords(h, w)
                     + " have[maker=" + h.maker + ",material=" + h.material + ",level=" + S((long long)h.level) + ",colour=" + h.colour + "]"
                     + " kit[maker=" + w.maker + ",material=" + w.material + ",level=" + S((long long)w.level) + ",colour=" + w.colour + "]" + qb
                     + " (line " + S(g_kdSameSlotLines) + " of " + S((long long)coopkitdelta::kSameSlotLineCap) + " a life, every one counted in kitSameSlot)");
        }
    }

    /* 1. REMOVE - every current item no row keeps: taken out and destroyed (takeItemOut(item, -1, true), then the engine's destroy - the
       two calls items.cpp's ITEM_MOVE remove makes on a ghost and the dead copy's worn-slot clear always made) */
    int removed = 0, removeFault = 0, removeRefused = 0;
    for (size_t k = 0; k < cur.size(); ++k)
    {
        if (plan.itemRow[k] != coopkitdelta::kRemove) continue;
        Item* gone = KitTakeOutPod(inv, cur[k].item);
        if (!Obj(gone)) { ++removeFault; continue; }
        const int d = KitDestroyPod(gone, wornOnly ? "coop dead-copy clothing (worn slot)" : "coop copy kit: an item not in the owner's kit");
        if (d == 1) ++removed;
        else if (d < 0) ++removeFault;
        else ++removeRefused;
    }
    coop::ItemApplyingEnter();
    const int wornCleared = wornOnly ? removed : 0;
    const int skippedNotWorn = plan.skipped;

    /* 2. KEEP - the owner's details written onto the kept item in place (only what differs); a kept pack's old contents are destroyed
       FIRST (so a stolen mark written below cannot spread to them) and the kit's rows filled in, as a new pack is filled */
    int kept = 0, changedInPlace = 0, packsRefilled = 0;
    int bagApplied = 0, bagRelocated = 0, bagLost = 0;   /* bag23 part 1 */
    std::vector<int> keptPackA(set.Count(), 0), keptPackR(set.Count(), 0), keptPackL(set.Count(), 0);
    for (size_t i = 0; i < set.Count(); ++i)
    {
        const int k = plan.rowItem[i];
        if (k < 0) continue;
        ++kept;
        Item* item = cur[(size_t)k].item;
        const int writes = haveDetail ? coopkitdelta::InPlaceWrites(cur[(size_t)k].detail, set.details[i]) : 0;
        int emptied = 0;
        /* review fold 3: a kept pack whose contents are already the kit's rows is left alone (not emptied, not refilled, not counted) */
        bool pack = false;
        if (!wornOnly && coop::ItemBagInventoryOf((void*)item) != 0)
        {
            std::vector<coopbag::BagRow> have;
            int why = 0, overLong = 0;   /* T-1579 T3636 fold: read as the kit was captured (kBagReadKit), so the same rows compare same */
            const coopbag::KitBag* kb = KitBagFor(set, i);
            const std::vector<coopbag::BagRow> none;
            const bool same = coop::ItemBagRowsOf((void*)item, &have, &why, coopbag::kBagReadKit, &overLong) == 1 && coopkitdelta::BagRowsSame(have, kb != 0 ? kb->rows : none);
            if (!same) pack = EmptyKeptPack(item, &emptied);
        }
        coop::ItemApplyingEnter();
        if ((writes & coopkitdelta::kWriteFields) != 0)
        {
            float back = 0.0f;
            const coopgarment::GarmentDetail& d = set.details[i];
            if (WriteItemDetailPod(item, d.quality, d.charges, (int)d.quantity, d.functionKind, d.unique, &back) && back == d.quality) ++g_c.detailsWritten;
            else ++g_c.detailsWriteFault;
        }
        if ((writes & coopkitdelta::kWriteOwner) != 0) coop::ItemOwnerApplyTo((void*)item, set.details[i].owner, set.baseSids[i]);
        if ((writes & coopkitdelta::kWriteGear) != 0) coop::ItemGearApplyTo((void*)item, set.details[i].gear, set.baseSids[i]);
        if (pack)
        {
            FillKitBag(item, set, i, c, &keptPackA[i], &keptPackR[i], &keptPackL[i]);
            ++packsRefilled;
        }
        coop::ItemApplyingEnter();
        if (writes != 0 || emptied != 0 || keptPackA[i] != 0 || keptPackL[i] != 0) ++changedInPlace;
    }

    /* 3. MOVE - a kept item whose cell alone differs: every mover taken out first (two kept items may swap cells), then each placed at
       its row's cell exactly as an added item is (that cell refused = the section's first free cell; no room = lost, destroyed) */
    KitPlaceTally t;
    int moved = 0, moveFault = 0;
    std::vector<Item*> movers(set.Count(), (Item*)0);
    for (size_t i = 0; i < set.Count(); ++i)
    {
        if (plan.rowItem[i] < 0 || plan.rowMove[i] == 0) continue;
        Item* out = KitTakeOutPod(inv, cur[(size_t)plan.rowItem[i]].item);
        if (Obj(out)) movers[i] = out;
        else ++moveFault;
    }
    coop::ItemApplyingEnter();
    for (size_t i = 0; i < set.Count(); ++i)
    {
        if (movers[i] == 0) continue;
        PlaceKitItem(inv, set, i, movers[i], haveCells, isAnimal, &t, &keptPackA[i], &keptPackR[i], &keptPackL[i]);
        coop::ItemApplyingEnter();
        ++moved;
    }
    for (size_t i = 0; i < set.Count(); ++i) { bagApplied += keptPackA[i]; bagRelocated += keptPackR[i]; bagLost += keptPackL[i]; }

    /* 4. ADD - every row no current item matched, built new and placed as every row was before T-1449 */
    int created = 0, unresolved = 0;
    for (size_t i = 0; i < set.Count(); ++i)
    {
        if (plan.rowItem[i] != coopkitdelta::kAdd) continue;
        // F183: the state record needs one key. Everything else createItem reads is
        // null-checked downstream with a default substituted.
        ::GameData* state = container->newRecord((itemType)kItemStateType, "", "coopitem");
        if (!Obj(state)) { ++unresolved; bagLost += KitBagLostWith(set, i); continue; }
        // All four keys the engine reads. A weapon (itemType 2) is refused outright unless
        // `company sid` resolves - that is F185, and it cost exactly one Staff to find.
        state->stringFields[kBaseSidKey] = set.baseSids[i];
        if (i < set.companySids.size() && !set.companySids[i].empty())
            state->stringFields[kCompanySidKey] = set.companySids[i];
        if (i < set.materialSids.size() && !set.materialSids[i].empty())
            state->stringFields[kMaterialSidKey] = set.materialSids[i];
        if (i < set.levels.size())
            state->intFields[kLevelKey] = set.levels[i];
        if (haveDetail && !set.details[i].colorSid.empty())
            state->stringFields[kColorSidKey] = set.details[i].colorSid;

        Item* item = factory->createItem(state);
        if (!Obj(item))
        {
            // createItem returns 0 when the base sid does not resolve on this instance -
            // which is a real possibility worth counting rather than assuming away, since it
            // would mean the two installs do not carry identical static data.
            ++unresolved;
            bagLost += KitBagLostWith(set, i);   /* bag23 part 1 */
            continue;
        }
        ++created;
        /* T-1119 (F-T2356-COLOURDROP): the maker ignores the record's "color sid" - the holder's colour goes on as the engine's loader puts it */
        if (haveDetail) coop::ItemColourApplyTo((void*)item, set.details[i].colorSid, (void*)c);
        if (i >= set.sections.size() || IsWornSection(set.sections[i]))   /* T-1413: a garment's [COLOUR] line - log only */
            coop::ItemColourKitSay((void*)item, haveDetail ? &set.details[i].colorSid : 0, (void*)c);

        /* quality1: the owner's quality, charges, stack size, item function and unique flag, written onto the fresh item
           before it enters the inventory (the fields ItCreateItem writes for a live move with setFields=1). The add below is
           the whole-inventory addItem(item, 1, ...) this path always used - NOT the live path's exact-slot _addItem - so
           whether the engine keeps a written stack size through that add, or merges two stacks correctly, is not measured
           yet (review-quality1 1/2). */
        if (haveDetail)
        {
            float back = 0.0f;
            const coopgarment::GarmentDetail& d = set.details[i];
            if (WriteItemDetailPod(item, d.quality, d.charges, (int)d.quantity, d.functionKind, d.unique, &back) && back == d.quality) ++g_c.detailsWritten;
            else ++g_c.detailsWriteFault;
        }
        /* inv6 phase 2 (R6): the owner's stolen mark on the copy's item, before it enters the inventory (ItOwnerApply's rule). */
        if (haveDetail && set.details[i].owner.kind != coopmark::kOwnNone) coop::ItemOwnerApplyTo((void*)item, set.details[i].owner, set.baseSids[i]);
        /* the owner's uniform and crafter on the copy's gear item, before it enters the inventory (ItCreateItem's rule) */
        if (haveDetail && !gearwire::GearEmpty(set.details[i].gear)) coop::ItemGearApplyTo((void*)item, set.details[i].gear, set.baseSids[i]);
        /* bag23 part 1 (inv3 phase 2, D3(b)): a pack is FILLED BEFORE IT IS PLACED, from the kit's rows for this index - after its
           own mark above, so rows that arrived clean or with their own exact marks keep them (review-inv6p2 MEDIUM's rule). A dead
           copy (wornOnly) skips pack rows: its pack is left where it is (the backpack section is skipped above anyway). */
        int packA = 0, packR = 0, packL = 0;
        if (!wornOnly) FillKitBag(item, set, i, c, &packA, &packR, &packL);
        coop::ItemApplyingEnter();   /* kit2: the pack fill called into items.cpp - the marker is up again for the placement */
        PlaceKitItem(inv, set, i, item, haveCells, isAnimal, &t, &packA, &packR, &packL);
        coop::ItemApplyingEnter();   /* the placement called into items.cpp */
        bagApplied += packA; bagRelocated += packR; bagLost += packL;   /* bag23 part 1 */
    }

    g_c.itemsCreated    += created;
    g_bagRowsApplied += bagApplied; g_bagRowsRelocated += bagRelocated; g_bagRowsLost += bagLost;   /* bag23 part 1 */
    g_c.itemsUnresolved += unresolved;
    g_c.itemsAddFailed  += t.addFailed;
    g_c.addPlacedBySection += t.placedBySection;   /* copy1 */
    g_c.addFailedDestroyed += t.destroyed;
    g_c.addSectionFault    += t.sectionFault;
    g_c.addEnabledForAdd   += t.enabledForAdd;    /* copy2 */
    g_c.addDestroyRefused  += t.destroyRefused;
    g_c.addDestroyFault    += t.destroyFault;
    g_c.addEnabledRestoreFault += t.restoreFault;
    g_c.addPlacedEngineRoute += t.placedEngineRoute;   /* copy3 */
    g_c.addEngineRouteNoCell += t.engineRouteNoCell;
    g_c.kitPlacedExact += t.kitExact; g_c.kitRelocated += t.kitRelocated; g_c.kitLost += t.kitLost;   /* kit2 */
    ++g_c.applied;
    g_kdKept += kept; g_kdChangedInPlace += changedInPlace; g_kdMoved += moved; g_kdRemoved += removed; g_kdAdded += created;   /* T-1449 fix */
    g_kdNotKeptMark += plan.notKeptMark; g_kdPacksRefilled += packsRefilled; g_kdRemoveFault += removeFault + removeRefused + moveFault;
    coop::ItemApplyingLeave(kitPrevApplying);   /* kit2: the marker as it was before this apply */

    SW_DEVLOG("[DEADLOOK] applied garments: wanted=" + S((long long)set.Count())
             + " created=" + S(created)
             + " unresolved=" + S(unresolved)
             + " addFailed=" + S(t.addFailed)
             + " addPlacedBySection=" + S(t.placedBySection) + " addFailedDestroyed=" + S(t.destroyed)   /* copy1 */
             + (t.sectionFault != 0 ? " addSectionFault=" + S(t.sectionFault) : std::string())
             + " addEnabledForAdd=" + S(t.enabledForAdd)   /* copy2 */
             + (isAnimal ? " animal=1 addPlacedEngineRoute=" + S(t.placedEngineRoute) + " addEngineRouteNoCell=" + S(t.engineRouteNoCell)
                         : std::string())   /* copy3 */
             + (t.destroyRefused != 0 || t.destroyFault != 0 || t.restoreFault != 0
                    ? " addDestroyRefused=" + S(t.destroyRefused) + " addDestroyFault=" + S(t.destroyFault) + " addEnabledRestoreFault=" + S(t.restoreFault)
                    : std::string())
             + (bagApplied != 0 || bagLost != 0 ? " bagRows[applied,relocated,lost]=" + S(bagApplied) + "," + S(bagRelocated) + "," + S(bagLost)
                                                : std::string())   /* bag23 part 1 */
             + (haveCells ? " kit[exact,relocated,lost]=" + S(t.kitExact) + "," + S(t.kitRelocated) + "," + S(t.kitLost)
                          : std::string(" kitCells=absent"))   /* kit2 */
             + (wornOnly ? " wornOnly=1 wornCleared=" + S(wornCleared) + " skippedNotWorn=" + S(skippedNotWorn)
                         : std::string())
             + coopkitdelta::DeltaToken(kept, changedInPlace, moved, removed, created)   /* T-1449 fix: what the re-dress changed */
             + (plan.notKeptMark != 0 ? " notKeptMark=" + S(plan.notKeptMark) : std::string())
             + (packsRefilled != 0 ? " packsRefilled=" + S(packsRefilled) : std::string())
             + (removeFault + removeRefused + moveFault != 0 ? " removeFault=" + S(removeFault) + " removeRefused=" + S(removeRefused)
                                                              + " moveFault=" + S(moveFault) : std::string()));
    coop::ItemLookNoteRedress((void*)c);   /* T-1449: this copy's items judged ~2 s on - the [ITEMLOOK] line (read only) */
    return true;
}

/* T-1449 fix: kit row i's item - a new one (ADD) or a kept one taken out to change its cell (MOVE) - placed in the copy's inventory.
   The placement every kit item always had (kit2 exact cell, copy1 / copy2 / copy3 fallbacks), moved here unchanged from the loop. */
static void PlaceKitItem(Inventory* inv, const GarmentSet& set, size_t i, Item* item, bool haveCells, bool isAnimal, KitPlaceTally* t,
                         int* packA, int* packR, int* packL)
{
    // Placement is left to the engine first: `addItem` finds the slot the garment belongs in.
    // copy1 (COPY2): when it refuses (an animal's only item section `main` is switched off, so "wherever it
    // fits" finds nowhere - T378 Skimmer/Garru addFailed), the item goes into the section the owner had it in,
    // through that section's own add (the kit carries no slot, so the section picks the cell). If that refuses
    // too, or the section does not exist here, the created item is in no inventory and is destroyed.
    /* kit2 (owner 102): EXACT PLACEMENT. When the kit carries the owner's cells, the item goes into the OWNER'S section at the
       OWNER'S cell - never the engine's whole-inventory addItem, which picks its own section and cell. That cell refused here
       (taken, off the grid, a slot the item does not fit) = that same section's first free cell, counted kitRelocated; no
       room in that section, or no such section on this copy = kitLost (the created item is destroyed, as copy1 does) - never
       another section, never a merge. Animals keep copy3's engine route (their `main` has a slot filter the fill predates). */
    int engineAdd = 0;
    if (haveCells)
    {
        engineAdd = 1;   /* the whole-inventory add is not asked: the rest of this iteration is the exact path */
        InventorySection* own = SectionNamed(inv, set.sections[i]);
        int switchedOn = 0, restoreFailed = 0, noCell = 0, got = coopkitcell::kKitCellNone;
        const int px = (int)set.cells[i].x, py = (int)set.cells[i].y;
        if (own != 0)
        {
            if (coopkeep::KitSectionRoute(isAnimal ? 1 : 0) == coopkeep::kKitRouteAnimalEngine)
                got = SectionAddAnimalEnginePod(own, item, px, py, &switchedOn, &restoreFailed, &noCell);
            else
                got = SectionPlaceExactPod(own, item, px, py, &switchedOn, &restoreFailed);
        }
        if (switchedOn != 0) ++t->enabledForAdd;
        if (restoreFailed != 0) ++t->restoreFault;
        if (got == coopkitcell::kKitCellExact) ++t->kitExact;
        else if (got == coopkitcell::kKitCellRelocated) ++t->kitRelocated;
        else if (got < 0) ++t->sectionFault;   /* the add faulted or its answer is unknown: the item is never destroyed */
        else
        {
            ++t->kitLost;
            ErrorLog("[DEADLOOK] kit item " + set.baseSids[i] + " has no room in '" + set.sections[i] + "'"
                     + (own == 0 ? std::string(" (no such section on this copy)") : std::string()) + " - LOST on this copy (kitLost)");
            const int gone = KitDestroyPod(item, "coop copy kit item: no room in the owner's section (kit2)");
            const int which = coopkeep::KitDestroyCounter(gone);
            if (*packA > 0)
            {
                ErrorLog("[DEADLOOK] kit pack " + set.baseSids[i] + " found no place on this copy - its " + S((long long)*packA)
                         + " row(s) are LOST with it (bagRows lost)");
                *packL += *packA; *packA = 0; *packR = 0;
            }
            if (which == coopkeep::kKitCountDestroyed) ++t->destroyed;
            else if (which == coopkeep::kKitCountDestroyFault) ++t->destroyFault;
            else ++t->destroyRefused;
        }
    }
    else engineAdd = inv->addItem(item, 1, false, false) ? 1 : 0;
    if (!haveCells && engineAdd == 0)
    {
        ++t->addFailed;
        InventorySection* own = i < set.sections.size() ? SectionNamed(inv, set.sections[i]) : 0;
        int switchedOn = 0, restoreFailed = 0;   /* copy2: the section switched ON for the add, flag restored */
        int secAdd = 0, noCell = 0;
        if (own != 0)
        {
            if (coopkeep::KitSectionRoute(isAnimal ? 1 : 0) == coopkeep::kKitRouteAnimalEngine)
            {
                secAdd = SectionAddAnimalEnginePod(own, item, -1, -1, &switchedOn, &restoreFailed, &noCell);   /* copy3; kit2: no cell known */
                if (secAdd > 1) secAdd = 1;   /* kit2: placed (the first free cell - no owner cell was known) */
                if (secAdd == 1) ++t->placedEngineRoute;
                if (noCell != 0) ++t->engineRouteNoCell;
            }
            else secAdd = SectionAddEnabledPod(own, item, &switchedOn, &restoreFailed);
        }
        if (switchedOn != 0) ++t->enabledForAdd;
        if (restoreFailed != 0) ++t->restoreFault;
        const int place = coopkeep::KitPlacement(engineAdd, secAdd);
        if (place == coopkeep::kKitPlacedBySection) ++t->placedBySection;
        else if (place == coopkeep::kKitLeaveFaulted) ++t->sectionFault;
        else if (place == coopkeep::kKitDestroy)
        {
            const int gone = KitDestroyPod(item, "coop copy kit item refused by the inventory and its own section (copy1)");
            const int which = coopkeep::KitDestroyCounter(gone);   /* copy2: a refused or faulted destroy is counted */
            if (*packA > 0)   /* bag23 part 1: the rows inside a pack that found no place went with it */
            {
                ErrorLog("[DEADLOOK] kit pack " + set.baseSids[i] + " found no place on this copy - its " + S((long long)*packA)
                         + " row(s) are LOST with it (bagRows lost)");
                *packL += *packA; *packA = 0; *packR = 0;
            }
            if (which == coopkeep::kKitCountDestroyed) ++t->destroyed;
            else if (which == coopkeep::kKitCountDestroyFault) ++t->destroyFault;
            else ++t->destroyRefused;
        }
    }
}

/* kit3 (kit2 review + T522, review D4): THE KIT APPLY ALWAYS PUTS THE APPLYING MARKER BACK. ApplyGarmentsBody raises items.cpp's
   applying marker around the clear and the refill and lowers it at its end; an engine call faulting in between and caught by a
   handler further out would leave it raised, and every later main-thread item change would be taken for the mod's own write and
   never published. The marker as it was on entry is put back on EVERY exit (__finally; no object with a destructor here, C2712). */
static bool ApplyGarmentsImpl(::Character* c, const GarmentSet& set, bool wornOnly)
{
    const long entryApplying = coop::ItemApplyingPeek();
    bool ok = false;
    __try { ok = ApplyGarmentsBody(c, set, wornOnly); }
    __finally { coop::ItemApplyingLeave(entryApplying); }
    return ok;
}

bool ApplyGarments(::Character* c, const GarmentSet& set) { return ApplyGarmentsImpl(c, set, false); }

bool ApplyWornGarments(::Character* c, const GarmentSet& set) { return ApplyGarmentsImpl(c, set, true); }

std::string GarmentSummary(const GarmentSet& set)
{
    std::string out = "garments=" + S((long long)set.Count()) + " [";
    for (size_t i = 0; i < set.Count(); ++i)
    {
        out += (i ? "|" : "") + set.sections[i] + ":" + set.baseSids[i];
        // The company sid is printed because it is the field a weapon fails without (F185).
        // A blank one on a weapon is the signature of that failure and must be readable.
        if (i < set.companySids.size() && !set.companySids[i].empty())
            out += "+co:" + set.companySids[i];
        if (set.details.size() == set.Count())   /* quality1 */
        {
            char b[64];
            std::sprintf(b, "+q:%.2f", set.details[i].quality);
            out += b;
            if (set.details[i].quantity > 1) out += "x" + S((long long)set.details[i].quantity);
        }
    }
    return out + "]";
}

long long g_garmentColourRefused = 0;   /* T-1579: kit colour ids over coopgarment::kGarmentMaxColor written empty */
void SerialiseGarments(const GarmentSet& set, std::vector<char>* b)
{
    PutU32(b, (unsigned int)set.Count());
    for (size_t i = 0; i < set.Count(); ++i)
    {
        PutStr(b, set.sections[i]);
        PutStr(b, set.baseSids[i]);
        PutStr(b, i < set.companySids.size()  ? set.companySids[i]  : std::string());
        PutStr(b, i < set.materialSids.size() ? set.materialSids[i] : std::string());
        PutU32(b, (unsigned int)(i < set.levels.size() ? set.levels[i] : 0));
    }
    if (set.details.size() == set.Count())   /* quality1: after the list */
    {
        unsigned int colourRefused = 0;
        coopgarment::EncodeGarmentDetails(b, set.details, &colourRefused);
        if (colourRefused != 0)   /* T-1579: a colour id over 255 characters goes empty, never cut - counted and named once per id */
        {
            g_garmentColourRefused += colourRefused;
            for (size_t i = 0; i < set.details.size(); ++i)
                if (set.details[i].colorSid.size() > coopgarment::kGarmentMaxColor)
                    ItemIdTooLongSay(set.details[i].colorSid, gameid::kPartColour, coopgarment::kGarmentMaxColor, "worn kit");
        }
    }
    /* bag23 part 1 (inv3 phase 2, protocol 81): the packs' contents, LAST - after the details and their OWNL tail. Nothing when no
       pack holds anything. The capture already refused any pack that cannot travel whole, so an encode that still refuses is a
       defect: said and counted, and the kit goes without it (its garments still dress the copy). */
    if (!set.bags.empty() && !coopbag::EncodeKitBags(b, set.bags, set.Count()))
    {
        ++g_bagKitEncodeRefused;
        ErrorLog("[DEADLOOK] the kit's packs block would not encode (" + S((long long)set.bags.size()) + " pack(s)) - the copy's packs"
                 " will be EMPTY (bagKitEncodeRefused, a defect)");
    }
    /* kit2 (owner 102, protocol 83): each item's cell, LAST - after the packs block. Only when every item's cell was read; an encode
       that refuses (a cell out of range) sends none: the copy then places as from an older sender (said and counted). */
    if (set.Count() != 0 && set.cells.size() == set.Count() && !coopkitcell::EncodeKitCells(b, set.cells, set.Count()))
    {
        ++g_kitCellsEncodeRefused;
        ErrorLog("[DEADLOOK] the kit's cells block would not encode (" + S((long long)set.Count()) + " item(s)) - the copy places them"
                 " where its engine picks (kitCellsEncodeRefused)");
    }
    /* review-inv6p2 LOW: the kit's marked rows are counted by SendClothing after a successful send - not while serialising */
}

bool DeserialiseGarments(const std::vector<char>& b, size_t at, GarmentSet* out)
{
    unsigned int n = 0;
    if (!GetU32(b, &at, &n) || n > kMaxItems) return false;
    for (unsigned int i = 0; i < n; ++i)
    {
        std::string sec, sid, co, mat;
        unsigned int lvl = 0;
        if (!GetStr(b, &at, &sec) || !GetStr(b, &at, &sid)
            || !GetStr(b, &at, &co) || !GetStr(b, &at, &mat)
            || !GetU32(b, &at, &lvl)) return false;
        out->sections.push_back(sec);
        out->baseSids.push_back(sid);
        out->companySids.push_back(co);
        out->materialSids.push_back(mat);
        out->levels.push_back((int)lvl);
    }
    /* quality1: the optional details block after the list. Absent = an older sender (the copy keeps factory values); a
       malformed block is dropped whole and counted - the list itself is still good. */
    size_t detailEnd = at;   /* bag23 part 1: where the packs block starts */
    const int dr = b.empty() ? coopgarment::kDetailAbsent
                             : coopgarment::DecodeGarmentDetailsEnd(&b[0], b.size(), at, (size_t)n, &out->details, &detailEnd);
    if (dr == coopgarment::kDetailAbsent) ++g_c.detailsAbsent;
    else if (dr == coopgarment::kDetailBad) { ++g_c.detailsBad; out->details.clear(); }
    else if (dr == coopgarment::kDetailBadOwner) coop::ItemOwnerNoteBadRecv();   /* inv6 phase 2: details kept, the marks dropped */
    else if (dr == coopgarment::kDetailBadGear) coop::ItemGearNoteBadRecv();   /* details and owners kept, the uniforms and crafters dropped; the packs and cells below are still read */
    /* bag23 part 1 (inv3 phase 2, protocol 81): the packs' contents after the details and their OWNL tail. Absent = an older
       sender, or no pack holding anything. Malformed: the garments above still apply and every pack stays EMPTY - dropped whole,
       counted (bagRows lost +1, the block's own row count cannot be trusted; bagKitBad) and logged, never a crash. When the
       details block itself could not be read its end is unknown, so a packs block after it cannot be found: said, not guessed. */
    if (dr == coopgarment::kDetailOk || dr == coopgarment::kDetailAbsent || dr == coopgarment::kDetailBadGear)
    {
        int rowWhy = coopbag::kBagOk;
        size_t kitEnd = 0;
        const bool cellsNext = coopkitcell::KitCellsAt(b.empty() ? 0 : &b[0], b.size(), detailEnd);   /* kit2: no packs block */
        const int kr = cellsNext ? coopbag::kKitBagAbsent
                                 : coopbag::DecodeKitBags(b.empty() ? 0 : &b[0], b.size(), detailEnd, (size_t)n, &out->bags, &kitEnd, &rowWhy);
        if (kr == coopbag::kKitBagBad)
        {
            out->bags.clear();
            ++g_bagKitBad; ++g_bagRowsLost;
            if (rowWhy == coopbag::kBagBadOwner) coop::ItemOwnerNoteBadRecv();
            else if (rowWhy == coopbag::kBagBadGear) coop::ItemGearNoteBadRecv();   /* a pack's rows with a bad gear tail */
            else if (rowWhy == coopbag::kBagBadNest) coop::ItemBagNestNoteBadRecv();   /* a pack's rows with a bad pack-inside-pack tail */
            ErrorLog("[DEADLOOK] CLOTHING packs block malformed (" + std::string(rowWhy == coopbag::kBagOk ? "its wrapper" : coopbag::BagDecodeWhy(rowWhy))
                     + ") - the garments apply, the copy's packs stay EMPTY (bagRows lost, bagKitBad)");
        }
        /* kit2 (owner 102, protocol 83): the cells block, LAST - right after the details when the kit has no packs, else after the
           packs block. Absent = an older sender; malformed = dropped whole (the garments place as from an older sender). When the
           packs block itself was malformed its end is unknown, so the cells are not looked for. */
        if (cellsNext || kr != coopbag::kKitBagBad)
        {
            const size_t cellAt = cellsNext ? detailEnd : (kr == coopbag::kKitBagOk ? kitEnd : b.size());
            const int cr = coopkitcell::DecodeKitCells(b.empty() ? 0 : &b[0], b.size(), cellAt, (size_t)n, &out->cells, 0);
            if (cr == coopkitcell::kKitCellAbsent) ++g_kitCellsAbsent;
            else if (cr == coopkitcell::kKitCellBad)
            {
                out->cells.clear();
                ++g_kitCellsBad;
                ErrorLog("[DEADLOOK] CLOTHING cells block malformed - the garments apply where this copy's engine places them (kitCellsBad)");
            }
        }
    }
    else ErrorLog("[DEADLOOK] CLOTHING details block unreadable - a packs block after it cannot be located; the copy's packs stay EMPTY");
    return true;
}

/* LIMBS (parity P38 / P39): A CHARACTER'S FOUR LIMBS - LOST, CRUSHED, OR A ROBOTIC LIMB FITTED - ARE ITS OWNER'S.
   Where the engine keeps them (read from the 1.0.65 exe's own bytes): MedicalSystem (Character +0x458) +0xC8 is a
   RobotLimbs*, made on first need by amputate / setRobotLimbItem (0 = all four whole); RobotLimbs +0x10 is LimbState[4]
   and +0x20 the fitted Item*[4] (RobotLimbs::setLimb 0xCFD90 writes both). The owner reads them for every STATE
   (LimbsOfOwned). The copy's game compares and changes only a limb that differs, through the engine's own calls
   (ApplyOwnerLimbs):
     a stump          - MedicalSystem::amputate 0x64E330 (limb, no severed item, no force). amputate does nothing to a limb
                        with a robotic limb fitted, so that one goes through setRobotLimbItem(limb, 0) and the item that
                        was fitted (now in no inventory) is destroyed;
     a robotic limb   - the item is made from its sid the way the kit makes worn items (factory createItem), its quality
                        written, then MedicalSystem::setRobotLimbItem 0x644C00(limb, item, 1) - the call RobotLimbs::load
                        makes for a saved fitted limb, straight after createItem, with the same last argument.
   The fitted limb's damage then comes from that limb's health part, which the same STATE carries.
   setRobotLimbItem(limb, 0) (build/decomp_644c00.txt) leaves the old item alive and points nothing at it any more:
   RobotLimbs::setLimb overwrites the slot (it destroys only a stump's item) and the health part's item pointer (+0x28) is
   cleared after the part's damage is written into the item. It touches no inventory. So the mod destroys the old item.
   Nothing is called from the STATE handler: OnState records the owner's latest block per copy, and LimbSafePointDrain
   applies it at the K2 safe point with the AI worker paused - amputate grows the wound list (MedicalSystem +0x178) and
   setRobotLimbItem swaps the limb pointers that the worker's medical tick reads.
   a whole limb     - a stump or crushed limb here, whole on the owner (an admin's /restore): RobotLimbs::setLimb(limb, whole,
                        no item), the call /restore makes on the owner (LimbRegrowCall, T-1205).
   Left alone and counted: whole on the owner but a robotic limb here (no road from a fitted limb straight to flesh), crushed (crushLimb
   0x6430C0 is an empty function in this build and nothing calls setLimb with crushed), a fitted item with no name.
   A copy's own amputation is refused by the gate below unless the mod's own limb apply (the K2 safe point) is making the call. */
const size_t kLimbMedical     = 0x458;   // Character -> MedicalSystem (medical.cpp kMedicalOffset)
const size_t kLimbMedRobot    = 0xC8;    // MedicalSystem -> RobotLimbs*
const size_t kLimbMedOwner    = 0xE0;    // MedicalSystem -> its Character
const size_t kLimbRobotStates = 0x10;    // RobotLimbs -> LimbState[4] (int)
const size_t kLimbRobotItems  = 0x20;    // RobotLimbs -> Item*[4]

unsigned long long kLimbAmputateRva = 0; static AddrReg kLimbAmputateRva_reg("MedicalSystem_amputate", &kLimbAmputateRva);   /* Steam_1.0.65 0x64E330 */
unsigned long long kLimbSetRobotRva = 0; static AddrReg kLimbSetRobotRva_reg("MedicalSystem_setRobotLimbItem", &kLimbSetRobotRva);   /* Steam_1.0.65 0x644C00 */

typedef void (*LimbAmputateFn)(void* med, int limb, bool createSeveredItem, const float* force);
typedef void (*LimbSetRobotFn)(void* med, int limb, void* item, bool keepDamage);
LimbAmputateFn orig_limbAmputate = 0;
volatile LONG  g_limbApplyThread = 0;   // the thread inside the mod's own amputate / setRobotLimbItem call (0 = none)

volatile LONG64 g_copyAmputateRefused  = 0;   // a copy's own amputate refused: its limbs come from its owner
volatile LONG64 g_godAmputateRefused   = 0;   // T-1205 /god: this game's own god character's amputate refused
volatile LONG64 g_copyAmputateApplying = 0;   // a copy's amputate let through: ApplyOwnerLimbs is applying the owner's word
volatile LONG64 g_copyAmputatePassed   = 0;   // amputate on a character this game drives, or not replicated: original ran
long long g_limbCarried = 0, g_limbReadFault = 0, g_limbAbsent = 0, g_limbRefusedMine = 0, g_limbNoCopy = 0, g_limbDeferredRebuild = 0;
long long g_limbDeferredCarry = 0, g_limbWriterChanged = 0, g_limbFitFaultKept = 0;
long long g_limbAmputated = 0, g_limbUnfitted = 0, g_limbFitted = 0, g_limbFitUnresolved = 0, g_limbFitKnownBad = 0;
long long g_limbCallFault = 0, g_limbNoRow = 0, g_limbNoEffect = 0, g_limbItemDestroyFault = 0, g_limbNoEffectKept = 0;
long long g_limbCannotRegrow = 0, g_limbNoCrushRoad = 0, g_limbUnnamed = 0, g_limbLogLines = 0;
long long g_limbQueued = 0, g_limbQueueFull = 0, g_limbDrainBlocked = 0, g_limbNotBuilt = 0, g_limbDeadSkip = 0;
long long g_limbImplausible = 0, g_limbFitNotRobot = 0, g_limbQualityRefit = 0, g_limbForgot = 0, g_limbTestRuns = 0;
long long g_limbLevelRefit = 0, g_limbStatsRecalc = 0, g_limbStatsRecalcNot = 0;

/* 1 = states / items read; 0 = no RobotLimbs yet (all four whole); -1 = the read faulted. */
static int ReadLimbsPod(const void* c, int* states, void** items)
{
    for (unsigned int i = 0; i < cooplimb::kLimbCount; ++i) { states[i] = 0; items[i] = 0; }
    __try
    {
        const char* med = (const char*)c + kLimbMedical;
        const char* rl = *(const char* const*)(med + kLimbMedRobot);
        if (rl == 0) return 0;
        for (unsigned int i = 0; i < cooplimb::kLimbCount; ++i)
        {
            states[i] = *(const int*)(rl + kLimbRobotStates + 4 * i);
            items[i] = *(void* const*)(rl + kLimbRobotItems + 8 * i);
        }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* owner 2038 (LOG ONLY): the four limb states (cooplimb::kLimb*) through ReadLimbsPod; 1 read, 0 no RobotLimbs (all whole), -1 faulted */
int LimbStatesRead(const void* character, int* states)
{
    void* items[cooplimb::kLimbCount];
    return ReadLimbsPod(character, states, items);
}
static unsigned char LimbStateByte(int s)
{
    return (s >= (int)cooplimb::kLimbOriginal && s <= (int)cooplimb::kLimbCrushed) ? (unsigned char)s : cooplimb::kLimbOriginal;
}

/* The fitted item's base sid into out[kLimbSidMax + 1]; false (out empty) = unreadable or longer than the wire takes. */
static bool LimbItemSid(void* item, char* out)
{
    out[0] = 0;
    if (!Obj(item)) return false;
    ::GameData* gd = ((Item*)item)->getRecordDirect();
    if (!Obj(gd)) return false;
    const std::string& sid = gd->stringID;
    if (sid.empty()) return false;
    if (sid.size() > cooplimb::kLimbSidMax) { ItemIdTooLongSay(sid, gameid::kPartItem, cooplimb::kLimbSidMax, "limb"); return false; }   /* T-1579 */
    std::memcpy(out, sid.c_str(), sid.size());
    out[sid.size()] = 0;
    return true;
}

/* MedicalSystem::amputate(limb, severed, no force). 1 = called; -1 = faulted; -2 = no address row. */
static int LimbAmputatePod(void* med, int limb, bool severed)
{
    const unsigned long long fn = AddrAbs(kLimbAmputateRva);
    if (kLimbAmputateRva == 0 || fn == 0) return -2;
    const float noForce[3] = { 0.0f, 0.0f, 0.0f };
    __try { ((LimbAmputateFn)fn)(med, limb, severed, noForce); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* setRobotLimbItem(limb, item, 1): item 0 = take the fitted limb off (a stump). The last argument 1 keeps the health part's
   own damage values (0 would load them from the item, or zero them on removal). 1 = called; -1 = faulted; -2 = no row. */
static int LimbSetRobotPod(void* med, int limb, void* item)
{
    const unsigned long long fn = AddrAbs(kLimbSetRobotRva);
    if (kLimbSetRobotRva == 0 || fn == 0) return -2;
    __try { ((LimbSetRobotFn)fn)(med, limb, item, true); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* The mod's own engine limb calls. The marker (g_limbApplyThread = this thread) lets a copy's amputate through the gate;
   with `guard` the item sync neither books nor publishes what the call makes or moves (ItemApplyingEnter). */
static int LimbAmputateCall(void* med, int limb, bool severed, bool guard)
{
    const long prevItems = guard ? ItemApplyingEnter() : 0;
    const LONG prevThread = InterlockedExchange(&g_limbApplyThread, (LONG)::GetCurrentThreadId());
    const int rc = LimbAmputatePod(med, limb, severed);
    InterlockedExchange(&g_limbApplyThread, prevThread);
    if (guard) ItemApplyingLeave(prevItems);
    return rc;
}

static int LimbSetRobotCall(void* med, int limb, void* item)
{
    const long prevItems = ItemApplyingEnter();
    const LONG prevThread = InterlockedExchange(&g_limbApplyThread, (LONG)::GetCurrentThreadId());
    const int rc = LimbSetRobotPod(med, limb, item);
    InterlockedExchange(&g_limbApplyThread, prevThread);
    ItemApplyingLeave(prevItems);
    return rc;
}

/* T-1205 /RESTORE AND A COPY'S GROW-BACK (kLimbStepRegrow): a lost (stump) or crushed limb back to flesh. The engine has no call of
   its own for it; its limb-slot writer RobotLimbs::setLimb(limb, state, item) (Steam 1.0.65 0xCFD90, 1.0.68 0xCFDD0: the call
   setRobotLimbItem makes at +0x85 and amputate at +0xC6 in both builds; build/decomp_cfd90.txt) takes LIMB_ORIGINAL with no item:
   it destroys the stump's own item when the slot was a stump (the 'limb replacement' it made at the loss), writes the slot whole and
   takes that limb's attachment off the body. What amputate did besides the slot (the blood it took, its wound, its stat change) is
   not undone by it. MAIN THREAD, the K2 safe point (the AI worker paused: the worker's medical tick reads the slots). 1 done,
   -1 faulted, -2 no RobotLimbs_setLimb row, 0 no RobotLimbs record (all four whole). */
unsigned long long kLimbSetLimbRva = 0; static AddrReg kLimbSetLimbRva_reg("RobotLimbs_setLimb", &kLimbSetLimbRva);   /* Steam_1.0.65 0xCFD90 */
typedef void (*LimbSetLimbFn)(void* robotLimbs, int limb, int state, void* item);
long long g_limbRegrown = 0, g_limbRegrowFault = 0, g_limbRegrowNoRow = 0;
long long g_limbRegrowWait = 0;   /* T-1205 review fold 8: a grow-back left until the owner says whole twice in a row (cooplimb::LimbRegrowSure) */
static int LimbSetWholePod(void* c, int limb)
{
    const unsigned long long fn = AddrAbs(kLimbSetLimbRva);
    if (kLimbSetLimbRva == 0 || fn == 0) return -2;
    __try
    {
        void* rl = *(void**)((char*)c + kLimbMedical + kLimbMedRobot);
        if (rl == 0) return 0;
        ((LimbSetLimbFn)fn)(rl, limb, (int)cooplimb::kLimbOriginal, 0);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
static int LimbRegrowCall(void* c, int limb)
{
    const long prevItems = ItemApplyingEnter();
    const LONG prevThread = InterlockedExchange(&g_limbApplyThread, (LONG)::GetCurrentThreadId());
    const int rc = LimbSetWholePod(c, limb);
    InterlockedExchange(&g_limbApplyThread, prevThread);
    ItemApplyingLeave(prevItems);
    if (rc == 1) ++g_limbRegrown; else if (rc == -2) ++g_limbRegrowNoRow; else if (rc == -1) ++g_limbRegrowFault;
    return rc;
}
int LimbRegrowOwned(void* character, int* grown, int* robot, unsigned* grownMask)
{
    *grown = 0; *robot = 0; *grownMask = 0;
    int st[cooplimb::kLimbCount]; void* it[cooplimb::kLimbCount];
    if (ReadLimbsPod(character, st, it) < 0) return -1;
    int need = 0;
    for (unsigned int i = 0; i < cooplimb::kLimbCount; ++i)
    {
        const int s = cooplimb::RestoreLimbStep(st[i]);
        if (s == cooplimb::kRestoreRobotKept) ++*robot;
        if (s == cooplimb::kRestoreRegrow) ++need;
    }
    if (need == 0) return 1;
    if (kLimbSetLimbRva == 0 || AddrAbs(kLimbSetLimbRva) == 0) { ++g_limbRegrowNoRow; return -1; }
    bool all = true;
    for (unsigned int i = 0; i < cooplimb::kLimbCount; ++i)
    {
        if (cooplimb::RestoreLimbStep(st[i]) != cooplimb::kRestoreRegrow) continue;
        const int rc = LimbRegrowCall(character, (int)i);
        if (rc == 1) { ++*grown; *grownMask |= 1u << i; }
        else all = false;
        DebugLog("[LIMBS] /restore " + std::string(cooplimb::LimbName(i)) + " (was " + S((long long)st[i]) + ") -> " + (rc == 1 ? "grown back" : rc == -1 ? "setLimb faulted" : "not grown"));
    }
    return all ? 1 : 0;
}

/* A robotic limb item from its sid, made as the kit makes a worn item, with the owner's quality. level >= 0 goes into the record
   before the item is made, as the kit does, because the engine builds a limb at the level its record holds then; -1 leaves the
   engine's default level. 0 = not made. */
static Item* LimbMakeItem(::Character* c, const char* sid, float quality, int level)
{
    GameDataContainer* container = GetScratchContainer(c);
    if (container == 0 || coop::GameWorldPtr() == 0 || !Ptr(coop::GameWorldPtr()->objectFactory)) return 0;
    ::GameData* state = container->newRecord((itemType)kItemStateType, "", "coopitem");
    if (!Obj(state)) return 0;
    state->stringFields[kBaseSidKey] = sid;
    if (level >= 0) state->intFields[kLevelKey] = level;
    Item* item = coop::GameWorldPtr()->objectFactory->createItem(state);
    if (!Obj(item)) return 0;
    float q = 0.0f, ch = 0.0f, back = 0.0f; int n = 1, fnc = 0; unsigned char un = 0;
    if (quality == quality && quality >= 0.0f && quality < 100000.0f && ReadItemDetailPod(item, &q, &ch, &n, &fnc, &un))
        WriteItemDetailPod(item, quality, ch, n, fnc, un, &back);
    return item;
}

/* [LIMBS] lines: the first 400, then every 20th - a copy's limb changes are rare, and each one is wanted in the log. */
static bool LimbLogWanted()
{
    ++g_limbLogLines;
    return g_limbLogLines <= 400 || g_limbLogLines % 20 == 0;
}

/* lv: the owner's level for that limb's item (-1 unknown, printed "?"); written when an item is named. */
static void LimbLog(unsigned int uid, unsigned int limb, int step, unsigned char here, unsigned char owner, const char* sid,
                    int lv, unsigned int fromPeer, const char* outcome)
{
    if (!LimbLogWanted()) return;
    DebugLog("[LIMBS] uid=" + S((long long)uid) + " " + cooplimb::LimbName(limb) + " " + cooplimb::LimbStepName(step)
             + " here=" + S((long long)here) + " owner=" + S((long long)owner)
             + ((sid != 0 && sid[0] != 0) ? std::string(" item=") + sid + " lv=" + (lv >= 0 ? S((long long)lv) : std::string("?")) : std::string())
             + " from peer " + S((long long)fromPeer) + " -> " + outcome + " (line " + S(g_limbLogLines) + ")");
}

const cooplimb::LimbsWire* LimbsOfOwned(unsigned int uid)
{
    static cooplimb::LimbsWire s_w;   /* MAIN THREAD only (StateTick / StatePush): the next send reads it */
    ::Character* c = FindSpawned(uid);
    if (c == 0) return 0;
    int st[cooplimb::kLimbCount]; void* it[cooplimb::kLimbCount];
    const int r = ReadLimbsPod(c, st, it);
    if (r < 0) { ++g_limbReadFault; return 0; }
    cooplimb::LimbsClear(&s_w);
    for (unsigned int i = 0; r == 1 && i < cooplimb::kLimbCount; ++i)
    {
        s_w.state[i] = LimbStateByte(st[i]);
        if (s_w.state[i] != cooplimb::kLimbReplaced) continue;
        LimbItemSid(it[i], s_w.sid[i]);   /* unreadable = an empty name: the copy leaves that limb alone (unnamed) */
        float q = 0.0f, ch = 0.0f; int n = 1, fnc = 0; unsigned char un = 0;
        if (Obj(it[i]) && ReadItemDetailPod(it[i], &q, &ch, &n, &fnc, &un)) s_w.quality[i] = q;
        int lv = -1;
        if (Obj(it[i]) && ItItemLevel(it[i], &lv) == 1 && cooplimb::LimbLevelPlausible(lv)) s_w.level[i] = lv;   /* else -1: unknown */
    }
    ++g_limbCarried;
    return &s_w;
}

/* OWNER SIDE: a limb lost or a robotic limb fitted / taken off on one of this game's own characters sends its STATE at once
   (as a change of prone, pose or stealth does), so a copy need not wait for the periodic refresh. One call a second (statepace.h kWatchMs) reads at most
   kLimbOwnPerCall owned characters, round-robin, so 64 are seen every second and 400 within 7; the first sight of a character only records it. MAIN THREAD. */
static std::map<unsigned int, unsigned long long> s_limbOwnSig;   /* owned uid -> its four limb states and items, as last seen */
static size_t s_limbOwnCursor = 0;
long long g_limbOwnPushed = 0, g_limbOwnLogged = 0;
const size_t kLimbOwnPerCall = 64;
static unsigned long long LimbSignature(const int* st, void* const* it)
{
    unsigned long long h = 1469598103934665603ULL;
    for (unsigned int i = 0; i < cooplimb::kLimbCount; ++i)
    {
        h = (h ^ (unsigned long long)(unsigned int)st[i]) * 1099511628211ULL;
        h = (h ^ (unsigned long long)(uintptr_t)it[i]) * 1099511628211ULL;
    }
    return h;
}
void LimbOwnWatchTick()
{
    std::vector<unsigned int> mine;
    net::OwnedUidsSnapshot(&mine);
    if (mine.empty()) { s_limbOwnSig.clear(); return; }
    if (s_limbOwnSig.size() > mine.size() * 2 + 64)   /* characters no longer owned: drop them */
    {
        std::set<unsigned int> keep(mine.begin(), mine.end());
        for (std::map<unsigned int, unsigned long long>::iterator k = s_limbOwnSig.begin(); k != s_limbOwnSig.end(); )
            if (keep.count(k->first) == 0) s_limbOwnSig.erase(k++); else ++k;
    }
    const size_t n = mine.size() < kLimbOwnPerCall ? mine.size() : kLimbOwnPerCall;
    for (size_t j = 0; j < n; ++j)
    {
        const unsigned int uid = mine[(s_limbOwnCursor + j) % mine.size()];
        ::Character* c = FindSpawned(uid);
        if (c == 0) continue;
        int st[cooplimb::kLimbCount]; void* it[cooplimb::kLimbCount];
        if (ReadLimbsPod(c, st, it) < 0) continue;
        const unsigned long long sig = LimbSignature(st, it);
        std::map<unsigned int, unsigned long long>::iterator k = s_limbOwnSig.find(uid);
        const int says = cooplimbev::LimbWatchSays(k != s_limbOwnSig.end() ? 1 : 0, k != s_limbOwnSig.end() ? k->second : 0, sig);
        if (says == cooplimbev::kWatchFirstSight) { s_limbOwnSig[uid] = sig; continue; }
        if (says == cooplimbev::kWatchSilent) continue;
        k->second = sig;
        const bool sent = StatePush(uid);
        if (sent) ++g_limbOwnPushed;
        if (const int sw_qd = (++g_limbOwnLogged, QuietLogDecide(&s_rlLimbOwnLogged, "[LIMBS] owned uid", (unsigned long long)(uid), SW_UIDKEY)))
            RateLogOut(sw_qd, "[LIMBS] owned uid=" + S((long long)uid) + " limbs changed - STATE " + (sent ? "pushed" : "NOT pushed (no road)")
                     + "");
    }
    s_limbOwnCursor = (s_limbOwnCursor + n) % mine.size();
}

/* T-1442 step 2 (F1427 design B): A LOST LIMB GOES OUT AT THE AMPUTATION. detour_limbAmputate's owner branch notes the uid in
   g_limbEvNotes after the engine's amputate returns (any thread; limbevent.h); here, every frame on the MAIN THREAD, each noted uid
   still this game's and spawned is read as the watch reads it, and a fingerprint that differs from the watch's (s_limbOwnSig) is
   pushed with the watch's own StatePush and stored there, so the watch finds it unchanged and does not send it twice. The watch is
   unchanged: it stays the road for a robotic limb fitted / taken off and the /restore regrow, and the backstop for an overflow. */
cooplimbev::LimbEvTable g_limbEvNotes;   /* zero-initialised static: empty */
long long g_limbEvPushed = 0, g_limbEvUnchanged = 0, g_limbEvGone = 0, g_limbEvNotSent = 0, g_limbEvLogged = 0, g_limbEvNoRoad = 0;
static std::string LimbStatesText(const int* st)
{
    std::string t;
    for (unsigned int i = 0; i < cooplimb::kLimbCount; ++i) { if (i != 0) t += ","; t += S((long long)st[i]); }
    return t;
}
void LimbEventDrainTick()
{
    if (g_limbEvNotes.pending == 0) return;   /* the every-frame fast path: one load */
    unsigned int got[cooplimbev::kLimbEvSlots];
    const int n = cooplimbev::LimbEvDrain(&g_limbEvNotes, got, (int)cooplimbev::kLimbEvSlots);
    /* fold 2b: no road to another player (single player, or the link down): nothing to send - counted, not logged (solo fights would
       spend the line cap); OwnedUidCount is 0 exactly when no road carries the characters (session.cpp CharRoadOpen) */
    if (n > 0 && net::OwnedUidCount() == 0) { g_limbEvNoRoad += n; return; }
    for (int j = 0; j < n; ++j)
    {
        const unsigned int uid = got[j];
        const int mine = net::IsUidMine(uid) ? 1 : 0;
        ::Character* c = mine ? FindSpawned(uid) : 0;
        int st[cooplimb::kLimbCount] = { 0, 0, 0, 0 }; void* it[cooplimb::kLimbCount] = { 0, 0, 0, 0 };
        const int readOk = (c != 0 && ReadLimbsPod(c, st, it) >= 0) ? 1 : 0;
        const unsigned long long sig = readOk ? LimbSignature(st, it) : 0;
        std::map<unsigned int, unsigned long long>::iterator k = s_limbOwnSig.find(uid);
        const int have = (k != s_limbOwnSig.end()) ? 1 : 0;
        const int v = cooplimbev::LimbEvVerdict(mine && c != 0, readOk, have, have ? k->second : 0, sig);
        if (v == cooplimbev::kEvGone) { ++g_limbEvGone; continue; }
        if (v == cooplimbev::kEvUnchanged) { ++g_limbEvUnchanged; continue; }
        const bool sent = StatePush(uid);
        if (cooplimbev::LimbEvStores(v, sent ? 1 : 0)) s_limbOwnSig[uid] = sig;
        if (sent) ++g_limbEvPushed; else ++g_limbEvNotSent;
        if (const int sw_qd = (++g_limbEvLogged, QuietLogDecide(&s_rlLimbEvLogged, "[LIMBS] event uid", (unsigned long long)(uid), SW_UIDKEY)))
            RateLogOut(sw_qd, "[LIMBS] event uid=" + S((long long)uid) + " limbs now=" + LimbStatesText(st) + " (watch "
                     + (have ? "had another fingerprint" : "had not seen it yet") + ") - STATE "
                     + (sent ? "pushed at the amputation"
                             : (have ? "NOT pushed (the watch keeps its old fingerprint and sends it on its next look)"
                                     : "NOT pushed (the watch's first look records it without sending; the periodic STATE refresh carries it)"))
                     + " (line " + S(g_limbEvLogged) + ")");
    }
}

/* The owner's latest limb block per copy uid, recorded by OnState and applied by LimbSafePointDrain. A newer STATE
   replaces an older one (STATE carries no sequence number; the latest to arrive wins). MAIN THREAD only. */
struct LimbWant { cooplimb::LimbsWire w; unsigned int fromPeer; unsigned int regrowSure; };   /* regrowSure: cooplimb::LimbRegrowSure */
static std::map<unsigned int, LimbWant> s_limbWant;
/* The owner's limb states in the last STATE that came for each copy uid (T-1205 review fold 8: a grow-back needs two in a row).
   Bounded: past kLimbSeenMax uids it starts again (a grow-back then waits one STATE more). MAIN THREAD. */
struct LimbSeen { unsigned char state[cooplimb::kLimbCount]; };
static std::map<unsigned int, LimbSeen> s_limbSeen;
const size_t kLimbSeenMax = 4096;
const size_t kLimbWantMax = 512;

/* Per copy limb (key uid << 2 | limb): the owner sid that made no item here, or made one that is not a robotic limb - not
   asked again until the owner's sid changes; and the owner quality and level a same-item refit was last tried for. MAIN THREAD. */
static std::map<unsigned long long, std::string> s_limbBadSid;
static std::map<unsigned long long, std::pair<float, int> > s_limbQualityTried;
/* Per copy limb: the owner state and sid whose step the engine took without changing the limb - not tried again until the
   owner's word for that limb changes. MAIN THREAD. */
static std::map<unsigned long long, std::string> s_limbNoEffectTried;
static std::string LimbWord(unsigned char state, const char* sid) { return std::string(1, (char)('0' + state)) + sid; }

/* The limbtest lever's one armed request (MAIN THREAD). */
struct LimbTest { bool armed; int kind; unsigned int uid; int limb; int level; char sid[cooplimb::kLimbSidMax + 1]; };
static LimbTest s_limbTest = { false, 0, 0, 0, -1, { 0 } };

void ApplyOwnerLimbs(unsigned int uid, int has, const cooplimb::LimbsWire& w, unsigned int fromPeer)
{
    if (has == 0) { ++g_limbAbsent; return; }
    if (net::IsUidMine(uid)) { ++g_limbRefusedMine; return; }
    std::map<unsigned int, LimbSeen>::iterator seen = s_limbSeen.find(uid);
    const unsigned int sure = cooplimb::LimbRegrowSure(seen != s_limbSeen.end(), seen != s_limbSeen.end() ? seen->second.state : 0, w.state);
    if (seen == s_limbSeen.end())
    {
        if (s_limbSeen.size() >= kLimbSeenMax) s_limbSeen.clear();
        seen = s_limbSeen.insert(std::make_pair(uid, LimbSeen())).first;
    }
    std::memcpy(seen->second.state, w.state, sizeof(seen->second.state));
    std::map<unsigned int, LimbWant>::iterator at = s_limbWant.find(uid);
    if (at == s_limbWant.end())
    {
        if (s_limbWant.size() >= kLimbWantMax) { ++g_limbQueueFull; return; }   /* the next STATE asks again */
        at = s_limbWant.insert(std::make_pair(uid, LimbWant())).first;
    }
    at->second.w = w;
    at->second.fromPeer = fromPeer;
    at->second.regrowSure = sure;
    ++g_limbQueued;
}

void LimbsForgetUid(unsigned int uid)
{
    if (s_limbWant.erase(uid) != 0) ++g_limbForgot;
    s_limbSeen.erase(uid);
    for (unsigned int i = 0; i < cooplimb::kLimbCount; ++i)
    {
        const unsigned long long key = ((unsigned long long)uid << 2) | i;
        s_limbBadSid.erase(key);
        s_limbQualityTried.erase(key);
        s_limbNoEffectTried.erase(key);
    }
}

void LimbsWorldTeardown()
{
    s_limbOwnSig.clear();
    cooplimbev::LimbEvReset(&g_limbEvNotes);   /* T-1442 step 2: notes of the old world are not drained into the next */
    s_limbOwnCursor = 0;
    g_limbForgot += (long long)s_limbWant.size();
    s_limbWant.clear();
    s_limbSeen.clear();
    s_limbBadSid.clear();
    s_limbQualityTried.clear();
    s_limbNoEffectTried.clear();
    s_limbTest.armed = false;
}

/* The mod's own item destroy; the item sync neither books nor publishes it. */
static void LimbDestroyItem(void* item, const char* why)
{
    if (!Obj(item)) return;
    const long prev = ItemApplyingEnter();
    if (KitDestroyPod((Item*)item, why) != 1) ++g_limbItemDestroyFault;
    ItemApplyingLeave(prev);
}

/* ---- T-890 WORK TOOL ------------------------------------------------------------------------------------------------------
   The engine's operate-machine job (a mine, a farm) makes its building's "special tool" with the item factory, keeps it at the
   task's +0x88 and hangs it in the character's "hands" slot with the character's own attach (vtable +0x198) - decomp_35b3d0:75-100.
   The attach hangs it on the model and marks the item; nothing goes into an inventory (decomp_5db2f0:56, :84). The job's end takes
   it off (vtable +0x1A0) and destroys it (decomp_3472f0:32-38). The owner reads the tool's sid from the job; a copy, which runs no
   job, gets an item made from that sid by the limb road's factory call (LimbMakeItem) and hung and taken off the same way. Every
   engine call on the copy's tool is made with the item sync's marker up (ItemApplyingEnter), so the sync neither books nor
   publishes the item: it never reaches an inventory, the ground or a box. */
const size_t kToolCharBodyOff = 0x648;   /* Character -> CharBody (combat.cpp kCharBodyOff) */
const size_t kToolCurTaskOff  = 0x68;    /* CharBody -> the current task (combat.cpp kCurrentTaskOff) */
const size_t kToolTaskItemOff = 0x88;    /* the operate-machine task's tool item: cleared at the start (decomp_35b3d0:43), set (:88), cleared at the end (decomp_3472f0:37) */
const size_t kCharAttachVt    = 0x198;   /* Character vtable: hang an item in a named slot (0x5DB2F0) */
const size_t kCharDetachVt    = 0x1A0;   /* Character vtable: take it off (humans 0x5DBAD0, vtable_CharacterHuman.txt) */
const size_t kCharToolCheckVt = 0x30;    /* Character vtable: the check the job's start makes before it hangs the tool - nonzero = no tool (decomp_35b3d0:93, 0x5C9380) */
typedef void (*ToolSlotFn)(void* c, const std::string& slot, void* item);
typedef char (*ToolCheckFn)(void* c);
static unsigned int s_toolTaskVt = 0;                 /* the operate-machine task's vtable RVA, once its class name matched */
static std::set<unsigned int> s_toolOtherVt;          /* task vtables already found to be another class */
long long g_toolOtherClassLogged = 0;

/* c's current task (0 none). 1 read, -1 faulted. */
static int ToolCurrentTaskPod(const void* c, void** task)
{
    *task = 0;
    __try
    {
        const char* body = *(const char* const*)((const char*)c + kToolCharBodyOff);
        if (body != 0) *task = *(void* const*)(body + kToolCurTaskOff);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *task = 0; return -1; }
}

/* the operate-machine task's tool word. 1 read, -1 faulted. */
static int ToolTaskItemPod(const void* task, void** item)
{
    *item = 0;
    __try { *item = *(void* const*)((const char*)task + kToolTaskItemOff); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { *item = 0; return -1; }
}

/* the character's own attach (kCharAttachVt) or detach (kCharDetachVt) of `item` in the slot named *slot. 1 called, -1 faulted. */
static int ToolSlotPod(void* c, size_t vtOff, const std::string* slot, void* item)
{
    __try
    {
        void* const* vt = *(void* const* const*)c;
        if (vt == 0) return -1;
        ((ToolSlotFn)vt[vtOff / sizeof(void*)])(c, *slot, item);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* the sid of an item's record into out[cap]. 1 a sid; 0 no record, or a sid empty or longer than out takes; -1 a read faulted.
   T-890 review fold 4: the record and its id are read under SEH, so a stale item word faults here instead of in the game. */
static int ToolItemSidPod(void* item, char* out, int cap)
{
    out[0] = 0;
    __try
    {
        ::GameData* gd = ((Item*)item)->getRecordDirect();
        if (!Obj(gd)) return 0;
        const std::string& sid = gd->stringID;
        const size_t n = sid.size();
        if (n == 0 || n >= (size_t)cap) return 0;
        std::memcpy(out, sid.c_str(), n);
        out[n] = 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return -1; }
}

/* c's own pre-check before a job hangs its tool (kCharToolCheckVt, 0x5C9380). 1 refuses, 0 allows, -1 faulted. */
static int ToolCheckPod(void* c)
{
    __try
    {
        void* const* vt = *(void* const* const*)c;
        if (vt == 0) return -1;
        return ((ToolCheckFn)vt[kCharToolCheckVt / sizeof(void*)])(c) != 0 ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* MAIN THREAD: the tool c's own operate-machine job holds now (*item; 0 none). The job's own field is read, not the model's
   "hands" slot: the engine writes it at the job's start and clears it at the job's end, so it is exactly the tool the engine
   shows, and no other item hung in the hands is mistaken for one. 1 a tool; 0 none (no task, another task class, an empty
   field); -1 a read faulted. The owner reads it for the tool it sends (PoseWorkToolOf). A copy reads it (T-890 review fold 1) so
   that this mod never hangs its tool beside the job's own nor takes one off while the job's own is there: the take-off goes by
   the slot's name (decomp_5db880 detaches by name, not by item), so it would remove whichever item hangs there. */
static int ToolJobItemOf(::Character* c, void** item)
{
    *item = 0;
    if (!Obj(c)) return 0;
    void* task = 0;
    if (ToolCurrentTaskPod(c, &task) < 0) return -1;
    if (!Obj(task)) return 0;
    const unsigned int vt = PolicyVtableRvaPod(task);
    if (vt == 0) return 0;
    if (vt != s_toolTaskVt)
    {
        if (s_toolOtherVt.find(vt) != s_toolOtherVt.end()) return 0;
        char cls[96];
        cls[0] = 0;
        if (PolicyClassNamePod(vt, cls, (int)sizeof cls) == 0) return 0;
        if (!coopstate::PoseToolTaskClass(cls))
        {
            s_toolOtherVt.insert(vt);
            if (const int sw_qd = QuietLogDecide(&s_rlToolOtherClassLogged, "[POSE] work tool", 0, 0))
            {
                ++g_toolOtherClassLogged;
                RateLogOut(sw_qd, std::string("[POSE] work tool: a character's current task is class '") + cls
                         + "', not the operate-machine task - no tool is read from it (one line per class)");
            }
            return 0;
        }
        s_toolTaskVt = vt;
    }
    void* it = 0;
    if (ToolTaskItemPod(task, &it) < 0) return -1;
    if (!Obj(it)) return 0;
    *item = it;
    return 1;
}

/* T-578 SEATS, OWNER SIDE, MAIN THREAD, AI worker idle (spawn.cpp PoseUsingOwnerRead): whether c's current task (CharBody +0x68) is
   the engine's operate-machine job - the job that registers a seat's user and holds it there (decomp_35b3d0:64, decomp_35bc30:54-68).
   The class is matched as ToolJobItemOf matches it (one RTTI read per task vtable). 1 it is, 0 another task or none, -1 a read faulted. */
int PoseOperateJobNow(::Character* c)
{
    if (!Obj(c)) return 0;
    void* task = 0;
    if (ToolCurrentTaskPod(c, &task) < 0) return -1;
    if (!Obj(task)) return 0;
    const unsigned int vt = PolicyVtableRvaPod(task);
    if (vt == 0) return 0;
    if (vt == s_toolTaskVt) return 1;
    if (s_toolOtherVt.find(vt) != s_toolOtherVt.end()) return 0;
    char cls[96];
    cls[0] = 0;
    if (PolicyClassNamePod(vt, cls, (int)sizeof cls) == 0) return 0;
    if (!coopstate::PoseToolTaskClass(cls)) { s_toolOtherVt.insert(vt); return 0; }
    s_toolTaskVt = vt;
    return 1;
}

/* OWNER SIDE, MAIN THREAD, AI worker idle (PoseWatchTick): the sid of the tool c's operate-machine job holds now (ToolJobItemOf),
   into out[cap]. 1 a tool; 0 none (another task, no tool, a sid longer than the wire takes); -1 a read faulted. */
int PoseWorkToolOf(::Character* c, char* out, int cap)
{
    if (out == 0 || cap < 2) return 0;
    out[0] = 0;
    void* item = 0;
    const int t = ToolJobItemOf(c, &item);
    if (t <= 0) return t;
    return ToolItemSidPod(item, out, cap);
}

/* COPY SIDE, MAIN THREAD (PoseApplyTick): an item made from `sid` and hung in c's hands. 0 = none: *outcome 1 the sid made no
   item here (nothing is left behind), 2 the attach faulted (the item is left alone: whether the model holds it is not known),
   3 c's own pre-check refuses a tool now or faulted (review fold 3: the check the job's start asks first), 4 c's own job holds a
   tool or that read faulted (review fold 1: ours would hang beside it). For 3 and 4 nothing is made; the caller tries later. */
void* PoseToolPutOn(::Character* c, const char* sid, int* outcome)
{
    *outcome = 1;
    if (!Obj(c) || sid == 0 || sid[0] == 0) return 0;
    void* own = 0;
    const int job = ToolJobItemOf(c, &own);
    const int check = job == 0 ? ToolCheckPod(c) : 0;
    const int gate = coopstate::PoseToolPutOnGate(job, check);
    if (gate == coopstate::kPoseToolWaitJob) { *outcome = 4; return 0; }
    if (gate == coopstate::kPoseToolWaitRefused) { *outcome = 3; return 0; }
    const std::string slot("hands");
    const long prev = ItemApplyingEnter();
    Item* item = LimbMakeItem(c, sid, -1.0f, -1);   /* -1, -1: the record's own quality and level, as the job's factory call leaves them */
    int r = 0;
    if (item != 0) r = ToolSlotPod(c, kCharAttachVt, &slot, item);
    ItemApplyingLeave(prev);
    if (item == 0) return 0;
    if (r != 1) { *outcome = 2; return 0; }
    *outcome = 0;
    return item;
}

/* COPY SIDE, MAIN THREAD: the item PoseToolPutOn hung on c taken off and destroyed, as the job's end does. 1 done; -1 the detach
   faulted (the item is not destroyed: the model may still hold it); -2 taken off, but the destroy was refused or faulted;
   -3 nothing touched (review fold 1): c's own job holds a tool, and the take-off, which goes by the slot's name, would remove
   that one instead of ours. */
int PoseToolTakeOff(::Character* c, void* item)
{
    if (item == 0) return 1;
    if (!Obj(c)) return -1;
    void* own = 0;
    if (!coopstate::PoseToolTakeOffAllowed(ToolJobItemOf(c, &own))) return -3;
    const std::string slot("hands");
    const long prev = ItemApplyingEnter();
    int r = ToolSlotPod(c, kCharDetachVt, &slot, item);
    if (r == 1 && KitDestroyPod((Item*)item, "work tool taken off a copy") != 1) r = -2;
    ItemApplyingLeave(prev);
    return r;
}

/* true = the item's complete-object class is the engine's robotic limb item; `cls` gets the RTTI name ("" = unreadable). */
static bool LimbItemIsRobot(void* item, char* cls, int cap)
{
    cls[0] = 0;
    const unsigned int vt = PolicyVtableRvaPod(item);
    if (vt == 0) return false;
    if (PolicyClassNamePod(vt, cls, cap) == 0) return false;
    return cooplimb::LimbIsRobotItemClass(cls);
}

/* MAIN THREAD, K2 safe point (worker paused): the owner's limbs onto its copy, a limb at a time and only where they differ.
   Everything is looked up again here - the copy may have gone, become this game's own, or died since its STATE came. */
/* Character +0x348: is it carrying a body. 1 yes, 0 no, -1 unreadable. */
static int LimbCarryingPod(const void* c)
{
    __try { return *((const unsigned char*)c + 0x348) != 0 ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

static void ApplyOwnerLimbsNow(unsigned int uid, const cooplimb::LimbsWire& w, unsigned int fromPeer, unsigned int regrowSure)
{
    if (net::IsUidMine(uid)) { ++g_limbRefusedMine; return; }
    if (!net::RemoteMayWriteStill(uid, fromPeer)) { ++g_limbWriterChanged; return; }   /* another game drives it since the STATE */
    ::Character* c = FindSpawned(uid);
    if (c == 0) { ++g_limbNoCopy; return; }
    if (CharacterBuilt(c, 0) != 1) { ++g_limbNotBuilt; return; }   /* the next STATE asks again */
    if (CopyRebuildInFlightAny(c) != 0) { ++g_limbDeferredRebuild; return; }
    int st[cooplimb::kLimbCount]; void* it[cooplimb::kLimbCount];
    if (ReadLimbsPod(c, st, it) < 0) { ++g_limbReadFault; return; }
    for (unsigned int i = 0; i < cooplimb::kLimbCount; ++i)
        if (st[i] < (int)cooplimb::kLimbOriginal || st[i] > (int)cooplimb::kLimbCrushed) { ++g_limbImplausible; return; }
    const bool dead = StoreIsDeadPod(c) != 0;   /* 1 dead, -1 unreadable: either way no amputation */
    void* med = (char*)c + kLimbMedical;
    bool changed = false;   /* a limb was amputated, fitted or taken off: the copy's stats are recalculated after the loop */
    for (unsigned int i = 0; i < cooplimb::kLimbCount; ++i)
    {
        char here[cooplimb::kLimbSidMax + 1];
        here[0] = 0;
        const unsigned char cs = (unsigned char)st[i];
        float hereQ = -1.0f;
        int hereLv = -1;
        if (cs == cooplimb::kLimbReplaced)
        {
            LimbItemSid(it[i], here);
            float q = 0.0f, ch = 0.0f; int n = 1, fnc = 0; unsigned char un = 0;
            if (Obj(it[i]) && ReadItemDetailPod(it[i], &q, &ch, &n, &fnc, &un)) hereQ = q;
            int lv = -1;
            if (Obj(it[i]) && ItItemLevel(it[i], &lv) == 1) hereLv = lv;
        }
        const unsigned long long key = ((unsigned long long)uid << 2) | i;
        const int step = cooplimb::PlanLimbQL(cs, here, hereQ, hereLv, w.state[i], w.sid[i], w.quality[i], w.level[i]);
        if (step == cooplimb::kLimbStepNone) { s_limbQualityTried.erase(key); s_limbNoEffectTried.erase(key); continue; }
        if (step == cooplimb::kLimbStepCannotRegrow) { ++g_limbCannotRegrow; continue; }
        if (step == cooplimb::kLimbStepNoCrushRoad) { ++g_limbNoCrushRoad; continue; }
        if (step == cooplimb::kLimbStepUnnamed) { ++g_limbUnnamed; continue; }
        if (step == cooplimb::kLimbStepRegrow && (regrowSure & (1u << i)) == 0) { ++g_limbRegrowWait; continue; }   /* the next STATE asks again */
        const bool sameItem = step == cooplimb::kLimbStepRefit && here[0] != 0 && std::strcmp(here, w.sid[i]) == 0;
        if (sameItem)
        {
            const std::pair<float, int> want(w.quality[i], w.level[i]);
            std::map<unsigned long long, std::pair<float, int> >::iterator tried = s_limbQualityTried.find(key);
            if (tried != s_limbQualityTried.end() && tried->second == want) { ++g_limbFitKnownBad; continue; }
            s_limbQualityTried[key] = want;   /* one try per owner quality and level: one that does not stick is not retried */
            if (cooplimb::LimbQualityDiffers(hereQ, w.quality[i])) ++g_limbQualityRefit;
            else ++g_limbLevelRefit;
        }
        std::map<unsigned long long, std::string>::iterator bad = s_limbBadSid.find(key);
        if ((step == cooplimb::kLimbStepFit || step == cooplimb::kLimbStepRefit) && bad != s_limbBadSid.end() && bad->second == w.sid[i])
        {
            ++g_limbFitKnownBad;
            continue;
        }
        std::map<unsigned long long, std::string>::iterator ne = s_limbNoEffectTried.find(key);
        if (ne != s_limbNoEffectTried.end() && ne->second == LimbWord(w.state[i], w.sid[i])) { ++g_limbNoEffectKept; continue; }
        /* setRobotLimbItem(left arm, none) makes the engine drop what the character carries (decomp_644c00), and the carry is
           driven by its own sync: the arm waits until the copy carries nothing; the next STATE asks again */
        if (i == 0 && (step == cooplimb::kLimbStepUnfit || step == cooplimb::kLimbStepRefit) && LimbCarryingPod(c) != 0)
        {
            ++g_limbDeferredCarry;
            if (sameItem) s_limbQualityTried.erase(key);
            continue;
        }
        std::string outcome = "done";
        bool clear = true;   /* nothing failed: the limb should now be the owner's */
        if (step == cooplimb::kLimbStepAmputate)
        {
            if (dead) { clear = false; ++g_limbDeadSkip; outcome = "left: the copy is dead (or its dead flag is unreadable)"; }
            else
            {
                const int rc = LimbAmputateCall(med, (int)i, false, true);
                if (rc == 1) { ++g_limbAmputated; outcome = "amputated"; changed = true; }
                else { clear = false; if (rc == -2) { ++g_limbNoRow; outcome = "no MedicalSystem_amputate row"; } else { ++g_limbCallFault; outcome = "amputate faulted"; } }
            }
        }
        if (step == cooplimb::kLimbStepRegrow)
        {
            if (dead) { clear = false; ++g_limbDeadSkip; outcome = "left: the copy is dead (or its dead flag is unreadable)"; }
            else
            {
                const int rc = LimbRegrowCall(c, (int)i);
                if (rc == 1) { outcome = "grown back"; changed = true; }
                else { clear = false; if (rc == -2) { ++g_limbNoRow; outcome = "no RobotLimbs_setLimb row"; } else { ++g_limbCallFault; outcome = rc == 0 ? "no RobotLimbs record" : "setLimb faulted"; } }
            }
        }
        if (step == cooplimb::kLimbStepUnfit)
        {
            void* old = it[i];
            const int rc = LimbSetRobotCall(med, (int)i, 0);
            if (rc == 1)
            {
                ++g_limbUnfitted; outcome = "unfitted"; changed = true;
                LimbDestroyItem(old, "copy robotic limb taken off: its owner's limb changed (LIMBS)");
            }
            else { clear = false; if (rc == -2) { ++g_limbNoRow; outcome = "no MedicalSystem_setRobotLimbItem row"; } else { ++g_limbCallFault; outcome = "setRobotLimbItem (off) faulted"; } }
        }
        if (step == cooplimb::kLimbStepFit || step == cooplimb::kLimbStepRefit)
        {
            if (kLimbSetRobotRva == 0) { clear = false; ++g_limbNoRow; outcome = "no MedicalSystem_setRobotLimbItem row"; }
            else
            {
                /* the new item first: the fitted limb comes off only once its replacement exists and is a robotic limb */
                const long prev = ItemApplyingEnter();
                Item* item = LimbMakeItem(c, w.sid[i], w.quality[i], w.level[i]);   /* -1 (a version 1 owner): the default level */
                ItemApplyingLeave(prev);
                char cls[96];
                cls[0] = 0;
                if (item == 0) { clear = false; ++g_limbFitUnresolved; s_limbBadSid[key] = w.sid[i]; outcome = "the item sid does not make an item here"; }
                else if (!LimbItemIsRobot(item, cls, (int)sizeof cls))
                {
                    clear = false; ++g_limbFitNotRobot; s_limbBadSid[key] = w.sid[i]; outcome = "the item sid is not a robotic limb here";
                    LimbDestroyItem(item, "copy limb item is not a robotic limb (LIMBS)");
                }
                else
                {
                    bool off = true;
                    if (step == cooplimb::kLimbStepRefit)
                    {
                        void* old = it[i];
                        const int rc = LimbSetRobotCall(med, (int)i, 0);
                        if (rc == 1)
                        {
                            ++g_limbUnfitted; changed = true;
                            LimbDestroyItem(old, "copy robotic limb taken off: its owner's limb changed (LIMBS)");
                        }
                        else
                        {
                            off = false; clear = false; ++g_limbCallFault; outcome = "setRobotLimbItem (off) faulted";
                            LimbDestroyItem(item, "copy robotic limb not fitted (LIMBS)");
                        }
                    }
                    if (off)
                    {
                        const int rc = LimbSetRobotCall(med, (int)i, item);
                        if (rc == 1)
                        {
                            ++g_limbFitted; changed = true;
                            int madeLv = -1;
                            const bool haveLv = ItItemLevel(item, &madeLv) == 1;
                            outcome = std::string(sameItem ? "refitted at the owner's quality / level" : "fitted")
                                      + " (lv here " + (haveLv ? S((long long)madeLv) : std::string("?")) + ")";
                        }
                        else
                        {
                            clear = false; ++g_limbCallFault; outcome = "setRobotLimbItem (on) faulted";
                            /* the engine may already hold the item in the limb slot (setLimb stores it before the part is
                               attached): destroyed only when the slot does not hold it */
                            int st2[cooplimb::kLimbCount]; void* it2[cooplimb::kLimbCount];
                            if (ReadLimbsPod(c, st2, it2) >= 0 && it2[i] != (void*)item) LimbDestroyItem(item, "copy robotic limb not fitted (LIMBS)");
                            else { ++g_limbFitFaultKept; outcome = "setRobotLimbItem (on) faulted - the slot holds the item, left in place"; }
                        }
                    }
                }
            }
        }
        if (clear)
        {
            s_limbBadSid.erase(key);
            int after[cooplimb::kLimbCount]; void* afterItems[cooplimb::kLimbCount];
            if (ReadLimbsPod(c, after, afterItems) < 0 || LimbStateByte(after[i]) != w.state[i])
            {
                ++g_limbNoEffect;
                s_limbNoEffectTried[key] = LimbWord(w.state[i], w.sid[i]);
                outcome = "called, but the limb did not change - not tried again until the owner's limb changes";
            }
        }
        LimbLog(uid, i, step, cs, w.state[i], w.sid[i], w.level[i], fromPeer, outcome.c_str());
    }
    /* a limb fitted, refitted or taken off changes the stats the engine derives (strength / dexterity / athletics effects,
       run speed); the owner's engine recalculates them, and the copy is recalculated here so it does not wait on the engine */
    if (changed)
    {
        const int rc = StatsRecalcCopy(uid, c);
        if (rc == 1 || rc == 2 || rc == -2) ++g_limbStatsRecalc;
        else ++g_limbStatsRecalcNot;
        if (LimbLogWanted())
            DebugLog("[LIMBS] uid=" + S((long long)uid) + " stats recalculated after the limb change -> "
                     + (rc == 1 ? std::string("recalc+medical") : rc == 2 ? std::string("recalc only (medical object not the expected one)")
                        : rc == 0 ? std::string("not recalculated (refused, no stats object, or vftable not an expected one)")
                        : rc == -2 ? std::string("recalc ran, medical push faulted") : std::string("recalc faulted"))
                     + " (line " + S(g_limbLogLines) + ")");
    }
    CopyBodyNoteModApply(uid, c);   // a rebuild the limb apply queued is held as a copy's whoever owns it
}

static std::string LimbF(float v)
{
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << v;
    return o.str();
}

/* "leftArm=0 rightArm=2(95748-Newwworld.mod q=0.5 lv=40) ..." - the four limb states and each fitted item's sid, quality and
   level (the engine's getLevel; "?" when unreadable). */
static std::string LimbStateText(::Character* c)
{
    int st[cooplimb::kLimbCount]; void* it[cooplimb::kLimbCount];
    const int r = ReadLimbsPod(c, st, it);
    if (r < 0) return "unreadable";
    std::string out = (r == 0) ? std::string("noRobotLimbs") : std::string();
    for (unsigned int i = 0; i < cooplimb::kLimbCount; ++i)
    {
        if (!out.empty()) out += " ";
        out += std::string(cooplimb::LimbName(i)) + "=" + S((long long)st[i]);
        if (st[i] != (int)cooplimb::kLimbReplaced) continue;
        char sid[cooplimb::kLimbSidMax + 1];
        LimbItemSid(it[i], sid);
        float q = 0.0f, ch = 0.0f; int n = 1, fnc = 0; unsigned char un = 0;
        const bool haveQ = Obj(it[i]) && ReadItemDetailPod(it[i], &q, &ch, &n, &fnc, &un);
        int lv = 0;
        const bool haveLv = Obj(it[i]) && ItItemLevel(it[i], &lv) == 1;
        out += "(" + std::string(sid[0] != 0 ? sid : "?") + " q=" + (haveQ ? LimbF(q) : std::string("?"))
               + " lv=" + (haveLv ? S((long long)lv) : std::string("?")) + ")";
    }
    return out;
}

/* The limbtest lever's armed request, at the K2 safe point (worker paused). */
static void LimbTestDrain()
{
    if (!s_limbTest.armed) return;
    const LimbTest t = s_limbTest;
    s_limbTest.armed = false;
    ++g_limbTestRuns;
    const std::string head = std::string("[LIMB] limbtest ") + (t.kind == cooplimb::kLimbTestCut ? "cut" : "fit")
                             + " uid=" + S((long long)t.uid) + " " + cooplimb::LimbName((unsigned int)t.limb)
                             + (t.kind == cooplimb::kLimbTestFit ? std::string(" item=") + t.sid : std::string())
                             + (t.kind == cooplimb::kLimbTestFit && t.level >= 0 ? " level=" + S((long long)t.level) : std::string());
    ::Character* c = 0;
    const char* why = 0;
    int st[cooplimb::kLimbCount]; void* it[cooplimb::kLimbCount];
    if (EngineWritesBlocked()) why = "a world is loading or tearing down";
    else if (!net::IsUidMine(t.uid)) why = "not this game's own character";
    else if ((c = FindSpawned(t.uid)) == 0) why = "no character for that uid";
    else if (CharacterBuilt(c, 0) != 1) why = "the character is not built yet";
    else if (StoreIsDeadPod(c) != 0) why = "the character is dead (or its dead flag is unreadable)";
    else if (ReadLimbsPod(c, st, it) < 0) why = "its limbs are unreadable";
    else if (t.kind == cooplimb::kLimbTestCut && (st[t.limb] == (int)cooplimb::kLimbStump || st[t.limb] == (int)cooplimb::kLimbReplaced))
        why = "that limb is already a stump or has a robotic limb fitted";
    else if (t.kind == cooplimb::kLimbTestFit && st[t.limb] != (int)cooplimb::kLimbStump) why = "that limb is not a stump";
    else if (t.kind == cooplimb::kLimbTestFit && kLimbSetRobotRva == 0) why = "no MedicalSystem_setRobotLimbItem row";
    if (why != 0)
    {
        DebugLog(head + " refused: " + why);
        return;
    }
    const std::string before = LimbStateText(c);
    void* med = (char*)c + kLimbMedical;
    std::string outcome;
    if (t.kind == cooplimb::kLimbTestCut)
    {
        /* as combat does: the severed limb item is made, and the item sync sees it as it sees any combat loss */
        const int rc = LimbAmputateCall(med, t.limb, true, false);
        outcome = (rc == 1) ? "amputate called" : (rc == -2 ? "no MedicalSystem_amputate row" : "amputate faulted");
    }
    else
    {
        const long prev = ItemApplyingEnter();
        Item* item = LimbMakeItem(c, t.sid, -1.0f, t.level);   /* the item's own default quality; level= or the default level */
        ItemApplyingLeave(prev);
        char cls[96];
        cls[0] = 0;
        if (item == 0) outcome = "the sid makes no item here";
        else if (!LimbItemIsRobot(item, cls, (int)sizeof cls))
        {
            outcome = std::string("the item is not a robotic limb (class ") + (cls[0] != 0 ? cls : "unreadable") + ") - destroyed";
            LimbDestroyItem(item, "limbtest item is not a robotic limb");
        }
        else
        {
            const int rc = LimbSetRobotCall(med, t.limb, item);
            if (rc == 1) outcome = std::string("setRobotLimbItem called (class ") + cls + ")";
            else
            {
                int st2[cooplimb::kLimbCount]; void* it2[cooplimb::kLimbCount];
                if (ReadLimbsPod(c, st2, it2) >= 0 && it2[t.limb] != (void*)item)
                {
                    outcome = "setRobotLimbItem faulted - item destroyed";
                    LimbDestroyItem(item, "limbtest robotic limb not fitted");
                }
                else outcome = "setRobotLimbItem faulted - the slot holds the item, left in place";
            }
        }
    }
    CopyBodyNoteModApply(t.uid, c);   // a rebuild the lever's limb change queued is held as a copy's (TEST)
    DebugLog(head + " before=[" + before + "] after=[" + LimbStateText(c) + "] -> " + outcome);
}

void LimbSafePointDrain()
{
    LimbTestDrain();
    if (s_limbWant.empty()) return;
    if (EngineWritesBlocked())
    {
        g_limbDrainBlocked += (long long)s_limbWant.size();   /* dropped: the next STATE records the block again */
        s_limbWant.clear();
        return;
    }
    std::map<unsigned int, LimbWant> q;
    q.swap(s_limbWant);
    for (std::map<unsigned int, LimbWant>::const_iterator i = q.begin(); i != q.end(); ++i)
        ApplyOwnerLimbsNow(i->first, i->second.w, i->second.fromPeer, i->second.regrowSure);
}

std::string LimbTestLever(const std::string& args)
{
    unsigned int uid = 0;
    int limb = -1;
    std::string sid;
    int level = -1;
    const int kind = cooplimb::LimbTestParse(args, &uid, &limb, &sid, &level);
    if (kind == cooplimb::kLimbTestBad)
    {
        DebugLog("[cmd] usage: limbtest cut <ownUid> <limb 0-3> | limbtest fit <ownUid> <limb 0-3> <robotLimbSid> [level=<0..1000>]"
                 " | limbtest show <uid> (limb 0 left arm, 1 right arm, 2 left leg, 3 right leg)");
        return "error limbtest usage";
    }
    if (kind == cooplimb::kLimbTestShow)
    {
        ::Character* c = FindSpawned(uid);
        if (c == 0)
        {
            DebugLog("[LIMB] limbtest show uid=" + S((long long)uid) + " refused: no character for that uid");
            return "error limbtest show: no character for that uid";
        }
        const std::string text = LimbStateText(c);
        DebugLog("[LIMB] limbtest show uid=" + S((long long)uid) + (net::IsUidMine(uid) ? " own" : " copy") + " [" + text + "]");
        return "ok limbtest show " + text;
    }
    const char* what = (kind == cooplimb::kLimbTestCut) ? "cut" : "fit";
    if (!net::IsUidMine(uid))
    {
        DebugLog(std::string("[LIMB] limbtest ") + what + " uid=" + S((long long)uid) + " refused: not this game's own character");
        return "error limbtest: not this game's own character";
    }
    if (s_limbTest.armed)
    {
        DebugLog(std::string("[LIMB] limbtest ") + what + " uid=" + S((long long)uid) + " refused: one request is already waiting for the safe point");
        return "error limbtest: one request is already waiting";
    }
    s_limbTest.kind = kind;
    s_limbTest.uid = uid;
    s_limbTest.limb = limb;
    s_limbTest.level = (kind == cooplimb::kLimbTestFit) ? level : -1;
    cooplimb::LimbsWire scratch;
    cooplimb::LimbsClear(&scratch);
    cooplimb::LimbSetSid(&scratch, 0, sid.c_str());
    std::memcpy(s_limbTest.sid, scratch.sid[0], sizeof s_limbTest.sid);
    s_limbTest.armed = true;
    DebugLog(std::string("[LIMB] limbtest ") + what + " uid=" + S((long long)uid) + " " + cooplimb::LimbName((unsigned int)limb)
             + (kind == cooplimb::kLimbTestFit ? " item=" + sid : std::string())
             + (kind == cooplimb::kLimbTestFit && level >= 0 ? " level=" + S((long long)level) : std::string()) + " armed for the safe point");
    return std::string("ok limbtest ") + what + " armed";
}

/* DETOUR-THREAD RULES: amputate runs inside applyDamage, which can run on an AI worker - no allocation, no lock, no log;
   interlocked counters only, printed on the [LIMBS] REPORT line. */
void detour_limbAmputate(void* med, int limb, bool createSeveredItem, const float* force)
{
    const void* who = (med != 0) ? *(void* const*)((const char*)med + kLimbMedOwner) : 0;
    const unsigned int uid = (who != 0) ? FindSpawnedUid(who) : 0;
    bool noteOwn = false;   /* T-1442 step 2: this game's own character (not /god, not the mod's apply onto a copy) */
    if (uid != 0 && !net::IsUidMineAnyThread(uid))
    {
        if (g_limbApplyThread == 0 || g_limbApplyThread != (LONG)::GetCurrentThreadId())
        {
            InterlockedIncrement64(&g_copyAmputateRefused);   /* the owner's STATE brings the stump if the owner lost the limb */
            return;
        }
        InterlockedIncrement64(&g_copyAmputateApplying);
    }
    else if (uid != 0 && GodOn(uid)) { InterlockedIncrement64(&g_godAmputateRefused); return; }   /* T-1205 /god: no lost limbs */
    else { InterlockedIncrement64(&g_copyAmputatePassed); noteOwn = (uid != 0); }
    orig_limbAmputate(med, limb, createSeveredItem, force);
    if (who != 0) coop::StoreNoteHurt(who, coop::kHurtWhyLimb);   /* T-1429 (F2378 step 2): the lost limb marks the record of a squad this game writes that holds it - interlocked off the main thread */
    /* T-1442 step 2: after the original - the new limb state exists only now. Interlocked only (limbevent.h); the main thread's
       LimbEventDrainTick sends the STATE next frame. */
    if (noteOwn) cooplimbev::LimbEvAdd(&g_limbEvNotes, uid);
}

void InstallCopyAmputateGate()
{
    const unsigned long long fn = AddrAbs(kLimbAmputateRva);
    if (kLimbAmputateRva == 0 || fn == 0)
    {
        ErrorLog("[LIMBS] MedicalSystem_amputate is not in this address table - the copy amputation gate is NOT installed");
        return;
    }
    const HookStatus st = AddHook((void*)(uintptr_t)fn, (void*)&detour_limbAmputate, (void**)&orig_limbAmputate);
    DebugLog(std::string("[LIMBS] copy amputation gate: MedicalSystem::amputate AddHook ") + (st == SUCCESS ? "SUCCESS" : "FAILED")
             + " (a copy loses a limb only when its owner's STATE says so)");
}

static void ReportLimbCounters()
{
    DebugLog("[LIMBS] REPORT carried=" + S(g_limbCarried) + " readFault=" + S(g_limbReadFault)
             + " recv[absent,refusedMine,noCopy,deferredRebuild]=" + S(g_limbAbsent) + "," + S(g_limbRefusedMine) + ","
             + S(g_limbNoCopy) + "," + S(g_limbDeferredRebuild)
             + " deferred[carrying,writerChanged]=" + S(g_limbDeferredCarry) + "," + S(g_limbWriterChanged) + " fitFaultKept=" + S(g_limbFitFaultKept)
             + " ownPushed=" + S(g_limbOwnPushed)
             + " event[noted,already,overflow,pushed,unchanged,gone,notSent,noRoad]=" + S((long long)g_limbEvNotes.noted) + ","
             + S((long long)g_limbEvNotes.already) + "," + S((long long)g_limbEvNotes.overflow) + "," + S(g_limbEvPushed) + ","
             + S(g_limbEvUnchanged) + "," + S(g_limbEvGone) + "," + S(g_limbEvNotSent) + "," + S(g_limbEvNoRoad)
             + " applied[amputated,unfitted,fitted]=" + S(g_limbAmputated) + "," + S(g_limbUnfitted) + "," + S(g_limbFitted)
             + " failed[fitUnresolved,fitKnownBad,callFault,noRow,noEffect,itemDestroyFault]=" + S(g_limbFitUnresolved) + ","
             + S(g_limbFitKnownBad) + "," + S(g_limbCallFault) + "," + S(g_limbNoRow) + "," + S(g_limbNoEffect) + "," + S(g_limbItemDestroyFault)
             + " leftAlonePerState[cannotRegrow,noCrushRoad,unnamed]=" + S(g_limbCannotRegrow) + "," + S(g_limbNoCrushRoad) + "," + S(g_limbUnnamed)
             + " safePoint[queued,queueFull,blockedDropped,notBuilt,deadSkip,implausible,forgot]=" + S(g_limbQueued) + "," + S(g_limbQueueFull) + ","
             + S(g_limbDrainBlocked) + "," + S(g_limbNotBuilt) + "," + S(g_limbDeadSkip) + "," + S(g_limbImplausible) + "," + S(g_limbForgot)
             + " fitNotRobot=" + S(g_limbFitNotRobot) + " noEffectKept=" + S(g_limbNoEffectKept) + " qualityRefit=" + S(g_limbQualityRefit) + " limbtestRuns=" + S(g_limbTestRuns)
             + " regrow[done,fault,noRow]=" + S(g_limbRegrown) + "," + S(g_limbRegrowFault) + "," + S(g_limbRegrowNoRow) + " regrowWait=" + S(g_limbRegrowWait)
             + " levelRefit=" + S(g_limbLevelRefit) + " statsRecalc[done,not]=" + S(g_limbStatsRecalc) + "," + S(g_limbStatsRecalcNot)
             + " gate[refused,applying,passed]=" + S((long long)g_copyAmputateRefused) + "," + S((long long)g_copyAmputateApplying) + ","
             + S((long long)g_copyAmputatePassed) + " godRefused=" + S((long long)g_godAmputateRefused));
}

static void ReportClothSweepCounters();   /* T-1570: below, beside the clothing sweep */
void ReportClothingCounters()
{
    SW_DEVLOG("[DEADLOOK] REPORT captured=" + S(g_c.captured)
             + " itemsCaptured=" + S(g_c.itemsCaptured)
             + " applied=" + S(g_c.applied)
             + " itemsCreated=" + S(g_c.itemsCreated)
             + " itemsUnresolved=" + S(g_c.itemsUnresolved)
             + " itemsAddFailed=" + S(g_c.itemsAddFailed)
             + " addPlacedBySection=" + S(g_c.addPlacedBySection)   /* copy1 */
             + " addFailedDestroyed=" + S(g_c.addFailedDestroyed)
             + " addSectionFault=" + S(g_c.addSectionFault)
             + " addEnabledForAdd=" + S(g_c.addEnabledForAdd) + " addDestroyRefused=" + S(g_c.addDestroyRefused)   /* copy2 */
             + " addDestroyFault=" + S(g_c.addDestroyFault) + " addEnabledRestoreFault=" + S(g_c.addEnabledRestoreFault)
             + " addPlacedEngineRoute=" + S(g_c.addPlacedEngineRoute) + " addEngineRouteNoCell=" + S(g_c.addEngineRouteNoCell)   /* copy3 */
             + " noContainer=" + S(g_c.noContainer)
             + " details[read,readFault,written,writeFault,absent,bad]=" + S(g_c.detailsRead) + "," + S(g_c.detailsReadFault) + ","
             + S(g_c.detailsWritten) + "," + S(g_c.detailsWriteFault) + "," + S(g_c.detailsAbsent) + "," + S(g_c.detailsBad)
             + " bagRows[captured,applied,relocated,lost]=" + S(g_bagRowsCaptured) + "," + S(g_bagRowsApplied) + ","   /* bag23 part 1 */
             + S(g_bagRowsRelocated) + "," + S(g_bagRowsLost)
             + " bagPacksRefused=" + S(g_bagPacksRefused) + " bagKitBad=" + S(g_bagKitBad) + " bagKitEncodeRefused=" + S(g_bagKitEncodeRefused)
             + " kit[exact,relocated,lost]=" + S(g_c.kitPlacedExact) + "," + S(g_c.kitRelocated) + "," + S(g_c.kitLost)   /* kit2 */
             + " kitCells[absent,bad,encodeRefused]=" + S(g_kitCellsAbsent) + "," + S(g_kitCellsBad) + "," + S(g_kitCellsEncodeRefused)
             + " kitDelta[kept,changedInPlace,moved,removed,added,notKeptMark,packsRefilled,removeFault]=" + S(g_kdKept) + ","   /* T-1449 fix */
             + S(g_kdChangedInPlace) + "," + S(g_kdMoved) + "," + S(g_kdRemoved) + "," + S(g_kdAdded) + "," + S(g_kdNotKeptMark) + ","
             + S(g_kdPacksRefilled) + "," + S(g_kdRemoveFault)
             + " kitSameSlot[changes,lines]=" + S(g_kdSameSlot) + "," + S(g_kdSameSlotLines));   /* review fold 1 */
    ReportLimbCounters();   /* LIMBS: its own [LIMBS] REPORT line */
    ReportClothSweepCounters();   /* T-1570: the clothing sweep's [MODS] REPORT line */
}

/* ---- T-1570 (owner decision 2027, design D; F2422 / F2426): THE CLOTHING SWEEP ----
   Every loaded record's 'clothing' list, once each time the game's data has loaded: an entry the dressing code 0x580390 would look up
   (first number not 0, weight above 0) whose name the engine's own lookup does not find gets the engine's skip - its first number set
   to 0 - and one [MODS] line. The lookup is the engine's (0x6BEE10): the entry's kept pointer when set, else the game data container's
   lookup by name (GdcGetData on GameWorld+0x20, the container 0x6BEE10 is handed). The change is in memory only. */
static unsigned long long kCsGdcGetData = 0; static coop::AddrReg kCsGdcGetData_reg("GdcGetData", &kCsGdcGetData);   /* Steam_1.0.65 0x6BD190 / 1.0.68 0x6BD4E0 */
typedef void* (*CsGetDataFn)(void* container, const std::string* sid);
static long long g_csPasses = 0, g_csClearedTotal = 0, g_csLookupFaults = 0, g_csKnownZeroTotal = 0;
static volatile LONGLONG g_csSaveRestored = 0, g_csOwnPutRestored = 0;   /* added on save threads (InterlockedExchangeAdd64) */
/* (record string id, entry name) -> the entry's first number before it was cleared: put back for the length of every engine save of a
   container (GameDataContainer::save writes each record's reference lists with all three numbers, 1.0.65 decomp_6bd220.txt:166-213), so
   no save holds the clear. Written by the sweep (the load, main thread); read by the saves, which run on worker threads too - every
   access holds g_csLock, and only for the lookup or the copy (never across an engine call). Never emptied: a load that does not read
   a record again finds it already 0, and the value kept is the first sweep's (clothsweep::KeepFirst). */
static clothsweep::Kept g_csCleared;
struct CsLockInit { CRITICAL_SECTION cs; CsLockInit() { ::InitializeCriticalSection(&cs); } };
static CsLockInit g_csLock;
struct CsHold { CsHold() { ::EnterCriticalSection(&g_csLock.cs); } ~CsHold() { ::LeaveCriticalSection(&g_csLock.cs); } };
/* the engine's lookup, guarded: 1 = found, 0 = not found, -1 = it faulted */
static int CsLookupPod(uintptr_t fn, void* container, const std::string* sid)
{
    __try { return ((CsGetDataFn)fn)(container, sid) != 0 ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
void ClothingSweepAfterData()
{
    GameWorld* w = coop::GameWorldPtr();
    const uintptr_t fn = (uintptr_t)coop::AddrAbs(kCsGdcGetData);
    ++g_csPasses;
    if (w == 0 || fn == 0)
    {
        ErrorLog("[MODS] clothing sweep " + S(g_csPasses) + " NOT run: " + (w == 0 ? "no game world" : "GdcGetData is not in the address table")
                 + " - a clothing entry naming an item that is not loaded can still crash the making of a character");
        return;
    }
    void* container = (void*)&w->gamedata;
    clothsweep::Counts c;
    typedef GameHashMap<std::string, Ogre::vector<GameDataReference>::type>::type Lists;
    const GameHashMap<int, ::GameData*>::type& all = w->gamedata.allRecords();
    for (GameHashMap<int, ::GameData*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        ::GameData* gd = it->second;
        ++c.records;
        if (gd == 0) { ++c.badRecords; continue; }
        Lists::iterator li = gd->referenceLists.find(clothsweep::kClothingList);
        if (li == gd->referenceLists.end()) continue;
        ++c.lists;
        Ogre::vector<GameDataReference>::type& list = li->second;
        if (list.size() > clothsweep::kListMax) { ++c.badRecords; continue; }
        for (size_t i = 0; i < list.size(); ++i)
        {
            GameDataReference& e = list[i];
            int found = 1;
            if (e.values.value[0] != 0 && e.values.value[1] > 0 && e.ptr == 0)
            {
                found = CsLookupPod(fn, container, &e.sid);
                if (found < 0)
                {   /* the lookup faulted: the entry is left as it is (nothing is known about it) */
                    ++g_csLookupFaults;
                    if (g_csLookupFaults <= 5) ErrorLog("[MODS] clothing sweep: the game's lookup FAULTED for '" + e.sid + "' in '" + gd->stringID + "' - left as it is");
                    found = 1;
                }
            }
            const int v = clothsweep::EntryDecide(e.values.value[0], e.values.value[1], found != 0);
            clothsweep::CountVerdict(&c, v);
            if (v == clothsweep::kEntrySkipZero)
            {
                CsHold h;
                if (g_csCleared.count(std::make_pair(gd->stringID, e.sid)) != 0) ++c.knownZero;
            }
            if (v != clothsweep::kEntryClear) continue;
            { CsHold h; clothsweep::KeepFirst(&g_csCleared, gd->stringID, e.sid, e.values.value[0]); }
            e.values.value[0] = 0;   /* the engine's own skip (0x580390) */
            if (clothsweep::ClearedLineDue(c.cleared)) DebugLog(clothsweep::ClearedLine(gd->stringID, e.sid));
        }
    }
    g_csClearedTotal += c.cleared;
    g_csKnownZeroTotal += c.knownZero;
    DebugLog(clothsweep::SummaryLine(c, g_csPasses));
}
/* AROUND EVERY ENGINE SAVE OF A CONTAINER (store.cpp GdcSaveClothKept): each cleared entry in that container - the record by its string
   id, so a copy of a cleared record is found too - gets its first number back before the save and 0 again after it. */
void ClothingSaveBegin(void* container, std::vector<void*>* put)
{
    put->clear();
    if (container == 0) return;
    clothsweep::Kept kept;
    { CsHold h; if (g_csCleared.empty()) return; kept = g_csCleared; }   /* the copy under the lock; the walk and the save without it */
    typedef GameHashMap<std::string, Ogre::vector<GameDataReference>::type>::type Lists;
    const GameHashMap<int, ::GameData*>::type& all = ((::GameDataContainer*)container)->allRecords();
    for (GameHashMap<int, ::GameData*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        ::GameData* gd = it->second;
        if (gd == 0) continue;
        Lists::iterator li = gd->referenceLists.find(clothsweep::kClothingList);
        if (li == gd->referenceLists.end() || li->second.size() > clothsweep::kListMax) continue;
        for (size_t i = 0; i < li->second.size(); ++i)
        {
            GameDataReference& e = li->second[i];
            if (e.values.value[0] != 0) continue;
            clothsweep::Kept::const_iterator k = kept.find(std::make_pair(gd->stringID, e.sid));
            if (k == kept.end()) continue;
            e.values.value[0] = k->second;
            put->push_back((void*)&e);
        }
    }
    if (!put->empty()) ::InterlockedExchangeAdd64(&g_csSaveRestored, (LONGLONG)put->size());
}
void ClothingSaveEnd(const std::vector<void*>& put)
{
    for (size_t i = 0; i < put.size(); ++i) ((GameDataReference*)put[i])->values.value[0] = 0;
}
/* THE MOD'S OWN RECORD WRITER (store.cpp OwnPutRefs): the first number to write for a 'clothing' entry whose live first number is
   `live` - the kept original when it is 0 and (record, entry) is a kept clear (clothsweep::OwnPutFirst). The two names are copied out
   of engine memory by the caller; the lock is held for the lookup only. */
int ClothingOwnPutFirst(const char* rec, size_t recLen, const char* entry, size_t entryLen, int live)
{
    if (live != 0) return live;
    const std::pair<std::string, std::string> key(std::string(rec, recLen), std::string(entry, entryLen));
    int known = 0, kept = 0;
    {
        CsHold h;
        clothsweep::Kept::const_iterator k = g_csCleared.find(key);
        if (k != g_csCleared.end()) { known = 1; kept = k->second; }
    }
    const int first = clothsweep::OwnPutFirst(live, known, kept);
    if (first != live) ::InterlockedIncrement64(&g_csOwnPutRestored);
    return first;
}
/* the sweep's REPORT tag (ReportClothingCounters) */
static void ReportClothSweepCounters()
{
    DebugLog("[MODS] REPORT clothSweep[passes,cleared,knownZero,lookupFaults,saveRestored,ownPutRestored]=" + S(g_csPasses) + "," + S(g_csClearedTotal)
             + "," + S(g_csKnownZeroTotal) + "," + S(g_csLookupFaults) + "," + S((long long)::InterlockedCompareExchange64(&g_csSaveRestored, 0, 0))
             + "," + S((long long)::InterlockedCompareExchange64(&g_csOwnPutRestored, 0, 0)));
}

} // namespace coop

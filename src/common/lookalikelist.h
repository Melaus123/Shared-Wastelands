// lookalikelist.h - THE WORLD'S LOOK-ALIKE LIST (T-1096, owner 1234 e). Shared by the plugin, the world server and the offline suite.
//
// A named (unique) character imported from single player plays as a look-alike copy: a CHARACTER record made at run time from the
// original's template under the id spimport::CopySid ('<original id>~i<slot>'). The record lives only in the running game, so every
// game of the world must make it again before any character built from it. The world server keeps the list of the world's copy ids
// (lookalike_list.txt in the world's folder) and hands it to every game inside the WELCOME's opening push, ahead of the CLOCK the
// world-load gate waits for, so a game has the whole list before its world load reads a squad file. The importing game sends each new
// copy id up the moment it makes the copy; the server keeps it and sends it on to every other game, which makes the copy then.
//
// LOOKALIKE (90), world-server protocol 130:
//   up   ADD  {u32 op = 2, u32 count, count x (u32 len, bytes)} - copy ids this game made (1..kMaxIds)
//   down LIST {u32 op = 1, u32 count, ...} - the world's whole list (0..kMaxIds); further ids of a long list follow as ADD
//   down ADD  - ids another game made
// Every id is a copy id (spimport::IsCopySid: an import copy, or since T-1021 / protocol 166 a race look-alike) of at most spimport::kCopySidMax bytes; a message with any other is malformed whole.
#pragma once
#include <string>
#include <vector>
#include <cstring>
#include "spimport.h"

namespace lalist {

const unsigned kMsgLookalike = 90;
const unsigned kProtocol = 232;          /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries LOOKALIKE */


const unsigned kOpList = 1, kOpAdd = 2;
const unsigned kMaxIds = 256;            /* ids in one message; a longer list goes as one LIST and then ADD messages */
const char* const kListFile = "lookalike_list.txt";   /* the world server's file, in the world's folder */

inline bool IdOk(const std::string& id) { return !id.empty() && id.size() <= (size_t)spimport::kCopySidMax && spimport::IsCopySid(id); }
inline void PutU32(std::vector<char>* b, unsigned v) { char c[4]; std::memcpy(c, &v, 4); b->insert(b->end(), c, c + 4); }

inline bool Encode(std::vector<char>* out, unsigned op, const std::vector<std::string>& ids)
{
    if (out == 0 || (op != kOpList && op != kOpAdd) || ids.size() > kMaxIds || (op == kOpAdd && ids.empty())) return false;
    std::vector<char> b;
    PutU32(&b, op); PutU32(&b, (unsigned)ids.size());
    for (size_t i = 0; i < ids.size(); ++i)
    {
        if (!IdOk(ids[i])) return false;
        PutU32(&b, (unsigned)ids[i].size()); b.insert(b.end(), ids[i].begin(), ids[i].end());
    }
    out->swap(b);
    return true;
}
// 1 = decoded (every id a copy id, nothing trailing), 0 = malformed (nothing is taken from it)
inline int Decode(const char* p, size_t n, unsigned* op, std::vector<std::string>* ids)
{
    if (op == 0 || ids == 0) return 0;
    *op = 0; ids->clear();
    if (p == 0 || n < 8) return 0;
    unsigned o = 0, count = 0; std::memcpy(&o, p, 4); std::memcpy(&count, p + 4, 4);
    if ((o != kOpList && o != kOpAdd) || count > kMaxIds || (o == kOpAdd && count == 0)) return 0;
    size_t at = 8;
    std::vector<std::string> v;
    for (unsigned i = 0; i < count; ++i)
    {
        if (n - at < 4) return 0;
        unsigned len = 0; std::memcpy(&len, p + at, 4); at += 4;
        if (len == 0 || (size_t)len > (size_t)spimport::kCopySidMax || n - at < (size_t)len) return 0;
        const std::string id(p + at, len); at += len;
        if (!IdOk(id)) return 0;
        v.push_back(id);
    }
    if (at != n) return 0;
    *op = o; ids->swap(v);
    return 1;
}

// the server's file: one line each, '<copy id><TAB><original id>'
inline std::string Line(const std::string& copySid) { return copySid + "\t" + spimport::OrigOfCopySid(copySid) + "\n"; }
// the copy ids a file names: a line's first field when it is a copy id and its second field (if any) is that copy's original; each once
inline std::vector<std::string> ParseFile(const std::string& text)
{
    std::vector<std::string> out;
    size_t at = 0;
    while (at < text.size())
    {
        size_t e = text.find('\n', at); if (e == std::string::npos) e = text.size();
        std::string line = text.substr(at, e - at); at = e + 1;
        if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
        const size_t t = line.find('\t');
        const std::string c = line.substr(0, t);
        if (!IdOk(c)) continue;
        if (t != std::string::npos && line.substr(t + 1) != spimport::OrigOfCopySid(c)) continue;
        bool dup = false;
        for (size_t i = 0; i < out.size() && !dup; ++i) if (out[i] == c) dup = true;
        if (!dup) out.push_back(c);
    }
    return out;
}

inline bool Has(const std::vector<std::string>& v, const std::string& s) { for (size_t i = 0; i < v.size(); ++i) if (v[i] == s) return true; return false; }

// THE GAME'S BOOK: the list of ONE world (the WELCOME's world id), and the ids this game made that the world server has not been sent
struct Book { std::string world; std::vector<std::string> ids; std::vector<std::string> unsent; };
// the link's world: a book of another world (its ids and its unsent ids) is dropped. 1 = dropped.
inline int BookWorld(Book* b, const std::string& world)
{
    if (b == 0 || b->world == world) return 0;
    b->world = world; b->ids.clear(); b->unsent.clear();
    return 1;
}
// the world server's whole list replaces the book's; this game's unsent ids stay in it and are returned, to be sent now
inline std::vector<std::string> BookList(Book* b, const std::vector<std::string>& in)
{
    std::vector<std::string> keep;
    if (b == 0) return keep;
    std::vector<std::string> v;
    for (size_t i = 0; i < in.size(); ++i) if (IdOk(in[i]) && !Has(v, in[i])) v.push_back(in[i]);
    for (size_t i = 0; i < b->unsent.size(); ++i) { if (!Has(v, b->unsent[i])) v.push_back(b->unsent[i]); keep.push_back(b->unsent[i]); }
    b->ids.swap(v);
    return keep;
}
// one id into the book (sent = the world server has it or it came from there). 1 = new to the book, 0 = already there, -1 = not a copy id
inline int BookAdd(Book* b, const std::string& id, bool sent)
{
    if (b == 0 || !IdOk(id)) return -1;
    if (!sent && !Has(b->unsent, id)) b->unsent.push_back(id);
    if (Has(b->ids, id)) return 0;
    b->ids.push_back(id);
    return 1;
}
inline void BookSent(Book* b, const std::string& id)
{
    if (b == 0) return;
    for (size_t i = 0; i < b->unsent.size(); ++i) if (b->unsent[i] == id) { b->unsent.erase(b->unsent.begin() + i); return; }
}

// THE PRE-MAKE at the top of a world load: the ids to make now - the book's, when it is the world the link is to (none with no link world)
inline std::vector<std::string> PreMakeIds(const Book& b, const std::string& linkWorld)
{
    std::vector<std::string> out;
    if (linkWorld.empty() || b.world != linkWorld) return out;
    for (size_t i = 0; i < b.ids.size(); ++i) if (IdOk(b.ids[i]) && !Has(out, b.ids[i])) out.push_back(b.ids[i]);
    return out;
}

// THE BACKUP at a squad member's build (the engine's 0x36F570): a member whose template record is missing and whose template id is a
// copy id -> on the main thread the copy is made and the build goes on with it; off the main thread (the record table has no lock) the
// member is left out (the engine itself would swap in its placeholder record 136-gamedata.quack, decomp_36f570.txt:40-52, and
// build it on that - not this character). Anything else -> built as it is.
enum BuildStep { kBuildAsIs = 0, kBuildMake = 1, kBuildLeaveOut = 2 };
inline int BuildStepFor(bool haveRecord, bool copyId, bool onMain)
{
    if (haveRecord || !copyId) return kBuildAsIs;
    return onMain ? kBuildMake : kBuildLeaveOut;
}

// THE MEMBERS LEFT OUT of their build (kBuildLeaveOut): each copy id with the squad its member belongs to (0 = not readable), until a
// build of that copy succeeds. Fixed size and no allocation: it is filled under a spin lock on any thread. Emptied at every world load
// (a member or a squad address of the last world is not this one's). An id that does not fit, or one more than kLeftCap, is an
// overflow: its member is not known, so it counts as one until the list is emptied.
const int kLeftCap = 64, kLeftIdMax = 96;
struct LeftList { char id[kLeftCap][kLeftIdMax]; const void* squad[kLeftCap]; int said[kLeftCap]; int n; int over; };
inline void LeftClear(LeftList* l) { if (l != 0) { l->n = 0; l->over = 0; } }
// 1 = added, 0 = already there (a squad not known before is taken now), -1 = an overflow (counted in over)
inline int LeftAdd(LeftList* l, const char* id, const void* squad)
{
    if (l == 0 || id == 0) return -1;
    const size_t len = std::strlen(id);
    if (len == 0 || len >= (size_t)kLeftIdMax) { ++l->over; return -1; }
    for (int i = 0; i < l->n; ++i)
        if (std::strcmp(l->id[i], id) == 0) { if (l->squad[i] == 0) l->squad[i] = squad; return 0; }
    if (l->n >= kLeftCap) { ++l->over; return -1; }
    std::memcpy(l->id[l->n], id, len + 1); l->squad[l->n] = squad; l->said[l->n] = 0; ++l->n;
    return 1;
}
// 1 = the id was on the list and is taken off (its member is built now)
inline int LeftBuilt(LeftList* l, const char* id)
{
    if (l == 0 || id == 0) return 0;
    for (int i = 0; i < l->n; ++i)
    {
        if (std::strcmp(l->id[i], id) != 0) continue;
        --l->n;
        if (i != l->n) { std::memcpy(l->id[i], l->id[l->n], kLeftIdMax); l->squad[i] = l->squad[l->n]; l->said[i] = l->said[l->n]; }
        return 1;
    }
    return 0;
}
// members left out and not built again (any squad), an overflow as one
inline int LeftCount(const LeftList& l) { return l.n + (l.over > 0 ? 1 : 0); }
// THE IMPORT'S SHARE (ImportHeld's leftOut): the members of the squads `imported` says the import read in, a member whose squad could
// not be read, and an overflow as one - never a member of another game's squad
template <class IsImported> inline int LeftInImport(const LeftList& l, const IsImported& imported)
{
    int k = l.over > 0 ? 1 : 0;
    for (int i = 0; i < l.n; ++i) if (l.squad[i] == 0 || imported(l.squad[i])) ++k;
    return k;
}

// THE IMPORT'S SAVE HOLD, on the fact: held while a character of the imported squads is still on a named template (namedLeft > 0; -1 =
// the squads could not be read), a copy member of the imported squads is left out and not yet built again (leftOut > 0, LeftInImport), or a copy id this game made has not
// been sent to the world server (unsent > 0 - the world must have the id before any record naming it). Decided again each tick.
inline bool ImportHeld(int namedLeft, int leftOut, int unsent) { return namedLeft != 0 || leftOut > 0 || unsent > 0; }

}  // namespace lalist

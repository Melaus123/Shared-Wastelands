#pragma once
/* T-1084 step 5 (owner decision 1158 a): ONE GAME WRITES EACH SQUAD'S RECORD - THE WORLD SERVER'S PER-SQUAD WRITER REGISTER.
   Pure rules only; the world server (store_main.cpp) and the game (store.cpp) do the reading and the acting.

   THE REGISTER: per squad world id (a group id "<faction>_<n>", not a zone / ground / box / piece / shop record) the world server keeps
   the WRITER - the player slot of the game whose writes it takes - and a GENERATION that rises by one at every registration. Both are
   stamped from the sending connection's slot, never read from a message, and they ride on the record's index line as field 17
   ("<slot>.<gen>", storemeta.h) so a restart of the world server keeps them. A line without field 17 (any line written before step 5)
   reads as unregistered. Beside it, in the world server's memory only, two marks per squad:
     released - the writer's game said its engine put the squad away (SQUAD_RELEASE), or the writer's own plain or discard delete was
                taken (DeleteReleases: its game no longer has the squad): it runs none of the squad's people now. A
                registration read back after a world-server restart counts as released until its writer writes it or takes it again;
                so does every squad registered to a game whose link closed (a crash or a quit sends no release).
     keeper   - the writer registered for a SLEEPING squad (a take that says "I keep it asleep", or the holder's own position note):
                it runs none of the people, it only stands for the squad's area.

   WHO RUNS THE PEOPLE DECIDES, NEVER SILENCE. A running squad writes only when something changed (a wake with no change sends nothing),
   so a writer's quiet says nothing. The writer is AWAY (WriterAway) only on an event: its game has left the world, it RELEASED the squad,
   or it is a keeper that no longer stands for the squad's area (another game holds it now).

   THE RULES (Judge), decided at the moment of the write against the world server's own area table:
     unregistered     - a full write is taken and its sender registered (the first write, or a re-push after the world server lost its
                        data); a delete is taken; a take registers its sender; a position note obeys the position rule below.
     the writer       - every write and delete of the registered writer is taken, wherever the squad now stands (a squad walking into
                        another game's area stays with the game running its people). Its full write, or its take as the runner, clears
                        its released mark (it runs the squad again). A RELEASED writer's plain delete (a DELETED_BITS number is one) is
                        HELD while another live game has the squad's area loaded - that game may run the squad now - and judged again
                        when that changes (HeldDeleteStep): applied, or refused when another game has taken the squad meanwhile.
     a take           - SQUAD_TAKE says why: RUNS (the sender runs a strict majority of the squad's living people - sent at each wake of
                        the squad in that game, and when the world server says a refusal may be answered differently now) or KEEP (a
                        sleeping squad nobody here runs, in an area the sender holds, or the off-screen authority's where nobody holds).
                        RUNS is taken when the writer is away or is only a keeper; KEEP when the writer is away and the sender stands
                        for the area. Both carry the generation the game last learned (0 = none); it is not judged - a game learns a
                        generation only from answers to its own messages, so it is out of date after every hand-over, and the live rule
                        above decides every take.
     the ask          - a take that asks 'am I still the registered writer?': yes to the registered writer, refused to any other game.
     about to run     - a KEEP take or an ask can carry the mark kWillRun: the sender has the squad awake with people it runs as soon as
                        it is told yes. It is judged as the plain take is, but a yes counts the sender as running the squad from that
                        moment, as its RUNS take does: another game's later take is refused and every game is told. It ends as a running
                        writer's does: a release, its delete, its link closing. A game runs a squad's people only under such a yes or a RUNS
                        take's; a person listed in ANOTHER squad's record (caged, or split off at a wake) still takes his number under
                        a plain yes, for no copy of that squad stands here to let it go again.
     another game's full write or delete - taken over when the writer is away or is only a keeper (the roads that send them ask the
                        game's own rules first: they write a squad whose people that game runs).
     position notes   - the off-screen authority's sleeping-position notes are taken only while nobody holds the area of the squad's
                        stored position (or from the registered writer itself); the holder's own note takes a squad whose writer is
                        away (as its keeper). A note never registers anybody otherwise.
     anything else    - refused, with a SQUAD_WRITER reply to the sender; the world server remembers who it refused, and when the
                        writer releases the squad (SQUAD_RELEASE, or its own plain or discard delete taken) or its game leaves it tells
                        each of them (ASK_AGAIN) - the refused game drops its
                        refusal and answers with a take when it runs or keeps the squad (its later writes are judged here).

   THE WIRE, on the world-server link, protocol 122 (store_main.cpp's enum; store.cpp kStoreMsgSquad*):
     84 SQUAD_TAKE    up   {u32 len, id bytes, u32 seenGen, u8 basis} - basis 1 RUNS, 2 KEEP, 3 the ask; 2 and 3 also with bit 16 (kWillRun).
     85 SQUAD_WRITER  down {u32 len, id bytes, u8 verdict, u8 kind, i32 writerSlot, u32 gen, u64 seq} - the answer to a TAKE (taken or refused),
                      to every refused RECORD / RECORD_GONE / DELETED_BITS number of a squad record, and ASK_AGAIN (verdict 20, kind
                      RELEASE) to each game refused since the writer released the squad or left. After a refusal of a write the world
                      server sends its stored record of that id, so the refused game's rolled-back copy is the world's version. seq (protocol
                      214): on a grant, the world server's current version of the record (0 on every other answer) - the granted game holds
                      its writes of the squad until it has that version (GrantHoldStarts, below).
     86 SQUAD_RELEASE up   {u32 len, id bytes} - "my engine put this squad away; I run none of its people now". Sent after the squad's
                      sleep write on the same ordered channel, when this game's heartbeat finds another game running a strict majority
                      of the squad's living people where this game ran them, and after a re-pushed record of a squad this game does not
                      run; taken only from the registered writer. */
#include <string>
#include <vector>
#include <map>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstddef>

namespace sqwreg {

const unsigned kProtocol = 232u;          /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries SQUAD_TAKE, SQUAD_WRITER (its answers and its writer notes) and SQUAD_RELEASE (146: its id "*" is the re-claim batch's end mark, T-1269) */




const unsigned kMsgSquadTake = 84u;
const unsigned kMsgSquadWriter = 85u;
const unsigned kMsgSquadRelease = 86u;
const size_t kIdMax = 256;                /* a world id longer than this is not one */

/* what is being written */
enum { kKindFull = 0, kKindPosition = 1, kKindDelete = 2, kKindDiscard = 3, kKindTake = 4, kKindRelease = 5 };
/* a take's reason */
enum { kBasisNone = 0, kBasisRuns = 1, kBasisKeep = 2, kBasisAsk = 3 };   /* kBasisAsk: 'am I still the registered writer?' - answered, never a take-over (Judge) */
/* the mark a KEEP take or an ask carries when its sender has the squad awake with people it runs as soon as it is told yes */
const int kWillRun = 0x10;
/* the rule a take is judged by: its basis without the mark */
inline int BasisRule(int basis) { return basis & ~kWillRun; }
/* 1 = a yes to this take makes its sender the game running the squad: a RUNS take, or a KEEP take or an ask with the mark */
inline int BasisRuns(int basis) { return (basis == kBasisRuns || basis == (kBasisKeep | kWillRun) || basis == (kBasisAsk | kWillRun)) ? 1 : 0; }
/* the basis as sent: the mark goes on a KEEP take or an ask of a game about to run the squad's people (willRun: WillRun) */
inline int TakeBasisWire(int basis, int willRun) { return (willRun != 0 && (basis == kBasisKeep || basis == kBasisAsk)) ? (basis | kWillRun) : basis; }
/* the verdicts: 1-4 take the write, 10-12 refuse it; 20 is the ask-again note (neither) */
enum { kSwTaken = 1, kSwWriter = 2, kSwTakeover = 3, kSwNoHolderPos = 4,
       kSwRefuseNotWriter = 10, kSwRefuseOldGen = 11, kSwRefusePos = 12, kSwHoldDelete = 13, kSwAskAgain = 20 };   /* 11: no longer judged, the value kept on the wire; 13: kept by the world server, never sent */
inline int Takes(int v) { return (v >= kSwTaken && v <= kSwNoHolderPos) ? 1 : 0; }
inline int IsRefusal(int v) { return (v >= kSwRefuseNotWriter && v <= kSwRefusePos) ? 1 : 0; }
inline const char* VerdictName(int v)
{
    switch (v)
    {
        case kSwTaken: return "taken (unregistered)";
        case kSwWriter: return "the registered writer";
        case kSwTakeover: return "take-over";
        case kSwNoHolderPos: return "position note while nobody holds the area";
        case kSwRefuseNotWriter: return "REFUSED - another game is the registered writer and it still runs the squad (or this game neither runs nor keeps it)";
        case kSwRefuseOldGen: return "REFUSED - the take named an older generation than the registered one";
        case kSwRefusePos: return "REFUSED - a position note for a squad whose area a game holds";
        case kSwHoldDelete: return "HELD - a released writer's delete while another live game has the area loaded, or another game's delete of a squad whose live keeper holds its area (judged again when that changes)";
        case kSwAskAgain: return "ASK AGAIN - the writer released the squad or left the world";
        case 21: return "NOTE - this game runs the squad now";
        case 22: return "NOTE - this game runs the squad no more";
        case 23: return "NOTE - this game left the world";
        case 24: return "NOTE - the end of the list after the WELCOME";
        default: return "?";
    }
}
inline const char* KindName(int k)
{
    switch (k)
    {
        case kKindFull: return "record";
        case kKindPosition: return "position note";
        case kKindDelete: return "delete";
        case kKindDiscard: return "discard delete";
        case kKindTake: return "take-over";
        case kKindRelease: return "release";
        case 6: return "writer note";
        default: return "?";
    }
}

/* one squad's registration: slot -1 = unregistered */
struct WriterRow { int slot; unsigned gen; WriterRow() : slot(-1), gen(0u) {} };

/* the inputs, all read by the world server at the moment of the decision */
struct JudgeIn
{
    int kind;              /* kKind* */
    int basis;             /* a TAKE's kBasis* */
    int sender;            /* the sender's player slot (from its connection, or from its player id for a held message); -1 unknown */
    int senderAuthority;   /* 1 = the sender is the off-screen authority */
    int registered;        /* 1 = the squad has a registered writer */
    int writer;            /* its slot */
    unsigned storedGen;    /* its generation */
    unsigned seenGen;      /* a TAKE's generation: the one the sender last saw (0 = none); carried, not judged */
    int holder;            /* the holder of the area of the squad's stored position (the write's own position when nothing is stored); -1 nobody */
    int holderLive;        /* 1 = a game with the holder's slot is connected (a claim lingering after its game left, or restored after a world-server restart, is nobody's) */
    int senderLoadedHere;  /* 1 = the sender's latest area report lists that area */
    int writerLive;        /* 1 = a game with the writer's slot is connected */
    int writerReleased;    /* 1 = the writer released the squad (SQUAD_RELEASE), or the registration was read back at a restart and not renewed */
    int writerKeeper;      /* 1 = the writer registered for a sleeping squad (it runs none of the people) */
    int writerAuthority;   /* 1 = the writer's game is the off-screen authority */
    int writerLoadedHere;  /* 1 = the writer has reported that area loaded within the area grace */
    int otherLoadedHere;   /* 1 = a live game other than the sender lists that area in its latest area report (read for a delete only) */
    JudgeIn() : kind(kKindFull), basis(kBasisNone), sender(-1), senderAuthority(0), registered(0), writer(-1), storedGen(0u), seenGen(0u), holder(-1), holderLive(1),
                senderLoadedHere(0), writerLive(0), writerReleased(0), writerKeeper(0), writerAuthority(0), writerLoadedHere(0), otherLoadedHere(0) {}
};

/* the holder that counts: a holder whose game is not connected is nobody */
inline int LiveHolder(const JudgeIn& in) { return (in.holder >= 0 && in.holderLive != 0) ? in.holder : -1; }
/* the sender stands for the area: it is its live holder, or no live game holds it and the sender has it loaded */
inline int SenderMayHold(const JudgeIn& in)
{
    if (in.sender < 0) return 0;
    const int h = LiveHolder(in);
    if (h >= 0) return h == in.sender ? 1 : 0;
    return in.senderLoadedHere != 0 ? 1 : 0;
}
/* the sender may keep a sleeping squad there: it stands for the area, or nobody live holds it and the sender is the off-screen authority */
inline int SenderMayKeep(const JudgeIn& in)
{
    if (SenderMayHold(in) != 0) return 1;
    return (in.sender >= 0 && LiveHolder(in) < 0 && in.senderAuthority != 0) ? 1 : 0;
}
/* a keeper writer still stands for the squad's area: it is the live holder, or nobody live holds it and it is the authority or has it loaded */
inline int WriterStandsForArea(const JudgeIn& in)
{
    const int h = LiveHolder(in);
    if (h >= 0) return h == in.writer ? 1 : 0;
    return (in.writerAuthority != 0 || in.writerLoadedHere != 0) ? 1 : 0;
}
/* the writer is away from the squad - only on an event, never on silence: its game has left; it released the squad; or it is a keeper
   that no longer stands for the squad's area */
inline int WriterAway(const JudgeIn& in)
{
    if (in.writerLive == 0) return 1;
    if (in.writerReleased != 0) return 1;
    return (in.writerKeeper != 0 && WriterStandsForArea(in) == 0) ? 1 : 0;
}
/* the writer runs none of the squad's people now: away, or only its keeper - a game that runs them (a full write, a RUNS take) takes over */
inline int WriterRunsNone(const JudgeIn& in) { return (WriterAway(in) != 0 || in.writerKeeper != 0) ? 1 : 0; }
/* T-850 fold 2 (T2217): another game's plain or discard delete of a squad whose registered writer is its KEEPER, live, not released and the
   live holder of the squad's area (so the sender does not hold it). The keeper stands for the squad there: its sleeping record, or people
   it is about to run whose RUNS take has not landed. Another game's copy emptied beside them is no end of the squad, so the delete is HELD
   (kSwHoldDelete, the held-delete list), not taken over: applied once the keeper lets the squad go (its release, its link closing, the
   area passing to another game) or once the sender is the writer; refused when the record is written again meanwhile (KeeperHeldStep). */
inline int KeeperHoldsDelete(const JudgeIn& in)
{
    if (in.kind != kKindDelete && in.kind != kKindDiscard) return 0;
    if (in.sender < 0 || in.registered == 0 || in.sender == in.writer) return 0;
    if (in.writerKeeper == 0 || WriterAway(in) != 0) return 0;
    const int h = LiveHolder(in);
    return (h >= 0 && h == in.writer) ? 1 : 0;
}
inline int Judge(const JudgeIn& in);   /* below */
/* T-1552 fold: WOULD THE WORLD SERVER TAKE THIS GAME'S POSITION-ONLY NOTE - Judge's own position rule run on this game's view of the
   squad. regView: kViewRegistered (writer = the registered writer's slot - this game's own under its grant), kViewUnregistered (the world
   server answered that nothing is registered), kViewRegUnknown. holderKnown 0 = the area map has no fresh answer (-1 then means unknown,
   not nobody). Whatever is unknown is tried every way it could be (registered to another game / unregistered; no holder / this game /
   another game) and the note goes only when every way is taken; a writer that is another game is taken as live and not away (a
   take-over is never assumed), a named holder as live. 1 = send, 0 = do not. */
const int kViewRegUnknown = 0, kViewRegistered = 1, kViewUnregistered = 2;
/* T-1552 re-check fold: A SQUAD THIS GAME RELEASED AS ITS WRITER. The world server keeps the registration (released) and its position rule
   takes the writer's own note (Judge: sender == writer), so this game still counts as the registered writer for a position note while
   nothing says another game touched the squad since: no other game listed as running it, no refusal of this game's write, and the
   record's owner field still this game's. 1 = the mark holds (view: registered, writer = this game); 0 = it is cleared. */
inline int ReleasedMineHolds(int marked, int otherRuns, int refused, int ownerIsMine)
{
    return (marked != 0 && otherRuns == 0 && refused == 0 && ownerIsMine != 0) ? 1 : 0;
}
inline int GameNoteAccepted(int mySlot, int iAmAuthority, int regView, int writer, int holderKnown, int holder)
{
    if (mySlot < 0) return 0;
    const int other = mySlot + 1;   /* any slot that is not this game's */
    int regs[2], writers[2], nr = 0;
    if (regView == kViewRegistered) { regs[nr] = 1; writers[nr] = writer; ++nr; }
    else if (regView == kViewUnregistered) { regs[nr] = 0; writers[nr] = -1; ++nr; }
    else { regs[nr] = 1; writers[nr] = other; ++nr; regs[nr] = 0; writers[nr] = -1; ++nr; }
    int holders[3], nh = 0;
    if (holderKnown != 0) holders[nh++] = holder < 0 ? -1 : holder;
    else { holders[nh++] = -1; holders[nh++] = mySlot; holders[nh++] = other; }
    for (int r = 0; r < nr; ++r)
        for (int h = 0; h < nh; ++h)
        {
            JudgeIn in;
            in.kind = kKindPosition; in.sender = mySlot; in.senderAuthority = iAmAuthority != 0 ? 1 : 0;
            in.registered = regs[r]; in.writer = writers[r]; in.writerLive = 1;
            in.holder = holders[h]; in.holderLive = 1;
            if (Takes(Judge(in)) == 0) return 0;
        }
    return 1;
}
inline int Judge(const JudgeIn& in)
{
    const int h = LiveHolder(in);
    if (in.kind == kKindPosition)
    {
        if (in.registered != 0 && in.sender >= 0 && in.sender == in.writer) return kSwWriter;
        if (in.registered != 0 && h >= 0 && in.sender == h && WriterAway(in) != 0) return kSwTakeover;   /* the holder's own note, the writer away: it keeps the squad */
        if (h < 0) return (in.senderAuthority != 0 || in.registered == 0) ? kSwNoHolderPos : kSwRefusePos;
        if (in.registered == 0 && in.sender >= 0 && h == in.sender) return kSwTaken;   /* the holder's own note of an unregistered squad */
        return kSwRefusePos;
    }
    if (in.kind == kKindTake)
    {
        const int rule = BasisRule(in.basis);   /* about to run its people or not, a take is judged alike; what a yes does to the marks differs (BasisRuns) */
        if (rule == kBasisAsk) return (in.sender >= 0 && in.registered != 0 && in.sender == in.writer) ? kSwWriter : kSwRefuseNotWriter;   /* the ask: the registered writer is told it still is; any other game is refused - never a take-over, never a keeper */
        if (in.sender < 0 || (rule != kBasisRuns && rule != kBasisKeep)) return kSwRefuseNotWriter;
        if (in.registered != 0 && in.sender == in.writer) return kSwWriter;
        if (rule == kBasisKeep && SenderMayKeep(in) == 0) return kSwRefuseNotWriter;
        if (in.registered == 0) return kSwTakeover;
        if ((rule == kBasisRuns ? WriterRunsNone(in) : WriterAway(in)) == 0) return kSwRefuseNotWriter;
        return kSwTakeover;   /* the take's generation (seenGen) is not judged: the live rule above decides */
    }
    /* a full write, a plain delete (the wipe-out delete is one) or a discard delete */
    if (in.registered == 0) return kSwTaken;
    if (in.sender >= 0 && in.sender == in.writer)
    {   /* a released writer runs none of the people: its plain delete does not end a squad another live game has loaded (that game may run
           it now, its take not landed yet) - it is held and judged again (HeldDeleteStep) */
        if (in.kind == kKindDelete && in.writerReleased != 0 && in.otherLoadedHere != 0) return kSwHoldDelete;
        return kSwWriter;
    }
    if (KeeperHoldsDelete(in) != 0) return kSwHoldDelete;   /* T-850 fold 2: the keeper that holds the area stands for the squad */
    if (in.sender >= 0 && WriterRunsNone(in) != 0) return kSwTakeover;
    return kSwRefuseNotWriter;
}
/* the registration after a verdict: a first full write registers its sender, a take-over moves it; the generation rises by one */
inline WriterRow Apply(const WriterRow& was, int verdict, int kind, int sender)
{
    WriterRow r = was;
    if (sender < 0) return r;
    if ((verdict == kSwTaken && kind == kKindFull) || verdict == kSwTakeover) { r.slot = sender; r.gen = was.gen + 1u; }
    return r;
}
/* the keeper mark after a verdict that took the write: a plain KEEP take or the holder's note that registers -> 1; a registration by a
   full write, a delete or a take that runs the squad (BasisRuns), or the writer's own full write or such a take -> 0; anything else
   leaves it */
inline int KeeperAfter(int verdict, int kind, int basis, int wasKeeper)
{
    if (verdict == kSwTakeover) return (kind == kKindPosition || (kind == kKindTake && basis == kBasisKeep)) ? 1 : 0;
    if (verdict == kSwTaken && kind == kKindFull) return 0;
    if (verdict == kSwWriter && (kind == kKindFull || (kind == kKindTake && BasisRuns(basis) != 0))) return 0;
    return wasKeeper;
}
/* a plain or discard delete taken from the game that is (or by it becomes) the registered writer is that writer's release: its own game
   reports it no longer has the squad - even when the discard hold then keeps the record; the games refused for it are told ASK_AGAIN */
inline int DeleteReleases(int verdict, int kind)
{
    return ((verdict == kSwWriter || verdict == kSwTakeover) && (kind == kKindDelete || kind == kKindDiscard)) ? 1 : 0;
}
/* the released mark after a verdict that took the write: the writer's own delete sets it (DeleteReleases); a new registration clears it;
   so does the writer's own full write or a take of its that runs the squad (BasisRuns: it runs the squad again, or is about to). Its
   position note does not (the off-screen travel of a sleeping squad), nor a plain ask or KEEP take. */
inline int ReleasedAfter(int verdict, int kind, int basis, int wasReleased)
{
    if (DeleteReleases(verdict, kind) != 0) return 1;
    if (verdict == kSwTakeover || (verdict == kSwTaken && kind == kKindFull)) return 0;
    if (verdict == kSwWriter && (kind == kKindFull || (kind == kKindTake && BasisRuns(basis) != 0))) return 0;
    return wasReleased;
}
/* SQUAD_RELEASE: taken only from the registered writer */
inline int ReleaseTaken(int registered, int writer, int sender) { return (registered != 0 && sender >= 0 && sender == writer) ? 1 : 0; }
/* a game's link closed (a crash or a quit sends no release): every squad registered to its slot counts as released from now on, so the
   game does not block its squads when it comes back; if it still runs one, its next RUNS take (each wake asks again on a new link) or
   full write renews it */
inline int ReleasedAtLinkClose(int writer, int closedSlot, int wasReleased) { return (closedSlot >= 0 && writer == closedSlot) ? 1 : wasReleased; }
/* THE HELD DELETE (kSwHoldDelete): a released writer's plain delete or DELETED_BITS number, kept by the world server while another live game
   has the squad's area loaded, and judged again when a game's area report drops an area, when an area's holder changes, when a game's link
   closes and when a write of that record lands. At most kSwHeldDeleteCap are held; one more is refused at once (its sender's delete is
   taken back), counted. */
const size_t kSwHeldDeleteCap = 256;
inline int SwHeldDeleteAdmit(size_t held, size_t cap, int alreadyHeld) { return (alreadyHeld != 0 || held < cap) ? 1 : 0; }
/* one held delete judged again: no record any more, or the record written again since it was held -> dropped; another game is the writer
   now -> refused (the reply takes the sender's local delete back); another live game still has the area loaded -> kept; else applied */
enum { kHdKeep = 0, kHdApply = 1, kHdDrop = 2, kHdRefuse = 3 };
inline int HeldDeleteStep(int haveRecord, int writerNow, int sender, long long writtenAtNow, long long writtenAtHeld, int otherLoaded)
{
    if (haveRecord == 0) return kHdDrop;
    if (writerNow != sender) return kHdRefuse;
    if (writtenAtNow != writtenAtHeld) return kHdDrop;
    return otherLoaded != 0 ? kHdKeep : kHdApply;
}
/* T-850 fold 2: one delete held for a live keeper that holds the area (KeeperHoldsDelete), judged again at the same events and at the
   keeper's release: no record any more -> dropped; the sender is the writer now -> applied (run again: judged as the writer's own delete);
   the record written again since it was held (the keeper, or the game running the people, wrote the squad: it lives) -> refused, so the
   sender's local delete and deleted mark are taken back; still held (the judge would hold it again) -> kept; else applied (run again and
   judged as the register then stands - a keeper that let the squad go is taken over, one that now runs the people refuses it) */
inline int KeeperHeldStep(int haveRecord, int writerNow, int sender, long long writtenAtNow, long long writtenAtHeld, int stillHeld)
{
    if (haveRecord == 0) return kHdDrop;
    if (writerNow == sender) return kHdApply;
    if (writtenAtNow != writtenAtHeld) return kHdRefuse;
    return stillHeld != 0 ? kHdKeep : kHdApply;
}

/* ---- index line field 17 ---- */
inline std::string WriterField(const WriterRow& w)
{
    if (w.slot < 0) return std::string();
    char b[32]; std::sprintf(b, "%d.%u", w.slot, w.gen); return b;
}
/* 1 = read; 0 = empty (unregistered); -1 = not a field this build wrote (read as unregistered). A trailing CR is ignored. */
inline int WriterOfField(const std::string& fIn, WriterRow* out)
{
    *out = WriterRow();
    std::string f = fIn;
    if (!f.empty() && f[f.size() - 1] == '\r') f.erase(f.size() - 1);
    if (f.empty()) return 0;
    const size_t dot = f.find('.');
    if (dot == std::string::npos || dot == 0 || dot + 1 >= f.size() || dot > 5 || f.size() - dot - 1 > 10) return -1;
    for (size_t i = 0; i < f.size(); ++i) if (i != dot && (f[i] < '0' || f[i] > '9')) return -1;
    long slot = 0; unsigned long long gen = 0ULL;
    for (size_t i = 0; i < dot; ++i) slot = slot * 10 + (f[i] - '0');
    for (size_t i = dot + 1; i < f.size(); ++i) gen = gen * 10ULL + (unsigned long long)(f[i] - '0');
    if (slot > 65535 || gen > 0xFFFFFFFFULL) return -1;
    out->slot = (int)slot; out->gen = (unsigned)gen;
    return 1;
}

/* ---- the wire ---- */
inline void PutU32(std::vector<char>* b, unsigned v) { const size_t at = b->size(); b->resize(at + 4); std::memcpy(&(*b)[at], &v, 4); }
inline int GetU32(const std::vector<char>& b, size_t at, unsigned* v) { if (at + 4 > b.size()) return 0; std::memcpy(v, &b[at], 4); return 1; }
inline void PutId(std::vector<char>* b, const std::string& id) { PutU32(b, (unsigned)id.size()); b->insert(b->end(), id.begin(), id.end()); }
inline int GetId(const std::vector<char>& b, size_t* at, std::string* id)
{
    unsigned n = 0;
    if (!GetU32(b, *at, &n) || n == 0 || n > kIdMax || *at + 4 + n > b.size()) return 0;
    id->assign(b.begin() + (std::ptrdiff_t)(*at + 4), b.begin() + (std::ptrdiff_t)(*at + 4 + n)); *at += 4 + n;
    return 1;
}
inline std::vector<char> EncodeTake(const std::string& id, unsigned seenGen, int basis)
{
    std::vector<char> b; PutId(&b, id); PutU32(&b, seenGen); b.push_back((char)(unsigned char)basis); return b;
}
inline int DecodeTake(const std::vector<char>& b, std::string* id, unsigned* seenGen, int* basis)
{
    size_t at = 0;
    if (!GetId(b, &at, id) || !GetU32(b, at, seenGen) || at + 5 != b.size()) return 0;
    *basis = (unsigned char)b[at + 4];
    return (*basis == kBasisKeep || *basis == kBasisAsk || BasisRuns(*basis) != 0) ? 1 : 0;
}
inline std::vector<char> EncodeRelease(const std::string& id) { std::vector<char> b; PutId(&b, id); return b; }
inline int DecodeRelease(const std::vector<char>& b, std::string* id) { size_t at = 0; return (GetId(b, &at, id) && at == b.size()) ? 1 : 0; }
struct WriterReply { std::string id; int verdict; int kind; int writerSlot; unsigned gen; unsigned long long seq; WriterReply() : verdict(0), kind(0), writerSlot(-1), gen(0u), seq(0ULL) {} };   /* seq: a grant's stored version (GrantHoldStarts) */
inline std::vector<char> EncodeReply(const WriterReply& r)
{
    std::vector<char> b; PutId(&b, r.id); b.push_back((char)(unsigned char)r.verdict); b.push_back((char)(unsigned char)r.kind);
    PutU32(&b, (unsigned)r.writerSlot); PutU32(&b, r.gen); PutU32(&b, (unsigned)(r.seq & 0xFFFFFFFFULL)); PutU32(&b, (unsigned)(r.seq >> 32)); return b;
}
inline int DecodeReply(const std::vector<char>& b, WriterReply* r)
{
    size_t at = 0; unsigned ws = 0, g = 0, slo = 0, shi = 0;
    if (!GetId(b, &at, &r->id) || at + 2 + 8 + 8 != b.size()) return 0;
    r->verdict = (unsigned char)b[at]; r->kind = (unsigned char)b[at + 1]; at += 2;
    GetU32(b, at, &ws); GetU32(b, at + 4, &g); GetU32(b, at + 8, &slo); GetU32(b, at + 12, &shi);
    r->writerSlot = (int)ws; r->gen = g; r->seq = ((unsigned long long)shi << 32) | slo;
    if (r->verdict >= 21 && r->verdict <= 24) return r->kind == 6 ? 1 : 0;   /* a writer note (below): only with its own kind */
    return (Takes(r->verdict) != 0 || IsRefusal(r->verdict) != 0 || r->verdict == kSwAskAgain) && r->kind <= kKindRelease ? 1 : 0;
}

/* ---- the game's side ---- */
/* the roads that do not ask squadwriter.h NpcSquadWriter (the engine's own destroy delete, the unload discard delete, the reconnect
   re-push and the deletes re-sent at a reconnect) ask this first. squadRec: a squad group id this game would write (not a zone, ground,
   box, piece or shop record); refusedHere: the world server refused this game's write of it and no event has asked again since. Nothing
   else is guessed here: the world server judges every other send, and its refusal takes this game's delete back. */
enum { kGameSend = 1, kGameSkipRefused = 2 };
inline int GameMaySend(int squadRec, int refusedHere)
{
    if (squadRec == 0) return kGameSend;
    return refusedHere != 0 ? kGameSkipRefused : kGameSend;
}
/* the take this game may send for a squad, read live: kBasisRuns = it runs a strict majority of the squad's living people (runner ==
   mySlot); else kBasisNone when any game runs some of them here (anyRunner: a runner, or a top slot, read from a platoon of the squad
   in this game); else kBasisKeep when this game holds the squad's recorded area (mineHeld 1), or it is the off-screen authority and
   nobody holds it (otherHolds 0); else kBasisNone */
inline int TakeBasis(int mySlot, int runner, int anyRunner, int mineHeld, int otherHolds, int authority)
{
    if (mySlot >= 0 && runner == mySlot) return kBasisRuns;
    if (anyRunner != 0) return kBasisNone;
    if (mineHeld == 1) return kBasisKeep;
    return (mineHeld == 0 && otherHolds == 0 && authority != 0) ? kBasisKeep : kBasisNone;
}
/* T-1586 (T3462, H-T1586-keeperdeadlock): THE RUNNER BY THE SQUAD'S OWN LIST - the slot TakeBasis reads as the runner when the members'
   session uids decide none (store.cpp MembersRunner counts only members with a session uid, and a body here gets its uid only under
   this game's writer grant). Read only after this wake's ask 'am I still the writer?' was refused (askRefusedHere 1: store.cpp
   g_swAskRefusedHere - the world server named another writer and this game's people of the squad would wait uid-less), only at the
   world sweep's writer test (store.cpp SwSweepRunsTake); every other take road reads the members' count alone. This game counts as
   running the squad (returns mySlot) when it is a world NPC squad (npcFaction 1), no
   other game is listed as running it (otherRunsSquad 0), none of its living members carries another game's uid (otherUids 0), most of
   its living members carry no uid yet (2 * noUid > living) and the squad's own record here lists a free uid for each of those by
   exact handle (listedFree == noUid: each listed uid held by no other body or row here and run by no other game) with no uid-less
   member blocked (blocked 0: a player's character - this game's, a peer's or a stand-in's -, a listed uid held here or run elsewhere,
   or one uid listed for two of them).
   Else -1 (TakeBasis then reads the members' count as before). The world server's own rule then takes a RUNS take from a game when
   the writer is only a keeper or away (WriterRunsNone). */
inline int ListedRunner(int mySlot, int npcFaction, int askRefusedHere, int otherRunsSquad, int living, int noUid, int listedFree, int blocked, int otherUids)
{
    if (mySlot < 0 || npcFaction == 0 || askRefusedHere == 0 || otherRunsSquad != 0) return -1;
    if (living <= 0 || noUid <= 0 || blocked != 0 || otherUids != 0) return -1;
    if (2 * noUid <= living) return -1;
    return listedFree == noUid ? mySlot : -1;
}
/* a record this game takes over when it newly holds an area: a world NPC squad's (npcFaction: not a player's, a peer's or a stand-in
   record's faction), a live full record (usable: here, written, not gone), standing in an area this game newly holds, which this game
   may take (basis: TakeBasis - a squad another game runs here is not taken) */
inline int TakeWanted(int npcFaction, int usable, int inNewlyHeld, int basis) { return (npcFaction != 0 && usable != 0 && inNewlyHeld != 0 && basis != kBasisNone) ? 1 : 0; }
/* the RUNS take at a wake of the squad in this game (store.cpp's heartbeat visit): once per wake, while no take is out, for a world NPC
   squad's group id whose living people this game runs a strict majority of */
inline int RunsTakeDue(int squadRec, int npcFaction, int runsHere, int askedThisWake, int takeOut, int linkUp)
{
    return (squadRec != 0 && npcFaction != 0 && runsHere != 0 && askedThisWake == 0 && takeOut == 0 && linkUp != 0) ? 1 : 0;
}
/* T-1586: the RUNS take at the world server's echo of this game's write of a squad record (RECORD_SEQ: the write is on its disk). A
   write the world server takes leaves its sender the squad's registered writer - a first write registers it, a write of a squad whose
   writer runs none of it takes it over - but the echo names only the record's number, so this game would hold no writer grant until
   its next heartbeat visit. Due at that echo while this game holds no writer grant for the squad (granted 0), its record here is
   written (writtenHere: writtenAt > 0, as the visit's own rule) and the visit's RUNS take is due (RunsTakeDue: once per wake, no take
   out, the link up, this game running a strict majority of its living people). The world server answers "the writer" to its
   registered writer, and that answer sets the grant (store.cpp SquadWriterArrive). */
inline int EchoTakeDue(int squadRec, int npcFaction, int writtenHere, int granted, int runsHere, int askedThisWake, int takeOut, int linkUp)
{
    return (writtenHere != 0 && granted == 0 && RunsTakeDue(squadRec, npcFaction, runsHere, askedThisWake, takeOut, linkUp) != 0) ? 1 : 0;
}
/* T-1586 (T3452) review fold 4: THE 'NOTHING STORED' ANSWER (a take refused with no writer slot) CLEARS THE ASKED MARK only for the case it
   is there for - a take sent before this game's first write of the squad reached the world server: the mark is set (asked), this game's
   record of it is written here (writtenHere: writtenAt > 0, as EchoTakeDue's rule), no echo of a write of it has come in this world
   (echoed 0) and no such answer cleared it already in this wake (clearedThisWake 0). A record gone there, a take with nothing written
   here or a second such answer keeps the mark, so the heartbeat visit sends no take each beat. */
inline int NoRecordClearDue(int asked, int writtenHere, int echoed, int clearedThisWake)
{
    return (asked != 0 && writtenHere != 0 && echoed == 0 && clearedThisWake == 0) ? 1 : 0;
}
/* T-1552: THE ASK 'am I still the registered writer?' (a take of basis kBasisAsk). A game with no basis for a take (another game holds
   the squad's area and it runs none of the people) cannot otherwise learn that the world server still names it the squad's writer - a
   relaunched game's people of such a squad would be refused and removed. Due once per wake of the squad here, while no take is out, for
   a world NPC squad's group id whose writer is not known yet (uidkeep::WriterVerdict kWriterUnknown: writerUnknown 1), no other game
   listed as running it, no list hold on, the link up. The world server grants it only to its registered writer and moves nothing. */
inline int AskTakeDue(int squadRec, int npcFaction, int writerUnknown, int otherRunner, int listHeld, int takeOut, int askedThisWake, int linkUp)
{
    return (squadRec != 0 && npcFaction != 0 && writerUnknown != 0 && otherRunner == 0 && listHeld == 0 && takeOut == 0 && askedThisWake == 0 && linkUp != 0) ? 1 : 0;
}
/* what goes where the ask is due (askDue: AskTakeDue) for a squad whose record names a person waiting here with no uid (store.cpp
   StoreSquadWriterAskId): the take this game has a basis for (basis: TakeBasis) once the record is written (written 1) - the ask is granted
   only to the registered writer, so a squad its writer let go stays without one for it; else the ask. kBasisNone: nothing is due */
inline int AskPlaceBasis(int askDue, int written, int basis)
{
    if (askDue == 0) return kBasisNone;
    return (written != 0 && (basis == kBasisRuns || basis == kBasisKeep)) ? basis : kBasisAsk;
}
/* IS THIS GAME ABOUT TO RUN SQUAD PEOPLE (store.cpp SwWillRun, read live at the send of a KEEP take or an ask): a world NPC squad
   (npcFaction), no other game listed as running it (otherRuns), awake here with at least one living person who has no uid yet and whom
   its record lists under a free uid (listedFree, spawn.cpp SquadListedCounts) - the world sweep gives him that uid as soon as this game
   may, and then this game runs him. A sleeping squad, one another game's people fill, and a record that only lists somebody who waits
   here in another squad are none */
inline int WillRun(int npcFaction, int otherRuns, int listedFree) { return (npcFaction != 0 && otherRuns == 0 && listedFree > 0) ? 1 : 0; }
/* a person may take his listed uid under this game's yes (store.cpp SwGrantForRun): kGfRun = now; kGfWait = he waits for the take out;
   kGfAsk = the ask goes with the mark and he waits for its answer. idle: that yes answered a take that runs nobody (a KEEP take of a
   squad then asleep, an ask at a wake before its people were made) - the world server still gives the squad to another game's RUNS
   take. takeOut: a take is out; willRun: WillRun now. No link, or nobody about to be run: the yes stands as it is */
enum { kGfRun = 0, kGfWait = 1, kGfAsk = 2 };
inline int GrantForRun(int idle, int takeOut, int linkUp, int willRun)
{
    if (idle == 0 || linkUp == 0) return kGfRun;
    if (takeOut != 0) return kGfWait;
    return willRun != 0 ? kGfAsk : kGfRun;
}
/* A COPY THIS GAME WAS ABOUT TO RUN IS DESTROYED while its record stays. 1 = the squad is released as at a put-away: this game holds its
   yes or has a take out (claimed), nobody of the copy was ever this game's own (lived 0: a squad it ran ends by its own roads) and no
   other copy of the squad stands here (otherCopy 0) */
inline int UnrunCopyRelease(int claimed, int lived, int otherCopy) { return (claimed != 0 && lived == 0 && otherCopy == 0) ? 1 : 0; }
/* 1 = a refused take is read as a refused ask (AskRefusalOnly: only the writer verdict reads it, this game's writes still go): the ask
   itself, or a KEEP take that went in its place (askPlace 1): it can be refused for the area alone, the writer gone already, and then
   no ASK_AGAIN would end a standing refusal. A refused RUNS take stands: the writer is live, and ASK_AGAIN comes when he goes */
inline int RefusedAsAsk(int wasAsk, int basisSent, int askPlace) { return (wasAsk != 0 || (askPlace != 0 && BasisRule(basisSent) == kBasisKeep)) ? 1 : 0; }
/* the SQUAD_RELEASE at the engine's put-away of a squad in this game: a world NPC squad's group id this game is not refused for (the
   world server takes it only from the registered writer) */
inline int PutAwayRelease(int squadRec, int npcFaction, int refusedHere) { return (squadRec != 0 && npcFaction != 0 && refusedHere == 0) ? 1 : 0; }
/* T-1586 (T3464 Trade Ninjas_2): THE ANSWER TO A TAKE THAT CROSSED THIS GAME'S OWN PUT-AWAY OF THE SQUAD. The take was still out when this
   game's engine put the squad away (crossedAway 1: it belonged to the wake that ended), so this game runs none of its people when the
   answer comes. awayReleased: 1 the put-away's release went after the take on the same ordered channel (the world server takes it after
   its grant), 0 none went (refused here, or no written record then). A refusal, an answer of another kind, or a take that did not cross
   a put-away: kAwayGrantApply (applied as any answer). A grant: never kept - kAwayGrantDrop where the release went already, else
   kAwayGrantRelease (the release goes now, so the world server's writer is cleared). */
const int kAwayGrantApply = 0, kAwayGrantDrop = 1, kAwayGrantRelease = 2;
inline int AwayGrantStep(int takes, int kind, int crossedAway, int awayReleased)
{
    if (takes == 0 || kind != kKindTake || crossedAway == 0) return kAwayGrantApply;
    return awayReleased != 0 ? kAwayGrantDrop : kAwayGrantRelease;
}
/* this game's heartbeat finds another game (runner: its slot) running a strict majority of the squad's living people: this game's engine
   runs them no more - the release as at a put-away, so the new runner's RUNS take is taken. A split squad (no strict majority: runner -1)
   releases nothing - its writer keeps writing it */
inline int RunnerMovedRelease(int mySlot, int runner, int squadRec, int npcFaction, int refusedHere)
{
    return (mySlot >= 0 && runner >= 0 && runner != mySlot && PutAwayRelease(squadRec, npcFaction, refusedHere) != 0) ? 1 : 0;
}
/* a squad record re-pushed after the world server lost its data registers its sender as the writer: a release follows it on the same
   ordered channel unless this game runs the squad (basis RUNS), so the game that runs it takes it at its next wake */
inline int RepushRelease(int squadRec, int npcFaction, int basis) { return (squadRec != 0 && npcFaction != 0 && basis != kBasisRuns) ? 1 : 0; }
/* T-850 (T2230): a hand-over's acknowledgement (handoff.cpp's XFER ACK) passed people of a squad to another game. The world server moves
   a squad's writer only on a release from the writing game, and the hand-over sends none - so for each squad whose people it passed:
   kHandRejudge  - a copy of it is filed in this game's heartbeat (an awake copy: a copy put to sleep or destroyed is forgotten there): the
                   heartbeat's own writer re-check runs now (store.cpp HbRegister). Another game running a strict majority of its living people
                   marks the entry another game's - no heartbeat writes it from here - and releases it (RunnerMovedRelease); a squad this game
                   still runs, or a split one, is kept
   kHandByRecord - no filed copy and no awake one here (asleep or destroyed before the ACK) and the ACK kept none of its people here: this game
                   runs none of them - released by the same rule (RunnerMovedRelease), the receiver as the runner; no copy is left to write it
   kHandNone     - nothing passed; an awake copy the heartbeat does not file (it never writes it); or the ACK kept some of its people here with
                   no copy to read who runs the rest */
const int kHandNone = 0, kHandRejudge = 1, kHandByRecord = 2;
inline int HandOverStep(int releasedOfSquad, int keptOfSquad, int filed, int awakeUnfiled)
{
    if (releasedOfSquad == 0) return kHandNone;
    if (filed != 0) return kHandRejudge;
    if (awakeUnfiled != 0 || keptOfSquad != 0) return kHandNone;
    return kHandByRecord;
}
/* the register's answer marks this game's copy changed (written at its next heartbeat visit, the checksum of the bytes last sent
   forgotten): a refused full write (the rolled-back copy is not what the world server holds) and a take that made this game the writer
   (its changes refused meanwhile were never sent). The writer's own answer marks nothing (a write at every wake). */
inline int CopyMarkChanged(int verdict, int kind)
{
    return ((IsRefusal(verdict) != 0 && kind == kKindFull) || (verdict == kSwTakeover && kind == kKindTake)) ? 1 : 0;
}
/* a refusal is applied only when its generation is not older than the one already applied for that id (a late answer never undoes a
   newer one); an answer that takes the write is always applied - after a world-server data loss the generations start again at 1, and an
   accepting answer is the register as it now stands. (The game also forgets its generations at each new world-server link.) */
inline int ReplyFresh(int haveGen, unsigned heldGen, unsigned replyGen, int takes) { return (haveGen == 0 || takes != 0 || replyGen >= heldGen) ? 1 : 0; }
/* the answer to this game's take ends the take out - before its freshness is judged (ReplyFresh), so a stale answer still ends it (the
   world server's 'nothing stored' refusal carries generation 0) and the take out never waits for the link's life; the answer, a dropped
   link or the teardown end a take, never a timer */
inline int TakeEndsOnReply(int kind) { return kind == kKindTake ? 1 : 0; }
/* T-1552: a refusal answering this game's ask 'am I still the registered writer?' (wasAsk: the take out was of basis ASK) is read only as
   'another game is the writer' by the writer verdict (RefusedForVerdict) - never a standing refusal, which would hold back the re-claim,
   the pending cut's take, the releases and the lend writes of the squad until an ASK_AGAIN that may never come */
inline int AskRefusalOnly(int kind, int wasAsk) { return (kind == kKindTake && wasAsk != 0) ? 1 : 0; }
/* the writer verdict's 'refused here' (uidkeep::WriterVerdict): a standing refusal, or a refused ask since the squad's last wake here */
inline int RefusedForVerdict(int refusedHere, int askRefusedHere) { return (refusedHere != 0 || askRefusedHere != 0) ? 1 : 0; }
/* T-1552: a granted ask while this game runs a strict majority of the squad's living people (basis RUNS): the RUNS take goes at once, so
   the world server clears the squad's released mark and the other games hear this game runs it in one round trip; not RUNS yet, the
   heartbeat's RunsTakeDue sends it once this game runs the majority (the ask sets no runs-asked mark) */
inline int RunsAfterGrantedAsk(int wasAsk, int basis, int runsAsked, int takeOut, int linkUp)
{
    return (wasAsk != 0 && basis == kBasisRuns && runsAsked == 0 && takeOut == 0 && linkUp != 0) ? 1 : 0;
}
/* a refused squad, looked at at each area map this game applies: kReaskTake = send one SQUAD_TAKE - this game newly holds the squad's
   area (newlyMine), no take is out and it may take it (basis); kReaskLift = the refusal is dropped (the off-screen authority, nobody
   holds the area: its notes and writes are judged again); kReaskNone = kept. A writer becoming away has its own event (ASK_AGAIN). */
enum { kReaskNone = 0, kReaskTake = 1, kReaskLift = 2, kReaskDrop = 3 };
inline int RefusedReask(int newlyMine, int mine, int otherHolds, int authority, int takeOut, int basis)
{
    if (mine == 1) return (newlyMine != 0 && takeOut == 0 && basis != kBasisNone) ? kReaskTake : kReaskNone;
    return (mine == 0 && otherHolds == 0 && authority != 0) ? kReaskLift : kReaskNone;
}
/* the same, with the record: a refused id with no record here any more is dropped (kReaskDrop - nothing of it is written here) */
inline int RefusedReaskRec(int haveRecord, int newlyMine, int mine, int otherHolds, int authority, int takeOut, int basis)
{
    if (haveRecord == 0) return kReaskDrop;
    return RefusedReask(newlyMine, mine, otherHolds, authority, takeOut, basis);
}
/* ASK_AGAIN for a squad refused here: a take when this game runs or keeps it now and none is out */
inline int AskAgainTake(int takeOut, int basis) { return (takeOut == 0 && basis != kBasisNone) ? 1 : 0; }
/* ASK_AGAIN, the whole step: a squad refused here has its refusal dropped whether or not this game runs or keeps it now (its later
   writes - a short wake's sleep write, the release after it - are the world server's to judge), plus a take when AskAgainTake says */
enum { kAaNone = 0, kAaDrop = 1, kAaDropTake = 2 };
inline int AskAgainAct(int refusedHere, int takeOut, int basis)
{
    if (refusedHere == 0) return kAaNone;
    return AskAgainTake(takeOut, basis) != 0 ? kAaDropTake : kAaDrop;
}
/* a put-away the engine runs off the main thread (not its own create call: container set): the squad id is queued and the main thread
   sends the release SwPutAwayDone sends. At most kSwOffPutAwayCap wait; one more is not queued, counted. */
const size_t kSwOffPutAwayCap = 256;
inline int SwOffPutAwayAdmit(size_t queued, size_t cap, int container) { return (container == 0 && queued < cap) ? 1 : 0; }
/* at the main thread's drain of a queued off-thread put-away: the release goes only while this game runs no awake squad under its world id -
   neither the put-away platoon (woken again before the drain) nor another platoon here under that id; else the squad stays its writer's */
inline int OffPutAwayReleaseDue(int selfAwake, int idAwakeHere) { return (selfAwake == 0 && idAwakeHere == 0) ? 1 : 0; }

/* ---- THE WRITER NOTES [t1084i-note] ----
   The world server tells every connected game when a game starts or stops RUNNING a squad: its registered writer, while that game is
   connected, has not released the squad, is not only its keeper and the record is not gone (NoteRuns). A note rides SQUAD_WRITER (85)
   with kind 6 and the answer's bytes {u32 len, id bytes, u8 verdict, u8 kind 6, i32 writerSlot, u32 gen, u64 seq 0}:
     21 RUNS      - the game in writerSlot (registration gen) runs the squad now. Sent to every connected game but that one; the game that
                    takes over a squad another game ran is sent STOPPED for that game instead (its own note of the old runner goes).
     22 STOPPED   - the game in writerSlot runs the squad no more (released, only its keeper, its record gone). Sent to every connected
                    game but that one.
     23 SLOT GONE - the game in writerSlot left the world (its link closed): it runs none of its squads. id "*".
     24 LIST END  - right after a game's WELCOME push the world server sends one RUNS per squad another live game runs, then this. id "*".
   A note is never an answer to the receiving game's own take or write. The game keeps the squads another game runs (slot, gen), rebuilt
   from the list after each WELCOME; while another game runs a squad it builds no copy of it and wakes none, and each refused squad is
   built when that game lets it go. */
enum { kKindNote = 6 };
enum { kSwNoteRuns = 21, kSwNoteStopped = 22, kSwNoteSlotGone = 23, kSwNoteListEnd = 24 };
const char* const kNoteAllId = "*";   /* the id of a SLOT GONE and a LIST END: they name no squad */
inline int IsNote(int v) { return (v >= kSwNoteRuns && v <= kSwNoteListEnd) ? 1 : 0; }
/* THE END OF A GAME'S OPENING READ. Behind its WELCOME the world server sends a game its opening tables (store_main.cpp OnHello): the
   squad list's LIST END is the last of them, always sent, in put order behind every table. Nothing else ends the read: other messages
   reach the game between two tables - the area map and the player list stand in front of the tables, later maps and lists, live
   messages, area answers and their records go ahead of what still waits (sendbound.h), and another game's news is sent at any moment.
   type / payload: one message of the world-server link. 1 = the opening tables are all in. */
inline int OpeningReadEnds(unsigned type, const std::vector<char>& payload)
{
    if (type != kMsgSquadWriter) return 0;
    WriterReply r;
    return (DecodeReply(payload, &r) != 0 && r.verdict == kSwNoteListEnd) ? 1 : 0;
}
/* the world server's side: the writer runs the squad now */
inline int NoteRuns(int registered, int writerLive, int released, int keeper, int gone)
{
    return (registered != 0 && writerLive != 0 && released == 0 && keeper == 0 && gone == 0) ? 1 : 0;
}
/* the note a change of the squad's running writer makes: was = the runner last told (slot -1 nobody), now = the runner now. 0 = none */
inline int NoteDue(int wasSlot, unsigned wasGen, int nowSlot, unsigned nowGen)
{
    if (nowSlot >= 0) return (nowSlot != wasSlot || nowGen != wasGen) ? kSwNoteRuns : 0;
    return wasSlot >= 0 ? kSwNoteStopped : 0;
}
/* what one connected game (peerSlot) is told of that change; *slot = the slot the note names. 0 = nothing for it */
inline int NoteFor(int peerSlot, int due, int wasSlot, int nowSlot, int* slot)
{
    *slot = -1;
    if (peerSlot < 0 || due == 0) return 0;
    if (due == kSwNoteRuns)
    {
        if (peerSlot != nowSlot) { *slot = nowSlot; return kSwNoteRuns; }
        if (wasSlot >= 0 && wasSlot != nowSlot) { *slot = wasSlot; return kSwNoteStopped; }   /* the new runner: its note of the old one goes */
        return 0;
    }
    if (due == kSwNoteStopped && peerSlot != wasSlot) { *slot = wasSlot; return kSwNoteStopped; }
    return 0;
}
/* the game's side: a RUNS or STOPPED note applied to its entry for the id (have, haveSlot). kNmSet = hold the note's slot and gen;
   kNmErase = drop the entry; kNmNone = unchanged. A RUNS of this game's own slot drops the entry; a STOPPED drops it only when it names
   the slot held (a later RUNS of another game is never undone by it). */
enum { kNmNone = 0, kNmSet = 1, kNmErase = 2 };
inline int NoteMapStep(int verdict, int noteSlot, int mySlot, int have, int haveSlot)
{
    if (verdict == kSwNoteRuns)
    {
        if (noteSlot >= 0 && noteSlot != mySlot) return kNmSet;
        return have != 0 ? kNmErase : kNmNone;
    }
    if (verdict == kSwNoteStopped) return (have != 0 && haveSlot == noteSlot) ? kNmErase : kNmNone;
    return kNmNone;
}
/* the note-only 'runs' mark [t1084i-f1-reg]: the writer runs the squad's people - set by a take that runs the squad (BasisRuns: its own or
   a take-over) and by a full write that registers or moves the writer (a game writes a squad it took over because it runs it); cleared by a plain KEEP take or a
   position note that moves the writer, and by the writer's own delete. The writer's own full write leaves it: the sleep write at its
   put-away (and a re-pushed record) is a write of a squad that game no longer runs, and it must not announce RUNS. The release and the
   link close clear 'released' as before; the world server announces RUNS only while released is 0 and runs is 1. */
inline int RunsAfter(int verdict, int kind, int basis, int wasRuns)
{
    if (DeleteReleases(verdict, kind) != 0) return 0;
    if (verdict == kSwTakeover) return (kind == kKindFull || (kind == kKindTake && BasisRuns(basis) != 0)) ? 1 : 0;
    if (verdict == kSwTaken && kind == kKindFull) return 1;
    if (verdict == kSwWriter && kind == kKindTake && BasisRuns(basis) != 0) return 1;
    return wasRuns;
}
/* SLOT GONE waits the player-gone grace: a closed link starts a hold unless the same game (its permanent slot) is already live again on
   a newer link (an old link closing late); the hold is cancelled when that game is admitted again within the grace, else sent */
inline int SlotGoneHoldStart(int closedSlot, int liveAgainElsewhere) { return (closedSlot >= 0 && liveAgainElsewhere == 0) ? 1 : 0; }
enum { kSgWait = 0, kSgSend = 1, kSgCancel = 2 };
inline int SlotGoneHoldStep(double at, double now, double grace, int back)
{
    if (back != 0) return kSgCancel;
    return (now - at) >= grace ? kSgSend : kSgWait;
}
/* the game's list while its world-server link is down: kept through the grace (a blip is not a leave), dropped once the link has been
   down longer (the next WELCOME's list rebuilds it). *downSeen / *downAt: the outage's start (ms). 1 = drop it now */
const unsigned kOtherListGraceMs = 10000u;
inline int OtherListLinkStep(int linkUp, unsigned nowMs, int* downSeen, unsigned* downAt, int listEmpty)
{
    if (linkUp != 0) { *downSeen = 0; return 0; }
    if (*downSeen == 0) { *downSeen = 1; *downAt = nowMs; return 0; }
    return (listEmpty == 0 && nowMs - *downAt > kOtherListGraceMs) ? 1 : 0;
}
/* a wake the engine ran off the main thread, checked on the main thread: refused (put on ice and destroyed as a duplicate wake) when the
   queued platoon is still the awake platoon of that id, of a world NPC faction, and another game runs the squad */
inline int OffWakeRefuse(int stillAwakeSame, int worldFaction, int otherRuns) { return (stillAwakeSame != 0 && worldFaction != 0 && otherRuns != 0) ? 1 : 0; }
/* SLOT GONE: an entry naming that slot goes */
inline int SlotGoneDrops(int haveSlot, int goneSlot) { return (goneSlot >= 0 && haveSlot == goneSlot) ? 1 : 0; }
/* the gate on every road that builds or wakes a copy of a squad in this game: another live game runs it (an entry, not this game's slot) */
inline int OtherRunsBlocks(int have, int slot, int mySlot) { return (have != 0 && slot >= 0 && slot != mySlot) ? 1 : 0; }
/* a squad refused here while another game ran it (waiting) is built once no other game runs it */
inline int BuildAtRelease(int waiting, int otherRuns) { return (waiting != 0 && otherRuns == 0) ? 1 : 0; }
/* the build of a sleeping copy from its record (store.cpp CreateUnknownSquad) [t1084i-f2-reg]: built; failed (a gone or deleted record,
   missing references, or the engine did not take it - the roads do not try it again in this world); or refused because another live
   game runs the squad - not a failure: the id waits for that game to let the squad go. kCreateGoOn: the first step found nothing against */
enum { kCreateFailed = 0, kCreateBuilt = 1, kCreateOtherRuns = 2, kCreateGoOn = 3 };
/* T-1552 F2451 (recordbuild.h): not built - every person the record lists is placed already (kCreateSkipped), or its member list does not
   read or the placed persons could not be cut (kCreateHeld). SWEEP, TRAVEL-IN and TOWN-NOTE mark both failed (not tried again; TOWN-NOTE
   through its 'not built' answer); RECV logs them as their own outcome and decides again at each arrival; PEER-GONE counts them failed
   (recreateFailed) without a mark; the P113 lever counts them failed. The record's next arrival lifts a mark it set (store.cpp
   SbRecordArrived), so the marking roads decide it again from the newer record */
enum { kCreateSkipped = 4, kCreateHeld = 5 };
/* the build's first step: a gone or deleted record fails before the runner is asked; another live game running the squad refuses */
inline int CreateFirstStep(int gone, int deleted, int otherRuns)
{
    if (gone != 0 || deleted != 0) return kCreateFailed;
    return otherRuns != 0 ? kCreateOtherRuns : kCreateGoOn;
}
/* 1 = the build's result puts the id on the failed-creation registry (never tried again in this world); a refusal for another runner does not */
inline int CreateMarksFailed(int result) { return (result == kCreateFailed || result == kCreateSkipped || result == kCreateHeld) ? 1 : 0; }
/* 1 = a squad that waited (waitAsk) and whose build is held for now goes on waiting and is not marked: nobody runs it, so no new record would lift the mark */
inline int HeldWaitsOn(int result, int waitAsk) { return (result == kCreateHeld && waitAsk != 0) ? 1 : 0; }
/* 1 = an applied area map changed who holds an area: this game's 'I hold it' or its 'another game holds it' answer moved */
inline int AreaHeldChanged(int mineBefore, int mineAfter, int otherBefore, int otherAfter) { return (mineBefore != mineAfter || otherBefore != otherAfter) ? 1 : 0; }
/* 1 = a waiting id is asked again at an applied area map: no other game runs it now and its area's holder changed (areaChanged), or the
   map came after a no-map refusal (the caller passes 1 for every area then) */
inline int WaitReaskAtMap(int waiting, int otherRuns, int areaChanged) { return (waiting != 0 && otherRuns == 0 && areaChanged != 0) ? 1 : 0; }
/* THE LOADED WAIT: a squad not built at its record's arrival because its position was loaded here already waits for its release like one another
   game runs, and is looked at once a second, as no event need follow: its area may be this game's already and its runner gone. A copy of a squad
   here is the leaver's when it is on its removal road, or was made for another player's people and neither this game nor another runs the squad:
   it goes, or is taken over */
/* asleep: a copy asleep here is no body of the leaver's that is still to go - it stays, and it is the squad */
inline int LeaverCopy(int doomed, int context, int granted, int otherRuns, int asleep) { return (doomed != 0 || (context != 0 && granted == 0 && otherRuns == 0 && asleep == 0)) ? 1 : 0; }
/* 1 = the copy is queued for removal, for whatever reason: a refused second wake, or another player's copy that fell asleep or was not woken.
   drops: the removal queue, by copy */
template<class Drops> int CopyGoing(const Drops& drops, void* copy) { return drops.find(copy) != drops.end() ? 1 : 0; }
/* THE COPY THE ENGINE DESTROYED WHILE ITS RECORD STAYS (store.cpp, both destroy roads). 1 = the squad waits to be built again, because nobody has
   it: no other game runs it (otherRuns) and neither does this one. This game runs it when the world server granted it (granted) and its people lived here, or when the copy
   had living people of this game's own (lived) and the world server did not refuse this game's write of it (refused).
   Never for people who are somewhere else or dead: died - it died out here; living - its living members at the end (0: only dead ones; -2: nobody
   left in it, which for a copy this game lived in means they went on into other squads here, unless the engine's unload took them -
   unloadEmptied); elsewhere - somebody its record lists stands here in a squad that stays, or a second copy of the squad does.
   before: the times it was put on the wait from here already - a record whose copies always end empty is not built without end */
enum { kDestroyedWaitMost = 3 };
inline int DestroyedCopyWaits(int otherRuns, int granted, int refused, int lived, int living, int unloadEmptied, int died, int elsewhere, int before)
{
    if (otherRuns != 0 || (granted != 0 && lived != 0) || died != 0 || living == 0 || elsewhere != 0 || before >= kDestroyedWaitMost) return 0;
    if (lived != 0 && (refused == 0 || (living == -2 && unloadEmptied == 0))) return 0;
    return 1;
}
/* 1 = another game's record of a squad that stands awake here is not applied, and the squad waits: the copy here is not this game's own to run,
   so it can go a moment later with nobody left to ask for the squad. The record of a squad this game runs is ignored and nothing waits */
inline int IgnoredRecordWaits(int mineWrote, int otherRuns, int doomed, int context, int granted) { return (mineWrote == 0 && (otherRuns != 0 || LeaverCopy(doomed, context, granted, 0, 0) != 0)) ? 1 : 0; }
enum { kLwWait = 0, kLwAsk = 1, kLwLeave = 2, kLwDrop = 3 };
/* one look at a squad of the wait. usable: its record is here and can be built from; waiting: no road has decided it since; ownCopy: a copy here
   that is not the leaver's; otherRuns: another game runs it; held: something else decides it first (a hand-over, a set still to be laid, a record
   not confirmed yet); leaver: the leaver's copy of it, or a body of its people in one, stands here; gate: the area rule builds it here; loaded: its
   position is loaded here; mine: this game holds its area.
   kLwDrop: nothing to build any more. kLwLeave: off this look - a copy is here, a road decided it, or another game runs it (then it waits for that
   game to let it go, as any squad does). kLwAsk: put on the release road now. In a loaded area only its holder builds */
inline int LoadedWaitStep(int usable, int waiting, int ownCopy, int otherRuns, int held, int leaver, int gate, int loaded, int mine)
{
    if (usable == 0) return kLwDrop;
    if (waiting == 0 || ownCopy != 0 || otherRuns != 0) return kLwLeave;
    if (held != 0 || leaver != 0 || gate == 0 || (loaded != 0 && mine == 0)) return kLwWait;
    return kLwAsk;
}
/* ---- THE LIST HOLD [t1269a-A] (T-1269) ----
   From a link's WELCOME until that link's LIST END the game's list of the squads other games run is not whole: a squad missing from it
   may be one another game runs. While the list is held no road builds or wakes a copy of a squad that HAS a record here and that no other
   game is listed as running: the id waits in the build-wait list as a refusal for another runner does, and the LIST END's loop builds each
   one no other game runs then. A squad with no record here is never held (a held wake is put on ice and destroyed; only a record builds it
   again). The hold ends on events only: the LIST END, or the link down longer than the list's grace (going offline - no list will end on
   that link and the game plays on without one). A WELCOME of another protocol arms nothing: no list follows it. */
enum { kLhWelcome = 1, kLhListEnd = 2, kLhOffline = 3 };
inline int ListHoldAfter(int holding, int event, int listComes)
{
    if (event == kLhWelcome) return listComes != 0 ? 1 : 0;
    if (event == kLhListEnd || event == kLhOffline) return 0;
    return holding;
}
/* 1 = held: the list is not whole, the id is a squad with a record here, and no other game is listed as running it (that one is refused) */
inline int ListHoldBlocks(int holding, int squadId, int haveRecord, int otherRuns) { return (holding != 0 && squadId != 0 && haveRecord != 0 && otherRuns == 0) ? 1 : 0; }
/* 1 = going offline lifts the hold: held, the link down, its outage seen (OtherListLinkStep) and longer than the list's grace */
inline int ListHoldOfflineLift(int holding, int linkUp, int downSeen, unsigned nowMs, unsigned downAt)
{
    return (holding != 0 && linkUp == 0 && downSeen != 0 && nowMs - downAt > kOtherListGraceMs) ? 1 : 0;
}
/* the gate the two engine-wake roads, the town-note road and the move-in at a release ask BEFORE the refusal: another game runs the squad,
   or the list hold holds it */
inline int OtherOrHeld(int otherRuns, int held) { return (otherRuns != 0 || held != 0) ? 1 : 0; }
/* ---- THE RESTART [t1269a-B] (T-1269, world-server protocol 146) ----
   The register's marks (released / keeper / runs) live in memory only; the index line keeps only the writer (wslot, wgen). After a world-
   server restart a squad with a registered writer and no marks yet, whose writer has not come back and ended its re-claim batch and has not
   been told gone, counts as 'maybe running': the list each game is sent holds it, so no other game builds or wakes a copy of a squad its
   writer may still run (the take judge reads it the same way: ApplyNotBack). It ends three ways:
     - the writer's game comes back and sends its RE-CLAIM BATCH: one RUNS take per squad it runs (SQUAD_TAKE, as at a heartbeat visit), then
       the END MARK - SQUAD_RELEASE with the id "*" (new in protocol 146). At the end mark each of its squads still without marks is either
       re-claimed (a RUNS take of it arrived since its return: it runs, even if that take still waits behind a write) or released, as a link
       close releases a game's squads;
     - its SLOT GONE, started for every registered writer at the world server's start and sent kSlotGoneStartGraceSec later if it is still
       away (a game that stays relinks within it);
     - its link closing before the end mark (released as at any link close).
   No save-format change: an old index line simply names its writer. A squad released before the restart is over-held until one of the three.
   Every registered writer is marked: nothing saved tells who was connected at the last shutdown (slots.txt's last-heard time is written at a
   join and at a leave, and a killed world server writes no leave), and no event comes for a player who never returns - the SLOT GONE wait
   is the backstop for that player, paid at every restart. */
const double kSlotGoneStartGraceSec = 90.0;   /* the start's SLOT GONE wait: the games' own link timeout, the 5 s re-dial pace and the handshake fit inside it */
/* 1 = maybe running: registered, no marks since the start, its writer not back (no end mark, no SLOT GONE, no link close), the record not gone */
inline int MaybeRunning(int registered, int haveMarks, int writerNotBack, int gone) { return (registered != 0 && haveMarks == 0 && writerNotBack != 0 && gone == 0) ? 1 : 0; }
/* the world server's 'who runs it' test: the writer live, or not back yet since the restart (NoteRuns), or maybe running */
inline int RunsNow(int registered, int writerLive, int writerNotBack, int haveMarks, int released, int runs, int keeper, int gone)
{
    if (MaybeRunning(registered, haveMarks, writerNotBack, gone) != 0) return 1;
    return NoteRuns(registered, (writerLive != 0 || writerNotBack != 0) ? 1 : 0, (released != 0 || runs == 0) ? 1 : 0, keeper, gone);
}
/* 1 = a writer that is 'not back' from the start: a squad record with a registered writer that is not gone */
inline int NotBackAtStart(int squadId, int writerSlot, int gone) { return (squadId != 0 && writerSlot >= 0 && gone == 0) ? 1 : 0; }
/* the start's SLOT GONE hold is kept in the link-close table, whose step waits `grace`: its start is placed so it sends startGrace after the start */
inline double SlotGoneStartAt(double startSec, double startGrace, double grace) { return startSec + (startGrace - grace); }
/* the end mark: a SQUAD_RELEASE naming "*" */
inline int IsReclaimEnd(const std::string& id) { return id == kNoteAllId ? 1 : 0; }
inline std::vector<char> EncodeReclaimEnd() { return EncodeRelease(std::string(kNoteAllId)); }
/* 1 = a take counts toward its sender's re-claim: one that runs the squad (BasisRuns), from a game not back yet */
inline int ReclaimNoted(int senderNotBack, int basis) { return (senderNotBack != 0 && BasisRuns(basis) != 0) ? 1 : 0; }
/* at the end mark, one squad: kReUnchanged - not that game's, or it has marks (a take of it already landed); kReRuns - re-claimed (it runs);
   kReRelease - not re-claimed (released, as at a link close) */
enum { kReUnchanged = 0, kReRuns = 1, kReRelease = 2 };
inline int ReclaimEndStep(int writerIsSender, int haveMarks, int reclaimed)
{
    if (writerIsSender == 0 || haveMarks != 0) return kReUnchanged;
    return reclaimed != 0 ? kReRuns : kReRelease;
}
/* fold 1 (M1): the take judge reads 'not back' as the list does - the writer counts as live, and a squad still maybe running as neither
   released nor only kept, so another game's take of it (or the holder's note) is refused until its writer re-claims it, its end mark
   releases it, or its SLOT GONE (RunsNow and Judge agree) */
inline void ApplyNotBack(JudgeIn* in, int haveMarks, int writerNotBack, int gone)
{
    if (in->registered == 0 || writerNotBack == 0) return;
    in->writerLive = 1;
    if (MaybeRunning(1, haveMarks, 1, gone) != 0) { in->writerReleased = 0; in->writerKeeper = 0; }
}
/* fold 1 (M2): a squad the batch re-claims is one this game runs NOW (read live at the send): it runs the strict majority of the awake
   squad's people, or some of them (a split squad) */
inline int ReclaimRunsNow(int mySlot, int runner, int runHere) { return (mySlot >= 0 && (runner == mySlot || runHere > 0)) ? 1 : 0; }
/* the end mark goes only once every claim of the batch went out (a failed send keeps the batch owed: its end mark would release that squad) */
inline int ReclaimEndMayGo(long long failedSends) { return failedSends == 0 ? 1 : 0; }
/* fold 1 (H1): a squad waiting for its list end or its runner's release whose only copy here is a refused wake queued for removal (put on
   ice, destroyed at the next removal pass) keeps waiting at the sweep - it is neither moved in nor dropped; the removal's end asks again
   (WakeDupSettledAsks), and the sweep then builds it (no copy left) or keeps a copy that stayed */
inline int SweepWaitOnDoomed(int waitAsk, int liveCopy, int doomedCopy) { return (waitAsk != 0 && liveCopy == 0 && doomedCopy != 0) ? 1 : 0; }
/* a refused wake's removal ended (removed, kept or given up): a waiting id is asked again through its release road */
inline int WakeDupSettledAsks(int waiting) { return waiting != 0 ? 1 : 0; }
/* the game's side: the batch goes once per WELCOME of this protocol, as soon as the link is up (owed until then) */
inline int ReclaimSendNow(int owed, int linkUp) { return (owed != 0 && linkUp != 0) ? 1 : 0; }
/* a squad the batch re-claims: a squad record written here, of a world NPC faction, that this game runs now (ReclaimRunsNow), not refused
   here and with no take out on this link */
inline int ReclaimWanted(int squadRec, int written, int npcFaction, int ranHere, int refusedHere, int takeOut)
{
    return (squadRec != 0 && written != 0 && npcFaction != 0 && ranHere != 0 && refusedHere == 0 && takeOut == 0) ? 1 : 0;
}

/* ---- T-1578 (H-T1578-grantovertakes, design C): THE GRANT'S VERSION HOLD ----
   A writer grant (a TAKE answered taken, writer or take-over) carries S, the world server's current version of the squad's record (the
   answer's seq). A game granted before the old writer's last copies reached it would send writes and deletes made from an older copy,
   and the world server refuses those as stale. So the granted game holds its squad saves, position notes, deletes and its release of
   that squad while the version it has filed for the record is below S; each copy that arrives (store.cpp StoreNoteRecordSeq) and the
   echo of its own write is the event that releases it - no timer. At the release the newest state goes on a base >= S: the delete when
   one is held (it supersedes a held save), else the newest save, then the newest position when it is newer than that save; the held
   release after it. What goes is what this game sent into the hold (its live state then), never the record filed here (the old
   writer's copy at S). T3467: the hold opens already when this game SENDS its take (S not known yet, GrantHoldAskStep) - a grant can take
   a minute to arrive on a slow link, and every write in between would be refused - unless this game holds the squad's grant on this
   link already (a re-confirmation). The answer fills S - a take-over or the registered writer's re-confirmation alike, held while the
   version filed is below S - or ends it: a refusal naming another writer drops it (a held delete is sent, for the world server to
   judge), 'nothing stored' releases it. */
inline int GrantHoldStarts(unsigned long long s, unsigned long long filed) { return (s != 0ULL && filed < s) ? 1 : 0; }   /* S 0: nothing stored */
inline int GrantHoldReleases(unsigned long long s, unsigned long long filed) { return filed >= s ? 1 : 0; }
enum { kGhSend = 0, kGhHold = 1 };
/* a squad record's save, position note, delete or release while a hold is on for it, the link up: held (a send with no link takes the
   outage's road as before) */
inline int GrantHoldSend(int held, int squadRec, int linkUp) { return (held != 0 && squadRec != 0 && linkUp != 0) ? kGhHold : kGhSend; }
enum { kGhGoNone = 0, kGhGoDelete = 1, kGhGoSave = 2, kGhGoPosition = 3 };
/* the world server's side: right after a take-over grant the stored copy at S goes to the new writer on the same ordered link (its arrival
   ends the hold), unless that link was already told S by the world server's own message to it (the seq echo of its own write, or an
   earlier grant's copy); stored 0: nothing stored or the record gone */
inline int GrantCopyDue(int stored, int linkHasS) { return (stored != 0 && linkHasS == 0) ? 1 : 0; }
/* what goes at the release (gone / save / pos = held): the delete, else the held save (then a newer held position, GrantHoldPosAfterSave),
   else the held position */
inline int GrantHoldReleaseRoad(int gone, int save, int pos)
{
    if (gone != 0) return kGhGoDelete;
    if (save != 0) return kGhGoSave;
    if (pos != 0) return kGhGoPosition;
    return kGhGoNone;
}
/* THE HOLD BOOK (store.cpp g_grantHold): one entry per squad - S (asked: not known yet, the take out), the highest seq seen for the record
   while held, and what is held (the newest save and the newest position note as sent, the delete with its stamp, the release). The steps below keep the book;
   store.cpp does the sends they name. recHere / recSeq: the record is in this game's table / its seq there. */
/* one held save (bytes) or position note (no bytes): the arguments it was sent with (store.cpp SendRecordAny) */
struct GrantHeldSend
{
    std::string squadSid, factionName; float x, y, z; long long stamp; int owner; unsigned flags; std::vector<char> bytes;
    GrantHeldSend() : x(0.0f), y(0.0f), z(0.0f), stamp(0), owner(0), flags(0u) {}
};
struct GrantHoldEntry
{
    unsigned long long s, seen; int asked, save, pos, gone, release; long long goneStamp; GrantHeldSend saveBody, posBody;
    GrantHoldEntry() : s(0ULL), seen(0ULL), asked(0), save(0), pos(0), gone(0), release(0), goneStamp(0) {}
};
typedef std::map<std::string, GrantHoldEntry> GrantHoldBook;
/* the version this game has filed: the record's seq when the record is here, else (its delete dropped it) the highest seq seen while held */
inline unsigned long long GrantHoldFiledOf(int recHere, unsigned long long recSeq, const GrantHoldEntry& h) { return recHere != 0 ? recSeq : h.seen; }
enum { kGhNoteNone = 0, kGhNoteStarted = 1, kGhNoteRaised = 2, kGhNoteRelease = 3 };
/* this game sent its take of a squad record (store.cpp SwSendTake): a hold opens with S not known (asked) - its saves, positions, delete
   and release wait for the answer. None when this game holds the squad's grant on this link already (granted: the take re-confirms it)
   or a hold is on already. 1 = opened. */
inline int GrantHoldAskStep(GrantHoldBook& b, const std::string& id, int granted, int squadRec, int recHere, unsigned long long recSeq)
{
    if (granted != 0 || squadRec == 0 || b.count(id) != 0) return 0;
    GrantHoldEntry& h = b[id];
    h.asked = 1; h.seen = recHere != 0 ? recSeq : 0ULL;
    return 1;
}
/* a grant carrying s arrived (takeover 0: the registered writer's re-confirmation). A hold opened at the take gets S: held on while the
   version filed is below s, else due (kGhNoteRelease); a hold on already has its S raised to s (never lowered), or - filed at or above
   s - is due; with none on, a take-over starts one (filed below s) and a re-confirmation none (its take opened none: the grant was held
   on this link already); nothing else changes */
inline int GrantHoldNoteStep(GrantHoldBook& b, const std::string& id, unsigned long long s, int takeover, int recHere, unsigned long long recSeq)
{
    const GrantHoldBook::iterator it = b.find(id);
    if (it == b.end() && takeover == 0) return kGhNoteNone;
    const unsigned long long filed = it != b.end() ? GrantHoldFiledOf(recHere, recSeq, it->second) : (recHere != 0 ? recSeq : 0ULL);
    if (it != b.end() && it->second.asked != 0)
    {
        it->second.asked = 0; it->second.s = s;
        return GrantHoldStarts(s, filed) != 0 ? kGhNoteStarted : kGhNoteRelease;
    }
    if (GrantHoldStarts(s, filed) == 0) return (it != b.end() && GrantHoldReleases(it->second.s, filed) != 0) ? kGhNoteRelease : kGhNoteNone;
    if (it != b.end()) { if (it->second.s < s) it->second.s = s; return kGhNoteRaised; }
    GrantHoldEntry& h = b[id];
    h.s = s; h.seen = filed;
    return kGhNoteStarted;
}
/* a copy or the echo of this game's write arrived at seq (applied first): 1 = the hold on it is due for release (never while asked) */
inline int GrantHoldSeenStep(GrantHoldBook& b, const std::string& id, unsigned long long seq, int recHere, unsigned long long recSeq)
{
    const GrantHoldBook::iterator it = b.find(id);
    if (it == b.end()) return 0;
    if (it->second.seen < seq) it->second.seen = seq;
    if (it->second.asked != 0) return 0;
    return GrantHoldReleases(it->second.s, GrantHoldFiledOf(recHere, recSeq, it->second));
}
/* the answer to the take out was a refusal while the hold is still asked (no grant came): kGhAskDrop (it names another writer: the held
   state would be refused), kGhAskRelease ('nothing stored': no version to wait for), kGhAskNone (no hold asked) */
enum { kGhAskNone = 0, kGhAskDrop = 1, kGhAskRelease = 2 };
inline int GrantHoldAskRefused(const GrantHoldBook& b, const std::string& id, int nothingStored)
{
    const GrantHoldBook::const_iterator it = b.find(id);
    if (it == b.end() || it->second.asked == 0) return kGhAskNone;
    return nothingStored != 0 ? kGhAskRelease : kGhAskDrop;
}
enum { kGhWhatSave = 1, kGhWhatPosition = 2, kGhWhatDelete = 3, kGhWhatRelease = 4 };
/* a send of the squad's save or position note (body: as sent), delete (its stamp) or release: 1 = held in the book (the newest kept) */
inline int GrantHoldTakeStep(GrantHoldBook& b, const std::string& id, int what, const GrantHeldSend* body, long long stamp, int squadRec, int linkUp)
{
    const GrantHoldBook::iterator it = b.find(id);
    if (GrantHoldSend(it != b.end() ? 1 : 0, squadRec, linkUp) != kGhHold) return 0;
    if (what == kGhWhatSave) { it->second.save = 1; if (body != 0) it->second.saveBody = *body; }
    else if (what == kGhWhatPosition) { it->second.pos = 1; if (body != 0) it->second.posBody = *body; }
    else if (what == kGhWhatDelete) { it->second.gone = 1; it->second.goneStamp = stamp; }
    else it->second.release = 1;
    return 1;
}
/* at the release, after the held save: the held position goes too when it was made after that save (its stamp newer) */
inline int GrantHoldPosAfterSave(const GrantHoldEntry& h) { return (h.pos != 0 && (h.save == 0 || h.posBody.stamp > h.saveBody.stamp)) ? 1 : 0; }
/* the release: the entry leaves the book; what was held, the version filed, the road (GrantHoldReleaseRoad) and the base a held delete
   goes on - the highest of the base it was made from (goneBaseNow), the version filed and the highest seen, so never below S */
struct GrantHoldGo { GrantHoldEntry h; unsigned long long filed; int road; unsigned long long goneBase; GrantHoldGo() : filed(0ULL), road(kGhGoNone), goneBase(0ULL) {} };
inline int GrantHoldReleaseStep(GrantHoldBook& b, const std::string& id, int recHere, unsigned long long recSeq, unsigned long long goneBaseNow, GrantHoldGo* out)
{
    const GrantHoldBook::iterator it = b.find(id);
    if (it == b.end()) return 0;
    out->h = it->second;
    out->filed = GrantHoldFiledOf(recHere, recSeq, it->second);
    b.erase(it);
    out->road = GrantHoldReleaseRoad(out->h.gone, out->h.save, out->h.pos);
    out->goneBase = goneBaseNow;
    if (out->goneBase < out->filed) out->goneBase = out->filed;
    if (out->goneBase < out->h.seen) out->goneBase = out->h.seen;
    return 1;
}
/* dropped (another game took the squad, or a refusal named another writer): 1 = an entry left the book; *gone = a delete was held, its
   stamp in *goneStamp (store.cpp sends it: the world server judges it, and its refusal takes it back) */
inline int GrantHoldDropStep(GrantHoldBook& b, const std::string& id, int* gone, long long* goneStamp)
{
    const GrantHoldBook::iterator it = b.find(id);
    *gone = 0; *goneStamp = 0;
    if (it == b.end()) return 0;
    *gone = it->second.gone; *goneStamp = it->second.goneStamp;
    b.erase(it);
    return 1;
}
/* a delete's stamp kept for the relink: the newer of the one already kept (queued during the outage) and the held one */
inline long long GoneStampNewer(int kept, long long keptStamp, long long heldStamp) { return (kept != 0 && keptStamp > heldStamp) ? keptStamp : heldStamp; }
/* every hold ends: on a new link (linkNew 1) a held delete goes to *goneUnsent (GoneStampNewer), a held save's id to *saves (a held delete
   supersedes it), a held release's id to *releases; the world's end (0) drops all. The book is emptied; the count of holds ended. */
inline long long GrantHoldDropAllStep(GrantHoldBook& b, int linkNew, std::map<std::string, long long>* goneUnsent, std::vector<std::string>* saves, std::vector<std::string>* releases)
{
    const long long n = (long long)b.size();
    if (linkNew != 0)
        for (GrantHoldBook::const_iterator it = b.begin(); it != b.end(); ++it)
        {
            if (it->second.gone != 0)
            {
                const std::map<std::string, long long>::const_iterator k = goneUnsent->find(it->first);
                (*goneUnsent)[it->first] = GoneStampNewer(k != goneUnsent->end() ? 1 : 0, k != goneUnsent->end() ? k->second : 0, it->second.goneStamp);
            }
            else if (it->second.save != 0) saves->push_back(it->first);
            if (it->second.release != 0) releases->push_back(it->first);
        }
    b.clear();
    return n;
}
/* A HELD DELETE MOVED TO THE RELINK LIST (GrantHoldDropAllStep, a new link): it was made while this game's take was out, so - as at the
   hold's own release (GrantHoldReleaseStep) - it names the version this game has when it is sent, not the one it was made from. Before the
   book empties, each such id's highest seen version is kept in *seen (raised, never lowered); HeldGoneSeenRaise raises it as copies and
   echoes arrive (a record not here too); the relink's send names HeldGoneBaseAtRelink. A plain outage delete is never listed here. */
inline void HeldGoneSeenCollect(const GrantHoldBook& b, std::map<std::string, unsigned long long>* seen)
{
    for (GrantHoldBook::const_iterator it = b.begin(); it != b.end(); ++it)
        if (it->second.gone != 0)
        {
            const std::map<std::string, unsigned long long>::iterator k = seen->find(it->first);
            if (k == seen->end()) (*seen)[it->first] = it->second.seen; else if (it->second.seen > k->second) k->second = it->second.seen;
        }
}
inline void HeldGoneSeenRaise(std::map<std::string, unsigned long long>& seen, const std::string& id, unsigned long long seq)
{
    const std::map<std::string, unsigned long long>::iterator k = seen.find(id);
    if (k != seen.end() && seq > k->second) k->second = seq;
}
/* the version the relink's send of a held delete names: the highest of the one it was made from, the highest seen, and the filed one */
inline unsigned long long HeldGoneBaseAtRelink(unsigned long long madeFrom, unsigned long long seen, unsigned long long filedNow)
{
    unsigned long long b = madeFrom;
    if (seen > b) b = seen;
    if (filedNow > b) b = filedNow;
    return b;
}
/* THE WORLD SERVER'S PER-LINK SENT BOOK: connection id -> record id -> the stored version last sent to that connection (a copy, or the
   seq echo of its own write). A connection's entries go with it (LinkSentGone at its disconnect). */
typedef std::map<unsigned, std::map<std::string, unsigned long long> > LinkSentBook;
inline int LinkSentHas(const LinkSentBook& b, unsigned conn, const std::string& id, unsigned long long seq)
{
    const LinkSentBook::const_iterator l = b.find(conn);
    if (l == b.end()) return 0;
    const std::map<std::string, unsigned long long>::const_iterator e = l->second.find(id);
    return (e != l->second.end() && e->second == seq) ? 1 : 0;
}
/* noted (a connection's list held at cap entries: a new record is not noted, an entry already there is updated) */
inline void LinkSentNote(LinkSentBook& b, unsigned conn, const std::string& id, unsigned long long seq, size_t cap)
{
    std::map<std::string, unsigned long long>& l = b[conn];
    const std::map<std::string, unsigned long long>::iterator e = l.find(id);
    if (e != l.end()) e->second = seq; else if (l.size() < cap) l[id] = seq;
}
/* noted as the newest version queued to that connection: an entry already there keeps the higher seq (an older copy queued after a newer
   one does not lower it - the connection was still sent the newer one); at cap entries a new record is not noted */
inline void LinkSentNoteNewest(LinkSentBook& b, unsigned conn, const std::string& id, unsigned long long seq, size_t cap)
{
    std::map<std::string, unsigned long long>& l = b[conn];
    const std::map<std::string, unsigned long long>::iterator e = l.find(id);
    if (e != l.end()) { if (seq > e->second) e->second = seq; } else if (l.size() < cap) l[id] = seq;
}
/* a stale refusal's stored copy: due when that connection was not sent this stored version (a newer stored version goes again); noted */
inline int StaleCopyStep(LinkSentBook& b, unsigned conn, const std::string& id, unsigned long long seq, size_t cap)
{
    if (LinkSentHas(b, conn, id, seq) != 0) return 0;
    LinkSentNote(b, conn, id, seq, cap);
    return 1;
}
inline void LinkSentGone(LinkSentBook& b, unsigned conn) { b.erase(conn); }
/* THE WORLD SERVER'S LAST WRITER OF EACH RECORD (store_main.cpp g_recWriterConn): the connection whose write last landed - a full save or
   a position note, each of which gives the record a new version - so that connection's own chain of writes made before their echoes
   came back is judged as its own (areafresh::ServerBaseJudge bySender); bounded: past cap entries a new record is not noted */
/* a landed position notes its sender only when the sender is the record's registered writer (a non-writer's position is taken when no
   live game holds the area, Judge kSwNoHolderPos - it starts no chain of the writer's) */
inline int LastWriterNotesPosition(int senderSlot, int writerSlot) { return (senderSlot >= 0 && senderSlot == writerSlot) ? 1 : 0; }
/* H-T1578-grantovertakes (T3467): does a frame waiting on a link's REST line concern record id (store_main.cpp GrantLineFor): its RECORD
   (recId: the id sendbound.h RecordFrameHead read; empty = unreadable), a SQUAD_WRITER or a RECORD_GONE naming it (each payload starts
   with the id: u32 length, bytes), or one of those that cannot be read. frame = the whole frame, its 5-byte header first. */
const unsigned kGrantLineRecord = 28u, kGrantLineGone = 32u;   /* = store_main.cpp MSG_RECORD / MSG_RECORD_GONE (checked there) */
inline int GrantLineHit(unsigned type, const std::string& recId, const std::vector<char>& frame, const std::string& id)
{
    if (type == kGrantLineRecord) return (recId.empty() || recId == id) ? 1 : 0;
    if (type != kMsgSquadWriter && type != kGrantLineGone) return 0;
    if (frame.size() < 9) return 1;
    unsigned n = 0; std::memcpy(&n, &frame[5], 4);
    if ((size_t)n > frame.size() - 9) return 1;
    return (n == id.size() && (n == 0 || std::memcmp(&frame[9], id.data(), n) == 0)) ? 1 : 0;
}
inline void LastWriterLanded(std::map<std::string, unsigned>& m, const std::string& id, unsigned conn, size_t cap) { if (m.size() < cap || m.count(id) != 0) m[id] = conn; }
inline int LastWriterIs(const std::map<std::string, unsigned>& m, const std::string& id, unsigned conn)
{
    const std::map<std::string, unsigned>::const_iterator w = m.find(id);
    return (conn != 0u && w != m.end() && w->second == conn) ? 1 : 0;
}

}   // namespace sqwreg

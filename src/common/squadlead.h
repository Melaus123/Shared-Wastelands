/* src/common/squadlead.h - T-1 B1 restructure (re-check N1-N5 of ff655c5, 2026-09-28): MSG_SQUAD_LEAD (57, reliable, session
 * protocol 85). ONE AUTHORITY, ONE ANNOUNCED VALUE: for every NPC squad a game runs members of, it announces the squad's acting
 * leader AS ITS OWN ENGINE CHOOSES IT (coopsquad::EngineLeaderChoice, computed once - the value it uses itself), the squad's
 * formal leader (+0xA0) and the members it runs - on first sight, on any change, and again to a new link. The other game uses
 * the announced acting leader AS IS (it never re-judges "standing" on its copies), so both games feed coopsquad::AgreedSquadLeader
 * the SAME pair. Replaces CONTEXT's member type 2 as the leader carrier (CONTEXT is otherwise unchanged).
 *
 *   squadKey u32 (the sender's own key for one of its squads, never 0) | acting u32 (0 = none) | formal u32 (0 = none)
 *   | seq u32 (the sender's announcement counter, never 0; the newest per squadKey wins)
 *   | cats i32 | hasCats u8 (T-1 B3 restructure, protocol 89: 1 = the sender runs the squad's formal leader - it is listed -
 *     and cats is the squad's Ownerships::money +0x88, the trade window's pot; 0 = no value, cats 0) | n u16 (<= 64)
 *   | n x u32 member uids the sender runs in that squad (none 0). n = 0: the sender runs no member of that squad any more.
 *
 * Pure: no engine memory, no Windows, no globals; the plugin (handoff.cpp) and the offline suite compile the same code.
 * C++03 (VS2010 v100).
 */
#pragma once

#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace coopsquad {

const size_t       kSquadLeadHead       = 23;   /* T-1 B3 restructure (protocol 89): 18 + cats i32 + hasCats u8 */
const unsigned int kSquadLeadMaxMembers = 64;

struct SquadLeadMsg
{
    unsigned int squadKey, acting, formal, seq;
    int cats;                            /* T-1 B3 restructure: the squad's money (hasCats 1), else 0 */
    unsigned char hasCats;               /* 1 = the sender runs the formal leader (listed) and read its pot */
    std::vector<unsigned int> members;   /* the uids the SENDER runs in that squad */
    SquadLeadMsg() : squadKey(0), acting(0), formal(0), seq(0), cats(0), hasCats(0) {}
};

const int kSquadLeadDecodeOk        = 0;
const int kSquadLeadDecodeTooShort  = 1;
const int kSquadLeadDecodeBadCount  = 2;   /* n above kSquadLeadMaxMembers */
const int kSquadLeadDecodeBadSize   = 3;   /* the payload is not exactly head + 4 n */
const int kSquadLeadDecodeBadKey    = 4;   /* squadKey or seq 0 */
const int kSquadLeadDecodeBadMember = 5;   /* a member uid 0 */
const int kSquadLeadDecodeBadFlag   = 6;   /* T-1 B3 restructure: hasCats neither 0 nor 1 */
const int kSquadLeadDecodeBadCats   = 7;   /* hasCats 1 without the formal leader listed, or hasCats 0 with cats */

/* T-1 B3 restructure: an announcement may carry the squad's money only from the game that runs its formal leader - it lists it. */
inline bool LeadCarriesCats(unsigned int formal, const std::vector<unsigned int>& members)
{
    if (formal == 0) return false;
    for (size_t i = 0; i < members.size(); ++i) if (members[i] == formal) return true;
    return false;
}

/* false (nothing appended) for a key or seq of 0, more than 64 members, or a member uid 0. */
inline bool EncodeSquadLead(std::vector<char>* b, const SquadLeadMsg& m)
{
    if (b == 0 || m.squadKey == 0 || m.seq == 0 || m.members.size() > kSquadLeadMaxMembers) return false;
    for (size_t i = 0; i < m.members.size(); ++i) if (m.members[i] == 0) return false;
    if (m.hasCats > 1 || (m.hasCats == 0 && m.cats != 0) || (m.hasCats == 1 && !LeadCarriesCats(m.formal, m.members))) return false;   /* T-1 B3 restructure */
    const unsigned short n = (unsigned short)m.members.size();
    const size_t at = b->size();
    b->resize(at + kSquadLeadHead + 4 * (size_t)n);
    char* p = &(*b)[at];
    std::memcpy(p, &m.squadKey, 4); std::memcpy(p + 4, &m.acting, 4); std::memcpy(p + 8, &m.formal, 4); std::memcpy(p + 12, &m.seq, 4);
    std::memcpy(p + 16, &m.cats, 4); std::memcpy(p + 20, &m.hasCats, 1);   /* T-1 B3 restructure */
    std::memcpy(p + 21, &n, 2);
    for (unsigned short i = 0; i < n; ++i) std::memcpy(p + kSquadLeadHead + 4 * (size_t)i, &m.members[i], 4);
    return true;
}

/* Nothing is written on a refusal. */
inline int DecodeSquadLead(const char* p, size_t size, SquadLeadMsg* out)
{
    if (p == 0 || out == 0 || size < kSquadLeadHead) return kSquadLeadDecodeTooShort;
    unsigned int key = 0, acting = 0, formal = 0, seq = 0; unsigned short n = 0; int cats = 0; unsigned char has = 0;
    std::memcpy(&key, p, 4); std::memcpy(&acting, p + 4, 4); std::memcpy(&formal, p + 8, 4); std::memcpy(&seq, p + 12, 4);
    std::memcpy(&cats, p + 16, 4); std::memcpy(&has, p + 20, 1);   /* T-1 B3 restructure */
    std::memcpy(&n, p + 21, 2);
    if (key == 0 || seq == 0) return kSquadLeadDecodeBadKey;
    if (n > kSquadLeadMaxMembers) return kSquadLeadDecodeBadCount;
    if (size != kSquadLeadHead + 4 * (size_t)n) return kSquadLeadDecodeBadSize;
    std::vector<unsigned int> mem(n);
    for (unsigned short i = 0; i < n; ++i)
    {
        std::memcpy(&mem[i], p + kSquadLeadHead + 4 * (size_t)i, 4);
        if (mem[i] == 0) return kSquadLeadDecodeBadMember;
    }
    if (has > 1) return kSquadLeadDecodeBadFlag;   /* T-1 B3 restructure */
    if ((has == 0 && cats != 0) || (has == 1 && !LeadCarriesCats(formal, mem))) return kSquadLeadDecodeBadCats;
    out->squadKey = key; out->acting = acting; out->formal = formal; out->seq = seq; out->cats = cats; out->hasCats = has;
    out->members.swap(mem);
    return kSquadLeadDecodeOk;
}

/* The receiver's book of the other game's announcements: one entry per sender squadKey (the newest seq wins), and for every uid
   the key of the newest announcement that lists it. A newer announcement for a key that no longer lists a uid drops that uid;
   n = 0 drops the key. The book is cleared with the link (a new link hears every announcement again). */
const int kLeadApplied = 0;   /* stored */
const int kLeadStale   = 1;   /* seq not newer than the stored one for that key: ignored */
const int kLeadDropped = 2;   /* n = 0: the key (and its uids) forgotten */
const int kLeadFull    = 3;   /* a new key past the cap: ignored */
const size_t kLeadBookCap = 65536;

struct PeerLeadEntry { unsigned int acting, formal, seq; int cats; unsigned char hasCats; std::vector<unsigned int> members; unsigned int sender; PeerLeadEntry() : acting(0), formal(0), seq(0), cats(0), hasCats(0), sender(0) {} };   /* T-1 B3 restructure: cats. M7a A1 build 1 [a1b1-sl0]: + sender, the announcing game's player key (fold 1 [a1b1f1-sl0] R8: two comments were on one line) */

class PeerLeadBook
{
public:
    /* M7a A1 build 1 [a1b1-sl1] (design 1.3 [review F7]): keyed by (SENDER, squadKey) - a squadKey and a seq are one game's own
       counters, so two games' announcements never replace each other; a uid follows the newest announcement listing it. */
    int Apply(const SquadLeadMsg& m) { return Apply(m, 0u); }
    int Apply(const SquadLeadMsg& m, unsigned int sender)
    {
        const unsigned long long bk = BookKey(sender, m.squadKey);
        std::map<unsigned long long, PeerLeadEntry>::iterator it = m_squads.find(bk);
        if (it != m_squads.end() && m.seq <= it->second.seq) return kLeadStale;
        if (it != m_squads.end()) Unlist(bk, it->second.members);
        if (m.members.empty())
        {
            if (it != m_squads.end()) m_squads.erase(it);
            return kLeadDropped;
        }
        if (it == m_squads.end() && m_squads.size() >= kLeadBookCap) return kLeadFull;
        PeerLeadEntry& e = m_squads[bk];
        e.acting = m.acting; e.formal = m.formal; e.seq = m.seq; e.members = m.members; e.sender = sender;   /* [a1b1-sl2] */
        e.cats = m.cats; e.hasCats = m.hasCats;   /* T-1 B3 restructure */
        for (size_t i = 0; i < m.members.size(); ++i) m_uidKey[m.members[i]] = bk;   /* a uid moved here from another key (or game) follows */
        return kLeadApplied;
    }
    /* The announcement that lists `uid` (the other game runs it), 0 = none. Valid until the next Apply / Clear. */
    const PeerLeadEntry* ForUid(unsigned int uid) const
    {
        std::map<unsigned int, unsigned long long>::const_iterator k = m_uidKey.find(uid);
        if (k == m_uidKey.end()) return 0;
        std::map<unsigned long long, PeerLeadEntry>::const_iterator e = m_squads.find(k->second);
        return e == m_squads.end() ? 0 : &e->second;
    }
    void Clear() { m_squads.clear(); m_uidKey.clear(); }
    size_t Squads() const { return m_squads.size(); }
    size_t Uids() const { return m_uidKey.size(); }
    /* T-1 B3 restructure: the squad's money for `uid` as the squad's formal leader - the newest announcement listing it, when that
       one names it formal leader and carries cats (the other game runs it). 0 = none. Valid until the next Apply / Clear. */
    const PeerLeadEntry* ForLeader(unsigned int uid) const
    {
        const PeerLeadEntry* e = ForUid(uid);
        return (e != 0 && e->hasCats == 1 && e->formal == uid) ? e : 0;
    }
    /* The formal leaders of every announcement that carries cats. */
    void CatsLeaders(std::vector<unsigned int>* out) const
    {
        out->clear();
        for (std::map<unsigned long long, PeerLeadEntry>::const_iterator it = m_squads.begin(); it != m_squads.end(); ++it)
            if (it->second.hasCats == 1 && it->second.formal != 0) out->push_back(it->second.formal);
    }
private:
    static unsigned long long BookKey(unsigned int sender, unsigned int squadKey) { return ((unsigned long long)sender << 32) | (unsigned long long)squadKey; }   /* [a1b1-sl5] */
    void Unlist(unsigned long long key, const std::vector<unsigned int>& members)
    {
        for (size_t i = 0; i < members.size(); ++i)
        {
            std::map<unsigned int, unsigned long long>::iterator u = m_uidKey.find(members[i]);
            if (u != m_uidKey.end() && u->second == key) m_uidKey.erase(u);   /* listed by a newer key since: kept */
        }
    }
    std::map<unsigned long long, PeerLeadEntry> m_squads;   /* [a1b1-sl6] (sender << 32 | squadKey) -> the newest announcement */
    std::map<unsigned int, unsigned long long> m_uidKey;
};

/* ---- T-1 B3 restructure (review F1 / F5 of 2534248; protocol 89): the squad's money ----
   The TAKING game (it runs the announced formal leader now). hasRec 0: the other game's last announcement for that leader
   (entrySeq / entryCats) is not written here yet - write it as it is (kCatsAbsolute), before this game announces the squad.
   hasRec 1: recSeq / recCats is the announcement last written; a newer one is the giving game's own change inside the hand-over
   round trip (both games run the leader until the ACK) - added as *delta (kCatsDelta), never overwritten; else kCatsNone. */
const int kCatsNone = 0, kCatsAbsolute = 1, kCatsDelta = 2;
inline int HandoverCatsAction(unsigned int entrySeq, int entryCats, int hasRec, unsigned int recSeq, int recCats, long long* delta)
{
    *delta = 0;
    if (hasRec == 0) return kCatsAbsolute;
    if (entrySeq <= recSeq) return kCatsNone;
    *delta = (long long)entryCats - (long long)recCats;
    return kCatsDelta;
}
/* The GIVING game: an XFER of a squad whose money it announces goes only when that announcement is current (sent in this very
   pass, or unchanged) - it then precedes the XFER on the same ordered reliable channel. 1 = the XFER may go. */
inline int HandoverXferMayGo(int carriesCats, int announceCurrent)
{
    return (carriesCats == 0 || announceCurrent != 0) ? 1 : 0;
}
/* The COPY game: the announced value against its copy squad's pot. inFlight 1 = this game's own priced requests against that pot
   are in flight (the local engine's move is a prediction): held, and written by the first pass after they settle. */
const int kPotEqual = 0, kPotHold = 1, kPotWrite = 2;
inline int CopyPotAction(int announced, int current, int inFlight)
{
    if (announced == current) return kPotEqual;
    return inFlight != 0 ? kPotHold : kPotWrite;
}

/* ---- T-1 B3 fold (money review of 97c1d61, 2026-09-29) ---- */
/* M1: the COPY branch never writes the other game's value into a pot this game announces cats for (announcedHere: one of this
   game's own squads' formal-leader pots) or into a squad with a member this game runs (memberRunHere) - a squad split between the
   games with a different formal leader on each made both games write each other's value into their own real pot. 1 = skip. */
inline int CopyPotOwnSkip(int announcedHere, int memberRunHere)
{
    return (announcedHere != 0 || memberRunHere != 0) ? 1 : 0;
}
/* M2 (the TAKING game): its absolute take-over write waits while this game's own priced requests against that pot are in flight
   (their local move is a prediction the write would wipe); a round-trip delta never wipes it and is not held. 1 = held. */
inline int TakeoverAdoptHeld(int action, int potInFlight)
{
    return (action == kCatsAbsolute && potInFlight != 0) ? 1 : 0;
}
/* M2 (the REQUESTING game): the keeper half of a refused / lapsed / cancelled priced request, decided from what was recorded at
   the SEND - ranAtSend 1 = this game ran the counter's keeper then (its own engine moved that real pot). kUndoNotRunner: handed
   over since - nothing is owed here, because this game never announced that prediction (KeeperPotAnnounced nets it out) and the
   holder, the runner now, pays its real pot only on acceptance. kUndoPotChanged: the squad's pot is another object - not written. */
const int kUndoNone = 0, kUndoApply = 1, kUndoNotRunner = 2, kUndoPotChanged = 3;
inline int KeeperUndoDecision(int ranAtSend, int runsNow, int samePot)
{
    if (ranAtSend == 0) return kUndoNone;
    if (runsNow == 0) return kUndoNotRunner;
    return samePot != 0 ? kUndoApply : kUndoPotChanged;
}
/* M2: the pot as this game ANNOUNCES it - `cur` less `predicted`, the sum of this game's own in-flight predicted moves on it (a
   purchase +price, a sale -price) recorded as run here at their send. 1 = *out; 2 = the pot was spent below the prediction,
   *out 0 (never negative); 0 = out of range, nothing announced. */
inline int SettledPotValue(int cur, long long predicted, int* out)
{
    const long long v = (long long)cur - predicted;
    if (v > 2147483647LL || v < -2147483647LL - 1LL) { *out = 0; return 0; }
    if (v < 0) { *out = 0; return 2; }
    *out = (int)v;
    return 1;
}
/* L1: the undo is a raw pot adjustment of exactly the price, never the engine's afford-checked takeMoney. trade 1 (a purchase: the
   keeper had gained the price) takes it back, never below 0 - what the pot cannot give is *shortfall (owner 106's saleDebitShort
   rule), and a pot at or below 0 is never raised; any other trade (a sale: the keeper had paid the price) gives it back.
   1 = *newPot to write (it may equal cur); 0 = no price, or out of range - nothing written. */
inline int KeeperUndoTarget(int cur, int trade, int price, int* newPot, int* shortfall)
{
    *newPot = cur; *shortfall = 0;
    if (price <= 0) return 0;
    if (trade == 1)
    {
        if (cur <= 0) { *shortfall = price; return 1; }
        if (cur < price) { *newPot = 0; *shortfall = price - cur; return 1; }
        *newPot = cur - price;
        return 1;
    }
    const long long v = (long long)cur + (long long)price;
    if (v > 2147483647LL) return 0;
    *newPot = (int)v;
    return 1;
}
/* M3 (the GIVING game, at the ACK): before a formal leader whose squad carries cats (has) is released, its pot is re-read; a value
   other than the last sent goes as a final announcement (the taker adds it as a round-trip delta). 1 = send. */
inline int FinalAnnounceDue(int has, int lastSentCats, int readOk, int cur)
{
    return (has != 0 && readOk != 0 && cur != lastSentCats) ? 1 : 0;
}
/* L3: an XFER resend goes only from a pass that ran its squads (passRan), and for a squad seen in it only when a first send
   would (gate = HandoverXferMayGo) - after a reconnect the re-announcements precede the resends. A squad not seen: as before. */
inline int ResendMayGo(int passRan, int squadSeen, int gate)
{
    if (passRan == 0) return 0;
    return squadSeen != 0 ? gate : 1;
}
/* L4: the record's carries-cats flag once `releasedUid` is released - cleared when it is the record's formal leader. */
inline int LeadHasAfterRelease(unsigned int recordFormal, unsigned int releasedUid, int has)
{
    return (has != 0 && recordFormal == releasedUid) ? 0 : has;
}

/* ---- T-799 (owner 793 a and its clarification): shopkeepers with no money or no goods ---- */
/* D1, THE MONEY-KNOWN MARK. A squad pot's money is known on this game once the engine's restock ran here (it SETS the pot), the
   other game's announced value was written into it (a copy write, the take-over adoption, the area holder's restock - D4), the
   engine read the group's saved money itself (kMoneyEvEngineLoaded: the state record's "money", 0x623BB0, for a group the engine
   loaded from the save by itself), or the group was made or overridden from one of the mod's records that carries its money and
   that money went in (kMoneyEvRecordApplied). A group made or overridden from a record that does not carry it (an older record), or
   whose money did not go in, holds whatever that load left - often 0 - so its mark is cleared (kMoneyEvRecordNoMoney); a freed pot's
   mark goes with it (kMoneyEvGone - its address may be reused). While the mark is unset this game's announcement carries no money
   (hasCats 0) and every copy keeps its own value. A group the engine loaded from a save made while its money was not known on this
   game (kMoneyEvSavedUnknown: its world id is in the list written beside that save, MoneyUnknownAtSave) holds that unknown value
   again - its mark is cleared too. */
const int kMoneyEvNone = 0, kMoneyEvRestockHere = 1, kMoneyEvPeerWritten = 2, kMoneyEvEngineLoaded = 3, kMoneyEvRecordApplied = 4,
          kMoneyEvRecordNoMoney = 5, kMoneyEvGone = 6, kMoneyEvSavedUnknown = 7;
const int kMoneyEvKinds = 8;
inline int MoneyKnownAfter(int known, int ev)
{
    if (ev == kMoneyEvRecordNoMoney || ev == kMoneyEvGone || ev == kMoneyEvSavedUnknown) return 0;
    return (known != 0 || ev == kMoneyEvRestockHere || ev == kMoneyEvPeerWritten || ev == kMoneyEvEngineLoaded || ev == kMoneyEvRecordApplied) ? 1 : 0;
}
/* 1 = all this game knows of the pot's money is what a save held (the engine's own read of it): it is as old as that save, so a shop
   record that names the squad comes before it (shoprec::HomeMoneyStep). Any other event ends that. */
inline int MoneyFromSaveAfter(int fromSave, int known, int ev)
{
    if (ev == kMoneyEvNone) return fromSave;
    return (ev == kMoneyEvEngineLoaded && (known == 0 || fromSave != 0)) ? 1 : 0;
}
/* The road a group's people container was read by (store.cpp detour_loadFromDisk). kLoadRoadRecord: one of the mod's notebook
   records, read in place of the save's file (a LOAD-OVERRIDE). kLoadRoadEngineFile: the save's own file. kLoadRoadOwnOverlay: the
   player's own record, or a pending strip's copy of the save's file, read in place of it. A people container does not hold the
   squad's money - the engine saves and loads it in the squad's state record - so on the last two roads the pot holds what the
   engine read from the save's state record, the same as on the save's own file. */
const int kLoadRoadEngineFile = 0, kLoadRoadRecord = 1, kLoadRoadOwnOverlay = 2;
/* The event a group's people container load gives its pot (the engine's own read of the saved money comes earlier, when the platoon
   is made from its state record). A record read in: known when it carried the money and the write took, else cleared. Any other
   road: the FIRST load this world of a group the mod did not make (firstLoad 0 for one CreateUnknownSquad made) that is not a
   context platoon (another game's people, carried by SPAWN, whose money only that game's copy writes give) is the engine's own read
   of the save - known, unless that save was made while the group's money was not known here (listedUnknown), which clears it. Any
   later load leaves the mark as it is. */
inline int LoadMoneyEvent(int road, int carried, int applied, int firstLoad, int context, int listedUnknown)
{
    if (road == kLoadRoadRecord) return (carried != 0 && applied != 0) ? kMoneyEvRecordApplied : kMoneyEvRecordNoMoney;
    if (firstLoad == 0 || context != 0) return kMoneyEvNone;
    return (listedUnknown != 0) ? kMoneyEvSavedUnknown : kMoneyEvEngineLoaded;
}
/* THE LIST BESIDE A SAVE (store.cpp, "multiplayer.money" in the save's folder): the world ids of the groups whose money was not known
   on this game when the save was made - the engine saved whatever their pots held (often 0), and its own load of that save must not
   make it known. A group whose money this world decided (made here, or its load seen) is listed by its mark now; one never loaded
   this world is listed as the loaded save's list had it (its state record still holds what that save held). */
inline int MoneyUnknownAtSave(int decided, int known, int listedAtLoad)
{
    return (decided != 0) ? (known == 0 ? 1 : 0) : (listedAtLoad != 0 ? 1 : 0);
}
const char* const kMoneyListHead = "money-unknown 1";
inline std::string EncodeMoneyList(const std::set<std::string>& ids)
{
    std::string s = std::string(kMoneyListHead) + "\n";
    for (std::set<std::string>::const_iterator it = ids.begin(); it != ids.end(); ++it)
        if (!it->empty() && it->find('\n') == std::string::npos && it->find('\r') == std::string::npos) s += *it + "\n";
    return s;
}
/* false (and *ids empty) = not a list this build wrote: no head line */
inline bool DecodeMoneyList(const std::string& text, std::set<std::string>* ids)
{
    ids->clear();
    size_t at = 0;
    bool head = false;
    while (at < text.size())
    {
        size_t e = text.find('\n', at);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(at, e - at);
        if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
        at = e + 1;
        if (!head)
        {
            if (line != kMoneyListHead) return false;
            head = true;
            continue;
        }
        if (!line.empty()) ids->insert(line);
    }
    return head;
}
/* A group made from a record (store.cpp CreateUnknownSquad): known only when the record carried the money and the engine's read put
   it into the new pot. */
inline int MadeMoneyEvent(int carried, int applied)
{
    return (carried != 0 && applied != 0) ? kMoneyEvRecordApplied : kMoneyEvRecordNoMoney;
}
/* What a record's save does with its squad record's money field (store.cpp RecordMoneyPut / RecordMoneyTake): the pot's money is put
   when it is carried; when it is not, a field already there (brought by a record read into that container) is taken out, so a pot
   whose money is unknown never goes out with an older value; after the save the container's field is given back as it was. */
const int kRecFieldKeep = 0, kRecFieldSet = 1, kRecFieldErase = 2, kRecFieldRestore = 3;
inline int RecMoneyFieldAtSave(int carry, int had)
{
    return (carry != 0) ? kRecFieldSet : (had != 0 ? kRecFieldErase : kRecFieldKeep);
}
inline int RecMoneyFieldAfterSave(int atSave, int had)
{
    if (atSave == kRecFieldKeep) return kRecFieldKeep;
    return (had != 0) ? kRecFieldRestore : kRecFieldErase;
}
/* D2: a record this game writes carries the group's money only when its pot was read and its money is known here - an unknown 0
   written into a record would come back as known. */
inline int RecordCarriesMoney(int potRead, int moneyKnown)
{
    return (potRead != 0 && moneyKnown != 0) ? 1 : 0;
}
/* 1 = the announcement carries the pot: it was read AND its money is known here. */
inline int AnnounceCarriesMoney(int potRead, int moneyKnown)
{
    return (potRead != 0 && moneyKnown != 0) ? 1 : 0;
}
/* THE MONEY OF A SQUAD THIS GAME'S OWN ENGINE MADE. The engine gives a new squad its money while it makes the squad's people (each one's
   pay SETS the pot); no load, restock or message tells this game of it, so the pot is not known. The announce pass of the game that runs
   the squad's leader asks here for such a pot (handoff.cpp MoneyMadeHereLook). kMadeHereMark: the pot holds this engine's own figure -
   it is marked as a save's money is (kMoneyEvEngineLoaded: known, and every stored figure still comes before it). Any other answer leaves
   it not known, so no money goes out and every copy keeps its value:
     kMadeHereDecided       a load or a record already decided this squad's money and left it not known (made from a record without the
                            money it holds 0, which must never replace a good figure).
     kMadeHereCopy          the squad was built here for another game's squad, or its state did not read: no engine gave its pot a figure.
     kMadeHereSavedUnknown  the loaded save lists its money as not known, or that list was not read and the squad came from the save.
     kMadeHereStored        a shop record carries its money, or that cannot be told yet: the shop pass puts the stored money in first
                            (shoprec::HomeMoneyStep). Told before that, the holder of the home's area would write the new pay over it.
     kMadeHereEmptyShop     a shop keeper's pot of 0: known, the empty-shop repair (KeeperRepairWhy) would refill a shop nobody judged. */
const int kMadeHereMark = 0, kMadeHereDecided = 1, kMadeHereCopy = 2, kMadeHereSavedUnknown = 3, kMadeHereStored = 4, kMadeHereEmptyShop = 5;
const int kMadeHereKinds = 6;
inline int MoneyMadeHere(int decided, int copy, int savedUnknown, int stored, int shopKeeper, int money)
{
    if (decided != 0) return kMadeHereDecided;
    if (copy != 0) return kMadeHereCopy;
    if (savedUnknown != 0) return kMadeHereSavedUnknown;
    if (stored != 0) return kMadeHereStored;
    return (shopKeeper != 0 && money == 0) ? kMadeHereEmptyShop : kMadeHereMark;
}
/* THE MONEY OF A SQUAD WHOSE RECORD CARRIES NONE (no money field; a squad that spent all its money has the field with 0). Such a record was
   written while no game knew the figure; the squad made from it holds 0 and every copy what its own engine gave it. The game that runs the
   squad works out what the plain game would have given it, once, and the next record carries it.
   WageFigure: the engine makes a squad's people list by list, in the order of WageListName, and each new person SETS the pot to his
   template's "wages" (0 too), so the last one made decides. made = the squad template's entries in that order; here = a person of that
   template is in the squad; count = how many the entry asks for. The pot stays when a person dies, so an entry of the lists after the
   random picks that asks for 1 or more counts with nobody of it left: the engine always makes at least one. Not a unique person: the
   engine makes none when he is already dead. 0 = not told: nobody of the squad matches, a person no list names (strangers), a unique
   person who is not here would decide otherwise, or the last is one of several random picks whose wages differ (their order is not known). */
const int kWageLists = 6, kWageListPicks = 1;
inline const char* WageListName(int i)
{
    static const char* const n[kWageLists] = { "leader", "choosefrom list", "squad", "squad2", "animals", "animals2" };
    return (i >= 0 && i < kWageLists) ? n[i] : "";
}
struct WageEntry { int list, wage, here, count, unique; };
inline int WageRowMade(const WageEntry& e) { return (e.here != 0 || (e.list > kWageListPicks && e.count >= 1 && e.unique == 0)) ? 1 : 0; }
inline int WageFigure(const std::vector<WageEntry>& made, int strangers, int* money)
{
    *money = 0;
    int last = -1, here = 0;
    for (size_t i = 0; i < made.size(); ++i)
    {
        if (made[i].here != 0) here = 1;
        if (WageRowMade(made[i]) != 0) last = (int)i;
    }
    if (strangers != 0 || here == 0 || made[(size_t)last].wage < 0) return 0;
    for (size_t i = (size_t)last + 1; i < made.size(); ++i)
        if (made[i].unique != 0 && made[i].list > kWageListPicks && made[i].count >= 1 && made[i].wage != made[(size_t)last].wage) return 0;
    if (made[(size_t)last].list == kWageListPicks)
        for (size_t i = 0; i < made.size(); ++i)
            if (made[i].here != 0 && made[i].list == kWageListPicks && made[i].wage != made[(size_t)last].wage) return 0;
    *money = made[(size_t)last].wage;
    return 1;
}
/* What the game that runs such a squad does with it. noted: 0 = its record carried money, or it is another game's; 1 = noted, but its
   people were not counted the same kNoFigurePasses passes in a row or its area's records are not all in; 2 = ready. due: money another game sent
   is not put in yet. shop: the shop record of its home carries its money, or that is not known yet; vendor: the engine's restock gives its money.
   stored: the squad's newest record: 1 carries money after all, 2 and above cannot be told. A pot above 0 holds money it earned: kept. */
const int kNoFigurePasses = 10;
/* one pass that counted `now` people: 1 = the same count kNoFigurePasses passes in a row, this one included */
inline int NoFigureHeld(int* people, int* passes, int now)
{
    if (*people != now) { *people = now; *passes = 0; }
    return (++*passes >= kNoFigurePasses) ? 1 : 0;
}
const int kNoFigNone = 0, kNoFigWait = 1, kNoFigStored = 2, kNoFigPot = 3, kNoFigWage = 4;
inline int MoneyNoFigure(int noted, int due, int shop, int vendor, int stored, int pot, int wageTold)
{
    if (noted == 0) return kNoFigNone;
    if (noted != 2 || due != 0 || shop != 0 || vendor != 0 || stored >= 2 || pot < 0) return kNoFigWait;
    if (stored == 1) return kNoFigStored;
    return (pot > 0) ? kNoFigPot : (wageTold != 0) ? kNoFigWage : kNoFigWait;
}
/* D3, THE KEEPER REPAIR: which keeper gets the engine's own restock NOW (its refresh deadline moved to the past, so the engine's
   next update pass stocks the counters and sets the money). Only the game that runs the group (its formal leader) and holds the
   shop's area repairs (KeeperRepairGo), once per load per group, and never while a take-over adoption of the other game's value is
   due (that write is the known value). Money unknown: repaired whatever the counters hold (owner 793 a) - but only for a group whose
   money this world was decided (decided: made here, or its load seen by this game in a multiplayer role); a group loaded while this
   game was single player, before the role changed, or whose background load is not yet decided was never judged and is not
   repaired. Money known: repaired only when the pot is 0 AND the counters hold 0 items (stock: items on the shop's counters, < 0 not
   read - asked again next pass). */
const int kKeeperRepairNone = 0, kKeeperRepairMoneyUnknown = 1, kKeeperRepairEmpty = 2;
inline int KeeperRepairWhy(int runsGroup, int repairedThisLoad, int adoptDue, int potRead, int decided, int moneyKnown, int money, long long stock)
{
    if (runsGroup == 0 || repairedThisLoad != 0 || adoptDue != 0 || potRead == 0) return kKeeperRepairNone;
    if (moneyKnown == 0) return (decided != 0) ? kKeeperRepairMoneyUnknown : kKeeperRepairNone;
    return (money == 0 && stock == 0) ? kKeeperRepairEmpty : kKeeperRepairNone;
}
inline int KeeperRepairGo(int why, int holdsArea)
{
    return (holdsArea != 0) ? why : kKeeperRepairNone;
}
/* D5 (T-801), A SALE NO COUNTER HAS ROOM FOR: single player takes it - the keeper pays and the item is destroyed (F1213 / F1881:
   the trade window's stand-in list grows, the sale pays, a copy no shop container takes is destroyed - for town shops, shop counters
   and wandering traders alike). The holder does the same when none of the stock took a unit (got 0), no add faulted, the quantity
   was read and the item was made (resolved < 0: the sale's stock loop never ran - not taken). Owner 1767 a (D5 completion): the road
   taken - kNoRoomCounters a town shop whose counters resolved (D5), kNoRoomNoCounter a town shop with no counter found (G2: the
   building has no interior or its contents list could not be read - the engine's stand-in list is empty, it pays and destroys),
   kNoRoomPacks a wandering trader's packs (G1). kNoRoomNot = not this road. Fold 1 (F1): no counter found is the base game's empty
   list only when the home's walk read cleanly (stockClean 1: the walk read whole, or the home has no interior - setupstock.h
   kHomeWalkRead / kHomeWalkNoInterior); a torn or faulted walk is this game's own read failure and keeps the refusal. stockClean is
   not asked when counters resolved (D5 unchanged) or of a caravan (its request names packs that resolved). */
const int kNoRoomNot = 0, kNoRoomCounters = 1, kNoRoomNoCounter = 2, kNoRoomPacks = 3;
inline int SellNoRoomRoad(int resolved, int got, int faulted, int qtyUnread, int itemMade, int caravan, int stockClean)
{
    if (resolved < 0 || got != 0 || faulted != 0 || qtyUnread != 0 || itemMade == 0) return kNoRoomNot;
    if (caravan != 0) return kNoRoomPacks;
    if (resolved > 0) return kNoRoomCounters;
    return (stockClean != 0) ? kNoRoomNoCounter : kNoRoomNot;
}
/* 1 = the sale is taken with no room (any road above). */
inline int SellNoRoomTaken(int resolved, int got, int faulted, int qtyUnread, int itemMade, int caravan, int stockClean)
{
    return (SellNoRoomRoad(resolved, got, faulted, qtyUnread, itemMade, caravan, stockClean) != kNoRoomNot) ? 1 : 0;
}
/* Fold 1 (F1): a home's walk (setupstock.h: 0 torn, 1 read, 2 no interior) is clean when it read whole or found no interior. */
inline int HomeWalkClean(int walk) { return (walk == 1 || walk == 2) ? 1 : 0; }
/* Fold 1 (F3): THE UNITS A SALE'S UNDO TAKES BACK OFF THE STOCK (items.cpp ShopUndoRow): a sale taken with no room (destroyed 1)
   left nothing on the stock - 0, only the price comes back; a stack paid whole (destroyed 2, G3) left keptN units; a plain sale n. */
inline int SellUndoUnits(int destroyed, int keptN, int n)
{
    if (destroyed == 1) return 0;
    return (destroyed == 2) ? keptN : n;
}
/* Fold 1 (F3): G2's money publish with no counter to name the keeper by (items.cpp ShopPotPublish) - announced only by the game that
   runs the keeper (its uid read and this game's), as KeeperPublishCounter does; a copy here is never announced. */
inline int NoPieceKeeperAnnounce(int keeperFound, unsigned int keeperUid, int uidMine)
{
    return (keeperFound != 0 && keeperUid != 0 && uidMine != 0) ? 1 : 0;
}
/* T-801 G3, A STACK THE STOCK TOOK ONLY PART OF: the engine moves one unit per right-click call and shift-click repeats it, so every
   unit is paid; a unit no container takes is destroyed (F1881). The holder pays the whole count, keeps what fit and destroys the
   rest when the stock took some but not all (0 < got < n), no add faulted, the quantity was read and the item was made. 1 = taken
   whole; 0 = not this road (a fault or an unread quantity keeps the partial sale: the rest goes back to the seller). */
inline int SellRestTaken(int n, int got, int faulted, int qtyUnread, int itemMade)
{
    return (got > 0 && got < n && faulted == 0 && qtyUnread == 0 && itemMade != 0) ? 1 : 0;
}
/* D4, A RESTOCK ON THE AREA'S HOLDER REACHES THE GAME THAT RUNS THE KEEPER. The engine restocks a shop on the game that holds its
   area (items.cpp ItRestockHolder), whichever game runs the keeper's formal leader. When another game runs it, the holder sends the
   money its restock set (MSG_KEEPER_RESTOCK) to the leader's owner, which writes it into its pot (known there: kMoneyEvPeerWritten)
   and announces it as usual - so the runner's pot is not left where its load left it. 1 = send: the restock ran here, the leader's
   uid is known and the leader is another game's. */
inline int HolderRestockSend(int ranHere, int leaderMine, int leaderKnown)
{
    return (ranHere != 0 && leaderKnown != 0 && leaderMine == 0) ? 1 : 0;
}
/* The runner's answer to an arrived restock: kHrApply when this game runs the leader and read its pot; kHrNotRunner when it does not
   (a hand-over in flight) - the message goes on to the leader's owner as this game knows it, at most kHolderRestockResendCap times
   per leader between two restocks written (HolderRestockResend); kHrUnread when the pot is unread (dropped, counted). */
const int kHrApply = 1, kHrNotRunner = 2, kHrUnread = 3;
inline int HolderRestockApply(int leaderMine, int potRead)
{
    if (leaderMine == 0) return kHrNotRunner;
    return (potRead != 0) ? kHrApply : kHrUnread;
}
const int kHolderRestockResendCap = 4;
inline int HolderRestockResend(int resentSoFar)
{
    return (resentSoFar < kHolderRestockResendCap) ? 1 : 0;
}
/* THE RESTOCK AS A CHANGE TAKEN AT ITS ARRIVAL. The holder's restock and its answers to this game's priced requests come from the
   holder by the same reliable road, in order, so at the restock's arrival every priced request of this game still in flight on the
   pot is applied by the holder AFTER its restock. The pot as this game announces it (the pot less those requests' predicted moves)
   must then equal the restocked money: the change owed is cats - announced, taken at the arrival and added to the pot at the next
   safe point, so every move made here after the arrival (an accepted request, a refused one's undo, a new trade) stays in it. */
inline long long HolderRestockDelta(int cats, int announcedAtArrival)
{
    return (long long)cats - (long long)announcedAtArrival;
}
/* 1 = *want is the pot after the change; 0 = out of the pot's range (nothing written) */
inline int HolderRestockWant(int cur, long long delta, int* want)
{
    const long long w = (long long)cur + delta;
    if (w > 2147483647LL || w < -2147483647LL - 1LL) return 0;
    *want = (int)w;
    return 1;
}
/* MSG_KEEPER_RESTOCK: u32 formal leader uid | i32 money, little-endian, exactly 8 bytes. A leader of 0 is neither encoded nor read. */
struct KeeperRestockMsg
{
    unsigned int leader;
    int cats;
    KeeperRestockMsg() : leader(0), cats(0) {}
};
const size_t kKeeperRestockSize = 8;
inline bool EncodeKeeperRestock(std::vector<char>* b, const KeeperRestockMsg& m)
{
    b->clear();
    if (m.leader == 0) return false;
    const unsigned int u[2] = { m.leader, (unsigned int)m.cats };
    for (int i = 0; i < 2; ++i)
        for (int k = 0; k < 4; ++k) b->push_back((char)((u[i] >> (8 * k)) & 0xFFu));
    return true;
}
inline bool DecodeKeeperRestock(const char* p, size_t n, KeeperRestockMsg* out)
{
    if (p == 0 || n != kKeeperRestockSize) return false;
    unsigned int u[2] = { 0u, 0u };
    for (int i = 0; i < 2; ++i)
        for (int k = 0; k < 4; ++k) u[i] |= (unsigned int)(unsigned char)p[4 * i + k] << (8 * k);
    if (u[0] == 0) return false;
    out->leader = u[0]; out->cats = (int)u[1];
    return true;
}

/* ---- T-478 step 5 (T2017: B's selling confirm stayed disabled - the slaver's squad money below the price) ---- */
/* TEST-ONLY lever `npcmoney <amount> <uid | name:<Name> | spawned:<Template>[#k]>` (DEV build, items.cpp NpcMoneyCommand): the
   money of the NPC squad that character is in (its squad pot) becomes <amount> on the game that runs the squad's formal leader - the
   game whose MSG_SQUAD_LEAD carries the pot to every copy. Refused, in this order: an amount outside 0..kNpcMoneyMax; no live
   character here; a copy (the runner's game must set it); a squad whose formal leader another game runs (that game announces the
   pot and would write this one back); a pot that does not read as an NPC squad's (a player faction's purse, a stand-in, no squad -
   KeeperPot's own refusals); a keeper squad whose money a shop record carries (the record sets the pot back - keepermoney's road). */
const int kNpcMoneyOk = 0, kNpcMoneyBadAmount = 1, kNpcMoneyNotHere = 2, kNpcMoneyCopy = 3, kNpcMoneyLeaderCopy = 4,
          kNpcMoneyNoPot = 5, kNpcMoneyShopRecord = 6;
const long long kNpcMoneyMax = 2000000000LL;
inline int NpcMoneyGate(long long amount, int live, int namedMine, int leaderMine, int potRead, int shopRecorded)
{
    if (amount < 0 || amount > kNpcMoneyMax) return kNpcMoneyBadAmount;
    if (live == 0) return kNpcMoneyNotHere;
    if (namedMine == 0) return kNpcMoneyCopy;
    if (leaderMine == 0) return kNpcMoneyLeaderCopy;
    if (potRead == 0) return kNpcMoneyNoPot;
    if (shopRecorded != 0) return kNpcMoneyShopRecord;
    return kNpcMoneyOk;
}
inline const char* NpcMoneyWhy(int g)
{
    switch (g)
    {
    case kNpcMoneyOk:         return "set";
    case kNpcMoneyBadAmount:  return "the amount is outside 0..2000000000";
    case kNpcMoneyNotHere:    return "no live character with that uid on this game";
    case kNpcMoneyCopy:       return "a copy here - the game that runs it must set it";
    case kNpcMoneyLeaderCopy: return "another game runs the squad's formal leader - that game announces the squad's money and must set it";
    case kNpcMoneyNoPot:      return "the squad's money does not read as an NPC squad's (a player's faction, a stand-in or no squad)";
    case kNpcMoneyShopRecord: return "a shop record carries this keeper squad's money - use keepermoney";
    default:                  return "?";
    }
}
}   /* namespace coopsquad */

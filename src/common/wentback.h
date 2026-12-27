#pragma once
/* A JOIN INTO A WORLD THAT WENT BACK - the pure rules (store.cpp does the work).
   The host loaded an earlier save of the world, so the world server holds every player's records as they were in that save, and this
   player's own save on this computer may hold squads, people, money, research and map knowledge the world no longer knows. The world server
   wins: the game runs Kenshi's IMPORT GAME from that save, but only as the ground a new world is built on - each squad of the save the
   server knows loads its people from the server's record, a squad the server does not know is left out, a squad only the server knows is
   built from its record, and money, research, map knowledge, standings and settings come from the records.
   Nothing this game holds goes up, and nothing is saved, until the player's people in the running world are the ones the records name. A
   check that does not pass ends the join.
   Compiled into the game and the offline suite. C++03 (VS2010). */
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "ownrec.h"
#include "worldreset.h"

namespace wentback {

/* ---- the join's course ---- */
enum Phase
{
    kIdle = 0,       /* no such join */
    kDecided = 1,    /* decided at the WELCOME: the save on this computer is from before the world went back */
    kImporting = 2,  /* let through at the load gate: the import runs, the world is built, the people are checked */
    kPassed = 3,     /* the people in the world are the records' */
    kFailed = 4      /* the check failed: the game shows its box and is left */
};
/* 1 = no record of this player is written or sent and no save is made */
inline int Holds(int phase) { return (phase == kImporting || phase == kFailed) ? 1 : 0; }
inline const char* PhaseName(int p) { return p == kIdle ? "idle" : p == kDecided ? "decided" : p == kImporting ? "importing" : p == kPassed ? "passed" : p == kFailed ? "failed" : "?"; }
/* 1 = this join is one: the save's world id is followed by a step back (coopstore::StoreWelcomeWentBackFor), or a DEV build's switch asks */
inline int JoinWentBack(int byHistory, int asked) { return (byHistory != 0 || asked != 0) ? 1 : 0; }
/* 1 = the save on this computer is the ground of the join. A profile the world has as never played has no records there: its player starts as
   a new one, whatever saves are on this computer. */
inline int CarryWanted(int wentBack, int neverPlayed) { return (wentBack != 0 && neverPlayed != 0) ? 0 : 1; }
/* the import's tick boxes: none. Research, squads, map, money and standings come from the records. */
inline unsigned int ImportFlags() { return worldreset::kImportScreenBit; }
/* ONE RECORDS STORE FOLDER belongs to one world id: the store of the world as it was is never copied (0 = no copy owed) */
inline int StoreCopyOwed(int wentBack) { return wentBack != 0 ? 0 : 1; }

/* when the save the world went back to was MADE: the newest row of the WELCOME's history that is a loaded save (0 = none) */
template <class Rows> inline unsigned long long WentBackAt(const Rows& rows, unsigned int wentBackBit)
{
    unsigned long long at = 0;
    for (size_t i = 0; i < rows.size(); ++i) if ((rows[i].flags & wentBackBit) != 0) at = rows[i].at;
    return at;
}

/* ---- the squads of quick.save ----
   Kenshi builds the player's squads from quick.save's squad records and leaves out one named exactly kDeadSquadName (its own dead-body
   squad), so a record renamed to it in memory is a squad that is not built. */
const char* const kDeadSquadName = "__DEAD_SQUAD__";
struct SaveSquad
{
    std::string sid, name;   /* the record's "platoon stringID" and its own name */
    int player;              /* 1 = the player's faction */
    SaveSquad() : player(0) {}
};
/* the squads the import would build, as the records name them: squad key -> the squad's id. A squad with no id has no key: it is never one of
   the server's, so it is left out by RecordStep. Of two with one key the first counts. */
inline std::map<std::string, std::string> SaveSquadsByKey(const std::vector<SaveSquad>& v)
{
    std::map<std::string, std::string> out;
    for (size_t i = 0; i < v.size(); ++i)
    {
        if (v[i].player == 0 || v[i].name == kDeadSquadName) continue;
        const std::string k = coopown::SquadKey(v[i].sid);
        if (!k.empty() && out.count(k) == 0) out[k] = v[i].sid;
    }
    return out;
}
inline int PlayerSquadRecords(const std::vector<SaveSquad>& v)
{
    int n = 0;
    for (size_t i = 0; i < v.size(); ++i) if (v[i].player != 0) ++n;
    return n;
}
enum RecordStepKind { kRecNotPlayers = 0, kRecStays = 1 /* its people come from the server's record */, kRecLeftOut = 2, kRecDeadSquad = 3 /* the save's own dead-body squad: not built anyway */ };
/* what becomes of one squad record of the import's quick.save. laid = the squads whose people the server's records give; taken = the ones an
   earlier record of this file already stands for (a second record of one squad is left out). */
inline int RecordStep(const SaveSquad& s, const std::set<std::string>& laid, std::set<std::string>* taken)
{
    if (s.player == 0) return kRecNotPlayers;
    if (s.name == kDeadSquadName) return kRecDeadSquad;
    const std::string k = coopown::SquadKey(s.sid);
    if (k.empty() || laid.count(k) == 0 || !taken->insert(k).second) return kRecLeftOut;
    return kRecStays;
}
/* the squad's id a people file's path names ("...\platoon\<id>.platoon", either slash, any case), "" = another file */
inline std::string PeopleFileSquad(const std::string& path)
{
    std::string p(path);
    for (size_t i = 0; i < p.size(); ++i) if (p[i] == '\\') p[i] = '/';
    const std::string low = worldkeep::Lower(p);
    const std::string dir = "platoon/", ext = ".platoon";
    const size_t cut = low.rfind('/');
    if (cut == std::string::npos || cut + 1 < dir.size() || low.compare(cut + 1 - dir.size(), dir.size(), dir) != 0) return std::string();
    if (cut + 1 > dir.size() && low[cut - dir.size()] != '/') return std::string();
    if (low.size() < cut + 1 + ext.size() + 1 || low.compare(low.size() - ext.size(), ext.size(), ext) != 0) return std::string();
    return p.substr(cut + 1, p.size() - ext.size() - cut - 1);
}
/* 1 = the path names a save's quick.save */
inline int IsQuickSave(const std::string& path)
{
    const std::string low = worldkeep::Lower(path), f = "quick.save";
    if (low.size() < f.size() || low.compare(low.size() - f.size(), f.size(), f) != 0) return 0;
    return (low.size() == f.size() || low[low.size() - f.size() - 1] == '/' || low[low.size() - f.size() - 1] == '\\') ? 1 : 0;
}

/* ---- the load gate: is the import let through? ----
   Asked before Kenshi leaves the title. Kenshi's import with no squad record of the player's at all takes a road of its own that has
   crashed, so such a save is refused here. */
struct GateFacts
{
    int recordsHeld;        /* the world server's list of this player's records was read on this link, whole, and is not empty */
    int saveRead;           /* quick.save was read */
    int saveRecords;        /* the player's squad records in it, the dead-body squad's included */
    int serverSquads;       /* the squad records its list names */
    int swapped, built;     /* of them: laid over a squad of the save / to be built once the world runs */
    int over;               /* of them: over for good or empty (their head says gone, everybody of them died or is with another holder) */
    int bad;                /* a record or its load copy that could not be made ready, or people who could not be settled */
    int categoriesBad;      /* money, research, map, standings: a record there that did not read */
    GateFacts() : recordsHeld(0), saveRead(0), saveRecords(0), serverSquads(0), swapped(0), built(0), over(0), bad(0), categoriesBad(0) {}
};
enum GateVerdict { kGateGo = 0, kGateNoRecords = 1, kGateSaveUnread = 2, kGateNoSaveSquad = 3, kGateNoServerSquad = 4, kGateRecordBad = 5, kGateNotAll = 6, kGateCategoryBad = 7 };
inline int GateDecide(const GateFacts& f)
{
    if (f.saveRead == 0) return kGateSaveUnread;
    if (f.saveRecords <= 0) return kGateNoSaveSquad;
    if (f.recordsHeld == 0) return kGateNoRecords;
    if (f.serverSquads <= 0) return kGateNoServerSquad;
    if (f.bad > 0) return kGateRecordBad;
    if (f.swapped + f.built + f.over != f.serverSquads) return kGateNotAll;
    if (f.categoriesBad > 0) return kGateCategoryBad;
    return kGateGo;
}
inline const char* GateName(int v)
{
    return v == kGateGo ? "go" : v == kGateNoRecords ? "the world server's list of this player's records was not read whole, or is empty"
         : v == kGateSaveUnread ? "the save's quick.save could not be read" : v == kGateNoSaveSquad ? "the save holds no squad record of the player's"
         : v == kGateNoServerSquad ? "the world server holds no squad of this player" : v == kGateRecordBad ? "a squad record of the world server's could not be made ready"
         : v == kGateNotAll ? "a squad of the world server's is neither laid over the save's nor to be built"
         : v == kGateCategoryBad ? "a money, research, map or standings record did not read" : "?";
}

/* one join's state in the game (store.cpp g_wb): plain data, MAIN THREAD */
struct Join
{
    int phase;                      /* Phase */
    int asked;                      /* 1 = a DEV build's switch asked for it, not the world's history */
    std::string savedId;            /* the world id the save on this computer carries */
    int preparing;                  /* 1 = the load gate lays out the records (OwnOverlayPrepare reads saveSquads, not a save folder) */
    int window;                     /* 1 = the import runs: quick.save and the people files read now are this join's */
    std::map<std::string, std::string> saveSquads;   /* the squads the import would build: squad key -> id */
    struct Place { float x, y, z; Place() : x(0.0f), y(0.0f), z(0.0f) {} };
    std::map<std::string, Place> places;             /* squad key -> where the server's record has the squad */
    std::set<std::string> laid;     /* the squads whose people the records give */
    int saveRecords, serverSquads, swapped, built, over;   /* as the gate counted them */
    int saveReads, stay, leftOut, deadSquads, moved, mapRows, mapCleared, editFaults;   /* what was changed in quick.save's records in memory */
    int peopleSwapped;              /* people files read from the record's copy while the import ran */
    long gen;                       /* the world generation the import replaces */
    int made; long world;           /* 1 = the import made the world of that generation: what is held is held for as long as it stands */
    int moneyDue, moneySet; std::string moneyWhy;
    long long builtBase, failedBase;   /* the squad builder's counts before this join */
    std::vector<std::string> expected, bodies;
    unsigned int firstMs; int started;   /* the world's first frame */
    coopown::LoadWaitClock wait;
    std::string waitSaid;
    long long enqueueHeld, sentHeld;     /* records written / sent while they were to be held: expected 0 */
    int failShow;                   /* 1 = the box is owed */
    Join() : phase(kIdle), asked(0), preparing(0), window(0), saveRecords(0), serverSquads(0), swapped(0), built(0), over(0), saveReads(0), stay(0), leftOut(0),
             deadSquads(0), moved(0), mapRows(0), mapCleared(0), editFaults(0), peopleSwapped(0), gen(0), made(0), world(0), moneyDue(0), moneySet(0), builtBase(0), failedBase(0),
             firstMs(0), started(0), enqueueHeld(0), sentHeld(0), failShow(0) {}
};

/* 1 = nothing of this player is written, sent or saved now. A world made after the one that was to be checked is not held */
inline int HeldNow(const Join& j, long worldNow) { return (Holds(j.phase) != 0 && (j.made == 0 || j.world == worldNow)) ? 1 : 0; }

/* ---- the check of the people in the running world ----
   Every person of the records laid and built stands in a squad of this player, and nobody else does. People arrive over some frames, so a
   difference is waited on until kCheckMs from the world's first frame, the time in which areas load left out (coopown::LoadWaitClock); what no
   wait can mend fails at once. */
const unsigned int kCheckMs = 90000;   /* the overlay window's own bound (store.cpp kOwnOverlayCapMs) */
struct CrewFacts
{
    std::vector<std::string> expected;   /* the people of the squads laid and built, by id */
    std::vector<std::string> bodies;     /* the people of a dead-body squad: may be gone, are nobody's surprise when there */
    std::vector<std::string> found;      /* the people in this player's squads now ("" = one whose id did not read) */
    int toLay, laid, layLost;            /* the squads whose people file is swapped; loaded; and known not to be */
    int toBuild, built, buildLost;
    int restoreDue;                      /* the money / research / map / standings records are still to be laid */
    int restoreLost;                     /* one of them was refused for good */
    unsigned int ms;                     /* since the world's first frame, area loading left out */
    CrewFacts() : toLay(0), laid(0), layLost(0), toBuild(0), built(0), buildLost(0), restoreDue(0), restoreLost(0), ms(0) {}
};
enum CrewVerdict { kCrewWait = 0, kCrewPass = 1, kCrewFail = 2 };
struct CrewResult
{
    int verdict;
    const char* why;
    std::vector<std::string> missing, extra;
    int shifted;   /* people matched by serial and type alone: Kenshi gave them another place number */
    CrewResult() : verdict(kCrewWait), why(""), shifted(0) {}
};
/* an id without its place number: "S=<serial>;T=<type>" */
inline std::string IdBase(const std::string& id) { return id.substr(0, id.find(";I=")); }
inline bool IdNamesOne(const std::string& id) { return !id.empty() && id[0] != '?'; }
inline void CrewMatch(const CrewFacts& f, CrewResult* r)
{
    r->missing.clear(); r->extra.clear(); r->shifted = 0;
    std::vector<std::string> want, have(f.found), rest;
    size_t unnamed = 0;   /* people of the records whose id did not read there: as many strangers are theirs */
    for (size_t i = 0; i < f.expected.size(); ++i) { if (IdNamesOne(f.expected[i])) want.push_back(f.expected[i]); else ++unnamed; }
    for (size_t i = 0; i < want.size(); ++i)
    {
        size_t at = 0;
        for (; at < have.size() && have[at] != want[i]; ++at) {}
        if (at < have.size()) have.erase(have.begin() + at); else rest.push_back(want[i]);
    }
    for (size_t i = 0; i < f.bodies.size(); ++i)
        for (size_t at = 0; at < have.size(); ++at)
            if (IdNamesOne(f.bodies[i]) && IdBase(have[at]) == IdBase(f.bodies[i])) { have.erase(have.begin() + at); break; }
    for (size_t i = 0; i < rest.size(); ++i)
    {
        size_t at = have.size(), n = 0, same = 0;
        for (size_t k = 0; k < have.size(); ++k) if (IdBase(have[k]) == IdBase(rest[i])) { if (n++ == 0) at = k; }
        for (size_t k = 0; k < rest.size(); ++k) if (IdBase(rest[k]) == IdBase(rest[i])) ++same;
        if (n >= same && n > 0) { have.erase(have.begin() + at); ++r->shifted; rest.erase(rest.begin() + i); --i; }   /* never one stranger for two who are looked for */
        else r->missing.push_back(rest[i]);
    }
    for (size_t i = 0; i < have.size(); ++i) { if (unnamed > 0) { --unnamed; continue; } r->extra.push_back(have[i].empty() ? std::string("(id unread)") : have[i]); }
    for (; unnamed > 0; --unnamed) r->missing.push_back("(id not in the record)");
}
inline CrewResult CrewDecide(const CrewFacts& f)
{
    CrewResult r;
    CrewMatch(f, &r);
    if (f.layLost > 0) { r.verdict = kCrewFail; r.why = "a squad's people were not loaded from the world server's record"; return r; }
    if (f.buildLost > 0) { r.verdict = kCrewFail; r.why = "a squad could not be built from the world server's record"; return r; }
    if (f.restoreLost > 0) { r.verdict = kCrewFail; r.why = "a money, research, map or standings record could not be laid"; return r; }
    const char* due = f.restoreDue != 0 ? "the money, research, map and standings records are not laid yet"
                    : f.laid < f.toLay ? "a squad's people are not loaded yet" : f.built < f.toBuild ? "a squad is not built yet"
                    : !r.missing.empty() ? "people of the records are missing" : !r.extra.empty() ? "people the records do not name are there" : 0;
    if (due == 0) { r.verdict = kCrewPass; r.why = "every person of the records is there and nobody else"; return r; }
    r.why = due;
    r.verdict = f.ms >= kCheckMs ? kCrewFail : kCrewWait;
    return r;
}

/* the money of a player the server holds no money record of: the import keeps the save's, so the new game's amount is set (1 = set it) */
inline int StartMoneyDue(int moneyRecordThere, int done) { return (moneyRecordThere == 0 && done == 0) ? 1 : 0; }

/* the DEV switch file's one word: 1 = the next join counts as went back */
inline int NextAsked(const std::string& text) { return text.compare(0, 2, "on") == 0 ? 1 : 0; }

}   /* namespace wentback */

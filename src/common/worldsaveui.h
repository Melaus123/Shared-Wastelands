#pragma once
/* THE WORLD'S SAVES AS THE HOST SEES THEM - the words and the decisions of HOST GAME's SAVES window, its LOAD SAVE and DELETE SAVE
   questions, SAVE GAME in the Esc menu and the line a player sees once when the world went back. Pure: ui.cpp draws and asks, the offline
   suite sweeps this file; what a save is, is worldsave.h's. C++03 (VS2010). */
#include <cstdio>
#include <ctime>
#include <string>
#include "diskformat.h"   /* swformat::kServerExitWorldLocked */
#include "worldsave.h"

namespace saveui {

/* ---- the words a player can see are here and nowhere else ---- */
const char* const kNewNoSaves       = "No saves yet.";                                          /* the list's place, as "No worlds yet." */
const char* const kNewLoadInUse     = "Couldn't load \"<world>\" - its files are in use.";      /* RESET WORLD's line with "load" */
const char* const kNewLoadFail      = "Couldn't load \"<world>\".";
const char* const kNewLoadDiskFull  = "Couldn't load \"<world>\" - the disk is full.";
const char* const kNewDeleteInUse   = "Couldn't delete the save of <when> - its files are in use.";
const char* const kNewDeleteFail    = "Couldn't delete the save of <when>.";
const char* const kNewSaveFail      = "Couldn't save the world.";                               /* SAVE GAME, in the chat */
const char* const kNewSaveDiskFull  = "Couldn't save the world - the disk is full.";

/* ---- approved words ---- */
const char* const kSavesBtn     = "SAVES";
const char* const kColMade      = "MADE";
const char* const kColHow       = "HOW";
const char* const kColSize      = "SIZE";
const char* const kListLine     = "Autosave: one each time you host, the last 3 are kept.";   /* 3 = worldsave::kKeepAutos */
const char* const kLoadBtn      = "LOAD";
const char* const kDeleteBtn    = "DELETE";
const char* const kSaveGameBtn  = "SAVE GAME";
const char* const kSavedLine    = "World saved.";
const char* const kWentBackTitle = "SHARED WASTELANDS";

inline std::string Put(const std::string& line, const char* mark, const std::string& what)
{
    std::string s(line);
    const std::string::size_type at = s.find(mark);
    if (at != std::string::npos) s.replace(at, std::string(mark).size(), what);
    return s;
}

/* WHEN A SAVE WAS MADE: "26 December, 18:12" in this computer's time, with the year after the month when it is not this year. "" = the
   time holds no such date. */
inline std::string WhenText(const std::tm& t, int nowYear /* 2026 */)
{
    static const char* const months[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
    if (t.tm_mon < 0 || t.tm_mon > 11 || t.tm_mday < 1 || t.tm_mday > 31 || t.tm_hour < 0 || t.tm_hour > 23 || t.tm_min < 0 || t.tm_min > 59) return std::string();
    char clock[16], day[16], year[16];
    std::sprintf(clock, "%02d:%02d", t.tm_hour, t.tm_min);
    std::sprintf(day, "%d ", t.tm_mday);
    std::sprintf(year, " %d", t.tm_year + 1900);
    return std::string(day) + months[t.tm_mon] + (t.tm_year + 1900 != nowYear ? std::string(year) : std::string()) + ", " + clock;
}
inline const char* HowText(int kind) { return kind == worldsave::kManual ? "Manual save" : "Autosave"; }
/* whole MB, to the nearest; a save smaller than one reads as 1 MB */
inline std::string SizeText(unsigned long long bytes)
{
    const unsigned long long mb = (bytes + 524288ULL) / 1048576ULL;
    return worldsave::Num(mb == 0ULL ? 1ULL : mb) + " MB";
}

/* ---- the two questions ---- */
inline std::string LoadQuestion(const std::string& world, const std::string& when, const std::string& oldName)
{
    return "Load \"" + world + "\" from " + when + "? Everything since then is gone, for every player. The world as it is now is kept as \"" + oldName + "\".";
}
inline std::string DeleteQuestion(const std::string& when) { return "Delete the save of " + when + "?"; }

/* ---- what the panel lets a press do ----
   SAVES on HOST GAME: RESET WORLD's rule (a picked world that this game neither hosts nor has open, no world job running), the world not
   running in another world server, and no backup being made. LOAD and DELETE on the list: a row picked, and the same. */
inline int SavesLit(int resetLit, int pickedRunsNow, int backupRunning) { return (resetLit != 0 && pickedRunsNow == 0 && backupRunning == 0) ? 1 : 0; }
inline int RowBtnLit(int rowPicked, int savesLit) { return (rowPicked != 0 && savesLit != 0) ? 1 : 0; }
/* The row picked once a list was read: the one picked before when it is still there, else the newest (the first). "" = no row. */
inline std::string PickAfterRead(const std::vector<worldsave::SaveRow>& rows, const std::string& was)
{
    for (size_t i = 0; i < rows.size(); ++i) if (!was.empty() && rows[i].folder == was) return was;
    return rows.empty() ? std::string() : rows[0].folder;
}

/* ---- the world server's --load-save and --delete-save: the status line for every exit code (-1 = it was not started) ---- */
enum Outcome { kDone = 0, kInUse = 1, kDiskFull = 2, kNotDone = 3, kHalfway = 4, kAskAgain = 5 /* the world or the save is not there: read the list again */ };
inline int LoadOutcome(long long exitCode)
{
    if (exitCode == 0) return kDone;
    if (exitCode == swformat::kServerExitWorldLocked) return kInUse;
    if (exitCode == worldsave::kExitDiskFull) return kDiskFull;
    if (exitCode == worldsave::kExitLoadHalfway) return kHalfway;
    if (exitCode == 2) return kAskAgain;
    return kNotDone;   /* 1, 6, 7, -1 and a crash code */
}
inline const char* OutcomeName(int o)
{
    return o == kDone ? "done" : o == kInUse ? "a world server runs this world, or a program holds one of its files" : o == kDiskFull ? "the disk is full"
         : o == kHalfway ? "it stopped between its two renames: the worlds list's own repair, the world server's next start or the same load again finishes it"
         : o == kAskAgain ? "there is no such world or save any more" : "failed, the world is as it was";
}
inline std::string LoadLine(const std::string& world, const std::string& when, long long exitCode)
{
    const int o = LoadOutcome(exitCode);
    if (o == kDone) return "\"" + world + "\" was set back to " + when + ".";   /* the first sentence of the line the other players see */
    return Put(o == kInUse ? kNewLoadInUse : o == kDiskFull ? kNewLoadDiskFull : kNewLoadFail, "<world>", world);
}
/* The world list's repair ran for a load that stopped half-way: the exit code to say. The world as it was keeps its own folder when the load
   is finished; that folder gone means it was put back in its place instead, and nothing was loaded. */
inline long long FinishedCode(long long exitCode, bool oldFolderThere) { return (exitCode == 0 && !oldFolderThere) ? 1 : exitCode; }
/* a save deleted says nothing: its row is gone. So does one that was not there any more. */
inline std::string DeleteLine(const std::string& when, long long exitCode)
{
    const int o = LoadOutcome(exitCode);
    if (o == kDone || o == kAskAgain) return std::string();
    return Put(o == kInUse ? kNewDeleteInUse : kNewDeleteFail, "<when>", when);
}
/* the list's own line, with the last job's line under it */
inline std::string ListStatus(const std::string& said) { return said.empty() ? std::string(kListLine) : std::string(kListLine) + "\n\n" + said; }

/* ---- SAVE GAME in the Esc menu ----
   A press asks the world server for a save (admin.cpp AdminWorldSaveAsk), then its answer is looked for each frame. */
enum SaveSay { kSayNothing = 0, kSayWait = 1, kSaySaved = 2, kSayFailed = 3, kSayDiskFull = 4 };
/* `ask`: 1 sent, 0 no link, -1 not the world's owner, -2 one is asked already (that one's answer is said, this press does nothing) */
inline int AfterAsk(int ask) { return ask == 1 ? kSayWait : ask == -2 ? kSayNothing : kSayFailed; }
/* `state`: -2 asked and not answered, -1 none asked, -3 the link ended first, else a worldsave::SaveCode */
inline int AfterState(int state)
{
    if (state == -2) return kSayWait;
    if (state == worldsave::kSaveDone) return kSaySaved;
    return state == worldsave::kSaveDiskFull ? kSayDiskFull : kSayFailed;
}
inline const char* SaveSayLine(int say)
{
    return say == kSaySaved ? kSavedLine : say == kSayDiskFull ? kNewSaveDiskFull : say == kSayFailed ? kNewSaveFail : "";
}

/* ---- the line a player sees once, at their first join after the world went back ---- */
/* `inSave` 0 = this player was not in the world yet when the save was made: they start as a new one, so only the first sentence is true.
   "" = the time holds no date, nothing is shown */
inline std::string WentBackLine(const std::string& world, const std::string& when, int inSave)
{
    if (when.empty()) return std::string();
    return "\"" + world + "\" was set back to " + when + "." + (inSave != 0 ? " Your squad is as it was then." : "");
}

}   /* namespace saveui */

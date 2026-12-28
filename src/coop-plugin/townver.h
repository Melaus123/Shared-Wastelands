// townver.h - a town's version (its normal record, destroyed, taken over) decided by the game running the town's area with the
// engine's own chooser, kept on the world server (src/common/townverwire.h, TOWN_VER 87) and put on every game's town each time
// its area is switched on, before the town's people are made. Owner decision 260: "player ally / enemy" conditions are ignored
// (only the named-character events decide).
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace coop {

typedef bool (*TvChooserFn)(void* zoneManager, void* town);
void TownVerInstall();   // preload, main thread (from InstallWorldGen): the world-state hooks; the version setter is called, not hooked
// The checkForRepopulateTown detour's body (worldgen.cpp): MAIN THREAD ONLY does anything; any other thread runs `orig` untouched.
bool TownVerChoose(void* zoneManager, void* town, TvChooserFn orig);
void TownVerArrive(const std::vector<char>& payload);   // MAIN THREAD (store pump): a STORED / REFUSED record from the world server
void TownVerWorldLoadBegan();                           // MAIN THREAD (StoreWorldLoadBegan): queued sweeps and seeds cleared, the note book marked ended
void TownVerTeardownDone();                             // MAIN THREAD (after the engine's teardown / load call returns): an ended note book is emptied
void TownVerWelcome();                                  // MAIN THREAD (store pump, at a WELCOME): one from another world drops the last world's records, pending writes and stops
void TownVerFeedBegin();                                // MAIN THREAD (store pump): the record feed's first page begins - the list follows it
void TownVerFeedPageEnd();                              // MAIN THREAD (store pump): a feed page ended - after a BEGIN, the whole list is here
void TownVerAreaMap();                                  // MAIN THREAD (store pump): an area map was applied - decides the held town changes (T-1429 review fold 1)
void TownVerTick();                                     // MAIN THREAD, every frame: records onto towns whose area is not loaded here; old-world seeds
#ifdef SW_DEV_BUILD
std::string TownVerRaidCheck(const std::string& factionSid);   // T-1498 class fix, TEST-ONLY `raidcheck <faction id>`, MAIN THREAD: each raid kind's finder / score / start answers and its special leaders' world and own values ([TOWNOV] raidcheck lines); read only
#endif
std::string TownVerReportToken();                       // townOv[...] for the [WORLDGEN] REPORT line
// THE TALKER (owner decision 2292): while the engine tests a dialogue line for another player's character `who` (speech.cpp LineTestEngine), a
// world state's ally / enemy terms are judged by that player's faction `fac`. ANY THREAD, per thread: sets this thread's talker (0 = none:
// this game's own player, as the engine has it) and returns the one before, which the caller puts back; *t must live until then.
struct TvTalker { void* fac; void* who; };
const TvTalker* TownVerTalkerSet(const TvTalker* t);
// T-640 D1, MAIN THREAD (the towns2 walk): the engine's own version test, read-only, for each other version of a loaded town -
// coopt2::kVaApplies (one would apply now) / kVaNone / kVaUnread (*why says why). *tested / *would: versions tested / that hold.
int TownVerAskOthers(void* town, int* tested, int* would, const char** why);
// THE "BUILT WITH" NOTE inside each area file (store.cpp TownNote*, townverwire.h kTvNoteId)
int TownVerNoteTowns(int sx, int sy, std::vector<std::pair<std::string, std::string> >* out, std::vector<int>* resets = 0);   // MAIN THREAD: the towns the area's next write notes, each with the version its buildings in that area are built with; -1 = no area
void TownVerNoteWritten(const std::string& zoneId, int ok, int reused, const std::vector<std::pair<std::string, std::string> >& towns);   // MAIN THREAD: a note was added to an area write
void TownVerNoteFailed(const std::string& zoneId, const char* why);                     // MAIN THREAD: an area write on the main thread got no note
void TownVerNoteOffThread();                                                            // ANY THREAD: an area write off the main thread (no note)
void TownVerNoteOffThreadRead(int sx, int sy);                                         // ANY THREAD: an area file read off the main thread - its notes are forgotten
void TownVerNoteRead(int sx, int sy, const std::string& zoneId, int loaded, int source, int unreadable, const std::vector<std::pair<std::string, std::string> >& notes, const std::string& path,
                     const std::vector<int>* resets = 0);   // resets: per note, its reset count ("c<i>", cooptv::TvNoteResetsParse: kTvNoCount = none)   // MAIN THREAD: an area file was read - its notes replace that area's
// T-1391 fold (F1754, the own-work check's town note), MAIN THREAD: placed town key's TOWN_VER record as this game knows it - *held / *heldVer
// the world server's record held here; *waits / *waitVer this game's own write the world server has not been seen to hold yet
void TownVerRecordOf(const std::string& key, int* held, std::string* heldVer, int* waits, std::string* waitVer);
// T-1575 G4, MAIN THREAD: the placed town's reset count as this game knows it now (a change held here counts over the stored record,
// cooptv::TvResetsFor). 0 = no record of the town here.
int TownVerResetsNow(const std::string& key, unsigned int* n);
// T-1575 G4, MAIN THREAD: the reset count the town's buildings in area (sx, sy) are built with in this game's live copy (the note book,
// cooptv::TvBuiltResets, read by cooptv::TvBuiltResolve; may be -1 = built before any count known, the next visit rebuilds). 0 = not known.
int TownVerBuiltResets(int sx, int sy, const std::string& townKey, int* builtWith);
// T-1575 G4, MAIN THREAD: the placed town a building belongs to by its own town hand (Building +0x1D0; none = 0xB) - never the engine's
// nearest-town fallback. 0 = no town.
int TownVerTownOfBuilding(void* building, std::string* townKey);

}

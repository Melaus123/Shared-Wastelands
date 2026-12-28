#pragma once
// settings1 S1 (docs/design-settings1.md s5 "S1"): look-only logging of the world-settings blocks and the mod fingerprint.
#include <string>
#include <vector>    /* mp5 */
#include <utility>
#include "../common/modlist.h"   /* settings5 S5 */
namespace coop {
void SettingsTick();                 // MAIN THREAD, every frame: [SETTINGS]/[MODS] lines at the link-up edge and each world-live edge
#ifdef SW_DEV_BUILD
std::string SettingsBaseFileTest(const std::string& arg);   // TEST-ONLY (DEV build): `basefiletest changed|unreadable|unknown|off` - how this game's gamedata.base reads. MAIN THREAD
std::string SettingsModWholeTest(const std::string& arg);   // TEST-ONLY (DEV build): `modwholetest differ <mod>|hold|go|old|new|load <n>|frames|off` - how this game's mod files read in full count. MAIN THREAD
#endif
std::string SettingsDumpCommand();   // the `settingsdump` verb: the S1 lines plus the S2 world-record line, on demand (read-only); returns the status text
// settings2 S2 (docs/design-settings1.md sections 2, 3.1, 3.2; user 2026-09-26: the host may change them later).
void InstallSettings();                                  // preload: the GameplayOptions::load 0x3EEDE0 post-hook
void SettingsWorldOptionsBegin();                        // MAIN THREAD, store.cpp's OPTIONS handler: a map starts
void SettingsWorldOption(const std::string& key, const std::string& value);   // ... one gp.* row of it
void SettingsWorldValue(const std::string& key, const std::string& value);    // ... every row of it: the world's values the HOST screen's waiting rows are checked against
void SettingsWorldOptionsEnd(bool complete);             // ... the map ended: a non-authority applies it; the authority only records absent keys (never overwrites its live values); an @refused reply keeps the old record
std::string SettingsAdvSetCommand(const std::string& key, const std::string& value);   // the TEST-ONLY `advset` verb
std::string SettingsGtSetCommand(const std::string& key, const std::string& value);    // settings4 S4: the TEST-ONLY `gtset` verb (gt.* twin of advset)
// settings5 S5 (design section 4): this game's mod list, the S1 fingerprint's rows, for the store HELLO. MAIN THREAD. Returns out->known.
int SettingsModList(coopmods::ModList* out);
int SettingsModWholeReady();    // 1 = the worker has read the mods' files in full, so the list carries their checksums (modlist.h ModList::whole). MAIN THREAD
void SettingsModWholeStop();    // the game is quitting: that worker is told to stop and waited for, 2 s at most. MAIN THREAD
int SettingsModListRead(coopmods::ModList* out);   /* the same list, read without sending it: the mods question on HOST GAME */
/* T-247 (owner 1699): which part of the list SettingsModList last handed out could not be read (a refused USE MY MODS logs it) */
coopmods::ModsReadFacts SettingsModsReadFacts();
/* T-1375 (owner 1654 / 1692): PUT MY MODS IN THE WORLD'S ORDER - data\mods.cfg and data\__mods.list rewritten in `world`'s order (the
   same mods, each file backed up beside itself, atomic). 1 = done (or already in that order), 0 = refused, nothing written (one [MODS]
   line says why). MAIN THREAD. */
int SettingsModsPutInWorldOrder(const coopmods::ModList& world);
// mp5 (docs/design-mpmenu1.md section 5): the Game options screen. MAIN THREAD. The rows the host CHANGED there, as
// (notebook key, value); replaces any earlier hand-over (empty = withdraw). Sent through the authority record path the
// moment this game is the world's authority with the record in hand, and written over the host's live values at its
// load (after the S2 apply) and world-live edge. Returns 1 when sent now, 0 when kept for later.
int SettingsHostChoices(const std::vector<std::pair<std::string, std::string> >& kv);
// GAME OPTIONS' DONE in a running world: an admin's changed rows to the world server NOW as one OPTIONS message, or dropped (logged) -
// never held for a later send, never written over this game's live values, the HOST screen's waiting rows untouched. 1 = sent.
int SettingsWorldChange(const std::vector<std::pair<std::string, std::string> >& kv);
// Moves each time an OPTIONS map from the world server starts (SettingsWorldOptionsBegin): GAME OPTIONS in a world reads the rules again.
long SettingsWorldValuesGen();
// The HOST screen's rows the world (worldFolder) has STORED since the last call - an OPTIONS map from it held them at those values -
// handed out once (stewardrules.h TakeStored). Only these count as rows that already went. MAIN THREAD. Returns how many.
int SettingsHostRowsStored(const std::string& worldFolder, std::vector<std::pair<std::string, std::string> >* out);
// T-1399: the HOST screen's rows handed over and not yet seen stored in the world's OPTIONS map (g_hcAwait), copied; refused = 1 once the
// world server refused an options write while they awaited; rulesAuthority = this game sets the world's rules now; standingKnown = the world
// server's standing for this game has arrived on this link (rulesAuthority is its word only then). MAIN THREAD. Returns how many.
// T-1399 fold: the game left the world (store.cpp StoreLeftAtTitle) - the HOST screen's rows still owed to it are dropped. MAIN THREAD.
void SettingsLeftWorld();
int SettingsHostRowsAwaiting(std::vector<std::pair<std::string, std::string> >* out, int* refused, int* rulesAuthority, int* standingKnown);
// mp5: this game's own live value of one gp.* / gt.* key as the notebook would store it ("" = unreadable). MAIN THREAD.
std::string SettingsLiveValue(const std::string& key);
// The world's value of one key as this game last had it from that world's OPTIONS map ("" = not known: another world, or no such row). MAIN THREAD.
std::string SettingsWorldValueOf(const std::string& worldFolder, const std::string& key);
// ui.cpp's HOST / JOIN press, once armed: worldFolder = the folder of the world this HOST press joined while it ran (no world server
// started), "" = any other press. As the rule-setter in that world, this game keeps the world's record (stewardrules.h). MAIN THREAD.
void SettingsHostJoinedRunning(const std::string& worldFolder);
// The HOST press is this world's first hosting: worldFolder = the folder its world server starts for, holding neither
// rules.txt nor options.txt; "" for any other press. Only then do this game's own values become the world's rules. MAIN THREAD.
void SettingsHostFirstWorld(const std::string& worldFolder);
// This game sets the world's rules and keeps the world's record (every hosting but a world's first). MAIN THREAD.
bool SettingsKeepsRecord();
// This game's last HOST press is its world's first hosting (SettingsHostFirstWorld). MAIN THREAD.
bool SettingsFirstHosting();
}

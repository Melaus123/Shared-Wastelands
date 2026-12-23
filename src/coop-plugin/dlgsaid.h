#pragma once
// dlgsaid.h - T-1516 design B (owner decision 2039 a; F2447): a limited dialogue line counts once per world or once per player.
// The game side of the world server's said table (src/common/dlgsaidwire.h - the rows, the wire, the merge, the offer test;
// dlgsaid.cpp - the engine reads and writes).
#include <vector>

namespace coop {

/* speech.cpp detour_lineTest, ANY THREAD, before the engine's line test 0x6784A0 runs: false = refuse the line (a limited line whose
   wait has not passed for its scope in this game's copy of the world's said table); true = the engine's own test decides. A local,
   locked copy only - never waits on the network. */
bool DlgSaidOffer(void* line, void* dlg, void* listener);
/* speech.cpp LineTestInstall, once: whether the line test's hook is installed (0 = none of this file's mark resets run: single-player
   behaviour) and speech.cpp's another-player's-character test (TkPeerTarget, any thread) */
void DlgSaidHookState(int on, int (*peerTest)(void* who));
/* hire.cpp InstallHire, once: whether the Dialogue::_doActions hook (the mark's reader) is installed - 0 = this file never activates
   (single-player behaviour for limited lines, logged) */
void DlgSaidMarkHookState(int on);
/* hire.cpp detour_doActions' entry, ANY THREAD, cheap: true = in a multiplayer world and this limited line carries a said mark - the
   engine has just marked it (the line-text routine 0x674890 / replyClicked 0x683170 stamp +0x270, then call _doActions) */
bool DlgSaidMarked(void* line);
/* hire.cpp detour_doActions' entry, ANY THREAD, before any line action: the mark is set back to 'never' and queued with the speaker
   and hearer of THAT conversation (read = 0: the conversation did not read - a world line is still recorded); the line is refused
   until the K2 safe point records its row in the world's said table. Nothing while not in a multiplayer world. */
void DlgSaidAtMark(void* line, void* speaker, void* hearer, int read);
/* store.cpp, MAIN THREAD: a DLG_SAID (108) from the world server - rows into this game's copy */
void DlgSaidNoteRows(const std::vector<char>& payload);
/* store.cpp, MAIN THREAD: a WELCOME - the push that follows refills the copy */
void DlgSaidLinkReset();
/* store.cpp detour_gdcLoad, ANY THREAD: a world or area file was read - at the next safe point (and again 10 s later), while in a
   multiplayer world, every limited line's mark is carried into the world's said table (SEED) and set back to 'never' */
void DlgSaidArmLoad();
/* combat.cpp, the K2 safe point (MAIN THREAD, worker paused): the said queue, the load passes (carry, then set back), the REPORT */
void DlgSaidSafePoint();

}   // namespace coop

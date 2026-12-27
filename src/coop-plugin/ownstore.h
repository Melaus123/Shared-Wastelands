// ownstore.h - mmo1 (e47-mmo-design.md sections 2 and 7 item 1): YOUR OWN SQUADS, WRITTEN CONTINUOUSLY AS SMALL RECORDS.
//
// Two halves, one interface:
//   * THE DISK HALF (ownstore.cpp): the records folder, ONE FILE PER SQUAD, a writer thread fed by a queue guarded by a
//     CRITICAL_SECTION, the atomic write (temp file -> flush -> rename over the old one, the old one kept as .rec.prev;
//     never truncated in place), the read-back CRC check, and the index line that is the commit point. It makes NO
//     engine call and reads no engine memory, so it may run off the main thread.
//   * THE ENGINE HALF (store.cpp, beside the sleep path): the walk of this game's own squads, the side-effect-free
//     serialise into a container this plugin owns (never the squad's own, never 0x372DB0), the pacing, the dirty marks,
//     the TEST verb and the [OWNSAVE] report. MAIN THREAD ONLY.
//
// T-251: the writer ships ON; each multiplayer world opens the player's own store by itself; `ownsave <name>` picks a test store (<data folder>\players\<name>\, or <save root>\Shared Wastelands\players\<name>\ without a data folder), `ownsave on|off`
// switches it, `ownsave poke` (= `flush`) writes every owned squad now, ignoring the change check. A fault in any engine
// call switches it off for the process (counted, logged once). Loading from records is mmo2 - not here.
#pragma once

#include <set>
#include <string>
#include <vector>
#include "../common/restoreguard.h"

namespace coopown { struct LedgerEntry; }   /* mmo6: ownrec.h */
namespace swfallen { struct PendWire; struct LiveChar; }   /* fallenwire.h */

namespace coop {

/* ---- the disk half (ownstore.cpp) ---- */
struct OwnStoreStat
{
    long long committed, writeFail, verifyFail, indexFail, replacedQueued, bytesCommitted, diskUsMax, diskUsSum, queued;
    long long rotated, rotateSkipped, tmpDeleted, tmpKept;   /* mmo1b: .prev rotations made / refused (live not the indexed version); leftover *.tmp at open */
    int       busy;
};
/* MAIN THREAD. Makes the folder (and its parents), reads the index (the highest seq is returned in *maxSeq, unparsable
   lines in *badLines) and starts the writer thread once. Refuses (false) while a previous folder still has queued work, or (T-1280)
   while its index is held by another program - then *indexHeld (when given) is true, so the caller names that cause. */
bool OwnStoreOpen(const std::string& dir, unsigned long long* maxSeq, int* badLines, bool* indexHeld = 0, bool idReplace = false);   /* T-1505: idReplace = the store is named for this world's id (coopown::IndexIdWriteAtOpen) */
/* owner 429: the store folder's format number - read only (swformat::FormatDecide's verdict; *found = its number, 0 = no file); and
   the conversion of an open store to this build's number, format.txt written last. MAIN THREAD. */
int  OwnStoreFormatCheck(const std::string& dir, unsigned int* found, std::string* why = 0);   /* why: an unreadable file's reason */
bool ConvertRecordsFolder(const std::string& dir, unsigned int from);
/* MAIN THREAD. Hands one squad's bytes to the writer. A payload already queued for the same key is REPLACED (a burst is
   one write). crc/len are what the read-back must reproduce. */
void OwnStoreEnqueue(const std::string& key, const std::vector<char>& bytes, unsigned int crc, unsigned long long seq,
                     long long writtenAt, int chars);
void OwnStoreStats(OwnStoreStat* out);
std::string OwnStoreDir();
/* mmo1b (review-mmo1 item 4). MAIN THREAD. What a fresh record is compared against: the job still queued for this key if
   there is one (it is what lands next), else the job the writer has in hand, else the last COMMITTED record (the index at open, then each
   successful commit, set by the writer thread under the queue lock) - coopown::LastHanded. false = nothing to compare against. */
bool OwnStoreLastFor(const std::string& key, long long* len, unsigned int* crc);
bool OwnStoreLastSeqFor(const std::string& key, unsigned long long* seq);   /* T-889 fold 5, MAIN THREAD: OwnStoreLastFor's record's seq */
void OwnStoreKeys(std::vector<std::string>* out);   /* T-1303, MAIN THREAD: every key the store holds (committed or queued) */
bool OwnStoreCommittedSeqFor(const std::string& key, unsigned long long* seq);   /* T-1303 fold 2, MAIN THREAD: the last COMMITTED record's seq only */
bool OwnStoreLastWithSeq(const std::string& key, long long* len, unsigned int* crc, unsigned long long* seq);   /* T-1303 fold 2, MAIN THREAD: OwnStoreLastFor plus its seq, one locked read */
/* mmo1b (review-mmo1 item 1). MAIN THREAD. The writer thread never logs (the logger is not thread-safe); it records the
   first failure of each kind as plain data and this writes the line. */
void OwnStoreDrainFailLog();
/* mmo2 fold (review-mmo2 item 5). MAIN THREAD. The world key and profile id the writer puts in own.index's first line
   ("oh1", ownrec.h) at every index rewrite. An empty world writes no header (the overlay then refuses the store). T-1505: and the world
   id its second line records (coopown::EncodeIndexWorldId; "" = none written). */
void OwnStoreSetIdentity(const std::string& world, const std::string& profile, const std::string& worldId);

/* ---- the engine half (store.cpp) ---- */
void OwnTick();                                   /* MAIN THREAD, every frame, from StoreTick */
int  OwnSaveCommand(const std::string& arg, std::string* status);   /* MAIN THREAD, the `ownsave` TEST verb */
void OwnSaveReport();                             /* MAIN THREAD, the [OWNSAVE] line on `report` */
void OwnNoteCharChange(void* character);          /* ANY THREAD: an item moved in/out of this character's inventory */
int  OwnSquadKeyOfCharNow(void* character, std::string* key);   /* P14 fold 1, MAIN THREAD: the squad record key holding the character; that squad marked write-now */
unsigned long long OwnSeqNow();                    /* P14 fold 1, MAIN THREAD: the last seq handed out (any record) */
unsigned long long OwnSeqReserve();                /* T-889 step 2, MAIN THREAD: ++seq - a hand-over's E; every record written later has a larger seq */
int  OwnSkipSameSince(const std::string& key, unsigned long long* atSeq, unsigned long long* refSeq);   /* T-889 fold 5, MAIN THREAD: key's last same-bytes skip - g_ownSeq then, and its reference record's seq (1 = one known) */
unsigned long long OwnOverlayMarkSeq();            /* T-889 step 2, MAIN THREAD: this load's save mark (g_ownSeq at the save request); 0 none */
int  OwnSqServerWinsIs(void* character);        /* MAIN THREAD: OwnSqServerWinsFor's answer, not counted (a task's check before any item moves) */
int  OwnSqServerWinsFor(void* character);       /* F2578 fold, MAIN THREAD: 1 = the character's squad is held this load (the world server's copy wins) - its hand-overs are refused */
int  OwnPersonFromSave(int serial, int type, const int* index, const std::string& squadKey);   /* MAIN THREAD: 1 = this load copied that person back from the SAVE's file (his items are the save's); index: his handle's, 0 = no handle of his is known here - then squadKey, the squad the asked line names, tells him from another of his serial and type */
int  OwnOverlayMarkRule();                         /* T-889 fold 1, MAIN THREAD: 1 = this load's overlay ran under the MARK rule (a save mark was known) */
int  OwnSquadKeyOfCharPeek(void* character, std::string* key);   /* T-889 fold 1, MAIN THREAD: OwnSquadKeyOfCharNow without the write-now mark */
long OwnLoadGen();                                 /* T-889 step 2, MAIN THREAD: +1 at every load's overlay prepare */
int  OwnOverlaySettled();                          /* T-889 step 2, MAIN THREAD: 1 = no overlay claim open or in progress (the load drained) */
/* T-889 step 2, MAIN THREAD: one small text file of the current store folder (pp.handover). OwnTextRead: false = no store, or the file was
   not read (*notFound 1 = it does not exist). OwnTextReplace: a temp file, flushed and renamed over the old one (never in place). */
bool OwnTextRead(const std::string& name, std::string* text, int* notFound);
bool OwnTextReplace(const std::string& name, const std::string& all);
int  OwnBuildWriteNow(const char* why);           /* P14 fold 1, MAIN THREAD: pp.build's dirty rows handed to the writer NOW (1 = queued) */
int  OwnBuildRecordState(const std::string& key, std::string* state);   /* T-221, MAIN THREAD: pp.build's saved STATE for a piece key (1 found, 0 none, -1 not readable now) */
unsigned long long OwnOverlayAppliedSeq(const std::string& key);   /* P14 fold 1, MAIN THREAD: the seq of the record this load's overlay APPLIED for key (0 none) */
void OwnMarkCharDirtyNow(void* character);       /* MAIN THREAD: a cross-player hand-over completed - ONLY that character's squad (mmo1b) */
bool OwnWriterOn();                               /* ANY THREAD: the writer is on and not faulted - callers skip their lookups otherwise (mmo1b) */

/* ---- mmo2: the save's own mark and the load overlay (store.cpp) ---- */
void OwnMarkNoteSaveRequest(void* saveMgr, const void* nameStr, int before, int after);   /* MAIN THREAD: SaveManager::save, after orig */
void OwnMarkSaveTick();                           /* MAIN THREAD, every frame: multiplayer.mark once the engine has finished the save */
void BuildSaveTrackNote(void* saveMgr, const void* nameStr, int before, int after);   /* P87 rf1, MAIN THREAD: SaveManager::save, after orig */
void BuildSaveTrackTick();                        /* P87 rf1, MAIN THREAD, every frame (from OwnMarkSaveTick): a tracked save landed -> BuildSaveLanded */
void OwnBuildCopyListFeed();                      /* P87 rf1, MAIN THREAD: the copy list from the pp.build base when the load edge does not hand it */
void OwnOverlayPrepare(const void* folderStr, const void* nameStr);   /* MAIN THREAD: loadGame, before orig - the overlay set + roster check */
/* T-1062, MAIN THREAD (resurrect.cpp TakeSnapshot): this game's own character died - its left note (coopown::LeftNote, person id =
   hand serial + type) to the records store's LeftNoteFile, so a load whose newer record lacks him keeps him out. uid: for the log.
   T-1575 F2495: the id is the full id (serial, type, index) and the note carries the uid (a pl3 line, matched by uid). */
void OwnLeftNoteDeath(int handSerial, int handType, int handIndex, unsigned int uid);
#ifdef SW_DEV_BUILD
/* DEV TEST lever `resurrect old046`, MAIN THREAD (resurrect.cpp TakeSnapshot): the died note as a 0.4.6 game wrote it (no handle index,
   no uid - coopown::LeftNoteOld046) in place of OwnLeftNoteDeath's; *line = its text, "" when none was written. */
void OwnLeftNoteDeathOld046(int handSerial, int handType, unsigned int uid, std::string* line);
#endif
/* T-1062, MAIN THREAD (resurrect.cpp Reconcile): 1 = a died note of this hand serial counts for the loaded save (the death came after
   it) - the fallen list's row stays, no ALIVE (coopown::LeftNoteHoldsDeath); 0 = no such note, or serial 0. */
/* T-1578 (owner 2078), MAIN THREAD (resurrect.cpp, the fallen list's load rule): the newest record THIS load laid (the engine loaded it)
   that lists the person of that hand - 1 = *w its number; 0 = none lists him; -1 = unknown (this load did not follow a clean take of its
   store on its link, or the overlay's claim window is still open); coopown::kLaidWait* (review folds 1-3) = a copy numbered after the
   death recSeq could list him and is not a plain laid copy naming him. *markSeq: the loaded save's mark (0 none; review fold 7). */
int OwnLaidNewestWith(int handSerial, int handType, int handIndex, unsigned long long recSeq, unsigned long long* w, unsigned long long* markSeq);
/* T-1578 (a fallen row with no write number), MAIN THREAD (resurrect.cpp): does a world server copy saved after the death (its stored write
   time above diedUnix) list the person of that hand, among this load's copies - 1 = *at its time; 0 = none; -1 = unknown (as
   OwnLaidNewestWith); coopown::kLaidWait* = cannot be told (coopown::LaidServerAfterJudge) */
int OwnLaidServerAfterWith(int handSerial, int handType, int handIndex, unsigned long long diedUnix, unsigned long long* at);
long long OwnLoadRuleEvents();   /* store.cpp, MAIN THREAD (T-1578 review fold 6): changes when the overlay settles, this load's records become known or a take finishes */
/* store.cpp, MAIN THREAD (resurrect.cpp, the pending bring-backs after a load): what this load's records and its save say about the brought-back
   character of that pending row (dead: swfallen::PendEarlierDead; live: this player's living characters) - a swfallen::kPendRec* answer, *key the record that makes him wait, *close the squads whose record must be
   closed first; OwnBackClose closes one: 1 closed on disk, 0 being written, -1 not possible now; OwnBackEvents changes when either answer can */
int OwnBackRecordOf(const swfallen::PendWire& p, const std::set<unsigned int>& dead, const std::vector<swfallen::LiveChar>& live, std::string* key, std::vector<std::string>* close);
int OwnBackClose(const std::string& sid);
int OwnBackSaveLists(unsigned int serial);   /* 1 = a squad file of the loaded save lists that hand serial */
long long OwnBackEvents();
int OwnLeftNoteHoldsDeath(unsigned int handSerial, unsigned int uid);   /* T-1575 F2495 review fold 5: uid - the row's uid (a pl3 note counts by it) */
void OwnResetImportRestoreArm(const std::string& carriedFolder, const std::string& oldStore);   /* T-36, MAIN THREAD: the load gate let the reset world's import through - money, research, map and faction armed as at a load */
/* ANY THREAD (detour_loadFromDisk): 0..n = this container's file was swapped to its own record (put it back with
   OwnOverlayDone after the engine's load); -1 = not an overlaid squad. */
int  OwnOverlayClaim(void* container, unsigned char force, std::string** name, std::string* was);
/* ANY THREAD, no effects: 1 = the overlay holds an unclaimed record for this container's squad, so OwnOverlayClaim may take its next read */
int  OwnOverlayMayTake(void* container);
void OwnOverlayDone(int slot, std::string* name, const std::string& was, unsigned char loaded);
void OwnOverlayAbandon(int slot, std::string* name, const std::string& was);   /* ANY THREAD: an exception left the engine's read - the name put back, the claim released */
/* T-710, ANY THREAD (detour_loadFromDisk, after the engine's load): a squad read the file of one of this game's own squad ids - its line,
   and another player's squad among them queued for the load-time rename. ownSlot: OwnOverlayClaim's answer for this load. */
void OwnClaimWatchNote(void* container, unsigned char loaded, int ownSlot);
int  OwnSaveSquadClash(const std::string& arg, std::string* status);   /* T-710 TEST-ONLY, MAIN THREAD: the `savesquadclash` verb; 1 copied, 0 refused */
void OwnOverlayDrainLog();                        /* MAIN THREAD: the LOAD-OVERRIDE own lines, and the window's close */

/* ---- mmo4: the one engine save of the profile's own slot at leave / Exit, and the timed autosave (store.cpp) ---- */
int   OwnEdgeSaveRunning();   /* inv7c fold 2: MAIN THREAD - a leave / quit / host-left save is running (g_ownLs not idle) */
int   OwnLeaveSaveForLeave();                     /* MAIN THREAD, the `leave` verb: 1 = a leave save runs and the tick leaves the session at its completion edge; 0 = leave now */
bool  OwnLeaveSaveHoldQuit(void* sender);                     /* MAIN THREAD, EXIT GAME's accept path before orig: true = the quit is held until the leave save completes or gives up */
void  OwnLeaveSaveTick();                         /* MAIN THREAD, every frame from OwnTick */
int   OwnAutosaveSkip(const void* nameStr, char isAutosave);   /* SaveManager::save before orig: 1 = the engine's timed autosave is skipped */
void* OwnSaveManagerPtr();                        /* command_channel.cpp: SaveManager::getSingleton() */
void  OwnLeaveSaveCancelQuit(int result, void* sender);         /* MAIN THREAD, the confirm's accept path with result != 2: a held quit is not resumed (fold item 4) */
/* ---- mmo5: when the host leaves (store.cpp) ---- */
void  OwnHostLeftTick();                          /* MAIN THREAD, every frame from OwnTick: a joiner's host-left edge, pause, leave save, window */
extern long long g_cmdVerbsRun;                   /* command_channel.cpp: verbs run in this process (> 0 = harness-driven) */
unsigned long long OwnStoreOldestPendingSeq();    /* ANY THREAD: the lowest seq queued or being written, 0 = none (fold item 7) */

/* ---- mmo3: money, research, map knowledge and the player faction row (store.cpp) ---- */
void OwnInstallSquadMoves(unsigned long long base);   /* T-1429 s12, InstallStore: the squad move hooks (ActivePlatoon remove / add member) */
void OwnInstallSquadSaveKeep(unsigned long long base);   /* T-1027 D2, InstallStore: the engine squad save 0x4FEB10 and rebuild 0x4FE980 keep an unread squad as loaded (F2418) */
void OwnSquadDestroyed(void* platoon, int counted, int living);   /* T-1429 s12 fold 1, MAIN THREAD, the engine's squad destroy before its step: gone decision, tracking dropped */
void OwnSquadDestroyedOff(void* platoon);   /* T-1429 s12 fold 1, ANY THREAD: the same destroy off the main thread - tracking dropped at the next frame */
int  OwnSquadKillPick(const std::string& which, unsigned int* uid, std::string* label);   /* T-1429 s12 TEST-ONLY, MAIN THREAD: `kill squadof:<sid>|newest` - a living member of an own squad */
void OwnInstallMmo3(unsigned long long base);    /* InstallStore: the Research::setResearched 0x833680 detour, and Research::setLevel's (the own bench level) */
void OwnResBenchForget();                         /* the world torn down: this game's own bench level back to 0 */
void OwnNoteFactionChange();                      /* ANY THREAD: a detoured relation writer touched a pair with this game's player faction */
bool OwnBuildTick(unsigned long now);             /* mmo8a, MAIN THREAD, from OwnTick: pp.build when the build registry marked it (true = it ran) */
void OwnBuildTeardownFlush();                     /* mmo8a3 (D1), MAIN THREAD, world teardown: pp.build's dirty rows to the writer before the build registry's generation bump */
bool OwnHelpTick(unsigned long now);              /* help1 fold (review MED 5/6), MAIN THREAD, from OwnTick: pp.help read for this store + world, written when build.cpp marked it */
void OwnHelpTeardownFlush();                      /* help1 fold, MAIN THREAD, world teardown: pp.help's marked rows to the writer before build.cpp forgets them (T-1580 fold A: from OwnTeardownFlushOutgoing, above StoreWorldLoadBegan) */
void OwnHelpQuitFlush();                          /* help1 fold, MAIN THREAD, process exit: the same, before the exit waits for the writer */
bool OwnOpTick(unsigned long now);                /* T-1580 piece 1, MAIN THREAD, from OwnTick: pp.outposts read for this store + world (joined to the found set), written when the set gains an id or a load's set is taken */
void OwnOpFlush(const char* why);                 /* T-1580 piece 1, MAIN THREAD, world teardown / process exit: a pending pp.outposts write to the writer (the teardown's from OwnTeardownFlushOutgoing, above StoreWorldLoadBegan - fold A) */
bool OwnSetTick(unsigned long now);               /* T-1580 piece 9, MAIN THREAD, from OwnTick: pp.settings - the live AI options, formation and camera compared once a second with the last written; an AI option or formation change written at once, a camera-only change held for the save / teardown / quit */
void OwnSetFlush(const char* why);                /* T-1580 piece 9 fold MED 3, MAIN THREAD, world teardown / process exit: the held camera-only change, as last read (no engine read) */
bool OwnCatTick(unsigned long now);               /* MAIN THREAD, from OwnTick: at most one category check a frame (true = it ran) */
void OwnCatForget();                              /* MAIN THREAD: a world reset - every category is checked again at once */
void OwnRestoreTick();                            /* MAIN THREAD, InQueueDrain: the restore at the inv7a edge (once per load) */
int  OwnPokeMoney(int money, std::string* status);   /* MAIN THREAD, `ownsave poke money <n>` (TEST, decision M7) */
std::string OwnMmo3ReportText();                  /* MAIN THREAD, the report's mmo3 group */

/* ---- mmo6: a cross-player hand-over is two record writes, with a ledger (e47-mmo-design.md 1.3, 7 item 6) ---- */
bool OwnStoreCommittedSeq(const std::string& key, unsigned long long* seq);   /* MAIN THREAD: the seq of key's last COMMITTED record */
/* MAIN THREAD: pp.ledger in the store folder - read, `line` appended, the last `cap` kept, written to a temp file, flushed and
   renamed over the old one (never in place). *linesNow = the lines the file now holds. false = no store or the write failed. */
bool OwnLedgerAppend(const std::string& line, unsigned int cap, int* linesNow);
/* inv7c's READ HELPER. MAIN THREAD: every line of the current store's pp.ledger that parses, oldest first; *badLines the rest.
   false = no store folder or no ledger file. */
bool OwnLedgerRead(std::vector<coopown::LedgerEntry>* out, int* badLines);
/* MAIN THREAD (items.cpp, a completed hand-over, BEFORE OwnMarkCharDirtyNow): one ledger line - only while the writer is on. */
/* mmo6 fold: dirIn / role take these (equal to coopown::kLedgerOut/In/Rev and kLedgerRoleRequester/Owner, ownrec.h) */
const int kHandOut = 0, kHandIn = 1, kHandRev = 2, kHandRequester = 1, kHandOwner = 2;
void OwnHandOverLedger(unsigned int uid, const char* sid, int qty, int dirIn, unsigned int msgId, int peerSlot, int role);

/* ---- restore1b1: the records high-water and the checkpoints (restoreguard.h) ---- */
unsigned long long OwnStoreCommittedHigh();   /* ANY THREAD: the highest COMMITTED own seq of the open store (the index's at open); 0 = none */
/* restore1b1 fold (review item 4): A CHECKPOINT IS A JOB FOR THE RECORDS WRITER THREAD, run between two records (the thread takes
   no record while it copies). It copies the records folder's files (own.index first, no *.tmp, no sub-folder) into
   <store>\checkpoint\<world>\<tag>\ through <tag>.part and a rename, then prunes that world's folder (restoreguard::PruneSelect)
   to the Recycle Bin - only when the drive's bin can take every selected folder (review item 6). MAIN THREAD: queue one (at most
   8 waiting; false = no store open or the queue is full). */
bool OwnStoreCheckpointRequest(const std::string& tag, const std::string& world, unsigned int cap);
/* One job's result, for the main thread to log and count. rc: 1 made, 0 already there, -1 no store, -3 a copy / folder / rename
   failed (the .part goes to the Recycle Bin when it can). pruneNoBin = folders the prune selected and left, the bin could not take them. */
struct OwnCpResult
{
    std::string tag, world; int rc; long long bytes; int pruned, pruneFailed, pruneNoBin;
    OwnCpResult() : rc(0), bytes(0), pruned(0), pruneFailed(0), pruneNoBin(0) {}
};
bool OwnStoreCheckpointSettled();                 /* fold 2: ANY THREAD - no checkpoint job waiting and the writer idle */
long long OwnStoreCheckpointNotesDropped();       /* fold 2: results lost because 32 were already waiting */
void OwnStoreCheckpointResults(std::vector<OwnCpResult>* out);   /* MAIN THREAD: the finished jobs' results since the last call (appended) */

bool OwnStoreIdleNow();                           /* ANY THREAD: no record, checkpoint job or plain file waiting and the writer idle */
/* PLAIN FILES WRITTEN BEHIND THE GAME by the same one thread, after its records: a temp file, then renamed over the old one, not flushed.
   A path queued again before it is written keeps only its newest bytes. Whoever queues a file keeps its bytes at hand for its own reads
   until it is written. A closing game waits for them as for its records (OwnStoreIdleNow). */
bool OwnFileQueue(const std::string& path, const std::vector<char>& bytes, unsigned long long tell = 0, const std::vector<std::string>* needs = 0);   /* MAIN THREAD: false = no writer thread, write it yourself. tell: not 0 = OwnFileLanded says when this version is on the disk. needs: files that go to the disk before it */
int  OwnFilesStillWaiting(std::vector<std::string>* paths);   /* ANY THREAD: *paths keeps those not on the disk yet as they were queued last; how many */
int  OwnFileLanded(const std::string& path, unsigned long long tell, unsigned long long* fileStamp);   /* MAIN THREAD: 1 = it is there now (said once), *fileStamp = filequeue::FileStamp of the file */
double OwnFileStopMs();   /* MAIN THREAD: the time spent in OwnFileStop since the program began - what the main thread waited for the writer thread */
int  OwnFileStop(const std::string& path, unsigned long long tell, unsigned long long* fileStamp);     /* MAIN THREAD, before path is written or deleted by another road: nothing waits for it afterwards; a write under way is waited for. 1 = version tell got to the disk; -1 = that write did not end in 5 s: nothing is changed, and path may not be touched now */
bool OwnFilePeek(const std::string& path, std::vector<char>* bytes);   /* ANY THREAD: the bytes that wait to be written to path; false = none, read the file */
/* PLAIN FILES READ AHEAD by the same thread, when it has nothing to write: every file of folder dir whose name begins with head and ends with
   tail. Started again: what was under way is let go */
void OwnFilesAhead(const std::string& dir, const std::string& head, const std::string& tail);          /* MAIN THREAD; dir empty = stop */
bool OwnFileAheadAsk(const std::string& path);    /* MAIN THREAD: this one next; false = no thread, read it yourself */
int  OwnFilesAheadNames(std::vector<std::string>* names);   /* MAIN THREAD: 1 = the folder is listed, *names its files (said once a start) */
void OwnFilesAheadTake(size_t most, std::vector<std::pair<std::string, std::vector<char> > >* files);   /* MAIN THREAD: files read since, path and bytes (no bytes = it does not read) */
int  OwnFilesWaiting();                           /* ANY THREAD: files queued, being written, or not written yet after a failed try (tried again every few seconds) */
bool OwnFilesDrain(unsigned int ms);              /* MAIN THREAD: the failed ones are tried at once, and it waits at most ms for all; true = none left */
void OwnFilesStat(long long* written, long long* failed, long long* lastErr);   /* ANY THREAD: since the start; lastErr: the last Windows error */
/* ---- T-885 piece 1 (docs/design-ownrec.md): every record goes to the world server (ownupload.cpp) ---- */
void OwnStoreUpNotes(std::vector<std::string>* out);   /* MAIN THREAD: the keys committed / text files written since the last call (appended) */
void OwnStoreUpNoteText(const std::string& name);      /* MAIN THREAD: a travelling text file (pp.left.notes, pp.ledger, pp.handover) was written */
bool OwnStoreCommittedLine(const std::string& key, unsigned long long* seq, long long* len, unsigned int* crc, int* chars, long long* writtenAt = 0);   /* MAIN THREAD: key's last COMMITTED index line */
void OwnUpTick();                                 /* MAIN THREAD, every frame from OwnTick: the outbox - send what is unconfirmed */
void OwnUpOnWelcome();                            /* MAIN THREAD, every WELCOME: every unconfirmed record is sent again */
bool OwnUpConfirmedW(const std::string& key, unsigned long long* w);   /* MAIN THREAD: the write number of key's record the world server last confirmed; false = none */
void OwnUpOnOk(const std::vector<char>& payload);  /* MAIN THREAD, an OWNREC OK from the world server */
bool OwnUpIdleNow();                              /* MAIN THREAD: nothing of this store waits to go up and no copy sent is unanswered */
std::string OwnUpReportToken();                   /* MAIN THREAD: ownrec[...] on the REPORT line */
int  OwnUpCommand(const std::string& arg, std::string* status);   /* MAIN THREAD, the TEST-ONLY `ownrec compare | hold on|off | droplist on|off` lever */
/* THE WORLD WENT BACK (wentback.h; store.cpp): until the people here are checked against the world server's list no record of this player is
   written or sent. The writers' own ticks wait; these two are the last door. */
bool WentBackHeld();                              /* any thread: 1 = nothing of this player is written, sent or saved now */
int  WentBackEnqueueHeld(const std::string& key); /* MAIN THREAD, OwnStoreEnqueue: 1 = held - this game's own record is dropped, counted (expected never) */
void WentBackSentNote(const std::string& key);    /* MAIN THREAD, the outbox: a record went up - counted when it was to be held (expected never) */
/* while one of these stands, what is queued is the world server's own copy (the take, the fetch): never held */
struct OwnFilingWorldCopy { OwnFilingWorldCopy(); ~OwnFilingWorldCopy(); };
/* store.cpp */
std::string OwnAutoStoreWant();                                          /* T-490: MAIN THREAD - the player's records store name for this link's world */
void OwnAutoStoreBeforeLoad();                                           /* T-251 fold 2: MAIN THREAD, the load gate and loadGame - the player's store opened before the load */
bool OwnWorldLive();                                                     /* mmo1b: MAIN THREAD - a live world the records writer may touch */
/* ---- T-885 piece 2 "Take" (docs/design-ownrec.md section 3): the world server's copy restores the player's records before every load ---- */
bool OwnTakeRefusedFor(const std::string& store, long linkGen);   /* ownupload.cpp, MAIN THREAD: fold round 2 - the take on this link for this store ended refused (a key the world holds newer not taken): the load gate refuses */
void OwnTakeLoadGone();                           /* ownupload.cpp, MAIN THREAD (PreloadNoRequest): the load request went away - a refused take is forgotten, the next load takes again */
void OwnTakeHeard();                              /* ownupload.cpp, MAIN THREAD (PumpLink): a message arrived on the world server's link - progress for the take's stall timer */
int  OwnTakeHold(long linkGen);                   /* ownupload.cpp, MAIN THREAD, PreloadHoldsTitleLoad: 1 = the load stays held this frame (the take runs), 0 = taken (or nothing to take) on this link */
long long OwnTakeFinishes();                      /* ownupload.cpp, MAIN THREAD (T-1578 review fold 6): takes finished in this process */
bool OwnTakeCleanWithRows(const std::string& store, long linkGen);   /* ownupload.cpp, MAIN THREAD (F2578 fold a): the clean take's index has rows */
int  OwnServerWinsFetch(const std::string& key);   /* ownupload.cpp, MAIN THREAD (F2578 fold b): a held record's world copy asked for once and filed for the next load */
bool OwnTakeCleanFor(const std::string& store, long linkGen);   /* ownupload.cpp, MAIN THREAD (T-1578): the take of this store on this link ended with the world's index read and not refused */
/* ownupload.cpp, MAIN THREAD (T-1578, a fallen row with no write number): the clean take of this store on this link had an index row for key -
   true with *w its write number and *at its stored write time (0 = the world server holds none) */
bool OwnTakeServerRow(const std::string& store, long linkGen, const std::string& key, unsigned long long* w, unsigned long long* at);
int  OwnTakeSquadRows(const std::string& store, long linkGen);   /* ownupload.cpp, MAIN THREAD: how many squad records the clean take's list names; -1 = no clean take */
long long OwnTakeGotCount();                      /* ownupload.cpp, MAIN THREAD: records the last take brought from the world server */
bool OwnTakeDoneFor(const std::string& store, long linkGen);   /* ownupload.cpp, MAIN THREAD: the take of this store finished on this link */
bool OwnTakeUnfinished(std::string* store);       /* ownupload.cpp, MAIN THREAD: T-1575 F2440 review fold - the last take ended without the world server's index (*store its store) */
int  OwnTakeStoreReady(std::string* want);        /* store.cpp, MAIN THREAD: 1 = the player's own store is open (opened here if not), 0 = nothing to take (records off, no profile folder, a test's store), -1 = it did not open */
void OwnTakeRaise(unsigned long long w);          /* store.cpp, MAIN THREAD: own.index's identity set and the write counter raised to at least w */
void OwnTakeGuard(const std::string& store, bool fetchedAny);   /* store.cpp, MAIN THREAD: a store refused earlier is judged again when the take fetched anything (the take never switches the older-records check off - fold round 2) */

}   // namespace coop

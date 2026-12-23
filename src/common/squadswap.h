#pragma once
// A SQUAD'S FILE READ AND THE STORE'S RECORD OF THAT SQUAD: whether the engine's read of a squad's character file is handed the record's
// file instead (Decide), and what is done with the squad's 'never been activated' mark (Platoon+0x114) around such a read. A squad that
// carries the mark has its people built anew from their templates, without their saved state and under new handles, whatever file was
// read - right for the game's own first fill, wrong for people the world's record lists. Pure decisions, no engine reads (store.cpp
// RecordSwapLook, detour_loadFromDisk and detour_memberLoad use them).
#include "squadrestock.h"

namespace squadswap {

// THE READ'S ANSWER, in this order: no record (or one held back); a record saying the squad is gone; a newer record of a context squad,
// whose people arrive by SPAWN; a read inside the game's own restock of the squad (squadrestock.h); a record that does not take over this
// game's own copy; a read the engine will not make (already read, or no target); a record whose file is missing; a container this game's
// own record took; else the record's file is handed over. Only kTake swaps.
enum { kNoRecord = 0, kGone = 1, kContext = 2, kRestock = 3, kNotNewer = 4, kNotReading = 5, kNoFile = 6, kOwnTook = 7, kTake = 8 };
inline int Decide(int haveRecord, int gone, int takesOver, int context, int contextSkips, int insideRestock, int engineReads, int fileThere, int ownTook)
{
    if (haveRecord == 0) return kNoRecord;
    if (gone != 0) return kGone;
    if (takesOver != 0 && contextSkips != 0) return kContext;
    if (context == 0 && insideRestock != 0) return kRestock;
    if (takesOver == 0) return kNotNewer;
    if (engineReads == 0) return kNotReading;
    if (fileThere == 0) return kNoFile;
    if (ownTook != 0) return kOwnTook;
    return kTake;
}

// 1 = clear the mark before the member loader runs: the squad carries it (neverActivated 1; -1 = not read), this very read takes the
// record, the squad is no context squad, and it does not carry the restock mark (restockMark: Platoon+0x118 as read, -1 = not read).
inline int KeepSavedPeople(int neverActivated, int answer, int context, int restockMark)
{
    if (neverActivated != 1 || answer != kTake || context != 0) return 0;
    if (restockMark < 0 || squadrestock::RestockMarked(restockMark) != 0) return 0;
    return 1;
}
// 1 = set the mark again after the loader: it was cleared and nobody was built (people 0; -1 = not read), so the game's own first fill
// goes as it would have.
inline int PutMarkBack(int cleared, int people) { return (cleared != 0 && people == 0) ? 1 : 0; }

}  // namespace squadswap

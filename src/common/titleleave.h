#pragma once
/* GOING BACK TO THE TITLE FROM A RUNNING WORLD - the pure half (store.cpp, config.cpp and ui.cpp do the work).
   Kenshi has no way back to the title from a running world, but another mod can add one: it calls the engine's resetGame, which empties
   the world, and shows the title. Nothing else says that the player left, so the reset itself is the fact it is read from.
   A load, an import and a new game reset the world too, and always from inside the engine's save-request step or its loadGame. A reset
   outside both is the player going back to the title: with a multiplayer role it is also his leaving the world; from single player nothing
   is left or written, and only HOST and JOIN are refused from then on. */
namespace titleleave {

/* the refusal of a HOST or JOIN press after any return to the title, whole */
const char* const kRestartText = "Restart Kenshi to play multiplayer again.";

/* 1 = this resetGame was asked for by no load, import or new game. pumpHooked: this game sees the save-request step at all (without it a
   new game cannot be told from a return, so none is said); inPump / inLoadGame: above 0 inside the step / inside loadGame */
inline int ResetOutsideLoad(int pumpHooked, int inPump, int inLoadGame) { return (pumpHooked != 0 && inPump <= 0 && inLoadGame <= 0) ? 1 : 0; }
/* 1 = this resetGame is a return to the title from a multiplayer world. roleSingle: no multiplayer role */
inline int ResetIsTitleReturn(int roleSingle, int pumpHooked, int inPump, int inLoadGame)
{
    return roleSingle != 0 ? 0 : ResetOutsideLoad(pumpHooked, inPump, inLoadGame);
}
/* 1 = this game went back to the title since it started, from a multiplayer world or a single-player one. Once 1 it stays 1: a second
   world of the same launch is never hosted or joined, whatever is loaded in between. outside: ResetOutsideLoad of this reset */
inline int ReturnedAfter(int returnedBefore, int outside) { return (returnedBefore != 0 || outside != 0) ? 1 : 0; }
/* 1 = this player stands at such a title: the last reset was a return (lastReset 1) and the leave it owes, if any, is made. The engine itself does not say
   so - its own title pointer stays empty and the emptied world's frames go on - so this is what answers "is the title up" and "is a world
   running" there. A load, an import or a new game resets the world again, from inside, and ends it */
inline int AtReturnTitle(int lastReset, int latchUp) { return (lastReset != 0 && latchUp == 0) ? 1 : 0; }
/* 1 = a send, a put-away's record or a queued write for the world is refused. storeLeft: the store is off after a leave; latchUp: back at
   the title, the leave not made yet. Inside the reset (loadDepth above 0) the engine still puts the world's own squads away: their
   records go, as at a load */
inline int SendRefused(int latchUp, int loadDepth, int storeLeft)
{
    if (storeLeft != 0) return 1;
    return (latchUp != 0 && loadDepth == 0) ? 1 : 0;
}
/* 1 = a HOST or JOIN press is refused: this game went back to the title since it started (ReturnedAfter), whatever world the press names */
inline int PressRefused(int returned) { return returned != 0 ? 1 : 0; }
/* the screen the refusal box's OK opens: 1 HOST GAME for a HOST press (mode 0), 2 JOIN GAME for a JOIN - never 0, which opens none */
inline int RefusalReturn(int mode) { return mode == 0 ? 1 : 2; }
/* 1 = the leave stops the world server: only one this game started, and not one that keeps running without its host */
inline int StopsServer(int startedHere, int startedKept) { return (startedHere != 0 && startedKept == 0) ? 1 : 0; }

}   /* namespace titleleave */

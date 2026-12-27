/* lostwrite.h - A RECORD WRITE WHOSE ANSWER CAN NO LONGER COME, for every kind of record a game keeps a copy of (a door, a town building or
 * its generator, a cage's lock, a shop, an area's camp pieces).
 *
 * A game keeps its own write as the known copy as soon as the write is handed to the link. The world server answers each write on that
 * same link, so when the link goes an unanswered write was stored or was not, and nothing will say which. Kept as the known copy it hides
 * the stored record (which then reads as older) and the change is never sent again. So:
 *   - LostSettle: the copy the world server last confirmed is the known one again, and the write is kept beside it as LOST.
 *   - LostStands: a stored record that arrives says whether the lost write is still to be sent - it is while the world still has what this
 *     game last knew it to have; stored after all, or another game's newer record, ends it.
 *   - LostStep: once the new link's records are in, the game that holds the area sends the change again, another holder means the world's
 *     record is laid, and with no holder known it waits for the next area map.
 * REC is the kind's record: it has generation and writerSlot. Pure functions. */
#ifndef SW_LOSTWRITE_H
#define SW_LOSTWRITE_H
namespace lostwrite
{
/* link / sentLink: the link now and the one the write went out on. 1 = the write was unanswered and is lost now (*lost, *lostRec). */
template <class REC>
inline int LostSettle(long link, long sentLink, int* pending, long long* sentStamp, REC* r, int* have, const REC& conf, int confHave, int* lost, REC* lostRec)
{
    if (*pending == 0 || sentLink == link) return 0;
    *pending = 0; *sentStamp = 0;
    *lostRec = *r; *lost = 1;
    *r = conf; *have = confHave;
    return 1;
}
/* conf: the confirmed copy before `arrived` is taken. 1 = the lost write still stands: arrived is this game's own older write or the very
   record known before; 0 = arrived is the lost write stored after all (or a later one of this game), or another game's record. */
template <class REC>
inline int LostStands(const REC& lostRec, int confHave, const REC& conf, const REC& arrived, int mySlot)
{
    if (mySlot >= 0 && arrived.writerSlot == mySlot) return (arrived.generation < lostRec.generation) ? 1 : 0;
    return (confHave != 0 && arrived.generation == conf.generation && arrived.writerSlot == conf.writerSlot) ? 1 : 0;
}
/* a holder read that says 0 for another game and for nobody alike: with nobody holding the area the lost write waits */
inline int LostHold(int weHold, int nobodyHolds) { return (weHold == 0 && nobodyHolds != 0) ? -1 : weHold; }
const int kLostNone = 0, kLostWait = 1, kLostSend = 2, kLostWorldWins = 3;
/* hold: 1 this game holds the area, 0 another game does, -1 not known or nobody. listIn: the new link's records of the area are all in. */
inline int LostStep(int lost, int listIn, int hold)
{
    if (lost == 0) return kLostNone;
    if (listIn == 0 || hold < 0) return kLostWait;
    return (hold == 1) ? kLostSend : kLostWorldWins;
}
}   /* namespace lostwrite */
#endif

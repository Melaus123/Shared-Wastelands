/* squadrelink.h - A SQUAD'S RECORD WRITTEN HERE, ITS ANSWER LOST WITH THE LINK (store.cpp StoreRepushUpTick).
 *
 * This game keeps its own squad write as the record held here as soon as the write is handed to the link. When the link goes before the
 * world server's answer (RECORD_SEQ), the write was stored or it was not. The next link's record list says which: it names every record
 * the world server holds, in full or - when this game's copy is not older - as a header that carries the stored stamp, writer and version.
 *   - LostStep: what becomes of the write once that list is whole.
 *       kRlConfirmed  the list names this game's own write by its very stamp: stored, only its answer was lost. A later stamp proves nothing:
 *                     a header carries the later of the record's and its position's time, and a position note leaves the writer's name.
 *       kRlSend       the world server still has what this write was made from (or an earlier write of this game): the write goes again, on
 *                     the version listed. Another game's write that lands in between moves that version and the world server refuses this one.
 *       kRlTaken      another game runs the squad now: this write is given up and the stored record is asked for.
 *       kRlNewer      another game's later write is stored: the same.
 *       kRlWait       the write went out on this very link (its answer is still to come), the list did not name the squad, or a newer
 *                     record of it waits here to be laid (it replaces this write itself).
 *   - OwnOlder: a listed copy that is an earlier write of this game never replaces the later one held here.
 *   - GoneBook: the people a squad write told the world server are gone, kept until that write is confirmed. A lost write's people go back
 *     on the squad's gone list, so its next write names them again.
 *   - GoneListedStep: a record comes of a squad this game deleted. On a later link than the delete's: it never arrived (a delete that was
 *     stored is not listed, and nothing is asked). On the delete's own link, at a later version than its own: refused as stale, and this
 *     is the stored copy sent back.
 *       kGlSend       the squad stands at the version the delete was made from (or an older one, or a later one this game wrote itself,
 *                     its position notes included): the delete goes again, on the version listed.
 *       kGlStands     another game runs the squad or has written it since (or 3 tries are used up): it lives on, here too.
 *       kGlForget     the delete does not stand here any more.
 *   - KindGoneStep: the same for the record of a box, a door or a town building this game removed. The world server judges those by who holds
 *     the area, not by version, so base is the highest version this game had heard of on that link when the removal went: a record at that
 *     number or below was written before the removal and is still there, one above it is a later one's (a new box on the spot) and stands.
 * Pure functions. */
#ifndef SW_SQUADRELINK_H
#define SW_SQUADRELINK_H
#include <map>
#include <string>
#include <vector>
namespace sqrelink
{
/* what the world server's list says of one squad: the stamp, the writer (the record's owner field) and the version of the stored record */
struct Listed
{
    int known, whole;           /* whole: 1 = noted from a whole record */
    long long at;
    int owner;
    unsigned long long seq;
    Listed() : known(0), whole(0), at(0), owner(0), seq(0) {}
};
typedef std::map<std::string, Listed> ListedBook;
/* withBody 1: a whole record. A message with no body is the header of a record this game holds - or, behind a whole record, only its later
   position, whose version is noted with the whole record's stamp. A header replaces a header (a position note may come before the squad's
   row of the list), and a header that names another writer replaces whatever stood */
inline void ListedNote(ListedBook* book, const std::string& id, long long at, int owner, unsigned long long seq, int withBody)
{
    Listed& l = (*book)[id];
    if (withBody == 0 && l.whole != 0 && l.owner == owner) { if (seq > l.seq) l.seq = seq; return; }
    l.known = 1; l.whole = withBody != 0 ? 1 : 0; l.at = at; l.owner = owner; l.seq = seq;
}
/* 1 = the list named the squad at this version or a later one: a copy of that version says nothing new */
inline int ListedCovers(const ListedBook& book, const std::string& id, unsigned long long seq)
{
    const ListedBook::const_iterator b = book.find(id);
    return (seq != 0 && b != book.end() && b->second.known != 0 && seq <= b->second.seq) ? 1 : 0;
}
struct Lost
{
    int unconfirmed;            /* 1 = the record held here is this game's own write and no answer to it came */
    long long at;               /* its stamp */
    unsigned long long base;    /* the version it was made from (0 = none known) */
    int sentHere;               /* 1 = it went out on the link that is up now */
    int otherRuns;              /* 1 = another game runs the squad */
    int newerWaits;             /* 1 = a newer record of the squad waits here to be laid */
    Lost() : unconfirmed(0), at(0), base(0), sentHere(0), otherRuns(0), newerWaits(0) {}
};
const int kRlNone = 0, kRlConfirmed = 1, kRlSend = 2, kRlTaken = 3, kRlNewer = 4, kRlWait = 5;
/* ownerMine: the listed record's writer is this game. *sendBase: the version the write goes again on (kRlSend) */
inline int LostStep(const Lost& w, const Listed& l, int ownerMine, unsigned long long* sendBase)
{
    if (w.unconfirmed == 0) return kRlNone;
    if (l.known == 0) return kRlWait;
    if (ownerMine != 0 && l.at == w.at) return kRlConfirmed;
    if (w.sentHere != 0) return kRlWait;
    if (w.newerWaits != 0) return kRlWait;
    if (w.otherRuns != 0) return kRlTaken;
    if (ownerMine == 0 && l.seq > w.base) return kRlNewer;
    *sendBase = l.seq;
    return kRlSend;
}
/* 1 = the arriving listed copy is an earlier write of this game than the unconfirmed one held here */
inline int OwnOlder(int listing, int unconfirmed, int ownerMine, long long arrivedAt, long long heldAt)
{
    return (listing != 0 && unconfirmed != 0 && ownerMine != 0 && arrivedAt < heldAt) ? 1 : 0;
}
/* one person a squad write named as gone: the write's stamp, the link it went out on, his uid and why he is gone */
struct GoneRow
{
    long long at; long link; unsigned int uid, why;
    GoneRow() : at(0), link(0), uid(0), why(0) {}
};
typedef std::map<std::string, std::vector<GoneRow> > GoneBook;
inline void GoneSent(GoneBook* book, const std::string& id, long long at, long link, unsigned int uid, unsigned int why)
{
    if (id.empty() || uid == 0) return;
    GoneRow r; r.at = at; r.link = link; r.uid = uid; r.why = why;
    (*book)[id].push_back(r);
}
/* 1 = a person an unstored write named as gone may still be named: always while this game's write of the squad stands (writes), and of a
   squad another game runs or has written since only one who left it - a dead one lives in the record that stands (whyLeft: why == left) */
inline int GoneStands(int writes, int whyLeft) { return (writes != 0 || whyLeft != 0) ? 1 : 0; }
/* the answer to the write stamped `at`: its people are told. Answers come in the order of the writes, so an earlier write still here was
   not stored: its people into *back */
inline void GoneAnswered(GoneBook* book, const std::string& id, long long at, std::vector<GoneRow>* back)
{
    back->clear();
    const GoneBook::iterator b = book->find(id);
    if (b == book->end()) return;
    std::vector<GoneRow> stay;
    for (size_t i = 0; i < b->second.size(); ++i)
    {
        if (b->second[i].at > at) stay.push_back(b->second[i]);
        else if (b->second[i].at < at) back->push_back(b->second[i]);
    }
    if (stay.empty()) book->erase(b); else b->second.swap(stay);
}
/* the squad's writes of the link that is up count as lost with an earlier one: they went out before the list named the squad */
inline void GoneUnsent(GoneBook* book, const std::string& id)
{
    const GoneBook::iterator b = book->find(id);
    for (size_t i = 0; b != book->end() && i < b->second.size(); ++i) b->second[i].link = -1;
}
/* a new link (link), its record list whole: the write of an earlier link that the list names as this game's (stamp storedAt; 0 = it names
   none) is stored; the people of every other one into *back */
inline void GoneRelink(GoneBook* book, const std::string& id, long link, long long storedAt, std::vector<GoneRow>* back)
{
    back->clear();
    const GoneBook::iterator b = book->find(id);
    if (b == book->end()) return;
    std::vector<GoneRow> stay;
    for (size_t i = 0; i < b->second.size(); ++i)
    {
        if (b->second[i].link == link) stay.push_back(b->second[i]);
        else if (b->second[i].at != storedAt) back->push_back(b->second[i]);
    }
    if (stay.empty()) book->erase(b); else b->second.swap(stay);
}
const int kGlNone = 0, kGlSend = 1, kGlStands = 2, kGlForget = 3;
const int kGoneTriesMax = 3;
/* sentHere: 1 = the delete went out on the link that is up now: a copy at its own version or an older one crossed it. marked: 1 = the squad's deleted mark stands
   here. base: the version the delete was made from (0 = none known). listed: the version that came, written by this game (ownerMine) or by
   another. mayWrite: 1 = no other game runs the squad and the world server refused no write of it here */
inline int GoneListedStep(int sentHere, int marked, unsigned long long base, unsigned long long listed, int ownerMine, int mayWrite, int tries)
{
    if (listed == 0 || (sentHere != 0 && listed <= base)) return kGlNone;
    if (marked == 0) return kGlForget;
    if (mayWrite == 0 || tries >= kGoneTriesMax) return kGlStands;
    if (listed > base && ownerMine == 0) return kGlStands;
    return kGlSend;
}
inline int KindGoneStep(int sentHere, int sameWorld, unsigned long long base, unsigned long long listed, int tries)
{
    return GoneListedStep(sentHere, sameWorld, base, listed, 0, 1, tries);
}
}   /* namespace sqrelink */
#endif

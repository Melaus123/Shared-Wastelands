#pragma once
/* T-1587 (F2577): A GAME CUT OFF FROM THE WORLD SERVER STILL HAS ITS AREAS OPEN.
   When a game's link drops ('disconnected' - not a clean leave), the world server keeps the areas that game's last AREAS report
   listed as AWAY for kAwayWindowSec. Who is in charge of an area is NOT decided from this (owner 1552: a link drop is a leave for
   the holder rules - those still read only the live reports); it answers only 'does any game still see this area's items' -
   the world server's squad delete judges (AreaOtherLoadedCount, SquadOtherLoaded) and, through the AREAMAP's away trailer, a
   game's area-close ground write (OtherSeesAreaTS). The slot's first listing report after it is back replaces the entry: an area
   it lists is live again; one it does not list ends there. A game back on a live link that has not reported yet holds its entry past the
   window (it is joining or loading), up to kAwayBackCapSec more. At the window's end with no return, an area no live game lists and
   no other away entry keeps has its stored ground record marked closed (groundrec.h kGrFlagClosed): the next game to load it
   builds none of its made-in-play rows, as the plain game's close drops them (owner decision 977 b).
   Pure functions; the world server (store_main.cpp) and the game (zones.cpp) compile this header, and the offline suite. */
#include <map>
#include <set>
#include <vector>
#include <utility>
#include <cstring>

namespace areaaway {

/* the reconnect window: 15 minutes (owner decision 2105). */
const double kAwayWindowSec = 900.0;

/* 1 = a close of this kind keeps the game's areas away: only a lost link (PeerGone "disconnected"). A clean leave ("left (its
   SESSION_CLOSING)"), the HELLO deadline and the eviction by its own player's new connection keep nothing. */
inline int AwayKeepsOnClose(const char* how) { return (how != 0 && std::strcmp(how, "disconnected") == 0) ? 1 : 0; }
/* 1 = a close of this kind ends an away entry the slot still has (it dropped, came back and has not reported yet): a clean leave - its
   game is exiting, so its areas are closed now. T-1552 (owner 2108): a QUIT_BYE's leave ("left (quit)", peergone.h kHowQuit) is one too.
   The eviction by its own new connection is its return, not an end. */
inline int AwayEndsOnClose(const char* how) { return (how != 0 && (std::strcmp(how, "left (its SESSION_CLOSING)") == 0 || std::strcmp(how, "left (quit)") == 0)) ? 1 : 0; }

struct Away { std::set<int> areas; double since; int heldBack; Away() : since(0.0), heldBack(0) {} };   /* heldBack: 1 once the entry is kept past the window because its game is back on a live link (AwayExpire) */
typedef std::map<int, Away> Book;   /* key = the slot whose link dropped; areas = area keys (cooplive::AreaKey) */

/* a lost link: the slot's last reported areas are kept away from now. Returns how many. An empty set keeps nothing and leaves an
   entry already there as it is (a second drop before the slot reported again: the first drop's areas and clock stand). */
inline int AwayStart(Book* b, int slot, const std::set<int>& loaded, double now)
{
    if (b == 0 || slot < 0 || loaded.empty()) return 0;
    Away& a = (*b)[slot];
    a.areas = loaded; a.since = now; a.heldBack = 0;
    return (int)loaded.size();
}

/* the slot's first listing report after its return replaces its entry: the areas it lists are live again; the ones it does not list
   end now and go to *ended (may be 0). Returns 1 when the slot had an entry. */
inline int AwayReplace(Book* b, int slot, const std::set<int>& listed, std::vector<int>* ended)
{
    if (b == 0) return 0;
    const Book::iterator it = b->find(slot);
    if (it == b->end()) return 0;
    for (std::set<int>::const_iterator k = it->second.areas.begin(); k != it->second.areas.end(); ++k)
        if (listed.count(*k) == 0 && ended != 0) ended->push_back(*k);
    b->erase(it);
    return 1;
}

/* the hard cap past the window: a game back on a live link that has not sent its first listing report holds its entry past the window
   (it is joining or loading - its report will replace the entry), but never longer than window + kAwayBackCapSec */
const double kAwayBackCapSec = 120.0;
const int kAwayKeep = 0, kAwayEnd = 1, kAwayHoldBack = 2;
/* one entry at `age` seconds: kept inside the window; past it, held while its slot is back on a live link (backLive), up to window + cap */
inline int AwayExpireDecide(double age, double window, double cap, int backLive)
{
    if (age < window) return kAwayKeep;
    if (backLive != 0 && age < window + cap) return kAwayHoldBack;
    return kAwayEnd;
}
/* the window's end: every entry AwayExpireDecide ends goes, its (slot, area) pairs to *ended; an entry whose slot is in backLive (may be 0:
   none) is held as AwayExpireDecide says - *newlyHeld (may be 0) counts the entries held back for the first time. Returns the entries ended. */
inline int AwayExpire(Book* b, double now, double window, double cap, const std::set<int>* backLive, std::vector<std::pair<int, int> >* ended, int* newlyHeld = 0)
{
    if (b == 0) return 0;
    int n = 0;
    for (Book::iterator it = b->begin(); it != b->end(); )
    {
        const int d = AwayExpireDecide(now - it->second.since, window, cap, (backLive != 0 && backLive->count(it->first) != 0) ? 1 : 0);
        if (d == kAwayHoldBack && it->second.heldBack == 0) { it->second.heldBack = 1; if (newlyHeld != 0) ++*newlyHeld; }
        if (d != kAwayEnd) { ++it; continue; }
        for (std::set<int>::const_iterator k = it->second.areas.begin(); k != it->second.areas.end(); ++k)
            if (ended != 0) ended->push_back(std::make_pair(it->first, *k));
        b->erase(it++); ++n;
    }
    return n;
}

/* how many slots other than exceptSlot keep area key k away */
inline int AwayCount(const Book& b, int k, int exceptSlot)
{
    int n = 0;
    for (Book::const_iterator it = b.begin(); it != b.end(); ++it) if (it->first != exceptSlot && it->second.areas.count(k) != 0) ++n;
    return n;
}

/* the window end's verdict for one area: 1 = mark its stored ground record closed - no live game lists it, no other away entry keeps
   it, the stored record has made-in-play rows and is not marked already. Anything else leaves the record as it is (a live game's own
   area close decides then). */
inline int AwayEndDrops(int liveListing, int otherAway, int recordMadeRows, int alreadyClosed)
{
    return (liveListing == 0 && otherAway == 0 && recordMadeRows > 0 && alreadyClosed == 0) ? 1 : 0;
}

/* THE AREAMAP'S AWAY TRAILER (protocol 216): after the rows, u8 kAwayTag, u16 count, then count x {u8 x, u8 y, u16 slot} - each
   (area, slot) kept away. A map with no trailer has none away (AreaMapLayout allows trailing bytes; nothing else follows the rows). */
const unsigned char kAwayTag = 0xA7u;
const int kAwayMaxRows = 4096;
struct AwayRow { int x, y, slot; AwayRow() : x(0), y(0), slot(0) {} AwayRow(int ax, int ay, int s) : x(ax), y(ay), slot(s) {} };

/* rows past kAwayMaxRows, off the 64 x 64 grid or with a slot that does not fit two bytes are left out; returns the rows written */
inline int AwayTrailerPut(std::vector<char>* b, const std::vector<AwayRow>& rows)
{
    if (b == 0) return 0;
    const size_t head = b->size();
    b->push_back((char)kAwayTag); b->push_back(0); b->push_back(0);
    int n = 0;
    for (size_t i = 0; i < rows.size() && n < kAwayMaxRows; ++i)
    {
        const AwayRow& r = rows[i];
        if (r.x < 0 || r.x >= 64 || r.y < 0 || r.y >= 64 || r.slot < 0 || r.slot >= 0xFFFF) continue;
        b->push_back((char)(unsigned char)r.x); b->push_back((char)(unsigned char)r.y);
        b->push_back((char)(unsigned char)(r.slot & 0xFF)); b->push_back((char)(unsigned char)((r.slot >> 8) & 0xFF));
        ++n;
    }
    (*b)[head + 1] = (char)(unsigned char)(n & 0xFF); (*b)[head + 2] = (char)(unsigned char)((n >> 8) & 0xFF);
    return n;
}

/* reads the trailer at p[at..n). Returns 1 and fills *rows when one is there whole; 0 (rows empty) when there is none or it is
   malformed (a short row, a count over kAwayMaxRows, an area off the grid) - a map whose trailer does not read keeps nothing away. */
inline int AwayTrailerRead(const unsigned char* p, size_t n, size_t at, std::vector<AwayRow>* rows)
{
    if (rows == 0) return 0;
    rows->clear();
    if (p == 0 || at >= n || n - at < 3 || p[at] != kAwayTag) return 0;
    const unsigned c = (unsigned)p[at + 1] | ((unsigned)p[at + 2] << 8);
    if (c > (unsigned)kAwayMaxRows || n - at - 3 < (size_t)c * 4) return 0;
    std::vector<AwayRow> out;
    for (unsigned i = 0; i < c; ++i)
    {
        const unsigned char* r = p + at + 3 + (size_t)i * 4;
        if (r[0] >= 64 || r[1] >= 64) return 0;
        out.push_back(AwayRow((int)r[0], (int)r[1], (int)((unsigned)r[2] | ((unsigned)r[3] << 8))));
    }
    rows->swap(out);
    return 1;
}

}   /* namespace areaaway */

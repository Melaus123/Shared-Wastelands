/* src/common/handoverline.h - ONE SELF-CHECK LINE PER HANDOVER.
 *
 * A handover is a change of which game is in charge of something: an area's holder, a squad's writer, a character's runner, the
 * world's steward, a lent raid squad. Each game writes one line at the moment its own belief changes, and the world server one line
 * per area move and per squad writer move, so a checker reading every log of one run can find two-in-charge and none-in-charge.
 *
 *   game:          [HANDOVER] <road> <key> me=<slot|none> inCharge=<slot|none|me|other> why=<event> gen=<n> atMs=<ms>
 *   world server:  HANDOVER <road> <key> from=<slot|none> to=<slot|none> why=<event> gen=<n> atMs=<ms>
 *
 * road: area / writer / runner / steward / lend. key: area "x,y"; writer the squad's world id; runner the character uid; steward "-";
 * lend the lend key "lender|id|serial". A key or why with a space, tab or line break has each such character written as '_' (squad
 * ids carry names with spaces), on the game and the world server alike, so one squad has one key in every log.
 * inCharge "other" is the steward road's only: a game is told whether it is the steward, never which slot is.
 * atMs is GetTickCount64, one count for the whole machine, so lines of games and the world server on one machine line up.
 *
 * No rate limit; a hard cap of kCapPerRoad lines per process per road, one cap line when it is reached, and every line past it
 * counted: handover[area,writer,runner,steward,lend,capped] on the REPORT line. Pure text and arithmetic - the plugin's
 * handoverlog.h and the world server write the lines. C++03 (VS2010 v100).
 */
#ifndef SW_HANDOVERLINE_H
#define SW_HANDOVERLINE_H

#include <string>
#include <cstdio>

namespace handover {

enum { kArea = 0, kWriter = 1, kRunner = 2, kSteward = 3, kLend = 4, kRoads = 5 };
const long long kCapPerRoad = 20000;
/* the in-charge values that are not a slot */
enum { kSlotNone = -1, kSlotMe = -2, kSlotOther = -3 };
/* CapDecide's answers */
enum { kCapQuiet = 0, kCapWrite = 1, kCapSayCap = 2 };

inline const char* RoadName(int road)
{
    switch (road)
    {
    case kArea: return "area";
    case kWriter: return "writer";
    case kRunner: return "runner";
    case kSteward: return "steward";
    case kLend: return "lend";
    default: return "unknown";
    }
}
inline std::string Num(long long v) { char b[32]; _snprintf(b, 31, "%lld", v); b[31] = 0; return b; }
inline std::string UNum(unsigned long long v) { char b[32]; _snprintf(b, 31, "%llu", v); b[31] = 0; return b; }
/* one word: every space, tab and line break becomes '_'; an empty text is "-" */
inline std::string Token(const std::string& s)
{
    if (s.empty()) return "-";
    std::string t(s);
    for (size_t i = 0; i < t.size(); ++i)
        if (t[i] == ' ' || t[i] == '\t' || t[i] == '\r' || t[i] == '\n') t[i] = '_';
    return t;
}
inline std::string AreaKey(int x, int y) { return Num(x) + "," + Num(y); }
/* a slot as the line names it: < 0 is nobody */
inline std::string SlotText(int slot) { return slot >= 0 ? Num(slot) : std::string("none"); }
/* the game's in-charge word: this game's own slot is "me" */
inline std::string InChargeText(int mySlot, int inCharge)
{
    if (inCharge == kSlotMe || (inCharge >= 0 && inCharge == mySlot)) return "me";
    if (inCharge == kSlotOther) return "other";
    return SlotText(inCharge);
}
/* each road's belief, from the facts the game reads live at the change */
inline int WriterInCharge(int grantedHere, int otherSlot) { return grantedHere != 0 ? (int)kSlotMe : otherSlot >= 0 ? otherSlot : (int)kSlotNone; }
inline int RunnerInCharge(int runsHere, int ownerSlot) { return runsHere != 0 ? (int)kSlotMe : ownerSlot >= 0 ? ownerSlot : (int)kSlotNone; }
inline int StewardInCharge(int stewardHere) { return stewardHere != 0 ? (int)kSlotMe : (int)kSlotOther; }

/* tail: written after atMs as it is (the writer line's WriterTail) */
inline std::string GameLine(int road, const std::string& key, int mySlot, int inCharge, const std::string& why, unsigned long long gen, unsigned long long atMs,
                            const std::string& tail = std::string())
{
    return std::string("[HANDOVER] ") + RoadName(road) + " " + Token(key) + " me=" + SlotText(mySlot) + " inCharge=" + InChargeText(mySlot, inCharge)
         + " why=" + Token(why) + " gen=" + UNum(gen) + " atMs=" + UNum(atMs) + tail;
}
/* T-1586: the writer line's inCharge=me means "this game holds the writer grant"; the world server's to= names the RUNNING writer. So the
   game's writer line also says grant=<0|1> (it holds the grant) and, where this game knows it at the change, runs=<0|1> (the world server's
   running writer is this game: 1 after its granted RUNS take, 0 after a note naming another game, a refusal or its release). runs < 0 =
   not known here - no runs= field, and a checker reads inCharge as before. */
inline std::string WriterTail(int grant, int runs)
{
    std::string s = std::string(" grant=") + (grant != 0 ? "1" : "0");
    if (runs >= 0) s += std::string(" runs=") + (runs != 0 ? "1" : "0");
    return s;
}
inline std::string ServerLine(int road, const std::string& key, int fromSlot, int toSlot, const std::string& why, unsigned long long gen, unsigned long long atMs)
{
    return std::string("HANDOVER ") + RoadName(road) + " " + Token(key) + " from=" + SlotText(fromSlot) + " to=" + SlotText(toSlot)
         + " why=" + Token(why) + " gen=" + UNum(gen) + " atMs=" + UNum(atMs);
}
/* attemptsAfter: this road's lines asked for so far, this one included */
inline int CapDecide(long long attemptsAfter)
{
    if (attemptsAfter <= kCapPerRoad) return kCapWrite;
    return attemptsAfter == kCapPerRoad + 1 ? (int)kCapSayCap : (int)kCapQuiet;
}
inline std::string CapLine(int road, int worldServer)
{
    return std::string(worldServer != 0 ? "HANDOVER " : "[HANDOVER] ") + RoadName(road) + " cap reached: " + Num(kCapPerRoad)
         + " lines written - the rest are counted only (handover[capped] on the REPORT line)";
}
/* attempts: kRoads counts of lines asked for per road */
inline std::string ReportToken(const long long* attempts)
{
    std::string t = " handover[area,writer,runner,steward,lend,capped]=";
    long long capped = 0;
    for (int r = 0; r < kRoads; ++r)
    {
        const long long a = attempts[r] > 0 ? attempts[r] : 0;
        t += Num(a > kCapPerRoad ? kCapPerRoad : a) + ",";
        if (a > kCapPerRoad) capped += a - kCapPerRoad;
    }
    return t + Num(capped);
}

}   /* namespace handover */

#endif

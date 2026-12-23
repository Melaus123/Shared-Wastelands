/* dooronstop.h - the TEST-ONLY lever `dooronstop` (DEV build): door changes made by the world server's silence, not by a clock.
 *
 * A door change is written to the world server only while this game's area map is at most 5 s old (zones.cpp MineHeldTS and
 * AreaHolderSlotSeqTS): past that nobody is known to hold the door's area and the change waits. A timed line reaches a game up to 300
 * frames after it was sent, so no timed line lands in those 5 s for sure. The lever is armed while the server still runs. The server
 * sends its map every second; when it has been silent for kOnStopDueS the doors are changed in one tick, and their writes go to a
 * server that is not there: sent, never answered. An open or a close is written about 1 s after its start (the swing's end), a lock at
 * once - both inside the 5 s. Pure functions; doors.cpp DoorOnStopTick does the rest. */
#ifndef SW_DOORONSTOP_H
#define SW_DOORONSTOP_H
#include <string>
#include <vector>
namespace coopdoor
{
const double kOnStopSilentS = 1.5;   /* a map older than this counts the tick as silent */
const double kOnStopDueS    = 2.0;   /* the doors are changed at this age of the map ... */
const double kOnStopLateS   = 3.5;   /* ... and no more past this one: a swing would end after the 5 s */
const double kOnStopReadS   = 4.8;   /* the doors and their writes are read back at this age */
const int kOnStopTicks = 5;          /* silent ticks in a row first: one long frame is not a silent server */
const size_t kOnStopMax = 8;
const int kOnStopWait = 0, kOnStopFire = 1, kOnStopLate = 2;
inline int DoorOnStopJudge(double mapAgeS, int silentTicks)
{
    if (!(mapAgeS >= kOnStopDueS) || silentTicks < kOnStopTicks) return kOnStopWait;
    return (mapAgeS > kOnStopLateS) ? kOnStopLate : kOnStopFire;
}
struct OnStopStep
{
    int lock;          /* 1 = the lock button, 0 = the other way round: a shut door opened, an open one shut */
    std::string key;   /* the door's key, or `last` */
    OnStopStep() : lock(0) {}
};
/* `<flip|lock>:<key|last>`, 1 to kOnStopMax of them with spaces between; 1 = read, 0 = not (*out empty) */
inline int DoorOnStopParse(const std::string& arg, std::vector<OnStopStep>* out)
{
    out->clear();
    size_t at = 0;
    while (at < arg.size())
    {
        if (arg[at] == ' ') { ++at; continue; }
        size_t end = arg.find(' ', at);
        if (end == std::string::npos) end = arg.size();
        const std::string w = arg.substr(at, end - at);
        at = end;
        OnStopStep s;
        const std::string op = w.substr(0, 5);
        if (op == "lock:") s.lock = 1;
        else if (op != "flip:") { out->clear(); return 0; }
        s.key = w.substr(5);
        if (s.key.empty() || out->size() >= kOnStopMax) { out->clear(); return 0; }
        out->push_back(s);
    }
    return out->empty() ? 0 : 1;
}
}   /* namespace coopdoor */
#endif

/* hostrun.h - after a reconnect, this game's own log says why the host's side was silent (src/common/hostrun.h holds every decision).
   MAIN THREAD ONLY. */
#pragma once

#include <string>
#include <vector>

namespace coop {

void HostRunFrame();   /* every frame, before the world-server link is read: this game's own stand-stills; a hosting game tells its world server of each */
void HostRunPolled(bool up, bool heard, unsigned int packetSilenceMs);   /* the world-server link was read: is it up, did a message come, since when no packet of any kind */
void HostRunLost(bool welcomed, bool byThisGame);   /* that link went down */
void HostRunWelcomed(const std::string& where);     /* its WELCOME, from the world server at `where` (compared, never written) */
void HostRunArrived(const std::vector<char>& payload);   /* HOST_RUN from the world server */
#ifdef SW_DEV_BUILD
std::string HostRunStallAsk(long seconds);   /* TEST-ONLY `gamestall <seconds 1-90>`: the answer; HostRunStallNow then stands still that long, once */
void HostRunStallNow();
#endif

}   /* namespace coop */

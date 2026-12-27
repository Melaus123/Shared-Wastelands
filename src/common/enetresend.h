/* enetresend.h - HOW LONG A LOST GUARANTEED PACKET WAITS FOR ITS NEXT SENDING, and when a link is given up on one packet. Pure: compiled
   into our copy of ENet (src/coop-plugin/third_party/enet/protocol.c, which calls exactly these) and into the offline suite.

   ENet doubles a packet's wait at each loss, without an end: at a round trip of 300 ms the seventh wait is 19 s and the eighth 38 s, and
   everything after it on its channel stands behind it. It closes the link when a packet has had enough sendings and 30 s have passed since
   the oldest unanswered one - which one packet lost eight times in a row reached on its own on a line that carried everything else.

   - The doubled wait of a CONNECTED link ends at kWaitMaxMs, or at the current round trip plus four variances where that is longer (a wait
     under it would send again what is only late). While a link is being made or taken down the doubling is ENet's own, so an unanswered
     dial is given up after the same time as before.
   - A link whose far end answers nothing is still closed: ENet keeps the time of the first unanswered sending until an answer comes
     (peer -> earliestTimeout), and the sixth sending is out long before the 30 s are over, so it closes at the first resend after them
     (30 to 32 s with the terms of gamelink.h; between 30 and 60 s with the doubling).
   - A packet that never arrives while others do (each answer clears earliestTimeout) closes the link when its first sending is the
     link's longest time ago (timeoutMaximum, 60 s): Hopeless. Without it such a link would stand for ever. */
#ifndef COMMON_ENETRESEND_H
#define COMMON_ENETRESEND_H

namespace enetresend {

const unsigned int kWaitMaxMs = 2000;

/* The next wait (ms) of a packet that waited `waited` ms in vain. */
inline unsigned int NextWait(unsigned int waited, unsigned int roundTrip, unsigned int variance, bool connected)
{
    const unsigned int doubled = waited * 2;
    if (!connected) return doubled;
    const unsigned int now = roundTrip + 4 * variance, most = now > kWaitMaxMs ? now : kWaitMaxMs;
    return doubled < most ? doubled : most;
}
/* ENet's own test, (1 << (sends - 1)) >= limit, for any number of sendings (the shift alone turns over past 32). */
inline bool EnoughSends(unsigned int sends, unsigned int limit) { return sends > 31 || (sends > 0 && (1u << (sends - 1)) >= limit); }
/* This one packet was sent often enough and its first sending is `maximum` ms or more ago. */
inline bool Hopeless(unsigned int sends, unsigned int limit, unsigned int sinceFirst, unsigned int maximum) { return EnoughSends(sends, limit) && sinceFirst >= maximum; }
/* Whether an answer makes one sending that was counted lost a LATE one. The far end answers every copy that reaches it, so of a packet with
   S sendings and A answers S - A are lost, and ENet counted a loss at each of its waits' ends: S - 1 of them while the last sending is under
   way, S while the packet waits for another. So the answer that finds the packet under way stands for the last sending, which nobody counted
   lost, and every other one - it finds the packet waiting for its next sending, or finds none any more - takes one loss back. Exact once
   all answers are in; an answer lost on its own way leaves its sending lost. Never more late than lost: that is all a doubled datagram can do. */
inline bool CountsLate(bool found, bool waitsForResend, unsigned int lost, unsigned int late) { return (!found || waitsForResend) && late < lost; }

}   /* namespace enetresend */

#endif

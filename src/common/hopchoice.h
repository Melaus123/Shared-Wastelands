/* src/common/hopchoice.h - T-1522 (owner 1947 a, 2238): KENSHI'S OWN 'Fast zone hopping' IN MULTIPLAYER WORLDS.
 *
 * In a multiplayer world the option is on until this player unticks it there. The value the player has outside multiplayer (own)
 * is put aside while the hold is up and goes back at its end, and it is the only value Kenshi's settings.cfg is ever written with.
 * The untick is kept on this computer, in kenshi-options.cfg in the data folder (beside player.cfg): one line, fastZoneHopping=0.
 * No file, no such line or any other value = on. Plain values in and out, no files and no engine memory: settings.cpp does both;
 * swept by src/coop-test (t_t1522_fast_hop).
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for.
 */
#pragma once

#include <string>

namespace hopchoice {

const char* const kFileName = "kenshi-options.cfg";
const char* const kKey      = "fastZoneHopping=";

/* 1 = the file says this player unticked it in a multiplayer world; the last line with the key counts */
inline int OffIn(const std::string& text)
{
    const std::string key(kKey);
    int off = 0;
    for (size_t at = 0; at < text.size(); )
    {
        size_t nl = text.find('\n', at);
        if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(at, nl - at);
        while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == ' ')) line.erase(line.size() - 1);
        if (line.compare(0, key.size(), key) == 0) off = (line.substr(key.size()) == "0") ? 1 : 0;
        at = nl + 1;
    }
    return off;
}
inline std::string Format(int off) { return std::string(kKey) + (off != 0 ? "0" : "1") + "\r\n"; }

struct Hold { int held; int own; int inForce; };   /* held 1 = own is put aside and inForce was written; each value 0 or 1 */

/* the hold goes up over the option's value now; returns the value to write */
inline int Enter(Hold* h, int now, int off)
{
    h->held = 1; h->own = now != 0 ? 1 : 0; h->inForce = off != 0 ? 0 : 1;
    return h->inForce;
}
/* the Options window is about to write the file and the option holds `now`: 1 = the player changed the box in it, which is the
   choice for multiplayer worlds and the value in force from here; 0 = untouched, no choice */
inline int Chosen(Hold* h, int now)
{
    const int v = now != 0 ? 1 : 0;
    if (h->held == 0 || v == h->inForce) return 0;
    h->inForce = v;
    return 1;
}
/* the hold ends; returns the value to write back */
inline int Leave(Hold* h) { h->held = 0; return h->own; }

}   /* namespace hopchoice */

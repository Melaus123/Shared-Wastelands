/* src/common/modsask.h - T-1634 (owner 2171, 2178): mods-ask.cfg, THE WORLDS WHOSE MODS QUESTION THIS COMPUTER NO LONGER ASKS.
 *
 * The mods question (modlist.h ModsAskDecide) has a tick box, "Don't ask again for this world". A ticked world's id is kept on this
 * player's own computer, in mods-ask.cfg in the data folder (beside player.cfg, tags.cfg and chat.cfg), and is never stored in the
 * world or sent to another game. One line `noask=<world id>` a world; a line whose id is not a world's (coopworld::WorldIdOk), or
 * whose key is another, is ignored; the last kMaxWorlds are kept. Deleting the file asks again everywhere. Pure text in and out,
 * no files; swept by src/coop-test (t_t1634_mods_ask).
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for.
 */
#pragma once

#include <cstddef>
#include <string>
#include <vector>
#include "worlddir.h"   /* coopworld::WorldIdOk */

namespace modsask {

const char* const kFileName = "mods-ask.cfg";
const char* const kKey      = "noask=";
const size_t kMaxWorlds     = 500;
const size_t kMaxFileBytes  = 64 * 1024;   /* a file longer than this is not ours: not read, not written over */

inline bool Has(const std::vector<std::string>& v, const std::string& id)
{
    for (size_t i = 0; i < v.size(); ++i) if (v[i] == id) return true;
    return false;
}
/* false = not a world's id, or already there */
inline bool Add(std::vector<std::string>* v, const std::string& id)
{
    if (!coopworld::WorldIdOk(id) || Has(*v, id)) return false;
    v->push_back(id);
    if (v->size() > kMaxWorlds) v->erase(v->begin(), v->begin() + (v->size() - kMaxWorlds));
    return true;
}
inline std::vector<std::string> Parse(const std::string& text)
{
    std::vector<std::string> v;
    const std::string key(kKey);
    size_t at = 0;
    while (at < text.size())
    {
        size_t nl = text.find('\n', at);
        if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(at, nl - at);
        at = nl + 1;
        while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == ' ' || line[line.size() - 1] == '\t')) line.erase(line.size() - 1);
        if (line.compare(0, key.size(), key) == 0) Add(&v, line.substr(key.size()));
    }
    return v;
}
inline std::string Format(const std::vector<std::string>& v)
{
    std::string s;
    for (size_t i = 0; i < v.size(); ++i) s += kKey + v[i] + "\r\n";
    return s;
}

}   /* namespace modsask */

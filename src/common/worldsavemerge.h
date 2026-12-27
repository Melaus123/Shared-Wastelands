#pragma once
/* LOADING A SAVE OF A WORLD: the files made new from both the save and the world as it was (worldsave.h kFromBoth). Pure text rules.
   A number that was handed out once may never be handed out again, and a player who joined after the save keeps their number. C++03. */
#include <map>
#include <set>
#include <string>
#include <vector>
#include "areaclaim.h"
#include "groundid.h"
#include "ownrecwire.h"
#include "profiles.h"
#include "restoreguard.h"
#include "uidblock.h"
#include "worldsave.h"

namespace worldsave {

inline void MergeLines(const std::string& text, std::vector<std::string>* out)
{
    std::string::size_type at = 0;
    while (at < text.size())
    {
        std::string::size_type e = text.find('\n', at);
        if (e == std::string::npos) e = text.size();
        std::string l = text.substr(at, e - at);
        at = e + 1;
        if (!l.empty() && l[l.size() - 1] == '\r') l.erase(l.size() - 1);
        if (!l.empty()) out->push_back(l);
    }
}
/* slots.txt: every row the world has now, then the save's rows whose player and number are both free (a row dropped since the save) */
inline std::string MergeSlots(const std::string& nowText, const std::string& saveText)
{
    std::string out; std::set<std::string> ids; std::set<int> nums;
    for (int pass = 0; pass < 2; ++pass)
    {
        std::vector<std::string> l;
        MergeLines(pass == 0 ? nowText : saveText, &l);
        for (size_t i = 0; i < l.size(); ++i)
        {
            std::string id; int slot = -1; long long seen = 0;
            if (!coopstore::SlotsLineParse(l[i], &id, &slot, &seen) || ids.count(id) != 0 || nums.count(slot) != 0) continue;
            ids.insert(id); nums.insert(slot);
            out += coopstore::SlotsLineFormat(id, slot, seen) + "\n";
        }
    }
    return out;
}
/* A player's name no active row of rows has: name, or name with the first free number after it, cut to fit. */
inline std::string FreeProfileName(const std::vector<coopprof::Row>& rows, const std::string& name)
{
    if (!coopprof::PlayerNameTaken(rows, name)) return name;
    for (unsigned int k = 2; k < 1000; ++k)
    {
        const std::string tail = " " + coopprof::PNum((long long)k);
        std::string base(name);
        while (base.size() + tail.size() > coopcfg::kCfgPlayerNameFieldMax && !base.empty())
        {   /* a whole character off the end */
            while (!base.empty() && ((unsigned char)base[base.size() - 1] & 0xC0) == 0x80) base.erase(base.size() - 1);
            if (!base.empty()) base.erase(base.size() - 1);
        }
        while (!base.empty() && base[base.size() - 1] == ' ') base.erase(base.size() - 1);
        const std::string c = base + tail;
        if (coopworld::DisplayNameOk(c, 0) && !coopprof::PlayerNameTaken(rows, c)) return c;
    }
    return name;
}
/* profiles.txt: the save's rows as they were (with the number the player has now where the save had none yet), then the characters made
   since the save: kept with their number, marked never played - the loaded world holds nothing of them - and under free names.
   *added = how many of those. The players' bans, admins and rules are other files. */
inline std::string MergeProfiles(const std::string& nowText, const std::string& saveText, int* added)
{
    const std::vector<coopprof::Row> now = coopprof::RowsParseFile(nowText, 0);
    std::vector<coopprof::Row> out = coopprof::RowsParseFile(saveText, 0);
    int n = 0;
    for (size_t i = 0; i < out.size(); ++i)
    {
        const int at = coopprof::FindRow(now, out[i].person, out[i].num);
        if (at >= 0 && out[i].slot < 0) out[i].slot = now[(size_t)at].slot;
    }
    for (size_t i = 0; i < now.size(); ++i)
    {
        if (coopprof::FindRow(out, now[i].person, now[i].num) >= 0) continue;
        coopprof::Row r = now[i];
        r.played = 0; r.lastPlayed = 0; r.imports.clear(); r.creatorAsk = 0;
        if (r.active) { r.name = FreeProfileName(out, r.name); r.faction = coopprof::NamelessFree(out, -1); }   /* a new player's faction name */
        out.push_back(r);
        ++n;
    }
    if (added != 0) *added = n;
    return coopprof::RowsFormatFile(out);
}
inline std::string MergeUidSeats(const std::string& nowText, const std::string& saveText, int* bad)
{
    coopuidblk::UidBlockBook b; int b1 = 0, b2 = 0;
    coopuidblk::UidBlockBookParse(nowText, &b, &b1);
    coopuidblk::UidBlockBookParse(saveText, &b, &b2);   /* the parse keeps the higher number of a seat */
    if (bad != 0) *bad = b1 + b2;
    return coopuidblk::UidBlockBookFormat(b);
}
inline std::string MergeGroundSeats(const std::string& nowText, const std::string& saveText, int* bad)
{
    coopgid::GidBook b; int b1 = 0, b2 = 0;
    coopgid::GidBookParse(nowText, &b, &b1);
    coopgid::GidBookParse(saveText, &b, &b2);
    if (bad != 0) *bad = b1 + b2;
    return coopgid::GidBookFormat(b);
}
inline std::string MergeOwnHighText(const std::string& nowText, const std::string& saveText, int* bad)
{
    restoreguard::OwnBook a, b; int b1 = 0, b2 = 0;
    restoreguard::OwnBookParse(nowText, &a, &b1);
    restoreguard::OwnBookParse(saveText, &b, &b2);
    for (std::map<std::string, unsigned long long>::const_iterator it = b.high.begin(); it != b.high.end(); ++it)
    { unsigned long long& h = a.high[it->first]; if (it->second > h) h = it->second; }
    if (bad != 0) *bad = b1 + b2;
    return restoreguard::OwnBookFormat(a);
}
/* world.gen: the higher of every number; seqHigh also no lower than seqSeen, the highest number any record of either world holds.
   false = a text that is there and does not read (nothing may be lowered on a guess) */
inline bool MergeWorldGen(const std::string& nowText, const std::string& saveText, unsigned long long seqSeen, std::string* out)
{
    restoreguard::WorldBook a, b;
    if (!nowText.empty() && !restoreguard::BookParse(nowText, &a)) return false;
    if (!saveText.empty() && !restoreguard::BookParse(saveText, &b)) return false;
    for (std::map<std::string, unsigned int>::const_iterator it = b.gen.begin(); it != b.gen.end(); ++it) restoreguard::MergeBook(&a, it->first, it->second, 0ULL);
    restoreguard::MergeBook(&a, std::string(), 0u, b.seqHigh);
    restoreguard::MergeBook(&a, std::string(), 0u, seqSeen);
    if (b.epoch > a.epoch) a.epoch = b.epoch;
    *out = restoreguard::BookFormat(a);
    return true;
}
/* the number of a record's index line, 0 = none */
inline unsigned long long MetaSeqOf(const std::string& metaText)
{
    const std::string::size_type nl = metaText.find('\n');
    coopstore::MetaLine m;
    return coopstore::MetaParse(nl == std::string::npos ? metaText : metaText.substr(0, nl), &m) ? m.seq : 0ULL;
}

}   /* namespace worldsave */

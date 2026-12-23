/* src/common/weatherfile.h - THE WORLD SERVER'S WEATHER FILE (weather.txt, beside clock.txt).
 *
 * The world server keeps each region's last MSG_WEATHER payload (weatherwire.h) and sends every one of them to a game
 * that joins. This file holds the same map across a restart, so a game joining a restarted world server gets the
 * world's weather from the server's record and not only after the steward's game re-sends it.
 *
 *   line 1:            wx1 <TAB> <region count>
 *   one line a region: <region name, hex> <TAB> <the MSG_WEATHER payload, hex>
 *
 * Hex keeps any byte of a name or payload off the line structure. A file is taken whole or not at all: a wrong first
 * line (an older or newer format), a count that does not match its lines, a bad hex digit, a repeated region, or a
 * payload that does not decode as weather for the region its line names refuses the whole file.
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for.
 */
#pragma once

#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include "weatherwire.h"

namespace coopwxfile {

const char* const kWxFileHead = "wx1";

const int kWxFileOk        = 0;
const int kWxFileEmpty     = 1;   /* no bytes, or no first line */
const int kWxFileFormat    = 2;   /* the first line is not this format (an older or newer file) */
const int kWxFileCount     = 3;   /* the count is unreadable, over the bound, or not the number of region lines */
const int kWxFileBadLine   = 4;   /* a region line without its tab, or a bad hex digit */
const int kWxFileBadRegion = 5;   /* a payload that does not decode, names another region, or a region given twice */

inline const char* WxFileText(int r)
{
    switch (r)
    {
    case kWxFileOk:        return "ok";
    case kWxFileEmpty:     return "the file is empty";
    case kWxFileFormat:    return "the first line is not a wx1 line (an older or newer format)";
    case kWxFileCount:     return "the region count is unreadable, over the bound, or not the number of region lines";
    case kWxFileBadLine:   return "a region line has no tab or a bad hex digit";
    case kWxFileBadRegion: return "a region's payload does not decode as that region's weather, or a region is given twice";
    }
    return "unknown";
}

inline void WxHexAppend(std::string* out, const char* p, size_t n)
{
    static const char kHex[] = "0123456789abcdef";
    for (size_t i = 0; i < n; ++i)
    {
        const unsigned char c = (unsigned char)p[i];
        *out += kHex[c >> 4];
        *out += kHex[c & 15];
    }
}

inline int WxHexNibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* the bytes a hex run spells; false on an odd length or a bad digit */
inline bool WxHexRead(const std::string& s, size_t from, size_t to, std::vector<char>* out)
{
    out->clear();
    if (to < from || ((to - from) & 1) != 0) return false;
    out->reserve((to - from) / 2);
    for (size_t i = from; i < to; i += 2)
    {
        const int hi = WxHexNibble(s[i]), lo = WxHexNibble(s[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out->push_back((char)((hi << 4) | lo));
    }
    return true;
}

inline std::string WxFileEncode(const std::map<std::string, std::vector<char> >& regions)
{
    char head[32];
    std::sprintf(head, "%s\t%u\n", kWxFileHead, (unsigned)regions.size());
    std::string out(head);
    for (std::map<std::string, std::vector<char> >::const_iterator it = regions.begin(); it != regions.end(); ++it)
    {
        WxHexAppend(&out, it->first.data(), it->first.size());
        out += '\t';
        if (!it->second.empty()) WxHexAppend(&out, &it->second[0], it->second.size());
        out += '\n';
    }
    return out;
}

/* The file's regions into *out (cleared first; left empty unless the whole file is good). maxRegions bounds the count. */
inline int WxFileParse(const std::string& text, size_t maxRegions, std::map<std::string, std::vector<char> >* out)
{
    out->clear();
    std::vector<std::string> lines;
    size_t at = 0;
    while (at < text.size())
    {
        size_t e = text.find('\n', at);
        if (e == std::string::npos) e = text.size();
        std::string ln = text.substr(at, e - at);
        if (!ln.empty() && ln[ln.size() - 1] == '\r') ln.erase(ln.size() - 1);
        lines.push_back(ln);
        at = e + 1;
    }
    while (!lines.empty() && lines.back().empty()) lines.pop_back();
    if (lines.empty()) return kWxFileEmpty;
    const std::string& h = lines[0];
    const size_t tab = h.find('\t');
    if (tab == std::string::npos || h.substr(0, tab) != kWxFileHead) return kWxFileFormat;
    const std::string cnt = h.substr(tab + 1);
    if (cnt.empty() || cnt.size() > 9) return kWxFileCount;
    unsigned long n = 0;
    for (size_t i = 0; i < cnt.size(); ++i) { if (cnt[i] < '0' || cnt[i] > '9') return kWxFileCount; n = n * 10 + (unsigned long)(cnt[i] - '0'); }
    if (n > maxRegions || n != lines.size() - 1) return kWxFileCount;
    std::map<std::string, std::vector<char> > got;
    std::vector<char> name, payload;
    for (size_t i = 1; i < lines.size(); ++i)
    {
        const std::string& l = lines[i];
        const size_t t = l.find('\t');
        if (t == std::string::npos || !WxHexRead(l, 0, t, &name) || !WxHexRead(l, t + 1, l.size(), &payload)) return kWxFileBadLine;
        if (name.empty() || payload.empty()) return kWxFileBadRegion;
        coopwx::WxWire wx;
        if (coopwx::DecodeWeather(&payload[0], payload.size(), &wx) != coopwx::kWxDecodeOk) return kWxFileBadRegion;
        const std::string region(&name[0], name.size());
        if (std::string(wx.name, wx.nameLen) != region || got.count(region) != 0) return kWxFileBadRegion;
        got[region] = payload;
    }
    out->swap(got);
    return kWxFileOk;
}

}   /* namespace coopwxfile */

#pragma once
// modinput.h - the pure parts of the TEST-ONLY `modkeys` lever (coop-plugin/modinput.cpp): its words, the key names, how long a press
// lasts, and the walk through a loaded module's import table. No Windows calls.
//
//   modkeys <dll> front on|off                 the module sees this game's window in front, and only the lever's keys
//   modkeys <dll> <KEY> tap|down|up|<ms>       one key pressed for the module
//   modkeys <dll> aim <uid|name:..|spawned:..|made:..> | aim at <x> <y> | aim off
//   modkeys <dll> show                         the counts
//   modkeys <dll> off                          the import entries put back, the counts
#include <string>
#include <vector>
#include <cstring>

namespace modinput {

/* ---- the keys (Windows' virtual key numbers) ---- */
enum { kVkMouse1 = 0x01, kVkMouse2 = 0x02, kVkMouse3 = 0x04, kVkTab = 0x09, kVkShift = 0x10, kVkCtrl = 0x11, kVkAlt = 0x12, kVkSpace = 0x20 };
struct KeyRow { const char* name; int vk; };
inline const KeyRow* KeyRows(int* n)
{
    static const KeyRow rows[] = { { "SPACE", kVkSpace }, { "SHIFT", kVkShift }, { "CTRL", kVkCtrl }, { "ALT", kVkAlt }, { "TAB", kVkTab },
                                   { "MOUSE1", kVkMouse1 }, { "MOUSE2", kVkMouse2 }, { "MOUSE3", kVkMouse3 } };
    *n = (int)(sizeof rows / sizeof rows[0]);
    return rows;
}
inline std::string Upper(std::string s)
{
    for (size_t i = 0; i < s.size(); ++i) if (s[i] >= 'a' && s[i] <= 'z') s[i] = (char)(s[i] - 'a' + 'A');
    return s;
}
/* a letter, a digit or a name of the table, any case; 0 = no such key */
inline int KeyVk(const std::string& word)
{
    const std::string w = Upper(word);
    if (w.size() == 1 && ((w[0] >= 'A' && w[0] <= 'Z') || (w[0] >= '0' && w[0] <= '9'))) return (int)w[0];
    int n = 0;
    const KeyRow* const r = KeyRows(&n);
    for (int i = 0; i < n; ++i) if (w == r[i].name) return r[i].vk;
    return 0;
}
/* the name of a key for the log: as KeyVk takes it, another key as 0x.. */
inline std::string KeyName(int vk)
{
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::string(1, (char)vk);
    int n = 0;
    const KeyRow* const r = KeyRows(&n);
    for (int i = 0; i < n; ++i) if (r[i].vk == vk) return r[i].name;
    static const char hex[] = "0123456789ABCDEF";
    std::string s = "0x";
    s += hex[(vk >> 4) & 15];
    s += hex[vk & 15];
    return s;
}
/* the left SHIFT, CTRL and ALT are the ones the lever presses: asked by their own numbers they answer as the plain key */
inline int KeyAsked(int vk)
{
    if (vk == 0xA0) return kVkShift;
    if (vk == 0xA2) return kVkCtrl;
    if (vk == 0xA4) return kVkAlt;
    return (vk > 0 && vk < 256) ? vk : 0;
}

/* ---- how long a press lasts ---- */
enum { kPressUp = 0, kPressDown = 1, kPressTap = 2, kPressHold = 3 };
/* A tap is over once it lasted kTapMinMs and was answered as down kTapMinAsks times: a module that looks 20 times a second saw it at
   several looks, and it is still shorter than the 300 ms from which a module may take it for a long press. A module that looks rarely
   gets it until kTapCapMs. */
const unsigned int kTapMinMs = 200, kTapCapMs = 1000, kHoldMaxMs = 60000;
const long kTapMinAsks = 3;
inline int PressOver(long press, unsigned int heldMs, long downAsks, unsigned int holdMs)
{
    if (press == kPressTap) return (heldMs >= kTapCapMs || (heldMs >= kTapMinMs && downAsks >= kTapMinAsks)) ? 1 : 0;
    if (press == kPressHold) return heldMs >= holdMs ? 1 : 0;
    return press == kPressDown ? 0 : 1;
}
/* GetAsyncKeyState's answer: the top bit = down now, the lowest = pressed since the last ask (first: this ask is the first of the press) */
inline short AsyncAnswer(int down, int first) { return (short)((down != 0 ? 0x8000 : 0) | (first != 0 ? 1 : 0)); }

/* ---- the words ---- */
enum { kDoNothing = 0, kDoFrontOn, kDoFrontOff, kDoKey, kDoAimWho, kDoAimAt, kDoAimOff, kDoShow, kDoOff };
struct Cmd
{
    int what;            /* kDo.. */
    std::string dll;
    int vk;              /* kDoKey */
    long press;          /* kDoKey: kPress.. */
    unsigned int ms;     /* kPressHold */
    int x, y;            /* kDoAimAt */
    std::string who;     /* kDoAimWho: a uid or a name form, resolved by the plugin */
    Cmd() : what(kDoNothing), vk(0), press(kPressUp), ms(0), x(0), y(0) {}
};
inline const char* Usage()
{
    return "usage modkeys <dll> front on|off | <KEY> tap|down|up|<ms 1..60000> | aim <uid|name:..|spawned:..|made:..> | aim at <x> <y> | aim off | show | off";
}
inline int Number(const std::string& s, unsigned int most, unsigned int* v)   /* digits only, at most `most`; 0 = no */
{
    if (s.empty() || s.size() > 6) return 0;
    unsigned int n = 0;
    for (size_t i = 0; i < s.size(); ++i) { if (s[i] < '0' || s[i] > '9') return 0; n = n * 10 + (unsigned int)(s[i] - '0'); }
    *v = n;
    return n <= most ? 1 : 0;
}
inline int DllNameOk(const std::string& s)   /* a file name, no path */
{
    if (s.size() < 5 || s.size() > 80 || Upper(s.substr(s.size() - 4)) != ".DLL") return 0;
    for (size_t i = 0; i < s.size(); ++i)
        if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '.' || s[i] == '_' || s[i] == '-')) return 0;
    return 1;
}
/* the words after `modkeys`; 0 = refused, *why says what is wrong */
inline int Parse(const std::string& line, Cmd* c, std::string* why)
{
    *c = Cmd();
    why->clear();
    std::vector<std::string> w;
    std::string cur;
    for (size_t i = 0; i <= line.size(); ++i)
    {
        const char ch = i < line.size() ? line[i] : ' ';
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') { if (!cur.empty()) w.push_back(cur); cur.clear(); }
        else cur += ch;
    }
    if (w.size() < 2) { *why = Usage(); return 0; }
    if (DllNameOk(w[0]) == 0) { *why = "'" + w[0] + "' is not a dll's file name"; return 0; }
    c->dll = w[0];
    if (w.size() == 2 && w[1] == "off") { c->what = kDoOff; return 1; }
    if (w.size() == 2 && w[1] == "show") { c->what = kDoShow; return 1; }
    if (w[1] == "front")
    {
        if (w.size() != 3 || (w[2] != "on" && w[2] != "off")) { *why = Usage(); return 0; }
        c->what = w[2] == "on" ? kDoFrontOn : kDoFrontOff;
        return 1;
    }
    if (w[1] == "aim")
    {
        if (w.size() < 3) { *why = Usage(); return 0; }
        if (w.size() == 3 && w[2] == "off") { c->what = kDoAimOff; return 1; }
        if (w[2] == "at")
        {
            unsigned int x = 0, y = 0;
            if (w.size() != 5 || Number(w[3], 20000, &x) == 0 || Number(w[4], 20000, &y) == 0) { *why = "aim at <x> <y> - two whole numbers, pixels of the game's window"; return 0; }
            c->x = (int)x; c->y = (int)y;
            c->what = kDoAimAt;
            return 1;
        }
        for (size_t i = 2; i < w.size(); ++i) c->who += (i > 2 ? " " : "") + w[i];
        c->what = kDoAimWho;
        return 1;
    }
    if (w.size() != 3) { *why = Usage(); return 0; }
    c->vk = KeyVk(w[1]);
    if (c->vk == 0) { *why = "'" + w[1] + "' is no key: a letter, a digit, SPACE SHIFT CTRL ALT TAB MOUSE1 MOUSE2 MOUSE3"; return 0; }
    if (w[2] == "tap") c->press = kPressTap;
    else if (w[2] == "down") c->press = kPressDown;
    else if (w[2] == "up") c->press = kPressUp;
    else if (Number(w[2], kHoldMaxMs, &c->ms) != 0 && c->ms > 0) c->press = kPressHold;
    else { *why = Usage(); return 0; }
    c->what = kDoKey;
    return 1;
}

/* ---- a loaded 64-bit module's import table ---- */
struct ImportHit { int name; unsigned int slot; };   /* name = index into the names asked for; slot = offset of its import entry in the module */
inline unsigned int RdU32(const unsigned char* p) { unsigned int v; std::memcpy(&v, p, 4); return v; }
inline unsigned long long RdU64(const unsigned char* p) { unsigned long long v; std::memcpy(&v, p, 8); return v; }
/* how large the module is in memory, from its header (which lies in its first 4096 bytes); 0 = no 64-bit module */
inline unsigned int ImageSize(const unsigned char* m)
{
    if (m[0] != 'M' || m[1] != 'Z') return 0;
    const unsigned int pe = RdU32(m + 0x3C);
    if (pe < 0x40 || pe > 0xE00) return 0;
    if (RdU32(m + pe) != 0x4550 || m[pe + 24] != 0x0B || m[pe + 25] != 0x02) return 0;
    return RdU32(m + pe + 24 + 56);
}
inline int TextIs(const unsigned char* m, unsigned int size, unsigned int at, const char* s)   /* the text at `at`, its end included, is s */
{
    const unsigned int n = (unsigned int)std::strlen(s) + 1;
    return (at < size && n <= size - at && std::memcmp(m + at, s, n) == 0) ? 1 : 0;
}
/* every import entry whose function has one of the names, whichever library it comes from; returns how many (at most cap are written),
   -1 = no 64-bit module. A library whose table of names is not kept in the file has no names to find. */
inline int FindImports(const unsigned char* m, const char* const* names, int nNames, ImportHit* out, int cap)
{
    const unsigned int size = ImageSize(m);
    if (size < 0x1000) return -1;
    const unsigned int opt = RdU32(m + 0x3C) + 24;
    if (RdU32(m + opt + 108) < 2) return 0;
    const unsigned int dir = RdU32(m + opt + 112 + 8);
    int found = 0;
    if (dir == 0) return 0;
    for (unsigned int d = dir, libs = 0; libs < 1024 && d < size && size - d >= 20; d += 20, ++libs)
    {
        const unsigned int nameTable = RdU32(m + d), slots = RdU32(m + d + 16);
        if (slots == 0) break;
        if (nameTable == 0) continue;
        for (unsigned int i = 0; i < 65536; ++i)
        {
            const unsigned int a = nameTable + i * 8, s = slots + i * 8;
            if (a >= size || size - a < 8 || s >= size || size - s < 8) break;
            const unsigned long long v = RdU64(m + a);
            if (v == 0) break;
            if ((v >> 63) != 0 || v >= size) continue;   /* taken by number, not by name */
            for (int k = 0; k < nNames; ++k)
                if (TextIs(m, size, (unsigned int)v + 2, names[k]) != 0)
                {
                    if (found < cap) { out[found].name = k; out[found].slot = s; }
                    ++found;
                    break;
                }
        }
    }
    return found;
}

}   /* namespace modinput */

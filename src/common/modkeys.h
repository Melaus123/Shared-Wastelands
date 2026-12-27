/* src/common/modkeys.h - THE MOD'S OWN KEYS ON KENSHI'S OPTIONS > CONTROLS PAGE.
 *
 * WHAT THE PLAYER SEES. At the end of the page's list of keys: "Ping" (G), "Chat" (Enter) and "Name tags" (Insert). Each is
 * looked up, changed and kept there as Kenshi's own keys are; the page's Defaults button puts these three back too.
 *
 * Each is an action in the game's own key list (ping.cpp adds them from the table below), saved by the game in controls.cfg as
 * `<action>=<key word>`, one line per key, at most two keys an action. THE KEY WORDS ARE THE GAME'S: the main Enter key is
 * "Return" there and the number pad's is "Enter" (the game's key-name list, the same in 1.0.65 and 1.0.68), so Chat's default word is
 * "Return". Windows gives both Enter keys one code (VK_RETURN), so with either bound both of them open the chat.
 *
 * WHO READS WHAT. Ping's press comes from the game's key dispatch (ping.cpp). Chat and Name tags read the state of the keys bound
 * to their action straight from Windows each frame (coop-plugin/modkeyread.h): the game's dispatch is silent while any text box,
 * a read-only one included, has the keys, and both features have their own rules for that.
 *
 * Pure: no global, no OS call. C++03 (VS2010 v100).
 */
#ifndef COOP_COMMON_MODKEYS_H
#define COOP_COMMON_MODKEYS_H
#include <string>
#include "pingwire.h"

namespace modkeys {

enum Action { kPing = 0, kChat = 1, kTags = 2, kActions = 3 };   /* the rows' order on the page */

/* the game's key numbers (its own keyboard codes; a mouse button is its number << 12) */
const unsigned kKeyG = 0x22, kKeyEnter = 0x1C, kKeyNumEnter = 0x9C, kKeyInsert = 0xD2;

struct Row
{
    const char* action;   /* the action's name in the game's key list and in controls.cfg */
    const char* label;    /* the row's text on the Controls page */
    const char* word;     /* the default key, as the game writes it */
    unsigned key;         /* the same key's number: used when the game's key list cannot be used */
};
inline const Row& RowOf(int a)
{
    static const Row k[kActions] =
    {
        { pingwire::kActionName, pingwire::kRowLabel, pingwire::kDefaultKey, kKeyG },
        { "sw_chat", "Chat", "Return", kKeyEnter },
        { "sw_nametags", "Name tags", "Insert", kKeyInsert }
    };
    return k[a >= 0 && a < kActions ? a : 0];
}

inline bool IsEnter(unsigned key) { return key == kKeyEnter || key == kKeyNumEnter; }

/* THE WINDOWS KEY CODE (VK_*) of a game key where it needs no keyboard layout: the mouse buttons (Kenshi's Mouse1 left, Mouse2
   right, Mouse3 middle, 4 and 5 the side buttons), Enter, Pause, Num Lock, and the number pad while Num Lock is on. 0 = ask
   Windows with ScanOf: a letter's code depends on the player's keyboard layout. */
inline unsigned FixedVk(unsigned key, bool numLock)
{
    const unsigned mouse = (key >> 12) & 0xFu, k = key & 0xFFu;
    if (mouse != 0)
    {
        static const unsigned kMouse[6] = { 0, 0x01, 0x02, 0x04, 0x05, 0x06 };
        return mouse < 6 ? kMouse[mouse] : 0;
    }
    if (IsEnter(k)) return 0x0D;
    if (k == 0xC5) return 0x13;
    if (k == 0x45) return 0x90;
    if (numLock && k >= 0x47 && k <= 0x53)
    {
        static const unsigned kPad[13] = { 0x67, 0x68, 0x69, 0, 0x64, 0x65, 0x66, 0, 0x61, 0x62, 0x63, 0x60, 0x6E };   /* 7 8 9 - 4 5 6 + 1 2 3 0 . */
        return kPad[k - 0x47];
    }
    return 0;
}
/* the key's place on the keyboard as Windows' MapVirtualKey takes it: the game's codes from 0x80 up are the 0xE0 keys */
inline unsigned ScanOf(unsigned key)
{
    const unsigned k = key & 0xFFu;
    return k < 0x80 ? k : (0xE000u | (k & 0x7Fu));
}

/* THE PRESS of an action's keys: once when a key goes down, not again while it stays down. A key that was bound since the last look
   and is already down is the press that bound it on the Controls page: it does nothing until it is pressed again. */
struct Watch
{
    unsigned keys[pingwire::kMaxKeys];
    bool down[pingwire::kMaxKeys];
    int n;
    bool seen;
    Watch() : n(0), seen(false) { for (int i = 0; i < pingwire::kMaxKeys; ++i) { keys[i] = 0; down[i] = false; } }
    bool Same(const unsigned* k, int count) const
    {
        if (!seen || count != n) return false;
        for (int i = 0; i < n; ++i) if (keys[i] != k[i]) return false;
        return true;
    }
    /* the keys bound now and whether each is down; returns the key pressed since the last look, 0 = none */
    unsigned Step(const unsigned* k, const bool* isDown, int count)
    {
        unsigned pressed = 0, nk[pingwire::kMaxKeys];
        bool nd[pingwire::kMaxKeys];
        if (count > pingwire::kMaxKeys) count = pingwire::kMaxKeys;
        for (int i = 0; i < count; ++i)
        {
            bool was = seen && isDown[i];
            for (int j = 0; j < n; ++j) if (keys[j] == k[i]) was = down[j];
            if (isDown[i] && !was && pressed == 0) pressed = k[i];
            nk[i] = k[i]; nd[i] = isDown[i];
        }
        for (int i = 0; i < count; ++i) { keys[i] = nk[i]; down[i] = nd[i]; }
        n = count;
        seen = true;
        return pressed;
    }
};

/* THE PRESS THAT OPENED THE CHAT, kept out of the typing line. The game can hand that same press to the line once the line has the
   keys, and a key held down repeats there. So until that key is let go, its presses in the line are taken back out. Enter types
   nothing (its own rule is chat.cpp g_enterOpenHeld), a mouse button neither. Let go = the line was told so, or the key was seen up
   at two looks in a row (the game hands over its keys between two looks). */
struct OpenPress
{
    unsigned key;   /* 0 = nothing to keep out */
    int up;
    OpenPress() : key(0), up(0) {}
    void Begin(unsigned k) { key = IsEnter(k) ? 0 : (k & 0xFFu); up = 0; }
    void End() { key = 0; up = 0; }
    bool Takes(unsigned pressed) const { return key != 0 && pressed == key; }
    void Released(unsigned k) { if (key != 0 && k == key) End(); }
    void Look(bool isDown) { if (key == 0) return; if (isDown) up = 0; else if (++up >= 2) End(); }
};

/* a key's name for the player: "Enter" for either Enter key, else the Controls page's own name for it, else the game's key word */
inline std::string ShownKey(unsigned key, const std::string& page, const std::string& word)
{
    if (IsEnter(key)) return "Enter";
    return !page.empty() ? page : word;
}

}   /* namespace modkeys */

#endif

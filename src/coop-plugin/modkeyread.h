// modkeyread.h - the press of one of the mod's own keys (common/modkeys.h: Chat, Name tags), read from Windows' key state for the
// keys the player has bound to it now. MAIN THREAD, every frame, by the one place that acts on it; who may act on a press (this
// game's own window, typing, an open menu) is that place's own rule.
#pragma once
#include "coop_log.h"
#include "ping.h"                          /* ModActionKeys, ModKeyShown */
#include "../common/modkeys.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

namespace coop {

inline bool ModKeyIsDown(unsigned key)
{
#ifdef SW_DEV_BUILD
    if (ModKeyTestDown(key)) return true;
#endif
    unsigned vk = modkeys::FixedVk(key, (::GetKeyState(VK_NUMLOCK) & 1) != 0);
    if (vk == 0) vk = ::MapVirtualKeyW(modkeys::ScanOf(key), MAPVK_VSC_TO_VK_EX);
    return vk != 0 && (::GetAsyncKeyState((int)vk) & 0x8000) != 0;
}

/* 1 = this game's own window is in front: a press in another program is not for this one */
inline bool ModKeyOwnWindow()
{
#ifdef SW_DEV_BUILD
    if (ModKeyTestDown(0)) return true;   /* a test's press is this game's, wherever its window lies */
#endif
    HWND fg = ::GetForegroundWindow();
    DWORD pid = 0;
    return fg != 0 && (::GetWindowThreadProcessId(fg, &pid), pid) == ::GetCurrentProcessId();
}

struct ModKeyRead
{
    int action;
    modkeys::Watch watch;
    explicit ModKeyRead(int a) : action(a) {}
    /* the key pressed since the last frame, 0 = none */
    unsigned Pressed()
    {
        unsigned keys[pingwire::kMaxKeys] = { 0, 0 };
        bool down[pingwire::kMaxKeys] = { false, false };
        const int n = ModActionKeys(action, keys);
        for (int i = 0; i < n; ++i) down[i] = ModKeyIsDown(keys[i]);
        if (!watch.Same(keys, n))
            DebugLog(std::string("[KEYS] ") + modkeys::RowOf(action).label + " is now on: " + ModActionKeyNames(action));
        return watch.Step(keys, down, n);
    }
};

}

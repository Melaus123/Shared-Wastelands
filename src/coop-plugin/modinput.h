#pragma once
#ifdef SW_DEV_BUILD
#include <string>
/* modinput.h - TEST-ONLY `modkeys` (modinput.cpp; the words are in common/modinput.h): another mod's plugin in this game sees this game's
   window in front and the keys the lever presses, while the window stays behind the others */
namespace coop {
/* MAIN THREAD: the words after `modkeys`; the answer for the command's status */
std::string ModInputCommand(const std::string& args);
/* MAIN THREAD, every frame: the aim held, a press that ended written to the log */
void ModInputTick();
/* MAIN THREAD, `report`: the counts so far; nothing when the lever was not used */
void ModInputReport();
}
#endif

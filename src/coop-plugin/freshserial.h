// freshserial.h - the serial of a new handle is never 0 (src/common/freshserial.h has the rule)
#pragma once
#include <string>

namespace coop
{
void InstallFreshSerial();                                                // preload: the four calls that draw a new handle's serial
void FreshSerialSafePoint();                                              // MAIN THREAD (combat.cpp K2): one count line when a 0 was drawn again since the last one
std::string FreshSerialStage(const std::string& word, const std::string& value, const std::string& more);   // `sbstage zeroserial next <n> | rule on|off` (TEST-ONLY, DEV build)
}

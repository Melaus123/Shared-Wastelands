// partlist.h - a body's parts in the order they travel in (../common/partorder.h). Defined in medical.cpp.
#pragma once

#include "game/MedicalSystem.h"
#include "../common/partorder.h"

namespace coop {

// The body's parts into out[] in wire order; how many. 0 = the body has none; -1 = unreadable, or more than cap (out[] is then not to be
// used). Every per-part number that goes to another game or comes from one is a place in this list, never in MedicalSystem::partAt's.
// Guarded reads only: ANY THREAD.
int PartsInWireOrder(const void* medical, MedicalSystem::HealthPartStatus** out, int cap);

}   // namespace coop

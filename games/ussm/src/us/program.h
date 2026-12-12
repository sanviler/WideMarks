// Ultimate SuperSkidMarks Recomp: the recompiled game code. It is never part of the distributed program: at the first start the
// installer (us/build.*) translates the player's own copy of Ultimate Super Skidmarks to C and compiles it into a module in the
// folder of the game; the game loads it from there (common/build/module.h). The developer tools link the generated
// code instead.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "build/module.h"
#include <string>

namespace us {

using wm::recompiledProgram;
using wm::setRecompiledProgram;
using wm::loadProgramModule;
using wm::unloadProgramModule;
// file name of the module of Ultimate Super Skidmarks on this system
inline std::string programModuleName() { return wm::moduleFileName("ussmcode"); }

} // namespace us

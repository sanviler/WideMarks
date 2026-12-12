// WideMarks: the recompiled game code. It is never part of the distributed program: at the first start the
// installer of the game translates the player's own copy to C and compiles it into a module (for Skidmarks
// skidcode.dll / .so / .dylib) in the folder of the game; the game loads it from there. One game runs in each
// process, so there is one program at a time. The developer tools link the generated code instead.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "amiga/recomp_rt.h"
#include <string>

namespace wm {

const rc::Program* recompiledProgram();
void setRecompiledProgram(const rc::Program* p);
// loads a module made by the first start; false and a message if it cannot be used
bool loadProgramModule(const std::string& pathUtf8, std::string& err);
void unloadProgramModule();
// file name of a module on this system: "skidcode" -> skidcode.dll / skidcode.so / skidcode.dylib
std::string moduleFileName(const std::string& stem);

} // namespace wm

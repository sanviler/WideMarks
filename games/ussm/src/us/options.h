// Ultimate SuperSkidMarks Recomp: options shared by the game and the tools.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace us {
struct Options {
    bool logCalls = false, logFiles = false;
    bool imageOnly = false;      // Machine::boot only loads and patches the program (input of the recompiler)
};
Options& options();
constexpr uint32_t kProgramSize = 0x36350;       // skid2cd (Super Skidmarks+ CD, 1995-97): one hunk
constexpr uint32_t kProgramBase = 0x200000;      // load address of the program (fixed: the static recompilation depends on it)
} // namespace us

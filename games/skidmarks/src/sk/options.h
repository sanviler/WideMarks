// SkidMarks Recomp: options shared by the game and the tools.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace sk {
struct Options {
    int trackSet = 0;            // 0 = track set 1, 1 = track set 2 (the two track disks of the original)
    bool logCalls = false, logFiles = false;
    bool imageOnly = false;      // Machine::boot only loads and patches the program (input of the recompiler)
};
Options& options();
constexpr uint32_t kProgramSize = 0x2BF44;       // SkidMarks 1.06 AGA: one hunk
constexpr uint32_t kProgramBase = 0x200000;      // load address of the program (fixed: the static recompilation depends on it)
} // namespace sk

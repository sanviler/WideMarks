// WideMarks: the first start of the games without a window and without questions, for frontends (RecompLauncher).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace wm {

// widemarks --prepare [--disc1=<ADF, or the WHDLoad data folder> ... --disc5=<ADF>] [--ussm=<CD image or folder>]
//                     [--kickstart=<ROM file>] [--slow-tracks]
// With files of a game: they are copied and that game is prepared. Without: every game that has its copy already is
// prepared again if it needs it (an update). Prints "progress <0-1> <text>" lines, "wrong-input <argument> <reason>"
// for a file that cannot be used, and the reason of a failure last. Returns the exit code: 0 when all is ready.
int prepareQuietly(const std::filesystem::path& appDir, const std::vector<std::string>& args);

} // namespace wm

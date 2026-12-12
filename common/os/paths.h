// WideMarks: where things are, next to the executable (the release package is a folder that is never installed):
//   widemarks(.exe), wmbuild(.exe)   the application and the first start without a window
//   assets/<game>/                   our own drawings for a game (no file of the original games)
//   tools/tcc, tools/realesrgan      the compiler and the upscaler of the first start (third parties)
//   games/<game>/                    made at the first start of a game from the player's own copy: gamedata/,
//                                    remastered/, build/, install.ini, the game code module, the game's settings
//   widemarks.ini                    the settings, a [section] for WideMarks and one for each game
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <string>

namespace wm {

inline std::filesystem::path gameFolder(const std::filesystem::path& appDir, const std::string& id) { return appDir / "games" / id; }
inline std::filesystem::path assetFolder(const std::filesystem::path& appDir, const std::string& id) { return appDir / "assets" / id; }

} // namespace wm

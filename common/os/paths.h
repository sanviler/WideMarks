// WideMarks: where things are, next to the executable (the release package is a folder that is never installed):
//   widemarks(.exe), wmbuild(.exe)   the application and the first start without a window
//   assets/<game>/                   our own drawings for a game (no file of the original games)
//   tools/tcc, tools/realesrgan      the compiler and the upscaler of the first start (third parties)
//   games/<game>/                    made at the first start of a game from the player's own copy: gamedata/,
//                                    remastered/, build/, install.ini, the game code module, the game's settings
//   widemarks.ini                    the settings, a [section] for WideMarks and one for each game
// Started by RecompLauncher, everything WideMarks writes (games/, widemarks.ini, screenshots) goes into the data folder
// it gives instead (RECOMPLAUNCHER_DATA): its updates replace the files next to the executable.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdlib>
#include <filesystem>
#include <string>

namespace wm {

// the data folder given by RecompLauncher; empty when WideMarks was not started by it
inline std::filesystem::path launcherData() {
#ifdef _WIN32
    const wchar_t* d = _wgetenv(L"RECOMPLAUNCHER_DATA");
#else
    const char* d = std::getenv("RECOMPLAUNCHER_DATA");
#endif
    return d && *d ? std::filesystem::path(d) : std::filesystem::path();
}
// the folder of everything WideMarks writes: next to the executable, or the one above
inline std::filesystem::path dataFolder(const std::filesystem::path& appDir) { const auto d = launcherData(); return d.empty() ? appDir : d; }

inline std::filesystem::path gameFolder(const std::filesystem::path& appDir, const std::string& id) { return dataFolder(appDir) / "games" / id; }
inline std::filesystem::path assetFolder(const std::filesystem::path& appDir, const std::string& id) { return appDir / "assets" / id; }

} // namespace wm

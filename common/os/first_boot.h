// WideMarks: preparing a game again. first_boot=1 in the section of a game in widemarks.ini (written by hand, or
// by OPTIONS in the launcher, which then restarts) asks for its first start again, from the player's original files
// (decision of the user, 2026-11-30): the copy of the game files in games/<id> (gamedata/), the record of the install
// (install.ini) and the picture of the launcher button are removed, so the game asks again for the folder of the
// original files, copies them and makes the game code again. Nothing else remembers where the files were: the copy in
// gamedata/ was the only source of a rebuild. The remastered tracks already in the shared pool are kept (made again
// only if missing). The flag is taken once and goes back to 0.
// Taken by the launcher when it starts (before it shows the state of the games) and by each game at its start
// (frontends: the game then asks for the files itself).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "build/toolchain.h"
#include "os/paths.h"
#include "os/settings.h"
#include <filesystem>
#include <string>

namespace wm {

inline bool flagOn(const std::string& v) { return v == "1" || v == "true" || v == "on" || v == "yes"; }

// the flag as written in widemarks.ini (does not change anything)
inline bool firstBootRequested(const std::filesystem::path& appDir, const std::string& id) {
    Settings s;
    s.load(utf8Of(dataFolder(appDir) / "widemarks.ini"), id);
    return flagOn(s.get("first_boot"));
}

inline void requestFirstBoot(const std::filesystem::path& appDir, const std::string& id, bool on) {
    Settings s;
    s.load(utf8Of(dataFolder(appDir) / "widemarks.ini"), id);
    s.set("first_boot", on ? "1" : "0");
    s.save();
}

// the copy of the player's files and what was made from it, removed: the game needs its original files again
inline void resetInstall(const std::filesystem::path& appDir, const std::string& id) {
    std::error_code ec;
    const auto dir = gameFolder(appDir, id);
    std::filesystem::remove_all(dir / "gamedata", ec);
    for (const char* f : {"install.ini", "install.ini.old", "launcher.png"}) std::filesystem::remove(dir / f, ec);
}

// true when the flag was set: the install is reset (resetInstall) and the flag goes back to 0
inline bool takeFirstBootFlag(const std::filesystem::path& appDir, const std::string& id) {
    if (!firstBootRequested(appDir, id)) return false;
    resetInstall(appDir, id);
    requestFirstBoot(appDir, id, false);
    return true;
}

} // namespace wm

// WideMarks: what the application knows of a game. Each game gives one entry (for Skidmarks sk::gameEntry(),
// games/skidmarks/src/sk/game_main.cpp); the menu of WideMarks lists them, shows their state and starts them.
// A game runs in a process of its own (widemarks --game <id>): the machine, the AmigaOS layer and the recompiled
// code have global state, a crash of a game does not close WideMarks, and frontends get a command line per game.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace wm {

// Exit code of a game started by the launcher (--launcher) that has just been prepared (its first start, or the
// first after an update): it does not start by itself, the launcher comes back with the game ready (decision of the
// user, 2026-11-29). Started directly (frontends), a game still starts after its first start.
constexpr int kExitPrepared = 64;

struct GameArgs {
    std::filesystem::path appDir;          // the folder of the executable
    std::vector<std::string> args;         // the arguments after --game <id>
};

enum class GameState {
    Ready,             // installed: the game starts at once
    NeedsGameFiles,    // the player's own copy is needed (first start)
    NeedsBuild,        // the game code (or the remastered graphics) will be made at its start: first start, update
};

struct GameEntry {
    const char* id;            // skidmarks, ussm: command line (--game), folder games/<id>, section [<id>] of widemarks.ini
    const char* name;          // the name of the original game, as the menu shows it
    const char* files;         // what the player has to give at the first start (a sentence)
    bool available;            // false: listed in the menu, not yet playable
    GameState (*state)(const std::string& appDir, std::string& why);
    bool (*importFiles)(const std::string& appDir, const std::string& folder, std::string& err);
    int (*run)(const GameArgs& args);      // the game, in this process (it opens its own window); exit code
    const char* version = "";              // its own version (SkidMarks Recomp, Ultimate SuperSkidMarks Recomp)
    // what the player has to give, for the requester of the first start (2026-11-29): the versions of the game it
    // takes and the forms of a copy (lines, "\n" between them, "  * " for a point), and a short form of it (one or
    // two lines over the list of the folder requester)
    const char* needs = "";
    const char* hint = "";
};

// The whole text of the first start (requester of the launcher, message box of a game started directly): what is
// required, what is optional and what happens without it, what is not needed, what WideMarks does with the files.
inline std::string requirementsText(const GameEntry& g) {
    return std::string("WideMarks contains no part of the original games: each game is made from your own copy.\n\n") + g.needs +
        "\n\nOPTIONAL - in the same folder or in one of its subfolders:\n"
        "  * a Kickstart ROM image (3.1 or older preferred, 256 or 512 KB files of any name, also the encrypted "
        "Amiga Forever images with their rom.key): only its topaz 8 font is read, for the texts of the menus. "
        "Without it WideMarks uses a font of its own in the same style.\n"
        "  * not a file: a graphics card with Vulkan makes the remastered tracks. Without it the game uses the "
        "original track pictures.\n"
        "NOT NEEDED: Workbench or AmigaOS disks, other fonts, libraries, WHDLoad itself, CD audio tracks.\n\n"
        "Your files are copied into games/" + g.id + " in the WideMarks folder and the game is then prepared for this "
        "computer (only once, a few minutes, no internet). Afterwards the original files are no longer needed.";
}

} // namespace wm

// SkidMarks Recomp: the first start. The distributed program contains no part of Skidmarks: neither its code nor its
// graphics, sounds or data. The first time it runs (and after every update of WideMarks) it prepares the game on the
// player's computer, from the player's own copy, in the folder of the game (games/skidmarks next to widemarks):
//   1. game files: the WHDLoad data folder or the five ADF images are copied (as plain files) into "gamedata";
//      from then on the originals are no longer needed, also for later updates
//   2. game code: the 68000 program is loaded and patched as the game runs it, translated to C (common/recomp) and
//      compiled into a module (skidcode.dll / .so / .dylib) with the C compiler shipped with WideMarks (TinyCC,
//      tools/tcc) or, if there is none, the one of the system
//   3. remastered tracks (optional): the track pictures are enlarged 4x with the upscaler shipped with WideMarks
//      (Real-ESRGAN, tools/realesrgan: needs a graphics card with Vulkan) into "remastered/tracks"
// "install.ini" records what was made (versions and SHA-256 fingerprints): the launcher checks it at every start.
// The parts that do not depend on Skidmarks (compiler, processes, modules, upscaler) are in common/build/toolchain.h.
// Nothing here depends on SDL: the game shows the progress (game_main.cpp), the tool wmbuild runs it headless.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "build/toolchain.h"
#include "build/trackpool.h"
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace sk {

class Installer {
public:
    // appDir: the folder of the executable (tools/ and assets/ next to it)
    // gameDir: the folder of the game (gamedata/, build/, remastered/, install.ini, the module, the game's settings)
    Installer(std::string appDir, std::string gameDir);

    enum class State { Ready, NeedsGameFiles, NeedsBuild };
    // what the launcher has to do before the game can start; why: a line for the log
    State check(std::string& why);

    // step 1: the player's files from a folder (WHDLoad data folder or ADF images) -> gamedata
    bool importGameFiles(const std::string& folder, std::string& err);
    // the same for files that Files has located already; folder: where a Kickstart ROM is looked for (may be empty)
    bool importLocated(const std::string& folder, std::string& err);
    // the program among the located files is the version this port takes
    bool checkProgram(std::string& err);
    // an install of Gripmarks 0.7 in oldDir (gamedata/, remastered/, install.ini): its game files and remastered
    // tracks are taken over (moved if move, otherwise copied); false if there is nothing to take or we have files
    bool takeOverGripmarks(const std::string& oldDir, bool move, std::string& note);
    // steps 2 and 3. progress(text, fraction 0-1) is called from the thread that runs build()
    using Progress = wm::Progress;
    bool build(const Progress& progress, std::string& err);
    // the question of the remastered tracks (build/trackpool.h, planTracks), asked by build() before the long work:
    // the launcher (a requester over its window), the game started directly (a message box); none = wmbuild
    void setTrackQuestion(wm::TrackQuestion q) { ask_ = std::move(q); }
    // loads the module made by build() (Ready state): the game can boot
    bool loadGameCode(std::string& err);

    std::string gameDataDir() const;
    std::string logPath() const;
    const std::string& fontNote() const { return fontNote_; }   // the menu font chosen by the first start (ui/topaz.h)
    std::string remasteredDir() const;
    // the remastered tracks were made (false: the original pictures are used)
    bool tracksRemastered() const;
    // install.ini: done, missing (no upscaler), skipped (left out by the player), unsuited (no graphics card for
    // it), unavailable (it failed), retry (asked again from OPTIONS of the launcher). SUPER HI-RES only with done.
    std::string tracksState() const;
    // the compiler that build() would use (for the log and the messages)
    std::string compilerDescription() const;
    // compiles and loads a tiny module with the same compiler, header and loader as build(): checks the tools
    // shipped with WideMarks without the game files (CI, and "wmbuild --selftest" when a player reports a problem)
    bool selfTest(std::string& err);

private:
    std::string fontNote_;
    std::string app_, base_;
    bool tracksStillValid() const;            // the remastered tracks were made by this version of the pipeline
    std::map<std::string, std::string> ini_;
    void loadIni();
    bool saveIni(std::string& err) const;
    void log(const std::string& line) const;
    wm::TrackQuestion ask_;
    bool trackList(std::vector<wm::PoolTrack>& list, std::string& note);
    bool remasterTracks(const Progress& progress, const std::vector<wm::PoolTrack>& list, const wm::UpscaleProbe& probe, std::string& note);
};

} // namespace sk

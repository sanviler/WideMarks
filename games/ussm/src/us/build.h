// Ultimate SuperSkidMarks Recomp: the first start. The distributed program contains no part of the game: neither
// its code nor its graphics, sounds or data. The first time it runs (and after every update of WideMarks) it prepares
// the game on the player's computer, from the player's own copy, in the folder of the game (games/ussm next to
// widemarks):
//   1. game files: the SuperSkidmarks+ folder (of the CD, or the data folder of the WHDLoad install) is copied into
//      "gamedata"; from then on the originals are no longer needed, also for later updates
//   2. game code: the 68000 program (skid2cd) is loaded and patched as the game runs it, translated to C
//      (common/recomp) and compiled into a module (ussmcode.dll / .so / .dylib) with the C compiler shipped with
//      WideMarks (TinyCC, tools/tcc) or, if there is none, the one of the system
//   3. remastered tracks (optional): the 24 tracks enlarged 4x with the upscaler shipped with WideMarks
//      (tools/realesrgan), in the pool shared with SkidMarks Recomp (build/trackpool.h): the 12 tracks of Skidmarks
//      already made by it are not made again; and the thumbnails of the track selection page (us/remaster.h)
// "install.ini" records what was made (versions and SHA-256 fingerprints): the game checks it at every start.
// Nothing here depends on SDL: the game shows the progress (game_main.cpp), the tool wmbuild runs it headless.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "build/toolchain.h"
#include "build/trackpool.h"
#include <map>
#include <string>

namespace us {

class Installer {
public:
    Installer(std::string appDir, std::string gameDir);

    enum class State { Ready, NeedsGameFiles, NeedsBuild };
    State check(std::string& why);
    // step 1: the player's files from a folder -> gamedata
    bool importGameFiles(const std::string& folder, std::string& err);
    // the same for files that Files has located already; folder: where a Kickstart ROM is looked for (may be empty)
    bool importLocated(const std::string& folder, const std::string& from, std::string& err);
    // the program among the located files is the version this port takes
    bool checkProgram(std::string& err);
    // step 2. progress(text, fraction 0-1) is called from the thread that runs build()
    using Progress = wm::Progress;
    bool build(const Progress& progress, std::string& err);
    // the question of the remastered tracks (build/trackpool.h, planTracks), asked by build() before the long work:
    // the launcher (a requester over its window), the game started directly (a message box); none = wmbuild
    void setTrackQuestion(wm::TrackQuestion q) { ask_ = std::move(q); }
    bool loadGameCode(std::string& err);

    std::string gameDataDir() const;
    std::string logPath() const;
    const std::string& fontNote() const { return fontNote_; }   // the menu font chosen by the first start (ui/topaz.h)
    std::string compilerDescription() const;
    // install.ini: done, missing (no upscaler), skipped (left out by the player), unsuited (no graphics card for
    // it), unavailable (it failed), retry (asked again from OPTIONS of the launcher). SUPER HI-RES only with done.
    std::string tracksState() const;

private:
    std::string fontNote_;
    std::string app_, base_;
    std::map<std::string, std::string> ini_;
    void loadIni();
    bool saveIni(std::string& err) const;
    void log(const std::string& line) const;
    wm::TrackQuestion ask_;
    bool trackList(std::vector<wm::PoolTrack>& list, std::string& note);
    bool remasterTracks(const Progress& progress, const std::vector<wm::PoolTrack>& list, const wm::UpscaleProbe& probe, std::string& note);
};

} // namespace us

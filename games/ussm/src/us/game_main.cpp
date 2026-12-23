// Ultimate SuperSkidMarks Recomp: Super Skidmarks+ (Acid Software / Guildhall, the CD version of "Ultimate Super
// Skidmarks") as a native program for Windows and Linux. Version 0.1: the original game, as it is ("classic").
// The 68000 code of the game is not emulated: it is statically recompiled to C at the first start from the player's
// own copy (us/build.h) and loaded as a module; AmigaOS is replaced by C++ (us/amios.cpp); the custom chips
// (display, blitter, sound) are still the Framework chipset model.
// WideMarks contains no part of the original game. At the first start it copies the player's SuperSkidmarks+ folder
// (from an image of the CD - CHD, ISO, BIN/CUE - the CD, or the data folder of the WHDLoad install) into games/ussm/gamedata in the WideMarks folder,
// translates the game code and compiles it on this computer. Later starts check what was made and play.
// The game has no main() of its own: WideMarks runs it in a process of its own (widemarks --game ussm, also from
// the menu of WideMarks, app/main.cpp), through the entry at the end of this file.
//
// Controls (as the original, on a PC):
//   mouse                     an Amiga mouse (relative, held by the window while the game runs): the menus of the
//                             game, left button = next value, right button = previous value
//   controllers               in the order the system lists them: JOYSTICK 1, JOYSTICK 2, JOYSTICK 3, JOYSTICK 4
//                             of the game (A = fire, B = second button); JOYSTICK 2 shares the mouse port: it takes
//                             it over when it is used, the mouse takes it back when it moves. SETUP PLAYERS offers
//                             only the controllers found.
//   keyboard                  one player: ARROW KEYS (arrows; Up or Right Ctrl accelerate, Down or Right Shift
//                             brake) or KEYPAD (4/6 steer, 8 or Right Ctrl accelerate, 5 or Right Shift brake); horn
//                             for both: the key left of Right Shift ("-" Italian, "/" English) or keypad 0.
//                             The other keys are the keys of the Amiga (Return, Esc...)
//   main menu                 always the 16:9 menus (us/menuskin.h). The LINK button is the display mode (FULLSCREEN
//                             = a borderless window as large as the desktop, or WINDOW), the old README button the
//                             resolution (16:9 window sizes; DESKTOP otherwise), the old SETUP MODEM button README
//                             (F1 too). Race display: 1 player LO-RES / HI-RES / SUPER HI-RES, 2-4 players SPLIT
//                             SCREEN / HI-RES / SUPER HI-RES (HI-RES = the whole track in one view, for everybody).
//                             LO-RES and HI-RES are the game's own pictures (widescreen and split screen drawn by the
//                             port), SUPER HI-RES is HI-RES with the remastered tracks and cars (0.5.0: no CLASSIC /
//                             REMASTERED switch any more). The original cars melt the checkerboard as a TV
//                             (us/tvblend.h) in LO-RES, SPLIT SCREEN and the menus
//   Alt+Enter                 window / fullscreen
//   F12                       screenshot (PNG next to the executable)
// Options (after --game ussm): --data <folder> (the game files for the first start)  --fullscreen
//   --test-frames N (run N frames and quit)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "amiga/machine.h"
#include "input/keymap.h"
#include "input/pads.h"
#include "os/game_entry.h"
#include "os/paths.h"
#include "os/settings.h"
#include "platform/folder_dialog.h"
#include "platform/png_write.h"
#include "platform/video.h"
#include "ui/options_panel.h"
#include "ui/launcher_page.h"
#include "os/first_boot.h"
#include "os/prepare.h"
#include "ui/trackask.h"
#include "ui/launcher_art.h"
#include "us/trackart.h"
#include "os/procstat.h"
#include "us/amios.h"
#include "us/build.h"
#include "us/files.h"
#include "us/game.h"
#include "us/options.h"
#include "us/tvblend.h"
#include "us/render.h"
#include "us/hires.h"
#include "us/remaster.h"
#include "us/carart.h"
#include "us/menucars.h"
#include "us/menuskin.h"
#include "us/gpurace.h"
#include "build/trackpool.h"
#include "us/engineguard.h"
#include "us/extravoice.h"
#include "us/music.h"
#include "us/sound.h"
#include "us_version.h"
#include "version.h"
#include <SDL.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

// The picture: hires pixels with the lines doubled. Super Skidmarks shows a hires menu over a lores picture and races
// in lores or hires; the window of the display is the same for all of them (colour clocks $91-$1C1, 608 hires
// pixels): the view is 640 x 572, centred on it, lines 26-311.
constexpr int kViewLores = 0x89, kViewLine = 26, kViewLines = 286;
constexpr int kViewW = 640, kViewH = kViewLines * 2;
// The race: drawn by the port (us/render.h), 16:9 (1016 x 572: hires pixels, lines doubled): LO-RES one view that
// follows the car, SPLIT SCREEN one view per human player (two columns, or 2 x 2 with three and four players),
// HI-RES one still view of the whole track
constexpr int kWideW = 1016;

// the native race picture (w x kViewLines) into the view, lines doubled (the cars melted before, meltRace)
// second (HI-RES): the track rows the game skips, for the second line of each pair (us::Renderer::second)
// The cars of the race melted as a TV, in place (LO-RES and SPLIT SCREEN; HI-RES keeps the sharper super-hires
// pictures: 0.3.0 feedback). The PLAYER tags (mask bit 0x80) stay sharp, and so do the shadows (mask bit 0x40,
// 2026-11-30 feedback): the game's checkerboard of dark pixels and ground, as in the original, the ground seen
// through it.
void meltRace(std::vector<uint32_t>& px, const std::vector<uint8_t>& mask, int w) {
    static std::vector<uint32_t> melted;
    static std::vector<uint8_t> region;
    region.assign(mask.size(), 0);
    bool any = false;
    for (int y = 0; y < kViewLines; ++y)
        for (int x = 0; x < w; ++x) {
            const uint8_t v = mask[size_t(y) * w + size_t(x)];
            if (!v || (v & 0xC0)) continue;
            any = true;
            region[size_t(y) * w + size_t(x)] = 1;       // the car only: its outline stays sharp (0.4.5)
        }
    if (!any) return;
    us::fillGaps(region, w, kViewLines);             // the holes of the checkerboards of the bodies
    for (size_t i = 0; i < mask.size(); ++i) if (mask[i] & 0xC0) region[i] = 0;
    us::tvBlend(px, region, w, kViewLines, melted);
    px.swap(melted);
}

void raceView(const std::vector<uint32_t>& px, const std::vector<uint8_t>& mask, int w, std::vector<dm::Rgb>& out,
              const std::vector<uint32_t>& second) {
    const std::vector<uint32_t>* src = &px;
    out.resize(size_t(w) * kViewH);
    for (int y = 0; y < kViewLines; ++y) {
        dm::Rgb* row = &out[size_t(y) * 2 * w];
        const uint32_t* s = &(*src)[size_t(y) * w];
        for (int x = 0; x < w; ++x) row[x] = dm::Rgb{uint8_t(s[x] >> 16), uint8_t(s[x] >> 8), uint8_t(s[x])};
        if (second.size() == px.size()) {          // the other track row; the cars (and their melted edges) as above
            const uint32_t* t = &second[size_t(y) * w];
            const uint8_t* mk = &mask[size_t(y) * w];
            for (int x = 0; x < w; ++x) {
                const uint32_t c = mk[x] ? s[x] : t[x];
                row[w + x] = dm::Rgb{uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)};
            }
        } else std::copy(row, row + w, row + w);
    }
}

void copyView(const std::vector<uint32_t>& fb, std::vector<dm::Rgb>& out) {
    out.resize(size_t(kViewW) * kViewH);
    const int x0 = (kViewLores - amiga::Machine::kFbFirstLores) * 2, y0 = kViewLine - amiga::Machine::kFbFirstLine;
    for (int y = 0; y < kViewLines; ++y) {
        dm::Rgb* row = &out[size_t(y) * 2 * kViewW];
        for (int x = 0; x < kViewW; ++x) {
            const int sx = x0 + x, sy = y0 + y;
            uint32_t c = 0;
            if (sx >= 0 && sy >= 0 && sx < amiga::Machine::kFbWidth && sy < amiga::Machine::kFbHeight)
                c = fb[size_t(sy) * amiga::Machine::kFbWidth + size_t(sx)];
            row[x] = dm::Rgb{uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)};
        }
        std::copy(row, row + kViewW, row + kViewW);
    }
}

std::string toUtf8(const fs::path& p) {
    const auto u = p.u8string();
    return std::string(u.begin(), u.end());
}
fs::path toPath(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

// Amiga key for a PC key: the common table, plus Escape and F7-F10 (keys of the game here)
int amigaKey(SDL_Scancode sc) {
    switch (sc) {
        case SDL_SCANCODE_ESCAPE: return 0x45;
        case SDL_SCANCODE_F7: return 0x56;
        case SDL_SCANCODE_F8: return 0x57;
        case SDL_SCANCODE_F9: return 0x58;
        case SDL_SCANCODE_F10: return 0x59;
        default: break;
    }
    const auto& km = lm::amigaKeymap();
    const auto it = km.find(sc);
    return it != km.end() ? it->second : -1;
}

// player 1 has finished the race: his car (the human players have the first cars) has word +126 of its record
// -1 while it races and 1 once it has crossed the line (0 from the loading of a track to the start; measured in
// usrun 2026-11-30, a match race of 2 laps: the cars finish one by one, the record is cleared at the next loading)
bool playerFinished(const amiga::Machine& m, uint32_t a5) {
    if (!a5) return false;
    const uint32_t recs = m.peek32(a5 + uint32_t(-32384));
    return recs >= 0x1000 && recs < 0x1000000 && m.peek16(recs + 126) == 1;
}

void fail(const std::string& msg) {
    std::fprintf(stderr, "%s\n", msg.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "WideMarks", msg.c_str(), nullptr);
}

// the first start (or the first after an update): the game code is made on this computer while a page shows the
// progress; the work runs in its own thread, the window stays responsive
bool firstStart(dm::Video& video, us::Installer& installer, std::string& err, bool backToLauncher) {
    std::mutex mx;
    std::string text = "Starting";
    double fraction = 0;
    std::atomic<bool> finished{false};
    bool ok = false;
    wm::TrackAsk ask;                                // the question of the remastered tracks (ui/trackask.h)
    installer.setTrackQuestion(ask.question());
    std::thread worker([&] {
        ok = installer.build([&](const std::string& t, double f) { std::lock_guard<std::mutex> l(mx); text = t; fraction = f; }, err);
        finished = true;
    });
    // the page of the launcher (same size and layout, decision of the user 2026-11-25), back to the game picture after
    const int keepW = video.width(), keepH = video.height();
    wm::page::window(video);
    uint64_t tick = 0;
    while (!finished) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {}
        ask.poll(video.window(), "Ultimate Super Skidmarks");
        std::string t; double f;
        { std::lock_guard<std::mutex> l(mx); t = text; f = fraction; }
        wm::page::firstStart(video.frame(), std::string("WIDEMARKS ") + WM_VERSION_STRING + " LAUNCHER", "Ultimate Super Skidmarks", US_VERSION_STRING,
                             t, f, (unsigned long)tick, "", backToLauncher);
        video.present();
        SDL_Delay(30);
        ++tick;
    }
    worker.join();
    video.resizeLogical(keepW, keepH);
    if (video.window()) SDL_SetWindowMinimumSize(video.window(), std::min(keepW, 320), std::min(keepH, 180));
    return ok;
}

} // namespace

namespace us { const wm::GameEntry& gameEntry(); }

static int runGame(const wm::GameArgs& ga) {
    us::useMachine();
    std::string dataDir;
    bool fullscreen = false;
    long testFrames = -1;
    bool fromLauncher = false;     // --launcher: after a first start back to the launcher, the game is not started
    bool prepare = false;          // --prepare: only the first start, no window, progress for the launcher (os/prepare.h)
    const auto& args = ga.args;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string a = args[i];
        auto next = [&]() -> std::string { return i + 1 < args.size() ? args[++i] : ""; };
        if (a == "--data") dataDir = next();
        else if (a == "--launcher") fromLauncher = true;   // started by the menu of WideMarks
        else if (a == "--prepare") prepare = true;
        else if (a == "--fullscreen") fullscreen = true;
        else if (a == "--test-frames") testFrames = std::atol(next().c_str());
        else if (a == "--debug-players") us::game().debugPlayers = true;
    }
    const bool testing = testFrames >= 0;

    dm::Video::hints();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) { std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) std::fprintf(stderr, "no audio: %s\n", SDL_GetError());
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) std::fprintf(stderr, "no game controllers: %s\n", SDL_GetError());

    const fs::path exeDir = ga.appDir;
    // first_boot=1 in [ussm] of widemarks.ini: the game is prepared again (os/first_boot.h)
    if (!testing && wm::takeFirstBootFlag(exeDir, "ussm")) std::fprintf(stderr, "launcher: first_boot=1, the game is prepared again\n");
    wm::Settings settings;
    if (!testing) settings.load(toUtf8(wm::dataFolder(exeDir) / "widemarks.ini"), "ussm");

    const fs::path gameDir = wm::gameFolder(exeDir, "ussm");
    us::Installer installer(toUtf8(exeDir), toUtf8(gameDir));
    wm::page::useFont(exeDir);                       // the pages of WideMarks: topaz 8 of a game, if any
    std::string why, err;
    auto state = installer.check(why);
    std::fprintf(stderr, "launcher: %s\n", why.c_str());
    if (state == us::Installer::State::NeedsGameFiles && !dataDir.empty()) {
        if (!installer.importGameFiles(toUtf8(toPath(dataDir)), err)) { fail(err); SDL_Quit(); return 1; }
        state = installer.check(why);
    }
    // the first start shown by the launcher in its own window (2026-11-29): no window here, the progress in a file
    if (prepare) {
        const fs::path pf = wm::prepareFile(exeDir, "ussm");
        if (state == us::Installer::State::NeedsGameFiles) {
            wm::writeProgress(pf, 0, "The game files are missing: " + why, true);
            SDL_Quit(); return 2;
        }
        if (state == us::Installer::State::NeedsBuild) {
            wm::writeProgress(pf, 0, "Starting");
            std::mutex pm;                           // (the steps may be told from more than one thread)
            // the question of the remastered tracks to the launcher's requester (os/prepare.h)
            const fs::path af = wm::answerFile(exeDir, "ussm");
            installer.setTrackQuestion([&](const wm::UpscaleProbe& p) {
                std::error_code ec;
                fs::remove(af, ec);
                { std::lock_guard<std::mutex> l(pm); wm::writeQuestion(pf, 0.01, wm::probeQuestion(p), p.verdict == wm::UpscaleProbe::Verdict::Slow); }
                const bool yes = wm::waitAnswer(af, 3600) == "prepare";
                std::lock_guard<std::mutex> l(pm);
                wm::writeProgress(pf, 0.01, yes ? "Starting" : "Remastered tracks left out");
                return yes;
            });
            if (!installer.build([&](const std::string& t, double f) { std::lock_guard<std::mutex> l(pm); wm::writeProgress(pf, f, t); }, err)) {
                wm::writeProgress(pf, 1, err + "\n\nDetails: " + installer.logPath(), true);
                SDL_Quit(); return 1;
            }
        }
        wm::writeProgress(pf, 1, "Making the picture of the launcher button");
        std::string e;
        if (!us::makeLauncherPicture(toUtf8(exeDir), e)) std::fprintf(stderr, "launcher picture: %s\n", e.c_str());
        wm::writeProgress(pf, 1, "Ready");
        SDL_Quit();
        return wm::kExitPrepared;
    }
    for (std::string problem; state == us::Installer::State::NeedsGameFiles;) {
        if (testing || !dm::folderDialogAvailable()) { fail("WideMarks needs your own copy of Ultimate Super Skidmarks: start it with --data <folder>"); SDL_Quit(); return 1; }
        const SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Choose folder..."},
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"}};
        const std::string text = (problem.empty() ? std::string() : problem + "\n\n") + wm::requirementsText(us::gameEntry()) +
            "\n\nChoose the folder with your Ultimate Super Skidmarks files?";
        const SDL_MessageBoxData box{SDL_MESSAGEBOX_INFORMATION | SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT, nullptr, "WideMarks - first start",
                                     text.c_str(), 2, buttons, nullptr};
        int choice = 0;
        if (SDL_ShowMessageBox(&box, &choice) != 0 || choice != 1) { SDL_Quit(); return 1; }
        std::string chosen;
        if (!dm::chooseFolder("Choose the folder with your Ultimate Super Skidmarks files", toUtf8(exeDir), chosen)) continue;
        if (!installer.importGameFiles(chosen, err)) { problem = err; continue; }
        state = installer.check(why);
    }

    dm::Video video;
    // the title bar names the game and its own version (WideMarks has a version of its own)
    const std::string title = std::string("Ultimate SuperSkidMarks Recomp ver. ") + US_VERSION_STRING + " (WideMarks " + WM_VERSION_STRING + ")";
    if (!video.init(title.c_str(), kViewW, kViewH, 1)) { fail(std::string("video: ") + SDL_GetError()); SDL_Quit(); return 1; }
    video.setCrt(false);
    // the picture fills the screen keeping its shape (as Skidmarks), scaled by the graphics card: an integer scale
    // leaves 640 x 572 at its own size on a 1080 lines screen
    video.setMode(dm::Video::Mode::Fill);
    video.setGpuScale(true);
    // FULLSCREEN in a 50 Hz display mode when the screen has one: every frame of the game shown for the same time
    // (at 60 Hz one frame in five stays twice as long: a small regular jerk of everything that moves)
    video.setPreferredRefresh(50);
    // DISPLAY MODE and RESOLUTION of the main menu (as Skidmarks): in a window, sizes with the shape of the picture
    // smaller than the desktop; FULLSCREEN is a borderless window as large as the desktop (0.5.0: the exclusive
    // fullscreen and the third choice BORDERLESS WINDOW are gone).
    auto& disp = us::game().display;
    std::vector<std::pair<int, int>> sizes[2];
    {
        int dw = 0, dh = 0;
        video.desktopSize(dw, dh);
        if (dw <= 0 || dh <= 0) { dw = 1920; dh = 1080; }
        // three windows (as SkidMarks Recomp), 16:9 as the race (decision of the user, 2026-11-22): small (1x),
        // medium (1.5x), large (2x) of 1016 x 572 = 1016 x 572, 1524 x 858, 2032 x 1144, only those smaller than the
        // desktop. Fullscreen: the desktop resolution.
        static const int kHeights[] = {kViewH, kViewH * 3 / 2, kViewH * 2};
        for (const int hh : kHeights) {
            const int ww = (hh * kWideW + kViewH / 2) / kViewH;
            if (ww < dw && hh < dh) sizes[0].push_back({ww, hh});
        }
        if (sizes[0].empty()) sizes[0].push_back({dw / 2, dw / 2 * kViewH / kWideW});
        sizes[1].push_back({dw, dh});
        // default window: the medium one, else the largest that fits
        disp.res[0] = std::min(1, int(sizes[0].size()) - 1);
        disp.res[1] = 0;
    }
    auto resName = [](const std::pair<int, int>& r) { return std::to_string(r.first) + "x" + std::to_string(r.second); };
    for (int k = 0; k < 2; ++k) {
        disp.names[k].clear();
        // (FULLSCREEN: the resolution of the desktop itself, shown on a button that cannot be chosen: roadmap 9)
        for (const auto& r : sizes[k]) disp.names[k].push_back(std::to_string(r.first) + " X " + std::to_string(r.second));
    }
    {
        const std::string want = settings.get("window_size");
        for (size_t i = 0; i < sizes[0].size(); ++i) if (resName(sizes[0][i]) == want) disp.res[0] = int(i);
    }
    {
        const std::string d = settings.get("display", "fullscreen");     // default: fullscreen (borderless, the desktop)
        disp.mode = fullscreen || d != "window" ? 1 : 0;                 // ("borderless" of 0.4.x = fullscreen)
    }
    auto applyDisplay = [&] {
        const int k = std::clamp(disp.mode, 0, 1);
        if (k == 0) {
            const auto r = sizes[0][size_t(std::clamp(disp.res[0], 0, int(sizes[0].size()) - 1))];
            video.setDisplay(dm::Video::Display::Window, r.first, r.second);
        } else video.setDisplay(dm::Video::Display::Borderless, 0, 0);
    };
    // the first start page stays in a window of fixed size, like the launcher (decision of the user, 2026-11-22);
    // the display mode of the game is applied only when the game starts
    const bool built = state == us::Installer::State::NeedsBuild;
    if (state == us::Installer::State::NeedsBuild) {
        if (video.window()) SDL_SetWindowResizable(video.window(), SDL_FALSE);
        if (!firstStart(video, installer, err, fromLauncher)) {
            fail("WideMarks could not prepare the game on this computer:\n\n" + err + "\n\nDetails: " + installer.logPath());
            video.shutdown(); SDL_Quit(); return 1;
        }
        if (video.window()) SDL_SetWindowResizable(video.window(), SDL_TRUE);
    }
    // the picture of the button in the launcher, made from the player's files after a first start or when missing
    if (!testing && (built || !fs::is_regular_file(wm::art::tileFile(exeDir, "ussm")))) {
        std::string e;
        if (!us::makeLauncherPicture(toUtf8(exeDir), e)) std::fprintf(stderr, "launcher picture: %s\n", e.c_str());
    }
    // started by the launcher: after its first start the game does not start, the launcher comes back with it ready
    if (built && fromLauncher) { video.shutdown(); SDL_Quit(); return wm::kExitPrepared; }
    applyDisplay();
    if (!installer.loadGameCode(err)) {
        fail("The game code cannot be loaded: " + err + "\n\nDelete games/ussm/install.ini in the WideMarks folder to prepare the game again.");
        video.shutdown(); SDL_Quit(); return 1;
    }
    auto saveSettings = [&] {
        if (testing) return;
        settings.set("display", disp.mode == 0 ? "window" : "fullscreen");
        settings.set("window_size", resName(sizes[0][size_t(std::clamp(disp.res[0], 0, int(sizes[0].size()) - 1))]));
        settings.set("debug_players", settings.get("debug_players", "off"));      // listed in the ini, to be found
        settings.set("reserve_vehicles", settings.get("reserve_vehicles", "off"));   // the flying vehicles (us/game.h)
        settings.set("menu_theme", settings.get("menu_theme", "amiga"));
        settings.save();
    };

    // the remastered tracks (made by the first start in the pool shared with SkidMarks Recomp): the track files are
    // read in the background (us/remaster.h)
    // (roadmap 10: only when every track was made; otherwise no SUPER HI-RES, and the thumbnails and the pong of the
    // menus are the original pictures: the pool is not read at all, a partial one included)
    us::game().superHiresOffered = installer.tracksState() == "done";
    us::Remaster::instance().setPool(us::game().superHiresOffered ? wm::trackPoolDir(toUtf8(exeDir)) : toUtf8(gameDir / "no-remastered-tracks"));
    us::CarArt::instance().load(toUtf8(exeDir / "assets" / "ussm" / "cars"));   // the remastered cars of SUPER HI-RES
    us::setVehicleDir(toUtf8(toPath(installer.gameDataDir()) / "Vehicles"));   // the pictures of SELECT CARS, recognised
    if (installer.tracksState() != "done")
        std::fprintf(stderr, "remastered tracks: %s (SUPER HI-RES not offered)\n",
                     installer.tracksState() == "missing" ? "no upscaler in tools/realesrgan (made at the next start once it is there)"
                     : installer.tracksState() == "skipped" ? "left out at the first start (OPTIONS of the launcher makes them)"
                     : installer.tracksState() == "unsuited" ? "no graphics card for them on this computer"
                     : "not made (see games/ussm/build/build.log)");
    // tests of 3-4 human players: DEBUG 1/2 (JOYSTICK 3/4, accelerator on keys 1 and 2) offered without controllers,
    // besides ARROW KEYS and the controllers found (no KEYPAD)
    if (settings.get("debug_players", "off") == "on") us::game().debugPlayers = true;
    us::game().reserveVehicles = settings.get("reserve_vehicles", "off") == "on";
    if (us::game().debugPlayers) std::fprintf(stderr, "debug players: DEBUG 1 and DEBUG 2 are offered\n");
    amiga::Machine machine;
    amiga::Machine& m = machine;
    us::EngineGuard engineGuard;               // the engine sound stops with the race (us/engineguard.h)
    us::ExtraVoice beep;                       // the countdown beeps with 3-4 human players (us/extravoice.h)
    m.log = [](const std::string& s) { std::fprintf(stderr, "[ussm] %s\n", s.c_str()); };
    if (!m.boot(err)) { fail(err); video.shutdown(); SDL_Quit(); return 1; }
    engineGuard.install(m);
    m.setSpriteMask(true);                       // the original cars melt as a TV (us/tvblend.h)

    SDL_AudioSpec want{}, have{};
    want.freq = 48000; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024;
    const SDL_AudioDeviceID audio = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (audio) { m.setAudioRate(have.freq); SDL_PauseAudioDevice(audio, 0); }
    const uint32_t bytesPerFrame = uint32_t(have.freq ? have.freq : 48000) / 50 * 4;
    uint32_t audioAhead = 3;                     // frames of sound queued ahead (grows after a gap, up to 6)

    wm::Pads pads;
    // the mouse port: the mouse, or JOYSTICK 2 (the second controller) once it is used
    bool port0Joystick = false;
    // The mouse is an Amiga mouse, as in the original: the PC mouse is held by the window (relative mode, its own
    // pointer hidden: the game draws its own) and its motion moves the counters of the Amiga mouse, scaled so that
    // the game's pointer follows the hand as the PC pointer would (one count = one hires pixel across, one line
    // down). The menu library keeps its pointer in the box of the menu, but the counters go on: the paddles of the
    // "pong" under the menu move as long as the mouse moves, also with the pointer at the edge of the box.
    // (Absolute positions, in 0.1.2, stopped the paddles at the edge and left the pointer behind the hand.)
    double mouseAccX = 0, mouseAccY = 0;
    bool mouseL = false, mouseR = false;
    bool mouseHeld = false;
    auto holdMouse = [&](bool on) {
        if (testing || on == mouseHeld) return;
        mouseHeld = on;
        SDL_SetRelativeMouseMode(on ? SDL_TRUE : SDL_FALSE);
        SDL_GetRelativeMouseState(nullptr, nullptr);
    };
    bool amigaKeyDown[0x80] = {};
    std::vector<dm::Rgb> view;
    us::Renderer race;                          // the race drawn by the port: widescreen and split screen
    bool wasRacingInput = false;
    // the race over for player 1 (2026-11-30, as SkidMarks Recomp): button 2 of his controller = Esc (the
    // leaderboard), button 3 (or F10) = race again; a new press only
    struct EndKey { bool held = false, sent = false; } endEsc, endAgain, endF10;
    us::MenuSkin skin;                           // the menus, 16:9 (us/menuskin.h)
    skin.setVersions(US_VERSION_STRING, WM_VERSION_STRING);
    skin.setTheme(settings.get("menu_theme", "amiga"));   // amiga (the colours of the original menus) or carbon
    us::GpuRace gpuRace;                         // the race of SUPER HI-RES drawn by the graphics card (us/gpurace.h)
    bool gpuFailed = false;                      // it could not draw a race: the CPU draws them from then on
    std::vector<uint8_t> trackSnap;              // the game's track when the picture was taken (for gpuRace)
    bool lastGpu = false;                        // the last picture is on the graphics card only (SUPER HI-RES)
    int remHeldW = 0, remHeldH = 0, remHold = 0;   // the last picture (hiView, racePic or the graphics card), shown again for frames
    bool infoClick = false;                        // the click that opened or closed a README page (its release is ours)
    bool afterRace = false;                        // a race was shown and no menu page since
    bool heldRace = false;                         // ... the race picture of LO-RES / SPLIT SCREEN / HI-RES (racePic)
    std::vector<dm::Rgb> racePic;                  // the race of LO-RES / SPLIT SCREEN / HI-RES (the game's pictures)
    constexpr int kRemHold = 150;                  // without one (3 s at most: then the game's own picture)
    bool paused = false;                         // minimised (Alt+Tab out of fullscreen): the game waits
    bool racePause = false;                      // P in the race (0.4.4 feedback): the game waits, the last picture dimmed
    std::vector<dm::Rgb> pausePic;               // the picture when the pause started
    int pauseW = 0, pauseH = 0;
    bool clickLatch = false;                     // a press of the left button seen since the last frame
    bool maskL = false;                          // the left button held through a change of page: not passed on
    int lastPage = -1;
    int boardGad = -1;                           // remastered leaderboard: the button pressed, released for it on release
    bool skinOn = false;                         // shown in the last frame: the mouse moves its pointer
    bool skinJoy = false;                        // a controller drives the menus (the game's own highlight)
    int skinBottom = 571;                        // the lowest row the pointer reaches (the menu area, the pong is below)
    double skinX = 508, skinY = 100;             // its pointer, in units of the 1016 x 572 picture                 // the race was on screen in the last frame (controller buttons)
    std::vector<uint32_t> racePx;
    std::vector<uint8_t> raceMask;
    int viewW = kViewW;                          // width of the picture now (menus 640, race kWideW)
    bool running = true, shotRequested = false;
    const uint64_t perfFreq = SDL_GetPerformanceFrequency(), perFrame = perfFreq / 50;
    int shotN = 0, fpsFrames = 0, lastFps = 0;
    bool showInfo = false;                       // Insert: technical overlay (as SkidMarks Recomp)
    double frameMs = 0;                          // the game frame and the picture, ms (averaged)
    double emuMs = 0, drawMs = 0, showMs = 0;   // the parts of it: the game, our picture, sent to the screen (panel)
    // honest measures (panel, every second): game frames run (50 = full speed), pictures shown, the longest time
    // between two pictures, pictures left out to keep the game and the sound at 50 Hz, gaps in the sound
    int lastGameFps = 0, lastSkipped = 0, lastAudioGaps = 0;
    double worstGap = 0, lastWorstGap = 0;
    uint64_t lastShown = 0;
    wm::ProcStat procStat;
    uint64_t fpsStart = SDL_GetTicks64();
    SDL_ShowCursor(SDL_DISABLE);                 // the game draws its own pointer
    holdMouse(true);                             // held by the window only now that the game runs

    // The game runs in a thread of its own (0.4.9 feedback: the music stuttered while the menus were drawn, a car
    // was read or the picture waited for the screen): one frame every 20 ms by the clock of the computer, and its
    // sound queued right after it, whatever this thread (events, controllers, pictures, the screen) is doing. The
    // two share the machine through emuMx: the game holds it while it runs a frame (~7 ms), this thread while it
    // gives the game its input and while it reads the machine for a picture; drawing the picture on the graphics
    // card and showing it are done without it.
    std::mutex emuMx;
    std::mutex frameMx;                          // with frameCv: a new frame of the game is there
    std::condition_variable frameCv;
    std::atomic<bool> emuRun{true}, emuHold{false}, emuEnded{false}, emuAborted{false};
    std::atomic<int> emuSpeed{us::kCpuBase}, emuFrames{0}, emuGaps{0};
    std::atomic<double> emuMsAvg{0};
    std::thread emuThread([&] {
        uint64_t nextTick = SDL_GetPerformanceCounter();
        bool held = false;
        int boost = 64;
        std::vector<int16_t> pcm;
        while (emuRun) {
            if (emuHold && !testing) {           // minimised or the race paused: nothing runs, no sound
                if (!held && audio) SDL_ClearQueuedAudio(audio);
                held = true;
                SDL_Delay(10);
                nextTick = SDL_GetPerformanceCounter();
                continue;
            }
            held = false;
            if (!testing) {
                const int64_t left = int64_t(nextTick - SDL_GetPerformanceCounter());
                if (left > 0) {
                    // sleep while more than 2 ms are left (a sleep can last 1-2 ms), then wait for the exact time
                    if (left > int64_t(perfFreq / 500)) SDL_Delay(1);
                    continue;
                }
                nextTick += perFrame;
                if (SDL_GetPerformanceCounter() > nextTick + perFrame * 8) nextTick = SDL_GetPerformanceCounter();   // far behind (a stop): from now
            }
            uint64_t frameNo = 0;
            bool aborted = false;
            {
                std::lock_guard<std::mutex> lk(emuMx);
                // the CPU of the game: as an A1200 while it waits for the display, much faster while it loads (as
                // fast as this computer runs it in 10 ms)
                const int speed = us::paceSpeed(us::kCpuBase, boost);
                m.setCpuSpeed(speed);
                emuSpeed = speed;
                const uint64_t t0 = SDL_GetPerformanceCounter();
                us::music().before(m, true);          // the music remastered (us/music.h): Paula's music muted
                us::sound().before(m);                // each player on his side, the screeches (us/sound.h)
                m.runFrame();
                const double ms = double(SDL_GetPerformanceCounter() - t0) * 1000.0 / double(perfFreq);
                emuMsAvg = emuMsAvg * 0.9 + 0.1 * ms;
                // the paddles of the "pong" under the menus (16.16 lines, -31704(a5) left, -31700(a5) right): the
                // program keeps them in 0-$94 only when it moves them itself; moved by the mouse they could leave the
                // picture and come back at the top. They stop at the edges.
                if (const uint32_t a5 = us::game().a5) {
                    for (const uint32_t off : {uint32_t(-31704), uint32_t(-31700)}) {
                        const int32_t v = int32_t(m.peek32(a5 + off));
                        if (v < 0) m.poke32(a5 + off, 0);
                        else if (v > 0x930000) m.poke32(a5 + off, 0x930000);
                    }
                }
                if (speed > us::kCpuBase) {
                    if (ms > 13) boost = std::max(16, boost * 3 / 4);
                    else if (ms < 7) boost = std::min(256, boost + boost / 4);
                }
                if (auto& bp = us::game().beep; bp.pending) {   // the countdown beep with 3-4 human players (us/extravoice.h)
                    bp.pending = false;
                    beep.play(bp.start, bp.words, bp.period, bp.volume);
                }
                if (audio) {
                    auto& a = m.audioOut();
                    us::music().after(m, a, have.freq ? have.freq : 48000, 256, true);
                    us::sound().after(m, a, have.freq ? have.freq : 48000);
                    beep.mix(m, a, have.freq ? have.freq : 48000);
                    pcm.assign(a.begin(), a.end());
                }
                frameNo = m.frameCount();
                aborted = m.aborted();
            }
            if (audio) {
                if (!pcm.empty()) SDL_QueueAudio(audio, pcm.data(), uint32_t(pcm.size() * sizeof(int16_t)));
                if (!testing) {
                    // the sound follows the clock: its rate nudged by at most 0.5% to keep audioAhead frames queued
                    // (no change of pitch: Paula's steps per sample stay the same); a gap: silence up to the margin,
                    // and a larger margin from then on
                    const double qf = double(SDL_GetQueuedAudioSize(audio)) / double(bytesPerFrame);
                    if (qf < 1.5) {
                        if (frameNo > 100 && qf < 1.0) { ++emuGaps; audioAhead = std::min(6u, audioAhead + 1); }
                        const size_t frames = size_t(std::max(0.0, audioAhead - qf) * bytesPerFrame / 4);
                        if (frames) { std::vector<int16_t> sil(frames * 2, 0); SDL_QueueAudio(audio, sil.data(), uint32_t(sil.size() * sizeof(int16_t))); }
                    } else if (qf > audioAhead + 10) SDL_ClearQueuedAudio(audio);   // far ahead (should not happen)
                    const double q2 = double(SDL_GetQueuedAudioSize(audio)) / double(bytesPerFrame);
                    const double adj = std::clamp((audioAhead + 0.5 - q2) * 0.002, -0.005, 0.005);
                    std::lock_guard<std::mutex> lk(emuMx);
                    m.setAudioRate(int(std::lround((have.freq ? have.freq : 48000) * (1.0 + adj))));
                }
            }
            ++emuFrames;
            if (testing) std::this_thread::yield();      // unpaced (tests): the pictures get the machine too
            { std::lock_guard<std::mutex> lk(frameMx); }
            frameCv.notify_one();
            if (aborted) { emuAborted = true; break; }
            if (testing && long(frameNo) >= testFrames) break;
        }
        emuEnded = true;
        frameCv.notify_one();
    });
    uint64_t drawnFrame = ~uint64_t(0);          // the frame of the game of the last picture
    uint64_t latchFrame = 0;                     // the frame when the left button was pressed (clickLatch)
    while (running) {
        std::unique_lock<std::mutex> lk(emuMx);  // given back while the picture goes to the screen (below)
        // a click shorter than a frame reaches the game: the latch stays until a frame of the game has run with it
        if (clickLatch && m.frameCount() > latchFrame) clickLatch = false;
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            pads.handleEvent(ev);
            switch (ev.type) {
                case SDL_QUIT: running = false; break;
                case SDL_MOUSEMOTION:
                    port0Joystick = false;
                    break;
                case SDL_MOUSEWHEEL:                   // README FILES: the page scrolls (3 lines a notch)
                    if (skinOn && skin.infoOpen() && ev.wheel.y) skin.scrollInfo((ev.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? 1 : -1) * ev.wheel.y * 3);
                    break;
                case SDL_WINDOWEVENT:
                    if (ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) holdMouse(true);
                    else if (ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST) holdMouse(false);
                    // minimised (Alt+Tab out of exclusive fullscreen): the game waits, the sound queue is emptied
                    // (0.4.1 feedback: the game ran on unseen, then the screen stayed black)
                    if (ev.window.event == SDL_WINDOWEVENT_MINIMIZED || ev.window.event == SDL_WINDOWEVENT_HIDDEN) paused = true;
                    else if (ev.window.event == SDL_WINDOWEVENT_RESTORED || ev.window.event == SDL_WINDOWEVENT_SHOWN ||
                             ev.window.event == SDL_WINDOWEVENT_EXPOSED || ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) paused = false;
                    break;
                case SDL_CONTROLLERBUTTONDOWN:     // Start: pause of the race, as P (as SkidMarks Recomp)
                    if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_START && (wasRacingInput || racePause)) {
                        racePause = !racePause;
                        if (racePause) { if (!(video.lastWasTarget() && video.readTarget(pausePic))) pausePic = video.frame(); pauseW = video.width(); pauseH = video.height(); }
                    }
                    break;
                case SDL_RENDER_TARGETS_RESET:
                case SDL_RENDER_DEVICE_RESET:
                    video.resetTextures();         // Direct3D lost its textures (Alt+Tab in fullscreen)
                    break;
                case SDL_MOUSEBUTTONDOWN:
                case SDL_MOUSEBUTTONUP: {
                    const bool dn = ev.type == SDL_MOUSEBUTTONDOWN;
                    // README FILES: the pages of the port in place of the pong (us/menuskin.h); a click on the button of
                    // a page shows it (again: its next screenful), on the page drags its scroll bar; the game does not
                    // get these clicks (OK still goes to the game)
                    if (skinOn && skin.page() == 2 && ev.button.button == SDL_BUTTON_LEFT && (infoClick || skin.infoUnder() >= 0 || skin.infoPanelUnder())) {
                        if (dn) {
                            if (const int u = skin.infoUnder(); u >= 0) { if (skin.infoOpen() && u == skin.infoShown()) skin.pageInfo(); else skin.openInfo(u); }
                            else skin.infoMouse(true);
                            infoClick = true;
                        } else { skin.infoMouse(false); infoClick = false; }
                        mouseL = mouseR = false;
                        break;
                    }
                    if (!dn && infoClick) { infoClick = false; break; }
                    if (ev.button.button == SDL_BUTTON_LEFT) { mouseL = dn; if (dn) { clickLatch = true; latchFrame = m.frameCount(); } }
                    else if (ev.button.button == SDL_BUTTON_RIGHT) mouseR = dn;
                    port0Joystick = false;
                    break;
                }
                case SDL_KEYDOWN:
                case SDL_KEYUP: {
                    const SDL_Scancode sc = ev.key.keysym.scancode;
                    const bool dn = ev.type == SDL_KEYDOWN;
                    if (dn && sc == SDL_SCANCODE_F12) { shotRequested = true; break; }
                    if (dn && (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER) && (ev.key.keysym.mod & KMOD_ALT)) {
                        if (!ev.key.repeat) {
                            disp.mode = disp.mode == 0 ? 1 : 0;
                            applyDisplay();
                            us::writeDisplayTexts(m);            // the buttons show it when the menu is drawn again
                            if (const uint32_t a5 = us::game().a5) {
                                if (const uint32_t lists = m.peek32(a5 + uint32_t(-31864)); lists && m.peek32(lists + 4)) {
                                    us::setGadgetText(m, m.peek32(lists + 4) + 11 * 32, us::kDisplayText);
                                    us::setGadgetText(m, m.peek32(lists + 4) + 5 * 32, us::kResolutionText);
                                }
                            }
                            saveSettings();
                        }
                        break;
                    }
                    if (dn && sc == SDL_SCANCODE_INSERT) { if (!ev.key.repeat) showInfo = !showInfo; break; }   // never a key of the game
                    if (dn && sc == SDL_SCANCODE_F1 && !ev.key.repeat) us::game().readmeKey = true;
                    // P: pause of the race (never a key of the race; on the other pages it goes to the game: names)
                    if (sc == SDL_SCANCODE_P && (wasRacingInput || racePause)) {
                        if (dn && !ev.key.repeat) {
                            racePause = !racePause;
                            if (racePause) { if (!(video.lastWasTarget() && video.readTarget(pausePic))) pausePic = video.frame(); pauseW = video.width(); pauseH = video.height(); }
                        }
                        break;
                    }
                    if (racePause && dn && sc == SDL_SCANCODE_ESCAPE) racePause = false;   // Esc: on to the leaderboard
                    // F10 when player 1 has finished: race again (the game has no F10; Esc, then RACE AGAIN)
                    if (sc == SDL_SCANCODE_F10 && !ev.key.repeat && (dn ? wasRacingInput && !racePause && playerFinished(m, us::game().a5) : endF10.sent)) {
                        if (dn) us::game().raceAgain = true;
                        if (dn != endF10.sent && !(dn && amigaKeyDown[0x45])) { m.keyEvent(0x45, dn); us::osKeyEvent(m, 0x45, dn); endF10.sent = dn; }
                        break;
                    }
                    if (skinOn && skin.infoOpen() && (sc == SDL_SCANCODE_PAGEUP || sc == SDL_SCANCODE_PAGEDOWN)) {   // README FILES: scroll
                        if (dn) skin.scrollInfo((sc == SDL_SCANCODE_PAGEUP ? -1 : 1) * std::max(1, skin.infoPage() - 1));
                        break;
                    }
                    if (skinOn && skinJoy && skin.infoUnder() >= 0 && (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER || sc == SDL_SCANCODE_SPACE)) {
                        if (dn && !ev.key.repeat) { if (skin.infoUnder() == skin.infoShown()) skin.pageInfo(); else skin.openInfo(skin.infoUnder()); }
                        break;
                    }
                    // the arrows on a menu move the choice in the 16:9 layout, as a controller does (0.5.0 feedback:
                    // they followed the places of the original 4:3 page); not while a name is being written
                    if (skinOn && !wasRacingInput && !skin.editing() && (dn || !(amigaKey(sc) >= 0 && amigaKeyDown[amigaKey(sc)])) &&
                        (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_RIGHT)) {
                        if (dn) {
                            skin.navigate(m, us::game().a5, sc == SDL_SCANCODE_UP ? 0 : sc == SDL_SCANCODE_DOWN ? 1 : sc == SDL_SCANCODE_LEFT ? 2 : 3);
                            skinJoy = true;
                        }
                        break;
                    }
                    if (ev.key.repeat) break;
                    if (const int k = amigaKey(sc); k >= 0 && amigaKeyDown[k] != dn) {
                        amigaKeyDown[k] = dn;
                        m.keyEvent(uint8_t(k), dn);
                        us::osKeyEvent(m, uint8_t(k), dn);
                    }
                    break;
                }
                default: break;
            }
        }
        // controllers in the order of the system: JOYSTICK 1 (port 1), JOYSTICK 2 (port 0, the mouse port),
        // JOYSTICK 3 and 4 (the 4 player adapter on the parallel port)
        const int n = pads.keyboard();               // controllers (the keyboard is not one here)
        // (debug players: the controllers found, plus DEBUG 1 and DEBUG 2 offered by the menu in any case)
        us::game().pads = n;
        {   // keys of the PC that the race reads too
            const Uint8* kb = SDL_GetKeyboardState(nullptr);
            us::game().pcKeys = uint8_t((kb[SDL_SCANCODE_RCTRL] ? us::kPcAccelerate : 0) | (kb[SDL_SCANCODE_RSHIFT] ? us::kPcBrake : 0) |
                                        (kb[SDL_SCANCODE_SLASH] || kb[SDL_SCANCODE_KP_0] ? us::kPcHorn : 0));
        }
        wm::Pads::State st[4];
        for (int i = 0; i < 4 && i < n; ++i) st[i] = pads.read(i);
        {   // README FILES with a controller: moving onto a page's button shows it; fire on it shows its next screenful
            static bool fireBefore = false;
            bool f = false;
            for (int i = 0; i < 4 && i < n; ++i) f = f || st[i].fire;
            if (skinOn && !wasRacingInput && skinJoy && skin.infoUnder() >= 0) {
                if (f && !fireBefore) { if (skin.infoUnder() == skin.infoShown()) skin.pageInfo(); else skin.openInfo(skin.infoUnder()); }
                for (int i = 0; i < 4; ++i) st[i].fire = false;
            }
            fireBefore = f;
        }
        // Buttons as in SkidMarks Recomp (0.3.0 feedback): first = accelerate (fire); second = brake in the race (the
        // original brakes with the stick pulled back and fire released) and back on the other pages (Esc, a new press
        // only); third = horn (the second button of the Amiga joystick on JOYSTICK 1-2, left and right together on 3-4)
        {   // the race over for player 1: button 2 = Esc, button 3 = Esc + RACE AGAIN (read before the horn is turned
            // into the game's own buttons below)
            const bool over = wasRacingInput && !racePause && playerFinished(m, us::game().a5);
            auto endKey = [&](EndKey& e, bool now, bool again) {
                if (now && !e.held && over && !e.sent && !amigaKeyDown[0x45]) {
                    if (again) us::game().raceAgain = true;
                    m.keyEvent(0x45, true); us::osKeyEvent(m, 0x45, true); e.sent = true;
                } else if (!now && e.sent) { m.keyEvent(0x45, false); us::osKeyEvent(m, 0x45, false); e.sent = false; }
                e.held = now;
            };
            endKey(endEsc, n > 0 && st[0].brake, false);
            endKey(endAgain, n > 0 && st[0].horn, true);
        }
        {
            static bool backHeld = false, escSent = false, backFire = false;
            static uint64_t backFireFrom = 0, padBackUntil = 0;
            const uint64_t fNow = m.frameCount();
            bool b = false;
            for (int i = 0; i < 4 && i < n; ++i) b = b || st[i].brake;
            if (wasRacingInput) {
                if (escSent) { m.keyEvent(0x45, false); escSent = false; }
                backHeld = b; backFire = false;
            } else if (b != backHeld) {
                backHeld = b;
                // second button on a cycle (colours, cars, controls, laps...: 0.4.4 feedback) = one value back:
                // the port holds fire for the game and the release counts as the right button; elsewhere = Esc
                if (b && !amigaKeyDown[0x45] && us::focusIsCycle(m, us::game().a5)) { backFire = true; backFireFrom = fNow; us::game().padBack = true; }
                else if (b && !amigaKeyDown[0x45]) { m.keyEvent(0x45, true); escSent = true; }
                else if (!b && escSent) { m.keyEvent(0x45, false); escSent = false; }
            }
            // counted in frames of the game, not in passes of this loop (0.4.5 feedback: "back" sometimes went
            // forward: the flag was dropped after 10 passes, ~10 ms, before the game's frame saw the release; and a
            // tap shorter than a frame never reached the game): fire held for 2 frames at least, the flag kept until
            // the game takes it at the release or 10 frames after
            if (backFire && !backHeld && fNow >= backFireFrom + 2) { backFire = false; padBackUntil = fNow + 10; }
            if (backFire) { st[0].fire = true; us::game().padBack = true; }
            else if (padBackUntil && fNow >= padBackUntil) { us::game().padBack = false; padBackUntil = 0; }   // never left to a click of the mouse
            us::game().backNow = mouseR || backFire;
            for (int i = 0; i < 4; ++i) us::game().padDir[i] = i < n ? (st[i].left && !st[i].right ? -1 : st[i].right && !st[i].left ? 1 : 0) : 0;
            for (int i = 0; i < 4 && i < n; ++i) {
                if (wasRacingInput && st[i].brake) { st[i].down = true; st[i].up = false; st[i].fire = false; }
                // horn (0.4.4 feedback: the car steered to one side and no horn): the game reads JOYSTICK 1 and 2
                // as CD32 pads ($2342DC), the second button of a joystick sets all the pad bits and bit 3 is the
                // horn ($1BFB8). Left and right together are only the horn of the keys and of JOYSTICK 3-4 (the
                // parallel adapter, raw bits at $1C1E0); on JOYSTICK 1-2 they steered left.
                const bool horn = wasRacingInput && st[i].horn;
                st[i].brake = i < 2 && horn;         // the game's own second button: the horn only
                if (i >= 2 && horn) { st[i].left = true; st[i].right = true; }
            }
        }
        // the left button for the game: a press shorter than a frame is not lost (clickLatch); held through a change
        // of page it is not passed on until released (0.4.1 feedback: one click acted on the next page too);
        // leaderboard: the port releases the button under the pointer itself (us/menuskin.h)
        bool effL = false;
        {
            const int pageNow = skinOn ? skin.page() : -1;
            if (pageNow != lastPage) { if (mouseL) maskL = true; lastPage = pageNow; }
            if (!mouseL && !clickLatch) maskL = false;
            effL = (mouseL || clickLatch) && !maskL;
            if (skinOn && pageNow == 7) {
                if (effL && boardGad == -1) boardGad = skin.hovered() >= 0 ? skin.hovered() : -2;
                if (!mouseL && !clickLatch && boardGad != -1) {
                    if (boardGad >= 0 && skin.hovered() == boardGad) { us::game().forceList = 7; us::game().forceSlot = boardGad; }
                    boardGad = -1;
                }
                effL = false;
            } else boardGad = -1;
        }
        auto any = [](const wm::Pads::State& s) { return s.up || s.down || s.left || s.right || s.fire || s.brake || s.horn; };
        {   // a controller used on a menu: the game's own highlight is shown until the mouse moves
            static bool before = false;
            bool now = false;
            for (int i = 0; i < 4 && i < n; ++i) now = now || any(st[i]);
            if (now && !before && skinOn) skinJoy = true;
            before = now;
            if (mouseL || mouseR || clickLatch) skinJoy = false;
            // the directions move the choice in the 16:9 layout (the game would move it by the places of
            // its own 4:3 page: 0.4.3 feedback), held = repeated; fire stays the game's
            static int heldDir = -1; static uint64_t nextRep = 0;
            int dir = -1;
            for (int i = 0; i < 4 && i < n && dir < 0; ++i)
                dir = st[i].up ? 0 : st[i].down ? 1 : st[i].left ? 2 : st[i].right ? 3 : -1;
            if (skinOn && !wasRacingInput) {
                // the paddles of the pong follow the controllers as in the original (0.4.4 feedback): the game
                // moves them by 3 lines a frame with the stick of JOYSTICK 1 (left, -31704(a5)) and of JOYSTICK 2
                // (right, -31700(a5)) ($9032/$9174); the directions do not reach the game here, so the port moves them
                if (const uint32_t a5 = us::game().a5) {
                    for (int i = 0; i < 2 && i < n; ++i) {
                        const int dy = st[i].up ? -1 : st[i].down ? 1 : 0;
                        if (!dy) continue;
                        const uint32_t at = a5 + uint32_t(i == 0 ? -31704 : -31700);
                        m.poke32(at, uint32_t(std::clamp(int32_t(m.peek32(at)) + dy * 0x30000, 0, 0x930000)));
                    }
                }
                const uint64_t nowMs = SDL_GetTicks64();
                if (dir >= 0 && (dir != heldDir || nowMs >= nextRep)) {
                    skin.navigate(m, us::game().a5, dir);
                    nextRep = nowMs + (dir != heldDir ? 350 : 120);
                }
                heldDir = dir;
                for (int i = 0; i < 4; ++i) st[i].up = st[i].down = st[i].left = st[i].right = false;
            } else heldDir = -1;
        }
        if (n >= 2 && any(st[1])) port0Joystick = true;
        m.setPortDevice(1, amiga::Machine::PortDevice::Joystick);
        m.setPortJoystick(1, st[0].up, st[0].down, st[0].left, st[0].right, st[0].fire, st[0].brake);
        if (port0Joystick) {
            m.setPortDevice(0, amiga::Machine::PortDevice::Joystick);
            m.setPortJoystick(0, st[1].up, st[1].down, st[1].left, st[1].right, st[1].fire, st[1].brake);
        } else {
            m.setPortDevice(0, amiga::Machine::PortDevice::Mouse);
            m.setPortMouse(0, 0, 0, effL, mouseR);
        }
        // debug players: keys 1 and 2 hold the fire button (accelerator) of DEBUG 1 and DEBUG 2 (JOYSTICK 3 and 4),
        // so the cars of players 3 and 4 move in tests without enough controllers
        if (us::game().debugPlayers) {
            const Uint8* kb = SDL_GetKeyboardState(nullptr);
            if (kb[SDL_SCANCODE_1]) st[2].fire = true;
            if (kb[SDL_SCANCODE_2]) st[3].fire = true;
        }
        m.setParallelJoystick(0, st[2].up, st[2].down, st[2].left, st[2].right, st[2].fire);
        m.setParallelJoystick(1, st[3].up, st[3].down, st[3].left, st[3].right, st[3].fire);

        emuHold = (paused || racePause) && !testing;
        if (paused && !testing) {
            if (video.window() && !(SDL_GetWindowFlags(video.window()) & SDL_WINDOW_MINIMIZED)) paused = false;
            else {
                lk.unlock();
                SDL_Delay(20);
                continue;
            }
        }
        if (racePause && !testing) {
            // the race waits: no frames, no sound (emuHold), the last picture dimmed with PAUSED over it
            lk.unlock();
            if (pauseW > 0 && size_t(pauseW) * pauseH <= pausePic.size()) {
                video.resizeLogical(pauseW, pauseH);
                auto& f = video.frame();
                for (size_t i = 0; i < size_t(pauseW) * pauseH; ++i) {
                    const dm::Rgb c = pausePic[i];
                    f[i] = dm::Rgb{uint8_t(c.r * 2 / 5), uint8_t(c.g * 2 / 5), uint8_t(c.b * 2 / 5)};
                }
                const int sc = std::max(2, pauseH / 572 * 4), sc2 = std::max(1, sc / 3);
                const std::string t1 = "PAUSED", t2 = "P / START: CONTINUE    ESC: LEAVE THE RACE";
                const int y1 = pauseH / 2 - 8 * sc;
                dm::OptionsPanel::textScaled(f, pauseW, pauseH, (pauseW - int(t1.size()) * 6 * sc) / 2 + sc2, y1 + sc2, t1, dm::Rgb{0, 0, 0}, sc);
                dm::OptionsPanel::textScaled(f, pauseW, pauseH, (pauseW - int(t1.size()) * 6 * sc) / 2, y1, t1, dm::Rgb{255, 220, 60}, sc);
                dm::OptionsPanel::textScaled(f, pauseW, pauseH, (pauseW - int(t2.size()) * 6 * sc2) / 2, y1 + 10 * sc, t2, dm::Rgb{255, 255, 255}, sc2);
                video.present();
            }
            SDL_Delay(15);
            continue;
        }
        // the motion of the PC mouse since the last frame (window points) to counts of the Amiga mouse: the
        // picture is scaled by s window points per picture pixel (hires pixel across, half a line down)
        {
            int rx = 0, ry = 0;
            if (mouseHeld) SDL_GetRelativeMouseState(&rx, &ry);
            int ww = 0, wh = 0;
            if (video.window()) SDL_GetWindowSize(video.window(), &ww, &wh);
            const double sc = (ww > 0 && wh > 0) ? std::max(0.25, std::min(double(ww) / viewW, double(wh) / kViewH)) : 1.0;
            if (rx || ry) port0Joystick = false;
            mouseAccX += rx / sc;
            mouseAccY += ry / (2 * sc);
            const int dx = std::clamp(int(mouseAccX), -120, 120), dy = std::clamp(int(mouseAccY), -120, 120);
            mouseAccX -= dx; mouseAccY -= dy;
            if (skinOn) {                            // the menus: the mouse moves our pointer, the game's is put on the gadget
                const double ks = (ww > 0 && wh > 0) ? std::max(0.25, std::min(double(ww) / kWideW, double(wh) / kViewH)) : 1.0;
                if (rx || ry) skinJoy = false;
                skinX = std::clamp(skinX + rx / ks, 0.0, double(kWideW - 1));
                skinY = std::clamp(skinY + ry / ks, 0.0, double(skinBottom));
                // the motion goes on to the game as well: the paddles of the pong follow the mouse as in the original
                // (the game's pointer is put back on the gadget under ours after the frame); not while a button is
                // down, so that a click lands on the gadget. Not on pages without the pong (the leaderboard): there
                // the game draws its pointer into the picture (its sprites are the cars), the page changed at every
                // move and was read again (50-70 ms): the pointer jerked (0.4.9 feedback)
                if (!port0Joystick) {
                    if (effL || mouseR || !skin.hasPong()) m.setPortMouse(0, 0, 0, effL, mouseR);
                    else m.setPortMouse(0, dx, dy, effL, mouseR);
                }
            } else if (!port0Joystick && (dx || dy)) m.setPortMouse(0, dx, dy, effL, mouseR);
        }
        // a picture for each new frame of the game; meanwhile the input above keeps going to the game
        if (m.frameCount() == drawnFrame && !emuEnded) {
            lk.unlock();
            std::unique_lock<std::mutex> wl(frameMx);
            frameCv.wait_for(wl, std::chrono::milliseconds(2));
            continue;
        }
        if (emuEnded) {
            if (emuAborted && !us::osProgramEnded()) fail("The game stopped (see the messages on the console).");
            break;
        }
        drawnFrame = m.frameCount();
        const uint64_t t0 = SDL_GetPerformanceCounter();
        const int speed = emuSpeed;
        bool applyNow = false;                       // a new display mode: set once the machine is given back
        if (disp.changed) { disp.changed = false; applyNow = true; }
        bool racing = false;
        if (const uint32_t a5 = us::game().a5) {
            us::racePlayers(m, a5, race);
            racing = race.render(m, racePx, raceMask, kWideW, kViewLines, kViewLine);
        }
        engineGuard.update(racing);
        us::sound().setRacing(racing);          // read by the next frame of the machine (us/sound.h)
        // HI-RES / SUPER HI-RES: the players' sounds placed where their cars are on the screen (us/sound.h)
        us::sound().setScreen(racing && race.hires, race.camLeft, double(kWideW));
        wasRacingInput = racing;
        {   // diagnostics in last_run.log: when the port starts and stops drawing the race, and why
            static bool wasRacing = false;
            static uint64_t lastLog = 0;
            if (racing != wasRacing || (racing && m.frameCount() - lastLog >= 500)) {
                std::fprintf(stderr, "[race view] frame %llu %s, chipset match %.2f, track lines %.2f, views %d, bands %s\n",
                             (unsigned long long)m.frameCount(), racing ? "on" : "off", race.lastShare, race.lastTrackShare, race.views,
                             race.lastBands.c_str());
                lastLog = m.frameCount();
                wasRacing = racing;
            }
        }
        const int want = racing ? kWideW : kViewW;
        if (want != viewW) viewW = want;
        // SUPER HI-RES: the game's HI-RES drawn by the port with the remastered tracks and cars, the picture q times
        // larger (us/hires.h, us/gpurace.h). LO-RES, SPLIT SCREEN and HI-RES: the game's own pictures (widescreen and
        // split screen drawn by the port). The remastered track is read only for SUPER HI-RES (the display cannot
        // change during a race).
        const bool superRace = racing && race.hires && us::game().superHires;
        if (racing) afterRace = true;
        const us::RemasterTrack* art = nullptr;
        if (superRace && race.trackBmp) art = us::Remaster::instance().track(m, race.trackBmp);
        int q = 1;
        if (superRace && video.window()) {
            int ow = 0, oh = 0;
            if (SDL_Renderer* ren = SDL_GetRenderer(video.window())) SDL_GetRendererOutputSize(ren, &ow, &oh);
            q = us::remasterScale(oh > 0 ? oh : kViewH);
        }
        std::vector<dm::Rgb>* shown = &view;
        static std::vector<dm::Rgb> hiView;
        // the menus (always the 16:9 ones) at the largest whole scale that fits the screen (the 0.4.1 menus were
        // made at the scale rounded up, larger than a 1440p screen: 3048 x 1716 every frame, too slow)
        int qMenu = 1;
        if (video.window()) {
            int ow = 0, oh = 0;
            if (SDL_Renderer* ren = SDL_GetRenderer(video.window())) SDL_GetRendererOutputSize(ren, &ow, &oh);
            // never larger than the screen across either (2032 x 1144 on 1920 x 1200 was drawn by the CPU only to be
            // made smaller by the graphics card: 0.4.8 feedback, menus slow in fullscreen on 1200 lines)
            qMenu = std::clamp(std::min(oh / kViewH, ow / kWideW), 1, 3);
        }
        const bool wasSkin = skinOn;
        skinOn = false;
        {   // the button under the pointer (or chosen by a controller) drawn pressed while it is held (0.4.4 feedback)
            bool fireHeld = false;
            for (int i = 0; i < 4 && i < n; ++i) fireHeld = fireHeld || st[i].fire;
            {   // Return / Enter choose the gadget too: drawn pressed as well (0.5.3 feedback; not while writing a name)
                const Uint8* kb = SDL_GetKeyboardState(nullptr);
                if ((kb[SDL_SCANCODE_RETURN] || kb[SDL_SCANCODE_KP_ENTER]) && !skin.editing() && !(kb[SDL_SCANCODE_LALT] || kb[SDL_SCANCODE_RALT])) {
                    fireHeld = true;
                    if (!mouseL) skinJoy = true;
                }
            }
            skin.setPressed(skinJoy ? fireHeld : (mouseL && !maskL));
        }
        if (racing) {
            if (!race.hires) meltRace(racePx, raceMask, kWideW);
        } else {
            // (the menus draw the original cars themselves, from the vehicles' pictures, melted as a TV)
            copyView(m.framebuffer(), view);      // pages that are not menus: the game's picture
        }
        int lw = viewW, lh = kViewH;
        // the race of SUPER HI-RES by the graphics card when it can (us/gpurace.h): the CPU only makes the layer of
        // the native picture (1016 x 572); otherwise composeRace on the CPU
        // (drawn below, once the machine is given back: here only the game's track is copied, 264 KB)
        bool gpuShown = false;
        if (superRace && art && !gpuFailed && race.trackBmp >= 0x1000 && race.trackBmp + 4 * wm::kTrackPlane <= 0x200000) {
            trackSnap.assign(m.chip() + race.trackBmp, m.chip() + race.trackBmp + 4 * wm::kTrackPlane);
            gpuShown = true; lw = kWideW * q; lh = kViewH * q;
            remHold = 0;
        }
        if (gpuShown) {
        } else if (superRace && art && us::composeRace(m, race, racePx, raceMask, race.second, kWideW, kViewLines, *art, q, hiView, us::CarArt::instance().ready())) {
            shown = &hiView; lw = kWideW * q; lh = kViewH * q;
            remHold = 0;
        } else if (racing && !superRace) {
            raceView(racePx, raceMask, kWideW, racePic, race.second);    // the game's own race picture
            shown = &racePic; lw = kWideW; lh = kViewH;
            remHold = 0;
        } else if (!racing && us::MenuSkin::active(m, us::game().a5) &&
                   [&] { int spx = int(skinX * qMenu), spy = int(skinY * qMenu);
                         // after a race the first page is shown once it is the game's own (until then the race stays:
                         // 0.5.0 feedback, a frame of the original leaderboard)
                         return skin.render(m, us::game().a5, kWideW * qMenu, kViewH * qMenu, spx, spy, hiView, skinJoy) &&
                                (skin.settled() || !afterRace || remHeldW == 0); }()) {
            afterRace = false;
            skinBottom = skin.pointerBottom(kViewH * qMenu) / qMenu;
            if (skinY > skinBottom) skinY = skinBottom;
            shown = &hiView; lw = kWideW * qMenu; lh = kViewH * qMenu;
            skinOn = true;
            remHold = 0;
        } else if (remHeldW > 0 && (remHold < kRemHold || (!racing && us::MenuSkin::active(m, us::game().a5)))) {
            // between two pages, from a menu to a race (the remastered track still being read) and from a race to
            // the leaderboard the game shows frames of its own 4:3 picture (0.4.2 feedback: transitions not clean):
            // the last picture shown stays (the race of LO-RES / HI-RES in racePic, the others in hiView or on the
            // graphics card)
            ++remHold;
            if (heldRace) { shown = &racePic; }
            else {
                if (lastGpu) { lastGpu = false; if (!video.readTarget(hiView) || hiView.size() < size_t(remHeldW) * remHeldH) hiView.assign(size_t(remHeldW) * remHeldH, dm::Rgb{0, 0, 0}); }
                shown = &hiView;
            }
            lw = remHeldW; lh = remHeldH;
            skinOn = wasSkin;
        } else if (remHeldW == 0 && m.frameCount() < 250) {
            hiView.assign(size_t(kWideW) * kViewH, dm::Rgb{0, 0, 0});   // the start: black until the first page
            shown = &hiView; lw = kWideW; lh = kViewH;
        } else if (racing) {                               // SUPER HI-RES without its track (not read): the game's race
            raceView(racePx, raceMask, kWideW, racePic, race.second);
            shown = &racePic; lw = kWideW; lh = kViewH;
        } else {
            remHeldW = 0;                                  // the game's own page (not a menu): not a picture to keep
            lw = kViewW; lh = kViewH;
        }
        if (remHold == 0) {                                // a fresh picture: the one kept for the transitions
            if (gpuShown) { remHeldW = lw; remHeldH = lh; lastGpu = true; heldRace = false; }
            else if (shown == &racePic) { remHeldW = lw; remHeldH = lh; lastGpu = false; heldRace = true; }
            else if (shown == &hiView && (skinOn || racing)) { remHeldW = lw; remHeldH = lh; lastGpu = false; heldRace = false; }
        }
        // the machine is given back to the game: what follows only draws and shows the picture
        const bool newCars = us::CarArt::instance().ready();
        lk.unlock();
        if (applyNow) { applyDisplay(); saveSettings(); }
        if (gpuShown) {
            if (!(video.beginTarget(lw, lh) && gpuRace.draw(video.renderer(), video.epoch(), trackSnap.data(), race, racePx, raceMask, race.second,
                                                          kWideW, kViewLines, *art, q, newCars))) {
                video.endTarget();
                gpuFailed = true;                    // the next picture by the CPU (this one is left out)
                std::fprintf(stderr, "[race view] the graphics card cannot draw the race: drawn by the CPU from now on\n");
                continue;
            }
        }
        const uint64_t tDraw = SDL_GetPerformanceCounter();
        if (!gpuShown) {
            video.resizeLogical(lw, lh);
            std::copy(shown->begin(), shown->begin() + long(size_t(lw) * lh), video.frame().begin());
        }
        emuMs = emuMsAvg;                                                                    // the game (68020 + chipset), its thread
        drawMs = drawMs * 0.9 + 0.1 * double(tDraw - t0) * 1000.0 / double(perfFreq);      // our picture (race, menus)
        frameMs = emuMs + drawMs + showMs;
        if (showInfo) {
            // technical overlay, top left, drawn into the picture (screenshots include it)
            const auto vi = video.info();
            std::vector<std::string> lines;
            lines.push_back("WIDEMARKS " + std::string(WM_VERSION_STRING) + "   ULTIMATE SUPERSKIDMARKS RECOMP " + US_VERSION_STRING);
            char b[200];
            std::snprintf(b, sizeof b, "GAME %d FPS   SHOWN %d FPS   LONGEST WAIT %.0f MS   LEFT OUT %d   SOUND GAPS %d", lastGameFps, lastFps, lastWorstGap, lastSkipped, lastAudioGaps);
            lines.push_back(b);
            std::snprintf(b, sizeof b, "FRAME %.1f MS (GAME %.1f, PICTURE %.1f, SCREEN %.1f)   CPU %.0f%% (%d CORES)   RAM %.0f MB", frameMs, emuMs, drawMs, showMs, procStat.cpu(), wm::ProcStat::cores(), procStat.memMb());
            lines.push_back(b);
            lines.push_back("VIDEO DRIVER " + vi.driver + "   RENDERER " + vi.renderer + (vi.accelerated ? "" : " (SOFTWARE)"));
            lines.push_back("OUTPUT " + std::to_string(vi.outW) + "X" + std::to_string(vi.outH) + " @ " + std::to_string(vi.refresh) + " HZ   VSYNC " + (vi.vsync ? "ON" : "OFF") +
                            "   PICTURE " + std::to_string(lw) + "X" + std::to_string(lh));
            const char* ad = SDL_GetCurrentAudioDriver();
            lines.push_back("AUDIO " + std::string(ad ? ad : "NONE") + " " + std::to_string(have.freq) + " HZ   CPU X" + std::to_string(speed));
            if (racing)
                lines.push_back(std::string("RACE ") + (superRace ? "SUPER HI-RES" : race.hires ? "HI-RES" : race.views > 1 ? "SPLIT SCREEN" : "LO-RES") +
                                (superRace && art ? "   TRACK 4X" : "") + (gpuShown ? "   DRAWN BY THE GRAPHICS CARD" : "") +
                                (superRace && us::CarArt::instance().ready() ? "   NEW CARS" : ""));
            else lines.push_back(skinOn ? "MENU PAGE " + std::to_string(skin.page()) : std::string("GAME PICTURE"));
            for (auto& l : lines) for (auto& ch : l) ch = char(std::toupper(static_cast<unsigned char>(ch)));
            const int sc = std::max(1, lh / 572), lhh = 10 * sc, x0 = 8 * sc, y0 = 8 * sc;
            size_t wmax = 0;
            for (const auto& l : lines) wmax = std::max(wmax, l.size());
            const int bw = int(wmax) * 6 * sc + 8 * sc, bh = int(lines.size()) * lhh + 6 * sc;
            if (gpuShown) {
                // on the graphics card: the panel as a picture with alpha (a quarter of the light under it)
                std::vector<dm::Rgb> pb(size_t(bw) * bh, dm::Rgb{1, 0, 1});
                for (size_t i = 0; i < lines.size(); ++i)
                    dm::OptionsPanel::textScaled(pb, bw, bh, 4 * sc, 4 * sc + int(i) * lhh, lines[i], i == 0 ? dm::Rgb{255, 238, 102} : dm::Rgb{255, 255, 255}, sc);
                std::vector<uint32_t> argb(pb.size());
                for (size_t i = 0; i < pb.size(); ++i) {
                    const dm::Rgb c = pb[i];
                    argb[i] = (c.r == 1 && c.g == 0 && c.b == 1) ? 0xC0000000u : (0xFF000000u | uint32_t(c.r) << 16 | uint32_t(c.g) << 8 | c.b);
                }
                video.drawOnTarget(x0, y0, bw, bh, argb);
            } else {
                auto& f = video.frame();
                for (int y = y0; y < y0 + bh && y < lh; ++y)
                    for (int x = x0; x < x0 + bw && x < lw; ++x) { auto& p = f[size_t(y) * lw + x]; p.r = uint8_t(p.r / 4); p.g = uint8_t(p.g / 4); p.b = uint8_t(p.b / 4); }
                for (size_t i = 0; i < lines.size(); ++i)
                    dm::OptionsPanel::textScaled(f, lw, lh, x0 + 4 * sc, y0 + 4 * sc + int(i) * lhh, lines[i], i == 0 ? dm::Rgb{255, 238, 102} : dm::Rgb{255, 255, 255}, sc);
            }
        }
        if (shotRequested) {
            shotRequested = false;
            std::vector<uint8_t> rgb(size_t(lw) * lh * 3);
            std::vector<dm::Rgb> gpuPic;
            if (gpuShown && !video.readTarget(gpuPic)) gpuPic.assign(size_t(lw) * lh, dm::Rgb{0, 0, 0});
            const std::vector<dm::Rgb>& src = gpuShown ? gpuPic : video.frame();
            for (size_t k = 0; k < size_t(lw) * lh; ++k) { const dm::Rgb c = src[k]; rgb[k * 3] = c.r; rgb[k * 3 + 1] = c.g; rgb[k * 3 + 2] = c.b; }
            fs::path p;
            do { p = wm::dataFolder(exeDir) / ("widemarks_ussm_" + std::to_string(++shotN) + ".png"); } while (fs::exists(p));
            dm::writePng(toUtf8(p), lw, lh, rgb);
        }
        const uint64_t tShow = SDL_GetPerformanceCounter();
        if (gpuShown) video.presentTarget();
        else video.present();
        {
            const uint64_t nowC = SDL_GetPerformanceCounter();
            const double gap = lastShown ? double(nowC - lastShown) * 1000.0 / double(perfFreq) : 0.0;
            worstGap = std::max(worstGap, gap);
            // a picture late by more than two frames: what took the time, in last_run.log (slow computers)
            if (gap > 60 && drawnFrame > 300 && !racePause) {
                auto ms = [&](uint64_t a, uint64_t b) { return double(b - a) * 1000.0 / double(perfFreq); };
                std::fprintf(stderr, "[slow picture] frame %llu: %.0f ms since the last one; this picture %.1f ms, screen %.1f ms; game frame %.1f ms (average); %s%s%s\n",
                             (unsigned long long)drawnFrame, gap, ms(t0, tDraw), ms(tShow, nowC), double(emuMsAvg),
                             superRace ? "super hi-res" : "", racing ? (gpuShown ? " race (graphics card)" : " race") : "",
                             skinOn ? (" menu page " + std::to_string(skin.page())).c_str() : "");
            }
            lastShown = nowC;
        }
        showMs = showMs * 0.9 + 0.1 * double(SDL_GetPerformanceCounter() - tShow) * 1000.0 / double(perfFreq);
        ++fpsFrames;
        if (const uint64_t now = SDL_GetTicks64(); now - fpsStart >= 1000) {
            const int fps = int((fpsFrames * 1000 + (now - fpsStart) / 2) / (now - fpsStart));
            video.setTitle(title + " - " + std::to_string(fps) + " fps");
            lastFps = fps;
            const int games = emuFrames.exchange(0);
            lastGameFps = int((games * 1000 + int(now - fpsStart) / 2) / int(now - fpsStart));
            lastSkipped = std::max(0, games - fpsFrames); lastAudioGaps = emuGaps.exchange(0); lastWorstGap = worstGap;
            worstGap = 0;
            procStat.update();
            fpsStart = now;
            fpsFrames = 0;
        }
        if (testing && long(drawnFrame) >= testFrames) running = false;
    }
    emuRun = false;
    if (emuThread.joinable()) emuThread.join();
    saveSettings();
    holdMouse(false);
    SDL_ShowCursor(SDL_ENABLE);
    if (audio) SDL_CloseAudioDevice(audio);
    video.shutdown();
    SDL_Quit();
    return 0;
}

// ------------------------------------------------------------------ the entry of Ultimate Super Skidmarks in WideMarks
namespace {

wm::GameState gameState(const std::string& appDir, std::string& why) {
    us::Installer inst(appDir, toUtf8(wm::gameFolder(toPath(appDir), "ussm")));
    const auto st = inst.check(why);
    return st == us::Installer::State::Ready ? wm::GameState::Ready
         : st == us::Installer::State::NeedsBuild ? wm::GameState::NeedsBuild : wm::GameState::NeedsGameFiles;
}

bool importFiles(const std::string& appDir, const std::string& folder, std::string& err) {
    us::Installer inst(appDir, toUtf8(wm::gameFolder(toPath(appDir), "ussm")));
    return inst.importGameFiles(folder, err);
}

} // namespace

namespace us {
const wm::GameEntry& gameEntry() {
    static const wm::GameEntry e{
        "ussm", "Ultimate Super Skidmarks",
        "your own copy of Ultimate Super Skidmarks: an image of the CD32 disc (CHD, ISO or BIN/CUE: choose the folder it "
        "is in), the folder SuperSkidmarks+ of the CD, or the data folder of the WHDLoad install (SuperSkidmarks+CD)",
        true, gameState, importFiles, runGame, US_VERSION_STRING,
        "REQUIRED - your own copy of Ultimate Super Skidmarks (Acid Software / Guildhall, CD, 1997, the game on it is "
        "Super Skidmarks+), in one of these forms:\n"
        "  * an image of the CD32 disc: CHD, ISO or BIN/CUE (choose the folder the image is in)\n"
        "  * the folder SuperSkidmarks+ of the CD (skid2cd, Gfx, Sfx, Vehicles, track)\n"
        "  * the data folder of the WHDLoad install SuperSkidmarks+CD\n"
        "Not supported: Super Skidmarks on floppy disks (AGA or ECS), the Farmyard Edition and other releases.",
        "Choose the folder with your Ultimate Super Skidmarks CD32 image (CHD, ISO, BIN/CUE),\n"
        "the SuperSkidmarks+ folder of the CD or the WHDLoad data folder."};
    return e;
}
} // namespace us

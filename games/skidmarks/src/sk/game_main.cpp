// SkidMarks Recomp: Skidmarks (Acid Software, 1993, AGA version 1.06) as a native program for Windows and Linux.
// The 68000 code of the game is not emulated: it is statically recompiled to C++ at build time from the user's
// own copy (tools/recomp) and linked here; AmigaOS is replaced by C++ (sk/amios.cpp); the custom chips (display,
// blitter, sound) are still the Framework chipset model, to be replaced step by step by a native renderer.
// The picture is 16:9 (1920 x 1080 inside, scaled to the window or screen): the race is drawn by the native renderer
// (sk/render.cpp), which shows the track across the whole width; menus and the other pages are still the Amiga
// picture, centred.
// WideMarks contains no part of the original game. At the first start it copies the player's own Skidmarks files (the
// WHDLoad "data" folder or the five ADF disk images) into games/skidmarks/gamedata in the WideMarks folder, translates
// the game code and compiles it on this computer (sk/build.h). Later starts check what was made and play.
// The game has no main() of its own: WideMarks runs it in a process of its own (widemarks --game skidmarks, also
// from the menu of WideMarks, app/main.cpp), through the entry at the end of this file. The window, the main loop
// and the first start of Skidmarks are here; the settings are the [skidmarks] section of widemarks.ini.
//
// Everything is set in the main menu (sk/mainmenu.cpp), which takes the place of the title page of the original:
// human players and their controllers, display, volumes, quit. There is no other options panel: every key,
// Escape included, goes to the game.
//   menus                     only the controller of player 1 (the port's menu and the pages of the game);
//                             A / fire = choose, B / brake = back; with the keyboard also Enter / Space and Escape
//   in the game               the keys of the original (Escape = leave the race, F10 = race again, ...)
//   keyboard as a controller  arrow keys, Right Ctrl = fire (accelerate), Right Shift = brake (back in the menus);
//                             these keys are never keys of the game
//   P / Start (controller)    pause the race, and resume it
//   Insert                    technical overlay (frames per second, video and audio drivers, ...), off at start
//   F12                       screenshot (PNG next to the executable)
// Options (after --game skidmarks): --data <folder> (the Skidmarks files for the first start)  --fullscreen
//   --test-frames N (run N frames and quit)  --benchmark
// SPDX-License-Identifier: GPL-3.0-or-later
#include "amiga/machine.h"
#include "input/pads.h"
#include "sk/amios.h"
#include "sk/build.h"
#include "os/paths.h"
#include "sk/music.h"
#include "sk/sound.h"
#include "sk/files.h"
#include "sk/game.h"
#include "sk/mainmenu.h"
#include "sk/options.h"
#include "build/trackpool.h"
#include "sk/remaster.h"
#include "sk/carmodels.h"
#include "sk/menuart.h"
#include "sk/menugfx.h"
#include "sk/render.h"
#include "sk/view.h"
#include "input/keymap.h"
#include "platform/folder_dialog.h"
#include "platform/png_write.h"
#include "os/settings.h"
#include "os/game_entry.h"
#include "platform/video.h"
#include "ui/options_panel.h"
#include "ui/launcher_page.h"
#include "os/first_boot.h"
#include "os/prepare.h"
#include "ui/trackask.h"
#include "ui/launcher_art.h"
#include "sk/trackart.h"
#include "sk_version.h"
#include "version.h"
#include <SDL.h>
#include <algorithm>
#include <fstream>
#include <cmath>
#include <atomic>
#include <cctype>
#include <mutex>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {
using sk::kViewW; using sk::kViewH;
int kOutW = 1920, kOutH = 1080;                  // the picture of the game (smaller desktops: their height, see main)

std::string toUtf8(const fs::path& p) {
    const auto u = p.u8string();
    return std::string(u.begin(), u.end());
}
fs::path toPath(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

// Amiga key for a PC key: the common table, plus the keys it leaves out because the other ports use them as
// commands (here Escape and F7-F10 are keys of the game: Escape leaves a race, F10 runs it again)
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

void fail(const std::string& msg) {
    std::fprintf(stderr, "%s\n", msg.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "WideMarks", msg.c_str(), nullptr);
}

// The first start (or the first after an update): the game code is made on this computer while a progress page is
// shown. The work runs in its own thread; the window stays responsive (it cannot be cancelled half-way).
bool firstStart(dm::Video& video, sk::Installer& installer, std::string& err, bool backToLauncher) {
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
        while (SDL_PollEvent(&ev)) {}                    // keep the window alive (closing waits for the end of the work)
        ask.poll(video.window(), "Skidmarks");
        std::string t; double f;
        { std::lock_guard<std::mutex> l(mx); t = text; f = fraction; }
        wm::page::firstStart(video.frame(), std::string("WIDEMARKS ") + WM_VERSION_STRING + " LAUNCHER", "Skidmarks", SK_VERSION_STRING, t, f,
                             (unsigned long)tick, "The remastered tracks use the graphics card and may take a few minutes", backToLauncher);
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

namespace sk { const wm::GameEntry& gameEntry(); }

static int runGame(const wm::GameArgs& ga) {
    sk::useMachine();
    std::string dataDir;
    bool fullscreen = false;
    long testFrames = -1;
    bool benchmark = false;        // --benchmark: 20 s of race in each graphics mode, results in benchmark.txt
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
        else if (a == "--benchmark") benchmark = true;
    }
    const bool testing = testFrames >= 0;

    dm::Video::hints();                              // before SDL_Init: real pixels with Windows display scaling
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) { std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) std::fprintf(stderr, "no audio: %s\n", SDL_GetError());
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) std::fprintf(stderr, "no game controllers: %s\n", SDL_GetError());

    const fs::path exeDir = ga.appDir;
    // first_boot=1 in [skidmarks] of widemarks.ini: the game is prepared again (os/first_boot.h)
    if (!testing && wm::takeFirstBootFlag(exeDir, "skidmarks")) std::fprintf(stderr, "launcher: first_boot=1, the game is prepared again\n");
    wm::Settings settings;
    if (!testing && !settings.load(toUtf8(wm::dataFolder(exeDir) / "widemarks.ini"), "skidmarks"))
        settings.importFlat(toUtf8(exeDir / "gripmarks.ini"));       // unpacked over Gripmarks: its settings

    // the first start: WideMarks contains no part of Skidmarks. The player's own copy is copied into the folder of the
    // game and the game code is made on this computer (sk/build.h); later starts only check it.
    const fs::path gameDir = wm::gameFolder(exeDir, "skidmarks"), assetDir = wm::assetFolder(exeDir, "skidmarks");
    sk::Installer installer(toUtf8(exeDir), toUtf8(gameDir));
    wm::page::useFont(exeDir);                       // the pages of WideMarks: topaz 8 of a game, if any
    std::string why, err;
    auto state = installer.check(why);
    // unpacked over an install of Gripmarks: its game files and remastered tracks are copied into games/skidmarks
    if (state == sk::Installer::State::NeedsGameFiles && installer.takeOverGripmarks(toUtf8(exeDir), false, err)) {
        std::fprintf(stderr, "launcher: %s\n", err.c_str());
        state = installer.check(why);
    }
    err.clear();
    std::fprintf(stderr, "launcher: %s\n", why.c_str());
    if (state == sk::Installer::State::NeedsGameFiles && !dataDir.empty()) {
        if (!installer.importGameFiles(toUtf8(toPath(dataDir)), err)) { fail(err); SDL_Quit(); return 1; }
        state = installer.check(why);
    }
    // the first start shown by the launcher in its own window (2026-11-29): no window here, the progress in a file
    if (prepare) {
        const fs::path pf = wm::prepareFile(exeDir, "skidmarks");
        if (state == sk::Installer::State::NeedsGameFiles) {
            wm::writeProgress(pf, 0, "The game files are missing: " + why, true);
            SDL_Quit(); return 2;
        }
        if (state == sk::Installer::State::NeedsBuild) {
            wm::writeProgress(pf, 0, "Starting");
            std::mutex pm;                           // (the steps may be told from more than one thread)
            // the question of the remastered tracks to the launcher's requester (os/prepare.h)
            const fs::path af = wm::answerFile(exeDir, "skidmarks");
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
        if (!sk::makeLauncherPicture(toUtf8(exeDir), e)) std::fprintf(stderr, "launcher picture: %s\n", e.c_str());
        wm::writeProgress(pf, 1, "Ready");
        SDL_Quit();
        return wm::kExitPrepared;
    }
    for (std::string problem; state == sk::Installer::State::NeedsGameFiles;) {
        if (testing || !dm::folderDialogAvailable()) { fail("WideMarks needs your own copy of Skidmarks AGA 1.06: start it with --data <folder>"); SDL_Quit(); return 1; }
        const SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Choose folder..."},
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"}};
        const std::string text = (problem.empty() ? std::string() : problem + "\n\n") + wm::requirementsText(sk::gameEntry()) +
            "\n\nChoose the folder with your Skidmarks files?";
        const SDL_MessageBoxData box{SDL_MESSAGEBOX_INFORMATION | SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT, nullptr, "WideMarks - first start",
                                     text.c_str(), 2, buttons, nullptr};
        int choice = 0;
        if (SDL_ShowMessageBox(&box, &choice) != 0 || choice != 1) { SDL_Quit(); return 1; }
        std::string chosen;
        if (!dm::chooseFolder("Choose the folder with your Skidmarks files", toUtf8(exeDir), chosen)) continue;
        if (!installer.importGameFiles(chosen, err)) { problem = err; continue; }
        state = installer.check(why);
    }

    // settings
    sk::MenuSettings ms;
    auto num = [&](const char* key, int def, int lo, int hi) { return std::clamp(std::atoi(settings.get(key, std::to_string(def)).c_str()), lo, hi); };
    ms.players = num("players", 1, 1, sk::kMaxPlayers);
    ms.trackSet = settings.get("track_set", settings.get("track_disk", "1")) == "2" ? 1 : 0;
    ms.music = num("music", 100, 0, 100) / 10 * 10;
    ms.sfx = num("sfx", 100, 0, 100) / 10 * 10;
    const std::string disp = fullscreen ? "borderless" : settings.get("display", "borderless");
    ms.display = disp == "window" ? 0 : 1;          // fullscreen and the old borderless: FULLSCREEN (0.9.0)
    sk::options().trackSet = ms.trackSet;
    // RACE VIEW (0.9.0, as Ultimate SuperSkidMarks Recomp; REMASTERED MODE and End are gone): lores (SPLIT SCREEN
    // with 2-4 players) / hires / superhires. The menus are always the 16:9 ones.
    {
        const std::string rv = settings.get("race_view", "lores");
        ms.raceView = rv == "superhires" ? 2 : rv == "hires" ? 1 : 0;
    }
    // the views of the race: 1 player = the whole 16:9 picture; 2 players = two halves of 8:9 side by side; 3 and 4
    // players = four quarters of 16:9 (with 3 one stays empty). No black areas, nothing stretched.

    // controllers: the saved choice of each player if that device is connected, otherwise the first free one
    wm::Pads pads;
    std::string padId[sk::kMaxPlayers];
    for (int p = 0; p < sk::kMaxPlayers; ++p) padId[p] = settings.get("pad" + std::to_string(p + 1));
    auto refreshDevices = [&] {
        ms.devices = pads.names();
        for (int p = 0; p < sk::kMaxPlayers; ++p) {
            const int d = pads.find(padId[p]);
            ms.controller[p] = d >= 0 ? d : (p < pads.count() ? p : pads.keyboard());
        }
        sk::MainMenu::assignDevices(ms);
    };
    auto rememberDevices = [&] { for (int p = 0; p < sk::kMaxPlayers; ++p) padId[p] = pads.id(ms.controller[p]); };
    refreshDevices();
    rememberDevices();

    // The picture is drawn at 1920 x 1080 and scaled to the screen by the graphics card; on a desktop less than 1080
    // lines high it is drawn at the desktop's height (16:9), so a small laptop screen does not cost a full HD picture.
    {
        SDL_DisplayMode dmode{};
        if (SDL_GetDesktopDisplayMode(0, &dmode) == 0 && dmode.h >= 480 && dmode.h < 1080) {
            kOutH = dmode.h & ~1;
            kOutW = (kOutH * 16 / 9 + 1) & ~1;
        }
    }
    dm::Video video;
    // the title bar names the game and its own version (WideMarks has a version of its own)
    const std::string title = std::string("SkidMarks Recomp ver. ") + SK_VERSION_STRING + " (WideMarks " + WM_VERSION_STRING + ")";
    if (!video.init(title.c_str(), kOutW, kOutH, 1)) { fail(std::string("video: ") + SDL_GetError()); SDL_Quit(); return 1; }
    video.setCrt(false);
    video.setMode(dm::Video::Mode::Fill);
    video.setGpuScale(true);                         // the 1920 x 1080 picture scaled by the graphics card
    // the first start page stays in a window of fixed size, like the launcher (decision of the user, 2026-11-22);
    // the display mode of the game is applied after it (applyVideo below)
    const bool built = state == sk::Installer::State::NeedsBuild;
    if (state == sk::Installer::State::NeedsBuild) {
        if (video.window()) SDL_SetWindowResizable(video.window(), SDL_FALSE);
        if (!firstStart(video, installer, err, fromLauncher)) {
            fail("WideMarks could not prepare the game on this computer:\n\n" + err + "\n\nDetails: " + installer.logPath());
            video.shutdown(); SDL_Quit(); return 1;
        }
        if (video.window()) SDL_SetWindowResizable(video.window(), SDL_TRUE);
    }
    // the picture of the button in the launcher, made from the player's files after a first start or when missing
    if (!testing && (built || !fs::is_regular_file(wm::art::tileFile(exeDir, "skidmarks")))) {
        std::string e;
        if (!sk::makeLauncherPicture(toUtf8(exeDir), e)) std::fprintf(stderr, "launcher picture: %s\n", e.c_str());
    }
    // started by the launcher: after its first start the game does not start, the launcher comes back with it ready
    if (built && fromLauncher) { video.shutdown(); SDL_Quit(); return wm::kExitPrepared; }
    // remastered graphics (after the first start, which makes the tracks): our car sheets (shipped in assets) and the tracks the first start made from the player's files
    // the 4x tracks of SUPER HI-RES (the shared pool); its car models: sk/carmodels.h
    sk::Remaster::instance().setFolder(wm::trackPoolDir(toUtf8(exeDir)));
    if (sk::Files::instance().ready()) sk::CarModels::instance().setDir(toUtf8(assetDir / "cars"));
    sk::MenuArt::instance().setTracksDir(wm::trackPoolDir(toUtf8(exeDir)));
    {
        // the menus in 16:9 (REMASTERED MODE ON): logos, titles and font read from the player's files (a fraction
        // of a second); the large pictures of SELECT CAR from our car models
        std::string note;
        auto& mg = sk::MenuGfx::instance();
        const std::string b = settings.get("menu_bands", "dark");
        mg.bands = b == "grid" ? 0 : b == "black" ? 2 : 1;
        mg.style = sk::MenuGfx::styleFromName(settings.get("menu_style", "classic"));
        if (sk::Files::instance().ready() && !mg.prepare(note)) std::fprintf(stderr, "remastered menus: %s\n", note.c_str());
    }
    {
        const auto& rm = sk::Remaster::instance();
        const bool carsThere = sk::CarModels::instance().available();
        // roadmap 10: SUPER HI-RES only with every remastered track (install.ini tracks=done); a race view saved as
        // SUPER HI-RES becomes HI-RES
        ms.superHiresOffered = installer.tracksRemastered() && rm.tracksAvailable();
        if (!ms.superHiresOffered && ms.raceView == 2) ms.raceView = 1;
        if (!ms.superHiresOffered)
            std::fprintf(stderr, "remastered tracks: %s (SUPER HI-RES not offered)\n", installer.tracksState().c_str());
        if (ms.superHiresOffered && !carsThere) ms.remasterNote = "SUPER HI-RES CAR MODELS NOT FOUND (ASSETS FOLDER MISSING): ORIGINAL CARS";
    }

    if (!installer.loadGameCode(err)) {
        fail("The game code cannot be loaded: " + err + "\n\nDelete games/skidmarks/install.ini in the WideMarks folder to prepare the game again.");
        video.shutdown(); SDL_Quit(); return 1;
    }
    // RESOLUTION (as Ultimate SuperSkidMarks Recomp): in a window three 16:9 sizes, small 1280 x 720, medium
    // 1600 x 900, large 1920 x 1080, only those smaller than the desktop; fullscreen and the borderless window
    // always use the desktop resolution (the button shows DESKTOP and is not offered).
    auto resName = [](const std::pair<int, int>& r) { return std::to_string(r.first) + "x" + std::to_string(r.second); };
    std::string wantRes[2] = {settings.get("window_size"), settings.get("resolution")};      // window, fullscreen
    int listFor = -1;
    auto buildResolutions = [&] {
        int dw = 0, dh = 0;
        video.desktopSize(dw, dh);
        if (dw <= 0 || dh <= 0) { dw = kOutW; dh = kOutH; }
        ms.resolutions.clear();
        if (ms.display == 0) {
            static const int kHeights[] = {720, 900, 1080};
            for (const int hh : kHeights) if (hh * 16 / 9 < dw && hh < dh) ms.resolutions.push_back({hh * 16 / 9, hh});
            if (ms.resolutions.empty()) ms.resolutions.push_back({dw / 2, dh / 2});
        } else ms.resolutions.push_back({dw, dh});
        listFor = ms.display;
        ms.resolution = ms.display == 0 ? std::min(1, int(ms.resolutions.size()) - 1) : 0;   // default window: the medium one
        if (ms.display == 0)
            for (size_t i = 0; i < ms.resolutions.size(); ++i) if (resName(ms.resolutions[i]) == wantRes[ms.display]) ms.resolution = int(i);
    };
    buildResolutions();
    auto applyVideo = [&] {
        const auto r = ms.resolutions.empty() ? std::make_pair(kViewW, kViewH) : ms.resolutions[size_t(ms.resolution)];
        // FULLSCREEN is a borderless window over the desktop (0.9.0, as Ultimate SuperSkidMarks Recomp): no change of
        // the display's mode, Alt+Tab at once
        video.setDisplay(ms.display == 0 ? dm::Video::Display::Window : dm::Video::Display::Borderless, r.first, r.second);
    };
    applyVideo();
    auto saveSettings = [&] {
        if (testing) return;
        settings.set("players", std::to_string(ms.players));
        for (int p = 0; p < sk::kMaxPlayers; ++p) settings.set("pad" + std::to_string(p + 1), padId[p]);
        settings.set("track_set", ms.trackSet ? "2" : "1");
        settings.set("music", std::to_string(ms.music));
        settings.set("sfx", std::to_string(ms.sfx));
        settings.set("race_view", ms.raceView == 2 ? "superhires" : ms.raceView == 1 ? "hires" : "lores");
        settings.set("menu_bands", sk::MenuGfx::bandName(sk::MenuGfx::instance().bands));
        settings.set("menu_style", sk::MenuGfx::styleName(sk::MenuGfx::instance().style));
        settings.set("display", ms.display == 0 ? "window" : "fullscreen");
        settings.set("window_size", wantRes[0]);
        if (!wantRes[1].empty()) settings.set("resolution", wantRes[1]);
        settings.save();
    };

    amiga::Machine machine;
    amiga::Machine& m = machine;
    m.log = [](const std::string& s) { std::fprintf(stderr, "[skidmarks] %s\n", s.c_str()); };
    auto applyVolume = [&] { m.setGroupGain(0, ms.sfx * 256 / 100); m.setGroupGain(1, ms.music * 256 / 100); };
    applyVolume();
    if (!m.boot(err)) { fail(err); SDL_Quit(); return 1; }

    SDL_AudioSpec want{}, have{};
    want.freq = 48000; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024;
    const SDL_AudioDeviceID audio = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (audio) { m.setAudioRate(have.freq); SDL_PauseAudioDevice(audio, 0); }
    const uint32_t bytesPerFrame = uint32_t(have.freq ? have.freq : 48000) / 50 * 4;
    int audioAhead = 3;                              // frames of sound queued ahead (grows on a slow computer)
    bool audioStarted = false;
    uint64_t raceLoops = 0;

    sk::MainMenu menu;
    sk::Renderer renderer;
    std::vector<dm::Rgb> amigaView;                  // the Amiga picture (menus, pages), 640 x 560
    bool running = true, shotRequested = false, menuWasOn = false;
    bool inRace = false, paused = false;             // the race is on the screen (native picture); stopped with P
    // the race view of the menu: LO-RES / SPLIT SCREEN = the views of the game (original graphics), HI-RES = the whole
    // track (original graphics), SUPER HI-RES = the whole track with the 4x picture and the new car models
    auto applyRaceView = [&](int view) {
        renderer.wholeTrack = view >= 1;
        renderer.remastered = view == 2;
    };
    applyRaceView(ms.raceView);
    renderer.splitVertical = true;
    renderer.splitShape = 0;
    bool showInfo = benchmark;                       // Insert: technical overlay (on with --benchmark)
    int lastFps = 0;
    double renderMs = 0;
    bool amigaKeyDown[0x80] = {};
    bool backHeld = false, escSent = false;          // second button on a page of the game = Esc
    // the race over (the cars drive to their places): button 2 of player 1 = Esc (the standings), button 3 = F10
    // (the race again), as the keys of the original (request of the user, 2026-11-30); only a new press
    struct EndKey { int key; bool held = false, sent = false; };
    EndKey endEsc{0x45}, endF10{0x59};
    bool fireHeld[2] = {false, false};
    int racePlayers = 1;                             // human players of the race started from the menu
    // The mouse in the menus (0.9.0, as Ultimate SuperSkidMarks Recomp): the PC's pointer drawn as the arrow of
    // Ultimate, only on the main menu, SELECT CAR and GAME OPTIONS (gone from the loading of a track); hidden again
    // as soon as the keyboard or a controller is used in a menu. Main menu: the entry under the pointer is chosen,
    // left button = choose / next value, right button = previous value. Pages of the game (SELECT CAR, GAME
    // OPTIONS): the game moves between its entries with the stick, so the port moves it up or down to the entry
    // under the pointer; left button = fire there (SELECT CAR: the next car; OK: done), right button = the stick to
    // the right on a car (its colour) / to the left on an option (previous value), elsewhere back (Esc).
    int mouseX = -1, mouseY = -1;
    bool mouseOn = false;                            // the pointer is shown (the mouse moved since the last key)
    auto lastPage = sk::MenuGfx::Page::None;         // the page drawn in the last picture
    int seekItem = -1;                               // pages of the game: the entry under the pointer
    enum class PageAct { None, Fire, Right, Left, Back } pageAct = PageAct::None;
    int pulse = 0, pulseGap = 0;                     // frames of the stick movement / fire being given, then of rest
    bool pulseUp = false, pulseDown = false, pulseLeft = false, pulseRight = false, pulseFire = false, pulseEsc = false;
    SDL_ShowCursor(SDL_DISABLE);                     // the game draws the pointer
    auto releaseKeys = [&] {
        for (int k = 0; k < 0x80; ++k) if (amigaKeyDown[k]) { amigaKeyDown[k] = false; m.keyEvent(uint8_t(k), false); }
    };
    auto menuKey = [&](sk::MainMenu::Key k) {
        using A = sk::MainMenu::Action;
        switch (menu.key(k, ms)) {
            case A::Start:
                sk::options().trackSet = ms.trackSet;
                sk::game().request = ms.players >= 2 ? sk::Game::Request::Start2 : sk::Game::Request::Start1;
                // 3 and 4 players: a 2UP race of the game, cars 2 and 3 driven by the port (game.h), four views
                racePlayers = ms.players;
                break;
            case A::SelectCar: sk::game().request = sk::Game::Request::SelectCar; break;
            case A::Options: sk::game().request = sk::Game::Request::Options; break;
            case A::Quit: running = false; break;
            case A::Video:
                if (ms.display != listFor) buildResolutions();                                  // another display mode: its own list
                else if (ms.display == 0 && !ms.resolutions.empty()) wantRes[ms.display] = resName(ms.resolutions[size_t(ms.resolution)]);
                applyVideo();
                break;
            case A::Audio: applyVolume(); break;
            case A::Input: rememberDevices(); break;
            case A::Tracks: sk::options().trackSet = ms.trackSet; break;
            case A::RaceView: applyRaceView(ms.raceView); break;
            default: return;
        }
        saveSettings();
    };
    // sticks and hats in the menus: one step when the direction is first held
    int stickDir[2] = {0, 0};
    auto stick = [&](int axis, int value) {
        const int dir = value < -20000 ? -1 : value > 20000 ? 1 : (value > -12000 && value < 12000 ? 0 : stickDir[axis]);
        if (dir == stickDir[axis]) return;
        stickDir[axis] = dir;
        if (dir) menuKey(axis == 0 ? (dir < 0 ? sk::MainMenu::Key::Left : sk::MainMenu::Key::Right) : (dir < 0 ? sk::MainMenu::Key::Up : sk::MainMenu::Key::Down));
    };

    // the menus answer only the controller of player 1 (a joystick or controller event: its device)
    auto fromPlayer1 = [&](SDL_JoystickID which) { const int d = pads.deviceOf(which); return d >= 0 && d == ms.controller[0]; };

    int boost = 64;                                  // CPU speed while the game loads: adapted to this computer
    uint64_t nextTick = SDL_GetPerformanceCounter();
    // P (or Start on a controller) during a race: the game stops where it is, the picture stays, darker, with
    // "PAUSED" over it; the same key resumes. Nothing of the game runs meanwhile, sound included.
    auto togglePause = [&] {
        if (!paused && !inRace) return;
        paused = !paused;
        if (paused) {
            using P = dm::OptionsPanel;
            auto& f = video.frame();
            P::darken(f);
            const dm::Rgb white{255, 255, 255}, yellow{255, 238, 102}, black{0, 0, 0};
            const int s1 = 14, s2 = 4, w1 = 6 * 6 * s1, w2 = 17 * 6 * s2, y1 = kOutH / 2 - 8 * s1 / 2 - 30;
            P::textScaled(f, kOutW, kOutH, (kOutW - w1) / 2 + s1 / 2, y1 + s1 / 2, "PAUSED", black, s1);
            P::textScaled(f, kOutW, kOutH, (kOutW - w1) / 2, y1, "PAUSED", yellow, s1);
            P::textScaled(f, kOutW, kOutH, (kOutW - w2) / 2 + s2 / 2, y1 + 8 * s1 + 30 + s2 / 2, "PRESS P TO RESUME", black, s2);
            P::textScaled(f, kOutW, kOutH, (kOutW - w2) / 2, y1 + 8 * s1 + 30, "PRESS P TO RESUME", white, s2);
            if (audio) SDL_ClearQueuedAudio(audio);
        } else nextTick = SDL_GetPerformanceCounter();
    };
    const uint64_t perfFreq = SDL_GetPerformanceFrequency(), perFrame = perfFreq / 50;
    const bool vsyncOn = video.info().vsync;         // without vsync the picture is drawn once per frame of the game
    int displayHz = std::max(50, video.info().refresh);
    int smoothDiv = 0;
    std::vector<dm::Rgb> raceFrame;                  // the race is drawn here, then swapped into the picture
    uint64_t pendingSince = 0;
    // widemarks.ini, smooth_motion = auto (default) / off: off = always one picture per frame of the game (50 fps)
    const bool smoothAllowed = settings.get("smooth_motion", "auto") != "off";
    settings.set("smooth_motion", smoothAllowed ? "auto" : "off");
    struct { int phase = 0, pics = 0, late = 0; uint64_t start = 0, last = 0; double sum = 0, max = 0; std::string text; } bench;                               // smooth motion: a picture every smoothDiv refreshes (0 = off)
    uint64_t refreshCount = 0;
    double pictureClock = 0;
    uint64_t clockPerf = SDL_GetPerformanceCounter();
    int shotN = 0;
    uint64_t fpsStart = SDL_GetTicks64();
    int fpsFrames = 0;
    while (running) {
        const bool menuOn = sk::onTitleMenu(m);
        menu.now = double(SDL_GetTicks64()) / 1000.0;
        if (menuOn && !menuWasOn) { releaseKeys(); refreshDevices(); buildResolutions(); }
        menuWasOn = menuOn;
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (pads.handleEvent(ev)) { refreshDevices(); rememberDevices(); }
            switch (ev.type) {
                case SDL_QUIT: running = false; break;
                case SDL_MOUSEMOTION:
                    mouseX = ev.motion.x; mouseY = ev.motion.y; mouseOn = true;
                    if (menuOn && lastPage == sk::MenuGfx::Page::Title && (menu.confirmQuit || menu.confirmStart)) {
                        // the pop-up: YES or NO under the pointer is the choice
                        const int b = sk::MenuGfx::confirmButtonAt(menu, kOutW, kOutH, mouseX, mouseY);
                        if (b >= 0) menu.quitYes = b == 0;
                    } else if (menuOn && lastPage == sk::MenuGfx::Page::Title) {
                        const int row = sk::MenuGfx::instance().mainRowAt(menu, ms, kOutW, kOutH, mouseX, mouseY);
                        if (row >= 0 && menu.enabled(row, ms)) menu.focus = row;
                    } else if (!menuOn && (lastPage == sk::MenuGfx::Page::Car || lastPage == sk::MenuGfx::Page::Options)) {
                        seekItem = sk::MenuGfx::pageItemAt(lastPage, kOutW, kOutH, mouseX, mouseY);
                    }
                    break;
                case SDL_MOUSEBUTTONDOWN: {
                    mouseX = ev.button.x; mouseY = ev.button.y; mouseOn = true;
                    const bool left = ev.button.button == SDL_BUTTON_LEFT, right = ev.button.button == SDL_BUTTON_RIGHT;
                    if (!left && !right) break;
                    using K = sk::MainMenu::Key;
                    if (menuOn && lastPage == sk::MenuGfx::Page::Title) {
                        if (menu.confirmQuit || menu.confirmStart) {
                            // the pop-up (QUIT GAME? / START ANYWAY?): left button on YES or NO = that answer,
                            // right button = NO (as Esc); elsewhere nothing
                            if (right) { menuKey(K::Back); break; }
                            const int b = sk::MenuGfx::confirmButtonAt(menu, kOutW, kOutH, mouseX, mouseY);
                            if (b >= 0) { menu.quitYes = b == 0; menuKey(K::Accept); }
                            break;
                        }
                        const int row = sk::MenuGfx::instance().mainRowAt(menu, ms, kOutW, kOutH, mouseX, mouseY);
                        if (row < 0 || !menu.enabled(row, ms)) break;
                        menu.focus = row;
                        const bool action = menu.rows(ms)[size_t(row)].action;
                        if (left) menuKey(action ? K::Accept : K::Right);
                        else if (!action) menuKey(K::Left);
                    } else if (!menuOn && (lastPage == sk::MenuGfx::Page::Car || lastPage == sk::MenuGfx::Page::Options)) {
                        seekItem = sk::MenuGfx::pageItemAt(lastPage, kOutW, kOutH, mouseX, mouseY);
                        if (seekItem < 0) pageAct = right ? PageAct::Back : PageAct::None;
                        else if (left) pageAct = PageAct::Fire;
                        else pageAct = seekItem == 4 ? PageAct::Back : lastPage == sk::MenuGfx::Page::Car ? PageAct::Right : PageAct::Left;
                        if (left && seekItem >= 0 && seekItem < 4 && lastPage == sk::MenuGfx::Page::Options) pageAct = PageAct::Right;
                    }
                    break;
                }
                case SDL_CONTROLLERBUTTONDOWN: {
                    mouseOn = false;
                    if (!menuOn) { if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_START) togglePause(); break; }
                    if (!fromPlayer1(ev.cbutton.which)) break;
                    using K = sk::MainMenu::Key;
                    switch (ev.cbutton.button) {
                        case SDL_CONTROLLER_BUTTON_DPAD_UP: menuKey(K::Up); break;
                        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: menuKey(K::Down); break;
                        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: menuKey(K::Left); break;
                        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: menuKey(K::Right); break;
                        case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_START: menuKey(K::Accept); break;
                        case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_BACK: menuKey(K::Back); break;
                        default: break;
                    }
                    break;
                }
                case SDL_CONTROLLERAXISMOTION:
                    if (!menuOn || !fromPlayer1(ev.caxis.which)) break;
                    if (ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX) stick(0, ev.caxis.value);
                    else if (ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) stick(1, ev.caxis.value);
                    break;
                // plain joysticks (game controllers send the events above)
                case SDL_JOYAXISMOTION:
                    if (menuOn && !SDL_GameControllerFromInstanceID(ev.jaxis.which) && fromPlayer1(ev.jaxis.which) && ev.jaxis.axis < 2) stick(ev.jaxis.axis, ev.jaxis.value);
                    break;
                case SDL_JOYHATMOTION:
                    if (menuOn && !SDL_GameControllerFromInstanceID(ev.jhat.which) && fromPlayer1(ev.jhat.which)) {
                        using K = sk::MainMenu::Key;
                        if (ev.jhat.value & SDL_HAT_UP) menuKey(K::Up); else if (ev.jhat.value & SDL_HAT_DOWN) menuKey(K::Down);
                        else if (ev.jhat.value & SDL_HAT_LEFT) menuKey(K::Left); else if (ev.jhat.value & SDL_HAT_RIGHT) menuKey(K::Right);
                    }
                    break;
                case SDL_JOYBUTTONDOWN:
                    if (menuOn && !SDL_GameControllerFromInstanceID(ev.jbutton.which) && fromPlayer1(ev.jbutton.which)) menuKey(ev.jbutton.button == 0 ? sk::MainMenu::Key::Accept : sk::MainMenu::Key::Back);
                    break;
                case SDL_KEYDOWN:
                case SDL_KEYUP: {
                    const SDL_Scancode sc = ev.key.keysym.scancode;
                    const bool dn = ev.type == SDL_KEYDOWN;
                    if (dn && sc != SDL_SCANCODE_F12 && sc != SDL_SCANCODE_INSERT) mouseOn = false;
                    if (dn && sc == SDL_SCANCODE_F12) { shotRequested = true; break; }
                    if (menuOn && dn && sc == SDL_SCANCODE_INSERT) { if (!ev.key.repeat) showInfo = !showInfo; break; }
                    if (menuOn) {
                        // the keyboard moves in the menu only when it is the controller of player 1
                        if (!dn || ms.controller[0] != pads.keyboard()) break;
                        using K = sk::MainMenu::Key;
                        switch (sc) {
                            case SDL_SCANCODE_UP: menuKey(K::Up); break;
                            case SDL_SCANCODE_DOWN: menuKey(K::Down); break;
                            case SDL_SCANCODE_LEFT: menuKey(K::Left); break;
                            case SDL_SCANCODE_RIGHT: menuKey(K::Right); break;
                            case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_RCTRL:
                                if (!ev.key.repeat) menuKey(K::Accept);
                                break;
                            case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_RSHIFT: if (!ev.key.repeat) menuKey(K::Back); break;
                            default: break;
                        }
                        break;
                    }
                    if (dn && sc == SDL_SCANCODE_INSERT) { if (!ev.key.repeat) showInfo = !showInfo; break; }
                    // P pauses a race and resumes it; while it is paused no other key is pressed for the game
                    if (dn && sc == SDL_SCANCODE_P && (inRace || paused)) { if (!ev.key.repeat) togglePause(); break; }
                    if (dn && paused) break;
                    // in the game every key is the game's (Escape included), but never the keys of the keyboard
                    // controller (arrows, Right Ctrl, Right Shift): the game drives a car with the arrow keys by itself
                    // (its "port 1 + cursor keys" control), whatever controller player 1 has chosen
                    if (wm::Pads::isJoystickKey(sc) || ev.key.repeat) break;
                    if (const int k = amigaKey(sc); k >= 0 && amigaKeyDown[k] != dn) {
                        amigaKeyDown[k] = dn;
                        m.keyEvent(uint8_t(k), dn);
                    }
                    break;
                }
                default: break;
            }
        }
        // player 1 drives on port 2 and player 2 on port 1, as on the Amiga; nothing while the main menu is shown
        {
            const wm::Pads::State none;
            // (a race started without enough controllers: a player whose device an earlier player already has gets none)
            auto spare = [&](int p) { for (int q = 0; q < p; ++q) if (ms.controller[q] == ms.controller[p]) return false; return true; };
            // the pages of the game (car selection, options, tracks and standings) are menus too: player 1 only
            wm::Pads::State p1 = menuOn ? none : pads.read(ms.controller[0]), p2 = menuOn || !inRace || ms.players < 2 || !spare(1) ? none : pads.read(ms.controller[1]);
            // the button that chose an entry of the main menu is not also a choice in the page that follows: after
            // the menu, fire counts again once it has been released
            if (menuOn) fireHeld[0] = fireHeld[1] = true;
            else {
                fireHeld[0] = fireHeld[0] && pads.read(ms.controller[0]).fire;
                fireHeld[1] = fireHeld[1] && spare(1) && ms.players >= 2 && pads.read(ms.controller[1]).fire;
                if (fireHeld[0]) p1.fire = false;
                if (fireHeld[1]) p2.fire = false;
            }
            m.setPortDevice(0, amiga::Machine::PortDevice::Joystick);
            m.setPortDevice(1, amiga::Machine::PortDevice::Joystick);
            // brake (second button, Right Shift): the original brakes (and then reverses) with the stick pulled back
            // and fire released - the button does just that
            // and fire released - the button does just that. On the pages of the game (car selection, options,
            // tracks) it goes back, as Esc does there.
            // (only a new press: a button held from the race does not leave the standings)
            {
                const bool b = p1.brake || p2.brake;
                if (inRace || menuOn) { if (escSent) { m.keyEvent(0x45, false); escSent = false; } backHeld = b; }
                else if (b != backHeld) {
                    backHeld = b;
                    if (b && !amigaKeyDown[0x45]) { m.keyEvent(0x45, true); escSent = true; }
                    else if (!b && escSent) { m.keyEvent(0x45, false); escSent = false; }
                }
            }
            {
                const bool over = inRace && !paused && sk::sound().raceOver();
                auto endKey = [&](EndKey& e, bool now) {
                    if (now && !e.held && over && !amigaKeyDown[e.key] && !e.sent) { m.keyEvent(uint8_t(e.key), true); e.sent = true; }
                    else if (!now && e.sent) { m.keyEvent(uint8_t(e.key), false); e.sent = false; }
                    e.held = now;
                };
                endKey(endEsc, p1.brake);
                endKey(endF10, p1.horn);
            }
            if (inRace) for (auto* pl : {&p1, &p2}) if (pl->brake) { pl->down = true; pl->up = false; pl->fire = false; }
            // a race started without enough controllers: the cars of the players without a device of their own land
            // at once and stay on the grid (the race starts when all have landed); player 2 through the game's fire
            if (inRace && ms.players >= 2 && !spare(1) && sk::carWaiting(m, 1)) p2.fire = true;
            // players 3 and 4: straight to their cars (the game has no port for them)
            sk::game().humanCars = menuOn || racePlayers < 3 ? 0 : racePlayers == 3 ? 0x4 : 0xC;
            renderer.players = menuOn || racePlayers < 3 ? 0 : racePlayers;
            for (int c = 2; c < 4; ++c) {
                sk::Game::Pad& gp = sk::game().pads[c];
                gp = {};
                gp.present = c < ms.players && spare(c);           // without a device of its own the car stays on the grid
                if (!((sk::game().humanCars >> c) & 1) || !gp.present) continue;
                const wm::Pads::State st = pads.read(ms.controller[c]);
                gp.x = int(st.right) - int(st.left);
                gp.y = st.brake ? 1 : int(st.down) - int(st.up);
                gp.fire = st.fire && !st.brake;
            }
            // the mouse on the pages of the game: the stick moved (or fire given) for a few frames, then a rest
            {
                const bool gamePage = !menuOn && !inRace && (lastPage == sk::MenuGfx::Page::Car || lastPage == sk::MenuGfx::Page::Options);
                if (!gamePage) { seekItem = -1; pageAct = PageAct::None; }
                if (pulse > 0) {
                    --pulse;
                    p1.up |= pulseUp; p1.down |= pulseDown; p1.left |= pulseLeft; p1.right |= pulseRight; p1.fire |= pulseFire;
                    if (pulseEsc && !amigaKeyDown[0x45]) m.keyEvent(0x45, pulse > 0);
                } else if (pulseGap > 0) --pulseGap;
                else if (gamePage && (seekItem >= 0 || pageAct == PageAct::Back)) {
                    pulseUp = pulseDown = pulseLeft = pulseRight = pulseFire = pulseEsc = false;
                    const int focus = sk::MenuGfx::pageFocus(lastPage, amigaView);
                    if (pageAct == PageAct::Back) { pulseEsc = true; pageAct = PageAct::None; }
                    else if (focus >= 0 && focus != seekItem) { if (seekItem < focus) pulseUp = true; else pulseDown = true; }
                    else if (focus == seekItem && pageAct != PageAct::None) {
                        pulseFire = pageAct == PageAct::Fire; pulseRight = pageAct == PageAct::Right; pulseLeft = pageAct == PageAct::Left;
                        pageAct = PageAct::None;
                    }
                    if (pulseUp || pulseDown || pulseLeft || pulseRight || pulseFire || pulseEsc) { pulse = 4; pulseGap = 6; }
                    if (pulseEsc) m.keyEvent(0x45, true);
                }
            }
            m.setPortJoystick(1, p1.up, p1.down, p1.left, p1.right, p1.fire);
            m.setPortJoystick(0, p2.up, p2.down, p2.left, p2.right, p2.fire);
        }

        if (menuOn || m.aborted()) paused = false;
        if (paused) {                                // the picture of the pause stays; nothing runs
            raceLoops = 0;
            video.present();
            SDL_Delay(10);
            continue;
        }
        // 50 Hz: with audio the queue of samples sets the pace, otherwise the timer. The pace of the game does not
        // depend on the screen: when the picture takes longer than a frame of the game (vsync on a slow display
        // mode, a busy computer) the game runs the frames due, up to 4, before the next picture, so the sound
        // never runs dry.
        // The sound queue is kept 3 frames ahead (60 ms); when it is found nearly empty (a slow computer: a picture
        // took longer than the sound left), the margin grows by a frame, up to 6 (120 ms), and stays so: no crackles.
        // (only during a race running for a while: a pause or a page that loads empties the queue on purpose)
        raceLoops = inRace && !paused ? raceLoops + 1 : 0;
        if (audio && audioStarted && raceLoops > 100) {
            const uint32_t q = SDL_GetQueuedAudioSize(audio);
            if (q < bytesPerFrame / 2 && audioAhead < 6) ++audioAhead;
        }
        auto frameDue = [&] { return audio ? SDL_GetQueuedAudioSize(audio) < bytesPerFrame * uint32_t(audioAhead) : SDL_GetPerformanceCounter() >= nextTick; };
        // The race runs one pass of its loop per frame (50 a second, as on an A1200). With vsync the picture is drawn
        // at every refresh of the display, at positions interpolated between the last two passes (smooth motion at
        // 60, 75, 144 Hz with the game at 50 Hz); the renderer also evens out the judder of the game's physics.
        sk::game().inRace = inRace;
        const bool due = testing || frameDue();
        // A picture every `div` refreshes, the smallest number that leaves time to draw it (+2 ms to copy it to the
        // graphics card, 20% margin) with more than 50 pictures a second: 75 Hz -> 75, 144 Hz -> 72, 240 Hz -> 80...
        // When no such number exists, one picture per frame of the game (50 a second), as without vsync.
        int div = 0;
        if (inRace && vsyncOn && !testing && smoothAllowed) {
            const double period = 1000.0 / std::max(50, displayHz);
            for (int k = 1; k <= 4 && !div; ++k)
                if (k * period < 19.5 && renderMs + 2.0 < 0.8 * k * period) div = k;
        }
        const bool smooth = div > 0;
        smoothDiv = div;
        if (!due && !smooth) { SDL_Delay(1); continue; }
        bool stopped = false;
        for (int ran = 0; due && ran < 4 && !stopped && (ran == 0 || (!testing && frameDue())); ++ran) {
        nextTick += perFrame;
        // the CPU of the game: fast enough for one pass of the race loop per frame; much faster while the game
        // loads (it does not wait for the display then), as fast as this computer runs it in 10 ms
        const int speed = sk::paceSpeed(sk::kCpuBase, boost);
        m.setCpuSpeed(speed);
        const uint64_t t0 = SDL_GetPerformanceCounter();
        // the port's sound of the race (sk/sound.h): stereo by player, players 3 and 4, the remastered voices (0.9.0:
        // always, as the menus: there is no CLASSIC / REMASTERED switch any more)
        // HI-RES / SUPER HI-RES (one view of the whole track): each car's sounds where it is on the screen (0.9.3)
        const sk::Sound::Settings sndSet{inRace ? racePlayers : 1, true, ms.sfx * 256 / 100, inRace && renderer.wholeTrack};
        sk::sound().before(m, sndSet);
        // the game's music: always remastered (decision of the user, 2026-11-22: REMASTERED MODE switches the
        // graphics and the sound effects of the race, not the music; sk/music.h)
        sk::music().before(m, true);
        m.runFrame();
        if (inRace) renderer.capture(m);         // the positions of this pass (smooth motion)
        if (speed > sk::kCpuBase) {
            const double ms10 = double(SDL_GetPerformanceCounter() - t0) * 100.0 / double(perfFreq);     // in units of 10 ms
            if (ms10 > 1.3) boost = std::max(16, boost * 3 / 4);
            else if (ms10 < 0.7) boost = std::min(256, boost + boost / 4);
        }
        if (m.aborted()) { stopped = true; break; }
        if (audio) {
            auto& a = m.audioOut();
            sk::sound().after(m, a, have.freq ? have.freq : 48000, sndSet);
            sk::music().after(m, a, have.freq ? have.freq : 48000, ms.music * 256 / 100, true);
            if (!a.empty()) { SDL_QueueAudio(audio, a.data(), uint32_t(a.size() * sizeof(int16_t))); audioStarted = m.frameCount() > 100; }
        }
        }
        if (stopped) {
            if (!sk::osProgramEnded()) fail("The game stopped (see the messages on the console).");
            break;
        }
        if (!audio && SDL_GetPerformanceCounter() > nextTick + perFrame * 8) nextTick = SDL_GetPerformanceCounter();
        // smooth motion every `div` refreshes: in between, the last picture is shown again (vsync keeps the pace)
        if (smooth && (refreshCount++ % uint64_t(div)) != 0) { video.present(); continue; }
        // while the program draws a page asked by the menu (car selection, options) the last picture stays
        if (!sk::pageChanging(m)) {
            // the race: native picture, the track across the whole width; anything else: the Amiga picture, centred
            const uint64_t r0 = SDL_GetPerformanceCounter();
            // the clock of the picture: real time at 50 frames a second, kept 2 frames behind the game (between its
            // last two passes) and pulled gently towards it, so that it never jumps with the bursts of frames
            {
                const double dt = double(r0 - clockPerf) / double(perfFreq);
                clockPerf = r0;
                const double target = double(m.frameCount()) - 1.0;
                pictureClock += std::min(dt, 0.1) * 50.0;
                if (std::fabs(target - pictureClock) > 6) pictureClock = target;
                else pictureClock += (target - pictureClock) * 0.08;
                const sk::Game& g = sk::game();
                renderer.interp = g.inRace && vsyncOn ? std::clamp(pictureClock - (double(g.passFrame) - 1.0), 0.0, 1.0) : 1.0;
            }
            // at the start of a race the remastered graphics may still be being read (up to a second): the last
            // picture (the loading page) stays until they are there, so the race never starts with the original ones
            inRace = renderer.render(m, raceFrame, kOutW, kOutH);
            if (inRace) lastPage = sk::MenuGfx::Page::None;     // (no pointer from the loading of a track on)
            if (inRace && renderer.remasterPending) {
                if (!pendingSince) pendingSince = SDL_GetTicks64();
            } else pendingSince = 0;
            const bool hold = inRace && pendingSince && SDL_GetTicks64() - pendingSince < 4000;
            if (inRace && !hold) std::swap(video.frame(), raceFrame);
            const double thisMs = double(SDL_GetPerformanceCounter() - r0) * 1000.0 / double(perfFreq);
            renderMs = renderMs * 0.9 + 0.1 * thisMs;
            // --benchmark: the first 20 s of race in LO-RES, the next 20 in SUPER HI-RES
            if (benchmark && inRace && bench.phase < 2) {
                const uint64_t now = SDL_GetPerformanceCounter();
                if (!bench.start) {
                    bench.start = now; bench.last = 0; bench.pics = bench.late = 0; bench.sum = bench.max = 0;
                    applyRaceView(bench.phase == 1 ? 2 : 0);
                }
                if (bench.last) {
                    const double gap = double(now - bench.last) * 1000.0 / double(perfFreq);
                    const double expected = smoothDiv ? smoothDiv * 1000.0 / std::max(50, displayHz) : 20.0;
                    if (gap > expected * 1.5) ++bench.late;
                }
                bench.last = now;
                ++bench.pics; bench.sum += thisMs; bench.max = std::max(bench.max, thisMs);
                const double secs = double(now - bench.start) / double(perfFreq);
                if (secs >= 20) {
                    const auto vi = video.info();
                    char line[400];
                    std::snprintf(line, sizeof line, "%-10s %6.1f pictures/s  render %5.2f ms average, %5.2f max  late pictures %d of %d  smooth motion %s\n",
                                  bench.phase ? "SUPERHIRES" : "LORES", bench.pics / secs, bench.sum / bench.pics, bench.max, bench.late, bench.pics,
                                  smoothDiv ? ("1/" + std::to_string(smoothDiv)).c_str() : "off");
                    if (bench.phase == 0)
                        bench.text = std::string("WideMarks ") + WM_VERSION_STRING + ", SkidMarks Recomp " + SK_VERSION_STRING + " benchmark\nvideo driver " + vi.driver + ", renderer " + vi.renderer +
                                     (vi.vsync ? ", vsync on" : ", vsync off") + ", output " + std::to_string(vi.outW) + "x" + std::to_string(vi.outH) + " @ " +
                                     std::to_string(vi.refresh) + " Hz, picture " + std::to_string(kOutW) + "x" + std::to_string(kOutH) + ", CPU threads " +
                                     std::to_string(std::thread::hardware_concurrency()) + "\n";
                    bench.text += line;
                    bench.start = 0;
                    if (++bench.phase == 2) {
                        applyRaceView(ms.raceView);
                        std::ofstream(wm::dataFolder(exeDir) / "benchmark.txt") << bench.text;
                    }
                }
            }
            if (!inRace) {
                sk::copyView(m, amigaView);
                const bool title = sk::onTitleMenu(m);
                // main menu, GAME OPTIONS and SELECT CAR in the 16:9 look (menugfx.h), the other pages of the game
                // with the parts recognised in them drawn again (menuart.h); the 4:3 pages of the game only when a
                // page cannot be read (0.9.0: there is no CLASSIC mode any more).
                auto& mg = sk::MenuGfx::instance();
                sk::carTypes(m, mg.carType);                    // the cars the players chose, in the remastered pages
                sk::carTypes(m, sk::MenuArt::instance().carType);
                const auto page = mg.recognise(amigaView, kViewW, kViewH, title);
                lastPage = page;
                if (page != sk::MenuGfx::Page::None) {
                    mg.compose(page, amigaView, kViewW, kViewH, menu, ms, video.frame(), kOutW, kOutH, double(SDL_GetTicks64()) / 1000.0);
                    // the pointer of the PC (main menu, SELECT CAR, GAME OPTIONS; never from the loading of a track)
                    if (mouseOn && mouseX >= 0) sk::MenuGfx::drawPointer(video.frame(), kOutW, kOutH, mouseX, mouseY);
                } else {
                    lastPage = sk::MenuGfx::Page::None;
                    if (title) menu.draw(amigaView, kViewW, kViewH, ms);
                    if (!title) sk::MenuArt::instance().fit(amigaView, kViewW, kViewH, video.frame(), kOutW, kOutH);
                    else sk::Renderer::fit(amigaView, kViewW, kViewH, video.frame(), kOutW, kOutH);
                }
            }
        }
        if (showInfo) {
            // technical overlay, top left: drawn into the picture (screenshots include it)
            const auto vi = video.info();
            std::vector<std::string> lines;
            lines.push_back("WIDEMARKS " + std::string(WM_VERSION_STRING) + "   SKIDMARKS RECOMP " + SK_VERSION_STRING);
            lines.push_back("FPS " + std::to_string(lastFps) + "   RENDER " + std::to_string(int(renderMs * 10) / 10) + "." + std::to_string(int(renderMs * 10) % 10) + " MS" + (inRace ? (smoothDiv ? "   SMOOTH MOTION 1/" + std::to_string(smoothDiv) : std::string("   SMOOTH MOTION OFF (50 FPS)")) : std::string()));
            lines.push_back("VIDEO DRIVER " + vi.driver + "   RENDERER " + vi.renderer + (vi.accelerated ? "" : " (SOFTWARE)"));
            lines.push_back("OUTPUT " + std::to_string(vi.outW) + "X" + std::to_string(vi.outH) + " @ " + std::to_string(vi.refresh) + " HZ   VSYNC " + (vi.vsync ? "ON" : "OFF"));
            lines.push_back("DISPLAY " + std::string(ms.display == 0 ? "WINDOW" : "FULLSCREEN (BORDERLESS)") + "   PICTURE " + std::to_string(kOutW) + "X" + std::to_string(kOutH));
            const char* ad = SDL_GetCurrentAudioDriver();
            lines.push_back("AUDIO " + std::string(ad ? ad : "NONE") + " " + std::to_string(have.freq) + " HZ   CPU X" + std::to_string(sk::kCpuBase));
            lines.push_back("RACE VIEW " + std::string(sk::MainMenu::raceViewName(ms.raceView, inRace ? racePlayers : ms.players)) + (inRace ? (renderer.remasteredTrack ? "   4X TRACK" : "") + (renderer.remasteredCars ? "   NEW CARS " + std::to_string(renderer.remasteredCars) : std::string()) : std::string()));
            lines.push_back(sk::Remaster::instance().status() + "   " + sk::CarModels::instance().status());
            if (benchmark) lines.push_back(bench.phase >= 2 ? "BENCHMARK DONE: BENCHMARK.TXT" : bench.phase ? "BENCHMARK: SUPER HI-RES..." : "BENCHMARK: LO-RES...");
            for (auto& l : lines) for (auto& ch : l) ch = char(std::toupper(static_cast<unsigned char>(ch)));
            constexpr int sc = 2, lh = 10 * sc, x0 = 16, y0 = 16;
            size_t wmax = 0;
            for (const auto& l : lines) wmax = std::max(wmax, l.size());
            auto& f = video.frame();
            const int bw = int(wmax) * 6 * sc + 16, bh = int(lines.size()) * lh + 12;
            for (int y = y0; y < y0 + bh && y < kOutH; ++y)
                for (int x = x0; x < x0 + bw && x < kOutW; ++x) { auto& p = f[size_t(y) * kOutW + x]; p.r = uint8_t(p.r / 4); p.g = uint8_t(p.g / 4); p.b = uint8_t(p.b / 4); }
            for (size_t i = 0; i < lines.size(); ++i)
                dm::OptionsPanel::textScaled(f, kOutW, kOutH, x0 + 8, y0 + 8 + int(i) * lh, lines[i], i == 0 ? dm::Rgb{255, 238, 102} : dm::Rgb{255, 255, 255}, sc);
        }
        if (shotRequested) {
            shotRequested = false;
            const int w = video.width(), h = video.height();
            std::vector<uint8_t> rgb(size_t(w) * h * 3);
            for (size_t k = 0; k < size_t(w) * h; ++k) { const dm::Rgb c = video.frame()[k]; rgb[k * 3] = c.r; rgb[k * 3 + 1] = c.g; rgb[k * 3 + 2] = c.b; }
            fs::path p;
            do { p = wm::dataFolder(exeDir) / ("widemarks_skidmarks_" + std::to_string(++shotN) + ".png"); } while (fs::exists(p));
            dm::writePng(toUtf8(p), w, h, rgb);
        }
        video.present();
        ++fpsFrames;                                 // window title: name, version and the frames shown per second
        if (const uint64_t now = SDL_GetTicks64(); now - fpsStart >= 1000) {
            const int fps = int((fpsFrames * 1000 + (now - fpsStart) / 2) / (now - fpsStart));
            lastFps = fps;
            displayHz = std::max(50, video.info().refresh);       // (the display mode may have changed)
            video.setTitle(title + " - " + std::to_string(fps) + " fps");
            fpsStart = now;
            fpsFrames = 0;
        }
        if (testing && long(m.frameCount()) >= testFrames) running = false;
    }
    saveSettings();
    if (audio) SDL_CloseAudioDevice(audio);
    video.shutdown();
    SDL_Quit();
    return 0;
}

// ------------------------------------------------------------------ the entry of Skidmarks in WideMarks
namespace {

wm::GameState gameState(const std::string& appDir, std::string& why) {
    sk::Installer inst(appDir, toUtf8(wm::gameFolder(toPath(appDir), "skidmarks")));
    auto st = inst.check(why);
    if (st == sk::Installer::State::NeedsGameFiles) {
        // unpacked over Gripmarks: the game will take its files over at its start (see runGame)
        std::error_code ec;
        if (fs::is_directory(toPath(appDir) / "gamedata", ec) && fs::is_regular_file(toPath(appDir) / "install.ini", ec)) {
            why = "the game files of Gripmarks will be taken over"; return wm::GameState::NeedsBuild;
        }
        return wm::GameState::NeedsGameFiles;
    }
    return st == sk::Installer::State::Ready ? wm::GameState::Ready : wm::GameState::NeedsBuild;
}

bool importFiles(const std::string& appDir, const std::string& folder, std::string& err) {
    sk::Installer inst(appDir, toUtf8(wm::gameFolder(toPath(appDir), "skidmarks")));
    return inst.importGameFiles(folder, err);
}

} // namespace

namespace sk {
const wm::GameEntry& gameEntry() {
    static const wm::GameEntry e{
        "skidmarks", "Skidmarks",
        "your own copy of Skidmarks AGA 1.06: the WHDLoad data folder, or a folder with the five ADF disk images "
        "(the data folder of an install of Gripmarks works too)",
        true, gameState, importFiles, runGame, SK_VERSION_STRING,
        "REQUIRED - your own copy of Skidmarks, AGA version 1.06 (Acid Software, 1993), in one of these forms:\n"
        "  * the data folder of the WHDLoad install (SkidMarks, gfx, vehicles, AGA, TR0, TR1)\n"
        "  * a folder with the five ADF disk images (program disk, two AGA car disks, two track disks, "
        "standard 880 KB ADF files)\n"
        "  * the gamedata folder of an install of Gripmarks\n"
        "Not supported: the ECS/OCS version, other versions than 1.06 AGA, IPF/DMS/extended ADF images.",
        "Choose the folder with your Skidmarks AGA 1.06 files: the WHDLoad data folder or the\n"
        "five ADF disk images (drawers are shown in white, files in black)."};
    return e;
}
} // namespace sk


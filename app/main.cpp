// WideMarks: one application for the native ports of two Acid Software games, Skidmarks (SkidMarks Recomp) and
// Ultimate Super Skidmarks (Ultimate SuperSkidMarks Recomp), with a track editor and online multiplayer to come.
// Without arguments it shows its menu: a game is chosen there, prepared at its first start from the player's own
// copy, and started in a process of its own (this program again, with --game <id>); when the game ends the menu
// comes back. Frontends start a game directly:
//   widemarks --game skidmarks [options of the game]     (the menu of WideMarks is not shown)
//   widemarks --game ussm [options of the game]
//   widemarks --prepare [files]                       (the first start without a window or a question: prepare.cpp)
//   widemarks --list | --version | --help
// Menu (the look of the Workbench 3.1): arrow keys / D-pad / stick = choose, Enter / Space / A = start, Escape /
// Backspace / B = close OPTIONS; the mouse works too. The settings of the menu are the [widemarks] section of widemarks.ini.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "build/toolchain.h"
#include "build/trackpool.h"
#include "os/first_boot.h"
#include "os/game_entry.h"
#include "os/prepare.h"
#include "os/paths.h"
#include "os/settings.h"
#include "platform/png_write.h"
#include "platform/video.h"
#include "ui/options_panel.h"
#include "ui/launcher_art.h"
#include "ui/launcher_page.h"
#include "version.h"
#include "asl.h"
#include "prepare.h"
#include "requester.h"
#include <SDL.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

namespace sk { const wm::GameEntry& gameEntry(); }
namespace us { const wm::GameEntry& gameEntry(); }

namespace fs = std::filesystem;

namespace {

// the games of WideMarks, in the order of the menu
std::vector<const wm::GameEntry*> games() { return {&sk::gameEntry(), &us::gameEntry()}; }
const wm::GameEntry* findGame(const std::string& id) {
    for (const auto* g : games()) if (id == g->id) return g;
    return nullptr;
}

fs::path appFolder() {
    fs::path d = fs::current_path();
    if (char* b = SDL_GetBasePath()) { d = wm::pathOf(b); SDL_free(b); }
    return d;
}


void message(const std::string& text, bool error) {
    std::fprintf(error ? stderr : stdout, "%s\n", text.c_str());
    SDL_ShowSimpleMessageBox(error ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_INFORMATION, "WideMarks", text.c_str(), nullptr);
}

// started directly by RecompLauncher: the messages of the game in <data>/logs/<game>.log, which its reports take
void logToLauncherData(const std::string& id) {
    const fs::path data = wm::launcherData();
    if (data.empty()) return;
    std::error_code ec;
    fs::create_directories(data / "logs", ec);
    const fs::path log = data / "logs" / (id + ".log");
#ifdef _WIN32
    if (!_wfreopen(log.c_str(), L"w", stderr)) return;
#else
    if (!std::freopen(log.c_str(), "w", stderr)) return;
#endif
    std::setvbuf(stderr, nullptr, _IONBF, 0);
}

std::string usage() {
    std::string u = std::string("WideMarks ") + WM_VERSION_STRING + "\n\n"
        "widemarks                      the menu of WideMarks\n"
        "widemarks --game <game> [...]  starts a game directly (for frontends); its options follow\n"
        "widemarks --prepare [...]      prepares a game without a window (for frontends); see the README\n"
        "widemarks --list               the games\n"
        "widemarks --version\n\nGames:\n";
    for (const auto* g : games()) u += std::string("  ") + g->id + "  " + g->name + (g->available ? "" : " (not yet available)") + "\n";
    u += "\nOptions of skidmarks: --data <folder> (your files, first start)  --fullscreen  --benchmark  --test-frames N";
    return u;
}

// ------------------------------------------------------------------ the menu
// The look of the Workbench of AmigaOS 3.1 (decision of the user, 2026-11-29; ui/launcher_page.h, shared with the
// first start pages of the games): the screen title bar "WIDEMARKS x.y.z LAUNCHER" with its depth gadget
// (minimise) and an X (quit); a Workbench window whose close gadget quits too (its other gadgets and scrollers are
// scenery); inside, a large square button for each game (a picture made from the player's own files at the first
// start of the game, games/<id>/launcher.png, ui/launcher_art.h) with "<game> Recomp <version>" under it, and the
// buttons TRACK EDITOR and MULTIPLAYER (coming later, ghosted), OPTIONS and QUIT. A game prepared at its first start
// does not start by itself: the launcher comes back, the game ready on its button (decision of the user, 2026-11-29). OPTIONS opens a second window:
// prepare a game again from the original files. OK with a game checked asks for a confirmation (the launcher restarts,
// the original files will be needed again); then first_boot=1 in its section of widemarks.ini and the launcher
// restarts: when it starts it takes the flag (os/first_boot.h), the copy of the files is removed, the button shows no
// picture and the game asks again for the folder of the original files at its next start (decision of the user,
// 2026-11-30). The close gadget, Esc and B close OPTIONS without changing anything.
// Keys: arrows / D-pad / stick move, Enter / Space / A choose, Esc / B close OPTIONS. Mouse: a button acts when it
// is released over it, as on the Workbench.
// The first start of a game happens inside this window (decision of the user, 2026-11-29), in requesters drawn as
// AmigaOS 3.1 draws them over the launcher (app/requester.h, app/asl.h): what the game needs (required, optional
// and the fallbacks, not needed: wm::requirementsText), the folder of the player's files in a file requester of
// asl.library, the copy, then the work of the first start (the game started with --prepare, no window of its own:
// os/prepare.h) with its progress bar. Errors in a requester too; the game does not start by itself afterwards.
using namespace wm::page;

class Launcher {
public:
    explicit Launcher(fs::path app) : app_(std::move(app)) {
        // a game to prepare again (OPTIONS before the restart, or first_boot=1 written by hand): its copy of the files
        // goes, it needs the original files again (os/first_boot.h)
        for (const auto* g : games())
            if (g->available && wm::takeFirstBootFlag(app_, g->id)) std::fprintf(stderr, "launcher: %s will be prepared again from the original files\n", g->id);
        settings_.load(wm::utf8Of(wm::dataFolder(app_) / "widemarks.ini"), "widemarks");
        lastGame_ = settings_.get("last_game");
    }

    // run() returns it when the launcher has to start again (OPTIONS: games to prepare again)
    static constexpr int kRestart = 3;

    int run() {
        if (!openWindow()) return 1;
        refresh();
        if (const char* shots = std::getenv("WM_LAUNCHER_SHOTS")) return previews(shots);
        while (running_) {
            SDL_Event ev;
            while (SDL_PollEvent(&ev)) handle(ev);
            pollWork();
            draw();
            ++tick_;
            video_.present();
            SDL_Delay(15);
        }
        if (worker_.joinable()) worker_.join();
        settings_.set("last_game", lastGame_);
        settings_.save();
        video_.shutdown();
        return restart_ ? kRestart : 0;
    }

private:
    // what can be pointed at
    enum Target {
        kNone = -1,
        kTile0 = 0, kTile1 = 1,                                  // the games
        kTrackEditor = 2, kMultiplayer = 3, kOptions = 4, kQuit = 5,
        kScreenDepth = 10, kScreenClose = 11, kWindowClose = 12,
        kOptCheck0 = 20, kOptCheck1 = 21, kOptOk = 22, kOptClose = 23, kOptTrack0 = 24, kOptTrack1 = 25,
    };
    struct Tile {
        const wm::GameEntry* game = nullptr;
        wm::GameState state = wm::GameState::NeedsGameFiles;
        std::vector<dm::Rgb> pic;                                // wm::art::kTile squared, empty = none
    };

    // layout (picture pixels)
    static constexpr int kTileS = 288, kTileGap = 56, kTileX = (kW - 2 * kTileS - kTileGap) / 2, kTileY = 84;
    static constexpr int kBtnW = 170, kBtnGap = 16, kBtnX = (kW - 4 * kBtnW - 3 * kBtnGap) / 2, kBtnY = 452, kBtnH = 28;
    // the OPTIONS window, Amiga pixels (rows are two picture rows)
    static constexpr int kOX0 = 220, kOY0 = 56, kOX1 = kAW - 220, kOY1 = 246;

    fs::path app_;
    wm::Settings settings_;
    dm::Video video_;
    bool running_ = true, options_ = false, restart_ = false;
    bool pending_[2] = {false, false};                           // OPTIONS: the games checked, written only on confirm
    // OPTIONS (roadmap 10): make the remastered tracks that a first start left out (install.ini tracks != done)
    bool tracksPending_[2] = {false, false};
    bool tracksOffer(int k) const {
        const std::string st = wm::tracksStateOf(wm::utf8Of(wm::gameFolder(app_, games()[size_t(k)]->id)));
        return !st.empty() && st != "done" && st != "retry";
    }
    std::vector<Tile> tiles_;
    int focus_ = kTile0, optFocus_ = kOptCheck0, pressed_ = kNone;
    std::string note_, lastGame_;
    int stickDir_[2] = {0, 0};
    // the first start in requesters over the launcher
    enum class Overlay { None, Needs, Folder, Copying, Preparing, Error, Confirm, Question };
    Overlay ov_ = Overlay::None;
    int job_ = -1;                                               // the tile of the game being prepared
    wm::req::Easy easy_;
    int easyFocus_ = 0, easyPressed_ = -1;
    Overlay easyNext_ = Overlay::None;                           // Error: what its first button does (Folder, None)
    wm::req::DrawerRequester asl_;
    std::thread worker_;
    std::atomic<bool> workDone_{false};
    bool workOk_ = false;
    int workCode_ = 0;
    std::string workErr_;
    unsigned long tick_ = 0;
    std::string step_ = "Starting";
    double fraction_ = 0;

    bool openWindow() {
        const std::string title = std::string("WideMarks ver. ") + WM_VERSION_STRING;
        if (!video_.init(title.c_str(), kW, kH, 1)) { message(std::string("video: ") + SDL_GetError(), true); return false; }
        // the launcher is always a window of fixed size (decision of the user, 2026-11-22), the same as the first
        // start pages of the games
        wm::page::window(video_);
        video_.setCrt(false);
        video_.setMode(dm::Video::Mode::Fill);
        video_.setGpuScale(true);
        // the menu of WideMarks leaves the mouse free (only a game holds it, in its own process)
        SDL_SetRelativeMouseMode(SDL_FALSE);
        if (video_.window()) SDL_SetWindowGrab(video_.window(), SDL_FALSE);
        SDL_ShowCursor(SDL_ENABLE);
        return true;
    }

    // developer check without a screen (WM_LAUNCHER_SHOTS=<prefix>, SDL_VIDEODRIVER=offscreen): the launcher and
    // the requesters of a first start written as <prefix>_<n>.png (WM_LAUNCHER_FOLDER: the drawer of the file
    // requester)
    int previews(const std::string& prefix) {
        auto shot = [&](const std::string& name) {
            draw();
            const auto& px = video_.frame();
            std::vector<uint8_t> rgb(px.size() * 3);
            for (size_t i = 0; i < px.size(); ++i) { rgb[i * 3] = px[i].r; rgb[i * 3 + 1] = px[i].g; rgb[i * 3 + 2] = px[i].b; }
            dm::writePng(prefix + "_" + name + ".png", kW, kH, rgb);
        };
        shot("1_launcher");
        job_ = int(tiles_.size()) - 1;
        showNeeds(jobGame(), "");
        shot("2_needs_" + std::string(jobGame().id));
        job_ = 0;
        showNeeds(jobGame(), "");
        shot("2_needs_" + std::string(jobGame().id));
        job_ = int(tiles_.size()) - 1;
        if (const char* f = std::getenv("WM_LAUNCHER_FOLDER")) settings_.set("files_folder", f);
        openFolderRequester();
        tick_ = 0;
        shot("3_folder");
        SDL_Event k{};
        k.type = SDL_KEYDOWN; k.key.keysym.sym = SDLK_DOWN;
        for (int i = 0; i < 3; ++i) handle(k);
        shot("4_folder_selected");
        k.key.keysym.sym = SDLK_TAB; handle(k);
        k.key.keysym.sym = SDLK_RIGHT; handle(k);
        k.key.keysym.sym = SDLK_RETURN; handle(k);                   // Volumes
        shot("5_volumes");
        ov_ = Overlay::Copying; step_ = "Copying your files into games/ussm"; tick_ = 40;
        shot("6_copying");
        ov_ = Overlay::Preparing; step_ = "Compiling the game code (3 of 8)"; fraction_ = 0.37; tick_ = 60;
        shot("7_preparing");
        showError(firstStartTitle(jobGame()), "These files cannot be used:\nUltimate Super Skidmarks files not found (the CD image - CHD, ISO or "
                  "BIN/CUE - the SuperSkidmarks+ folder of the CD or the WHDLoad data folder)\n\n" + std::string(jobGame().needs),
                  {"Choose another folder", "Cancel"}, Overlay::Folder);
        shot("8_error");
        // roadmap 10: the question of the remastered tracks and OPTIONS with the tracks left out
        {
            wm::UpscaleProbe p;
            p.verdict = wm::UpscaleProbe::Verdict::Slow; p.todo = 24; p.estimate = 47 * 60; p.gpu = "NVIDIA GeForce GT 710";
            showEasy(std::string(jobGame().name) + " Recomp " + jobGame().version + " - remastered tracks", wm::probeQuestion(p), {"Prepare", "Skip"});
            ov_ = Overlay::Question; questionChoice_ = true;
            shot("9_tracks_slow");
            p.verdict = wm::UpscaleProbe::Verdict::Unsuited; p.note = "there is no graphics card for it (only the software Vulkan driver llvmpipe)";
            showEasy(std::string(jobGame().name) + " Recomp " + jobGame().version + " - remastered tracks", wm::probeQuestion(p), {"OK"});
            questionChoice_ = false;
            shot("10_tracks_unsuited");
        }
        ov_ = Overlay::None;
        options_ = true; optFocus_ = kOptTrack0;
        shot("11_options");
        options_ = false;
        video_.shutdown();
        return 0;
    }

    // ---------------------------------------------------------------- state
    void refresh() {
        tiles_.clear();
        for (const auto* g : games()) {
            Tile t;
            t.game = g;
            std::string why;
            t.state = g->available ? g->state(wm::utf8Of(app_), why) : wm::GameState::NeedsGameFiles;
            wm::art::Pic p;
            std::string err;
            if (wm::art::loadPng(wm::utf8Of(wm::art::tileFile(app_, g->id)), p, err)) {
                if (p.w != wm::art::kTile || p.h != wm::art::kTile) p = wm::art::resample(p, wm::art::kTile, wm::art::kTile);
                t.pic.resize(size_t(p.w) * p.h);
                for (size_t i = 0; i < t.pic.size(); ++i) t.pic[i] = {p.rgb[i * 3], p.rgb[i * 3 + 1], p.rgb[i * 3 + 2]};
            }
            tiles_.push_back(std::move(t));
        }
        // after the checks of the games (each check loads the font of its own game, or none)
        wm::page::useFont(app_);
        if (!enabled(focus_)) {
            focus_ = kNone;
            for (size_t i = 0; i < tiles_.size(); ++i) if (lastGame_ == tiles_[i].game->id && enabled(int(i))) focus_ = int(i);
            if (focus_ == kNone) focus_ = enabled(kTile0) ? kTile0 : enabled(kTile1) ? kTile1 : kOptions;
        }
    }

    bool enabled(int t) const {
        if (t == kTile0 || t == kTile1) return size_t(t) < tiles_.size() && tiles_[size_t(t)].game->available;
        return t == kOptions || t == kQuit;                      // TRACK EDITOR and MULTIPLAYER: coming later
    }

    std::string caption(const Tile& t) const { return std::string(t.game->name) + " Recomp " + t.game->version; }
    std::string windowTitle() const {
        if (!note_.empty()) return note_;
        int ready = 0;
        for (const auto& t : tiles_) ready += t.state == wm::GameState::Ready;
        return "WideMarks  " + std::to_string(tiles_.size()) + " games, " + std::to_string(ready) + " ready";
    }

    // ---------------------------------------------------------------- geometry
    static Rect tileRect(int i) { const int x = kTileX + i * (kTileS + kTileGap); return {x, kTileY, x + kTileS, kTileY + kTileS}; }
    static Rect captionRect(int i) { const Rect r = tileRect(i); return {r.x0 - 20, r.y1 + 8, r.x1 + 20, r.y1 + 31}; }
    static Rect buttonRect(int b) { const int x = kBtnX + b * (kBtnW + kBtnGap); return {x, kBtnY, x + kBtnW, kBtnY + kBtnH}; }
    // k 0-1: prepare again; 2-3: the remastered tracks
    static Rect optCheck(int k) { const int y = kOY0 + 34 + (k % 2) * 18 + (k / 2) * 84; return {(kOX0 + 24), y * 2, (kOX0 + 24) + 25, (y + 10) * 2 + 1}; }
    static Rect optOk() { const int cx = (kOX0 + kOX1) / 2; return {cx - 60, (kOY1 - 22) * 2, cx + 60, (kOY1 - 22) * 2 + 27}; }
    static Rect optClose() { return {kOX0, kOY0 * 2, kOX0 + 19, (kOY0 + 10) * 2 + 1}; }

    int targetAt(int x, int y) const {
        if (gadget(Gadget::ScreenDepth).in(x, y)) return kScreenDepth;
        if (gadget(Gadget::ScreenClose).in(x, y)) return kScreenClose;
        if (options_) {
            if (optClose().in(x, y)) return kOptClose;
            for (int k = 0; k < 4; ++k) {
                Rect r = optCheck(k);
                r.x1 = (kOX1 - 16);                                     // the label is part of the check box
                if (r.in(x, y)) return k < 2 ? kOptCheck0 + k : kOptTrack0 + k - 2;
            }
            if (optOk().in(x, y)) return kOptOk;
            return kNone;                                               // the window behind waits
        }
        if (gadget(Gadget::WindowClose).in(x, y)) return kWindowClose;
        for (int i = 0; i < int(tiles_.size()); ++i) {
            const Rect t = tileRect(i), c = captionRect(i);
            if (t.in(x, y) || c.in(x, y)) return i;
        }
        for (int b = 0; b < 4; ++b) if (buttonRect(b).in(x, y)) return kTrackEditor + b;
        return kNone;
    }

    // the cursor in picture pixels. The coordinates of the events are not used: with the logical size of the
    // renderer switched on and off around each frame (and with the DPI scale of Windows) they can be in window
    // points, output pixels or picture pixels. The cursor is read again and mapped here: window points -> output
    // pixels -> picture (960 x 540, centred, same scale as Video::present)
    bool pictureAt(Uint32 windowId, int& x, int& y) const {
        SDL_Window* w = SDL_GetWindowFromID(windowId);
        if (!w || !video_.window() || w != video_.window()) return false;
        int mx = 0, my = 0;
        SDL_GetMouseState(&mx, &my);
        int ww = 0, wh = 0, ow = 0, oh = 0;
        SDL_GetWindowSize(w, &ww, &wh);
        SDL_Renderer* r = SDL_GetRenderer(w);
        if (!r || SDL_GetRendererOutputSize(r, &ow, &oh) != 0) { ow = ww; oh = wh; }
        if (ww <= 0 || wh <= 0 || ow <= 0 || oh <= 0) return false;
        const double px = mx * double(ow) / ww, py = my * double(oh) / wh;
        const double s = std::min(double(ow) / kW, double(oh) / kH);
        x = int((px - (ow - kW * s) / 2) / s);
        y = int((py - (oh - kH * s) / 2) / s);
        return true;
    }

    // ---------------------------------------------------------------- actions
    // a game: started when ready; otherwise its first start, in requesters over this window
    void startGame(int tile) {
        const wm::GameEntry& g = *tiles_[size_t(tile)].game;
        std::string why;
        const auto st = g.state(wm::utf8Of(app_), why);
        lastGame_ = g.id;
        settings_.set("last_game", lastGame_);
        settings_.save();
        job_ = tile;
        if (st == wm::GameState::NeedsGameFiles) { showNeeds(g, ""); return; }
        if (st == wm::GameState::NeedsBuild) { beginPrepare(g); return; }
        runGame(g);
    }

    // the game in a process of its own; this window closes meanwhile and comes back when the game ends
    void runGame(const wm::GameEntry& g) {
        const fs::path exe = app_ / (std::string("widemarks") + wm::exeSuffix());
        const fs::path log = wm::gameFolder(app_, g.id) / "last_run.log";
        std::error_code ec;
        fs::create_directories(log.parent_path(), ec);
        wm::writeFile(log, "");
        video_.shutdown();
        std::atomic<bool> done{false};
        int code = 0;
        std::thread t([&] { code = wm::runProcess({wm::utf8Of(exe), "--game", g.id, "--launcher"}, wm::utf8Of(log)); done = true; });
        while (!done) {
            SDL_Event ev;
            while (SDL_PollEvent(&ev)) {}
            SDL_Delay(50);
        }
        t.join();
        pressed_ = kNone;
        if (!openWindow()) { running_ = false; return; }
        if (code < 0) note_ = "WideMarks could not start " + std::string(g.name);
        else if (code == wm::kExitPrepared) note_ = std::string(g.name) + " Recomp " + g.version + " is ready";
        else if (code != 0) note_ = std::string(g.name) + " ended with an error (" + std::to_string(code) + "): see games/" + g.id + "/last_run.log";
        else note_.clear();
        refresh();
    }

    const wm::GameEntry& jobGame() const { return *tiles_[size_t(job_)].game; }
    std::string firstStartTitle(const wm::GameEntry& g) const { return std::string(g.name) + " Recomp " + g.version + " - first start"; }

    void showEasy(const std::string& title, const std::string& body, std::vector<std::string> buttons) {
        easy_ = {};
        easy_.title = title; easy_.body = body; easy_.buttons = std::move(buttons);
        easy_.layout();
        easyFocus_ = 0; easyPressed_ = -1;
    }
    // what the game needs: Choose folder... / Cancel
    void showNeeds(const wm::GameEntry& g, const std::string& problem) {
        showEasy(firstStartTitle(g), (problem.empty() ? std::string() : problem + "\n\n") + wm::requirementsText(g),
                 {"Choose folder...", "Cancel"});
        ov_ = Overlay::Needs;
    }
    void showError(const std::string& title, const std::string& body, std::vector<std::string> buttons, Overlay first) {
        showEasy(title, body, std::move(buttons));
        easyNext_ = first;
        ov_ = Overlay::Error;
    }
    void openFolderRequester() {
        const wm::GameEntry& g = jobGame();
        std::vector<std::string> hint;
        const std::string h = g.hint;
        for (size_t a = 0; a <= h.size();) { size_t b = h.find('\n', a); if (b == std::string::npos) b = h.size(); hint.push_back(h.substr(a, b - a)); a = b + 1; }
        fs::path start = wm::pathOf(settings_.get("files_folder"));
        std::error_code ec;
        if (start.empty() || !fs::is_directory(start, ec)) {
#ifdef _WIN32
            const char* home = std::getenv("USERPROFILE");
#else
            const char* home = std::getenv("HOME");
#endif
            start = home ? fs::path(home) : app_;
        }
        asl_.open(std::string("Select the folder with your ") + g.name + " files", hint, start);
        ov_ = Overlay::Folder;
    }
    // the copy of the player's files (a CD image is read: it can take a while), in a thread
    void beginCopy(const fs::path& folder) {
        const wm::GameEntry& g = jobGame();
        settings_.set("files_folder", wm::utf8Of(folder));
        settings_.save();
        if (worker_.joinable()) worker_.join();
        workDone_ = false; workOk_ = false; workErr_.clear();
        step_ = "Copying your files into games/" + std::string(g.id); fraction_ = 0;
        const std::string from = wm::utf8Of(folder), app = wm::utf8Of(app_);
        auto importFn = g.importFiles;
        worker_ = std::thread([this, importFn, from, app] { std::string e; workOk_ = importFn(app, from, e); workErr_ = e; workDone_ = true; });
        ov_ = Overlay::Copying;
    }
    // the work of the first start: the game with --prepare (no window), its progress read from a file
    void beginPrepare(const wm::GameEntry& g) {
        std::error_code ec;
        fs::remove(wm::prepareFile(app_, g.id), ec);
        const fs::path exe = app_ / (std::string("widemarks") + wm::exeSuffix());
        const fs::path log = wm::gameFolder(app_, g.id) / "last_run.log";
        fs::create_directories(log.parent_path(), ec);
        wm::writeFile(log, "");
        if (worker_.joinable()) worker_.join();
        workDone_ = false; workCode_ = 0;
        step_ = "Starting"; fraction_ = 0;
        const std::vector<std::string> argv{wm::utf8Of(exe), "--game", g.id, "--launcher", "--prepare"};
        const std::string logFile = wm::utf8Of(log);
        worker_ = std::thread([this, argv, logFile] { workCode_ = wm::runProcess(argv, logFile); workDone_ = true; });
        ov_ = Overlay::Preparing;
    }
    void pollWork() {
        if (ov_ == Overlay::Preparing) {
            double f = 0; std::string t, kind; bool err = false;
            if (wm::readProgress(wm::prepareFile(app_, jobGame().id), f, t, err, &kind) && !err) {
                // the question of the remastered tracks (roadmap 10): the game waits for the answer of this requester
                if (kind == "ask" || kind == "tell") {
                    const wm::GameEntry& g = jobGame();
                    showEasy(std::string(g.name) + " Recomp " + g.version + " - remastered tracks", t,
                             kind == "ask" ? std::vector<std::string>{"Prepare", "Skip"} : std::vector<std::string>{"OK"});
                    questionChoice_ = kind == "ask";
                    ov_ = Overlay::Question;
                    // (the file still holds the question until the game writes its next step: not shown twice)
                    std::error_code ec;
                    wm::writeProgress(wm::prepareFile(app_, g.id), f, "Waiting for your answer");
                } else { fraction_ = f; step_ = t; }
            }
        }
        if (ov_ == Overlay::Question) return;           // the game waits: its end is read after the answer
        if (!workDone_ || !worker_.joinable()) return;
        worker_.join();
        const wm::GameEntry& g = jobGame();
        if (ov_ == Overlay::Copying) {
            wm::page::useFont(app_);                             // topaz 8 of a Kickstart ROM among the files, if any
            if (workOk_) beginPrepare(g);
            else showError(firstStartTitle(g), "These files cannot be used:\n" + workErr_ + "\n\n" + g.needs,
                           {"Choose another folder", "Cancel"}, Overlay::Folder);
        } else if (ov_ == Overlay::Preparing) {
            double f = 0; std::string t; bool err = false;
            const bool have = wm::readProgress(wm::prepareFile(app_, g.id), f, t, err);
            if (workCode_ == wm::kExitPrepared) {
                ov_ = Overlay::None;
                note_ = std::string(g.name) + " Recomp " + g.version + " is ready";
                refresh();
            } else {
                std::string body = "WideMarks could not prepare " + std::string(g.name) + " on this computer.\n\n";
                if (have && err) body += t;
                else if (workCode_ < 0) body += "The game process could not be started.";
                else body += "The game process ended with code " + std::to_string(workCode_) + ".";
                body += "\n\nMessages: games/" + std::string(g.id) + "/last_run.log";
                showError(firstStartTitle(g), body, {"OK"}, Overlay::None);
                refresh();
            }
        }
    }
    bool working() const { return ov_ == Overlay::Copying || ov_ == Overlay::Preparing; }
    bool questionChoice_ = false;                                // the question has PREPARE / SKIP (else only OK)

    // the answer of an easy requester (button b)
    void easyAnswer(int b) {
        if (ov_ == Overlay::Needs) {
            if (b == 0) openFolderRequester(); else { ov_ = Overlay::None; refresh(); }
        } else if (ov_ == Overlay::Error) {
            if (b == 0 && easyNext_ == Overlay::Folder) openFolderRequester(); else { ov_ = Overlay::None; refresh(); }
        } else if (ov_ == Overlay::Question) {
            wm::writeAnswer(wm::answerFile(app_, jobGame().id), questionChoice_ && b == 0 ? "prepare" : "skip");
            ov_ = Overlay::Preparing;
        } else if (ov_ == Overlay::Confirm) {
            ov_ = Overlay::None;
            if (b != 0) return;                                  // Cancel: back to OPTIONS, nothing written
            for (int k = 0; k < 2; ++k) if (pending_[k]) wm::requestFirstBoot(app_, games()[size_t(k)]->id, true);
            restart_ = true;
            running_ = false;
        }
    }

    // OK in OPTIONS with games checked: what happens, Restart / Cancel
    void showConfirm() {
        std::string list;
        for (int k = 0; k < 2; ++k)
            if (pending_[k]) list += std::string("  * ") + games()[size_t(k)]->name + " Recomp " + games()[size_t(k)]->version + "\n";
        showEasy("WideMarks Options",
                 "With these games selected the WideMarks launcher will restart now:\n" + list +
                 "\nTheir copy of your game files is removed. At their next start each of them has to be prepared again "
                 "(a few minutes): WideMarks will ask again for the folder of your ORIGINAL game files, so you will "
                 "need them again.\n\nRestart the launcher now?",
                 {"Restart", "Cancel"});
        ov_ = Overlay::Confirm;
    }

    // events while a requester is open (the launcher behind waits)
    void handleOverlay(const SDL_Event& ev) {
        int x = 0, y = 0;
        switch (ev.type) {
            case SDL_QUIT: if (!working()) running_ = false; return;    // the work of a first start cannot be cut short
            case SDL_CONTROLLERDEVICEADDED: SDL_GameControllerOpen(ev.cdevice.which); return;
            default: break;
        }
        if (ov_ == Overlay::Folder) {
            switch (ev.type) {
                case SDL_MOUSEMOTION: if (pictureAt(ev.motion.windowID, x, y)) asl_.mouseMove(x, y); break;
                case SDL_MOUSEBUTTONDOWN:
                    if (ev.button.button == SDL_BUTTON_LEFT && pictureAt(ev.button.windowID, x, y)) asl_.mouseDown(x, y);
                    break;
                case SDL_MOUSEBUTTONUP:
                    if (ev.button.button == SDL_BUTTON_LEFT && pictureAt(ev.button.windowID, x, y)) asl_.mouseUp(x, y);
                    break;
                case SDL_MOUSEWHEEL: asl_.wheel(ev.wheel.y); break;
                case SDL_KEYDOWN: asl_.key(ev.key.keysym.sym); break;
                case SDL_TEXTINPUT: asl_.textInput(ev.text.text); break;
                case SDL_CONTROLLERBUTTONDOWN: asl_.pad(ev.cbutton.button); break;
                default: break;
            }
            if (!asl_.active()) {
                if (asl_.result() == wm::req::DrawerRequester::Result::Ok) beginCopy(asl_.chosen());
                else showNeeds(jobGame(), "");
            }
            return;
        }
        if (ov_ != Overlay::Needs && ov_ != Overlay::Error && ov_ != Overlay::Confirm && ov_ != Overlay::Question) return;   // copying, preparing: nothing to choose
        const int n = int(easy_.buttons.size());
        switch (ev.type) {
            case SDL_MOUSEMOTION:
                if (pictureAt(ev.motion.windowID, x, y)) { const int b = easy_.at(x, y); if (b >= 0) easyFocus_ = b; }
                break;
            case SDL_MOUSEBUTTONDOWN:
                if (ev.button.button == SDL_BUTTON_LEFT && pictureAt(ev.button.windowID, x, y)) easyPressed_ = easy_.at(x, y);
                break;
            case SDL_MOUSEBUTTONUP:
                if (ev.button.button == SDL_BUTTON_LEFT) {
                    const int p = easyPressed_;
                    easyPressed_ = -1;
                    if (p >= 0 && pictureAt(ev.button.windowID, x, y) && easy_.at(x, y) == p) easyAnswer(p);
                }
                break;
            case SDL_KEYDOWN:
                switch (ev.key.keysym.sym) {
                    case SDLK_LEFT: easyFocus_ = std::max(0, easyFocus_ - 1); break;
                    case SDLK_RIGHT: case SDLK_TAB: easyFocus_ = std::min(n - 1, easyFocus_ + 1); break;
                    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: if (!ev.key.repeat) easyAnswer(easyFocus_); break;
                    case SDLK_ESCAPE: if (!ev.key.repeat) easyAnswer(n - 1); break;
                    default: break;
                }
                break;
            case SDL_CONTROLLERBUTTONDOWN:
                switch (ev.cbutton.button) {
                    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: easyFocus_ = std::max(0, easyFocus_ - 1); break;
                    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: easyFocus_ = std::min(n - 1, easyFocus_ + 1); break;
                    case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_START: easyAnswer(easyFocus_); break;
                    case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_BACK: easyAnswer(n - 1); break;
                    default: break;
                }
                break;
            default: break;
        }
    }

    void drawOverlay(std::vector<dm::Rgb>& px) {
        switch (ov_) {
            case Overlay::Needs: case Overlay::Error: case Overlay::Confirm: case Overlay::Question: easy_.draw(px, easyFocus_, easyPressed_); break;
            case Overlay::Folder: asl_.draw(px, tick_); break;
            case Overlay::Copying: case Overlay::Preparing: {
                const wm::GameEntry& g = jobGame();
                std::vector<std::string> head{std::string("Preparing ") + g.name + " Recomp " + g.version + " for this computer",
                                              "Only at the first start and after an update"};
                const bool copying = ov_ == Overlay::Copying;
                wm::req::progress(px, firstStartTitle(g), head, step_, copying ? 0.0 : fraction_, tick_,
                                  copying ? "Reading your files" : "The remastered tracks use the graphics card: a few minutes");
                break;
            }
            default: break;
        }
    }

    void act(int t) {
        if (t == kNone) return;
        switch (t) {
            case kTile0: case kTile1: if (enabled(t)) startGame(t); break;
            case kOptions:
                options_ = true; optFocus_ = kOptCheck0;
                for (int k = 0; k < 2; ++k) pending_[k] = tracksPending_[k] = false;
                break;
            case kQuit: case kScreenClose: case kWindowClose: running_ = false; break;
            case kScreenDepth: if (video_.window()) SDL_MinimizeWindow(video_.window()); break;
            case kOptCheck0: case kOptCheck1: pending_[t - kOptCheck0] = !pending_[t - kOptCheck0]; break;
            case kOptTrack0: case kOptTrack1:
                if (tracksOffer(t - kOptTrack0)) tracksPending_[t - kOptTrack0] = !tracksPending_[t - kOptTrack0];
                break;
            case kOptOk: {
                // the remastered tracks: asked in install.ini, made at the next start of the game (from this launcher:
                // the check of the graphics card and its question first, as at the first start)
                std::string made;
                for (int k = 0; k < 2; ++k)
                    if (tracksPending_[k] && !pending_[k] && wm::requestTracks(wm::utf8Of(wm::gameFolder(app_, games()[size_t(k)]->id))))
                        made += (made.empty() ? "" : " and ") + std::string(games()[size_t(k)]->name);
                for (int k = 0; k < 2; ++k) tracksPending_[k] = false;
                if (!made.empty()) note_ = "Remastered tracks of " + made + ": made at the next start";
                if (pending_[0] || pending_[1]) { showConfirm(); break; }
                options_ = false; refresh();
                break;
            }
            case kOptClose: options_ = false; for (int k = 0; k < 2; ++k) pending_[k] = tracksPending_[k] = false; refresh(); break;
            default: break;
        }
    }

    // keyboard and controller: a move in the grid of the buttons (tiles above, buttons below)
    void move(int dx, int dy) {
        if (options_) {
            static const int order[] = {kOptCheck0, kOptCheck1, kOptTrack0, kOptTrack1, kOptOk};
            int i = 0;
            while (order[i] != optFocus_) ++i;
            const int step = dx + dy > 0 ? 1 : -1;
            do i = std::clamp(i + step, 0, 4);                   // the tracks of a game that has them: skipped
            while ((order[i] == kOptTrack0 || order[i] == kOptTrack1) && !tracksOffer(order[i] - kOptTrack0) && i > 0 && i < 4);
            optFocus_ = order[i];
            return;
        }
        auto centre = [](int t) { const Rect r = t <= kTile1 ? tileRect(t) : buttonRect(t - kTrackEditor); return (r.x0 + r.x1) / 2; };
        auto nearest = [&](int from, int to, int x) {
            int best = kNone, bd = 1 << 30;
            for (int t = from; t <= to; ++t) if (enabled(t) && std::abs(centre(t) - x) < bd) { bd = std::abs(centre(t) - x); best = t; }
            return best;
        };
        const bool top = focus_ <= kTile1;
        if (dy) {
            const int n = top ? (dy > 0 ? nearest(kTrackEditor, kQuit, centre(focus_)) : kNone)
                              : (dy < 0 ? nearest(kTile0, kTile1, centre(focus_)) : kNone);
            if (n != kNone) focus_ = n;
            return;
        }
        const int lo = top ? kTile0 : kTrackEditor, hi = top ? kTile1 : kQuit;
        for (int t = focus_ + dx; t >= lo && t <= hi; t += dx) if (enabled(t)) { focus_ = t; return; }
    }
    void accept() { act(options_ ? optFocus_ : focus_); }
    void back() { if (options_) act(kOptClose); }

    void stick(int axis, int value) {
        const int dir = value < -20000 ? -1 : value > 20000 ? 1 : (value > -12000 && value < 12000 ? 0 : stickDir_[axis]);
        if (dir == stickDir_[axis]) return;
        stickDir_[axis] = dir;
        if (dir) move(axis == 0 ? dir : 0, axis == 1 ? dir : 0);
    }

    void handle(const SDL_Event& ev) {
        if (ov_ != Overlay::None) { handleOverlay(ev); return; }
        switch (ev.type) {
            case SDL_QUIT: running_ = false; break;
            case SDL_CONTROLLERDEVICEADDED: SDL_GameControllerOpen(ev.cdevice.which); break;
            case SDL_KEYDOWN:
                switch (ev.key.keysym.scancode) {
                    case SDL_SCANCODE_LEFT: case SDL_SCANCODE_KP_4: move(-1, 0); break;
                    case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_KP_6: move(1, 0); break;
                    case SDL_SCANCODE_UP: case SDL_SCANCODE_KP_8: move(0, -1); break;
                    case SDL_SCANCODE_DOWN: case SDL_SCANCODE_KP_2: move(0, 1); break;
                    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_RCTRL:
                        if (!ev.key.repeat) accept();
                        break;
                    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_RSHIFT: if (!ev.key.repeat) back(); break;
                    default: break;
                }
                break;
            case SDL_CONTROLLERBUTTONDOWN:
                switch (ev.cbutton.button) {
                    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: move(-1, 0); break;
                    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: move(1, 0); break;
                    case SDL_CONTROLLER_BUTTON_DPAD_UP: move(0, -1); break;
                    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: move(0, 1); break;
                    case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_START: accept(); break;
                    case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_BACK: back(); break;
                    default: break;
                }
                break;
            case SDL_CONTROLLERAXISMOTION:
                if (ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX) stick(0, ev.caxis.value);
                else if (ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) stick(1, ev.caxis.value);
                break;
            case SDL_MOUSEMOTION: {
                int x = 0, y = 0;
                if (!pictureAt(ev.motion.windowID, x, y)) break;
                const int t = targetAt(x, y);
                if (options_) { if ((t >= kOptCheck0 && t <= kOptOk) || ((t == kOptTrack0 || t == kOptTrack1) && tracksOffer(t - kOptTrack0))) optFocus_ = t; }
                else if (t != kNone && t < kScreenDepth && enabled(t)) focus_ = t;
                break;
            }
            case SDL_MOUSEBUTTONDOWN:
                if (ev.button.button == SDL_BUTTON_LEFT) {
                    int x = 0, y = 0;
                    if (!pictureAt(ev.button.windowID, x, y)) break;
                    const int t = targetAt(x, y);
                    pressed_ = (t == kNone || (t < kScreenDepth && !enabled(t))) ? kNone : t;
                } else if (ev.button.button == SDL_BUTTON_RIGHT) back();
                break;
            case SDL_MOUSEBUTTONUP:
                if (ev.button.button == SDL_BUTTON_LEFT && pressed_ != kNone) {
                    int x = 0, y = 0;
                    const int t = pressed_;
                    pressed_ = kNone;
                    if (pictureAt(ev.button.windowID, x, y) && targetAt(x, y) == t) act(t);   // released over it: as on the Workbench
                }
                break;
            default: break;
        }
    }

    // ---------------------------------------------------------------- drawing
    // Intuition's ghosting of a disabled gadget: a pattern of dots in the black pen over it
    static void ghost(std::vector<dm::Rgb>& px, const Rect& r) {
        for (int y = r.y0 + 2; y < r.y1 - 1; y += 2)
            for (int x = r.x0 + 2 + ((y / 2) % 2 ? 2 : 0); x < r.x1 - 1; x += 4) { plot(px, x, y, kBlack); plot(px, x, y + 1, kBlack); }
    }

    // a push button of the Workbench: raised; held down (or chosen with the keys) recessed and blue
    static void button(std::vector<dm::Rgb>& px, const Rect& r, const std::string& label, bool on, bool down, bool disabled) {
        const bool blue = !disabled && (on || down);
        fill(px, r, blue ? kBlue : kGrey);
        bevel(px, r, blue);
        textCentred(px, (r.x0 + r.x1) / 2 + 1, r.y0 + 6, label, blue ? kWhite : kBlack);
        if (disabled) ghost(px, r);
    }

    void drawTile(std::vector<dm::Rgb>& px, int i) {
        const Tile& t = tiles_[size_t(i)];
        const Rect r = tileRect(i);
        const bool on = !options_ && ov_ == Overlay::None && focus_ == i, down = pressed_ == i;
        fill(px, r, on || down ? kBlue : kGrey);
        bevel(px, r, on || down);
        const Rect img{r.x0 + 8, r.y0 + 8, r.x0 + 8 + wm::art::kTile - 1, r.y0 + 8 + wm::art::kTile - 1};
        if (!t.pic.empty() && t.state != wm::GameState::NeedsGameFiles) {
            for (int y = 0; y < wm::art::kTile; ++y)
                std::copy(t.pic.begin() + y * wm::art::kTile, t.pic.begin() + (y + 1) * wm::art::kTile, px.begin() + (img.y0 + y) * kW + img.x0);
        } else {
            // no picture yet: it is made from the player's files at the first start of the game
            fill(px, img, kGrey);
            const int cx = (img.x0 + img.x1) / 2, cy = (img.y0 + img.y1) / 2;
            const bool files = t.state == wm::GameState::NeedsGameFiles;
            textCentred(px, cx, cy - 34, t.game->name, kBlack);
            textCentred(px, cx, cy + 2, files ? "Your game files" : "Prepared at", kBlack);
            textCentred(px, cx, cy + 20, files ? "are needed" : "its next start", kBlack);
        }
        bevel(px, {img.x0 - 2, img.y0 - 2, img.x1 + 2, img.y1 + 2}, true);
        const std::string cap = caption(t);
        const int cw = textWidth(cap), cx = (r.x0 + r.x1) / 2, cy = r.y1 + 12;
        if (on) fill(px, {cx - cw / 2 - 4, cy - 2, cx + cw / 2 + 4, cy + 17}, kBlue);
        textCentred(px, cx, cy, cap, on ? kWhite : kBlack);
    }

    // the OPTIONS window, over the launcher window: same look, close gadget (closes it) and depth gadget (scenery)
    void drawOptions(std::vector<dm::Rgb>& px) {
        namespace A = wm::page::a;
        const int X0 = kOX0, Y0 = kOY0, X1 = kOX1, Y1 = kOY1, TB = Y0 + 10;
        A::rect(px, X0, Y0, X1, Y1, kBlue);
        A::poly(px, {{X0, Y1}, {X0, Y0}, {X1, Y0}}, kWhite);
        A::poly(px, {{X1, Y0}, {X1, Y1}, {X0, Y1}}, kBlack);
        if (pressed_ == kOptClose) A::rect(px, X0 + 1, Y0 + 1, X0 + 18, TB, kBlack), A::rect(px, X0 + 2, Y0 + 2, X0 + 18, TB, kBlue);
        A::rect(px, X0 + 19, Y0 + 1, X0 + 19, TB, kBlack); A::rect(px, X0 + 20, Y0 + 1, X0 + 20, TB, kWhite);
        A::rect(px, X0 + 7, Y0 + 3, X0 + 11, Y0 + 7, kWhite); A::frame(px, X0 + 7, Y0 + 3, X0 + 11, Y0 + 7, kBlack);
        A::rect(px, X1 - 24, Y0 + 1, X1 - 24, TB, kBlack); A::rect(px, X1 - 23, Y0 + 1, X1 - 23, TB, kWhite);
        A::depthIcon(px, X1 - 19, Y0 + 1);
        text(px, X0 + 26, (Y0 + 2) * 2, "WideMarks Options", kBlack);
        // inside: grey with a thin border, as a window without scrollers
        const int IX0 = X0 + 4, IY0 = TB + 1, IX1 = X1 - 4, IY1 = Y1 - 2;
        A::poly(px, {{IX0 - 1, IY1 + 1}, {IX0 - 1, IY0 - 1}, {IX1 + 1, IY0 - 1}}, kBlack);
        A::poly(px, {{IX1 + 1, IY0 - 1}, {IX1 + 1, IY1 + 1}, {IX0 - 1, IY1 + 1}}, kWhite);
        A::rect(px, IX0, IY0, IX1, IY1, kGrey);
        text(px, X0 + 24, (Y0 + 16) * 2, "Prepare again from the original files:", kBlack);
        for (int k = 0; k < 2; ++k) {
            const auto* g = games()[size_t(k)];
            const Rect c = optCheck(k);
            fill(px, c, kGrey);
            bevel(px, c, false);
            if (pending_[k]) {                                     // the check mark of the Workbench 3.1
                const int x = c.x0, y = c.y0 / 2;
                for (int o = 0; o < 2; ++o) A::poly(px, {{x + 6 + o, y + 5}, {x + 10 + o, y + 8}, {x + 18 + o, y + 2}}, kBlack);
            }
            const std::string label = std::string(g->name) + " Recomp " + g->version;
            const bool on = optFocus_ == kOptCheck0 + k;
            const int lx = c.x1 + 12, ly = c.y0 + 3;
            if (on) fill(px, {lx - 4, ly - 2, lx + textWidth(label) + 3, ly + 17}, kBlue);
            text(px, lx, ly, label, on ? kWhite : kBlack);
        }
        text(px, X0 + 24, (Y0 + 70) * 2, "The launcher restarts; the game will ask", kBlack);
        text(px, X0 + 24, (Y0 + 80) * 2, "again for your original game files.", kBlack);
        // roadmap 10: the remastered tracks a first start left out (SUPER HI-RES comes with them)
        text(px, X0 + 24, (Y0 + 100) * 2, "Make the remastered tracks (SUPER HI-RES):", kBlack);
        for (int k = 0; k < 2; ++k) {
            const auto* g = games()[size_t(k)];
            const Rect c = optCheck(k + 2);
            const bool offer = tracksOffer(k);
            const std::string st = wm::tracksStateOf(wm::utf8Of(wm::gameFolder(app_, g->id)));
            fill(px, c, kGrey);
            bevel(px, c, false);
            if (tracksPending_[k]) {
                const int x = c.x0, y = c.y0 / 2;
                for (int o = 0; o < 2; ++o) A::poly(px, {{x + 6 + o, y + 5}, {x + 10 + o, y + 8}, {x + 18 + o, y + 2}}, kBlack);
            }
            const std::string label = std::string(g->name) + (st == "done" ? ": made" : st == "retry" ? ": at the next start"
                                      : st.empty() ? ": not prepared yet" : st == "skipped" ? ": left out" : st == "unsuited" ? ": no graphics card"
                                      : st == "missing" ? ": no upscaler" : ": failed");
            const bool on = optFocus_ == kOptTrack0 + k;
            const int lx = c.x1 + 12, ly = c.y0 + 3;
            if (on) fill(px, {lx - 4, ly - 2, lx + textWidth(label) + 3, ly + 17}, kBlue);
            text(px, lx, ly, label, on ? kWhite : offer ? kBlack : kBlue);   // (blue: switched off, as on the Workbench)
        }
        button(px, optOk(), "OK", optFocus_ == kOptOk, pressed_ == kOptOk, false);
    }

    void draw() {
        auto& px = video_.frame();
        const int pg = pressed_ == kScreenDepth ? int(Gadget::ScreenDepth) : pressed_ == kScreenClose ? int(Gadget::ScreenClose)
                     : pressed_ == kWindowClose ? int(Gadget::WindowClose) : -1;
        desktop(px, std::string("WIDEMARKS ") + WM_VERSION_STRING + " LAUNCHER", windowTitle(), pg, ov_ == Overlay::None);
        for (int i = 0; i < int(tiles_.size()); ++i) drawTile(px, i);
        static const char* labels[] = {"TRACK EDITOR", "MULTIPLAYER", "OPTIONS", "QUIT"};
        for (int b = 0; b < 4; ++b)
            button(px, buttonRect(b), labels[b], !options_ && ov_ == Overlay::None && focus_ == kTrackEditor + b, pressed_ == kTrackEditor + b, !enabled(kTrackEditor + b));
        if (options_) drawOptions(px);
        if (ov_ != Overlay::None) drawOverlay(px);
    }
};
} // namespace

int main(int argc, char** argv) {
    std::vector<std::string> args(argv + (argc > 0 ? 1 : 0), argv + argc);
    if (!args.empty() && args[0] == "--prepare") return wm::prepareQuietly(appFolder(), {args.begin() + 1, args.end()});
    // a game directly: widemarks --game <id> [options of the game]
    for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--version") { std::printf("WideMarks %s\n", WM_VERSION_STRING); return 0; }
        if (args[i] == "--help" || args[i] == "-h") { message(usage(), false); return 0; }
        if (args[i] == "--list") { for (const auto* g : games()) std::printf("%s\t%s%s\n", g->id, g->name, g->available ? "" : " (not yet available)"); return 0; }
        if (args[i] == "--game") {
            const std::string id = i + 1 < args.size() ? args[i + 1] : "";
            const wm::GameEntry* g = findGame(id);
            if (!g || !g->available) { message("Unknown game: " + id + "\n\n" + usage(), true); return 2; }
            wm::GameArgs ga;
            ga.appDir = appFolder();
            ga.args.assign(args.begin() + long(i) + 2, args.end());
            ga.args.insert(ga.args.begin(), args.begin(), args.begin() + long(i));      // options written before --game
            if (std::find(ga.args.begin(), ga.args.end(), "--launcher") == ga.args.end()) logToLauncherData(id);
            return g->run(ga);
        }
    }
    dm::Video::hints();                              // before SDL_Init: real pixels with Windows display scaling
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) { std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) std::fprintf(stderr, "no game controllers: %s\n", SDL_GetError());
    int rc = 0;
    // OPTIONS can ask the launcher to start again (games to prepare again from the original files)
    do {
        Launcher launcher(appFolder());
        rc = launcher.run();
    } while (rc == Launcher::kRestart);
    SDL_Quit();
    return rc;
}

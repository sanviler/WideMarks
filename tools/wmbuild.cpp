// wmbuild: the first start of a game without a window (tests, CI, and players without a display at hand).
// Usage: wmbuild <folder of widemarks> [--game skidmarks|ussm] [--import <folder with the game files>] [--force]
//                [--from-gripmarks <folder of Gripmarks 0.7>]   (its game files and remastered tracks, copied)
//        wmbuild <folder of widemarks> --selftest   (checks the shipped C compiler: no game files needed)
// The game is prepared in <folder of widemarks>/games/<game>, as the application does it.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "build/toolchain.h"
#include "os/paths.h"
#include "sk/build.h"
#include "us/build.h"
#include <cstdio>
#include <string>

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: wmbuild <folder of widemarks> [--game skidmarks] [--import <folder>] [--force] | --selftest\n"); return 1; }
    const std::string app = argv[1];
    std::string game = "skidmarks", from, gripmarks, err, why;
    bool force = false, selftest = false;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--import" && i + 1 < argc) from = argv[++i];
        else if (a == "--game" && i + 1 < argc) game = argv[++i];
        else if (a == "--from-gripmarks" && i + 1 < argc) gripmarks = argv[++i];
        else if (a == "--force") force = true;
        else if (a == "--selftest") selftest = true;
    }
    if (selftest) {
        std::printf("compiler: %s\n", wm::describe(wm::findCompiler(app)).c_str());
        const std::string work = wm::utf8Of(wm::pathOf(app) / "build" / "selftest"), logf = wm::utf8Of(wm::pathOf(app) / "build" / "build.log");
        std::filesystem::create_directories(wm::pathOf(app) / "build");
        if (!wm::selfTest(app, work, logf, [&](const std::string& l) { std::printf("%s\n", l.c_str()); }, err)) {
            std::fprintf(stderr, "self test failed: %s\n", err.c_str()); return 1;
        }
        std::printf("self test passed\n");
        return 0;
    }
    if (game == "ussm") {
        us::Installer inst(app, wm::utf8Of(wm::gameFolder(wm::pathOf(app), game)));
        if (!from.empty() && !inst.importGameFiles(from, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        auto state = inst.check(why);
        std::printf("state: %s (compiler: %s)\n", why.c_str(), inst.compilerDescription().c_str());
        if (state == us::Installer::State::NeedsGameFiles) return 2;
        if (state == us::Installer::State::NeedsBuild || force) {
            int last = -1;
            if (!inst.build([&](const std::string& t, double f) { const int pc = int(f * 100); if (pc != last) { last = pc; std::printf("%3d%%  %s\n", pc, t.c_str()); std::fflush(stdout); } }, err)) {
                std::fprintf(stderr, "%s\n", err.c_str()); return 1;
            }
            state = inst.check(why);
            std::printf("state: %s\n", why.c_str());
        }
        if (!inst.loadGameCode(err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        std::printf("game code loaded\n");
        return state == us::Installer::State::Ready ? 0 : 1;
    }
    if (game != "skidmarks") { std::fprintf(stderr, "unknown game: %s (games: skidmarks, ussm)\n", game.c_str()); return 1; }
    sk::Installer inst(app, wm::utf8Of(wm::gameFolder(wm::pathOf(app), game)));
    if (!gripmarks.empty()) {
        std::string note;
        if (!inst.takeOverGripmarks(gripmarks, false, note)) { std::fprintf(stderr, "nothing taken from %s %s\n", gripmarks.c_str(), note.c_str()); return 1; }
        std::printf("%s\n", note.c_str());
    }
    if (!from.empty() && !inst.importGameFiles(from, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    auto state = inst.check(why);
    std::printf("state: %s (compiler: %s)\n", why.c_str(), inst.compilerDescription().c_str());
    if (state == sk::Installer::State::NeedsGameFiles) return 2;
    if (state == sk::Installer::State::NeedsBuild || force) {
        int last = -1;
        if (!inst.build([&](const std::string& t, double f) { const int pc = int(f * 100); if (pc != last) { last = pc; std::printf("%3d%%  %s\n", pc, t.c_str()); std::fflush(stdout); } }, err)) {
            std::fprintf(stderr, "%s\n", err.c_str()); return 1;
        }
        state = inst.check(why);
        std::printf("state: %s\n", why.c_str());
    }
    if (!inst.loadGameCode(err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    std::printf("game code loaded; remastered tracks: %s\n", inst.tracksRemastered() ? "yes" : "no");
    return state == sk::Installer::State::Ready ? 0 : 1;
}

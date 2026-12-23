// SkidMarks Recomp: the first start (see build.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/topaz.h"
#include "sk/build.h"
#include "build/toolchain.h"
#include "os/env.h"
#include "build/trackcrisp.h"
#include "build/trackpool.h"
#include "amiga/machine.h"
#include "formats/hunk.h"
#include "sk/files.h"
#include "sk/game.h"
#include "sk/options.h"
#include "sk/program.h"
#include "sk/trackart.h"
#include "platform/png_read.h"
#include "platform/png_write.h"
#include "platform/sha256.h"
#include "recomp/m68krecomp.h"
#include "recomp_rt_text.h"
#include "sk_version.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

namespace fs = std::filesystem;

namespace sk {

namespace {

// bump when the recompiler changes what it writes (the module is then rebuilt even within the same version)
constexpr const char* kRecompilerVersion = "5";      // 2: controls of players 3 and 4 (patches at $13DA4, $13FC4); 3: their start ($FC74); 4: shadows ($75BE); 5: crashes ($138CC)
constexpr int kGenFiles = 8;
// bump when the remastered tracks are made in another way (upscaler, models, blend, trackcrisp): they are made again.
// Version 1: the pipeline of Gripmarks 0.7.x (an install.ini of Gripmarks 0.7 with tracks=done counts as version 1).
constexpr const char* kTracksVersion = wm::kTrackPoolVersion;

fs::path P(const std::string& utf8) { return wm::pathOf(utf8); }
std::string S(const fs::path& p) { return wm::utf8Of(p); }
using wm::readFile; using wm::writeFile; using wm::fileSha; using wm::runProcess;

} // namespace

// ------------------------------------------------------------------ installer
Installer::Installer(std::string appDir, std::string gameDir) : app_(std::move(appDir)), base_(std::move(gameDir)) { useMachine(); loadIni(); wm::topaz::use(S(P(base_) / "topaz8.bin")); }

std::string Installer::gameDataDir() const { return S(P(base_) / "gamedata"); }
std::string Installer::logPath() const { return S(P(base_) / "build" / "build.log"); }
std::string Installer::remasteredDir() const { return S(P(base_) / "remastered"); }
bool Installer::tracksRemastered() const { auto it = ini_.find("tracks"); return it != ini_.end() && it->second == "done"; }
std::string Installer::tracksState() const { auto it = ini_.find("tracks"); return it != ini_.end() ? it->second : std::string(); }

bool Installer::tracksStillValid() const {
    auto get = [&](const char* k) { auto it = ini_.find(k); return it != ini_.end() ? it->second : std::string(); };
    if (get("tracks") != "done") return false;
    const std::string v = get("tracks_version");
    return v.empty() ? get("engine").rfind("0.7.", 0) == 0 : v == kTracksVersion;
}

// An install of Gripmarks (0.7): its copy of the game files and its remastered tracks are taken over, so the first
// start of SkidMarks Recomp does not ask for the files again and does not make the tracks again (a few minutes).
// The game code is made again (another version). Nothing of the old folder is deleted.
bool Installer::takeOverGripmarks(const std::string& oldDir, bool move, std::string& note) {
    std::error_code ec;
    const fs::path old = P(oldDir);
    if (fs::is_directory(P(gameDataDir()), ec) || !fs::is_directory(old / "gamedata", ec)) return false;
    std::string msg;
    auto& files = Files::instance();
    if (!files.locate({S(old / "gamedata")}, msg)) return false;
    std::map<std::string, std::string> oldIni;
    {
        std::ifstream f(old / "install.ini");
        for (std::string line; std::getline(f, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t eq = line.find('=');
            if (eq != std::string::npos && line[0] != '#') oldIni[line.substr(0, eq)] = line.substr(eq + 1);
        }
    }
    fs::create_directories(P(base_), ec);
    auto bring = [&](const fs::path& from, const fs::path& to) {
        if (!fs::exists(from, ec)) return true;
        if (move) { fs::rename(from, to, ec); if (!ec) return true; ec.clear(); }
        fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::skip_existing, ec);
        return !ec;
    };
    if (!bring(old / "gamedata", P(gameDataDir()))) { note = "cannot copy " + S(old / "gamedata") + ": " + ec.message(); return false; }
    const auto t = oldIni.find("tracks"), e = oldIni.find("engine");
    const bool tracks = t != oldIni.end() && t->second == "done" && e != oldIni.end() && e->second.rfind("0.7.", 0) == 0 &&
                        fs::is_directory(old / "remastered" / "tracks", ec) && bring(old / "remastered", P(remasteredDir()));
    loadIni();
    if (tracks) { ini_["tracks"] = "done"; ini_["tracks_version"] = kTracksVersion; }
    std::string err;
    saveIni(err);
    note = std::string(move ? "moved" : "copied") + " from the Gripmarks folder " + oldDir + ": game files" + (tracks ? " and remastered tracks" : "");
    log(note);
    return true;
}

void Installer::loadIni() {
    ini_.clear();
    std::ifstream f(P(base_) / "install.ini");
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t eq = line.find('=');
        if (eq != std::string::npos && line[0] != '#') ini_[line.substr(0, eq)] = line.substr(eq + 1);
    }
}

bool Installer::saveIni(std::string& err) const {
    std::ostringstream o;
    o << "# WideMarks: what the first start prepared on this computer. Delete this file to prepare the game again.\n";
    for (const auto& [k, v] : ini_) o << k << '=' << v << '\n';
    if (!writeFile(P(base_) / "install.ini", o.str())) { err = "cannot write install.ini in " + base_; return false; }
    return true;
}

void Installer::log(const std::string& line) const {
    std::error_code ec;
    fs::create_directories(P(base_) / "build", ec);
    std::ofstream f(P(logPath()), std::ios::app);
    const std::time_t t = std::time(nullptr);
    char ts[32]; std::strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
    f << ts << "  " << line << '\n';
}

std::string Installer::compilerDescription() const {
    return wm::describe(wm::findCompiler(app_));
}

Installer::State Installer::check(std::string& why) {
    std::error_code ec;
    if (!fs::is_directory(P(gameDataDir()), ec)) { why = "no game files yet (first start)"; return State::NeedsGameFiles; }
    std::string msg;
    if (!Files::instance().locate({gameDataDir()}, msg)) { why = "the copy of the game files is incomplete: " + msg; return State::NeedsGameFiles; }
    loadIni();
    const fs::path module = P(base_) / programModuleName();
    auto is = [&](const char* k, const std::string& v) { auto it = ini_.find(k); return it != ini_.end() && it->second == v; };
    if (!is("engine", SK_VERSION_STRING) || !is("abi", std::to_string(RC_ABI)) || !is("recompiler", kRecompilerVersion)) {
        why = "game code made by another version of WideMarks (or not made yet)"; return State::NeedsBuild;
    }
    if (!is("program", Files::instance().sha256("SkidMarks"))) { why = "the game files have changed"; return State::NeedsBuild; }
    if (!fs::is_regular_file(module, ec) || !is("module", fileSha(module))) { why = "the game code module is missing or damaged"; return State::NeedsBuild; }
    // the remastered tracks were not made (no upscaler at the first start) and the upscaler is there now: again
    if (is("tracks", "missing") && !wm::upscalerExe(app_).empty()) {
        why = "the upscaler is in tools/realesrgan now: remastered tracks"; return State::NeedsBuild;
    }
    // asked again from OPTIONS of the launcher (after skipped / unsuited / unavailable)
    if (is("tracks", "retry")) { why = "the remastered tracks were asked for again"; return State::NeedsBuild; }
    // the remastered tracks are in the pool shared with Ultimate Super Skidmarks (build/trackpool.h)
    if (is("tracks", "done"))
        for (int s = 0; s < kTrackSets; ++s)
            for (int t = 0; t < kTracksPerSet; ++t) {
                const std::string n = trackPictureName(s, t);
                if (n.empty() || !fs::is_regular_file(P(wm::trackPoolDir(app_)) / P(n), ec)) {
                    why = "remastered tracks missing in " + wm::trackPoolDir(app_); return State::NeedsBuild;
                }
            }
    why = "ready";
    return State::Ready;
}

bool Installer::importGameFiles(const std::string& folder, std::string& err) {
    auto& files = Files::instance();
    std::string msg;
    if (!files.locate({folder}, msg)) { err = msg; return false; }
    return importLocated(folder, err);
}

bool Installer::checkProgram(std::string& err) {
    amiga::Machine m;
    options().imageOnly = true;
    const bool ok = m.boot(err);
    options().imageOnly = false;
    return ok;
}

bool Installer::importLocated(const std::string& folder, std::string& err) {
    auto& files = Files::instance();
    std::string msg;
    std::error_code ec;
    fs::create_directories(P(gameDataDir()), ec);
    if (!files.exportAll(gameDataDir(), err)) return false;
    if (!files.locate({gameDataDir()}, msg)) { err = "the copy of the game files cannot be read back: " + msg; return false; }
    log("game files copied from " + folder + " to " + gameDataDir() + " (" + msg + ")");
    // the font of the system texts: topaz 8 of a Kickstart ROM among the player's files, or our own (ui/topaz.h)
    {
        std::string note;
        wm::topaz::install(folder, S(P(base_) / "topaz8.bin"), 40, note);
        wm::topaz::use(S(P(base_) / "topaz8.bin"));
        fontNote_ = note;
        log("menu font: " + note);
    }
    // the "gamedata" folder of a Gripmarks install: its remastered tracks too
    {
        const fs::path parent = P(folder).parent_path();
        std::string note;
        if (P(folder).filename() == "gamedata" && fs::is_directory(parent / "remastered" / "tracks", ec) && !tracksStillValid()) {
            std::ifstream f(parent / "install.ini");
            std::string all((std::istreambuf_iterator<char>(f)), {});
            if (all.find("tracks=done") != std::string::npos && all.find("engine=0.7.") != std::string::npos) {
                fs::copy(parent / "remastered", P(remasteredDir()), fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
                if (!ec) {
                    ini_["tracks"] = "done"; ini_["tracks_version"] = kTracksVersion;
                    std::string e2; saveIni(e2);
                    log("remastered tracks copied from the Gripmarks install " + S(parent));
                }
            }
        }
    }
    return true;
}

bool Installer::loadGameCode(std::string& err) {
    return loadProgramModule(S(P(base_) / programModuleName()), err);
}

bool Installer::selfTest(std::string& err) {
    return wm::selfTest(app_, S(P(base_) / "build" / "selftest"), logPath(), [this](const std::string& l) { log(l); }, err);
}

bool Installer::build(const Progress& progress, std::string& err) {
    auto fail = [&](const std::string& e) { err = e; log("ERROR: " + e); return false; };
    std::error_code ec;
    auto& files = Files::instance();
    if (!files.ready()) {
        std::string msg;
        if (!files.locate({gameDataDir()}, msg)) return fail(msg);
    }
    log(std::string("build of the game code, WideMarks ") + SK_VERSION_STRING + ", compiler: " + compilerDescription());
    // the remastered tracks (shared pool, build/trackpool.h): first the check of the graphics card and, if the work
    // is long or impossible, the question to the player, so that the rest of the first start runs unattended
    std::vector<wm::PoolTrack> trackSet;
    wm::TrackPlan plan;
    {
        std::string note;
        if (trackList(trackSet, note))
            plan = wm::planTracks(app_, wm::trackPoolDir(app_), trackSet, S(P(base_) / "build" / "tracks"), S(P(base_) / "build" / "upscaler.log"),
                                  ask_, progress, 0.01, [this](const std::string& l) { log(l); });
        else { plan.state = "unavailable"; log("remastered tracks: " + note); }
    }

    // 1. the program as the game runs it (loaded at its fixed address, patched), and its relocations
    progress("Reading the game program", 0.02);
    std::vector<uint8_t> image;
    {
        amiga::Machine m;
        m.log = [this](const std::string& s) { log(s); };
        sk::options().imageOnly = true;
        std::string e;
        const bool ok = m.boot(e);
        sk::options().imageOnly = false;
        if (!ok) return fail("the game program cannot be prepared: " + e);
        image.resize(kProgramSize);
        for (uint32_t a = 0; a < kProgramSize; ++a) image[a] = m.peek8(kProgramBase + a);
    }
    std::vector<uint8_t> exe;
    files.read("SkidMarks", exe);
    dm::hunk::Loaded hunk;
    std::string e;
    if (!dm::hunk::load(exe, kProgramBase, hunk, e)) return fail("SkidMarks: " + e);

    // 2. 68000 -> C
    progress("Translating the game code", 0.06);
    recomp::Options o;
    o.base = kProgramBase; o.codeEnd = kProgramBase + 0x2B65E; o.files = kGenFiles; o.name = "skid"; o.allEntries = true;
    std::vector<recomp::File> out;
    std::string summary;
    if (!recomp::recompile(image, {}, hunk.relocOffsets, o, out, summary, e)) return fail(e);
    log("recompiler: " + summary);
    const fs::path gen = P(base_) / "build" / "gen";
    fs::remove_all(gen, ec);
    fs::create_directories(gen / "amiga", ec);
    if (!writeFile(gen / "amiga" / "recomp_rt.h", wm::kRecompRtText)) return fail("cannot write " + S(gen));
    std::vector<std::string> sources;
    for (const recomp::File& f : out) {
        if (!writeFile(gen / P(f.name), f.text)) return fail("cannot write " + S(gen / P(f.name)));
        if (f.name.size() > 2 && f.name.compare(f.name.size() - 2, 2, ".c") == 0) sources.push_back(S(gen / P(f.name)));
    }

    // 3. C -> module
    unloadProgramModule();
    const fs::path module = P(base_) / programModuleName();
    const fs::path tmp = P(base_) / "build" / (std::string("new_") + programModuleName());
    fs::remove(tmp, ec);
    if (!wm::compileModule(wm::findCompiler(app_), S(gen), sources, S(tmp), logPath(), progress, err)) { log("ERROR: " + err); return false; }
    fs::remove(module, ec);
    fs::rename(tmp, module, ec);
    if (ec) return fail("cannot move the game code module next to the program: " + ec.message());
    if (!loadProgramModule(S(module), e)) return fail("the game code module was made but cannot be loaded: " + e);
    unloadProgramModule();
    // the translated program stays only in the module: the C files are not needed any more
    fs::remove_all(gen, ec);

    ini_["engine"] = SK_VERSION_STRING;
    ini_["abi"] = std::to_string(RC_ABI);
    ini_["recompiler"] = kRecompilerVersion;
    ini_["program"] = files.sha256("SkidMarks");
    ini_["module"] = fileSha(module);
    ini_["compiler"] = wm::findCompiler(app_).kind;
    if (!saveIni(err)) return false;

    // 4. remastered tracks (optional: the game runs with the original pictures without them)
    std::string note = plan.state;
    const bool tracks = plan.make && remasterTracks(progress, trackSet, plan.probe, note);
    // "missing": no upscaler in tools/realesrgan (made at the next start once it is there); "skipped" / "unsuited":
    // left out at the check (made again only when asked from OPTIONS of the launcher); "unavailable": it failed
    ini_["tracks"] = tracks ? "done" : plan.make ? "unavailable" : plan.state;
    if (tracks) ini_["tracks_version"] = wm::kTrackPoolVersion; else ini_.erase("tracks_version");
    log(std::string("remastered tracks: ") + (tracks ? "done" : "not made: " + note));
    if (!saveIni(err)) return false;
    progress("Ready", 1.0);
    log("build finished");
    return true;
}

// The remastered tracks go to the pool shared with Ultimate Super Skidmarks (build/trackpool.h): the 12 tracks of
// Skidmarks are also tracks of Super Skidmarks, whichever game is prepared first makes them. The pictures made
// before the pool (remastered/tracks/setN_trackM.png, same pipeline) are moved into it, not made again.
bool Installer::trackList(std::vector<wm::PoolTrack>& list, std::string& note) {
    std::error_code ec;
    const std::string pool = wm::trackPoolDir(app_);
    list.clear();
    const bool legacyValid = tracksStillValid();
    for (int s = 0; s < kTrackSets; ++s)
        for (int t = 0; t < kTracksPerSet; ++t) {
            wm::PoolTrack pt;
            std::string e;
            if (!trackFile(s, t, pt.raw, e)) { note = e; return false; }
            pt.key = wm::trackKey(pt.raw);
            const fs::path old = P(remasteredDir()) / "tracks" / legacyTrackPictureName(s, t);
            if (legacyValid && fs::is_regular_file(old, ec)) {
                // (already copied by Ultimate SuperSkidMarks Recomp if it was prepared first: only removed here)
                if (!wm::trackInPool(pool, pt.key)) {
                    fs::create_directories(P(pool), ec);
                    fs::copy_file(old, P(wm::trackPoolFile(pool, pt.key)), fs::copy_options::overwrite_existing, ec);
                }
                if (!ec && wm::trackInPool(pool, pt.key)) { fs::remove(old, ec); log("remastered tracks: " + legacyTrackPictureName(s, t) + " moved to the shared pool as " + pt.key); }
            }
            list.push_back(std::move(pt));
        }
    return true;
}

bool Installer::remasterTracks(const Progress& progress, const std::vector<wm::PoolTrack>& list, const wm::UpscaleProbe& probe, std::string& note) {
    const std::string pool = wm::trackPoolDir(app_);
    int made = 0;
    const bool ok = wm::fillTrackPool(app_, pool, list, S(P(base_) / "build" / "tracks"), S(P(base_) / "build" / "upscaler.log"), progress, 0.62, 0.99,
                                      [this](const std::string& l) { log(l); }, made, note, &probe);
    if (ok) log("remastered tracks: " + std::to_string(made) + " made, " + std::to_string(list.size() - size_t(made)) + " already in " + pool);
    return ok;
}

} // namespace sk

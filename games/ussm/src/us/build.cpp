// Ultimate SuperSkidMarks Recomp: the first start (see build.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/topaz.h"
#include "us/build.h"
#include "amiga/machine.h"
#include "formats/hunk.h"
#include "us/files.h"
#include "us/game.h"
#include "us/options.h"
#include "us/program.h"
#include "us/remaster.h"
#include "us/trackart.h"
#include "build/trackpool.h"
#include "os/paths.h"
#include "formats/crm.h"
#include <iterator>
#include "recomp/m68krecomp.h"
#include "recomp_rt_text.h"
#include "us_version.h"
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace us {

namespace {
// changes of the patches of the program or of the translation: the game code is made again
constexpr const char* kRecompilerVersion = "1";
constexpr int kGenFiles = 8;
constexpr uint32_t kCodeEnd = 0x355F2;          // after it: the data of the program (texts, tables)

fs::path P(const std::string& utf8) { return wm::pathOf(utf8); }
std::string S(const fs::path& p) { return wm::utf8Of(p); }
using wm::writeFile; using wm::fileSha;
} // namespace

Installer::Installer(std::string appDir, std::string gameDir) : app_(std::move(appDir)), base_(std::move(gameDir)) { useMachine(); loadIni(); wm::topaz::use(S(P(base_) / "topaz8.bin")); }

std::string Installer::gameDataDir() const { return S(P(base_) / "gamedata"); }
std::string Installer::logPath() const { return S(P(base_) / "build" / "build.log"); }
std::string Installer::compilerDescription() const { return wm::describe(wm::findCompiler(app_)); }
std::string Installer::tracksState() const { auto it = ini_.find("tracks"); return it != ini_.end() ? it->second : std::string(); }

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

Installer::State Installer::check(std::string& why) {
    std::error_code ec;
    if (!fs::is_directory(P(gameDataDir()), ec)) { why = "no game files yet (first start)"; return State::NeedsGameFiles; }
    std::string msg;
    if (!Files::instance().locate({gameDataDir()}, msg)) { why = "the copy of the game files is incomplete: " + msg; return State::NeedsGameFiles; }
    loadIni();
    const fs::path module = P(base_) / programModuleName();
    auto is = [&](const char* k, const std::string& v) { auto it = ini_.find(k); return it != ini_.end() && it->second == v; };
    if (!is("engine", US_VERSION_STRING) || !is("abi", std::to_string(RC_ABI)) || !is("recompiler", kRecompilerVersion)) {
        why = "game code made by another version of WideMarks (or not made yet)"; return State::NeedsBuild;
    }
    if (!is("program", Files::instance().sha256("skid2cd"))) { why = "the game files have changed"; return State::NeedsBuild; }
    if (!fs::is_regular_file(module, ec) || !is("module", fileSha(module))) { why = "the game code module is missing or damaged"; return State::NeedsBuild; }
    // the remastered tracks: not made (no upscaler at the first start) and the upscaler is there now; or some
    // missing in the pool shared with SkidMarks Recomp
    if (is("tracks", "missing") && !wm::upscalerExe(app_).empty()) { why = "the upscaler is in tools/realesrgan now: remastered tracks"; return State::NeedsBuild; }
    // asked again from OPTIONS of the launcher (after skipped / unsuited / unavailable)
    if (is("tracks", "retry")) { why = "the remastered tracks were asked for again"; return State::NeedsBuild; }
    if (is("tracks", "done"))
        for (int n = 0; n < kTracks; ++n) {
            std::vector<uint8_t> raw;
            std::string e;
            if (trackFile(n, raw, e) && !wm::trackInPool(wm::trackPoolDir(app_), wm::trackKey(raw))) {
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
    return importLocated(folder, msg, err);         // (msg: the folder of the game, or the CD image read)
}

bool Installer::checkProgram(std::string& err) {
    amiga::Machine m;
    options().imageOnly = true;
    const bool ok = m.boot(err);
    options().imageOnly = false;
    return ok;
}

bool Installer::importLocated(const std::string& folder, const std::string& from, std::string& err) {
    auto& files = Files::instance();
    std::string msg;
    std::error_code ec;
    fs::create_directories(P(gameDataDir()), ec);
    if (!files.exportAll(gameDataDir(), err)) return false;
    if (!files.locate({gameDataDir()}, msg)) { err = "the copy of the game files cannot be read back: " + msg; return false; }
    log("game files copied from " + folder + " to " + gameDataDir() + " (" + from + ")");
    // the font of the system texts: topaz 8 of a Kickstart ROM among the player's files, or our own (ui/topaz.h)
    {
        std::string note;
        wm::topaz::install(folder, S(P(base_) / "topaz8.bin"), 40, note);
        wm::topaz::use(S(P(base_) / "topaz8.bin"));
        fontNote_ = note;
        log("menu font: " + note);
    }
    return true;
}

bool Installer::loadGameCode(std::string& err) {
    return loadProgramModule(S(P(base_) / programModuleName()), err);
}

bool Installer::build(const Progress& progress, std::string& err) {
    auto fail = [&](const std::string& e) { err = e; log("ERROR: " + e); return false; };
    std::error_code ec;
    auto& files = Files::instance();
    if (!files.ready()) {
        std::string msg;
        if (!files.locate({gameDataDir()}, msg)) return fail(msg);
    }
    log(std::string("build of the game code, Ultimate SuperSkidMarks Recomp ") + US_VERSION_STRING + ", compiler: " + compilerDescription());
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

    progress("Reading the game program", 0.02);
    std::vector<uint8_t> image;
    {
        amiga::Machine m;
        m.log = [this](const std::string& s) { log(s); };
        options().imageOnly = true;
        std::string e;
        const bool ok = m.boot(e);
        options().imageOnly = false;
        if (!ok) return fail("the game program cannot be prepared: " + e);
        image.resize(kProgramSize);
        for (uint32_t a = 0; a < kProgramSize; ++a) image[a] = m.peek8(kProgramBase + a);
    }
    std::vector<uint8_t> exe;
    files.read("skid2cd", exe);
    dm::hunk::Loaded hunk;
    std::string e;
    if (!dm::hunk::load(exe, kProgramBase, hunk, e)) return fail("skid2cd: " + e);

    progress("Translating the game code", 0.06);
    recomp::Options o;
    o.base = kProgramBase; o.codeEnd = kProgramBase + kCodeEnd; o.files = kGenFiles; o.name = "ussm"; o.allEntries = true;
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
    fs::remove_all(gen, ec);

    ini_["engine"] = US_VERSION_STRING;
    ini_["abi"] = std::to_string(RC_ABI);
    ini_["recompiler"] = kRecompilerVersion;
    ini_["program"] = files.sha256("skid2cd");
    ini_["module"] = fileSha(module);
    ini_["compiler"] = wm::findCompiler(app_).kind;
    if (!saveIni(err)) return false;

    // 3. remastered tracks (optional: the game runs with the original pictures without them)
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

// The 24 tracks into the pool shared with SkidMarks Recomp (build/trackpool.h): TRACK1 and TRACK2 are the tracks
// of Skidmarks, found there when SkidMarks Recomp was prepared first; then the thumbnails of the selection page.
bool Installer::trackList(std::vector<wm::PoolTrack>& list, std::string& note) {
    const std::string pool = wm::trackPoolDir(app_);
    list.clear();
    for (int n = 0; n < kTracks; ++n) {
        wm::PoolTrack pt;
        std::string e;
        if (!trackFile(n, pt.raw, e)) { note = e; return false; }
        pt.key = wm::trackKey(pt.raw);
        list.push_back(std::move(pt));
    }
    // SkidMarks Recomp prepared before the shared pool (0.8.6 and older, or Gripmarks 0.7): its 12 pictures, made by
    // the same pipeline, are in games/skidmarks/remastered/tracks as setN_trackM.png. They are copied into the pool
    // under the key of its own track files (the tracks of TRACK1 and TRACK2), not made again.
    {
        std::error_code ec;
        const fs::path sk = wm::gameFolder(P(app_), "skidmarks");
        std::ifstream f(sk / "install.ini");
        std::string all((std::istreambuf_iterator<char>(f)), {});
        const bool valid = all.find("tracks=done") != std::string::npos &&
                           (all.find("tracks_version=" + std::string(wm::kTrackPoolVersion) + "\n") != std::string::npos ||
                            (all.find("tracks_version=") == std::string::npos && all.find("engine=0.7.") != std::string::npos));
        for (int s = 0; s < 2 && valid; ++s)
            for (int t = 0; t < 6; ++t) {
                const fs::path old = sk / "remastered" / "tracks" / ("set" + std::to_string(s + 1) + "_track" + std::to_string(t + 1) + ".png");
                const fs::path map = sk / "gamedata" / ("tr" + std::to_string(s)) / ("map" + std::to_string(t));
                std::vector<uint8_t> packed;
                if (!fs::is_regular_file(old, ec) || !wm::readFile(map, packed)) continue;
                std::vector<uint8_t> raw;
                try {
                    if (dm::crm::isPacked(packed.data(), packed.size())) { const auto u = dm::crm::unpack(packed.data(), packed.size()); raw.assign(u.begin(), u.end()); }
                    else raw = std::move(packed);
                } catch (...) { continue; }
                if (!wm::isTrackFile(raw)) continue;
                const std::string key = wm::trackKey(raw);
                if (wm::trackInPool(pool, key)) continue;
                fs::create_directories(P(pool), ec);
                fs::copy_file(old, P(wm::trackPoolFile(pool, key)), fs::copy_options::overwrite_existing, ec);
                if (!ec) log("remastered tracks: " + S(old) + " of SkidMarks Recomp copied to the shared pool as " + key);
            }
    }
    return true;
}

bool Installer::remasterTracks(const Progress& progress, const std::vector<wm::PoolTrack>& list, const wm::UpscaleProbe& probe, std::string& note) {
    const std::string pool = wm::trackPoolDir(app_);
    int made = 0;
    if (!wm::fillTrackPool(app_, pool, list, S(P(base_) / "build" / "tracks"), S(P(base_) / "build" / "upscaler.log"), progress, 0.6, 0.95,
                           [this](const std::string& l) { log(l); }, made, note, &probe))
        return false;
    log("remastered tracks: " + std::to_string(made) + " made, " + std::to_string(list.size() - size_t(made)) + " already in " + pool);
    for (size_t k = 0; k < list.size(); ++k) {
        progress("Remastered tracks: thumbnails " + std::to_string(k + 1) + " of " + std::to_string(list.size()), 0.95 + 0.05 * double(k) / double(list.size()));
        std::string e;
        if (!Remaster::makeThumb(pool, list[k].key, e)) { note = "thumbnail of " + list[k].key + ": " + e; return false; }
    }
    return true;
}

} // namespace us

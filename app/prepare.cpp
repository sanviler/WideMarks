// WideMarks: the first start of the games without a window and without questions (see prepare.h). The work is the one
// of the launcher and of wmbuild (sk::Installer, us::Installer); here are the arguments, the answers a player would
// give in the requesters, and what a run that was stopped half-way leaves behind.
// The remastered tracks: made when the check of the graphics card says up to about 10 minutes, as in the launcher;
// left out on a slower card (the SKIP of the requester) unless --slow-tracks is given (PREPARE).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "prepare.h"
#include "build/toolchain.h"
#include "build/trackpool.h"
#include "os/paths.h"
#include "sk/build.h"
#include "sk/files.h"
#include "sk/trackart.h"
#include "ui/topaz.h"
#include "us/build.h"
#include "us/files.h"
#include "us/trackart.h"
#include <algorithm>
#include <cstdio>
#include <mutex>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace wm {

namespace {

std::mutex gPrint;                                // (the steps may be told from more than one thread)

void line(std::string text) {
    for (char& c : text) if (c == '\n' || c == '\r') c = ' ';
    std::lock_guard<std::mutex> l(gPrint);
    std::printf("%s\n", text.c_str());
    std::fflush(stdout);
}
void progress(double f, const std::string& text) {
    char n[32];
    std::snprintf(n, sizeof n, "progress %.4g ", std::clamp(f, 0.0, 1.0));
    line(n + text);
}
int wrongInput(const std::string& id, const std::string& reason) { line("wrong-input " + id + " " + reason); return 1; }

// One preparation at a time. The system lets go of the file when the process ends, however it ends.
class Lock {
public:
    explicit Lock(const fs::path& file) {
#ifdef _WIN32
        h_ = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
#else
        fd_ = open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        if (fd_ >= 0 && flock(fd_, LOCK_EX | LOCK_NB) != 0) { close(fd_); fd_ = -1; }
#endif
    }
    ~Lock() {
#ifdef _WIN32
        if (held()) CloseHandle(h_);
#else
        if (held()) close(fd_);
#endif
    }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
#ifdef _WIN32
    bool held() const { return h_ != INVALID_HANDLE_VALUE; }
private:
    HANDLE h_ = INVALID_HANDLE_VALUE;
#else
    bool held() const { return fd_ >= 0; }
private:
    int fd_ = -1;
#endif
};

// The copy of the player's files is replaced as a whole. While gamedata is written the copy before it (or an empty
// folder, when there was none) is in gamedata.old: a run that finds that folder knows that gamedata is not complete.
void undoCutCopy(const fs::path& dir) {
    std::error_code ec;
    fs::remove_all(dir / "gamedata.done", ec);
    if (!fs::is_directory(dir / "gamedata.old", ec)) return;
    fs::remove_all(dir / "gamedata", ec);
    if (fs::is_empty(dir / "gamedata.old", ec)) fs::remove(dir / "gamedata.old", ec);
    else fs::rename(dir / "gamedata.old", dir / "gamedata", ec);
}
template <class Copy> bool replaceCopy(const fs::path& dir, Copy copy, std::string& err) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (fs::is_directory(dir / "gamedata", ec)) fs::rename(dir / "gamedata", dir / "gamedata.old", ec);
    else fs::create_directory(dir / "gamedata.old", ec);
    if (ec) { err = "cannot write in " + utf8Of(dir) + ": " + ec.message(); return false; }
    if (!copy()) { undoCutCopy(dir); return false; }
    fs::rename(dir / "gamedata.old", dir / "gamedata.done", ec);
    if (ec) { err = "cannot write in " + utf8Of(dir) + ": " + ec.message(); return false; }
    fs::remove_all(dir / "gamedata.done", ec);
    return true;
}

struct Request {
    std::string disc[5], ussm, kickstart;
    bool slowTracks = false;
    bool skidmarks() const { return !disc[0].empty(); }
};

int takeSkidmarks(sk::Installer& inst, const fs::path& dir, const Request& r) {
    auto& files = sk::Files::instance();
    std::string msg, err;
    std::error_code ec;
    const bool folder = fs::is_directory(pathOf(r.disc[0]), ec);
    if (folder) {
        if (!files.locate({r.disc[0]}, msg)) return wrongInput("disc1", msg + ".");
    } else {
        std::vector<std::string> images;
        std::vector<int> number;
        for (int i = 0; i < 5; ++i) if (!r.disc[i].empty()) { images.push_back(r.disc[i]); number.push_back(i + 1); }
        int bad = -1;
        if (!files.locateDisks(images, bad, msg))
            return wrongInput("disc" + std::to_string(bad < 0 ? 1 : number[size_t(bad)]), msg);
    }
    if (!inst.checkProgram(err)) return wrongInput("disc1", "This is not Skidmarks AGA version 1.06 (" + err + ").");
    if (!replaceCopy(dir, [&] { return inst.importLocated(folder ? r.disc[0] : std::string(), err); }, err)) { line(err); return 1; }
    return 0;
}

int takeUssm(us::Installer& inst, const fs::path& dir, const Request& r) {
    std::string msg, err;
    if (!us::Files::instance().locate({r.ussm}, msg)) return wrongInput("ussm", msg + ".");
    if (!inst.checkProgram(err)) return wrongInput("ussm", "This is not the Ultimate Super Skidmarks CD (" + err + ").");
    if (!replaceCopy(dir, [&] { return inst.importLocated(r.ussm, msg, err); }, err)) { line(err); return 1; }
    return 0;
}

// the game code and the remastered tracks, when something of them is missing
template <class Inst> int make(Inst& inst, const fs::path& dir, const Request& r, bool (*picture)(const std::string&, std::string&),
                               const std::string& app, double from, double span) {
    using State = typename Inst::State;
    std::string why, err;
    auto state = inst.check(why);
    if (state == State::Ready) {
        // tracks: nothing written = the run that made them was stopped; skipped = left out on a slow card before
        const std::string t = inst.tracksState();
        if ((t.empty() || (r.slowTracks && t == "skipped")) && requestTracks(utf8Of(dir))) state = inst.check(why);
    }
    if (state == State::NeedsGameFiles) { line(why); return 1; }
    if (state == State::Ready) { progress(from + span, "Already built"); return 0; }
    std::string left;
    inst.setTrackQuestion([&](const UpscaleProbe& p) {
        const bool slow = p.verdict == UpscaleProbe::Verdict::Slow;
        if (slow && r.slowTracks) return true;
        left = slow ? aboutTime(p.estimate) + " on this graphics card" : p.note;
        line("Remastered tracks left out: " + left);
        return false;
    });
    if (!inst.build([&](const std::string& t, double f) { progress(from + span * std::min(f, 0.999), t); }, err)) {
        line("Details: " + inst.logPath());
        line(err);
        return 1;
    }
    std::string e;
    if (!picture(app, e)) line("launcher picture: " + e);       // (only the button of WideMarks' own launcher)
    progress(from + span, left.empty() ? std::string("Ready") : "Ready, without the remastered tracks (" + left + ")");
    return 0;
}

} // namespace

int prepareQuietly(const fs::path& appDir, const std::vector<std::string>& args) {
    Request r;
    for (const std::string& a : args) {
        const size_t eq = a.find('=');
        const std::string key = a.substr(0, eq), value = eq == std::string::npos ? std::string() : a.substr(eq + 1);
        if (key.size() == 7 && key.compare(0, 6, "--disc") == 0 && key[6] >= '1' && key[6] <= '5') r.disc[key[6] - '1'] = value;
        else if (key == "--ussm") r.ussm = value;
        else if (key == "--kickstart") r.kickstart = value;
        else if (key == "--slow-tracks") r.slowTracks = true;
        else { line("Unknown option of --prepare: " + a); return 2; }
    }
    progress(0, "Starting");
    const std::string app = utf8Of(appDir);
    const fs::path skDir = gameFolder(appDir, "skidmarks"), usDir = gameFolder(appDir, "ussm"), games = skDir.parent_path();
    std::error_code ec;
    fs::create_directories(games, ec);
    const Lock lock(games / "prepare.lock");
    if (!lock.held()) { line("The games are being prepared already, or this folder cannot be written: " + utf8Of(games)); return 1; }
    undoCutCopy(skDir);
    undoCutCopy(usDir);

    std::string note;
    dm::kickrom::Font font;
    if (!r.kickstart.empty() && !dm::kickrom::findTopaz8(r.kickstart, 40, font, note))
        return wrongInput("kickstart", "This is not a Kickstart ROM WideMarks can read (" + note + "). Choose a 256 or 512 KB image, or leave it out.");

    const bool given = r.skidmarks() || !r.ussm.empty();
    const bool doSk = given ? r.skidmarks() : fs::is_directory(skDir / "gamedata", ec);
    const bool doUs = given ? !r.ussm.empty() : fs::is_directory(usDir / "gamedata", ec);
    if (!doSk && !doUs) { line("No game is prepared yet: your own copy of a game is needed."); return 2; }
    const fs::path mark = games / "prepared";     // there when a game is ready (a frontend looks for it)
    const double span = doSk && doUs ? 0.5 : 1.0;
    int rc = 0;
    // (one game after the other: the machine of a game is selected by its Installer)
    if (doSk) {
        sk::Installer inst(app, utf8Of(skDir));
        if (r.skidmarks()) { progress(0, "Copying your files of Skidmarks"); rc = takeSkidmarks(inst, skDir, r); }
        if (rc == 0 && !r.kickstart.empty()) topaz::install(r.kickstart, utf8Of(skDir / "topaz8.bin"), 40, note);
        if (rc == 0) rc = make(inst, skDir, r, sk::makeLauncherPicture, app, 0, span);
    }
    if (doUs && rc == 0) {
        us::Installer inst(app, utf8Of(usDir));
        if (!r.ussm.empty()) { progress(1 - span, "Copying your files of Ultimate Super Skidmarks"); rc = takeUssm(inst, usDir, r); }
        if (rc == 0 && !r.kickstart.empty()) topaz::install(r.kickstart, utf8Of(usDir / "topaz8.bin"), 40, note);
        if (rc == 0) rc = make(inst, usDir, r, us::makeLauncherPicture, app, 1 - span, span);
    }
    if (rc == 0 && !writeFile(mark, "")) { line("cannot write " + utf8Of(mark)); return 1; }
    return rc;
}

} // namespace wm

// WideMarks: the remastered tracks shared by the two games (see trackpool.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "build/trackpool.h"
#include "build/trackcrisp.h"
#include "os/paths.h"
#include "platform/png_read.h"
#include "platform/png_write.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <cstdio>
#include <filesystem>

namespace fs = std::filesystem;

namespace wm {

bool isTrackFile(const std::vector<uint8_t>& raw) { return raw.size() >= kTrackFileSize; }

void trackIndices(const std::vector<uint8_t>& raw, std::vector<uint8_t>& idx, uint8_t pal[16][3]) {
    for (int c = 0; c < 16; ++c) for (int k = 0; k < 3; ++k) pal[c][k] = raw[kTrackPalAt + size_t(c) * 6 + size_t(k) * 2];
    idx.assign(size_t(kTrackW) * kTrackH, 0);
    for (int y = 0; y < kTrackH; ++y) {
        const uint8_t* p0 = &raw[kTrackBmpAt + size_t(y) * kTrackStride];
        uint8_t* o = &idx[size_t(y) * kTrackW];
        for (int b = 0; b < int(kTrackStride); ++b) {
            const uint8_t a0 = p0[b], a1 = p0[b + kTrackPlane], a2 = p0[b + 2 * kTrackPlane], a3 = p0[b + 3 * kTrackPlane];
            for (int bit = 0; bit < 8; ++bit) {
                const int sh = 7 - bit;
                o[b * 8 + bit] = uint8_t(((a0 >> sh) & 1) | ((a1 >> sh) & 1) << 1 | ((a2 >> sh) & 1) << 2 | ((a3 >> sh) & 1) << 3);
            }
        }
    }
}

void trackRgb(const std::vector<uint8_t>& raw, std::vector<uint8_t>& rgb) {
    std::vector<uint8_t> idx;
    uint8_t pal[16][3];
    trackIndices(raw, idx, pal);
    rgb.resize(idx.size() * 3);
    for (size_t i = 0; i < idx.size(); ++i) for (int k = 0; k < 3; ++k) rgb[i * 3 + size_t(k)] = pal[idx[i]][k];
}

std::string trackKey(const std::vector<uint8_t>& raw) {
    uint64_t h = 1469598103934665603ull;
    auto add = [&](size_t a, size_t n) { for (size_t i = a; i < a + n; ++i) { h ^= raw[i]; h *= 1099511628211ull; } };
    add(kTrackPalAt, 16 * 6);
    add(kTrackBmpAt, 4 * kTrackPlane);
    char t[40];
    std::snprintf(t, sizeof t, "v%s_%016llx", kTrackPoolVersion, (unsigned long long)h);
    return t;
}

std::string trackPoolDir(const std::string& appDir) { return utf8Of(gameFolder(pathOf(appDir), "shared") / "tracks"); }
std::string trackPoolFile(const std::string& poolDir, const std::string& key) { return utf8Of(pathOf(poolDir) / (key + ".png")); }
bool trackInPool(const std::string& poolDir, const std::string& key) {
    std::error_code ec;
    return fs::is_regular_file(pathOf(trackPoolFile(poolDir, key)), ec) && fs::file_size(pathOf(trackPoolFile(poolDir, key)), ec) > 1000;
}

namespace {

// the tracks of the list not in the pool yet, each once
std::vector<const PoolTrack*> missingTracks(const std::string& poolDir, const std::vector<PoolTrack>& tracks) {
    std::vector<const PoolTrack*> todo;
    for (const PoolTrack& t : tracks) {
        if (trackInPool(poolDir, t.key)) continue;
        bool twice = false;                              // the same track twice in the list: made once
        for (const PoolTrack* d : todo) twice |= d->key == t.key;
        if (!twice) todo.push_back(&t);
    }
    return todo;
}

const char* const kModels[2] = {"realesr-animevideov3", "realesrgan-x4plus"};

// the name of the graphics card in the messages of the upscaler: "[0 NVIDIA GeForce GTX 1060 6GB]  queueC=..."
std::string gpuFromLog(const std::string& logFile) {
    std::ifstream in(pathOf(logFile), std::ios::binary);
    std::string line, found;
    while (std::getline(in, line)) {
        const size_t a = line.find('['), q = line.find("queue");
        if (a == std::string::npos || q == std::string::npos || q < a) continue;
        size_t b = line.find(']', a);
        if (b == std::string::npos || b > q) continue;
        size_t s = a + 1;
        while (s < b && std::isdigit(static_cast<unsigned char>(line[s]))) ++s;
        while (s < b && line[s] == ' ') ++s;
        if (s < b && found.empty()) found = line.substr(s, b - s);
    }
    return found;
}

bool softwareGpu(const std::string& name) {
    std::string l;
    for (char c : name) l += char(std::tolower(static_cast<unsigned char>(c)));
    for (const char* k : {"llvmpipe", "lavapipe", "swiftshader", "softpipe", "basic render", "software"})
        if (l.find(k) != std::string::npos) return true;
    return false;
}

double secondsSince(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

// a square piece of the track picture, from its centre
std::vector<uint8_t> piece(const std::vector<uint8_t>& rgb, int n) {
    std::vector<uint8_t> out(size_t(n) * size_t(n) * 3);
    const int x0 = (kTrackW - n) / 2, y0 = (kTrackH - n) / 2;
    for (int y = 0; y < n; ++y)
        std::memcpy(&out[size_t(y) * size_t(n) * 3], &rgb[(size_t(y0 + y) * kTrackW + size_t(x0)) * 3], size_t(n) * 3);
    return out;
}

// one run of the upscaler on one picture
int upscaleOne(const fs::path& tool, const fs::path& models, const fs::path& in, const fs::path& out, const char* model,
               int tile, const std::string& logFile, long long timeoutMs) {
    std::vector<std::string> a = {utf8Of(tool), "-i", utf8Of(in), "-o", utf8Of(out), "-n", model, "-s", "4", "-f", "png", "-m", utf8Of(models)};
    if (tile > 0) { a.push_back("-t"); a.push_back(std::to_string(tile)); }
    return runProcess(a, logFile, timeoutMs);
}

} // namespace

const char* verdictName(UpscaleProbe::Verdict v) {
    switch (v) {
    case UpscaleProbe::Verdict::AllThere: return "all-there";
    case UpscaleProbe::Verdict::Ok: return "ok";
    case UpscaleProbe::Verdict::Slow: return "slow";
    case UpscaleProbe::Verdict::Unsuited: return "unsuited";
    case UpscaleProbe::Verdict::NoUpscaler: return "no-upscaler";
    }
    return "?";
}

std::string aboutTime(double seconds) {
    const long m = std::max(1L, long(seconds / 60.0 + 0.5));
    if (m < 60) return "about " + std::to_string(m) + (m == 1 ? " minute" : " minutes");
    const long h = m / 60, r = (m % 60 + 2) / 5 * 5;
    std::string t = "about " + std::to_string(h) + (h == 1 ? " hour" : " hours");
    if (r > 0 && r < 60) t += " " + std::to_string(r) + " minutes";
    return t;
}

std::string probeQuestion(const UpscaleProbe& p) {
    const std::string card = p.gpu.empty() ? std::string("your graphics card") : "your graphics card (" + p.gpu + ")";
    const std::string without =
        "Without them the game is complete with its original track pictures: only the SUPER HI-RES race view is not "
        "offered. They can be made later from OPTIONS in the launcher.";
    if (p.verdict == UpscaleProbe::Verdict::Slow)
        return "The remastered tracks (" + std::to_string(p.todo) + " tracks enlarged 4x) will take " + aboutTime(p.estimate) +
               " on " + card + ".\n\nPREPARE makes them now (the work can be stopped: the tracks done are kept). "
               "SKIP leaves them out.\n\n" + without;
    return "The remastered tracks cannot be made on this computer: " + p.note + ".\n\n" + without;
}

UpscaleProbe probeUpscaler(const std::string& appDir, const std::string& poolDir, const std::vector<PoolTrack>& tracks,
                           const std::string& workDir, const std::string& upscalerLog, const std::function<void(const std::string&)>& log) {
    UpscaleProbe p;
    const std::vector<const PoolTrack*> todo = missingTracks(poolDir, tracks);
    p.todo = int(todo.size());
    if (todo.empty()) { p.verdict = UpscaleProbe::Verdict::AllThere; p.note = "all the tracks are in the pool"; return p; }
    const std::string toolExe = upscalerExe(appDir);
    if (toolExe.empty()) { p.verdict = UpscaleProbe::Verdict::NoUpscaler; p.note = "the upscaler is not in tools/realesrgan"; return p; }
    std::error_code ec;
    const fs::path tool = pathOf(toolExe), models = pathOf(upscalerModels(appDir)), work = pathOf(workDir) / "probe";
    fs::remove_all(work, ec);
    fs::create_directories(work, ec);
    fs::remove(pathOf(upscalerLog), ec);
    std::vector<uint8_t> rgb;
    trackRgb(todo.front()->raw, rgb);
    constexpr int kSmall = 64, kBig = 256;
    const fs::path small = work / "small.png", big = work / "big.png";
    if (!dm::writePng(utf8Of(small), kSmall, kSmall, piece(rgb, kSmall)) || !dm::writePng(utf8Of(big), kBig, kBig, piece(rgb, kBig))) {
        p.verdict = UpscaleProbe::Verdict::Unsuited; p.note = "the test pictures cannot be written in " + utf8Of(work); return p;
    }
    // a run that needs more than this for a piece of 256 x 256 (an eighth of a track) would need hours for all
    constexpr long long kProbeTimeoutMs = 120000;
    const double trackPixels = double(kTrackW) * kTrackH;
    double total = 0;
    for (int m = 0; m < 2; ++m) {
        double t[2];
        int k = 0;
        for (const fs::path* f : {&small, &big}) {
            const auto t0 = std::chrono::steady_clock::now();
            const int rc = upscaleOne(tool, models, *f, work / ("out_" + std::to_string(m) + "_" + std::to_string(k) + ".png"),
                                      kModels[m], 0, upscalerLog, kProbeTimeoutMs);
            t[k] = secondsSince(t0);
            if (p.gpu.empty()) p.gpu = gpuFromLog(upscalerLog);
            if (rc != 0) {
                p.verdict = UpscaleProbe::Verdict::Unsuited;
                p.note = rc == kProcessTimedOut ? "the graphics card did not finish a test picture in " + std::to_string(kProbeTimeoutMs / 1000) + " seconds"
                                                : "the upscaler did not run (it needs a graphics card with Vulkan; details in " + upscalerLog + ")";
                log("remastered tracks, check: " + p.note);
                return p;
            }
            ++k;
        }
        // time = start + pixels x time of a pixel; the start (the program and the model loaded) is paid once a track
        const double perPixel = std::max((t[1] - t[0]) / double(kBig * kBig - kSmall * kSmall), t[1] / double(kBig * kBig) * 0.25);
        const double start = std::max(0.0, t[0] - perPixel * kSmall * kSmall);
        p.modelSeconds[m] = start + perPixel * trackPixels;
        total += p.modelSeconds[m];
        char line[200];
        std::snprintf(line, sizeof line, "remastered tracks, check: %s: %.2f s (64 x 64), %.2f s (256 x 256) -> %.1f s a track",
                      kModels[m], t[0], t[1], p.modelSeconds[m]);
        log(line);
    }
    fs::remove_all(work, ec);
    p.estimate = (total + 3.0) * p.todo;                 // + the blend and the sharp signs (a few seconds a track)
    log("remastered tracks, check: graphics card " + (p.gpu.empty() ? std::string("(unknown)") : p.gpu) + ", " +
        std::to_string(p.todo) + " tracks, " + aboutTime(p.estimate));
    if (softwareGpu(p.gpu)) {
        p.verdict = UpscaleProbe::Verdict::Unsuited;
        p.note = "there is no graphics card for it (only the software Vulkan driver " + p.gpu + ")";
    } else if (p.estimate > kTrackUnsuitedSeconds) {
        p.verdict = UpscaleProbe::Verdict::Unsuited;
        p.note = "the graphics card would need " + aboutTime(p.estimate);
    } else
        p.verdict = p.estimate > kTrackSlowSeconds ? UpscaleProbe::Verdict::Slow : UpscaleProbe::Verdict::Ok;
    fs::remove(pathOf(upscalerLog), ec);
    return p;
}

TrackPlan planTracks(const std::string& appDir, const std::string& poolDir, const std::vector<PoolTrack>& tracks,
                     const std::string& workDir, const std::string& upscalerLog, const TrackQuestion& ask,
                     const Progress& progress, double at, const std::function<void(const std::string&)>& log) {
    TrackPlan pl;
    progress("Checking the graphics card for the remastered tracks", at);
    pl.probe = probeUpscaler(appDir, poolDir, tracks, workDir, upscalerLog, log);
    log(std::string("remastered tracks, check: ") + verdictName(pl.probe.verdict) + (pl.probe.note.empty() ? "" : ": " + pl.probe.note));
    switch (pl.probe.verdict) {
    case UpscaleProbe::Verdict::AllThere:
    case UpscaleProbe::Verdict::Ok: pl.make = true; break;
    case UpscaleProbe::Verdict::NoUpscaler: pl.state = "missing"; break;
    case UpscaleProbe::Verdict::Slow:
        pl.make = !ask || ask(pl.probe);
        if (!pl.make) { pl.state = "skipped"; log("remastered tracks: left out by the player (" + aboutTime(pl.probe.estimate) + ")"); }
        break;
    case UpscaleProbe::Verdict::Unsuited:
        if (ask) ask(pl.probe);
        pl.state = "unsuited";
        break;
    }
    return pl;
}

bool requestTracks(const std::string& gameDir) {
    const fs::path ini = pathOf(gameDir) / "install.ini";
    std::ifstream in(ini, std::ios::binary);
    if (!in) return false;
    std::string out, line;
    bool found = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("tracks=", 0) == 0) { line = "tracks=retry"; found = true; }
        out += line + "\n";
    }
    in.close();
    if (!found) out += "tracks=retry\n";
    return writeFile(ini, out);
}

std::string tracksStateOf(const std::string& gameDir) {
    std::ifstream in(pathOf(gameDir) / "install.ini", std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("tracks=", 0) == 0) return line.substr(7);
    }
    return "";
}

bool fillTrackPool(const std::string& appDir, const std::string& poolDir, const std::vector<PoolTrack>& tracks,
                   const std::string& workDir, const std::string& upscalerLog, const Progress& progress, double from, double to,
                   const std::function<void(const std::string&)>& log, int& made, std::string& note, const UpscaleProbe* probe) {
    made = 0;
    std::error_code ec;
    const std::vector<const PoolTrack*> todo = missingTracks(poolDir, tracks);
    if (todo.empty()) { note = "all the tracks were in the pool"; return true; }
    const std::string toolExe = upscalerExe(appDir);
    if (toolExe.empty()) { note = "the upscaler is not in tools/realesrgan"; return false; }
    const fs::path tool = pathOf(toolExe), models = pathOf(upscalerModels(appDir));
    const fs::path work = pathOf(workDir);
    fs::remove_all(work, ec);
    fs::create_directories(work, ec);
    fs::create_directories(pathOf(poolDir), ec);
    fs::remove(pathOf(upscalerLog), ec);
    const double span = to - from;
    // the watchdog of one run: four times the time measured by the check (at least 3 minutes), without a check 30
    // minutes; the second try with small tiles (less memory on the graphics card) gets twice as long
    auto limitMs = [&](int m) {
        // (developers: WM_UPSCALE_WATCHDOG=<seconds> replaces the minimum of 3 minutes, to try the watchdog)
        const char* dev = std::getenv("WM_UPSCALE_WATCHDOG");
        const double least = dev && std::atof(dev) > 0 ? std::atof(dev) : 180.0;
        const double t = probe && probe->modelSeconds[m] > 0 ? std::max(least, probe->modelSeconds[m] * 4.0) : 1800.0;
        return (long long)(t * 1000.0);
    };
    const auto start = std::chrono::steady_clock::now();
    for (size_t k = 0; k < todo.size(); ++k) {
        const PoolTrack& t = *todo[k];
        std::string left;
        if (k > 0) left = ", " + aboutTime(secondsSince(start) / double(k) * double(todo.size() - k)) + " left";
        else if (probe && probe->estimate > 0) left = ", " + aboutTime(probe->estimate) + " in all";
        progress("Remastered tracks: track " + std::to_string(k + 1) + " of " + std::to_string(todo.size()) + left,
                 from + span * double(k) / double(todo.size()));
        std::vector<uint8_t> original;
        trackRgb(t.raw, original);
        const fs::path in = work / (t.key + ".png");
        if (!dm::writePng(utf8Of(in), kTrackW, kTrackH, original)) { note = "cannot write " + utf8Of(in); return false; }
        std::vector<uint8_t> up[2];
        int w = 0, h = 0;
        for (int m = 0; m < 2; ++m) {
            const fs::path out = work / (t.key + "_" + std::to_string(m) + ".png");
            const auto t0 = std::chrono::steady_clock::now();
            int rc = upscaleOne(tool, models, in, out, kModels[m], 0, upscalerLog, limitMs(m));
            if (rc != 0) {
                log("remastered tracks: " + t.key + ": " + kModels[m] + (rc == kProcessTimedOut ? " did not answer" : " failed") +
                    ", trying again with small tiles");
                rc = upscaleOne(tool, models, in, out, kModels[m], 64, upscalerLog, limitMs(m) * 2);
            }
            if (rc != 0) {
                note = rc == kProcessTimedOut ? std::string("the graphics card stopped answering (see ") + upscalerLog + ")"
                                              : "the upscaler failed (it needs a graphics card with Vulkan): see " + upscalerLog;
                return false;
            }
            int wa = 0, ha = 0;
            std::string e;
            if (!dm::readPng(utf8Of(out), wa, ha, up[m], e)) { note = e; return false; }
            if (wa != kTrackW * 4 || ha != kTrackH * 4) { note = "unexpected size of the upscaled " + t.key; return false; }
            w = wa; h = ha;
            fs::remove(out, ec);
            char line[160];
            std::snprintf(line, sizeof line, "remastered tracks: %s: %s %.1f s", t.key.c_str(), kModels[m], secondsSince(t0));
            log(line);
        }
        fs::remove(in, ec);
        // two models, then a 50/50 blend (the choice made for SkidMarks Recomp: sharper signs and cleaner asphalt)
        std::vector<uint8_t> rgb(size_t(w) * size_t(h) * 3);
        for (size_t p = 0, q = 0; p < rgb.size(); p += 3, q += 4)
            for (int c = 0; c < 3; ++c) rgb[p + size_t(c)] = uint8_t((up[0][q + size_t(c)] + up[1][q + size_t(c)] + 1) / 2);
        // the signs and the people of the original kept sharp (trackcrisp.h)
        const CrispStats cs = crispTrack(original, kTrackW, kTrackH, rgb);
        log("remastered tracks: " + t.key + ": " + std::to_string(cs.kept) + " of " + std::to_string(cs.objects) + " objects kept sharp");
        // written under another name first: a picture in the pool is always complete
        const fs::path tmp = pathOf(poolDir) / (t.key + ".tmp"), dst = pathOf(trackPoolFile(poolDir, t.key));
        if (!dm::writePng(utf8Of(tmp), w, h, rgb)) { note = "cannot write " + utf8Of(tmp); return false; }
        fs::remove(dst, ec);
        fs::rename(tmp, dst, ec);
        if (ec) { note = "cannot write " + utf8Of(dst) + ": " + ec.message(); return false; }
        ++made;
    }
    fs::remove_all(work, ec);
    fs::remove(pathOf(upscalerLog), ec);                 // kept only when something went wrong
    return true;
}

} // namespace wm

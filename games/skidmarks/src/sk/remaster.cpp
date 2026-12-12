// SkidMarks Recomp: remastered graphics (see remaster.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "sk/remaster.h"
#include <atomic>
#include <mutex>
#include "formats/crm.h"
#include "sk/files.h"
#include "sk/trackart.h"
#include "platform/png_read.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>

namespace sk {

namespace fs = std::filesystem;

namespace {
constexpr uint32_t kHeights = 0x2000;              // the height grid at the start of an unpacked track file
constexpr uint32_t kTrackPal = 0x4238, kTrackBmp = 0x4298;

fs::path P(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
bool onDisk(const fs::path& p) { std::error_code ec; return fs::exists(p, ec); }

uint64_t fnv(const std::vector<uint8_t>& b) {
    uint64_t h = 1469598103934665603ull;
    for (const uint8_t c : b) { h ^= c; h *= 1099511628211ull; }
    return h;
}
std::vector<uint8_t> memory(const amiga::Machine& m, uint32_t a, uint32_t n, uint32_t step = 1) {
    std::vector<uint8_t> b;
    b.reserve(n / step);
    for (uint32_t i = 0; i < n; i += step) b.push_back(m.peek8(a + i));
    return b;
}
bool unpacked(const std::string& path, std::vector<uint8_t>& raw) {
    std::vector<uint8_t> packed;
    if (!Files::instance().read(path, packed)) return false;
    try {
        if (dm::crm::isPacked(packed.data(), packed.size())) { const auto u = dm::crm::unpack(packed.data(), packed.size()); raw.assign(u.begin(), u.end()); }
        else raw = std::move(packed);
    } catch (...) { return false; }
    return true;
}

// The height grids of the track files (unpacked once) and the track whose grid is nearest to `heights`: the game
// changes a few bytes of the grid of some tracks while it races (set 2, track 3 was never recognised by an exact
// comparison and stayed classic). -1: no track has at least 90% of the bytes in common.
std::vector<std::vector<uint8_t>>& fileHeights() {
    static std::vector<std::vector<uint8_t>> grids;
    static std::once_flag once;
    std::call_once(once, [] {
        grids.resize(size_t(kTrackSets) * kTracksPerSet);
        for (int set = 0; set < kTrackSets; ++set)
            for (int t = 0; t < kTracksPerSet; ++t) {
                std::vector<uint8_t> raw;
                if (unpacked("tr" + std::to_string(set) + "/map" + std::to_string(t), raw) && raw.size() >= kTrackBmp + 4u * 128 * kTrackPicH)
                    grids[size_t(set * kTracksPerSet + t)].assign(raw.begin(), raw.begin() + kHeights);
            }
    });
    return grids;
}
int nearestTrack(const std::vector<uint8_t>& heights) {
    const auto& grids = fileHeights();
    int best = -1;
    size_t bestSame = 0;
    for (size_t k = 0; k < grids.size(); ++k) {
        if (grids[k].size() != heights.size()) continue;
        size_t same = 0;
        for (size_t i = 0; i < heights.size(); ++i) same += grids[k][i] == heights[i];
        if (same > bestSame) { bestSame = same; best = int(k); }
    }
    return bestSame * 10 >= heights.size() * 9 ? best : -1;
}

// the remastered picture of the track whose height grid is `heights` (read in a worker thread)
std::shared_ptr<RemasterTrack> loadTrack(std::vector<uint8_t> heights, std::string dir) {
    const int nearest = nearestTrack(heights);
    for (int set = 0; set < kTrackSets; ++set)
        for (int t = 0; t < kTracksPerSet; ++t) {
            if (set * kTracksPerSet + t != nearest) continue;
            std::vector<uint8_t> raw;
            if (!unpacked("tr" + std::to_string(set) + "/map" + std::to_string(t), raw)) continue;
            if (raw.size() < kTrackBmp + 4u * 128 * kTrackPicH) continue;
            auto r = std::make_shared<RemasterTrack>();
            static std::atomic<uint64_t> serials{0};
            r->serial = ++serials;
            r->set = set; r->track = t;
            for (int c = 0; c < 16; ++c) for (int k = 0; k < 3; ++k) r->pal[c][k] = raw[kTrackPal + size_t(c) * 6 + size_t(k) * 2];
            r->idx.assign(size_t(kTrackPicW) * kTrackPicH, 0);
            constexpr size_t plane = 128u * kTrackPicH;
            for (int y = 0; y < kTrackPicH; ++y)
                for (int x = 0; x < kTrackPicW; ++x) {
                    int i = 0;
                    for (size_t p = 0; p < 4; ++p)
                        if (raw[kTrackBmp + p * plane + size_t(y) * 128 + size_t(x >> 3)] & (0x80 >> (x & 7))) i |= 1 << p;
                    r->idx[size_t(y) * kTrackPicW + size_t(x)] = uint8_t(i);
                }
            int w = 0, h = 0; std::vector<uint8_t> rgba; std::string err;
            const auto u = (P(dir) / trackPictureName(set, t)).u8string();
            if (!dm::readPng(std::string(u.begin(), u.end()), w, h, rgba, err) || w != 4 * kTrackPicW || h != 4 * kTrackPicH) return nullptr;
            r->w = w; r->h = h;
            r->px.resize(size_t(w) * h);
            for (size_t k = 0; k < r->px.size(); ++k) r->px[k] = uint32_t(rgba[k * 4]) << 16 | uint32_t(rgba[k * 4 + 1]) << 8 | rgba[k * 4 + 2];
            return r;
        }
    return nullptr;
}

template <class T> bool ready(std::future<T>& f) { return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }
} // namespace

Remaster& Remaster::instance() { static Remaster r; return r; }

void Remaster::setFolder(const std::string& tracksDir) {
    tracksDir_ = tracksDir;
    tracksOnDisk_ = onDisk(P(tracksDir) / trackPictureName(0, 0));
}

const RemasterTrack* Remaster::track(const amiga::Machine& m, uint32_t trackBase) {
    if (!tracksOnDisk_ || !trackBase) return nullptr;
    // the same buffer holds every track: the height grid tells which one is there (sampled: cheap every frame)
    const uint64_t sig = fnv(memory(m, trackBase, kHeights, 8));
    if (trackBase != trackBase_ || sig != trackSig_) {
        // the grid changed: the same track still (the game changes a few bytes while it races)?
        if (trackBase == trackBase_ && track_ && nearestTrack(memory(m, trackBase, kHeights)) == track_->set * kTracksPerSet + track_->track) {
            trackSig_ = sig;
            return track_.get();
        }
        trackBase_ = trackBase; trackSig_ = sig;
        track_.reset();
        trackTried_ = false;
        if (!trackJob_.valid()) trackJob_ = std::async(std::launch::async, loadTrack, memory(m, trackBase, kHeights), tracksDir_);
        return nullptr;
    }
    if (ready(trackJob_)) {
        auto r = trackJob_.get();
        // the job may have been for an earlier track: check it against the one in memory now
        if (r) {
            if (nearestTrack(memory(m, trackBase, kHeights)) != r->set * kTracksPerSet + r->track) r.reset();
        }
        if (r) { track_ = r; trackTried_ = true; }
        else if (!trackTried_) { trackTried_ = true; trackJob_ = std::async(std::launch::async, loadTrack, memory(m, trackBase, kHeights), tracksDir_); }
    }
    return track_.get();
}

std::string Remaster::status() const {
    std::string s = "TRACK ";
    s += !tracksOnDisk_ ? "NOT MADE" : track_ ? ("SET " + std::to_string(track_->set + 1) + " TRACK " + std::to_string(track_->track + 1)) : "-";
    return s;
}

} // namespace sk

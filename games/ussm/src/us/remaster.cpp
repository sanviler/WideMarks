// Ultimate SuperSkidMarks Recomp: the remastered tracks (see remaster.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "us/remaster.h"
#include "build/toolchain.h"
#include "build/trackpool.h"
#include "platform/png_read.h"
#include "platform/png_write.h"
#include "us/trackart.h"
#include <algorithm>
#include <cmath>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>

namespace fs = std::filesystem;

namespace us {

namespace {

template <class T> bool ready(std::future<T>& f) { return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }

std::string thumbFile(const std::string& pool, const std::string& key) { return wm::utf8Of(wm::pathOf(pool) / (key + "_thumb.png")); }

// a picture averaged down to w x h (box filter with fractional edges)
void boxDown(const std::vector<uint8_t>& rgb, int sw, int sh, int ch, int w, int h, std::vector<float>& out) {
    out.assign(size_t(w) * h * 3, 0.f);
    const double fx = double(sw) / w, fy = double(sh) / h;
    for (int y = 0; y < h; ++y) {
        const double ya = y * fy, yb = ya + fy;
        for (int x = 0; x < w; ++x) {
            const double xa = x * fx, xb = xa + fx;
            double acc[3] = {}, wsum = 0;
            for (int sy = int(ya); sy < std::min(sh, int(std::ceil(yb))); ++sy) {
                const double wy = std::min(yb, sy + 1.0) - std::max(ya, double(sy));
                for (int sx = int(xa); sx < std::min(sw, int(std::ceil(xb))); ++sx) {
                    const double wgt = wy * (std::min(xb, sx + 1.0) - std::max(xa, double(sx)));
                    const uint8_t* p = &rgb[(size_t(sy) * sw + size_t(sx)) * size_t(ch)];
                    for (int k = 0; k < 3; ++k) acc[k] += p[k] * wgt;
                    wsum += wgt;
                }
            }
            for (int k = 0; k < 3; ++k) out[(size_t(y) * w + size_t(x)) * 3 + size_t(k)] = float(acc[k] / wsum);
        }
    }
}

std::shared_ptr<RemasterThumb> loadThumb(std::string pool, std::string key) {
    std::string err;
    if (!Remaster::makeThumb(pool, key, err)) return nullptr;
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
    if (!dm::readPng(thumbFile(pool, key), w, h, rgba, err) || w <= 0 || h <= 0) return nullptr;
    auto t = std::make_shared<RemasterThumb>();
    t->w = w; t->h = h;
    t->px.resize(size_t(w) * h);
    for (size_t k = 0; k < t->px.size(); ++k) t->px[k] = uint32_t(rgba[k * 4]) << 16 | uint32_t(rgba[k * 4 + 1]) << 8 | rgba[k * 4 + 2];
    return t;
}

} // namespace

Remaster& Remaster::instance() { static Remaster r; return r; }

bool Remaster::makeThumb(const std::string& pool, const std::string& key, std::string& err) {
    std::error_code ec;
    const fs::path tf = wm::pathOf(thumbFile(pool, key));
    if (fs::is_regular_file(tf, ec) && fs::file_size(tf, ec) > 100) return true;
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
    if (!dm::readPng(wm::trackPoolFile(pool, key), w, h, rgba, err)) return false;
    std::vector<float> f;
    boxDown(rgba, w, h, 4, kThumbBigW, kThumbBigH, f);
    std::vector<uint8_t> rgb(f.size());
    for (size_t i = 0; i < f.size(); ++i) rgb[i] = uint8_t(std::clamp(int(f[i] + 0.5f), 0, 255));
    const fs::path tmp = wm::pathOf(pool) / (key + "_thumb.tmp");
    if (!dm::writePng(wm::utf8Of(tmp), kThumbBigW, kThumbBigH, rgb)) { err = "cannot write " + wm::utf8Of(tmp); return false; }
    fs::remove(tf, ec);
    fs::rename(tmp, tf, ec);
    if (ec) { err = ec.message(); return false; }
    return true;
}

void Remaster::setPool(const std::string& dir) {
    if (dir == pool_ && (indexJob_.valid() || index_)) return;
    pool_ = dir;
    index_.reset();
    indexJob_ = std::async(std::launch::async, [dir] {
        auto idx = std::make_shared<std::vector<Entry>>(kTracks);
        // one thread per track file (6 tracks each): unpacking, keys, the small pictures for matching, and the
        // thumbnails of the pool (0.5.0: before, each thumbnail was read when the page first showed it, one at a time)
        auto work = [&](int file) {
            for (int n = file * kTracksPerFile; n < (file + 1) * kTracksPerFile && n < kTracks; ++n) {
                Entry& e = (*idx)[size_t(n)];
                std::vector<uint8_t> raw;
                std::string err;
                if (!trackFile(n, raw, err)) continue;
                e.key = wm::trackKey(raw);
                e.inPool = wm::trackInPool(dir, e.key);
                e.planes.assign(raw.begin() + long(wm::kTrackBmpAt), raw.begin() + long(wm::kTrackBmpAt + 4 * wm::kTrackPlane));
                for (int c = 0; c < 16; ++c) for (int k = 0; k < 3; ++k) e.pal[c][k] = raw[wm::kTrackPalAt + size_t(c) * 6 + size_t(k) * 2];
                std::vector<uint8_t> rgb;
                wm::trackRgb(raw, rgb);
                std::vector<float> f;
                boxDown(rgb, wm::kTrackW, wm::kTrackH, 3, kThumbW, kThumbH, f);
                e.small.resize(f.size());
                for (size_t i = 0; i < f.size(); ++i) e.small[i] = int16_t(f[i] + 0.5f);
                if (e.inPool) e.thumb = loadThumb(dir, e.key);
            }
        };
        std::vector<std::future<void>> jobs;
        for (int file = 0; file < kTrackFiles; ++file) jobs.push_back(std::async(std::launch::async, work, file));
        for (auto& j : jobs) j.get();
        return idx;
    });
    // bytes compared to recognise the track in memory: spread over the 4 bitplanes
    samples_.clear();
    uint32_t s = 12345;
    for (int i = 0; i < 4096; ++i) { s = s * 1103515245u + 12345u; samples_.push_back((s >> 8) % uint32_t(4 * wm::kTrackPlane)); }
    std::sort(samples_.begin(), samples_.end());
}

bool Remaster::indexed() {
    if (!index_ && ready(indexJob_)) index_ = indexJob_.get();
    return bool(index_);
}

int Remaster::inPool() {
    if (!indexed()) return 0;
    int n = 0;
    for (const Entry& e : *index_) n += e.inPool;
    return n;
}

int Remaster::recognise(const amiga::Machine& m, uint32_t bmp) {
    if (!indexed()) return -1;
    const uint8_t* live = (bmp >= 0x1000 && bmp + 4 * wm::kTrackPlane <= 0x200000) ? const_cast<amiga::Machine&>(m).chip() + bmp : nullptr;   // the track is in chip memory
    if (!live) return -1;
    auto share = [&](int n) {
        const auto& pl = (*index_)[size_t(n)].planes;
        if (pl.empty()) return 0.0;
        int same = 0;
        for (uint32_t o : samples_) same += pl[o] == live[o];
        return double(same) / double(samples_.size());
    };
    // the track in memory: still the same one (the game paints marks and texts on it), or another one
    if (current_ < 0 || share(current_) < 0.8) {
        int best = -1;
        double bs = 0;
        for (int n = 0; n < kTracks; ++n) { const double s = share(n); if (s > bs) { bs = s; best = n; } }
        current_ = bs >= 0.8 ? best : -1;
    }
    return current_;
}

const RemasterTrack* Remaster::track(const amiga::Machine& m, uint32_t bmp) {
    if (recognise(m, bmp) < 0) return nullptr;
    if (track_ && track_->n == current_) return track_.get();
    if (ready(job_)) {
        auto r = job_.get();
        if (r) track_ = r; else if (jobFor_ >= 0) failed_[jobFor_] = true;
        jobFor_ = -1;
        if (track_ && track_->n == current_) return track_.get();
    }
    const Entry& e = (*index_)[size_t(current_)];
    if (!job_.valid() && e.inPool && !failed_[current_]) {
        track_.reset();                      // one picture in memory at a time (34 MB)
        jobFor_ = current_;
        const std::string file = wm::trackPoolFile(pool_, e.key);
        const int n = current_;
        const uint8_t* planes = e.planes.data();
        uint8_t pal[16][3];
        std::copy(&e.pal[0][0], &e.pal[0][0] + 48, &pal[0][0]);
        job_ = std::async(std::launch::async, [file, n, planes, pal]() -> std::shared_ptr<RemasterTrack> {
            int w = 0, h = 0;
            std::vector<uint8_t> rgba;
            std::string err;
            if (!dm::readPng(file, w, h, rgba, err) || w != 4 * wm::kTrackW || h != 4 * wm::kTrackH) return nullptr;
            auto r = std::make_shared<RemasterTrack>();
            static std::atomic<uint64_t> serials{0};
            r->serial = ++serials;
            r->n = n; r->planes = planes;
            std::copy(&pal[0][0], &pal[0][0] + 48, &r->pal[0][0]);
            r->w = w; r->h = h;
            r->px.resize(size_t(w) * h);
            for (size_t k = 0; k < r->px.size(); ++k) r->px[k] = uint32_t(rgba[k * 4]) << 16 | uint32_t(rgba[k * 4 + 1]) << 8 | rgba[k * 4 + 2];
            r->hw = w / 2; r->hh = h / 2;
            r->half.resize(size_t(r->hw) * r->hh);
            for (int y = 0; y < r->hh; ++y)
                for (int x = 0; x < r->hw; ++x) {
                    const uint32_t* a = &r->px[size_t(2 * y) * w + size_t(2 * x)];
                    const uint32_t* b = a + w;
                    uint32_t rb = (a[0] & 0xFF00FF) + (a[1] & 0xFF00FF) + (b[0] & 0xFF00FF) + (b[1] & 0xFF00FF) + 0x020002;
                    uint32_t g = (a[0] & 0xFF00) + (a[1] & 0xFF00) + (b[0] & 0xFF00) + (b[1] & 0xFF00) + 0x200;
                    r->half[size_t(y) * r->hw + size_t(x)] = ((rb >> 2) & 0xFF00FF) | ((g >> 2) & 0xFF00);
                }
            return r;
        });
    }
    return nullptr;
}

const RemasterThumb* Remaster::thumb(int n) {
    if (n < 0 || n >= kTracks || !indexed()) return nullptr;
    if (ready(thumbJob_)) {
        auto t = thumbJob_.get();
        if (t) thumbs_[thumbFor_] = t; else thumbFailed_[thumbFor_] = true;
        thumbFor_ = -1;
    }
    if (auto it = thumbs_.find(n); it != thumbs_.end()) return it->second.get();
    const Entry& e = (*index_)[size_t(n)];
    if (e.thumb) return e.thumb.get();
    if (!thumbJob_.valid() && e.inPool && !thumbFailed_[n]) {
        thumbFor_ = n;
        thumbJob_ = std::async(std::launch::async, loadThumb, pool_, e.key);
    }
    return nullptr;
}

int Remaster::matchThumb(const uint32_t* rgb, int col) {
    if (col < 0 || col >= kTracksPerFile || !indexed()) return -1;
    double best = 1e9, second = 1e9;
    int bestN = -1;
    for (int page = 0; page < kTrackFiles; ++page) {
        const int n = page * kTracksPerFile + col;
        const auto& s = (*index_)[size_t(n)].small;
        if (s.empty()) continue;
        double d = 0;
        for (int i = 0; i < kThumbW * kThumbH; ++i) {
            const uint32_t c = rgb[i];
            d += std::abs(int((c >> 16) & 255) - s[size_t(i) * 3]) + std::abs(int((c >> 8) & 255) - s[size_t(i) * 3 + 1]) +
                 std::abs(int(c & 255) - s[size_t(i) * 3 + 2]);
        }
        d /= kThumbW * kThumbH * 3;
        if (d < best) { second = best; best = d; bestN = n; } else if (d < second) second = d;
    }
    // measured on the four pages (2026-11-23): the right track 17-34, the others 25 or more above it
    return best < 38 && second - best >= 8 ? bestN : -1;
}

std::string Remaster::status() {
    if (!indexed()) return "reading the tracks";
    std::string s = std::to_string(inPool()) + " of 24 remastered tracks";
    if (current_ >= 0) s += ", track " + std::to_string(current_ / kTracksPerFile + 1) + "." + std::to_string(current_ % kTracksPerFile + 1);
    return s;
}

int Remaster::writeTestPool() {
    if (!indexed() || !index_) return 0;
    int n = 0;
    for (const auto& e : *index_) {
        if (e.planes.empty()) continue;
        const int W = 4 * wm::kTrackW, H = 4 * wm::kTrackH;
        std::vector<uint8_t> rgb(size_t(W) * H * 3);
        for (int y = 0; y < wm::kTrackH; ++y)
            for (int x = 0; x < wm::kTrackW; ++x) {
                const size_t i = size_t(y) * wm::kTrackStride + size_t(x >> 3);
                const int sh = 7 - (x & 7);
                int c = 0;
                for (int p = 0; p < 4; ++p) c |= ((e.planes[i + size_t(p) * wm::kTrackPlane] >> sh) & 1) << p;
                for (int yy = 0; yy < 4; ++yy)
                    for (int xx = 0; xx < 4; ++xx) {
                        uint8_t* o = &rgb[(size_t(y * 4 + yy) * W + size_t(x * 4 + xx)) * 3];
                        o[0] = e.pal[c][0]; o[1] = e.pal[c][1]; o[2] = e.pal[c][2];
                    }
            }
        dm::writePng(wm::trackPoolFile(pool_, e.key), W, H, rgb);
        ++n;
    }
    return n;
}

} // namespace us

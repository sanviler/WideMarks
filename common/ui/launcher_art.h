// WideMarks: the pictures of the game buttons of the launcher (games/<id>/launcher.png, kTile x kTile, RGB).
// Nothing of the games is distributed: each game makes its picture from the player's own files, at its first
// start and whenever the picture is missing (a remastered track of the shared pool, or the original track when the
// pool has none, plus a logo or a picture of the game). The launcher only reads the file; without it the button
// shows that the game files are needed.
// Header only (used by the games and by the launcher). Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "build/trackpool.h"
#include "formats/ilbm.h"
#include "build/toolchain.h"
#include "os/paths.h"
#include "platform/png_read.h"
#include "platform/png_write.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace wm::art {

constexpr int kTile = 272;                      // the picture inside a game button of the launcher

// an RGB picture with an optional alpha (empty = opaque)
struct Pic {
    int w = 0, h = 0;
    std::vector<uint8_t> rgb, a;
    bool empty() const { return w <= 0 || h <= 0; }
};

inline std::filesystem::path tileFile(const std::filesystem::path& appDir, const std::string& id) { return gameFolder(appDir, id) / "launcher.png"; }

// area average (every source pixel counted by the part of it inside the destination pixel): for reductions
inline Pic resample(const Pic& s, int w, int h) {
    Pic d; d.w = w; d.h = h; d.rgb.assign(size_t(w) * h * 3, 0);
    const bool alpha = !s.a.empty();
    if (alpha) d.a.assign(size_t(w) * h, 0);
    const double sx = double(s.w) / w, sy = double(s.h) / h;
    for (int y = 0; y < h; ++y) {
        const double y0 = y * sy, y1 = (y + 1) * sy;
        for (int x = 0; x < w; ++x) {
            const double x0 = x * sx, x1 = (x + 1) * sx;
            double acc[4] = {0, 0, 0, 0}, wsum = 0;
            for (int yy = int(y0); yy < int(std::ceil(y1)) && yy < s.h; ++yy) {
                const double wy = std::min(y1, yy + 1.0) - std::max(y0, double(yy));
                for (int xx = int(x0); xx < int(std::ceil(x1)) && xx < s.w; ++xx) {
                    const double wgt = wy * (std::min(x1, xx + 1.0) - std::max(x0, double(xx)));
                    const size_t i = size_t(yy) * s.w + xx;
                    const double al = alpha ? s.a[i] / 255.0 : 1.0;      // colours weighted by their alpha
                    for (int k = 0; k < 3; ++k) acc[k] += s.rgb[i * 3 + k] * wgt * al;
                    acc[3] += wgt * al; wsum += wgt;
                }
            }
            const size_t o = size_t(y) * w + x;
            for (int k = 0; k < 3; ++k) d.rgb[o * 3 + k] = uint8_t(acc[3] > 0 ? std::clamp(acc[k] / acc[3], 0.0, 255.0) + 0.5 : 0);
            if (alpha) d.a[o] = uint8_t(std::clamp(wsum > 0 ? acc[3] / wsum * 255.0 + 0.5 : 0.0, 0.0, 255.0));
        }
    }
    return d;
}

inline Pic crop(const Pic& s, int x, int y, int w, int h) {
    Pic d; d.w = w; d.h = h; d.rgb.assign(size_t(w) * h * 3, 0);
    if (!s.a.empty()) d.a.assign(size_t(w) * h, 0);
    for (int yy = 0; yy < h; ++yy)
        for (int xx = 0; xx < w; ++xx) {
            const int sx = x + xx, sy = y + yy;
            if (sx < 0 || sy < 0 || sx >= s.w || sy >= s.h) continue;
            const size_t i = size_t(sy) * s.w + sx, o = size_t(yy) * w + xx;
            for (int k = 0; k < 3; ++k) d.rgb[o * 3 + k] = s.rgb[i * 3 + k];
            if (!s.a.empty()) d.a[o] = s.a[i];
        }
    return d;
}

// darkens rows y0..y1 of the picture towards black: strength from s0 (at y0) to s1 (at y1), 0-1
inline void shade(Pic& p, int y0, int y1, double s0, double s1) {
    for (int y = std::max(0, y0); y <= std::min(p.h - 1, y1); ++y) {
        const double t = y1 > y0 ? double(y - y0) / (y1 - y0) : 1.0, k = 1.0 - (s0 + (s1 - s0) * t);
        for (int x = 0; x < p.w; ++x)
            for (int c = 0; c < 3; ++c) { uint8_t& v = p.rgb[(size_t(y) * p.w + x) * 3 + c]; v = uint8_t(v * k); }
    }
}

// src over dst at x, y (alpha of src if any)
inline void over(Pic& dst, const Pic& src, int x, int y) {
    for (int yy = 0; yy < src.h; ++yy)
        for (int xx = 0; xx < src.w; ++xx) {
            const int dx = x + xx, dy = y + yy;
            if (dx < 0 || dy < 0 || dx >= dst.w || dy >= dst.h) continue;
            const size_t i = size_t(yy) * src.w + xx, o = size_t(dy) * dst.w + dx;
            const int al = src.a.empty() ? 255 : src.a[i];
            for (int k = 0; k < 3; ++k) dst.rgb[o * 3 + k] = uint8_t((src.rgb[i * 3 + k] * al + dst.rgb[o * 3 + k] * (255 - al) + 127) / 255);
        }
}

// an IFF ILBM of the game; transparent: the colour index left out (-1: none, -2: the colour of the top-left pixel)
inline bool fromIlbm(const std::vector<uint8_t>& file, int transparent, Pic& out, std::string& err) {
    try {
        const dm::IlbmImage img = dm::decodeIlbm(file);
        const auto rgb = img.toRgb();
        out = Pic{}; out.w = img.width; out.h = img.height;
        if (transparent == -2) transparent = img.indices.empty() ? -1 : img.indices[0];
        out.rgb.resize(size_t(out.w) * out.h * 3);
        if (transparent >= 0) out.a.assign(size_t(out.w) * out.h, 255);
        for (size_t i = 0; i < size_t(out.w) * out.h; ++i) {
            out.rgb[i * 3] = rgb[i].r; out.rgb[i * 3 + 1] = rgb[i].g; out.rgb[i * 3 + 2] = rgb[i].b;
            if (transparent >= 0 && !img.ham && img.indices[i] == transparent) out.a[i] = 0;
        }
        return true;
    } catch (const std::exception& e) { err = e.what(); return false; }
}

inline bool loadPng(const std::string& path, Pic& out, std::string& err) {
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    if (!dm::readPng(path, w, h, rgba, err) || w <= 0 || h <= 0) return false;
    out = Pic{}; out.w = w; out.h = h; out.rgb.resize(size_t(w) * h * 3);
    for (size_t i = 0; i < size_t(w) * h; ++i) for (int k = 0; k < 3; ++k) out.rgb[i * 3 + k] = rgba[i * 4 + k];
    return true;
}

inline bool savePng(const std::filesystem::path& path, const Pic& p) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    const auto tmp = std::filesystem::path(path).concat(".tmp");
    if (!dm::writePng(utf8Of(tmp), p.w, p.h, p.rgb)) return false;
    std::filesystem::rename(tmp, path, ec);
    return !ec;
}

// A square of a track (its whole height, centred at the fraction cx of its width) reduced to kTile: the remastered
// picture of the shared pool when there is one, otherwise the original track. raw: the unpacked track file.
inline bool trackSquare(const std::string& appDir, const std::vector<uint8_t>& raw, double cx, Pic& out, std::string& err) {
    Pic t;
    const std::string pool = trackPoolFile(trackPoolDir(appDir), trackKey(raw));
    std::string e;
    if (!(trackInPool(trackPoolDir(appDir), trackKey(raw)) && loadPng(pool, t, e))) {
        if (!isTrackFile(raw)) { err = "not a track"; return false; }
        t = Pic{}; t.w = kTrackW; t.h = kTrackH;
        trackRgb(raw, t.rgb);
    }
    const int side = t.h, x = std::clamp(int(t.w * cx) - side / 2, 0, std::max(0, t.w - side));
    out = resample(crop(t, x, 0, side, side), kTile, kTile);
    return true;
}

} // namespace wm::art

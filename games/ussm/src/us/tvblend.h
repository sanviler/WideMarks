// The cars of Ultimate Super Skidmarks as a television showed them (CLASSIC MODE). The cars of the AGA/CD32 version
// are drawn with a checkerboard of two colours (the colour of the car and a dark tint; the shadows: dark and
// ground), made to melt into one shade on the TV of a CD32. The port melts them the same way, in the picture only
// (the data of the game are untouched): each pixel of a car is mixed with its left and right neighbours (1-2-1, as
// the bandwidth of a composite signal) and with the lines above and below (1-6-1: a pixel is twice as high as wide),
// only with pixels of the car: the outline stays sharp, closer to pixel art (0.4.5; before, the edges melted into
// the ground over one pixel, as on a TV); the shadows become a shade.
// Where: in the race, the sprites (the cars, 64 pixels wide: FMODE sprite width 4x; the menus use narrow sprites
// for the pointer, the ball and the paddles, left as they are; the leaderboard shows its cars with wide sprites
// too); on the SELECT CARS page, the pictures of the cars.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "amiga/machine.h"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace us {

// out = fb with the pixels of region (non-zero) melted
// The pixels between two pixels of the region (left and right, or above and below) join it: the holes of a
// checkerboard (the shadows: dark and transparent) melt into a shade, the ground outside the outline does not
inline void fillGaps(std::vector<uint8_t>& region, int w, int h) {
    static thread_local std::vector<uint8_t> src;
    src = region;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t k = size_t(y) * size_t(w) + size_t(x);
            if (src[k]) continue;
            const bool lr = x > 0 && x + 1 < w && src[k - 1] && src[k + 1];
            const bool ud = y > 0 && y + 1 < h && src[k - size_t(w)] && src[k + size_t(w)];
            if (lr || ud) region[k] = 1;
        }
}

// keep (optional, same size): pixels left sharp and not mixed into their neighbours (the pointer of the menus:
// 0.4.4 feedback, a box left out around it showed the checkerboard of the car under it)
inline void tvBlend(const std::vector<uint32_t>& fb, const std::vector<uint8_t>& region, int w, int h, std::vector<uint32_t>& out,
                    const std::vector<uint8_t>* keep = nullptr) {
    out = fb;
    const bool hasKeep = keep && keep->size() == fb.size();
    int cx = 0, cy = 0;                                  // the pixel being melted: stands in for a neighbour left out
    // 0.4.5 (feedback: lighter, closer to pixel art, above all at the outer edges): only the pixels of the region
    // are melted and only with pixels of the region; the ground around a car is neither changed nor mixed in, so
    // the outline stays sharp and the checkerboard inside still melts into one shade
    auto px = [&](int x, int y) {
        x = x < 0 ? 0 : x >= w ? w - 1 : x;
        y = y < 0 ? 0 : y >= h ? h - 1 : y;
        const size_t k = size_t(y) * size_t(w) + size_t(x);
        if (!region[k] || (hasKeep && (*keep)[k])) return fb[size_t(cy) * size_t(w) + size_t(cx)];
        return fb[k];
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (!region[size_t(y) * size_t(w) + size_t(x)]) continue;
            if (hasKeep && (*keep)[size_t(y) * size_t(w) + size_t(x)]) continue;
            cx = x; cy = y;
            unsigned r = 0, g = 0, b = 0;
            auto add = [&](uint32_t c, unsigned k) { r += ((c >> 16) & 255) * k; g += ((c >> 8) & 255) * k; b += (c & 255) * k; };
            for (int dy = -1; dy <= 1; ++dy) {           // 1-2-1 on this line (x6) and on the lines around (x1): 32
                const unsigned k = dy ? 1 : 6;
                add(px(x - 1, y + dy), k);
                add(px(x, y + dy), 2 * k);
                add(px(x + 1, y + dy), k);
            }
            out[size_t(y) * size_t(w) + size_t(x)] = ((r + 16) / 32) << 16 | ((g + 16) / 32) << 8 | ((b + 16) / 32);
        }
}

// The cars of the picture of m melted (needs m.setSpriteMask(true)); a5 = base of the game's variables (0 = not
// known yet). Returns false when there is nothing to melt (out untouched: use the framebuffer).
inline bool classicCars(const amiga::Machine& m, uint32_t a5, std::vector<uint32_t>& out) {
    constexpr int w = amiga::Machine::kFbWidth, h = amiga::Machine::kFbHeight;
    const auto& fb = m.framebuffer();
    const auto& mask = m.spriteMask();
    static thread_local std::vector<uint8_t> region;
    region.assign(fb.size(), 0);
    bool any = false;
    // the race: wide sprites (FMODE bits 3-2 = 3), each with the pixels around it
    if ((m.customReg(0x1FC) & 0xC) == 0xC && mask.size() == fb.size()) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                if (!mask[size_t(y) * w + size_t(x)]) continue;
                any = true;
                region[size_t(y) * w + size_t(x)] = 1;           // the car only: its outline stays sharp
            }
    }
    // SELECT CARS (menu list 5): the pictures of the cars, image gadgets of 68 x 29 (hires pixels, lines) placed from
    // the top left corner of the menu (hires pixel 130, line 18 of the framebuffer)
    if (a5 && m.peek16(a5 - 32624) == 5) {
        const uint32_t lists = m.peek32(a5 - 31864);
        const uint32_t arr = lists ? m.peek32(lists + 5 * 32 + 4) : 0;
        for (uint32_t g = 0; arr && g < 40; ++g) {
            const uint32_t a = arr + g * 32;
            if (m.peek16(a + 8) != 4) continue;
            // inside the bevel of the button (3 pixels at the sides, 2 lines above and below)
            const int gx = 130 + int16_t(m.peek16(a)) + 3, gy = 18 + int16_t(m.peek16(a + 2)) + 2;
            const int gw = int16_t(m.peek16(a + 4)) - 6, gh = int16_t(m.peek16(a + 6)) - 4;
            if (gw <= 0 || gh <= 0 || gw > 200 || gh > 100) continue;
            // the car only, not the background of the button (the outline stays sharp)
            const uint32_t bg = (gy >= 0 && gx >= 0 && gy < h && gx < w) ? fb[size_t(gy) * w + size_t(gx)] & 0xFFFFFF : 0;
            for (int y = std::max(0, gy); y < std::min(h, gy + gh); ++y)
                for (int x = std::max(0, gx); x < std::min(w, gx + gw); ++x)
                    if ((fb[size_t(y) * w + size_t(x)] & 0xFFFFFF) != bg) region[size_t(y) * w + size_t(x)] = 1;
            any = true;
        }
    }
    if (!any) return false;
    fillGaps(region, w, h);
    // the pointer of the menus (the leaderboard shows it over the wide sprites of its cars) stays sharp: the menu
    // library draws it at hires pixel 130 + x, line 18 + y ($2331A6/$2331A8, shown when $23319E is set)
    // Only the pixels of the pointer's own sprite stay sharp (before 0.4.5 a whole box around it was left out: the
    // checkerboard of the car under the pointer showed in a square). The pointer's sprite: the one most often in
    // front at its top left corner.
    static thread_local std::vector<uint8_t> keep;
    keep.clear();
    if (m.peek16(0x23319E) && mask.size() == fb.size()) {
        const int px = 130 + int16_t(m.peek16(0x2331A6)), py = 18 + int16_t(m.peek16(0x2331A8));
        int count[256] = {};
        for (int y = std::max(0, py - 2); y < std::min(h, py + 6); ++y)
            for (int x = std::max(0, px - 3); x < std::min(w, px + 6); ++x) ++count[mask[size_t(y) * w + size_t(x)]];
        int spr = 0, best = 0;
        for (int k = 1; k < 256; ++k) if (count[k] > best) { best = count[k]; spr = k; }
        if (spr > 0) {
            keep.assign(fb.size(), 0);
            for (int y = std::max(0, py - 2); y < std::min(h, py + 14); ++y)
                for (int x = std::max(0, px - 3); x < std::min(w, px + 22); ++x)
                    if (mask[size_t(y) * w + size_t(x)] == spr) keep[size_t(y) * w + size_t(x)] = 1;
        }
    }
    tvBlend(fb, region, w, h, out, keep.empty() ? nullptr : &keep);
    return true;
}

} // namespace us

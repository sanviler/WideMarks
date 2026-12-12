// SkidMarks Recomp: the picture shown in the window, taken from the machine's frame.
// Skidmarks mixes resolutions: the title menu is hires (640 pixels), the other menus and the race are lores with a
// hires text line under the track. The view therefore keeps the hires pixels and doubles the lines: one fixed
// area for every screen, colour clocks $81-$1C1 (640 hires pixels) and lines $1E-$135 (280 lines, 560 rows).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "amiga/machine.h"
#include "formats/palette.h"
#include <vector>

namespace sk {

constexpr int kViewX = 0x81, kViewY = 0x1E, kViewLoresW = 320, kViewLines = 280;
constexpr int kViewW = kViewLoresW * 2, kViewH = kViewLines * 2;

// SELECT CAR of the game: the pictures of the Porsche and the Camaro have a black top line that the game draws over
// the white frame of the large picture (top edge, rows 176-177, and the top of the left edge): white again, as for
// the pick-up and the buggy. Only when the page is recognisable (white right and left edges of that frame).
inline void fixSelectCar(std::vector<dm::Rgb>& v) {
    constexpr int x0 = 288, x1 = 610, y0 = 176;
    auto at = [&](int x, int y) -> dm::Rgb& { return v[size_t(y) * kViewW + size_t(x)]; };
    auto white = [](const dm::Rgb& c) { return c.r == 255 && c.g == 255 && c.b == 255; };
    auto black = [](const dm::Rgb& c) { return c.r == 0 && c.g == 0 && c.b == 0; };
    if (!white(at(x1 - 2, y0)) || !white(at(x1 - 1, y0 + 1)) || !white(at(x0, 220)) || !white(at(x1 - 2, 300)) || !white(at(x0 + 1, 400))) return;
    for (int x = x0 + 2; x < x1 - 2; x += 8) if (!black(at(x, y0)) || !black(at(x, y0 + 1))) return;
    for (int y = y0; y < y0 + 2; ++y) for (int x = x0; x < x1; ++x) if (black(at(x, y))) at(x, y) = {255, 255, 255};
    for (int y = y0 + 2; y < y0 + 24; ++y) for (int x = x0; x < x0 + 2; ++x) if (black(at(x, y))) at(x, y) = {255, 255, 255};
}

inline void copyView(const amiga::Machine& m, std::vector<dm::Rgb>& out) {
    const auto& fb = m.framebuffer();
    out.resize(size_t(kViewW) * kViewH);
    const int x0 = (kViewX - amiga::Machine::kFbFirstLores) * 2, y0 = kViewY - amiga::Machine::kFbFirstLine;
    for (int y = 0; y < kViewLines; ++y) {
        dm::Rgb* row = &out[size_t(y) * 2 * kViewW];
        for (int x = 0; x < kViewW; ++x) {
            const int sx = x0 + x, sy = y0 + y;
            uint32_t c = 0;
            if (sx >= 0 && sy >= 0 && sx < amiga::Machine::kFbWidth && sy < amiga::Machine::kFbHeight)
                c = fb[size_t(sy) * amiga::Machine::kFbWidth + size_t(sx)];
            row[x] = dm::Rgb{uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)};
        }
        std::copy(row, row + kViewW, row + kViewW);
    }
    fixSelectCar(out);
}

} // namespace sk

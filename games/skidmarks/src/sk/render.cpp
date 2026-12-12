// SkidMarks Recomp: native picture of the race (see render.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "sk/render.h"
#include "os/env.h"
#include <cstdio>
#include "sk/game.h"
#include "sk/remaster.h"
#include "sk/carmodels.h"
#include <algorithm>
#include <cmath>
#include <thread>
#include <chrono>

namespace sk {

namespace {
// Remastered shadows: how dark at the centre (0.85 until 0.6.7; the user asked for 30-40 points more transparency).
constexpr double kShadowDark = 0.50;
// A pixel under a shadow: darker by `a` (0-1) and a little more saturated, as a surface in the shade looks; the
// colour of what is below (earth, kerbs, lines, snow) stays, so the shadow takes the tone of every surface it crosses.
inline void shade(dm::Rgb& d, double a) {
    const double keep = 1.0 - a, sat = 1.0 + 0.35 * a;
    const double l = 0.299 * d.r + 0.587 * d.g + 0.114 * d.b;
    auto ch = [&](uint8_t c) { return uint8_t(std::clamp((l + (c - l) * sat) * keep, 0.0, 255.0) + 0.5); };
    d = dm::Rgb{ch(d.r), ch(d.g), ch(d.b)};
}
} // namespace

namespace {
// rows [ya, yb) drawn in bands on up to 4 threads (the track is most of the cost of the race picture)
template <class F> void parallelRows(int ya, int yb, F& band) {
    const int n = std::clamp(int(std::thread::hardware_concurrency()), 1, 4);
    if (n == 1 || yb - ya < 64) { band(ya, yb); return; }
    std::vector<std::thread> pool;
    const int step = (yb - ya + n - 1) / n;
    for (int k = 1; k < n; ++k) { const int a0 = ya + k * step, a1 = std::min(yb, a0 + step); if (a0 < a1) pool.emplace_back([&band, a0, a1] { band(a0, a1); }); }
    band(ya, std::min(yb, ya + step));
    for (auto& t : pool) t.join();
}
constexpr int kDiwLeft = 0x81;                // horizontal position of the first pixel fetched with DDFSTRT = $38
constexpr uint32_t kPlaneSize = uint32_t(kTrackStride) * kTrackH;

inline dm::Rgb rgb(uint32_t c) { return dm::Rgb{uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)}; }
inline dm::Rgb mix(dm::Rgb a, dm::Rgb b, unsigned wb) {          // wb: weight of b, 0-256
    const unsigned wa = 256 - wb;
    return dm::Rgb{uint8_t((a.r * wa + b.r * wb) >> 8), uint8_t((a.g * wa + b.g * wb) >> 8), uint8_t((a.b * wa + b.b * wb) >> 8)};
}
// "sharp bilinear": for every output pixel the source pixel under its centre and how much of the next one it
// covers (source pixels larger than output pixels: only the borders between them are blended)
void axis(int n, double srcStart, double step, int srcMax, std::vector<int>& a, std::vector<uint16_t>& wt) {
    a.resize(size_t(n)); wt.resize(size_t(n));
    for (int i = 0; i < n; ++i) {
        const double lo = srcStart + i * step, hi = lo + step;
        int i0 = int(std::floor(lo));
        const int i1 = int(std::floor(hi - 1e-9));
        unsigned wgt = 0;
        if (i1 > i0) wgt = unsigned(std::lround((hi - i1) / step * 256.0));
        i0 = std::clamp(i0, 0, srcMax - 1);
        a[size_t(i)] = i0;
        wt[size_t(i)] = uint16_t(i0 + 1 < srcMax ? std::min(wgt, 256u) : 0);
    }
}
} // namespace

std::vector<CopperView> copperViews(const amiga::Machine& m) {
    std::vector<CopperView> views;
    uint16_t reg[0x100];
    for (int i = 0; i < 0x100; ++i) reg[i] = m.customReg(uint32_t(i) * 2);
    auto r = [&](int off) -> uint16_t& { return reg[off / 2]; };
    r(0x96) = 0;                                  // the copper list turns the display on for each band
    uint32_t pc = uint32_t(r(0x80)) << 16 | r(0x82);
    int line = 0;
    bool wrapped = false, open = false;
    CopperView cur;
    uint32_t col[256];
    for (int i = 0; i < 256; ++i) col[i] = m.colorRgb(i);
    auto snapshot = [&](CopperView& v) {
        for (int i = 0; i < 32; ++i) v.colour[i] = col[i];
        v.bplcon0 = r(0x100); v.bplcon1 = r(0x102); v.bplcon3 = r(0x106); v.fmode = r(0x1FC);
        v.diwstrt = r(0x8E); v.diwstop = r(0x90); v.ddfstrt = r(0x92);
        for (int p = 0; p < 4; ++p) v.bpl[p] = uint32_t(r(0xE0 + p * 4)) << 16 | r(0xE2 + p * 4);
        for (int s = 0; s < 8; ++s) {
            v.sprpos[s] = r(0x140 + s * 8); v.sprctl[s] = r(0x142 + s * 8);
            v.sprpt[s] = uint32_t(r(0x120 + s * 4)) << 16 | r(0x122 + s * 4);
        }
    };
    for (int steps = 0; steps < 6000; ++steps) {
        const uint16_t w1 = m.peek16(pc), w2 = m.peek16(pc + 2);
        pc += 4;
        if (!(w1 & 1)) {                              // MOVE
            const int off = w1 & 0x1FE;
            if (off == 0x88) { pc = uint32_t(r(0x80)) << 16 | r(0x82); continue; }
            if (off == 0x8A) { pc = uint32_t(r(0x84)) << 16 | r(0x86); continue; }
            if (off == 0x96) {                        // DMACON: bitplanes on = a view starts, off = it ends
                const bool was = r(0x96) & 0x100;
                if (w2 & 0x8000) r(0x96) |= w2 & 0x7FFF; else r(0x96) &= uint16_t(~w2);
                const bool now = r(0x96) & 0x100;
                if (now && !was) { cur = CopperView{}; cur.first = line; snapshot(cur); open = true; }
                else if (!now && was && open) { cur.last = line; views.push_back(cur); open = false; }
                continue;
            }
            if (off >= 0x180 && off < 0x1C0) {        // a colour (AGA: bank and high / low nibbles chosen by BPLCON3)
                const int i = ((r(0x106) >> 13) & 7) * 32 + (off - 0x180) / 2;
                const uint32_t n = uint32_t((w2 >> 8) & 15) << 16 | uint32_t((w2 >> 4) & 15) << 8 | uint32_t(w2 & 15);
                col[i] = (r(0x106) & 0x200) ? ((col[i] & 0xF0F0F0) | n) : n * 17;
                continue;
            }
            r(off) = w2;
        } else if (!(w2 & 1)) {                       // WAIT
            if (w1 == 0xFFFF) break;
            const int vp = w1 >> 8, hp = w1 & 0xFE;
            line = vp + (wrapped ? 256 : 0) + (hp >= 0xE0 ? 1 : 0);
            if (vp == 0xFF && hp >= 0xDE) wrapped = true;
        }
    }
    if (open) { cur.last = kScreenFirstLine + kScreenLines; views.push_back(cur); }
    return views;
}

void Renderer::fit(const std::vector<dm::Rgb>& src, int sw, int sh, std::vector<dm::Rgb>& dst, int dw, int dh) {
    dst.assign(size_t(dw) * dh, dm::Rgb{0, 0, 0});
    if (sw <= 0 || sh <= 0 || int(src.size()) < sw * sh) return;
    const double s = std::min(double(dw) / sw, double(dh) / sh);
    const int ow = std::min(dw, int(std::lround(sw * s))), oh = std::min(dh, int(std::lround(sh * s)));
    const int ox = (dw - ow) / 2, oy = (dh - oh) / 2;
    std::vector<int> ca, ra; std::vector<uint16_t> cw, rw;
    axis(ow, 0, double(sw) / ow, sw, ca, cw);
    axis(oh, 0, double(sh) / oh, sh, ra, rw);
    for (int y = 0; y < oh; ++y) {
        const dm::Rgb* r0 = &src[size_t(ra[size_t(y)]) * sw];
        const dm::Rgb* r1 = rw[size_t(y)] ? r0 + sw : r0;
        dm::Rgb* o = &dst[size_t(oy + y) * dw + ox];
        for (int x = 0; x < ow; ++x) {
            const int a = ca[size_t(x)]; const unsigned wx = cw[size_t(x)];
            dm::Rgb top = wx ? mix(r0[a], r0[a + 1], wx) : r0[a];
            if (rw[size_t(y)]) { const dm::Rgb bot = wx ? mix(r1[a], r1[a + 1], wx) : r1[a]; top = mix(top, bot, rw[size_t(y)]); }
            o[x] = top;
        }
    }
}

bool Renderer::render(const amiga::Machine& m, std::vector<dm::Rgb>& out, int w, int h, double loresWidth) {
    sprites.clear();
    trackViews = 0;
    missing = 0;
    remasteredTrack = false;
    remasteredCars = 0;
    remasterPending = false;
    pass_ = game().passes;
    const uint32_t base = game().trackBase;
    if (!base || w <= 0 || h <= 0) return false;
    const uint32_t bmp = base + kTrackBitmap;
    const std::vector<CopperView> views = copperViews(m);
    auto isTrack = [&](const CopperView& v) {
        return (v.bplcon0 & 0xF000) == 0x4000 && v.bpl[0] >= bmp && v.bpl[0] < bmp + kPlaneSize && v.ddfstrt == 0x38 && !(v.fmode & 3) &&
               v.bpl[1] - v.bpl[0] == kPlaneSize && v.bpl[2] - v.bpl[1] == kPlaneSize && v.bpl[3] - v.bpl[2] == kPlaneSize;
    };
    int tracks = 0;
    for (const auto& v : views) tracks += isTrack(v);
    if (!tracks) return false;
    out.assign(size_t(w) * h, dm::Rgb{0, 0, 0});
    const double s = double(h) / kScreenLines;                  // output pixels per Amiga line (and low resolution pixel)
    const double loresW = loresWidth > 0 ? loresWidth : double(w) / s;
    // the views: one player = the game's band(s) at full width; two players side by side = two columns cut to the
    // chosen shape; three or four players = a grid of views made from the car records
    const bool quad = players >= 3 && !halfPixels;
    const bool side = !quad && splitVertical && tracks == 2 && !halfPixels;
    if (wholeTrack && !halfPixels) {
        // HI-RES / SUPER HI-RES: the whole track across the picture (its width; black bands above and below), one
        // view for every number of players, every car from its record. The game's other bands (the text lines
        // with laps and times) below the track, at the same scale.
        const CopperView* first = nullptr;
        for (const auto& v : views) if (isTrack(v)) { first = &v; break; }
        const double tw = kTrackW - 2.0 * kWholeCrop, sw = double(w) / tw;
        const int th = std::min(h, int(std::lround(kTrackH * sw)));
        int ty = (h - th) / 2;
        // the bands of the game that are not track (one text line under each view), stacked under the track
        double otherH = 0;
        for (const auto& v : views)
            if (!isTrack(v)) otherH += std::max(0, std::min(v.last, kScreenFirstLine + kScreenLines) - std::max(v.first, kScreenFirstLine)) * sw;
        if (ty + th + otherH > h) ty = std::max(0, h - th - int(std::ceil(otherH)));
        viewRects.assign(1, Rect{0, ty, w, th});
        hudRects.clear(); mapRect = {}; hudOverlay = false;
        whole_ = true;
        drawTrack(m, *first, out, w, h, sw, tw, 0, &viewRects[0]);
        whole_ = false;
        double y = ty + th;
        for (const auto& v : views) {
            if (isTrack(v)) continue;
            const int l0 = std::max(v.first, kScreenFirstLine), l1 = std::min(v.last, kScreenFirstLine + kScreenLines);
            if (l1 <= l0) continue;
            drawOther(m, v, out, w, h, sw, y - (l0 - kScreenFirstLine) * sw, int(y));
            y += (l1 - l0) * sw;
        }
        trackViews = 1;
        return true;
    }
    layout(quad ? players : side ? 2 : 1, w, h);
    if (quad) {
        const CopperView* first = nullptr;
        for (const auto& v : views) if (isTrack(v)) { first = &v; break; }
        for (int i = 0; i < players; ++i)
            drawTrack(m, *first, out, w, h, s, double(viewRects[size_t(i)].w) / s, i, &viewRects[size_t(i)], true);
        trackViews = players;
        return true;
    }
    int index = 0;
    for (const auto& v : views) {
        if (isTrack(v)) {
            drawTrack(m, v, out, w, h, s, side ? double(viewRects[0].w) / s : loresW, index, side ? &viewRects[size_t(index)] : nullptr);
            ++index;
        } else if (!side) drawOther(m, v, out, w, h, s);         // (side by side: the text lines of the stacked views have no place)
    }
    trackViews = tracks;
    return true;
}

// Where the views and the free areas go (output pixels). The gap between views: 1/240 of the width (8 at 1080p).
//   1 player: the whole picture, no panels yet (the game's own lines stay).
//   2 players: two columns; the shape leaves bands above and below: player i's panel = the band above its view
//   (full shape: none -> overlay in the top corner of the view).
//   3-4 players: 2 x 2 cells of (w - gap) / 2 x (h - gap) / 2; each view cut to the shape and pushed towards the
//   centre of the picture, so the free columns are at the outer edges: player i's panel = the column beside its
//   view (left players on the left, right players on the right); with the whole cell (16:9) an overlay in the outer
//   top corner. Three players: the fourth cell (bottom right) = mapRect.
void Renderer::layout(int n, int w, int h) {
    viewRects.clear(); hudRects.clear(); mapRect = {}; hudOverlay = false;
    const int gap = std::max(2, int(std::lround(w / 240.0)));
    auto overlay = [&](const Rect& v, bool right) {        // a corner panel inside a view
        const int ph = std::max(24, h / 9), pw = std::min(v.w / 2, ph * 3);
        return Rect{right ? v.x + v.w - pw - gap : v.x + gap, v.y + gap, pw, ph};
    };
    if (n <= 1) { viewRects.push_back({0, 0, w, h}); return; }
    if (n == 2) {
        const int colW = (w - gap) / 2;
        int rh = splitShape == 0 ? h : splitShape == 2 ? colW * 3 / 4 : colW * 7 / 8;
        rh = std::min(rh, h);
        viewRects.push_back({0, (h - rh) / 2, colW, rh});
        viewRects.push_back({w - colW, (h - rh) / 2, colW, rh});
        const int band = (h - rh) / 2 - gap;
        hudOverlay = band < h / 20;
        for (int i = 0; i < 2; ++i) {
            const Rect& v = viewRects[size_t(i)];
            hudRects.push_back(hudOverlay ? overlay(v, i == 1) : Rect{v.x, 0, v.w, band});
        }
        return;
    }
    const int cellW = (w - gap) / 2, cellH = (h - gap) / 2;
    int vw = splitShape == 0 ? cellW : splitShape == 2 ? cellH * 4 / 3 : cellH * 8 / 7;
    vw = std::min(vw, cellW);
    const int side = cellW - vw - gap;                     // free column at the outer edge of each cell
    hudOverlay = side < w / 24;
    for (int i = 0; i < 4; ++i) {
        const int col = i & 1, row = i >> 1;
        const Rect v{col ? cellW + gap : cellW - vw, row ? cellH + gap : 0, vw, cellH};
        if (i < n) {
            viewRects.push_back(v);
            hudRects.push_back(hudOverlay ? overlay(v, col == 1) : Rect{col ? v.x + vw + gap : 0, v.y, side, cellH});
        } else mapRect = v;
    }
}

void Renderer::drawLayoutGuides(std::vector<dm::Rgb>& out, int w, int h) const {
    auto frame = [&](const Rect& r, dm::Rgb c) {
        if (r.w <= 0 || r.h <= 0) return;
        for (int y = std::max(0, r.y); y < std::min(h, r.y + r.h); ++y)
            for (int x = std::max(0, r.x); x < std::min(w, r.x + r.w); ++x) {
                dm::Rgb& p = out[size_t(y) * w + x];
                const bool edge = y < r.y + 2 || y >= r.y + r.h - 2 || x < r.x + 2 || x >= r.x + r.w - 2;
                p = edge ? c : dm::Rgb{uint8_t(p.r / 2 + c.r / 8), uint8_t(p.g / 2 + c.g / 8), uint8_t(p.b / 2 + c.b / 8)};
            }
    };
    const dm::Rgb col[4] = {{238, 187, 0}, {221, 0, 0}, {0, 102, 204}, {0, 153, 0}};   // the players' colours
    for (size_t i = 0; i < hudRects.size(); ++i) frame(hudRects[i], col[i & 3]);
    frame(mapRect, dm::Rgb{200, 200, 200});
}

void Renderer::drawTrack(const amiga::Machine& m, const CopperView& v, std::vector<dm::Rgb>& out, int w, int h, double s, double loresW, int index, const Rect* dest, bool follow) {
    const uint32_t base = game().trackBase, bmp = base + kTrackBitmap;
    // dest: the rectangle of this view (two players side by side); none: the whole width, the lines of the Amiga band
    const int xo = dest ? dest->x : 0, xw = dest ? dest->w : w;
    const double sx = double(xw) / loresW;                      // output pixels per low resolution pixel across
    // where the Amiga window is on the track: the row and byte the first bitplane pointer is at, the left edge of
    // the display window and the scroll delay (AGA: down to a quarter of a pixel)
    const uint32_t off = v.bpl[0] - bmp;
    const int diwL = v.diwstrt & 0xFF, diwR = (v.diwstop & 0xFF) | 0x100;
    const double delay = (v.bplcon1 & 0xF) + ((v.bplcon1 >> 10) & 3) * 16 + ((v.bplcon1 >> 9) & 1) * 0.5 + (halfPixels ? 0.0 : ((v.bplcon1 >> 8) & 1) * 0.25);
    const double cxR = double(off % kTrackStride) * 8 + (diwL - kDiwLeft) - delay, cyR = double(off / kTrackStride);
    // smooth motion (see smoothed): the view where the game puts it, evened out and interpolated
    const auto [cx, cy] = smoothed(index * 8 + 7, cxR, cyR);
    const int gameLines = std::min(v.last, kScreenFirstLine + kScreenLines) - v.first;
    if (gameLines <= 0) return;
    const int lines = dest ? int(std::ceil(dest->h / s)) : gameLines;
    // the wide window: same centre as the Amiga one, kept inside the track
    const double amigaW = diwR - diwL;
    double left = cx + amigaW / 2 - loresW / 2;
    double winTop = cy;
    if (dest) {
        // side by side: taller and narrower than the game's window, same centre; the player's car (car `index`,
        // as the game's views follow cars 0 and 1) is kept well inside it
        const double winHl = dest->h / s;
        winTop = cy + gameLines / 2.0 - winHl / 2;
        const uint32_t a5 = game().a5, cars = a5 ? m.peek32(a5 - 32372) : 0;
        if (cars) {
            const uint32_t rec = cars + uint32_t(index) * 0x13A;
            const auto [px, py] = smoothed(index * 8 + 5, int32_t(m.peek32(rec + 64)) / 65536.0 - 1.0, int32_t(m.peek32(rec + 68)) / 65536.0 + 16.0);
            if (follow) {                                   // 3-4 players: the view is centred on its car
                left = px - loresW / 2;
                winTop = py - winHl / 2;
            } else {
                const double mx = std::min(56.0, loresW * 0.25), my = std::min(48.0, winHl * 0.25);
                left = std::clamp(left, px - loresW + mx, px - mx);
                winTop = std::clamp(winTop, py - winHl + my, py - my);
            }
        }
        winTop = std::clamp(winTop, 0.0, std::max(0.0, double(kTrackH) - winHl));
        if (whole_) { left = kWholeCrop; winTop = 0; }
    }
    if (!halfPixels) left = std::clamp(left, 0.0, std::max(0.0, double(kTrackW) - loresW));
    if (index == 0) { camX = cx; camY = cy; camRawX = cxR; camRawY = cyR; this->left = left; }
    if (whole_) for (auto& gv : game().views) gv = {left, winTop, loresW, double(kTrackH), m.frameCount() + 1};    // everybody sees everything
    else if (index >= 0 && index < 4) game().views[index] = {left, winTop, loresW, double(dest ? dest->h / s : gameLines), m.frameCount() + 1};

    // the Amiga pixels in view, from the bitplanes as they are now (skid marks and animations included)
    const int wx0 = int(std::floor(left)), winW = std::min(kTrackW - wx0, int(std::ceil(loresW)) + 2);
    const int wy0 = int(std::floor(winTop)), winH = std::min(lines + 1, kTrackH - wy0);     // one row more: fractional rows
    const double fracY = winTop - wy0;
    const int shownLines = std::min(lines, winH);
    if (winW <= 0 || winH <= 0) return;
    dm::Rgb pal[16];
    for (int c = 0; c < 16; ++c) pal[c] = rgb(v.colour[c]);
    win_.resize(size_t(winW) * winH);
    winIdx_.resize(size_t(winW) * winH);
    const int b0 = wx0 / 8, b1 = (wx0 + winW - 1) / 8;
    for (int y = 0; y < winH; ++y) {
        const uint32_t row = bmp + uint32_t(wy0 + y) * kTrackStride;
        dm::Rgb* o = &win_[size_t(y) * winW];
        for (int b = b0; b <= b1; ++b) {
            const uint8_t p0 = m.peek8(row + uint32_t(b)), p1 = m.peek8(row + kPlaneSize + uint32_t(b));
            const uint8_t p2 = m.peek8(row + 2 * kPlaneSize + uint32_t(b)), p3 = m.peek8(row + 3 * kPlaneSize + uint32_t(b));
            for (int bit = 0; bit < 8; ++bit) {
                const int x = b * 8 + bit - wx0;
                if (x < 0 || x >= winW) continue;
                const int sh = 7 - bit;
                const int ci = ((p0 >> sh) & 1) | ((p1 >> sh) & 1) << 1 | ((p2 >> sh) & 1) << 2 | ((p3 >> sh) & 1) << 3;
                o[x] = pal[ci];
                winIdx_[size_t(y) * winW + size_t(x)] = uint8_t(ci);
            }
        }
    }
    const double ryD = dest ? double(dest->y) : (v.first - kScreenFirstLine) * s;      // output y of the window top
    const int y0 = dest ? dest->y : int(std::lround(ryD));
    const int y1 = dest ? std::min(h, dest->y + std::min(dest->h, int(std::lround(shownLines * s)))) : std::min(h, int(std::lround((v.first - kScreenFirstLine + shownLines) * s)));
    const int xEnd = std::min(xw, int(std::lround((kTrackW - left) * sx)));
    if (y1 <= y0) return;
    // remastered track (always asked for, so that it is ready when switched on): where the game has not changed
    // the picture (the pixel has the colour of the file), the 4x picture; elsewhere (skid marks, animations) the
    // live pixel. The colours follow the game's palette (fades) by the ratio of its colours to the file's.
    const RemasterTrack* art = halfPixels ? nullptr : Remaster::instance().track(m, base);
    double gain[3] = {1, 1, 1};
    if (art) {
        double live[3] = {}, file[3] = {};
        for (int c = 0; c < 16; ++c) {
            live[0] += pal[c].r; live[1] += pal[c].g; live[2] += pal[c].b;
            for (int k = 0; k < 3; ++k) file[k] += art->pal[c][k];
        }
        for (int k = 0; k < 3; ++k) gain[k] = file[k] > 0 ? std::min(1.5, live[k] / file[k]) : 1.0;
    }
    axis(xEnd, left - wx0, 1.0 / sx, winW, colA_, colW_);
    axis(y1 - y0, fracY, 1.0 / s, winH, rowA_, rowW_);
    if (!(art && remastered)) {                                    // (remastered: drawn below, live pixels included)
        auto bandO = [&](int ya, int yb) {
            for (int y = ya; y < yb; ++y) {
                const dm::Rgb* r0 = &win_[size_t(rowA_[size_t(y - y0)]) * winW];
                const unsigned wy = rowW_[size_t(y - y0)];
                const dm::Rgb* r1 = wy ? r0 + winW : r0;
                dm::Rgb* o = &out[size_t(y) * w + size_t(xo)];
                for (int x = 0; x < xEnd; ++x) {
                    const int a = colA_[size_t(x)]; const unsigned wxx = colW_[size_t(x)];
                    dm::Rgb top = wxx ? mix(r0[a], r0[a + 1], wxx) : r0[a];
                    if (wy) { const dm::Rgb bot = wxx ? mix(r1[a], r1[a + 1], wxx) : r1[a]; top = mix(top, bot, wy); }
                    o[x] = top;
                }
            }
        };
        parallelRows(std::max(0, y0), y1, bandO);
    }

    if (remastered && !halfPixels && !art && Remaster::instance().tracksAvailable()) remasterPending = true;
    if (art && remastered) {
        remasteredTrack = true;
        const bool plain = std::fabs(gain[0] - 1) < 0.004 && std::fabs(gain[1] - 1) < 0.004 && std::fabs(gain[2] - 1) < 0.004;
        const unsigned g0 = unsigned(gain[0] * 256), g1 = unsigned(gain[1] * 256), g2 = unsigned(gain[2] * 256);
        const int tw = art->w, th = art->h;
        // the 4x picture resampled once to the scale of the output (s pixels per Amiga pixel): every output pixel is
        // then a single read (the picture moves by whole output pixels: at 1080 lines a quarter of an Amiga pixel
        // is one of them)
        // (keyed by the serial of the picture: the next track of a championship may be read at the same address)
        if (scaledFor_ != art->serial || scaledS_ != s) {
            scaledFor_ = art->serial; scaledS_ = s;
            SW_ = int(std::lround(kTrackW * s)); SH_ = int(std::lround(kTrackH * s));
            scaled_.resize(size_t(SW_) * size_t(SH_));
            const double k = 4.0 / s;
            auto rs = [&](int ya, int yb) {
                for (int y = ya; y < yb; ++y) {
                    const double tv = (y + 0.5) * k - 0.5;
                    const int ty = std::clamp(int(std::floor(tv)), 0, th - 2);
                    const unsigned fy = unsigned(std::clamp(tv - ty, 0.0, 1.0) * 256);
                    const uint32_t* t0 = &art->px[size_t(ty) * tw];
                    const uint32_t* t1 = t0 + tw;
                    uint32_t* o = &scaled_[size_t(y) * SW_];
                    for (int x = 0; x < SW_; ++x) {
                        const double tu = (x + 0.5) * k - 0.5;
                        const int tx = std::clamp(int(std::floor(tu)), 0, tw - 2);
                        const unsigned fx = unsigned(std::clamp(tu - tx, 0.0, 1.0) * 256);
                        const uint32_t a = t0[tx], b = t0[tx + 1], cc = t1[tx], d = t1[tx + 1];
                        const uint32_t rbTop = ((a & 0xFF00FF) * (256 - fx) + (b & 0xFF00FF) * fx) >> 8 & 0xFF00FF;
                        const uint32_t rbBot = ((cc & 0xFF00FF) * (256 - fx) + (d & 0xFF00FF) * fx) >> 8 & 0xFF00FF;
                        const uint32_t gTop = ((a & 0xFF00) * (256 - fx) + (b & 0xFF00) * fx) >> 8 & 0xFF00;
                        const uint32_t gBot = ((cc & 0xFF00) * (256 - fx) + (d & 0xFF00) * fx) >> 8 & 0xFF00;
                        o[x] = ((rbTop * (256 - fy) + rbBot * fy) >> 8 & 0xFF00FF) | ((gTop * (256 - fy) + gBot * fy) >> 8 & 0xFF00);
                    }
                }
            };
            parallelRows(0, SH_, rs);
        }
        const int sxBase = int(std::floor(left * s + 0.5));
        // per output column: the low resolution pixel under it (in the window) and where it falls in the 4x picture
        colCol_.resize(size_t(xEnd)); colTx_.resize(size_t(xEnd)); colFx_.resize(size_t(xEnd));
        for (int x = 0; x < xEnd; ++x) {
            const double u = left + (x + 0.5) / sx, tu = u * 4 - 0.5;
            const int tx = std::clamp(int(std::floor(tu)), 0, tw - 2);
            colCol_[size_t(x)] = int(u) - wx0;
            colTx_[size_t(x)] = tx;
            colFx_[size_t(x)] = uint16_t(std::clamp(tu - tx, 0.0, 1.0) * 256);
        }
        // Skid marks (and anything else the game paints on the track): the pixels that differ from the file make a
        // mask at the Amiga resolution. It is enlarged smoothly (bilinear coverage through a steep curve: round,
        // clean edges at 4x instead of square blocks) and laid over the 4x picture in the colour the game painted,
        // slightly transparent. markC_: the colour of each marked pixel; unmarked pixels take a marked neighbour's.
        const auto tm0 = std::chrono::steady_clock::now();
        markA_.assign(size_t(winW) * winH, 0);
        markC_.resize(size_t(winW) * winH);
        int marked = 0;
        rowMarked_.assign(size_t(winH), 0);
        for (int yy = 0; yy < winH; ++yy) {
            const uint8_t* li = &winIdx_[size_t(yy) * winW];
            const uint8_t* oi = &art->idx[size_t(wy0 + yy) * kTrackW + size_t(wx0)];
            for (int xx = 0; xx < winW; ++xx)
                if (wx0 + xx < kTrackW && li[xx] != oi[xx]) { markA_[size_t(yy) * winW + xx] = 1; markC_[size_t(yy) * winW + xx] = win_[size_t(yy) * winW + xx]; ++marked; rowMarked_[size_t(yy)] = 1; }
        }
        const auto tmA = std::chrono::steady_clock::now();
        // (only the unmarked pixels next to a marked one need it: found from the marked pixels)
        if (marked) {
            near_.clear();
            for (int yy = 0; yy < winH; ++yy) {
                if (!rowMarked_[size_t(yy)]) continue;
                for (int xx = 0; xx < winW; ++xx) {
                    if (markA_[size_t(yy) * winW + xx] != 1) continue;
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) {
                            const int nx = xx + dx, ny = yy + dy;
                            if (nx < 0 || ny < 0 || nx >= winW || ny >= winH) continue;
                            const size_t at = size_t(ny) * winW + nx;
                            if (!markA_[at]) { markA_[at] = 2; near_.push_back(uint32_t(at)); }     // 2: to fill (reset below)
                        }
                }
            }
            for (uint32_t at : near_) markA_[at] = 0;
            for (uint32_t at : near_) {
                const int yy = int(at / uint32_t(winW)), xx = int(at % uint32_t(winW));
                {
                    for (int k = 0; k < 8; ++k) {
                        static const int dx[8] = {-1, 1, 0, 0, -1, 1, -1, 1}, dy[8] = {0, 0, -1, 1, -1, -1, 1, 1};
                        const int nx = xx + dx[k], ny = yy + dy[k];
                        if (nx < 0 || ny < 0 || nx >= winW || ny >= winH || !markA_[size_t(ny) * winW + nx]) continue;
                        markC_[size_t(yy) * winW + xx] = markC_[size_t(ny) * winW + nx];
                        break;
                    }
                }
            }
        }
        const auto tmB = std::chrono::steady_clock::now();
        prof[3] += std::chrono::duration<double, std::milli>(tmA - tm0).count(); prof[4] += std::chrono::duration<double, std::milli>(tmB - tmA).count();
        // per output column: the mask pixel left of the sample point and the weight of the next one
        mCol_.resize(size_t(xEnd)); mFx_.resize(size_t(xEnd));
        for (int x = 0; x < xEnd; ++x) {
            const double mu = left + (x + 0.5) / sx - 0.5 - wx0;
            const int mc = int(std::floor(mu));
            mCol_[size_t(x)] = mc;
            mFx_[size_t(x)] = uint16_t(std::clamp(mu - mc, 0.0, 1.0) * 256);
        }
        // firstX_[mx + 1]: the first output column whose mask column is mx or more (mx from -1 to winW)
        firstX_.assign(size_t(winW + 2), xEnd);
        for (int x = xEnd - 1; x >= 0; --x) { const int mc = std::clamp(mCol_[size_t(x)], -1, winW); firstX_[size_t(mc + 1)] = x; }
        for (int k = winW; k >= 0; --k) firstX_[size_t(k)] = std::min(firstX_[size_t(k)], firstX_[size_t(k + 1)]);
        // coverage 0-256 -> opacity: a smoothstep around the middle, at most 92% (the asphalt shows through a little)
        uint8_t curve[257];
        for (int k = 0; k <= 256; ++k) {
            const double t = std::clamp((k / 256.0 - 0.30) / 0.40, 0.0, 1.0);
            curve[k] = uint8_t(std::lround(t * t * (3 - 2 * t) * 235));
        }
        auto markAt = [&](int mx, int my) -> unsigned { return (mx >= 0 && my >= 0 && mx < winW && my < winH) ? markA_[size_t(my) * winW + mx] : 0u; };
        // quadP_: any mark in the 2 x 2 block from (mx, my), mx and my from -1 (most pixels have none: one read)
        const int qw = winW + 1;
        quadP_.assign(size_t(qw) * size_t(winH + 1), 0);
        if (marked)          // (from the marked pixels: each sets the four blocks it belongs to)
            for (int yy = 0; yy < winH; ++yy) {
                if (!rowMarked_[size_t(yy)]) continue;
                for (int xx = 0; xx < winW; ++xx)
                    if (markA_[size_t(yy) * winW + xx]) {
                        uint8_t* q0 = &quadP_[size_t(yy) * qw + size_t(xx)];      // blocks (xx-1, yy-1) .. (xx, yy)
                        q0[0] = q0[1] = q0[qw] = q0[qw + 1] = 1;
                    }
            }
        uint8_t lut[3][256];
        for (int v = 0; v < 256; ++v) { lut[0][v] = uint8_t(std::min(255u, (unsigned(v) * g0) >> 8)); lut[1][v] = uint8_t(std::min(255u, (unsigned(v) * g1) >> 8)); lut[2][v] = uint8_t(std::min(255u, (unsigned(v) * g2) >> 8)); }
        // the columns inside the window (a single run: the column grows with x) whose picture pixel exists
        int inA = 0;
        while (inA < xEnd && unsigned(colCol_[size_t(inA)]) >= unsigned(winW)) ++inA;
        int inB = inA;
        while (inB < xEnd && unsigned(colCol_[size_t(inB)]) < unsigned(winW) && sxBase + inB < SW_) ++inB;
        auto band = [&](int ya, int yb) {
            for (int y = ya; y < yb; ++y) {
                const double vr = (y - y0 + 0.5) / s + fracY;          // rows into the window
                const double mv = vr - 0.5;
                const int my = int(std::floor(mv));
                const unsigned mfy = unsigned(std::clamp(mv - my, 0.0, 1.0) * 256);
                const bool rowHasMarks = marked && ((my >= 0 && my < winH && rowMarked_[size_t(my)]) || (my + 1 >= 0 && my + 1 < winH && rowMarked_[size_t(my + 1)]));
                const int row = std::min(winH - 1, int(vr));
                const int srow = std::clamp(int(std::floor((wy0 + vr) * s)), 0, SH_ - 1);
                const uint32_t* tr = &scaled_[size_t(srow) * SW_];
                const uint8_t* li = &winIdx_[size_t(row) * winW];
                const uint8_t* oi = &art->idx[size_t(wy0 + row) * kTrackW + size_t(wx0)];
                dm::Rgb* o = &out[size_t(y) * w + size_t(xo)];
                const dm::Rgb* r0 = &win_[size_t(rowA_[size_t(y - y0)]) * winW];
                const unsigned wy = rowW_[size_t(y - y0)];
                const dm::Rgb* r1 = wy ? r0 + winW : r0;
                // most rows: no marks and the colours of the file - inside the window a plain copy of the picture
                // (the colours through the gain tables: the game's palette differs from the file's by 17/16 even
                // without a fade)
                const bool fast = true;
                for (int x = 0; x < xEnd; ++x) {
                    if (fast && x == inA) {
                        const uint32_t* src = tr + sxBase + x;
                        if (plain) for (; x < inB; ++x) { const uint32_t px = *src++; o[x] = dm::Rgb{uint8_t(px >> 16), uint8_t(px >> 8), uint8_t(px)}; }
                        else for (; x < inB; ++x) { const uint32_t px = *src++; o[x] = dm::Rgb{lut[0][(px >> 16) & 255], lut[1][(px >> 8) & 255], lut[2][px & 255]}; }
                        if (x >= xEnd) break;
                    }
                    const int col = colCol_[size_t(x)];
                    if (unsigned(col) >= unsigned(winW)) {                               // outside the window: the live pixel
                        const int ca = colA_[size_t(x)]; const unsigned wxx = colW_[size_t(x)];
                        dm::Rgb top = wxx ? mix(r0[ca], r0[ca + 1], wxx) : r0[ca];
                        if (wy) { const dm::Rgb bot = wxx ? mix(r1[ca], r1[ca + 1], wxx) : r1[ca]; top = mix(top, bot, wy); }
                        o[x] = top;
                        continue;
                    }
                    const uint32_t px = tr[std::min(sxBase + x, SW_ - 1)];
                    unsigned r = (px >> 16) & 255, g = (px >> 8) & 255, bl = px & 255;
                    if (!plain) { r = lut[0][r]; g = lut[1][g]; bl = lut[2][bl]; }
                    if (false && rowHasMarks && unsigned(mCol_[size_t(x)] + 1) < unsigned(qw) && unsigned(my + 1) <= unsigned(winH) &&
                        quadP_[size_t(my + 1) * qw + size_t(mCol_[size_t(x)] + 1)]) {
                        const int mx = mCol_[size_t(x)];
                        const unsigned m00 = markAt(mx, my), m10 = markAt(mx + 1, my), m01 = markAt(mx, my + 1), m11 = markAt(mx + 1, my + 1);
                        if (m00 | m10 | m01 | m11) {
                            const unsigned fx2 = mFx_[size_t(x)];
                            const unsigned cov = (m00 * (256 - fx2) * (256 - mfy) + m10 * fx2 * (256 - mfy) + m01 * (256 - fx2) * mfy + m11 * fx2 * mfy) >> 8;   // 0-256
                            const unsigned al = curve[std::min(cov, 256u)];
                            if (al) {
                                // the colour of the nearest marked pixel
                                const int nx = mx + (fx2 >= 128), ny = my + (mfy >= 128);
                                const dm::Rgb mc = markC_[size_t(std::clamp(ny, 0, winH - 1)) * winW + size_t(std::clamp(nx, 0, winW - 1))];
                                r = (r * (256 - al) + mc.r * al) >> 8; g = (g * (256 - al) + mc.g * al) >> 8; bl = (bl * (256 - al) + mc.b * al) >> 8;
                            }
                        }
                    }
                    o[x] = dm::Rgb{uint8_t(r), uint8_t(g), uint8_t(bl)};
                }
                // the marks of this row, over the picture copied above: only the columns near a marked pixel
                if (rowHasMarks && inB > inA && unsigned(my + 1) <= unsigned(winH)) {
                    const uint8_t* qrow = &quadP_[size_t(my + 1) * qw];
                    const int mxA = mCol_[size_t(inA)], mxB = mCol_[size_t(inB - 1)];
                    for (int mx = std::max(-1, mxA); mx <= std::min(winW - 1, mxB); ++mx) {
                        if (!qrow[mx + 1]) continue;
                        const unsigned m00 = markAt(mx, my), m10 = markAt(mx + 1, my), m01 = markAt(mx, my + 1), m11 = markAt(mx + 1, my + 1);
                        const int xa = std::max(inA, firstX_[size_t(mx + 1)]), xb = std::min(inB, firstX_[size_t(mx + 2)]);
                        for (int x = xa; x < xb; ++x) {
                            const unsigned fx2 = mFx_[size_t(x)];
                            const unsigned cov = (m00 * (256 - fx2) * (256 - mfy) + m10 * fx2 * (256 - mfy) + m01 * (256 - fx2) * mfy + m11 * fx2 * mfy) >> 8;
                            const unsigned al = curve[std::min(cov, 256u)];
                            if (!al) continue;
                            const int nx = mx + (fx2 >= 128), ny = my + (mfy >= 128);
                            const dm::Rgb mc = markC_[size_t(std::clamp(ny, 0, winH - 1)) * winW + size_t(std::clamp(nx, 0, winW - 1))];
                            dm::Rgb& d = o[x];
                            d = dm::Rgb{uint8_t((d.r * (256 - al) + mc.r * al) >> 8), uint8_t((d.g * (256 - al) + mc.g * al) >> 8), uint8_t((d.b * (256 - al) + mc.b * al) >> 8)};
                        }
                    }
                }
            }
        };
        const auto tm1 = std::chrono::steady_clock::now();
        parallelRows(std::max(0, y0), y1, band);
        prof[0] += std::chrono::duration<double, std::milli>(tm1 - tm0).count(); prof[1] += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tm1).count();
    }

    const auto tm2 = std::chrono::steady_clock::now();
    // the cars: four pairs of attached AGA sprites, 64 pixels wide; the game sets their position and data in the
    // copper list. Drawn where they are on the track, also outside the 304 pixels of the Amiga window.
    const int spres = (v.bplcon3 >> 6) & 3;
    const double pixW = spres == 3 ? 0.25 : spres == 2 ? 0.5 : 1.0;      // low resolution pixels per sprite pixel
    const int sprW = ((v.fmode >> 2) & 3) == 3 ? 64 : ((v.fmode >> 2) & 3) ? 32 : 16;
    const uint32_t planeBytes = uint32_t(sprW) / 8;                  // a row: plane A, then plane B
    dm::Rgb spal[16];
    for (int c = 0; c < 16; ++c) spal[c] = rgb(v.colour[16 + c]);
    int shown = 0;
    for (int pair = 3; pair >= 0 && !follow && !whole_; --pair) {               // sprite 0 is in front (follow: every car from its record)
        const int e = pair * 2, o = e + 1;
        const uint16_t pos = v.sprpos[e], ctl = v.sprctl[e];
        int vs = (pos >> 8) | ((ctl & 4) << 6), ve = (ctl >> 8) | ((ctl & 2) << 7);
        if (ve <= vs || v.sprpt[e] < 0x2000 || !(v.sprctl[o] & 0x80)) continue;
        uint32_t spE = v.sprpt[e], spO = v.sprpt[o];
        if (!halfPixels) fullSprite(m, e, vs, ve, spE, spO);
        const double hs = ((pos & 0xFF) << 1 | (ctl & 1)) + ((ctl >> 4) & 1) * 0.5 + (halfPixels ? 0.0 : ((ctl >> 3) & 1) * 0.25);
        double tx = cxR + (hs - diwL);                               // on the track, low resolution pixels
        // The game keeps a car that is outside its 304 pixel window parked just beyond the edge (67 pixels before
        // it, 1 pixel after it). The wide picture needs the real place: the car this sprite belongs to (each car
        // has its own sprite memory) and its position on the track, as the game keeps it.
        if (!halfPixels && (hs - diwL == -67 || hs - diwL == 305)) {
            double sx = 0;
            if (carOnTrack(m, spE, sx) < 0) continue;
            tx = sx;
        }
        const bool parked = hs - diwL == -67 || hs - diwL == 305;
        // a parked car is drawn from its record (also with one player): its sprite lines are not where the car is
        // (a few lines off, and cut or empty near the top and bottom of the view)
        if (parked && !halfPixels) continue;
        { double dummy = 0; const int c = carOnTrack(m, spE, dummy); if (c >= 0) shown |= 1 << c;
          static const bool edgeLog = wm::env("SK_EDGELOG") != nullptr;
          if (edgeLog && c >= 0) { const uint32_t cr = m.peek32(game().a5 - 32372) + uint32_t(c) * 0x13A; std::fprintf(stderr, "EDGE f%llu v%d car%d S hs%.1f tx%.1f rec%.1f vs%d ve%d first%d lines%d recy%.1f top%.1f\n", (unsigned long long)m.frameCount(), index, c, hs - diwL, tx - left, dummy - left, vs, ve, v.first, shownLines, int32_t(m.peek32(cr + 68)) / 65536.0 - winTop, winTop); } }
        // smooth motion of the cars: their place on the track interpolated like the view; drawn shifted by a
        // fraction of a line (shiftY, output pixels) and kept inside the band of the view
        double shiftY = 0;
        {
            double ux = 0;
            const int car = carOnTrack(m, spE, ux);
            if (car >= 0) {
                const int key = index * 8 + car;
                const double ty = cyR + (vs - v.first);
                const auto [sxp, syp] = smoothed(key, tx, ty);
                tx = sxp;
                shiftY = ryD + (syp - vs - winTop + kScreenFirstLine) * s;
            } else shiftY = ryD + (cyR - v.first - winTop + kScreenFirstLine) * s;     // other sprites stay where the game put them
        }
        const int bandTop = std::max(0, y0), bandBottom = y1;
        auto clampY = [&](int yy) { return std::clamp(yy, bandTop, bandBottom); };
        sprites.push_back({index, pair, tx, vs, ve});
        const int l0 = dest ? vs : std::max(vs, v.first), l1 = dest ? ve : std::min(ve, v.first + shownLines);
        const double ox0 = xo + (tx - left) * sx, ox1 = ox0 + sprW * pixW * sx;
        const int px0 = std::max(xo, int(std::floor(ox0))), px1 = std::min(xo + xw, int(std::ceil(ox1)));
        if (l1 <= l0 || px1 <= px0) continue;
        const int py0 = clampY(int(std::lround((l0 - kScreenFirstLine) * s + shiftY))), py1 = clampY(int(std::lround((l1 - kScreenFirstLine) * s + shiftY)));
        const double ustep = 1.0 / (pixW * sx), vstep = 1.0 / s;     // sprite pixels per output pixel
        // the sprite's pixels, read once from its memory (lines l0 .. l1)
        sprTex_.assign(size_t(std::max(0, l1 - l0)) * size_t(sprW), 0);
        for (int line = l0; line < l1; ++line) {
                const uint32_t r = uint32_t(line - vs) * planeBytes * 2;
                const uint32_t pe = spE + r, po = spO + r;
                uint8_t* t = &sprTex_[size_t(line - l0) * size_t(sprW)];
                for (uint32_t byte = 0; byte < planeBytes; ++byte) {
                    const uint8_t a = m.peek8(pe + byte), b = m.peek8(pe + planeBytes + byte), c2 = m.peek8(po + byte), d = m.peek8(po + planeBytes + byte);
                    for (int bit = 0; bit < 8; ++bit) {
                        const int sh = 7 - bit;
                        t[byte * 8 + uint32_t(bit)] = uint8_t(((a >> sh) & 1) | ((b >> sh) & 1) << 1 | ((c2 >> sh) & 1) << 2 | ((d >> sh) & 1) << 3);
                    }
                }
            }
        auto texel = [&](int u, int line) -> int {
            if (u < 0 || u >= sprW || line < l0 || line >= l1) return 0;
            return sprTex_[size_t(line - l0) * size_t(sprW) + size_t(u)];
        };
        for (int y = py0; y < py1; ++y) {
            // the part of the sprite under this output pixel: up to 2 x 2 sprite pixels, weighted by area
            const double v0 = ((y - shiftY) / s + kScreenFirstLine), v1 = v0 + vstep;
            const int la = int(std::floor(v0)), lb = int(std::floor(v1 - 1e-9));
            const double wlb = lb > la ? (v1 - lb) / vstep : 0.0;
            dm::Rgb* orow = &out[size_t(y) * w];
            for (int x = px0; x < px1; ++x) {
                const double u0 = (x - ox0) * ustep, u1 = u0 + ustep;
                const int ua = int(std::floor(u0)), ub = int(std::floor(u1 - 1e-9));
                const double wub = ub > ua ? (u1 - ub) / ustep : 0.0;
                double r = 0, g = 0, b = 0, a = 0;
                auto add = [&](int u, int line, double wgt) {
                    if (wgt <= 0) return;
                    const int c = texel(u, line);
                    if (!c) return;
                    r += spal[c].r * wgt; g += spal[c].g * wgt; b += spal[c].b * wgt; a += wgt;
                };
                add(ua, la, (1 - wub) * (1 - wlb)); add(ub, la, wub * (1 - wlb));
                add(ua, lb, (1 - wub) * wlb); add(ub, lb, wub * wlb);
                if (a <= 0) continue;
                ++sprites.back().painted;
                dm::Rgb& d = orow[x];
                d = dm::Rgb{uint8_t(std::lround(r + d.r * (1 - a))), uint8_t(std::lround(g + d.g * (1 - a))), uint8_t(std::lround(b + d.b * (1 - a)))};
            }
        }
    }
    prof[2] += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tm2).count();
    missing += carsWithoutSprite(m, shown, left, loresW, winTop, winH);
    // the cars the game gave no sprite in this view but that are inside it (the game hides them a little before the
    // edges of its own window, and the views side by side show more than its window): drawn from their records
    if (!halfPixels) {
        const uint32_t a5 = game().a5, cars = a5 ? m.peek32(a5 - 32372) : 0;
        if (cars) {
            CarCtx c;
            c.left = left; c.top = winTop; c.s = s; c.ry = ryD;
            c.x0 = xo; c.x1 = xo + std::min(xw, xEnd); c.y0 = std::max(0, y0); c.y1 = y1;
            for (int k = 0; k < 3; ++k) c.gain[k] = gain[k];
            for (int k = 0; k < 16; ++k) c.spal[k] = spal[k];
            for (int car = 0; car < 4; ++car)
                if (!(shown & (1 << car))) {
                    static const bool edgeLog = wm::env("SK_EDGELOG") != nullptr;
                    if (edgeLog) std::fprintf(stderr, "EDGE f%llu v%d car%d R rec%.1f y%.1f\n", (unsigned long long)m.frameCount(), index, car, int32_t(m.peek32(cars + uint32_t(car) * 0x13A + 64)) / 65536.0 - 17.0 - left, int32_t(m.peek32(cars + uint32_t(car) * 0x13A + 68)) / 65536.0 - winTop);
                    drawRecordCar(m, index, car, cars + uint32_t(car) * 0x13A, c, out, w);
                }
        }
    }
}

// Smooth motion. The game moves the view and the cars once per pass of its race loop (a frame), but its physics
// overshoots and pulls back every 4 passes (the 4 cars take turns: +0.75, +1, +1.5, -2.5 pixels for the view, as
// measured): averaged over the last 4 passes the motion is even. Between two passes the picture is interpolated
// (interp 0-1), so that a display at 60, 75 or 144 Hz shows every position in between.
void Renderer::record(int key, double x, double y, uint64_t pass) {
    Hist& h = hist_[key];
    if (h.n && h.pass == pass) { h.x[0] = x; h.y[0] = y; return; }
    if (!h.n || h.pass + 1 != pass || std::fabs(x - h.x[0]) > 48 || std::fabs(y - h.y[0]) > 48) h.n = 0;   // new start
    for (int k = Hist::kSize - 1; k > 0; --k) { h.x[k] = h.x[k - 1]; h.y[k] = h.y[k - 1]; }
    h.x[0] = x; h.y[0] = y; h.n = std::min(h.n + 1, Hist::kSize); h.pass = pass;
}

// The positions of every pass, recorded after each frame of the game (capture), even when several frames run
// between two pictures (the sound sets the pace of the game, not the display): without it a picture after 2 or 3
// passes broke the history and the view jumped. Without capture (tools), render() records what it sees.
void Renderer::capture(const amiga::Machine& m) {
    const uint32_t base = game().trackBase;
    if (!base || halfPixels) return;
    captured_ = true;
    const uint64_t pass = game().passes;
    const uint32_t bmp = base + kTrackBitmap;
    int index = 0;
    for (const CopperView& v : copperViews(m)) {
        if (!((v.bplcon0 & 0xF000) == 0x4000 && v.bpl[0] >= bmp && v.bpl[0] < bmp + kPlaneSize && v.ddfstrt == 0x38 && !(v.fmode & 3) &&
              v.bpl[1] - v.bpl[0] == kPlaneSize && v.bpl[2] - v.bpl[1] == kPlaneSize && v.bpl[3] - v.bpl[2] == kPlaneSize)) continue;
        const uint32_t off = v.bpl[0] - bmp;
        const int diwL = v.diwstrt & 0xFF;
        const double delay = (v.bplcon1 & 0xF) + ((v.bplcon1 >> 10) & 3) * 16 + ((v.bplcon1 >> 9) & 1) * 0.5 + ((v.bplcon1 >> 8) & 1) * 0.25;
        const double cxR = double(off % kTrackStride) * 8 + (diwL - kDiwLeft) - delay, cyR = double(off / kTrackStride);
        record(index * 8 + 7, cxR, cyR, pass);
        int seen = 0;
        if (const uint32_t a5 = game().a5, cars = a5 ? m.peek32(a5 - 32372) : 0; cars && index < 4) {
            const uint32_t rec = cars + uint32_t(index) * 0x13A;
            record(index * 8 + 5, int32_t(m.peek32(rec + 64)) / 65536.0 - 1.0, int32_t(m.peek32(rec + 68)) / 65536.0 + 16.0, pass);
        }
        for (int pair = 0; pair < 4; ++pair) {
            const int e = pair * 2, o = e + 1;
            const uint16_t pos = v.sprpos[e], ctl = v.sprctl[e];
            int vs = (pos >> 8) | ((ctl & 4) << 6), ve = (ctl >> 8) | ((ctl & 2) << 7);
            if (ve <= vs || v.sprpt[e] < 0x2000 || !(v.sprctl[o] & 0x80)) continue;
            uint32_t spE = v.sprpt[e], spO = v.sprpt[o];
            fullSprite(m, e, vs, ve, spE, spO);
            const double hs = ((pos & 0xFF) << 1 | (ctl & 1)) + ((ctl >> 4) & 1) * 0.5 + ((ctl >> 3) & 1) * 0.25;
            double tx = cxR + (hs - diwL), parked = 0;
            const int car = carOnTrack(m, v.sprpt[e], parked);
            if (car < 0) continue;
            if (hs - diwL == -67 || hs - diwL == 305) tx = parked;
            record(index * 8 + car, tx, cyR + (vs - v.first), pass);
            seen |= 1 << car;
        }
        (void)seen;
        if (const uint32_t a5 = game().a5, cars = a5 ? m.peek32(a5 - 32372) : 0; cars)
            for (int car = 0; car < 4; ++car) {                  // every car from its record (drawRecordCar)
                const uint32_t rec = cars + uint32_t(car) * 0x13A;
                record(64 + index * 8 + car, int32_t(m.peek32(rec + 64)) / 65536.0 - 17.0, int32_t(m.peek32(rec + 68)) / 65536.0, pass);
            }
        ++index;
    }
    // 3-4 players: the views the game does not show (index 2 and 3), made around cars 2 and 3
    if (players >= 3 && index > 0)
        if (const uint32_t a5 = game().a5, cars = a5 ? m.peek32(a5 - 32372) : 0; cars)
            for (int i = index; i < std::min(players, 4); ++i) {
                const uint32_t rec = cars + uint32_t(i) * 0x13A;
                record(i * 8 + 5, int32_t(m.peek32(rec + 64)) / 65536.0 - 1.0, int32_t(m.peek32(rec + 68)) / 65536.0 + 16.0, pass);
                for (int car = 0; car < 4; ++car) {
                    const uint32_t rc = cars + uint32_t(car) * 0x13A;
                    record(64 + i * 8 + car, int32_t(m.peek32(rc + 64)) / 65536.0 - 17.0, int32_t(m.peek32(rc + 68)) / 65536.0, pass);
                }
            }
}

// a frame of a car file: 800 offsets, then frames packed with ByteRun1: 32 rows of two halves of three longs (M, A, B)
void Renderer::decodeFrame(const amiga::Machine& m, uint32_t file, int frame, uint8_t raw[768]) {
    std::fill_n(raw, 768, uint8_t(0));
    uint32_t src = file + m.peek32(file + uint32_t(frame) * 4);
    for (int n = 0; n < 768;) {
        const int k = int8_t(m.peek8(src++));
        if (k >= 0) { for (int i = 0; i <= k && n < 768; ++i) raw[n++] = m.peek8(src++); }
        else if (k != -128) { const uint8_t b = m.peek8(src++); for (int i = 0; i <= -k && n < 768; ++i) raw[n++] = b; }
    }
}

// the group of 4 sprite colours the paint of a car uses, from the pictures the game built for it (0-3)
int Renderer::paintGroup(const amiga::Machine& m, uint32_t rec) {
    for (const uint32_t buf : {m.peek32(rec + 140), m.peek32(rec + 146)}) {
        if (buf < 0x2000) continue;
        for (uint32_t r = 0; r < 32; ++r)
            for (uint32_t byte = 0; byte < 8; ++byte) {
                const uint32_t pe = buf + r * 16, po = buf + 1296 + r * 16;     // (the odd sprite: 81 rows of 16 bytes on)
                const uint8_t a = m.peek8(pe + byte), b = m.peek8(pe + 8 + byte), c = m.peek8(po + byte), d = m.peek8(po + 8 + byte);
                for (int bit = 0; bit < 8; ++bit) {
                    const int sh = 7 - bit;
                    const int col = ((a >> sh) & 1) | ((b >> sh) & 1) << 1 | ((c >> sh) & 1) << 2 | ((d >> sh) & 1) << 3;
                    if (col & 3) return col >> 2;
                }
            }
    }
    return 0;
}

int Renderer::wheelPhaseRec(const amiga::Machine& m, uint32_t rec) {
    const double x = int32_t(m.peek32(rec + 64)) / 65536.0, y = int32_t(m.peek32(rec + 68)) / 65536.0;
    WheelState& st = wheels_[rec];
    const uint64_t now = m.frameCount();
    if (st.frame != now) {
        const double d = std::hypot(x - st.x, y - st.y);
        if (st.frame && d < 40) st.dist += d;
        st.x = x; st.y = y; st.frame = now;
    }
    return int(std::fmod(st.dist / 0.75, 3.0));
}

// The remastered shadow: the game's quadrilateral (game.h: hires columns, rows of the sprite picture) as a black area
// of 85% with softened edges and rounded corners, the same for every car and every frame. ox, oy: where column 0 and
// row 0 of the picture are in the output; colW, rowH: the size of a column and of a row there.
void Renderer::quadShadow(const Game::ShadowQuad& q, double ox, double oy, double colW, double rowH, int x0, int x1, int y0, int y1,
                          std::vector<dm::Rgb>& out, int w) {
    double px[4], py[4];
    for (int i = 0; i < 4; ++i) { px[i] = ox + (q.x[i] + 0.5) * colW; py[i] = oy + (q.y[i] + kQuadRow + 0.5) * rowH; }
    double area = 0;
    for (int i = 0; i < 4; ++i) area += px[i] * py[(i + 1) & 3] - px[(i + 1) & 3] * py[i];
    if (std::abs(area) < 1e-6) return;
    if (area < 0) { std::swap(px[1], px[3]); std::swap(py[1], py[3]); }        // counter-clockwise (y down: positive area)
    // the area covers the pixels of the corners (half a pixel around their centres); the corners rounded by
    // shrinking the polygon and growing it back by a distance (a convex polygon grown by d has round corners)
    const double half = 0.5 * rowH, round = 0.6 * rowH, soft = 0.7 * rowH;
    double qx[4], qy[4];
    {
        double nx[4], ny[4], c[4];                          // edges as lines: n . p = c, n pointing inwards
        bool ok = true;
        for (int i = 0; i < 4; ++i) {
            const int j = (i + 1) & 3;
            const double ex = px[j] - px[i], ey = py[j] - py[i], len = std::hypot(ex, ey);
            if (len < 1e-6) { ok = false; break; }
            nx[i] = -ey / len; ny[i] = ex / len;
            c[i] = nx[i] * px[i] + ny[i] * py[i] + round;
        }
        for (int i = 0; ok && i < 4; ++i) {                 // corner i = edge (i-1) and edge i, moved inwards
            const int k = (i + 3) & 3;
            const double det = nx[k] * ny[i] - ny[k] * nx[i];
            if (std::abs(det) < 1e-6) { ok = false; break; }
            qx[i] = (c[k] * ny[i] - ny[k] * c[i]) / det;
            qy[i] = (nx[k] * c[i] - c[k] * nx[i]) / det;
        }
        double a2 = 0;
        for (int i = 0; ok && i < 4; ++i) a2 += qx[i] * qy[(i + 1) & 3] - qx[(i + 1) & 3] * qy[i];
        if (!ok || a2 <= 0) for (int i = 0; i < 4; ++i) { qx[i] = px[i]; qy[i] = py[i]; }
    }
    const bool shrunk = qx[0] != px[0] || qy[0] != py[0];
    const double grow = half + (shrunk ? round : 0.0);
    double bx0 = qx[0], bx1 = qx[0], by0 = qy[0], by1 = qy[0];
    for (int i = 1; i < 4; ++i) { bx0 = std::min(bx0, qx[i]); bx1 = std::max(bx1, qx[i]); by0 = std::min(by0, qy[i]); by1 = std::max(by1, qy[i]); }
    const double reach = grow + soft;
    const int ix0 = std::max(x0, int(std::floor(bx0 - reach))), ix1 = std::min(x1, int(std::ceil(bx1 + reach)));
    const int iy0 = std::max(y0, int(std::floor(by0 - reach))), iy1 = std::min(y1, int(std::ceil(by1 + reach)));
    for (int y = iy0; y < iy1; ++y) {
        dm::Rgb* row = &out[size_t(y) * size_t(w)];
        const double fy = y + 0.5;
        for (int x = ix0; x < ix1; ++x) {
            const double fx = x + 0.5;
            bool inside = true;
            double dmin = 1e30;
            for (int i = 0; i < 4; ++i) {
                const int j = (i + 1) & 3;
                const double ex = qx[j] - qx[i], ey = qy[j] - qy[i], wx = fx - qx[i], wy = fy - qy[i];
                if (ex * wy - ey * wx < 0) inside = false;
                const double t = std::clamp((wx * ex + wy * ey) / std::max(1e-9, ex * ex + ey * ey), 0.0, 1.0);
                dmin = std::min(dmin, std::hypot(wx - t * ex, wy - t * ey));
            }
            const double sd = inside ? -dmin : dmin;           // distance from the shrunk polygon
            const double a = std::clamp((grow + soft * 0.5 - sd) / soft, 0.0, 1.0);
            if (a <= 0) continue;
            shade(row[x], a * a * (3 - 2 * a) * kShadowDark);
        }
    }
}

// The shadow of a car drawn from its record. The game builds the sprites of every car each pass, also of the cars
// outside its views (parked at the edge of the window): two pictures per car (+140 the last one built, +146 the
// other), each the even sprite then the odd one 1296 bytes further, 80 rows of 16 bytes (64 hires pixels, planes A
// and B), the car in the top 32 rows and its shadow ($759C, a chequered quadrilateral that follows the ground) around
// and under it. The pixels outside the original car are the shadow: in CLASSIC as the game draws them, in REMASTERED
// spread and darkening the track (as for the cars shown with sprites).
void Renderer::recordShadow(const amiga::Machine& m, uint32_t rec, uint32_t file, int frame, double carX, double carY, const CarCtx& c,
                            bool soft, std::vector<dm::Rgb>& out, int w) {
    const uint32_t buf = m.peek32(rec + 140);
    if (buf < 0x2000) return;
    constexpr int kCols = 64, kRows = 80;
    uint8_t raw[768];
    decodeFrame(m, file, frame, raw);
    uint64_t carRows[32] = {};
    for (int r = 0; r < 32; ++r)
        for (int half = 0; half < 2; ++half) {
            const uint8_t* q = raw + r * 24 + half * 12;
            const uint32_t bits = (uint32_t(q[0] | q[4] | q[8]) << 24) | (uint32_t(q[1] | q[5] | q[9]) << 16) |
                                  (uint32_t(q[2] | q[6] | q[10]) << 8) | uint32_t(q[3] | q[7] | q[11]);
            carRows[r] |= uint64_t(bits) << (half ? 0 : 32);
        }
    // the shadow's pixels (colour index of the sprite pair, 0 = none), with a border of 1
    const size_t sw = kCols + 2;
    shadowA_.assign(size_t(kRows + 2) * sw, 0);
    bool any = false;
    for (int r = 0; r < kRows; ++r) {
        const uint32_t pe = buf + uint32_t(r) * 16, po = pe + 1296;
        for (int u = 0; u < kCols; ++u) {
            if (r < 32 && ((carRows[r] >> (63 - u)) & 1)) continue;
            const uint32_t byte = uint32_t(u) / 8; const int sh = 7 - (u & 7);
            const int cc = ((m.peek8(pe + byte) >> sh) & 1) | ((m.peek8(pe + 8 + byte) >> sh) & 1) << 1 |
                           ((m.peek8(po + byte) >> sh) & 1) << 2 | ((m.peek8(po + 8 + byte) >> sh) & 1) << 3;
            if (cc) { shadowA_[size_t(r + 1) * sw + size_t(u + 1)] = uint8_t(cc); any = true; }
        }
    }
    if (!any) return;
    const double colW = c.s / 2, rowH = c.s;             // a hires pixel is half a lores one
    const int x0 = std::max(c.x0, int(std::floor(carX))), x1 = std::min(c.x1, int(std::ceil(carX + kCols * colW)));
    const int y0 = std::max(c.y0, int(std::floor(carY))), y1 = std::min(c.y1, int(std::ceil(carY + kRows * rowH)));
    if (x1 <= x0 || y1 <= y0) return;
    if (!soft) {                                         // CLASSIC: the pixels as the game draws them
        for (int y = y0; y < y1; ++y) {
            const int r = int(std::floor((y + 0.5 - carY) / rowH));
            if (r < 0 || r >= kRows) continue;
            dm::Rgb* orow = &out[size_t(y) * size_t(w)];
            for (int x = x0; x < x1; ++x) {
                const int u = int(std::floor((x + 0.5 - carX) / colW));
                if (u < 0 || u >= kCols) continue;
                const uint8_t cc = shadowA_[size_t(r + 1) * sw + size_t(u + 1)];
                if (cc) orow[x] = c.spal[cc];
            }
        }
        return;
    }
    // how much a full shadow darkens: SUPER HI-RES as the SUPER HI-RES of Ultimate SuperSkidMarks Recomp (120 of
    // 256, us::kShadowDark: see-through, the ground's colour stays), HI-RES a little lighter (the cars are smaller)
    const double dark = remastered ? 120.0 / 256.0 : kShadowDark * 0.65;
    shadowB_.assign(shadowA_.size(), 0);
    for (int r = 1; r <= kRows; ++r)
        for (int u = 1; u <= kCols; ++u) {
            int s9 = 0;
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) s9 += shadowA_[size_t(r + dy) * sw + size_t(u + dx)] != 0;
            shadowB_[size_t(r) * sw + size_t(u)] = uint8_t(std::min(255, s9 * 255 / 4));     // chequer (4-5 of 9) = full
        }
    for (int y = y0; y < y1; ++y) {
        const double gv = (y + 0.5 - carY) / rowH - 0.5 + 1;
        const int gy = std::clamp(int(std::floor(gv)), 0, kRows);
        const double fy = std::clamp(gv - gy, 0.0, 1.0);
        dm::Rgb* orow = &out[size_t(y) * size_t(w)];
        for (int x = x0; x < x1; ++x) {
            const double gu = (x + 0.5 - carX) / colW - 0.5 + 1;
            const int gx = std::clamp(int(std::floor(gu)), 0, kCols);
            const double fx = std::clamp(gu - gx, 0.0, 1.0);
            const uint8_t* g0 = &shadowB_[size_t(gy) * sw + size_t(gx)];
            const uint8_t* g1 = g0 + sw;
            const double cov = (g0[0] * (1 - fx) + g0[1] * fx) * (1 - fy) + (g1[0] * (1 - fx) + g1[1] * fx) * fy;
            if (cov <= 0) continue;
            const double t = std::clamp((cov / 255.0 - 0.15) / 0.7, 0.0, 1.0);
            shade(orow[x], t * t * (3 - 2 * t) * dark);
        }
    }
}

// A car without a sprite in this view, drawn from its record: +64 / +68 = place on the track (the left edge of the
// car is 17 pixels left of x, its top row at y: measured against the sprites the game shows), +120 = frame,
// +152 = car file. Original: the frame of the file in the car's colours (a pixel with M set: paint, colour
// group * 4 + A + 2B; without M: fixed colours (A + 2B) * 4). Remastered: our sheet. The shadow: recordShadow.
void Renderer::drawRecordCar(const amiga::Machine& m, int index, int car, uint32_t rec, const CarCtx& c, std::vector<dm::Rgb>& out, int w) {
    const uint32_t file = m.peek32(rec + 152);
    if (file < 0x2000) return;
    const auto [tx, ty] = smoothed(64 + index * 8 + car, int32_t(m.peek32(rec + 64)) / 65536.0 - 17.0, int32_t(m.peek32(rec + 68)) / 65536.0, 1);
    // the window starts at the left of the clip rectangle; inside the view at all? (32 x 32 low resolution pixels)
    const double carX = c.x0 + (tx - c.left) * c.s, carY = c.ry + (ty - c.top) * c.s;
    if (carX + 32 * c.s <= c.x0 || carX >= c.x1 || carY + 32 * c.s <= c.y0 || carY >= c.y1) return;
    const int frame = std::clamp(int(int16_t(m.peek16(rec + 120))), 0, 799);
    const int group = paintGroup(m, rec);
    int qx0 = std::max(c.x0, int(std::floor(carX))), qx1 = std::min(c.x1, int(std::ceil(carX + 32 * c.s)));
    int qy0 = std::max(c.y0, int(std::floor(carY))), qy1 = std::min(c.y1, int(std::ceil(carY + 32 * c.s)));
    // SUPER HI-RES: our model of the car (sk/carmodels.h), in the cell of the original picture. HI-RES and SUPER
    // HI-RES: the game's chequered shadow (its shape follows the ground, in jumps too) closed, smoothed and blended
    // with the ground (see-through, as in Ultimate SuperSkidMarks Recomp). LO-RES (cars beyond the game's window):
    // the shadow as the game draws it.
    const CarModel* cm = remastered ? CarModels::instance().get(m, file) : nullptr;
    if (remastered && !cm && CarModels::instance().reading()) remasterPending = true;
    recordShadow(m, rec, file, frame, carX, carY, c, wholeTrack, out, w);
    if (cm) {
        const dm::Rgb base = c.spal[group * 4 + 2];
        const int phase = wheelPhaseRec(m, rec);
        const double us = 2.0 / c.s, vs = 1.0 / c.s;               // model pixels (64 x 32 per cell) per output pixel
        for (int y = qy0; y < qy1; ++y) {
            const double v0 = (y - carY) * vs, v1 = v0 + vs;
            const int la = int(std::floor(v0)), lb = int(std::floor(v1 - 1e-9));
            const double wlb = lb > la ? (v1 - lb) / vs : 0.0;
            dm::Rgb* orow = &out[size_t(y) * w];
            const uint32_t* ra = (la >= 0 && la < 32) ? cm->row(frame, phase, la) : nullptr;
            const uint32_t* rb = (lb >= 0 && lb < 32) ? cm->row(frame, phase, lb) : nullptr;
            for (int x = qx0; x < qx1; ++x) {
                const double u0 = (x - carX) * us, u1 = u0 + us;
                const int ua = int(std::floor(u0)), ub = int(std::floor(u1 - 1e-9));
                const double wub = ub > ua ? (u1 - ub) / us : 0.0;
                double r = 0, g = 0, b = 0, a = 0;
                auto add = [&](const uint32_t* row, int u, double wgt) {
                    if (wgt <= 0 || !row || u < 0 || u >= 64) return;
                    const uint32_t p = row[u];
                    const double al = (p >> 24) / 255.0 * wgt;
                    if (al <= 0) return;
                    const uint32_t q = CarModels::paint(p, base);
                    // (the paint comes from the game's palette, fades included; the other colours follow its fades)
                    const double k0 = q == p ? c.gain[0] : 1.0, k1 = q == p ? c.gain[1] : 1.0, k2 = q == p ? c.gain[2] : 1.0;
                    r += ((q >> 16) & 255) * k0 * al; g += ((q >> 8) & 255) * k1 * al; b += (q & 255) * k2 * al; a += al;
                };
                add(ra, ua, (1 - wub) * (1 - wlb)); add(ra, ub, wub * (1 - wlb));
                add(rb, ua, (1 - wub) * wlb); add(rb, ub, wub * wlb);
                if (a <= 0) continue;
                dm::Rgb& d = orow[x];
                d = dm::Rgb{uint8_t(std::clamp(std::lround(r + d.r * (1 - a)), 0L, 255L)),
                            uint8_t(std::clamp(std::lround(g + d.g * (1 - a)), 0L, 255L)),
                            uint8_t(std::clamp(std::lround(b + d.b * (1 - a)), 0L, 255L))};
            }
        }
        ++remasteredCars;
        return;
    }
    uint8_t raw[768];
    decodeFrame(m, file, frame, raw);
    auto texel = [&](int u, int r) -> int {
        if (u < 0 || u >= 64 || r < 0 || r >= 32) return 0;
        const uint8_t* q = raw + r * 24 + (u / 32) * 12;
        const int uu = u % 32;
        auto bit = [&](int l) { return (q[l * 4 + uu / 8] >> (7 - uu % 8)) & 1; };
        const int M = bit(0), A = bit(1), B = bit(2);
        if (!(M | A | B)) return 0;
        return M ? group * 4 + (A | B << 1) : (A | B << 1) << 2;
    };
    const double ustep = 2.0 / c.s, vstep = 1.0 / c.s;           // sprite pixels (hires: two per lores pixel) per output pixel
    for (int y = qy0; y < qy1; ++y) {
        const double v0 = (y - carY) * vstep, v1 = v0 + vstep;
        const int la = int(std::floor(v0)), lb = int(std::floor(v1 - 1e-9));
        const double wlb = lb > la ? (v1 - lb) / vstep : 0.0;
        dm::Rgb* orow = &out[size_t(y) * w];
        for (int x = qx0; x < qx1; ++x) {
            const double u0 = (x - carX) * ustep, u1 = u0 + ustep;
            const int ua = int(std::floor(u0)), ub = int(std::floor(u1 - 1e-9));
            const double wub = ub > ua ? (u1 - ub) / ustep : 0.0;
            double r = 0, g = 0, b = 0, a = 0;
            auto add = [&](int u, int line, double wgt) {
                if (wgt <= 0) return;
                const int col = texel(u, line);
                if (!col) return;
                r += c.spal[col].r * wgt; g += c.spal[col].g * wgt; b += c.spal[col].b * wgt; a += wgt;
            };
            add(ua, la, (1 - wub) * (1 - wlb)); add(ub, la, wub * (1 - wlb));
            add(ua, lb, (1 - wub) * wlb); add(ub, lb, wub * wlb);
            if (a <= 0) continue;
            dm::Rgb& d = orow[x];
            d = dm::Rgb{uint8_t(std::lround(r + d.r * (1 - a))), uint8_t(std::lround(g + d.g * (1 - a))), uint8_t(std::lround(b + d.b * (1 - a)))};
        }
    }
}

void Renderer::carRelation(const amiga::Machine& m) {
    const uint32_t base = game().trackBase;
    if (!base) return;
    const uint32_t bmp = base + kTrackBitmap;
    int index = 0;
    for (const CopperView& v : copperViews(m)) {
        if (!((v.bplcon0 & 0xF000) == 0x4000 && v.bpl[0] >= bmp && v.bpl[0] < bmp + kPlaneSize && v.ddfstrt == 0x38)) continue;
        const uint32_t off = v.bpl[0] - bmp;
        const int diwL = v.diwstrt & 0xFF;
        const double delay = (v.bplcon1 & 0xF) + ((v.bplcon1 >> 10) & 3) * 16 + ((v.bplcon1 >> 9) & 1) * 0.5 + ((v.bplcon1 >> 8) & 1) * 0.25;
        const double cxR = double(off % kTrackStride) * 8 + (diwL - kDiwLeft) - delay, cyR = double(off / kTrackStride);
        std::fprintf(stderr, "view %d lines %d-%d cam %.2f,%.0f\n", index, v.first, v.last, cxR, cyR);
        for (int pair = 0; pair < 4; ++pair) {
            const int e = pair * 2, o = e + 1;
            const uint16_t pos = v.sprpos[e], ctl = v.sprctl[e];
            int vs = (pos >> 8) | ((ctl & 4) << 6), ve = (ctl >> 8) | ((ctl & 2) << 7);
            if (ve <= vs || v.sprpt[e] < 0x2000 || !(v.sprctl[o] & 0x80)) continue;
            uint32_t spE = v.sprpt[e], spO = v.sprpt[o];
            const int vs0 = vs;
            fullSprite(m, e, vs, ve, spE, spO);
            const double hs = ((pos & 0xFF) << 1 | (ctl & 1)) + ((ctl >> 4) & 1) * 0.5 + ((ctl >> 3) & 1) * 0.25;
            uint32_t rec = 0; double rx = 0;
            const int car = carOnTrack(m, v.sprpt[e], rx, &rec);
            if (car < 0) continue;
            const double ry = int32_t(m.peek32(rec + 68)) / 65536.0;
            if (wm::env("SK_CARDEC") && car == std::atoi(wm::env("SK_CARDEC"))) {
                const uint32_t file = m.peek32(rec + 152);
                const int frame = int(int16_t(m.peek16(rec + 120)));
                uint8_t raw[768];
                uint32_t src = file + m.peek32(file + uint32_t(frame) * 4);
                for (int n = 0; n < 768;) {
                    const int k = int8_t(m.peek8(src++));
                    if (k >= 0) { for (int i = 0; i <= k && n < 768; ++i) raw[n++] = m.peek8(src++); }
                    else if (k != -128) { const uint8_t b = m.peek8(src++); for (int i = 0; i <= -k && n < 768; ++i) raw[n++] = b; }
                }
                for (int r = 0; r < 32; r += 1) {
                    std::string a, b2;
                    for (int u = 0; u < 64; ++u) {
                        const int half = u / 32, uu = u % 32;
                        const uint8_t* q = raw + r * 24 + half * 12;
                        auto bit = [&](int l) { return (q[l * 4 + uu / 8] >> (7 - uu % 8)) & 1; };
                        const int M = bit(0), A = bit(1), B = bit(2);
                        a += char('0' + (M | A << 1 | B << 2));
                        const uint32_t rr = uint32_t(r) * 16;
                        const uint32_t byte = uint32_t(u) / 8; const int sh = 7 - (u & 7);
                        const int c = ((m.peek8(spE + rr + byte) >> sh) & 1) | ((m.peek8(spE + rr + 8 + byte) >> sh) & 1) << 1 |
                                      ((m.peek8(spO + rr + byte) >> sh) & 1) << 2 | ((m.peek8(spO + rr + 8 + byte) >> sh) & 1) << 3;
                        b2 += "0123456789ABCDEF"[c];
                    }
                    std::fprintf(stderr, "   %2d %s  %s\n", r, a.c_str(), b2.c_str());
                }
            }
            std::fprintf(stderr, "  rec:");
            for (uint32_t k = 56; k < 140; k += 4) std::fprintf(stderr, " +%u=%08X", k, m.peek32(rec + k));
            std::fprintf(stderr, "\n");
            std::fprintf(stderr, "  odd-even %d  rec140 %X rec146 %X spE %X\n", int(spO) - int(spE), m.peek32(rec + 140), m.peek32(rec + 146), spE);
            std::fprintf(stderr, "  car %d sprite x %.2f top %.0f (vs %d->%d) record x-17 %.2f y %.2f  dy %.2f\n", car, cxR + (hs - diwL), cyR + (vs - v.first), vs0, vs, rx, ry,
                         cyR + (vs - v.first) - ry);
        }
        ++index;
    }
}

std::pair<double, double> Renderer::smoothed(int key, double x, double y, int lag) {
    if (halfPixels) return {x, y};
    if (!captured_) record(key, x, y, pass_);
    Hist& h = hist_[key];
    if (!h.n || (captured_ && h.pass + 1 < pass_)) return {x, y};      // nothing recent: as it is
    // cars: the average of the last 4 passes (removes the cycle of 4 of the physics, keeps them on the track);
    // the view (key % 8 == 7): a triangular average of the last 8 passes, which also evens out the steps the game's
    // camera takes when it catches up with the car (up to 4-5 pixels in one pass) - the view may lag a few pixels,
    // nothing is drawn out of place
    const bool view = key % 8 == 7;
    auto avg = [&](int from, double* v) {
        const int avail = h.n - from;
        if (avail <= 0) return v[from > 0 ? from - 1 : 0];
        double s = 0, ws = 0;
        const int len = std::min(avail, view ? 8 : 4);
        for (int k = 0; k < len; ++k) {
            const double wgt = view ? double(std::min(k + 1, len - k)) : 1.0;
            s += v[from + k] * wgt; ws += wgt;
        }
        return s / ws;
    };
    // lag: passes behind the newest (the game shows a car where it was one pass before its record says)
    const int l0 = std::min(lag, h.n - 1);
    const double cx = avg(l0, h.x), cy = avg(l0, h.y);
    if (h.n < l0 + 2) return {cx, cy};
    const double px = avg(l0 + 1, h.x), py = avg(l0 + 1, h.y);
    return {px + (cx - px) * interp, py + (cy - py) * interp};
}

// The whole sprite of a car. The game clips its sprites to its own window: at the top it starts the sprite lower
// and moves its data pointer down, at the bottom it ends it earlier. The wide picture shows the whole sprite memory
// of the car (80 lines: the car at the top, the shadow under it), clipped only to the band of the view. Without
// this the cars vanished a few lines before the edges, and near the top the remastered car took the wrong colours
// (its rows were read from the wrong place).
void Renderer::fullSprite(const amiga::Machine& m, int, int& vs, int& ve, uint32_t& spE, uint32_t& spO) {
    uint32_t rec = 0; double unused = 0;
    if (carOnTrack(m, spE, unused, &rec) < 0) return;
    const uint32_t a = m.peek32(rec + 140), b = m.peek32(rec + 146);
    const uint32_t buf = spE >= std::max(a, b) ? std::max(a, b) : std::min(a, b);
    if (spE < buf) return;
    const uint32_t rowOff = (spE - buf) / 16;
    if (rowOff > 80 || (spE - buf) % 16) return;
    spE = buf; spO -= rowOff * 16;
    vs -= int(rowOff); ve = vs + 80;
}

// diagnostics: cars that are inside this picture (by the game's own records) but have no sprite in the band
int Renderer::carsWithoutSprite(const amiga::Machine& m, int shown, double left, double loresW, double top, int rows) {
    const uint32_t a5 = game().a5;
    const uint32_t cars = a5 ? m.peek32(a5 - 32372) : 0;
    if (!cars) return 0;
    int n = 0;
    for (uint32_t c = 0; c < 4; ++c) {
        if (shown & (1 << c)) continue;
        const uint32_t p = cars + c * 0x13A;
        const double x = int32_t(m.peek32(p + 64)) / 65536.0 - 17.0 + 16, y = int32_t(m.peek32(p + 68)) / 65536.0 + 16;      // the middle of the car
        if (x > left && x < left + loresW && y > top && y < top + rows) ++n;
    }
    return n;
}

// The car a sprite belongs to, from where its picture is in memory, and the left edge of that picture on the track.
// Car records of the game: 314 bytes each, pointer to the first at -32372(a5); +64 = x on the track (16.16),
// +140 / +146 = the two sprite pictures the car is built in alternately (2600 bytes apart, 5200 per car).
int Renderer::carOnTrack(const amiga::Machine& m, uint32_t spritePt, double& x, uint32_t* record) {
    const uint32_t a5 = game().a5;
    if (!a5) return -1;
    const uint32_t cars = m.peek32(a5 - 32372);
    if (!cars) return -1;
    for (uint32_t c = 0; c < 4; ++c) {
        const uint32_t p = cars + c * 0x13A, b = std::min(m.peek32(p + 140), m.peek32(p + 146));
        if (spritePt < b || spritePt >= b + 5200) continue;
        x = int32_t(m.peek32(p + 64)) / 65536.0 - 17.0;
        if (record) *record = p;
        return int(c);
    }
    return -1;
}

// a band that is not the track (the line of text under or between the views): the chipset picture of those lines,
// placed as on the Amiga screen relative to the middle of the race window
// yShift: output pixels added to the band's place (HI-RES: under the whole track); rows above yMin are not drawn
void Renderer::drawOther(const amiga::Machine& m, const CopperView& v, std::vector<dm::Rgb>& out, int w, int h, double s, double yShift, int yMin) {
    using M = amiga::Machine;
    const auto& fb = m.framebuffer();
    const int l0 = std::max(v.first, kScreenFirstLine), l1 = std::min(v.last, kScreenFirstLine + kScreenLines);
    if (l1 <= l0) return;
    const int diwL = v.diwstrt & 0xFF, diwR = (v.diwstop & 0xFF) | 0x100;
    const int fx0 = (diwL - M::kFbFirstLores) * 2, fw = (diwR - diwL) * 2;     // high resolution pixels
    if (fx0 < 0 || fx0 + fw > M::kFbWidth) return;
    const double sxh = s / 2;                                                   // output pixels per high resolution pixel
    const int ow = std::min(w, int(std::lround(fw * sxh))), ox = (w - ow) / 2;
    const int y0 = int(std::lround((l0 - kScreenFirstLine) * s + yShift)), y1 = std::min(h, int(std::lround((l1 - kScreenFirstLine) * s + yShift)));
    if (y1 <= y0) return;
    std::vector<int> ca, ra; std::vector<uint16_t> cw, rw;
    axis(ow, 0, double(fw) / ow, fw, ca, cw);
    axis(y1 - y0, 0, 1.0 / s, l1 - l0, ra, rw);
    for (int y = std::max({y0, yMin, 0}); y < y1; ++y) {
        const int fy = l0 - M::kFbFirstLine + ra[size_t(y - y0)];
        if (fy < 0 || fy >= M::kFbHeight) continue;
        const uint32_t* r0 = &fb[size_t(fy) * M::kFbWidth + size_t(fx0)];
        const unsigned wy = (fy + 1 < M::kFbHeight) ? rw[size_t(y - y0)] : 0;
        const uint32_t* r1 = wy ? r0 + M::kFbWidth : r0;
        dm::Rgb* o = &out[size_t(y) * w + ox];
        for (int x = 0; x < ow; ++x) {
            const int a = ca[size_t(x)]; const unsigned wxx = cw[size_t(x)];
            dm::Rgb top = wxx ? mix(rgb(r0[a]), rgb(r0[a + 1]), wxx) : rgb(r0[a]);
            if (wy) { const dm::Rgb bot = wxx ? mix(rgb(r1[a]), rgb(r1[a + 1]), wxx) : rgb(r1[a]); top = mix(top, bot, wy); }
            o[x] = top;
        }
    }
}

} // namespace sk

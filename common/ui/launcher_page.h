// The pages of WideMarks itself: the menu of the launcher and the first start of each game (the game code made on
// this computer) share the same picture size and look, so the three windows look the same (decision of the user,
// 2026-11-25): 960 x 540, half the desktop, not resizable, the picture filling it.
// Look (decision of the user, 2026-11-29): the Workbench of AmigaOS 3.1. A screen title bar and, inside the
// picture, a window as on the Workbench (title bar with close, zoom and depth gadgets, scrollers, size gadget),
// only the four pens of the Workbench 3.1 (grey 170, black, white, blue 102/136/187), the topaz 8 font of the
// player's Kickstart ROM when a game found one at its first start (otherwise our own, see ui/topaz.h). Everything
// of the "Workbench" is drawn in Amiga pixels of a hires non-interlaced screen: one pixel wide, two rows high.
// Only these gadgets work (in the launcher): the depth gadget of the screen (minimise), the X of the screen and the
// close gadget of the window (quit). Scrollers, zoom, depth and size gadget of the window are scenery.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "build/toolchain.h"
#include "os/paths.h"
#include "platform/video.h"
#include "ui/topaz.h"
#include <SDL.h>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace wm::page {

constexpr int kW = 960, kH = 540;               // the picture of every page of WideMarks
constexpr int kAW = kW, kAH = kH / 2;           // the same in Amiga pixels (hires, not interlaced)
const dm::Rgb kGrey{170, 170, 170}, kBlack{0, 0, 0}, kWhite{255, 255, 255}, kBlue{102, 136, 187};

struct Rect {
    int x0 = 0, y0 = 0, x1 = -1, y1 = -1;       // inclusive, picture pixels
    bool in(int x, int y) const { return x >= x0 && x <= x1 && y >= y0 && y <= y1; }
    int w() const { return x1 - x0 + 1; }
    int h() const { return y1 - y0 + 1; }
};

// ------------------------------------------------------------------ drawing in picture pixels
inline void fill(std::vector<dm::Rgb>& px, Rect r, dm::Rgb c) {
    r.x0 = std::max(r.x0, 0); r.y0 = std::max(r.y0, 0); r.x1 = std::min(r.x1, kW - 1); r.y1 = std::min(r.y1, kH - 1);
    for (int y = r.y0; y <= r.y1; ++y) std::fill(px.begin() + y * kW + r.x0, px.begin() + y * kW + r.x1 + 1, c);
}
inline void plot(std::vector<dm::Rgb>& px, int x, int y, dm::Rgb c) { if (x >= 0 && y >= 0 && x < kW && y < kH) px[size_t(y) * kW + x] = c; }

// raised (white top-left, black bottom-right) or recessed: lines 1 pixel wide, 2 rows high, as on the Workbench
inline void bevel(std::vector<dm::Rgb>& px, const Rect& r, bool recessed) {
    const dm::Rgb t = recessed ? kBlack : kWhite, b = recessed ? kWhite : kBlack;
    fill(px, {r.x0, r.y0, r.x1, r.y0 + 1}, t);
    fill(px, {r.x0, r.y0, r.x0, r.y1}, t);
    fill(px, {r.x0 + 1, r.y1 - 1, r.x1, r.y1}, b);
    fill(px, {r.x1, r.y0 + 1, r.x1, r.y1}, b);
}

// topaz 8: 8 pixels a character, each row of the glyph two rows high (16 rows)
inline int textWidth(const std::string& s) { return int(s.size()) * 8; }
inline void text(std::vector<dm::Rgb>& px, int x, int y, const std::string& s, dm::Rgb c) {
    for (size_t i = 0; i < s.size(); ++i)
        for (int r = 0; r < 8; ++r) {
            const uint8_t bits = wm::topaz::row(static_cast<unsigned char>(s[i]), r);
            for (int b = 0; b < 8; ++b)
                if (bits & (0x80 >> b)) { plot(px, x + int(i) * 8 + b, y + r * 2, c); plot(px, x + int(i) * 8 + b, y + r * 2 + 1, c); }
        }
}
inline void textCentred(std::vector<dm::Rgb>& px, int cx, int y, const std::string& s, dm::Rgb c) { text(px, cx - textWidth(s) / 2, y, s, c); }

// The topaz 8 a game took from the player's Kickstart ROM at its first start (games/<id>/topaz8.bin), if any.
inline void useFont(const std::filesystem::path& appDir) {
    std::error_code ec;
    for (const char* id : {"skidmarks", "ussm"}) {
        const auto f = wm::gameFolder(appDir, id) / "topaz8.bin";
        if (std::filesystem::is_regular_file(f, ec) && wm::topaz::use(wm::utf8Of(f))) return;
    }
}

// ------------------------------------------------------------------ drawing in Amiga pixels (1 wide, 2 rows high)
namespace a {
inline void plot(std::vector<dm::Rgb>& px, int x, int y, dm::Rgb c) { page::plot(px, x, y * 2, c); page::plot(px, x, y * 2 + 1, c); }
inline void rect(std::vector<dm::Rgb>& px, int x0, int y0, int x1, int y1, dm::Rgb c) { fill(px, {x0, y0 * 2, x1, y1 * 2 + 1}, c); }
inline void frame(std::vector<dm::Rgb>& px, int x0, int y0, int x1, int y1, dm::Rgb c) {
    rect(px, x0, y0, x1, y0, c); rect(px, x0, y1, x1, y1, c); rect(px, x0, y0, x0, y1, c); rect(px, x1, y0, x1, y1, c);
}
inline void line(std::vector<dm::Rgb>& px, int x0, int y0, int x1, int y1, dm::Rgb c) {
    const int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    for (int err = dx + dy;;) {
        plot(px, x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}
inline void poly(std::vector<dm::Rgb>& px, std::initializer_list<std::pair<int, int>> pts, dm::Rgb c) {
    const std::pair<int, int>* prev = nullptr;
    for (const auto& p : pts) { if (prev) line(px, prev->first, prev->second, p.first, p.second, c); prev = &p; }
}
// raised (or recessed) box with an optional fill
inline void box(std::vector<dm::Rgb>& px, int x0, int y0, int x1, int y1, bool recessed, const dm::Rgb* inside = nullptr) {
    if (inside) rect(px, x0, y0, x1, y1, *inside);
    const dm::Rgb t = recessed ? kBlack : kWhite, b = recessed ? kWhite : kBlack;
    poly(px, {{x0, y1}, {x0, y0}, {x1, y0}}, t);
    poly(px, {{x1, y0}, {x1, y1}, {x0, y1}}, b);
}
// the depth gadget: a grey rectangle behind a white one
inline void depthIcon(std::vector<dm::Rgb>& px, int x, int y) {
    rect(px, x, y, x + 9, y + 5, kGrey); frame(px, x, y, x + 9, y + 5, kBlack);
    rect(px, x + 4, y + 3, x + 13, y + 8, kWhite); frame(px, x + 4, y + 3, x + 13, y + 8, kBlack);
}
} // namespace a

// ------------------------------------------------------------------ the screen and its window
// window in Amiga pixels, title bar, borders
constexpr int kWX0 = 8, kWY0 = 18, kWX1 = kAW - 9, kWY1 = kAH - 4, kWTB = kWY0 + 10, kRB = 18, kBB = 9;
constexpr int kScreenDepthX = kAW - 46, kScreenCloseX = kAW - 23;

enum class Gadget { ScreenDepth, ScreenClose, WindowClose };
inline Rect gadget(Gadget g) {
    switch (g) {
        case Gadget::ScreenDepth: return {kScreenDepthX, 0, kScreenDepthX + 22, 21};
        case Gadget::ScreenClose: return {kScreenCloseX, 0, kScreenCloseX + 22, 21};
        case Gadget::WindowClose: default: return {kWX0, kWY0 * 2, kWX0 + 19, kWTB * 2 + 1};
    }
}
// the inside of the window, picture pixels
inline Rect inner() { return {kWX0 + 4, (kWTB + 1) * 2, kWX1 - kRB, (kWY1 - kBB) * 2 + 1}; }

// The screen title bar (screenTitle), the grey screen and the window (windowTitle), its inside empty (grey).
// pressed: a working gadget held down by the mouse (drawn recessed), or -1. active false: a requester is over it,
// the window is drawn as Intuition draws an inactive one (frame and title bar grey).
inline void desktop(std::vector<dm::Rgb>& px, const std::string& screenTitle, const std::string& windowTitle, int pressed = -1, bool active = true) {
    using namespace a;
    std::fill(px.begin(), px.end(), kGrey);
    // screen title bar, its depth gadget (minimise) and the X (quit)
    rect(px, 0, 0, kAW - 1, 10, kWhite);
    rect(px, 0, 11, kAW - 1, 11, kBlack);
    page::text(px, 4, 4, screenTitle, kBlack);
    for (int k = 0; k < 2; ++k) {
        const int x = k ? kScreenCloseX : kScreenDepthX;
        const bool down = pressed == int(k ? Gadget::ScreenClose : Gadget::ScreenDepth);
        rect(px, x, 0, x + 22, 10, down ? kBlue : kGrey);
        rect(px, x, 0, x, 10, kBlack);
        rect(px, x + 1, 0, x + 1, 10, kWhite);
        if (k == 0) depthIcon(px, x + 5, 1);
        else for (int t = 0; t < 2; ++t) { line(px, x + 7 + t, 2, x + 14 + t, 8, kBlack); line(px, x + 14 + t, 2, x + 7 + t, 8, kBlack); }
    }
    // the window
    const int X0 = kWX0, Y0 = kWY0, X1 = kWX1, Y1 = kWY1, TB = kWTB;
    rect(px, X0, Y0, X1, Y1, active ? kBlue : kGrey);
    poly(px, {{X0, Y1}, {X0, Y0}, {X1, Y0}}, kWhite);
    poly(px, {{X1, Y0}, {X1, Y1}, {X0, Y1}}, kBlack);
    // title bar: close gadget on the left, zoom and depth on the right
    if (pressed == int(Gadget::WindowClose)) rect(px, X0 + 1, Y0 + 1, X0 + 18, TB, kBlack), rect(px, X0 + 2, Y0 + 2, X0 + 18, TB, kBlue);
    rect(px, X0 + 19, Y0 + 1, X0 + 19, TB, kBlack); rect(px, X0 + 20, Y0 + 1, X0 + 20, TB, kWhite);
    rect(px, X0 + 7, Y0 + 3, X0 + 11, Y0 + 7, kWhite); frame(px, X0 + 7, Y0 + 3, X0 + 11, Y0 + 7, kBlack);
    for (int x : {X1 - 46, X1 - 23}) { rect(px, x - 1, Y0 + 1, x - 1, TB, kBlack); rect(px, x, Y0 + 1, x, TB, kWhite); }
    frame(px, X1 - 41, Y0 + 2, X1 - 29, Y0 + 8, kBlack);
    rect(px, X1 - 41, Y0 + 2, X1 - 37, Y0 + 5, kWhite); frame(px, X1 - 41, Y0 + 2, X1 - 37, Y0 + 5, kBlack);
    depthIcon(px, X1 - 19, Y0 + 1);
    {   // window title, cut before the zoom gadget
        const int room = (X1 - 50 - (X0 + 26)) / 8;
        page::text(px, X0 + 26, (Y0 + 2) * 2, windowTitle.substr(0, size_t(std::max(0, room))), kBlack);
    }
    // inside
    const int IX0 = X0 + 4, IY0 = TB + 1, IX1 = X1 - kRB, IY1 = Y1 - kBB;
    poly(px, {{IX0 - 1, IY1 + 1}, {IX0 - 1, IY0 - 1}, {IX1 + 1, IY0 - 1}}, kBlack);
    poly(px, {{IX1 + 1, IY0 - 1}, {IX1 + 1, IY1 + 1}, {IX0 - 1, IY1 + 1}}, kWhite);
    rect(px, IX0, IY0, IX1, IY1, kGrey);
    // right border: vertical scroller and arrows (scenery)
    const int sx0 = IX1 + 5, sx1 = X1 - 4, ay = Y1 - kBB - 22;
    box(px, sx0 - 1, IY0 + 1, sx1 + 1, ay - 2, true);
    box(px, sx0 + 1, IY0 + 3, sx1 - 1, ay - 4, false, &kBlue);
    for (int k = 0; k < 2; ++k) {
        const int yy = ay + k * 11;
        rect(px, IX1 + 2, yy - 1, X1 - 1, yy - 1, k ? kWhite : kBlack);
        rect(px, IX1 + 2, yy, X1 - 1, yy, kWhite);
        const int cx = (IX1 + X1) / 2 + 1, c = yy + 5;
        for (int o = 0; o < 2; ++o) {
            if (k == 0) poly(px, {{cx - 4 + o, c + 2}, {cx + o, c - 2}, {cx + 4 + o, c + 2}}, kBlack);
            else poly(px, {{cx - 4 + o, c - 2}, {cx + o, c + 2}, {cx + 4 + o, c - 2}}, kBlack);
        }
    }
    // bottom border: horizontal scroller, arrows, size gadget (scenery)
    const int by0 = IY1 + 2, hx1 = X1 - kRB - 34, cy = (by0 + Y1) / 2;
    box(px, X0 + 4, by0 + 1, hx1, Y1 - 1, true);
    box(px, X0 + 6, by0 + 2, hx1 - 2, Y1 - 2, false, &kBlue);
    for (int x : {hx1 + 2, hx1 + 18, X1 - kRB + 1}) { rect(px, x, by0, x, Y1 - 1, kBlack); rect(px, x + 1, by0, x + 1, Y1 - 1, kWhite); }
    for (int o = 0; o < 2; ++o) {
        poly(px, {{hx1 + 12 + o, cy - 3}, {hx1 + 8 + o, cy}, {hx1 + 12 + o, cy + 3}}, kBlack);
        poly(px, {{hx1 + 23 + o, cy - 3}, {hx1 + 27 + o, cy}, {hx1 + 23 + o, cy + 3}}, kBlack);
    }
    const int sx = X1 - kRB + 4, top = by0 + 1, bot = Y1 - 2, right = X1 - 3;
    for (int y = top; y <= bot; ++y) {
        const int xl = right - (right - sx) * (y - top) / std::max(1, bot - top);
        rect(px, xl, y, right, y, kWhite);
    }
    line(px, sx, bot, right, top, kBlack);
    rect(px, sx, bot, right, bot, kBlack);
    rect(px, right, top, right, bot, kBlack);
}

// The window of a page: half the width and the height of the desktop (as dm::Video::init gives the launcher),
// centred, not resizable, the picture kW x kH filling it. A game calls it before its first start page: its own
// picture may be larger than the launcher's (Skidmarks: 1920 x 1080 = a larger window).
inline void window(dm::Video& video) {
    video.resizeLogical(kW, kH);
    SDL_Window* w = video.window();
    if (!w) return;
    SDL_SetWindowFullscreen(w, 0);
    SDL_SetWindowBordered(w, SDL_TRUE);
    SDL_SetWindowResizable(w, SDL_FALSE);
    SDL_SetWindowMinimumSize(w, kW, kH);
    int ww = kW * 3 / 2, wh = kH * 3 / 2;
    SDL_DisplayMode dm{};
    if (SDL_GetDesktopDisplayMode(0, &dm) == 0 && dm.w > 0 && dm.h > 0) { ww = dm.w / 2; wh = dm.h / 2; }
    SDL_SetWindowSize(w, std::max(ww, kW), std::max(wh, kH));
    SDL_SetWindowPosition(w, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

// The first start of a game: the same screen as the launcher, in the window the work in progress and a bar.
// The caller switches the picture to kW x kH (window() above) for the time of the work.
inline void firstStart(std::vector<dm::Rgb>& px, const std::string& screenTitle, const std::string& gameName,
                       const std::string& version, const std::string& step, double fraction, unsigned long tick,
                       const std::string& note, bool backToLauncher = false) {
    desktop(px, screenTitle, gameName + " Recomp " + version + " - first start");
    const Rect in = inner();
    const int cx = (in.x0 + in.x1) / 2;
    textCentred(px, cx, 150, "Preparing " + gameName + " Recomp " + version + " for this computer", kBlack);
    textCentred(px, cx, 182, "Only at the first start and after an update", kBlack);
    const Rect bar{140, 250, kW - 140, 281};
    bevel(px, bar, true);
    const Rect body{bar.x0 + 2, bar.y0 + 2, bar.x1 - 2, bar.y1 - 2};
    fill(px, {body.x0, body.y0, body.x0 + int((body.w() - 1) * std::clamp(fraction, 0.0, 1.0)), body.y1}, kBlue);
    textCentred(px, cx, 300, step + std::string(size_t(tick / 20 % 4), '.'), kBlack);
    if (!note.empty()) textCentred(px, cx, 380, note, kBlack);
    textCentred(px, cx, 412, backToLauncher ? "Please wait: the launcher comes back when ready"
                                            : "Please wait: the game starts by itself when ready", kBlack);
}

} // namespace wm::page

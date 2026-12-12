// SPDX-License-Identifier: GPL-3.0-or-later
#include "sk/menuart.h"
#include "sk/menugfx.h"
#include "sk/remaster.h"
#include "sk/render.h"
#include "sk/trackart.h"
#include "platform/png_read.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>

namespace sk {

namespace {

// the track selection / standings page (640 x 560 Amiga picture, measured on the game's own pages)
constexpr int kThumbX = 59, kThumbY = 114, kThumbW = 120, kThumbH = 62, kThumbStep = 70, kThumbs = 6;
constexpr int kSmallH = 31;                              // the miniature's lines (each shown twice)
constexpr int kBoxX = 215, kBoxR = 295, kBoxStepX = 110, kBoxY = 144;   // white boxes of the points: 4 x 6
constexpr int kCarH = 68;          // rows looked at under a car (its frame is 64; the game may draw a row more)
constexpr int kCarX = 230, kCarY = 32, kCarStep = 110;   // the four cars at the top of the track page
constexpr int kTW = 480, kTH = 248;                       // miniatures kept at 4x the page

bool ready(const std::future<std::vector<std::shared_ptr<MenuArt::Thumb>>>& f) {
    return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

// area average of a w x h RGBA picture into dw x dh
std::vector<dm::Rgb> shrink(const std::vector<uint8_t>& rgba, int w, int h, int dw, int dh) {
    std::vector<dm::Rgb> o(size_t(dw) * dh);
    for (int y = 0; y < dh; ++y) {
        const int y0 = y * h / dh, y1 = std::max(y0 + 1, (y + 1) * h / dh);
        for (int x = 0; x < dw; ++x) {
            const int x0 = x * w / dw, x1 = std::max(x0 + 1, (x + 1) * w / dw);
            unsigned s[3] = {0, 0, 0}, n = 0;
            for (int yy = y0; yy < y1; ++yy)
                for (int xx = x0; xx < x1; ++xx) {
                    const uint8_t* p = &rgba[(size_t(yy) * w + xx) * 4];
                    s[0] += p[0]; s[1] += p[1]; s[2] += p[2]; ++n;
                }
            o[size_t(y) * dw + x] = dm::Rgb{uint8_t(s[0] / n), uint8_t(s[1] / n), uint8_t(s[2] / n)};
        }
    }
    return o;
}

std::vector<std::shared_ptr<MenuArt::Thumb>> loadThumbs(std::string dir) {
    std::vector<std::shared_ptr<MenuArt::Thumb>> out(size_t(kTrackSets) * kTracksPerSet);
    for (int s = 0; s < kTrackSets; ++s)
        for (int t = 0; t < kTracksPerSet; ++t) {
            int w = 0, h = 0; std::vector<uint8_t> rgba; std::string err;
            const auto p = (std::filesystem::u8path(dir) / trackPictureName(s, t)).u8string();
            if (!dm::readPng(std::string(p.begin(), p.end()), w, h, rgba, err) || w < kTW || h < kTH) continue;
            auto th = std::make_shared<MenuArt::Thumb>();
            th->w = kTW; th->h = kTH;
            th->px = shrink(rgba, w, h, kTW, kTH);
            std::vector<uint8_t> small(size_t(kTW) * kTH * 4);
            for (size_t k = 0; k < th->px.size(); ++k) { small[k * 4] = th->px[k].r; small[k * 4 + 1] = th->px[k].g; small[k * 4 + 2] = th->px[k].b; }
            th->small = shrink(small, kTW, kTH, kThumbW, kSmallH);
            out[size_t(s) * kTracksPerSet + size_t(t)] = th;
        }
    return out;
}

bool white(const dm::Rgb& c) { return c.r == 255 && c.g == 255 && c.b == 255; }
// the two colours of the grid of the page
bool bluish(const dm::Rgb& c) { return c.r == 0 && ((c.g == 102 && c.b == 204) || (c.g == 136 && c.b == 238)); }

} // namespace

MenuArt& MenuArt::instance() { static MenuArt a; return a; }

namespace {
// hue bucket (12 of 30 degrees) of a saturated colour, -1 for black, greys, white and very dark colours
int hueBucket(dm::Rgb c) {
    const int hi = std::max({c.r, c.g, c.b}), lo = std::min({c.r, c.g, c.b});
    if (hi - lo < 70 || hi < 90) return -1;
    float hue;
    if (hi == c.r) hue = std::fmod(float(c.g - c.b) / float(hi - lo) + 6.f, 6.f);
    else if (hi == c.g) hue = float(c.b - c.r) / float(hi - lo) + 2.f;
    else hue = float(c.r - c.g) / float(hi - lo) + 4.f;
    return std::clamp(int(hue * 2.f), 0, 11);
}
} // namespace

bool MenuArt::paintOf(const std::vector<dm::Rgb>& view, int vw, int vh, int x, int y, int w, int h, dm::Rgb& base) {
    // colours of the rectangle by hue; the grid of the pages and its shadow are left out
    struct Seen { dm::Rgb c; int n; };
    std::vector<Seen> bucket[12];
    for (int yy = std::max(0, y); yy < std::min(vh, y + h); ++yy)
        for (int xx = std::max(0, x); xx < std::min(vw, x + w); ++xx) {
            const dm::Rgb c = view[size_t(yy) * vw + xx];
            if (bluish(c) || (c.r == 0 && c.g == 68 && c.b == 170)) continue;
            const int b = hueBucket(c);
            if (b < 0) continue;
            auto& v = bucket[b];
            auto it = std::find_if(v.begin(), v.end(), [&](const Seen& s) { return s.c.r == c.r && s.c.g == c.g && s.c.b == c.b; });
            if (it == v.end()) v.push_back({c, 1}); else ++it->n;
        }
    int best = -1, bestN = 0;
    for (int b = 0; b < 12; ++b) {
        int n = 0;
        for (const Seen& s : bucket[b]) n += s.n;
        if (n > bestN) { bestN = n; best = b; }
    }
    if (best < 0 || bestN < 12) return false;
    // the colour proposed by the caller (the base tone where the game usually has it) stands when it has the hue
    // of the car: the base tone may be one of the colours of the grid, which are not counted
    if (hueBucket(base) == best) return true;
    // otherwise the most common tone of that hue (the base tone covers most of a car)
    const Seen* m = &bucket[best][0];
    for (const Seen& s : bucket[best]) if (s.n > m->n) m = &s;
    base = m->c;
    return true;
}

void MenuArt::setTracksDir(const std::string& dir) {
    if (dir == tracksDir_ && (job_.valid() || !thumbs_.empty())) return;
    tracksDir_ = dir;
    thumbs_.clear();
    job_ = std::async(std::launch::async, loadThumbs, dir);
}

void MenuArt::fit(const std::vector<dm::Rgb>& view, int vw, int vh, std::vector<dm::Rgb>& out, int ow, int oh) {
    replaced = 0;
    if (ready(job_)) thumbs_ = job_.get();
    auto at = [&](int x, int y) -> const dm::Rgb& { return view[size_t(y) * vw + x]; };
    // the page: the 4 x 6 white boxes of the points
    bool page = vw == 640 && vh == 560;
    for (int c = 0; c < 4 && page; ++c)
        for (int r = 0; r < kThumbs && page; ++r) {
            const int y = kBoxY + r * kThumbStep, x0 = kBoxX + c * kBoxStepX, x1 = kBoxR + c * kBoxStepX;
            page = white(at(x0, y)) && white(at(x0 + 1, y)) && white(at(x1, y)) && white(at(x1 + 1, y));
        }
    work_ = view;
    // PRACTISE: the game writes its title across the places of the cars (no cars there): text also between the
    // places, where the cars never are (the grid), means a title, and no car is drawn over it
    int between = 0;
    if (page)
        for (int i = 0; i < 4; ++i)
            for (int y = kCarY; y < kCarY + 48; ++y)          // above the points ("0 PTS") of the standings
                for (int x = kCarX + i * kCarStep - 40; x < kCarX + i * kCarStep - 6; ++x)
                    if (x >= 0 && x < vw) between += !bluish(at(x, y));
    // the title (PRACTISE) in the look of the remastered menus, as on the other pages (decision of the user,
    // 2026-11-22): the game's letters taken away (the grid behind them, as for the cars) and the word drawn again
    int tx0 = vw, ty0 = vh, tx1 = -1, ty1 = -1;
    if (page && between >= 120) {
        const int xa = std::max(0, kCarX - 40), xb = std::min(vw, kCarX + 3 * kCarStep + 64);
        for (int y = kCarY; y < kCarY + 48; ++y)
            for (int x = xa; x < xb; ++x) {
                if (bluish(at(x, y))) continue;
                tx0 = std::min(tx0, x); tx1 = std::max(tx1, x); ty0 = std::min(ty0, y); ty1 = std::max(ty1, y);
                for (int k = 1; k < 16; ++k) {
                    bool done = false;
                    for (const int xx : {x - 32 * k, x + 32 * k})
                        if (xx >= 0 && xx < vw && bluish(at(xx, y))) { work_[size_t(y) * vw + x] = at(xx, y); done = true; break; }
                    if (done) break;
                }
            }
    }
    Renderer::fit(work_, vw, vh, out, ow, oh);
    if (!page) return;
    const double s = std::min(double(ow) / vw, double(oh) / vh);
    const int fw = std::min(ow, int(std::lround(vw * s))), fh = std::min(oh, int(std::lround(vh * s)));
    const int ox = (ow - fw) / 2, oy = (oh - fh) / 2;
    const double sx = double(fw) / vw, sy = double(fh) / vh;
    if (tx1 >= tx0 && ty1 >= ty0) {
        const int cx = int(std::lround(ox + (tx0 + tx1 + 1) * 0.5 * sx)), cy = int(std::lround(oy + (ty0 + ty1 + 1) * 0.5 * sy));
        const int h = int(std::lround((ty1 - ty0 + 1) * sy));
        (void)h;
        // the game's own letters in the style of the remastered titles (OPTIONS, SELECT CAR), not in the font of
        // the options labels (feedback 2026-11-22)
        if (MenuGfx::instance().drawPageTitle(view, vw, tx0, ty0, tx1, ty1, out, ow, oh, cx, cy)) ++replaced;
    }
    auto rectOut = [&](double x, double y, double w, double h, int& X0, int& Y0, int& X1, int& Y1) {
        X0 = std::clamp(int(std::lround(ox + x * sx)), 0, ow); X1 = std::clamp(int(std::lround(ox + (x + w) * sx)), 0, ow);
        Y0 = std::clamp(int(std::lround(oy + y * sy)), 0, oh); Y1 = std::clamp(int(std::lround(oy + (y + h) * sy)), 0, oh);
    };
    // miniatures of the tracks: the one of the 12 that looks like what is shown
    if (!thumbs_.empty())
        for (int r = 0; r < kThumbs; ++r) {
            const int y0 = kThumbY + r * kThumbStep;
            double best = 1e18, second = 1e18; int bi = -1;
            for (size_t k = 0; k < thumbs_.size(); ++k) {
                if (!thumbs_[k]) continue;
                double d = 0;
                for (int y = 0; y < kSmallH; ++y)
                    for (int x = 0; x < kThumbW; ++x) {
                        const dm::Rgb a = at(kThumbX + x, y0 + 2 * y), b = thumbs_[k]->small[size_t(y) * kThumbW + x];
                        d += std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b);
                    }
                if (d < best) { second = best; best = d; bi = int(k); } else if (d < second) second = d;
            }
            const double perPx = best / (kThumbW * kSmallH * 3.0);
            if (bi < 0 || perPx > 40 || best > 0.8 * second) continue;
            const Thumb& t = *thumbs_[size_t(bi)];
            int X0, Y0, X1, Y1;
            rectOut(kThumbX, y0, kThumbW, kThumbH, X0, Y0, X1, Y1);
            for (int Y = Y0; Y < Y1; ++Y) {
                const double v = std::clamp((Y + 0.5 - Y0) * t.h / double(Y1 - Y0) - 0.5, 0.0, t.h - 1.0);
                const int v0 = int(v), v1 = std::min(v0 + 1, t.h - 1); const double fv = v - v0;
                for (int X = X0; X < X1; ++X) {
                    const double u = std::clamp((X + 0.5 - X0) * t.w / double(X1 - X0) - 0.5, 0.0, t.w - 1.0);
                    const int u0 = int(u), u1 = std::min(u0 + 1, t.w - 1); const double fu = u - u0;
                    const dm::Rgb& a = t.px[size_t(v0) * t.w + u0]; const dm::Rgb& b = t.px[size_t(v0) * t.w + u1];
                    const dm::Rgb& c = t.px[size_t(v1) * t.w + u0]; const dm::Rgb& d = t.px[size_t(v1) * t.w + u1];
                    auto mixc = [&](int pa, int pb, int pc, int pd) { return uint8_t(std::lround((pa * (1 - fu) + pb * fu) * (1 - fv) + (pc * (1 - fu) + pd * fu) * fv)); };
                    out[size_t(Y) * ow + X] = dm::Rgb{mixc(a.r, b.r, c.r, d.r), mixc(a.g, b.g, c.g, d.g), mixc(a.b, b.b, c.b, d.b)};
                }
            }
            ++replaced;
        }
}

} // namespace sk

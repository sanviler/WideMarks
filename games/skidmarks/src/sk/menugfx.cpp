// SkidMarks Recomp: the menus in 16:9 (see menugfx.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "sk/menugfx.h"
#include "sk/files.h"
#include "sk/menuart.h"
#include "ui/menufont.h"
#include "sk/remaster.h"
#include "ui/vecart.h"
#include "formats/ilbm.h"
#include "platform/png_read.h"
#include "ui/options_panel.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <deque>
#include <filesystem>
#include <initializer_list>

namespace sk {
namespace {

using wm::vec::Field;
using wm::pix::Bitmap;

// the page of the game: 640 x 560 (320 x 280 lores pixels, doubled)
constexpr int kPageW = 640, kPageH = 560;
const dm::Rgb kGridBack{0, 102, 204}, kGridLine{0, 136, 238}, kGridShadow{0, 68, 170};

// GAME OPTIONS (page pixels): labels right-aligned at x 256, faces from y + 4; values to the right of x 372
constexpr int kOptLabelR = 256;
constexpr int kOptRowY[4] = {148, 244, 340, 436};
// the areas of the values (team logos, GAME MODE...): wide enough for the largest brushes of the game (the
// left column of CHAMPIONSHIP and of some team logos starts at x = 367, "THE" of THE GLORY BOYS at y = 126);
// the labels of the game end at x = 256; LAPS keeps 372 (the button OK of the game is at 300-365 under it)
constexpr int kOptValY0[4] = {112, 222, 316, 396}, kOptValY1[4] = {222, 312, 398, 504};
constexpr int kOptValX0[4] = {300, 300, 300, 372};
// OK button of both pages
constexpr int kOkX = 304, kOkY = 470, kOkW = 64, kOkH = 52;
// SELECT CAR: the four frames of the cars, the large frame
constexpr int kThumbX = 24, kThumbY = 138, kThumbW = 80, kThumbH = 64, kThumbStep = 88;
constexpr int kBigX = 288, kBigY = 176, kBigW = 322, kBigH = 252;
const char* const kCarNames[4] = {"pors", "cama", "truc", "bugg"};
const dm::Rgb kCarPaint[4] = {{238, 187, 0}, {221, 0, 0}, {0, 102, 204}, {0, 153, 0}};
// the lines from the cars to the large frame, lores pixels: polylines, 2 pixels thick
const int kLines[4][8] = {{58, 83, 73, 83, 86, 96, 144, 96}, {58, 131, 144, 131, -1}, {58, 167, 144, 167, -1}, {58, 217, 73, 217, 86, 202, 144, 202}};

bool load(const std::string& name, dm::IlbmImage& img) {
    std::vector<uint8_t> d;
    if (!Files::instance().read(name, d)) return false;
    try { img = dm::decodeIlbm(d); } catch (...) { return false; }
    return img.width > 0;
}

bool same(dm::Rgb a, dm::Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
bool gridColour(dm::Rgb c) { return same(c, kGridBack) || same(c, kGridLine) || same(c, kGridShadow); }

// white and grey pixels of a brush (the faces of the letters): coverage from the brightness
Field faceOf(const dm::IlbmImage& img) {
    const std::vector<dm::Rgb> px = img.toRgb();
    Field f(img.width, img.height);
    for (int i = 0; i < img.width * img.height; ++i) {
        const dm::Rgb c = px[size_t(i)];
        const int lo = std::min({c.r, c.g, c.b}), hi = std::max({c.r, c.g, c.b});
        if (lo >= 100 && hi - lo < 40) f.v[size_t(i)] = std::min(1.f, float(c.r + c.g + c.b) / (3.f * 240.f));
    }
    return f;
}

// coverage -> pixels: full face from 0.72, the soft grey corners of the game's letters from 0.3
Bitmap bitmapOf(const Field& f) {
    Bitmap b(f.w, f.h);
    for (size_t i = 0; i < f.v.size(); ++i) b.v[i] = f.v[i] >= 0.72f ? 1 : f.v[i] >= 0.3f ? 2 : 0;
    return b;
}

// connected areas of f >= 0.5 (4 neighbours), from left to right; each pixel of the picture goes to the nearest area
std::vector<Field> splitLetters(const Field& f, int minSize, std::vector<int>& x0s) {
    const int w = f.w, h = f.h;
    std::vector<int> lab(size_t(w) * h, 0);
    struct Comp { int id, x0, size; };
    std::vector<Comp> comps;
    std::vector<int> st;
    int next = 0;
    for (int i = 0; i < w * h; ++i) {
        if (f.v[size_t(i)] < 0.5f || lab[size_t(i)]) continue;
        ++next;
        int size = 0, x0 = w;
        st.assign(1, i); lab[size_t(i)] = next;
        while (!st.empty()) {
            const int k = st.back(); st.pop_back();
            ++size; x0 = std::min(x0, k % w);
            const int x = k % w, y = k / w;
            const int nb[4] = {x > 0 ? k - 1 : -1, x + 1 < w ? k + 1 : -1, y > 0 ? k - w : -1, y + 1 < h ? k + w : -1};
            for (int n : nb) if (n >= 0 && f.v[size_t(n)] >= 0.5f && !lab[size_t(n)]) { lab[size_t(n)] = next; st.push_back(n); }
        }
        comps.push_back({next, x0, size});
    }
    std::vector<int> owner(lab);
    std::deque<int> q;
    for (int i = 0; i < w * h; ++i) if (owner[size_t(i)]) q.push_back(i);
    while (!q.empty()) {
        const int k = q.front(); q.pop_front();
        const int x = k % w, y = k / w;
        const int nb[4] = {x > 0 ? k - 1 : -1, x + 1 < w ? k + 1 : -1, y > 0 ? k - w : -1, y + 1 < h ? k + w : -1};
        for (int n : nb) if (n >= 0 && !owner[size_t(n)]) { owner[size_t(n)] = owner[size_t(k)]; q.push_back(n); }
    }
    std::sort(comps.begin(), comps.end(), [](const Comp& a, const Comp& b) { return a.x0 < b.x0; });
    std::vector<Field> out;
    x0s.clear();
    for (const Comp& c : comps) {
        if (c.size < minSize) continue;
        Field g(w, h);
        for (int i = 0; i < w * h; ++i) if (owner[size_t(i)] == c.id) g.v[size_t(i)] = f.v[size_t(i)];
        out.push_back(std::move(g));
        x0s.push_back(c.x0);
    }
    return out;
}

// columns x0..x1 of a full-height bitmap (letters of the logo keep the brush's rows, so they line up)
Bitmap cropColumns(const Bitmap& b) {
    int x0, y0, x1, y1;
    b.bounds(x0, y0, x1, y1);
    Bitmap o(x1 - x0, b.h);
    for (int y = 0; y < b.h; ++y) for (int x = x0; x < x1; ++x) o(x - x0, y) = b.at(x, y);
    return o;
}

// E and T for REMASTERED, drawn for this project to match the letters of the logo: polygons, slanted, filled on the
// lores grid (a pixel is in when its centre is)
Bitmap polyLetter(std::initializer_list<wm::vec::Pt> pts, float top, float bottom, float slant, int h) {
    wm::vec::Shape s;
    wm::vec::Contour c;
    for (wm::vec::Pt p : pts) c.push_back({p.x + slant * (bottom - (top + p.y)), top + p.y});
    s.contours.push_back(std::move(c));
    s.bounds();
    Field f(int(std::ceil(s.x1)) + 2, h);
    wm::vec::fill(s, 1, 1, 0, 0, f);
    Bitmap b(f.w, f.h);
    for (size_t i = 0; i < f.v.size(); ++i) b.v[i] = f.v[i] >= 0.5f ? 1 : 0;
    return cropColumns(b);
}

dm::Rgb mixc(dm::Rgb a, dm::Rgb b, float t) {
    return {uint8_t(a.r + (b.r - a.r) * t + 0.5f), uint8_t(a.g + (b.g - a.g) * t + 0.5f), uint8_t(a.b + (b.b - a.b) * t + 0.5f)};
}

uint64_t hashOf(const Bitmap& b, int colour) {
    uint64_t h = 1469598103934665603ull ^ uint64_t(colour);
    h = (h ^ uint64_t(b.w)) * 1099511628211ull; h = (h ^ uint64_t(b.h)) * 1099511628211ull;
    for (uint8_t v : b.v) h = (h ^ v) * 1099511628211ull;
    return h;
}

} // namespace

MenuGfx& MenuGfx::instance() { static MenuGfx m; return m; }

const char* MenuGfx::bandName(int b) { return b == 0 ? "grid" : b == 2 ? "black" : "dark"; }
const char* MenuGfx::styleName(int s) { return s == 0 ? "classic" : s == 2 ? "arcade" : "modern"; }
int MenuGfx::styleFromName(const std::string& n) { return n == "modern" ? 1 : n == "arcade" ? 2 : 0; }

bool MenuGfx::prepare(std::string& note) {
    ready_ = false;
    note.clear();
    dm::IlbmImage skid, acid, opt, title, optTitle, carTitle;
    if (!load("gfx/SkidBrush2.iff", skid) || !load("gfx/acid.iff", acid) || !load("gfx/Options2.iff", opt) || !load("gfx/Title2.iff", title) ||
        !load("gfx/OpBrush2.iff", optTitle) || !load("gfx/select.iff", carTitle)) {
        note = "menu pictures not found in the game files";
        return false;
    }
    // 1. SKIDMARKS: the whole logo, and letter by letter for REMASTERED
    {
        const Field face = faceOf(skid);
        logo_ = bitmapOf(face);
        std::vector<int> xs;
        const std::vector<Field> letters = splitLetters(face, 40, xs);
        logoLetters_.clear(); logoX_.clear(); bandLetters_.clear();
        const char* const names = "SKIDMARKS";
        for (size_t i = 0; i < letters.size(); ++i) {
            logoLetters_.push_back(cropColumns(bitmapOf(letters[i])));
            logoX_.push_back(xs[i]);
            if (i < 9 && !bandLetters_.count(names[i])) bandLetters_[names[i]] = logoLetters_.back();
        }
        if (logoLetters_.size() != 9) note = "the SKIDMARKS logo has " + std::to_string(logoLetters_.size()) + " letters";
        // E and T: same height and slant as the letters of the logo (I: capitals from row 1 to 52)
        float top = 1, bottom = 52;
        if (bandLetters_.count('I')) {
            int x0, y0, x1, y1;
            bandLetters_['I'].bounds(x0, y0, x1, y1);
            top = float(y0); bottom = float(y1);
        }
        const float k = (bottom - top) / 51.f, sl = 0.174f;
        auto P = [&](float x, float y) { return wm::vec::Pt{x * k, y * k}; };
        bandLetters_['T'] = polyLetter({P(2, 0), P(32, 0), P(34, 2), P(34, 10), P(32, 12), P(24, 12), P(24, 49), P(22, 51), P(13, 51), P(11, 49), P(11, 12),
                                        P(2, 12), P(0, 10), P(0, 2)}, top, bottom, sl, skid.height);
        bandLetters_['E'] = polyLetter({P(2, 0), P(30, 0), P(32, 2), P(32, 9), P(30, 11), P(14, 11), P(14, 20), P(26, 20), P(28, 22), P(28, 29), P(26, 31),
                                        P(14, 31), P(14, 40), P(30, 40), P(32, 42), P(32, 49), P(30, 51), P(2, 51), P(0, 49), P(0, 2)}, top, bottom, sl, skid.height);
    }
    // 2. ACID: the red letters (1) and the dark red of the smiling face (3); SOFTWARE: the white pixels under them
    {
        const std::vector<dm::Rgb> px = acid.toRgb();
        acid_ = Bitmap(acid.width, acid.height);
        software_ = Bitmap(acid.width, acid.height);
        for (int i = 0; i < acid.width * acid.height; ++i) {
            const dm::Rgb c = px[size_t(i)];
            if (c.r >= 180 && c.g < 60 && c.b < 60) acid_.v[size_t(i)] = 1;
            else if (c.r >= 80 && c.g < 40 && c.b < 40) acid_.v[size_t(i)] = 3;
            else if (std::min({c.r, c.g, c.b}) >= 150 && i / acid.width >= 18) software_.v[size_t(i)] = 1;
        }
        // the dark red only inside the letters (holes), not around them
        Bitmap inside = acid_;
        for (int y = 0; y < acid.height; ++y)
            for (int x = 0; x < acid.width; ++x)
                if (acid_(x, y) == 3) {
                    bool l = false, r = false;
                    for (int d = 1; d < 12 && !l; ++d) l = acid_.at(x - d, y) == 1;
                    for (int d = 1; d < 12 && !r; ++d) r = acid_.at(x + d, y) == 1;
                    if (!(l && r)) inside(x, y) = 0;
                }
        acid_ = inside;
    }
    // 3. the page titles
    {
        const Field fo = faceOf(optTitle), fc = faceOf(carTitle);
        optTitle_ = bitmapOf(fo);
        carTitle_ = bitmapOf(fc);
        optW_ = optTitle.width; optH_ = optTitle.height; carW_ = carTitle.width; carH_ = carTitle.height;
        optMask_.assign(fo.v.size(), 0); carMask_.assign(fc.v.size(), 0);
        for (size_t i = 0; i < fo.v.size(); ++i) optMask_[i] = fo.v[i] > 0.9f;
        for (size_t i = 0; i < fc.v.size(); ++i) carMask_[i] = fc.v[i] > 0.9f;
    }
    // 4. the menu font: letters of the options page and of the title entries, then ours (menufont.h)
    font_.clear();
    {
        struct Src { const dm::IlbmImage* img; std::vector<std::string> lines; };
        const Src srcs[2] = {{&opt, {"COMPUTERTEAM", "DIFFICULTY", "GAMEMODE", "LAPS"}}, {&title, {"1UP", "2UP", "SELECTCAR", "OPTIONS", "QUIT"}}};
        for (const Src& s : srcs) {
            const std::vector<dm::Rgb> px = s.img->toRgb();
            const int w = s.img->width;
            for (size_t line = 0; line < s.lines.size(); ++line) {
                const int y0 = int(line) * 12;
                if (y0 + 12 > s.img->height) break;
                std::vector<uint8_t> f(size_t(w) * 12, 0);
                for (int y = 0; y < 12; ++y)
                    for (int x = 0; x < w; ++x) {
                        const dm::Rgb c = px[size_t(y0 + y) * w + x];
                        if (c.r >= 120 && c.g >= 120) f[size_t(y) * w + x] = c.r >= 200 ? 1 : 2;
                    }
                // letters = connected areas, left to right (the black outline separates them)
                std::vector<int> lab(size_t(w) * 12, 0), st;
                struct Comp { int x0, x1, y0, y1, id; };
                std::vector<Comp> comps;
                int next = 0;
                for (int i = 0; i < w * 12; ++i) {
                    if (!f[size_t(i)] || lab[size_t(i)]) continue;
                    Comp c{w, -1, 12, -1, ++next};
                    st.assign(1, i); lab[size_t(i)] = next;
                    while (!st.empty()) {
                        const int k = st.back(); st.pop_back();
                        const int x = k % w, y = k / w;
                        c.x0 = std::min(c.x0, x); c.x1 = std::max(c.x1, x); c.y0 = std::min(c.y0, y); c.y1 = std::max(c.y1, y);
                        const int nb[4] = {x > 0 ? k - 1 : -1, x + 1 < w ? k + 1 : -1, y > 0 ? k - w : -1, y < 11 ? k + w : -1};
                        for (int n : nb) if (n >= 0 && f[size_t(n)] && !lab[size_t(n)]) { lab[size_t(n)] = next; st.push_back(n); }
                    }
                    comps.push_back(c);
                }
                std::sort(comps.begin(), comps.end(), [](const Comp& a, const Comp& b) { return a.x0 < b.x0; });
                const std::string& t = s.lines[line];
                if (comps.size() != t.size()) continue;            // not the expected picture: the line is skipped
                // the top row of the capitals of this line
                int top = 12;
                for (const Comp& c : comps) top = std::min(top, c.y0);
                for (size_t k = 0; k < t.size(); ++k) {
                    const Comp& c = comps[k];
                    if (font_.count(t[k])) continue;
                    Bitmap g(c.x1 - c.x0 + 1, 9);
                    for (int y = 0; y < 9; ++y)
                        for (int x = 0; x < g.w; ++x)
                            if (lab[size_t(top + y) * w + c.x0 + x] == c.id) g(x, y) = f[size_t(top + y) * w + c.x0 + x];
                    font_[t[k]] = std::move(g);
                }
            }
        }
        for (const wm::MenuGlyph& mg : wm::kMenuGlyphs) {
            const int gw = int(std::strlen(mg.rows[0]));
            Bitmap g(gw, 9);
            for (int y = 0; y < 9; ++y)
                for (int x = 0; x < gw; ++x) g(x, y) = mg.rows[y][x] == '#' ? 1 : mg.rows[y][x] == '+' ? 2 : 0;
            font_[mg.c] = std::move(g);
        }
        digitW_ = 1;
        for (char d = '0'; d <= '9'; ++d) if (font_.count(d)) digitW_ = std::max(digitW_, font_[d].w);
        if (font_.size() < 50) note += std::string(note.empty() ? "" : ", ") + "menu font incomplete (" + std::to_string(font_.size()) + " signs)";
    }
    cacheW_ = cacheH_ = 0;
    texts_.clear();
    values_.clear();
    ready_ = logoLetters_.size() >= 9 && !acid_.empty() && !optTitle_.empty() && !carTitle_.empty() && font_.size() >= 40;
    if (!ready_ && note.empty()) note = "menu pictures not read";
    return ready_;
}

// ------------------------------------------------------------------------------------------------ looks
wm::pix::Style MenuGfx::look(int role, int colour) const {
    wm::pix::Style st;
    // faces by colour: 0 white, 1 yellow (focus), 2 grey-blue (not available), 3 small white, 4 yellow value, 5 red (ACID)
    switch (colour) {
        case 1: case 4: st.faceTop = {255, 242, 120}; st.faceBottom = {255, 150, 0}; break;
        case 2: st.faceTop = {150, 180, 226}; st.faceBottom = {110, 140, 196}; break;
        case 5: st.faceTop = {255, 72, 56}; st.faceBottom = {196, 0, 0}; st.detail = {112, 0, 0}; break;
        default: st.faceTop = {255, 255, 255}; st.faceBottom = {196, 210, 236}; break;
    }
    st.outlineColor = {0, 0, 0};
    st.shadowColor = {0, 34, 100};
    const bool big = role <= 1;
    const int u = epx() ? 2 : 1;                       // pixels of the art per lores pixel
    switch (style) {
        case 0:   // CLASSIC: the game's own look, cleaner: flat bands, one black pixel of outline, a hard shadow
            st.bands = big ? 4 : 3;
            st.outline = 1;
            st.extrude = big ? 2 : 0; st.exDx = 1; st.exDy = 1;
            st.extrudeTop = {0, 40, 110}; st.extrudeBottom = {0, 24, 74};
            st.shadowDx = st.shadowDy = big ? 2 : 1; st.shadowAlpha = 140;
            break;
        case 2:   // ARCADE: chrome faces, black line and a white sticker rim, long extrusion
            st.bands = big ? 8 : 4;
            if (colour == 0 || colour == 3) { st.faceTop = {255, 255, 255}; st.faceBottom = {150, 190, 240}; }
            st.bevel = true; st.bevelDark = 0.7f;
            st.outline = u; st.outline2 = big ? u : (colour == 3 ? 0 : 1); st.outline2Color = {255, 255, 255};
            if (colour == 1 || colour == 4) st.outline2Color = {255, 250, 200};
            if (colour == 2) st.outline2 = 0;
            st.extrude = big ? 3 * u : u; st.exDx = 1; st.exDy = 1;
            st.extrudeTop = {0, 30, 90}; st.extrudeBottom = {0, 12, 48};
            st.shadowDx = st.shadowDy = big ? 4 * u : 2; st.shadowAlpha = 110;
            break;
        default:  // MODERN: Scale2x, bevel, a deeper extrusion
            st.bands = big ? 6 : 3;
            st.bevel = true; st.bevelDark = 0.8f;
            st.outline = u;
            st.extrude = big ? 2 * u : (role == 3 ? u : 0); st.exDx = 1; st.exDy = 1;
            st.extrudeTop = {0, 36, 100}; st.extrudeBottom = {0, 18, 64};
            st.shadowDx = st.shadowDy = big ? 3 * u : (role == 3 ? 2 * u : 1); st.shadowAlpha = 130;
            break;
    }
    if (colour == 5) { st.extrudeTop = {110, 0, 0}; st.extrudeBottom = {70, 0, 0}; }
    if (colour == 3) { st.extrude = 0; st.shadowDx = st.shadowDy = 1; st.bevel = false; }
    return st;
}

// px: output pixels per pixel of the returned sprite
wm::pix::Sprite MenuGfx::art(const Bitmap& b, int role, int colour, int& px) const {
    if (epx()) {
        Bitmap c = b;
        for (uint8_t& v : c.v) if (v == 2) v = 1;         // the grey corners become face: Scale2x rounds the stairs itself
        px = P_ / 2;
        return wm::pix::render(wm::pix::scale2x(c), look(role, colour));
    }
    px = P_;
    return wm::pix::render(b, look(role, colour));
}

const MenuGfx::Text& MenuGfx::text(const std::string& t, int px, int colour, bool refine) {
    const std::string key = t + '\x01' + std::to_string(px) + '\x01' + std::to_string(colour) + (refine ? "r" : "");
    const auto it = texts_.find(key);
    if (it != texts_.end()) return it->second;
    if (texts_.size() > 400) texts_.clear();
    Bitmap line;
    int pen = 0;
    for (char ch : t) {
        const auto g = font_.find(char(std::toupper(static_cast<unsigned char>(ch))));
        if (g == font_.end()) { pen += 4; continue; }
        // digits all as wide as the widest (the 1 is narrower: 1UP and 2UP must line up), centred in their cell
        const int cell = std::isdigit(static_cast<unsigned char>(ch)) ? digitW_ : g->second.w;
        line.put(g->second, pen + (cell - g->second.w + 1) / 2, 0);
        pen += cell + 1;
    }
    Text tx;
    if (line.w < pen) { Bitmap g(pen, 9); g.put(line, 0, 0); line = std::move(g); }
    if (line.h < 9) { Bitmap g(line.w, 9); g.put(line, 0, 0); line = std::move(g); }
    if (refine && style != 0 && px % 2 == 0) {
        Bitmap c = line;
        for (uint8_t& v : c.v) if (v == 2) v = 1;
        tx.sp = wm::pix::render(wm::pix::scale2x(c), look(2, colour));
        tx.px = px / 2;
    } else {
        wm::pix::Style st = look(2, colour);
        // the small font: one pixel of outline and of shadow, no rim (it would close the gaps between the letters)
        if (style != 0) { st.outline = 1; st.outline2 = 0; st.extrude = std::min(st.extrude, 1); st.shadowDx = st.shadowDy = std::min(st.shadowDx, 1); }
        tx.sp = wm::pix::render(line, st);
        tx.px = px;
    }
    tx.w = std::max(0, pen - 1) * px;
    tx.h = 9 * px;
    return texts_[key] = std::move(tx);
}

bool MenuGfx::drawLabel(const std::string& t, std::vector<dm::Rgb>& out, int ow, int oh, int cx, int cy, int h, int colour) {
    if (!ready_ || font_.empty() || h <= 0) return false;
    const int px = std::max(1, int(std::lround(h / 9.0)));
    const Text& tx = text(t, px, colour, true);
    wm::pix::blit(tx.sp, tx.px, out, ow, oh, cx - tx.w / 2, cy - tx.h / 2);
    return true;
}

bool MenuGfx::drawPageTitle(const std::vector<dm::Rgb>& view, int vw, int x0, int y0, int x1, int y1,
                            std::vector<dm::Rgb>& out, int ow, int oh, int cx, int cy) {
    if (!ready_ || x1 < x0 || y1 < y0 || vw <= 0) return false;
    // lores pixels of the page (2 x 2 view pixels), coverage of the white / grey faces as for the brushes
    const int lx0 = x0 / 2, ly0 = y0 / 2, lw = x1 / 2 - lx0 + 1, lh = y1 / 2 - ly0 + 1;
    Field f(lw, lh);
    for (int y = 0; y < lh; ++y)
        for (int x = 0; x < lw; ++x) {
            const size_t i = size_t((ly0 + y) * 2) * size_t(vw) + size_t((lx0 + x) * 2);
            if (i >= view.size()) continue;
            const dm::Rgb c = view[i];
            const int lo = std::min({c.r, c.g, c.b}), hi = std::max({c.r, c.g, c.b});
            if (lo >= 100 && hi - lo < 40) f.v[size_t(y) * lw + x] = std::min(1.f, float(c.r + c.g + c.b) / (3.f * 240.f));
        }
    const Bitmap b = bitmapOf(f);
    std::vector<uint8_t> key(b.v.begin(), b.v.end());
    key.push_back(uint8_t(lw)); key.push_back(uint8_t(lw >> 8)); key.push_back(uint8_t(P_));
    if (key != pageTitleKey_) {
        pageTitleKey_ = key;
        pageTitleSp_ = art(b, 1, 0, pageTitlePx_);
        pageTitleW_ = b.w; pageTitleH_ = b.h;
    }
    const int bw = pageTitleW_ * P_, bh = pageTitleH_ * P_;
    wm::pix::blit(pageTitleSp_, pageTitlePx_, out, ow, oh, cx - bw / 2, cy - bh / 2);
    return true;
}

int MenuGfx::textWidth(const std::string& t, int px) const {
    int pen = 0;
    for (char ch : t) {
        const auto it = font_.find(char(std::toupper(static_cast<unsigned char>(ch))));
        pen += it == font_.end() ? 4 : (std::isdigit(static_cast<unsigned char>(ch)) ? digitW_ : it->second.w) + 1;
    }
    return std::max(0, pen - 1) * px;
}

// ------------------------------------------------------------------------------------------------ the pages
void MenuGfx::build(int ow, int oh) {
    cacheW_ = ow; cacheH_ = oh; cacheBands_ = bands; cacheStyle_ = style;
    texts_.clear();
    values_.clear();
    P_ = std::max(2, int(std::lround(float(oh) / 280.f)));
    const float k = float(oh) / kPageH;
    const float cw = kPageW * k, cx = (float(ow) - cw) / 2;
    // the grid: lines of 2 page pixels every 32 (vertical at x % 32 < 2, horizontal at y % 32 = 28-29), across the
    // whole width from the page's own origin, in whole output pixels
    background_.assign(size_t(ow) * oh, kGridBack);
    const int bandW = int(std::floor(cx));
    const int thick = std::max(2, int(std::lround(2 * k)));
    for (int y = 0; y < oh; ++y)
        for (int x = 0; x < ow; ++x) {
            const float px = (x + 0.5f - cx) / k, py = (y + 0.5f) / k;
            const float mx = px - 32.f * std::floor(px / 32.f), my = py - 32.f * std::floor(py / 32.f);
            const bool line = mx < float(thick) / k || (my >= 28.f && my < 28.f + float(thick) / k);
            const bool band = x < bandW || x >= ow - bandW;
            dm::Rgb back = kGridBack, ln = kGridLine;
            if (band && bands == 1) {
                const float d = x < bandW ? float(x) / std::max(1, bandW) : float(ow - 1 - x) / std::max(1, bandW);
                const float q = std::floor(d * 6.f) / 5.f;             // in bands, as the rest
                back = mixc({0, 18, 56}, {0, 46, 120}, std::min(1.f, q));
                ln = mixc({0, 34, 92}, {0, 70, 160}, std::min(1.f, q));
            } else if (band && bands == 2) { back = {0, 0, 0}; ln = {0, 0, 0}; }
            background_[size_t(y) * ow + x] = line ? ln : back;
        }
    if (bands != 0 && bandW > 0) {
        // the edges of the page: a light line, a dark one on the band side
        const int lw = std::max(2, P_ / 2);
        for (int y = 0; y < oh; ++y)
            for (int s = 0; s < 2; ++s) {
                const int e = s == 0 ? bandW : ow - bandW;
                for (int d = 0; d < lw; ++d) {
                    const int xl = s == 0 ? e - 1 - d : e + d, xd = s == 0 ? e - 1 - lw - d : e + lw + d;
                    if (xl >= 0 && xl < ow) background_[size_t(y) * ow + xl] = {90, 190, 255};
                    if (xd >= 0 && xd < ow) background_[size_t(y) * ow + xd] = {0, 8, 30};
                }
            }
    }
    int px = 0;
    logoSp_ = art(logo_, 0, 0, artPx_);
    acidSp_ = art(acid_, 1, 5, px);
    {
        wm::pix::Style st = look(2, 3);
        st.outline = 1; st.extrude = 0; st.outline2 = 0; st.bevel = false; st.bands = 1;
        softSp_ = wm::pix::render(software_, st);
    }
    optSp_ = art(optTitle_, 1, 0, px);
    carSp_ = art(carTitle_, 1, 0, px);
    // REMASTERED for the bands, in the letters of the logo
    bandL_ = bandR_ = {};
    if (bandW >= 48) {
        Bitmap word;
        int pen = 0;
        for (char ch : std::string("REMASTERED")) {
            const auto it = bandLetters_.find(ch);
            if (it == bandLetters_.end()) continue;
            word.put(it->second, pen, 0);
            pen += it->second.w - 3;
        }
        int bpx = 0;
        const wm::pix::Sprite flat = art(word, 0, 0, bpx);
        // the band takes about 60% of the width of the side band; the art pixel stays whole
        bandL_ = wm::pix::rotated(flat, false);
        bandR_ = wm::pix::rotated(flat, true);
    }
}

void MenuGfx::drawBands(std::vector<dm::Rgb>& out, int ow, int oh, double seconds) const {
    if (bandL_.empty()) return;
    const float k = float(oh) / kPageH, cx = (float(ow) - kPageW * k) / 2;
    const int bandW = int(std::floor(cx));
    const int px = epx() ? P_ / 2 : P_;
    // the word takes about 60% of the width of the side band, in whole pixels of its art
    int bpx = std::max(1, bandW * 62 / 100 / std::max(1, bandL_.w));
    (void)px;
    const int hgt = bandL_.h * bpx;
    const float period = float(hgt) * 1.12f, speed = 0.55f * float(oh);
    // whole steps of the art pixel: the letters move by pixels, as on a real screen
    const int shift = int(std::fmod(seconds * speed, double(period))) / bpx * bpx;
    const int xl = (bandW - bandL_.w * bpx) / 2, xr = ow - bandW + (bandW - bandR_.w * bpx) / 2;
    for (int y = -shift; y < oh; y += int(period)) wm::pix::blit(bandL_, bpx, out, ow, oh, xl + bandL_.ox * bpx, y + bandL_.oy * bpx);
    for (int y = shift - int(period); y < oh; y += int(period)) wm::pix::blit(bandR_, bpx, out, ow, oh, xr + bandR_.ox * bpx, y + bandR_.oy * bpx);
}

MenuGfx::Page MenuGfx::recognise(const std::vector<dm::Rgb>& view, int vw, int vh, bool title) const {
    if (!ready_ || vw != kPageW || vh != kPageH || int(view.size()) < vw * vh) return Page::None;
    if (title) return Page::Title;
    auto at = [&](const std::vector<uint8_t>& mask, int bw, int bh, int px, int py) {
        int seen = 0, ok = 0;
        for (int y = 0; y < bh; y += 2)
            for (int x = 0; x < bw; x += 2) {
                if (!mask[size_t(y) * bw + x]) continue;
                const int X = px + 2 * x, Y = py + 2 * y;
                if (X >= vw || Y >= vh) continue;
                const dm::Rgb c = view[size_t(Y) * vw + X];
                ++seen;
                ok += c.r > 200 && c.g > 200 && c.b > 200;
            }
        return seen > 40 && ok * 10 >= seen * 9;
    };
    if (at(optMask_, optW_, optH_, 112, 36)) return Page::Options;
    if (at(carMask_, carW_, carH_, 0, 28)) return Page::Car;
    return Page::None;
}

void MenuGfx::drawOk(std::vector<dm::Rgb>& out, int ow, int oh, bool focused, double seconds) {
    const float k = float(oh) / kPageH, cx = (float(ow) - kPageW * k) / 2;
    const int P = P_;
    const int bw = (kOkW / 2) * P, bh = (kOkH / 2 - 4) * P;
    const int bx = int(std::lround(cx + (kOkX + kOkW / 2) * k)) - bw / 2, by = int(std::lround((kOkY + kOkH / 2) * k)) - bh / 2;
    const int u = std::max(1, P / 2);
    // shadow, body, label
    wm::pix::box(out, ow, oh, bx + 2 * u, by + 2 * u, bw, bh, u, 2, {0, 34, 100}, {0, 34, 100}, 0, {0, 0, 0}, 150);
    if (focused) {
        // pulse of the rim, in two steps (no smooth fade: pixel art)
        const bool hi = std::fmod(seconds, 0.6) < 0.3;
        wm::pix::box(out, ow, oh, bx, by, bw, bh, u, 2, {0, 150, 255}, {0, 70, 190}, 2, hi ? dm::Rgb{255, 238, 102} : dm::Rgb{255, 190, 40});
    } else
        wm::pix::box(out, ow, oh, bx, by, bw, bh, u, 2, {120, 136, 160}, {80, 92, 116}, 2, {40, 52, 74});
    const int tpx = std::max(1, P - 1);
    const Text& t = text("OK", tpx, focused ? 1 : 0);
    wm::pix::blit(t.sp, t.px, out, ow, oh, bx + (bw - t.w) / 2, by + (bh - t.h) / 2);
    if (focused) {
        // two arrows pointing at the button, moving by one pixel
        const int a = std::max(1, P / 2) * 2, step = std::fmod(seconds, 0.6) < 0.3 ? 0 : a / 2;
        const int ay = by + bh / 2;
        for (int r = -3; r <= 3; ++r) {
            const int w = (4 - std::abs(r)) * a;
            const int xl = bx - 2 * a - 4 * a - step, xr = bx + bw + 2 * a + 4 * a - w + step;
            for (int yy = ay + r * a - a / 2; yy < ay + r * a + a / 2; ++yy) {
                if (yy < 0 || yy >= oh) continue;
                for (int xx = xl; xx < xl + w; ++xx) if (xx >= 0 && xx < ow) out[size_t(yy) * ow + xx] = {255, 238, 102};
                for (int xx = xr; xx < xr + w; ++xx) if (xx >= 0 && xx < ow) out[size_t(yy) * ow + xx] = {255, 238, 102};
            }
        }
    }
}

// the pop-up of the main menu (QUIT GAME? / START ANYWAY?): its box and its two buttons YES, NO (output pixels)
struct ConfirmBox { int bx, by, bw, bh, kx[2], ky, kw, kh, ex; };
static ConfirmBox confirmBox(const MainMenu& menu, int ow, int oh) {
    const float k = float(oh) / kPageH, cx = (float(ow) - kPageW * k) / 2;
    auto X = [&](float px) { return int(std::lround(cx + px * k)); };
    auto Y = [&](float py) { return int(std::lround(py * k)); };
    ConfirmBox c{};
    c.ex = menu.confirmStart ? Y(44) : 0;                  // START RACE without enough controllers: two lines more
    c.bw = X(500) - X(140); c.bh = Y(348) - Y(212) + c.ex; c.bx = X(140); c.by = Y(212) - c.ex / 2;
    c.kw = X(260) - X(140); c.kh = Y(252) - Y(212); c.ky = c.by + Y(72) + c.ex;
    c.kx[0] = c.bx + Y(40); c.kx[1] = c.bx + c.bw - Y(40) - c.kw;
    return c;
}

int MenuGfx::confirmButtonAt(const MainMenu& menu, int ow, int oh, int x, int y) {
    if (!menu.confirmQuit && !menu.confirmStart) return -1;
    const ConfirmBox c = confirmBox(menu, ow, oh);
    for (int b = 0; b < 2; ++b)
        if (x >= c.kx[b] && x < c.kx[b] + c.kw && y >= c.ky && y < c.ky + c.kh) return b;
    return -1;
}

void MenuGfx::drawMainMenu(const MainMenu& menu, const MenuSettings& s, std::vector<dm::Rgb>& out, int ow, int oh) {
    const float k = float(oh) / kPageH, cx = (float(ow) - kPageW * k) / 2;
    auto X = [&](float px) { return int(std::lround(cx + px * k)); };
    auto Y = [&](float py) { return int(std::lround(py * k)); };
    // the font: 9 rows; 3 output pixels per font pixel at 1080 lines
    const int fpx = std::max(1, int(std::lround(float(oh) / 360.f)));
    const int capH = 9 * fpx, pitch = Y(float(MainMenu::kRowPitch));
    auto put = [&](const std::string& t, int x, int y, int px, int colour) {
        const Text& tx = text(t, px, colour);
        wm::pix::blit(tx.sp, tx.px, out, ow, oh, x, y);
        return tx.w;
    };
    // layout: START RACE and QUIT GAME larger, centred, a few pixels apart from the settings; the settings with the
    // label on the left and the value aligned on the right (no arrows)
    const std::vector<MainMenu::Row> rows = menu.rows(s);
    const int bpx = std::max(fpx + 1, int(std::lround(float(oh) / 280.f)));
    constexpr int kBigPitch = 26, kGap = 6;
    // the block of the settings, narrower than the page: labels from x 64, values ending at x 576 (page pixels)
    constexpr int kLeft = 64, kRight = 576;
    const int left = X(float(kLeft)), right = X(float(kRight));
    int labelW = 0;
    for (size_t i = 1; i + 1 < rows.size(); ++i) labelW = std::max(labelW, textWidth(rows[i].label, fpx));
    const int valueX0 = left + labelW + 8 * fpx;            // values never start before this
    for (size_t i = 0; i < rows.size(); ++i) {
        const MainMenu::Row& r = rows[i];
        const bool big = i == 0 || i + 1 == rows.size();
        const int colour = !r.on ? 2 : r.focused ? 1 : 0;
        if (big) {
            const float top = i == 0 ? float(MainMenu::kRowY - 4)
                                     : float(MainMenu::kRowY - 4 + kBigPitch + kGap + int(rows.size() - 2) * MainMenu::kRowPitch + kGap);
            const int rowTop = Y(top), h = Y(top + kBigPitch) - rowTop;
            const Text& tx = text(r.label, bpx, colour);
            const int x = X(320) - tx.w / 2, y = rowTop + (h - tx.h) / 2 - bpx / 2;
            if (r.focused) {
                const dm::Rgb rim = style == 2 ? dm::Rgb{255, 255, 255} : dm::Rgb{120, 200, 255};
                const int bw = std::max(tx.w + 24 * bpx, X(300) - X(0));
                wm::pix::box(out, ow, oh, X(320) - bw / 2, rowTop, bw, h, fpx, 2, {0, 92, 200}, {0, 56, 156}, 1, rim, 235);
            }
            wm::pix::blit(tx.sp, tx.px, out, ow, oh, x, y);
            continue;
        }
        const int rowTop = Y(float(MainMenu::kRowY - 4 + kBigPitch + kGap + int(i - 1) * MainMenu::kRowPitch));
        const int y = rowTop + (pitch - capH) / 2 - fpx;
        if (r.focused) {
            const dm::Rgb rim = style == 2 ? dm::Rgb{255, 255, 255} : dm::Rgb{120, 200, 255};
            wm::pix::box(out, ow, oh, left - 12 * fpx, rowTop - fpx, right - left + 24 * fpx, pitch, fpx, 1, {0, 92, 200}, {0, 56, 156}, 1, rim, 235);
        }
        put(r.label, left, y, fpx, colour);
        if (r.action) continue;
        const int room = right - valueX0;
        if (r.level >= 0) {
            // volume: ten segments and the value, on the pixel grid, ending at the right edge
            const int sw = 6 * fpx, gap = 2 * fpx;
            const std::string pc = std::to_string(r.level) + "%";
            const int pw = textWidth("100%", fpx);
            const int vx = right - pw - 3 * fpx - 10 * (sw + gap) + gap;
            for (int seg = 0; seg < 10; ++seg) {
                const bool lit = seg < r.level / 10;
                const dm::Rgb top = !r.on ? dm::Rgb{110, 140, 190} : lit ? (r.focused ? dm::Rgb{255, 242, 120} : dm::Rgb{255, 255, 255}) : dm::Rgb{0, 40, 110};
                const dm::Rgb bot = !r.on ? dm::Rgb{90, 120, 170} : lit ? (r.focused ? dm::Rgb{255, 150, 0} : dm::Rgb{196, 210, 236}) : dm::Rgb{0, 28, 80};
                wm::pix::box(out, ow, oh, vx + seg * (sw + gap) + fpx, y + 2 * fpx, sw, capH - fpx, fpx, 0, {0, 34, 100}, {0, 34, 100}, 0, {0, 0, 0}, 150);
                wm::pix::box(out, ow, oh, vx + seg * (sw + gap), y + fpx, sw, capH - fpx, fpx, 0, top, bot, 1, {0, 0, 0});
            }
            put(pc, right - textWidth(pc, fpx), y, fpx, colour);
            continue;
        }
        const int vw = textWidth(r.value, fpx);
        if (vw <= room) { put(r.value, right - vw, y, fpx, colour); continue; }
        // too long for its room (a long controller name): the text scrolls by whole pixels inside the room,
        // with a pause at each end
        const int over = vw - room, speed = 30 * fpx;                       // output pixels per second
        const double run = double(over) / speed, pause = 1.2, cycle = 2 * (run + pause);
        double t = std::fmod(seconds_, cycle), off;
        if (t < pause) off = 0;
        else if (t < pause + run) off = (t - pause) * speed;
        else if (t < 2 * pause + run) off = over;
        else off = over - (t - 2 * pause - run) * speed;
        const int shift = int(off) / fpx * fpx;
        const Text& tx = text(r.value, fpx, colour);
        wm::pix::blit(tx.sp, tx.px, out, ow, oh, valueX0 - shift, y, 256, valueX0, right + fpx);
    }
    if (const std::string msg = menu.message(s); !msg.empty() && menu.messageShown()) {
        std::string n = msg;
        for (auto& ch : n) ch = char(std::toupper(static_cast<unsigned char>(ch)));
        const int spx = std::max(1, fpx - 1), room = X(440) - X(64);
        std::vector<std::string> lines(1);
        for (size_t p = 0; p < n.size();) {
            size_t q = n.find(' ', p);
            if (q == std::string::npos) q = n.size();
            const std::string word = n.substr(p, q - p);
            const std::string tryLine = lines.back().empty() ? word : lines.back() + " " + word;
            if (textWidth(tryLine, spx) > room && !lines.back().empty()) lines.push_back(word);
            else lines.back() = tryLine;
            p = q + 1;
        }
        // (a refused START RACE: the warning flashes in white and yellow)
        const int colour = menu.messageFlashing() && std::fmod(menu.now - menu.refusedAt, 0.48) < 0.24 ? 0 : 1;
        for (size_t l = 0; l < lines.size() && l < 2; ++l) put(lines[l], X(64), Y(502) + int(l) * 12 * spx, spx, colour);
    }
    if (menu.confirmQuit || menu.confirmStart) {
        dm::OptionsPanel::darken(out);
        const int u = fpx;
        const ConfirmBox cb = confirmBox(menu, ow, oh);
        const int ex = cb.ex, bw = cb.bw, bh = cb.bh, bx = cb.bx, by = cb.by;
        wm::pix::box(out, ow, oh, bx + 3 * u, by + 3 * u, bw, bh, u, 3, {0, 0, 0}, {0, 0, 0}, 0, {0, 0, 0}, 140);
        wm::pix::box(out, ow, oh, bx, by, bw, bh, u, 3, {0, 60, 160}, {0, 30, 100}, 2, {255, 255, 255});
        const int qpx = std::max(1, int(std::lround(float(oh) / 280.f)));
        if (menu.confirmStart) {
            const int spx = std::max(1, u - 1);
            const char* const warn[2] = {"NOT ENOUGH CONTROLLERS:", "SOME CARS CANNOT BE DRIVEN"};
            for (int l = 0; l < 2; ++l) {
                const Text& t = text(warn[l], spx, 1);
                wm::pix::blit(t.sp, t.px, out, ow, oh, bx + (bw - t.w) / 2, by + Y(14) + l * Y(20));
            }
        }
        const Text& q = text(menu.confirmStart ? "START ANYWAY?" : "QUIT GAME?", qpx, 0, true);
        wm::pix::blit(q.sp, q.px, out, ow, oh, bx + (bw - q.w) / 2, by + Y(22) + ex);
        const int kw = cb.kw, kh = cb.kh, ky = cb.ky;
        const int kx[2] = {cb.kx[0], cb.kx[1]};
        const char* const label[2] = {"YES", "NO"};
        for (int b = 0; b < 2; ++b) {
            const bool on = (b == 0) == menu.quitYes;
            wm::pix::box(out, ow, oh, kx[b], ky, kw, kh, u, 2, on ? dm::Rgb{0, 120, 230} : dm::Rgb{0, 50, 140}, on ? dm::Rgb{0, 64, 176} : dm::Rgb{0, 30, 100}, 1,
                     on ? dm::Rgb{255, 238, 102} : dm::Rgb{110, 150, 210});
            const Text& t = text(label[b], u, on ? 1 : 0);
            wm::pix::blit(t.sp, t.px, out, ow, oh, kx[b] + (kw - t.w) / 2, ky + (kh - t.h) / 2);
        }
    }
}

void MenuGfx::drawOptions(const std::vector<dm::Rgb>& view, std::vector<dm::Rgb>& out, int ow, int oh, double seconds) {
    const float k = float(oh) / kPageH, cx = (float(ow) - kPageW * k) / 2;
    auto X = [&](float px) { return int(std::lround(cx + px * k)); };
    auto Y = [&](float py) { return int(std::lround(py * k)); };
    auto at = [&](int x, int y) { return view[size_t(y) * kPageW + x]; };
    // the title, centred where the game has it
    {
        const int bw = optTitle_.w * P_, bh = optTitle_.h * P_;
        wm::pix::blit(optSp_, artPx_, out, ow, oh, X(112 + optTitle_.w) - bw / 2, Y(36 + optTitle_.h) - bh / 2);
    }
    // the row in focus: the game draws a dark box behind its label
    int counts[4], focus = -1;
    for (int r = 0; r < 4; ++r) {
        counts[r] = 0;
        for (int y = kOptRowY[r] - 14; y < kOptRowY[r] + 30; ++y)
            for (int x = 30; x < 280; ++x) counts[r] += same(at(x, y), kGridShadow);
    }
    {
        int a = 0;
        for (int r = 1; r < 4; ++r) if (counts[r] > counts[a]) a = r;
        int second = -1;
        for (int r = 0; r < 4; ++r) if (r != a && counts[r] > second) second = counts[r];
        if (counts[a] - second > 1200) focus = a;
    }
    static const char* const labels[4] = {"COMPUTER TEAM", "DIFFICULTY", "GAME MODE", "LAPS"};
    const int lpx = P_;
    for (int r = 0; r < 4; ++r) {
        const int faceY = Y(float(kOptRowY[r] + 4)), mid = faceY + 9 * lpx / 2;
        if (r == focus) {
            const int u = std::max(1, P_ / 2);
            const dm::Rgb rim = style == 2 ? dm::Rgb{255, 255, 255} : dm::Rgb{120, 200, 255};
            wm::pix::box(out, ow, oh, X(24), mid - 9 * lpx, X(616) - X(24), 18 * lpx, u, 2, {0, 92, 200}, {0, 56, 156}, 2, rim, 220);
        }
        const Text& t = text(labels[r], lpx, r == focus ? 1 : 0, true);
        wm::pix::blit(t.sp, t.px, out, ow, oh, X(kOptLabelR) - t.w, faceY);
    }
    // the values: the pixels the game shows (its brushes), drawn again as pixel art in our style
    for (int r = 0; r < 4; ++r) {
        Bitmap b(kPageW / 2, (kOptValY1[r] - kOptValY0[r]) / 2);
        int yellow = 0, white = 0;
        for (int y = 0; y < b.h; ++y)
            for (int x = kOptValX0[r] / 2; x < kPageW / 2; ++x) {
                const dm::Rgb c = at(2 * x, kOptValY0[r] + 2 * y);
                if (gridColour(c) || std::max({c.r, c.g, c.b}) < 90) continue;
                const int lo = std::min({c.r, c.g, c.b});
                if (lo >= 150) { b(x, y) = 1; ++white; }
                else if (c.r >= 150 && c.g >= 100 && c.b < 90) { b(x, y) = 1; ++yellow; }
            }
        int x0, y0, x1, y1;
        b.bounds(x0, y0, x1, y1);
        if (x1 <= x0) continue;
        Bitmap c(x1 - x0, y1 - y0);
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) c(x - x0, y - y0) = b(x, y);
        const int colour = yellow >= white ? 4 : 0;
        const uint64_t key = hashOf(c, colour * 16 + style);
        auto it = values_.find(key);
        if (it == values_.end()) {
            if (values_.size() > 64) values_.clear();
            int px = 0;
            it = values_.emplace(key, art(c, 3, colour, px)).first;
        }
        const int ccx = X(float(2 * x0 + (x1 - x0))), ccy = Y(float(kOptValY0[r] + 2 * y0 + (y1 - y0)));
        wm::pix::blit(it->second, artPx_, out, ow, oh, ccx - c.w * P_ / 2, ccy - c.h * P_ / 2);
    }
    // OK: in focus when the game animates its arrows (white and light blue pixels on the button)
    int lit = 0;
    for (int y = kOkY - 8; y < kOkY + kOkH + 8; ++y)
        for (int x = kOkX - 8; x < kOkX + kOkW + 8; ++x) {
            const dm::Rgb c = at(x, y);
            lit += same(c, {255, 255, 255}) || same(c, {0, 170, 255});
        }
    drawOk(out, ow, oh, lit > 100, seconds);
}

void MenuGfx::drawCars(const std::vector<dm::Rgb>& view, std::vector<dm::Rgb>& out, int ow, int oh, double seconds) {
    const float k = float(oh) / kPageH, cx = (float(ow) - kPageW * k) / 2;
    auto X = [&](float px) { return int(std::lround(cx + px * k)); };
    auto Y = [&](float py) { return int(std::lround(py * k)); };
    auto at = [&](int x, int y) { return view[size_t(y) * kPageW + x]; };
    const int P = P_, u = std::max(1, P / 2);
    {
        const int bw = carTitle_.w * P, bh = carTitle_.h * P;
        wm::pix::blit(carSp_, artPx_, out, ow, oh, X(float(carTitle_.w)) - bw / 2, Y(28 + float(carTitle_.h)) - bh / 2);
    }
    // the car in focus: the game draws a white frame around it
    int focus = -1;
    for (int i = 0; i < 4; ++i) {
        int w = 0;
        for (int x = kThumbX; x < kThumbX + kThumbW; ++x) w += same(at(x, kThumbY + i * kThumbStep), {255, 255, 255});
        if (w >= 70) focus = i;
    }
    // the large frame shows a car when the game shows one (not black inside)
    int dark = 0, seen = 0;
    for (int y = kBigY + 8; y < kBigY + kBigH - 8; y += 4)
        for (int x = kBigX + 8; x < kBigX + kBigW - 8; x += 4) { ++seen; const dm::Rgb c = at(x, y); dark += c.r < 16 && c.g < 16 && c.b < 16; }
    const bool bigOn = dark * 10 < seen * 7;
    if (focus >= 0 && focus != carShown_) { carShown_ = focus; carSince_ = seconds; }
    if (!bigOn && focus < 0) carShown_ = -1;
    int type[4];                                             // the kind of car in each frame (the players change it)
    for (int i = 0; i < 4; ++i) type[i] = std::clamp(carType[i], 0, 3);
    auto paint = [&](int i) {
        dm::Rgb p = kCarPaint[i];
        MenuArt::paintOf(view, kPageW, kPageH, kThumbX + 6, kThumbY + i * kThumbStep + 4, kThumbW - 12, kThumbH - 8, p);
        return p;
    };
    // the lines from the cars to the large frame (the one of the car in focus in yellow), lores pixels
    for (int i = 0; i < 4; ++i) {
        Bitmap ln(160, 240);
        const int* L = kLines[i];
        for (int s = 0; s + 3 < 8 && L[s + 2] >= 0; s += 2) {
            const int xa = L[s], ya = L[s + 1], xb = L[s + 2], yb = L[s + 3];
            const int n = std::max(std::abs(xb - xa), std::abs(yb - ya));
            for (int t = 0; t <= n; ++t) {
                const int x = xa + (xb - xa) * t / std::max(1, n), y = ya + (yb - ya) * t / std::max(1, n);
                for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx) if (x + dx < ln.w && y + dy < ln.h) ln(x + dx, y + dy) = 1;
            }
            if (s + 4 >= 8) break;
        }
        wm::pix::Style st;
        const bool on = i == carShown_;
        st.faceTop = st.faceBottom = on ? dm::Rgb{255, 230, 90} : dm::Rgb{255, 255, 255};
        st.bands = 1; st.outline = 0; st.shadowDx = st.shadowDy = 2; st.shadowColor = {0, 34, 100}; st.shadowAlpha = 150;
        const wm::pix::Sprite sp = wm::pix::render(ln, st);
        wm::pix::blit(sp, P, out, ow, oh, X(0), Y(0));
    }
    // the four frames and their cars (our sheets, frame 408 as the game's icons)
    const int spx = std::max(1, P / 4);                       // sheet pixels are a quarter of a lores pixel
    for (int i = 0; i < 4; ++i) {
        const int fx = X(kThumbX), fy = Y(float(kThumbY + i * kThumbStep));
        const int fw = (kThumbW / 2) * P, fh = (kThumbH / 2) * P;
        const bool on = i == focus;
        wm::pix::box(out, ow, oh, fx + 3 * u, fy + 3 * u, fw, fh, u, 2, {0, 34, 100}, {0, 34, 100}, 0, {0, 0, 0}, 140);
        wm::pix::box(out, ow, oh, fx, fy, fw, fh, u, 2, on ? dm::Rgb{0, 120, 230} : dm::Rgb{0, 82, 180}, on ? dm::Rgb{0, 70, 180} : dm::Rgb{0, 50, 140}, on ? 2 : 1,
                 on ? dm::Rgb{255, 238, 102} : dm::Rgb{90, 170, 250});
        {
            // the game's own icon, its lores pixels as blocks, whole (0.9.0: nothing cut out; the colours of the
            // grid behind it are in the cars too, the blue pick-up most of all: cutting them made holes)
            const int ly0 = (kThumbY + i * kThumbStep) / 2, lx0 = kThumbX / 2;
            for (int ly = ly0 + 1; ly < ly0 + kThumbH / 2 - 1; ++ly)
                for (int lx = lx0 + 1; lx < lx0 + kThumbW / 2 - 1; ++lx) {
                    const dm::Rgb c = at(2 * lx, 2 * ly);
                    for (int yy = fy + (ly - ly0) * P; yy < fy + (ly - ly0 + 1) * P; ++yy)
                        for (int xx = fx + (lx - lx0) * P; xx < fx + (lx - lx0 + 1) * P; ++xx)
                            if (xx >= 0 && yy >= 0 && xx < ow && yy < oh) out[size_t(yy) * ow + xx] = c;
                }
        }
    }
    // the large frame
    {
        const int fx = X(kBigX), fy = Y(kBigY), fw = (kBigW / 2) * P, fh = (kBigH / 2) * P;
        wm::pix::box(out, ow, oh, fx + 3 * u, fy + 3 * u, fw, fh, u, 3, {0, 34, 100}, {0, 34, 100}, 0, {0, 0, 0}, 140);
        // inside black, as the game has it until a car is shown (the AGA original: the large frame is empty and black
        // when SELECT CAR is entered; request of the user, 2026-11-30)
        wm::pix::box(out, ow, oh, fx, fy, fw, fh, u, 3, {0, 0, 0}, {0, 0, 0}, 2, {255, 255, 255});
        const int car = carShown_ >= 0 ? carShown_ : -1;
        static const char* const names[4] = {"PORSCHE", "CAMARO", "PICK-UP", "BUGGY"};
        const int kind = car >= 0 ? type[car] : 0;
        // (REMASTERED: before a car is chosen the game may still show the last picture: nothing of it is shown)
        if (bigOn) {
            // the game's own picture (it draws it in by itself), lores pixels as blocks, whole with its light blue
            // background (0.9.0, request of the user: cutting the background out made holes, the glass of the cars
            // is the same light blue)
            const int lx0 = kBigX / 2, ly0 = kBigY / 2;
            for (int ly = ly0 + 1; ly < ly0 + kBigH / 2 - 1; ++ly)
                for (int lx = lx0 + 1; lx < lx0 + kBigW / 2 - 1; ++lx) {
                    const dm::Rgb c = at(2 * lx, 2 * ly);
                    for (int yy = fy + (ly - ly0) * P; yy < fy + (ly - ly0 + 1) * P; ++yy)
                        for (int xx = fx + (lx - lx0) * P; xx < fx + (lx - lx0 + 1) * P; ++xx)
                            if (xx >= 0 && yy >= 0 && xx < ow && yy < oh) out[size_t(yy) * ow + xx] = c;
                }
            if (car >= 0) {
                const Text& tx = text(names[kind], std::max(1, P - 1), 0);
                wm::pix::blit(tx.sp, tx.px, out, ow, oh, fx + fw - tx.w - 6 * u, fy + fh - tx.h - 5 * u);
            }
        }
    }
    // OK
    int lit = 0;
    for (int y = kOkY - 8; y < kOkY + kOkH + 8; ++y)
        for (int x = kOkX - 8; x < kOkX + kOkW + 8; ++x) {
            const dm::Rgb c = at(x, y);
            lit += same(c, {255, 255, 255}) || same(c, {0, 170, 255});
        }
    drawOk(out, ow, oh, lit > 100, seconds);
}

void MenuGfx::compose(Page p, const std::vector<dm::Rgb>& view, int vw, int vh, const MainMenu& menu, const MenuSettings& s,
                      std::vector<dm::Rgb>& out, int ow, int oh, double seconds) {
    if (!ready_ || p == Page::None) return;
    if (ow != cacheW_ || oh != cacheH_ || bands != cacheBands_ || style != cacheStyle_) build(ow, oh);
    if (p != lastPage_) carShown_ = -1;
    lastPage_ = p;
    seconds_ = seconds;
    out = background_;
    const float k = float(oh) / kPageH, cx = (float(ow) - kPageW * k) / 2;
    auto X = [&](float px) { return int(std::lround(cx + px * k)); };
    auto Y = [&](float py) { return int(std::lround(py * k)); };
    (void)vw; (void)vh;
    switch (p) {
        case Page::Title: {
            // logo centred where the game has it (8, 36, 311 x 55 lores)
            const int bw = logo_.w * P_, bh = logo_.h * P_;
            wm::pix::blit(logoSp_, artPx_, out, ow, oh, X(8 + float(logo_.w)) - bw / 2, Y(36 + float(logo_.h)) - bh / 2);
            const int aw = acid_.w * P_, ah = acid_.h * P_;
            const int ax = X(448 + float(acid_.w)) - aw / 2, ay = Y(476 + float(acid_.h)) - ah / 2;
            wm::pix::blit(acidSp_, artPx_, out, ow, oh, ax, ay);
            wm::pix::blit(softSp_, P_, out, ow, oh, ax, ay);
            drawBands(out, ow, oh, seconds);          // before the menu: the pop-up darkens them too
            drawMainMenu(menu, s, out, ow, oh);
            break;
        }
        case Page::Options:
            drawOptions(view, out, ow, oh, seconds);
            drawBands(out, ow, oh, seconds);
            break;
        case Page::Car:
            drawCars(view, out, ow, oh, seconds);            // the game's own pictures of the cars
            drawBands(out, ow, oh, seconds);
            break;
        default: break;
    }
}

// ---- the mouse (0.9.0) ----
int MenuGfx::mainRowAt(const MainMenu& menu, const MenuSettings& s, int ow, int oh, int x, int y) const {
    const float k = float(oh) / kPageH, cx = (float(ow) - kPageW * k) / 2;
    auto X = [&](float px) { return int(std::lround(cx + px * k)); };
    auto Y = [&](float py) { return int(std::lround(py * k)); };
    const int fpx = std::max(1, int(std::lround(float(oh) / 360.f)));
    const int pitch = Y(float(MainMenu::kRowPitch));
    constexpr int kBigPitch = 26, kGap = 6, kLeft = 64, kRight = 576;
    const size_t n = menu.rows(s).size();
    for (size_t i = 0; i < n; ++i) {
        const bool big = i == 0 || i + 1 == n;
        int top, h, x0, x1;
        if (big) {
            const float t = i == 0 ? float(MainMenu::kRowY - 4)
                                   : float(MainMenu::kRowY - 4 + kBigPitch + kGap + int(n - 2) * MainMenu::kRowPitch + kGap);
            top = Y(t); h = Y(t + kBigPitch) - top;
            const int bw = X(300) - X(0);
            x0 = X(320) - bw / 2; x1 = x0 + bw;
        } else {
            top = Y(float(MainMenu::kRowY - 4 + kBigPitch + kGap + int(i - 1) * MainMenu::kRowPitch)) - fpx; h = pitch;
            x0 = X(float(kLeft)) - 12 * fpx; x1 = X(float(kRight)) + 12 * fpx;
        }
        if (x >= x0 && x < x1 && y >= top && y < top + h) return int(i);
    }
    return -1;
}

int MenuGfx::pageItemAt(Page p, int ow, int oh, int x, int y) {
    const float k = float(oh) / kPageH, cx = (float(ow) - kPageW * k) / 2;
    const float px = (float(x) - cx) / k, py = float(y) / k;             // page pixels
    if (px >= kOkX - 8 && px < kOkX + kOkW + 8 && py >= kOkY - 4 && py < kOkY + kOkH + 4) return 4;
    if (p == Page::Car) {
        for (int i = 0; i < 4; ++i)
            if (px >= kThumbX && px < kThumbX + kThumbW && py >= kThumbY + i * kThumbStep && py < kThumbY + i * kThumbStep + kThumbH) return i;
    } else if (p == Page::Options) {
        for (int r = 0; r < 4; ++r)
            if (px >= 24 && px < 616 && py >= kOptRowY[r] - 14 && py < kOptRowY[r] + 30) return r;
    }
    return -1;
}

int MenuGfx::pageFocus(Page p, const std::vector<dm::Rgb>& view) {
    if (view.size() < size_t(kPageW) * kPageH) return -1;
    auto at = [&](int x, int y) { return view[size_t(y) * kPageW + x]; };
    int lit = 0;
    for (int y = kOkY - 8; y < kOkY + kOkH + 8; ++y)
        for (int x = kOkX - 8; x < kOkX + kOkW + 8; ++x) { const dm::Rgb c = at(x, y); lit += same(c, {255, 255, 255}) || same(c, {0, 170, 255}); }
    if (lit > 100) return 4;
    if (p == Page::Car) {
        for (int i = 0; i < 4; ++i) {
            int w = 0;
            for (int x = kThumbX; x < kThumbX + kThumbW; ++x) w += same(at(x, kThumbY + i * kThumbStep), {255, 255, 255});
            if (w >= 70) return i;
        }
    } else if (p == Page::Options) {
        int counts[4];
        for (int r = 0; r < 4; ++r) {
            counts[r] = 0;
            for (int y = kOptRowY[r] - 14; y < kOptRowY[r] + 30; ++y)
                for (int x = 30; x < 280; ++x) counts[r] += same(at(x, y), kGridShadow);
        }
        int a = 0;
        for (int r = 1; r < 4; ++r) if (counts[r] > counts[a]) a = r;
        int second = -1;
        for (int r = 0; r < 4; ++r) if (r != a && counts[r] > second) second = counts[r];
        if (counts[a] - second > 1200) return a;
    }
    return -1;
}

void MenuGfx::drawPointer(std::vector<dm::Rgb>& out, int ow, int oh, int x, int y) {
    static const char* kArrow[] = {"X.........", "XX........", "XWX.......", "XWWX......", "XWWWX.....", "XWWWWX....", "XWWWWWX...",
                                   "XWWWWWWX..", "XWWWWWWWX.", "XWWWWXXXXX", "XWWXWX....", "XWX.XWX...", "XX..XWX...", "X....XWX..", ".....XWX..", "......X..."};
    const int ps = std::max(1, int(2 * oh / 572.0));               // as Ultimate (2 pixels at 572 lines)
    for (int j = 0; j < 16; ++j)
        for (int i = 0; i < 10; ++i) {
            const char c = kArrow[j][i];
            if (c == '.') continue;
            const dm::Rgb col = c == 'X' ? dm::Rgb{0, 0, 0} : dm::Rgb{255, 255, 255};
            for (int yy = y + j * ps; yy < y + (j + 1) * ps; ++yy)
                for (int xx = x + i * ps; xx < x + (i + 1) * ps; ++xx)
                    if (xx >= 0 && yy >= 0 && xx < ow && yy < oh) out[size_t(yy) * ow + xx] = col;
        }
}

} // namespace sk

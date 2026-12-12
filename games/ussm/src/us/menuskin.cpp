// SPDX-License-Identifier: GPL-3.0-or-later
#include "us/pool.h"
#include "us/menuskin.h"
#include "us/carart.h"
#include "us/menucars.h"
#include "us/remaster.h"
#include "us/tvblend.h"
#include "us/game.h"
#include "us/files.h"
#include "us/wallpaper.h"
#include "build/trackpool.h"
#include "ui/topaz.h"
#include "ui/font8.h"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <thread>

namespace us {

namespace {

constexpr int kMenuX = 130, kMenuY = 18;             // top left corner of the menus in the framebuffer
constexpr int kPongX = kMenuX, kPongW = 608;         // the pong under the menus: framebuffer pixels and lines
constexpr int kPongY = 96, kPongLines = 182;
constexpr int kRefW = 1016, kRefH = 572;             // the reference picture: 1 unit = 1 hires pixel = half a line
constexpr int kPongRefW = kPongW, kPongRefH = kPongLines * 2;

// the place of the pong under the menus (2026-11-29): the area under the menu panel as before (the side bands start
// right under the panel), the pong a little smaller inside it, with a recessed frame of 4 rings on its top and sides
// (the bottom is the edge of the screen) and a gap of 2 rings between the frame and the bands
struct PongBox {
    int areaY = 0, areaH = 0;                        // the area under the panel (the bands: its rows)
    int x0 = 0, y0 = 0, w = 0, h = 0;                // the pong (its picture, or the README page)
    int ring = 1, frame = 4, gap = 2;                // pixels
    int bandW = 0;                                   // width of each side band
    double u = 1;                                    // output pixels a hires pixel of the pong (half a line)
};
PongBox pongBox(int W, int H) {
    PongBox b;
    const double u = H / double(kRefH);
    b.areaH = int(std::lround(kPongRefH * u)); b.areaY = H - b.areaH;
    b.ring = std::max(1, int(u)); b.frame = 4 * b.ring; b.gap = 2 * b.ring;
    b.h = b.areaH - b.frame; b.u = b.h / double(kPongRefH);
    b.w = int(std::lround(kPongRefW * b.u));
    b.x0 = (W - b.w) / 2; b.y0 = H - b.h;
    b.bandW = b.x0 - b.frame - b.gap;
    return b;
}
constexpr uint32_t kPtrX = 0x23328E, kPtrY = 0x233290, kLibX = 0x2331A6, kLibY = 0x2331A8, kShown = 0x23319E;
constexpr int kTrkW = wm::kTrackW, kTrkH = wm::kTrackH;
constexpr size_t kTrkPlane = wm::kTrackPlane, kTrkStride = wm::kTrackStride;

// the themes: "Amiga" (0.5.1, the default: the colours of the original menus, $CAA with $555 text and white/black
// bevels, a few shades more) and "Carbon" (0.4.2-0.5.0: dark)
struct Theme {
    dm::Rgb tint, panel, line, btn, sel, label;
    dm::Rgb txt0, txt1, stxt0, stxt1;
    dm::Rgb title0, title1, sub0, sub1;
    double txtShK;                                   // the shadow of the button texts: the button's colour times this
    dm::Rgb titleSh;                                 // the shadow of the title texts
    dm::Rgb edit, editSel, editOn, editTxt0, editTxt1;   // text fields (SETUP PLAYERS): back, hovered, written in; text
    dm::Rgb hole;                                    // an empty thumbnail
};
constexpr Theme kCarbon{
    {16, 16, 18}, {22, 22, 26}, {255, 200, 0}, {58, 60, 66}, {255, 196, 0}, {40, 41, 46},
    {235, 235, 235}, {180, 180, 185}, {30, 24, 0}, {60, 45, 0},
    {255, 255, 255}, {170, 170, 175}, {255, 220, 80}, {255, 180, 0},
    0.45, {0, 0, 0},
    {26, 34, 52}, {40, 52, 78}, {12, 22, 40}, {150, 200, 255}, {100, 150, 220},
    {8, 8, 10}};
constexpr Theme kAmiga{
    {0x6E, 0x58, 0x58}, {0xB4, 0x94, 0x94}, {0xFF, 0xFF, 0xFF}, {0xCC, 0xAA, 0xAA}, {0xF4, 0xE6, 0xE0}, {0xBB, 0x99, 0x99},
    {0x55, 0x55, 0x55}, {0x44, 0x40, 0x40}, {0x22, 0x22, 0x22}, {0x44, 0x33, 0x33},
    {0xFF, 0xFF, 0xFF}, {0xE0, 0xD7, 0xD3}, {0xFF, 0xFF, 0xFF}, {0xDE, 0xB0, 0xA3},
    1.16, {0x40, 0x30, 0x30},
    {0xE8, 0xDC, 0xD6}, {0xF6, 0xEE, 0xEA}, {0xFF, 0xFF, 0xFF}, {0x44, 0x44, 0x44}, {0x55, 0x48, 0x48},
    {0x55, 0x44, 0x44}};
const Theme* gTheme = &kAmiga;
inline const Theme& T() { return *gTheme; }

inline dm::Rgb mixc(dm::Rgb a, dm::Rgb b, double k) {
    return dm::Rgb{uint8_t(a.r + (b.r - a.r) * k), uint8_t(a.g + (b.g - a.g) * k), uint8_t(a.b + (b.b - a.b) * k)};
}
inline dm::Rgb scalec(dm::Rgb a, double k) {
    return dm::Rgb{uint8_t(std::clamp(a.r * k, 0.0, 255.0)), uint8_t(std::clamp(a.g * k, 0.0, 255.0)), uint8_t(std::clamp(a.b * k, 0.0, 255.0))};
}
inline dm::Rgb rgbc(uint32_t c) { return dm::Rgb{uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)}; }

void parallelRows(int n, const std::function<void(int, int)>& f) { RowPool::instance().run(n, f); }   // us/pool.h

struct Canvas {
    std::vector<dm::Rgb>& px; int W, H;
    void put(int x, int y, dm::Rgb c) { if (x >= 0 && y >= 0 && x < W && y < H) px[size_t(y) * W + x] = c; }
    void rect(int x, int y, int w, int h, dm::Rgb c) {
        for (int yy = std::max(0, y); yy < std::min(H, y + h); ++yy)
            for (int xx = std::max(0, x); xx < std::min(W, x + w); ++xx) px[size_t(yy) * W + xx] = c;
    }
    void blend(int x, int y, int w, int h, dm::Rgb c, double k) {
        for (int yy = std::max(0, y); yy < std::min(H, y + h); ++yy)
            for (int xx = std::max(0, x); xx < std::min(W, x + w); ++xx) { auto& p = px[size_t(yy) * W + xx]; p = mixc(p, c, k); }
    }
    // a button: vertical shade, light top and left edges, dark bottom and right, corners cut
    void button(int x, int y, int w, int h, dm::Rgb base, int e, bool pressed = false) {
        // pressed (0.4.4 feedback: a state of its own while the button is held): darker, the gradient upside down and
        // the bevel inverted (lit edges bottom and right), as a key pushed in
        if (pressed) base = scalec(base, 0.78);
        for (int yy = 0; yy < h; ++yy) rect(x, y + yy, w, 1, scalec(base, pressed ? 0.82 + 0.3 * yy / std::max(1, h - 1) : 1.12 - 0.3 * yy / std::max(1, h - 1)));
        rect(x, y, w, e, scalec(base, pressed ? 0.45 : 1.3)); rect(x, y + h - e, w, e, scalec(base, pressed ? 1.25 : 0.5));
        rect(x, y, e, h, scalec(base, pressed ? 0.5 : 1.2)); rect(x + w - e, y, e, h, scalec(base, pressed ? 1.15 : 0.55));
    }
};

// the font of the remastered menus: font8 with the strokes two units wide, 8 units a character, s pixels a unit
int textW(const std::string& t, int s) { return (int(t.size()) * 8 + 1) * s; }
int textW(const std::string& t, double u) { return int(std::ceil((int(t.size()) * 8 + 1) * u)); }
// a unit that need not be whole (u pixels a unit): every unit of the glyph grid from floor(a u) to floor((a + 1) u),
// the same as before for a whole u
void text(Canvas& c, const std::string& t, int x, int y, double u, dm::Rgb top, dm::Rgb bot, dm::Rgb shadow) {
    const int sh = std::max(1, int(std::lround(u)));                // the shadow: one unit down and right
    auto at = [&](int a) { return int(std::floor(a * u + 1e-9)); };
    for (int pass = 0; pass < 2; ++pass)
        for (size_t i = 0; i < t.size(); ++i) {
            const int ch = static_cast<unsigned char>(t[i]);
            if (ch <= 32 || ch > 127) continue;
            for (int gy = 0; gy < 8; ++gy) {
                const uint8_t g0 = wm::kFont8[ch - 32][gy];
                const uint16_t g = uint16_t(g0 << 1 | g0);        // bold: each row ORed with itself one unit right
                const dm::Rgb col = pass ? mixc(top, bot, gy / 7.0) : shadow;
                for (int gx = 0; gx < 9; ++gx) {
                    if (!(g >> (8 - gx) & 1)) continue;
                    const int a = int(i) * 8 + gx;
                    const int x0 = x + at(a) + (pass ? 0 : sh), y0 = y + at(gy) + (pass ? 0 : sh);
                    c.rect(x0, y0, at(a + 1) - at(a), at(gy + 1) - at(gy), col);
                }
            }
        }
}
void text(Canvas& c, const std::string& t, int x, int y, int s, dm::Rgb top, dm::Rgb bot, dm::Rgb shadow) { text(c, t, x, y, double(s), top, bot, shadow); }
// the largest unit (<= s) at which t fits in w, not always whole: a text a little too long for unit s is drawn just
// that much smaller (0.4.9 feedback: CRIMSON under the cars of SELECT CARS fell to half size), down to s - 1
double fitScale(const std::string& t, int s, int w) {
    if (textW(t, s) <= w || s <= 1) return s;
    const double u = double(w) / (int(t.size()) * 8 + 1);
    return u >= s - 1 ? std::floor(u * 8) / 8 : std::max(1.0, u);
}
int fitUnit(const std::string& t, int s, int w) { while (s > 1 && textW(t, s) > w) --s; return s; }

// a text the program drew in the framebuffer (fb rectangle), read back with the font of the game. Each colour is read
// on its own, and each run of it separated by a gap of a character or more on its own (the program writes the parts
// of a row with different colours and at positions that are not on one grid: leaderboard)
std::vector<std::pair<int, char>> ocrChars(const std::vector<uint32_t>& fb, const std::vector<uint8_t>& spr, int fbW, int fbH, int x, int y, int w, int h) {
    const bool hs = spr.size() == fb.size();
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > fbW || y + h > fbH) return {};
    std::map<uint32_t, int> n;
    for (int yy = 0; yy < h; ++yy) for (int xx = 0; xx < w; ++xx) { const size_t k = size_t(y + yy) * fbW + x + xx; if (!hs || !spr[k]) ++n[fb[k] & 0xFFFFFF]; }
    uint32_t bg = 0; int bn = 0;
    for (auto& [c, k] : n) if (k > bn) { bn = k; bg = c; }
    std::vector<std::pair<int, char>> chars;          // x of the cell, character
    for (auto& [fg, cnt] : n) {
        if (fg == bg || cnt < 6) continue;
        auto ink = [&](int xx, int yy) {
            if (xx < x || yy < y || xx >= x + w || yy >= y + h) return false;
            const size_t k = size_t(yy) * fbW + xx;
            return (!hs || !spr[k]) && (fb[k] & 0xFFFFFF) == fg;
        };
        // columns with ink, split into runs
        std::vector<char> col(size_t(w), 0);
        int by0 = y + h;
        for (int yy = y; yy < y + h; ++yy) for (int xx = x; xx < x + w; ++xx) if (ink(xx, yy)) { col[size_t(xx - x)] = 1; by0 = std::min(by0, yy); }
        for (int a = 0; a < w;) {
            if (!col[size_t(a)]) { ++a; continue; }
            int b = a, gap = 0;
            while (b < w && gap < 9) { if (col[size_t(b)]) gap = 0; else ++gap; ++b; }
            const int bx0 = x + a, bx1 = x + b - gap - 1;
            std::vector<std::pair<int, char>> best; int bestScore = 0;
            for (int oy = by0 - 7; oy <= by0; ++oy)
                for (int ox = bx0 - 7; ox <= bx0; ++ox) {
                    std::vector<std::pair<int, char>> got; int score = 0, bad = 0;
                    for (int cx = ox; cx <= bx1; cx += 8) {
                        bool empty = true;
                        for (int gy = 0; gy < 8 && empty; ++gy) for (int gx = 0; gx < 8; ++gx) if (ink(cx + gx, oy + gy)) { empty = false; break; }
                        if (empty) continue;
                        int found = -1;
                        for (int ch = 33; ch < 127 && found < 0; ++ch) {
                            bool ok = true;
                            for (int gy = 0; gy < 8 && ok; ++gy) {
                                const uint8_t r = wm::topaz::row(ch, gy);
                                for (int gx = 0; gx < 8 && ok; ++gx) ok = (((r >> (7 - gx)) & 1) != 0) == ink(cx + gx, oy + gy);
                            }
                            if (ok) found = ch;
                        }
                        if (found >= 0) { got.push_back({cx, char(found)}); ++score; } else ++bad;
                    }
                    if (score > bestScore && bad * 2 <= score) { bestScore = score; best = got; }
                    if (bestScore > 0 && bad == 0 && score == bestScore) break;
                }
            chars.insert(chars.end(), best.begin(), best.end());
            a = b;
        }
    }
    std::sort(chars.begin(), chars.end());
    return chars;
}
std::string ocr(const std::vector<uint32_t>& fb, const std::vector<uint8_t>& spr, int fbW, int fbH, int x, int y, int w, int h) {
    const auto chars = ocrChars(fb, spr, fbW, fbH, x, y, w, h);
    if (chars.empty()) return {};
    std::string out;
    int last = chars[0].first - 8;
    for (const auto& [cx, ch] : chars) {
        for (int g = (cx - last + 4) / 8 - 1; g > 0; --g) out += ' ';
        out += ch; last = cx;
    }
    return out;
}

inline uint64_t fnv(uint64_t h, uint64_t v) { return (h ^ v) * 0x100000001b3ULL; }

std::string upper(std::string s) { for (auto& c : s) c = char(std::toupper(static_cast<unsigned char>(c))); return s; }

// the slot (0-11) of a gadget of the main menu in the table of 3 x 4 (0.4.1 feedback), -1 = after the table
int mainSlot(const MenuSkin::Gad& g) {
    if (g.idx == 4) return 8;                        // README (SETUP MODEM of the original; 0.4.x the mode switch)
    if (g.idx == 5) return 9;                        // resolution
    if (g.idx == 11) return 10;                      // window / fullscreen / borderless
    std::string all;
    for (const auto& a : g.alts) all += upper(a) + "|";
    if (all.empty()) all = upper(g.text);
    if (all.find("MATCH") != std::string::npos) return 0;
    if (all.find("CHAMP") != std::string::npos) return 1;
    if (all.find("LAPS") != std::string::npos) return 2;
    if (all.find("DIRECTION") != std::string::npos || all.find("REVERSE") != std::string::npos) return 3;
    if (all.find("SETUP") != std::string::npos) return 4;
    if (all.find("SELECT CARS") != std::string::npos) return 5;
    if (all.find("LO-RES") != std::string::npos || all.find("HI-RES") != std::string::npos || all.find("SPLIT") != std::string::npos) return 6;
    if (all.find("MUSIC") != std::string::npos || all.find("SILENCE") != std::string::npos || all.find("FX") != std::string::npos) return 7;
    if (all.find("EXIT") != std::string::npos) return 11;
    return -1;
}

} // namespace

void MenuSkin::setTheme(const std::string& name) {
    gTheme = name == "carbon" ? &kCarbon : &kAmiga;
    layerKey_ = 0;
}

// the frame of the game when the menus were last drawn by the port
static uint64_t gPortHidFrame = ~0ULL;
static int gNoListFrames = 0;                        // frames drawn in a row without a list of the menus (loading)

bool MenuSkin::active(const amiga::Machine& m, uint32_t a5) {
    if (!a5) return false;
    const uint32_t lists = m.peek32(a5 - 31864);
    const int li = m.peek16(a5 - 32624);
    if (!lists) return false;
    // (between two pages the game may have no list yet, or another number while it loads: START MATCH RACE, 27)
    const bool built = li >= 0 && li < 10 && m.peek32(lists + uint32_t(li) * 32 + 4) != 0;
    if (built && m.peek16(kShown)) return true;
    // the pointer not shown yet (no mouse movement): the title bar of the menu on the screen (the grey of the menus)
    const uint32_t c = m.framebuffer()[size_t(kMenuY + 5) * amiga::Machine::kFbWidth + kMenuX + 4] & 0xFFFFFF;
    const int r = c >> 16, g = c >> 8 & 255, b = c & 255;
    if (built && r > 150 && g > 120 && b > 120) return true;
    // the menus were drawn a moment ago and the pointer is off (switched off by the port for a controller or the keys,
    // or by the game while it loads: START MATCH RACE): the game fades its pages out and in, the title bar goes dark -
    // still the menus (0.5.3 / 0.5.5 feedback: no fade, the port stopped drawing the menus while the page was dark)
    const uint64_t f = m.frameCount();
    if (!built && gNoListFrames > 150) return false;   // (not a change of page after 3 s: something else)
    return gPortHidFrame != ~0ULL && f >= gPortHidFrame && f - gPortHidFrame <= 3 && r >= g && std::abs(g - b) <= 8 && r - g <= 0x30;
}

void MenuSkin::readPage(amiga::Machine& m, uint32_t a5, int li, int n, uint32_t arr) {
    constexpr int FW = amiga::Machine::kFbWidth, FH = amiga::Machine::kFbHeight;
    const auto& fb = m.framebuffer();
    std::vector<Gad> gs;
    std::string title;
    int bottom = 0;
    for (int i = 0; i < n; ++i) {
        const uint32_t a = arr + uint32_t(i) * 32;
        Gad g;
        g.idx = i; g.x = int16_t(m.peek16(a)); g.y = int16_t(m.peek16(a + 2)); g.w = int16_t(m.peek16(a + 4)); g.h = int16_t(m.peek16(a + 6));
        g.type = int16_t(m.peek16(a + 8)); g.cur = m.peek16(a + 12); g.count = m.peek16(a + 14);
        if (g.w <= 0 || g.h <= 0) continue;
        bottom = std::max(bottom, g.y + g.h);
        const uint32_t tp = m.peek32(a + 24);
        const int len = m.peek16(a + 22);
        if (tp > 0x1000 && tp < 0x3F0000 && len > 0 && len < 400) {
            std::string cur;
            for (int k = 0; k < len; ++k) {
                const char ch = char(m.peek8(tp + uint32_t(k)));
                if (!ch) { g.alts.push_back(cur); cur.clear(); if (int(g.alts.size()) >= std::max(1, g.count)) break; }
                else cur += ch;
            }
            if (!cur.empty()) g.alts.push_back(cur);
            for (auto& t : g.alts) { while (!t.empty() && t.back() == ' ') t.pop_back(); while (!t.empty() && t.front() == ' ') t.erase(t.begin()); }
        }
        if (g.cur >= 0 && g.cur < int(g.alts.size())) g.text = g.alts[size_t(g.cur)];
        // README FILES: the third page is ours (the porting); ABOUT BLITZ2 had no text on the CD (2026-11-29)
        if (li == 2 && g.text == "ABOUT BLITZ2") g.text = "ABOUT X86-64 PORTING";
        // the race display (main menu, gadget 16): SUPER HI-RES is the game's HI-RES with the port's step (0.5.0)
        if (li == 0 && i == 16 && !g.alts.empty() && game().superHiresOffered) {   // (not offered without the tracks)
            g.alts.push_back("SUPER HI-RES");                // (the widths of the table count it)
            if (game().superHires && g.text == "HI-RES") g.text = "SUPER HI-RES";
        }
        g.off = g.type < 0;                              // a gadget switched off by the page (a car removed)
        if (g.off) g.type = ~g.type;
        g.image = g.type == 4;
        if (g.type != 0 && g.w < 400) {            // the game highlights the button chosen with a controller in white
            int white = 0;
            const bool hsm = m.spriteMask().size() == fb.size();
            for (int yy = kMenuY + g.y + 1; yy < kMenuY + g.y + g.h - 1 && yy < FH; ++yy)
                for (int xx = kMenuX + g.x + 2; xx < kMenuX + g.x + g.w - 2 && xx < FW; ++xx) {
                    const size_t k = size_t(yy) * FW + xx;
                    if ((fb[k] & 0xFFFFFF) == 0xFFFFFF && !(hsm && m.spriteMask()[k])) ++white;
                }
            g.lit = white >= 12;
        }
        if (!g.image && g.text.empty() && !(g.type == 0 && g.h > 20)) {   // (not the boxes behind the gadgets: slow and empty)
            // leaderboard rows: the cars at the left are not text (their white parts broke the reading)
            const int skip = (li == 7 && g.w >= 400) ? 72 : 2;
            const auto chars = ocrChars(fb, m.spriteMask(), FW, FH, kMenuX + g.x + skip, kMenuY + g.y + 1, g.w - skip - 2, g.h - 2);
            g.text = ocr(fb, m.spriteMask(), FW, FH, kMenuX + g.x + skip, kMenuY + g.y + 1, g.w - skip - 2, g.h - 2);
            // the parts of a row where the program wrote them (columns of the leaderboard): a part ends at a gap
            // of a character or more (each word in its place)
            for (size_t k = 0; k < chars.size(); ++k) {
                const int rx = chars[k].first - (kMenuX + g.x + skip);
                if (g.segs.empty() || rx - g.segEnd > 9) g.segs.push_back({rx, std::string()});
                else for (int gap = (rx - g.segEnd + 4) / 8 - 1; gap > 0; --gap) g.segs.back().second += ' ';
                g.segs.back().second += chars[k].second;
                g.segEnd = rx;
            }
            g.segW = g.w - skip - 2;
            if (li == 7 && g.w >= 400) {
                // what the reading left: ink of another font (BEST of the computer's cars, grey, not topaz) -> pictures
                const int bx = kMenuX + g.x + skip, by = kMenuY + g.y + 2, bw = g.w - skip - 4, bhh = g.h - 4;
                if (bw > 0 && bhh > 0 && bx + bw <= FW && by + bhh <= FH) {
                    const auto& sp = m.spriteMask();
                    const bool hs2 = sp.size() == fb.size();
                    std::map<uint32_t, int> cnt;
                    for (int yy = by; yy < by + bhh; ++yy) for (int xx = bx; xx < bx + bw; ++xx) ++cnt[fb[size_t(yy) * FW + xx] & 0xFFFFFF];
                    uint32_t bg = 0; int bn = -1;
                    for (const auto& [c, k] : cnt) if (k > bn) { bn = k; bg = c; }
                    std::vector<uint8_t> covered(size_t(bw), 0);
                    for (const auto& [cx, ch] : chars) for (int d = -1; d < 9; ++d) if (cx + d - bx >= 0 && cx + d - bx < bw) covered[size_t(cx + d - bx)] = 1;
                    std::vector<uint8_t> ink(size_t(bw) * bhh, 0), col(size_t(bw), 0);
                    for (int yy = 0; yy < bhh; ++yy) {
                        int rowN = 0;
                        for (int xx = 0; xx < bw; ++xx) {
                            const size_t k = size_t(by + yy) * FW + bx + xx;
                            const uint32_t c = fb[k] & 0xFFFFFF;
                            if (c == bg || c == 0xFFFFFF || covered[size_t(xx)] || (hs2 && sp[k])) continue;
                            ink[size_t(yy) * bw + xx] = 1; ++rowN;
                        }
                        if (rowN > bw / 2) for (int xx = 0; xx < bw; ++xx) ink[size_t(yy) * bw + xx] = 0;   // a line, not letters
                    }
                    for (int yy = 0; yy < bhh; ++yy) for (int xx = 0; xx < bw; ++xx) if (ink[size_t(yy) * bw + xx]) col[size_t(xx)] = 1;
                    for (int a = 0; a < bw;) {
                        if (!col[size_t(a)]) { ++a; continue; }
                        int b = a, gap = 0;
                        while (b < bw && gap < 9) { if (col[size_t(b)]) gap = 0; else ++gap; ++b; }
                        const int x0 = a, x1 = b - gap - 1;
                        int y0 = -1, y1 = -1;
                        for (int yy = 0; yy < bhh; ++yy) for (int xx = x0; xx <= x1; ++xx) if (ink[size_t(yy) * bw + xx]) { if (y0 < 0) y0 = yy; y1 = yy; }
                        if (y0 >= 0 && x1 - x0 >= 3) {
                            Gad::Ink in; in.rx = x0; in.w = x1 - x0 + 1; in.h = y1 - y0 + 1;
                            in.px.assign(size_t(in.w) * in.h, 0);
                            for (int yy = 0; yy < in.h; ++yy) for (int xx = 0; xx < in.w; ++xx) in.px[size_t(yy) * in.w + xx] = ink[size_t(y0 + yy) * bw + x0 + xx];
                            g.inks.push_back(std::move(in));
                        }
                        a = b;
                    }
                }
            }
            if (std::getenv("US_SEGDBG")) { for (auto& in : g.inks) std::fprintf(stderr, "ink g%d: x %d w %d h %d\n", i, in.rx, in.w, in.h); }
            if (std::getenv("US_SEGDBG")) { std::fprintf(stderr, "segs g%d:", i); for (auto& [x, t] : g.segs) std::fprintf(stderr, " %d'%s'", x, t.c_str()); std::fprintf(stderr, "\n"); }
        }
        if (std::getenv("US_SKINDBG")) std::fprintf(stderr, "li %d g%d type %d %d,%d %dx%d cur %d/%d '%s'\n", li, i, g.type, g.x, g.y, g.w, g.h, g.cur, g.count, g.text.c_str());
        if (std::getenv("US_SKINDBG")) { for (auto& a : g.alts) std::fprintf(stderr, "   [%s]", a.c_str()); std::fprintf(stderr, " raw %04X %04X %04X %04X %04X %04X\n", m.peek16(a + 8), m.peek16(a + 10), m.peek16(a + 16), m.peek16(a + 18), m.peek16(a + 20), m.peek16(a + 28)); }
        if (g.y == 0 && g.type == 0) { title = g.text; continue; }
        g.edit = g.type == 2;
        if (g.edit && int16_t(m.peek16(a + 10)) < 0) {   // the field being written in: its cursor (a grey cell) in the picture
            g.editing = true;
            int cx = -1;
            for (int yy = kMenuY + g.y + 1; yy < kMenuY + g.y + g.h - 1 && cx < 0; ++yy)
                for (int xx = kMenuX + g.x + 2; xx < kMenuX + g.x + g.w - 2; ++xx)
                    if ((fb[size_t(yy) * FW + xx] & 0xFFFFFF) == 0x555555) { cx = xx; break; }
            g.caret = cx < 0 ? int(g.text.size()) : std::max(0, int(std::lround((cx - (kMenuX + g.x + 13)) / 8.0)));
        }
        if (!g.image && !g.edit && g.text.empty() && !(li == 7 && g.w >= 400 && g.h <= 12)) continue;   // boxes, hidden gadgets
        if (g.type == 0 && g.h > 20) continue;
        // the page of the loading track: no CANCEL button (it served no purpose; Esc still stops the loading)
        if (li == 9 && upper(g.text) == "CANCEL") continue;
        g.clickable = g.type != 0 && !g.off;
        // the main menu's resolution in FULLSCREEN: the desktop's own, shown switched off (as a disabled button of a
        // web page: no pointer, no choice with the keys or a controller; the game ignores it too: us/loader.cpp)
        if (li == 0 && g.idx == 5 && game().display.mode == 1) { g.disabled = true; g.clickable = false; }
        g.full = g.w >= 400;
        g.thumb = li == 3 && g.text.rfind("SELECT#", 0) == 0;
        if (g.image) {
            const int fx = kMenuX + g.x + 3, fy = kMenuY + g.y + 2, fw = g.w - 6, fh = g.h - 4;
            // SELECT CARS: the vehicle of the car of this column (the picture on the screen is the game's own: a
            // vehicle without a model of ours keeps it)
            uint32_t paint = 0;
            const uint64_t seen = imageVehicle(m, fx, fy, fw, fh, paint);
            g.veh = li == 5 ? selectedVehicle(m, a5, std::clamp((g.x - 14 + 36) / 72, 0, 7)) : seen;
            if (li == 5) g.vehName = shownVehicle(m, a5, std::clamp((g.x - 14 + 36) / 72, 0, 7));
            if (li == 5 && g.veh) CarArt::instance().prefetch(g.veh);   // it is going to race: read in the background now
            g.paint = paint;
        }
        gs.push_back(g);
    }
    if (li == 7) {                                   // the leaderboard: the car record of each row (drawn by render)
        std::vector<std::pair<int, int>> rows; std::vector<size_t> at;
        for (size_t k = 0; k < gs.size(); ++k) if (gs[k].full) { rows.push_back({kMenuY + gs[k].y, kMenuY + gs[k].y + gs[k].h}); at.push_back(k); }
        std::vector<uint64_t> v; std::vector<uint32_t> p; std::vector<int> c;
        rowCars(m, a5, rows, v, p, &c);
        for (size_t k = 0; k < at.size(); ++k) gs[at[k]].car = c[k];
    }
    // SELECT CARS: the button under each image (the colour) is drawn inside the image's cell
    for (auto& g : gs) {
        if (!g.image) continue;
        for (auto& b : gs) {
            if (!b.clickable || b.image || b.merged || std::abs(b.x - g.x) > 4 || b.y < g.y + g.h - 2 || b.y > g.y + g.h + 8) continue;
            b.merged = true; g.name = b.idx; g.text = b.text;
            break;
        }
    }
    gs.erase(std::remove_if(gs.begin(), gs.end(), [](const Gad& g) { return g.merged; }), gs.end());
    // The cycles pass through values the port does not offer any more (SINGLE SCREEN, REMOTELINK, CTRL KEYS, a
    // JOYSTICK without its controller, LO-RES with two players or more...) for some frames while the program looks
    // for the next one it allows: those values are never shown, the one shown before stays
    {
        const int humans = int(int16_t(m.peek16(a5 - 31798))) + 1;
        auto valid = [&](const Gad& g) {
            const std::string t = upper(g.text);
            if (t.find("REMOTE") != std::string::npos || t.find("CTRL KEYS") != std::string::npos || t.rfind("SINGLE", 0) == 0 ||
                t.find("LINKED") != std::string::npos) return false;
            if (li == 4 && t.rfind("JOYSTICK ", 0) == 0 && t.size() > 9) {
                const int k = t[9] - '0', pads = game().pads;
                if (pads >= 0 && k > pads && !(game().debugPlayers && k >= 3)) return false;
            }
            if (li == 0 && humans >= 2 && t == "LO-RES") return false;
            if (li == 0 && humans < 2 && t.rfind("SPLIT", 0) == 0) return false;
            return true;
        };
        for (auto& g : gs) {
            if (g.alts.size() < 2 || valid(g)) continue;
            std::string keep;
            if (li == li_) for (const auto& o : gs_) if (o.idx == g.idx) { keep = o.text; break; }
            if (keep.empty()) {                                  // nothing shown before: the first value it allows
                for (const auto& a : g.alts) { Gad t = g; t.text = a; if (valid(t)) { keep = a; break; } }
            }
            g.text = keep;
        }
    }
    li_ = li; gs_ = std::move(gs); title_ = title;
    pong_ = kMenuY + bottom <= kPongY + 2;
    layoutW_ = layoutH_ = 0;
}

void MenuSkin::layout(int W, int H) {
    layoutW_ = W; layoutH_ = H;
    const double u = H / double(kRefH);
    const int s = std::max(1, int(2 * u));
    const int areaH = pong_ ? H - int(std::lround(kPongRefH * u)) : H - int(18 * u);
    const int margin = int(std::lround(12 * u)), gap = std::max(2, int(std::lround(6 * u)));
    const int titleH = 8 * s + int(10 * u);
    // SETUP PLAYERS: two areas apart. At the left the four buttons of the page (caravans, add car, remove car,
    // ok), at the right the eight players in two columns of four, each a name field and its control. The places
    // never depend on the texts.
    if (li_ == 4) {
        const int top = titleH + margin, bottomY = areaH - margin;
        const int rowsH = bottomY - top, rh = (rowsH - 3 * gap) / 4;
        const int innerX = margin + gap, innerW = W - 2 * margin - 2 * gap;
        const int leftW = innerW * 22 / 100, sep = 4 * gap;
        const int rightX = innerX + leftW + sep, rightW = innerX + innerW - rightX;
        const int colW = (rightW - sep) / 2;
        const int numW = int(4 * u), nameW = (colW - numW) * 46 / 100, ctlW = colW - numW - nameW - gap;
        for (auto& g : gs_) {
            const int row = std::clamp((g.y - 18 + 7) / 14, 0, 3);
            g.oy = top + row * (rh + gap); g.oh = rh;
            if (g.x < 200) { g.ox = innerX; g.ow = leftW; continue; }
            const bool right = g.x >= 400;
            const int cx = rightX + (right ? colW + sep : 0);
            g.player = right ? 5 + row : 1 + row;
            if (g.edit) { g.ox = cx + numW; g.ow = nameW; }
            else { g.ox = cx + numW + nameW + gap; g.ow = ctlW; }
        }
        return;
    }
    // the rows
    std::vector<std::vector<int>> rows;
    if (li_ == 0) {                                   // main menu: 3 x 4
        rows.assign(3, std::vector<int>(4, -1));
        std::vector<int> extra;
        for (int i = 0; i < int(gs_.size()); ++i) {
            const int sl = mainSlot(gs_[size_t(i)]);
            if (sl >= 0 && rows[size_t(sl / 4)][size_t(sl % 4)] < 0) rows[size_t(sl / 4)][size_t(sl % 4)] = i;
            else extra.push_back(i);
        }
        for (auto& r : rows) r.erase(std::remove(r.begin(), r.end(), -1), r.end());
        rows.erase(std::remove_if(rows.begin(), rows.end(), [](const std::vector<int>& r) { return r.empty(); }), rows.end());
        if (!extra.empty()) rows.push_back(extra);
    } else {
        std::vector<int> order(gs_.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = int(i);
        std::sort(order.begin(), order.end(), [&](int a, int b) { const Gad& A = gs_[size_t(a)]; const Gad& B = gs_[size_t(b)]; return A.y != B.y ? A.y < B.y : A.x < B.x; });
        for (int i : order) {
            if (rows.empty() || std::abs(gs_[size_t(i)].y - gs_[size_t(rows.back()[0])].y) > 3) rows.push_back({});
            rows.back().push_back(i);
        }
        for (auto& r : rows) std::sort(r.begin(), r.end(), [&](int a, int b) { return gs_[size_t(a)].x < gs_[size_t(b)].x; });
    }
    // heights: weights per kind of row
    auto weight = [&](const std::vector<int>& r) {
        double w = 1.0;
        bool labels = true;
        for (int i : r) {
            const Gad& g = gs_[size_t(i)];
            if (g.image) w = std::max(w, 3.0);
            else if (g.thumb) w = std::max(w, 2.6);
            if (g.type != 0 || g.full) labels = false;
        }
        return labels ? 0.6 : w;
    };
    double sumW = 0;
    for (const auto& r : rows) sumW += weight(r);
    const int avail = areaH - titleH - 2 * margin - gap * std::max(0, int(rows.size()) - 1);
    double unit = rows.empty() ? 0 : avail / std::max(0.1, sumW);
    unit = std::min(unit, 64 * u);                     // buttons not taller than this
    int used = 0;
    for (const auto& r : rows) used += int(unit * weight(r));
    used += gap * std::max(0, int(rows.size()) - 1);
    int y = titleH + margin + std::max(0, (avail + gap * std::max(0, int(rows.size()) - 1) - used) / 2);
    const int panelX = margin, panelW = W - 2 * margin;
    for (const auto& r : rows) {
        const int h = int(unit * weight(r));
        const int n = int(r.size());
        // equal columns; a row with fewer gadgets than the widest row keeps the same column width, centred
        int cols = n;
        for (const auto& rr : rows) {
            bool sameKind = true;
            for (int i : rr) if (gs_[size_t(i)].image || gs_[size_t(i)].thumb) sameKind = false;
            for (int i : r) if (gs_[size_t(i)].image || gs_[size_t(i)].thumb) sameKind = false;
            if (sameKind && li_ == 0) cols = std::max(cols, int(rr.size()));
        }
        bool fullRow = n == 1 && gs_[size_t(r[0])].full;
        if (n == 1 && gs_[size_t(r[0])].type == 0) fullRow = true;
        const int cw = fullRow ? panelW - 2 * gap : (panelW - 2 * gap - gap * (cols - 1)) / std::max(1, cols);
        int x = panelX + gap + (panelW - 2 * gap - (cw * n + gap * (n - 1))) / 2;
        for (int k = 0; k < n; ++k) {
            Gad& g = gs_[size_t(r[size_t(k)])];
            g.ox = x; g.oy = y; g.ow = cw; g.oh = h;
            x += cw + gap;
        }
        y += h + gap;
    }
    // a label over a column of the page (SELECT CARS: the name of the player above his car) stays over that
    // column, whatever the other labels of its row (0.4.3 feedback: PLAYER 1 and PLAYER 2 were put side by side)
    for (auto& l : gs_) {
        if (l.type != 0 || l.full) continue;
        for (const auto& c : gs_) {
            if (&c == &l || c.type == 0 || std::abs(c.x - l.x) > 4 || std::abs(c.w - l.w) > 4 || c.y <= l.y) continue;
            l.ox = c.ox; l.ow = c.ow;
            break;
        }
    }
    (void)s;
}

namespace {
// a vehicle's picture (64 x 32, 2 bitplanes, rows of 8 + 8 bytes; colours 1 dark $333, 2 light $CCC, 3 the paint)
// melted as a TV (us/tvblend.h): px = 0x00RRGGBB, 0x01000000 = transparent
bool decodeCar(const uint8_t* d, uint32_t paint, std::vector<uint32_t>& px, bool tv = true) {
    constexpr int w = 64, h = 32;
    const uint32_t cols[4] = {0, 0x333333, 0xCCCCCC, paint & 0xFFFFFF};
    std::vector<uint32_t> raw(size_t(w) * h, 0);
    std::vector<uint8_t> region(raw.size(), 0);
    bool any = false;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int bit = 7 - (x & 7), at = y * 16 + (x >> 3);
            const int c = (d[at] >> bit & 1) | (d[at + 8] >> bit & 1) << 1;
            if (!c) continue;
            raw[size_t(y) * w + x] = cols[c];
            region[size_t(y) * w + x] = 1;
            any = true;
        }
    if (!any) return false;
    if (!tv) {                                       // the picture as the game shows it (0.5.2: SELECT CARS)
        px.assign(raw.size(), 0x01000000u);
        for (size_t i = 0; i < raw.size(); ++i) if (region[i]) px[i] = raw[i];
        return true;
    }
    fillGaps(region, w, h);
    std::vector<uint32_t> melted;
    tvBlend(raw, region, w, h, melted);
    px.assign(raw.size(), 0x01000000u);
    for (size_t i = 0; i < raw.size(); ++i) if (region[i]) px[i] = melted[i] & 0xFFFFFF;
    return true;
}
// the paints of SELECT CARS by the name of the colour (measured in the races: the records' +158)
uint32_t paintNamed(const std::string& n, uint32_t fallback) {
    static const std::pair<const char*, uint32_t> kPaints[] = {
        {"RED", 0xFF0000}, {"BLUE", 0x0088FF}, {"GREEN", 0x00BB00}, {"BLACK", 0x000000},
        {"CRIMSON", 0xCC00AA}, {"PURPLE", 0x7744FF}, {"MARINE", 0x33BB99}, {"TAN", 0xDDAA66}};
    for (const auto& [k, v] : kPaints) if (n == k) return v;
    return fallback;
}
// a picture into a box (cx0, cy0, cw x ch) of the canvas, centred, as large as fits by whole pixels (one picture
// pixel = k across, 2k down: a hires pixel and a line)
void drawCarPic(std::vector<dm::Rgb>& buf, int W, int H, const std::vector<uint32_t>& px, int cx0, int cy0, int cw, int ch, int kFixed = 0) {
    int x0 = 64, x1 = -1, y0 = 32, y1 = -1;
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 64; ++x) if (px[size_t(y) * 64 + x] != 0x01000000u) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
    if (x1 < x0) return;
    const int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
    const int k = kFixed > 0 ? kFixed : std::max(1, std::min(cw / bw, ch / (2 * bh)));
    const int ox = cx0 + (cw - bw * k) / 2, oy = cy0 + (ch - bh * 2 * k) / 2;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const uint32_t c = px[size_t(y) * 64 + x];
            if (c == 0x01000000u) continue;
            const dm::Rgb col = rgbc(c);
            for (int yy = 0; yy < 2 * k; ++yy) {
                const int Y = oy + (y - y0) * 2 * k + yy;
                if (Y < std::max(0, cy0) || Y >= std::min(H, cy0 + ch)) continue;
                for (int xx = 0; xx < k; ++xx) {
                    const int X = ox + (x - x0) * k + xx;
                    if (X >= std::max(0, cx0) && X < std::min(W, cx0 + cw)) buf[size_t(Y) * W + X] = col;
                }
            }
        }
}
// the same at a scale that need not be whole (k output pixels per hires pixel, 2k per line), made smaller only:
// each output pixel the average of the source pixels it covers, the transparent part let through (0.5.3)
void drawCarScaled(std::vector<dm::Rgb>& buf, int W, int H, const std::vector<uint32_t>& px, int cx0, int cy0, int cw, int ch, double k) {
    int x0 = 64, x1 = -1, y0 = 32, y1 = -1;
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 64; ++x) if (px[size_t(y) * 64 + x] != 0x01000000u) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
    if (x1 < x0 || k <= 0) return;
    const int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
    const int dw = std::max(1, int(std::ceil(bw * k))), dh = std::max(1, int(std::ceil(2 * bh * k)));
    const int ox = cx0 + (cw - dw) / 2, oy = cy0 + (ch - dh) / 2;
    for (int Y = 0; Y < dh; ++Y) {
        const int oyy = oy + Y;
        if (oyy < std::max(0, cy0) || oyy >= std::min(H, cy0 + ch)) continue;
        const double sy0 = Y / (2 * k), sy1 = (Y + 1) / (2 * k);
        for (int X = 0; X < dw; ++X) {
            const int oxx = ox + X;
            if (oxx < std::max(0, cx0) || oxx >= std::min(W, cx0 + cw)) continue;
            const double sx0 = X / k, sx1 = (X + 1) / k;
            double r = 0, g = 0, b = 0, cov = 0, area = 0;
            for (int sy = int(sy0); sy < bh && sy < sy1; ++sy) {
                const double wy = std::min(sy1, sy + 1.0) - std::max(sy0, double(sy));
                if (wy <= 0) continue;
                for (int sx = int(sx0); sx < bw && sx < sx1; ++sx) {
                    const double wx = std::min(sx1, sx + 1.0) - std::max(sx0, double(sx));
                    if (wx <= 0) continue;
                    const double wgt = wx * wy;
                    area += wgt;
                    const uint32_t c = px[size_t(y0 + sy) * 64 + x0 + sx];
                    if (c == 0x01000000u) continue;
                    r += wgt * (c >> 16 & 255); g += wgt * (c >> 8 & 255); b += wgt * (c & 255); cov += wgt;
                }
            }
            if (cov <= 0 || area <= 0) continue;
            const double a = cov / area;
            dm::Rgb& o = buf[size_t(oyy) * W + oxx];
            o = dm::Rgb{uint8_t(std::lround(o.r * (1 - a) + r / area)), uint8_t(std::lround(o.g * (1 - a) + g / area)), uint8_t(std::lround(o.b * (1 - a) + b / area))};
        }
    }
}
} // namespace

void MenuSkin::drawLayer(amiga::Machine& m, int W, int H, int only, std::vector<dm::Rgb>* dst) {
    // only < 0: the whole layer, no gadget highlighted; only >= 0: that gadget alone, highlighted as the pointer
    // or the controller says, over dst (a copy of the layer: the highlight changes without drawing it all again)
    const auto& fb = m.framebuffer();
    constexpr int FW = amiga::Machine::kFbWidth;
    const bool full = only < 0;
    std::vector<dm::Rgb>& buf = dst ? *dst : layer_;
    if (full) { layer_.assign(size_t(W) * H, T().tint); thumbsPending_ = false; for (auto& f : fade_) f.live = false; }
    Canvas cv{buf, W, H};
    const double u = H / double(kRefH);
    const int s = std::max(1, int(2 * u)), e = std::max(1, s / 2);
    const int areaH = pong_ ? H - int(std::lround(kPongRefH * u)) : H;
    const int margin = int(std::lround(12 * u));
    if (full) {
    // a faint pattern of lines over the tint (the carbon)
    for (int y = 0; y < H; ++y) if ((y / std::max(1, s)) % 2) cv.rect(0, y, W, 1, scalec(T().tint, 0.85));
    // the menu panel
    const int panelY = 8 * s + int(10 * u), panelH = (pong_ ? areaH : H - int(18 * u)) - panelY - e;
    cv.blend(margin, panelY, W - 2 * margin, panelH, T().panel, 0.85);
    cv.rect(margin, panelY, W - 2 * margin, e, T().line);
    cv.rect(margin, panelY + panelH - e, W - 2 * margin, e, scalec(T().line, 0.33));
    // the title line: the page (or the game's name and the original title line on the main menu)
    {
        // (0.5.3 feedback: no key hints anywhere - INS is a tool, Esc goes back everywhere; the main menu shows the
        // game's name in the middle; the loading page puts its texts in the box below)
        const int ty = int(5 * u);
        if (li_ == 0) {
            const std::string t = "ULTIMATE SUPER SKIDMARKS + (C)1995 ACID SOFTWARE";
            const int ts0 = fitUnit(t, s, W - 2 * margin);
            text(cv, t, (W - textW(t, ts0)) / 2, ty + (8 * s - 8 * ts0), ts0, T().title0, T().title1, T().titleSh);
        } else if (li_ != 9) text(cv, title_, margin, ty, s, T().title0, T().title1, T().titleSh);
    }
    }
    if (full && li_ == 9) {
        // LOADING TRACK (0.5.5 feedback): only a line of ours in the middle of the box, at the size of the titles
        // (the game's texts - track and car files - are of no interest; a larger size looked too coarse)
        const int panelY = 8 * s + int(10 * u), panelH = (pong_ ? areaH : H - int(18 * u)) - panelY - e;
        const std::string t = "GET READY TO RACE!";
        const int ts0 = fitUnit(t, s, W - 4 * margin);
        text(cv, t, (W - textW(t, ts0)) / 2, panelY + (panelH - 8 * ts0) / 2, ts0, T().stxt0, T().stxt1, scalec(T().panel, T().txtShK));
    }
    const int bh = std::max(1, int(20 * u));
    // one size of text for the buttons of a row (the longest value of each decides)
    std::map<int, int> rowUnit;
    for (const auto& g : gs_) {
        if (g.image || g.thumb || g.full || g.type == 0) continue;
        int k = fitUnit(g.text, s, g.ow - 4 * e);
        for (const auto& a : g.alts) k = std::min(k, fitUnit(a, s, g.ow - 4 * e));
        auto it = rowUnit.find(g.oy);
        rowUnit[g.oy] = it == rowUnit.end() ? k : std::min(it->second, k);
    }
    if (li_ == 4) {                                          // SETUP PLAYERS: one size for the page, from every value it can show
        int k = s;
        for (const auto& g : gs_) {
            if (g.edit) k = std::min(k, fitUnit("WWWWWWWWW", s, g.ow - 4 * e));
            for (const auto& a : g.alts) k = std::min(k, fitUnit(a, s, g.ow - 4 * e));
        }
        for (const auto& g : gs_) rowUnit[g.oy] = k;
        // the two areas: the buttons of the page, the players
        if (full) {
        const Gad* l0 = nullptr; const Gad* r0 = nullptr;
        int lx1 = 0, ly0 = H, ly1 = 0, rx0 = W, rx1 = 0;
        for (const auto& g : gs_) {
            ly0 = std::min(ly0, g.oy); ly1 = std::max(ly1, g.oy + g.oh);
            if (g.player == 0) { lx1 = std::max(lx1, g.ox + g.ow); l0 = &g; }
            else { rx0 = std::min(rx0, g.ox); rx1 = std::max(rx1, g.ox + g.ow); r0 = &g; }
        }
        const int pad = std::max(2, int(5 * u));
        if (l0) {
            const int lx0 = l0->ox;
            cv.blend(lx0 - pad, ly0 - pad, lx1 - lx0 + 2 * pad, ly1 - ly0 + 2 * pad, dm::Rgb{0, 0, 0}, 0.35);
            cv.rect(lx0 - pad, ly0 - pad, e, ly1 - ly0 + 2 * pad, scalec(T().line, 0.6));
        }
        if (r0) {
            rx0 -= int(4 * u);
            cv.blend(rx0 - pad, ly0 - pad, rx1 - rx0 + 2 * pad, ly1 - ly0 + 2 * pad, dm::Rgb{0, 0, 0}, 0.35);
            cv.rect(rx0 - pad, ly0 - pad, e, ly1 - ly0 + 2 * pad, scalec(T().line, 0.6));
            // (no numbers by the players: the game numbers its cars in another order, 0.4.3 feedback)
        }
        }
    }
    if (li_ == 0 && !rowUnit.empty()) {                      // the main menu: one size for the whole table
        int k = s;
        for (const auto& [y, v] : rowUnit) k = std::min(k, v);
        for (auto& [y, v] : rowUnit) v = k;
    }
    // the leaderboard: one layout for all its rows (columns aligned). The car keeps its whole width (it was cut at a
    // fixed width); the columns of text take the room left, spread by where the text really ends (the last
    // column room for "100% COMPLETE"), not by the full width the program kept for them (empty space at the right)
    int lbCarW = 32 * s, lbExt = 0;
    if (li_ == 7) {
        for (const auto& g : gs_) {
            if (!g.full) continue;
            int bx0, bx1, by0, by1, k;
            if (rowCarBox(m, g, H, bx0, bx1, by0, by1, k)) lbCarW = std::max(lbCarW, 8 * s + (bx1 - bx0 + 1) * k + 4 * s);
            for (size_t n = 0; n < g.segs.size(); ++n) {
                const int len = int(g.segs[n].second.size());
                lbExt = std::max(lbExt, g.segs[n].first + 8 * (n + 1 == g.segs.size() ? std::max(len, 13) : len));
            }
            for (const auto& in : g.inks) lbExt = std::max(lbExt, in.rx + in.w);
        }
    }
    if (full && li_ == 7) lbCarW_ = lbCarW = std::max(lbCarW, lbCarW_);   // (never narrower than a car seen on the page)
    else if (li_ == 7) lbCarW = std::max(lbCarW, lbCarW_);
    for (int i = 0; i < int(gs_.size()); ++i) {
        if (!full && i != only) continue;
        const Gad& g = gs_[size_t(i)];
        const bool sel = !full && i == only && !(g.image && hoverName_ >= 0 && i == hover_);
        if (g.off) {                                          // switched off by the page (a car removed): an empty place
            cv.blend(g.ox, g.oy, g.ow, g.oh, T().btn, 0.18);
            continue;
        }
        if (g.type == 0 && !g.full) {                         // labels: text only
            const int ls = fitUnit(g.text, s, g.ow);
            text(cv, g.text, g.ox + (g.ow - textW(g.text, ls)) / 2, g.oy + (g.oh - 8 * ls) / 2, ls, T().sub0, T().sub1, T().titleSh);
            continue;
        }
        if (g.edit) {                                         // a text field: sunk in, its own colour, the text from the left
            const dm::Rgb fbg = g.editing ? T().editOn : (sel ? T().editSel : T().edit);
            cv.rect(g.ox, g.oy, g.ow, g.oh, fbg);
            cv.rect(g.ox, g.oy, g.ow, e, scalec(fbg, 0.4)); cv.rect(g.ox, g.oy, e, g.oh, scalec(fbg, 0.4));
            cv.rect(g.ox, g.oy + g.oh - e, g.ow, e, scalec(fbg, 1.8)); cv.rect(g.ox + g.ow - e, g.oy, e, g.oh, scalec(fbg, 1.8));
            if (g.editing || sel) {
                const dm::Rgb b = g.editing ? T().sel : scalec(T().sel, 0.6);
                cv.rect(g.ox, g.oy, g.ow, e, b); cv.rect(g.ox, g.oy + g.oh - e, g.ow, e, b);
                cv.rect(g.ox, g.oy, e, g.oh, b); cv.rect(g.ox + g.ow - e, g.oy, e, g.oh, b);
            }
            const int ts = rowUnit.count(g.oy) ? rowUnit[g.oy] : s;
            const int tx = g.ox + 3 * e + ts * 2, ty = g.oy + (g.oh - 8 * ts) / 2;
            const dm::Rgb c0 = g.editing ? T().stxt0 : T().editTxt0, c1 = g.editing ? T().stxt1 : T().editTxt1;
            if (g.editing && g.caret >= 0) {                  // the cursor: a block behind the character it is on
                const int cxp = tx + g.caret * 8 * ts;
                if (cxp + 8 * ts <= g.ox + g.ow - e) cv.rect(cxp, ty - ts, 8 * ts + ts, 10 * ts, T().sel);
            }
            text(cv, g.text, tx, ty, ts, c0, c1, scalec(fbg, T().txtShK));
            if (g.editing && g.caret >= 0 && g.caret < int(g.text.size()))   // the character under the cursor, dark
                text(cv, std::string(1, g.text[size_t(g.caret)]), tx + g.caret * 8 * ts, ty, ts, T().stxt0, T().stxt1, T().sel);
            continue;
        }
        // pressed: the button under the pointer (or chosen by the controller) while the button / fire is held; the
        // text moves down and right with it
        const bool down = sel && pressed_ && !(g.image && hoverName_ >= 0);
        const int pd = down ? e : 0;
        if (g.image && g.name >= 0) {
            // SELECT CARS: the picture (changes the car) and the colour under it (changes the paint) are two buttons
            // (0.4.4 feedback): each its own frame, a gap of the panel between them
            const int nameH = std::min(g.oh / 3, bh), gap = std::max(2, 2 * e);
            cv.button(g.ox, g.oy, g.ow, g.oh - nameH - gap, sel ? T().sel : T().btn, e, down);
            cv.rect(g.ox, g.oy + g.oh - nameH - gap, g.ow, gap, scalec(T().panel, 0.6));
        } else if (g.disabled) {                             // switched off: flat, sunk into the panel, no bevel light
            const dm::Rgb base = mixc(T().btn, T().panel, 0.7);
            cv.rect(g.ox, g.oy, g.ow, g.oh, base);
            cv.rect(g.ox, g.oy, g.ow, e, scalec(base, 0.8)); cv.rect(g.ox, g.oy + g.oh - e, g.ow, e, scalec(base, 1.08));
            cv.rect(g.ox, g.oy, e, g.oh, scalec(base, 0.8)); cv.rect(g.ox + g.ow - e, g.oy, e, g.oh, scalec(base, 1.08));
        } else cv.button(g.ox, g.oy, g.ow, g.oh, sel ? T().sel : (g.type == 0 ? T().label : T().btn), e, down);
        const dm::Rgb offBase = mixc(T().btn, T().panel, 0.7);
        const dm::Rgb t0 = g.disabled ? mixc(T().txt0, offBase, 0.55) : sel ? T().stxt0 : T().txt0;
        const dm::Rgb t1 = g.disabled ? mixc(T().txt1, offBase, 0.55) : sel ? T().stxt1 : T().txt1;
        const dm::Rgb sh = g.disabled ? offBase : scalec(sel ? T().sel : T().btn, T().txtShK);
        if (g.image) {                                        // SELECT CARS: the remastered car, else the picture of the game
            const int nameH = g.name >= 0 ? std::min(g.oh / 3, bh) : 0, gap = g.name >= 0 ? std::max(2, 2 * e) : 0;
            if (g.name >= 0) {
                const bool nsel = !full && hoverName_ == g.name;
                const bool ndown = nsel && pressed_;
                cv.button(g.ox, g.oy + g.oh - nameH, g.ow, nameH, nsel ? T().sel : T().btn, e, ndown);
                const double ns = fitScale(g.text, s, g.ow - 4 * e);
                const int nd = ndown ? e : 0;
                text(cv, g.text, g.ox + (g.ow - textW(g.text, ns)) / 2 + nd, g.oy + g.oh - nameH + int(nameH - 8 * ns) / 2 + nd, ns,
                     nsel ? T().stxt0 : T().txt0, nsel ? T().stxt1 : T().txt1, scalec(nsel ? T().sel : T().btn, T().txtShK));
            }
            const int cx0 = g.ox + e + pd, cy0 = g.oy + e + pd, cw = g.ow - 2 * e, ch = g.oh - nameH - gap - 2 * e;
            {   // the original car (0.5.1: the picture of its vehicle read from the player's copy, the one of the
                // leaderboard: whole, not cut by the box of the game, and never what was on the screen before the
                // page drew it), melted as a TV
                const auto& d = g.vehName.empty() ? std::vector<uint8_t>() : vehiclePicture(g.vehName, 12 * 32 + 13);
                std::vector<uint32_t> cp;
                // 0.5.3 feedback: every car at the scale of the original (a hires pixel = u pixels of the menu: the
                // small vehicles stay small); only a car too large for its cell is made smaller, by the amount needed
                if (d.size() == 512 && decodeCar(d.data(), paintNamed(upper(g.text), g.paint ? g.paint : 0x888888), cp, false)) {
                    int bx0 = 64, bx1 = -1, by0 = 32, by1 = -1;
                    for (int yy = 0; yy < 32; ++yy) for (int xx = 0; xx < 64; ++xx) if (cp[size_t(yy) * 64 + xx] != 0x01000000u) { bx0 = std::min(bx0, xx); bx1 = std::max(bx1, xx); by0 = std::min(by0, yy); by1 = std::max(by1, yy); }
                    const int k0 = std::max(1, int(std::lround(u)));
                    const int bw = bx1 - bx0 + 1, bhh = by1 - by0 + 1;
                    if (bx1 < bx0 || (bw * k0 <= cw && 2 * bhh * k0 <= ch)) drawCarPic(buf, W, H, cp, cx0, cy0, cw, ch, k0);
                    else drawCarScaled(buf, W, H, cp, cx0, cy0, cw, ch, std::min(double(cw) / bw, double(ch) / (2.0 * bhh)));
                }
            }
            continue;
        }
        if (g.thumb) {                                        // track selection: the thumbnail above the button text
            const int nameH = std::min(g.oh / 3, bh);
            const int col = std::clamp(g.text.back() - '1', 0, 5);
            const int tx = g.ox + 2 * e, ty = g.oy + 2 * e, tw = g.ow - 4 * e, th = g.oh - nameH - 2 * e;
            const int x0 = kThumbX + col * kThumbStep;
            std::vector<uint32_t> rgb(size_t(kThumbW) * kThumbH);
            for (int yy = 0; yy < kThumbH; ++yy)
                for (int xx = 0; xx < kThumbW; ++xx) rgb[size_t(yy) * kThumbW + xx] = fb[size_t(kThumbY + yy) * FW + x0 + xx] & 0xFFFFFF;
            auto& rm = Remaster::instance();
            int nn = rm.indexed() && rm.inPool() > 0 ? fileTrack(col) : -1;
            if (nn < 0 && rm.indexed() && rm.inPool() > 0) nn = rm.matchThumb(rgb.data(), col);
            if (nn < 0 && (!rm.indexed() || rm.inPool() > 0)) thumbsPending_ = true;   // looked at again in a moment
            // the thumbnail keeps the track's proportions (1024 x 516 lores = 2:1 on the screen), centred; only the
            // remastered one, never the game's (0.5.0): an empty cell, the picture drawn over it (render)
            int dw = tw, dh = tw / 2;
            if (dh > th) { dh = th; dw = th * 2; }
            const int dx = tx + (tw - dw) / 2, dy = ty + (th - dh) / 2;
            cv.rect(dx, dy, dw, dh, T().hole);
            ThumbFade& f = fade_[col];
            f.x = dx; f.y = dy; f.w = dw; f.h = dh; f.target = nn; f.live = true;
            const double ns = fitScale(g.text, s, g.ow - 4 * e);
            text(cv, g.text, g.ox + (g.ow - textW(g.text, ns)) / 2 + pd, g.oy + g.oh - nameH + int(nameH - 8 * ns) / 2 + pd, ns, t0, t1, sh);
            continue;
        }
        int ts = fitUnit(g.text, rowUnit.count(g.oy) ? rowUnit[g.oy] : s, g.ow - 4 * e);
        if (g.full && li_ == 7) {                             // leaderboard rows: the car at the left (drawn by render)
            // the parts of the row at the places the program wrote them, scaled to the row: the columns line up
            // as in the original whatever the length of a name
            const int x0 = g.ox + lbCarW + 4 * s, room = g.ow - lbCarW - 4 * s - 2 * e - 4 * s;
            const int ext = lbExt > 0 ? lbExt : g.segW;
            const double k = ext > 0 ? room / double(ext) : 1.0;
            ts = std::max(1, std::min(s, int(k)));     // whole units not above the spread: the last column stays inside
            // texts and the pictures of the other font, in the order of their places
            std::vector<std::pair<int, int>> order;          // place, index (>= 0 seg, < 0 ink ~index)
            for (int n = 0; n < int(g.segs.size()); ++n) order.push_back({g.segs[size_t(n)].first, n});
            for (int n = 0; n < int(g.inks.size()); ++n) order.push_back({g.inks[size_t(n)].rx, ~n});
            std::sort(order.begin(), order.end());
            int lastEnd = -1 << 30;
            const int ty = g.oy + (g.oh - 8 * ts) / 2;
            for (const auto& [rx, n] : order) {
                const int px = std::max(x0 + int(std::lround(rx * k)), lastEnd + 2 * ts);
                if (n >= 0) {
                    const std::string& part = g.segs[size_t(n)].second;
                    text(cv, part, px, ty, ts, t0, t1, sh);
                    lastEnd = px + int(part.size()) * 8 * ts;
                } else {
                    const Gad::Ink& in = g.inks[size_t(~n)];
                    const int iy = g.oy + (g.oh - in.h * ts) / 2;
                    for (int pass = 0; pass < 2; ++pass)
                        for (int yy = 0; yy < in.h; ++yy)
                            for (int xx = 0; xx < in.w; ++xx) {
                                if (!in.px[size_t(yy) * in.w + xx]) continue;
                                const int d = pass == 0 ? std::max(1, int(std::lround(ts / 2.0))) : 0;
                                cv.rect(px + xx * ts + d, iy + yy * ts + d, ts, ts, pass == 0 ? sh : mixc(t0, t1, in.h > 1 ? yy / double(in.h - 1) : 0.0));
                            }
                    lastEnd = px + in.w * ts;
                }
            }
            continue;
        }
        text(cv, g.text, g.ox + (g.ow - textW(g.text, ts)) / 2 + pd, g.oy + (g.oh - 8 * ts) / 2 + pd, ts, t0, t1, sh);
    }
}

// The car of a leaderboard row: the picture of its vehicle the game shows there (flat ground, direction 13: picture
// 12 * 32 + 13 of the vehicle's pictures, record +148: 64 x 32, 2 bitplanes, rows of 8 + 8 bytes; colours 1 dark,
// 2 light, 3 the paint, record +158), melted as a TV. Drawn whole, at its own proportions: on the original page the
// sprites overlap the rows above and below (0.5.0).
bool MenuSkin::rowCarPic(const amiga::Machine& m, const Gad& g, std::vector<uint32_t>& px, int& w, int& h) const {
    const uint32_t a5 = game().a5;
    if (!a5 || g.car < 0) return false;
    const uint32_t recs = m.peek32(a5 - 32384);
    if (recs < 0x1000) return false;
    const uint32_t rec = recs + uint32_t(g.car) * 266, data = m.peek32(rec + 148);
    if (data < 0x1000 || data >= 0x1000000) return false;
    static const int forced = std::getenv("US_LBPIC") ? std::atoi(std::getenv("US_LBPIC")) : -1;
    const int pic = forced >= 0 ? forced : 12 * 32 + 13;
    const uint16_t p = m.peek16(rec + 158);
    const uint32_t paint = uint32_t((p >> 8 & 15) * 17) << 16 | uint32_t((p >> 4 & 15) * 17) << 8 | uint32_t((p & 15) * 17);
    w = 64; h = 32;
    uint8_t d[512];
    for (uint32_t i = 0; i < 512; ++i) d[i] = m.peek8(data + uint32_t(pic) * 512 + i);
    return decodeCar(d, paint, px);
}

// its box in the picture and the scale it is drawn at (k output pixels per hires pixel, 2k per line)
bool MenuSkin::rowCarBox(const amiga::Machine& m, const Gad& g, int H, int& x0, int& x1, int& y0, int& y1, int& k) const {
    std::vector<uint32_t> px; int w = 0, h = 0;
    if (!rowCarPic(m, g, px, w, h)) return false;
    x0 = w; x1 = -1; y0 = h; y1 = -1;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (px[size_t(y) * w + x] != 0x01000000u) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
    if (x1 < x0) return false;
    const double u = H / double(kRefH);
    const int e = std::max(1, std::max(1, int(2 * u)) / 2);
    k = std::max(1, (g.oh - 2 * e) / (2 * (y1 - y0 + 1)));
    return true;
}

// the leaderboard: the cars of the game, every frame over the layer (0.5.0: the original cars, and the page is no
// longer read again when the sprites change; with the remastered models of 0.4.x it was, and the pointer jerked)
void MenuSkin::drawBoardCars(const amiga::Machine& m, int W, int H, std::vector<dm::Rgb>& out) {
    {   // which car each row shows, every frame (0.5.2 feedback: read once with the page, while the game was still
        // placing its sprites, rows got the colour of another car and one none)
        std::vector<std::pair<int, int>> rows; std::vector<size_t> at;
        for (size_t k = 0; k < gs_.size(); ++k) if (gs_[k].full) { rows.push_back({kMenuY + gs_[k].y, kMenuY + gs_[k].y + gs_[k].h}); at.push_back(k); }
        std::vector<uint64_t> v; std::vector<uint32_t> p; std::vector<int> c;
        if (game().a5 && !rows.empty()) {
            rowCars(m, game().a5, rows, v, p, &c);
            for (size_t k = 0; k < at.size(); ++k) if (c[k] >= 0) gs_[at[k]].car = c[k];
        }
    }
    const double u = H / double(kRefH);
    const int s = std::max(1, int(2 * u)), e = std::max(1, s / 2);
    bool wider = false;
    for (const auto& g : gs_) {
        if (!g.full) continue;
        std::vector<uint32_t> px; int w = 0, h = 0, x0, x1, y0, y1, k;
        if (!rowCarPic(m, g, px, w, h) || !rowCarBox(m, g, H, x0, x1, y0, y1, k)) continue;
        if (8 * s + (x1 - x0 + 1) * k + 4 * s > lbCarW_) wider = true;
        const int cx = g.ox + 8 * s, cy = g.oy + (g.oh - 2 * k * (y1 - y0 + 1)) / 2;
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const uint32_t c = px[size_t(y) * w + x];
                if (c == 0x01000000u) continue;
                const int X0 = cx + (x - x0) * k, Y0 = cy + (y - y0) * 2 * k;
                for (int yy = std::max(Y0, g.oy + e); yy < std::min({Y0 + 2 * k, g.oy + g.oh - e, H}); ++yy)
                    for (int xx = std::max(X0, g.ox + e); xx < std::min({X0 + k, W}); ++xx) out[size_t(yy) * W + xx] = rgbc(c);
            }
    }
    if (wider) layerKey_ = 0;                        // the columns of text move right: the layer again
}

// The track selection: the remastered thumbnails only (never the game's own), each fading in when its picture is
// there and fading out before another one takes its place (a new page)
void MenuSkin::drawThumbs(int W, int H, std::vector<dm::Rgb>& out) {
    const auto now = std::chrono::steady_clock::now();
    const double dt = std::clamp(std::chrono::duration<double, std::milli>(now - fadeClock_).count(), 0.0, 100.0);
    fadeClock_ = now;
    (void)dt;
    if (li_ != 3) { for (auto& f : fade_) f = ThumbFade{}; return; }
    // 2026-11-30 (feedback): no fade in or out any more. The track of each column is known from the file of tracks
    // of the page (fileTrack) as soon as the page is read, before the game draws (decrunches) its own thumbnails
    // one by one: the six are there at once, also when the page of tracks changes; a thumbnail not read yet keeps
    // the one shown before in its cell (never an empty cell between two pages)
    auto& rm = Remaster::instance();
    for (int col = 0; col < 6; ++col) {
        auto& f = fade_[col];
        if (!f.live || f.w <= 0 || f.h <= 0) { f.alpha = 0; f.shown = -1; continue; }
        if (const int ft = fileTrack(col); ft >= 0 && rm.indexed() && rm.inPool() > 0) f.target = ft;
        if (f.target >= 0 && (f.sw != f.w || f.sh != f.h || f.scaledFor != f.target)) {   // the thumbnail at the size of its cell, once
            const RemasterThumb* t = rm.thumb(f.target);
            if (t) f.shown = f.target;
        }
        if (f.shown < 0) continue;
        if (f.sw != f.w || f.sh != f.h || f.scaledFor != f.shown) {
            const RemasterThumb* t = rm.thumb(f.shown);
            if (!t) continue;
            f.scaled.assign(size_t(f.w) * f.h, dm::Rgb{0, 0, 0});
            for (int y = 0; y < f.h; ++y)
                for (int x = 0; x < f.w; ++x) {
                    unsigned r = 0, g = 0, b = 0;
                    for (int j = 0; j < 2; ++j)
                        for (int i = 0; i < 2; ++i) {
                            const int sx = std::min(t->w - 1, int(((x * 2 + i) * 2 + 1) * t->w / (4 * f.w)));
                            const int sy = std::min(t->h - 1, int(((y * 2 + j) * 2 + 1) * t->h / (4 * f.h)));
                            const uint32_t c = t->px[size_t(sy) * t->w + sx];
                            r += c >> 16 & 255; g += c >> 8 & 255; b += c & 255;
                        }
                    f.scaled[size_t(y) * f.w + x] = dm::Rgb{uint8_t(r / 4), uint8_t(g / 4), uint8_t(b / 4)};
                }
            f.sw = f.w; f.sh = f.h; f.scaledFor = f.shown;
        }
        if (f.sw != f.w || f.sh != f.h) continue;          // (the cell changed size: not scaled yet)
        f.alpha = 1.0;
        const double a = 1.0;
        for (int y = 0; y < f.h; ++y) {
            const int Y = f.y + y;
            if (Y < 0 || Y >= H) continue;
            for (int x = 0; x < f.w; ++x) {
                const int X = f.x + x;
                if (X < 0 || X >= W) continue;
                auto& o = out[size_t(Y) * W + X];
                o = a >= 0.999 ? f.scaled[size_t(y) * f.w + x] : mixc(o, f.scaled[size_t(y) * f.w + x], a);
            }
        }
    }
}

int MenuSkin::infoUnder() const {
    if (li_ != 2 || hover_ < 0 || hover_ >= int(gs_.size())) return -1;
    const std::string t = upper(gs_[size_t(hover_)].text);
    return t == "ABOUT ACID" ? 0 : t == "EXTRA INFO" ? 1 : t == "ABOUT X86-64 PORTING" ? 2 : -1;
}

// ------------------------------------------------------------------ README FILES (decision of the user, 2026-11-29)
// The three pages are shown in place of the pong, in topaz 8 at 58 columns as the original reader (the drawings in
// characters stay in place), with a scroll bar. ABOUT ACID and EXTRA INFO are the texts of the game itself, read
// from the player's Gfx/crash4.iff (never in the repository) with the changes of the port applied; ABOUT X86-64
// PORTING is ours.
namespace {
std::string rtrim(std::string t) { while (!t.empty() && (t.back() == ' ' || t.back() == '\r' || t.back() == '\t')) t.pop_back(); return t; }
std::string lowerTrim(const std::string& t) {
    std::string r = rtrim(t);
    r.erase(0, std::min(r.size(), r.find_first_not_of(' ')));
    for (auto& ch : r) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return r;
}
bool dashes(const std::string& t) { const std::string r = rtrim(t); return r.size() >= 40 && r.find_first_not_of('-') == std::string::npos; }
std::vector<std::string> header(const std::string& title) {
    return {std::string(58, '-'), std::string(size_t(std::max(0, (58 - int(title.size())) / 2 - 1)), ' ') + title, std::string(58, '-')};
}
} // namespace

const std::vector<std::string>& MenuSkin::infoLines(int n) {
    if (n < 0 || n > 2) n = 0;
    auto& out = infoText_[n];
    if (!out.empty()) return out;
    if (n == 2) {
        out = header("ABOUT X86-64 PORTING");
        const std::vector<std::string> ours = {
            "Ultimate SuperSkidMarks Recomp " + verGame_ + " (WideMarks " + verApp_ + ").",
            "The code of the game is translated to C on your computer",
            "at its first start and then runs natively: no emulator.",
            "",
            "Race display: LO-RES / SPLIT SCREEN and HI-RES show the",
            "original pictures in 16:9. SUPER HI-RES draws HI-RES with",
            "the tracks enlarged 4x and new pixel-art cars.",
            "",
            "Keys: arrows and Return on the menus, P pause, Esc back,",
            "Ins information panel, F12 screenshot, Alt+Enter window",
            "or fullscreen.",
            "",
            "This port contains no part of the original game: it is",
            "made on your computer from your own copy. All rights on",
            "the game belong to its owners.",
            "",
            "Free software (GPL-3.0-or-later) by Lorenzo Castelletta,",
            "made largely with AI.",
            "",
            "# # # # # # # # # # # # # # # # # # # # # # # # # # # # #",
            " # # # # # # # # # # # # # # # # # # # # # # # # # # # # #",
            "# # # # # # # # # # # # # # # # # # # # # # # # # # # # #"};
        out.insert(out.end(), ours.begin(), ours.end());
        return out;
    }
    // the sections of the game's README: a line of dashes, the title, a line of dashes, the text
    std::vector<uint8_t> file;
    std::vector<std::vector<std::string>> sections;
    if (Files::instance().read("gfx/crash4.iff", file)) {
        std::vector<std::string> lines(1);
        for (uint8_t c : file) { if (c == '\n') lines.emplace_back(); else if (c != '\r') lines.back() += char(c >= 32 && c < 127 ? c : ' '); }
        for (size_t i = 0; i < lines.size(); ++i) {
            if (dashes(lines[i]) && i + 2 < lines.size() && dashes(lines[i + 2])) { sections.emplace_back(); i += 2; continue; }
            if (!sections.empty()) sections.back().push_back(rtrim(lines[i]));
        }
    }
    if (size_t(n) >= sections.size()) {
        out = header(n == 0 ? "ABOUT ACID" : "EXTRA INFO");
        out.insert(out.end(), {"", "The text of this page is read from your copy of", "the game (Gfx/crash4.iff): it was not found."});
        return out;
    }
    std::vector<std::string> body = sections[size_t(n)];
    while (!body.empty() && body.back().empty()) body.pop_back();
    if (n == 0) {
        out = header("ABOUT ACID");
        for (auto l : body) {
            if (const size_t k = l.find("hyrdroxyl"); k != std::string::npos) l.replace(k, 9, "hydroxyl");   // typo of the original
            if (const size_t k = l.find("<more>"); k != std::string::npos) l = rtrim(l.substr(0, k));        // the old reader's "more"
            out.push_back(l);
        }
        return out;
    }
    // EXTRA INFO (on the CD "ABOUT SKIDMARKS 2"): the notes of the Amiga hardware, the serial link and the keypad go,
    // the controls are the port's, multiplayer online is announced and the port is in the credits
    out = header("EXTRA INFO");
    static const char* const kDrop[] = {"- joystick adaptor", "- numeric keypad", "- use link", "- blue user interface",
                                        "- nullmodem cable", "- wire up cable", "- use linkedleft"};
    for (const auto& l : body) {
        const std::string k = lowerTrim(l);
        bool drop = false;
        for (const char* d : kDrop) drop = drop || k.rfind(d, 0) == 0;
        if (drop) continue;
        if (k.rfind("- beep horn", 0) == 0) {
            out.push_back("- in race brake/reverse by holding down joy button #2");
            out.push_back("- beep horn by holding down joy button #3");
            continue;
        }
        out.push_back(l);
        if (k.rfind("- new cars", 0) == 0) out.push_back("- online multiplayer coming soon!");
        if (k.rfind("plus", 0) == 0) out.push_back("  PORT     - Lorenzo Castelletta");
    }
    return out;
}

void MenuSkin::infoGeometry(int W, int H, int& x0, int& y0, int& w, int& h, int& sc) const {
    const double u = H / double(kRefH);
    const PongBox b = pongBox(W, H);                 // the page inside the frame of the pong
    w = b.w; h = b.h; x0 = b.x0; y0 = b.y0;
    sc = std::max(1, std::min((w - int(40 * u)) / (58 * 8), h / (16 * 16)));
}

void MenuSkin::scrollInfo(int lines) {
    if (info_ < 0) return;
    scroll_ = std::clamp(scroll_ + lines, 0, std::max(0, infoTotal_ - infoVis_));
}

void MenuSkin::pageInfo() {
    if (info_ < 0) return;
    const int over = std::max(0, infoTotal_ - infoVis_);
    scroll_ = scroll_ >= over ? 0 : std::min(over, scroll_ + std::max(1, infoVis_ - 1));
}

void MenuSkin::infoMouse(bool down) {
    if (!down) { dragging_ = false; return; }
    if (info_ >= 0 && lastPx_ >= barX0_ && lastPx_ <= barX1_ && lastPy_ >= barY0_ && lastPy_ <= barY1_) dragging_ = true;
}

bool MenuSkin::infoPanelUnder() const {
    return info_ >= 0 && lastPx_ >= panelX0_ && lastPx_ <= panelX1_ && lastPy_ >= panelY0_ && lastPy_ <= panelY1_;
}

void MenuSkin::drawInfo(int W, int H, std::vector<dm::Rgb>& out) {
    const auto& lines = infoLines(info_);
    int x0, y0, w, h, sc;
    infoGeometry(W, H, x0, y0, w, h, sc);
    const dm::Rgb bg = scalec(T().btn, 0.24), hi = scalec(T().btn, 0.75), lo = scalec(T().btn, 0.15),
                  ink = mixc(T().btn, dm::Rgb{255, 255, 255}, 0.8);
    auto rect = [&](int ax, int ay, int bx, int by, dm::Rgb c) {
        ax = std::max(ax, 0); ay = std::max(ay, 0); bx = std::min(bx, W - 1); by = std::min(by, H - 1);
        for (int y = ay; y <= by; ++y) std::fill(out.begin() + size_t(y) * W + ax, out.begin() + size_t(y) * W + bx + 1, c);
    };
    const int e = std::max(1, sc * 2);
    rect(x0, y0, x0 + w - 1, y0 + h - 1, bg);
    rect(x0, y0, x0 + w - 1, y0 + e - 1, lo); rect(x0, y0, x0 + e - 1, y0 + h - 1, lo);            // recessed
    rect(x0 + w - e, y0, x0 + w - 1, y0 + h - 1, hi); rect(x0, y0 + h - e, x0 + w - 1, y0 + h - 1, hi);
    panelX0_ = x0; panelY0_ = y0; panelX1_ = x0 + w - 1; panelY1_ = y0 + h - 1;
    // the scroll bar (right), the text (58 columns, centred in what is left)
    const int pad = 8 * sc, rowH = 16 * sc, barW = 12 * sc;
    barX1_ = x0 + w - pad; barX0_ = barX1_ - barW; barY0_ = y0 + pad; barY1_ = y0 + h - pad;
    infoVis_ = std::max(1, (h - 2 * pad - 4 * sc) / rowH);
    infoTotal_ = int(lines.size());
    const int over = std::max(0, infoTotal_ - infoVis_);
    if (dragging_ && over > 0) {
        const int track = barY1_ - barY0_;
        const int thumb = std::max(16 * sc, track * infoVis_ / std::max(1, infoTotal_));
        scroll_ = std::clamp(int(std::lround(double(lastPy_ - barY0_ - thumb / 2) / std::max(1, track - thumb) * over)), 0, over);
    }
    scroll_ = std::clamp(scroll_, 0, over);
    const int tx = x0 + (w - barW - pad - 58 * 8 * sc) / 2, ty = y0 + pad + 2 * sc;
    for (int i = 0; i < infoVis_ && scroll_ + i < infoTotal_; ++i) {
        const std::string& l = lines[size_t(scroll_ + i)];
        for (size_t c = 0; c < l.size() && c < 60; ++c)
            for (int r = 0; r < 8; ++r) {
                const uint8_t bits = wm::topaz::row(static_cast<unsigned char>(l[c]), r);
                if (!bits) continue;
                for (int b = 0; b < 8; ++b)
                    if (bits & (0x80 >> b)) rect(tx + (int(c) * 8 + b) * sc, ty + i * rowH + r * 2 * sc, tx + (int(c) * 8 + b + 1) * sc - 1, ty + i * rowH + (r * 2 + 2) * sc - 1, ink);
            }
    }
    rect(barX0_, barY0_, barX1_, barY1_, lo);
    if (over > 0) {
        const int track = barY1_ - barY0_;
        const int thumb = std::max(16 * sc, track * infoVis_ / std::max(1, infoTotal_));
        const int ty0 = barY0_ + (track - thumb) * scroll_ / over;
        for (int y = ty0; y < ty0 + thumb; ++y) rect(barX0_ + sc, y, barX1_ - sc, y, mixc(T().btn, scalec(T().btn, 0.8), double(y - ty0) / thumb));
        rect(barX0_ + sc, ty0, barX1_ - sc, ty0 + sc - 1, mixc(T().btn, dm::Rgb{255, 255, 255}, 0.6));
        rect(barX0_ + sc, ty0 + thumb - sc, barX1_ - sc, ty0 + thumb - 1, scalec(T().btn, 0.55));
    }
}

int MenuSkin::infoGadget(int n) const {
    static const char* const kTitle[3] = {"ABOUT ACID", "EXTRA INFO", "ABOUT X86-64 PORTING"};
    for (int i = 0; i < int(gs_.size()); ++i) if (upper(gs_[size_t(i)].text) == kTitle[std::clamp(n, 0, 2)]) return i;
    return -1;
}

void MenuSkin::drawPong(const amiga::Machine& m, int W, int H, std::vector<dm::Rgb>& out) {
    constexpr int FW = amiga::Machine::kFbWidth, FH = amiga::Machine::kFbHeight;
    if (kPongY + kPongLines > FH || kPongX + kPongW > FW) return;
    const auto& fb = m.framebuffer();
    const auto& spr = m.spriteMask();
    const bool hs = spr.size() == fb.size();
    const PongBox box = pongBox(W, H);
    const double u = box.u;                          // (the pong is a little smaller than its area: 2026-11-29)
    const int pw = box.w, ph = box.h, px0 = box.x0, py0 = box.y0;
    // the game's pong can be read: at least 4 colours (not sprites) in 16 x 12 samples, none on more than 3/4 of
    // them. Not so while it is black or of one colour (a page loading, the dark of a fade, 2026-11-30)
    bool readable = false;
    {
        uint32_t seen[32]; int cnt[32] = {}, nd = 0, top = 0, ns = 0;
        for (int j = 0; j < 12; ++j)
            for (int i = 0; i < 16; ++i) {
                const int x = 4 + i * (kPongW / 2 - 8) / 15, y = 3 + j * (kPongLines - 6) / 11;
                const size_t k = size_t(kPongY + y) * FW + kPongX + x * 2;
                if (hs && (spr[k] || spr[k + 1])) continue;
                const uint32_t c = fb[k] & 0xFFFFFF;
                ++ns;
                int q = 0;
                while (q < nd && seen[q] != c) ++q;
                if (q == nd) { if (nd == 32) continue; seen[nd++] = c; }
                top = std::max(top, ++cnt[q]);
            }
        readable = ns >= 64 && nd >= 4 && top * 4 <= ns * 3;
    }
    // the page that loads a track (list 9), or a pong that cannot be read: the pong as last shown
    const bool loading = li_ == 9 || liNow_ == 9;
    const bool freeze = (loading || !readable) && snapW_ == pw && snapH_ == ph && !pongSnap_.empty();
    // the pong over a piece of the last track: where it is in the track (searched again when the check fails)
    const uint32_t bmp = trackBmp_ ? trackBmp_ : game().lastTrackBmp;
    const RemasterTrack* art = (bmp && Remaster::instance().indexed()) ? Remaster::instance().track(m, bmp) : nullptr;
    // after a race the menus use the chip memory of the track: the track there is no longer recognised, the last
    // remastered track read is the one the pong shows (its place is checked against the picture below)
    if (!art && Remaster::instance().indexed()) art = Remaster::instance().last();
    if (art && art->n != trackN_) { trackN_ = art->n; trackOx_ = -1; pongKey_ = 0; }
    auto trackIdx = [&](int x, int y) {
        const size_t i = size_t(y) * kTrkStride + size_t(x >> 3);
        const int sh = 7 - (x & 7);
        const uint8_t* p = art->planes;
        return ((p[i] >> sh) & 1) | ((p[i + kTrkPlane] >> sh) & 1) << 1 | ((p[i + 2 * kTrkPlane] >> sh) & 1) << 2 | ((p[i + 3 * kTrkPlane] >> sh) & 1) << 3;
    };
    if (art && art->planes) {
        // samples of the pong (not sprites)
        struct S { int x, y; uint32_t c; };
        std::vector<S> sm;
        for (int j = 0; j < 12; ++j)
            for (int i = 0; i < 16; ++i) {
                const int x = 4 + i * (kPongW / 2 - 8) / 15, y = 3 + j * (kPongLines - 6) / 11;     // lores pixel, line
                const size_t k = size_t(kPongY + y) * FW + kPongX + x * 2;
                if (hs && (spr[k] || spr[k + 1])) continue;
                sm.push_back({x, y, fb[k] & 0xFFFFFF});
            }
        auto fits = [&](int ox, int oy, uint32_t* col, size_t upto) {
            uint32_t c[16]; std::fill(c, c + 16, 0xFFFFFFFFu);
            size_t bad = 0;
            for (size_t k = 0; k < upto; ++k) {
                const int idx = trackIdx(ox + sm[k].x, oy + sm[k].y);
                if (c[idx] == 0xFFFFFFFFu) c[idx] = sm[k].c;
                else if (c[idx] != sm[k].c && ++bad > upto / 32) return false;
            }
            if (col) std::copy(c, c + 16, col);
            return true;
        };
        // (a pong that cannot be read fits any place of the track: no place then, and no search)
        if (trackOx_ >= 0 && (!readable || !fits(trackOx_, trackOy_, idxCol_, sm.size()))) trackOx_ = -1;
        uint64_t sk = 0xcbf29ce484222325ULL;
        for (const auto& q : sm) sk = fnv(sk, uint64_t(q.c) << 20 | uint64_t(q.x) << 10 | uint64_t(q.y));
        // searched once per picture of the pong (the picture of the cars is no track: not searched again)
        if (readable && trackOx_ < 0 && sm.size() >= 64 && sk != pongKey_) {
            pongKey_ = sk;
            for (int oy = 0; oy + kPongLines <= kTrkH && trackOx_ < 0; ++oy)
                for (int ox = 0; ox + kPongW / 2 <= kTrkW; ++ox)
                    if (fits(ox, oy, nullptr, 12) && fits(ox, oy, idxCol_, sm.size())) { trackOx_ = ox; trackOy_ = oy; break; }
        }
    } else trackOx_ = -1;
    const bool onTrack = art && trackOx_ >= 0 && !art->px.empty();
    // the game's picture of the four cars (its own background of the pong before a race): our wallpaper in its
    // place (2026-11-29). It is recognised by 16 x 12 samples (not sprites) learned while no race has been run
    // (taken again when the picture is brighter: the menus fade in), then matched at any light (the game's fades:
    // the ratio of the samples to the learned ones is the light of the wallpaper)
    bool photo = false;
    int light = 256;
    if (!onTrack && hs) {                            // (without the sprite mask the paddles could not be told apart)
        uint32_t cur[192]; bool vis[192];
        double sum = 0; int n = 0;
        for (int j = 0; j < 12; ++j)
            for (int i = 0; i < 16; ++i) {
                const int q = j * 16 + i;
                const int x = 4 + i * (kPongW / 2 - 8) / 15, y = 3 + j * (kPongLines - 6) / 11;
                const size_t k = size_t(kPongY + y) * FW + kPongX + x * 2;
                vis[q] = !(hs && (spr[k] || spr[k + 1]));
                cur[q] = fb[k] & 0xFFFFFF;
                if (vis[q]) { sum += (cur[q] >> 16 & 255) + (cur[q] >> 8 & 255) + (cur[q] & 255); ++n; }
            }
        const double mean = n ? sum / n : 0;
        if (!bmp && n >= 64 && mean > 0 && mean >= photoRefMean_ * 0.995) {
            for (int q = 0; q < 192; ++q) if (vis[q]) { photoRef_[q] = cur[q]; photoHas_[q] = true; }
            photoRefMean_ = std::max(photoRefMean_, mean);
        }
        double sc = 0, sr = 0; int m2 = 0;
        for (int q = 0; q < 192; ++q)
            if (vis[q] && photoHas_[q]) {
                sc += (cur[q] >> 16 & 255) + (cur[q] >> 8 & 255) + (cur[q] & 255);
                sr += (photoRef_[q] >> 16 & 255) + (photoRef_[q] >> 8 & 255) + (photoRef_[q] & 255);
                ++m2;
            }
        if (m2 >= 48 && sr > 0) {
            const double k = sc / sr;
            int ok = 0;
            for (int q = 0; q < 192; ++q) {
                if (!(vis[q] && photoHas_[q])) continue;
                bool good = true;
                for (int sh = 0; sh <= 16; sh += 8)
                    if (std::abs(int(cur[q] >> sh & 255) - int((photoRef_[q] >> sh & 255) * k)) > 20) good = false;
                ok += good;
            }
            photo = ok * 10 >= m2 * 9;
            light = std::clamp(int(std::lround(k * 256)), 0, 256);
        }
    }
    // the wallpaper enlarged "sharp bilinear" (whole pixels, a soft step one output pixel wide between them), once
    // per size
    if (wallW_ != pw || wallH_ != ph) {
        wallW_ = pw; wallH_ = ph;
        std::vector<int> xi, xa, yi, ya;
        auto table = [](int out, int src, std::vector<int>& I, std::vector<int>& A) {
            I.resize(size_t(out)); A.resize(size_t(out));
            const double k = out / double(src);
            for (int X = 0; X < out; ++X) {
                const double fs = (X + 0.5) / k - 0.5;
                int i = int(std::floor(fs));
                double f = std::clamp((fs - i - 0.5) * k + 0.5, 0.0, 1.0);
                if (i < 0) { i = 0; f = 0; }
                if (i >= src - 1) { i = src - 2; f = 1; }
                I[size_t(X)] = i; A[size_t(X)] = int(std::lround(f * 256));
            }
        };
        table(pw, kWallW, xi, xa); table(ph, kWallH, yi, ya);
        auto at = [](int x, int y) { const uint8_t b = kWallPx[(size_t(y) * kWallW + x) >> 1]; return kWallPal[x & 1 ? b & 15 : b >> 4]; };
        wall_.resize(size_t(pw) * ph);
        for (int Y = 0; Y < ph; ++Y)
            for (int X = 0; X < pw; ++X) {
                const int wx = xi[size_t(X)], wy = yi[size_t(Y)], bx = xa[size_t(X)], by = ya[size_t(Y)];
                const uint32_t a = at(wx, wy), b = at(wx + 1, wy), c = at(wx, wy + 1), d = at(wx + 1, wy + 1);
                auto ch = [&](int sh) {
                    const int t = int((a >> sh) & 255) * (256 - bx) + int((b >> sh) & 255) * bx;
                    const int bt = int((c >> sh) & 255) * (256 - bx) + int((d >> sh) & 255) * bx;
                    return uint8_t((t * (256 - by) + bt * by + 32768) >> 16);
                };
                wall_[size_t(Y) * pw + X] = dm::Rgb{ch(16), ch(8), ch(0)};
            }
    }
    // per column and per row of the output: the pixel / line of the pong and the weights of the smooth enlargement
    // (fixed point, worked out once per size: 0.4.3 feedback, the menus were slow)
    if (int(pxL_.size()) != pw || int(pyL_.size()) != ph) {
        pxL_.resize(size_t(pw)); pxA_.resize(size_t(pw)); pxF_.resize(size_t(pw));
        pyL_.resize(size_t(ph)); pyA_.resize(size_t(ph)); pyF_.resize(size_t(ph));
        for (int X = 0; X < pw; ++X) {
            const double fx = X / u;
            const double gx = std::clamp(fx - 0.5, 0.0, kPongW - 1.001);
            pxL_[size_t(X)] = int(gx); pxA_[size_t(X)] = int((gx - int(gx)) * 256); pxF_[size_t(X)] = std::clamp(int(fx), 0, kPongW - 1);
        }
        for (int Y = 0; Y < ph; ++Y) {
            const double fy = Y / u / 2.0;
            const double gy = std::clamp(fy - 0.5, 0.0, kPongLines - 1.001);
            pyL_[size_t(Y)] = int(gy); pyA_[size_t(Y)] = int((gy - int(gy)) * 256); pyF_[size_t(Y)] = std::clamp(int(fy), 0, kPongLines - 1);
        }
    }
    parallelRows(ph, [&](int ya, int yb) {
        for (int Y = ya; Y < yb; ++Y) {
            const int oyy = py0 + Y;
            if (oyy < 0 || oyy >= H) continue;
            dm::Rgb* o = &out[size_t(oyy) * W];
            const int ly = pyF_[size_t(Y)], y0 = pyL_[size_t(Y)], ay = pyA_[size_t(Y)];
            const uint32_t* r0 = &fb[size_t(kPongY + y0) * FW + kPongX];
            const uint32_t* r1 = &fb[size_t(kPongY + y0 + 1) * FW + kPongX];
            const uint8_t* sr = hs ? &spr[size_t(kPongY + ly) * FW + kPongX] : nullptr;
            const uint32_t* fr = &fb[size_t(kPongY + ly) * FW + kPongX];
            for (int X = 0; X < pw; ++X) {
                const int ox = px0 + X;
                if (ox < 0 || ox >= W) continue;
                const int lx = pxF_[size_t(X)];
                if (sr && sr[lx]) { o[ox] = rgbc(fr[lx]); continue; }      // the ball and the paddles: sharp
                if (freeze) { o[ox] = pongSnap_[size_t(Y) * pw + X]; continue; }
                if (photo) {
                    const dm::Rgb w = wall_[size_t(Y) * pw + X];
                    o[ox] = light >= 256 ? w : dm::Rgb{uint8_t(w.r * light >> 8), uint8_t(w.g * light >> 8), uint8_t(w.b * light >> 8)};
                    continue;
                }
                if (onTrack) {
                    const int tx = trackOx_ + lx / 2, ty = trackOy_ + ly;
                    // drawn by the game (the text of a billboard): a colour of the track seen in the samples, not the
                    // one there; a colour not in the samples is the track's (2026-11-30: kerbs turned black)
                    const uint32_t want = idxCol_[trackIdx(tx, ty)];
                    if (want != 0xFFFFFFFFu && (fr[lx] & 0xFFFFFF) != want) { o[ox] = rgbc(fr[lx]); continue; }
                    const double fx = X / u, fy = Y / u / 2.0;
                    const int ax = std::clamp(int(trackOx_ * 4 + fx * 2), 0, art->w - 1), ay2 = std::clamp(int(trackOy_ * 4 + fy * 4), 0, art->h - 1);
                    o[ox] = rgbc(art->px[size_t(ay2) * art->w + ax]);
                    continue;
                }
                // the picture of the game enlarged smoothly (bilinear between pixels and lines)
                const int x0 = pxL_[size_t(X)], ax = pxA_[size_t(X)];
                const uint32_t a = r0[x0], b = r0[x0 + 1], c = r1[x0], d = r1[x0 + 1];
                auto ch = [&](int sh) {
                    const int t = int((a >> sh) & 255) * (256 - ax) + int((b >> sh) & 255) * ax;
                    const int bt = int((c >> sh) & 255) * (256 - ax) + int((d >> sh) & 255) * ax;
                    return uint8_t((t * (256 - ay) + bt * ay + 32768) >> 16);
                };
                o[ox] = dm::Rgb{ch(16), ch(8), ch(0)};
            }
        }
    });
    // the pong as shown, kept for the frames it cannot be read (not the ball and the paddles: under them the last
    // picture seen there stays)
    if (!freeze && readable && !loading) {
        const bool fresh = snapW_ != pw || snapH_ != ph || pongSnap_.size() != size_t(pw) * ph;
        if (fresh) { pongSnap_.assign(size_t(pw) * ph, dm::Rgb{0, 0, 0}); snapW_ = pw; snapH_ = ph; }
        parallelRows(ph, [&](int ya, int yb) {
            for (int Y = ya; Y < yb; ++Y) {
                const int oyy = py0 + Y;
                if (oyy < 0 || oyy >= H) continue;
                const uint8_t* sr = hs ? &spr[size_t(kPongY + pyF_[size_t(Y)]) * FW + kPongX] : nullptr;
                for (int X = 0; X < pw; ++X) {
                    const int ox = px0 + X;
                    if (ox < 0 || ox >= W || (!fresh && sr && sr[pxF_[size_t(X)]])) continue;
                    pongSnap_[size_t(Y) * pw + X] = out[size_t(oyy) * W + ox];
                }
            }
        });
    }
    // the recessed frame on its top and sides (2026-11-29: the same on both sides), 4 rings from the outside in:
    // the tint darkened twice, darker, almost black
    Canvas cv{out, W, H};
    const dm::Rgb ring[4] = {scalec(T().tint, 0.55), scalec(T().tint, 0.55), scalec(T().tint, 0.4), dm::Rgb{0x1C, 0x14, 0x14}};
    const int r = box.ring, fx0 = px0 - box.frame, fx1 = px0 + pw + box.frame, fy0 = py0 - box.frame;
    for (int k = 0; k < 4; ++k) {
        const int a = k * r;
        cv.rect(fx0 + a, fy0 + a, fx1 - fx0 - 2 * a, r, ring[k]);
        cv.rect(fx0 + a, fy0 + a, r, H - fy0 - a, ring[k]);
        cv.rect(fx1 - a - r, fy0 + a, r, H - fy0 - a, ring[k]);
    }
}

// the animation of the side bands (2026-11-29), from the CSS the player showed:
//   "rainbow wave": each letter goes up 10 px and back in 2 s (ease-in-out), the next letter 0.1 s later
//   "glitch distortion": a red and a cyan copy behind the text, moved by keyframes every 20% of 2 s (ease), the
//   cyan one played backwards
// (CSS pixels of a 36 px font: scaled to the letters of the band, 7 rows high as a capital of 26 px)
namespace {
double cubicBezier(double x, double p1x, double p1y, double p2x, double p2y) {
    double lo = 0, hi = 1;
    for (int i = 0; i < 24; ++i) {
        const double t = (lo + hi) / 2, bx = 3 * (1 - t) * (1 - t) * t * p1x + 3 * (1 - t) * t * t * p2x + t * t * t;
        (bx < x ? lo : hi) = t;
    }
    const double t = (lo + hi) / 2;
    return 3 * (1 - t) * (1 - t) * t * p1y + 3 * (1 - t) * t * t * p2y + t * t * t;
}
double waveAt(double t, int letter) {
    const double p = std::fmod(std::fmod(t - 0.1 * letter, 2.0) + 2.0, 2.0) / 2.0;
    return -10.0 * cubicBezier(p < 0.5 ? p * 2 : 2 - 2 * p, 0.42, 0, 0.58, 1);
}
void glitchAt(double t, bool reverse, const int (*key)[2], double& x, double& y) {
    double p = std::fmod(t, 2.0) / 2.0;
    if (reverse) p = 1 - p;
    const int sg = std::min(4, int(p * 5));
    const double f = cubicBezier(p * 5 - sg, 0.25, 0.1, 0.25, 1);
    x = key[sg][0] + (key[sg + 1][0] - key[sg][0]) * f;
    y = key[sg][1] + (key[sg + 1][1] - key[sg][1]) * f;
}
constexpr int kGlitchTop[6][2] = {{0, 0}, {-3, -2}, {3, 1}, {-2, 2}, {2, -1}, {0, 0}};
constexpr int kGlitchBottom[6][2] = {{0, 0}, {3, 2}, {-3, -1}, {2, -2}, {-2, 1}, {0, 0}};
} // namespace

void MenuSkin::drawBands(int W, int H, std::vector<dm::Rgb>& out) {
    const PongBox box = pongBox(W, H);
    const int bw = box.bandW, ph = box.areaH, py0 = box.areaY;
    if (bw < 8) return;
    // the strip: "REMASTERED" repeated, glyphs bw * 0.4 high; colour numbers: 0 the tint, 1-8 the rows of the
    // letters, 9 the red copy, 10 the cyan one
    const int sb = std::max(1, int(bw * 0.4 / 8));
    static const std::string word = "REMASTERED  ";
    const int len = int(word.size()) * 8 * sb;
    if (bandW_ != bw || bandLen_ != len) { bandW_ = bw; bandLen_ = len; band_.assign(size_t(len) * bw, 0); }
    else std::fill(band_.begin(), band_.end(), uint8_t(0));
    dm::Rgb lut[11];
    lut[0] = T().tint;
    for (int gy = 0; gy < 8; ++gy) lut[1 + gy] = scalec(mixc(T().sub0, T().sub1, gy / 7.0), 0.5);
    lut[9] = mixc(T().tint, dm::Rgb{0xEF, 0x44, 0x44}, 0.55);
    lut[10] = mixc(T().tint, dm::Rgb{0x22, 0xD3, 0xEE}, 0.55);
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - bandClock_).count();
    const double k = 7.0 * sb / 26.0;                // output pixels a CSS pixel
    const int across0 = (bw - 8 * sb) / 2;
    double rx, ry, cx, cy;
    glitchAt(t, false, kGlitchTop, rx, ry);
    glitchAt(t, true, kGlitchBottom, cx, cy);
    // along the strip: the text from its start; across: the glyph's rows (top at the left); a CSS move up is a
    // move towards the left of the strip
    auto letter = [&](int i, double ox, double oy, int colour) {
        const int ch = static_cast<unsigned char>(word[size_t(i)]);
        if (ch <= 32 || ch > 127) return;
        const int a0 = int(std::lround(i * 8 * sb + ox * k)), c0 = int(std::lround(across0 + (waveAt(t, i) + oy) * k));
        for (int gy = 0; gy < 8; ++gy) {
            const uint8_t g0 = wm::kFont8[ch - 32][gy];
            const uint16_t g = uint16_t(g0 << 1 | g0);
            const uint8_t col = uint8_t(colour ? colour : 1 + gy);
            const int cA = std::max(0, c0 + gy * sb), cB = std::min(bw, c0 + (gy + 1) * sb);
            if (cA >= cB) continue;
            for (int gx = 0; gx < 9; ++gx) {
                if (!(g >> (8 - gx) & 1)) continue;
                for (int aa = 0; aa < sb; ++aa) {
                    const int along = ((a0 + gx * sb + aa) % len + len) % len;
                    uint8_t* row = &band_[size_t(along) * bw];
                    std::fill(row + cA, row + cB, col);
                }
            }
        }
    };
    for (int i = 0; i < int(word.size()); ++i) letter(i, rx, ry, 9);
    for (int i = 0; i < int(word.size()); ++i) letter(i, cx, cy, 10);
    for (int i = 0; i < int(word.size()); ++i) letter(i, 0, 0, 0);
    const int step = std::max(1, int(H / double(kRefH)));
    const int off = int((frame_ * step) % uint64_t(len));
    for (int y = 0; y < ph; ++y) {
        dm::Rgb* o = &out[size_t(py0 + y) * W];
        // left: reads from the bottom up and moves down; right: reads from the top down and moves up (0.4.4
        // feedback: the opposite of the 0.4.2 movement, as a marquee: the words come in from where they are read)
        const int aL = ((len - 1 - (((y - off) % len + len) % len)) + len) % len;
        const int aR = (y + off) % len;
        const uint8_t* sl = &band_[size_t(aL) * bw];
        const uint8_t* sr = &band_[size_t(aR) * bw];
        for (int x = 0; x < bw; ++x) { o[x] = lut[sl[x]]; o[W - 1 - x] = lut[sr[x]]; }
    }
}

int MenuSkin::focusIdx(const amiga::Machine& m, uint32_t a5) const {
    if (!a5) return -1;
    const uint32_t lists = m.peek32(a5 - 31864);
    const int li = m.peek16(a5 - 32624);
    if (!lists || li < 0 || li >= 10) return -1;
    const uint32_t hdr = lists + uint32_t(li) * 32, arr = m.peek32(hdr + 4), cur = m.peek32(hdr + 22);
    if (!arr || cur < arr || (cur - arr) % 32) return -1;
    return int((cur - arr) / 32);
}

bool MenuSkin::navigate(amiga::Machine& m, uint32_t a5, int dir) {
    if (!a5 || !have_ || layoutW_ == 0) return false;
    const uint32_t lists = m.peek32(a5 - 31864);
    const int li = m.peek16(a5 - 32624);
    if (!lists || li != li_) return false;
    // the places a controller can choose: every button, and in SELECT CARS the picture and the colour of a car
    struct T { int idx; double x, y, w, h; };
    std::vector<T> ts;
    const int bh = std::max(1, int(20 * layoutH_ / double(kRefH)));
    for (const auto& g : gs_) {
        if (g.off || !(g.clickable || g.image)) continue;
        if (g.name >= 0) {
            const int nh = std::min(g.oh / 3, bh);
            ts.push_back({g.idx, double(g.ox), double(g.oy), double(g.ow), double(g.oh - nh)});
            ts.push_back({g.name, double(g.ox), double(g.oy + g.oh - nh), double(g.ow), double(nh)});
        } else ts.push_back({g.idx, double(g.ox), double(g.oy), double(g.ow), double(g.oh)});
    }
    if (ts.empty()) return false;
    const int cur = focusIdx(m, a5);
    const T* from = nullptr;
    for (const auto& t : ts) if (t.idx == cur) { from = &t; break; }
    int to = -1;
    if (!from) to = ts[0].idx;
    else {
        // 0.5.3 feedback: left / right stay on the row (SELECT CARS: from OK to CLASSIC, not up to the colours;
        // the track selection: from NEXT PAGE to the button beside it, not down to the tracks), and at the end of a
        // row nothing moves. Up / down: the places overlapping the column first, then the nearest in that direction.
        const bool vert = dir < 2;
        const double fx = from->x + from->w / 2, fy = from->y + from->h / 2;
        auto along = [&](const T& t) {
            const double tx = t.x + t.w / 2, ty = t.y + t.h / 2;
            switch (dir) { case 0: return fy - ty; case 1: return ty - fy; case 2: return fx - tx; default: return tx - fx; }
        };
        auto overlaps = [&](const T& t) {                // the spans across the direction share some pixels
            const double a0 = vert ? from->x : from->y, a1 = vert ? from->x + from->w : from->y + from->h;
            const double b0 = vert ? t.x : t.y, b1 = vert ? t.x + t.w : t.y + t.h;
            return std::min(a1, b1) - std::max(a0, b0) > 1;
        };
        double best = 1e18;
        for (const auto& t : ts) {                       // first pass: overlapping places only
            if (&t == from || along(t) <= 1 || !overlaps(t)) continue;
            const double tx = t.x + t.w / 2, ty = t.y + t.h / 2;
            const double score = along(t) + 0.01 * (vert ? std::abs(tx - fx) : std::abs(ty - fy));
            if (score < best) { best = score; to = t.idx; }
        }
        if (to < 0 && vert) {                            // up / down with nothing straight above or below
            for (const auto& t : ts) {
                if (&t == from || along(t) <= 1) continue;
                const double tx = t.x + t.w / 2;
                const double score = along(t) + 3 * std::abs(tx - fx);
                if (score < best) { best = score; to = t.idx; }
            }
        }
    }
    if (to < 0) return false;
    const uint32_t hdr = lists + uint32_t(li) * 32, arr = m.peek32(hdr + 4);
    m.poke32(hdr + 22, arr + uint32_t(to) * 32);
    return true;
}

int MenuSkin::pointerBottom(int H) const {
    if (!pong_ || li_ == 2) return H - 1;                // (README FILES: the text in place of the pong, its scroll bar)
    return std::max(0, H - int(std::lround(kPongRefH * (H / double(kRefH)))) - 1);
}

bool MenuSkin::render(amiga::Machine& m, uint32_t a5, int W, int H, int& px, int& py, std::vector<dm::Rgb>& out, bool followGame) {
    if (!active(m, a5)) return false;
    ++frame_;
    trackFile_ = int16_t(m.peek16(a5 + uint32_t(-32636)));
    gPortHidFrame = m.frameCount();                  // (the game's page may go dark: still ours, see active)
    constexpr int FW = amiga::Machine::kFbWidth, FH = amiga::Machine::kFbHeight;
    const auto& fb = m.framebuffer();
    const auto& spr = m.spriteMask();
    const uint32_t lists = m.peek32(a5 - 31864);
    const int liRaw = int16_t(m.peek16(a5 - 32624));
    const int li = liRaw >= 0 && liRaw < 10 ? liRaw : -1;      // (-1: no list of the menus yet, the game is loading)
    liNow_ = li;
    const uint32_t arr = li >= 0 ? m.peek32(lists + uint32_t(li) * 32 + 4) : 0;
    gNoListFrames = arr ? 0 : gNoListFrames + 1;
    const int n = arr ? std::min(64, int(m.peek32(lists + uint32_t(li) * 32) / 32)) : 0;   // (0: the list not made yet)

    // fingerprint of the page: gadget list, its texts, the pixels of the menu window (not the sprites)
    uint64_t key = fnv(0xcbf29ce484222325ULL, uint64_t(li) << 8 | uint64_t(n));
    int bottom = 0;
    for (int i = 0; i < n; ++i) {
        const uint32_t a = arr + uint32_t(i) * 32;
        for (uint32_t k = 0; k < 32; k += 2) key = fnv(key, m.peek16(a + k));
        bottom = std::max(bottom, int(int16_t(m.peek16(a + 2))) + int(int16_t(m.peek16(a + 6))));
        const uint32_t tp = m.peek32(a + 24);
        if (tp > 0x1000 && tp < 0x3F0000) for (uint32_t k = 0; k < 48; ++k) key = fnv(key, m.peek8(tp + k));
    }
    if (li == 5) {                                   // SELECT CARS: the vehicles shown (drawn from their files)
        const uint32_t tab = m.peek32(a5 - 32230);
        if (tab >= 0x1000 && tab < 0x1000000) for (uint32_t c = 0; c < 8; ++c) key = fnv(key, m.peek16(tab + c * 14 + 4));
    }
    const uint64_t keyG = key;
    const bool hs = spr.size() == fb.size();
    // the game's pointer is drawn into the picture (not a sprite): its box is left out
    const int gpx = kMenuX + int16_t(m.peek16(kPtrX)), gpy = kMenuY + int16_t(m.peek16(kPtrY));
    // (it sits on a centre of a button or out of the way, and is drawn a frame or two late: every such place)
    std::vector<uint8_t> ptrMask(size_t(std::max(1, bottom + 1)) * kPongW, 0);
    auto maskAt = [&](int px, int py) {
        for (int y = std::max(0, py - kMenuY - 4); y < std::min(bottom + 1, py - kMenuY + 20); ++y)
            for (int x = std::max(0, px - kMenuX - 4); x < std::min(kPongW, px - kMenuX + 36); ++x) ptrMask[size_t(y) * kPongW + size_t(x)] = 1;
    };
    maskAt(gpx, gpy); maskAt(kMenuX + 604, kMenuY + 2);
    maskAt(prevPx_, prevPy_);                         // (drawn where it was a frame ago)
    prevPx_ = gpx; prevPy_ = gpy;
    for (int i = 0; i < n; ++i) {
        const uint32_t a = arr + uint32_t(i) * 32;
        if (m.peek16(a + 8) == 0) continue;
        maskAt(kMenuX + int16_t(m.peek16(a)) + int16_t(m.peek16(a + 4)) / 2, kMenuY + int16_t(m.peek16(a + 2)) + int16_t(m.peek16(a + 6)) / 2);
    }
    std::vector<uint32_t> seenCols;
    for (int y = kMenuY; y < std::min(FH, kMenuY + bottom + 1); ++y)
        for (int x = kMenuX; x < kMenuX + kPongW && x < FW; ++x) {
            const size_t k = size_t(y) * FW + x;
            if (ptrMask[size_t(y - kMenuY) * kPongW + size_t(x - kMenuX)]) continue;
            if (!hs || !spr[k]) {         // (the cars of the leaderboard are sprites drawn every frame: 0.5.0)
                // the white of the game's own highlight counts as the grey of the texts: moving the choice (the
                // pointer of the PC puts the game's on the gadget) does not make the page be read again
                // Colours by order of first appearance, not by value: the game fades its pages in and out (the
                // palette dimmed step by step over ~40 frames: 0.5.0 feedback, a page was taken only when two frames
                // of the fade happened to be equal); the page is the same through the fade
                uint32_t c = fb[k] & 0xFFFFFF;
                if (c == 0xFFFFFF) c = 0x555555;
                size_t ci = 0;
                while (ci < seenCols.size() && seenCols[ci] != c) ++ci;
                if (ci == seenCols.size() && seenCols.size() < 64) seenCols.push_back(c);
                key = fnv(key, ci);
            }
        }
    // a new page is taken when it has lasted two frames (and at once the first time, or when the list changed)
    if (!have_) { pendingKey_ = key; pendingN_ = 2; }
    else if (key != key_) { if (key == pendingKey_) ++pendingN_; else { pendingKey_ = key; pendingN_ = 1; } }
    // a new page is built by the program over a few frames (placeholder texts, the cars and names of the previous
    // page: 0.5.0 feedback): it is taken only once it has stayed the same for kNewPage frames; the old page stays
    // on the screen meanwhile (and fades into the new one: us/game_main.cpp)
    if (std::getenv("US_KEYDBG")) {
        static std::vector<uint32_t> prevFb; int x0 = 9999, y0 = 9999, x1 = -1, y1 = -1;
        if (prevFb.size() == fb.size()) for (int y = kMenuY; y < kMenuY + bottom + 1; ++y) for (int x = kMenuX; x < kMenuX + kPongW; ++x) { const size_t k = size_t(y) * FW + x; if (fb[k] != prevFb[k] && !(hs && spr[k]) && !ptrMask[size_t(y - kMenuY) * kPongW + size_t(x - kMenuX)]) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); } }
        prevFb = fb;
        std::fprintf(stderr, "key li %d li_ %d keyG %016llx n %d changed %d,%d-%d,%d ptr %d,%d\n", li, li_, (unsigned long long)keyG, pendingN_, x0, y0, x1, y1, gpx, gpy);
    }
    static const int kNewPage = std::getenv("US_NEWPAGE") ? std::atoi(std::getenv("US_NEWPAGE")) : 3;
    // The game fades its pages out and in (the palette, ~15 frames each way, black between): the brightness of the
    // menu now, from its background ($CAA at full light; sampled). A new page is drawn by the program while it fades
    // out (placeholder texts, the cars of the last page: 0.5.0 feedback) and is final when it fades in: a new page
    // is taken only while the light rises or is full, and the picture is dimmed as the game's (a soft change of
    // page, as the original).
    double bright = 1.0;
    {
        int hist[16] = {}; uint32_t col[16] = {}; int nc = 0;
        for (int y = kMenuY + 1; y < std::min(FH, kMenuY + std::max(2, bottom)); y += 5)
            for (int x = kMenuX + 1; x < kMenuX + kPongW - 1 && x < FW; x += 7) {
                const size_t k = size_t(y) * FW + x;
                if (hs && spr[k]) continue;
                const uint32_t c = fb[k] & 0xFFFFFF;
                int i = 0;
                while (i < nc && col[i] != c) ++i;
                if (i == nc) { if (nc == 16) continue; col[nc++] = c; }
                ++hist[i];
            }
        int best = -1;
        for (int i = 0; i < nc; ++i) if (best < 0 || hist[i] > hist[best]) best = i;
        if (best >= 0) {
            const uint32_t c = col[best];
            const int r = int(c >> 16), g = int(c >> 8 & 255), b2 = int(c & 255);
            // the background ($CAA, dimmed: red above green = blue) or black
            if (c == 0) bright = 0.0;
            else if (r >= g && g == b2 && r - g <= 0x30) bright = std::min(1.0, r / 204.0);
        }
        if (bright < 0.5) { if (++darkFrames_ > 60) bright = 1.0; } else darkFrames_ = 0;   // not a fade: a page of its own
    }
    if (std::getenv("US_BRIGHTDBG")) std::fprintf(stderr, "bright f%llu li %d li_ %d %.2f\n", (unsigned long long)m.frameCount(), li, li_, bright);
    const bool rising = bright >= 0.97 || bright > lastBright_ + 0.01;
    lastBright_ = bright;
    // the old page is not shown again while the new one fades in: dark until the new page is taken
    if (li == li_) { sawDark_ = false; listWait_ = 0; }
    else { if (bright < 0.1) sawDark_ = true; ++listWait_; }
    // a new list is taken after the dark of the game's fade: some pages are drawn at full light before the game
    // fades out (README: 0.5.5 feedback, the new page was seen for a moment, then the fade); without a fade (a
    // page of the game that changes at once) after kNoFade frames
    constexpr int kNoFade = 30;
    const bool listReady = !have_ || li == li_ || sawDark_ || listWait_ > kNoFade;
    if (key != key_ && arr && pendingKey_ == key && pendingN_ >= (have_ && li != li_ ? kNewPage : 2) && (!have_ || li == li_ || rising) && listReady) {
        const auto t0 = std::chrono::steady_clock::now();
        if (std::getenv("US_SKINPROF")) {
            static std::vector<uint32_t> prevFb; int x0 = 9999, y0 = 9999, x1 = -1, y1 = -1;
            if (prevFb.size() == fb.size()) for (int y = kMenuY; y < kMenuY + 90; ++y) for (int x = kMenuX; x < kMenuX + kPongW; ++x) { const size_t k = size_t(y) * FW + x; if (fb[k] != prevFb[k] && !(hs && spr[k])) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); } }
            prevFb = fb;
            std::fprintf(stderr, "  CHANGED %d,%d-%d,%d ptr %d,%d\n", x0, y0, x1, y1, gpx, gpy);
        }
        if (std::getenv("US_SKINPROF")) { static uint64_t lastG = 0; std::fprintf(stderr, "  KEYCHANGE gadgets %d\n", int(keyG != lastG)); lastG = keyG; }
        readPage(m, a5, li, n, arr);
        if (std::getenv("US_SKINPROF")) std::fprintf(stderr, "  READPAGE %.2f\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        key_ = key; have_ = true;
    }
    if (!have_) return false;
    settled_ = li == li_;
    if (layoutW_ != W || layoutH_ != H) { layout(W, H); layerKey_ = 0; }

    // the gadget under the pointer of the PC (a controller in use: under the game's own pointer)
    int hover = -1, hoverName = -1;
    if (followGame && li == li_) {
        // the gadget the game would act on with the fire button (list + 22): moved by the port in this layout
        const int cur = focusIdx(m, a5);
        for (int i = 0; i < int(gs_.size()); ++i) {
            const Gad& g = gs_[size_t(i)];
            if (g.idx == cur && (g.clickable || g.image)) { hover = i; break; }
            if (g.name >= 0 && g.name == cur) { hover = i; hoverName = cur; break; }
        }
        if (hover < 0) for (int i = 0; i < int(gs_.size()); ++i) if (gs_[size_t(i)].lit && gs_[size_t(i)].clickable) { hover = i; break; }
        px = py = -1000;                             // the PC pointer is not drawn
        m.poke16(kShown, 0);                         // the game's pointer off: fire acts on the gadget chosen
        gPortHidFrame = m.frameCount();
    } else {
        const int bh = std::max(1, int(20 * H / double(kRefH)));
        for (int i = 0; i < int(gs_.size()); ++i) {
            const Gad& g = gs_[size_t(i)];
            if (!(g.clickable || g.image)) continue;
            if (px >= g.ox && py >= g.oy && px < g.ox + g.ow && py < g.oy + g.oh) {
                hover = i;
                if (g.name >= 0 && py >= g.oy + g.oh - std::min(g.oh / 3, bh)) hoverName = g.name;
            }
        }
    }
    hover_ = hover; hoverName_ = hoverName;
    hoverGad_ = hoverName >= 0 ? hoverName : (hover >= 0 ? gs_[size_t(hover)].idx : -1);
    lastPx_ = px; lastPy_ = py;
    if (li_ == 2) {                                  // README FILES: a page is always shown, the first one at first
        if (info_ < 0) { info_ = 0; scroll_ = 0; layerKey_ = 0; }
        if (followGame && infoUnder() >= 0 && infoUnder() != info_) openInfo(infoUnder());   // a controller: the page chosen
    }
    if (!followGame) {
        int tx = 604, ty = 2;                                 // out of the way: the title bar
        if (li == li_) {
            if (hoverName >= 0) {
                const uint32_t a = arr + uint32_t(hoverName) * 32;
                tx = int16_t(m.peek16(a)) + int16_t(m.peek16(a + 4)) / 2; ty = int16_t(m.peek16(a + 2)) + int16_t(m.peek16(a + 6)) / 2;
            } else if (hover >= 0) {
                const uint32_t a = arr + uint32_t(gs_[size_t(hover)].idx) * 32;
                tx = int16_t(m.peek16(a)) + int16_t(m.peek16(a + 4)) / 2; ty = int16_t(m.peek16(a + 2)) + int16_t(m.peek16(a + 6)) / 2;
            }
        }
        m.poke16(kPtrX, uint16_t(tx)); m.poke16(kPtrY, uint16_t(ty)); m.poke16(kLibX, uint16_t(tx)); m.poke16(kLibY, uint16_t(ty));
        m.poke16(kShown, 0xFFFF);                           // the game's pointer active (it is not shown: this picture replaces it)
    }
    if (thumbsPending_ && frame_ % 5 == 0 && thumbTries_ < 200) { ++thumbTries_; layerKey_ = 0; }
    if (layerKey_ != key_) thumbTries_ = layerKey_ == 0 ? thumbTries_ : 0;
    static const bool prof = std::getenv("US_SKINPROF") != nullptr;
    auto tA = std::chrono::steady_clock::now();
    auto lap = [&](const char* what) { if (!prof) return; const auto t = std::chrono::steady_clock::now(); std::fprintf(stderr, "  %s %.2f", what, std::chrono::duration<double, std::milli>(t - tA).count()); tA = t; };
    lap("read");
    // a remastered car read since the layer was made (CarArt reads them in the background): the layer again
    if (layerKey_ != key_ || layerW_ != W || layerH_ != H) {
        drawLayer(m, W, H);
        lap("LAYER");
        layerKey_ = key_; layerW_ = W; layerH_ = H;
    }
    out.resize(size_t(W) * H);
    std::copy(layer_.begin(), layer_.end(), out.begin());
    lap("copy");
    if (hover_ >= 0) drawLayer(m, W, H, hover_, &out);    // the gadget under the pointer (or chosen), over the copy
    if (li_ == 2 && info_ >= 0) { const int a = infoGadget(info_); if (a >= 0 && a != hover_) drawLayer(m, W, H, a, &out); }   // the page shown
    lap("hover");
    drawThumbs(W, H, out);                                // the track selection: thumbnails fading in and out
    if (li_ == 7) drawBoardCars(m, W, H, out);            // the leaderboard: the game's cars, live
    // the pong is the live picture of the game under the menu: not while a new page is waiting to be taken (0.5.0
    // feedback: after a race the pong of the old layout showed a piece of the original leaderboard)
    // (0.5.3 feedback: as in the original, between two pages that both keep the pong only the menu area fades: the
    // pong and the side bands stay as they are)
    const bool pongNow = kMenuY + bottom <= kPongY + 2;
    const bool keepPong = pong_ && (li == li_ || pongNow);
    if (keepPong) { drawPong(m, W, H, out); lap("pong"); }
    if (pong_) { drawBands(W, H, out); lap("bands"); }
    if (prof) std::fprintf(stderr, "\n");
    if (li_ != 2) { info_ = -1; dragging_ = false; }
    if (info_ >= 0) drawInfo(W, H, out);             // README FILES: the page in place of the pong
    // the fade of the game's pages (above)
    if (sawDark_ && li != li_) bright = 0.0;
    if (bright < 0.99) {
        const double t = std::clamp(bright, 0.0, 1.0);
        const unsigned kk = unsigned(std::lround(t * t * (3 - 2 * t) * 256));
        const int fadeH = keepPong ? std::max(0, H - int(std::lround(kPongRefH * (H / double(kRefH))))) : H;
        parallelRows(fadeH, [&](int ya, int yb) {
            for (size_t i = size_t(ya) * W; i < size_t(yb) * W; ++i) { auto& p = out[i]; p.r = uint8_t(p.r * kk >> 8); p.g = uint8_t(p.g * kk >> 8); p.b = uint8_t(p.b * kk >> 8); }
        });
    }
    // the pointer of the PC
    static const char* kArrow[] = {"X.........", "XX........", "XWX.......", "XWWX......", "XWWWX.....", "XWWWWX....", "XWWWWWX...",
                                   "XWWWWWWX..", "XWWWWWWWX.", "XWWWWXXXXX", "XWWXWX....", "XWX.XWX...", "XX..XWX...", "X....XWX..", ".....XWX..", "......X..."};
    Canvas cv{out, W, H};
    const int ps = std::max(1, int(2 * H / double(kRefH)));
    for (int j = 0; j < 16; ++j)
        for (int i = 0; i < 10; ++i) {
            const char c = kArrow[j][i];
            if (c != '.') cv.rect(px + i * ps, py + j * ps, ps, ps, c == 'X' ? dm::Rgb{0, 0, 0} : dm::Rgb{255, 255, 255});
        }
    return true;
}

} // namespace us

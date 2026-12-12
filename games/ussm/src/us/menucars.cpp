// SPDX-License-Identifier: GPL-3.0-or-later
#include "us/menucars.h"
#include "us/carart.h"
#include "us/game.h"
#include "us/files.h"
#include "formats/crm.h"
#include <mutex>
#include <algorithm>
#include <cmath>
#include <array>
#include <fstream>
#include <iterator>
#include <map>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <filesystem>

namespace us {

namespace {
std::string gVehicleDir;
constexpr int kMenuX = 130, kMenuY = 18;             // top left corner of the menus in the framebuffer
// the vehicles with a model: file name (lower case, as game().vehicles) and the fingerprint CarArt knows them by
struct Veh { const char* file; uint64_t hash; };
constexpr Veh kVeh[] = {
    {"mini", 0x10CB1891B4B07C70ULL}, {"vw", 0xBFE83F287FF5E8FFULL}, {"camaro", 0xB2EEA03E74A15618ULL},
    {"truck", 0xBDA39FA85B9148D7ULL}, {"f1", 0x48B3EEA3BCFB4913ULL}, {"midget", 0xC5A5F98A5312DB77ULL},
    {"porsche", 0xA6CEF1546582EDD8ULL}, {"cow", 0x4CFD8D234AC91DC5ULL}, {"caravan", 0xF9270FBB8CC0E264ULL},
    {"bigfoot", 0x3931DA1E813CF577ULL}, {"buggy", 0x8E5B54FB5CAF8BA3ULL}, {"convertible", 0x888A7B9579F69AA5ULL},
    {"cosworth", 0xCD2D223398E1E002ULL}, {"countach", 0xBA62EA68C46EA813ULL}, {"f40", 0x02D809B0594238A5ULL},
    {"herbie", 0xEE3FD63922621233ULL}, {"hothatch", 0x9A4C226E83B951E7ULL}, {"supra", 0xD30BE390E0D5FCBFULL},
    {"chopper", 0xD429E537FED6BBB7ULL}, {"ciospa", 0x4D173A0373D7A6D5ULL}, {"ducato", 0x5A6974C9E635C256ULL},
    {"gokart", 0x3F23DA50BAA29306ULL}, {"helicopter", 0xAD3F3A9196DDA11AULL}, {"jet", 0x0318D246AF041C6DULL},
    {"motorbike", 0x7D60C63D84EA4255ULL}, {"tank", 0x894F81DC7808DFEBULL}, {"ufo", 0x5D74948BB199C5FAULL},
    {"xwing", 0x54317180F33F3572ULL},
    {"landrover", 0x776CB3347AFD8086ULL}, {"dragster", 0xD6335BA0D778A5A7ULL}, {"mmachine", 0x425EBD8EFA64FE20ULL}, {"truckcab", 0xE9E6A69A5963ED84ULL},
};
// a picture as a mask cropped to what it shows
struct Mask { int w = 0, h = 0; std::vector<uint8_t> px; };
Mask crop(const std::vector<uint8_t>& src, int w, int h) {
    int x0 = w, x1 = -1, y0 = h, y1 = -1;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (src[size_t(y) * w + x]) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
    Mask m;
    if (x1 < 0) return m;
    m.w = x1 - x0 + 1; m.h = y1 - y0 + 1; m.px.resize(size_t(m.w) * m.h);
    for (int y = 0; y < m.h; ++y) for (int x = 0; x < m.w; ++x) m.px[size_t(y) * m.w + x] = src[size_t(y + y0) * w + x + x0];
    return m;
}
double iou(const Mask& a, const Mask& b) {
    // the picture on the screen may be cut at the bottom by its gadget (SELECT CARS: 25 of 33 rows): compared on the
    // rows both have, from the top
    if (!a.w || !b.w || std::abs(a.w - b.w) > 3 || std::min(a.h, b.h) < 12) return 0;
    const int w = std::min(a.w, b.w), h = std::min(a.h, b.h);
    int i = 0, u = 0;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { const bool p = a.px[size_t(y) * a.w + x], q = b.px[size_t(y) * b.w + x]; i += p && q; u += p || q; }
    return u ? double(i) / u : 0;
}
// Vehicles/<name>.set with any case (the CD has BigFoot.set, HotHatch.set...; Linux and macOS file names are
// case-sensitive)
std::string setPath(const std::string& lower) {
    const std::string p = gVehicleDir + "/" + lower + ".set";
    if (std::ifstream(p).good()) return p;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(gVehicleDir, ec)) {
        std::string n = e.path().filename().string();
        std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (n == lower + ".set") return e.path().string();
    }
    return p;
}
// the picture of a .set file: its last 528 bytes, 2 planes of 33 rows x 64 pixels
const std::vector<std::pair<Mask, uint64_t>>& setMasks() {
    static std::vector<std::pair<Mask, uint64_t>> v;
    static std::string loadedFrom = "-";
    if (loadedFrom == gVehicleDir) return v;
    loadedFrom = gVehicleDir; v.clear();
    for (const auto& k : kVeh) {
        std::ifstream f(setPath(k.file), std::ios::binary);
        std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), {});
        if (d.size() < 528) continue;
        const uint8_t* p = d.data() + d.size() - 528;
        std::vector<uint8_t> px(64 * 33);
        for (int y = 0; y < 33; ++y)
            for (int x = 0; x < 64; ++x) {
                const int bit = 7 - (x & 7);
                px[size_t(y) * 64 + x] = uint8_t((((p[y * 8 + (x >> 3)] | p[(33 + y) * 8 + (x >> 3)]) >> bit) & 1));
            }
        v.push_back({crop(px, 64, 33), k.hash});
    }
    return v;
}
inline uint32_t rgbOf(uint32_t c) { return c & 0xFFFFFF; }
bool greyish(uint32_t c) {
    const int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
    return std::abs(r - g) < 12 && std::abs(g - b) < 12;
}
// the most frequent colour of the pixels given that is not a grey of the pictures ($333, $CCC, the menu)
uint32_t paintOf(const std::vector<uint32_t>& cols) {
    std::map<uint32_t, int> n;
    int black = 0;
    for (uint32_t c : cols) { if (!greyish(c)) ++n[c]; else if ((c & 0xFFFFFF) == 0) ++black; }
    uint32_t best = 0; int bn = 0;
    for (auto& [c, k] : n) if (k > bn) { bn = k; best = c; }
    // a black car: its paint is black (a grey), the few coloured pixels are the edge of a neighbour's sprite
    if (black > bn * 4) return 0;
    return best;                                     // 0 = a black car
}
// our model of side (picture: flat ground, direction 13 = to the right), half size, centred at (cx, cy) of the view
void drawCar(std::vector<dm::Rgb>& view, int vw, int vh, uint64_t veh, uint32_t paint, double cx, double cy, int clipY0, int clipY1) {
    CarArt::Cell cell;
    if (!CarArt::instance().cell(veh, true, 12 * 32 + 13, 0, paint, cell, false)) return;
    const int X0 = int(std::lround(cx - cell.cx)), Y0 = int(std::lround(cy - cell.cy));
    for (int j = 0; j < cell.size; ++j)
        for (int i = 0; i < cell.size; ++i) {
            const uint32_t p = cell.px[size_t(j) * cell.stride + i];
            const unsigned a = p >> 24;
            const int x = X0 + i, y = Y0 + j;
            if (!a || x < 0 || x >= vw || y < std::max(0, clipY0) || y >= std::min(vh, clipY1)) continue;
            dm::Rgb& o = view[size_t(y) * vw + x];
            const dm::Rgb c{uint8_t(p >> 16), uint8_t(p >> 8), uint8_t(p)};
            if (a == 255) o = c;
            else { o.r = uint8_t((o.r * (255 - a) + c.r * a) / 255); o.g = uint8_t((o.g * (255 - a) + c.g * a) / 255); o.b = uint8_t((o.b * (255 - a) + c.b * a) / 255); }
        }
}
} // namespace

void setVehicleDir(const std::string& dir) { gVehicleDir = dir; }

std::string shownVehicle(const amiga::Machine& m, uint32_t a5, int car) {
    const auto& v = game().vehicles;
    if (!a5 || car < 0 || car > 7) return {};
    const uint32_t tab = m.peek32(a5 - 32230);
    if (tab < 0x1000 || tab >= 0x1000000) return {};
    const int i = int16_t(m.peek16(tab + uint32_t(car) * 14 + 4));
    return i >= 0 && i < int(v.size()) ? v[size_t(i)] : std::string();
}

const std::vector<uint8_t>& vehiclePicture(const std::string& name, int n) {
    static std::map<std::string, std::vector<uint8_t>> files;   // the whole pictures file of each vehicle read
    static std::mutex mx;
    static const std::vector<uint8_t> none;
    std::lock_guard<std::mutex> l(mx);
    auto it = files.find(name);
    if (it == files.end()) {
        std::vector<uint8_t> raw, all;
        if (Files::instance().read("Vehicles/" + name + ".aga", raw)) {
            try {
                if (dm::crm::isPacked(raw.data(), raw.size())) { const auto u = dm::crm::unpack(raw.data(), raw.size()); all.assign(u.begin(), u.end()); }
                else all = std::move(raw);
            } catch (...) { all.clear(); }
        }
        if (all.size() < 800 * 512) all.clear();
        it = files.emplace(name, std::move(all)).first;
    }
    if (it->second.empty() || n < 0 || n >= 800) return none;
    static std::map<std::pair<std::string, int>, std::vector<uint8_t>> pics;
    auto& p = pics[{name, n}];
    if (p.empty()) p.assign(it->second.begin() + long(n) * 512, it->second.begin() + long(n + 1) * 512);
    return p;
}

uint64_t selectedVehicle(const amiga::Machine& m, uint32_t a5, int car) {
    const auto& v = game().vehicles;
    if (!a5 || car < 0 || car > 7) return 0;
    // the cars of SELECT CARS: 14 bytes each from the pointer at -32230(a5), indexes in the program's list of
    // vehicles: +8 = the player's own choice ($C6A8: the page changes it there; -32674(a5) is only the one being
    // changed), +4 = the vehicle shown and raced: +8 with DIFF CAR ($E270), the first car's for all with SAME CAR
    // ($E772), -1 = none; +2 = the one drawn last (the page draws again where +2 != +4, $E21C). 0.4.4 feedback: SAME
    // CAR left the models of the DIFF CAR choice, +8 was read.
    const uint32_t tab = m.peek32(a5 - 32230);
    if (tab < 0x1000 || tab >= 0x1000000) return 0;
    const int i = int16_t(m.peek16(tab + uint32_t(car) * 14 + 4));
    if (std::getenv("US_VEHDBG")) {
        std::fprintf(stderr, "car %d vehicle %d %s rec", car, i, i >= 0 && i < int(v.size()) ? v[size_t(i)].c_str() : "?");
        for (uint32_t k = 0; k < 14; k += 2) std::fprintf(stderr, " %04X", m.peek16(tab + uint32_t(car) * 14 + k));
        std::fprintf(stderr, "\n");
    }
    if (i < 0 || i >= int(v.size())) return 0;
    for (const auto& k : kVeh) if (v[size_t(i)] == k.file) return k.hash;
    return 0;
}

uint64_t imageVehicle(const amiga::Machine& m, int gx, int gy, int gw, int gh, uint32_t& paint) {
    constexpr int W = amiga::Machine::kFbWidth, H = amiga::Machine::kFbHeight;
    const auto& fb = m.framebuffer();
    const auto& sets = setMasks();
    if (sets.empty() || gw <= 0 || gh <= 0 || gx < 0 || gy < 0 || gx + gw > W || gy + gh > H) return 0;
    const uint32_t bg = rgbOf(fb[size_t(gy) * W + gx]);
    std::vector<uint8_t> mk(size_t(gw) * gh);
    std::vector<uint32_t> cols;
    for (int y = 0; y < gh; ++y)
        for (int x = 0; x < gw; ++x) {
            const uint32_t c = rgbOf(fb[size_t(gy + y) * W + gx + x]);
            if (c != bg) { mk[size_t(y) * gw + x] = 1; cols.push_back(c); }
        }
    const Mask pm = crop(mk, gw, gh);
    uint64_t veh = 0; double best = 0.6;
    for (const auto& [sm, h] : sets) if (const double v = iou(pm, sm); v > best) { best = v; veh = h; }
    paint = paintOf(cols);
    return veh;
}

bool rowCar(const amiga::Machine& m, uint32_t a5, int y0, int y1, uint64_t& veh, uint32_t& paint) {
    constexpr int W = amiga::Machine::kFbWidth, H = amiga::Machine::kFbHeight;
    const auto& fb = m.framebuffer();
    const auto& spr = m.spriteMask();
    const uint32_t recs = m.peek32(a5 - 32384);
    const int cars = std::clamp(int(int16_t(m.peek16(a5 - 32662))) + 1, 0, 8);
    if (recs < 0x1000 || spr.size() != fb.size()) return false;
    std::vector<uint32_t> cols;
    for (int y = std::max(0, y0); y < y1 && y < H; ++y)
        for (int x = kMenuX + 10; x < kMenuX + 120; ++x)
            if (spr[size_t(y) * W + x]) cols.push_back(rgbOf(fb[size_t(y) * W + x]));
    if (cols.size() < 8) return false;
    paint = paintOf(cols);
    int car = -1, dmin = 1 << 30;
    for (int c = 0; c < cars; ++c) {
        const uint16_t p = m.peek16(recs + uint32_t(c) * 266 + 158);
        const uint32_t pc = uint32_t((p >> 8 & 15) * 17) << 16 | uint32_t((p >> 4 & 15) * 17) << 8 | uint32_t((p & 15) * 17);
        const int d = std::abs(int(pc >> 16) - int(paint >> 16)) + std::abs(int(pc >> 8 & 255) - int(paint >> 8 & 255)) + std::abs(int(pc & 255) - int(paint & 255));
        if (d < dmin) { dmin = d; car = c; }
    }
    if (car < 0) return false;
    if (std::getenv("US_ROWDBG")) {
        std::fprintf(stderr, "row %d-%d paint %06X -> car %d d %d |", y0, y1, unsigned(paint), car, dmin);
        std::map<uint32_t, int> n; for (uint32_t c : cols) ++n[c];
        for (auto& [c, k] : n) std::fprintf(stderr, " %06X:%d", unsigned(c), k);
        std::fprintf(stderr, "\n");
    }
    const uint32_t data = m.peek32(recs + uint32_t(car) * 266 + 148);
    uint64_t h = 0xcbf29ce484222325ULL;
    for (uint32_t i = 0; i < 512; ++i) h = (h ^ m.peek8(data + 384 * 512 + i)) * 0x100000001b3ULL;
    veh = h;
    return true;
}

void rowCars(const amiga::Machine& m, uint32_t a5, const std::vector<std::pair<int, int>>& rows, std::vector<uint64_t>& veh, std::vector<uint32_t>& paint,
             std::vector<int>* car) {
    constexpr int W = amiga::Machine::kFbWidth, H = amiga::Machine::kFbHeight;
    veh.assign(rows.size(), 0); paint.assign(rows.size(), 0);
    if (car) car->assign(rows.size(), -1);
    const auto& fb = m.framebuffer();
    const auto& spr = m.spriteMask();
    const uint32_t recs = m.peek32(a5 - 32384);
    const int cars = std::clamp(int(int16_t(m.peek16(a5 - 32662))) + 1, 0, 8);
    if (recs < 0x1000 || spr.size() != fb.size() || !cars) return;
    std::vector<uint32_t> paints(static_cast<size_t>(cars));
    for (int c = 0; c < cars; ++c) {
        const uint16_t p = m.peek16(recs + uint32_t(c) * 266 + 158);
        paints[size_t(c)] = uint32_t((p >> 8 & 15) * 17) << 16 | uint32_t((p >> 4 & 15) * 17) << 8 | uint32_t((p & 15) * 17);
    }
    // 0.5.2 (feedback: wrong colours after a race, the last row without a car): the cars of the page are 64-pixel
    // sprites taller than a row, each overlapping the rows above and below, so counting a paint in a row's lines
    // could give a row the car of its neighbour. Now by sprite: the pixels of each sprite (the mask gives its
    // number) in the column of the cars, its vertical centre -> the row, its paint -> the car record.
    struct S { int n = 0; double ysum = 0; std::map<uint32_t, int> cols; };
    S sp[9];
    int yTop = rows.empty() ? 0 : rows.front().first, yBot = rows.empty() ? 0 : rows.back().second;
    for (const auto& r : rows) { yTop = std::min(yTop, r.first); yBot = std::max(yBot, r.second); }
    for (int y = std::max(0, yTop - 20); y < std::min(H, yBot + 20); ++y)
        for (int x = kMenuX; x < kMenuX + 130; ++x) {
            const uint8_t k = spr[size_t(y) * W + x];
            if (!k || k > 8) continue;
            S& g = sp[k]; ++g.n; g.ysum += y; ++g.cols[rgbOf(fb[size_t(y) * W + x])];
        }
    struct C { int n, row, car; };
    std::vector<C> cs;
    for (int k = 1; k <= 8; ++k) {
        const S& g = sp[k];
        if (g.n < 16) continue;
        const double cy = g.ysum / g.n;
        int row = -1; double best = 1e9;
        for (size_t r = 0; r < rows.size(); ++r) {
            const double mid = 0.5 * (rows[r].first + rows[r].second);
            const double d = (cy >= rows[r].first && cy < rows[r].second) ? 0 : std::abs(cy - mid);
            if (d < best) { best = d; row = int(r); }
        }
        if (row < 0 || best > 12) continue;
        for (int c = 0; c < cars; ++c)
            if (const auto it = g.cols.find(paints[size_t(c)]); it != g.cols.end() && it->second >= 4) cs.push_back({it->second, row, c});
    }
    std::sort(cs.begin(), cs.end(), [](const C& a, const C& b) { return a.n > b.n; });
    std::vector<char> rowDone(rows.size(), 0), carDone(size_t(cars), 0);
    for (const auto& c : cs) {
        if (rowDone[size_t(c.row)] || carDone[size_t(c.car)]) continue;
        rowDone[size_t(c.row)] = carDone[size_t(c.car)] = 1;
        paint[size_t(c.row)] = paints[size_t(c.car)];
        if (car) (*car)[size_t(c.row)] = c.car;
        const uint32_t data = m.peek32(recs + uint32_t(c.car) * 266 + 148);
        uint64_t h = 0xcbf29ce484222325ULL;
        for (uint32_t i = 0; i < 512; ++i) h = (h ^ m.peek8(data + 384 * 512 + i)) * 0x100000001b3ULL;
        veh[size_t(c.row)] = h;
        if (std::getenv("US_ROWDBG")) std::fprintf(stderr, "row %d -> car %d paint %06X (%d px)\n", c.row, c.car, unsigned(paints[size_t(c.car)]), c.n);
    }
}

void menuCars(const amiga::Machine& m, uint32_t a5, std::vector<dm::Rgb>& view, int vw, int vh, int fbX, int fbY) {
    if (!a5 || !CarArt::instance().ready()) return;
    constexpr int W = amiga::Machine::kFbWidth, H = amiga::Machine::kFbHeight;
    const auto& fb = m.framebuffer();
    const auto& spr = m.spriteMask();
    const int list = m.peek16(a5 - 32624);
    auto vx = [&](int x) { return x - fbX; };
    auto vy = [&](int y) { return (y - fbY) * 2; };
    if (list == 5) {                                 // SELECT CARS: image gadgets of list 5
        const auto& sets = setMasks();
        const uint32_t lists = m.peek32(a5 - 31864);
        const uint32_t arr = lists ? m.peek32(lists + 5 * 32 + 4) : 0;
        for (uint32_t g = 0; arr && g < 40; ++g) {
            const uint32_t a = arr + g * 32;
            if (m.peek16(a + 8) != 4) continue;
            const int gx = kMenuX + int16_t(m.peek16(a)) + 3, gy = kMenuY + int16_t(m.peek16(a + 2)) + 2;
            const int gw = int16_t(m.peek16(a + 4)) - 6, gh = int16_t(m.peek16(a + 6)) - 4;
            if (gw <= 0 || gh <= 0 || gx + gw > W || gy + gh > H) continue;
            const uint32_t bg = rgbOf(fb[size_t(gy) * W + gx]);
            std::vector<uint8_t> mk(size_t(gw) * gh);
            std::vector<uint32_t> cols;
            bool pointer = false;
            for (int y = 0; y < gh; ++y)
                for (int x = 0; x < gw; ++x) {
                    const size_t k = size_t(gy + y) * W + gx + x;
                    if (spr.size() == fb.size() && spr[k]) pointer = true;
                    const uint32_t c = rgbOf(fb[k]);
                    if (c != bg) { mk[size_t(y) * gw + x] = 1; cols.push_back(c); }
                }
            if (pointer) continue;                   // the pointer over the picture: the original one this frame
            const uint64_t veh = selectedVehicle(m, a5, std::clamp((int16_t(m.peek16(a)) - 14 + 36) / 72, 0, 7));
            if (!veh) continue;                      // a vehicle without a model of ours: the game's picture
            const uint32_t paint = paintOf(cols);
            const dm::Rgb b{uint8_t(bg >> 16), uint8_t(bg >> 8), uint8_t(bg)};
            for (int y = vy(gy); y < vy(gy + gh); ++y)
                for (int x = vx(gx); x < vx(gx + gw); ++x)
                    if (x >= 0 && y >= 0 && x < vw && y < vh) view[size_t(y) * vw + x] = b;
            drawCar(view, vw, vh, veh, paint, vx(gx) + gw / 2.0, vy(gy) + gh, vy(gy), vy(gy + gh));
        }
    } else if (list == 7) {                          // leaderboard: the eight car sprites at the left of the rows
        const uint32_t recs = m.peek32(a5 - 32384);
        const int cars = std::clamp(int(int16_t(m.peek16(a5 - 32662))) + 1, 0, 8);
        if (recs < 0x1000 || spr.size() != fb.size()) return;
        // the original cars away first (all their rows): each sprite pixel takes the colour left of the cars
        bool any = false;
        for (int y = kMenuY + 8; y < kMenuY + 13 + 8 * 14 + 10 && y < H; ++y) {
            std::map<uint32_t, int> cnt;         // the most frequent colour of the row: the box or the gap
            for (int x = kMenuX + 120; x < kMenuX + 600 && x < W; x += 3) ++cnt[rgbOf(fb[size_t(y) * W + x])];
            uint32_t c = 0; int cn = 0;
            for (auto& [k, v] : cnt) if (v > cn) { cn = v; c = k; }
            for (int x = kMenuX + 10; x < kMenuX + 120; ++x) {
                if (!spr[size_t(y) * W + x]) continue;
                any = true;
                for (int r = vy(y); r < vy(y) + 2; ++r)
                    if (r >= 0 && r < vh && vx(x) >= 0 && vx(x) < vw) view[size_t(r) * vw + vx(x)] = dm::Rgb{uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)};
            }
        }
        if (!any) return;
        for (int row = 0; row < 8; ++row) {
            const int y0 = kMenuY + 13 + row * 14, y1 = y0 + 14;
            int bx0 = W, bx1 = -1, by0 = H, by1 = -1;
            std::vector<uint32_t> cols;
            for (int y = y0; y < y1 && y < H; ++y)
                for (int x = kMenuX + 10; x < kMenuX + 120; ++x)
                    if (spr[size_t(y) * W + x]) {
                        bx0 = std::min(bx0, x); bx1 = std::max(bx1, x); by0 = std::min(by0, y); by1 = std::max(by1, y);
                        cols.push_back(rgbOf(fb[size_t(y) * W + x]));
                    }
            if (bx1 < 0) continue;
            const uint32_t paint = paintOf(cols);
            int car = -1, dmin = 1 << 30;            // the record with this paint
            for (int c = 0; c < cars; ++c) {
                const uint16_t p = m.peek16(recs + uint32_t(c) * 266 + 158);
                const uint32_t pc = uint32_t((p >> 8 & 15) * 17) << 16 | uint32_t((p >> 4 & 15) * 17) << 8 | uint32_t((p & 15) * 17);
                const int d = std::abs(int(pc >> 16) - int(paint >> 16)) + std::abs(int(pc >> 8 & 255) - int(paint >> 8 & 255)) + std::abs(int(pc & 255) - int(paint & 255));
                if (d < dmin) { dmin = d; car = c; }
            }
            if (car < 0) continue;
            const uint32_t data = m.peek32(recs + uint32_t(car) * 266 + 148);
            uint64_t h = 0xcbf29ce484222325ULL;
            for (uint32_t i = 0; i < 512; ++i) h = (h ^ m.peek8(data + 384 * 512 + i)) * 0x100000001b3ULL;
            CarArt::Cell probe;
            if (!CarArt::instance().cell(h, true, 12 * 32 + 13, 0, paint, probe, false)) continue;
            drawCar(view, vw, vh, h, m.peek16(recs + uint32_t(car) * 266 + 158) ? paint : 0, (vx(bx0) + vx(bx1)) / 2.0, (vy(by0) + vy(by1) + 2) / 2.0, vy(y0) - 6, vy(y1) + 6);
        }
    }
}

} // namespace us

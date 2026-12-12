// Ultimate SuperSkidMarks Recomp: native picture of the race (see render.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "us/render.h"
#include "us/game.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace us {

namespace {

// a5 offsets of the game (Super Skidmarks+, Blitz Basic globals)
constexpr int32_t kTrackPlanes = -29480;     // 4 pointers: the bitplanes of the track (1024 x 516)
constexpr int32_t kCarRecords = -32384;      // pointer: 8 car records of 266 bytes
constexpr int32_t kCarsMinus1 = -32662;      // word: cars in the race - 1
constexpr uint32_t kRecSize = 266;
constexpr uint32_t kRecX = 64, kRecY = 68, kRecPicture = 136, kRecPaint = 158;
// the sprite of a car starts 5 rows (of 16 bytes) before its picture
constexpr int kPicLead = 5, kPicRows = 86;

inline uint32_t rgb12(uint16_t c) { return uint32_t((c >> 8) & 15) * 0x110000u | uint32_t((c >> 4) & 15) * 0x1100u | uint32_t(c & 15) * 0x11u; }

// Geometry of a track band: S = super-hires pixels (4 per lores pixel), the unit of the picture across.
struct Geo {
    bool ok = false, hires = false;
    int tp = 4;            // S per track pixel (lores 4, hires 2)
    int sw = 2;            // S per sprite pixel (SPRES)
    int rowStep = 1;       // track rows per line
    double left = 0;       // track x of the first pixel of the game's window
    double top = 0;        // track row of the band's first line
    double width = 0;      // track pixels across the game's window
    int diwL = 0x91;       // lores position of the window
};

int delayMode() {                                    // diagnostics: how BPLCON1 is read (see geo)
    static const int v = std::getenv("US_DELAYMODE") ? std::atoi(std::getenv("US_DELAYMODE")) : 0;
    return v;
}

Geo geo(const Band& b, uint32_t bmp) {
    Geo g;
    if ((b.bplcon0 & 0x7010) != 0x4000) return g;                     // 4 bitplanes
    if (b.bpl[0] < bmp || b.bpl[0] >= bmp + kTrackPlane) return g;
    for (int p = 1; p < 4; ++p) if (b.bpl[p] - b.bpl[p - 1] != kTrackPlane) return g;
    g.ok = true;
    g.hires = b.bplcon0 & 0x8000;
    g.tp = g.hires ? 2 : 4;
    const int spres = (b.bplcon3 >> 6) & 3;
    g.sw = spres == 3 ? 1 : spres == 2 ? 2 : 4;
    const int fetch = g.hires ? 80 : 40;
    g.rowStep = std::max(1, (int(int16_t(b.bpl1mod)) + fetch + 64) / 128);
    const uint32_t off = b.bpl[0] - bmp;
    const int col = int(off % kTrackStride) * 8, row = int(off / kTrackStride);
    g.diwL = b.diwstrt & 0xFF;
    const int diwR = (b.diwstop & 0xFF) | 0x100;
    const int firstFetch = b.ddfstrt * 2 + 17;                         // lores position of the first pixel fetched
    const uint16_t c1 = b.bplcon1;
    int delay = ((c1 >> 8) & 3) | (c1 & 15) << 2 | ((c1 >> 10) & 3) << 6;   // PF1H, in S
    const int unit = (b.fmode & 3) == 3 ? (g.hires ? 128 : 256) : (b.fmode & 3) ? (g.hires ? 64 : 128) : (g.hires ? 32 : 64);
    if (delayMode() == 0) delay %= unit;
    else if (delayMode() == 2) delay = 0;
    g.left = col + double((g.diwL - firstFetch) * 4 - delay) / g.tp;
    g.top = row;
    g.width = double((diwR - g.diwL) * 4) / g.tp;
    return g;
}

// Does the chipset really show this band of the track? The copper list read from COP1LC can be a list the game no
// longer uses (after the results the pages are shown some other way and the old race list stays in memory), and
// while a race is prepared the band can be there with the colours still dark. So: the pixels the chipset drew in
// this frame on some lines of the band are compared with the track at the band's window (+-2 pixels across, the
// cars and the texts on top are allowed). Share of the sampled pixels that match (0-1).
double chipsetMatch(const amiga::Machine& m, const Band& b, uint32_t bmp) {
    const Geo g = geo(b, bmp);
    if (!g.ok) return 0;
    const std::vector<uint32_t>& fb = m.framebuffer();
    const int W = amiga::Machine::kFbWidth;
    const int bplam = b.bplcon4 >> 8;
    uint32_t pal[16];
    for (int c = 0; c < 16; ++c) pal[c] = b.colour[(c ^ bplam) & 255] & 0xFFFFFF;
    const int x0 = (g.diwL - amiga::Machine::kFbFirstLores) * 2;
    const int xw = int(g.width * g.tp / 2);
    auto expected = [&](int trow, int x) -> int {           // colour index of the track at hires pixel x of the window
        const double sPos = g.left * g.tp + x * 2 + 1;
        const int tx = int(std::floor(sPos / g.tp));
        if (tx < 0 || tx >= kTrackW || trow < 0 || trow >= kTrackH) return -1;
        const uint32_t row = bmp + uint32_t(trow) * kTrackStride + uint32_t(tx >> 3);
        const int sh = 7 - (tx & 7);
        return ((m.peek8(row) >> sh) & 1) | ((m.peek8(row + kTrackPlane) >> sh) & 1) << 1 |
               ((m.peek8(row + 2 * kTrackPlane) >> sh) & 1) << 2 | ((m.peek8(row + 3 * kTrackPlane) >> sh) & 1) << 3;
    };
    int tried = 0, same = 0;
    const int lines = b.last - b.first;
    for (int k = 1; k <= 12; ++k) {
        const int line = b.first + lines * k / 13;
        const int fy = line - amiga::Machine::kFbFirstLine;
        if (fy < 0 || fy >= amiga::Machine::kFbHeight) continue;
        const int trow = int(std::floor(g.top)) + (line - b.first) * g.rowStep;
        for (int x = 4; x < xw - 4; x += 7) {
            const int fx = x0 + x;
            if (fx < 0 || fx >= W) continue;
            const uint32_t got = fb[size_t(fy) * W + size_t(fx)] & 0xFFFFFF;
            ++tried;
            for (int d = -2; d <= 2; ++d) {
                const int e = expected(trow, x + d);
                if (e >= 0 && pal[e] == got) { ++same; break; }
            }
        }
    }
    return tried ? double(same) / tried : 0;
}

} // namespace

std::vector<Band> copperBands(const amiga::Machine& m) {
    std::vector<Band> views;
    uint16_t reg[0x100];
    for (int i = 0; i < 0x100; ++i) reg[i] = m.customReg(uint32_t(i) * 2);
    auto r = [&](int off) -> uint16_t& { return reg[off / 2]; };
    r(0x96) = 0;                                       // the copper list turns the bitplanes on for each band
    uint32_t pc = uint32_t(r(0x80)) << 16 | r(0x82);
    int line = 0;
    bool wrapped = false, open = false;
    Band cur;
    uint32_t col[256];
    for (int i = 0; i < 256; ++i) col[i] = m.colorRgb(i);
    auto snapshot = [&](Band& v) {
        for (int i = 0; i < 256; ++i) v.colour[i] = col[i];
        v.bplcon0 = r(0x100); v.bplcon1 = r(0x102); v.bplcon3 = r(0x106); v.bplcon4 = r(0x10C); v.fmode = r(0x1FC);
        v.diwstrt = r(0x8E); v.diwstop = r(0x90); v.ddfstrt = r(0x92); v.bpl1mod = r(0x108);
        for (int p = 0; p < 4; ++p) v.bpl[p] = uint32_t(r(0xE0 + p * 4)) << 16 | r(0xE2 + p * 4);
        for (int s = 0; s < 8; ++s) {
            v.sprpos[s] = r(0x140 + s * 8); v.sprctl[s] = r(0x142 + s * 8);
            v.sprpt[s] = uint32_t(r(0x120 + s * 4)) << 16 | r(0x122 + s * 4);
        }
    };
    for (int steps = 0; steps < 8000; ++steps) {
        const uint16_t w1 = m.peek16(pc), w2 = m.peek16(pc + 2);
        pc += 4;
        if (!(w1 & 1)) {                                // MOVE
            const int off = w1 & 0x1FE;
            if (off == 0x88) { pc = uint32_t(r(0x80)) << 16 | r(0x82); continue; }
            if (off == 0x8A) { pc = uint32_t(r(0x84)) << 16 | r(0x86); continue; }
            if (off == 0x96) {
                const bool was = r(0x96) & 0x100;
                if (w2 & 0x8000) r(0x96) |= w2 & 0x7FFF; else r(0x96) &= uint16_t(~w2);
                const bool now = r(0x96) & 0x100;
                if (now && !was) { cur = Band{}; cur.first = line; snapshot(cur); open = true; }
                else if (!now && was && open) { cur.last = line; views.push_back(cur); open = false; }
                continue;
            }
            if (off >= 0x180 && off < 0x1C0) {          // AGA colours: bank and high / low nibbles from BPLCON3
                const int i = ((r(0x106) >> 13) & 7) * 32 + (off - 0x180) / 2;
                const uint32_t n = uint32_t((w2 >> 8) & 15) << 16 | uint32_t((w2 >> 4) & 15) << 8 | uint32_t(w2 & 15);
                col[i] = (r(0x106) & 0x200) ? ((col[i] & 0xF0F0F0) | n) : n * 17;
                continue;
            }
            r(off) = w2;
            if (open && off >= 0x120 && off < 0x140 && (off & 2))     // low word of SPRxPT: the pointer is complete
                cur.sprWritten.push_back(uint32_t(r(off - 2)) << 16 | w2);
        } else if (!(w2 & 1)) {                         // WAIT
            if (w1 == 0xFFFF) break;
            const int vp = w1 >> 8, hp = w1 & 0xFE;
            line = vp + (wrapped ? 256 : 0) + (hp >= 0xE0 ? 1 : 0);
            if (vp == 0xFF && hp >= 0xDE) wrapped = true;
        }
    }
    if (open) { cur.last = 312; views.push_back(cur); }
    return views;
}

// one view: track and cars, track window (left, top) in track pixels / rows, into the rectangle [x0, x1) x [y0, y1)
// of px (hires pixels, picture rows = lines from firstLine)
void Renderer::drawView(const amiga::Machine& m, const Band& b, uint32_t bmp, double left, double top, int x0, int x1, int y0, int y1,
                        int, std::vector<uint32_t>& px, std::vector<uint8_t>& mask, int w, bool forceHires, bool trackOnly) {
    Geo g = geo(b, bmp);
    if (!g.ok || x1 <= x0 || y1 <= y0) return;
    // HI-RES with 4 human players: the game keeps the lores band of the menu on the screen (it has no layout for
    // four), but its track and car pictures are those of HI-RES: one track pixel = one hires pixel, two rows per
    // line, super-hires car pictures
    if (forceHires && !g.hires) { g.hires = true; g.tp = 2; g.rowStep = 2; g.sw = 1; }
    // 4 human players: the band is the one of the menu layout, with lores sprites (SPRES 1) and the sprite colours
    // of the race only in the odd bank (the even one is black): the race's sprites are hires (super-hires in
    // HI-RES), colour 1 and 2 common to all the cars, 3 = the paint of the record (0.2.8 feedback: cars twice as
    // wide, black, and the PLAYER tags black instead of white)
    if (menuLayout_ && !forceHires) g.sw = 2;
    const int bplam = b.bplcon4 >> 8;
    uint32_t pal[16];
    for (int c = 0; c < 16; ++c) pal[c] = b.colour[(c ^ bplam) & 255];
    if (!trackOnly) {
        ViewGeo vg;
        vg.x0 = x0; vg.x1 = x1; vg.y0 = y0; vg.y1 = y1; vg.left = left; vg.top = std::floor(top); vg.tp = g.tp; vg.rowStep = g.rowStep;
        for (int c = 0; c < 16; ++c) vg.pal[c] = pal[c] & 0xFFFFFF;
        geos.push_back(vg);
        trackBmp = bmp;
        game().lastTrackBmp = bmp;                // the menus show a piece of it under the pong (us/menuskin.h)
    }
    // the track: S position of the left edge, one output pixel = 2 S
    const double leftS = left * g.tp;
    for (int y = y0; y < y1; ++y) {
        const int trow = int(std::floor(top)) + (y - y0) * g.rowStep;
        uint32_t* o = &px[size_t(y) * w];
        if (trow < 0 || trow >= kTrackH) { std::fill(o + x0, o + x1, 0u); continue; }
        const uint32_t row = bmp + uint32_t(trow) * kTrackStride;
        int lastByte = -1;
        uint8_t p0 = 0, p1 = 0, p2 = 0, p3 = 0;
        for (int x = x0; x < x1; ++x) {
            const double s = leftS + (x - x0) * 2 + 1;              // S position of the centre of the pixel
            const int tx = int(std::floor(s / g.tp));
            if (tx < 0 || tx >= kTrackW) { o[x] = 0; continue; }
            const int byte = tx >> 3;
            if (byte != lastByte) {
                lastByte = byte;
                p0 = m.peek8(row + uint32_t(byte)); p1 = m.peek8(row + kTrackPlane + uint32_t(byte));
                p2 = m.peek8(row + 2 * kTrackPlane + uint32_t(byte)); p3 = m.peek8(row + 3 * kTrackPlane + uint32_t(byte));
            }
            const int sh = 7 - (tx & 7);
            o[x] = pal[((p0 >> sh) & 1) | ((p1 >> sh) & 1) << 1 | ((p2 >> sh) & 1) << 2 | ((p3 >> sh) & 1) << 3];
        }
    }
    if (trackOnly) return;
    // the cars: their pictures, drawn back to front (the game gives the lowest cars the front sprites)
    const uint32_t a5 = game().a5;
    const uint32_t recs = m.peek32(a5 + uint32_t(kCarRecords));
    const int cars = std::clamp(int(int16_t(m.peek16(a5 + uint32_t(kCarsMinus1)))) + 1, 0, 8);
    if (recs < 0x1000) return;
    // colours: 1 and 2 are common to all cars (the game's channel 0), 3 = the paint of the car
    const int esprm = (b.bplcon4 >> 4) & 15, osprm = b.bplcon4 & 15;
    struct Item { double y; int car; };
    std::vector<Item> order;
    for (int c = 0; c < cars; ++c) order.push_back({int32_t(m.peek32(recs + uint32_t(c) * kRecSize + kRecY)) / 65536.0, c});
    // the caravans (0.4.5 feedback: never seen, yet they hit the cars): with CARAVANS in SETUP PLAYERS (at most 4
    // cars) car k tows the record cars + k, control 9 (+$76), next to its car. Records left over from an older race
    // are far from their car (resetUnusedCars puts them off the track) and are not drawn.
    for (int c = cars; c < std::min(8, 2 * cars); ++c) {
        const uint32_t rec = recs + uint32_t(c) * kRecSize, car = recs + uint32_t(c - cars) * kRecSize;
        if (int16_t(m.peek16(rec + 0x76)) != 9) continue;
        const double dx = (int32_t(m.peek32(rec + kRecX)) - int32_t(m.peek32(car + kRecX))) / 65536.0;
        const double dy = (int32_t(m.peek32(rec + kRecY)) - int32_t(m.peek32(car + kRecY))) / 65536.0;
        if (dx * dx + dy * dy > 120.0 * 120.0) continue;
        order.push_back({int32_t(m.peek32(rec + kRecY)) / 65536.0, c});
    }
    std::sort(order.begin(), order.end(), [](const Item& a, const Item& b2) { return a.y < b2.y; });
    struct TagJob { uint32_t pic = 0; uint32_t cc[4] = {}; int px0 = 0, ly0 = 0; std::array<bool, kPicRows> rows{}; };
    std::vector<TagJob> tagJobs;
    for (const Item& it : order) {
        const uint32_t rec = recs + uint32_t(it.car) * kRecSize;
        const uint32_t pic = m.peek32(rec + kRecPicture);
        if (pic < 0x1000 || pic >= 0x200000) continue;
        // the channel the game gave this car, if any (its colours); otherwise the common ones and the paint
        uint32_t c1 = b.colour[esprm * 16 + 1], c2 = b.colour[esprm * 16 + 2], c3 = rgb12(m.peek16(rec + kRecPaint));
        if (menuLayout_) {
            const int bank = ((b.colour[esprm * 16 + 1] | b.colour[esprm * 16 + 2]) & 0xFFFFFF) ? esprm : osprm;
            c1 = b.colour[bank * 16 + 1]; c2 = b.colour[bank * 16 + 2];
            if (!((c1 | c2) & 0xFFFFFF)) { c1 = 0x333333; c2 = 0xCCCCCC; }      // the colours of every race measured
        }
        for (int s = 0; s < 8 && !menuLayout_; ++s) {
            const uint32_t pt = b.sprpt[s] + kPicLead * 16;
            if (pt == pic || pt == m.peek32(rec + kRecPicture + 6)) {
                const int base = ((s & 1) ? osprm : esprm) * 16 + (s >> 1) * 4;
                c1 = b.colour[base + 1]; c2 = b.colour[base + 2]; c3 = b.colour[base + 3];
                break;
            }
        }
        const uint32_t cc[4] = {0, c1, c2, c3};
        static const bool colDbg = std::getenv("US_COLDBG") != nullptr;
        if (colDbg) std::fprintf(stderr, "COL car%d c1 %06X c2 %06X c3 %06X\n", it.car, unsigned(c1 & 0xFFFFFF), unsigned(c2 & 0xFFFFFF), unsigned(c3 & 0xFFFFFF));
        const double rx = int32_t(m.peek32(rec + kRecX)) / 65536.0, ry = int32_t(m.peek32(rec + kRecY)) / 65536.0;
        // where the game would put the sprite: S across from the view's left edge, picture row 0 at line
        const double sx = (rx - left) * g.tp + carDx(g.hires);
        const double sy = std::floor((ry - top) / g.rowStep + carDyFrac(g.hires)) + carDy(g.hires);
        const int px0 = int(std::lround(sx));
        const int ly0 = int(sy) - kPicLead;
        // the PLAYER tag above the car is in the same picture: a short run of rows (separated from the car by empty
        // rows) in one colour. Its pixels are marked (0x80) so that the TV blend leaves the text sharp (0.3.0 feedback)
        bool tagRow[kPicRows] = {};
        {
            int r = 0;
            while (r < kPicRows) {
                auto rowUse = [&](int rr) {
                    const uint32_t a = pic - kPicLead * 16 + uint32_t(rr) * 16;
                    unsigned used = 0;
                    for (int k = 0; k < 8; ++k) {
                        const uint8_t da = m.peek8(a + uint32_t(k)), db = m.peek8(a + 8 + uint32_t(k));
                        if (da & ~db) used |= 2;
                        if (~da & db) used |= 4;
                        if (da & db) used |= 8;
                    }
                    return used;
                };
                if (!rowUse(r)) { ++r; continue; }
                int e = r; unsigned colours = 0;
                while (e < kPicRows) { const unsigned u = rowUse(e); if (!u) break; colours |= u; ++e; }
                // 0.5.2 feedback (tags gone, black or see-through now and then): a tag is light (colour 2 or 3);
                // a run of colour 1 alone is a shadow. The tag lives in the rows before the car's picture
                // (kPicLead): there it is a tag even when the car's first row touches it (one run with the car)
                const bool lead = r < kPicLead;
                if (lead && e > kPicLead) {
                    unsigned lc = 0;
                    for (int k = r; k < kPicLead; ++k) lc |= rowUse(k);
                    if (lc == 4 || lc == 8) for (int k = r; k < kPicLead; ++k) tagRow[k] = true;
                    static const bool tagDbg2 = std::getenv("US_TAGDBG") != nullptr;
                    if (tagDbg2) std::fprintf(stderr, "TAG car%d rows %d-%d lead colours %u\n", it.car, r, kPicLead, lc);
                }
                else if (e - r <= 9 && (colours == 4 || colours == 8)) {
                    for (int k = r; k < e; ++k) tagRow[k] = true;
                    static const bool tagDbg = std::getenv("US_TAGDBG") != nullptr;
                    if (tagDbg) std::fprintf(stderr, "TAG car%d rows %d-%d colours %u\n", it.car, r, e, colours);
                }
                r = e;
            }
        }
        // for REMASTERED MODE: where the body of this car is, which vehicle and picture (us/carart.h)
        CarDraw cd;
        int shadowRow = -1;                                  // a jump: the rows of the sprite from here down are its shadow on the ground
        uint32_t srcPic = 0;                                 // the vehicle's own picture (its file, 32 rows) shown in this sprite
        {
            double bx0 = 1e9, bx1 = -1e9, by0 = 1e9, by1 = -1e9;
            int bodyLow = -1, darkLow = -1;                  // lowest row of the body, of colour 1 (shadow, dark parts)
            for (int r = 0; r < kPicRows; ++r) {
                if (tagRow[r]) continue;                     // the PLAYER tag is not the car (0.4.1 feedback: the car moved)
                const uint32_t a = pic - kPicLead * 16 + uint32_t(r) * 16;
                for (int k = 0; k < 8; ++k) {
                    const uint8_t da = m.peek8(a + uint32_t(k)), db = m.peek8(a + 8 + uint32_t(k));
                    if (da & ~db) darkLow = r;
                    if (db) bodyLow = r;
                    if (!db) continue;                       // colours 2 and 3: the body (1 = dark parts and shadow)
                    for (int bit = 0; bit < 8; ++bit) {
                        if (!((db >> (7 - bit)) & 1)) continue;
                        (void)da;
                        const double xx = x0 + (px0 + (k * 8 + bit + 0.5) * g.sw) / 2.0;
                        bx0 = std::min(bx0, xx); bx1 = std::max(bx1, xx);
                        const double yy = y0 + ly0 + r;
                        by0 = std::min(by0, yy); by1 = std::max(by1, yy);
                    }
                }
            }
            if (bx1 >= bx0) {
                cd.view = int(geos.size()) - 1;
                cd.cx = (bx0 + bx1) / 2; cd.cy = by0 + by1 + 1;
                const double liveCy = cd.cy;
                const uint32_t data = m.peek32(rec + 148);
                uint64_t h = 0xcbf29ce484222325ULL;
                for (uint32_t i = 0; i < 512; ++i) h = (h ^ m.peek8(data + 384 * 512 + i)) * 0x100000001b3ULL;
                cd.vehicle = h;
                int f = m.peek16(rec + 120);
                if (m.peek32(rec + 210) && m.peek16(a5 - 32478) == 0) f = ((f + 16) & 31) + (f & ~31);
                cd.dir = std::clamp(f, 0, 799);                // picture number: slope * 32 + direction
                if (data >= 0x1000) srcPic = data + uint32_t(cd.dir) * 512;
                // the body's centre moves a little from one picture to the next (each direction is drawn on its
                // own); our models have their own small moves, different ones: the car turning on the spot then
                // wobbled up and down (0.4.1 feedback). Both are placed by their average over the directions of the
                // slope: the original's (seen so far, per picture) from the sprite's origin, CarArt's from its table.
                {
                    const double ax = x0 + px0 / 2.0, ay = 2.0 * (y0 + ly0);
                    auto& e = anchors_[std::make_tuple(h, g.hires, cd.dir)];
                    if (!e.set) { e.set = true; e.x = cd.cx - ax; e.y = cd.cy - ay;
                                  auto& sm = anchorSum_[std::make_tuple(h, g.hires, cd.dir >> 5)]; sm.x += e.x; sm.y += e.y; sm.n += 1; }
                    const auto& sm = anchorSum_[std::make_tuple(h, g.hires, cd.dir >> 5)];
                    if (sm.n > 0) { cd.cx = ax + sm.x / sm.n; cd.cy = ay + sm.y / sm.n; }
                }
                // a jump: the game draws the body higher in the picture and the shadow where it was; the gap
                // between the lowest row of the shadow and the lowest row of the body grows. On the ground it is
                // the smallest gap seen for that picture.
                if (bodyLow >= 0 && darkLow >= 0) {
                    const int gap = darkLow - bodyLow;
                    auto it2 = groundGap_.find(std::make_tuple(h, g.hires, cd.dir));
                    if (it2 == groundGap_.end() || gap < it2->second) groundGap_[std::make_tuple(h, g.hires, cd.dir)] = gap;
                    const int ground = groundGap_[std::make_tuple(h, g.hires, cd.dir)];
                    if (gap - ground >= 2) {
                        cd.lift = 2.0 * (gap - ground);  // the shadow that much below the body
                        shadowRow = bodyLow + 1;
                        cd.bodyDy = liveCy - cd.cy;      // the body where the game draws it now (not the average place)
                    }
                    if (std::getenv("US_JUMPDBG") && gap != ground) std::fprintf(stderr, "car %d pic %d gap %d ground %d bodyLow %d darkLow %d dy %.1f f %llu\n", it.car, cd.dir, gap, ground, bodyLow, darkLow, liveCy - cd.cy, (unsigned long long)m.frameCount());
                }
                cd.paint = rgb12(m.peek16(rec + kRecPaint));
                cd.hires = g.hires;
                const int c = it.car;
                if (carPrevOk_[c]) {
                    const double d = std::hypot(rx - carPrevX_[c], ry - carPrevY_[c]);
                    if (d < 40) carDist_[c] += d;
                }
                carPrevX_[c] = rx; carPrevY_[c] = ry; carPrevOk_[c] = true;
                cd.phase = int(std::fmod(carDist_[c] / 3.0, 3.0));
                this->cars.push_back(cd);
            }
        }
        // REMASTERED MODE, the shadow: the game builds the sprite from the vehicle's picture and the shadow under it
        // (colour 1). Our models have no shadow (the original pictures have none): the pixels of the sprite that are
        // not the vehicle's picture are the shadow, drawn see-through on the track under our car (0x40). The
        // vehicle's picture is found in the sprite at the row where it matches (it moves up in a jump).
        uint8_t notSrc[kPicRows][8] = {};
        bool srcFound = false;
        if (srcPic) {
            // LO-RES: the 32 rows of the picture one per sprite row. HI-RES (measured 2026-11-27, USSM 0.5.0): the
            // sprite has every other row of the picture (rows 0, 2, ... 30 or 1, 3, ... 31), 16 sprite rows: the
            // shadow of HI-RES was never found before (no shadows under the new cars in SUPER HI-RES)
            const int step = g.hires ? 2 : 1, n = 32 / step;
            auto srcRow = [&](int r, int phase) { return srcPic + uint32_t(r * step + phase) * 16; };
            auto tryOff = [&](int off, int phase) {
                int bad = 0, good = 0;
                for (int r = 0; r < n && bad == 0; ++r) {
                    const uint32_t a = pic - kPicLead * 16 + uint32_t(off + r) * 16, s0 = srcRow(r, phase);
                    for (int k = 0; k < 16; ++k) {
                        const uint8_t sv = m.peek8(s0 + uint32_t(k)), cv = m.peek8(a + uint32_t(k));
                        if (sv & ~cv) { ++bad; break; }
                        for (uint8_t b = sv; b; b &= uint8_t(b - 1)) ++good;   // bits set (portable: no __builtin_popcount in MSVC)
                    }
                }
                return bad == 0 && good > 0;
            };
            int& last = srcOff_[it.car & 7];
            int off = -1, phase = 0;
            for (int ph = 0; ph < step && off < 0; ++ph)
                for (int d : {0, -1, 1, -2, 2, -3, 3}) if (last + d >= 0 && last + d + n <= kPicRows && tryOff(last + d, ph)) { off = last + d; phase = ph; break; }
            for (int ph = 0; ph < step && off < 0; ++ph)
                for (int o = 0; off < 0 && o + n <= kPicRows; ++o) if (tryOff(o, ph)) { off = o; phase = ph; }
            static const bool srcDbg = std::getenv("US_SRCDBG") != nullptr;
            if (srcDbg) std::fprintf(stderr, "SRC car%d pic %d off %d phase %d\n", it.car, cd.dir, off, phase);
            if (off >= 0) {
                last = off; srcFound = true;
                for (int r = 0; r < kPicRows; ++r) {
                    const uint32_t a = pic - kPicLead * 16 + uint32_t(r) * 16;
                    for (int k = 0; k < 8; ++k) {
                        uint8_t sv = 0;
                        if (r >= off && r < off + n) { const uint32_t s0 = srcRow(r - off, phase); sv = m.peek8(s0 + uint32_t(k)) | m.peek8(s0 + 8 + uint32_t(k)); }
                        notSrc[r][k] = uint8_t((m.peek8(a + uint32_t(k)) | m.peek8(a + 8 + uint32_t(k))) & ~sv);
                    }
                }
            }
        }
        {   // the PLAYER tag is drawn after every car (0.5.0 feedback: in HI-RES a car passing over it hid it)
            TagJob tj; tj.pic = pic; tj.px0 = px0; tj.ly0 = ly0;
            for (int k = 0; k < 4; ++k) tj.cc[k] = cc[k];
            bool anyTag = false;
            for (int r = 0; r < kPicRows; ++r) { tj.rows[size_t(r)] = tagRow[r]; anyTag = anyTag || tagRow[r]; }
            if (anyTag) tagJobs.push_back(tj);
        }
        for (int r = 0; r < kPicRows; ++r) {
            if (tagRow[r]) continue;
            const int y = y0 + ly0 + r;
            if (y < y0 || y >= y1) continue;
            const uint32_t a = pic - kPicLead * 16 + uint32_t(r) * 16;
            uint32_t* o = &px[size_t(y) * w];
            uint8_t* mk = &mask[size_t(y) * w];
            for (int k = 0; k < 8; ++k) {
                const uint8_t da = m.peek8(a + uint32_t(k)), db = m.peek8(a + 8 + uint32_t(k));
                if (!(da | db)) continue;
                for (int bit = 0; bit < 8; ++bit) {
                    const int ci = ((da >> (7 - bit)) & 1) | ((db >> (7 - bit)) & 1) << 1;
                    if (!ci) continue;
                    const int u = k * 8 + bit;                       // sprite pixel
                    // S range of this sprite pixel -> output pixels (2 S each)
                    const int s0 = px0 + u * g.sw, s1 = s0 + g.sw;
                    for (int ox = s0 >> 1; ox <= (s1 - 1) >> 1; ++ox) {
                        const int x = x0 + ox;
                        if (x < x0 || x >= x1) continue;
                        if (g.sw >= 2 || (mk[x] & 0x3F) != 2) {
                            o[x] = cc[ci];
                            const bool shadow = srcFound ? (!tagRow[r] && ci == 1 && ((notSrc[r][k] >> (7 - bit)) & 1))
                                                         : (shadowRow >= 0 && r >= shadowRow && ci == 1);
                            mk[x] = uint8_t((g.sw >= 2 ? 1 : 2) | (tagRow[r] ? 0x80 : 0) | (shadow ? 0x40 : 0));
                        }
                        else {                                       // super-hires: two sprite pixels in one output pixel
                            const uint32_t p = o[x], q = cc[ci];
                            o[x] = (((p >> 1) & 0x7F7F7F) + ((q >> 1) & 0x7F7F7F));
                        }
                    }
                }
            }
        }
    }
    // the PLAYER tags, over every car (marked 0x80: the TV blend leaves them sharp; SUPER HI-RES draws them last)
    for (const TagJob& tj : tagJobs) {
        for (int r = 0; r < kPicRows; ++r) {
            if (!tj.rows[size_t(r)]) continue;
            const int y = y0 + tj.ly0 + r;
            if (y < y0 || y >= y1) continue;
            const uint32_t a = tj.pic - kPicLead * 16 + uint32_t(r) * 16;
            uint32_t* o = &px[size_t(y) * w];
            uint8_t* mk = &mask[size_t(y) * w];
            for (int k = 0; k < 8; ++k) {
                const uint8_t da = m.peek8(a + uint32_t(k)), db = m.peek8(a + 8 + uint32_t(k));
                if (!(da | db)) continue;
                for (int bit = 0; bit < 8; ++bit) {
                    const int ci = ((da >> (7 - bit)) & 1) | ((db >> (7 - bit)) & 1) << 1;
                    if (!ci) continue;
                    const int u = k * 8 + bit;
                    const int s0 = tj.px0 + u * g.sw, s1 = s0 + g.sw;
                    for (int ox = s0 >> 1; ox <= (s1 - 1) >> 1; ++ox) {
                        const int x = x0 + ox;
                        if (x < x0 || x >= x1) continue;
                        if (g.sw >= 2 || !(mk[x] & 0x80)) { o[x] = tj.cc[ci]; mk[x] = uint8_t((g.sw >= 2 ? 1 : 2) | 0x80); }
                        else o[x] = (((o[x] >> 1) & 0x7F7F7F) + ((tj.cc[ci] >> 1) & 0x7F7F7F));   // super-hires: two in one
                    }
                }
            }
        }
    }
}

double Renderer::carDx(bool hires) const { return hires ? dxHi : dxLo; }
double Renderer::carDy(bool hires) const { return hires ? dyHi : dyLo; }
double Renderer::carDyFrac(bool hires) const { return hires ? dyFracHi : dyFracLo; }

bool Renderer::render(const amiga::Machine& m, std::vector<uint32_t>& px, std::vector<uint8_t>& mask, int w, int lines, int firstLine) {
    views = 0;
    second.clear();
    geos.clear();
    cars.clear();
    const uint32_t a5 = game().a5;
    if (!a5 || w <= 0 || lines <= 0) return false;
    const uint32_t bmp = m.peek32(a5 + uint32_t(kTrackPlanes));
    if (bmp < 0x1000 || bmp >= 0x200000) return false;
    const std::vector<Band> bands = copperBands(m);
    std::vector<const Band*> track;
    for (const auto& b : bands) if (geo(b, bmp).ok) track.push_back(&b);
    if (track.empty()) { live_ = false; seenOn_ = 0; followedOk_ = false; voteFrames_ = 0; std::fill(&votes_[0][0], &votes_[0][0] + 16, 0); return false; }
    // a race only when the chipset shows the track of the first band (chipsetMatch): 2 frames in a row to start
    // the bands of the display: a race is (almost) all track. The pages after a race (results, menus) show the
    // track in a band under the gadgets of the page, as the main menu shows its picture: those are pages, not races
    // (0.2.2 feedback: the pages were covered by the race picture)
    int allLines = 0, trackLines = 0;
    lastBands.clear();
    for (const auto& b : bands) {
        allLines += b.last - b.first;
        char t[64];
        std::snprintf(t, sizeof t, "%s%d-%d:%04X%s", lastBands.empty() ? "" : " ", b.first, b.last, b.bplcon0, geo(b, bmp).ok ? "T" : "");
        lastBands += t;
    }
    for (const Band* b : track) trackLines += b->last - b->first;
    lastTrackShare = allLines ? double(trackLines) / allLines : 0;
    // the cars of the race move (16.16 positions of the records); kept to know a race from a still page
    {
        const uint32_t rs = m.peek32(a5 + uint32_t(kCarRecords));
        bool moved = false;
        if (rs >= 0x1000)
            for (int c = 0; c < 8; ++c) {
                const uint32_t x = m.peek32(rs + uint32_t(c) * kRecSize + kRecX), y = m.peek32(rs + uint32_t(c) * kRecSize + kRecY);
                if (x != lastX_[c] || y != lastY_[c]) moved = true;
                lastX_[c] = x; lastY_[c] = y;
            }
        if (moved) lastMove_ = m.frameCount();
        // the race loop builds the picture of every car every other frame, in two buffers (+136 the one shown,
        // +142 the other): they swap only while a race runs, from the countdown to the finish
        const uint32_t pic = rs >= 0x1000 ? m.peek32(rs + kRecPicture) : 0;
        if (pic != lastPic_) { lastPic_ = pic; lastSwap_ = m.frameCount(); }
    }
    // four human players: the game has no screen layout for four, it keeps the layout of the menu (a hires band at
    // the top, the track under it, the camera still on the grid) while the race runs. The port draws the race itself
    // while the race loop runs (the car pictures swap), countdown included.
    const bool fourSplit = !single && humans.size() >= 4 && lastSwap_ && m.frameCount() - lastSwap_ < 6;
    menuLayout_ = fourSplit;
    if (lastTrackShare < 0.8 && !fourSplit) { live_ = false; seenOn_ = 0; followedOk_ = false; voteFrames_ = 0; std::fill(&votes_[0][0], &votes_[0][0] + 16, 0); return false; }
    {
        const double share = fourSplit ? 1.0 : chipsetMatch(m, *track[0], bmp);
        lastShare = share;
        if (share >= 0.6) { ++seenOn_; seenOff_ = 0; } else { ++seenOff_; seenOn_ = 0; }
        if (!live_ && seenOn_ >= 2) live_ = true;
        // once on, the race ends only with its bands (above): in the split screen the share drops for a few frames
        // when cars and texts cover the sampled lines (0.46 measured), and the picture went back to 4:3 for a moment
        if (!live_) { followedOk_ = false; voteFrames_ = 0; std::fill(&votes_[0][0], &votes_[0][0] + 16, 0); return false; }
    }
    px.assign(size_t(w) * lines, 0u);
    mask.assign(size_t(w) * lines, 0);
    const Band& b0 = *track[0];
    const Geo g0 = geo(b0, bmp);
    const double viewW = w * 2.0 / g0.tp;                              // track pixels across the whole picture
    const uint32_t recs = m.peek32(a5 + uint32_t(kCarRecords));
    auto carPos = [&](int car, double& x, double& y) {
        const uint32_t rec = recs + uint32_t(car) * kRecSize;
        x = int32_t(m.peek32(rec + kRecX)) / 65536.0;          // about the middle of the car
        y = int32_t(m.peek32(rec + kRecY)) / 65536.0 + 20.0;
    };
    if (hires) {
        // HI-RES (1-4 human players, decision of the user 2026-11-22): one view, still, the same for everybody: the
        // whole track (1024 track pixels across, 1016 shown: 4 cut at each side, nothing of the race is there),
        // centred in height (516 rows = 258 lines of the 286). The game's own camera moved by those few pixels
        // following the car, and the split screen is not needed when every car is always on the screen.
        constexpr double kTrackRowsShown = 2.0;                        // rows per line in HI-RES
        const double shownW = w;                                       // track pixels across (one per hires pixel)
        const double left = std::floor((kTrackW - shownW) / 2);
        const double rowsShown = double(lines) * kTrackRowsShown;
        const double top = std::floor((kTrackH - rowsShown) / 2 / kTrackRowsShown) * kTrackRowsShown;
        camLeft = left; camTop = top;
        drawView(m, b0, bmp, left, top, 0, w, 0, lines, firstLine, px, mask, w, true);
        // the rows the game skips: the track one row down, the cars (mask) as in px
        std::vector<uint32_t> carsPx = px;
        std::vector<uint8_t> scratch(mask.size(), 0);
        const bool keepMenu = menuLayout_;
        drawView(m, b0, bmp, left, top + 1, 0, w, 0, lines, firstLine, px, scratch, w, true, true);
        menuLayout_ = keepMenu;
        second.swap(px);
        px.swap(carsPx);
        for (size_t i = 0; i < px.size(); ++i) if (mask[i]) second[i] = px[i];
        views = 1;
        return true;
    }
    const int n = (single || recs < 0x1000) ? 1 : std::clamp(int(humans.size()), 1, 4);
    if (n == 1 && track.size() == 1) {
        // the game's camera, wider (same centre, kept inside the track) and as high as the picture (the track
        // goes on above and below the game's band; centred when the whole track is less high than the picture)
        double left = g0.left + g0.width / 2 - viewW / 2;
        left = std::clamp(left, 0.0, std::max(0.0, kTrackW - viewW));
        const double rowsShown = double(lines) * g0.rowStep;
        double top = g0.top - double(b0.first - firstLine) * g0.rowStep;
        if (rowsShown >= kTrackH) top = std::floor((kTrackH - rowsShown) / 2 / g0.rowStep) * g0.rowStep;
        else top = std::clamp(top, 0.0, kTrackH - rowsShown);
        camLeft = left; camTop = top;
        drawView(m, b0, bmp, left, top, 0, w, 0, lines, firstLine, px, mask, w);
        views = 1;
        return true;
    }
    if (n == 1) {                                  // several bands of the game, one view each, at their lines
        for (const Band* b : track) {
            const Geo g = geo(*b, bmp);
            double l = g.left + g.width / 2 - viewW / 2;
            l = std::clamp(l, 0.0, std::max(0.0, kTrackW - viewW));
            const int ya = std::clamp(b->first - firstLine, 0, lines), yb = std::clamp(b->last - firstLine, 0, lines);
            const double top = g.top + (ya - (b->first - firstLine)) * g.rowStep;
            drawView(m, *b, bmp, l, top, 0, w, ya, yb, firstLine, px, mask, w);
            ++views;
        }
        return true;
    }
    // split screen: every view follows its player's car, at the scale of one player
    const int gap = 2;
    struct R { int x0, x1, y0, y1; };
    std::vector<R> rects;
    const int colW = (w - gap) / 2, rowH = (lines - 1) / 2;
    if (n == 2) { rects.push_back({0, colW, 0, lines}); rects.push_back({w - colW, w, 0, lines}); }
    else for (int i = 0; i < n; ++i) {
        const int c = i & 1, r = i >> 1;
        rects.push_back({c ? w - colW : 0, c ? w : colW, r ? lines - rowH : 0, r ? lines : rowH});
    }
    if (smooth_.size() < size_t(n)) smooth_.resize(size_t(n));
    for (int i = 0; i < n; ++i) {
        const R& rc = rects[size_t(i)];
        const double vw = (rc.x1 - rc.x0) * 2.0 / g0.tp, vh = double(rc.y1 - rc.y0) * g0.rowStep;
        double cx = 0, cy = 0;
        carPos(humans[size_t(i)], cx, cy);
        double left = std::clamp(cx - vw / 2, 0.0, std::max(0.0, kTrackW - vw));
        double top = vh >= kTrackH ? (kTrackH - vh) / 2 : std::clamp(cy - vh / 2, 0.0, kTrackH - vh);
        // a little smoothing: the camera follows the car without its jitter of a quarter pixel
        Cam& s = smooth_[size_t(i)];
        if (std::fabs(s.left - left) > 40 || std::fabs(s.top - top) > 40 || frame_ != m.frameCount() - 1) s = {left, top};
        s.left += (left - s.left) * 0.5; s.top += (top - s.top) * 0.5;
        left = std::round(s.left * g0.tp) / g0.tp; top = std::round(s.top);
        if (g0.rowStep > 1) top = std::floor(top / g0.rowStep) * g0.rowStep;
        drawView(m, b0, bmp, left, top, rc.x0, rc.x1, rc.y0, rc.y1, firstLine, px, mask, w);
        ++views;
    }
    frame_ = m.frameCount();
    return true;
}

// the human players of SETUP PLAYERS (control other than COMPUTER), in order: the cars the split screen follows
// (player n drives car n); and whether the display mode is a SINGLE SCREEN one or a HI-RES one (list 0, gadget 16:
// LO-RES, SPLIT SCREEN, SINGLE SCREEN, HI-RES, SPLIT HI-RES, SINGLE HI-RES)
void racePlayers(const amiga::Machine& m, uint32_t a5, Renderer& r) {
    r.humans.clear();
    r.single = false;
    r.hires = false;
    const uint32_t lists = m.peek32(a5 + uint32_t(-31864));
    if (!lists) return;
    const int cars = std::clamp(int(int16_t(m.peek16(a5 + uint32_t(-32662)))) + 1, 1, 8);
    // the game gives the human players the first cars, in the order of the players (measured: player 1 and
    // player 5 human = cars 0 and 1); the slots of SETUP PLAYERS are not car numbers
    if (const uint32_t arr = m.peek32(lists + 4 * 32 + 4)) {
        int n = 0;
        for (int p = 0; p < 8; ++p) {
            const int c = int16_t(m.peek16(arr + uint32_t(12 + p) * 32 + 12));
            if (c >= 0 && c < 7) ++n;                  // 7 REMOTELINK and 8 COMPUTER are not humans here
        }
        for (int k = 0; k < std::min(n, cars); ++k) r.humans.push_back(k);
    }
    r.hires = false;
    if (const uint32_t arr0 = m.peek32(lists + 4)) {
        const int mode = int16_t(m.peek16(arr0 + 16 * 32 + 12));
        r.single = mode == 2 || mode == 5;
        r.hires = mode >= 3;
    }
    if (r.humans.size() > 4) r.humans.resize(4);
}

std::string Renderer::relation(const amiga::Machine& m) {
    std::string out;
    const uint32_t a5 = game().a5;
    if (!a5) return out;
    const uint32_t bmp = m.peek32(a5 + uint32_t(kTrackPlanes)), recs = m.peek32(a5 + uint32_t(kCarRecords));
    char t[256];
    for (const auto& b : copperBands(m)) {
        const Geo g = geo(b, bmp);
        if (!g.ok) continue;
        std::snprintf(t, sizeof t, "band %d-%d left %.2f top %.0f width %.1f tp %d sw %d step %d bplcon1 %04X diw %04X ddf %04X\n",
                      b.first, b.last, g.left, g.top, g.width, g.tp, g.sw, g.rowStep, b.bplcon1, b.diwstrt, b.ddfstrt);
        out += t;
        for (int s = 0; s < 8; ++s) {
            const uint32_t pt = b.sprpt[s] + kPicLead * 16;
            for (int c = 0; c < 8; ++c) {
                const uint32_t rec = recs + uint32_t(c) * kRecSize;
                const bool cur = m.peek32(rec + kRecPicture) == pt, oth = m.peek32(rec + kRecPicture + 6) == pt;
                if (!cur && !oth) continue;
                const int hs = ((b.sprpos[s] & 0xFF) << 1 | (b.sprctl[s] & 1)) * 4 + ((b.sprctl[s] >> 3) & 1) * 2 + ((b.sprctl[s] >> 4) & 1);
                const int vs = (b.sprpos[s] >> 8) | (b.sprctl[s] & 4) << 6;
                const double rx = int32_t(m.peek32(rec + kRecX)) / 65536.0, ry = int32_t(m.peek32(rec + kRecY)) / 65536.0;
                const double sxw = hs - g.diwL * 4.0;                  // S from the window's left edge
                const double lw = vs - b.first;                        // lines from the band's first line
                std::snprintf(t, sizeof t, "  spr%d car%d %s hs %d vs %d  dx %.2f dy %.2f\n", s, c, cur ? "cur" : "oth", hs, vs,
                              sxw - (rx - g.left) * g.tp, lw + kPicLead - (ry - g.top) / g.rowStep);
                out += t;
            }
        }
    }
    return out;
}

} // namespace us

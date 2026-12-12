// Ultimate SuperSkidMarks Recomp: the pictures of REMASTERED MODE at the resolution of the screen (see hires.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "us/pool.h"
#include "us/hires.h"
#include "us/trackart.h"
#include "us/carart.h"
#include "build/trackpool.h"
#include <algorithm>
#include <cmath>
#include <cmath>
#include <functional>
#include <thread>

namespace us {

namespace {

constexpr int kW = wm::kTrackW, kH = wm::kTrackH;
constexpr size_t kPlane = wm::kTrackPlane, kStride = wm::kTrackStride;

// rows [0, n) shared among the cores (a few threads per frame: cheap next to the work)
void parallelRows(int n, const std::function<void(int, int)>& f) { RowPool::instance().run(n, f); }   // us/pool.h

inline dm::Rgb rgbOf(uint32_t c) { return dm::Rgb{uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)}; }

inline uint32_t bilinear(const uint32_t* t0, const uint32_t* t1, int x, unsigned fx, unsigned fy) {
    const uint32_t a = t0[x], b = t0[x + 1], c = t1[x], d = t1[x + 1];
    const uint32_t rbT = ((a & 0xFF00FF) * (256 - fx) + (b & 0xFF00FF) * fx) >> 8 & 0xFF00FF;
    const uint32_t rbB = ((c & 0xFF00FF) * (256 - fx) + (d & 0xFF00FF) * fx) >> 8 & 0xFF00FF;
    const uint32_t gT = ((a & 0xFF00) * (256 - fx) + (b & 0xFF00) * fx) >> 8 & 0xFF00;
    const uint32_t gB = ((c & 0xFF00) * (256 - fx) + (d & 0xFF00) * fx) >> 8 & 0xFF00;
    return ((rbT * (256 - fy) + rbB * fy) >> 8 & 0xFF00FF) | ((gT * (256 - fy) + gB * fy) >> 8 & 0xFF00);
}

inline dm::Rgb mix(dm::Rgb a, dm::Rgb b, unsigned w) {   // w: 0 = a, 256 = b
    return dm::Rgb{uint8_t((a.r * (256 - w) + b.r * w) >> 8), uint8_t((a.g * (256 - w) + b.g * w) >> 8), uint8_t((a.b * (256 - w) + b.b * w) >> 8)};
}

} // namespace

void scaleTrack(const RemasterTrack& art, double k, std::vector<uint32_t>& scaled, int& SW, int& SH) {
    SW = int(std::lround(kW * k)); SH = int(std::lround(kH * k));
    scaled.resize(size_t(SW) * SH);
    const bool half = k < 3.0;                         // smaller scales: from the 2x picture (less aliasing)
    const int f = half ? 2 : 4, aw = half ? art.hw : art.w, ah = half ? art.hh : art.h;
    const uint32_t* pic = half ? art.half.data() : art.px.data();
    std::vector<int> ia(static_cast<size_t>(SW));
    std::vector<uint16_t> fa(static_cast<size_t>(SW));
    for (int x = 0; x < SW; ++x) {
        const double u = (x + 0.5) / k * f - 0.5;
        const int i = std::clamp(int(std::floor(u)), 0, aw - 2);
        ia[size_t(x)] = i; fa[size_t(x)] = uint16_t(std::clamp(u - i, 0.0, 1.0) * 256);
    }
    const int sw = SW;
    parallelRows(SH, [&](int ya, int yb) {
        for (int y = ya; y < yb; ++y) {
            const double v = (y + 0.5) / k * f - 0.5;
            const int j = std::clamp(int(std::floor(v)), 0, ah - 2);
            const unsigned fy = unsigned(std::clamp(v - j, 0.0, 1.0) * 256);
            const uint32_t* t0 = pic + size_t(j) * size_t(aw);
            const uint32_t* t1 = t0 + aw;
            uint32_t* o = &scaled[size_t(y) * sw];
            for (int x = 0; x < sw; ++x) o[x] = bilinear(t0, t1, ia[size_t(x)], fa[size_t(x)], fy);
        }
    });
}

void shadowCoverage(const std::vector<uint8_t>& mask, int w, int lines, std::vector<uint8_t>& cov) {
    const size_t n = size_t(w) * size_t(lines);
    cov.assign(n, 0);
    if (mask.size() < n || w <= 0 || lines <= 0) return;
    static thread_local std::vector<uint8_t> a, b;
    a.assign(n, 0);
    bool any = false;
    for (size_t i = 0; i < n; ++i) if (mask[i] & 0x40) { a[i] = 1; any = true; }
    if (!any) return;
    // the holes of the checkerboard: gaps of up to 3 pixels across and 2 rows down between shadow pixels
    b = a;
    for (int y = 0; y < lines; ++y) {
        uint8_t* r = &b[size_t(y) * w];
        int last = -100;
        for (int x = 0; x < w; ++x) if (a[size_t(y) * w + x]) { if (x - last > 1 && x - last <= 4) std::fill(r + last + 1, r + x, uint8_t(1)); last = x; }
    }
    a = b;
    for (int x = 0; x < w; ++x) {
        int last = -100;
        for (int y = 0; y < lines; ++y) if (b[size_t(y) * w + x]) { if (y - last > 1 && y - last <= 3) for (int k = last + 1; k < y; ++k) a[size_t(k) * w + x] = 1; last = y; }
    }
    // never over a body: a car's own pixels (the game's picture, ours drawn over it anyway)
    for (size_t i = 0; i < n; ++i) if ((mask[i] & 0x3F) && !(mask[i] & 0x40) && !(mask[i] & 0x80)) a[i] = 0;
    // soft edges: 3 x 3 average (one native pixel of fall-off)
    for (int y = 0; y < lines; ++y)
        for (int x = 0; x < w; ++x) {
            int s = 0;
            for (int dy = -1; dy <= 1; ++dy) {
                const int yy = y + dy;
                if (yy < 0 || yy >= lines) continue;
                const uint8_t* r = &a[size_t(yy) * w];
                for (int dx = -1; dx <= 1; ++dx) { const int xx = x + dx; if (xx >= 0 && xx < w) s += r[xx]; }
            }
            if (s) cov[size_t(y) * w + x] = uint8_t(std::min(255, (s * 255 + 4) / 9 + (a[size_t(y) * w + x] ? 60 : 0)));
        }
}

int remasterScale(int outH) { return std::clamp(int(std::lround(outH / 572.0)), 1, 3); }

bool composeRace(const amiga::Machine& m, const Renderer& r, const std::vector<uint32_t>& px, const std::vector<uint8_t>& mask,
                 const std::vector<uint32_t>& second, int w, int lines, const RemasterTrack& art, int q, std::vector<dm::Rgb>& out,
                 bool newCars) {
    if (r.geos.empty() || q < 1 || px.size() < size_t(w) * lines || !art.planes) return false;
    const uint8_t* live = (r.trackBmp >= 0x1000 && r.trackBmp + 4 * kPlane <= 0x200000) ? const_cast<amiga::Machine&>(m).chip() + r.trackBmp : nullptr;   // the track is in chip memory
    if (!live) return false;
    const uint8_t* orig = art.planes;
    const int W = w * q, H = lines * 2 * q;
    out.resize(size_t(W) * H);

    // the pixels the game has changed on the track (skid marks, texts): one bit each, 128 bytes per row
    static std::vector<uint8_t> diff, rowAny;
    diff.resize(kStride * kH);
    rowAny.assign(kH, 0);
    for (int y = 0; y < kH; ++y) {
        uint8_t any = 0;
        for (size_t b = 0; b < kStride; ++b) {
            const size_t i = size_t(y) * kStride + b;
            const uint8_t d = uint8_t((live[i] ^ orig[i]) | (live[i + kPlane] ^ orig[i + kPlane]) | (live[i + 2 * kPlane] ^ orig[i + 2 * kPlane]) |
                                      (live[i + 3 * kPlane] ^ orig[i + 3 * kPlane]));
            diff[i] = d;
            any |= d;
        }
        rowAny[size_t(y)] = any != 0;
    }
    auto marked = [&](int x, int y) -> unsigned {
        if (unsigned(x) >= unsigned(kW) || unsigned(y) >= unsigned(kH)) return 0;
        return (diff[size_t(y) * kStride + size_t(x >> 3)] >> (7 - (x & 7))) & 1;
    };
    auto liveIdx = [&](int x, int y) {
        const size_t i = size_t(y) * kStride + size_t(x >> 3);
        const int sh = 7 - (x & 7);
        return ((live[i] >> sh) & 1) | ((live[i + kPlane] >> sh) & 1) << 1 | ((live[i + 2 * kPlane] >> sh) & 1) << 2 | ((live[i + 3 * kPlane] >> sh) & 1) << 3;
    };
    // coverage 0-256 of the changed pixels -> opacity: a smoothstep around the middle (round edges at any scale)
    static uint8_t curve[257];
    static bool curveMade = false;
    if (!curveMade) {
        for (int k = 0; k <= 256; ++k) {
            const double t = std::clamp((k / 256.0 - 0.30) / 0.40, 0.0, 1.0);
            curve[k] = uint8_t(std::lround(t * t * (3 - 2 * t) * 250));
        }
        curveMade = true;
    }

    // The remastered picture resampled once to the scale of the output (k output pixels per track pixel, the same
    // across and down in every mode): every output pixel is then a single read, the camera moves by whole output
    // pixels (a sixth of a track pixel at 1440 lines). Kept until the track or the scale changes.
    static std::vector<uint32_t> scaled;
    static uint64_t scaledFor = 0;
    static double scaledK = 0;
    static int SW = 0, SH = 0;
    const double k = q * r.geos[0].tp / 2.0;
    if (scaledFor != art.serial || scaledK != k) {
        scaledFor = art.serial; scaledK = k;
        scaleTrack(art, k, scaled, SW, SH);
    }

    // per view: where its columns fall in the scaled picture and among the track pixels (marks)
    struct V {
        const Renderer::ViewGeo* g;
        int off;                           // scaled column = output column + off
        std::vector<int> im;               // per column of the view: track column left of the sample point (marks)
        std::vector<uint16_t> fm;
        uint8_t lut[3][256];
        bool plain;
    };
    std::vector<V> vs(r.geos.size());
    static std::vector<uint8_t> shadowCov;
    if (newCars) shadowCoverage(mask, w, lines, shadowCov);
    std::vector<int> nxOf(static_cast<size_t>(W));
    for (int X = 0; X < W; ++X) nxOf[size_t(X)] = X / q;
    for (size_t kv = 0; kv < r.geos.size(); ++kv) {
        V& v = vs[kv];
        const auto& g = r.geos[kv];
        v.g = &g;
        v.off = int(std::floor(g.left * k - g.x0 * q + 0.5));
        const int X0 = g.x0 * q, X1 = g.x1 * q;
        v.im.resize(size_t(X1 - X0)); v.fm.resize(v.im.size());
        for (int X = X0; X < X1; ++X) {
            const double um = (X + v.off + 0.5) / k - 0.5;
            v.im[size_t(X - X0)] = int(std::floor(um));
            v.fm[size_t(X - X0)] = uint16_t((um - std::floor(um)) * 256);
        }
        // the colours follow the game's palette (fades) by the ratio of its colours to the file's
        double liveS[3] = {}, fileS[3] = {};
        for (int c = 0; c < 16; ++c) {
            liveS[0] += (g.pal[c] >> 16) & 255; liveS[1] += (g.pal[c] >> 8) & 255; liveS[2] += g.pal[c] & 255;
            for (int ch = 0; ch < 3; ++ch) fileS[ch] += art.pal[c][ch];
        }
        double gain[3];
        for (int ch = 0; ch < 3; ++ch) gain[ch] = fileS[ch] > 0 ? std::min(1.5, liveS[ch] / fileS[ch]) : 1.0;
        v.plain = std::fabs(gain[0] - 1) < 0.08 && std::fabs(gain[1] - 1) < 0.08 && std::fabs(gain[2] - 1) < 0.08;
        for (int ch = 0; ch < 3; ++ch)
            for (int x = 0; x < 256; ++x) v.lut[ch][x] = uint8_t(std::min(255.0, x * gain[ch] + 0.5));
    }

    parallelRows(H, [&](int ya, int yb) {
        std::vector<uint8_t> inView(static_cast<size_t>(W));
        for (int Y = ya; Y < yb; ++Y) {
            const int ny = Y / q, line = ny >> 1;
            dm::Rgb* o = &out[size_t(Y) * W];
            const bool other = (ny & 1) && second.size() == px.size();
            const uint32_t* nat = &(other ? second : px)[size_t(line) * w];
            const uint32_t* car = &px[size_t(line) * w];
            const uint8_t* mk = &mask[size_t(line) * w];
            std::fill(inView.begin(), inView.end(), 0);
            for (const V& v : vs) {
                const auto& g = *v.g;
                if (line < g.y0 || line >= g.y1) continue;
                const int X0 = g.x0 * q, X1 = g.x1 * q;
                std::fill(inView.begin() + X0, inView.begin() + X1, 1);
                const double ty = g.top + ((Y + 0.5) / q / 2.0 - g.y0) * g.rowStep;
                const int sy = int(std::floor(ty * k));
                if (ty < 0 || sy < 0 || sy >= SH) { for (int X = X0; X < X1; ++X) o[X] = dm::Rgb{0, 0, 0}; continue; }
                const uint32_t* srow = &scaled[size_t(sy) * SW];
                const int xa = std::max(X0, -v.off), xb = std::min(X1, SW - v.off);
                for (int X = X0; X < std::min(xa, X1); ++X) o[X] = dm::Rgb{0, 0, 0};
                for (int X = std::max(xb, X0); X < X1; ++X) o[X] = dm::Rgb{0, 0, 0};
                if (v.plain) for (int X = xa; X < xb; ++X) o[X] = rgbOf(srow[X + v.off]);
                else for (int X = xa; X < xb; ++X) { const uint32_t c = srow[X + v.off]; o[X] = dm::Rgb{v.lut[0][(c >> 16) & 255], v.lut[1][(c >> 8) & 255], v.lut[2][c & 255]}; }
                // the pixels the game changed, over the picture with smooth edges, in its colours
                const double vm = ty - 0.5;
                const int jm = int(std::floor(vm));
                const unsigned fym = unsigned((vm - jm) * 256);
                const bool marks = (jm >= 0 && jm < kH && rowAny[size_t(jm)]) || (jm + 1 >= 0 && jm + 1 < kH && rowAny[size_t(jm + 1)]);
                if (!marks) continue;
                const uint8_t* d0 = jm >= 0 && jm < kH ? &diff[size_t(jm) * kStride] : nullptr;
                const uint8_t* d1 = jm + 1 >= 0 && jm + 1 < kH ? &diff[size_t(jm + 1) * kStride] : nullptr;
                for (int X = xa; X < xb; ++X) {
                    const int xm = v.im[size_t(X - X0)];
                    const int ba = xm >> 3, bb = (xm + 1) >> 3;
                    if (unsigned(ba) < kStride && unsigned(bb) < kStride && !((d0 ? d0[ba] | d0[bb] : 0) | (d1 ? d1[ba] | d1[bb] : 0))) continue;
                    const unsigned m00 = marked(xm, jm), m10 = marked(xm + 1, jm), m01 = marked(xm, jm + 1), m11 = marked(xm + 1, jm + 1);
                    if (!(m00 | m10 | m01 | m11)) continue;
                    const unsigned fx = v.fm[size_t(X - X0)];
                    const unsigned top = m00 * (256 - fx) + m10 * fx, bot = m01 * (256 - fx) + m11 * fx;
                    const unsigned cov = (top * (256 - fym) + bot * fym) >> 8;
                    const int sx = fx < 128 ? ((m00 | m01) ? xm : xm + 1) : ((m10 | m11) ? xm + 1 : xm);
                    const int syy = fym < 128 ? (marked(sx, jm) ? jm : jm + 1) : (marked(sx, jm + 1) ? jm + 1 : jm);
                    o[X] = mix(o[X], rgbOf(g.pal[liveIdx(sx, syy)]), curve[std::min(256u, cov)]);
                }
            }
            // the cars and what is not a view: the native picture by whole pixels
            for (int X = 0; X < W; ++X) {
                const int nx = nxOf[size_t(X)];
                const bool ours = newCars && (mk[nx] & 0x3F) && !(mk[nx] & 0xC0);     // drawn below with the remastered cars
                // the shadow of a car: the game's (a checkerboard of $333 under the car, on the ground also in a jump),
                // as one soft see-through shape that darkens the ground (shadowCoverage)
                const unsigned cv = newCars ? shadowCov[size_t(line) * w + nx] : 0u;
                if (cv && !(mk[nx] & 0x3F && !(mk[nx] & 0x40) && !ours)) {
                    if (inView[size_t(X)]) {
                        const unsigned keep = 256 - cv * kShadowDark / 255;
                        o[X] = dm::Rgb{uint8_t(o[X].r * keep >> 8), uint8_t(o[X].g * keep >> 8), uint8_t(o[X].b * keep >> 8)};
                    } else o[X] = rgbOf(nat[nx]);
                } else if (mk[nx] && !ours) o[X] = rgbOf(car[nx]);
                else if (ours) { if (!inView[size_t(X)]) o[X] = rgbOf(nat[nx]); }
                else if (!inView[size_t(X)]) o[X] = rgbOf(nat[nx]);
            }
        }
    });
    // REMASTERED MODE: our cars, over the track, back to front as the game draws them; their pixels are q x q
    // output pixels; the shadows darken what is under them
    if (newCars) {
        auto& ca = CarArt::instance();
        double gain[3] = {1, 1, 1};
        if (!vs.empty()) for (int ch = 0; ch < 3; ++ch) gain[ch] = vs[0].lut[ch][200] / 200.0;
        for (const auto& c : r.cars) {
            CarArt::Cell cell;
            if (!ca.cell(c.vehicle, c.hires, c.dir, c.phase, c.paint, cell)) continue;
            const auto& g = r.geos[size_t(std::clamp(c.view, 0, int(r.geos.size()) - 1))];
            const int vx0 = g.x0 * q, vx1 = g.x1 * q, vy0 = g.y0 * 2 * q, vy1 = g.y1 * 2 * q;
            const int X0 = int(std::lround((c.cx - cell.cx - 0.5) * q)), Yg = int(std::lround((c.cy - cell.cy - 0.5) * q));
            const int lift = int(std::lround(c.lift * q)), bodyDy = int(std::lround(c.bodyDy * q));
            // the body only: the shadow is the game's (the sprite's pixels that are not the vehicle's picture, marked
            // 0x40 by the renderer, see-through above), on the ground and in a jump; translucent pixels of older models
            // (their own shadow) are not drawn (0.4.6: models without shadow, as the original pictures)
            for (int pass = 1; pass < 2; ++pass)
            for (int j = 0; j < cell.size; ++j) {
                const uint32_t* row = cell.px + size_t(j) * cell.stride;
                const int Y0 = Yg + bodyDy + (pass ? 0 : lift);
                for (int i = 0; i < cell.size; ++i) {
                    const uint32_t p = row[i];
                    const unsigned a = p >> 24;
                    if (!a || (a == 255) != (pass == 1)) continue;
                    if (pass == 0 && c.lift > 0) continue;   // in a jump the game's own shadow is shown (above)
                    dm::Rgb col{uint8_t(std::min(255.0, ((p >> 16) & 255) * gain[0])), uint8_t(std::min(255.0, ((p >> 8) & 255) * gain[1])),
                                uint8_t(std::min(255.0, (p & 255) * gain[2]))};
                    for (int yy = 0; yy < q; ++yy) {
                        const int Y = Y0 + j * q + yy;
                        if (Y < vy0 || Y >= vy1 || Y >= H) continue;
                        dm::Rgb* o = &out[size_t(Y) * W];
                        for (int xx = 0; xx < q; ++xx) {
                            const int X = X0 + i * q + xx;
                            if (X < vx0 || X >= vx1 || X >= W) continue;
                            o[X] = a == 255 ? col : mix(o[X], col, a);
                        }
                    }
                }
            }
        }
        // the PLAYER tags over everything (0.5.0 feedback: under the cars in HI-RES)
        for (int line = 0; line < lines; ++line) {
            const uint8_t* mk = &mask[size_t(line) * w];
            for (int nx = 0; nx < w; ++nx) {
                if (!(mk[nx] & 0x80)) continue;
                const dm::Rgb c = rgbOf(px[size_t(line) * w + nx]);
                for (int Y = line * 2 * q; Y < (line + 1) * 2 * q && Y < H; ++Y)
                    for (int X = nx * q; X < (nx + 1) * q && X < W; ++X) out[size_t(Y) * W + X] = c;
            }
        }
    }
    return true;
}

int composeMenu(const std::vector<dm::Rgb>& view, int vw, int vh, const std::vector<uint32_t>& fb, int fbW, int fbH, int fbX, int fbY,
                int q, std::vector<dm::Rgb>& out, const std::vector<uint8_t>* sprites) {
    // the pointer (a sprite) over a thumbnail: the thumbnail kept as recognised before, the pointer drawn over it
    // (0.3.0 feedback: it passed behind the thumbnails, and the classic ones flashed for a frame)
    static int lastMatch[kTracksPerFile] = {-1, -1, -1, -1, -1, -1};
    const bool haveSpr = sprites && sprites->size() == fb.size();
    auto spr = [&](int x, int y) { return haveSpr && (*sprites)[size_t(y) * fbW + size_t(x)] != 0; };
    const int W = vw * q, H = vh * q;
    out.resize(size_t(W) * H);
    parallelRows(H, [&](int ya, int yb) {
        for (int Y = ya; Y < yb; ++Y) {
            const dm::Rgb* s = &view[size_t(Y / q) * vw];
            dm::Rgb* o = &out[size_t(Y) * W];
            for (int X = 0; X < W; ++X) o[X] = s[X / q];
        }
    });
    // the track selection page: the thumbnails of the game recognised, drawn again from the remastered tracks
    auto& rm = Remaster::instance();
    if (!rm.indexed() || rm.inPool() == 0) return 0;
    if (kThumbX + 5 * kThumbStep + kThumbW >= fbW || kThumbY + kThumbH > fbH) return 0;
    int drawn = 0;
    std::vector<uint32_t> rgb(size_t(kThumbW) * kThumbH);
    for (int col = 0; col < kTracksPerFile; ++col) {
        const int x0 = kThumbX + col * kThumbStep;
        bool covered = false;
        for (int y = kThumbY; y < kThumbY + kThumbH && !covered; ++y)
            for (int x = x0; x <= x0 + kThumbW && !covered; ++x) covered = spr(x, y);
        bool frame = true;                   // the black line right of every thumbnail
        for (int y = kThumbY; y < kThumbY + kThumbH && frame; ++y)
            frame = spr(x0 + kThumbW, y) || (fb[size_t(y) * fbW + size_t(x0 + kThumbW)] & 0xFFFFFF) == 0;
        if (!frame) { lastMatch[col] = -1; continue; }
        int n = -1;
        if (covered && lastMatch[col] >= 0) n = lastMatch[col];
        else {
            for (int y = 0; y < kThumbH; ++y)
                for (int x = 0; x < kThumbW; ++x) rgb[size_t(y) * kThumbW + size_t(x)] = fb[size_t(kThumbY + y) * fbW + size_t(x0 + x)] & 0xFFFFFF;
            n = rm.matchThumb(rgb.data(), col);
            if (n < 0 && covered) n = lastMatch[col];
        }
        lastMatch[col] = n;
        if (n < 0) continue;
        const RemasterThumb* t = rm.thumb(n);
        if (!t) continue;
        // the rectangle in the output: the view starts at fb (fbX, fbY), one picture line = 2 view rows
        const int X0 = (x0 - fbX) * q, X1 = (x0 + kThumbW - fbX) * q;
        const int Y0 = (kThumbY - fbY) * 2 * q, Y1 = (kThumbY + kThumbH - fbY) * 2 * q;
        for (int Y = std::max(0, Y0); Y < std::min(H, Y1); ++Y) {
            const double v = (Y - Y0 + 0.5) * t->h / double(Y1 - Y0) - 0.5;
            const int j = std::clamp(int(std::floor(v)), 0, t->h - 2);
            const unsigned fy = unsigned(std::clamp(v - j, 0.0, 1.0) * 256);
            const uint32_t* t0 = &t->px[size_t(j) * t->w];
            const uint32_t* t1 = t0 + t->w;
            for (int X = std::max(0, X0); X < std::min(W, X1); ++X) {
                const double u = (X - X0 + 0.5) * t->w / double(X1 - X0) - 0.5;
                const int i = std::clamp(int(std::floor(u)), 0, t->w - 2);
                const int fx = fbX + X / q, fy2 = fbY + Y / (2 * q);
                if (spr(fx, fy2)) continue;          // the pointer stays in front (out already has the view there)
                out[size_t(Y) * W + size_t(X)] = rgbOf(bilinear(t0, t1, i, unsigned(std::clamp(u - i, 0.0, 1.0) * 256), fy));
            }
        }
        ++drawn;
    }
    return drawn;
}

} // namespace us

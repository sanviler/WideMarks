// WideMarks: pixel art drawn larger, still as pixel art (see pixart.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/pixart.h"
#include <algorithm>
#include <cmath>

namespace wm::pix {
namespace {

dm::Rgb mixc(dm::Rgb a, dm::Rgb b, float t) {
    return {uint8_t(a.r + (b.r - a.r) * t + 0.5f), uint8_t(a.g + (b.g - a.g) * t + 0.5f), uint8_t(a.b + (b.b - a.b) * t + 0.5f)};
}
dm::Rgb scaled(dm::Rgb c, float k) {
    return {uint8_t(std::min(255.f, c.r * k + 0.5f)), uint8_t(std::min(255.f, c.g * k + 0.5f)), uint8_t(std::min(255.f, c.b * k + 0.5f))};
}
// 8-neighbour dilation of a mask by r pixels (square)
std::vector<uint8_t> dilate(const std::vector<uint8_t>& m, int w, int h, int r) {
    if (r <= 0) return m;
    std::vector<uint8_t> t(m.size(), 0), o(m.size(), 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t v = 0;
            for (int d = -r; d <= r && !v; ++d) { const int xx = x + d; if (xx >= 0 && xx < w) v = m[size_t(y) * w + xx]; }
            t[size_t(y) * w + x] = v;
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t v = 0;
            for (int d = -r; d <= r && !v; ++d) { const int yy = y + d; if (yy >= 0 && yy < h) v = t[size_t(yy) * w + x]; }
            o[size_t(y) * w + x] = v;
        }
    return o;
}

} // namespace

void Bitmap::put(const Bitmap& src, int x, int y) {
    const int nw = std::max(w, x + src.w), nh = std::max(h, y + src.h);
    if (nw != w || nh != h) {
        Bitmap g(nw, nh);
        for (int yy = 0; yy < h; ++yy) for (int xx = 0; xx < w; ++xx) g(xx, yy) = (*this)(xx, yy);
        *this = std::move(g);
    }
    for (int yy = 0; yy < src.h; ++yy)
        for (int xx = 0; xx < src.w; ++xx)
            if (src.v[size_t(yy) * src.w + xx] && x + xx >= 0 && y + yy >= 0) (*this)(x + xx, y + yy) = src.v[size_t(yy) * src.w + xx];
}

void Bitmap::bounds(int& x0, int& y0, int& x1, int& y1) const {
    x0 = w; y0 = h; x1 = 0; y1 = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (v[size_t(y) * w + x]) { x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x + 1); y1 = std::max(y1, y + 1); }
    if (x1 <= x0) x0 = y0 = x1 = y1 = 0;
}

Bitmap scale2x(const Bitmap& b) {
    Bitmap o(b.w * 2, b.h * 2);
    for (int y = 0; y < b.h; ++y)
        for (int x = 0; x < b.w; ++x) {
            const uint8_t E = b.at(x, y), B = b.at(x, y - 1), D = b.at(x - 1, y), F = b.at(x + 1, y), H = b.at(x, y + 1);
            uint8_t e0 = E, e1 = E, e2 = E, e3 = E;
            if (B != H && D != F) {
                if (D == B) e0 = D;
                if (B == F) e1 = F;
                if (D == H) e2 = D;
                if (H == F) e3 = F;
            }
            o(2 * x, 2 * y) = e0; o(2 * x + 1, 2 * y) = e1; o(2 * x, 2 * y + 1) = e2; o(2 * x + 1, 2 * y + 1) = e3;
        }
    return o;
}

Bitmap slant(const Bitmap& b, float k) {
    const int extra = int(std::ceil(std::abs(k) * b.h));
    Bitmap o(b.w + extra, b.h);
    for (int y = 0; y < b.h; ++y) {
        const int dx = int(std::floor(k * float(b.h - 1 - y) + 0.5f));
        for (int x = 0; x < b.w; ++x) if (b.v[size_t(y) * b.w + x]) o(x + dx, y) = b.v[size_t(y) * b.w + x];
    }
    return o;
}

Sprite render(const Bitmap& b, const Style& st) {
    Sprite s;
    if (b.empty()) return s;
    const int ring = std::max(0, st.outline) + std::max(0, st.outline2);
    const int ex = std::max(0, st.extrude);
    const int ml = ring + std::max({0, -st.shadowDx, -ex * st.exDx}) + 1, mt = ring + std::max({0, -st.shadowDy, -ex * st.exDy}) + 1;
    const int mr = ring + std::max({0, st.shadowDx, ex * st.exDx}) + 1, mb = ring + std::max({0, st.shadowDy, ex * st.exDy}) + 1;
    const int w = b.w + ml + mr, h = b.h + mt + mb;
    s.w = w; s.h = h; s.ox = ml; s.oy = mt;
    s.rgb.assign(size_t(w) * h, dm::Rgb{0, 0, 0});
    s.a.assign(size_t(w) * h, 0);
    std::vector<uint8_t> face(size_t(w) * h, 0);
    for (int y = 0; y < b.h; ++y)
        for (int x = 0; x < b.w; ++x) face[size_t(y + mt) * w + x + ml] = b.v[size_t(y) * b.w + x];
    std::vector<uint8_t> fm(face.size());
    for (size_t i = 0; i < face.size(); ++i) fm[i] = face[i] != 0;
    const std::vector<uint8_t> o1 = dilate(fm, w, h, std::max(0, st.outline));
    const std::vector<uint8_t> o2 = dilate(o1, w, h, std::max(0, st.outline2));     // whole silhouette
    auto set = [&](int x, int y, dm::Rgb c, uint8_t a) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        const size_t i = size_t(y) * w + x;
        s.rgb[i] = c; s.a[i] = a;
    };
    // shadow, then the extrusion from far to near, then the rings, then the face
    if (st.shadowDx || st.shadowDy)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (o2[size_t(y) * w + x]) set(x + st.shadowDx, y + st.shadowDy, st.shadowColor, st.shadowAlpha);
    for (int k = ex; k >= 1; --k) {
        const float t = ex > 1 ? float(k - 1) / float(ex - 1) : 0.f;
        const dm::Rgb c = mixc(st.extrudeTop, st.extrudeBottom, t);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (o2[size_t(y) * w + x]) set(x + k * st.exDx, y + k * st.exDy, c, 255);
    }
    int fx0, fy0, fx1, fy1;
    b.bounds(fx0, fy0, fx1, fy1);
    fy0 += mt; fy1 += mt;
    const int bands = std::max(1, st.bands);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * w + x;
            if (!o2[i]) continue;
            if (!fm[i]) { set(x, y, o1[i] ? st.outlineColor : st.outline2Color, 255); continue; }
            const int band = std::min(bands - 1, (y - fy0) * bands / std::max(1, fy1 - fy0));
            dm::Rgb c = mixc(st.faceTop, st.faceBottom, bands > 1 ? float(band) / float(bands - 1) : 0.f);
            if (st.bevel) {
                const bool up = y > 0 && fm[i - size_t(w)], down = y + 1 < h && fm[i + size_t(w)];
                if (!up) c = st.bevelLight;
                else if (!down) c = scaled(c, st.bevelDark);
            }
            if (face[i] == 2) c = scaled(c, st.soft);
            else if (face[i] == 3) c = st.detail;
            set(x, y, c, 255);
        }
    return s;
}

void blit(const Sprite& s, int px, std::vector<dm::Rgb>& out, int ow, int oh, int x, int y, unsigned opacity, int clipX0, int clipX1) {
    const int cx0 = std::max(0, clipX0), cx1 = std::min(ow, clipX1);
    if (s.empty() || px <= 0) return;
    const int X0 = x - s.ox * px, Y0 = y - s.oy * px;
    for (int sy = 0; sy < s.h; ++sy) {
        const int by = Y0 + sy * px;
        if (by + px <= 0 || by >= oh) continue;
        for (int sx = 0; sx < s.w; ++sx) {
            const size_t i = size_t(sy) * s.w + sx;
            const unsigned a = unsigned(s.a[i]) * opacity >> 8;
            if (!a) continue;
            const int bx = X0 + sx * px;
            if (bx + px <= cx0 || bx >= cx1) continue;
            const dm::Rgb c = s.rgb[i];
            for (int yy = std::max(0, by); yy < std::min(oh, by + px); ++yy) {
                dm::Rgb* row = &out[size_t(yy) * ow];
                for (int xx = std::max(cx0, bx); xx < std::min(cx1, bx + px); ++xx) {
                    dm::Rgb& o = row[xx];
                    if (a >= 255) o = c;
                    else {
                        o.r = uint8_t((c.r * a + o.r * (255 - a)) / 255);
                        o.g = uint8_t((c.g * a + o.g * (255 - a)) / 255);
                        o.b = uint8_t((c.b * a + o.b * (255 - a)) / 255);
                    }
                }
            }
        }
    }
}

Sprite rotated(const Sprite& s, bool clockwise) {
    Sprite r;
    r.w = s.h; r.h = s.w;
    r.rgb.resize(s.rgb.size()); r.a.resize(s.a.size());
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x) {
            const int nx = clockwise ? s.h - 1 - y : y, ny = clockwise ? x : s.w - 1 - x;
            r.rgb[size_t(ny) * r.w + nx] = s.rgb[size_t(y) * s.w + x];
            r.a[size_t(ny) * r.w + nx] = s.a[size_t(y) * s.w + x];
        }
    r.ox = 0; r.oy = 0;
    return r;
}

void box(std::vector<dm::Rgb>& out, int ow, int oh, int x, int y, int w, int h, int px, int cut, dm::Rgb fill, dm::Rgb fillBottom, int rim,
         dm::Rgb rimColor, unsigned opacity) {
    px = std::max(1, px);
    const int cw = (w + px - 1) / px, ch = (h + px - 1) / px;      // in blocks
    for (int by = 0; by < ch; ++by)
        for (int bx = 0; bx < cw; ++bx) {
            // corners cut as stairs: block (bx, by) is outside when it is in the triangle of a corner
            const int dx = std::min(bx, cw - 1 - bx), dy = std::min(by, ch - 1 - by);
            if (dx + dy < cut) continue;
            const bool onRim = dx < rim || dy < rim || dx + dy < cut + rim;
            const float t = ch > 1 ? float(by) / float(ch - 1) : 0.f;
            const dm::Rgb c = onRim ? rimColor : mixc(fill, fillBottom, std::floor(t * 4.f) / 3.f > 1 ? 1.f : std::floor(t * 4.f) / 3.f);
            for (int yy = std::max(0, y + by * px); yy < std::min({oh, y + (by + 1) * px, y + h}); ++yy)
                for (int xx = std::max(0, x + bx * px); xx < std::min({ow, x + (bx + 1) * px, x + w}); ++xx) {
                    dm::Rgb& o = out[size_t(yy) * ow + xx];
                    o = opacity >= 256 ? c : mixc(o, c, float(opacity) / 256.f);
                }
        }
}

} // namespace wm::pix

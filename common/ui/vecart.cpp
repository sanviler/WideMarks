// WideMarks: pixel art -> vector shapes -> anti-aliased pictures (see vecart.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/vecart.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace wm::vec {

void Shape::bounds() {
    x0 = y0 = 1e30f; x1 = y1 = -1e30f;
    for (const auto& c : contours)
        for (const Pt& p : c) { x0 = std::min(x0, p.x); y0 = std::min(y0, p.y); x1 = std::max(x1, p.x); y1 = std::max(y1, p.y); }
    if (contours.empty()) x0 = y0 = x1 = y1 = 0;
}

void Shape::translate(float dx, float dy) {
    for (auto& c : contours) for (Pt& p : c) { p.x += dx; p.y += dy; }
    x0 += dx; x1 += dx; y0 += dy; y1 += dy;
}

namespace {

float area(const Contour& c) {
    double a = 0;
    for (size_t i = 0, j = c.size() - 1; i < c.size(); j = i++) a += double(c[j].x) * c[i].y - double(c[i].x) * c[j].y;
    return float(std::fabs(a) * 0.5);
}

float segDist(Pt p, Pt a, Pt b) {
    const float dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
    if (l2 < 1e-12f) return std::hypot(p.x - a.x, p.y - a.y);
    const float t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / l2, 0.f, 1.f);
    return std::hypot(p.x - (a.x + t * dx), p.y - (a.y + t * dy));
}

void rdp(const Contour& c, size_t i, size_t j, float tol, std::vector<char>& keep) {
    if (j <= i + 1) return;
    float best = -1; size_t at = i;
    for (size_t k = i + 1; k < j; ++k) { const float d = segDist(c[k], c[i], c[j]); if (d > best) { best = d; at = k; } }
    if (best > tol) { keep[at] = 1; rdp(c, i, at, tol, keep); rdp(c, at, j, tol, keep); }
}

Contour simplify(const Contour& c, float tol) {
    if (c.size() < 4) return c;
    // split the loop at the point farthest from the first one
    size_t far = 0; float best = -1;
    for (size_t k = 1; k < c.size(); ++k) { const float d = std::hypot(c[k].x - c[0].x, c[k].y - c[0].y); if (d > best) { best = d; far = k; } }
    Contour loop(c); loop.push_back(c[0]);
    std::vector<char> keep(loop.size(), 0);
    keep[0] = keep[far] = keep[loop.size() - 1] = 1;
    rdp(loop, 0, far, tol, keep);
    rdp(loop, far, loop.size() - 1, tol, keep);
    Contour o;
    for (size_t k = 0; k + 1 < loop.size(); ++k) if (keep[k]) o.push_back(loop[k]);
    return o;
}

// gentle corners (direction change below 28 degrees) cut at a quarter of each side; sharp ones kept
Contour roundGentle(const Contour& p) {
    const size_t n = p.size();
    if (n < 3) return p;
    Contour o;
    const float lim = std::cos(28.f * 3.14159265f / 180.f);
    for (size_t i = 0; i < n; ++i) {
        const Pt a = p[(i + n - 1) % n], b = p[i], c = p[(i + 1) % n];
        const float v1x = b.x - a.x, v1y = b.y - a.y, v2x = c.x - b.x, v2y = c.y - b.y;
        const float l = std::hypot(v1x, v1y) * std::hypot(v2x, v2y);
        const float cs = l > 1e-9f ? (v1x * v2x + v1y * v2y) / l : 1.f;
        if (cs > lim) {
            o.push_back({b.x + (a.x - b.x) * 0.25f, b.y + (a.y - b.y) * 0.25f});
            o.push_back({b.x + (c.x - b.x) * 0.25f, b.y + (c.y - b.y) * 0.25f});
        } else o.push_back(b);
    }
    return o;
}

// marching squares at 0.5; returns loops in field coordinates (sample index units)
std::vector<Contour> marching(const Field& f) {
    const int w = f.w, h = f.h;
    auto inside = [&](int x, int y) { return f.at(x, y) >= 0.5f; };
    auto hpt = [&](int x, int y) {                       // edge between (x,y) and (x+1,y)
        const float a = f.at(x, y), b = f.at(x + 1, y);
        return Pt{float(x) + std::clamp((0.5f - a) / (b - a), 0.f, 1.f), float(y)};
    };
    auto vpt = [&](int x, int y) {                       // edge between (x,y) and (x,y+1)
        const float a = f.at(x, y), b = f.at(x, y + 1);
        return Pt{float(x), float(y) + std::clamp((0.5f - a) / (b - a), 0.f, 1.f)};
    };
    auto hid = [&](int x, int y) { return (int64_t(y + 1) * (w + 2) + (x + 1)) * 2; };
    auto vid = [&](int x, int y) { return (int64_t(y + 1) * (w + 2) + (x + 1)) * 2 + 1; };
    struct Seg { int64_t a, b; Pt pa, pb; };
    std::vector<Seg> segs;
    for (int y = -1; y < h; ++y)
        for (int x = -1; x < w; ++x) {
            const int c = (inside(x, y) ? 1 : 0) | (inside(x + 1, y) ? 2 : 0) | (inside(x + 1, y + 1) ? 4 : 0) | (inside(x, y + 1) ? 8 : 0);
            if (c == 0 || c == 15) continue;
            const int64_t T = hid(x, y), B = hid(x, y + 1), L = vid(x, y), R = vid(x + 1, y);
            auto P = [&](int64_t id) {
                if (id == T) return hpt(x, y);
                if (id == B) return hpt(x, y + 1);
                if (id == L) return vpt(x, y);
                return vpt(x + 1, y);
            };
            auto add = [&](int64_t a, int64_t b) { segs.push_back({a, b, P(a), P(b)}); };
            const bool centre = (f.at(x, y) + f.at(x + 1, y) + f.at(x + 1, y + 1) + f.at(x, y + 1)) * 0.25f >= 0.5f;
            switch (c) {
            case 1: case 14: add(L, T); break;
            case 2: case 13: add(T, R); break;
            case 3: case 12: add(L, R); break;
            case 4: case 11: add(R, B); break;
            case 6: case 9: add(T, B); break;
            case 7: case 8: add(L, B); break;
            case 5: if (centre) { add(L, T); add(R, B); } else { add(L, B); add(T, R); } break;
            case 10: if (centre) { add(T, R); add(L, B); } else { add(L, T); add(R, B); } break;
            default: break;
            }
        }
    std::unordered_map<int64_t, std::vector<int>> at;
    at.reserve(segs.size() * 2);
    for (int i = 0; i < int(segs.size()); ++i) { at[segs[size_t(i)].a].push_back(i); at[segs[size_t(i)].b].push_back(i); }
    std::vector<char> used(segs.size(), 0);
    std::vector<Contour> loops;
    for (size_t s0 = 0; s0 < segs.size(); ++s0) {
        if (used[s0]) continue;
        Contour c;
        used[s0] = 1;
        c.push_back(segs[s0].pa);
        int64_t end = segs[s0].b;
        Pt endP = segs[s0].pb;
        const int64_t start = segs[s0].a;
        while (end != start) {
            c.push_back(endP);
            int next = -1;
            for (int k : at[end]) if (!used[size_t(k)]) { next = k; break; }
            if (next < 0) break;
            used[size_t(next)] = 1;
            const Seg& sg = segs[size_t(next)];
            if (sg.a == end) { end = sg.b; endP = sg.pb; } else { end = sg.a; endP = sg.pa; }
        }
        if (c.size() >= 3) loops.push_back(std::move(c));
    }
    return loops;
}

} // namespace

Shape trace(const Field& src, const TraceOptions& o) {
    Shape out;
    const int U = std::max(1, o.up), pad = 2;
    const int W = (src.w + 2 * pad) * U, H = (src.h + 2 * pad) * U;
    Field up(W, H);
    // sample j sits at source coordinate (j + 0.5) / U - pad; source pixel i has its centre at i + 0.5
    for (int y = 0; y < H; ++y) {
        const float sy = (y + 0.5f) / U - pad - 0.5f;
        const int y0 = int(std::floor(sy)); const float fy = sy - y0;
        for (int x = 0; x < W; ++x) {
            const float sx = (x + 0.5f) / U - pad - 0.5f;
            const int x0 = int(std::floor(sx)); const float fx = sx - x0;
            const float a = src.at(x0, y0) * (1 - fx) + src.at(x0 + 1, y0) * fx;
            const float b = src.at(x0, y0 + 1) * (1 - fx) + src.at(x0 + 1, y0 + 1) * fx;
            up(x, y) = a * (1 - fy) + b * fy;
        }
    }
    if (o.close > 0) {
        up = dilate(up, float(o.close));
        // erosion = 1 - dilation of the complement
        for (float& v : up.v) v = 1.f - v;
        up = dilate(up, float(o.close));
        for (float& v : up.v) v = 1.f - v;
    }
    for (Contour c : marching(up)) {
        for (Pt& p : c) { p.x = (p.x + 0.5f) / U - pad; p.y = (p.y + 0.5f) / U - pad; }
        if (area(c) < o.minArea) continue;
        c = simplify(c, o.tolerance);
        for (int k = 0; k < o.smooth; ++k) c = roundGentle(c);
        if (c.size() >= 3) out.contours.push_back(std::move(c));
    }
    out.bounds();
    return out;
}

namespace {
void fillPoints(const std::vector<std::vector<Pt>>& cs, Field& out) {
    float y0 = 1e30f, y1 = -1e30f;
    for (const auto& c : cs) for (const Pt& p : c) { y0 = std::min(y0, p.y); y1 = std::max(y1, p.y); }
    if (cs.empty()) return;
    const int ya = std::max(0, int(std::floor(y0))), yb = std::min(out.h - 1, int(std::ceil(y1)));
    std::vector<float> acc(size_t(out.w) + 1), xs;
    constexpr int kSub = 4;
    for (int y = ya; y <= yb; ++y) {
        std::fill(acc.begin(), acc.end(), 0.f);
        bool any = false;
        for (int k = 0; k < kSub; ++k) {
            const float yy = y + (k + 0.5f) / kSub;
            xs.clear();
            for (const auto& c : cs)
                for (size_t i = 0, j = c.size() - 1; i < c.size(); j = i++) {
                    const Pt a = c[j], b = c[i];
                    if ((a.y <= yy) != (b.y <= yy)) xs.push_back(a.x + (yy - a.y) * (b.x - a.x) / (b.y - a.y));
                }
            if (xs.size() < 2) continue;
            std::sort(xs.begin(), xs.end());
            for (size_t i = 0; i + 1 < xs.size(); i += 2) {
                const float xa = std::max(0.f, xs[i]), xb = std::min(float(out.w), xs[i + 1]);
                if (xb <= xa) continue;
                any = true;
                const float wgt = 1.f / kSub;
                const int ia = int(xa), ib = int(xb);
                if (ia == ib) { acc[size_t(ia)] += (xb - xa) * wgt; continue; }
                acc[size_t(ia)] += (float(ia + 1) - xa) * wgt;
                for (int x = ia + 1; x < ib; ++x) acc[size_t(x)] += wgt;
                if (ib < out.w) acc[size_t(ib)] += (xb - float(ib)) * wgt;
            }
        }
        if (!any) continue;
        float* row = &out.v[size_t(y) * out.w];
        for (int x = 0; x < out.w; ++x) row[x] = std::max(row[x], std::min(1.f, acc[size_t(x)]));
    }
}
} // namespace

void fill(const Shape& s, float sx, float sy, float ox, float oy, Field& out) {
    fillSheared(s, 0, 0, sx, sy, ox, oy, out);
}

void fillSheared(const Shape& s, float shear, float base, float sx, float sy, float ox, float oy, Field& out) {
    std::vector<std::vector<Pt>> cs;
    cs.reserve(s.contours.size());
    for (const auto& c : s.contours) {
        std::vector<Pt> t(c.size());
        for (size_t i = 0; i < c.size(); ++i) t[i] = {(c[i].x + shear * (base - c[i].y)) * sx + ox, c[i].y * sy + oy};
        cs.push_back(std::move(t));
    }
    fillPoints(cs, out);
}

Field dilate(const Field& f, float radius) {
    if (radius <= 0.05f) return f;
    const int r = int(std::ceil(radius));
    struct Off { int dx, dy; float w; };
    std::vector<Off> offs;
    for (int dy = -r; dy <= r; ++dy)
        for (int dx = -r; dx <= r; ++dx) {
            const float d = std::hypot(float(dx), float(dy));
            const float w = std::clamp(radius + 0.5f - d, 0.f, 1.f);      // soft rim: anti-aliased edge of the disc
            if (w > 0) offs.push_back({dx, dy, w});
        }
    Field o(f.w, f.h);
    for (int y = 0; y < f.h; ++y)
        for (int x = 0; x < f.w; ++x) {
            float m = 0;
            for (const Off& q : offs) {
                const float v = f.at(x + q.dx, y + q.dy) * q.w;
                if (v > m) { m = v; if (m >= 1.f) break; }
            }
            o(x, y) = m;
        }
    return o;
}

Field shifted(const Field& f, int dx, int dy) {
    Field o(f.w, f.h);
    for (int y = 0; y < f.h; ++y)
        for (int x = 0; x < f.w; ++x) o(x, y) = f.at(x - dx, y - dy);
    return o;
}

void maxInto(Field& dst, const Field& src) {
    for (size_t i = 0; i < dst.v.size() && i < src.v.size(); ++i) dst.v[i] = std::max(dst.v[i], src.v[i]);
}

void blend(const Sprite& s, std::vector<dm::Rgb>& dst, int dw, int dh, int x0, int y0, unsigned opacity) {
    if (s.empty()) return;
    for (int y = std::max(0, -y0); y < s.h && y0 + y < dh; ++y)
        for (int x = std::max(0, -x0); x < s.w && x0 + x < dw; ++x) {
            const size_t i = size_t(y) * s.w + x;
            const unsigned a = s.a[i] * opacity >> 8;
            if (!a) continue;
            dm::Rgb& d = dst[size_t(y0 + y) * dw + x0 + x];
            const dm::Rgb c = s.rgb[i];
            if (a >= 255) { d = c; continue; }
            d.r = uint8_t((c.r * a + d.r * (255 - a) + 127) / 255);
            d.g = uint8_t((c.g * a + d.g * (255 - a) + 127) / 255);
            d.b = uint8_t((c.b * a + d.b * (255 - a) + 127) / 255);
        }
}

Sprite rotated(const Sprite& s, bool cw) {
    Sprite o;
    o.w = s.h; o.h = s.w;
    o.rgb.resize(s.rgb.size()); o.a.resize(s.a.size());
    o.ox = cw ? float(s.h) - s.oy : s.oy;
    o.oy = cw ? s.ox : float(s.w) - s.ox;
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x) {
            const int nx = cw ? s.h - 1 - y : y, ny = cw ? x : s.w - 1 - x;
            o.rgb[size_t(ny) * o.w + nx] = s.rgb[size_t(y) * s.w + x];
            o.a[size_t(ny) * o.w + nx] = s.a[size_t(y) * s.w + x];
        }
    return o;
}

Sprite render(const std::vector<Shape>& shapes, float unit, const Style& st, float shear, float shearBase) {
    Sprite sp;
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    for (const Shape& s : shapes) {
        if (s.empty()) continue;
        x0 = std::min(x0, s.x0 + shear * (shearBase - s.y1)); x1 = std::max(x1, s.x1 + shear * (shearBase - s.y0));
        y0 = std::min(y0, s.y0); y1 = std::max(y1, s.y1);
    }
    if (x1 < x0) return sp;
    const float exL = st.extrude * std::max(0.f, -st.exDx), exR = st.extrude * std::max(0.f, st.exDx), exD = st.extrude * std::max(0.f, st.exDy);
    const float m = st.outline + 1.f;
    const float left = m + exL + std::max(0.f, -st.shadowDx), right = m + exR + std::max(0.f, st.shadowDx);
    const float top = m + std::max(0.f, -st.shadowDy), bottom = m + exD + std::max(0.f, st.shadowDy);
    const float ox = (left - x0) * unit, oy = (top - y0) * unit;
    sp.w = int(std::ceil((x1 - x0 + left + right) * unit)) + 2;
    sp.h = int(std::ceil((y1 - y0 + top + bottom) * unit)) + 2;
    sp.ox = shear * shearBase * unit + ox;
    sp.oy = oy;
    Field face(sp.w, sp.h);
    for (const Shape& s : shapes) fillSheared(s, shear, shearBase, unit, unit, ox, oy, face);
    Field body = st.outline > 0 ? dilate(face, st.outline * unit) : face;
    Field ext(sp.w, sp.h);
    if (st.extrude > 0) {
        const int steps = int(std::ceil(st.extrude * unit));
        for (int k = 1; k <= steps; ++k) {
            const float t = float(k) / unit;
            maxInto(ext, shifted(body, int(std::lround(st.exDx * t * unit)), int(std::lround(st.exDy * t * unit))));
        }
    }
    Field shadow(sp.w, sp.h);
    if (st.shadowDx != 0 || st.shadowDy != 0) {
        Field all = body; maxInto(all, ext);
        shadow = shifted(all, int(std::lround(st.shadowDx * unit)), int(std::lround(st.shadowDy * unit)));
    }
    sp.rgb.assign(size_t(sp.w) * sp.h, dm::Rgb{0, 0, 0});
    sp.a.assign(size_t(sp.w) * sp.h, 0);
    const float fy0 = oy + y0 * unit, fy1 = oy + y1 * unit;
    for (int y = 0; y < sp.h; ++y) {
        const float t = std::clamp((y - fy0) / std::max(1.f, fy1 - fy0), 0.f, 1.f);
        const dm::Rgb fc{uint8_t(st.faceTop.r + (st.faceBottom.r - st.faceTop.r) * t), uint8_t(st.faceTop.g + (st.faceBottom.g - st.faceTop.g) * t),
                         uint8_t(st.faceTop.b + (st.faceBottom.b - st.faceTop.b) * t)};
        for (int x = 0; x < sp.w; ++x) {
            const size_t i = size_t(y) * sp.w + x;
            const float sh = shadow.v[i] * float(st.shadowOpacity) / 256.f;
            // layers from the bottom: shadow, extrusion, outline, face; premultiplied while accumulating
            float pr = 0, pg = 0, pb = 0, pa = 0;
            auto layer = [&](dm::Rgb c, float k) {
                if (k <= 0) return;
                pr = c.r * k + pr * (1 - k); pg = c.g * k + pg * (1 - k); pb = c.b * k + pb * (1 - k); pa = k + pa * (1 - k);
            };
            layer(st.shadowColor, sh);
            layer(st.extrudeColor, ext.v[i]);
            layer(st.outlineColor, body.v[i]);
            layer(fc, face.v[i]);
            if (pa <= 0.002f) continue;
            sp.a[i] = uint8_t(std::lround(std::min(1.f, pa) * 255));
            sp.rgb[i] = {uint8_t(std::clamp(pr / pa, 0.f, 255.f)), uint8_t(std::clamp(pg / pa, 0.f, 255.f)), uint8_t(std::clamp(pb / pa, 0.f, 255.f))};
        }
    }
    return sp;
}

} // namespace wm::vec

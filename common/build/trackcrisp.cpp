// WideMarks: sharper signs on the remastered tracks (see trackcrisp.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "build/trackcrisp.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace wm {
namespace {

using Px = uint32_t;                          // 0x00RRGGBB
constexpr int kEdge = 170;                    // sum of the R, G, B differences of a strong edge
constexpr int kMaxW = 48, kMaxH = 40;         // largest object redrawn (original pixels): signs, people, stands
constexpr double kSoftEpx = 0.6;              // the pixel-art layer, softened by this much (output pixels)
constexpr double kSoftMask = 1.0;             // the border between the two layers

int diff(Px a, Px b) {
    return std::abs(int(a >> 16 & 255) - int(b >> 16 & 255)) + std::abs(int(a >> 8 & 255) - int(b >> 8 & 255)) + std::abs(int(a & 255) - int(b & 255));
}

// EPX / Scale2x
std::vector<Px> scale2x(const std::vector<Px>& s, int w, int h) {
    std::vector<Px> o(size_t(w) * h * 4);
    auto at = [&](int x, int y) { return s[size_t(std::clamp(y, 0, h - 1)) * w + std::clamp(x, 0, w - 1)]; };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const Px B = at(x, y - 1), D = at(x - 1, y), E = at(x, y), F = at(x + 1, y), H = at(x, y + 1);
            Px e0 = E, e1 = E, e2 = E, e3 = E;
            if (B != H && D != F) {
                if (D == B) e0 = D;
                if (B == F) e1 = F;
                if (D == H) e2 = D;
                if (H == F) e3 = F;
            }
            Px* r = &o[size_t(2 * y) * (2 * w) + 2 * x];
            r[0] = e0; r[1] = e1; r[2 * w] = e2; r[2 * w + 1] = e3;
        }
    return o;
}

// pixels on a strong edge with a neighbour on the right or below (both sides marked)
std::vector<uint8_t> edges(const std::vector<Px>& p, int w, int h) {
    std::vector<uint8_t> e(size_t(w) * h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * w + x;
            if (x + 1 < w && diff(p[i], p[i + 1]) > kEdge) e[i] = e[i + 1] = 1;
            if (y + 1 < h && diff(p[i], p[i + w]) > kEdge) e[i] = e[i + size_t(w)] = 1;
        }
    return e;
}

std::vector<uint8_t> dilate(const std::vector<uint8_t>& m, int w, int h, int r) {
    std::vector<uint8_t> t(m.size(), 0), o(m.size(), 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t v = 0;
            for (int k = std::max(0, x - r); k <= std::min(w - 1, x + r) && !v; ++k) v = m[size_t(y) * w + k];
            t[size_t(y) * w + x] = v;
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t v = 0;
            for (int k = std::max(0, y - r); k <= std::min(h - 1, y + r) && !v; ++k) v = t[size_t(k) * w + x];
            o[size_t(y) * w + x] = v;
        }
    return o;
}

// separable gaussian on float planes (n planes of w x h)
void blur(std::vector<float>& a, int w, int h, int planes, double sigma) {
    const int r = std::max(1, int(std::ceil(sigma * 3)));
    std::vector<float> k(size_t(2 * r + 1));
    double sum = 0;
    for (int i = -r; i <= r; ++i) sum += k[size_t(i + r)] = float(std::exp(-0.5 * i * i / (sigma * sigma)));
    for (auto& v : k) v = float(v / sum);
    std::vector<float> line(size_t(std::max(w, h)));
    for (int p = 0; p < planes; ++p) {
        float* d = &a[size_t(p) * w * h];
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                float s = 0;
                for (int i = -r; i <= r; ++i) s += k[size_t(i + r)] * d[size_t(y) * w + std::clamp(x + i, 0, w - 1)];
                line[size_t(x)] = s;
            }
            std::copy(line.begin(), line.begin() + w, d + size_t(y) * w);
        }
        for (int x = 0; x < w; ++x) {
            for (int y = 0; y < h; ++y) {
                float s = 0;
                for (int i = -r; i <= r; ++i) s += k[size_t(i + r)] * d[size_t(std::clamp(y + i, 0, h - 1)) * w + x];
                line[size_t(y)] = s;
            }
            for (int y = 0; y < h; ++y) d[size_t(y) * w + x] = line[size_t(y)];
        }
    }
}

} // namespace

CrispStats crispTrack(const std::vector<uint8_t>& original, int w, int h, std::vector<uint8_t>& up) {
    CrispStats st;
    const int W = w * 4, H = h * 4;
    if (w <= 0 || h <= 0 || original.size() < size_t(w) * h * 3 || up.size() < size_t(W) * H * 3) return st;
    std::vector<Px> o(size_t(w) * h);
    for (size_t i = 0; i < o.size(); ++i) o[i] = Px(original[i * 3]) << 16 | Px(original[i * 3 + 1]) << 8 | original[i * 3 + 2];

    // 1. small objects with strong edges in the original (connected areas of the edges, one pixel around)
    std::vector<uint8_t> obj = dilate(edges(o, w, h), w, h, 1);
    std::vector<int> label(obj.size(), 0), stack;
    std::vector<uint8_t> keep(1, 0);
    for (int y0 = 0; y0 < h; ++y0)
        for (int x0 = 0; x0 < w; ++x0) {
            const size_t s0 = size_t(y0) * w + x0;
            if (!obj[s0] || label[s0]) continue;
            const int id = int(keep.size());
            int x1 = x0, x2 = x0, y1 = y0, y2 = y0;
            stack.assign(1, int(s0));
            label[s0] = id;
            while (!stack.empty()) {
                const int i = stack.back(); stack.pop_back();
                const int x = i % w, y = i / w;
                x1 = std::min(x1, x); x2 = std::max(x2, x); y1 = std::min(y1, y); y2 = std::max(y2, y);
                const int nb[4][2] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}};
                for (const auto& n : nb) {
                    if (n[0] < 0 || n[1] < 0 || n[0] >= w || n[1] >= h) continue;
                    const size_t j = size_t(n[1]) * w + n[0];
                    if (obj[j] && !label[j]) { label[j] = id; stack.push_back(int(j)); }
                }
            }
            const bool small = x2 - x1 + 1 <= kMaxW && y2 - y1 + 1 <= kMaxH;
            keep.push_back(small ? 1 : 0);
            ++st.objects;
            st.kept += small;
        }

    // 2. the pixel-art layer and the strong edges in it, two output pixels around
    const std::vector<Px> s = scale2x(scale2x(o, w, h), w * 2, h * 2);
    const std::vector<uint8_t> e4 = dilate(edges(s, W, H), W, H, 2);

    // 3. mask: inside a small object and near one of its edges, softened at the border
    std::vector<float> mask(size_t(W) * H, 0.f);
    size_t on = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const size_t i = size_t(y) * W + x;
            const int l = label[size_t(y / 4) * w + x / 4];
            if (l && keep[size_t(l)] && e4[i]) { mask[i] = 1.f; ++on; }
        }
    st.share = double(on) / double(mask.size());
    if (!on) return st;
    blur(mask, W, H, 1, kSoftMask);

    // 4. the pixel-art layer, lightly softened, only in the rows that need it (most of the picture has no object)
    std::vector<float> rgb(size_t(W) * H * 3);
    for (size_t i = 0; i < s.size(); ++i) {
        rgb[i] = float(s[i] >> 16 & 255);
        rgb[s.size() + i] = float(s[i] >> 8 & 255);
        rgb[2 * s.size() + i] = float(s[i] & 255);
    }
    blur(rgb, W, H, 3, kSoftEpx);
    const size_t n = size_t(W) * H;
    for (size_t i = 0; i < n; ++i) {
        const float m = mask[i];
        if (m <= 0.002f) continue;
        for (int c = 0; c < 3; ++c) {
            const float v = float(up[i * 3 + size_t(c)]) * (1.f - m) + rgb[size_t(c) * n + i] * m;
            up[i * 3 + size_t(c)] = uint8_t(std::clamp(int(v + 0.5f), 0, 255));
        }
    }
    return st;
}

} // namespace wm

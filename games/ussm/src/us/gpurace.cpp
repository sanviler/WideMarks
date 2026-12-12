// Ultimate SuperSkidMarks Recomp: the race of REMASTERED MODE drawn by the graphics card (see gpurace.h).
// The arithmetic is the one of composeRace (hires.cpp): the same picture, pixel for pixel but for the rounding of
// the colour modulation of fades.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "us/gpurace.h"
#include "us/carart.h"
#include "us/hires.h"
#include "us/pool.h"
#include "build/trackpool.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace us {

namespace {

constexpr int kW = wm::kTrackW, kH = wm::kTrackH;
constexpr size_t kPlane = wm::kTrackPlane, kStride = wm::kTrackStride;
constexpr int kTile = 2048;                        // every graphics card takes textures of 2048 x 2048

const uint8_t* curve() {                           // coverage 0-256 of the changed pixels -> opacity (as composeRace)
    static uint8_t c[257];
    static bool made = false;
    if (!made) {
        for (int k = 0; k <= 256; ++k) {
            const double t = std::clamp((k / 256.0 - 0.30) / 0.40, 0.0, 1.0);
            c[k] = uint8_t(std::lround(t * t * (3 - 2 * t) * 250));
        }
        made = true;
    }
    return c;
}

uint8_t modOf(double gain) { return uint8_t(std::clamp(std::lround(gain * 255.0), 0L, 255L)); }

} // namespace

void GpuRace::drop() {
    for (auto& t : tiles_) {
        if (t.track) SDL_DestroyTexture(t.track);
        if (t.marks) SDL_DestroyTexture(t.marks);
    }
    tiles_.clear();
    if (overlay_) SDL_DestroyTexture(overlay_);
    if (atlas_) SDL_DestroyTexture(atlas_);
    if (tags_) SDL_DestroyTexture(tags_);
    overlay_ = atlas_ = tags_ = nullptr;
    ovW_ = ovH_ = tagW_ = tagH_ = 0;
    cells_.clear();
    nextSlot_ = 0;
    trackFor_ = 0;
    k_ = 0;
    marksFresh_ = true;
}

bool GpuRace::makeTrack(const RemasterTrack& art, double k) {
    for (auto& t : tiles_) {
        if (t.track) SDL_DestroyTexture(t.track);
        if (t.marks) SDL_DestroyTexture(t.marks);
    }
    tiles_.clear();
    scaleTrack(art, k, scaled_, SW_, SH_);
    std::vector<uint32_t> zero(size_t(kTile) * kTile, 0);
    for (int ty = 0; ty < SH_; ty += kTile)
        for (int tx = 0; tx < SW_; tx += kTile) {
            Tile t;
            t.r = SDL_Rect{tx, ty, std::min(kTile, SW_ - tx), std::min(kTile, SH_ - ty)};
            t.track = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STATIC, t.r.w, t.r.h);
            t.marks = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, t.r.w, t.r.h);
            tiles_.push_back(t);
            if (!t.track || !t.marks) return false;
            SDL_SetTextureScaleMode(t.track, SDL_ScaleModeNearest);
            SDL_SetTextureScaleMode(t.marks, SDL_ScaleModeNearest);
            SDL_SetTextureBlendMode(t.track, SDL_BLENDMODE_NONE);
            SDL_SetTextureBlendMode(t.marks, SDL_BLENDMODE_BLEND);
            SDL_UpdateTexture(t.track, nullptr, &scaled_[size_t(ty) * SW_ + tx], SW_ * 4);
            SDL_UpdateTexture(t.marks, nullptr, zero.data(), t.r.w * 4);
        }
    // per column of the scaled picture: the track column left of its sample point and the weight of the next one
    xm_.resize(size_t(SW_)); fx_.resize(size_t(SW_));
    for (int x = 0; x < SW_; ++x) {
        const double um = (x + 0.5) / k - 0.5;
        xm_[size_t(x)] = int(std::floor(um));
        fx_[size_t(x)] = uint16_t((um - std::floor(um)) * 256);
    }
    trackFor_ = art.serial;
    k_ = k;
    marksFresh_ = true;
    return true;
}

bool GpuRace::draw(SDL_Renderer* ren, unsigned epoch, const uint8_t* live, const Renderer& r, const std::vector<uint32_t>& px,
                   const std::vector<uint8_t>& mask, const std::vector<uint32_t>& second, int w, int lines, const RemasterTrack& art,
                   int q, bool newCars) {
    lastMarkRows = lastCellUploads = 0;
    if (!ren || r.geos.empty() || q < 1 || px.size() < size_t(w) * lines || mask.size() < size_t(w) * lines || !art.planes) return false;
    if (!live) return false;
    // one scale and one palette for all the views (the case of every race seen); otherwise composeRace
    const auto& g0 = r.geos[0];
    for (const auto& g : r.geos)
        if (g.tp != g0.tp || g.rowStep != g0.rowStep || std::memcmp(g.pal, g0.pal, sizeof g.pal) != 0) return false;
    const double k = q * g0.tp / 2.0;
    if (std::fabs(g0.rowStep * k - 2.0 * q) > 1e-9) return false;     // track rows 1:1 with output rows
    if (ren != ren_ || epoch != epoch_) { drop(); ren_ = ren; epoch_ = epoch; }
    if (trackFor_ != art.serial || k_ != k) {
        if (!makeTrack(art, k)) { drop(); return false; }
    }
    const int W = w * q, H = lines * 2 * q;
    const uint8_t* orig = art.planes;

    // the pixels the game has changed on the track, and the rows that changed since the last frame
    diff_.resize(kStride * kH);
    rowAny_.assign(kH, 0);
    std::vector<uint8_t> dirty(kH, 0);
    const bool palNew = std::memcmp(prevPal_, g0.pal, sizeof prevPal_) != 0;
    std::memcpy(prevPal_, g0.pal, sizeof prevPal_);
    for (int y = 0; y < kH; ++y) {
        uint8_t any = 0, chg = 0;
        for (size_t b = 0; b < kStride; ++b) {
            const size_t i = size_t(y) * kStride + b;
            const uint8_t d = uint8_t((live[i] ^ orig[i]) | (live[i + kPlane] ^ orig[i + kPlane]) | (live[i + 2 * kPlane] ^ orig[i + 2 * kPlane]) |
                                      (live[i + 3 * kPlane] ^ orig[i + 3 * kPlane]));
            chg |= uint8_t(d ^ diff_[i]);
            diff_[i] = d;
            any |= d;
        }
        rowAny_[size_t(y)] = any != 0;
        // a new palette changes the colour of every mark; a new track every row
        dirty[size_t(y)] = marksFresh_ ? 1 : (chg != 0 || (palNew && any)) ? 1 : 0;
    }
    marksFresh_ = false;

    // the marks layer: the scaled rows whose two track rows (jm, jm + 1) changed, made again in bands
    {
        const uint8_t* cv = curve();
        const uint32_t* pal = g0.pal;
        auto marked = [&](int x, int y) -> unsigned {
            if (unsigned(x) >= unsigned(kW) || unsigned(y) >= unsigned(kH)) return 0;
            return (diff_[size_t(y) * kStride + size_t(x >> 3)] >> (7 - (x & 7))) & 1;
        };
        auto liveIdx = [&](int x, int y) {
            const size_t i = size_t(y) * kStride + size_t(x >> 3);
            const int sh = 7 - (x & 7);
            return ((live[i] >> sh) & 1) | ((live[i + kPlane] >> sh) & 1) << 1 | ((live[i + 2 * kPlane] >> sh) & 1) << 2 | ((live[i + 3 * kPlane] >> sh) & 1) << 3;
        };
        auto rowDirty = [&](int y) {
            const double vm = (y + 0.5) / k - 0.5;
            const int jm = int(std::floor(vm));
            return (jm >= 0 && jm < kH && dirty[size_t(jm)]) || (jm + 1 >= 0 && jm + 1 < kH && dirty[size_t(jm + 1)]);
        };
        int y = 0;
        while (y < SH_) {
            if (!rowDirty(y)) { ++y; continue; }
            int y1 = y + 1;
            while (y1 < SH_ && y1 - y < 256 && rowDirty(y1)) ++y1;
            const int n = y1 - y;
            band_.resize(size_t(SW_) * n);
            const int yBase = y;
            RowPool::instance().run(n, [&](int ra, int rb) {
                for (int rr = ra; rr < rb; ++rr) {
                    const int yy = yBase + rr;
                    uint32_t* o = &band_[size_t(rr) * SW_];
                    const double vm = (yy + 0.5) / k - 0.5;
                    const int jm = int(std::floor(vm));
                    const unsigned fym = unsigned((vm - jm) * 256);
                    const bool any = (jm >= 0 && jm < kH && rowAny_[size_t(jm)]) || (jm + 1 >= 0 && jm + 1 < kH && rowAny_[size_t(jm + 1)]);
                    if (!any) { std::fill(o, o + SW_, 0u); continue; }
                    const uint8_t* d0 = jm >= 0 && jm < kH ? &diff_[size_t(jm) * kStride] : nullptr;
                    const uint8_t* d1 = jm + 1 >= 0 && jm + 1 < kH ? &diff_[size_t(jm + 1) * kStride] : nullptr;
                    for (int x = 0; x < SW_; ++x) {
                        o[x] = 0;
                        const int xm = xm_[size_t(x)];
                        const int ba = xm >> 3, bb = (xm + 1) >> 3;
                        if (unsigned(ba) < kStride && unsigned(bb) < kStride && !((d0 ? d0[ba] | d0[bb] : 0) | (d1 ? d1[ba] | d1[bb] : 0))) continue;
                        const unsigned m00 = marked(xm, jm), m10 = marked(xm + 1, jm), m01 = marked(xm, jm + 1), m11 = marked(xm + 1, jm + 1);
                        if (!(m00 | m10 | m01 | m11)) continue;
                        const unsigned fx = fx_[size_t(x)];
                        const unsigned top = m00 * (256 - fx) + m10 * fx, bot = m01 * (256 - fx) + m11 * fx;
                        const unsigned cov = (top * (256 - fym) + bot * fym) >> 8;
                        const int sx = fx < 128 ? ((m00 | m01) ? xm : xm + 1) : ((m10 | m11) ? xm + 1 : xm);
                        const int syy = fym < 128 ? (marked(sx, jm) ? jm : jm + 1) : (marked(sx, jm + 1) ? jm + 1 : jm);
                        const unsigned a = cv[std::min(256u, cov)];
                        if (a) o[x] = uint32_t(a) << 24 | (pal[liveIdx(sx, syy)] & 0xFFFFFF);
                    }
                }
            });
            for (auto& t : tiles_) {
                const int ya = std::max(y, t.r.y), yb = std::min(y1, t.r.y + t.r.h);
                if (ya >= yb) continue;
                const SDL_Rect sub{0, ya - t.r.y, t.r.w, yb - ya};
                SDL_UpdateTexture(t.marks, &sub, &band_[size_t(ya - y) * SW_ + t.r.x], SW_ * 4);
            }
            lastMarkRows += n;
            y = y1;
        }
    }

    // the views: one rectangle of the track and of the marks each
    double carGain[3] = {1, 1, 1};
    for (size_t kv = 0; kv < r.geos.size(); ++kv) {
        const auto& g = r.geos[kv];
        double liveS[3] = {}, fileS[3] = {};
        for (int c = 0; c < 16; ++c) {
            liveS[0] += (g.pal[c] >> 16) & 255; liveS[1] += (g.pal[c] >> 8) & 255; liveS[2] += g.pal[c] & 255;
            for (int ch = 0; ch < 3; ++ch) fileS[ch] += art.pal[c][ch];
        }
        double gain[3];
        for (int ch = 0; ch < 3; ++ch) gain[ch] = fileS[ch] > 0 ? std::min(1.5, liveS[ch] / fileS[ch]) : 1.0;
        const bool plain = std::fabs(gain[0] - 1) < 0.08 && std::fabs(gain[1] - 1) < 0.08 && std::fabs(gain[2] - 1) < 0.08;
        if (kv == 0) for (int ch = 0; ch < 3; ++ch) carGain[ch] = std::min(255.0, 200 * gain[ch] + 0.5) / 200.0;
        const int X0 = g.x0 * q, X1 = std::min(g.x1 * q, W), Y0 = g.y0 * 2 * q, Y1 = std::min(g.y1 * 2 * q, H);
        if (X0 >= X1 || Y0 >= Y1) continue;
        const int off = int(std::floor(g.left * k - g.x0 * q + 0.5));
        const double ty0 = g.top + ((Y0 + 0.5) / q / 2.0 - g.y0) * g.rowStep;
        const int sy0 = int(std::floor(ty0 * k));
        const int sx0 = X0 + off;
        const SDL_Rect src{sx0, sy0, X1 - X0, Y1 - Y0};
        for (auto& t : tiles_) {
            SDL_Rect is;
            if (!SDL_IntersectRect(&src, &t.r, &is)) continue;
            const SDL_Rect ts{is.x - t.r.x, is.y - t.r.y, is.w, is.h};
            const SDL_Rect d{X0 + (is.x - sx0), Y0 + (is.y - sy0), is.w, is.h};
            if (plain) SDL_SetTextureColorMod(t.track, 255, 255, 255);
            else SDL_SetTextureColorMod(t.track, modOf(gain[0]), modOf(gain[1]), modOf(gain[2]));
            SDL_RenderCopy(ren_, t.track, &ts, &d);
            SDL_RenderCopy(ren_, t.marks, &ts, &d);
        }
    }

    // what is not track, at the native resolution: the game's sprites, scoreboards, shadows (see composeRace)
    const int OW = w, OH = lines * 2;
    if (!overlay_ || ovW_ != OW || ovH_ != OH) {
        if (overlay_) SDL_DestroyTexture(overlay_);
        overlay_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, OW, OH);
        if (!overlay_) return false;
        SDL_SetTextureBlendMode(overlay_, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(overlay_, SDL_ScaleModeNearest);
        ovW_ = OW; ovH_ = OH;
    }
    void* pix = nullptr;
    int pitch = 0;
    if (SDL_LockTexture(overlay_, nullptr, &pix, &pitch) != 0) return false;
    {
        if (newCars) shadowCoverage(mask, w, lines, shadowCov_);
        RowPool::instance().run(OH, [&](int ya, int yb) {
            std::vector<uint8_t> inView(static_cast<size_t>(w));
            for (int ny = ya; ny < yb; ++ny) {
                const int line = ny >> 1;
                uint32_t* o = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(pix) + size_t(ny) * pitch);
                const bool other = (ny & 1) && second.size() == px.size();
                const uint32_t* nat = &(other ? second : px)[size_t(line) * w];
                const uint32_t* car = &px[size_t(line) * w];
                const uint8_t* mk = &mask[size_t(line) * w];
                std::fill(inView.begin(), inView.end(), 0);
                for (const auto& g : r.geos)
                    if (line >= g.y0 && line < g.y1) std::fill(inView.begin() + std::clamp(g.x0, 0, w), inView.begin() + std::clamp(g.x1, 0, w), 1);
                for (int nx = 0; nx < w; ++nx) {
                    const bool ours = newCars && (mk[nx] & 0x3F) && !(mk[nx] & 0xC0);
                    // the shadows: one soft see-through shape that darkens the ground (us::shadowCoverage)
                    const unsigned cv = newCars ? shadowCov_[size_t(line) * w + nx] : 0u;
                    const bool shade = cv && !((mk[nx] & 0x3F) && !(mk[nx] & 0x40) && !ours);
                    uint32_t v = 0;                       // transparent: the track under it
                    if (shade) v = inView[size_t(nx)] ? uint32_t(cv * kShadowDark / 255) << 24 : (0xFF000000u | (nat[nx] & 0xFFFFFF));
                    else if (mk[nx] && !ours) v = 0xFF000000u | (car[nx] & 0xFFFFFF);
                    else if (!inView[size_t(nx)]) v = 0xFF000000u | (nat[nx] & 0xFFFFFF);
                    o[nx] = v;
                }
            }
        });
    }
    SDL_UnlockTexture(overlay_);
    const SDL_Rect od{0, 0, W, H};
    SDL_RenderCopy(ren_, overlay_, nullptr, &od);

    // our cars over it, back to front, q x q output pixels each, inside their view
    if (newCars) {
        if (!atlas_) {
            atlas_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, kTile, kTile);
            if (!atlas_) return true;
            SDL_SetTextureBlendMode(atlas_, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(atlas_, SDL_ScaleModeNearest);
            slots_ = (kTile / slot_) * (kTile / slot_);
            cells_.clear(); nextSlot_ = 0;
        }
        SDL_SetTextureColorMod(atlas_, modOf(carGain[0]), modOf(carGain[1]), modOf(carGain[2]));
        auto& ca = CarArt::instance();
        if (cellsEpoch_ != ca.paintEpoch()) { cellsEpoch_ = ca.paintEpoch(); cells_.clear(); nextSlot_ = 0; }
        const int per = kTile / slot_;
        for (const auto& c : r.cars) {
            CarArt::Cell cell;
            if (!ca.cell(c.vehicle, c.hires, c.dir, c.phase, c.paint, cell) || cell.size > slot_ || cell.size <= 0) continue;
            int s;
            if (auto it = cells_.find(cell.px); it != cells_.end()) s = it->second;
            else {
                if (nextSlot_ >= slots_) { cells_.clear(); nextSlot_ = 0; }
                s = nextSlot_++;
                cells_[cell.px] = s;
                cellBuf_.resize(size_t(cell.size) * cell.size);
                for (int j = 0; j < cell.size; ++j)
                    for (int i = 0; i < cell.size; ++i) {
                        const uint32_t p = cell.px[size_t(j) * cell.stride + i];
                        cellBuf_[size_t(j) * cell.size + i] = (p >> 24) == 255 ? p : 0u;   // only the body (composeRace)
                    }
                const SDL_Rect sr{(s % per) * slot_, (s / per) * slot_, cell.size, cell.size};
                SDL_UpdateTexture(atlas_, &sr, cellBuf_.data(), cell.size * 4);
                ++lastCellUploads;
            }
            const auto& g = r.geos[size_t(std::clamp(c.view, 0, int(r.geos.size()) - 1))];
            const int vx0 = g.x0 * q, vx1 = std::min(g.x1 * q, W), vy0 = g.y0 * 2 * q, vy1 = std::min(g.y1 * 2 * q, H);
            if (vx0 >= vx1 || vy0 >= vy1) continue;
            const int X0 = int(std::lround((c.cx - cell.cx - 0.5) * q)), Yg = int(std::lround((c.cy - cell.cy - 0.5) * q));
            const int bodyDy = int(std::lround(c.bodyDy * q));
            const SDL_Rect clip{vx0, vy0, vx1 - vx0, vy1 - vy0};
            const SDL_Rect sr{(s % per) * slot_, (s / per) * slot_, cell.size, cell.size};
            const SDL_Rect d{X0, Yg + bodyDy, cell.size * q, cell.size * q};
            SDL_RenderSetClipRect(ren_, &clip);
            SDL_RenderCopy(ren_, atlas_, &sr, &d);
        }
        SDL_RenderSetClipRect(ren_, nullptr);
    }
    // the PLAYER tags over everything, our cars included (0.5.0 feedback: under the cars in HI-RES)
    {
        bool anyTag = false;
        for (size_t i = 0; i < size_t(w) * size_t(lines) && !anyTag; ++i) anyTag = (mask[i] & 0x80) != 0;
        if (anyTag) {
            if (!tags_ || tagW_ != w || tagH_ != lines) {
                if (tags_) SDL_DestroyTexture(tags_);
                tags_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, lines);
                if (tags_) { SDL_SetTextureBlendMode(tags_, SDL_BLENDMODE_BLEND); SDL_SetTextureScaleMode(tags_, SDL_ScaleModeNearest); }
                tagW_ = w; tagH_ = lines;
            }
            void* tp = nullptr; int tpitch = 0;
            if (tags_ && SDL_LockTexture(tags_, nullptr, &tp, &tpitch) == 0) {
                for (int line = 0; line < lines; ++line) {
                    uint32_t* o = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(tp) + size_t(line) * tpitch);
                    const uint8_t* mk = &mask[size_t(line) * w];
                    const uint32_t* car = &px[size_t(line) * w];
                    for (int nx = 0; nx < w; ++nx) o[nx] = (mk[nx] & 0x80) ? (0xFF000000u | (car[nx] & 0xFFFFFF)) : 0u;
                }
                SDL_UnlockTexture(tags_);
                const SDL_Rect td{0, 0, W, H};
                SDL_RenderCopy(ren_, tags_, nullptr, &td);
            }
        }
    }
    return true;
}

} // namespace us

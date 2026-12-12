#include "platform/video.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <thread>
#include <vector>

namespace dm {

void Video::hints() {
#ifdef SDL_HINT_WINDOWS_DPI_AWARENESS
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
#endif
#ifdef SDL_HINT_WINDOWS_DPI_SCALING
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_SCALING, "0");
#endif
}

bool Video::init(const char* title, int lw, int lh, int /*scale*/) {
    hints();
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) return false;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0"); // nearest: sharp pixels
    // window: half the width and half the height of the desktop (at least one picture at 1x); resizable, the
    // picture always scales by an integer factor with black borders around it. Fullscreen uses the desktop mode.
    int ww = lw * 3, wh = lh * 3;
    SDL_DisplayMode dm{};
    if (SDL_GetDesktopDisplayMode(0, &dm) == 0 && dm.w > 0 && dm.h > 0) { ww = dm.w / 2; wh = dm.h / 2; }
    ww = std::max(ww, lw); wh = std::max(wh, lh);
    win_ = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ww, wh,
                            SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!win_) return false;
    SDL_SetWindowMinimumSize(win_, lw, lh);
    ren_ = SDL_CreateRenderer(win_, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren_) ren_ = SDL_CreateRenderer(win_, -1, SDL_RENDERER_SOFTWARE);
    if (!ren_) return false;
    resizeLogical(lw, lh);
    return true;
}

void Video::resizeLogical(int w, int h) {
    if (w == w_ && h == h_ && tex_) return;
    w_ = w; h_ = h;
    frame_.assign(size_t(w) * h, Rgb{0, 0, 0});
    if (tex_) SDL_DestroyTexture(tex_);
    // 32-bit pixels: the format of the graphics card (with RGB24 SDL converted the whole picture again on one core
    // at every frame: ~5 ms for 2032 x 1144 on a slow computer)
    tex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, w, h);
    SDL_RenderSetLogicalSize(ren_, w, h);
    SDL_RenderSetIntegerScale(ren_, SDL_TRUE);        // always integer: uniform pixels and CRT scanlines
}

void Video::resetTextures() {
    if (!ren_) return;
    if (tex_) SDL_DestroyTexture(tex_);
    if (crtTex_) SDL_DestroyTexture(crtTex_);
    if (sharpTex_) SDL_DestroyTexture(sharpTex_);
    if (overlayTex_) SDL_DestroyTexture(overlayTex_);
    if (rt_) SDL_DestroyTexture(rt_);
    if (panelTex_) SDL_DestroyTexture(panelTex_);
    tex_ = crtTex_ = sharpTex_ = overlayTex_ = rt_ = panelTex_ = nullptr;
    crtW_ = crtH_ = sharpW_ = sharpH_ = rtW_ = rtH_ = panelW_ = panelH_ = 0;
    inTarget_ = lastTarget_ = false;
    ++epoch_;
    overlayTexW_ = overlayTexH_ = 0;
    const int w = w_, h = h_;
    w_ = h_ = 0;
    resizeLogical(w, h);
}

void Video::shutdown() {
    if (tex_) SDL_DestroyTexture(tex_);
    if (crtTex_) SDL_DestroyTexture(crtTex_);
    crtTex_ = nullptr;
    if (sharpTex_) SDL_DestroyTexture(sharpTex_);
    sharpTex_ = nullptr;
    if (overlayTex_) SDL_DestroyTexture(overlayTex_);
    overlayTex_ = nullptr;
    if (rt_) SDL_DestroyTexture(rt_);
    if (panelTex_) SDL_DestroyTexture(panelTex_);
    rt_ = panelTex_ = nullptr;
    if (ren_) SDL_DestroyRenderer(ren_);
    if (win_) SDL_DestroyWindow(win_);
    tex_ = nullptr; ren_ = nullptr; win_ = nullptr;
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

void Video::clear(Rgb c) { std::fill(frame_.begin(), frame_.end(), c); }

void Video::blitIndexed(int x0, int y0, int w, int h, const uint8_t* idx, const Palette& pal, int transparent) {
    for (int y = 0; y < h; ++y) {
        int sy = y0 + y;
        if (sy < 0 || sy >= h_) continue;
        for (int x = 0; x < w; ++x) {
            int sx = x0 + x;
            if (sx < 0 || sx >= w_) continue;
            uint8_t v = idx[size_t(y) * w + x];
            if (v == transparent) continue;
            frame_[size_t(sy) * w_ + sx] = pal.c[v];
        }
    }
}

void Video::blitRgb(int x0, int y0, int w, int h, const Rgb* px) {
    for (int y = 0; y < h; ++y) {
        int sy = y0 + y;
        if (sy < 0 || sy >= h_) continue;
        for (int x = 0; x < w; ++x) {
            int sx = x0 + x;
            if (sx >= 0 && sx < w_) frame_[size_t(sy) * w_ + sx] = px[size_t(y) * w + x];
        }
    }
}

void Video::present() {
    lastTarget_ = false;
    int ow = 0, oh = 0;
    SDL_GetRendererOutputSize(ren_, &ow, &oh);
    int W = 0, H = 0, s = 1;
    if (mode_ == Mode::Fill) picture::fillSize(w_, h_, ow, oh, W, H);
    else picture::integerSize(w_, h_, ow, oh, W, H, s);
    const bool gpu = mode_ == Mode::Fill && !crt_ && gpuScale_;
    const bool plain = gpu || (mode_ == Mode::PixelPerfect ? !(crt_ && s >= 2) : (W == w_ * s && H == h_ * s && !crt_));
    if (plain) {
        void* pixels;
        int pitch;
        if (SDL_LockTexture(tex_, nullptr, &pixels, &pitch) == 0) {
            // RGB -> XRGB, rows shared among a few threads (large pictures)
            auto rows = [&](int ya, int yb) {
                for (int y = ya; y < yb; ++y) {
                    uint32_t* d = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(pixels) + size_t(y) * pitch);
                    const Rgb* sp = &frame_[size_t(y) * w_];
                    for (int x = 0; x < w_; ++x) d[x] = uint32_t(sp[x].r) << 16 | uint32_t(sp[x].g) << 8 | sp[x].b;
                }
            };
            const int nt = size_t(w_) * h_ >= 500000 ? std::clamp(int(std::thread::hardware_concurrency()), 1, 4) : 1;
            std::vector<std::thread> th;
            const int step = (h_ + nt - 1) / nt;
            for (int a = step; a < h_; a += step) th.emplace_back(rows, a, std::min(h_, a + step));
            rows(0, std::min(h_, step));
            for (auto& t : th) t.join();
            SDL_UnlockTexture(tex_);
        }
        showTexture(tex_, w_, h_);
        return;
    }
    SDL_SetRenderDrawColor(ren_, 0, 0, 0, 255);
    SDL_RenderClear(ren_);
    SDL_RenderSetLogicalSize(ren_, 0, 0);
    const SDL_Rect dst{(ow - W) / 2, (oh - H) / 2, W, H};
    if (!crtTex_ || crtW_ != W || crtH_ != H) {
        if (crtTex_) SDL_DestroyTexture(crtTex_);
        crtTex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STREAMING, W, H);
        crtW_ = W; crtH_ = H;
    }
    out_.resize(size_t(W) * H * 3);
    if (mode_ == Mode::PixelPerfect) picture::integerCrt(frame_.data(), w_, h_, s, out_.data(), work_);
    else if (crt_) picture::fillCrt(frame_.data(), w_, h_, W, H, out_.data(), work_);
    else picture::fillSharp(frame_.data(), w_, h_, W, H, out_.data());
    void* pixels; int pitch;
    if (crtTex_ && SDL_LockTexture(crtTex_, nullptr, &pixels, &pitch) == 0) {
        for (int y = 0; y < H; ++y) std::memcpy(static_cast<uint8_t*>(pixels) + size_t(y) * pitch, &out_[size_t(y) * W * 3], size_t(W) * 3);
        SDL_UnlockTexture(crtTex_);
    }
    SDL_RenderCopy(ren_, crtTex_, nullptr, &dst);          // 1:1
    if (overlayOn_ && overlayTex_) {
        const int os = std::max(1, overlayScale_);
        const SDL_Rect od{(ow - overlayW_ * os) / 2, (oh - overlayH_ * os) / 2, overlayW_ * os, overlayH_ * os};
        const SDL_Rect osr{0, 0, overlayW_, overlayH_};
        SDL_RenderCopy(ren_, overlayTex_, &osr, &od);
    }
    SDL_RenderPresent(ren_);
    SDL_RenderSetLogicalSize(ren_, w_, h_);
    SDL_RenderSetIntegerScale(ren_, mode_ == Mode::PixelPerfect ? SDL_TRUE : SDL_FALSE);
}

// a picture of tw x th already on the graphics card, placed as the mode says (integer scale, or FILL with the
// sharp bilinear scale of the graphics card), the overlay over it, shown
void Video::showTexture(SDL_Texture* t, int tw, int th) {
    SDL_SetRenderDrawColor(ren_, 0, 0, 0, 255);
    SDL_RenderSetLogicalSize(ren_, 0, 0);                 // drawn in output pixels (the logical size is for the mouse)
    SDL_RenderClear(ren_);
    int ow = 0, oh = 0;
    SDL_GetRendererOutputSize(ren_, &ow, &oh);
    int W = 0, H = 0, s = 1;
    if (mode_ == Mode::Fill) picture::fillSize(tw, th, ow, oh, W, H);
    else picture::integerSize(tw, th, ow, oh, W, H, s);
    const bool gpu = mode_ == Mode::Fill && !crt_ && gpuScale_;
    SDL_SetTextureScaleMode(t, gpu && (W != tw || H != th) ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
    const SDL_Rect dst{(ow - W) / 2, (oh - H) / 2, W, H};
    // sharp bilinear on the graphics card: a picture enlarged by a scale that is not an integer is first
    // enlarged by the largest integer (nearest) and only the rest is linear; a plain linear scale smears the
    // pixels of thin lines and fonts (USSM menus, 640 x 572 on 1080 or 1440 lines)
    const int k = gpu ? std::min(W / tw, H / th) : 1;
    bool done = false;
    if (k >= 2 && (W != tw * k || H != th * k)) {
        if (!sharpTex_ || sharpW_ != tw * k || sharpH_ != th * k) {
            if (sharpTex_) SDL_DestroyTexture(sharpTex_);
            sharpW_ = tw * k; sharpH_ = th * k;
            sharpTex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_TARGET, sharpW_, sharpH_);
            if (sharpTex_) SDL_SetTextureScaleMode(sharpTex_, SDL_ScaleModeLinear);
        }
        if (sharpTex_ && SDL_SetRenderTarget(ren_, sharpTex_) == 0) {
            SDL_SetTextureScaleMode(t, SDL_ScaleModeNearest);
            SDL_RenderCopy(ren_, t, nullptr, nullptr);
            SDL_SetRenderTarget(ren_, nullptr);
            SDL_RenderSetLogicalSize(ren_, 0, 0);
            SDL_RenderCopy(ren_, sharpTex_, nullptr, &dst);
            done = true;
        }
    }
    if (!done) SDL_RenderCopy(ren_, t, nullptr, &dst);
    if (overlayOn_ && overlayTex_) {
        const int os = std::max(1, overlayScale_);
        const SDL_Rect od{(ow - overlayW_ * os) / 2, (oh - overlayH_ * os) / 2, overlayW_ * os, overlayH_ * os};
        const SDL_Rect osr{0, 0, overlayW_, overlayH_};
        SDL_RenderCopy(ren_, overlayTex_, &osr, &od);
    }
    SDL_RenderPresent(ren_);
    SDL_RenderSetLogicalSize(ren_, w_, h_);
    SDL_RenderSetIntegerScale(ren_, mode_ == Mode::PixelPerfect ? SDL_TRUE : SDL_FALSE);
}

SDL_Texture* Video::beginTarget(int w, int h) {
    if (!ren_ || w <= 0 || h <= 0 || mode_ != Mode::Fill || crt_ || !gpuScale_ || !SDL_RenderTargetSupported(ren_)) return nullptr;
    if (inTarget_) endTarget();
    resizeLogical(w, h);                                  // the logical size (mouse) is the picture's
    if (!rt_ || rtW_ != w || rtH_ != h) {
        if (rt_) SDL_DestroyTexture(rt_);
        rt_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_TARGET, w, h);
        rtW_ = rt_ ? w : 0; rtH_ = rt_ ? h : 0;
        if (!rt_) return nullptr;
    }
    SDL_RenderSetLogicalSize(ren_, 0, 0);
    if (SDL_SetRenderTarget(ren_, rt_) != 0) { SDL_RenderSetLogicalSize(ren_, w_, h_); return nullptr; }
    SDL_RenderSetViewport(ren_, nullptr);
    SDL_RenderSetClipRect(ren_, nullptr);
    SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(ren_, 0, 0, 0, 255);
    SDL_RenderClear(ren_);
    inTarget_ = true;
    return rt_;
}

void Video::endTarget() {
    if (!inTarget_) return;
    SDL_RenderSetClipRect(ren_, nullptr);
    SDL_SetRenderTarget(ren_, nullptr);
    SDL_RenderSetLogicalSize(ren_, w_, h_);
    inTarget_ = false;
}

void Video::presentTarget() {
    if (!inTarget_) return;
    SDL_RenderSetClipRect(ren_, nullptr);
    SDL_SetRenderTarget(ren_, nullptr);
    inTarget_ = false;
    lastTarget_ = true;
    showTexture(rt_, rtW_, rtH_);
}

bool Video::readTarget(std::vector<Rgb>& out) {
    if (!rt_) return false;
    const bool bound = inTarget_;
    if (!bound) {
        SDL_RenderSetLogicalSize(ren_, 0, 0);
        if (SDL_SetRenderTarget(ren_, rt_) != 0) { SDL_RenderSetLogicalSize(ren_, w_, h_); return false; }
    }
    std::vector<uint8_t> rgb(size_t(rtW_) * rtH_ * 3);
    const bool ok = SDL_RenderReadPixels(ren_, nullptr, SDL_PIXELFORMAT_RGB24, rgb.data(), rtW_ * 3) == 0;
    if (!bound) { SDL_SetRenderTarget(ren_, nullptr); SDL_RenderSetLogicalSize(ren_, w_, h_); }
    if (!ok) return false;
    out.resize(size_t(rtW_) * rtH_);
    for (size_t i = 0; i < out.size(); ++i) out[i] = Rgb{rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2]};
    return true;
}

void Video::drawOnTarget(int x, int y, int w, int h, const std::vector<uint32_t>& argb) {
    if (!inTarget_ || w <= 0 || h <= 0 || argb.size() < size_t(w) * h) return;
    if (!panelTex_ || panelW_ < w || panelH_ < h) {
        if (panelTex_) SDL_DestroyTexture(panelTex_);
        panelW_ = std::max(w, panelW_); panelH_ = std::max(h, panelH_);
        panelTex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, panelW_, panelH_);
        if (!panelTex_) return;
        SDL_SetTextureBlendMode(panelTex_, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(panelTex_, SDL_ScaleModeNearest);
    }
    const SDL_Rect r{0, 0, w, h}, d{x, y, w, h};
    SDL_UpdateTexture(panelTex_, &r, argb.data(), w * 4);
    SDL_RenderCopy(ren_, panelTex_, &r, &d);
}

bool Video::setVsync(bool on) {
#if SDL_VERSION_ATLEAST(2, 0, 18)
    return ren_ && SDL_RenderSetVSync(ren_, on ? 1 : 0) == 0;
#else
    (void)on;
    return false;
#endif
}

void Video::setOverlay(const std::vector<Rgb>& px, int w, int h, int scale) {
    if (w <= 0 || h <= 0 || px.size() < size_t(w) * size_t(h)) { overlayOn_ = false; return; }
    if (!overlayTex_ || overlayTexW_ < w || overlayTexH_ < h) {
        if (overlayTex_) SDL_DestroyTexture(overlayTex_);
        overlayTexW_ = std::max(w, overlayTexW_); overlayTexH_ = std::max(h, overlayTexH_);
        overlayTex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STREAMING, overlayTexW_, overlayTexH_);
        if (overlayTex_) SDL_SetTextureScaleMode(overlayTex_, SDL_ScaleModeNearest);
    }
    if (!overlayTex_) { overlayOn_ = false; return; }
    const SDL_Rect r{0, 0, w, h};
    SDL_UpdateTexture(overlayTex_, &r, px.data(), w * 3);
    overlayW_ = w; overlayH_ = h; overlayScale_ = scale; overlayOn_ = true;
}

void Video::toggleFullscreen() {
    fullscreen_ = !fullscreen_;
    SDL_SetWindowFullscreen(win_, fullscreen_ ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

void Video::setDisplay(Display d, int w, int h) {
    if (!win_) return;
    int di = SDL_GetWindowDisplayIndex(win_);
    if (di < 0) di = 0;
    if (d == Display::Borderless) {
        SDL_SetWindowFullscreen(win_, SDL_WINDOW_FULLSCREEN_DESKTOP);
        fullscreen_ = true;
        return;
    }
    if (fullscreen_) SDL_SetWindowFullscreen(win_, 0);
    fullscreen_ = false;
    if (d == Display::Fullscreen) {
        SDL_DisplayMode want{}, got{}, desk{};
        want.w = w; want.h = h;
        // at the refresh rate of the desktop: with no rate asked SDL takes the slowest mode of that size (24, 25 or
        // 30 Hz on many screens), and with vsync the picture and the sound of a 50 Hz game cannot keep up
        if (SDL_GetDesktopDisplayMode(di, &desk) == 0) want.refresh_rate = desk.refresh_rate;
        bool found = false;
        if (preferredHz_ > 0)                              // a mode of exactly that size and rate, if there is one
            for (int i = 0, n = SDL_GetNumDisplayModes(di); i < n && !found; ++i) {
                SDL_DisplayMode md{};
                if (SDL_GetDisplayMode(di, i, &md) == 0 && md.w == w && md.h == h && md.refresh_rate == preferredHz_) { got = md; found = true; }
            }
        if (found || SDL_GetClosestDisplayMode(di, &want, &got)) SDL_SetWindowDisplayMode(win_, &got);
        if (SDL_SetWindowFullscreen(win_, SDL_WINDOW_FULLSCREEN) == 0) fullscreen_ = true;
        return;
    }
    // a window of the size asked: in Fill mode the picture scales to any size (also smaller than its own)
    if (mode_ == Mode::Fill) SDL_SetWindowMinimumSize(win_, std::min(w_, 320), std::min(h_, 180));
    else { w = std::max(w, w_); h = std::max(h, h_); }
    SDL_SetWindowSize(win_, w, h);
    SDL_SetWindowPosition(win_, SDL_WINDOWPOS_CENTERED_DISPLAY(di), SDL_WINDOWPOS_CENTERED_DISPLAY(di));
}

std::vector<std::pair<int, int>> Video::resolutions() const {
    std::vector<std::pair<int, int>> v;
    int di = win_ ? SDL_GetWindowDisplayIndex(win_) : 0;
    if (di < 0) di = 0;
    const int n = SDL_GetNumDisplayModes(di);
    for (int i = 0; i < n; ++i) {
        SDL_DisplayMode m{};
        if (SDL_GetDisplayMode(di, i, &m) != 0 || m.w < 640 || m.h < 480) continue;
        if (std::find(v.begin(), v.end(), std::make_pair(m.w, m.h)) == v.end()) v.push_back({m.w, m.h});
    }
    int dw = 0, dh = 0;
    desktopSize(dw, dh);
    if (dw > 0 && std::find(v.begin(), v.end(), std::make_pair(dw, dh)) == v.end()) v.push_back({dw, dh});
    std::sort(v.begin(), v.end());
    return v;
}

void Video::desktopSize(int& w, int& h) const {
    w = h = 0;
    int di = win_ ? SDL_GetWindowDisplayIndex(win_) : 0;
    if (di < 0) di = 0;
    SDL_DisplayMode m{};
    if (SDL_GetDesktopDisplayMode(di, &m) == 0) { w = m.w; h = m.h; }
}

void Video::setTitle(const std::string& t) { SDL_SetWindowTitle(win_, t.c_str()); }

Video::Info Video::info() const {
    Info i;
    if (const char* d = SDL_GetCurrentVideoDriver()) i.driver = d;
    if (ren_) {
        SDL_RendererInfo ri{};
        if (SDL_GetRendererInfo(ren_, &ri) == 0) {
            i.renderer = ri.name ? ri.name : "";
            i.vsync = (ri.flags & SDL_RENDERER_PRESENTVSYNC) != 0;
            i.accelerated = (ri.flags & SDL_RENDERER_ACCELERATED) != 0;
        }
        SDL_GetRendererOutputSize(ren_, &i.outW, &i.outH);
    }
    if (win_) {
        SDL_DisplayMode dm{};
        if (SDL_GetWindowDisplayMode(win_, &dm) == 0) i.refresh = dm.refresh_rate;
        const int idx = SDL_GetWindowDisplayIndex(win_);
        if (!(SDL_GetWindowFlags(win_) & SDL_WINDOW_FULLSCREEN) && idx >= 0 && SDL_GetCurrentDisplayMode(idx, &dm) == 0) i.refresh = dm.refresh_rate;
    }
    return i;
}

} // namespace dm

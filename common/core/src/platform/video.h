#pragma once
// Video layer of the viewer: shows an RGB frame buffer at the native resolution
// (320x200 PAL lowres), scaled by an integer factor (sharp pixels).
//
#include "formats/palette.h"
#include "platform/picture.h"
#include <SDL.h>
#include <string>
#include <utility>
#include <vector>

namespace dm {

class Video {
public:
    // Picture modes:
    // - PixelPerfect: the largest integer scale of the window or (fullscreen) desktop, centred, black borders;
    //   with the CRT filter in the style of the "crt-pixie" shader computed exactly at that scale;
    // - Fill: as large as the window or desktop allows with the aspect of the picture (any scale), centred;
    //   sharp bilinear pixels, or the CRT filter for non-integer scales (beams averaged over every output row).
    enum class Mode { PixelPerfect, Fill };
    // call before SDL_Init: real pixels on Windows with display scaling (125%, 150%: without it Windows stretches
    // the window and the integer scale is lost)
    static void hints();
    // window = half the desktop resolution, resizable. `scale` is ignored (kept for the API).
    bool init(const char* title, int logicalW, int logicalH, int scale = 3);
    void shutdown();
    void resizeLogical(int w, int h);
    // the renderer lost its textures (SDL_RENDER_DEVICE_RESET / TARGETS_RESET, e.g. Alt+Tab in Direct3D fullscreen):
    // all are made again
    void resetTextures();

    int width() const { return w_; }
    int height() const { return h_; }
    std::vector<Rgb>& frame() { return frame_; }
    void clear(Rgb c = {0, 0, 0});
    void blitIndexed(int x, int y, int w, int h, const uint8_t* idx, const Palette& pal, int transparent = -1);
    void blitRgb(int x, int y, int w, int h, const Rgb* px);

    void present();
    // GPU pictures (REMASTERED MODE of Ultimate SuperSkidMarks): the caller draws with the renderer into a target
    // texture of w x h picture pixels, then presentTarget() shows it as present() shows the frame buffer (no
    // picture sent from the CPU each frame). nullptr: not available (no render targets, the CRT filter, or not
    // FILL with GPU scaling): use the frame buffer. endTarget(): drawing abandoned, back to the screen.
    SDL_Texture* beginTarget(int w, int h);
    void endTarget();
    void presentTarget();
    // the pixels of the target texture (screenshot, pause): slow, not for every frame; with the target bound
    // (between beginTarget and presentTarget) or after it was shown (lastWasTarget)
    bool readTarget(std::vector<Rgb>& out);
    bool lastWasTarget() const { return lastTarget_; }
    // a picture with alpha (0xAARRGGBB, w x h) drawn on the target at (x, y), picture pixels (technical panel)
    void drawOnTarget(int x, int y, int w, int h, const std::vector<uint32_t>& argb);
    SDL_Renderer* renderer() const { return ren_; }
    // grows at every resetTextures(): textures made by callers with renderer() must be made again
    unsigned epoch() const { return epoch_; }
    // vsync of the renderer (SDL 2.0.18+): false when it cannot be changed
    bool setVsync(bool on);
    // CRT filter in the style of the "crt-pixie" shader (soft phosphors, scanlines that widen on bright colours,
    // RGB aperture mask, glow, vignette), computed on the CPU at the integer scale of the window
    void setCrt(bool on) { crt_ = on; }
    // FILL without CRT scaled by the graphics card (linear filter) instead of the CPU: for pictures already larger
    // than the Amiga's (Gripmarks: 1920 x 1080 drawn natively), where the CPU scaling would cost a frame's time
    void setGpuScale(bool on) { gpuScale_ = on; }
    bool crt() const { return crt_; }
    void setMode(Mode m) { mode_ = m; }
    Mode mode() const { return mode_; }
    // a picture shown over the filtered game picture at an integer scale of its own `scale` (the options panel:
    // never filtered, the same size in every port), centred; it stays until clearOverlay()
    void setOverlay(const std::vector<Rgb>& px, int w, int h, int scale);
    void clearOverlay() { overlayOn_ = false; }
    // size of the window or desktop in real pixels
    void outputSize(int& w, int& h) const { w = h = 0; if (ren_) SDL_GetRendererOutputSize(ren_, &w, &h); }
    void toggleFullscreen();
    // Display modes chosen by the user (ports with a resolution selector): a window of w x h pixels, exclusive
    // fullscreen in the display mode closest to w x h, or a borderless window as large as the desktop.
    enum class Display { Window, Fullscreen, Borderless };
    void setDisplay(Display d, int w, int h);
    // FULLSCREEN: a display mode of this refresh rate when the screen has one of the size asked (0: the desktop's)
    void setPreferredRefresh(int hz) { preferredHz_ = hz; }
    // sizes of the display modes of the screen the window is on (each once, smallest first; at least 640 x 480)
    std::vector<std::pair<int, int>> resolutions() const;
    // size of the desktop of that screen
    void desktopSize(int& w, int& h) const;
    void setTitle(const std::string& t);
    SDL_Window* window() const { return win_; }
    // for a technical overlay: SDL video driver, renderer (direct3d, opengl, ...), vsync, display mode in use
    struct Info { std::string driver, renderer; bool vsync = false, accelerated = false; int outW = 0, outH = 0, refresh = 0; };
    Info info() const;

private:
    SDL_Window* win_ = nullptr;
    SDL_Renderer* ren_ = nullptr;
    SDL_Texture* tex_ = nullptr;
    int w_ = 0, h_ = 0;
    std::vector<Rgb> frame_;
    bool fullscreen_ = false;
    bool crt_ = false;
    bool gpuScale_ = false;
    SDL_Texture* crtTex_ = nullptr;
    SDL_Texture* sharpTex_ = nullptr;     // sharp bilinear on the graphics card: integer nearest first, then linear
    int sharpW_ = 0, sharpH_ = 0;
    Mode mode_ = Mode::PixelPerfect;
    int crtW_ = 0, crtH_ = 0;
    picture::Work work_;
    std::vector<uint8_t> out_;
    SDL_Texture* overlayTex_ = nullptr;
    int overlayTexW_ = 0, overlayTexH_ = 0, overlayW_ = 0, overlayH_ = 0, overlayScale_ = 1;
    bool overlayOn_ = false;
    SDL_Texture* rt_ = nullptr;           // GPU pictures (beginTarget)
    int rtW_ = 0, rtH_ = 0;
    bool inTarget_ = false, lastTarget_ = false;
    SDL_Texture* panelTex_ = nullptr;
    int panelW_ = 0, panelH_ = 0;
    unsigned epoch_ = 0;
    int preferredHz_ = 0;
    void showTexture(SDL_Texture* t, int tw, int th);   // the picture placed as the mode says, overlay, present
};

} // namespace dm

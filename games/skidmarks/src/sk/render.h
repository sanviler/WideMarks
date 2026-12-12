// SkidMarks Recomp: native picture of the race. The game still drives the Amiga display (copper list, bitplane pointers,
// sprites); instead of showing the 304 pixel wide window the chipset would cut out of it, the renderer reads what
// the game set up and draws the race itself, at any size and any width: the track is one 1024 x 516 picture kept
// whole in memory, so a 16:9 view simply shows more of it at the sides. Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "amiga/machine.h"
#include "formats/palette.h"
#include "sk/game.h"
#include <cstdint>
#include <map>
#include <vector>

namespace sk {

// one horizontal band of the display, as the copper list sets it up (from "display on" to "display off")
struct CopperView {
    int first = 0, last = 0;                 // lines [first, last)
    uint16_t bplcon0 = 0, bplcon1 = 0, bplcon3 = 0, fmode = 0, diwstrt = 0, diwstop = 0, ddfstrt = 0;
    uint32_t bpl[4] = {};
    uint16_t sprpos[8] = {}, sprctl[8] = {};
    uint32_t sprpt[8] = {};
    uint32_t colour[32] = {};                // colours 0-31 as the copper list left them when the band starts (0x00RRGGBB)
};
std::vector<CopperView> copperViews(const amiga::Machine& m);

constexpr int kTrackW = 1024, kTrackH = 516, kTrackStride = 128, kTrackPlanes = 4;
constexpr uint32_t kTrackPalette = 0x4238, kTrackBitmap = 0x4298;      // offsets in the unpacked track file
constexpr int kScreenFirstLine = 0x1E, kScreenLines = 280;              // the lines of the Amiga screen shown

class Renderer {
public:
    // Draws the race into out (w x h). loresWidth: Amiga low resolution pixels across the picture (0 = as many as
    // the shape of the picture gives with square pixels). False when the display is not a race (menus, loading):
    // the caller shows the chipset picture then.
    bool render(const amiga::Machine& m, std::vector<dm::Rgb>& out, int w, int h, double loresWidth = 0);
    // a picture scaled into another with its shape kept, centred, black around it (menus in the 16:9 frame)
    static void fit(const std::vector<dm::Rgb>& src, int sw, int sh, std::vector<dm::Rgb>& dst, int dw, int dh);

    // positions rounded down to half a low resolution pixel, as the chipset model shows them (for the comparison
    // with its picture; the game positions track and cars to a quarter of a pixel)
    bool halfPixels = false;
    // RACE VIEW of the main menu (0.9.0, as Ultimate SuperSkidMarks Recomp):
    //   LO-RES / SPLIT SCREEN: wholeTrack = remastered = false (the views of the game, at its scale);
    //   HI-RES: wholeTrack = true: one fixed view of the whole track (1024 x 516, a few pixels cut at the sides)
    //     across the picture for every number of players, black bands above and below; every car drawn from its
    //     record at the scale of the track (half the size of LO-RES), its shadow (the game's chequer) spread and
    //     blended with the ground; the game's text lines (laps, times) in the band below;
    //   SUPER HI-RES: wholeTrack and remastered: the same view with the 4x track (sk/remaster.h) and the new car
    //     models (sk/carmodels.h); the shadows are the game's quadrilateral as a see-through dark area (alpha).
    bool wholeTrack = false;
    bool remastered = false;
    static constexpr int kWholeCrop = 4;     // track pixels cut on each side in HI-RES (the edges of the tracks are empty)
    // two players: the views side by side (true) or one above the other as on the Amiga (false); the shape of each
    // view when side by side: 0 = the whole height (8:9 on a 16:9 picture), 1 = 8:7, 2 = 4:3 (black above and below)
    // The views are cut, never stretched: same scale as one player, more of the track in height, a little less in width.
    bool splitVertical = true;
    int splitShape = 0;                      // (the game uses 0: 2 players = two halves of 8:9, 3-4 = quarters of 16:9)
    struct Rect { int x = 0, y = 0, w = 0, h = 0; };
    std::vector<Rect> viewRects;             // where the track views of the last picture are (the free areas: around)
    // Three and four players (base of the split screen for 3-4 players): a 2 x 2 grid of views, view i following
    // car i, at the scale of one player; each view is cut to splitShape inside its cell (0 = the whole cell, 16:9;
    // 1 = 8:7; 2 = 4:3). The game itself shows at most two views: these views are made by the renderer from the car
    // records (all four cars drawn from their records, shadows from their sprite pictures). 0 = as many views as the game shows.
    // Until the controls of cars 3 and 4 are read, this is only for the tools (SK_PLAYERS) and for layout work.
    int players = 0;
    // Free areas for the new race graphics (position, laps, lap times, map), worked out with the views:
    //   hudRects[i]: the panel of player i, beside or above its view where the shape leaves room, otherwise a
    //   corner inside the view (overlay); mapRect: the fourth cell with three players (empty otherwise).
    std::vector<Rect> hudRects;
    Rect mapRect;
    bool hudOverlay = false;                 // the panels are inside the views (no free area around them)
    // the layout of the views and panels for a picture of w x h with n players (1-4; 2 = side by side): what
    // render() uses, also without a race (layout previews)
    void layout(int n, int w, int h);
    // the panels and the map cell drawn as empty frames (layout previews: SK_LAYOUT in the tools)
    void drawLayoutGuides(std::vector<dm::Rgb>& out, int w, int h) const;
    // smooth motion: how far the picture is from the previous pass of the race loop to the last one, 0-1
    // (1 = the last pass)
    double interp = 1.0;
    // to call after every frame of the game during a race: records the positions of that pass (see smoothed)
    void capture(const amiga::Machine& m);
    // diagnostics: for every car sprite of every track view, the record position against the sprite position
    void carRelation(const amiga::Machine& m);

    // diagnostics of the last render
    struct SpriteSeen { int view; int pair; double x; int vstart, vstop; int painted = 0; bool remastered = false; };
    std::vector<SpriteSeen> sprites;
    double camX = 0, camY = 0, left = 0, camRawX = 0, camRawY = 0;     // of the first track view
    int trackViews = 0;
    double prof[6] = {};                     // diagnostics: ms in mask, track, cars (3, 4: parts of the mask)
    int missing = 0;                         // cars inside the picture that the game gave no sprite (see carsWithoutSprite)
    bool remasteredTrack = false;            // the last picture used the remastered track
    int remasteredCars = 0;                  // ... and this many remastered cars
    bool remasterPending = false;            // remastered graphics asked for but still being read (a race just started)

private:
    std::vector<dm::Rgb> win_;               // the part of the track in view, one colour per Amiga pixel
    std::vector<uint8_t> winIdx_;            // ... and its colour index
    std::vector<int> colCol_, colTx_;        // remastered track, per output column: pixel of the window, x in the 4x picture
    std::vector<uint16_t> colFx_;
    uint64_t scaledFor_ = 0;                  // remastered track resampled to the output scale
    double scaledS_ = 0;
    int SW_ = 0, SH_ = 0;
    std::vector<uint32_t> scaled_;
    std::vector<uint8_t> markA_;             // remastered track: pixels the game changed (skid marks), 1 = marked
    std::vector<uint8_t> rowMarked_, quadP_;         // ... rows with any
    std::vector<dm::Rgb> markC_;             // ... their colour
    std::vector<int> mCol_;                  // ... per output column: mask pixel and weight of the next
    std::vector<uint16_t> mFx_;
    std::vector<int> colA_, rowA_;
    std::vector<uint16_t> colW_, rowW_;
    // follow: the view is made around car `index` from its record (3-4 players) instead of the game's window
    void drawTrack(const amiga::Machine& m, const CopperView& v, std::vector<dm::Rgb>& out, int w, int h, double s, double loresW, int index, const Rect* dest, bool follow = false);
    // a car the game shows no sprite for in this view (outside its own window), drawn from its record
    struct CarCtx {
        double left = 0, top = 0, s = 1, ry = 0;   // track window; output pixels per lores pixel; output y of the window top
        int x0 = 0, x1 = 0, y0 = 0, y1 = 0;       // clip (output pixels)
        double gain[3] = {1, 1, 1};
        dm::Rgb spal[16];
    };
    void drawRecordCar(const amiga::Machine& m, int index, int car, uint32_t rec, const CarCtx& c, std::vector<dm::Rgb>& out, int w);
    void quadShadow(const Game::ShadowQuad& q, double ox, double oy, double colW, double rowH, int x0, int x1, int y0, int y1,
                    std::vector<dm::Rgb>& out, int w);
    static constexpr int kQuadRow = 0;                  // rows of the quadrilateral -> rows of the sprite picture
    std::vector<int> firstX_;
    std::vector<uint32_t> near_;
    void recordShadow(const amiga::Machine& m, uint32_t rec, uint32_t file, int frame, double carX, double carY, const CarCtx& c,
                      bool soft, std::vector<dm::Rgb>& out, int w);
    static void decodeFrame(const amiga::Machine& m, uint32_t file, int frame, uint8_t raw[768]);
    static int paintGroup(const amiga::Machine& m, uint32_t rec);
    int wheelPhaseRec(const amiga::Machine& m, uint32_t rec);
    static int carOnTrack(const amiga::Machine& m, uint32_t spritePt, double& x, uint32_t* record = nullptr);
    static int carsWithoutSprite(const amiga::Machine& m, int shown, double left, double loresW, double top, int rows);
    uint64_t pass_ = 0;
    struct Hist { static constexpr int kSize = 9; uint64_t pass = 0; int n = 0; double x[kSize] = {}, y[kSize] = {}; };   // positions of the last passes, newest first
    std::map<int, Hist> hist_;                // per view (index * 8 + 7) and per car (index * 8 + car)
    std::pair<double, double> smoothed(int key, double x, double y, int lag = 0);
    void record(int key, double x, double y, uint64_t pass);
    bool captured_ = false;
    void fullSprite(const amiga::Machine& m, int sprite, int& vs, int& ve, uint32_t& spE, uint32_t& spO);
    struct WheelState { double x = 0, y = 0, dist = 0; uint64_t frame = 0; };
    std::map<uint32_t, WheelState> wheels_;   // per car record
    std::vector<uint8_t> shadowA_, shadowB_, sprTex_;
    void drawOther(const amiga::Machine& m, const CopperView& v, std::vector<dm::Rgb>& out, int w, int h, double s, double yShift = 0, int yMin = 0);
    bool whole_ = false;                      // drawTrack: the fixed view of the whole track (HI-RES, SUPER HI-RES)
};

} // namespace sk

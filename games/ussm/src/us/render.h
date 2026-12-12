// Ultimate SuperSkidMarks Recomp: native picture of the race (widescreen and split screen).
// The game still drives the Amiga display; during a race the port does not show the 304 pixel window the chipset
// cuts out of the track, but draws the race itself from what the game keeps in memory:
//   - the track: one 1024 x 516 picture of 4 bitplanes, whole in memory (pointers at -29480(a5)), skid marks and
//     the texts the game paints on it included; the colours of the copper list (BPLAM of BPLCON4);
//   - the cars: every car record (266 bytes, array at -32384(a5), -32662(a5) = cars - 1) has its position on the
//     track (+64, +68, 16.16) and the sprite picture the game builds for it every frame, car and shadow, also when
//     the car is outside the game's window (+136, 64 pixels x 2 bitplanes per row); +158 = colour of the paint.
// LO-RES: one track pixel = one lores pixel, one row per line, hires sprites. HI-RES: one track pixel = one hires
// pixel, two rows per line (every other row), super-hires sprites with half the rows: the same scale for both.
// Views: LO-RES, one player = the game's camera, wider (16:9); SPLIT SCREEN (LO-RES), two players = two columns
// side by side, three and four = a 2 x 2 grid, every view following its player's car. HI-RES (any number of
// players) = one still view of the whole track, the same for everybody. Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "amiga/machine.h"
#include <cstdint>
#include <map>
#include <tuple>
#include <string>
#include <vector>

namespace us {

// one band of the display, as the copper list sets it up (from "bitplanes on" to "bitplanes off")
struct Band {
    int first = 0, last = 0;                         // lines [first, last)
    uint16_t bplcon0 = 0, bplcon1 = 0, bplcon3 = 0, bplcon4 = 0, fmode = 0, diwstrt = 0, diwstop = 0, ddfstrt = 0, bpl1mod = 0;
    uint32_t bpl[4] = {};
    uint16_t sprpos[8] = {}, sprctl[8] = {};
    uint32_t sprpt[8] = {};
    std::vector<uint32_t> sprWritten;                // every sprite pointer the copper list sets while the band is open
    uint32_t colour[256] = {};                       // 0x00RRGGBB, as the copper list left them when the band starts
};
std::vector<Band> copperBands(const amiga::Machine& m);

constexpr int kTrackW = 1024, kTrackH = 516, kTrackStride = 128;
constexpr uint32_t kTrackPlane = uint32_t(kTrackStride) * kTrackH;

class Renderer {
public:
    // The race into px: w hires pixels x `lines` Amiga lines, row 0 = Amiga line firstLine (the lines of the 4:3
    // view of the port); carMask: 1 where a car pixel is (the TV blend of CLASSIC MODE). False when the display is
    // not a race: the caller shows the chipset picture.
    bool render(const amiga::Machine& m, std::vector<uint32_t>& px, std::vector<uint8_t>& carMask, int w, int lines, int firstLine);

    // Human players (cars followed by the split screen views), worked out by the caller from SETUP PLAYERS;
    // 0 = only the game's own view. single: the display mode is a SINGLE SCREEN one (one view for everybody).
    std::vector<int> humans;
    bool single = false;
    bool hires = false;                              // a HI-RES display mode: one still view of the whole track
    // HI-RES: the game shows one track row in two (2 rows per line); the port shows them all: `second` = the
    // other rows (line y of px = track row 2k, second = row 2k + 1, the cars as in px). Empty in the other modes.
    // (0.2.8 feedback: the texts of some scoreboards are drawn on the rows the game skips, they were not seen)
    std::vector<uint32_t> second;

    // the views drawn by the last render(): where they are in px and which part of the track they show (the
    // remastered tracks are drawn from this at the resolution of the screen, us/hires.h)
    struct ViewGeo {
        int x0 = 0, x1 = 0, y0 = 0, y1 = 0;          // rectangle in px (hires pixels x lines)
        double left = 0, top = 0;                    // track pixel at x0 (left edge), track row at y0 (floor)
        int tp = 4, rowStep = 1;                     // S per track pixel (lores 4, hires 2), track rows per line
        uint32_t pal[16] = {};                       // the colours of the track now (fades)
    };
    std::vector<ViewGeo> geos;
    // the cars drawn by the last render() (REMASTERED MODE draws its own cars over them, us/carart.h)
    struct CarDraw {
        int view = 0;
        double cx = 0, cy = 0;                       // centre of the body: hires pixels across, view rows down (2 per line)
        uint64_t vehicle = 0;                        // FNV-1a of the vehicle's flat picture (us/carart.h)
        int dir = 0;                                 // picture number of the game: slope * 32 + direction (0-799)
        uint32_t paint = 0;                          // 0x00RRGGBB, the paint of the car
        int phase = 0;                               // wheel picture 0-2
        bool hires = false;                          // HI-RES: the half-size pictures
        double lift = 0;                             // a jump: the shadow this much below the body (view rows)
        double bodyDy = 0;                           // a jump: the body this much from its place on the ground
    };
    std::vector<CarDraw> cars;
    uint32_t trackBmp = 0;                           // the track bitmap of the last render()

    // diagnostics
    int views = 0;
    double lastTrackShare = 0;                       // diagnostics: lines of track bands / lines of all bands
    std::string lastBands;                           // diagnostics: first-last:BPLCON0 of each band (T = track)
    double lastShare = 0;                            // diagnostics: share of the chipset pixels matching the track
    double camLeft = 0, camTop = 0;
    // for every sprite of the game's view: where the game put it and where the renderer puts that car
    std::string relation(const amiga::Machine& m);
    // where a car's sprite goes relative to its record (S across, lines down; measured with relation())
    double dxLo = -68, dyLo = 4, dxHi = -36.5, dyHi = 4, dyFracLo = 0.83, dyFracHi = 0.83;

private:
    double carDx(bool hires) const;
    double carDy(bool hires) const;
    double carDyFrac(bool hires) const;
    struct Cam { double left = 0, top = 0; };
    std::vector<Cam> smooth_;
    bool live_ = false;                 // a race is on screen: the chipset shows the track (see render)
    int seenOn_ = 0, seenOff_ = 0;
    uint32_t lastX_[8] = {}, lastY_[8] = {};
    uint64_t lastMove_ = 0;
    uint32_t lastPic_ = 0;              // picture of car 0 (+136): it swaps every other frame while a race runs
    uint64_t lastSwap_ = 0;
    bool menuLayout_ = false;                        // 4 humans: the band on the screen is the menu's (see render)
    int followed_[2] = {0, 1};          // the cars the game's own split views follow (see render)
    bool followedOk_ = false;
    int votes_[2][8] = {}, voteFrames_ = 0;
    uint64_t frame_ = 0;
    double carDist_[8] = {}, carPrevX_[8] = {}, carPrevY_[8] = {};
    // REMASTERED MODE: where the body of each original picture is, from the sprite's origin (vehicle, hires,
    // picture), and their sums per slope (vehicle, hires, slope): the anchor of our models
    struct Anchor { bool set = false; double x = 0, y = 0; };
    struct AnchorSum { double x = 0, y = 0; int n = 0; };
    std::map<std::tuple<uint64_t, bool, int>, Anchor> anchors_;
    std::map<std::tuple<uint64_t, bool, int>, AnchorSum> anchorSum_;
    std::map<std::tuple<uint64_t, bool, int>, int> groundGap_;   // per picture: rows from the body's bottom to the shadow's, on the ground
    bool carPrevOk_[8] = {};
    int srcOff_[8] = {5, 5, 5, 5, 5, 5, 5, 5};      // per car: row of the sprite where the vehicle's own picture starts (shadow)
    void drawView(const amiga::Machine& m, const Band& b, uint32_t bmp, double left, double top, int x0, int x1, int y0, int y1,
                  int firstLine, std::vector<uint32_t>& px, std::vector<uint8_t>& mask, int w, bool forceHires = false, bool trackOnly = false);
};

// the human players of SETUP PLAYERS (r.humans: player n drives car n), the SINGLE SCREEN modes (r.single) and
// the HI-RES modes (r.hires)
void racePlayers(const amiga::Machine& m, uint32_t a5, Renderer& r);

} // namespace us

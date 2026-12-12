// SkidMarks Recomp: the car models of SUPER HI-RES (0.9.0). Our own pixel art of the four cars of Skidmarks (Porsche,
// Camaro, pick-up, buggy), made like the models of Ultimate SuperSkidMarks Recomp (Framework/docs/remaster_pixelart.md):
// from the original pictures of the player's game at their resolution (64 x 32 hires pixels: same shape, clean tones
// instead of the chequers, glass, tyres, rims and lights drawn again; the tilted pictures through a 3D proxy of the
// car). Nothing of the original game is in them.
//   assets/skidmarks/cars/<pors|cama|truc|bugg>.png: 32 directions x 75 rows (slope * 3 + wheel picture) of 64 x 32
//   cells, the game's order (picture = slope * 32 + direction, the frame the car record shows at +120); the cell is
//   the game's sprite cell: the model is drawn where the original picture is.
//   The paint is a ramp of reds, coloured at run time with the paint of each car (sk::CarModels::paint).
// The car of a record is recognised by the first bytes of its file (as the game loaded it). The four sheets are read
// in the background at the start. Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "amiga/machine.h"
#include "formats/palette.h"
#include <cstdint>
#include <future>
#include <string>
#include <vector>

namespace sk {

struct CarModel {
    static constexpr int kCellW = 64, kCellH = 32, kCols = 32, kRows = 75;
    std::string name;                          // pors, cama, truc, bugg
    uint64_t sig = 0;                          // of the first bytes of the game's file of this car
    int w = 0, h = 0;
    std::vector<uint32_t> px;                  // 0xAARRGGBB
    // row y (0-31) of picture `frame` (0-799), wheel picture `phase` (0-2)
    const uint32_t* row(int frame, int phase, int y) const {
        const int slope = frame / kCols, dir = frame % kCols, r = slope * 3 + phase;
        return &px[size_t(r * kCellH + y) * size_t(w) + size_t(dir * kCellW)];
    }
};

class CarModels {
public:
    static CarModels& instance();
    void setDir(const std::string& dir);       // reads the sheets in the background (needs sk::Files ready)
    bool available() const { return onDisk_; }
    bool reading() const { return job_.valid(); }
    // the model of the car whose file (in the game's memory) is at fileAddr; nullptr: not ours / not read yet
    const CarModel* get(const amiga::Machine& m, uint32_t fileAddr);
    std::string status() const;
    // a pixel of a model in the paint of a car (base = the middle tone of the car's paint): the reds of the ramp take
    // the colour, everything else stays
    static uint32_t paint(uint32_t c, dm::Rgb base);

private:
    bool onDisk_ = false;
    std::future<std::vector<CarModel>> job_;
    std::vector<CarModel> models_;
};

} // namespace sk

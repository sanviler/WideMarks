// Ultimate SuperSkidMarks Recomp: the race of REMASTERED MODE drawn by the graphics card.
// The same picture as us::composeRace (hires.h), without sending (1016 q) x (572 q) pixels from the CPU every frame:
//   - the remastered track, resampled once to the output scale, lives on the graphics card (tiles of 2048 x 2048)
//     and every view is one copy of a rectangle of it (the colours of fades by the texture's colour modulation);
//   - the skid marks (the pixels the game changed on its track) in a layer of the same size, made again only in
//     the rows that changed since the last frame;
//   - what is not track (the game's own sprites, scoreboards, the shadows) as a layer of the native picture
//     (1016 x 572, 2.3 MB), enlarged q times by whole pixels;
//   - the remastered cars from an atlas of their cells, q x q output pixels each.
// It draws into the render target the caller has bound (dm::Video::beginTarget), (1016 q) x (572 q).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "us/remaster.h"
#include "us/render.h"
#include <SDL.h>
#include <cstdint>
#include <map>
#include <vector>

namespace us {

class GpuRace {
public:
    ~GpuRace() { drop(); }
    // epoch: dm::Video::epoch() (textures lost: made again). False: nothing drawn (views this path does not cover):
    // the caller uses composeRace.
    // live: the 4 bitplanes of the game's track now (a copy: drawn while the game runs on, see game_main.cpp)
    bool draw(SDL_Renderer* ren, unsigned epoch, const uint8_t* live, const Renderer& r, const std::vector<uint32_t>& px,
              const std::vector<uint8_t>& mask, const std::vector<uint32_t>& second, int w, int lines, const RemasterTrack& art,
              int q, bool newCars);
    void drop();                                   // every texture freed
    // diagnostics: rows of the marks layer made again in the last frame, cells uploaded
    int lastMarkRows = 0, lastCellUploads = 0;

private:
    struct Tile { SDL_Texture* track = nullptr; SDL_Texture* marks = nullptr; SDL_Rect r{}; };
    SDL_Renderer* ren_ = nullptr;
    unsigned epoch_ = ~0u;
    std::vector<Tile> tiles_;
    uint64_t trackFor_ = 0;
    double k_ = 0;
    int SW_ = 0, SH_ = 0;
    std::vector<uint32_t> scaled_;                 // the resampled track (kept: the tiles are made again from it)
    std::vector<int> xm_; std::vector<uint16_t> fx_;   // per column of the scaled picture: track column, weight
    std::vector<uint8_t> diff_, rowAny_;      // changed pixels of the track now (1 bit each), rows with any
    uint32_t prevPal_[16] = {};
    bool marksFresh_ = true;
    std::vector<uint32_t> band_;
    SDL_Texture* overlay_ = nullptr;
    int ovW_ = 0, ovH_ = 0;
    SDL_Texture* tags_ = nullptr;                  // the PLAYER tags, drawn after our cars
    int tagW_ = 0, tagH_ = 0;
    std::vector<uint8_t> shadowCov_;               // us::shadowCoverage of this picture
    SDL_Texture* atlas_ = nullptr;
    int slot_ = 128, slots_ = 0, nextSlot_ = 0;
    std::map<const uint32_t*, int> cells_;
    unsigned cellsEpoch_ = 0;                      // CarArt::paintEpoch() of cells_ (painted cells freed: addresses reused)
    std::vector<uint32_t> cellBuf_;
    bool makeTrack(const RemasterTrack& art, double k);
};

} // namespace us

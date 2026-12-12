// WideMarks: pixel art drawn larger, still as pixel art.
// The remastered menus show the letters and logos of the game (traced at run time from the player's own files) or
// drawn for this project, enlarged by whole pixels: every source pixel becomes a square block of output pixels, so the
// stairs of the slanted strokes stay regular and the edges stay sharp. On top of that, a style of our own made of
// pixels too: a face gradient in bands, an outline one pixel wide, an extrusion and a hard shadow, a bevel.
// Optionally the source is first refined with Scale2x (EPX): each pixel becomes 2 x 2 and the stairs of the diagonals
// get one more step, as modern pixel art does when it doubles a sprite.
// Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "formats/palette.h"
#include <cstdint>
#include <vector>

namespace wm::pix {

// source pixels: 0 empty, 1 face, 2 soft face (the grey corners of the game's letters), 3 inner detail (a darker part
// of the face: the holes of ACID's smiling face)
struct Bitmap {
    int w = 0, h = 0;
    std::vector<uint8_t> v;
    Bitmap() = default;
    Bitmap(int w_, int h_) : w(w_), h(h_), v(size_t(w_) * size_t(h_), 0) {}
    uint8_t at(int x, int y) const { return x < 0 || y < 0 || x >= w || y >= h ? 0 : v[size_t(y) * w + x]; }
    uint8_t& operator()(int x, int y) { return v[size_t(y) * w + x]; }
    bool empty() const { return w <= 0 || h <= 0; }
    // copies src with its origin at (x, y) of this bitmap (the bitmap grows to the right and down if needed)
    void put(const Bitmap& src, int x, int y);
    void bounds(int& x0, int& y0, int& x1, int& y1) const;      // of the pixels that are not empty; x1, y1 exclusive
};

Bitmap scale2x(const Bitmap& b);                // EPX: 2 x 2 per pixel, diagonals with one more step
Bitmap slant(const Bitmap& b, float k);         // italic: row y moved right by k * (h - 1 - y), whole pixels

struct Style {
    dm::Rgb faceTop{255, 255, 255}, faceBottom{200, 212, 236};
    int bands = 4;                     // steps of the gradient over the height of the face (1: flat)
    float soft = 0.72f;                // brightness of the soft pixels against the face
    dm::Rgb detail{110, 0, 0};         // colour of the inner detail pixels
    bool bevel = false;                // a light pixel on the top edge of the face, a dark one on the bottom edge
    dm::Rgb bevelLight{255, 255, 255};
    float bevelDark = 0.78f;
    int outline = 1;                   // pixels (0: none), 8 neighbours
    dm::Rgb outlineColor{0, 0, 0};
    int outline2 = 0;                  // a second ring outside the first
    dm::Rgb outline2Color{255, 255, 255};
    int extrude = 0, exDx = 1, exDy = 1; // depth in pixels towards (exDx, exDy)
    dm::Rgb extrudeTop{0, 34, 92}, extrudeBottom{0, 18, 60};
    int shadowDx = 0, shadowDy = 0;    // hard shadow (0, 0: none)
    dm::Rgb shadowColor{0, 40, 110};
    uint8_t shadowAlpha = 150;
};

// a picture on the source grid (one entry per source pixel), with alpha
struct Sprite {
    int w = 0, h = 0;
    std::vector<dm::Rgb> rgb;
    std::vector<uint8_t> a;
    int ox = 0, oy = 0;                 // where the source pixel (0, 0) is in the sprite
    bool empty() const { return w <= 0 || h <= 0; }
};
Sprite render(const Bitmap& b, const Style& st);
// draws s with every pixel as a block of px x px output pixels; (x, y): output position of the source pixel (0, 0)
// clipX0..clipX1: output columns that may be written (a text scrolling in its room)
void blit(const Sprite& s, int px, std::vector<dm::Rgb>& out, int ow, int oh, int x, int y, unsigned opacity = 256, int clipX0 = 0,
          int clipX1 = 1 << 30);
Sprite rotated(const Sprite& s, bool clockwise);

// filled boxes on the pixel grid (frames, buttons, bars): rect in output pixels, corner cut by `cut` blocks of px
void box(std::vector<dm::Rgb>& out, int ow, int oh, int x, int y, int w, int h, int px, int cut, dm::Rgb fill, dm::Rgb fillBottom, int rim,
         dm::Rgb rimColor, unsigned opacity = 256);

} // namespace wm::pix

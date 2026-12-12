// WideMarks: pixel art -> vector shapes -> anti-aliased pictures at any resolution.
// Used for the remastered menus: the logos and the menu font are traced at run time from the pictures of the
// player's game files (nothing of the original is in the repository), then drawn at the resolution of the screen
// with a style of our own (gradient face, outline, extrusion, shadow).
//   trace : coverage field (0-1 per source pixel) -> closed contours (marching squares on a smooth enlargement,
//           straight runs simplified, gentle corners rounded, sharp corners kept)
//   fill  : contours -> anti-aliased coverage (even-odd, 4 sub-rows per pixel, exact horizontal coverage)
// Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "formats/palette.h"
#include <cstdint>
#include <vector>

namespace wm::vec {

struct Pt { float x = 0, y = 0; };
using Contour = std::vector<Pt>;

// one or more closed contours, filled even-odd; coordinates in source pixels
struct Shape {
    std::vector<Contour> contours;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;          // bounds (after bounds())
    void bounds();
    void translate(float dx, float dy);
    bool empty() const { return contours.empty(); }
};

struct Field {
    int w = 0, h = 0;
    std::vector<float> v;
    Field() = default;
    Field(int w_, int h_) : w(w_), h(h_), v(size_t(w_) * size_t(h_), 0.f) {}
    float at(int x, int y) const { return x < 0 || y < 0 || x >= w || y >= h ? 0.f : v[size_t(y) * w + x]; }
    float& operator()(int x, int y) { return v[size_t(y) * w + x]; }
};

struct TraceOptions {
    int up = 4;              // enlargement before tracing
    int close = 0;           // closing (fills thin dark lines inside a shape), radius in enlarged pixels
    float tolerance = 0.6f;  // straight runs: largest distance from the line, source pixels
    int smooth = 2;          // passes of corner rounding on gentle corners (< 28 degrees)
    float minArea = 6.f;     // smaller contours are dropped (glints, specks), square source pixels
};

Shape trace(const Field& coverage, const TraceOptions& o = {});

// fills the shape into out (max with what is there): point p -> (p.x * sx + ox, p.y * sy + oy)
void fill(const Shape& s, float sx, float sy, float ox, float oy, Field& out);
// sheared fill for italics: x' = (p.x + shear * (base - p.y)) * sx + ox
void fillSheared(const Shape& s, float shear, float base, float sx, float sy, float ox, float oy, Field& out);

Field dilate(const Field& f, float radius);        // grey-level dilation by a disc
Field shifted(const Field& f, int dx, int dy);
void maxInto(Field& dst, const Field& src);

// a picture with alpha (not premultiplied), drawn with blend()
struct Sprite {
    int w = 0, h = 0;
    std::vector<dm::Rgb> rgb;
    std::vector<uint8_t> a;
    float ox = 0, oy = 0;                      // where the source point (0, 0) lands in the sprite
    bool empty() const { return w <= 0 || h <= 0; }
};
void blend(const Sprite& s, std::vector<dm::Rgb>& dst, int dw, int dh, int x, int y, unsigned opacity = 256);
Sprite rotated(const Sprite& s, bool clockwise);

// the look of a traced shape
struct Style {
    dm::Rgb faceTop{255, 255, 255}, faceBottom{214, 220, 236};
    float outline = 1.0f;                        // source pixels
    dm::Rgb outlineColor{0, 0, 0};
    int extrude = 0;                             // depth in source pixels (0: none), towards (exDx, exDy)
    float exDx = 1, exDy = 0.9f;
    dm::Rgb extrudeColor{0, 0, 0};
    float shadowDx = 0, shadowDy = 0;            // source pixels (0, 0: none)
    dm::Rgb shadowColor{0, 68, 170};
    unsigned shadowOpacity = 256;
};
// shapes already placed in source coordinates; unit = output pixels per source pixel
Sprite render(const std::vector<Shape>& shapes, float unit, const Style& st, float shear = 0, float shearBase = 0);

} // namespace wm::vec

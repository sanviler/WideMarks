// Ultimate SuperSkidMarks Recomp: the pictures of REMASTERED MODE at the resolution of the screen.
// The port's picture is 1016 x 572 in a race (hires pixels, lines doubled) and 640 x 572 in the menus; with the
// remastered tracks it is made q times larger (q = 1-3, from the height of the screen) so that the 4x pictures of
// the tracks keep their detail, and the graphics card only fits it to the screen:
//   - race: every output pixel of a view takes the track under it from the remastered picture (bilinear, the 4x or
//     the 2x one by the scale); where the game has changed the track (skid marks, texts of the scoreboards) the
//     live colour, with smooth edges; the cars and anything that is not track as the native picture (whole pixels)
//   - menus: the picture enlarged by whole pixels; on the track selection page the six thumbnails drawn again from
//     the remastered tracks
// Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "formats/palette.h"
#include "us/remaster.h"
#include "us/render.h"
#include <cstdint>
#include <vector>

namespace us {

// the shadows of the cars (mask bit 0x40 of us::Renderer: the game's checkerboard of $333) as one solid, soft
// shape: holes of the checkerboard closed, edges smoothed. cov = w x lines, 0 (none) to 255 (full shadow).
// SUPER HI-RES darkens the track under it (as the shadows of SkidMarks Recomp: see-through, blended with the
// ground). Pixels of a car's body (bits 0x3F without 0x40) are never shadow.
void shadowCoverage(const std::vector<uint8_t>& mask, int w, int lines, std::vector<uint8_t>& cov);
constexpr int kShadowDark = 120;      // how much a full shadow darkens (of 256): about half the light

// q for a screen (or window) of outH pixels in height (1: no enlargement)
int remasterScale(int outH);

// the remastered picture of a track resampled to k output pixels per track pixel (bilinear, from its 2x picture
// below k = 3, else the 4x one): SW x SH = (1024 k) x (516 k), 0x00RRGGBB
void scaleTrack(const RemasterTrack& art, double k, std::vector<uint32_t>& out, int& SW, int& SH);

// the race: px / mask / second as us::Renderer::render made them (w x lines, second = the other rows of HI-RES);
// out: (w * q) x (lines * 2 * q). False (out untouched) if the renderer drew no view.
bool composeRace(const amiga::Machine& m, const Renderer& r, const std::vector<uint32_t>& px, const std::vector<uint8_t>& mask,
                 const std::vector<uint32_t>& second, int w, int lines, const RemasterTrack& art, int q, std::vector<dm::Rgb>& out,
                 bool newCars = false);

// a menu: view (vw x vh) enlarged q times into out; fb: the chipset picture, (fbX, fbY): its pixel at the view's
// top left (one picture line = 2 view rows). Returns the number of thumbnails drawn again.
int composeMenu(const std::vector<dm::Rgb>& view, int vw, int vh, const std::vector<uint32_t>& fb, int fbW, int fbH, int fbX, int fbY,
                int q, std::vector<dm::Rgb>& out,
                const std::vector<uint8_t>* sprites = nullptr);

} // namespace us

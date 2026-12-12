// WideMarks: sharper signs on the remastered tracks.
// The neural upscalers smooth and bend the small lettering of the tracks (COLD COLA, XXXX LAGER, TURBO CHARGE...),
// the people and the stands: it reads as "filtered". After the 50/50 blend, the small objects with strong edges
// of the original picture are taken from a pixel-art upscale (Scale4x = EPX twice, very lightly softened) instead:
// the letters keep the shapes drawn by the artists. Long objects (kerbs, the edges of the track, the white lines)
// stay as the neural blend made them, smooth.
// Nothing here depends on SDL; it runs once, at the first start, after the upscaler.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <vector>

namespace wm {

struct CrispStats { int objects = 0, kept = 0; double share = 0; };   // objects found, small ones redrawn, share of the picture

// original: the track picture (w x h, RGB); upscaled: the 4x blend (4w x 4h, RGB), changed in place
CrispStats crispTrack(const std::vector<uint8_t>& original, int w, int h, std::vector<uint8_t>& upscaled);

} // namespace wm

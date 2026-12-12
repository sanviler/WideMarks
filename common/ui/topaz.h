// WideMarks: the font of the system texts ("topaz.font" 8, asked by the games to AmigaOS).
// With a Kickstart ROM among the player's original files, the first start extracts the real topaz 8 from it
// (dm::kickrom) into <game folder>/topaz8.bin; otherwise our own fallback: the glyphs of font8.h with the strokes
// two hires pixels wide, the weight of topaz.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "formats/kickrom.h"
#include "ui/font8.h"
#include <cstdint>
#include <string>

namespace wm::topaz {

inline dm::kickrom::Font& loaded() { static dm::kickrom::Font f; return f; }
inline bool& haveRom() { static bool b = false; return b; }

// at the start of a game: the font of its first start, if any
inline bool use(const std::string& fileUtf8) { haveRom() = dm::kickrom::load(fileUtf8, loaded()); return haveRom(); }

// row y (0-7) of character ch (0-255), bit 7 = leftmost pixel
inline uint8_t row(int ch, int y) {
    if (ch < 32 || ch > 255) ch = 32;
    if (haveRom()) return loaded().glyph[ch - 32][y];
    const uint8_t g = ch < 128 ? kFont8[ch - 32][y] : kFont8[0][y];
    return uint8_t(g | (g >> 1));
}

// first start: the topaz 8 of a Kickstart ROM in the folder of the player's files (and its subfolders) into
// fileUtf8. maxVersion: the newest Kickstart of the game's generation (34 = 1.3, 40 = 3.1, 0 = any). note: for
// the log and the page of the first start
inline bool install(const std::string& folderUtf8, const std::string& fileUtf8, int maxVersion, std::string& note) {
    dm::kickrom::Font f;
    if (!dm::kickrom::findTopaz8(folderUtf8, maxVersion, f, note)) { note = "WideMarks fallback font (" + note + ")"; return false; }
    if (!dm::kickrom::save(fileUtf8, f)) { note = "WideMarks fallback font (the font could not be written)"; return false; }
    note = "topaz 8 from " + note;
    return true;
}

} // namespace wm::topaz

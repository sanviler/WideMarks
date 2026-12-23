#pragma once
// Kickstart ROM images: the topaz 8 font of graphics.library, read from the player's own ROM file (the font of the
// system texts of the games: menus written with Text() in "topaz.font" 8). Nothing of the ROM is kept but the
// 8 x 8 glyphs; the ROM itself is never copied or shipped.
// Files: plain images of 256 KB (Kickstart 1.x) or 512 KB (2.0 and later), and the encrypted images of Amiga
// Forever / Cloanto ("AMIROMTYPE1" + data XOR rom.key).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/common.h"
#include <string>

namespace dm::kickrom {

struct Font {
    int version = 0, revision = 0;      // of the Kickstart (exec version / revision words of the ROM header)
    uint8_t glyph[224][8] = {};         // characters 32-255, 8 rows, bit 7 = leftmost pixel
};

// a ROM image from a file's bytes (decrypted with key when the file is a Cloanto one; key may be empty)
bool decode(const Bytes& file, const Bytes& key, Bytes& rom, std::string& err);
// topaz 8 from a ROM image
bool topaz8(const Bytes& rom, Font& out, std::string& err);
// the best topaz 8 in a folder and its subfolders: every file of a ROM size is tried (rom.key found in the same
// tree); a ROM file instead of a folder: only that one, with the rom.key next to it. preferred: the highest
// Kickstart not above maxVersion (0 = any). note: what was found, for the log.
bool findTopaz8(const std::string& folderUtf8, int maxVersion, Font& out, std::string& note);

// the extracted font in a small file of the port ("WMTZ", version, revision, 224 x 8 bytes)
bool save(const std::string& pathUtf8, const Font& f);
bool load(const std::string& pathUtf8, Font& f);

} // namespace dm::kickrom

// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/kickrom.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;

namespace dm::kickrom {

namespace {
const char kCloanto[] = "AMIROMTYPE1";
bool romSize(uintmax_t n) { return n == 262144 || n == 524288; }
fs::path P(const std::string& u) { return fs::path(std::u8string(u.begin(), u.end())); }
Bytes slurp(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return Bytes((std::istreambuf_iterator<char>(f)), {});
}
} // namespace

bool decode(const Bytes& file, const Bytes& key, Bytes& rom, std::string& err) {
    const size_t h = sizeof kCloanto - 1;
    if (file.size() >= h && std::memcmp(file.data(), kCloanto, h) == 0) {
        if (key.empty()) { err = "encrypted ROM (Cloanto) without rom.key"; return false; }
        rom.assign(file.begin() + long(h), file.end());
        for (size_t i = 0; i < rom.size(); ++i) rom[i] ^= key[i % key.size()];
    } else rom = file;
    if (!romSize(rom.size())) { err = "not a Kickstart ROM size"; return false; }
    // reset vector word: $1111 (256 KB) / $1114 (512 KB); the byte-swapped images of some dumps are not accepted
    if (rom[0] != 0x11 || (rom[1] & 0xF0) != 0x10) { err = "no Kickstart header"; return false; }
    return true;
}

bool topaz8(const Bytes& rom, Font& out, std::string& err) {
    if (!romSize(rom.size())) { err = "not a Kickstart ROM size"; return false; }
    const uint32_t base = uint32_t(0x1000000 - rom.size());
    auto at = [&](uint32_t addr) -> const uint8_t* {
        return (addr >= base && addr - base + 4 <= rom.size()) ? &rom[addr - base] : nullptr;
    };
    static const char name[] = "topaz.font";
    const auto* first = rom.data();
    const auto* end = rom.data() + rom.size();
    for (const uint8_t* s = first; (s = std::search(s, end, name, name + sizeof name)) != end; ++s) {
        const uint32_t sa = base + uint32_t(s - first);
        // TextFont: Message (ln_Name at +10, ln_Type +8 = NT_FONT 12), tf_YSize +20, tf_XSize +24, tf_LoChar +32,
        // tf_HiChar +33, tf_CharData +34, tf_Modulo +38, tf_CharLoc +40
        for (uint32_t o = 0; o + 44 <= rom.size(); o += 2) {
            const uint8_t* tf = &rom[o];
            // (ln_Type is not NT_FONT in the ROM image: graphics.library sets it when it adds the font; Kickstart 3.1
            // 40.68 has 128 there. Checked on a real ROM 2026-11-29: the sizes are enough to tell topaz 8 from 9.)
            if (be32(tf + 10) != sa || be16(tf + 20) != 8 || be16(tf + 24) != 8) continue;
            const int lo = tf[32], hi = tf[33];
            const uint32_t data = be32(tf + 34), loc = be32(tf + 40);
            const int modulo = be16(tf + 38);
            if (lo > 32 || hi < 126 || !at(data) || !at(loc) || modulo <= 0) continue;
            if (data - base + uint32_t(modulo) * 8 > rom.size() || loc - base + uint32_t(hi - lo + 2) * 4 > rom.size()) continue;
            Font f;
            f.version = be16(&rom[12]); f.revision = be16(&rom[14]);
            for (int ch = 32; ch < 256; ++ch) {
                int idx = ch - lo;
                if (ch < lo || ch > hi) idx = hi - lo + 1;                          // the default glyph
                const uint8_t* l = &rom[loc - base + uint32_t(idx) * 4];
                const int off = be16(l), w = std::min<int>(8, be16(l + 2));
                for (int y = 0; y < 8; ++y) {
                    uint8_t row = 0;
                    for (int x = 0; x < w; ++x) {
                        const int bit = off + x;
                        if (rom[data - base + uint32_t(y * modulo + (bit >> 3))] & (0x80 >> (bit & 7))) row |= uint8_t(0x80 >> x);
                    }
                    f.glyph[ch - 32][y] = row;
                }
            }
            // a real font has an "A"
            bool any = false;
            for (int y = 0; y < 8; ++y) any |= f.glyph['A' - 32][y] != 0;
            if (!any) continue;
            out = f;
            return true;
        }
    }
    err = "topaz 8 not found in the ROM";
    return false;
}

bool findTopaz8(const std::string& folderUtf8, int maxVersion, Font& out, std::string& note) {
    std::error_code ec;
    const fs::path root = P(folderUtf8);
    const bool one = fs::is_regular_file(root, ec);
    if (!one && !fs::is_directory(root, ec)) { note = "no folder"; return false; }
    std::vector<fs::path> roms;
    Bytes key;
    if (one) {
        const uintmax_t n = fs::file_size(root, ec);
        if (romSize(n) || romSize(n - (sizeof kCloanto - 1))) { roms.push_back(root); key = slurp(root.parent_path() / "rom.key"); }
    }
    for (auto it = one ? fs::recursive_directory_iterator() : fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (it.depth() > 4) { it.disable_recursion_pending(); continue; }
        if (!it->is_regular_file(ec)) continue;
        const uintmax_t n = it->file_size(ec);
        std::string fn = it->path().filename().string();
        std::transform(fn.begin(), fn.end(), fn.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (fn == "rom.key" && key.empty()) key = slurp(it->path());
        else if (romSize(n) || romSize(n - (sizeof kCloanto - 1))) roms.push_back(it->path());
    }
    bool found = false;
    int bestScore = -1;
    note = roms.empty() ? "no Kickstart ROM" : "no topaz 8 in the Kickstart ROMs found";
    for (const auto& p : roms) {
        std::string e;
        Bytes rom;
        Font f;
        if (!decode(slurp(p), key, rom, e) || !topaz8(rom, f, e)) continue;
        // a Kickstart of the game's own generation first (not above maxVersion), the newest of them
        const int score = ((maxVersion == 0 || f.version <= maxVersion) ? 100000 : 0) + f.version * 100 + std::min(99, f.revision / 10);
        if (score <= bestScore) continue;
        bestScore = score;
        out = f; found = true;
        const auto u = p.filename().u8string();
        note = "Kickstart " + std::to_string(f.version) + "." + std::to_string(f.revision) + " (" + std::string(u.begin(), u.end()) + ")";
    }
    return found;
}

bool save(const std::string& pathUtf8, const Font& f) {
    std::ofstream o(P(pathUtf8), std::ios::binary);
    if (!o) return false;
    const uint8_t h[8] = {'W', 'M', 'T', 'Z', uint8_t(f.version >> 8), uint8_t(f.version), uint8_t(f.revision >> 8), uint8_t(f.revision)};
    o.write(reinterpret_cast<const char*>(h), 8);
    o.write(reinterpret_cast<const char*>(f.glyph), sizeof f.glyph);
    return bool(o);
}

bool load(const std::string& pathUtf8, Font& f) {
    const Bytes b = slurp(P(pathUtf8));
    if (b.size() != 8 + sizeof f.glyph || std::memcmp(b.data(), "WMTZ", 4) != 0) return false;
    f.version = be16(&b[4]); f.revision = be16(&b[6]);
    std::memcpy(f.glyph, &b[8], sizeof f.glyph);
    return true;
}

} // namespace dm::kickrom

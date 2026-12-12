// SkidMarks Recomp: track pictures from the player's files (see trackart.h).
// The track files (TR0 and TR1, MAP0-5) are Crunch-Mania files of 281,240 bytes, in the format shared with
// Super Skidmarks (build/trackpool.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "sk/trackart.h"
#include "build/trackpool.h"
#include "formats/crm.h"
#include "sk/files.h"
#include "ui/launcher_art.h"
#include <mutex>

namespace sk {

std::string legacyTrackPictureName(int set, int track) { return "set" + std::to_string(set + 1) + "_track" + std::to_string(track + 1) + ".png"; }

bool trackFile(int set, int track, std::vector<uint8_t>& raw, std::string& err) {
    const std::string path = "tr" + std::to_string(set) + "/map" + std::to_string(track);
    std::vector<uint8_t> packed;
    if (!Files::instance().read(path, packed)) { err = path + ": not found"; return false; }
    try {
        if (dm::crm::isPacked(packed.data(), packed.size())) { const auto u = dm::crm::unpack(packed.data(), packed.size()); raw.assign(u.begin(), u.end()); }
        else raw = std::move(packed);
    } catch (const std::exception& e) { err = path + ": " + e.what(); return false; }
    if (!wm::isTrackFile(raw)) { err = path + ": unexpected size"; return false; }
    return true;
}

std::string trackPictureName(int set, int track) {
    // the keys of the 12 tracks, worked out once (the files are unpacked: a few milliseconds each)
    static std::string keys[kTrackSets * kTracksPerSet];
    static std::mutex mu;
    std::lock_guard<std::mutex> lock(mu);
    std::string& k = keys[set * kTracksPerSet + track];
    if (k.empty()) {
        std::vector<uint8_t> raw;
        std::string err;
        if (!trackFile(set, track, raw, err)) return {};
        k = wm::trackKey(raw) + ".png";
    }
    return k;
}

bool trackPicture(int set, int track, std::vector<uint8_t>& rgb, std::string& err) {
    std::vector<uint8_t> raw;
    if (!trackFile(set, track, raw, err)) return false;
    wm::trackRgb(raw, rgb);
    return true;
}

// The button of the launcher: the snowy track 6 of the first set (remastered when the pool has it), darker towards
// the bottom, and the SKIDMARKS logo of the game (gfx/SkidBrush2.iff, its background left out) along the bottom.
bool makeLauncherPicture(const std::string& appDir, std::string& err) {
    namespace art = wm::art;
    std::vector<uint8_t> raw, file;
    art::Pic pic, logo;
    if (!trackFile(0, 5, raw, err) || !art::trackSquare(appDir, raw, 0.45, pic, err)) return false;
    if (!Files::instance().read("gfx/SkidBrush2.iff", file)) { err = "gfx/SkidBrush2.iff: not found"; return false; }
    if (!art::fromIlbm(file, -2, logo, err)) return false;
    const int S = art::kTile, lw = S - 20, lh = logo.h * lw / logo.w;
    logo = art::resample(logo, lw, lh);
    art::shade(pic, 0, S - 1, 0.2, 0.2);
    art::shade(pic, S - lh - 56, S - 1, 0.0, 0.6);
    art::over(pic, logo, 10, S - lh - 20);
    if (!art::savePng(art::tileFile(wm::pathOf(appDir), "skidmarks"), pic)) { err = "launcher.png could not be written"; return false; }
    return true;
}

} // namespace sk

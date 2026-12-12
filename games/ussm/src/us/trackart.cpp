// Ultimate SuperSkidMarks Recomp: the tracks in the player's files (see trackart.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "us/trackart.h"
#include "build/trackpool.h"
#include "formats/crm.h"
#include "us/files.h"
#include "ui/launcher_art.h"

namespace us {

bool trackFile(int n, std::vector<uint8_t>& raw, std::string& err) {
    if (n < 0 || n >= kTracks) { err = "no track " + std::to_string(n); return false; }
    const std::string path = "track/track" + std::to_string(n / kTracksPerFile + 1);
    std::vector<uint8_t> all;
    if (!Files::instance().read(path, all)) { err = path + ": not found"; return false; }
    const int t = n % kTracksPerFile;
    auto be32 = [&](size_t a) { return uint32_t(all[a]) << 24 | uint32_t(all[a + 1]) << 16 | uint32_t(all[a + 2]) << 8 | all[a + 3]; };
    if (all.size() < 28) { err = path + ": too short"; return false; }
    const uint32_t a = be32(size_t(t) * 4), b = be32(size_t(t) * 4 + 4);
    if (a < 28 || b <= a || b > all.size()) { err = path + ": unexpected table of the tracks"; return false; }
    try {
        if (!dm::crm::isPacked(all.data() + a, b - a)) { err = path + ": track " + std::to_string(t + 1) + " is not packed"; return false; }
        const auto u = dm::crm::unpack(all.data() + a, b - a);
        raw.assign(u.begin(), u.end());
    } catch (const std::exception& e) { err = path + ": track " + std::to_string(t + 1) + ": " + e.what(); return false; }
    if (!wm::isTrackFile(raw)) { err = path + ": track " + std::to_string(t + 1) + ": unexpected size"; return false; }
    return true;
}

// The button of the launcher: the first track of the fourth page (a Super Skidmarks track: stadium and city,
// remastered when the pool has it) and, along the bottom, the picture of the menu of the game (Gfx/skidtoon.IFF:
// the "Super Skidmarks +" title and four cars).
bool makeLauncherPicture(const std::string& appDir, std::string& err) {
    namespace art = wm::art;
    std::vector<uint8_t> raw, file;
    art::Pic pic, photo;
    if (!trackFile(18, raw, err) || !art::trackSquare(appDir, raw, 0.5, pic, err)) return false;
    if (!Files::instance().read("gfx/skidtoon.iff", file)) { err = "Gfx/skidtoon.IFF: not found"; return false; }
    if (!art::fromIlbm(file, -1, photo, err)) return false;
    const int S = art::kTile;
    photo = art::crop(photo, 0, 0, std::min(photo.w, 608), std::min(photo.h, 185));      // the picture without its black margins
    const int sh = photo.h * S / photo.w + 2;
    photo = art::resample(photo, S, sh);
    art::shade(pic, 0, S - 1, 0.15, 0.15);
    art::shade(pic, S - sh - 16, S - sh, 0.0, 0.7);
    art::over(pic, photo, 0, S - sh);
    for (int x = 0; x < S; ++x) for (int k = 0; k < 3; ++k) pic.rgb[(size_t(S - sh - 1) * S + x) * 3 + k] = 0;
    if (!art::savePng(art::tileFile(wm::pathOf(appDir), "ussm"), pic)) { err = "launcher.png could not be written"; return false; }
    return true;
}

} // namespace us

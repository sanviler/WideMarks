// Ultimate SuperSkidMarks Recomp: the tracks in the player's files, the input of the remastered tracks.
// track/TRACK1 .. TRACK4: 7 longwords (offsets of the 6 tracks and the end), then at 28 the "header" of the track
// selection page (20,622 bytes, as HEAD of the Skidmarks disks), then 6 Crunch-Mania files of 281,240 bytes when
// unpacked, in the format of Skidmarks (build/trackpool.h). TRACK1 and TRACK2 are the 12 tracks of Skidmarks byte
// for byte ("CrM!", normal mode), TRACK3 and TRACK4 the 12 of Super Skidmarks ("CrM2", LZH mode).
// Pages of the track selection: page p (1-4) = TRACKp, SELECT #i = track i of the file.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace us {

// the picture of the Ultimate Super Skidmarks button of the launcher (ui/launcher_art.h)
bool makeLauncherPicture(const std::string& appDir, std::string& err);

constexpr int kTrackFiles = 4, kTracksPerFile = 6, kTracks = kTrackFiles * kTracksPerFile;

// track n (0-23: page n / 6, SELECT #(n % 6 + 1)) unpacked
bool trackFile(int n, std::vector<uint8_t>& raw, std::string& err);

} // namespace us

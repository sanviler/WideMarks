// SkidMarks Recomp: the pictures of the tracks, read from the player's files (TR0 and TR1, MAP0-5): the input of the
// remastered tracks that the first start prepares with the upscaler shipped with the game.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace sk {

// the picture of the Skidmarks button of the launcher (ui/launcher_art.h): its logo over a track of the game
bool makeLauncherPicture(const std::string& appDir, std::string& err);

constexpr int kTrackSets = 2, kTracksPerSet = 6;
constexpr int kTrackPicW = 1024, kTrackPicH = 516;
// set 0-1 (the two track disks), track 0-5 -> the unpacked track file (build/trackpool.h)
bool trackFile(int set, int track, std::vector<uint8_t>& raw, std::string& err);
// set 0-1 (the two track disks), track 0-5 -> RGB, kTrackPicW x kTrackPicH
bool trackPicture(int set, int track, std::vector<uint8_t>& rgb, std::string& err);
// file name of a remastered track picture in the pool shared with Ultimate Super Skidmarks (build/trackpool.h):
// "<key>.png", the key made from the content of the track (empty if the track file cannot be read)
std::string trackPictureName(int set, int track);
// the name used before the shared pool (SkidMarks Recomp up to 0.8.6, Gripmarks): "set1_track1.png" ... (1-based)
std::string legacyTrackPictureName(int set, int track);

} // namespace sk

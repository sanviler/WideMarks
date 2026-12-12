// WideMarks: the remastered tracks, shared by the two games.
// Skidmarks and (Ultimate) Super Skidmarks keep their tracks in the same format (an unpacked track file of 281,240
// bytes: $0000 heights, $2000 second grid, $4000 header and path of the computer cars, $4238 16 colours (3 words,
// high byte = 8-bit value), $4298 4 bitplanes of 1024 x 516 pixels one after the other, 128 bytes per row), and
// Ultimate Super Skidmarks carries the 12 tracks of Skidmarks byte for byte (track/TRACK1 and TRACK2 = TR0 and TR1).
// So the pictures enlarged at the first start go to one pool for both games, named by their content:
//   <app>/games/shared/tracks/<key>.png   (4 x 1024 x 516, RGB)
//   key = "v<pipeline>_" + 16 hex digits of the FNV-1a 64 of the colours and the bitplanes of the track
// The game prepared first makes a picture, the other finds it there: no check of which game was prepared, a track
// is made once. A new way of making them (another pipeline version) gives new names: they are made again.
// Nothing of the games is distributed: the pool is made on the player's computer from his files.
// Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "build/toolchain.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace wm {

constexpr int kTrackW = 1024, kTrackH = 516;
constexpr size_t kTrackPalAt = 0x4238, kTrackBmpAt = 0x4298, kTrackStride = 128;
constexpr size_t kTrackPlane = kTrackStride * kTrackH;
constexpr size_t kTrackFileSize = kTrackBmpAt + 4 * kTrackPlane;
// bump when the pictures are made in another way (upscaler, models, blend, trackcrisp): they are made again.
// Version 1: the pipeline of SkidMarks Recomp (Gripmarks 0.7.x): realesr-animevideov3 + realesrgan-x4plus 50/50,
// then trackcrisp.
constexpr const char* kTrackPoolVersion = "1";

bool isTrackFile(const std::vector<uint8_t>& raw);
// the colour index of every pixel (kTrackW x kTrackH) and the 16 colours of the file
void trackIndices(const std::vector<uint8_t>& raw, std::vector<uint8_t>& idx, uint8_t pal[16][3]);
// the picture as RGB (kTrackW x kTrackH x 3)
void trackRgb(const std::vector<uint8_t>& raw, std::vector<uint8_t>& rgb);
std::string trackKey(const std::vector<uint8_t>& raw);

// a track to enlarge: its key and its unpacked file
struct PoolTrack { std::string key; std::vector<uint8_t> raw; };

std::string trackPoolDir(const std::string& appDir);                  // <app>/games/shared/tracks
std::string trackPoolFile(const std::string& poolDir, const std::string& key);
bool trackInPool(const std::string& poolDir, const std::string& key);


// The check before the remastered tracks are made (roadmap 10, 2026-12-08/12): the upscaler enlarges two pieces of
// a real track (64 x 64 and 256 x 256) with both models, under a watchdog. From the four times: the graphics card it
// used (its name from the upscaler's messages; a software Vulkan device = not suited), the time of one track and the
// estimate for all the tracks still missing from the pool.
//   AllThere    every track is already in the pool: nothing to do, nothing to ask
//   Ok          estimate up to kTrackSlowSeconds: made without asking
//   Slow        longer: the player chooses PREPARE (with the estimate) or SKIP
//   Unsuited    no graphics card for it (no Vulkan, software Vulkan, the piece did not come back in time, or an
//               estimate over kTrackUnsuitedSeconds): only SKIP
//   NoUpscaler  tools/realesrgan is missing
// Without the remastered tracks SUPER HI-RES is not offered in either game (decision of the user, 2026-12-12: only
// when every track was made).
constexpr double kTrackSlowSeconds = 10 * 60;            // decision of the user (2026-12-12)
constexpr double kTrackUnsuitedSeconds = 4 * 60 * 60;
struct UpscaleProbe {
    enum class Verdict { AllThere, Ok, Slow, Unsuited, NoUpscaler };
    Verdict verdict = Verdict::NoUpscaler;
    std::string gpu;                 // as the upscaler names it ("" if unknown)
    int todo = 0;                    // tracks to make
    double modelSeconds[2] = {0, 0}; // one track with each model (start of the program included)
    double estimate = 0;             // all the tracks to make, seconds
    std::string note;                // why (for the log and the requester)
};
UpscaleProbe probeUpscaler(const std::string& appDir, const std::string& poolDir, const std::vector<PoolTrack>& tracks,
                           const std::string& workDir, const std::string& upscalerLog, const std::function<void(const std::string&)>& log);
const char* verdictName(UpscaleProbe::Verdict v);        // for the log and install.ini
// "about 25 minutes", "about 1 hour 10 minutes"
std::string aboutTime(double seconds);
// the text of the question for the player (Slow / Unsuited)
std::string probeQuestion(const UpscaleProbe& p);

// The decision taken at the start of a build, the same in both games: the check, then (Slow) the question to the
// player, or (Unsuited) the message. ask: shows the question and returns true for PREPARE (called with Slow) or only
// tells why the tracks are left out (Unsuited, the answer is not used); without ask (wmbuild) a slow card prepares.
// make: the tracks are made by the build; otherwise state = what install.ini records ("missing": no upscaler,
// "skipped": left out by the player, "unsuited": no graphics card for it).
using TrackQuestion = std::function<bool(const UpscaleProbe&)>;
struct TrackPlan { bool make = false; std::string state; UpscaleProbe probe; };
TrackPlan planTracks(const std::string& appDir, const std::string& poolDir, const std::vector<PoolTrack>& tracks,
                     const std::string& workDir, const std::string& upscalerLog, const TrackQuestion& ask,
                     const Progress& progress, double at, const std::function<void(const std::string&)>& log);
// install.ini of a game (games/<id>): the remastered tracks are asked again (OPTIONS of the launcher) -> the next
// start of the game prepares them ("tracks=retry"); false if the game was not prepared yet
bool requestTracks(const std::string& gameDir);
// the "tracks" line of install.ini of a game ("" when the game was not prepared yet)
std::string tracksStateOf(const std::string& gameDir);

// Makes the pictures of the tracks that are not in the pool yet, with the upscaler shipped with WideMarks
// (tools/realesrgan): two models, a 50/50 blend, the small signs kept sharp (trackcrisp.h). One track at a time,
// each picture in the pool as soon as it is ready (an interrupted first start keeps the tracks made), each run of the
// upscaler under a watchdog (probe: its times; without one, generous limits): a run that does not end in time is
// stopped and tried again with small tiles, a second failure ends the work. workDir: a folder for the intermediate
// pictures (removed at the end); upscalerLog: the messages of the upscaler (kept only on failure). made: how many
// were made. False with note "the upscaler is not in tools/realesrgan" when there is none, or the reason of a
// failure. Tracks already in the pool cost nothing (no upscaler needed if all are there).
bool fillTrackPool(const std::string& appDir, const std::string& poolDir, const std::vector<PoolTrack>& tracks,
                   const std::string& workDir, const std::string& upscalerLog, const Progress& progress, double from, double to,
                   const std::function<void(const std::string&)>& log, int& made, std::string& note,
                   const UpscaleProbe* probe = nullptr);

} // namespace wm

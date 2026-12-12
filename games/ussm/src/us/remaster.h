// Ultimate SuperSkidMarks Recomp: the remastered tracks (SUPER HI-RES races, thumbnails and pong of the menus).
// The 24 tracks enlarged 4x at the first start on the player's computer, in the pool shared with SkidMarks Recomp
// (build/trackpool.h: the 12 tracks of Skidmarks are made once for both games). Never distributed.
//   - race: the track the game has in memory is recognised by its bitplanes (the game paints skid marks and the
//     texts of the scoreboards on it: a share of sampled bytes is enough) and its picture read in the background;
//     us/hires.h draws it at the resolution of the screen, the pixels the game changed (marks, texts) laid over it
//   - track selection: the six thumbnails of the page are recognised (each against the four tracks that can be in
//     its column) and drawn again from the remastered pictures (512 x 258, made once and kept in the pool). The 24
//     thumbnails are read with the index, in parallel, when the game starts: ready long before the first track
//     selection (0.5.0)
// Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "amiga/machine.h"
#include <cstdint>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace us {

struct RemasterTrack {
    int n = -1;                              // 0-23 (page n / 6, SELECT #(n % 6 + 1))
    uint64_t serial = 0;                     // unique per picture read
    int w = 0, h = 0;                        // 4 x 1024 x 516
    std::vector<uint32_t> px;                // 0x00RRGGBB
    int hw = 0, hh = 0;                      // 2 x 1024 x 516 (the 4x picture averaged 2 x 2: smaller scales)
    std::vector<uint32_t> half;
    const uint8_t* planes = nullptr;         // the 4 bitplanes of the file (owned by the index)
    uint8_t pal[16][3] = {};                 // its colours
};

struct RemasterThumb { int w = 0, h = 0; std::vector<uint32_t> px; };

// the thumbnails of the selection page in the chipset picture: SELECT #1 at x 132 (hires pixels of the picture),
// the next ones every 101 pixels; 97 pixels across, lines 65-92 (28 lines)
constexpr int kThumbX = 132, kThumbStep = 101, kThumbW = 97, kThumbY = 65, kThumbH = 28;
constexpr int kThumbBigW = 512, kThumbBigH = 258;

class Remaster {
public:
    static Remaster& instance();
    // the pool (build/trackpool.h): the 24 track files are read in the background (keys, bitplanes, thumbnails)
    void setPool(const std::string& dir);
    const std::string& pool() const { return pool_; }
    bool indexed();                          // the track files have been read
    int inPool();                            // tracks with a picture in the pool (0 before indexed)
    // the track (0-23) whose bitplanes are in the game's memory at bmp, -1 if none (or before the index is read)
    int recognise(const amiga::Machine& m, uint32_t bmp);
    // the picture of the track in the game's memory (bitmap at bmp); nullptr while it is read, or none
    const RemasterTrack* track(const amiga::Machine& m, uint32_t bmp);
    // the last remastered track read (kept after the race: the pong of the menus shows a piece of it)
    const RemasterTrack* last() const { return track_ ? track_.get() : nullptr; }
    bool pending() const { return job_.valid(); }
    // the thumbnail of track n (nullptr while it is read, or none)
    const RemasterThumb* thumb(int n);
    // the track (0-23) shown by the thumbnail of column col (0-5) of the selection page: rgb = kThumbW x kThumbH
    // (0x00RRGGBB) taken from the chipset picture; -1 if it is none of them (another page, not drawn yet)
    int matchThumb(const uint32_t* rgb, int col);
    std::string status();
    // developer tests (usrun): pictures of the pool made by enlarging the original tracks 4x (no upscaler)
    int writeTestPool();

    // for the first start: makes the thumbnail of a picture of the pool if it is not there (true if there)
    static bool makeThumb(const std::string& pool, const std::string& key, std::string& err);

private:
    struct Entry {
        std::string key;
        bool inPool = false;
        std::vector<uint8_t> planes;         // 4 x 128 x 516
        uint8_t pal[16][3] = {};
        std::vector<int16_t> small;          // kThumbW x kThumbH x 3: the original, averaged (matching)
        std::shared_ptr<RemasterThumb> thumb;   // read with the index (0.5.0: no thumbnail waits for its file)
    };
    std::string pool_;
    std::future<std::shared_ptr<std::vector<Entry>>> indexJob_;
    std::shared_ptr<std::vector<Entry>> index_;
    std::vector<uint32_t> samples_;          // byte offsets compared to recognise the track in memory
    int current_ = -1;                       // the track recognised in memory
    std::shared_ptr<RemasterTrack> track_;
    std::future<std::shared_ptr<RemasterTrack>> job_;
    int jobFor_ = -1;
    bool failed_[24] = {};
    std::map<int, std::shared_ptr<RemasterThumb>> thumbs_;
    std::future<std::shared_ptr<RemasterThumb>> thumbJob_;
    int thumbFor_ = -1;
    bool thumbFailed_[24] = {};
};

} // namespace us

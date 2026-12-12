// SkidMarks Recomp: the 4x tracks of SUPER HI-RES: the pictures enlarged 4x at the first start (the shared pool of
// WideMarks, made on the player's computer from his files, never distributed); pixels the game changes during a race
// (skid marks, animations) keep coming from the live bitplanes. Read in the background when a race starts. (The car
// models of SUPER HI-RES: sk/carmodels.h.) Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "amiga/machine.h"
#include "formats/palette.h"
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <vector>

namespace sk {

struct RemasterTrack {
    int set = 0, track = 0;
    uint64_t serial = 0;                     // unique per picture read (a new one may reuse the address of the last)
    int w = 0, h = 0;                        // 4 x 1024 x 516
    std::vector<uint32_t> px;                // 0x00RRGGBB
    std::vector<uint8_t> idx;                // the original picture, colour index of every pixel (1024 x 516)
    uint8_t pal[16][3] = {};                 // its colours, as in the file
};

class Remaster {
public:
    static Remaster& instance();
    // the remastered tracks (the shared pool; may be missing)
    void setFolder(const std::string& tracksDir);
    bool tracksAvailable() const { return tracksOnDisk_; }

    // the remastered picture of the track in memory at trackBase (nullptr while it is being read, or if there is none)
    const RemasterTrack* track(const amiga::Machine& m, uint32_t trackBase);
    const std::string& tracksDir() const { return tracksDir_; }
    std::string status() const;              // a line for the technical overlay

private:
    std::string tracksDir_;
    bool tracksOnDisk_ = false;
    // track
    uint32_t trackBase_ = 0;
    uint64_t trackSig_ = 0;
    std::future<std::shared_ptr<RemasterTrack>> trackJob_;
    std::shared_ptr<RemasterTrack> track_;
    bool trackTried_ = false;
};

} // namespace sk

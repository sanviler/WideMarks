// WideMarks: the player's CD images, read by the first start of a game (no files of the game in the program).
// Images: CHD (MAME CD, v5, through libchdr: common/ext/libchdr), ISO (2048 or 2352 bytes a sector) and BIN/CUE
// (the first data track). The data track is read as ISO 9660 (the file system of the Amiga CD32 discs: plain
// ISO 9660, names in mixed case, ";1" versions dropped); audio tracks are listed and can be read as 16-bit stereo.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace wm::disc {

struct Track {
    int number = 0;
    bool audio = false;
    int frames = 0;                                  // sectors of the track (without the pregap)
};

// a file or folder of the data track
struct Entry {
    std::string path;                                // "Folder/Sub/File", as spelled on the disc, '/' separated
    uint32_t lba = 0, size = 0;                      // first sector (of the track) and size in bytes
    bool folder = false;
};

class Image {
public:
    Image();
    ~Image();
    Image(const Image&) = delete;
    Image& operator=(const Image&) = delete;
    // path: .chd, .iso, .cue (with its .bin files) or a .bin alone (2352 bytes a sector); err: why not
    bool open(const std::string& path, std::string& err);
    const std::vector<Track>& tracks() const;
    // the 2048 bytes of user data of sector lba of the first data track
    bool readData(uint32_t lba, uint8_t* out) const;
    // the files of the data track (ISO 9660), folders first in each folder
    bool list(std::vector<Entry>& out, std::string& err) const;
    bool readFile(const Entry& e, std::vector<uint8_t>& out) const;
    // an audio track as 16-bit little-endian stereo samples at 44100 Hz (frames * 2352 bytes)
    bool readAudio(int trackNumber, std::vector<uint8_t>& out) const;
    struct Impl;
private:
    std::unique_ptr<Impl> p_;
};

// "foo.chd" -> true for the extensions this reader opens
bool isImageName(const std::string& fileName);
// the images in a folder (and one level of sub-folders), CUE before the BIN files it names (those left out)
std::vector<std::string> findImages(const std::string& folder);

} // namespace wm::disc

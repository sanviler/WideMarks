// Ultimate SuperSkidMarks Recomp: the original game files (the SuperSkidmarks+ folder of the CD).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace us {

class Files {
public:
    static Files& instance();
    // folder: the folder of Super Skidmarks+ (program "skid2cd" with Gfx/, Sfx/, Vehicles/, track/), as on the CD or
    // in the WHDLoad install (data), or a folder with a CD image of the game (CHD of the CD32 disc, ISO, BIN/CUE: the
    // SuperSkidmarks+ folder is read from it). msg: what was found or is missing.
    bool locate(const std::vector<std::string>& folders, std::string& msg);
    bool ready() const { return ready_; }
    // Amiga path, case-insensitive, an optional "volume:" prefix is ignored
    bool read(const std::string& amigaPath, std::vector<uint8_t>& out) const;
    bool exists(const std::string& amigaPath) const;
    // files written by the game (MODE_NEWFILE): kept only in memory, like a RAM disk, until the game closes (or the
    // machine boots again); never written to disk. read() gives them first, then the player's files: nothing saved
    // ever replaces the original game data (in a network game every player must start from the same files).
    bool write(const std::string& amigaPath, const std::vector<uint8_t>& data);
    void forgetWritten();
    std::vector<std::string> list(const std::string& amigaDir) const;     // names in a directory (lower case)
    // entries of a directory as spelled in the player's files, sorted; sub-folders end with '/'
    std::vector<std::string> entries(const std::string& amigaDir) const;
    // writes every file found (normalised names) into a folder: the copy of the player's files made by the first
    // start, from which the game runs (and rebuilds after an update) without the original disks or install
    bool exportAll(const std::string& folder, std::string& err) const;
    // SHA-256 of a file (empty if missing)
    std::string sha256(const std::string& amigaPath) const;
    static std::string key(const std::string& amigaPath);                 // normalised name
private:
    std::map<std::string, std::vector<uint8_t>> files_;                   // key -> content
    std::map<std::string, std::string> names_;                            // key -> path as spelled in the files
    std::map<std::string, std::vector<uint8_t>> written_;                 // key -> content written by the game
    mutable std::mutex writtenLock_;                                      // the game thread writes, others may read
    bool ready_ = false;
    bool addFolder(const std::string& folder);
    bool addImage(const std::string& path, std::string& why);   // CHD / ISO / BIN-CUE (common/disc)
};

} // namespace us

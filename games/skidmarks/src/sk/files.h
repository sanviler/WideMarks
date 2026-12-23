// SkidMarks Recomp: the original game files (WHDLoad "data" folder layout, or the five ADF disk images).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace sk {

class Files {
public:
    static Files& instance();
    // folder: a folder with the program "SkidMarks" and gfx/, vehicles/, AGA/, TR0/, TR1/ (WHDLoad install),
    // or a folder with the ADF images (program disk, car disks, track disks). msg: what was found or is missing.
    bool locate(const std::vector<std::string>& folders, std::string& msg);
    // the disk images of the player given one by one, in any order (widemarks --prepare). bad: the first one that is
    // not a disk of the game or repeats another one (-1: none), msg: why
    bool locateDisks(const std::vector<std::string>& images, int& bad, std::string& msg);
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
    // writes every file found (normalised names) into a folder: the copy of the player's files made by the first
    // start, from which the game runs (and rebuilds after an update) without the original disks or install
    bool exportAll(const std::string& folder, std::string& err) const;
    // SHA-256 of a file (empty if missing)
    std::string sha256(const std::string& amigaPath) const;
    static std::string key(const std::string& amigaPath);                 // normalised name
private:
    std::map<std::string, std::vector<uint8_t>> files_;                   // key -> content
    std::map<std::string, std::vector<uint8_t>> written_;                 // key -> content written by the game
    mutable std::mutex writtenLock_;                                      // the game thread writes, others may read
    bool ready_ = false;
    bool addFolder(const std::string& folder);
    bool addAdfs(const std::string& folder);
    // added: files of this disk that the disks before it did not have. False: not a disk of the game
    bool addAdf(const std::filesystem::path& image, bool& program, int& added);
    bool disksComplete(std::string& missing) const;
};

} // namespace sk

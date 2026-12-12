// WideMarks: the settings kept between runs, widemarks.ini next to the executable. One file for the application,
// a [section] for WideMarks and one for each game:
//   [widemarks]
//   ...
//   [skidmarks]
//   players=2
// Each process reads and writes only its own section: saving reads the file again and replaces that section,
// so the launcher and a game never overwrite each other's settings. Lines before any [section] belong to no one
// and are kept. Unknown or malformed lines are ignored.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <map>
#include <string>

namespace wm {

class Settings {
public:
    // reads the section of a file; false if the file or the section is not there (the settings are then empty)
    bool load(const std::string& path, const std::string& section);
    // key=value lines of an older settings file without sections (gripmarks.ini of Gripmarks), for a first start
    bool importFlat(const std::string& path);
    bool save() const;                    // into the file and section given to load()
    bool empty() const { return values_.empty(); }
    std::string get(const std::string& key, const std::string& def = {}) const;
    void set(const std::string& key, const std::string& value) { values_[key] = value; }

private:
    std::string path_, section_;
    std::map<std::string, std::string> values_;
};

} // namespace wm

// WideMarks: settings in sections (see settings.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "os/settings.h"
#include "build/toolchain.h"
#include <fstream>
#include <sstream>
#include <vector>

namespace wm {

namespace {
std::string trim(const std::string& s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    const auto b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
bool header(const std::string& line, std::string& name) {
    if (line.size() < 3 || line.front() != '[' || line.back() != ']') return false;
    name = trim(line.substr(1, line.size() - 2));
    return true;
}
void readLines(const std::string& path, std::vector<std::string>& lines) {
    std::ifstream in(pathOf(path));
    for (std::string l; std::getline(in, l);) lines.push_back(trim(l));
}
} // namespace

bool Settings::load(const std::string& path, const std::string& section) {
    path_ = path;
    section_ = section;
    values_.clear();
    std::vector<std::string> lines;
    readLines(path, lines);
    bool inside = false, found = false;
    for (const std::string& line : lines) {
        std::string name;
        if (header(line, name)) { inside = name == section; found = found || inside; continue; }
        if (!inside || line.empty() || line[0] == '#' || line[0] == ';') continue;
        const auto eq = line.find('=');
        if (eq != std::string::npos) values_[trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
    }
    return found;
}

bool Settings::importFlat(const std::string& path) {
    std::vector<std::string> lines;
    readLines(path, lines);
    bool any = false;
    for (const std::string& line : lines) {
        if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        values_[trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
        any = true;
    }
    return any;
}

bool Settings::save() const {
    if (path_.empty()) return false;
    // the other sections as they are in the file now (another process may have changed them)
    std::vector<std::string> lines, kept;
    readLines(path_, lines);
    bool inside = false;
    for (const std::string& line : lines) {
        std::string name;
        if (header(line, name)) inside = name == section_;
        if (!inside) kept.push_back(line);
    }
    while (!kept.empty() && kept.back().empty()) kept.pop_back();
    std::ostringstream o;
    if (kept.empty()) o << "# WideMarks settings (rewritten by the program): a section for WideMarks and one for each game\n";
    for (const std::string& l : kept) o << l << '\n';
    if (!kept.empty()) o << '\n';
    o << '[' << section_ << "]\n";
    for (const auto& [k, v] : values_) o << k << '=' << v << '\n';
    return writeFile(pathOf(path_), o.str());
}

std::string Settings::get(const std::string& key, const std::string& def) const {
    auto it = values_.find(key);
    return it != values_.end() ? it->second : def;
}

} // namespace wm

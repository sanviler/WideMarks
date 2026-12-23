// SPDX-License-Identifier: GPL-3.0-or-later
#include "us/files.h"
#include "build/toolchain.h"
#include "disc/disc.h"
#include "formats/common.h"
#include "platform/sha256.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace us {

Files& Files::instance() { static Files f; return f; }

std::string Files::key(const std::string& p) {
    std::string s = p;
    const size_t c = s.find(':');
    if (c != std::string::npos) s = s.substr(c + 1);
    std::string o;
    for (char ch : s) { if (ch == '\\') ch = '/'; o += char(std::tolower(static_cast<unsigned char>(ch))); }
    while (!o.empty() && o.front() == '/') o.erase(o.begin());
    return o;
}

static bool readAll(const fs::path& p, std::vector<uint8_t>& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}

bool Files::addFolder(const std::string& folder) {
    std::error_code ec;
    const fs::path root = wm::pathOf(folder);
    bool exe = false;
    for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const auto u = fs::relative(it->path(), root, ec).generic_u8string();
        const std::string rel(u.begin(), u.end());
        std::vector<uint8_t> d;
        if (!readAll(it->path(), d)) continue;
        const std::string k = key(rel);
        if (k == "skid2cd") exe = true;
        files_[k] = std::move(d);
        names_[k] = rel;
    }
    return exe;
}

// the SuperSkidmarks+ folder of a CD image: every file under it, as in a folder
bool Files::addImage(const std::string& path, std::string& why) {
    wm::disc::Image img;
    std::string err;
    if (!img.open(path, err)) { why = path + ": " + err; return false; }
    std::vector<wm::disc::Entry> es;
    if (!img.list(es, err)) { why = path + ": " + err; return false; }
    std::string base;                                // the folder of the game (with the program and Vehicles)
    for (const auto& e : es)
        if (e.folder && key(e.path) == "superskidmarks+") { base = e.path; break; }
    if (base.empty()) { why = path + ": no SuperSkidmarks+ folder on the disc (not Ultimate Super Skidmarks)"; return false; }
    files_.clear(); names_.clear();
    bool exe = false;
    for (const auto& e : es) {
        if (e.folder || e.path.size() <= base.size() + 1 || key(e.path.substr(0, base.size())) != key(base) || e.path[base.size()] != '/') continue;
        const std::string rel = e.path.substr(base.size() + 1);
        std::vector<uint8_t> d;
        if (!img.readFile(e, d)) { why = path + ": cannot read " + e.path; files_.clear(); names_.clear(); return false; }
        const std::string k = key(rel);
        if (k == "skid2cd") exe = true;
        files_[k] = std::move(d);
        names_[k] = rel;
    }
    if (!exe) { why = path + ": the SuperSkidmarks+ folder has no program (skid2cd)"; files_.clear(); names_.clear(); return false; }
    return true;
}

bool Files::exportAll(const std::string& folder, std::string& err) const {
    std::error_code ec;
    for (const auto& [k, d] : files_) {
        const auto u8 = [](const std::string& x) { return fs::path(std::u8string(x.begin(), x.end())); };
        const auto n = names_.find(k);
        const fs::path p = u8(folder) / u8(n != names_.end() ? n->second : k);     // as spelled in the player's files
        fs::create_directories(p.parent_path(), ec);
        std::ofstream o(p, std::ios::binary);
        o.write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size()));
        if (!o) { const auto u = p.u8string(); err = "cannot write " + std::string(u.begin(), u.end()); return false; }
    }
    return true;
}

std::string Files::sha256(const std::string& p) const {
    const auto it = files_.find(key(p));
    return it == files_.end() ? std::string() : dm::sha256Hex(it->second.data(), it->second.size());
}

// an entry of a folder, whatever the case of its name
static bool hasEntry(const fs::path& dir, const std::string& lowerName, bool folder) {
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::string n = it->path().filename().string();
        for (auto& c : n) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (n == lowerName && (folder ? it->is_directory(ec) : it->is_regular_file(ec))) return true;
    }
    return false;
}

bool Files::locate(const std::vector<std::string>& folders, std::string& msg) {
    // the CD image itself (widemarks --prepare)
    for (const std::string& f : folders) {
        std::error_code ec;
        if (!fs::is_regular_file(wm::pathOf(f), ec)) continue;
        if (addImage(f, msg)) { ready_ = true; msg = "game files: " + f + " (CD image)"; return true; }
        return false;
    }
    // the folder of the game on the CD (SuperSkidmarks+), the WHDLoad data folder, or a folder above them
    for (const std::string& f : folders) {
        std::error_code ec;
        if (!fs::is_directory(wm::pathOf(f), ec)) continue;
        for (const char* sub : {"", "data", "SuperSkidmarks+", "SuperSkidmarks+CD/data"}) {
            const fs::path p = wm::pathOf(f) / sub;
            if (hasEntry(p, "skid2cd", false) && hasEntry(p, "vehicles", true)) {
                files_.clear();
                if (addFolder(wm::utf8Of(p))) { ready_ = true; msg = "game files: " + wm::utf8Of(p); return true; }
            }
        }
    }
    // a CD image of Ultimate Super Skidmarks (CHD of the CD32 disc, ISO or BIN/CUE) in the folder or one level below
    for (const std::string& f : folders)
        for (const std::string& img : wm::disc::findImages(f)) {
            std::string why;
            if (addImage(img, why)) { ready_ = true; msg = "game files: " + img + " (CD image)"; return true; }
            if (!why.empty() && msg.empty()) msg = why;
        }
    if (msg.empty()) msg = "Ultimate Super Skidmarks files not found (the CD image - CHD, ISO or BIN/CUE - the SuperSkidmarks+ folder of the CD or the WHDLoad data folder)";
    files_.clear();
    return false;
}

bool Files::read(const std::string& p, std::vector<uint8_t>& out) const {
    const std::string k = key(p);
    {
        std::lock_guard<std::mutex> g(writtenLock_);
        const auto w = written_.find(k);
        if (w != written_.end()) { out = w->second; return true; }
    }
    const auto it = files_.find(k);
    if (it == files_.end()) return false;
    out = it->second;
    return true;
}

bool Files::exists(const std::string& p) const {
    std::vector<uint8_t> d;
    return read(p, d);
}

bool Files::write(const std::string& p, const std::vector<uint8_t>& data) {
    std::lock_guard<std::mutex> g(writtenLock_);
    written_[key(p)] = data;
    return true;
}

void Files::forgetWritten() {
    std::lock_guard<std::mutex> g(writtenLock_);
    written_.clear();
}

std::vector<std::string> Files::entries(const std::string& dir) const {
    std::string d = key(dir);
    if (!d.empty() && d.back() != '/') d += '/';
    std::vector<std::string> out;
    for (auto& [k, v] : files_) {
        if (k.compare(0, d.size(), d) != 0) continue;
        const std::string rest = k.substr(d.size());
        const size_t sl = rest.find('/');
        const auto n = names_.find(k);
        std::string orig = n != names_.end() ? n->second : k;
        // the original spelling of the entry (file or sub-folder)
        size_t depth = std::count(d.begin(), d.end(), '/');
        size_t p = 0;
        for (size_t i = 0; i < depth && p != std::string::npos; ++i) { p = orig.find('/', p); if (p != std::string::npos) ++p; }
        std::string e = p == std::string::npos ? rest : orig.substr(p);
        if (sl != std::string::npos) e = e.substr(0, sl) + "/";
        if (std::find(out.begin(), out.end(), e) == out.end()) out.push_back(e);
    }
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) { return key(a) < key(b); });
    return out;
}

std::vector<std::string> Files::list(const std::string& dir) const {
    std::string d = key(dir);
    if (!d.empty() && d.back() != '/') d += '/';
    std::vector<std::string> out;
    for (auto& [k, v] : files_) {
        if (k.compare(0, d.size(), d) != 0) continue;
        const std::string rest = k.substr(d.size());
        if (rest.find('/') == std::string::npos) out.push_back(rest);
    }
    return out;
}

} // namespace us

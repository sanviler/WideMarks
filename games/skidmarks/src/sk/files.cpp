// SPDX-License-Identifier: GPL-3.0-or-later
#include "sk/files.h"
#include "formats/adf.h"
#include "formats/common.h"
#include "platform/sha256.h"
#include <algorithm>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace sk {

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
    const fs::path root(folder);
    bool exe = false;
    for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::string rel = fs::relative(it->path(), root, ec).generic_string();
        std::vector<uint8_t> d;
        if (!readAll(it->path(), d)) continue;
        const std::string k = key(rel);
        if (k == "skidmarks") exe = true;
        files_[k] = std::move(d);
    }
    return exe;
}

bool Files::addAdfs(const std::string& folder) {
    std::error_code ec;
    bool exe = false;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec) || it->file_size(ec) != 901120) continue;
        std::vector<uint8_t> img;
        if (!readAll(it->path(), img)) continue;
        std::map<std::string, dm::Bytes> list;
        std::string err;
        if (!dm::adf::listFiles(img, list, err)) continue;
        std::map<std::string, dm::Bytes> low;
        for (auto& [n, d] : list) low[key(n)] = d;
        std::string prefix;
        if (low.count("skidmarks")) { exe = true; prefix = ""; }
        else if (low.count("car1")) prefix = "aga/";
        else if (low.count("trak") && low.count("map0")) prefix = low["map0"].size() == 107306 ? "tr0/" : "tr1/";
        else continue;
        for (auto& [n, d] : low) files_[prefix + n] = d;
    }
    return exe;
}

bool Files::exportAll(const std::string& folder, std::string& err) const {
    std::error_code ec;
    for (const auto& [k, d] : files_) {
        const auto u8 = [](const std::string& x) { return fs::path(std::u8string(x.begin(), x.end())); };
        const fs::path p = u8(folder) / u8(k);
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

bool Files::locate(const std::vector<std::string>& folders, std::string& msg) {
    for (const std::string& f : folders) {
        std::error_code ec;
        if (!fs::is_directory(f, ec)) continue;
        for (const char* sub : {"", "data", "SkidmarksAGA/data"}) {
            const fs::path p = fs::path(f) / sub;
            if (fs::exists(p / "SkidMarks", ec) || fs::exists(p / "skidmarks", ec)) {
                files_.clear();
                if (addFolder(p.string())) { ready_ = true; msg = "game files: " + p.string(); return true; }
            }
        }
        files_.clear();
        if (addAdfs(f)) {
            const bool cars = files_.count("aga/cama") && files_.count("aga/pors") && files_.count("aga/bugg") && files_.count("aga/truc");
            const bool tracks = files_.count("tr0/map0") && files_.count("tr1/map0");
            if (cars && tracks) { ready_ = true; msg = "game files: ADF images in " + f; return true; }
            msg = std::string("ADF images in ") + f + ": missing " + (cars ? "" : "the AGA car disks ") + (tracks ? "" : "the track disks");
        }
    }
    if (msg.empty()) msg = "Skidmarks files not found (WHDLoad data folder or the five ADF images)";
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

} // namespace sk

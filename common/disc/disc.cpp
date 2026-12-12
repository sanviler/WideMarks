// SPDX-License-Identifier: GPL-3.0-or-later
#include "disc/disc.h"
#include <libchdr/chd.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace fs = std::filesystem;

namespace wm::disc {

namespace {

fs::path u8path(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string u8str(const fs::path& p) { const auto u = p.u8string(); return std::string(u.begin(), u.end()); }
std::string lower(std::string s) { for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c))); return s; }

FILE* openRead(const fs::path& p) {
#ifdef _WIN32
    return _wfopen(p.wstring().c_str(), L"rb");
#else
    return std::fopen(p.string().c_str(), "rb");
#endif
}

uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

constexpr int kRaw = 2352;                           // bytes of a CD sector
constexpr int kChdFrame = 2352 + 96;                 // a frame in a CHD: sector + subcode
const uint8_t kSync[12] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0};

} // namespace

struct Image::Impl {
    struct T {
        Track info;
        int sectorSize = 2048, dataOffset = 0;       // bytes a sector in the source, offset of the user data in it
        // CHD: first frame of the track's data; files: which file, byte offset of the track's sector 0
        uint64_t start = 0;
        int file = 0;
    };
    std::vector<T> ts;
    std::vector<Track> pub;
    std::vector<FILE*> files;                        // ISO / BIN files
    chd_file* chd = nullptr;
    FILE* chdFile = nullptr;
    uint32_t hunkBytes = 0, framesPerHunk = 0;
    mutable std::vector<uint8_t> hunk;
    mutable int64_t hunkNo = -1;
    int data = -1;                                   // index of the first data track

    ~Impl() {
        if (chd) chd_close(chd);
        if (chdFile) std::fclose(chdFile);
        for (FILE* f : files) if (f) std::fclose(f);
    }

    // one sector of track t (raw as stored: sectorSize bytes) into out
    bool sector(const T& t, uint64_t s, uint8_t* out, int bytes, int offset) const {
        if (chd) {
            const uint64_t frame = t.start + s;
            const uint64_t h = frame / framesPerHunk;
            if (int64_t(h) != hunkNo) {
                hunk.resize(hunkBytes);
                if (chd_read(chd, uint32_t(h), hunk.data()) != CHDERR_NONE) { hunkNo = -1; return false; }
                hunkNo = int64_t(h);
            }
            const size_t at = size_t(frame % framesPerHunk) * kChdFrame + size_t(offset);
            if (at + size_t(bytes) > hunk.size()) return false;
            std::memcpy(out, hunk.data() + at, size_t(bytes));
            return true;
        }
        FILE* f = files[size_t(t.file)];
        const uint64_t at = t.start + s * uint64_t(t.sectorSize) + uint64_t(offset);
#ifdef _WIN32
        if (_fseeki64(f, int64_t(at), SEEK_SET) != 0) return false;
#else
        if (fseeko(f, off_t(at), SEEK_SET) != 0) return false;
#endif
        return std::fread(out, 1, size_t(bytes), f) == size_t(bytes);
    }

    // the user data offset of a raw 2352-byte data sector, from its header (mode 1: 16, mode 2: 24)
    static int rawOffset(const uint8_t* sec) { return std::memcmp(sec, kSync, 12) == 0 && sec[15] == 2 ? 24 : 16; }

    bool openChd(const fs::path& p, std::string& err) {
        chdFile = openRead(p);
        if (!chdFile) { err = "cannot open " + u8str(p); return false; }
        const chd_error e = chd_open_file(chdFile, CHD_OPEN_READ, nullptr, &chd);
        if (e != CHDERR_NONE) { chd = nullptr; err = std::string("not a readable CHD: ") + chd_error_string(e); return false; }
        const chd_header* h = chd_get_header(chd);
        hunkBytes = h->hunkbytes;
        if (hunkBytes % kChdFrame) { err = "the CHD is not a CD image"; return false; }
        framesPerHunk = hunkBytes / kChdFrame;
        uint64_t frame = 0;
        for (uint32_t i = 0; i < 99; ++i) {
            char meta[256] = {};
            uint32_t len = 0, tag = 0; uint8_t flags = 0;
            int track = 0, frames = 0, pregap = 0, postgap = 0;
            char type[32] = {}, sub[32] = {}, pgtype[32] = {}, pgsub[32] = {};
            if (chd_get_metadata(chd, CDROM_TRACK_METADATA2_TAG, i, meta, sizeof meta - 1, &len, &tag, &flags) == CHDERR_NONE) {
                if (std::sscanf(meta, CDROM_TRACK_METADATA2_FORMAT, &track, type, sub, &frames, &pregap, pgtype, pgsub, &postgap) < 4) break;
            } else if (chd_get_metadata(chd, CDROM_TRACK_METADATA_TAG, i, meta, sizeof meta - 1, &len, &tag, &flags) == CHDERR_NONE) {
                if (std::sscanf(meta, CDROM_TRACK_METADATA_FORMAT, &track, type, sub, &frames) < 4) break;
            } else break;
            T t;
            t.info.number = track;
            const std::string ty = type;
            t.info.audio = ty == "AUDIO";
            // where the user data is in the stored sector (MAME's track types)
            if (ty == "MODE1" || ty == "MODE2_FORM1") { t.sectorSize = 2048; t.dataOffset = 0; }
            else if (ty == "MODE1_RAW") { t.sectorSize = kRaw; t.dataOffset = 16; }
            else if (ty == "MODE2_RAW") { t.sectorSize = kRaw; t.dataOffset = 24; }
            else if (ty == "MODE2" || ty == "MODE2_FORM_MIX") { t.sectorSize = 2336; t.dataOffset = 8; }
            else { t.sectorSize = kRaw; t.dataOffset = 0; }
            // a pregap stored with the track ("V...") comes before its data
            const int stored = frames;
            const int skip = (pgtype[0] == 'V') ? pregap : 0;
            t.start = frame + uint64_t(skip);
            t.info.frames = std::max(0, stored - skip);
            ts.push_back(t);
            frame += uint64_t((stored + 3) & ~3);                   // each track padded to 4 frames
        }
        if (ts.empty()) { err = "the CHD has no CD tracks"; return false; }
        return true;
    }

    bool openIso(const fs::path& p, std::string& err) {
        FILE* f = openRead(p);
        if (!f) { err = "cannot open " + u8str(p); return false; }
        files.push_back(f);
        std::error_code ec;
        const uint64_t size = fs::file_size(p, ec);
        uint8_t head[16] = {};
        const bool got = std::fread(head, 1, 16, f) == 16;
        T t;
        t.info.number = 1;
        if (got && std::memcmp(head, kSync, 12) == 0) { t.sectorSize = kRaw; t.dataOffset = head[15] == 2 ? 24 : 16; }
        t.info.frames = int(size / uint64_t(t.sectorSize));
        ts.push_back(t);
        return true;
    }

    bool openCue(const fs::path& p, std::string& err) {
        std::ifstream in(p);
        if (!in) { err = "cannot open " + u8str(p); return false; }
        std::string line;
        int file = -1;
        struct Idx { int track; int file; uint64_t index1; };
        std::vector<Idx> idx;
        auto msf = [](const std::string& s) {
            int m = 0, sec = 0, fr = 0;
            std::sscanf(s.c_str(), "%d:%d:%d", &m, &sec, &fr);
            return uint64_t((m * 60 + sec) * 75 + fr);
        };
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::istringstream ls(line);
            std::string cmd; ls >> cmd;
            cmd = lower(cmd);
            if (cmd == "file") {
                const size_t q0 = line.find('"'), q1 = line.rfind('"');
                std::string name;
                if (q0 != std::string::npos && q1 > q0) name = line.substr(q0 + 1, q1 - q0 - 1);
                else { ls >> name; }
                const fs::path fp = p.parent_path() / u8path(name);
                FILE* f = openRead(fp);
                if (!f) { err = "the CUE names a file that is missing: " + name; return false; }
                files.push_back(f);
                file = int(files.size()) - 1;
            } else if (cmd == "track") {
                int n = 0; std::string type; ls >> n >> type;
                type = lower(type);
                T t;
                t.info.number = n; t.file = std::max(0, file);
                t.info.audio = type == "audio";
                if (type == "mode1/2048") { t.sectorSize = 2048; t.dataOffset = 0; }
                else if (type == "mode1/2352") { t.sectorSize = kRaw; t.dataOffset = 16; }
                else if (type == "mode2/2352") { t.sectorSize = kRaw; t.dataOffset = 24; }
                else if (type == "mode2/2336") { t.sectorSize = 2336; t.dataOffset = 8; }
                else { t.sectorSize = kRaw; t.dataOffset = 0; }
                ts.push_back(t);
                idx.push_back({n, t.file, ~0ULL});
            } else if (cmd == "index" && !ts.empty()) {
                int k = -1; std::string at; ls >> k >> at;
                if (k == 1) idx.back().index1 = msf(at);
                else if (k == 0 && idx.back().index1 == ~0ULL) {}  // (pregap: the track starts at index 1)
            }
        }
        if (ts.empty() || files.empty()) { err = "the CUE has no tracks"; return false; }
        // byte start and length of each track in its file
        for (size_t i = 0; i < ts.size(); ++i) {
            T& t = ts[i];
            const uint64_t i1 = idx[i].index1 == ~0ULL ? 0 : idx[i].index1;
            t.start = i1 * uint64_t(t.sectorSize);
            uint64_t endFrame;
            if (i + 1 < ts.size() && ts[i + 1].file == t.file && idx[i + 1].index1 != ~0ULL) endFrame = idx[i + 1].index1;
            else {
                FILE* f = files[size_t(t.file)];
#ifdef _WIN32
                _fseeki64(f, 0, SEEK_END); const uint64_t sz = uint64_t(_ftelli64(f));
#else
                fseeko(f, 0, SEEK_END); const uint64_t sz = uint64_t(ftello(f));
#endif
                endFrame = sz / uint64_t(t.sectorSize);
            }
            t.info.frames = int(endFrame > i1 ? endFrame - i1 : 0);
        }
        return true;
    }
};

Image::Image() : p_(std::make_unique<Impl>()) {}
Image::~Image() = default;

bool Image::open(const std::string& path, std::string& err) {
    p_ = std::make_unique<Impl>();
    const fs::path p = u8path(path);
    const std::string ext = lower(u8str(p.extension()));
    bool ok = false;
    if (ext == ".chd") ok = p_->openChd(p, err);
    else if (ext == ".cue") ok = p_->openCue(p, err);
    else if (ext == ".iso" || ext == ".bin" || ext == ".img") ok = p_->openIso(p, err);
    else err = "not a CD image (CHD, ISO, BIN/CUE): " + path;
    if (!ok) return false;
    for (size_t i = 0; i < p_->ts.size(); ++i) {
        p_->pub.push_back(p_->ts[i].info);
        if (p_->data < 0 && !p_->ts[i].info.audio) p_->data = int(i);
    }
    if (p_->data < 0) { err = "the image has no data track"; return false; }
    return true;
}

const std::vector<Track>& Image::tracks() const { return p_->pub; }

bool Image::readData(uint32_t lba, uint8_t* out) const {
    if (p_->data < 0) return false;
    const auto& t = p_->ts[size_t(p_->data)];
    if (int64_t(lba) >= t.info.frames) return false;
    int off = t.dataOffset;
    if (t.sectorSize == kRaw && !p_->chd) {          // a BIN/ISO of 2352 bytes: the mode is in each sector's header
        uint8_t h[16];
        if (!p_->sector(t, lba, h, 16, 0)) return false;
        off = Impl::rawOffset(h);
    }
    return p_->sector(t, lba, out, 2048, off);
}

bool Image::list(std::vector<Entry>& out, std::string& err) const {
    out.clear();
    uint8_t pvd[2048];
    if (!readData(16, pvd) || pvd[0] != 1 || std::memcmp(pvd + 1, "CD001", 5) != 0) { err = "the data track is not ISO 9660"; return false; }
    const uint8_t* root = pvd + 156;
    std::set<uint32_t> seen;
    std::function<bool(uint32_t, uint32_t, const std::string&, int)> walk = [&](uint32_t lba, uint32_t size, const std::string& base, int depth) {
        if (depth > 16 || !seen.insert(lba).second) return true;
        std::vector<uint8_t> dir((size + 2047) / 2048 * 2048);
        for (uint32_t s = 0; s * 2048 < dir.size(); ++s) if (!readData(lba + s, dir.data() + s * 2048)) { err = "cannot read a folder of the disc"; return false; }
        std::vector<Entry> sub;
        for (size_t at = 0; at < size;) {
            const uint8_t len = dir[at];
            if (len == 0) { at = (at / 2048 + 1) * 2048; continue; }
            if (at + len > dir.size() || len < 34) break;
            const uint8_t* r = dir.data() + at;
            const uint8_t nl = r[32];
            if (!(nl == 1 && (r[33] == 0 || r[33] == 1)) && 33 + nl <= len) {
                std::string name(reinterpret_cast<const char*>(r + 33), nl);
                if (const size_t sc = name.find(';'); sc != std::string::npos) name.resize(sc);
                if (!name.empty() && name.back() == '.') name.pop_back();
                Entry e;
                e.path = base.empty() ? name : base + "/" + name;
                e.lba = le32(r + 2); e.size = le32(r + 10); e.folder = (r[25] & 2) != 0;
                sub.push_back(e);
            }
            at += len;
        }
        std::stable_sort(sub.begin(), sub.end(), [](const Entry& a, const Entry& b) { return a.folder > b.folder; });
        for (const auto& e : sub) {
            out.push_back(e);
            if (e.folder && !walk(e.lba, e.size, e.path, depth + 1)) return false;
        }
        return true;
    };
    return walk(le32(root + 2), le32(root + 10), "", 0);
}

bool Image::readFile(const Entry& e, std::vector<uint8_t>& out) const {
    out.assign(size_t(e.size), 0);
    uint8_t buf[2048];
    for (uint32_t s = 0; size_t(s) * 2048 < out.size(); ++s) {
        if (!readData(e.lba + s, buf)) return false;
        const size_t n = std::min<size_t>(2048, out.size() - size_t(s) * 2048);
        std::memcpy(out.data() + size_t(s) * 2048, buf, n);
    }
    return true;
}

bool Image::readAudio(int trackNumber, std::vector<uint8_t>& out) const {
    for (const auto& t : p_->ts) {
        if (t.info.number != trackNumber || !t.info.audio) continue;
        out.assign(size_t(t.info.frames) * kRaw, 0);
        for (int s = 0; s < t.info.frames; ++s)
            if (!p_->sector(t, uint64_t(s), out.data() + size_t(s) * kRaw, kRaw, 0)) return false;
        if (p_->chd)                                  // CHD keeps CD audio big-endian
            for (size_t i = 0; i + 1 < out.size(); i += 2) std::swap(out[i], out[i + 1]);
        return true;
    }
    return false;
}

bool isImageName(const std::string& fileName) {
    const std::string e = lower(u8str(u8path(fileName).extension()));
    return e == ".chd" || e == ".iso" || e == ".cue" || e == ".bin" || e == ".img";
}

std::vector<std::string> findImages(const std::string& folder) {
    std::vector<fs::path> found;
    std::error_code ec;
    auto scan = [&](const fs::path& d) {
        for (fs::directory_iterator it(d, ec), end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file(ec) && isImageName(u8str(it->path().filename()))) found.push_back(it->path());
    };
    const fs::path root = u8path(folder);
    scan(root);
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_directory(ec)) { std::error_code e2; for (fs::directory_iterator jt(it->path(), e2), je; !e2 && jt != je; jt.increment(e2))
            if (jt->is_regular_file(e2) && isImageName(u8str(jt->path().filename()))) found.push_back(jt->path()); }
    // the BIN files named by a CUE are read through it
    std::set<std::string> named;
    for (const auto& p : found) {
        if (lower(u8str(p.extension())) != ".cue") continue;
        std::ifstream in(p);
        std::string line;
        while (std::getline(in, line)) {
            const size_t q0 = line.find('"'), q1 = line.rfind('"');
            if (lower(line).find("file") != std::string::npos && q0 != std::string::npos && q1 > q0)
                named.insert(lower(u8str(p.parent_path() / u8path(line.substr(q0 + 1, q1 - q0 - 1)))));
        }
    }
    std::vector<std::string> out;
    auto rank = [](const fs::path& p) { const std::string e = lower(u8str(p.extension())); return e == ".chd" ? 0 : e == ".cue" ? 1 : e == ".iso" ? 2 : 3; };
    std::stable_sort(found.begin(), found.end(), [&](const fs::path& a, const fs::path& b) { return rank(a) < rank(b); });
    for (const auto& p : found) if (!named.count(lower(u8str(p)))) out.push_back(u8str(p));
    return out;
}

} // namespace wm::disc

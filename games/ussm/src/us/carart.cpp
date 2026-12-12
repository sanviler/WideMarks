// SPDX-License-Identifier: GPL-3.0-or-later
#include "us/carart.h"
#include "platform/png_read.h"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>

namespace us {

namespace {
struct Known { uint64_t hash; const char* name; };
// fingerprints (FNV-1a 64) of the flat picture (number 384) of the vehicles of Super Skidmarks with a model
constexpr Known kKnown[] = {
    {0x10CB1891B4B07C70ULL, "mini"},   {0xBFE83F287FF5E8FFULL, "beetle"}, {0xB2EEA03E74A15618ULL, "camaro"},
    {0xBDA39FA85B9148D7ULL, "truck"},  {0x48B3EEA3BCFB4913ULL, "f1"},     {0xC5A5F98A5312DB77ULL, "midget"},
    {0xA6CEF1546582EDD8ULL, "porsche"},{0x4CFD8D234AC91DC5ULL, "cow"},    {0xF9270FBB8CC0E264ULL, "caravan"},
    // extra vehicles of Super Skidmarks+ (CD) with a model
    {0x3931DA1E813CF577ULL, "bigfoot"}, {0x8E5B54FB5CAF8BA3ULL, "buggy"},   {0x888A7B9579F69AA5ULL, "convertible"},
    {0xCD2D223398E1E002ULL, "cosworth"},{0xBA62EA68C46EA813ULL, "countach"},{0x02D809B0594238A5ULL, "f40"},
    {0xEE3FD63922621233ULL, "herbie"},  {0x9A4C226E83B951E7ULL, "hothatch"},{0xD30BE390E0D5FCBFULL, "supra"},
    // the "strange" vehicles chosen by the user (2026-11-28)
    {0xD429E537FED6BBB7ULL, "chopper"}, {0x4D173A0373D7A6D5ULL, "ciospa"}, {0x5A6974C9E635C256ULL, "ducato"},
    {0x3F23DA50BAA29306ULL, "gokart"}, {0xAD3F3A9196DDA11AULL, "helicopter"}, {0x0318D246AF041C6DULL, "jet"},
    {0x7D60C63D84EA4255ULL, "motorbike"}, {0x894F81DC7808DFEBULL, "tank"}, {0x5D74948BB199C5FAULL, "ufo"},
    {0x54317180F33F3572ULL, "xwing"},
    // chosen by the user among the other extra vehicles (2026-11-28)
    {0x776CB3347AFD8086ULL, "landrover"}, {0xD6335BA0D778A5A7ULL, "dragster"}, {0x425EBD8EFA64FE20ULL, "mmachine"}, {0xE9E6A69A5963ED84ULL, "truckcab"},
};
const char* nameOf(uint64_t h) {
    for (const auto& k : kKnown) if (k.hash == h) return k.name;
    return nullptr;
}
// paint pixels of the models: reds (r well above g and b, g ~ b). Each one is a pure red of the ramp (g = b = 0.17 r,
// lightness = red part / 153) plus a neutral part (the grey/white in the lit edge (224,62,52), the soft glint
// (240,120,100), the darker shades of the Caravan): the red part takes the car's colour, the neutral part stays.
inline bool isPaint(uint32_t c) {
    const int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    return r >= 45 && r - std::max(g, b) >= 40 && std::abs(g - b) <= 24;
}
} // namespace

CarArt& CarArt::instance() { static CarArt a; return a; }

CarArt::~CarArt() { stopThreads(); }

void CarArt::stopThreads() {
    stop_ = true;
    if (menuReader_.joinable()) menuReader_.join();
    for (auto& r : readers_) if (r.first.joinable()) r.first.join();
    readers_.clear();
    stop_ = false;
}

void CarArt::read(Set& s) {
    std::vector<uint8_t> rgba; std::string err; int w = 0, h = 0;
    if (!dm::readPng(s.file, w, h, rgba, err) || w != s.size * 32 || h != s.size * 75) { s.state->store(3, std::memory_order_release); return; }
    s.w = w; s.h = h; s.px.resize(size_t(w) * h);
    for (size_t i = 0; i < s.px.size(); ++i)
        s.px[i] = uint32_t(rgba[i * 4 + 3]) << 24 | uint32_t(rgba[i * 4]) << 16 | uint32_t(rgba[i * 4 + 1]) << 8 | rgba[i * 4 + 2];
    s.state->store(2, std::memory_order_release);
}

// the sets read are let go, least recently used first, above this many bytes (a full set is 39 MB, a half one 10)
constexpr size_t kBudget = size_t(360) << 20;

void CarArt::evict(const Set* keep) {
    size_t total = 0;
    for (auto& [n, s] : sets_) if (s.state->load(std::memory_order_acquire) == 2) total += s.px.size() * 4;
    while (total > kBudget) {
        Set* lru = nullptr;
        for (auto& [n, s] : sets_)
            if (&s != keep && s.state->load(std::memory_order_acquire) == 2 && s.lastUse + 64 < useClock_ && (!lru || s.lastUse < lru->lastUse)) lru = &s;
        if (!lru) break;
        total -= lru->px.size() * 4;
        std::vector<uint32_t>().swap(lru->px);
        lru->state->store(0, std::memory_order_release);
    }
}

void CarArt::startRead(Set& s) {
    for (size_t i = 0; i < readers_.size();)              // threads that are done
        if (readers_[i].second->load()) { readers_[i].first.join(); readers_.erase(readers_.begin() + long(i)); } else ++i;
    evict(&s);
    s.state->store(1, std::memory_order_release);
    auto done = std::make_shared<std::atomic<bool>>(false);
    Set* sp = &s;
    readers_.emplace_back(std::thread([this, sp, done] { read(*sp); gen_.fetch_add(1, std::memory_order_acq_rel); done->store(true); }), done);
}

void CarArt::prefetch(uint64_t vehicle) {
    const char* n = nameOf(vehicle);
    if (!n) return;
    for (const std::string key : {std::string(n) + "_half"}) {          // SUPER HI-RES races only (0.5.0)
        auto it = sets_.find(key);
        if (it == sets_.end()) continue;
        it->second.lastUse = ++useClock_;
        if (it->second.state->load(std::memory_order_acquire) == 0) startRead(it->second);
    }
}

void CarArt::load(const std::string& dir) {
    stopThreads();
    sets_.clear(); painted_.clear(); ++paintEpoch_;
    // only the half-size sets: SUPER HI-RES is the only display with the remastered cars (0.5.0); the full-size
    // models stay in the assets (the half-size ones are made from them)
    for (const char* metaName : {"/cars_half.txt"}) {
    std::ifstream meta(dir + metaName);
    std::string line;
    while (std::getline(meta, line)) {
        std::istringstream is(line);
        std::string name; int size = 0;
        if (!(is >> name >> size) || size <= 0) continue;
        Set s; s.size = size;
        std::string c;
        for (int d = 0; d < 800 && (is >> c); ++d) {
            const size_t k = c.find(',');
            if (k == std::string::npos) break;
            s.cx[d] = std::stod(c.substr(0, k)); s.cy[d] = std::stod(c.substr(k + 1));
        }
        // the models turn about one point per slope: the average of the centres of its 32 directions (the
        // centres of single pictures differ a little; placed one by one the car wobbled while turning)
        for (int sl = 0; sl < 25; ++sl) {
            double mx = 0, my = 0; int n = 0;
            for (int d = 0; d < 32; ++d) if (s.cx[sl * 32 + d] != 0 || s.cy[sl * 32 + d] != 0) { mx += s.cx[sl * 32 + d]; my += s.cy[sl * 32 + d]; ++n; }
            if (n) for (int d = 0; d < 32; ++d) { s.cx[sl * 32 + d] = mx / n; s.cy[sl * 32 + d] = my / n; }
        }
        s.file = dir + "/" + name + ".png";
        sets_[name] = std::move(s);
    }
    }
}

bool CarArt::cell(uint64_t vehicle, bool half, int pic, int phase, uint32_t paint, Cell& out, bool wait) {
    const char* n = nameOf(vehicle);
    if (!n) return false;
    const std::string key = std::string(n) + (half ? "_half" : "");
    auto it = sets_.find(key);
    if (it == sets_.end()) return false;
    Set& s = it->second;
    s.lastUse = ++useClock_;
    pic = std::clamp(pic, 0, 799); phase = std::clamp(phase, 0, 2);
    const int dir = pic & 31, slope = pic >> 5, row = slope * 3 + phase;
    // where the pixels come from: the whole set, or the menu picture read at the start
    const uint32_t* src0 = nullptr;
    size_t srcStride = 0;
    int st = s.state->load(std::memory_order_acquire);
    if (st == 3) return false;
    if (st != 2 && pic == kMenuPic && phase == 0 && s.menuState->load(std::memory_order_acquire) == 2) {
        src0 = s.menuPx.data(); srcStride = size_t(s.size);
    } else {
        if (st != 2) {
            if (!wait) { if (st == 0) startRead(s); return false; }
            if (st == 0) { evict(&s); s.state->store(1); read(s); }
            else while (s.state->load(std::memory_order_acquire) == 1) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (s.state->load(std::memory_order_acquire) != 2) return false;
        }
        src0 = s.px.data() + size_t(row * s.size) * s.w + size_t(dir * s.size);
        srcStride = size_t(s.w);
    }
    // the paint as the TV showed it: the colour of the car melted with the dark tint ($333) of its checkerboard
    const uint32_t base = (((paint >> 16 & 255) + 0x33) / 2) << 16 | (((paint >> 8 & 255) + 0x33) / 2) << 8 | ((paint & 255) + 0x33) / 2;
    const auto pk = std::make_tuple(key, base, row * 32 + dir);
    auto pi = painted_.find(pk);
    if (pi == painted_.end()) {
        if (painted_.size() > 20000) { painted_.clear(); ++paintEpoch_; }
        std::vector<uint32_t> v(size_t(s.size) * s.size);
        for (int y = 0; y < s.size; ++y) {
            const uint32_t* src = src0 + size_t(y) * srcStride;
            for (int x = 0; x < s.size; ++x) {
                uint32_t c = src[x];
                if ((c >> 24) == 255 && isPaint(c)) {
                    const double r = (c >> 16) & 255, gb = (((c >> 8) & 255) + (c & 255)) / 2.0;
                    const double nn = std::max(0.0, (gb - 0.17 * r) / 0.83);    // neutral part
                    const double f = (r - nn) / 153.0;                           // red part -> paint lightness
                    auto ch = [&](int sh) { return uint32_t(std::min(255.0, ((base >> sh) & 255) * f + nn + 0.5)); };
                    c = 0xFF000000u | ch(16) << 16 | ch(8) << 8 | ch(0);
                }
                v[size_t(y) * s.size + x] = c;
            }
        }
        pi = painted_.emplace(pk, std::move(v)).first;
    }
    out.size = s.size; out.stride = s.size;
    out.px = pi->second.data();
    out.cx = s.cx[pic]; out.cy = s.cy[pic];
    return true;
}

} // namespace us

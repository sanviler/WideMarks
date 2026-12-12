// SkidMarks Recomp: the car models of SUPER HI-RES (see carmodels.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "sk/carmodels.h"
#include "formats/crm.h"
#include "platform/png_read.h"
#include "sk/files.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>

namespace sk {

namespace {
constexpr uint32_t kSigBytes = 64;                 // the start of an unpacked car file (offsets of its frames)
const char* const kNames[4] = {"pors", "cama", "truc", "bugg"};

uint64_t fnv(const uint8_t* b, size_t n) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ull; }
    return h;
}

std::vector<CarModel> readAll(std::string dir) {
    std::vector<CarModel> all;
    for (const char* n : kNames) {
        std::vector<uint8_t> packed, raw;
        if (!Files::instance().read(std::string("aga/") + n, packed)) continue;
        try {
            if (dm::crm::isPacked(packed.data(), packed.size())) { const auto u = dm::crm::unpack(packed.data(), packed.size()); raw.assign(u.begin(), u.end()); }
            else raw = std::move(packed);
        } catch (...) { continue; }
        if (raw.size() < kSigBytes) continue;
        CarModel c;
        c.name = n;
        c.sig = fnv(raw.data(), kSigBytes);
        std::vector<uint8_t> rgba; std::string err;
        const auto path = (std::filesystem::u8path(dir) / (std::string(n) + ".png")).u8string();
        if (!dm::readPng(std::string(path.begin(), path.end()), c.w, c.h, rgba, err) ||
            c.w != CarModel::kCols * CarModel::kCellW || c.h != CarModel::kRows * CarModel::kCellH) continue;
        c.px.resize(size_t(c.w) * c.h);
        for (size_t i = 0; i < c.px.size(); ++i)
            c.px[i] = uint32_t(rgba[i * 4 + 3]) << 24 | uint32_t(rgba[i * 4]) << 16 | uint32_t(rgba[i * 4 + 1]) << 8 | rgba[i * 4 + 2];
        all.push_back(std::move(c));
    }
    return all;
}
} // namespace

CarModels& CarModels::instance() { static CarModels c; return c; }

void CarModels::setDir(const std::string& dir) {
    std::error_code ec;
    onDisk_ = std::filesystem::exists(std::filesystem::u8path(dir) / "pors.png", ec);
    if (onDisk_ && !job_.valid() && models_.empty()) job_ = std::async(std::launch::async, readAll, dir);
}

const CarModel* CarModels::get(const amiga::Machine& m, uint32_t fileAddr) {
    if (job_.valid()) {
        if (job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return nullptr;
        models_ = job_.get();
    }
    if (models_.empty() || fileAddr < 0x1000) return nullptr;
    uint8_t head[kSigBytes];
    for (uint32_t i = 0; i < kSigBytes; ++i) head[i] = m.peek8(fileAddr + i);
    const uint64_t sig = fnv(head, kSigBytes);
    for (const auto& c : models_) if (c.sig == sig) return &c;
    return nullptr;
}

std::string CarModels::status() const {
    if (!onDisk_) return "CAR MODELS MISSING";
    if (job_.valid()) return "CAR MODELS READING";
    return "CAR MODELS " + std::to_string(models_.size());
}

// The reds of the models (r well above g and b, g ~ b) are a pure red of the ramp (g = b = 0.17 r, lightness = red
// part / 153, 153 = the middle tone) plus a neutral part (the soft glints, the lit edge): the red part takes the paint
// of the car, the neutral part stays. As us::CarArt of Ultimate SuperSkidMarks Recomp.
uint32_t CarModels::paint(uint32_t c, dm::Rgb base) {
    const int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    if (!(r >= 45 && r - std::max(g, b) >= 40 && std::abs(g - b) <= 24)) return c;
    const double gb = (g + b) / 2.0;
    const double nn = std::max(0.0, (gb - 0.17 * r) / 0.83);
    const double f = (r - nn) / 153.0;
    auto ch = [&](uint8_t v) { return uint32_t(std::min(255.0, v * f + nn + 0.5)); };
    return (c & 0xFF000000u) | ch(base.r) << 16 | ch(base.g) << 8 | ch(base.b);
}

} // namespace sk

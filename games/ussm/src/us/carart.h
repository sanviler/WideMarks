// Ultimate SuperSkidMarks Recomp: the remastered cars (SUPER HI-RES races; 0.5.0: the menus show the original cars).
// Our own pixel-art models (Framework/docs/remaster_pixelart.md), made from 3D models drawn for the port: nothing of
// the original game. assets/ussm/cars/<name>_half.png = 32 directions (the game's order) x 3 wheel pictures, square
// half-size cells (SUPER HI-RES; the full-size models they were made from are kept outside the repository, only the
// reserve vehicles keep theirs, <name>.png and cars.txt). No shadow in the models: the game's shadow is drawn (us/render.cpp). Rows: slope * 3 + wheel picture, 25 slopes as the game's pictures (picture = slope * 32 + direction).
// cars_half.txt: per picture the centre of the body in the cell. The paint of the models is
// a ramp of reds, coloured at run time with the paint of each car. The vehicle of a car is recognised by the
// fingerprint of its flat picture (the game's file, loaded by the game).
// Reading: only the half-size sets are loaded (SUPER HI-RES), a set is read when a race needs it, in the background
// as soon as SELECT CARS shows the vehicle (prefetch), and the sets not used for a while are let go above a memory
// budget.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace us {

class CarArt {
public:
    static CarArt& instance();
    ~CarArt();
    void load(const std::string& dir);                // assets/ussm/cars; missing files = original cars
    bool ready() const { return !sets_.empty(); }
    struct Cell { int size = 0; const uint32_t* px = nullptr; int stride = 0; double cx = 0, cy = 0; };   // 0xAARRGGBB
    // the picture of a vehicle (fingerprint): picture number of the game (0-799), wheel picture and paint; false = not
    // ours. wait = false (the menus): a set not read yet is read by a thread and false is returned until it is there
    // (the flat picture of the menus is there from the start); the race waits for it (wait = true).
    bool cell(uint64_t vehicle, bool half, int pic, int phase, uint32_t paint, Cell& out, bool wait = true);
    // the whole sets of a vehicle (both sizes) read in the background now: it is going to race
    void prefetch(uint64_t vehicle);
    // grows every time a picture read by a thread is ready (pictures made with false from cell() to be made again)
    unsigned generation() const { return gen_.load(std::memory_order_acquire); }
    // grows when the painted pictures are let go (their addresses may be used again: caches keyed by address)
    unsigned paintEpoch() const { return paintEpoch_; }

private:
    static constexpr int kMenuPic = 12 * 32 + 13, kMenuRow = 12 * 3;   // flat ground, direction 13, first wheel picture
    // state: 0 not read, 1 being read (thread), 2 ready, 3 failed
    struct Set {
        int size = 0, w = 0, h = 0; std::string file;
        std::unique_ptr<std::atomic<int>> state = std::make_unique<std::atomic<int>>(0);
        std::vector<uint32_t> px;
        std::unique_ptr<std::atomic<int>> menuState = std::make_unique<std::atomic<int>>(0);
        std::vector<uint32_t> menuPx;                 // the menu picture (size x size), read at the start
        uint64_t lastUse = 0;
        double cx[800] = {}, cy[800] = {};
    };
    static void read(Set& s);
    void startRead(Set& s);
    void evict(const Set* keep);
    void stopThreads();
    std::map<std::string, Set> sets_;                 // name or name_half
    std::map<std::tuple<std::string, uint32_t, int>, std::vector<uint32_t>> painted_;   // painted cells (name, paint, row*32+dir)
    std::vector<std::pair<std::thread, std::shared_ptr<std::atomic<bool>>>> readers_;
    std::thread menuReader_;
    std::atomic<bool> stop_{false};
    std::atomic<unsigned> gen_{0};
    unsigned paintEpoch_ = 0;
    uint64_t useClock_ = 0;
};

} // namespace us

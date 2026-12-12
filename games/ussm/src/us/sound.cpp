// Ultimate SuperSkidMarks Recomp: the sound of the race (see sound.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "us/sound.h"
#include "us/game.h"
#include "us/remaster.h"
#include "amiga/machine.h"
#include "audio/audiofx.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace us {

namespace {

constexpr int32_t kSoundTable = -32574;           // the game's sounds: 16 bytes each (+0 sample, +4 period, +6 words)
constexpr int32_t kChannels = -32258;             // the channel table of the race: 16 bytes per Paula channel
constexpr int32_t kCars = -32384;                 // the car records
constexpr uint32_t kRec = 266;
constexpr int32_t kTrackPlanes = -29480;          // the bitplanes of the track (as us/render.cpp)
constexpr int32_t kEffectsOn = -32622;
constexpr int32_t kPasses = -32654;               // passes of the race loop (25 a second), 0 at the start ($21492E)            // the race sound effects are on (the game's sound loop, $21553C)
constexpr int kSndBeep = 4, kSndScreech = 5;
constexpr int kScreechChannel = 3;
constexpr int kLeft = 77, kRight = 179, kCentre = 128;     // as SkidMarks Recomp: the sides 70 / 30, the rest centred
constexpr int kDefaultPan[4] = {64, 192, 192, 64};         // amiga/machine.h

// Skidmarks' periods of the screech by surface (-31836(a5)): the ratios to tarmac
constexpr double kDirt = 480.0 / 200.0, kIce = 130.0 / 200.0;

int sidePan(int player, int players) { return players < 2 ? kCentre : (player % 2 == 0 ? kLeft : kRight); }

struct Sample { uint32_t ptr = 0; int bytes = 0, period = 0; };
bool soundOf(const amiga::Machine& m, uint32_t a5, int n, Sample& s) {
    const uint32_t table = m.peek32(a5 + uint32_t(kSoundTable));
    if (!table) return false;
    const uint32_t e = table + uint32_t(n) * 16;
    s.ptr = m.peek32(e) & 0xFFFFFE; s.period = m.peek16(e + 4); s.bytes = int(m.peek16(e + 6)) * 2;
    return s.ptr && s.bytes > 0;
}
bool plays(const amiga::Machine& m, int c, const Sample& s) {
    const uint32_t lc = m.channelStart(c) & 0xFFFFFE;
    return s.ptr && lc >= s.ptr && lc < s.ptr + uint32_t(s.bytes);
}

} // namespace

Surface trackSurface(int n) {
    // pages 1-2: the 12 tracks of Skidmarks, by their type as Skidmarks reads it ($44 tarmac, 1 and 4 dirt, 2 ice);
    // pages 3-4: the 12 of Super Skidmarks, by their look (grey tarmac, earth and sand, a track in the snow = ice,
    // as the snow tracks of Skidmarks). Confirmed by the user (2026-11-28).
    static const Surface kSurface[24] = {
        Surface::Tarmac, Surface::Ice,    Surface::Dirt,   Surface::Dirt,   Surface::Dirt,   Surface::Ice,      // TRACK1
        Surface::Dirt,   Surface::Tarmac, Surface::Dirt,   Surface::Dirt,   Surface::Tarmac, Surface::Ice,      // TRACK2
        Surface::Dirt,   Surface::Tarmac, Surface::Tarmac, Surface::Dirt,   Surface::Tarmac, Surface::Dirt,     // TRACK3
        Surface::Tarmac, Surface::Dirt,   Surface::Tarmac, Surface::Dirt,   Surface::Ice,    Surface::Tarmac,   // TRACK4
    };
    return n >= 0 && n < 24 ? kSurface[n] : Surface::Tarmac;
}

const char* surfaceName(Surface s) { return s == Surface::Dirt ? "dirt" : s == Surface::Ice ? "ice" : "tarmac"; }

Sound& sound() { static Sound s; return s; }

void Sound::before(amiga::Machine& m) {
    const uint32_t a5 = game().a5;
    static const bool dbg = std::getenv("US_SNDDBG") != nullptr;
    on_ = false;
    period_ = 0;
    const uint32_t chans = a5 ? m.peek32(a5 + uint32_t(kChannels)) : 0;
    const uint32_t cars = a5 ? m.peek32(a5 + uint32_t(kCars)) : 0;
    if (!racing_ || !chans || !cars) {
        if (panned_) {                            // the race is over: Paula's places again (not the music's)
            for (int c = 0; c < 4; ++c) if (m.channelGroup(c) != 1) m.setChannelPan(c, kDefaultPan[c]);
            panned_ = false;
        }
        for (int i = 0; i < 4; ++i) vol_[i] = 0;
        glided_ = false;
        return;
    }
    // the human players: the cars of the channel table (players 1-4 = cars 0-3)
    int carOf[4] = {-1, -1, -1, -1};
    int players = 0;
    for (int c = 0; c < 4; ++c) {
        const uint32_t rec = m.peek32(chans + uint32_t(c) * 16);
        if (rec < cars || rec >= cars + 8 * kRec || (rec - cars) % kRec) continue;
        carOf[c] = int((rec - cars) / kRec);
        players = std::max(players, carOf[c] + 1);
    }
    if (players == 0) return;
    players_ = std::min(players, 4);
    Sample beep, scr;
    soundOf(m, a5, kSndBeep, beep);
    const bool haveScr = soundOf(m, a5, kSndScreech, scr);
    // each player's place: his side of the picture; HI-RES / SUPER HI-RES (one view of the whole track): where his car
    // is on the screen, gliding (a third of the way each frame: a car crossing the screen moves the sound smoothly, a
    // jump of the camera or a new race does not sweep)
    int place[4];
    const bool whole = whole_;
    for (int i = 0; i < 4; ++i) {
        place[i] = sidePan(i, players_);
        if (!whole || i >= players_) continue;
        const double x = int32_t(m.peek32(cars + uint32_t(i) * kRec + 64)) / 65536.0;      // the middle of the car
        const double target = wm::afx::screenPan((x - scrLeft_) / std::max(1.0, double(scrWidth_)));
        if (!glided_) glide_[i] = target;
        glide_[i] += (target - glide_[i]) / 3.0;
        place[i] = int(std::lround(glide_[i]));
    }
    glided_ = whole;
    // each player's channel at his place; the beeps and the rest in the centre
    for (int c = 0; c < 4; ++c) {
        if (m.channelGroup(c) == 1) continue;     // the music (us/music.h)
        m.setChannelPan(c, carOf[c] >= 0 && !plays(m, c, beep) ? place[carOf[c]] : kCentre);
    }
    panned_ = true;
    if (dbg && m.frameCount() % 50 == 0) {
        std::fprintf(stderr, "SND f%llu players %d", (unsigned long long)m.frameCount(), players_);
        for (int c = 0; c < 4; ++c) std::fprintf(stderr, " | ch%d car %d lc %06X per %d vol %d", c, carOf[c], unsigned(m.channelStart(c)), m.channelPeriod(c), m.channelVolume(c));
        std::fprintf(stderr, " | scr %.0f %.0f %.0f %.0f track %d fx %d\n", vol_[0], vol_[1], vol_[2], vol_[3], track_, int(int16_t(m.peek16(a5 + uint32_t(kEffectsOn)))));
    }
    // the screech: one per human car, the game's envelope for that car alone (+6 while it skids, -2, 0-40), only
    // with the race's sound effects on and from the start of the race: when the game starts its own screech (1-3
    // players), with 4 players (no screech in the game) once the car moves (on the grid the cars are not skidding).
    // Skidding as the game tests it: slip +174 > $1EB8 and (-1 AND NOT +122) <> 0, that is +122 <> -1.
    // (once per pass of the race loop: the game runs at 25 passes a second, -32654(a5) counts them)
    const bool fx = m.peek16(a5 + uint32_t(kEffectsOn)) != 0;
    const uint16_t pass = m.peek16(a5 + uint32_t(kPasses));
    const int passes = std::clamp(int(int16_t(uint16_t(pass - lastPass_))), 0, 4);
    lastPass_ = pass;
    const bool started = players_ >= 4 || (haveScr && plays(m, kScreechChannel, scr));
    for (int i = 0; i < 4; ++i) {
        if (i >= players_ || !fx || !started) { vol_[i] = 0; continue; }
        const uint32_t rec = cars + uint32_t(i) * kRec;
        const double v = std::hypot(int32_t(m.peek32(rec + 12)) / 65536.0, int32_t(m.peek32(rec + 16)) / 65536.0) * 60.0;
        const bool skid = (players_ < 4 || v > 2.0) && int32_t(m.peek32(rec + 174)) > 0x1EB8 && m.peek16(rec + 122) != 0xFFFF;
        for (int k = 0; k < passes; ++k) vol_[i] = std::clamp(vol_[i] + (skid ? 6.0 : 0.0) - 2.0, 0.0, 40.0);
        panFrom_[i] = pan_[i];
        pan_[i] = place[i];
    }
    // the game's shared screech is not heard: the port plays one per player
    if (haveScr && plays(m, kScreechChannel, scr)) m.setChannelMute(kScreechChannel, true);
    if (!haveScr || !fx) return;
    // the track of the race (recognised again only when the bitplanes change) and its surface
    track_ = Remaster::instance().recognise(m, m.peek32(a5 + uint32_t(kTrackPlanes)));
    static const char* force = std::getenv("US_SKIDTRACK");    // developer tests (usrun): another track's surface
    if (force && track_ >= 0) track_ = std::atoi(force);
    const int base = std::max(scr.period > 0 ? scr.period : 499, 124);
    const Surface s = trackSurface(track_);                      // not recognised: tarmac (the game's own pitch)
    period_ = std::max(s == Surface::Dirt ? int(base * kDirt + 0.5) : s == Surface::Ice ? int(base * kIce + 0.5) : base, 124);
    if (scr.ptr != start_ || scr.bytes != bytes_) {
        start_ = scr.ptr; bytes_ = scr.bytes;
        for (int i = 0; i < 4; ++i) { pos_[i] = 0; counter_[i] = 0; sample_[i] = 0; }
    }
    gain_ = m.groupGain(0);
    on_ = true;
}

void Sound::after(const amiga::Machine& m, std::vector<int16_t>& out, int rate) {
    if (!on_ || rate <= 0 || bytes_ <= 0 || period_ <= 0) return;
    // as Paula (amiga/machine.cpp audioLine): one 8 bit sample held for `period` colour clocks, the level of a
    // channel at that volume, placed on the player's side
    constexpr double kPaulaClock = 3546895.0;
    const double cckPerSample = kPaulaClock / rate;
    for (int p = 0; p < players_; ++p) {
        const int vol = int(vol_[p] + 0.5);
        if (vol <= 0) continue;
        // the pan glides from the frame before to this one across the frame's samples
        const size_t n = out.size() / 2;
        const double from = std::abs(pan_[p] - panFrom_[p]) > 40 ? pan_[p] : panFrom_[p];
        for (size_t i = 0; i + 1 < out.size(); i += 2) {
            const int pan = int(from + (pan_[p] - from) * double(i / 2 + 1) / double(n));
            counter_[p] -= cckPerSample;
            while (counter_[p] <= 0) {
                counter_[p] += period_;
                sample_[p] = int8_t(m.peek8(start_ + uint32_t(pos_[p])));
                if (++pos_[p] >= bytes_) pos_[p] = 0;
            }
            const int v = sample_[p] * vol * gain_ / 256;
            const int l = v * (256 - pan) / 256 * 2, r = v * pan / 256 * 2;
            out[i] = int16_t(std::clamp(int(out[i]) + l, -32768, 32767));
            out[i + 1] = int16_t(std::clamp(int(out[i + 1]) + r, -32768, 32767));
        }
    }
}

} // namespace us

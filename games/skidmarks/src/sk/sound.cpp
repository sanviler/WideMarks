// SkidMarks Recomp: sound of the race beyond what the game plays on Paula (see sound.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "sk/sound.h"
#include "os/env.h"
#include "amiga/machine.h"
#include "audio/audiofx.h"
#include "sk/game.h"
#include "sk/music.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace sk {

namespace {

constexpr uint32_t kRec = 0x13A;            // a car record
constexpr int kSndEngine = 3, kSndBeep = 4, kSndCrash0 = 10, kSndScreech = 13;
constexpr double kPaula = 3546895.0;
constexpr int kLeft = 77, kRight = 179, kCentre = 128;     // pan of the players' sides (70 / 30) and of the rest
constexpr double kHear = 300.0;             // the computer's cars: heard within this distance of a player (track pixels)

int sidePan(int player, int players) { return players < 2 ? kCentre : (player % 2 == 0 ? kLeft : kRight); }

// a sample of the game, copied from chip memory (refreshed when the game's table points elsewhere)
struct Pcm {
    uint32_t ptr = 0, len = 0, loop = 0, loopLen = 0;
    std::vector<float> d;                    // the whole sound, -128..127
    void load(const amiga::Machine& m, uint32_t p, uint32_t l, uint32_t lp, uint32_t ll) {
        if (p == ptr && l == len && lp == loop && ll == loopLen && !d.empty()) return;
        ptr = p; len = l; loop = lp; loopLen = ll;
        d.resize(l);
        for (uint32_t i = 0; i < l; ++i) d[i] = float(int8_t(m.peek8(p + i)));
    }
    // loop region inside d (the game's loops start inside the sound: loop >= ptr)
    uint32_t loopStart() const { return loop >= ptr && loop < ptr + len ? loop - ptr : 0; }
    uint32_t loopSize() const { const uint32_t s = loopStart(); return loopLen > 2 && s + loopLen <= len ? loopLen : len - s; }
};

float readLoop(const Pcm& p, double pos) {         // pos inside the loop region, wrapping
    const uint32_t s = p.loopStart(), n = p.loopSize();
    if (n < 4) return 0;
    const int i = int(pos); const float t = float(pos - i);
    auto at = [&](int k) { return p.d[s + uint32_t(((k % int(n)) + int(n)) % int(n))]; };
    return wm::afx::cubic(at(i - 1), at(i), at(i + 1), at(i + 2), t);
}
float readOnce(const Pcm& p, double pos, bool hd) { // pos in the whole sound, silence beyond
    const int i = int(pos);
    auto at = [&](int k) { return k >= 0 && k < int(p.d.size()) ? p.d[size_t(k)] : 0.0f; };
    if (!hd) return at(i);                        // as Paula: the sample held until the next one
    return wm::afx::cubic(at(i - 1), at(i), at(i + 1), at(i + 2), float(pos - i));
}

} // namespace

struct Sound::Fx {
    int rate = 0;
    Pcm engine, screech, crash[3];
    std::vector<float> bus;                  // the voices, before the effects (stereo)
    wm::afx::Biquad dcCut[2], low[2], presence[2], exHp[2], exHp2[2];
    wm::afx::Room room;
    float engVol[4] = {}, scrVol[4] = {};
    int engPan[4] = {kCentre, kCentre, kCentre, kCentre};
    wm::afx::PanGlide engGlide[4], scrGlide[4];   // the pans of the voices, gliding (HI-RES: they follow the cars)
    double engPos[4] = {}, scrPos[4] = {};
    struct Shot { int snd; double pos, step; float gain; int pan; };
    std::vector<Shot> shots;                 // crashes (both modes: the game's channel 2 is muted in a race)
    void setup(int r) {
        rate = r;
        for (int s = 0; s < 2; ++s) {
            dcCut[s].highPass(r, 30);            // the samples are not centred on zero
            low[s].lowShelf(r, 140, 3.0);        // depth
            presence[s].peak(r, 2800, 0.9, 2.5); // presence
            exHp[s].highPass(r, 2500); exHp2[s].highPass(r, 5500);
        }
        room.setup(r, 0.80f, 0.45f);
    }
};

Sound::Sound() : fx_(new Fx) {}
Sound::~Sound() { delete fx_; }

Sound& sound() { static Sound s; return s; }

void Sound::engineOf(const amiga::Machine& m, uint32_t rec, int& period, int& volume) {
    // speed = (+12 + +16) * 60 (16.16; $22474E is the fixed point product); period = 520 - |speed * 10| within
    // 110-520; volume = 30 + |speed * 200| within 30-64 (the game's numbers, $11A7C-$11B4C)
    const double v = (double(int32_t(m.peek32(rec + 12))) + double(int32_t(m.peek32(rec + 16)))) / 65536.0 * 60.0;
    period = int(std::clamp(520.0 - std::fabs(v * 10.0), 110.0, 520.0));
    volume = int(std::clamp(30.0 + std::fabs(v * 200.0), 30.0, 64.0));
}

bool Sound::sample(const amiga::Machine& m, int n, Sample& s) const {
    const Game& g = game();
    if (!g.a5) return false;
    const uint32_t tab = m.peek32(g.a5 + uint32_t(-32560));
    if (!tab) return false;
    const uint32_t e = tab + uint32_t(n) * 16;
    s.ptr = m.peek32(e) & 0x1FFFFE; s.len = uint32_t(m.peek16(e + 6)) * 2;
    s.loop = m.peek32(e + 8) & 0x1FFFFE; s.loopLen = uint32_t(m.peek16(e + 12)) * 2;
    return s.ptr != 0 && s.len > 0;
}

bool Sound::playing(const amiga::Machine& m, int ch, int n) const {
    Sample s;
    if (!sample(m, n, s)) return false;
    const uint32_t lc = m.channelStart(ch);
    return (lc >= s.ptr && lc < s.ptr + s.len) || (s.loopLen && lc >= s.loop && lc < s.loop + s.loopLen);
}

void Sound::before(amiga::Machine& m, const Settings& st) {
    const Game& g = game();
    race_ = g.inRace && g.a5 && m.peek32(g.a5 + uint32_t(-32372)) != 0;
    raceFrames_ = race_ ? raceFrames_ + 1 : 0;
    // the music of the end is the game's player starting again during the race: the menu music can still be
    // "playing" for a while after the race has started (it was taken for the end, at the countdown: every sound
    // effect stopped before the start). The end needs the player first seen stopped in this race.
    if (!race_) musicStopped_ = false;
    else if (!music().active()) musicStopped_ = true;
    // (0.9.0, request of the user) the race's state word -32080(a5): 16 while the cars race, another value (14) as
    // soon as the race is over (the cars then drive to their places, engines looping): from there on no sound effect
    // at all, only the music, until the race runs again (the next race, or F10 = race again: the state is 16 again)
    {
        const int state = g.a5 ? int(int16_t(m.peek16(g.a5 + uint32_t(-32080)))) : 0;
        if (!g.inRace) { racedState_ = false; over_ = false; }
        else if (state == kStateRacing) { racedState_ = true; over_ = false; }   // (F10 after the end: racing again, sounds back)
        else if (racedState_) over_ = true;
    }
    if (over_) {
        race_ = false;
        for (int c = 0; c < 4; ++c) if (m.channelGroup(c) != 1) m.setChannelMute(c, true);
        return;
    }
    // the end of the race: the game starts its music (position 7, $20B6EE) while the cars still drive to their
    // places. On the Amiga the music takes the channels and the engines are gone; here every sound effect stops
    // there (the Paula channels that are not the music, and the port's own voices), in both modes: only the music
    // is heard (decision of the user, 2026-11-22)
    if (race_ && raceFrames_ > 100 && musicStopped_ && music().active()) {
        race_ = false;
        for (int c = 0; c < 4; ++c) if (m.channelGroup(c) != 1) m.setChannelMute(c, true);
        return;
    }
    if (!race_) {
        // after a race the game leaves the engine looping on channels 0 and 3 at its last pitch until a new sound
        // takes the channel (the end of the race and the pages after it): in REMASTERED MODE the engines are the
        // port's, so that leftover is not heard; in CLASSIC MODE too (2026-11-22: on the Amiga the music takes the
        // channels at the end of the race, the engine is not heard on the pages after it).
        for (int c = 0; c < 4; ++c) {
            m.setChannelPan(c, c == 0 || c == 3 ? 64 : 192);
            m.setChannelMute(c, (c == 0 || c == 3) && game().a5 && playing(m, c, kSndEngine));
        }
        return;
    }
    // engines of players 1 and 2 on their sides (one player: both channels play his engine, in the centre);
    // beeps in the centre
    m.setChannelPan(0, sidePan(0, st.players)); m.setChannelPan(3, sidePan(1, st.players));
    m.setChannelPan(1, kCentre); m.setChannelPan(2, kCentre);
    // the shared screech of channel 1: one per player instead (after())
    m.setChannelMute(1, playing(m, 1, kSndScreech));
    // channel 2 in a race: the crashes of every car, the beeps of the start. The port plays the crashes itself (those
    // of the players; with REMASTERED MODE also those of the computer's cars in view), so the channel is heard only
    // for the beeps.
    m.setChannelMute(2, !playing(m, 2, kSndBeep));
    // REMASTERED MODE: engines played by the port
    m.setChannelMute(0, st.remastered && playing(m, 0, kSndEngine));
    m.setChannelMute(3, st.remastered && playing(m, 3, kSndEngine));
}

void Sound::after(const amiga::Machine& m, std::vector<int16_t>& out, int rate, const Settings& st) {
    const Game& g = game();
    Fx& fx = *fx_;
    if (!race_ || out.size() < 2 || rate <= 0) {
        for (int i = 0; i < 4; ++i) { screech_[i] = 0; fx.engVol[i] = 0; fx.scrVol[i] = 0; }
        fx.shots.clear(); crashes_ = 0;
        return;
    }
    if (!m.peek16(g.a5 + uint32_t(-32592))) { crashes_ = 0; return; }       // the game's sound switched off
    if (fx.rate != rate) fx.setup(rate);
    const uint32_t cars = m.peek32(g.a5 + uint32_t(-32372));
    const size_t frames = out.size() / 2;
    const int players = std::clamp(st.players, 1, 4);
    const float gain = float(st.gain) / 256.0f;
    const bool hd = st.remastered;
    auto rec = [&](int i) { return cars + uint32_t(i) * kRec; };
    std::vector<float>& acc = acc_;
    acc.assign(out.size(), 0.0f);
    for (size_t k = 0; k < out.size(); ++k) acc[k] = float(out[k]);
    struct Flush { std::vector<float>& a; std::vector<int16_t>& o; ~Flush() { for (size_t k = 0; k < o.size(); ++k) o[k] = wm::afx::limit(a[k]); } } flush{acc, out};

    // the computer's cars: heard near a player (the nearest one's side), silent beyond kHear pixels of track
    auto posOf = [&](int i, double& x, double& y) { x = int32_t(m.peek32(rec(i) + 64)) / 65536.0; y = int32_t(m.peek32(rec(i) + 68)) / 65536.0; };
    auto near = [&](int i, float& w, int& pan) {
        double x, y; posOf(i, x, y);
        float sum = 0, sumPan = 0; w = 0; double dx1 = 0;
        for (int h = 0; h < players; ++h) {
            double hx, hy; posOf(h, hx, hy);
            const double d = std::hypot(x - hx, y - hy);
            const float wh = float(std::pow(std::clamp(1.0 - d / kHear, 0.0, 1.0), 2.0));
            w = std::max(w, wh); sum += wh; sumPan += wh * float(sidePan(h, players));
            if (h == 0) dx1 = x - hx;
        }
        pan = players < 2 ? int(kCentre + std::clamp(dx1 / 250.0, -1.0, 1.0) * 90.0) : (sum > 0 ? int(sumPan / sum) : kCentre);
    };

    // screech of every car, as the game's shared one: +3 while skidding (slip +178 > $1EB8, wheels on the ground),
    // -2 each pass, at most about 20 (the volume, of 64); its pitch is the track's (tarmac, dirt, ice). Only while
    // the game plays its screech (channel 1, from the start of the race: before it the cars hover over the grid).
    static const bool dbg = wm::env("SK_SNDDBG") != nullptr;
    if (dbg && m.frameCount() % 25 == 0) {
        std::fprintf(stderr, "snd f%llu", (unsigned long long)m.frameCount());
        for (int i = 0; i < 4; ++i) std::fprintf(stderr, " | c%d slip %08X v %.1f", i, m.peek32(rec(i) + 178), std::hypot(int32_t(m.peek32(rec(i) + 12)) / 65536.0, int32_t(m.peek32(rec(i) + 16)) / 65536.0) * 60.0);
        std::fprintf(stderr, "\n");
    }
    const bool screechOn = playing(m, 1, kSndScreech);
    for (int i = 0; i < 4; ++i) {
        // (a car standing on the grid has slip 1.0: not a skid)
        const double v = std::hypot(int32_t(m.peek32(rec(i) + 12)) / 65536.0, int32_t(m.peek32(rec(i) + 16)) / 65536.0) * 60.0;
        const bool skid = screechOn && v > 2.0 && int32_t(m.peek32(rec(i) + 178)) > 0x1EB8 && m.peek16(rec(i) + 122) == 0;
        if (skid && screech_[i] < 20.0) screech_[i] += 3.0;
        screech_[i] = screechOn ? std::max(0.0, screech_[i] - 2.0) : 0.0;
    }
    const int surfPer = int(m.peek16(g.a5 + uint32_t(-31836)));
    const int scrPer = surfPer >= 100 && surfPer <= 800 ? surfPer : 200;

    // crashes: those of the players on their side (one player: in the centre); those of the computer's cars only
    // with REMASTERED MODE and only inside a player's view, on the side of that view (one player: where it is on
    // the screen). (The game plays every crash on channel 2, also those far away off the screen: CLASSIC keeps
    // only the players'.) A player's crash with a computer's car is reported for both cars.
    // HI-RES / SUPER HI-RES: where car i is across the screen, as a pan (the view of the whole track the renderer
    // drew; without a picture, the tools: the whole track less the cut edges)
    auto screenPan = [&](int i) {
        double x, y; posOf(i, x, y);
        const Game::ViewBox& vb = g.views[0];
        const bool fresh = vb.frame && m.frameCount() + 1 - vb.frame <= 25 && vb.w > 1;
        const double left = fresh ? vb.x : 4.0, width = fresh ? vb.w : 1024.0 - 8.0;
        return wm::afx::screenPan((x - left) / width);
    };
    auto inView = [&](int i, int& pan) {
        double x, y; posOf(i, x, y); y += 16.0;                 // the middle of the car (as the renderer)
        int seen = 0, sum = 0; double rel = 0.5;
        for (int h = 0; h < players; ++h) {
            const Game::ViewBox& vb = g.views[h];
            double bx, by, bw, bh;
            if (vb.frame && m.frameCount() + 1 - vb.frame <= 25) { bx = vb.x; by = vb.y; bw = vb.w; bh = vb.h; }
            else {                                               // no picture (tools): a view around the car
                double hx, hy; posOf(h, hx, hy);
                bw = players == 1 ? 498 : 250; bh = players >= 3 ? 140 : 280;
                bx = hx - bw / 2; by = hy + 16.0 - bh / 2;
            }
            constexpr double kIn = 8.0;                          // a little of the car inside the picture
            if (x < bx - kIn || x > bx + bw + kIn || y < by - kIn || y > by + bh + kIn) continue;
            ++seen; sum += sidePan(h, players);
            if (h == 0) rel = std::clamp((x - bx) / std::max(1.0, bw), 0.0, 1.0);
        }
        if (!seen) return false;
        pan = players < 2 ? int(kCentre + (rel - 0.5) * 2.0 * 90.0) : sum / seen;
        return true;
    };
    Sample s;
    for (int c = 0; c < 3; ++c) if (sample(m, kSndCrash0 + c, s)) fx.crash[c].load(m, s.ptr, s.len, s.loop, s.loopLen);
    for (int i = 0; i < 4; ++i)
        if ((crashes_ >> i) & 1) {
            static const bool dbgCrash = wm::env("SK_CRASHDBG") != nullptr;
            if (dbgCrash) { double x, y, hx, hy; posOf(i, x, y); posOf(0, hx, hy); std::fprintf(stderr, "CRASH f%llu car %d dx %.0f dy %.0f\n", (unsigned long long)m.frameCount(), i, x - hx, y - hy); }
            int pan = sidePan(i, players);
            if (i >= players && (!hd || !inView(i, pan))) continue;
            if (st.wholeTrack) pan = int(std::lround(screenPan(i)));     // where the car is on the screen
            if (dbgCrash) std::fprintf(stderr, "  heard, pan %d\n", pan);
            const int c = std::clamp(crashSnd_[i] - kSndCrash0, 0, 2);
            if (fx.shots.size() < 4 && !fx.crash[c].d.empty()) fx.shots.push_back({c, 0.0, kPaula / 428.0 / rate, 64.0f, pan});
        }
    crashes_ = 0;

    if (!hd) {
        // OFF: the game's samples as Paula plays them. Engines of players 3 and 4; one screech per player; crashes.
        Sample eng, scr;
        const bool haveEng = sample(m, kSndEngine, eng), haveScr = sample(m, kSndScreech, scr);
        for (int i = 0; i < players; ++i) {
            const int pan = sidePan(i, players);
            if (i >= 2 && haveEng && eng.loopLen > 2) {
                int per = 520, vol = 0; engineOf(m, rec(i), per, vol);
                const double step = kPaula / per / rate;
                double& pos = enginePos_[i];
                for (size_t k = 0; k < frames; ++k) {
                    if (pos >= eng.loopLen) pos = std::fmod(pos, double(eng.loopLen));
                    const int v = int8_t(m.peek8(eng.loop + uint32_t(pos)));
                    pos += step;
                    wm::afx::add(acc, k, float(v * vol * 2) * gain, pan);
                }
            }
            if (haveScr && scr.loopLen > 2 && screech_[i] > 0) {
                const int vol = int(screech_[i]);
                const double step = kPaula / scrPer / rate;
                double& pos = screechPos_[i];
                for (size_t k = 0; k < frames; ++k) {
                    if (pos >= scr.loopLen) pos = std::fmod(pos, double(scr.loopLen));
                    const int v = int8_t(m.peek8(scr.loop + uint32_t(pos)));
                    pos += step;
                    wm::afx::add(acc, k, float(v * vol * 2) * gain, pan);
                }
            }
        }
        for (auto& sh : fx.shots)
            for (size_t k = 0; k < frames && sh.pos < double(fx.crash[sh.snd].d.size()); ++k) {
                wm::afx::add(acc, k, readOnce(fx.crash[sh.snd], sh.pos, false) * sh.gain * 2.0f * gain, sh.pan);
                sh.pos += sh.step;
            }
        fx.shots.erase(std::remove_if(fx.shots.begin(), fx.shots.end(), [&](const Fx::Shot& sh) { return sh.pos >= double(fx.crash[sh.snd].d.size()); }), fx.shots.end());
        return;
    }

    // ON: the same samples, every car, with interpolation, then presence, depth and a small room
    if (sample(m, kSndEngine, s)) fx.engine.load(m, s.ptr, s.len, s.loop, s.loopLen);
    if (sample(m, kSndScreech, s)) fx.screech.load(m, s.ptr, s.len, s.loop, s.loopLen);
    float engTarget[4], scrTarget[4]; double engStep[4]; float panTarget[4];
    for (int i = 0; i < 4; ++i) {
        float w = 1; int pan = sidePan(i, players);
        if (i >= players) near(i, w, pan);
        // HI-RES / SUPER HI-RES: every car where it is on the screen (the computer's cars still heard only near a
        // player, as before: w)
        panTarget[i] = st.wholeTrack ? screenPan(i) : float(pan);
        int per = 520, vol = 0; engineOf(m, rec(i), per, vol);
        // one player: the game plays his engine on two channels, so twice as loud
        const float twice = i < players && players == 1 ? 2.0f : 1.0f;
        engTarget[i] = float(vol) * w * twice * (i < players ? 1.0f : 0.55f);
        engStep[i] = kPaula / per / rate;
        fx.engPan[i] = pan;
        scrTarget[i] = float(screech_[i]) * w;
    }
    // a new race, a new view: the pans start where they belong instead of gliding in from the old place
    if (raceFrames_ <= 1 || !wasWhole_ != !st.wholeTrack)
        for (int i = 0; i < 4; ++i) { fx.engGlide[i].reset(panTarget[i]); fx.scrGlide[i].reset(panTarget[i]); }
    wasWhole_ = st.wholeTrack;
    const float glide = wm::afx::PanGlide::coeff(rate);
    const double scrStep = kPaula / scrPer / rate;
    const float ramp = 1.0f - std::exp(-1.0f / (0.01f * float(rate)));     // 10 ms volume smoothing (no clicks)
    fx.bus.assign(out.size(), 0.0f);
    const bool haveEng = fx.engine.d.size() > 8, haveScr = fx.screech.d.size() > 8;
    for (size_t k = 0; k < frames; ++k) {
        for (int i = 0; i < 4; ++i) {
            fx.engVol[i] += (engTarget[i] - fx.engVol[i]) * ramp;
            const float pan = fx.engGlide[i].step(panTarget[i], glide);
            fx.scrGlide[i].step(panTarget[i], glide);
            if (haveEng && fx.engVol[i] > 0.05f) {
                double& p = fx.engPos[i];
                wm::afx::add(fx.bus, k, readLoop(fx.engine, p) * fx.engVol[i] * 2.0f, pan);
                p += engStep[i]; if (p >= fx.engine.loopSize()) p = std::fmod(p, double(fx.engine.loopSize()));
            }
            fx.scrVol[i] += (scrTarget[i] - fx.scrVol[i]) * ramp;
            if (haveScr && fx.scrVol[i] > 0.05f) {
                double& p = fx.scrPos[i];
                wm::afx::add(fx.bus, k, readLoop(fx.screech, p) * fx.scrVol[i] * 2.0f, fx.scrGlide[i].now);
                p += scrStep; if (p >= fx.screech.loopSize()) p = std::fmod(p, double(fx.screech.loopSize()));
            }
        }
        for (auto& sh : fx.shots) {
            const Pcm& c = fx.crash[sh.snd];
            if (sh.pos >= double(c.d.size())) continue;
            wm::afx::add(fx.bus, k, readOnce(c, sh.pos, true) * sh.gain * 2.0f, sh.pan);
            sh.pos += sh.step;
        }
    }
    fx.shots.erase(std::remove_if(fx.shots.begin(), fx.shots.end(), [&](const Fx::Shot& sh) { return sh.pos >= double(fx.crash[sh.snd].d.size()); }), fx.shots.end());
    // effects: depth (low shelf), presence (peak), harmonics above 5 kHz from the 2.5-5 kHz band (the samples have
    // nothing up there), then a small room under it all
    for (size_t k = 0; k < frames; ++k) {
        float v[2];
        for (int c = 0; c < 2; ++c) {
            float x = fx.presence[c].step(fx.low[c].step(fx.dcCut[c].step(fx.bus[k * 2 + size_t(c)])));
            const float band = fx.exHp[c].step(x);
            x += 0.5f * fx.exHp2[c].step(6000.0f * std::tanh(band / 6000.0f * 2.5f));
            v[c] = x;
        }
        float rl, rr;
        fx.room.step((v[0] + v[1]) * 0.5f * 0.12f, rl, rr);
        constexpr float kLevel = 0.7f;               // as loud as the game's own sound after the equaliser
        acc[k * 2] += (v[0] + rl) * gain * kLevel;
        acc[k * 2 + 1] += (v[1] + rr) * gain * kLevel;
    }
}

} // namespace sk

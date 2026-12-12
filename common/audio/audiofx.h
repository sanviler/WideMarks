// WideMarks: small audio tools shared by the remastered sound (sound.cpp) and music (music.cpp): interpolation of
// the game's 8-bit samples, RBJ biquads, a small Freeverb room, a soft limiter. Nothing depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace wm::afx {

constexpr double kPi = 3.14159265358979323846;

// 4-point cubic (Catmull-Rom) between the steps Paula plays as they are
inline float cubic(float y0, float y1, float y2, float y3, float t) {
    return y1 + 0.5f * t * (y2 - y0 + t * (2.0f * y0 - 5.0f * y1 + 4.0f * y2 - y3 + t * (3.0f * (y1 - y2) + y3 - y0)));
}

// 8-point Lanczos (a = 4) at fractional position t after y[3] (y[0..7] = samples i-3 .. i+4): band limited,
// cleaner than the cubic on the music's held notes
inline float lanczos8(const float* y, float t) {
    float sum = 0, wsum = 0;
    for (int k = 0; k < 8; ++k) {
        const double x = double(k - 3) - double(t);
        double w = 1.0;
        if (std::fabs(x) > 1e-6) { const double px = kPi * x; w = 4.0 * std::sin(px) * std::sin(px / 4.0) / (px * px); }
        sum += float(w) * y[k]; wsum += float(w);
    }
    return wsum != 0 ? sum / wsum : 0.0f;
}

// add v (Paula units: sample * volume * 2) to a stereo float buffer, linear pan 0 left - 256 right
inline void add(std::vector<float>& out, size_t k, float v, int pan) {
    out[k * 2] += v * float(256 - pan) / 256.0f;
    out[k * 2 + 1] += v * float(pan) / 256.0f;
}

// the same with a pan that moves (float, 0 left - 256 right): a voice following a car on the screen
inline void add(std::vector<float>& out, size_t k, float v, float pan) {
    out[k * 2] += v * (256.0f - pan) / 256.0f;
    out[k * 2 + 1] += v * pan / 256.0f;
}

// HI-RES / SUPER HI-RES of the Skidmarks games (one still view of the whole track for everybody): a car's place
// across the screen (0 = left edge, 1 = right edge) as a pan. At the edges the sound is almost only in that channel
// (16 / 240 of 256), in the middle in both; linear in between, so a car crossing the screen moves smoothly.
constexpr float kScreenSpread = 112.0f;
inline float screenPan(double across) {
    return 128.0f + float(std::clamp(across, 0.0, 1.0) - 0.5) * 2.0f * kScreenSpread;
}
// a pan gliding towards its target: one step per audio sample, time constant 40 ms (no jumps, no zipper noise)
struct PanGlide {
    float now = 128.0f;
    bool set = false;
    void reset(float to) { now = to; set = true; }
    float step(float target, float k) { if (!set) reset(target); now += (target - now) * k; return now; }
    static float coeff(int rate) { return 1.0f - std::exp(-1.0f / (0.040f * float(rate > 0 ? rate : 48000))); }
};

// back to 16 bits: the top is bent softly instead of cut
inline int16_t limit(float x) {
    constexpr float k = 22000.0f, room = 32767.0f - k;
    const float a = std::fabs(x);
    if (a <= k) return int16_t(std::lround(x));
    return int16_t(std::lround(std::copysign(k + room * std::tanh((a - k) / room), x)));
}

struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    float step(float x) { const float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void set(double b0_, double b1_, double b2_, double a0, double a1_, double a2_) {
        b0 = float(b0_ / a0); b1 = float(b1_ / a0); b2 = float(b2_ / a0); a1 = float(a1_ / a0); a2 = float(a2_ / a0);
    }
    void lowShelf(double rate, double f, double db) {
        const double A = std::pow(10, db / 40), w = 2 * kPi * f / rate, c = std::cos(w), s = std::sin(w), al = s / 2 * std::sqrt(2.0);
        const double sa = 2 * std::sqrt(A) * al;
        set(A * ((A + 1) - (A - 1) * c + sa), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sa),
            (A + 1) + (A - 1) * c + sa, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sa);
    }
    void peak(double rate, double f, double q, double db) {
        const double A = std::pow(10, db / 40), w = 2 * kPi * f / rate, c = std::cos(w), al = std::sin(w) / (2 * q);
        set(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void highShelf(double rate, double f, double db) {
        const double A = std::pow(10, db / 40), w = 2 * kPi * f / rate, c = std::cos(w), s = std::sin(w), al = s / 2 * std::sqrt(2.0);
        const double sa = 2 * std::sqrt(A) * al;
        set(A * ((A + 1) + (A - 1) * c + sa), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sa),
            (A + 1) - (A - 1) * c + sa, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sa);
    }
    void highPass(double rate, double f) {
        const double w = 2 * kPi * f / rate, c = std::cos(w), al = std::sin(w) / std::sqrt(2.0);
        set((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
};

// Freeverb: 4 combs and 2 all-passes a side, the right side a little longer
struct Room {
    struct Comb { std::vector<float> b; size_t i = 0; float store = 0;
        float step(float x, float fb, float damp) { const float y = b[i]; store = y * (1 - damp) + store * damp; b[i] = x + store * fb; if (++i >= b.size()) i = 0; return y; } };
    struct All { std::vector<float> b; size_t i = 0;
        float step(float x) { const float y = b[i]; b[i] = x + y * 0.5f; if (++i >= b.size()) i = 0; return y - x; } };
    Comb c[2][4]; All a[2][2];
    float feedback = 0.80f, damp = 0.45f;
    // size: delay lengths as a fraction of Freeverb's (1 = its room; 0.4 = a very short one)
    void setup(int r, float fb, float dm, float size = 1.0f) {
        feedback = fb; damp = dm;
        static const int comb[4] = {1116, 1277, 1422, 1557}, all[2] = {556, 341};
        for (int s = 0; s < 2; ++s) {
            for (int k = 0; k < 4; ++k) { c[s][k].b.assign(size_t(std::max(1.0f, float(comb[k] + 23 * s) * size * float(r) / 44100.0f)), 0.0f); c[s][k].i = 0; c[s][k].store = 0; }
            for (int k = 0; k < 2; ++k) { a[s][k].b.assign(size_t(std::max(1.0f, float(all[k] + 23 * s) * size * float(r) / 44100.0f)), 0.0f); a[s][k].i = 0; }
        }
    }
    void step(float in, float& l, float& r) {
        float o[2];
        for (int s = 0; s < 2; ++s) {
            float y = 0;
            for (auto& k : c[s]) y += k.step(in, feedback, damp);
            for (auto& k : a[s]) y = k.step(y);
            o[s] = y;
        }
        l = o[0]; r = o[1];
    }
};

} // namespace wm::afx

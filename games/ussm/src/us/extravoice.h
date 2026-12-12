// Ultimate SuperSkidMarks Recomp - a sound voice of the port, besides the four of Paula.
// With 3 and 4 human players the four Paula channels carry the engines (one per player) and the race loop writes
// their period and volume at every frame: a sound the program starts on one of them in the meantime is not heard.
// The countdown beeps are played here instead, from the sample in the game's own memory, as Paula would play
// it (8 bit samples, Paula's clock, the period and volume of the program), in the middle of the stereo picture,
// mixed into the sound of the frame. Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "amiga/machine.h"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace us {

class ExtraVoice {
public:
    // a sample in chip memory: start address, length in words, Paula period, volume 0-64 (played once)
    void play(uint32_t start, int words, int period, int volume) {
        start_ = start; left_ = std::max(0, words) * 2; period_ = std::max(period, 124); volume_ = std::clamp(volume, 0, 64);
        pos_ = 0; counter_ = 0; sample_ = 0;
    }
    bool active() const { return left_ > 0; }
    // adds the voice to the stereo samples (L, R) of a frame at `rate` Hz. Level: as two Paula channels (the program
    // plays the beep on two), each at the middle of the stereo picture.
    void mix(const amiga::Machine& m, std::vector<int16_t>& out, int rate) {
        if (left_ <= 0 || rate <= 0) return;
        constexpr double kPaulaClock = 3546895.0;
        const double cckPerSample = kPaulaClock / rate;
        for (size_t i = 0; i + 1 < out.size() && left_ > 0; i += 2) {
            counter_ -= cckPerSample;
            while (counter_ <= 0 && left_ > 0) {
                counter_ += period_;
                sample_ = int8_t(m.peek8(start_ + uint32_t(pos_)));
                ++pos_;
                --left_;
            }
            const int v = sample_ * volume_ * 2;          // two channels at the middle: (v/2 + v/2) * 2 per side
            out[i] = int16_t(std::clamp(int(out[i]) + v, -32768, 32767));
            out[i + 1] = int16_t(std::clamp(int(out[i + 1]) + v, -32768, 32767));
        }
    }
private:
    uint32_t start_ = 0;
    int left_ = 0, period_ = 428, volume_ = 0, pos_ = 0;
    double counter_ = 0;
    int sample_ = 0;
};

} // namespace us

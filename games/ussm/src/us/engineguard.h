// Ultimate SuperSkidMarks Recomp - the engine sound stops with the race.
// The engine of the player's car is a looped sample on Paula channels 0 and 3; the race loop sets its period and
// volume at every pass ($223C9C, writes from $223CAE). When the race ends (or Esc leaves it) the loop stops writing,
// but the sample keeps looping at its last volume until another sound takes the channel: on the next page the engine
// went on for a while (or for good, on channel 3). The port silences a channel that still plays the engine sample a
// few frames after the last write of the race loop, and gives it back as soon as anything else starts on it or the
// race loop runs again. The data of the game are untouched.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "amiga/cpu.h"
#include "amiga/machine.h"
#include <cstdint>

namespace us {

class EngineGuard {
public:
    // 2026-11-22 (0.2.1): the guard does not look at the program counter any more: in the statically recompiled
    // game the PC is only updated at the jumps, so the writes of the race loop were not recognised and the
    // engine went on over the results. Now: while the port draws a race (Renderer::render true) the sample that
    // plays most of the time on each channel is an engine (one channel per human player, 1-4); when the race picture ends, a channel that still
    // loops that sample is muted until another sound takes it or a race starts again.
    void install(amiga::Machine& m) { m_ = &m; }
    // after each frame; racing = the port drew a race in this frame
    void update(bool racing) {
        if (!m_) return;
        for (int c : {0, 1, 2, 3}) {
            // the replayers leave the channel on a "null" sample of one word (AUDxLC $10F8, AUDxLEN 1) between the
            // notes: it is never the engine. (0.2.8 feedback: it was the most frequent sample on the channels of a
            // race with music or with a long countdown, so the music stayed muted after the race until a sample
            // with another address was seen at the end of a frame: never, for a ProTracker-like replayer.)
            const uint32_t at = m_->channelStart(c);
            const uint32_t now = m_->customReg(uint32_t(0xA4 + c * 16)) >= kMinWords ? at : 0;
            if (racing) {
                if (!now) { m_->setChannelMute(c, false); wasRacing_ = true; continue; }
                if (now == cand_[c]) ++count_[c];
                else if (count_[c] == 0) { cand_[c] = now; count_[c] = 1; }
                else --count_[c];
                m_->setChannelMute(c, false);
                last_[c] = now;
                wasRacing_ = true;
                continue;
            }
            // 0.2.8 feedback: after an early Esc the most frequent sample of a channel could still be the countdown
            // beep while the engine looped on it (at the volume of the pages, 64): the sample on the channel at the
            // last frame of the race is muted too, until the channel starts something else
            if (wasRacing_) { lc_[c] = cand_[c]; lc2_[c] = last_[c]; last_[c] = 0; cand_[c] = 0; count_[c] = 0; }
            const bool held = (lc_[c] && at == lc_[c]) || (lc2_[c] && at == lc2_[c]);
            m_->setChannelMute(c, held);
            if (!held) { lc_[c] = 0; lc2_[c] = 0; }
        }
        if (!racing) wasRacing_ = false;
    }
private:
    static constexpr uint16_t kMinWords = 64;    // the engine samples are long (the engine: $7D9 words)
    amiga::Machine* m_ = nullptr;
    bool wasRacing_ = false;
    uint32_t lc_[4] = {0, 0, 0, 0}, lc2_[4] = {0, 0, 0, 0}, last_[4] = {0, 0, 0, 0}, cand_[4] = {0, 0, 0, 0};
    int count_[4] = {0, 0, 0, 0};
};

} // namespace us

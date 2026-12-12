// Ultimate SuperSkidMarks Recomp: the game's music (Sfx/tune.crn, an OctaMED MMD1 module unpacked by the game,
// played by Blitz Basic's MED library) remastered, as in SkidMarks Recomp (sk/music.h): the port follows the state of
// the game's player in the module's header (+42 block, +44 next line, +50 tick; $22FA48 = playing, $230D3A = the
// module, both cleared when the music stops: the race), reads the notes of the line just played and plays them itself
// with the same samples (8-point Lanczos interpolation instead of Paula's steps, the quiet 8-bit tails gently
// expanded down), each instrument with its own equaliser and its own place in the stereo picture (kick and basses
// in the centre, hi-hats, guitar, acid lines and loops on the two sides), a little presence, a touch of harmonics on
// top and a very short room. Paula's channels playing the music (audio group 1: the MED library at $22F000-$230FFF,
// us/loader.cpp) are muted meanwhile. Always on (roadmap 2026-11-28, point 3). Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <vector>

namespace amiga { class Machine; }

namespace us {

class Music {
public:
    // before a frame of the machine: REMASTERED mutes Paula's music channels (audio group 1) while the port plays
    // the music; CLASSIC puts them hard left / right as on an Amiga
    void before(amiga::Machine& m, bool remastered);
    // after a frame of the machine: the music added to out (stereo, interleaved, rate samples a second) with
    // REMASTERED; gain = music volume 0-256 (as Machine::setGroupGain). With CLASSIC it follows the game silently.
    void after(const amiga::Machine& m, std::vector<int16_t>& out, int rate, int gain, bool remastered);
    bool active() const { return active_; }

    struct State;
    Music();
    ~Music();
    Music(const Music&) = delete;
    Music& operator=(const Music&) = delete;

private:
    bool active_ = false;
    State* s_;
};

Music& music();

} // namespace us

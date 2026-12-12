// SkidMarks Recomp: the game's music (an OctaMED MMD1 module, Tune3.CRN, played by Blitz Basic's MED library) remastered.
//
// The game's MED player keeps its state in the module's header (+42 block, +44 next line, +50 tick of the line;
// $227CEC = playing, $228FDE = the module) and runs one tick a frame from the vertical blank; the game starts it
// at position 0, 6 or 7 (three pieces in one module: $227C5A). The port follows that state, reads the notes of the
// line the game has just played from the module and plays them itself: the same samples with interpolation instead
// of Paula's steps (8-point Lanczos, the quiet 8-bit tails gently expanded down), each instrument with its own
// equaliser and its own place in the stereo picture (bass, kick and snare in the centre, the rhythm and lead guitars
// on opposite sides), a little presence, a touch of harmonics on top and a very short room. Paula's channels playing
// the music (audio group 1, sk/loader.cpp) are muted meanwhile. Always on (2026-11-22): REMASTERED MODE switches only
// the graphics and the sound effects; the CLASSIC path below (Paula, full separation) is kept for the tools. Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <vector>

namespace amiga { class Machine; }

namespace sk {

class Music {
public:
    // before a frame of the machine (after Sound::before): REMASTERED mutes Paula's music channels while the port
    // plays the music; CLASSIC puts them hard left / right as on an Amiga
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

} // namespace sk

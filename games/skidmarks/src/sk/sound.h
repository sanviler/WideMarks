// SkidMarks Recomp: sound of the race beyond what the game plays on Paula.
//
// What the game does (Skidmarks AGA 1.06): engine of player 1 on Paula channel 0 and of player 2 on channel 3
// (in a 1 player race both play player 1's engine), period and volume from the speed of the car ($11A72-$11C22);
// one tyre screech on channel 1 for players 1 and 2 together (sound 13, volume rising while either skids:
// $114D2-$115B4), its pitch set by the surface of the track (-31836(a5), $217FC6: 200 tarmac, 480 dirt, 130 ice);
// a crash on channel 2 when any car hits another (sound 10-12, $138CC); beeps of the start on channels 1 and 2
// (sound 4). The computer's cars have no engine sound. Paula channels 0 and 3 are on the left, 1 and 2 on the right.
//
// What the port does, always with the game's own samples:
//  - REMASTERED MODE off (CLASSIC) and on: each player's sounds on his side of the screen (players 1 and 3 on the
//    left, 2 and 4 on the right; one player: in the centre), engines and screeches of players 3 and 4 (the game has
//    none) and one screech per player instead of the shared one, as the game would play them, the crashes of the
//    players on their side; the beeps in the centre. CLASSIC has no sound of the computer's cars (the game plays
//    their crashes anywhere on the track, also off the screen);
//  - REMASTERED MODE on: the samples played with interpolation instead of Paula's steps, a little more presence and
//    depth (equaliser, a touch of harmonics on top, a small room reverb), the engines and screeches of the
//    computer's cars heard as they come near a player and fade as they go away (on the side of the nearest player),
//    their crashes only inside a player's view, on the side of that view (one player: where it is on the screen).
//  - HI-RES and SUPER HI-RES (one still view of the whole track for everybody; 0.9.3, request of the user): every
//    car's engine, screech and crash is placed where the car is on the screen, left edge = left channel, right edge
//    = right channel, gliding as the car moves (not the player's side: everybody sees every car on one picture).
// Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <vector>

namespace amiga { class Machine; }

namespace sk {

class Sound {
public:
    struct Settings {
        int players = 1;            // human players of the race (cars 0 .. players - 1)
        bool remastered = false;    // REMASTERED MODE
        int gain = 256;             // effects volume, 0-256 as Machine::setGroupGain
        bool wholeTrack = false;    // HI-RES / SUPER HI-RES: the sounds placed where each car is on the screen
    };
    // before a frame of the machine: placement and muting of the Paula channels
    void before(amiga::Machine& m, const Settings& s);
    // after a frame of the machine: the port's voices added to out (stereo, interleaved, rate samples a second)
    void after(const amiga::Machine& m, std::vector<int16_t>& out, int rate, const Settings& s);
    // the game: car `car` hit another one and the game starts crash sound `snd` (the patch at $138CC)
    void crash(int car, int snd) { if (car >= 0 && car < 4) { crashes_ |= 1u << car; crashSnd_[car] = snd; ++crashesSeen; } }
    unsigned crashesSeen = 0;      // diagnostics (skrun)
    // the race is over (its state word -32080(a5) left 16 after racing): the cars drive to their places; Esc shows
    // the standings, F10 runs the race again (game_main.cpp: buttons 2 and 3 of player 1 then do the same)
    bool raceOver() const { return over_; }

    // the game's formula for a car record: Paula period and volume (0-64) of its engine
    static void engineOf(const amiga::Machine& m, uint32_t rec, int& period, int& volume);

    struct Fx;                      // voices and effects of REMASTERED MODE (sound.cpp)
    Sound();
    ~Sound();
    Sound(const Sound&) = delete;
    Sound& operator=(const Sound&) = delete;

private:
    // the game's samples (Paula sound table at -32560(a5): 16 bytes per sound)
    struct Sample { uint32_t ptr = 0, len = 0, loop = 0, loopLen = 0; };
    bool sample(const amiga::Machine& m, int n, Sample& out) const;
    bool playing(const amiga::Machine& m, int ch, int sound) const;     // channel ch was given sound n
    double enginePos_[4] = {}, screechPos_[4] = {};
    double screech_[4] = {};                 // per car, as the game's shared one (-31816(a5)): +3 while skidding, -2
    uint32_t crashes_ = 0;
    int crashSnd_[4] = {};
    bool race_ = false;
    int raceFrames_ = 0;
    bool musicStopped_ = false;   // the game's music player was seen stopped during this race
    static constexpr int kStateRacing = 16;  // -32080(a5) while the cars race (14 when it is over)
    bool racedState_ = false;     // the race was seen running (state 16) since the race view started
    bool over_ = false;           // ... and then over: every sound effect off until the next race
    bool wasWhole_ = false;       // the last frame was a HI-RES / SUPER HI-RES view (the pans start again on a change)
    std::vector<float> acc_;                 // the frame's sound while the voices are added
    Fx* fx_;
};

Sound& sound();                     // the one the patches report to

} // namespace sk

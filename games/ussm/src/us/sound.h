// Ultimate SuperSkidMarks Recomp: the sound of the race, each player's car on his side of the picture, and the
// tyre screech with the pitch of the track's surface (dirt, tarmac, ice). The same approach as SkidMarks Recomp.
//
// What the game does in a race:
//  - a channel table (-32258(a5), 16 bytes per Paula channel: +0 the car record of a human player or 0, +4/+6 the
//    sound playing / asked for, +8 frames left, +10 channel mask, +12 the AUDxPER register): one channel per human
//    player. On it the engine of his car loops (sound 1, period and volume from his speed, every frame) and a crash
//    or the horn interrupts it for 9 frames ($215546-$2157B8). Paula: channels 0 and 3 on the left, 1 and 2 on the
//    right, whoever the player is: with one player his whole car was on the left.
//  - one screech for the human players together on channel 3 (not with 4 players: an engine is there): sound 5
//    (Sfx/screech3.iff, period 499) looped from the start ($2150CA), its volume -31504(a5) +6 for each human car that
//    skids (record +174 > $1EB8 and +122 = 0), -2 per frame, 0-40, written to AUD3VOL ($215806). The same pitch
//    on every track. Skidmarks changes it by the surface (-31836(a5): 200 tarmac, 480 dirt, 130 ice), from a type
//    in the track's header that Ultimate Super Skidmarks still has but never reads.
//  - the countdown beeps on channels 1 and 2 (sound 4; with 3-4 players the port plays them: us/extravoice.h).
//
// What the port does, always with the game's own samples played as Paula plays them:
//  - each player's channel on his side: players 1 and 3 on the left, 2 and 4 on the right; one player in the centre.
//    The beeps and anything that is not a player's in the centre.
//  - one screech per human player instead of the shared one (also with 4 players, where the game has none), on his
//    side, with the game's envelope for his car alone, at the period of the surface: the game's period for tarmac,
//    x 480/200 on dirt, x 130/200 on ice (the ratios of Skidmarks). Channel 3 keeps running as the game drives it but
//    is not heard while it plays the screech.
//  - HI-RES and SUPER HI-RES (one still view of the whole track for everybody; 0.7.7, request of the user): each
//    player's channel (engine, crashes, horn) and his screech placed where his car is on the screen, left edge = left
//    channel, right edge = right channel, following the car frame by frame (not the player's side).
// The surface of each of the 24 tracks: us::trackSurface. The track of the race is recognised from its bitplanes in
// memory (us/remaster.h). Outside a race nothing changes. Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <vector>

namespace amiga { class Machine; }

namespace us {

enum class Surface { Tarmac, Dirt, Ice };
Surface trackSurface(int track);                 // track 0-23 (page track / 6, SELECT #(track % 6 + 1))
const char* surfaceName(Surface s);

class Sound {
public:
    // the port draws a race now (us/render.h): set by the picture, read before the next frame of the machine
    void setRacing(bool on) { racing_ = on; }
    // the port draws the HI-RES view of the whole track: track pixel `left` at the left edge, `width` track pixels
    // across (us::Renderer::camLeft, the width of the picture); whole = false in the other views
    void setScreen(bool whole, double left, double width) { scrLeft_ = left; scrWidth_ = width; whole_ = whole; }
    // before a frame of the machine (after Music::before, which sets every mute): stereo places and mutes
    void before(amiga::Machine& m);
    // after the frame: the screeches added to out (stereo, interleaved, rate samples a second)
    void after(const amiga::Machine& m, std::vector<int16_t>& out, int rate);
    int track() const { return track_; }          // diagnostics: the track recognised, -1 none
    int period() const { return period_; }        // diagnostics: the screech period, 0 = none
private:
    std::atomic<bool> racing_{false};
    std::atomic<bool> whole_{false};
    std::atomic<double> scrLeft_{4.0}, scrWidth_{1016.0};
    double glide_[4] = {};                        // HI-RES: the pan of each player, following his car
    bool glided_ = false;                         // glide_ holds the pans of this race's view
    bool on_ = false;                             // a race: the voices are played
    bool panned_ = false;                         // the pans were changed (put back after the race)
    int players_ = 0;
    int track_ = -1;
    uint32_t start_ = 0;                          // the screech sample and its length in bytes
    int bytes_ = 0;
    int period_ = 0, gain_ = 256;
    double vol_[4] = {};                          // the screech of each human car, as the game's shared one
    int pan_[4] = {};
    int panFrom_[4] = {};                         // pan_ of the frame before (after() glides from it to pan_)
    uint16_t lastPass_ = 0;
    double counter_[4] = {};
    int pos_[4] = {}, sample_[4] = {};
};

Sound& sound();

} // namespace us

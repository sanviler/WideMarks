// SkidMarks Recomp: what the port knows about the running game (set by the routines called from the patched program)
// and what it asks of it. No program address is hooked: the program is patched to call these routines.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace amiga { class Machine; }

namespace sk {

struct Tag;                      // this game on amiga::Machine (Machine::bootGame<Tag>)
void useMachine();               // selects it: before Machine::boot

struct Game {
    uint32_t a5 = 0;             // base of the program's variables (Blitz Basic globals)
    uint64_t syncs = 0;          // passes through the "wait for the next frame" routines (VWait, WaitTOF, Delay)
    uint64_t menuFrame = 0;      // machine frame of the last pass of the menu loop
    int menuPage = -1;           // page of the original menus: $B title, 5 car selection, 8 options
    // asked by the port's main menu, carried out at the next pass of the menu loop on the title page
    enum class Request { None, Start1, Start2, SelectCar, Options } request = Request::None;
    // set when a request changes the page (car selection, options): passes of the menu loop still to wait before the
    // new page is shown, so that no half-drawn page (or the title page of the original) is ever seen
    int pageChange = 0;
    int titleHold = 0;           // the same when the program comes back to the title page
    // set when a race is started from the main menu: the last picture of the menu stays until the program leaves
    // title screen (its copper list is replaced)
    bool leavingTitle = false;
    uint64_t leaveFrame = 0;
    uint32_t leaveCopper = 0;
    uint64_t leaveSeen = 0;      // frame in which the new copper list was set (it is shown from the next one)
    // where the track file in use was loaded (chip memory): the native renderer reads the track from there
    uint32_t trackBase = 0;
    // passes of the race loop (one per frame, as on an A1200): counted while the application says the race is shown,
    // for the smoothing of the picture (sk::Renderer). raceTwoFrames: one pass every 2 frames, as on an A500 -
    // half the speed of the A1200 version: tried in 0.5.2 and dropped, kept only for the tools (SK_PACE2).
    bool inRace = false;
    bool raceTwoFrames = false;
    bool vwaitExtended = false;
    uint64_t passes = 0;
    uint64_t passFrame = 0;      // machine frame of the last one
    // Three and four players. The original drives at most two cars from the players (and two more over the serial
    // link); the port starts a 2UP race and drives cars 2 and 3 itself: bit i of humanCars = car i takes its
    // steering and throttle from pads[i] (set by the application every frame) instead of the computer.
    // The controls of a car are read by two routines of the game ($13DA4 steering, $13FC4 throttle) for the car
    // in -32364(a5); a car's kind of control is its record +118 (0 waiting to join, 1 port 1 + cursor keys,
    // 2 keyboard, 4 port 0, 5 serial link, 6 computer, 7 replay).
    int humanCars = 0;
    // x: -1 left, 1 right; y: -1 up, 1 down (brake, reverse); present: the player has a device of his own
    struct Pad { int x = 0, y = 0; bool fire = false, present = false; };
    Pad pads[4];
    // The shadow of each car as the game computes it ($759C, every pass, also for the cars outside its views): a
    // quadrilateral in the car's sprite picture, x in hires pixels (0-63), y in rows (the car in rows 0-31); it
    // turns and tilts with the car and follows the ground in jumps. buf: the picture it was drawn into (+140).
    struct ShadowQuad { uint32_t buf = 0; int x[4] = {}, y[4] = {}; bool valid = false; };
    ShadowQuad shadow[4];
    // The part of the track each player's view shows (track pixels, as the car records +64 / +68), written by the
    // renderer at every picture of the race; frame = the machine's frame it was drawn at (0 = none yet). The sound
    // hears the crashes of the computer's cars only inside them.
    struct ViewBox { double x = 0, y = 0, w = 0, h = 0; uint64_t frame = 0; };
    ViewBox views[4];
    // pace
    uint64_t paceSyncs = 0;
    int paceIdle = 0;
};
Game& game();

constexpr int kPageTitle = 0xB;
// true while the original title page waits for a choice: the port shows its own main menu over it
bool onTitleMenu(const amiga::Machine& m);
// the kind of car each of the four cars is (0 Porsche, 1 Camaro, 2 pick-up, 3 buggy): car record +158, changed by
// the players on the SELECT CAR page. 0-3 in order while the records are not there yet.
void carTypes(const amiga::Machine& m, int types[4]);
// a car waiting over the grid at the start of a race (kind of control 0: its player has not pressed fire yet)
bool carWaiting(const amiga::Machine& m, int car);
// true while the program draws the page asked by the main menu: the port keeps showing its last picture
bool pageChanging(const amiga::Machine& m);
// CPU speed for the next frame: `base` while the game waits for the frames (menus, race), `boost` while it
// computes without waiting (loading and preparing cars and tracks)
int paceSpeed(int base, int boost);
constexpr int kCpuBase = 8;      // the race loop of the original always fits in one frame (as on a fast Amiga)

} // namespace sk

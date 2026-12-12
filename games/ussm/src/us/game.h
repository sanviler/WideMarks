// Ultimate SuperSkidMarks Recomp: what the port knows about the running game (set by the routines called from the
// patched program) and what it asks of it. No program address is hooked: the program is patched to call these routines.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace amiga { class Machine; }

namespace us {

struct Tag;                      // this game on amiga::Machine (Machine::bootGame<Tag>)
void useMachine();               // selects it: before Machine::boot

struct Game {
    uint32_t a5 = 0;             // base of the program's variables (Blitz Basic globals)
    uint64_t syncs = 0;          // passes through the "wait for the next frame" routines (VWait, WaitTOF, Delay)
    // the race display of the main menu (gadget 16) in three steps: LO-RES (or SPLIT SCREEN), HI-RES and
    // SUPER HI-RES. The game knows the first two only: SUPER HI-RES is its HI-RES drawn by the port with the
    // remastered tracks and cars (0.5.0: no CLASSIC / REMASTERED switch any more, the menus are always the 16:9 ones)
    bool superHires = false;
    // SUPER HI-RES offered only when the first start made every remastered track (install.ini tracks=done; roadmap
    // 10, decision of the user 2026-12-12): otherwise the race display is LO-RES (SPLIT SCREEN) / HI-RES only
    bool superHiresOffered = true;
    bool esc = false;            // Esc was pressed and no menu has used it yet
    int pageDir = 1;             // track pages: -1 previous, 1 next, 0 the current one again (one read only, then 1)
    bool pageAuto = false;       // the next page change is the one of the opening of the track selection
    int lastList = -1;           // menu page (gadget list) of the last pass through the menu loop
    int tracksFrom = -1;         // the page the track selection was opened from (0 main menu, 7 leaderboard)
    bool leaveBoard = false;     // Esc left a track selection opened from the leaderboard: the leaderboard exits
    uint16_t menuButtons = 0;    // buttons that activated the last gadget of the menus (bit 0 left / fire, bit 1 right)
    // the display options of the main menu (LINK = display mode, README = resolution): the port fills them in
    // before the start and applies them when `changed` is set
    struct Display {
        int mode = 0;                          // 0 window, 1 fullscreen (a borderless window as large as the desktop)
        int res[2] = {0, 0};                   // resolution chosen for the window and for fullscreen
        std::vector<std::string> names[2];     // the resolutions offered ("1280 X 720"), window and fullscreen
        bool changed = false;
    } display;
    bool readmeKey = false;      // F1 was pressed (the port): on the main menu it opens the README page
    bool readme = false;         // the README event (gadget 5, its button is RESOLUTION now) goes through once
                                 // (F1, or the README button of the main menu: gadget 4, once SETUP MODEM)
    int pads = -1;               // controllers found (JOYSTICK 1-4); -1 = not known (tools): all offered
    bool debugPlayers = false;   // tests (ini debug_players=on, --debug-players): JOYSTICK 3 and 4 named DEBUG 1 and
                                 // DEBUG 2 and offered without controllers (keys 1 and 2 accelerate), no KEYPAD;
                                 // the other controls as usual (up to 4 humans with any pads)
    // the vehicles in reserve (the flying ones: Chopper, Helicopter, Jet, Ufo, X-Wing; decision at 0.9.0) are offered
    // in SELECT CARS only with reserve_vehicles=on in the ini; the extras without a model never (us/amios.cpp)
    bool reserveVehicles = false;
    uint8_t pcKeys = 0;          // keys of the PC that the race reads too (kPc...)
    // the countdown beep with 3-4 human players (Paula's channels carry the engines): played by the port
    // (us/extravoice.h); set by the program's call, taken by the port
    struct Beep { uint32_t start = 0; int words = 0, period = 0, volume = 0; bool pending = false; } beep;
    std::vector<std::string> vehicles;   // the Vehicles/<name>.set files in the order the program reads them at the
                                         // start (lower case): its list of vehicles, -32674(a5) indexes it in SELECT CARS
    // a gadget released for the player by the port (the remastered leaderboard: its buttons gave the library no event,
    // 0.4.1 feedback): list and slot, taken by the next pass of the program through the menu library
    int forceList = -1, forceSlot = -1;
    // the race over for player 1: button 3 of his controller (or F10) = race again (2026-11-30, as F10 in SkidMarks
    // Recomp): Esc ends the race and the leaderboard that opens takes RACE AGAIN at once (us/loader.cpp)
    bool raceAgain = false;
    // the second button of a controller on a cycle (0.4.4 feedback): the port holds the fire button and the
    // release counts as the right mouse button (one value back); taken by the library's release (native 2)
    bool padBack = false;
    // "back" held right now (right mouse button, or the controller's second button on a cycle), and the frame of
    // the last release seen by the library (native 2): the car of SELECT CARS changes when the button is pressed,
    // before that release, so it reads the button held then (the value of the previous click made it go the
    // wrong way)
    bool backNow = false;
    uint64_t menuButtonsFrame = 0;
    // the direction held on each controller (JOYSTICK 1-4: -1 left, 0, 1 right), read by the horn (native 20):
    // the horn no longer stops the steering
    int padDir[4] = {0, 0, 0, 0};
    uint32_t lastTrackBmp = 0;   // bitmap of the track of the last race drawn by the port (us/render.h)
    // pace
    uint64_t paceSyncs = 0;
    int paceIdle = 0;
};
Game& game();
// a vehicle of the Vehicles folder (file name without extension, any case) the game does not get to see
bool hiddenVehicle(const std::string& name);
constexpr uint8_t kPcAccelerate = 1, kPcBrake = 2, kPcHorn = 4;   // Right Ctrl, Right Shift, "-" / keypad 0

// texts of the display options (Blitz strings in the private area): DISPLAY MODE (gadget 11), RESOLUTION (gadget 5)
constexpr uint32_t kDisplayText = 0x400900, kResolutionText = 0x400940;
void writeDisplayTexts(amiga::Machine& m);
void setGadgetText(amiga::Machine& m, uint32_t gadget, uint32_t blitzText);

// the gadget the fire button acts on (list + 22 of the active list) changes a value in steps (a cycle: type 1 with
// 2 or more values, DISPLAY MODE and RESOLUTION of the main menu, the controls of SETUP PLAYERS, the car pictures of
// SELECT CARS): the second button of a controller steps it back
bool focusIsCycle(amiga::Machine& m, uint32_t a5);

// the keyboard (ARROW KEYS or KEYPAD) is the control of a player other than `player` (SETUP PLAYERS)
bool keyboardTaken(amiga::Machine& m, uint32_t a5, int player);
// human players on joysticks that are not connected: the keyboard, if free
void checkControls(amiga::Machine& m, uint32_t a5);

// CPU speed for the next frame: `base` while the game waits for the frames (menus, race), `boost` while it
// computes without waiting (loading and preparing cars and tracks)
int paceSpeed(int base, int boost);
constexpr int kCpuBase = 3;           // about a CD32 / A1200 (68020 at 14 MHz) for this game

} // namespace us

// SkidMarks Recomp: the main menu of the PC version, shown in place of the title page of the original ("1UP / 2UP /
// SELECT CAR / OPTIONS"). Drawn into the picture of the title screen (logo and background are the game's own).
// Nothing here depends on SDL: the application feeds keys and the list of devices, and carries out the actions.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "formats/palette.h"
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace sk {

constexpr int kMaxPlayers = 4;

// what the menu edits (kept by the application, saved in widemarks.ini)
struct MenuSettings {
    int players = 1;                                   // human players, 1-4
    int controller[kMaxPlayers] = {0, 0, 0, 0};        // index into devices
    std::vector<std::string> devices;                  // names of the controllers found by the system, then "KEYBOARD"
    int trackSet = 0;                                  // 0 = track set 1, 1 = track set 2 (the two track disks of the original)
    std::vector<std::pair<int, int>> resolutions;      // width, height
    int resolution = 0;                                // index into resolutions
    int display = 0;                                   // 0 window, 1 fullscreen (a borderless window over the desktop, as USSM)
    int music = 100, sfx = 100;                        // volumes, 0-100
    // RACE VIEW (0.9.0, as Ultimate SuperSkidMarks Recomp): 0 = LO-RES with 1 player / SPLIT SCREEN with 2-4 (the views
    // that follow the cars, original graphics), 1 = HI-RES (the whole track on the screen for everybody, original
    // graphics, cars at half size), 2 = SUPER HI-RES (HI-RES with the 4x tracks and the new car models)
    int raceView = 0;
    // SUPER HI-RES offered only when the first start made every remastered track (install.ini tracks=done; roadmap
    // 10, decision of the user 2026-12-12): otherwise RACE VIEW is LO-RES (SPLIT SCREEN) / HI-RES only
    bool superHiresOffered = true;
    std::string remasterNote;                          // why the SUPER HI-RES graphics are (partly) missing, "" if complete
};

class MainMenu {
public:
    enum Item { ItStart, ItPlayers, ItPad1, ItPad2, ItPad3, ItPad4, ItCar, ItOptions, ItTracks, ItRaceView, ItResolution, ItDisplay,
                ItMusic, ItSfx, ItQuit, ItCount };
    enum class Key { Up, Down, Left, Right, Accept, Back };
    enum class Action { None, Start, SelectCar, Options, Quit, Video, Audio, Input, Tracks, RaceView };
    int focus = ItStart;
    bool confirmQuit = false, quitYes = false;        // the "QUIT GAME?" pop-up is open; its choice
    // START RACE with more players than the controllers allow: a pop-up warns that some cars cannot be driven and
    // asks whether to start anyway (YES / NO, the choice in quitYes): the race can be started to see the views
    bool confirmStart = false;
    std::string notice;                                // a line under the menu

    // Human players and controllers: keyboard only = 1 player; 1 controller = up to 2; 2 controllers = up to 3;
    // 3 or more = up to 4 (one player may use the keyboard). Any number can be chosen; when there
    // are not enough controllers a warning stays under the menu and START RACE asks for a confirmation (confirmStart).
    static int controllers(const MenuSettings& s);
    static int allowedPlayers(const MenuSettings& s);
    static int controllersNeeded(int players) { return players - 1; }
    std::string warning(const MenuSettings& s) const;
    // the line shown under the menu (the warning first), and whether it is shown at this moment (it flashes for a
    // while after START RACE was refused)
    std::string message(const MenuSettings& s) const { const std::string w = warning(s); return w.empty() ? notice : w; }
    bool messageShown() const { const double t = now - refusedAt; return t < 0 || t > kFlash || std::fmod(t, 0.24) < 0.14; }
    bool messageFlashing() const { const double t = now - refusedAt; return t >= 0 && t <= kFlash; }
    double now = 0;                                    // seconds, set by the application every frame
    double refusedAt = -100;                           // when START RACE was refused
    static constexpr double kFlash = 1.6;

    Action key(Key k, MenuSettings& s);
    // the entries as drawn (labels, values, state): used by draw() and by the remastered menu (menugfx.h)
    struct Row { std::string label, value; bool action = false, on = true, focused = false; int level = -1; };   // level: volume 0-100
    std::vector<Row> rows(const MenuSettings& s) const;
    // layout in the 640 x 560 page
    static constexpr int kRowY = 160, kRowPitch = 21, kLabelX = 36, kValueX = 232, kArrowRX = 588;
    // frame: the picture of the title screen, w x h (640 x 560); the area of the original entries is redrawn
    void draw(std::vector<dm::Rgb>& frame, int w, int h, const MenuSettings& s) const;
    // gives every active player a different device when there are enough of them
    static void assignDevices(MenuSettings& s);
    // the name of a race view for the number of players (LO-RES / SPLIT SCREEN, HI-RES, SUPER HI-RES)
    static const char* raceViewName(int view, int players);
    bool enabled(int item, const MenuSettings& s) const;          // the entry can be chosen (the mouse too)

private:
    void cycleDevice(MenuSettings& s, int player, int dir) const;
};

} // namespace sk

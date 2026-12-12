// WideMarks: the devices the players drive with. Every game controller or joystick found by the system, then the
// keyboard (arrow keys = directions, Right Ctrl = fire, Right Shift = brake / back).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <SDL.h>
#include <string>
#include <vector>

namespace wm {

class Pads {
public:
    struct State { bool up = false, down = false, left = false, right = false, fire = false, brake = false, horn = false; };

    Pads() { for (int i = 0; i < SDL_NumJoysticks(); ++i) open(i); }
    ~Pads() { for (Pad& p : pads_) close(p); }
    Pads(const Pads&) = delete;
    Pads& operator=(const Pads&) = delete;

    // joysticks added or removed; true if the list of devices changed
    bool handleEvent(const SDL_Event& ev) {
        if (ev.type == SDL_JOYDEVICEADDED) { const size_t n = pads_.size(); open(ev.jdevice.which); return pads_.size() != n; }
        if (ev.type == SDL_JOYDEVICEREMOVED) {
            for (size_t i = 0; i < pads_.size(); ++i)
                if (pads_[i].id == ev.jdevice.which) { close(pads_[i]); pads_.erase(pads_.begin() + long(i)); return true; }
        }
        return false;
    }

    int count() const { return int(pads_.size()) + 1; }            // controllers + keyboard
    int keyboard() const { return int(pads_.size()); }
    // names for the menu: the controllers as the system calls them (a number is added to equal names), "KEYBOARD"
    std::vector<std::string> names() const {
        std::vector<std::string> v;
        for (size_t i = 0; i < pads_.size(); ++i) {
            const int ord = ordinal(i);
            int same = 0;
            for (const Pad& q : pads_) if (q.name == pads_[i].name) ++same;
            v.push_back(same > 1 ? pads_[i].name + " " + std::to_string(ord + 1) : pads_[i].name);
        }
        v.push_back("KEYBOARD");
        return v;
    }
    // saved in the settings: "keyboard" or "pad:<model>:<n-th of that model>", so a choice survives another USB order
    std::string id(int device) const {
        if (device < 0 || device >= int(pads_.size())) return "keyboard";
        return "pad:" + pads_[size_t(device)].guid + ":" + std::to_string(ordinal(size_t(device)));
    }
    int find(const std::string& id) const {                         // -1: not connected
        if (id == "keyboard") return keyboard();
        for (size_t i = 0; i < pads_.size(); ++i) if (this->id(int(i)) == id) return int(i);
        return -1;
    }

    State read(int device) const {
        State s;
        if (device == keyboard()) {
            const Uint8* kb = SDL_GetKeyboardState(nullptr);
            s.up = kb[SDL_SCANCODE_UP];
            s.down = kb[SDL_SCANCODE_DOWN];
            s.left = kb[SDL_SCANCODE_LEFT];
            s.right = kb[SDL_SCANCODE_RIGHT];
            s.fire = kb[SDL_SCANCODE_RCTRL];
            s.brake = kb[SDL_SCANCODE_RSHIFT];
            return s;
        }
        if (device < 0 || device >= int(pads_.size())) return s;
        const Pad& p = pads_[size_t(device)];
        if (p.gc) {
            const int ax = SDL_GameControllerGetAxis(p.gc, SDL_CONTROLLER_AXIS_LEFTX), ay = SDL_GameControllerGetAxis(p.gc, SDL_CONTROLLER_AXIS_LEFTY);
            s.left = SDL_GameControllerGetButton(p.gc, SDL_CONTROLLER_BUTTON_DPAD_LEFT) || ax < -16000;
            s.right = SDL_GameControllerGetButton(p.gc, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || ax > 16000;
            s.up = SDL_GameControllerGetButton(p.gc, SDL_CONTROLLER_BUTTON_DPAD_UP) || ay < -16000;
            s.down = SDL_GameControllerGetButton(p.gc, SDL_CONTROLLER_BUTTON_DPAD_DOWN) || ay > 16000;
            s.fire = SDL_GameControllerGetButton(p.gc, SDL_CONTROLLER_BUTTON_A);
            s.brake = SDL_GameControllerGetButton(p.gc, SDL_CONTROLLER_BUTTON_B);
            s.horn = SDL_GameControllerGetButton(p.gc, SDL_CONTROLLER_BUTTON_X);
        } else {                                                    // a plain joystick: first hat or first two axes, button 0
            const Uint8 hat = SDL_JoystickNumHats(p.js) > 0 ? SDL_JoystickGetHat(p.js, 0) : 0;
            const int ax = SDL_JoystickNumAxes(p.js) > 0 ? SDL_JoystickGetAxis(p.js, 0) : 0;
            const int ay = SDL_JoystickNumAxes(p.js) > 1 ? SDL_JoystickGetAxis(p.js, 1) : 0;
            s.left = (hat & SDL_HAT_LEFT) || ax < -16000;
            s.right = (hat & SDL_HAT_RIGHT) || ax > 16000;
            s.up = (hat & SDL_HAT_UP) || ay < -16000;
            s.down = (hat & SDL_HAT_DOWN) || ay > 16000;
            s.fire = SDL_JoystickNumButtons(p.js) > 0 && SDL_JoystickGetButton(p.js, 0);
            s.brake = SDL_JoystickNumButtons(p.js) > 1 && SDL_JoystickGetButton(p.js, 1);
            s.horn = SDL_JoystickNumButtons(p.js) > 2 && SDL_JoystickGetButton(p.js, 2);
        }
        return s;
    }
    // the device that sent a joystick or controller event (by its instance id), -1 if none
    int deviceOf(SDL_JoystickID which) const {
        for (size_t i = 0; i < pads_.size(); ++i) if (pads_[i].id == which) return int(i);
        return -1;
    }
    // the keys of the keyboard controller: never keys of the game (the game itself drives a car with the arrow
    // keys and makes a waiting car a "keyboard" car with Ctrl; with these keys the keyboard is only a controller)
    static bool isJoystickKey(SDL_Scancode sc) {
        switch (sc) {
            case SDL_SCANCODE_UP: case SDL_SCANCODE_DOWN: case SDL_SCANCODE_LEFT: case SDL_SCANCODE_RIGHT:
            case SDL_SCANCODE_RCTRL: case SDL_SCANCODE_RSHIFT: return true;
            default: return false;
        }
    }

private:
    struct Pad { SDL_JoystickID id = -1; SDL_GameController* gc = nullptr; SDL_Joystick* js = nullptr; std::string guid, name; };
    std::vector<Pad> pads_;

    int ordinal(size_t i) const { int o = 0; for (size_t j = 0; j < i; ++j) if (pads_[j].guid == pads_[i].guid) ++o; return o; }
    static void close(Pad& p) { if (p.gc) SDL_GameControllerClose(p.gc); else if (p.js) SDL_JoystickClose(p.js); p.gc = nullptr; p.js = nullptr; }
    void open(int deviceIndex) {
        const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(deviceIndex);
        for (const Pad& p : pads_) if (p.id == id) return;
        Pad p;
        if (SDL_IsGameController(deviceIndex)) {
            p.gc = SDL_GameControllerOpen(deviceIndex);
            p.js = p.gc ? SDL_GameControllerGetJoystick(p.gc) : nullptr;
        }
        if (!p.js) p.js = SDL_JoystickOpen(deviceIndex);
        if (!p.js) return;
        p.id = SDL_JoystickInstanceID(p.js);
        char buf[64] = {};
        SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(p.js), buf, sizeof buf);
        p.guid = buf;
        const char* n = p.gc ? SDL_GameControllerName(p.gc) : SDL_JoystickName(p.js);
        p.name = n && *n ? n : "Joystick";
        pads_.push_back(p);
    }
};

} // namespace wm

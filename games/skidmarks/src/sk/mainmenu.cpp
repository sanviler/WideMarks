// SkidMarks Recomp: main menu of the PC version (see mainmenu.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "sk/mainmenu.h"
#include "ui/options_panel.h"
#include <algorithm>
#include <cctype>

namespace sk {

namespace {
constexpr int kScale = 2;
const char* const kDisplayNames[2] = {"WINDOW", "FULLSCREEN"};     // (0.9.0: FULLSCREEN = borderless over the desktop)

std::string upper(std::string s, size_t max) {
    for (auto& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    if (s.size() > max) s.resize(max);
    return s;
}
std::string bar(int v) { return std::string(size_t(v / 10), '#') + std::string(size_t(10 - v / 10), '.') + " " + std::to_string(v) + "%"; }
} // namespace

int MainMenu::controllers(const MenuSettings& s) {
    int n = 0;
    for (const auto& d : s.devices) n += d != "KEYBOARD";
    return n;
}

int MainMenu::allowedPlayers(const MenuSettings& s) {
    const int c = controllers(s);
    return std::min(c + 1, kMaxPlayers);          // the keyboard is one more device
}

std::string MainMenu::warning(const MenuSettings& s) const {
    if (s.players <= allowedPlayers(s)) return {};
    const int more = controllersNeeded(s.players) - controllers(s);
    return "CONNECT AT LEAST " + std::to_string(more) + " MORE CONTROLLER" + (more > 1 ? "S" : "") + " TO PLAY WITH " + std::to_string(s.players) + " PLAYERS";
}

bool MainMenu::enabled(int item, const MenuSettings& s) const {
    if (item >= ItPad1 && item <= ItPad4) return item - ItPad1 < s.players;
    if (item == ItResolution) return s.display == 0 && !s.resolutions.empty();
    return true;
}

void MainMenu::assignDevices(MenuSettings& s) {
    const int n = int(s.devices.size());
    if (n <= 0) return;
    std::vector<bool> used(size_t(n), false);
    for (int p = 0; p < s.players; ++p) {
        int& d = s.controller[p];
        d = std::clamp(d, 0, n - 1);
        if (used[size_t(d)])
            for (int k = 0; k < n; ++k) if (!used[size_t(k)]) { d = k; break; }
        used[size_t(d)] = true;
    }
}

void MainMenu::cycleDevice(MenuSettings& s, int player, int dir) const {
    const int n = int(s.devices.size());
    if (n <= 0) return;
    auto taken = [&](int d) { for (int p = 0; p < s.players; ++p) if (p != player && s.controller[p] == d) return true; return false; };
    int d = std::clamp(s.controller[player], 0, n - 1);
    for (int k = 0; k < n; ++k) {                      // the next device no other player has (if any)
        d = ((d + dir) % n + n) % n;
        if (!taken(d)) break;
    }
    s.controller[player] = d;
}

const char* MainMenu::raceViewName(int view, int players) {
    return view == 1 ? "HI-RES" : view == 2 ? "SUPER HI-RES" : players >= 2 ? "SPLIT SCREEN" : "LO-RES";
}

MainMenu::Action MainMenu::key(Key k, MenuSettings& s) {
    if (confirmStart) {
        switch (k) {
            case Key::Left: case Key::Right: case Key::Up: case Key::Down: quitYes = !quitYes; break;
            case Key::Back: confirmStart = false; break;
            case Key::Accept: confirmStart = false; if (quitYes) return Action::Start; break;
        }
        return Action::None;
    }
    if (confirmQuit) {
        switch (k) {
            case Key::Left: case Key::Right: case Key::Up: case Key::Down: quitYes = !quitYes; break;
            case Key::Back: confirmQuit = false; break;
            case Key::Accept: confirmQuit = false; if (quitYes) return Action::Quit; break;
        }
        return Action::None;
    }
    notice.clear();
    if (k == Key::Up || k == Key::Down) {
        const int dir = k == Key::Up ? -1 : 1;
        for (int n = 0; n < ItCount; ++n) { focus = (focus + dir + ItCount) % ItCount; if (enabled(focus, s)) break; }
        return Action::None;
    }
    if (k == Key::Back) { focus = ItQuit; confirmQuit = true; quitYes = false; return Action::None; }
    const int dir = k == Key::Left ? -1 : 1;           // Accept on a value: next value
    const bool accept = k == Key::Accept;
    switch (focus) {
        case ItStart:
            if (!accept) break;
            if (s.players > allowedPlayers(s)) { confirmStart = true; quitYes = false; break; }      // start anyway?
            return Action::Start;
        case ItPlayers:
            s.players = (s.players - 1 + dir + kMaxPlayers) % kMaxPlayers + 1;
            assignDevices(s);
            refusedAt = -100;
            return Action::Input;
        case ItPad1: case ItPad2: case ItPad3: case ItPad4: cycleDevice(s, focus - ItPad1, dir); return Action::Input;
        case ItCar: if (accept) return Action::SelectCar; break;
        case ItOptions: if (accept) return Action::Options; break;
        case ItTracks: s.trackSet ^= 1; notice = "TRACK SET " + std::to_string(s.trackSet + 1) + " AT THE NEXT RACE"; return Action::Tracks;
        case ItRaceView:
            {
                const int steps = s.superHiresOffered ? 3 : 2;      // without the remastered tracks: no SUPER HI-RES
                s.raceView = (std::min(s.raceView, steps - 1) + dir + steps) % steps;
            }
            if (s.raceView == 2 && !s.remasterNote.empty()) notice = s.remasterNote;
            return Action::RaceView;
        case ItResolution: {
            const int n = int(s.resolutions.size());
            if (n > 0) s.resolution = ((s.resolution + dir) % n + n) % n;
            return Action::Video;
        }
        case ItDisplay: s.display = s.display ? 0 : 1; return Action::Video;
        case ItMusic: s.music = std::clamp(s.music + (accept ? (s.music >= 100 ? -100 : 10) : dir * 10), 0, 100); return Action::Audio;
        case ItSfx: s.sfx = std::clamp(s.sfx + (accept ? (s.sfx >= 100 ? -100 : 10) : dir * 10), 0, 100); return Action::Audio;
        case ItQuit: if (accept) { confirmQuit = true; quitYes = false; } break;
        default: break;
    }
    return Action::None;
}

std::vector<MainMenu::Row> MainMenu::rows(const MenuSettings& s) const {
    std::vector<Row> r(ItCount);
    r[ItStart] = {"START RACE", ""};
    r[ItPlayers] = {"HUMAN PLAYERS", std::to_string(s.players)};
    for (int p = 0; p < kMaxPlayers; ++p) {
        std::string v;
        if (p < s.players && !s.devices.empty()) v = upper(s.devices[size_t(std::clamp(s.controller[p], 0, int(s.devices.size()) - 1))], 48);   // the 16:9 menu scrolls a long name
        r[size_t(ItPad1 + p)] = {std::to_string(p + 1) + "UP CONTROLLER", v};
    }
    r[ItCar] = {"SELECT CAR", ""};
    r[ItOptions] = {"GAME OPTIONS", ""};
    r[ItTracks] = {"TRACK SET", std::to_string(s.trackSet + 1)};
    r[ItRaceView] = {"RACE VIEW", raceViewName(s.raceView, s.players)};
    r[ItResolution] = {"RESOLUTION", s.resolutions.empty() ? std::string() : std::to_string(s.resolutions[size_t(std::clamp(s.resolution, 0, int(s.resolutions.size()) - 1))].first) + " X " +
                                                                               std::to_string(s.resolutions[size_t(std::clamp(s.resolution, 0, int(s.resolutions.size()) - 1))].second)};
    if (s.display != 0) r[ItResolution].value = "DESKTOP";
    r[ItDisplay] = {"DISPLAY MODE", kDisplayNames[std::clamp(s.display, 0, 1)]};
    r[ItMusic] = {"MUSIC VOLUME", bar(s.music)};
    r[ItSfx] = {"SFX VOLUME", bar(s.sfx)};
    r[ItQuit] = {"QUIT GAME", ""};
    r[ItMusic].level = s.music;
    r[ItSfx].level = s.sfx;
    for (int i = 0; i < ItCount; ++i) {
        r[size_t(i)].action = i == ItStart || i == ItCar || i == ItOptions || i == ItQuit;
        r[size_t(i)].on = enabled(i, s);
        r[size_t(i)].focused = i == focus;
    }
    return r;
}

void MainMenu::draw(std::vector<dm::Rgb>& px, int w, int h, const MenuSettings& s) const {
    if (int(px.size()) < w * h || w < 640 || h < 540) return;
    using P = dm::OptionsPanel;
    // the blueprint grid of the title screen (a lighter line every 32 pixels), over the original entries; the
    // colours are read from the picture itself
    const dm::Rgb line = px[size_t(172) * w + 0], back = px[size_t(172) * w + 16];
    for (int y = 158; y < 540; ++y)
        for (int x = 0; x < 640; ++x) {
            if (y >= 474 && x >= 452) continue;        // the logo in the corner stays
            px[size_t(y) * w + x] = (x % 32 < 2 || y % 32 == 28 || y % 32 == 29) ? line : back;
        }
    const dm::Rgb white{255, 255, 255}, shadow{0, 34, 102}, grey{110, 150, 210}, sel{0, 68, 170}, selEdge{0, 34, 136}, yellow{255, 238, 102};
    auto text = [&](int x, int y, const std::string& t, dm::Rgb c) {
        P::textScaled(px, w, h, x + kScale, y + kScale, t, shadow, kScale);
        P::textScaled(px, w, h, x, y, t, c, kScale);
    };
    const std::vector<Row> rows = this->rows(s);
    for (int i = 0; i < ItCount; ++i) {
        const int y = kRowY + i * kRowPitch;
        const bool on = enabled(i, s), focused = i == focus;
        if (focused) {
            P::box(px, w, h, 20, y - 4, 600, kRowPitch, selEdge);
            P::box(px, w, h, 22, y - 2, 596, kRowPitch - 4, sel);
        }
        const dm::Rgb c = !on ? grey : focused ? yellow : white;
        const bool action = i == ItStart || i == ItCar || i == ItOptions || i == ItQuit;
        if (action) { text(kLabelX, y, rows[size_t(i)].label, c); continue; }
        text(kLabelX, y, rows[size_t(i)].label, c);
        text(kValueX, y, "<", c);
        text(kValueX + 24, y, rows[size_t(i)].value.substr(0, 26), c);
        text(588, y, ">", c);
    }
    if (const std::string msg = message(s); !msg.empty() && messageShown()) {
        const auto lines = P::wrap(upper(msg, 200), 36 * 6);
        const dm::Rgb c = messageFlashing() ? dm::Rgb{255, 90, 60} : yellow;
        for (size_t k = 0; k < lines.size() && k < 2; ++k) text(kLabelX, 482 + int(k) * 20, lines[k], c);
    }
    if (confirmQuit || confirmStart) {
        // pop-up over the darkened menu: QUIT GAME?  [YES] [NO]; for START RACE without enough controllers two
        // lines of warning above START ANYWAY?
        P::darken(px);
        const int ex = confirmStart ? 44 : 0;
        const int bw = 360, bh = 136 + ex, bx = (640 - bw) / 2, by = 212 - ex / 2;
        P::box(px, w, h, bx - 4, by - 4, bw + 8, bh + 8, white);
        P::box(px, w, h, bx, by, bw, bh, shadow);
        auto centred = [&](int y, const std::string& t, dm::Rgb c) { text(bx + (bw - int(t.size()) * 6 * kScale) / 2, y, t, c); };
        if (confirmStart) { centred(by + 14, "NOT ENOUGH CONTROLLERS:", yellow); centred(by + 34, "SOME CARS CANNOT BE DRIVEN", yellow); }
        centred(by + 22 + ex, confirmStart ? "START ANYWAY?" : "QUIT GAME?", white);
        const int kw = 120, kh = 40, ky = by + 72 + ex;
        const int kx[2] = {bx + 40, bx + bw - 40 - kw};
        const char* const label[2] = {"YES", "NO"};
        for (int b = 0; b < 2; ++b) {
            const bool on = (b == 0) == quitYes;
            P::box(px, w, h, kx[b], ky, kw, kh, on ? yellow : grey);
            P::box(px, w, h, kx[b] + 3, ky + 3, kw - 6, kh - 6, on ? sel : selEdge);
            const int tw = int(std::char_traits<char>::length(label[b])) * 6 * kScale;
            text(kx[b] + (kw - tw) / 2, ky + 12, label[b], on ? yellow : white);
        }
    }
}

} // namespace sk

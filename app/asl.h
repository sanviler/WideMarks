// WideMarks launcher: the folder of the player's files chosen in a requester drawn as the file requester of AmigaOS
// 3.1 (asl.library, drawers only) inside the launcher's window (decision of the user, 2026-11-29), instead of the
// folder dialog of the system:
//   - a hint (what the folder must hold) over the list;
//   - the list of the drawer: drawers in the white pen with "Drawer" on the right, files in black (not to be
//     chosen: they show what the drawer holds); a scroller on the right;
//   - the Drawer field (the path; click it to write a path, Enter goes there);
//   - OK (this drawer), Volumes (the drives / places of the computer), Parent, Cancel.
// Mouse: a click on a drawer or volume opens it (as asl.library), the wheel scrolls, the knob of the scroller can be
// dragged. Keys: Up/Down choose, Enter / Right open, Backspace / Left = Parent, Esc = Cancel, Tab = to the buttons.
// Controller: D-pad, A open / press, B Parent, Start OK.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "requester.h"
#include <SDL.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace wm::req {

class DrawerRequester {
public:
    enum class Result { Open, Ok, Cancel };

    void open(const std::string& title, const std::vector<std::string>& hint, const std::filesystem::path& start) {
        title_ = title; hint_ = hint;
        result_ = Result::Open; active_ = true; editing_ = false; focus_ = kList; pressed_ = -1; dragKnob_ = false;
        std::error_code ec;
        if (!start.empty() && std::filesystem::is_directory(start, ec)) go(start);
        else showVolumes();
    }
    bool active() const { return active_; }
    Result result() const { return result_; }
    std::filesystem::path chosen() const { return dir_; }
    void close() { active_ = false; if (editing_) { SDL_StopTextInput(); editing_ = false; } }

    // ---------------------------------------------------------------- input (picture coordinates)
    void mouseMove(int x, int y) {
        mx_ = x; my_ = y;
        if (dragKnob_) {
            const Rect t = scrollTrack();
            const int over = std::max(0, int(items_.size()) - kRows);
            const int knobH = knob().h();
            if (over > 0 && t.h() > knobH) top_ = std::clamp(int(std::lround(double(y - dragOff_ - t.y0) / (t.h() - knobH) * over)), 0, over);
        }
    }
    void mouseDown(int x, int y) {
        mx_ = x; my_ = y;
        pressed_ = -1;
        if (fieldRect().in(x, y)) { startEditing(); return; }
        if (editing_) stopEditing(false);
        for (int b = 0; b < 4; ++b) if (buttonRect(b).in(x, y)) { pressed_ = kOk + b; focus_ = kOk + b; return; }
        const Rect k = knob(), t = scrollTrack();
        if (k.in(x, y)) { dragKnob_ = true; dragOff_ = y - k.y0; return; }
        if (t.in(x, y)) { scroll(y < k.y0 ? -(kRows - 1) : kRows - 1); return; }
        const int row = rowAt(x, y);
        if (row >= 0) {
            focus_ = kList; sel_ = row;
            if (items_[size_t(row)].drawer) enter(row);       // as asl.library: a drawer opens at once
        }
    }
    void mouseUp(int x, int y) {
        dragKnob_ = false;
        const int p = pressed_;
        pressed_ = -1;
        if (p >= kOk && buttonRect(p - kOk).in(x, y)) press(p);
    }
    void wheel(int dy) { scroll(-dy * 3); }

    void key(SDL_Keycode k) {
        if (editing_) {
            if (k == SDLK_RETURN || k == SDLK_KP_ENTER) stopEditing(true);
            else if (k == SDLK_ESCAPE) stopEditing(false);
            else if (k == SDLK_BACKSPACE) { if (!edit_.empty()) { do edit_.pop_back(); while (!edit_.empty() && (static_cast<unsigned char>(edit_.back()) & 0xC0) == 0x80); } }
            return;
        }
        switch (k) {
            case SDLK_UP: if (focus_ == kList) moveSel(-1); else focus_ = kList; break;
            case SDLK_DOWN: if (focus_ == kList) { if (sel_ + 1 >= int(items_.size())) focus_ = kOk; else moveSel(1); } break;
            case SDLK_PAGEUP: moveSel(-(kRows - 1)); break;
            case SDLK_PAGEDOWN: moveSel(kRows - 1); break;
            case SDLK_LEFT: if (focus_ == kList) press(kParent); else focus_ = std::max(int(kOk), focus_ - 1); break;
            case SDLK_RIGHT: if (focus_ == kList) { if (sel_ >= 0 && sel_ < int(items_.size()) && items_[size_t(sel_)].drawer) enter(sel_); }
                             else focus_ = std::min(int(kCancel), focus_ + 1); break;
            case SDLK_TAB: focus_ = focus_ == kList ? kOk : focus_ == kCancel ? kList : focus_ + 1; break;
            case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE:
                if (focus_ == kList) { if (sel_ >= 0 && sel_ < int(items_.size()) && items_[size_t(sel_)].drawer) enter(sel_); else press(kOk); }
                else press(focus_);
                break;
            case SDLK_BACKSPACE: press(kParent); break;
            case SDLK_ESCAPE: press(kCancel); break;
            default: break;
        }
    }
    void pad(int button) {
        switch (button) {
            case SDL_CONTROLLER_BUTTON_DPAD_UP: key(SDLK_UP); break;
            case SDL_CONTROLLER_BUTTON_DPAD_DOWN: key(SDLK_DOWN); break;
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT: if (focus_ == kList) break; key(SDLK_LEFT); break;
            case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: if (focus_ == kList) break; key(SDLK_RIGHT); break;
            case SDL_CONTROLLER_BUTTON_A: key(SDLK_RETURN); break;
            case SDL_CONTROLLER_BUTTON_B: press(kParent); break;
            case SDL_CONTROLLER_BUTTON_START: press(kOk); break;
            case SDL_CONTROLLER_BUTTON_BACK: press(kCancel); break;
            default: break;
        }
    }
    void textInput(const char* utf8) { if (editing_) edit_ += utf8; }
    bool editing() const { return editing_; }

    // ---------------------------------------------------------------- drawing
    void draw(std::vector<dm::Rgb>& px, unsigned long tick) const {
        const Rect in = window(px, kX0, kY0, kX1, kY1, title_);
        // the hint
        int y = in.y0 + 8;
        for (const auto& h : hint_) { text(px, in.x0 + 8, y, latin1(h), kBlack); y += 16; }
        // the list
        const Rect L = listRect();
        bevel(px, {L.x0 - 2, L.y0 - 2, L.x1 + 2, L.y1 + 2}, true);
        fill(px, L, kGrey);
        const int cols = (L.w() - 8) / 8 - 8;
        for (int r = 0; r < kRows && top_ + r < int(items_.size()); ++r) {
            const Item& it = items_[size_t(top_ + r)];
            const int ry = L.y0 + 2 + r * 16;
            const bool selected = focus_ == kList && top_ + r == sel_;
            if (selected) fill(px, {L.x0, ry, L.x1, ry + 15}, kBlue);
            std::string name = latin1(it.label);
            if (int(name.size()) > cols) name = name.substr(0, size_t(cols - 1)) + "~";
            const dm::Rgb c = it.drawer ? kWhite : kBlack;
            text(px, L.x0 + 6, ry, name, c);
            if (!it.kind.empty()) text(px, L.x1 - 6 - textWidth(it.kind), ry, it.kind, c);
        }
        // the scroller (a prop gadget: recessed track, raised knob)
        const Rect t = scrollTrack();
        bevel(px, {t.x0 - 2, t.y0 - 2, t.x1 + 2, t.y1 + 2}, true);
        fill(px, t, kGrey);
        const Rect k = knob();
        fill(px, k, kBlue);
        bevel(px, k, false);
        // the Drawer field (a string gadget: a ridge around a recessed box)
        const Rect f = fieldRect();
        text(px, f.x0 - 8 - textWidth("Drawer"), f.y0 + 6, "Drawer", kBlack);
        bevel(px, {f.x0 - 4, f.y0 - 2, f.x1 + 4, f.y1 + 2}, false);
        bevel(px, f, true);
        fill(px, {f.x0 + 2, f.y0 + 2, f.x1 - 2, f.y1 - 2}, kGrey);
        std::string shown = latin1(editing_ ? edit_ : pathText(dir_));
        const int fc = (f.w() - 16) / 8;
        if (int(shown.size()) > fc) shown = shown.substr(shown.size() - size_t(fc));
        text(px, f.x0 + 6, f.y0 + 6, shown, kBlack);
        if (editing_ && (tick / 25) % 2 == 0) fill(px, {f.x0 + 6 + textWidth(shown), f.y0 + 4, f.x0 + 13 + textWidth(shown), f.y1 - 4}, kBlue);
        // the buttons
        static const char* labels[4] = {"OK", "Volumes", "Parent", "Cancel"};
        for (int b = 0; b < 4; ++b) button(px, buttonRect(b), labels[b], focus_ == kOk + b, pressed_ == kOk + b, b == 0 && volumes_);
    }

private:
    enum { kList = 0, kOk = 1, kVolumes = 2, kParent = 3, kCancel = 4 };
    static constexpr int kRows = 17;
    // the window, Amiga coordinates
    static constexpr int kX0 = 110, kY0 = 16, kX1 = kW - 110, kY1 = kAH - 6;
    struct Item { std::string label; std::filesystem::path path; bool drawer = false; std::string kind; };

    std::string title_;
    std::vector<std::string> hint_;
    std::filesystem::path dir_;
    std::vector<Item> items_;
    bool volumes_ = false, active_ = false, editing_ = false, dragKnob_ = false;
    int top_ = 0, sel_ = 0, focus_ = kList, pressed_ = -1, dragOff_ = 0, mx_ = 0, my_ = 0;
    Result result_ = Result::Open;
    std::string edit_;

    Rect inside() const { return {kX0 + 4, (kY0 + 11) * 2, kX1 - 4, (kY1 - 2) * 2 + 1}; }
    Rect listRect() const {
        const Rect in = inside();
        const int y0 = in.y0 + 8 + int(hint_.size()) * 16 + 10;
        return {in.x0 + 10, y0, in.x1 - 34, y0 + kRows * 16 + 3};
    }
    Rect scrollTrack() const { const Rect L = listRect(); return {L.x1 + 8, L.y0, L.x1 + 22, L.y1}; }
    Rect knob() const {
        const Rect t = scrollTrack();
        const int n = std::max(1, int(items_.size()));
        const int h = std::max(16, t.h() * std::min(kRows, n) / n);
        const int over = std::max(0, n - kRows);
        const int y = over ? t.y0 + (t.h() - h) * top_ / over : t.y0;
        return {t.x0 + 1, y, t.x1 - 1, y + h - 1};
    }
    Rect fieldRect() const { const Rect L = listRect(); return {L.x0 + 72, L.y1 + 14, scrollTrack().x1, L.y1 + 14 + 27}; }
    Rect buttonRect(int b) const {
        const Rect in = inside();
        const int bw = 128, y = fieldRect().y1 + 16;
        const int x = in.x0 + 10 + b * ((in.w() - 20 - bw) / 3);
        return {x, y, x + bw, y + 27};
    }
    int rowAt(int x, int y) const {
        const Rect L = listRect();
        if (!L.in(x, y)) return -1;
        const int r = top_ + (y - L.y0 - 2) / 16;
        return r >= 0 && r < int(items_.size()) ? r : -1;
    }

    static std::string pathText(const std::filesystem::path& p) { const auto u = p.u8string(); return std::string(u.begin(), u.end()); }
    static std::string nameOf(const std::filesystem::path& p) { const auto u = p.filename().u8string(); return std::string(u.begin(), u.end()); }
    static std::string lower(std::string s) { for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c))); return s; }

    void go(const std::filesystem::path& d) {
        std::error_code ec;
        std::vector<Item> dirs, files;
        for (std::filesystem::directory_iterator it(d, std::filesystem::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code e2;
            const std::string n = nameOf(it->path());
            if (n.empty() || n[0] == '.' || n[0] == '$') continue;            // hidden and system entries
            Item i{n, it->path(), it->is_directory(e2), ""};
            i.kind = i.drawer ? "Drawer" : "";
            (i.drawer ? dirs : files).push_back(std::move(i));
        }
        if (ec && dirs.empty() && files.empty() && !std::filesystem::is_directory(d, ec)) return;   // not a drawer: stay
        auto byName = [](const Item& a, const Item& b) { return lower(a.label) < lower(b.label); };
        std::sort(dirs.begin(), dirs.end(), byName);
        std::sort(files.begin(), files.end(), byName);
        items_ = std::move(dirs);
        items_.insert(items_.end(), files.begin(), files.end());
        dir_ = d; volumes_ = false; top_ = 0; sel_ = 0;
    }
    void showVolumes() {
        items_.clear();
        std::error_code ec;
        auto add = [&](const std::string& label, const std::filesystem::path& p, const char* kind) {
            if (std::filesystem::is_directory(p, ec)) items_.push_back({label, p, true, kind});
        };
#ifdef _WIN32
        for (char c = 'C'; c <= 'Z'; ++c) {                     // (A: and B: skipped: an empty floppy drive waits)
            const std::string root = std::string(1, c) + ":\\";
            add(std::string(1, c) + ":", root, "Volume");
        }
        if (const char* u = std::getenv("USERPROFILE")) { add("Home", u, "Assign"); add("Desktop", std::filesystem::path(u) / "Desktop", "Assign"); add("Downloads", std::filesystem::path(u) / "Downloads", "Assign"); }
#else
        add("/", "/", "Volume");
        if (const char* h = std::getenv("HOME")) { add("Home", h, "Assign"); add("Desktop", std::filesystem::path(h) / "Desktop", "Assign"); add("Downloads", std::filesystem::path(h) / "Downloads", "Assign"); }
        for (const char* m : {"/media", "/mnt", "/Volumes", "/run/media"})
            for (std::filesystem::directory_iterator it(m, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code e2;
                if (!it->is_directory(e2)) continue;
                // /media/<user>/<disk> and /run/media/<user>/<disk>: one level more
                bool inner = false;
                if (std::string(m) != "/mnt" && std::string(m) != "/Volumes")
                    for (std::filesystem::directory_iterator jt(it->path(), e2), jend; !e2 && jt != jend; jt.increment(e2)) {
                        std::error_code e3;
                        if (jt->is_directory(e3)) { items_.push_back({nameOf(jt->path()), jt->path(), true, "Volume"}); inner = true; }
                    }
                if (!inner) items_.push_back({nameOf(it->path()), it->path(), true, "Volume"});
            }
#endif
        volumes_ = true; top_ = 0; sel_ = 0;
    }
    void enter(int row) {
        if (row < 0 || row >= int(items_.size())) return;
        const auto p = items_[size_t(row)].path;
        go(p);
    }
    void moveSel(int d) {
        if (items_.empty()) return;
        focus_ = kList;
        sel_ = std::clamp(sel_ + d, 0, int(items_.size()) - 1);
        if (sel_ < top_) top_ = sel_;
        if (sel_ >= top_ + kRows) top_ = sel_ - kRows + 1;
    }
    void scroll(int d) { top_ = std::clamp(top_ + d, 0, std::max(0, int(items_.size()) - kRows)); }
    void press(int b) {
        switch (b) {
            case kOk: if (!volumes_) { result_ = Result::Ok; close(); } break;
            case kVolumes: showVolumes(); break;
            case kParent:
                if (volumes_) break;
                if (dir_.has_parent_path() && dir_.parent_path() != dir_) go(dir_.parent_path());
                else showVolumes();
                break;
            case kCancel: result_ = Result::Cancel; close(); break;
            default: break;
        }
    }
    void startEditing() {
        editing_ = true; edit_ = volumes_ ? std::string() : pathText(dir_);
        SDL_StartTextInput();
    }
    void stopEditing(bool go2) {
        editing_ = false;
        SDL_StopTextInput();
        if (go2 && !edit_.empty()) {
            std::error_code ec;
            const std::filesystem::path p(std::u8string(edit_.begin(), edit_.end()));
            if (std::filesystem::is_directory(p, ec)) go(p);
        }
    }
};

} // namespace wm::req

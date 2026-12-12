// WideMarks launcher: requesters drawn as AmigaOS 3.1 draws them (decision of the user, 2026-11-29), inside the
// launcher's own window, over the launcher (which is then drawn as an inactive window):
//   - easy requesters (the "System Request" of intuition.library: a window with a title, the text in a recessed
//     box, push buttons in a row at the bottom, the first on the left, the last on the right)
//   - the progress of a first start (the same window, a recessed bar filled with the blue pen)
// Everything in the four pens of the Workbench 3.1 and topaz 8, in Amiga pixels (1 wide, 2 rows high).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui/launcher_page.h"
#include <algorithm>
#include <string>
#include <vector>

namespace wm::req {

using namespace wm::page;

// UTF-8 to the 8-bit characters of topaz (Latin-1; anything else is shown as '?')
inline std::string latin1(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) { o += char(c); ++i; continue; }
        int n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        unsigned cp = n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : n == 4 ? (c & 0x07) : '?';
        for (int k = 1; k < n && i + size_t(k) < s.size(); ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + size_t(k)]) & 0x3F);
        o += cp >= 0xA0 && cp <= 0xFF ? char(cp) : '?';
        i += size_t(n);
    }
    return o;
}

// text broken into lines of at most cols characters at the spaces; "\n" breaks a line. A line that starts with
// spaces and "* " (a point of a list) goes on under its text.
inline std::vector<std::string> wrap(const std::string& text, int cols) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= text.size()) {
        size_t nl = text.find('\n', start);
        if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(start, nl - start);
        size_t lead = line.find_first_not_of(' ');
        if (lead == std::string::npos) lead = line.size();
        size_t indent = lead;
        if (line.compare(lead, 2, "* ") == 0) indent = lead + 2;
        bool first = true;
        while (int(line.size()) > cols) {
            size_t cut = line.rfind(' ', size_t(cols));
            if (cut == std::string::npos || cut <= indent) cut = size_t(cols);
            out.push_back(line.substr(0, cut));
            size_t next = line.find_first_not_of(' ', cut);
            if (next == std::string::npos) next = line.size();
            line = std::string(indent, ' ') + line.substr(next);
            first = false;
        }
        (void)first;
        out.push_back(line);
        if (nl == text.size()) break;
        start = nl + 1;
    }
    return out;
}

// a window of the Workbench 3.1 at Amiga coordinates (x picture pixels, y Amiga rows): blue frame and title bar
// when active (grey when not), title in black, a depth gadget on the right (scenery); the inside grey.
// Returns the inside, picture pixels.
inline Rect window(std::vector<dm::Rgb>& px, int X0, int Y0, int X1, int Y1, const std::string& title, bool active = true) {
    namespace A = wm::page::a;
    const int TB = Y0 + 10;
    const dm::Rgb frameC = active ? kBlue : kGrey;
    A::rect(px, X0, Y0, X1, Y1, frameC);
    A::poly(px, {{X0, Y1}, {X0, Y0}, {X1, Y0}}, kWhite);
    A::poly(px, {{X1, Y0}, {X1, Y1}, {X0, Y1}}, kBlack);
    A::rect(px, X1 - 24, Y0 + 1, X1 - 24, TB, kBlack); A::rect(px, X1 - 23, Y0 + 1, X1 - 23, TB, kWhite);
    A::depthIcon(px, X1 - 19, Y0 + 1);
    const int room = (X1 - 30 - (X0 + 6)) / 8;
    text(px, X0 + 6, (Y0 + 2) * 2, latin1(title).substr(0, size_t(std::max(0, room))), kBlack);
    const int IX0 = X0 + 4, IY0 = TB + 1, IX1 = X1 - 4, IY1 = Y1 - 2;
    A::poly(px, {{IX0 - 1, IY1 + 1}, {IX0 - 1, IY0 - 1}, {IX1 + 1, IY0 - 1}}, kBlack);
    A::poly(px, {{IX1 + 1, IY0 - 1}, {IX1 + 1, IY1 + 1}, {IX0 - 1, IY1 + 1}}, kWhite);
    A::rect(px, IX0, IY0, IX1, IY1, kGrey);
    return {IX0, IY0 * 2, IX1, IY1 * 2 + 1};
}

// Intuition's ghosting of a disabled gadget: a pattern of dots in the black pen over it
inline void ghost(std::vector<dm::Rgb>& px, const Rect& r) {
    for (int y = r.y0 + 2; y < r.y1 - 1; y += 2)
        for (int x = r.x0 + 2 + ((y / 2) % 2 ? 2 : 0); x < r.x1 - 1; x += 4) { plot(px, x, y, kBlack); plot(px, x, y + 1, kBlack); }
}

// a push button: raised; held down (or chosen with the keys) recessed and blue
inline void button(std::vector<dm::Rgb>& px, const Rect& r, const std::string& label, bool on, bool down, bool disabled = false) {
    const bool blue = !disabled && (on || down);
    fill(px, r, blue ? kBlue : kGrey);
    bevel(px, r, blue);
    textCentred(px, (r.x0 + r.x1) / 2 + 1, r.y0 + (r.h() - 16) / 2, latin1(label), blue ? kWhite : kBlack);
    if (disabled) ghost(px, r);
}

// ------------------------------------------------------------------ easy requester
struct Easy {
    std::string title, body;
    std::vector<std::string> buttons;            // left to right; the last one is the negative answer
    // worked out by layout()
    int X0 = 0, Y0 = 0, X1 = 0, Y1 = 0;
    Rect textBox;
    std::vector<std::string> lines;
    std::vector<Rect> rects;

    void layout() {
        const int maxCols = 100;
        lines = wrap(latin1(body), maxCols);
        int cols = 20;
        for (const auto& l : lines) cols = std::max(cols, int(l.size()));
        int bw = 0;
        for (const auto& b : buttons) bw = std::max(bw, textWidth(b) + 32);
        const int nb = int(buttons.size());
        const int w = std::max(cols * 8 + 48, nb * bw + (nb - 1) * 24 + 32);
        const int textH = int(lines.size()) * 16 + 20;       // picture rows
        const int h = 24 + textH + 20 + 28 + 16;              // title bar, text box, gap, buttons, bottom
        X0 = (kW - w) / 2; X1 = X0 + w;
        const int top = 24 + std::max(0, (kH - 24 - h) / 2);
        Y0 = top / 2; Y1 = (top + h) / 2;
        const int ix0 = X0 + 4, iy0 = (Y0 + 11) * 2, ix1 = X1 - 4;
        textBox = {ix0 + 8, iy0 + 8, ix1 - 8, iy0 + 8 + textH - 1};
        rects.clear();
        const int by = textBox.y1 + 16;
        for (int i = 0; i < nb; ++i) {
            int x;
            if (nb == 1) x = (X0 + X1 - bw) / 2;
            else x = textBox.x0 + i * (textBox.w() - bw) / (nb - 1);
            rects.push_back({x, by, x + bw, by + 27});
        }
    }
    int at(int x, int y) const {
        for (size_t i = 0; i < rects.size(); ++i) if (rects[i].in(x, y)) return int(i);
        return -1;
    }
    void draw(std::vector<dm::Rgb>& px, int focus, int pressed) const {
        window(px, X0, Y0, X1, Y1, title);
        bevel(px, textBox, true);
        for (size_t i = 0; i < lines.size(); ++i) text(px, textBox.x0 + 12, textBox.y0 + 10 + int(i) * 16, lines[i], kBlack);
        for (size_t i = 0; i < rects.size(); ++i) button(px, rects[i], buttons[i], int(i) == focus, int(i) == pressed);
    }
};

// ------------------------------------------------------------------ progress of a first start
inline void progress(std::vector<dm::Rgb>& px, const std::string& title, const std::vector<std::string>& head,
                     const std::string& step, double fraction, unsigned long tick, const std::string& note) {
    const int w = 720, X0 = (kW - w) / 2, X1 = X0 + w;
    const int h = 24 + 20 + int(head.size()) * 18 + 14 + 28 + 14 + 16 + (note.empty() ? 0 : 36) + 24;
    const int top = 24 + std::max(0, (kH - 24 - h) / 2);
    const int Y0 = top / 2, Y1 = (top + h) / 2;
    const Rect in = window(px, X0, Y0, X1, Y1, title);
    const int cx = (in.x0 + in.x1) / 2;
    int y = in.y0 + 20;
    for (const auto& l : head) { textCentred(px, cx, y, latin1(l), kBlack); y += 18; }
    y += 14;
    const Rect bar{in.x0 + 40, y, in.x1 - 40, y + 27};
    bevel(px, bar, true);
    const Rect body{bar.x0 + 2, bar.y0 + 2, bar.x1 - 2, bar.y1 - 2};
    fill(px, {body.x0, body.y0, body.x0 + int((body.w() - 1) * std::clamp(fraction, 0.0, 1.0)), body.y1}, kBlue);
    y = bar.y1 + 14;
    textCentred(px, cx, y, latin1(step) + std::string(size_t(tick / 20 % 4), '.'), kBlack);
    if (!note.empty()) textCentred(px, cx, y + 36, latin1(note), kBlack);
}

} // namespace wm::req

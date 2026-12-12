// WideMarks: the question of the remastered tracks (build/trackpool.h, roadmap 10) when a game is started directly
// (widemarks --game <id>, frontends) and makes its first start in its own window. The build runs in a thread of its
// own: the question waits there while the main thread, which keeps the window alive, shows it in a message box
// (PREPARE / SKIP, or only OK when the tracks cannot be made). From the launcher the question goes instead through
// the progress file (os/prepare.h) to a requester of the launcher.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "build/trackpool.h"
#include <SDL.h>
#include <condition_variable>
#include <mutex>
#include <string>

namespace wm {

class TrackAsk {
public:
    // for Installer::setTrackQuestion (called from the build thread)
    TrackQuestion question() {
        return [this](const UpscaleProbe& p) {
            std::unique_lock<std::mutex> l(mx_);
            probe_ = p; pending_ = true; answered_ = false;
            cv_.wait(l, [this] { return answered_; });
            return answer_;
        };
    }
    // from the main loop: shows a waiting question (the loop stops meanwhile, the build thread waits)
    void poll(SDL_Window* parent, const char* game) {
        UpscaleProbe p;
        { std::lock_guard<std::mutex> l(mx_); if (!pending_) return; p = probe_; pending_ = false; }
        const bool choice = p.verdict == UpscaleProbe::Verdict::Slow;
        const std::string text = probeQuestion(p), title = std::string(game) + " - remastered tracks";
        const SDL_MessageBoxButtonData two[] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Prepare"},
                                                {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Skip"}};
        const SDL_MessageBoxButtonData one[] = {{Uint32(SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT), 0, "OK"}};
        const Uint32 flags = choice ? Uint32(SDL_MESSAGEBOX_INFORMATION) : Uint32(SDL_MESSAGEBOX_WARNING);
        const SDL_MessageBoxData box{flags, parent, title.c_str(), text.c_str(),
                                     choice ? 2 : 1, choice ? two : one, nullptr};
        int b = 0;
        if (SDL_ShowMessageBox(&box, &b) != 0) b = choice ? 1 : 0;   // no message box: as wmbuild (a slow card prepares)
        std::lock_guard<std::mutex> l(mx_);
        answer_ = choice && b == 1; answered_ = true;
        cv_.notify_all();
    }

private:
    std::mutex mx_;
    std::condition_variable cv_;
    UpscaleProbe probe_;
    bool pending_ = false, answered_ = false, answer_ = false;
};

} // namespace wm

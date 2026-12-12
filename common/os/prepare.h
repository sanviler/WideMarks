// WideMarks: the first start of a game shown by the launcher (decision of the user, 2026-11-29). The launcher starts
// the game with --launcher --prepare: the game opens no window, makes its game code (and the remastered tracks, the
// picture of its button) and writes its progress into games/<id>/prepare.progress; the launcher reads it and shows
// it in a requester of its own window. Exit code kExitPrepared when done, anything else = failed (the message is in
// the progress file, the details in the game's build.log).
// File: line 1 "ok" / "error", line 2 the fraction done (0-1), then the text (the step, or the error).
// The question of the remastered tracks (build/trackpool.h, roadmap 10): line 1 "ask" (PREPARE / SKIP) or "tell"
// (only OK: they cannot be made), the text is the question; the game waits for games/<id>/prepare.answer
// ("prepare" or "skip"), written by the launcher from its requester.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "build/toolchain.h"
#include "os/paths.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

namespace wm {

inline std::filesystem::path prepareFile(const std::filesystem::path& appDir, const std::string& id) {
    return gameFolder(appDir, id) / "prepare.progress";
}

// written whole into a temporary file and renamed over the old one: the launcher never reads half a file
inline void writeProgress(const std::filesystem::path& file, double fraction, const std::string& text, bool error = false) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    const auto tmp = file.parent_path() / (file.filename().string() + ".new");
    {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        if (!o) return;
        char f[32];
        std::snprintf(f, sizeof f, "%.4f", fraction);
        o << (error ? "error" : "ok") << '\n' << f << '\n' << text;
    }
    std::filesystem::rename(tmp, file, ec);
    if (ec) { std::filesystem::remove(file, ec); std::filesystem::rename(tmp, file, ec); }
}

inline std::filesystem::path answerFile(const std::filesystem::path& appDir, const std::string& id) {
    return gameFolder(appDir, id) / "prepare.answer";
}

inline void writeQuestion(const std::filesystem::path& file, double fraction, const std::string& text, bool choice) {
    std::error_code ec;
    const auto tmp = file.parent_path() / (file.filename().string() + ".new");
    {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        if (!o) return;
        char f[32];
        std::snprintf(f, sizeof f, "%.4f", fraction);
        o << (choice ? "ask" : "tell") << '\n' << f << '\n' << text;
    }
    std::filesystem::rename(tmp, file, ec);
    if (ec) { std::filesystem::remove(file, ec); std::filesystem::rename(tmp, file, ec); }
}

inline void writeAnswer(const std::filesystem::path& file, const std::string& answer) {
    std::error_code ec;
    const auto tmp = file.parent_path() / (file.filename().string() + ".new");
    { std::ofstream o(tmp, std::ios::binary | std::ios::trunc); o << answer; }
    std::filesystem::rename(tmp, file, ec);
    if (ec) { std::filesystem::remove(file, ec); std::filesystem::rename(tmp, file, ec); }
}

// the game: waits for the answer of the launcher (polled; after maxSeconds without one: "skip")
inline std::string waitAnswer(const std::filesystem::path& file, int maxSeconds) {
    std::error_code ec;
    for (int k = 0; k < maxSeconds * 5; ++k) {
        std::ifstream in(file, std::ios::binary);
        std::string a;
        if (in && std::getline(in, a) && !a.empty()) { in.close(); std::filesystem::remove(file, ec); return a; }
        in.close();
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    return "skip";
}

// kind (optional): "ok", "error", "ask", "tell"
inline bool readProgress(const std::filesystem::path& file, double& fraction, std::string& text, bool& error, std::string* kindOut = nullptr) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    std::string kind, f;
    if (!std::getline(in, kind) || !std::getline(in, f)) return false;
    std::stringstream rest;
    rest << in.rdbuf();
    error = kind == "error";
    if (kindOut) *kindOut = kind;
    fraction = std::atof(f.c_str());
    text = rest.str();
    return true;
}

} // namespace wm

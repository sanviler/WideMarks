// WideMarks: environment variables of the tools and of the games (tests, diagnostics).
// The names were GM_* in Gripmarks: env("SK_WATCH") also reads GM_WATCH and env("WM_CC") also GM_CC, so the
// commands written for the old runners still work.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdlib>
#include <string>

namespace wm {

inline const char* env(const char* name) {
    if (const char* v = std::getenv(name)) return v;
    const std::string n = name;
    const size_t p = n.find('_');
    if (p == std::string::npos) return nullptr;
    return std::getenv(("GM" + n.substr(p)).c_str());
}

} // namespace wm

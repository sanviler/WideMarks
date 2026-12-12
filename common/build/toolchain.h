// WideMarks: the tools of the first start that do not depend on a game. The application contains no part of the
// original games: at the first start of a game its 68000 program is translated to C on the player's computer and
// compiled here into a module, with the C compiler shipped with WideMarks (TinyCC, tools/tcc next to the
// executable) or the one of the system; the optional upscaler (Real-ESRGAN, tools/realesrgan) enlarges pictures.
// Each game has its own installer (games/<id>/src/.../build.*) that uses these functions.
// Nothing here depends on SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace wm {

// progress(text, fraction 0-1), called from the thread that runs a build
using Progress = std::function<void(const std::string&, double)>;

// paths as UTF-8 strings (the file names of the player may have any letter)
std::filesystem::path pathOf(const std::string& utf8);
std::string utf8Of(const std::filesystem::path& p);

bool readFile(const std::filesystem::path& p, std::vector<uint8_t>& out);
bool writeFile(const std::filesystem::path& p, const std::string& text);
std::string fileSha(const std::filesystem::path& p);          // SHA-256 in hex, empty if missing

const char* exeSuffix();                                       // ".exe" on Windows
std::string findInPath(const std::string& name);              // a program in the PATH ("" if none)

struct Compiler { std::string kind, exe; };                    // kind: tcc, gcc, clang; exe empty: none
// WM_CC (or GM_CC) if set, then the TinyCC shipped in <appDir>/tools/tcc, then the system compiler
Compiler findCompiler(const std::string& appDir);
std::string describe(const Compiler& c);                       // for the log and the messages
// runs a program and waits; its output goes to the log file. Returns the exit code (-1: could not start).
// timeoutMs > 0: the program is stopped after that time and kProcessTimedOut is returned (a watchdog for the
// upscaler, which can hang on a weak graphics card).
constexpr int kProcessTimedOut = -2;
int runProcess(const std::vector<std::string>& argv, const std::string& logFile, long long timeoutMs = 0);
// C files -> a module (shared library) with the given compiler; the messages of the compiler go to logFile
bool compileModule(const Compiler& cc, const std::string& genDir, const std::vector<std::string>& sources,
                   const std::string& module, const std::string& logFile, const Progress& progress, std::string& err);

// the upscaler shipped with WideMarks: <appDir>/tools/realesrgan (empty if it is not there)
std::string upscalerExe(const std::string& appDir);
std::string upscalerModels(const std::string& appDir);

// compiles and loads a tiny module with the same compiler, header and loader as the games: checks the tools shipped
// with WideMarks without any game file (CI, and "wmbuild --selftest" when a player reports a problem).
// workDir: a folder for the test files (removed when the test passes)
bool selfTest(const std::string& appDir, const std::string& workDir, const std::string& logFile,
              const std::function<void(const std::string&)>& log, std::string& err);

} // namespace wm

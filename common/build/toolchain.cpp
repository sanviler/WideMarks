// WideMarks: the tools of the first start that do not depend on a game (see toolchain.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "build/toolchain.h"
#include "build/module.h"
#include "os/env.h"
#include "platform/sha256.h"
#include "recomp_rt_text.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <thread>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace fs = std::filesystem;

namespace wm {

namespace {
fs::path P(const std::string& utf8) { return pathOf(utf8); }
std::string S(const fs::path& p) { return utf8Of(p); }
} // namespace

fs::path pathOf(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }
std::string utf8Of(const fs::path& p) { const auto u = p.u8string(); return std::string(u.begin(), u.end()); }

bool readFile(const fs::path& p, std::vector<uint8_t>& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}
bool writeFile(const fs::path& p, const std::string& text) {
    std::ofstream f(p, std::ios::binary);
    f.write(text.data(), std::streamsize(text.size()));
    return bool(f);
}
std::string fileSha(const fs::path& p) {
    std::vector<uint8_t> d;
    return readFile(p, d) ? dm::sha256Hex(d.data(), d.size()) : std::string();
}

const char* exeSuffix() {
#ifdef _WIN32
    return ".exe";
#else
    return "";
#endif
}

std::string findInPath(const std::string& name) {
    const char* path = std::getenv("PATH");
    if (!path) return {};
#ifdef _WIN32
    const char sep = ';';
#else
    const char sep = ':';
#endif
    std::stringstream ss(path);
    std::string dir;
    std::error_code ec;
    while (std::getline(ss, dir, sep)) {
        if (dir.empty()) continue;
        const fs::path c = P(dir) / P(name + exeSuffix());
        if (fs::is_regular_file(c, ec)) return S(c);
    }
    return {};
}

Compiler findCompiler(const std::string& appDir) {
    if (const char* cc = wm::env("WM_CC"); cc && *cc) {
        const std::string s = cc;
        return {s.find("tcc") != std::string::npos ? "tcc" : s.find("clang") != std::string::npos ? "clang" : "gcc", s};
    }
    std::error_code ec;
#ifdef _WIN32
    const fs::path tcc = P(appDir) / "tools" / "tcc" / "tcc.exe";
#else
    const fs::path tcc = P(appDir) / "tools" / "tcc" / "bin" / "tcc";
#endif
    if (fs::is_regular_file(tcc, ec)) return {"tcc", S(tcc)};
#ifdef __APPLE__
    // /usr/bin/clang exists also without the Command Line Tools (it offers to install them): use it only if present
    if (runProcess({"/usr/bin/xcode-select", "-p"}, "") == 0) return {"clang", "/usr/bin/clang"};
#else
    for (const char* n : {"gcc", "clang", "cc"})
        if (std::string e = findInPath(n); !e.empty()) return {std::string(n) == "cc" ? "gcc" : n, e};
#endif
    return {};
}

std::string describe(const Compiler& c) { return c.exe.empty() ? std::string("none") : c.kind + " (" + c.exe + ")"; }

// ------------------------------------------------------------------ processes
int runProcess(const std::vector<std::string>& argv, const std::string& logFile, long long timeoutMs) {
    if (argv.empty()) return -1;
#ifdef _WIN32
    auto wide = [](const std::string& s) {
        std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), int(w.size()));
        if (!w.empty()) w.pop_back();
        return w;
    };
    std::wstring cmd;
    for (const std::string& a : argv) {                  // quoting as the C runtime parses it
        if (!cmd.empty()) cmd += L' ';
        cmd += L'"';
        size_t bs = 0;
        for (wchar_t ch : wide(a)) {
            if (ch == L'\\') { ++bs; continue; }
            if (ch == L'"') cmd.append(bs * 2 + 1, L'\\'); else cmd.append(bs, L'\\');
            bs = 0; cmd += ch;
        }
        cmd.append(bs * 2, L'\\');
        cmd += L'"';
    }
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE out = INVALID_HANDLE_VALUE;
    if (!logFile.empty())
        out = CreateFileW(wide(logFile).c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOW si{}; si.cb = sizeof si;
    if (out != INVALID_HANDLE_VALUE) { si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = out; si.hStdError = out; si.hStdInput = nullptr; }
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> buf(cmd.begin(), cmd.end()); buf.push_back(0);
    const BOOL ok = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    if (!ok) return -1;
    if (WaitForSingleObject(pi.hProcess, timeoutMs > 0 ? DWORD(std::min<long long>(timeoutMs, 0x7FFFFFF0)) : INFINITE) == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 5000);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        if (!logFile.empty())
            if (FILE* f = _wfopen(wide(logFile).c_str(), L"a")) { std::fprintf(f, "%s: stopped after %lld s (no answer)\n", argv[0].c_str(), timeoutMs / 1000); std::fclose(f); }
        return kProcessTimedOut;
    }
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return int(code);
#else
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    const std::string sink = logFile.empty() ? "/dev/null" : logFile;
    posix_spawn_file_actions_addopen(&fa, 1, sink.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
    posix_spawn_file_actions_adddup2(&fa, 1, 2);
    std::vector<char*> args;
    for (const std::string& a : argv) args.push_back(const_cast<char*>(a.c_str()));
    args.push_back(nullptr);
    pid_t pid = 0;
    const int rc = posix_spawnp(&pid, args[0], &fa, nullptr, args.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    auto note = [&](const std::string& s) {           // why the program did not run to its end, in the log
        if (FILE* f = std::fopen(sink.c_str(), "a")) { std::fprintf(f, "%s: %s\n", argv[0].c_str(), s.c_str()); std::fclose(f); }
    };
    if (rc != 0) { note(std::string("cannot start: ") + std::strerror(rc)); return -1; }
    int status = 0;
    if (timeoutMs > 0) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        for (;;) {
            const pid_t r = waitpid(pid, &status, WNOHANG);
            if (r == pid) break;
            if (r < 0 && errno != EINTR) break;
            if (std::chrono::steady_clock::now() >= end) {
                kill(pid, SIGKILL);
                while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
                note("stopped after " + std::to_string(timeoutMs / 1000) + " s (no answer)");
                return kProcessTimedOut;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    } else
        while (waitpid(pid, &status, 0) < 0) {}
    if (WIFSIGNALED(status)) note("ended by signal " + std::to_string(WTERMSIG(status)) + " (" + strsignal(WTERMSIG(status)) + ")");
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

// ------------------------------------------------------------------ modules
bool compileModule(const Compiler& cc, const std::string& genDir, const std::vector<std::string>& sources,
                   const std::string& module, const std::string& logFile, const Progress& progress, std::string& err) {
    if (cc.exe.empty()) {
#ifdef __APPLE__
        err = "no C compiler found: install Apple's Command Line Tools (in Terminal: xcode-select --install), then start WideMarks again";
#else
        err = "no C compiler found: the tools/tcc folder of WideMarks is missing (unpack the whole archive again)";
#endif
        return false;
    }
    const std::string& logf = logFile;
    if (cc.kind == "tcc") {
        // TinyCC: one call, very fast, no system headers needed
        progress("Compiling the game code (TinyCC)", 0.15);
        std::vector<std::string> a = {cc.exe, "-shared", "-w", "-DRC_NO_STDINT", "-I" + genDir, "-o", module};
#ifndef _WIN32
        a.push_back("-nostdlib");
        a.push_back("-B" + S(P(cc.exe).parent_path().parent_path() / "lib" / "tcc"));   // shipped runtime, not the build prefix
#endif
        a.insert(a.end(), sources.begin(), sources.end());
        const int rc = runProcess(a, logf);
        if (rc != 0) { err = "the C compiler failed (exit code " + std::to_string(rc) + "): see " + logf; return false; }
        progress("Compiling the game code (TinyCC)", 0.6);
        return true;
    }
    // gcc / clang: the files in parallel, then the link
    const unsigned threads = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
    std::atomic<size_t> next{0}, done{0};
    std::atomic<bool> failed{false};
    std::mutex mx;
    std::vector<std::string> objects(sources.size());
    auto worker = [&] {
        for (size_t k; (k = next++) < sources.size() && !failed;) {
            objects[k] = sources[k] + ".o";
            std::vector<std::string> a = {cc.exe, "-O1", "-w", "-I" + genDir, "-c", sources[k], "-o", objects[k]};
#ifndef _WIN32
            a.insert(a.begin() + 1, "-fPIC");
#endif
            if (runProcess(a, logf) != 0) failed = true;
            const size_t d = ++done;
            std::lock_guard<std::mutex> l(mx);
            progress("Compiling the game code (" + std::to_string(d) + " of " + std::to_string(sources.size()) + " files)", 0.1 + 0.5 * double(d) / double(sources.size()));
        }
    };
    progress("Compiling the game code", 0.1);
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < threads; ++t) pool.emplace_back(worker);
    for (auto& t : pool) t.join();
    if (failed) { err = "the C compiler failed: see " + logf; return false; }
#ifdef __APPLE__
    std::vector<std::string> a = {cc.exe, "-dynamiclib", "-o", module};
#else
    std::vector<std::string> a = {cc.exe, "-shared", "-o", module};
#endif
    a.insert(a.end(), objects.begin(), objects.end());
    if (runProcess(a, logf) != 0) { err = "the link of the game code failed: see " + logf; return false; }
#ifdef __APPLE__
    runProcess({"/usr/bin/codesign", "-s", "-", "-f", module}, logf);      // Apple Silicon loads only signed code
#endif
    return true;
}

// ------------------------------------------------------------------ upscaler
std::string upscalerExe(const std::string& appDir) {
    std::error_code ec;
    const fs::path tool = P(appDir) / "tools" / "realesrgan" / (std::string("realesrgan-ncnn-vulkan") + exeSuffix());
    return fs::is_regular_file(tool, ec) ? S(tool) : std::string();
}
std::string upscalerModels(const std::string& appDir) { return S(P(appDir) / "tools" / "realesrgan" / "models"); }

// ------------------------------------------------------------------ self test
bool selfTest(const std::string& appDir, const std::string& workDir, const std::string& logFile,
              const std::function<void(const std::string&)>& log, std::string& err) {
    std::error_code ec;
    const fs::path dir = P(workDir);
    fs::remove_all(dir, ec);
    fs::create_directories(dir / "amiga", ec);
    const char* src =
        "#include \"amiga/recomp_rt.h\"\n"
        "static void B_000100(Ctx* c) { c->d[0] = rd32(c, 0x10u) + 0x1234u; c->pc = 0x102u; }\n"
        "static const BlockEntry k_blocks[] = {{0x100u, B_000100}, {0, 0}};\n"
        "static const BlockEntry* const k_parts[] = {k_blocks};\n"
        "static const Program k_program = {RC_ABI, k_parts, 1, 0x100u, 0x102u};\n"
        "#if defined(_WIN32) && defined(_MSC_VER)\n__declspec(dllexport)\n#elif defined(_WIN32)\n__attribute__((dllexport))\n#endif\n"
        "const Program* rc_get_program(void) { return &k_program; }\n";
    if (!writeFile(dir / "amiga" / "recomp_rt.h", wm::kRecompRtText) || !writeFile(dir / "selftest.c", src)) {
        err = "cannot write " + S(dir); return false;
    }
    const Compiler cc = findCompiler(appDir);
    log("self test, compiler: " + describe(cc));
    const fs::path module = dir / P(moduleFileName("selftest"));
    if (!compileModule(cc, S(dir), {S(dir / "selftest.c")}, S(module), logFile, [](const std::string&, double) {}, err)) return false;
    const rc::Program* before = recompiledProgram();
    if (!loadProgramModule(S(module), err)) return false;
    const rc::Program* p = recompiledProgram();
    bool ok = p && p->partCount == 1 && p->base == 0x100u && p->parts[0][0].addr == 0x100u && p->parts[0][0].fn;
    if (ok) {
        uint8_t chip[64] = {};
        chip[0x10] = 0x11; chip[0x11] = 0x22; chip[0x12] = 0x33; chip[0x13] = 0x44;
        rc::Ctx c{};
        c.srh = 0x27; c.chip = chip; c.chipMask = 0x3F;
        p->parts[0][0].fn(&c);
        ok = c.d[0] == 0x11223344u + 0x1234u && c.pc == 0x102u;
    }
    unloadProgramModule();
    setRecompiledProgram(before);
    if (!ok) { err = "the test module was compiled and loaded but gives wrong results"; return false; }
    fs::remove_all(dir, ec);
    log("self test passed");
    return true;
}

} // namespace wm

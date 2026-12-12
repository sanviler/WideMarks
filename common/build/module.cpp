// WideMarks: the recompiled game code, linked or loaded from a module (see module.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "build/module.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace wm {

namespace {
const rc::Program* gProgram = nullptr;
void* gModule = nullptr;
}

const rc::Program* recompiledProgram() { return gProgram; }
void setRecompiledProgram(const rc::Program* p) { gProgram = p; }

std::string moduleFileName(const std::string& stem) {
#if defined(_WIN32)
    return stem + ".dll";
#elif defined(__APPLE__)
    return stem + ".dylib";
#else
    return stem + ".so";
#endif
}

void unloadProgramModule() {
    if (!gModule) return;
    gProgram = nullptr;
#ifdef _WIN32
    FreeLibrary(static_cast<HMODULE>(gModule));
#else
    dlclose(gModule);
#endif
    gModule = nullptr;
}

bool loadProgramModule(const std::string& path, std::string& err) {
    unloadProgramModule();
    rc::GetProgramFn get = nullptr;
#ifdef _WIN32
    std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, w.data(), int(w.size()));
    HMODULE h = LoadLibraryW(w.c_str());
    if (!h) { err = "cannot load " + path + " (error " + std::to_string(GetLastError()) + ")"; return false; }
    get = reinterpret_cast<rc::GetProgramFn>(reinterpret_cast<void*>(GetProcAddress(h, RC_PROGRAM_SYMBOL)));
    gModule = h;
#else
    void* h = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!h) { const char* e = dlerror(); err = "cannot load " + path + ": " + (e ? e : "?"); return false; }
    get = reinterpret_cast<rc::GetProgramFn>(dlsym(h, RC_PROGRAM_SYMBOL));
    gModule = h;
#endif
    const rc::Program* p = get ? get() : nullptr;
    if (!p) { err = path + ": not a game code module"; unloadProgramModule(); return false; }
    if (p->abi != RC_ABI) { err = path + ": made by another version of WideMarks"; unloadProgramModule(); return false; }
    gProgram = p;
    return true;
}

} // namespace wm

// Ultimate SuperSkidMarks Recomp: the small part of AmigaOS that Skidmarks uses, written in C++ (no Kickstart).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace amiga { class Machine; }

namespace us {

// Private memory map (amiga::Machine::kPrivateBase = $400000, 64 KB)
constexpr uint32_t kIrqEntry = 0x400010;      // + level * 8: autovector handlers
constexpr uint32_t kIrqReturn = 0x400080;     // + level * 8: return point of the interrupt servers
constexpr uint32_t kExitAddr = 0x4000F0;      // return address of the program (rts from the entry point)
constexpr uint32_t kCallReturn = 0x4000F8;    // return address of nested calls (see callSub)
constexpr uint32_t kGameHook = 0x400200;     // + n * 8: C++ routines called by the patched program
constexpr uint32_t kLibArea = 0x401000;       // library bases: $800 each ($4C0 of vectors + $340 of data)
constexpr uint32_t kStructArea = 0x40A000;    // process, CLI, ports, devices

struct OsOptions {
    bool logCalls = false;                    // every library call
    bool logFiles = false;
};

void osInstall(amiga::Machine& m, const OsOptions& o);
uint32_t osExecBase();
bool osProgramEnded();
// memory pools (exec AllocMem): chip and fast
// slow: a second pool of other memory (0, 0: none)
void osSetPools(uint32_t chipStart, uint32_t chipEnd, uint32_t fastStart, uint32_t fastEnd, uint32_t slowStart = 0, uint32_t slowEnd = 0);
uint32_t osAlloc(uint32_t size, bool chip, bool clear, amiga::Machine& m);
void osFree(uint32_t addr, uint32_t size);
uint32_t osProcess();
// a key of the Amiga keyboard (raw code), also in the key matrix of keyboard.device (read by Blitz Basic 2)
void osKeyEvent(amiga::Machine& m, uint8_t code, bool down);
uint32_t osSystemCopper(amiga::Machine& m);    // the empty copper list of the system (chip RAM)
std::string osStats();

} // namespace us

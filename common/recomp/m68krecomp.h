// Static recompiler: MC68000 machine code -> C (one function per block), for the amigacore static CPU.
// C++ version of tools/recomp/m68krecomp.py (the reference): for the same input both write identical files.
// It runs on the player's computer at the first start (sk/build.cpp): the game is never distributed translated.
//
// image: the program as it sits in memory (relocated and patched), loaded at base
// seeds: addresses of code (executed addresses from the reference interpreter, tables found by hand)
// relocOffsets: offsets of the 32-bit relocations in the image: their targets inside the code area are tried as code
// Output: <name>_N.c and <name>_table.c (exports rc_get_program), <name>_map.txt (blocks).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace recomp {

struct Options {
    uint32_t base = 0;
    uint32_t codeEnd = 0;                 // 0 = end of the image
    std::vector<uint32_t> entries;        // empty = base
    int maxBlock = 12;
    int files = 8;
    std::string name = "prog";
    // every decoded instruction can be entered (a block starts at each one): no list of known entry points is
    // needed, at the price of shorter blocks
    bool allEntries = false;
};

struct File { std::string name, text; };

// false only for bad arguments; summary: the same line the Python version prints
bool recompile(const std::vector<uint8_t>& image, const std::vector<uint32_t>& seeds, const std::vector<uint32_t>& relocOffsets,
               const Options& o, std::vector<File>& out, std::string& summary, std::string& err);

} // namespace recomp

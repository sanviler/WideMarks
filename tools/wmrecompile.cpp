// gmrecomp: the C++ recompiler on files, for the developer check against tools/recomp/m68krecomp.py.
// Usage: gmrecomp <image.bin> <relocs.txt> <seeds.txt> <out folder>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "recomp/m68krecomp.h"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>

int main(int argc, char** argv) {
    if (argc < 5) { std::fprintf(stderr, "usage: gmrecomp <image.bin> <relocs.txt> <seeds.txt> <out folder> [--all-entries]\n"); return 1; }
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> image((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::vector<uint32_t> relocs, seeds;
    { std::ifstream r(argv[2]); std::string l; while (std::getline(r, l)) if (!l.empty()) relocs.push_back(uint32_t(std::stoul(l, nullptr, 16))); }
    { std::ifstream s(argv[3]); std::string l; while (std::getline(s, l)) { l = l.substr(0, l.find('#')); while (!l.empty() && (l.back() == ' ' || l.back() == '\r' || l.back() == '\t')) l.pop_back(); size_t a = l.find_first_not_of(" \t"); if (a == std::string::npos) continue; seeds.push_back(uint32_t(std::stoul(l.substr(a), nullptr, 16))); } }
    recomp::Options o; o.base = 0x200000; o.codeEnd = 0x22B65E; o.files = 8; o.name = "skid";
    o.allEntries = argc > 5 && std::string(argv[5]) == "--all-entries";
    std::vector<recomp::File> out; std::string summary, err;
    if (!recomp::recompile(image, seeds, relocs, o, out, summary, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    for (auto& file : out) { std::ofstream w(std::string(argv[4]) + "/" + file.name, std::ios::binary); w << file.text; }
    std::printf("%s\n", summary.c_str());
    return 0;
}

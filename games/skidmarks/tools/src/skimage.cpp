// skimage: writes the program as the loader prepares it (relocated at its fixed address, patched) and the list
// of its relocations: the input of the static recompiler (tools/recomp/m68krecomp.py). Run by the build.
// Usage: skimage <game folder> <image.bin> <relocs.txt>
#include "amiga/machine.h"
#include "sk/game.h"
#include "formats/hunk.h"
#include "sk/files.h"
#include "sk/options.h"
#include <cstdio>
#include <fstream>

int main(int argc, char** argv) {
    sk::useMachine();
    if (argc < 4) { std::fprintf(stderr, "usage: skimage <game folder> <image.bin> <relocs.txt>\n"); return 1; }
    std::string msg, err;
    if (!sk::Files::instance().locate({argv[1]}, msg)) { std::fprintf(stderr, "%s\n", msg.c_str()); return 1; }
    amiga::Machine m;
    m.log = [](const std::string& s) { std::fprintf(stderr, "%s\n", s.c_str()); };
    if (!m.boot(err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    {
        std::ofstream o(argv[2], std::ios::binary);
        for (uint32_t a = sk::kProgramBase; a < sk::kProgramBase + sk::kProgramSize; ++a) o.put(char(m.peek8(a)));
        if (!o) { std::fprintf(stderr, "cannot write %s\n", argv[2]); return 1; }
    }
    std::vector<uint8_t> exe;
    sk::Files::instance().read("SkidMarks", exe);
    dm::hunk::Loaded prog;
    if (!dm::hunk::load(exe, sk::kProgramBase, prog, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    std::ofstream r(argv[3]);
    char b[16];
    for (uint32_t off : prog.relocOffsets) { std::snprintf(b, sizeof b, "%X\n", off); r << b; }
    return r ? 0 : 1;
}

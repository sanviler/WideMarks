// skverify: checks the static recompilation against the 68000 interpreter (developer tool, not shipped).
//
// The original program runs on the interpreter. Each time it reaches the start of a recompiled block, the block
// is run on a copy of the registers, with its memory writes kept aside; the interpreter then runs the same
// number of instructions and everything is compared: registers, condition codes, next address, bytes written.
// Blocks that touch hardware registers are not compared (they have side effects).
// Usage: skverify <game folder> <frames> [--joy N bits length] [--joy1 ...] [--key N hex] [--random seed] [--tracks n]
#include "amiga/cpu.h"
#include "amiga/machine.h"
#include "sk/game.h"
#include "amiga/recomp_rt.h"
#include "sk/amios.h"
#include "sk/files.h"
#include "sk/options.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" const rc::Program* rc_get_program(void);             // the generated code, linked in (RC_SHADOW)

static amiga::Machine* gM = nullptr;
static std::unordered_map<uint32_t, uint8_t> gWrites;
static bool gHardware = false;

static bool isRam(uint32_t a) {
    return a < gM->chipSize() || (a >= 0x200000 && a < 0x400000) || (a >= amiga::Machine::kPrivateBase && a < amiga::Machine::kPrivateBase + amiga::Machine::kPrivateSize);
}
namespace rc {
extern "C" {
u8 sh_rd8(Ctx*, u32 a) {
    a &= 0xFFFFFF;
    if (!isRam(a)) { gHardware = true; return 0; }
    const auto it = gWrites.find(a);
    return it != gWrites.end() ? it->second : gM->peek8(a);
}
u16 sh_rd16(Ctx* c, u32 a) { a &= 0xFFFFFE; const u16 h = sh_rd8(c, a); return u16((h << 8) | sh_rd8(c, a + 1)); }
void sh_wr8(Ctx*, u32 a, u8 v) { a &= 0xFFFFFF; if (!isRam(a)) { gHardware = true; return; } gWrites[a] = v; }
void sh_wr16(Ctx* c, u32 a, u16 v) { a &= 0xFFFFFE; sh_wr8(c, a, u8(v >> 8)); sh_wr8(c, a + 1, u8(v)); }
} // extern "C"
} // namespace rc

int main(int argc, char** argv) {
    sk::useMachine();
    if (argc < 3) { std::fprintf(stderr, "usage: skverify <folder> <frames> [options]\n"); return 1; }
    std::string msg;
    if (!sk::Files::instance().locate({argv[1]}, msg)) { std::fprintf(stderr, "%s\n", msg.c_str()); return 1; }
    amiga::Machine m;
    gM = &m;
    static uint32_t ring[64]; static unsigned ri = 0; static bool dumped = false;
    m.log = [](const std::string& s) {
        if (s.find("exception") != std::string::npos) {
            if (dumped) return;
            dumped = true;
            for (unsigned k = 0; k < 64; ++k) std::fprintf(stderr, "%06X%c", ring[(ri + k) & 63], (k % 16 == 15) ? '\n' : ' ');
            gM->abort();
        }
        std::fprintf(stderr, "[f%llu] %s\n", (unsigned long long)gM->frameCount(), s.c_str());
    };
    const int frames = std::atoi(argv[2]);
    std::multimap<int, std::pair<int, bool>> keys;
    struct Joy { int start, len, bits, port; };
    std::vector<Joy> joys;
    uint32_t randomSeed = 0, rnd = 0, rbits[2] = {0, 0};
    bool mousePort = true;
    for (int i = 3; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--key" && i + 2 < argc) { const int f = std::atoi(argv[i + 1]); const int k = int(std::strtol(argv[i + 2], nullptr, 16)); keys.insert({f, {k, true}}); keys.insert({f + 4, {k, false}}); i += 2; }
        else if ((a == "--joy" || a == "--joy1") && i + 3 < argc) { joys.push_back({std::atoi(argv[i + 1]), std::atoi(argv[i + 3]), std::atoi(argv[i + 2]), a == "--joy1" ? 0 : 1}); if (a == "--joy1") mousePort = false; i += 3; }
        else if (a == "--random" && i + 1 < argc) randomSeed = uint32_t(std::strtoul(argv[++i], nullptr, 0));
        else if (a == "--tracks" && i + 1 < argc) sk::options().trackSet = std::atoi(argv[++i]);
    }
    if (!mousePort || randomSeed) { m.setPortDevice(0, amiga::Machine::PortDevice::Joystick); mousePort = false; }

    // block table
    const rc::Program& prog = *rc_get_program();
    const uint32_t base = prog.base, end = prog.end;
    std::vector<rc::BlockFn> table((end - base) / 2, nullptr);
    for (unsigned p = 0; p < prog.partCount; ++p)
        for (const rc::BlockEntry* e = prog.parts[p]; e->fn; ++e) table[(e->addr - base) / 2] = e->fn;
    std::vector<uint32_t> checked(table.size(), 0), failed(table.size(), 0);
    static rc::Ctx ctx{};
    ctx.srh = 0x27;
    ctx.fault = [](rc::Ctx*, const char*, rc::u32) { gHardware = true; };
    uint64_t nInterrupted = 0, nChecked = 0, nSkipped = 0, nFailed = 0, nNoBlock = 0;
    int reports = 0;
    bool inside = false;
    uint32_t lastPc = 0; unsigned lastMask = 0;

    m.onInstruction = [&](amiga::Machine& mm, uint32_t pc) {
        if (inside) return;
        const uint32_t prev = lastPc; lastPc = pc;
        if (pc >= 0x200000) ring[ri++ & 63] = pc;
        const unsigned mask = (unsigned(mm.cpu().getSR()) >> 8) & 7;
        const bool afterIrq = mask < lastMask; lastMask = mask;
        if (pc < base || pc >= end) return;
        const rc::BlockFn fn = table[(pc - base) / 2];
        if (!fn) { if (pc - prev > 10u && !afterIrq) { if (nNoBlock++ < 10) std::fprintf(stderr, "NO BLOCK at %06X (from %06X)\n", pc, prev); } return; }
        auto& cpu = mm.cpu();
        const uint16_t sr = cpu.getSR();
        if (cpu.getIPL() > ((sr >> 8) & 7)) return;                // an interrupt is about to be taken
        for (int r = 0; r < 8; ++r) { ctx.d[r] = uint32_t(cpu.getD(r)); ctx.a[r] = uint32_t(cpu.getA(r)); }
        rc::setSR(&ctx, sr);
        ctx.pc = pc; ctx.stopped = 0;
        gWrites.clear(); gHardware = false;
        fn(&ctx);
        if (gHardware) { ++nSkipped; return; }
        inside = true;
        for (uint32_t k = 0; k < ctx.icount; ++k) {
            cpu.execute();
            if (uint32_t(cpu.getPC()) >= 0x400000) break;       // interrupt entry: a native routine, back to the machine
        }
        inside = false;
        lastPc = uint32_t(cpu.getPC());
        if ((cpu.getSR() & 0x700) > (sr & 0x700) && (lastPc & 0xFFFF00) == 0x400000) { ++nInterrupted; return; }   // an interrupt came in between
        ++nChecked; ++checked[(pc - base) / 2];
        std::string diff;
        char b[96];
        for (int r = 0; r < 8; ++r) {
            if (ctx.d[r] != uint32_t(cpu.getD(r))) { std::snprintf(b, sizeof b, " D%d=%08X(ref %08X)", r, ctx.d[r], uint32_t(cpu.getD(r))); diff += b; }
            if (ctx.a[r] != uint32_t(cpu.getA(r))) { std::snprintf(b, sizeof b, " A%d=%08X(ref %08X)", r, ctx.a[r], uint32_t(cpu.getA(r))); diff += b; }
        }
        const uint16_t sr2 = cpu.getSR();
        if (rc::getSR(&ctx) != sr2) { std::snprintf(b, sizeof b, " SR=%04X(ref %04X)", rc::getSR(&ctx), sr2); diff += b; }
        if (ctx.pc != uint32_t(cpu.getPC())) { std::snprintf(b, sizeof b, " PC=%06X(ref %06X)", ctx.pc, uint32_t(cpu.getPC())); diff += b; }
        int wr = 0;
        for (auto& [a, v] : gWrites) if (mm.peek8(a) != v && wr++ < 3) { std::snprintf(b, sizeof b, " [%06X]=%02X(ref %02X)", a, v, mm.peek8(a)); diff += b; }
        if (!diff.empty()) {
            ++nFailed;
            if (failed[(pc - base) / 2]++ == 0 && reports++ < 40) std::fprintf(stderr, "MISMATCH block %06X (%u instructions, sr before %04X):%s\n", pc, ctx.icount, sr, diff.c_str());
        }
    };

    std::string err;
    if (!m.boot(err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    for (int f = 0; f < frames && !m.aborted(); ++f) {
        for (auto it = keys.lower_bound(f); it != keys.upper_bound(f); ++it) m.keyEvent(uint8_t(it->second.first), it->second.second);
        int bits[2] = {0, 0};
        for (auto& j : joys) if (f >= j.start && f < j.start + j.len) bits[j.port] |= j.bits;
        if (randomSeed) {
            if (f == 0) rnd = randomSeed;
            if (f % 6 == 0) for (int p = 0; p < 2; ++p) { rnd = rnd * 1664525u + 1013904223u; rbits[p] = (rnd >> 24) & 31; }
            bits[0] |= int(rbits[0]); bits[1] |= int(rbits[1]);
        }
        m.setPortJoystick(1, bits[1] & 1, bits[1] & 2, bits[1] & 4, bits[1] & 8, bits[1] & 16);
        if (!mousePort) m.setPortJoystick(0, bits[0] & 1, bits[0] & 2, bits[0] & 4, bits[0] & 8, bits[0] & 16);
        m.runFrame();
    }
    size_t blocks = 0, blocksChecked = 0, blocksFailed = 0;
    for (size_t k = 0; k < table.size(); ++k) if (table[k]) { ++blocks; if (checked[k]) ++blocksChecked; if (failed[k]) ++blocksFailed; }
    std::printf("blocks %zu, verified at least once %zu, with mismatches %zu; block runs compared %llu, mismatches %llu, skipped (hardware) %llu, interrupted %llu, jumps to addresses without a block %llu\n",
                blocks, blocksChecked, blocksFailed, (unsigned long long)nChecked, (unsigned long long)nFailed, (unsigned long long)nSkipped, (unsigned long long)nInterrupted, (unsigned long long)nNoBlock);
    return nFailed || nNoBlock ? 2 : 0;
}

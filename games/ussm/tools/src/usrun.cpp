// usrun: Ultimate SuperSkidMarks Recomp without a window, for tests (developer tool, not shipped).
// Usage: usrun <game folder> <frames> [--shot N file.png]... [--key N hexcode] [--joy N bits length] [--joy1 ...]
//              [--mouse N dx dy buttons length] [--moveto N x y] [--click N button] [--pjoy n frame bits length] [--random seed] [--cover file]
//              [--ptr N x y] [--pace boost] [--speed n] [--progdump file]
// joystick bits: 1 up, 2 down, 4 left, 8 right, 16 fire. Mouse buttons: 1 left, 2 right.
// --moveto: from frame N, moves the pointer to x, y (lores pixels of the screen, read from the game's pointer
// sprite) in a few frames; --click N b: button b pressed at frame N for 3 frames.
#include "amiga/cpu.h"
#include "os/env.h"
#include "amiga/machine.h"
#include "us/program.h"
#include "us/amios.h"
#include "us/files.h"
#include "us/game.h"
#include "us/options.h"
#include "us/tvblend.h"
#include "us/render.h"
#include "us/hires.h"
#include "us/carart.h"
#include "us/menucars.h"
#include "us/menuskin.h"
#include "ui/topaz.h"
#include "us/music.h"
#include "us/sound.h"
#include "us/remaster.h"
#ifdef US_HAVE_GPU
#include "us/gpurace.h"
#include <SDL.h>
#endif
#include <thread>
#include "us/engineguard.h"
#include "platform/png_write.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

static bool gTv = false;                          // --tv: the shots with the cars melted (us/tvblend.h, CLASSIC MODE)
static void savePng(const amiga::Machine& m, const std::string& path) {
    std::vector<uint32_t> blended;
    const bool melted = gTv && us::classicCars(m, us::game().a5, blended);
    const auto& fb = melted ? blended : m.framebuffer();
    if (const char* sm = std::getenv("US_SPRMASK"); sm && !m.spriteMask().empty()) {   // which sprites are on the picture
        int n[9] = {};
        for (uint8_t v : m.spriteMask()) ++n[v];
        std::fprintf(stderr, "SPRMASK %s:", path.c_str());
        for (int i = 1; i < 9; ++i) std::fprintf(stderr, " s%d=%d", i - 1, n[i]);
        std::fprintf(stderr, "\n");
    }
    std::vector<uint8_t> rgb;
    rgb.reserve(fb.size() * 3);
    for (uint32_t c : fb) { rgb.push_back(uint8_t(c >> 16)); rgb.push_back(uint8_t(c >> 8)); rgb.push_back(uint8_t(c)); }
    dm::writePng(path, amiga::Machine::kFbWidth, amiga::Machine::kFbHeight, rgb);
}

#ifdef AMIGACORE_STATIC_CPU
extern "C" const rc::Program* rc_get_program(void);
#endif

int main(int argc, char** argv) {
    us::useMachine();
    if (argc < 3) { std::fprintf(stderr, "usage: usrun <folder> <frames> [options]\n"); return 1; }
    std::string msg;
    if (!us::Files::instance().locate({argv[1]}, msg)) { std::fprintf(stderr, "%s\n", msg.c_str()); return 1; }
    std::fprintf(stderr, "%s\n", msg.c_str());
    amiga::Machine m;
    static amiga::Machine* mp = &m;
    static uint32_t ring[256]; static unsigned ri = 0;
    m.log = [](const std::string& s) {
        std::fprintf(stderr, "[f%llu pc %06X] %s\n", (unsigned long long)mp->frameCount(), unsigned(mp->cpu().getPC()), s.c_str());
        static bool dumped = false;
        if (wm::env("US_TRACE") && !dumped && (s.find("exception") != std::string::npos || s.find("FATAL") != std::string::npos)) {
            dumped = true;
            for (unsigned k = 0; k < 64; ++k) std::fprintf(stderr, "%06X%c", ring[(ri + 192 + k) & 255] - us::kProgramBase, (k % 16 == 15) ? '\n' : ' ');
            for (int r = 0; r < 8; ++r) std::fprintf(stderr, "D%d=%08X A%d=%08X\n", r, unsigned(mp->cpu().getD(r)), r, unsigned(mp->cpu().getA(r)));
            if (s.find("exception") != std::string::npos) mp->abort();
        }
    };
    if (wm::env("US_TRACE")) m.onStep = [](amiga::Machine& mm) { const uint32_t pc = uint32_t(mm.cpu().getPC()); if (pc >= 0x200000 && pc < 0x400000 && ring[(ri - 1) & 255] != pc) ring[ri++ & 255] = pc; };
    if (wm::env("US_PRIV")) {
        static std::map<uint32_t, int> seen;
        m.onPrivateRead = [](uint32_t a, int n) {
            if (a < us::kLibArea || a >= us::kStructArea + 0x1000) return;
            if ((a - us::kLibArea) % 0x800 < 0x4C0 && a < us::kStructArea) return;
            if (seen[a]++ == 0) std::fprintf(stderr, "PRIVREAD %06X size %d pc %06X\n", a, n, unsigned(mp->cpu().getPC0()));
        };
    }
    const int frames = std::atoi(argv[2]);
    std::multimap<int, std::string> shots, dumps, natives;
    std::multimap<int, std::pair<int, bool>> keys;
    struct Joy { int start, len, bits, port; };
    std::vector<Joy> joys, pjoys;
    struct Mouse { int start, len, dx, dy, buttons; };
    std::vector<Mouse> mice;
    struct MoveTo { int start, x, y; };
    std::vector<MoveTo> moves;
    std::multimap<int, int> clicks;
    struct Pc { int f, bits, len; };
    std::vector<Pc> pcs;                           // --pc N bits length: keys of the PC (us::kPc...)
    struct Ptr { int f, x, y; };
    std::vector<Ptr> ptrs;                         // --ptr N x y: the mouse of the menu library put at x, y (hires, rows)
    uint32_t randomSeed = 0, rnd = 0, rbits[2] = {0, 0};
    bool mousePort = true;
    int paceBoost = 0;
    std::string progDump, cover;
    for (int i = 3; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--shot" && i + 2 < argc) { shots.insert({std::atoi(argv[i + 1]), argv[i + 2]}); i += 2; }
        else if (a == "--native" && i + 2 < argc) { natives.insert({std::atoi(argv[i + 1]), argv[i + 2]}); i += 2; }
        else if (a == "--dump" && i + 2 < argc) { dumps.insert({std::atoi(argv[i + 1]), argv[i + 2]}); i += 2; }
        else if (a == "--key" && i + 2 < argc) { const int f = std::atoi(argv[i + 1]); const int k = int(std::strtol(argv[i + 2], nullptr, 16));
            keys.insert({f, {k, true}}); keys.insert({f + 4, {k, false}}); i += 2; }
        else if ((a == "--joy" || a == "--joy1") && i + 3 < argc) {
            joys.push_back({std::atoi(argv[i + 1]), std::atoi(argv[i + 3]), std::atoi(argv[i + 2]), a == "--joy1" ? 0 : 1});
            if (a == "--joy1") mousePort = false; i += 3; }
        else if (a == "--mouse" && i + 5 < argc) { mice.push_back({std::atoi(argv[i + 1]), std::atoi(argv[i + 5]), std::atoi(argv[i + 2]), std::atoi(argv[i + 3]), std::atoi(argv[i + 4])}); i += 5; }
        else if (a == "--moveto" && i + 3 < argc) { moves.push_back({std::atoi(argv[i + 1]), std::atoi(argv[i + 2]), std::atoi(argv[i + 3])}); i += 3; }
        else if (a == "--pc" && i + 3 < argc) { pcs.push_back({std::atoi(argv[i + 1]), std::atoi(argv[i + 2]), std::atoi(argv[i + 3])}); i += 3; }
        else if (a == "--ptr" && i + 3 < argc) { ptrs.push_back({std::atoi(argv[i + 1]), std::atoi(argv[i + 2]), std::atoi(argv[i + 3])}); i += 3; }
        else if (a == "--click" && i + 2 < argc) { clicks.insert({std::atoi(argv[i + 1]), std::atoi(argv[i + 2])}); i += 2; }
        else if (a == "--pjoy" && i + 4 < argc) { pjoys.push_back({std::atoi(argv[i + 2]), std::atoi(argv[i + 4]), std::atoi(argv[i + 3]), std::atoi(argv[i + 1])}); i += 4; }   // --pjoy n(0/1) frame bits length
        else if (a == "--tv") { gTv = true; m.setSpriteMask(true); }
        else if (a == "--sprmask") m.setSpriteMask(true);
        else if (a == "--random" && i + 1 < argc) randomSeed = uint32_t(std::strtoul(argv[++i], nullptr, 0));
        else if (a == "--progdump" && i + 1 < argc) progDump = argv[++i];
        else if (a == "--cover" && i + 1 < argc) { cover = argv[++i]; m.coverage.assign(1u << 23, 0); }
        else if (a == "--speed" && i + 1 < argc) m.setCpuSpeed(std::atoi(argv[++i]));
        else if (a == "--pace" && i + 1 < argc) paceBoost = std::atoi(argv[++i]);
    }
    us::options().logCalls = wm::env("US_LOGCALLS") != nullptr;
    us::options().logFiles = wm::env("US_LOGFILES") != nullptr;
    us::game().reserveVehicles = wm::env("US_RESERVE") != nullptr;   // the flying vehicles offered too (us/game.h)
    if (!mousePort) m.setPortDevice(0, amiga::Machine::PortDevice::Joystick);
    if (const char* bp = wm::env("US_BP")) {           // US_BP=hex,hex,... (program offsets): log every pass
        std::string l = bp; size_t p = 0;
        static std::map<uint32_t, int> hits;
        while (p < l.size()) {
            size_t q = l.find(',', p); if (q == std::string::npos) q = l.size();
            const uint32_t a = us::kProgramBase + uint32_t(std::strtoul(l.substr(p, q - p).c_str(), nullptr, 16)); p = q + 1;
            m.addHook(a, [a](amiga::Machine& mm) {
                static const long from = wm::env("US_BPFROM") ? std::atol(wm::env("US_BPFROM")) : 0, maxHits = wm::env("US_BPMAX") ? std::atol(wm::env("US_BPMAX")) : 20;
                if (long(mm.frameCount()) >= from && hits[a]++ < maxHits) std::fprintf(stderr, "BP %06X frame %llu ret=%06X d0=%08X d1=%08X d2=%08X a0=%08X a1=%08X a2=%08X a5=%08X\n", a - us::kProgramBase, (unsigned long long)mm.frameCount(), unsigned(mm.peek32(uint32_t(mm.cpu().getA(7))) - us::kProgramBase), unsigned(mm.cpu().getD(0)), unsigned(mm.cpu().getD(1)), unsigned(mm.cpu().getD(2)), unsigned(mm.cpu().getA(0)), unsigned(mm.cpu().getA(1)), unsigned(mm.cpu().getA(2)), unsigned(mm.cpu().getA(5)));
                mm.cpu().execute();
            });
        }
    }
    std::string err;
#ifdef AMIGACORE_STATIC_CPU
    if (const char* mod = wm::env("US_MODULE")) {
        if (!us::loadProgramModule(mod, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    } else us::setRecompiledProgram(rc_get_program());
#endif
    us::game().display.names[0] = {"1016 X 572", "1524 X 858"};         // as the port fills them in (0.6.1: the
    us::game().display.names[1] = {"2560 X 1440"};                      // desktop's own resolution in fullscreen)
    if (wm::env("US_FULLSCREEN")) us::game().display.mode = 1;          // US_FULLSCREEN=1: FULLSCREEN (else WINDOW)
    if (wm::env("US_DEBUGPLAYERS")) us::game().debugPlayers = true;
    if (!m.boot(err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    if (!progDump.empty()) {
        std::ofstream o(progDump, std::ios::binary);
        for (uint32_t a = us::kProgramBase; a < us::kProgramBase + us::kProgramSize; ++a) o.put(char(m.peek8(a)));
    }
#ifndef AMIGACORE_STATIC_CPU
    if (const char* wv = wm::env("US_WATCH")) {      // US_WATCH=address (hex): the instructions that change that word
        static uint32_t wa = uint32_t(std::strtoul(wv, nullptr, 16)), last = 0, lastPc = 0; static int left = wm::env("US_WATCHMAX") ? std::atoi(wm::env("US_WATCHMAX")) : 20;
        last = m.peek16(wa);
        m.onInstruction = [](amiga::Machine& mm, uint32_t pc) {
            const uint32_t v = mm.peek16(wa);
            if (v != last && left > 0) { --left; std::fprintf(stderr, "WATCH $%X: %04X -> %04X before pc %X (after %X) frame %llu line %d\n", wa, last, v, pc - us::kProgramBase, lastPc - us::kProgramBase, (unsigned long long)mm.frameCount(), mm.beamLine()); }
            last = v; lastPc = pc;
        };
    }
#endif
    if (const char* bl = wm::env("US_BLITLOG")) {   // US_BLITLOG=frame: every blit of that frame
        static long bf = std::atol(bl);
        m.onCustomWrite = [](uint32_t off, uint16_t v) {
            if (long(mp->frameCount()) != bf || (off != 0x058 && off != 0x05E)) return;
            auto r = [](uint32_t o) { return mp->customReg(o); };
            auto pt = [&](uint32_t o) { return unsigned(uint32_t(r(o)) << 16 | r(o + 2)); };
            std::fprintf(stderr, "BLIT size %04X con0 %04X con1 %04X fwm %04X lwm %04X A %06X B %06X C %06X D %06X mod a%d b%d c%d d%d adat %04X bdat %04X cdat %04X pc %06X\n",
                v, r(0x040), r(0x042), r(0x044), r(0x046), pt(0x050), pt(0x04C), pt(0x048), pt(0x054), int16_t(r(0x064)), int16_t(r(0x062)), int16_t(r(0x060)), int16_t(r(0x066)), r(0x074), r(0x072), r(0x070), unsigned(mp->cpu().getPC()) - us::kProgramBase);
        };
    }
    if (const char* al = wm::env("US_AUDLC")) {     // US_AUDLC=hex address: the frames a sound channel starts there
        static uint32_t want = uint32_t(std::strtoul(al, nullptr, 16));
        static uint16_t hi[4] = {};
        auto prev = m.onCustomWrite;
        m.onCustomWrite = [prev](uint32_t off, uint16_t v) {
            if (prev) prev(off, v);
            if (off < 0x0A0 || off >= 0x0E0 || (off & 0xF) > 2) return;
            const int ch = int(off - 0x0A0) >> 4;
            if ((off & 0xF) == 0) { hi[ch] = v; return; }
            const uint32_t a = uint32_t(hi[ch]) << 16 | v;
            if (a == want) std::fprintf(stderr, "AUDLC ch%d %06X frame %llu pc %06X\n", ch, unsigned(a), (unsigned long long)mp->frameCount(), unsigned(mp->cpu().getPC()));
        };
    }
    if (const char* cl = wm::env("US_COLLOG")) {    // US_COLLOG=frame: writes to BPLCON3, BPLCON4 and the colours
        static long cf = std::atol(cl);
        auto prev = m.onCustomWrite;
        m.onCustomWrite = [prev](uint32_t off, uint16_t v) {
            if (prev) prev(off, v);
            static long cto = wm::env("US_COLLOGTO") ? std::atol(wm::env("US_COLLOGTO")) : cf;
            if (long(mp->frameCount()) < cf || long(mp->frameCount()) > cto || !(off == 0x104 || off == 0x1FC || off == 0x106 || off == 0x10C || (off >= 0x180 && off < 0x1C0) || (off >= 0x120 && off < 0x180) || off == 0x084 || off == 0x086 || off == 0x08A || off == 0x09C)) return;
            std::fprintf(stderr, "COL %03X=%04X frame %ld line %d pc %06X ret %06X\n", unsigned(off), v, long(mp->frameCount()), int(mp->beamLine()), unsigned(mp->cpu().getPC()), unsigned(mp->peek32(uint32_t(mp->cpu().getA(7)))));
        };
    }
    if (const char* aw = wm::env("US_AUDWR")) {     // US_AUDWR=from,to: writes to the sound registers and DMACON
        static long af = std::atol(aw), at = std::atol(std::strchr(aw, ',') + 1);
        auto prev = m.onCustomWrite;
        m.onCustomWrite = [prev](uint32_t off, uint16_t v) {
            if (prev) prev(off, v);
            const long f = long(mp->frameCount());
            if (f < af || f > at || !((off >= 0x0A0 && off < 0x0E0) || off == 0x096)) return;
            std::fprintf(stderr, "AW %ld %03X=%04X pc %06X ret %06X\n", f, unsigned(off), v, unsigned(mp->cpu().getPC()), unsigned(mp->peek32(uint32_t(mp->cpu().getA(7)))));
        };
    }
    static us::EngineGuard guard;                // US_ENGINEGUARD=1: as the game (us/engineguard.h)
    if (wm::env("US_ENGINEGUARD")) guard.install(m);
    int px = -1, py = -1;                          // pointer position as the program shows it (sprite 0)
    for (int f = 0; f < frames && !m.aborted(); ++f) {
        for (auto it = keys.lower_bound(f); it != keys.upper_bound(f); ++it) { m.keyEvent(uint8_t(it->second.first), it->second.second); us::osKeyEvent(m, uint8_t(it->second.first), it->second.second); }
        int bits[2] = {0, 0};
        for (auto& j : joys) if (f >= j.start && f < j.start + j.len) bits[j.port] |= j.bits;
        if (randomSeed) {
            if (f == 0) rnd = randomSeed;
            if (f % 6 == 0) for (int p = 0; p < 2; ++p) { rnd = rnd * 1664525u + 1013904223u; rbits[p] = (rnd >> 24) & 31; }
            bits[0] |= int(rbits[0]); bits[1] |= int(rbits[1]);
        }
        for (int n = 0; n < 2; ++n) {
            int pb = 0;
            for (auto& j : pjoys) if (j.port == n && f >= j.start && f < j.start + j.len) pb |= j.bits;
            m.setParallelJoystick(n, pb & 1, pb & 2, pb & 4, pb & 8, pb & 16);
        }
        m.setPortJoystick(1, bits[1] & 1, bits[1] & 2, bits[1] & 4, bits[1] & 8, bits[1] & 16, bits[1] & 32);
        us::game().padDir[0] = (bits[1] & 4) ? -1 : (bits[1] & 8) ? 1 : 0;      // as game_main (the horn reads it)
        if (!mousePort) m.setPortJoystick(0, bits[0] & 1, bits[0] & 2, bits[0] & 4, bits[0] & 8, bits[0] & 16);
        else {
            int dx = 0, dy = 0, b = 0;
            for (auto& mo : mice) if (f >= mo.start && f < mo.start + mo.len) { dx += mo.dx; dy += mo.dy; b |= mo.buttons; }
            for (auto& mv : moves) if (f >= mv.start && f < mv.start + 40 && px >= 0) {
                // the game moves its pointer by the mouse counters (1 count = 1 lores pixel, as measured)
                dx += std::clamp(mv.x - px, -12, 12); dy += std::clamp(mv.y - py, -12, 12);
            }
            for (auto it = clicks.begin(); it != clicks.end(); ++it) if (f >= it->first && f < it->first + 3) b |= it->second;
            m.setPortMouse(0, dx, dy, b & 1, b & 2);
        }
        us::game().pcKeys = 0;
        for (auto& pk : pcs) if (f >= pk.f && f < pk.f + pk.len) us::game().pcKeys |= uint8_t(pk.bits);
        if (const char* np = wm::env("US_PADS")) us::game().pads = std::atoi(np);
        if (const char* f1 = wm::env("US_F1"); f1 && f == std::atoi(f1)) us::game().readmeKey = true;
        for (auto& pp : ptrs) if (f >= pp.f && f < pp.f + 4) { m.poke16(0x23328E, uint16_t(pp.x)); m.poke16(0x233290, uint16_t(pp.y)); m.poke16(0x2331A6, uint16_t(pp.x)); m.poke16(0x2331A8, uint16_t(pp.y)); m.poke16(0x23319E, 0xFFFF); }
        if (paceBoost) m.setCpuSpeed(us::paceSpeed(wm::env("US_BASE") ? std::atoi(wm::env("US_BASE")) : us::kCpuBase, paceBoost));
        if (const char* ad = wm::env("US_A5DUMP")) {    // US_A5DUMP=f1,f2,...: a5-32768 .. a5 into /tmp/a5_<f>.bin
            std::string l = std::string(",") + ad + ",";
            if (l.find("," + std::to_string(f) + ",") != std::string::npos && us::game().a5) {
                std::ofstream o("/tmp/a5_" + std::to_string(f) + ".bin", std::ios::binary);
                for (uint32_t a = us::game().a5 - 32768; a < us::game().a5; ++a) o.put(char(m.peek8(a)));
            }
        }
        if (const char* md = wm::env("US_MEMDUMP")) {   // US_MEMDUMP=f1,f2,...: the first 4 MB into /tmp/mem_<f>.bin (+ a5 in mem_<f>.a5)
            std::string l = std::string(",") + md + ",";
            if (l.find("," + std::to_string(f) + ",") != std::string::npos) {
                std::ofstream o("/tmp/mem_" + std::to_string(f) + ".bin", std::ios::binary);
                for (uint32_t a = 0; a < (wm::env("US_DUMPBIG") ? 0x1000000u : 0x400000u); ++a) o.put(char(m.peek8(a)));
                std::ofstream o2("/tmp/mem_" + std::to_string(f) + ".a5"); o2 << us::game().a5;
            }
        }
        if (const char* pk = wm::env("US_POKE")) {      // US_POKE=frame:addr:value16,... (hex address and value)
            std::string l = pk; size_t p0 = 0;
            while (p0 < l.size()) {
                size_t q = l.find(',', p0); if (q == std::string::npos) q = l.size();
                const std::string it = l.substr(p0, q - p0); p0 = q + 1;
                unsigned fr = 0, ad = 0, va = 0;
                if (std::sscanf(it.c_str(), "%u:%x:%x", &fr, &ad, &va) == 3 && int(fr) == f) m.poke16(ad, uint16_t(va));
            }
        }
        // US_FRAMEMS=ms: frames of the game that take longer than ms (wall time), with the CPU speed; with --pace the
        // boost adapts as in the game (us/game_main.cpp)
        static const double frameMsLimit = wm::env("US_FRAMEMS") ? std::atof(wm::env("US_FRAMEMS")) : -1;
        const int speedNow = paceBoost ? us::paceSpeed(wm::env("US_BASE") ? std::atoi(wm::env("US_BASE")) : us::kCpuBase, paceBoost) : 0;
        const auto tf0 = std::chrono::steady_clock::now();
        // US_WAV=file,from,to[,classic]: the sound of those frames into a WAV (48 kHz stereo), with the remastered music
        // (us/music.h) or, with "classic", Paula's own (hard left / right as the game sets it)
        static const char* wavArg = wm::env("US_WAV");
        static std::string wavFile; static long wavFrom = 0, wavTo = -1; static bool wavClassic = false; static std::vector<int16_t> wav;
        if (wavArg && wavTo < 0) {
            char fn[512] = {}; char cl[32] = {};
            std::sscanf(wavArg, "%511[^,],%ld,%ld,%31s", fn, &wavFrom, &wavTo, cl);
            wavFile = fn; wavClassic = std::string(cl) == "classic";
            m.setAudioRate(48000);
        }
        if (wavArg) {
            us::music().before(m, !wavClassic);
            static const bool wavMusicOnly = wm::env("US_WAVMUSIC") != nullptr;   // US_WAVMUSIC=1: the sound effects muted
            if (wavMusicOnly) for (int c = 0; c < 4; ++c) if (m.channelGroup(c) != 1) m.setChannelMute(c, true);
            // the sound of the race (us/sound.h; US_SNDOFF=1: as the game plays it). The track is recognised with
            // the index of the remastered tracks (no pictures needed); the race from the port's picture (below)
            static const bool sndOn = !wavMusicOnly && !wm::env("US_SNDOFF");
            if (sndOn) { if (f == 0) us::Remaster::instance().setPool(wm::env("US_POOL") ? wm::env("US_POOL") : "/nonexistent"); us::sound().before(m); }
        }
        m.runFrame();
        if (wavArg) {
            auto& a = m.audioOut();
            us::music().after(m, a, 48000, 256, !wavClassic);
            us::sound().after(m, a, 48000);
            {
                static us::Renderer sr;
                static std::vector<uint32_t> spx;
                static std::vector<uint8_t> smk;
                if (const uint32_t a5 = us::game().a5) us::racePlayers(m, a5, sr);
                us::sound().setRacing(us::game().a5 && sr.render(m, spx, smk, 1016, 286, 26));
            }
            if (f >= wavFrom && f <= wavTo) wav.insert(wav.end(), a.begin(), a.end());
            a.clear();
            if (f == wavTo) {
                std::ofstream o(wavFile, std::ios::binary);
                auto w32 = [&](uint32_t v) { o.put(char(v)); o.put(char(v >> 8)); o.put(char(v >> 16)); o.put(char(v >> 24)); };
                auto w16 = [&](uint16_t v) { o.put(char(v)); o.put(char(v >> 8)); };
                const uint32_t bytes = uint32_t(wav.size() * 2);
                o.write("RIFF", 4); w32(36 + bytes); o.write("WAVEfmt ", 8); w32(16); w16(1); w16(2); w32(48000); w32(48000 * 4); w16(4); w16(16);
                o.write("data", 4); w32(bytes); o.write(reinterpret_cast<const char*>(wav.data()), std::streamsize(bytes));
                std::fprintf(stderr, "WAV %s: %zu samples\n", wavFile.c_str(), wav.size() / 2);
            }
        }
        if (frameMsLimit >= 0) {
            const double fms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tf0).count();
            if (paceBoost && speedNow > us::kCpuBase) {
                if (fms > 13) paceBoost = std::max(16, paceBoost * 3 / 4);
                else if (fms < 7) paceBoost = std::min(256, paceBoost + paceBoost / 4);
            }
            if (fms > frameMsLimit) std::fprintf(stderr, "FRAME %d %.1f ms speed %d\n", f, fms, speedNow);
        }
        if (auto& bp = us::game().beep; bp.pending) {     // the countdown beep the port plays (us/extravoice.h)
            bp.pending = false;
            std::fprintf(stderr, "BEEP frame %d start %06X words %d period %d volume %d\n", f, unsigned(bp.start), bp.words, bp.period, bp.volume);
        }
        if (wm::env("US_ENGINEGUARD")) {
            static us::Renderer gr;
            static std::vector<uint32_t> gpx;
            static std::vector<uint8_t> gmk;
            if (const uint32_t a5 = us::game().a5) us::racePlayers(m, a5, gr);
            const bool rc = us::game().a5 && gr.render(m, gpx, gmk, 1016, 286, 26);
            guard.update(rc);
            if (const char* cl = wm::env("US_CHLOG"); cl && f >= std::atoi(cl) && f < std::atoi(cl) + (wm::env("US_CHLEN") ? std::atoi(wm::env("US_CHLEN")) : 300)) {
                std::fprintf(stderr, "CH %d race %d:", f, int(rc));
                for (int c = 0; c < 4; ++c) std::fprintf(stderr, " %06X/%02X/L%04X%s", unsigned(m.channelStart(c)), m.customReg(0xA8 + c * 16) & 0x7F, m.customReg(0xA4 + c * 16), m.channelMuted(c) ? "M" : "");
                std::fprintf(stderr, " dma %04X\n", m.customReg(0x02) & 15);
            }
        }
        {   // sprite 0 = pointer: position in lores pixels of the screen (hstart - $81, vstart - $2C)
            const uint16_t pos = m.customReg(0x140), ctl = m.customReg(0x142);
            const int h = ((pos & 0xFF) << 1) | (ctl & 1), v = (pos >> 8) | ((ctl & 4) << 6);
            if (pos || ctl) { px = h - 0x81; py = v - 0x2C; }
            if (wm::env("US_PTR") && f % 10 == 0) std::fprintf(stderr, "PTR %d %d %d\n", f, px, py);
        }
        if (wm::env("US_COP") && f == std::atoi(wm::env("US_COP"))) {      // registers and the copper list in use
            std::fprintf(stderr, "BPLCON0=%04X(first %04X) BPLCON1=%04X BPLCON2=%04X FMODE=%04X BPLCON3=%04X BPLCON4=%04X DIW=%04X-%04X DDF=%04X-%04X DMACON=%04X\n", m.customReg(0x100), m.firstBplCon0, m.customReg(0x102), m.customReg(0x104), m.customReg(0x1FC), m.customReg(0x106), m.customReg(0x10C), m.customReg(0x08E), m.customReg(0x090), m.customReg(0x092), m.customReg(0x094), m.dmaconState());
            const uint32_t cop = (uint32_t(m.customReg(0x080)) << 16 | m.customReg(0x082));
            std::fprintf(stderr, "COP1LC=%06X\n", unsigned(cop));
            for (int i = 0; i < 400; ++i) { const uint16_t a = m.peek16(cop + 4 * i), b = m.peek16(cop + 4 * i + 2); if (a >= 0x180 && a < 0x1C0 && !wm::env("US_COPCOL")) continue; std::fprintf(stderr, "%04X %04X  ", a, b); if (i % 8 == 7) std::fprintf(stderr, "\n"); if (a == 0xFFFF) break; }
            std::fprintf(stderr, "\n");
        }
        if (const char* tb = wm::env("US_TAB"); tb && f >= 590 && f < 660) {   // US_TAB=pointer: 8 longwords of the table
            const uint32_t t = m.peek32(uint32_t(std::strtoul(tb, nullptr, 16)));
            std::fprintf(stderr, "TAB %d", f);
            for (int k = 0; k < 8; ++k) std::fprintf(stderr, " %08X", unsigned(m.peek32(t + 4u * uint32_t(k))));
            std::fprintf(stderr, "\n");
        }
        if (const char* pb = wm::env("US_PADBACK")) {   // US_PADBACK=from,len: the second button of a controller (us::Game::padBack) held
            const int from = std::atoi(pb), len = std::strchr(pb, ',') ? std::atoi(std::strchr(pb, ',') + 1) : 6;
            if (f >= from && f < from + len) us::game().padBack = true;
        }
        if (const char* ga = wm::env("US_GADALL"); ga && f == std::atoi(ga)) {     // US_GADALL=frame: the gadgets of the active list
            const uint32_t a5g = us::game().a5, lsg = m.peek32(a5g + uint32_t(-31864));
            const int lig = int(m.peek16(a5g + uint32_t(-32624)));
            const uint32_t arr = m.peek32(lsg + uint32_t(lig) * 32 + 4);
            const int ng = int(m.peek32(lsg + uint32_t(lig) * 32) / 32);
            for (int i = 0; i < ng && i < 64; ++i) {
                const uint32_t g = arr + uint32_t(i) * 32, tp = m.peek32(g + 24);
                std::string t; for (int k = 0; k < 20 && tp; ++k) { const uint8_t c = m.peek8(tp + uint32_t(k)); t += c ? char(c) : '|'; }
                std::fprintf(stderr, "GAD list %d #%d xy %d,%d wh %d,%d type %d +10 %d v %d n %d +16 %04X %04X '%s'\n", lig, i, int16_t(m.peek16(g)), int16_t(m.peek16(g + 2)),
                             int16_t(m.peek16(g + 4)), int16_t(m.peek16(g + 6)), int16_t(m.peek16(g + 8)), int16_t(m.peek16(g + 10)), m.peek16(g + 12), m.peek16(g + 14), m.peek16(g + 16), m.peek16(g + 18), t.c_str());
            }
        }
        if (const char* rd = wm::env("US_RECDUMP"); rd && f == std::atoi(rd)) {   // US_RECDUMP=frame: the car records (x, y, picture, vehicle)
            const uint32_t a5r = us::game().a5, recs = m.peek32(a5r + uint32_t(-32384));
            std::fprintf(stderr, "RECS %06X cars-1 %d\n", unsigned(recs), int16_t(m.peek16(a5r + uint32_t(-32662))));
            for (uint32_t c = 0; c < 16 && recs; ++c) {
                const uint32_t r = recs + c * 266;
                std::fprintf(stderr, "REC %u x %d y %d pic %06X pic2 %06X img %d veh %06X +76 %d +7c %d paint %03X\n", unsigned(c), int32_t(m.peek32(r + 64)) >> 16, int32_t(m.peek32(r + 68)) >> 16,
                             unsigned(m.peek32(r + 136)), unsigned(m.peek32(r + 142)), m.peek16(r + 120), unsigned(m.peek32(r + 148)), int16_t(m.peek16(r + 0x76)), int16_t(m.peek16(r + 0x7c)), m.peek16(r + 158));
            }
            for (int sp = 0; sp < 8; ++sp) std::fprintf(stderr, "SPRPT%d %06X\n", sp, unsigned(m.customReg(0x120 + sp * 4) << 16 | m.customReg(0x122 + sp * 4)));
        }
        if (const char* sd = wm::env("US_SHADOWDBG"); sd && f >= std::atoi(sd) && f < std::atoi(sd) + 12) {   // colour counts of car 0's picture, per frame
            const uint32_t a5r = us::game().a5, recs = m.peek32(a5r + uint32_t(-32384));
            if (recs) {
                const uint32_t pic = m.peek32(recs + 136);
                int n1 = 0, n2 = 0, n3 = 0; std::string rows;
                for (int r = 0; r < 86; ++r) {
                    const uint32_t a = pic - 5 * 16 + uint32_t(r) * 16; int c1 = 0;
                    for (int k = 0; k < 8; ++k) { const uint8_t da = m.peek8(a + uint32_t(k)), db = m.peek8(a + 8 + uint32_t(k));
                        n1 += __builtin_popcount(da & ~db & 0xFF); n2 += __builtin_popcount(~da & db & 0xFF); n3 += __builtin_popcount(da & db); c1 += __builtin_popcount(da & ~db & 0xFF); }
                    (void)c1;
                }
                std::fprintf(stderr, "SHADOW f%d pic %06X img %d c1 %d c2 %d c3 %d\n", f, unsigned(pic), m.peek16(recs + 120), n1, n2, n3);
            }
        }
        if (wm::env("US_FOCUS") && f % 10 == 0) {      // US_FOCUS=1: active list, the gadget of the fire button (list + 22): type, values, value
            const uint32_t a5f = us::game().a5, lsf = a5f ? m.peek32(a5f + uint32_t(-31864)) : 0;
            const int lif = a5f ? int(m.peek16(a5f + uint32_t(-32624))) : -1;
            if (lsf && lif >= 0 && lif < 10) {
                const uint32_t hdr = lsf + uint32_t(lif) * 32, arr = m.peek32(hdr + 4), cur = m.peek32(hdr + 22);
                const int idx = arr && cur >= arr && (cur - arr) % 32 == 0 ? int((cur - arr) / 32) : -1;
                std::fprintf(stderr, "FOCUS %d list %d gad %d type %d n %d v %d menuButtons %04X\n", f, lif, idx, idx >= 0 ? int(m.peek16(cur + 8)) : -1,
                             idx >= 0 ? int(m.peek16(cur + 14)) : -1, idx >= 0 ? int(m.peek16(cur + 12)) : -1, unsigned(us::game().menuButtons));
            }
        }
        if (const char* pk = wm::env("US_PEEK"); pk && f % 10 == 0) {     // US_PEEK=hex,hex: words at those addresses
            std::string l = pk; size_t p = 0; std::fprintf(stderr, "PEEK %d", f);
            while (p < l.size()) { size_t q = l.find(',', p); if (q == std::string::npos) q = l.size();
                std::fprintf(stderr, " %04X", m.peek16(uint32_t(std::strtoul(l.substr(p, q - p).c_str(), nullptr, 16)))); p = q + 1; }
            std::fprintf(stderr, "\n");
        }
        if (const char* gw = wm::env("US_GADWATCH"); gw && (f % 10 == 0 || wm::env("US_GADEVERY"))) {     // US_GADWATCH=list,slot: value and text
            const int l = std::atoi(gw), g = std::atoi(std::strchr(gw, ',') + 1);
            const uint32_t a5 = uint32_t(m.cpu().getA(5)), lists = m.peek32(a5 - 31864);
            if (a5 >= 0x200000 && lists) {
                const uint32_t a = m.peek32(lists + uint32_t(l) * 32 + 4) + uint32_t(g) * 32;
                std::string t; const uint32_t tp = m.peek32(a + 24); const int tl = m.peek16(a + 22);
                for (int k = 0; k < tl && k < 40 && tp; ++k) t += char(m.peek8(tp + uint32_t(k)));
                std::fprintf(stderr, "GAD %d val %d/%d humans %d %s\n", f, m.peek16(a + 12), m.peek16(a + 14), int16_t(m.peek16(0x23E350 - 31798)), t.c_str());
            }
        }
        if (wm::env("US_GADDUMP") && f == std::atoi(wm::env("US_GADDUMP"))) {   // the gadget lists of the menu library
            const uint32_t a5 = uint32_t(m.cpu().getA(5)), lists = m.peek32(a5 - 31864);
            for (int l = 0; l < 16; ++l) {
                const uint32_t h = lists + uint32_t(l) * 32, arr = m.peek32(h + 4);
                if (!arr) continue;
                std::fprintf(stderr, "list %d header %06X arr %06X:", l, unsigned(h), unsigned(arr));
                for (int k = 0; k < 8; ++k) std::fprintf(stderr, " %04X", m.peek16(h + uint32_t(k) * 2));
                std::fprintf(stderr, "\n");
                for (int g = 0; g < 40; ++g) {
                    const uint32_t a = arr + uint32_t(g) * 32;
                    if (!m.peek16(a + 4) || m.peek16(a + 4) > 640) continue;
                    std::fprintf(stderr, "  slot %2d x %3d y %3d w %3d h %2d type %d val %d/%d :", g, m.peek16(a), m.peek16(a + 2), m.peek16(a + 4), m.peek16(a + 6), m.peek16(a + 8), m.peek16(a + 12), m.peek16(a + 14));
                    std::string t; const uint32_t tp = m.peek32(a + 24); const int tl = m.peek16(a + 22);
                    for (int k = 0; k < tl && k < 40 && tp; ++k) t += char(m.peek8(tp + uint32_t(k)));
                    std::fprintf(stderr, " %s\n", t.c_str());
                }
            }
        }
        if (wm::env("US_SPR") && f == std::atoi(wm::env("US_SPR"))) std::fprintf(stderr, "A5 %08X FMODE %04X BPLCON0 %04X\n%s\n", unsigned(m.cpu().getA(5)), m.customReg(0x1FC), m.customReg(0x100), m.debugSprites().c_str());
        if (wm::env("US_AUDSTAT")) {                 // loudness of the sound, every 50 frames
            static double acc = 0; static long n = 0;
            for (int16_t v : m.audioOut()) { acc += double(v) * v; ++n; }
            m.audioOut().clear();
            if (f % 50 == 49) { std::fprintf(stderr, "AUD %d rms %.0f list %d\n", f, n ? std::sqrt(acc / double(n)) : 0.0, us::game().lastList); acc = 0; n = 0; }
        }
        if (const char* cw = wm::env("US_CWLOG")) {   // custom writes of one frame (offset=value@line)
            static int want = std::atoi(cw);
            if (f == want - 1) m.onCustomWrite = [&m](uint32_t o, uint16_t v) { if ((o & 0x1FE) >= 0x80 && (o & 0x1FE) < 0x96 || (o & 0x1FE) >= 0xE0 && (o & 0x1FE) < 0x110 || (o & 0x1FE) >= 0x120 && (o & 0x1FE) < 0x180) std::fprintf(stderr, "CW %03X=%04X@%d\n", unsigned(o & 0x1FE), v, m.beamLine()); };
            if (f == want) m.onCustomWrite = nullptr;
        }
        if (const char* pl = wm::env("US_PICLOG"); pl && f >= std::atoi(pl) && us::game().a5) {   // picture of car 0, every frame
            const uint32_t recs = m.peek32(us::game().a5 - 32384);
            if (recs) std::fprintf(stderr, "PIC %d %X %X list %d\n", f, unsigned(m.peek32(recs + 136)), unsigned(m.peek32(recs + 142)), us::game().lastList);
        }
        if (const char* pd = wm::env("US_PICDUMP"); pd && f == std::atoi(pd) && us::game().a5) {   // pictures of the cars, as text
            const uint32_t recs = m.peek32(us::game().a5 - 32384);
            for (uint32_t c = 0; c < 8 && recs; ++c) {
                const uint32_t pic = m.peek32(recs + c * 266 + 136);
                std::fprintf(stderr, "PICDUMP car %u pic %X paint %04X\n", c, pic, m.peek16(recs + c * 266 + 158));
                for (int r = -5; r < 81; ++r) {
                    std::string line;
                    for (int k = 0; k < 8; ++k) {
                        const uint8_t a = m.peek8(pic + uint32_t(r * 16 + k)), b = m.peek8(pic + uint32_t(r * 16 + 8 + k));
                        for (int bit = 7; bit >= 0; --bit) line += ".123"[((a >> bit) & 1) | ((b >> bit) & 1) << 1];
                    }
                    if (line.find_first_not_of('.') != std::string::npos) std::fprintf(stderr, "%3d %s\n", r, line.c_str());
                }
            }
        }
        if (const char* ct = wm::env("US_CARTRACE"); ct && f >= std::atoi(ct) && us::game().a5) {   // US_CARTRACE=from: x, y of cars 0-3 and the camera every frame
            const uint32_t recs = m.peek32(us::game().a5 - 32384);
            std::fprintf(stderr, "TRACE %d", f);
            for (uint32_t c = 0; c < 4 && recs; ++c) { const uint32_t r = recs + c * 266; std::fprintf(stderr, " %.3f,%.3f", int32_t(m.peek32(r + 64)) / 65536.0, int32_t(m.peek32(r + 68)) / 65536.0); }
            std::fprintf(stderr, "\n");
        }
        if (wm::env("US_CARLOG") && f % 10 == 0 && us::game().a5) {    // the car records: x, y, angle, picture buffers
            const uint32_t recs = m.peek32(us::game().a5 - 32384);
            std::fprintf(stderr, "CARS %d", f);
            for (uint32_t c = 0; c < 8 && recs; ++c) {
                const uint32_t r = recs + c * 266;
                uint32_t h1 = 0, h2 = 0;
                for (uint32_t k = 0; k < 1384; k += 4) { h1 = h1 * 31 + m.peek32(m.peek32(r + 136) + k); h2 = h2 * 31 + m.peek32(m.peek32(r + 142) + k); }
                std::fprintf(stderr, " [%d %.0f,%.0f a%d %X:%08X %X:%08X]", c, int32_t(m.peek32(r + 64)) / 65536.0, int32_t(m.peek32(r + 68)) / 65536.0,
                             int16_t(m.peek16(r + 120)), m.peek32(r + 136), h1, m.peek32(r + 142), h2);
            }
            std::fprintf(stderr, " BPL %X\n", unsigned(m.customReg(0xE0)) << 16 | m.customReg(0xE2));
        }
        if (const char* rl = wm::env("US_REL"); rl && (f == std::atoi(rl) || (std::atoi(rl) < 0 && f % (-std::atoi(rl)) == 0))) {
            static us::Renderer rr;
            std::fprintf(stderr, "REL %d\n%s", f, rr.relation(m).c_str());
        }
        static us::Renderer nr;                       // the native picture: kept up to date at every frame, as in the game
        if (!natives.empty() && us::game().a5 && f + 1 < natives.rbegin()->first) {
            std::vector<uint32_t> px; std::vector<uint8_t> mk;
            us::racePlayers(m, us::game().a5, nr);
            nr.render(m, px, mk, 1016, 286, 26);
        }
        if (const char* na = wm::env("US_NATIVEALL"); na && f >= std::atoi(na) && natives.find(f) == natives.end()) {   // the renderer every frame (what it learns)
            us::racePlayers(m, us::game().a5, nr);
            std::vector<uint32_t> px; std::vector<uint8_t> mk;
            nr.render(m, px, mk, 1016, 286, 26);
        }
        for (auto it = natives.lower_bound(f); it != natives.upper_bound(f); ++it) {   // the native picture of the race
            us::racePlayers(m, us::game().a5, nr);
            std::fprintf(stderr, "native %d: humans %zu single %d\n", f, nr.humans.size(), int(nr.single));
            if (wm::env("US_BANDPAL")) for (const auto& b : us::copperBands(m)) {
                std::fprintf(stderr, "band %d-%d BPLCON0 %04X BPLCON3 %04X BPLCON4 %04X sprites:", b.first, b.last, b.bplcon0, b.bplcon3, b.bplcon4);
                const int e = (b.bplcon4 >> 4) & 15, o = b.bplcon4 & 15;
                for (int k = 0; k < 16; ++k) std::fprintf(stderr, " %06X", b.colour[e * 16 + k] & 0xFFFFFF);
                std::fprintf(stderr, " | pf"); for (int k = 0; k < 16; ++k) std::fprintf(stderr, " %06X", b.colour[(k ^ (b.bplcon4 >> 8)) & 255] & 0xFFFFFF);
                if (o != e) { std::fprintf(stderr, " | odd"); for (int k = 0; k < 16; ++k) std::fprintf(stderr, " %06X", b.colour[o * 16 + k] & 0xFFFFFF); }
                std::fprintf(stderr, "\n");
            }
            if (const char* hp = wm::env("US_HUMANS")) { nr.humans.clear(); for (const char* q = hp; *q; ++q) if (*q >= '0' && *q <= '7') nr.humans.push_back(*q - '0'); }
            std::vector<uint32_t> px; std::vector<uint8_t> mk;
            const int W = wm::env("US_NATIVEW") ? std::atoi(wm::env("US_NATIVEW")) : 1016, L = 286;
            if (wm::env("US_NATIVETIME")) {
                const auto t0 = std::chrono::steady_clock::now();
                for (int k = 0; k < 50; ++k) nr.render(m, px, mk, W, L, 26);
                std::fprintf(stderr, "native: %.2f ms per picture\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 50);
            }
            nr.render(m, px, mk, W, L, 26); nr.render(m, px, mk, W, L, 26);     // the renderer starts a race after 2 frames
            if (nr.render(m, px, mk, W, L, 26)) {
                { size_t sh = 0, body = 0; for (uint8_t v : mk) { sh += (v & 0x40) != 0; body += v && !(v & 0x40) && !(v & 0x80); } std::fprintf(stderr, "native %d: shadow pixels %zu, body pixels %zu\n", f, sh, body); }
                std::vector<uint8_t> rgb(size_t(W) * L * 2 * 3);
                for (int y = 0; y < L * 2; ++y) for (int x = 0; x < W; ++x) { const size_t i = size_t(y / 2) * W + x; const uint32_t c = (y & 1) && nr.second.size() == px.size() && !mk[i] ? nr.second[i] : px[i]; uint8_t* q = &rgb[(size_t(y) * W + x) * 3]; q[0] = uint8_t(c >> 16); q[1] = uint8_t(c >> 8); q[2] = uint8_t(c); }
                dm::writePng(it->second, W, L * 2, rgb);
                // US_POOL=<folder> US_REMASTER=q: the remastered picture too (us/hires.h), <file>.hi.png
                if (const char* rq = wm::env("US_REMASTER"); rq && wm::env("US_POOL")) {
                    auto& rm = us::Remaster::instance();
                    rm.setPool(wm::env("US_POOL"));
                    const us::RemasterTrack* art = nullptr;
                    for (int k = 0; k < 400 && !art; ++k) { art = rm.track(m, nr.trackBmp); if (!art) std::this_thread::sleep_for(std::chrono::milliseconds(50)); }
                    std::vector<dm::Rgb> hi;
                    const auto t0 = std::chrono::steady_clock::now();
                    if (const char* cd = wm::env("US_CARS"); cd && !us::CarArt::instance().ready()) us::CarArt::instance().load(cd);   // US_CARS=<assets/cars>
                    bool ok = art && us::composeRace(m, nr, px, mk, nr.second, W, L, *art, std::atoi(rq), hi, us::CarArt::instance().ready());
                    if (ok && wm::env("US_NATIVETIME")) {
                        const auto t1 = std::chrono::steady_clock::now();
                        for (int k = 0; k < 20; ++k) us::composeRace(m, nr, px, mk, nr.second, W, L, *art, std::atoi(rq), hi);
                        std::fprintf(stderr, "remastered: %.2f ms per picture\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count() / 20);
                    }
                    std::fprintf(stderr, "remastered %d: %s, %s, %.1f ms\n", f, ok ? "drawn" : "not drawn", rm.status().c_str(),
                                 std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
#ifdef US_HAVE_GPU
                    // US_GPU=1: the same picture by us::GpuRace on SDL's software renderer, compared with the CPU's
                    if (ok && wm::env("US_GPU")) {
                        const int qq = std::atoi(rq), HW = W * qq, HH = L * 2 * qq;
                        const bool nc = us::CarArt::instance().ready();
                        us::composeRace(m, nr, px, mk, nr.second, W, L, *art, qq, hi, nc);
                        SDL_Surface* sf = SDL_CreateRGBSurfaceWithFormat(0, HW, HH, 32, SDL_PIXELFORMAT_RGB888);
                        SDL_Renderer* sr = SDL_CreateSoftwareRenderer(sf);
                        SDL_Texture* rt = SDL_CreateTexture(sr, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_TARGET, HW, HH);
                        SDL_SetRenderTarget(sr, rt);
                        SDL_SetRenderDrawColor(sr, 0, 0, 0, 255); SDL_RenderClear(sr);
                        static us::GpuRace gr;
                        const uint8_t* live = m.chip() + nr.trackBmp;
                        const auto g0 = std::chrono::steady_clock::now();
                        const bool gok = gr.draw(sr, 0, live, nr, px, mk, nr.second, W, L, *art, qq, nc);
                        const double gms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - g0).count();
                        const auto g1 = std::chrono::steady_clock::now();
                        for (int k = 0; k < 20; ++k) { SDL_RenderClear(sr); gr.draw(sr, 0, live, nr, px, mk, nr.second, W, L, *art, qq, nc); }
                        SDL_RenderFlush(sr);
                        const double gms2 = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - g1).count() / 20;
                        std::vector<uint8_t> o(size_t(HW) * HH * 3);
                        SDL_RenderReadPixels(sr, nullptr, SDL_PIXELFORMAT_RGB24, o.data(), HW * 3);
                        long bad = 0, far = 0;
                        for (size_t k = 0; k < hi.size(); ++k) {
                            const int d = std::max({std::abs(o[k * 3] - hi[k].r), std::abs(o[k * 3 + 1] - hi[k].g), std::abs(o[k * 3 + 2] - hi[k].b)});
                            if (d > 2) ++bad;
                            if (d > 24) ++far;
                        }
                        std::fprintf(stderr, "gpu %d: %s, first %.1f ms, then %.2f ms (software renderer), marks rows %d, cells %d; differ >2: %ld, >24: %ld of %zu\n",
                                     f, gok ? "drawn" : "not drawn", gms, gms2, gr.lastMarkRows, gr.lastCellUploads, bad, far, hi.size());
                        dm::writePng(it->second + ".gpu.png", HW, HH, o);
                        gr.drop();
                        SDL_DestroyTexture(rt); SDL_DestroyRenderer(sr); SDL_FreeSurface(sf);
                    }
#endif
                    if (ok) {
                        const int HW = W * std::atoi(rq), HH = L * 2 * std::atoi(rq);
                        std::vector<uint8_t> o(size_t(HW) * HH * 3);
                        for (size_t k = 0; k < hi.size(); ++k) { o[k * 3] = hi[k].r; o[k * 3 + 1] = hi[k].g; o[k * 3 + 2] = hi[k].b; }
                        dm::writePng(it->second + ".hi.png", HW, HH, o);
                    }
                }
            } else std::fprintf(stderr, "native %d: not a race (chipset %.2f, track lines %.2f, bands %s)\n", f, nr.lastShare, nr.lastTrackShare, nr.lastBands.c_str());
        }
        if (const char* ls = wm::env("US_LISTWATCH"); ls && f >= std::atoi(ls)) {   // US_LISTWATCH=from,list: the list header and a few globals
            const int l = std::atoi(std::strchr(ls, ',') + 1);
            const uint32_t a5 = us::game().a5, lists = a5 ? m.peek32(a5 - 31864) : 0;
            if (lists) {
                std::fprintf(stderr, "LST %d:", f);
                for (int k = 0; k < 32; k += 2) std::fprintf(stderr, " %04X", m.peek16(lists + uint32_t(l) * 32 + uint32_t(k)));
                if (const char* gg = wm::env("US_LISTGAD")) { const uint32_t ga = m.peek32(lists + uint32_t(l) * 32 + 4) + uint32_t(std::atoi(gg)) * 32; std::fprintf(stderr, " | gad"); for (int k = 0; k < 32; k += 2) std::fprintf(stderr, " %04X", m.peek16(ga + uint32_t(k))); const uint32_t tp = m.peek32(ga + 24); std::fprintf(stderr, " '"); for (int k = 0; k < 12; ++k) std::fprintf(stderr, "%c", m.peek8(tp + uint32_t(k)) ? m.peek8(tp + uint32_t(k)) : '_'); std::fprintf(stderr, "'"); }
                std::fprintf(stderr, " | 233190..1B0:");
                for (uint32_t k = 0x233180; k < 0x2331C0; k += 2) std::fprintf(stderr, " %04X", m.peek16(k));
                std::fprintf(stderr, "\n");
            }
        }
        if (!wm::env("US_MKPOOL") && wm::env("US_POOL") && f == 5) us::Remaster::instance().setPool(wm::env("US_POOL"));   // as the game: read in the background
        if (wm::env("US_MKPOOL") && wm::env("US_POOL") && f == 5) {   // US_MKPOOL: a test pool (tracks enlarged 4x) into US_POOL
            auto& rm = us::Remaster::instance();
            rm.setPool(wm::env("US_POOL"));
            for (int k = 0; k < 400 && !rm.indexed(); ++k) std::this_thread::sleep_for(std::chrono::milliseconds(50));
            std::fprintf(stderr, "test pool: %d pictures\n", rm.writeTestPool());
            return 0;
        }
        if (const char* ra = wm::env("US_RACEAGAIN"); ra && f == std::atoi(ra)) us::game().raceAgain = true;   // US_RACEAGAIN=frame: race again (button 3 / F10 at the end of a race)
        if (const char* fg = wm::env("US_FORCE")) {    // US_FORCE=frame,list,slot: a gadget released by the port
            for (const char* q = fg; q && *q; ) {     // (several: f,l,s;f,l,s)
                int ff = 0, fl = 0, fs = 0;
                if (std::sscanf(q, "%d,%d,%d", &ff, &fl, &fs) == 3 && f == ff) { us::game().forceList = fl; us::game().forceSlot = fs; }
                q = std::strchr(q, ';'); if (q) ++q;
            }
        }
        if (const char* sl = wm::env("US_SKINLIVE"); sl && !(wm::env("US_SKINSTOP") && f >= std::atoi(wm::env("US_SKINSTOP"))) &&
                                                     !(wm::env("US_SKINFROM") && f < std::atoi(wm::env("US_SKINFROM")))) {   // US_SKINFROM=frame: from there on   // US_SKINLIVE=px,py: the remastered menu every frame, pointer there (1016 x 572)
            int spx = 0, spy = 0, lw = 1016, lh = 572;
            std::sscanf(sl, "%d,%d,%d,%d", &spx, &spy, &lw, &lh);
            static int lpx = -1, lpy = -1;
            if (const char* sp = wm::env("US_SKINPTR")) {     // US_SKINPTR=frame:x:y,...: the pointer moves there from that frame
                for (const char* q = sp; q && *q; ) { int ff, xx, yy; if (std::sscanf(q, "%d:%d:%d", &ff, &xx, &yy) == 3 && f >= ff) { lpx = xx; lpy = yy; } q = std::strchr(q, ','); if (q) ++q; }
            }
            if (lpx >= 0) { spx = lpx; spy = lpy; }
            static us::MenuSkin live;
            static std::vector<dm::Rgb> v;
            static double tsum = 0, tmax = 0; static int tn = 0;
            const auto t0 = std::chrono::steady_clock::now();
            if (const char* cd = wm::env("US_CARS"); cd && !us::CarArt::instance().ready()) { us::CarArt::instance().load(cd); if (const char* vd = wm::env("US_VEH")) us::setVehicleDir(vd); }
            if (const char* nv = wm::env("US_SKINNAV"))      // US_SKINNAV=frame:dir,...: a controller direction on the page
                for (const char* q = nv; q && *q; ) { int ff, dd; if (std::sscanf(q, "%d:%d", &ff, &dd) == 2 && f == ff) live.navigate(m, us::game().a5, dd); q = std::strchr(q, ','); if (q) ++q; }
            if (const char* pr = wm::env("US_SKINPRESS")) live.setPressed(f >= std::atoi(pr) && f < std::atoi(pr) + 20);   // US_SKINPRESS=frame: drawn pressed for 20 frames
            if (const char* in = wm::env("US_INFO")) { int ff = 0, nn = 0; if (std::sscanf(in, "%d:%d", &ff, &nn) == 2 && f == ff) live.openInfo(nn); }   // US_INFO=frame:n: a README page of the port
            if (const char* is = wm::env("US_INFOSCROLL")) { int ff = 0, nn = 0; if (std::sscanf(is, "%d:%d", &ff, &nn) == 2 && f == ff) live.scrollInfo(nn); }   // US_INFOSCROLL=frame:lines
            if (const char* tz = wm::env("US_TOPAZ"); tz && f == 1) wm::topaz::use(tz);   // US_TOPAZ=<topaz8.bin>: the font of a first start
            if (const char* th = wm::env("US_THEME"); th && f == 1) live.setTheme(th);   // US_THEME=amiga|carbon
            static std::vector<uint32_t> meltedLive;
            live.setPicture(us::classicCars(m, us::game().a5, meltedLive) ? &meltedLive : nullptr);   // the cars as the game shows them
            if (us::MenuSkin::active(m, us::game().a5)) live.render(m, us::game().a5, lw, lh, spx, spy, v, wm::env("US_SKINJOY") && f >= std::atoi(wm::env("US_SKINJOY")));
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            tsum += ms; tmax = std::max(tmax, ms); ++tn;
            if (tn % 200 == 0) { std::fprintf(stderr, "skin %dx%d: %.2f ms average, %.2f max\n", lw, lh, tsum / 200, tmax); tsum = tmax = 0; }
            if (wm::env("US_SKINTRACE") && us::MenuSkin::active(m, us::game().a5)) std::fprintf(stderr, "f%d page %d hover %d\n", f, live.page(), live.hovered());
            for (auto it = shots.lower_bound(f); it != shots.upper_bound(f); ++it) if (!v.empty()) {
                std::vector<uint8_t> o(v.size() * 3);
                for (size_t k = 0; k < v.size(); ++k) { o[k * 3] = v[k].r; o[k * 3 + 1] = v[k].g; o[k * 3 + 2] = v[k].b; }
                dm::writePng(it->second + ".live.png", lw, lh, o);
            }
        }
        for (auto it = shots.lower_bound(f); it != shots.upper_bound(f); ++it) {
            savePng(m, it->second);
            // US_CARS=<assets/cars> US_VEH=<Vehicles>: the menu with the remastered cars, <file>.cars.png (640 x 572)
            if (const char* cd = wm::env("US_CARS")) {
                if (!us::CarArt::instance().ready()) us::CarArt::instance().load(cd);
                if (const char* vd = wm::env("US_VEH")) us::setVehicleDir(vd);
                const int VW = 640, VH = 572, fx = (0x89 - amiga::Machine::kFbFirstLores) * 2, fy = 26 - amiga::Machine::kFbFirstLine;
                const auto& fb = m.framebuffer();
                std::vector<dm::Rgb> v(size_t(VW) * VH);
                for (int y = 0; y < VH; ++y) for (int x = 0; x < VW; ++x) {
                    const int sx = fx + x, sy = fy + y / 2;
                    const uint32_t c = (sx >= 0 && sy >= 0 && sx < amiga::Machine::kFbWidth && sy < amiga::Machine::kFbHeight) ? fb[size_t(sy) * amiga::Machine::kFbWidth + sx] : 0;
                    v[size_t(y) * VW + x] = dm::Rgb{uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)};
                }
                us::menuCars(m, us::game().a5, v, VW, VH, fx, fy);
                std::vector<uint8_t> o(size_t(VW) * VH * 3);
                for (size_t k = 0; k < v.size(); ++k) { o[k * 3] = v[k].r; o[k * 3 + 1] = v[k].g; o[k * 3 + 2] = v[k].b; }
                dm::writePng(it->second + ".cars.png", VW, VH, o);
            }
            if (wm::env("US_A5")) std::fprintf(stderr, "a5=%X\n", unsigned(us::game().a5));
            // US_SKIN=w,h[,px,py]: the remastered menu (us/menuskin.h), <file>.skin.png
            if (const char* sk = wm::env("US_SKIN")) {
                int sw = 1016, sh = 572, spx = -100, spy = -100;
                std::sscanf(sk, "%d,%d,%d,%d", &sw, &sh, &spx, &spy);
                us::MenuSkin skin;
                std::vector<dm::Rgb> v;
                if (skin.render(m, us::game().a5, sw, sh, spx, spy, v)) {
                    std::vector<uint8_t> o(size_t(sw) * sh * 3);
                    for (size_t k = 0; k < v.size(); ++k) { o[k * 3] = v[k].r; o[k * 3 + 1] = v[k].g; o[k * 3 + 2] = v[k].b; }
                    dm::writePng(it->second + ".skin.png", sw, sh, o);
                } else std::fprintf(stderr, "skin %d: not a menu\n", f);
            }
            // US_POOL=<folder> US_REMASTER=q: the menu as REMASTERED MODE shows it (thumbnails), <file>.hi.png
            if (const char* rq = wm::env("US_REMASTER"); rq && wm::env("US_POOL")) {
                auto& rm = us::Remaster::instance();
                rm.setPool(wm::env("US_POOL"));
                for (int k = 0; k < 200 && !rm.indexed(); ++k) std::this_thread::sleep_for(std::chrono::milliseconds(50));
                const int q = std::atoi(rq), VW = 640, VH = 572, fx = (0x89 - amiga::Machine::kFbFirstLores) * 2, fy = 26 - amiga::Machine::kFbFirstLine;
                const auto& fb = m.framebuffer();
                std::vector<dm::Rgb> view(size_t(VW) * VH), hi;
                for (int y = 0; y < VH; ++y)
                    for (int x = 0; x < VW; ++x) {
                        const int sx = fx + x, sy = fy + y / 2;
                        const uint32_t c = (sx >= 0 && sy >= 0 && sx < amiga::Machine::kFbWidth && sy < amiga::Machine::kFbHeight) ? fb[size_t(sy) * amiga::Machine::kFbWidth + size_t(sx)] : 0;
                        view[size_t(y) * VW + x] = dm::Rgb{uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)};
                    }
                int drawn = 0;
                for (int k = 0; k < 100; ++k) {          // the thumbnails are read one after the other
                    drawn = us::composeMenu(view, VW, VH, fb, amiga::Machine::kFbWidth, amiga::Machine::kFbHeight, fx, fy, q, hi);
                    if (drawn == 6) break;
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
                std::fprintf(stderr, "menu %d: %d thumbnails drawn again\n", f, drawn);
                std::vector<uint8_t> o(hi.size() * 3);
                for (size_t k = 0; k < hi.size(); ++k) { o[k * 3] = hi[k].r; o[k * 3 + 1] = hi[k].g; o[k * 3 + 2] = hi[k].b; }
                dm::writePng(it->second + ".hi.png", VW * q, VH * q, o);
            }
        }
        for (auto it = dumps.lower_bound(f); it != dumps.upper_bound(f); ++it) {
            std::ofstream o(it->second, std::ios::binary);
            for (uint32_t a = 0; a < (wm::env("US_DUMPBIG") ? 0x1000000u : 0x400000u); ++a) o.put(char(m.peek8(a)));
        }
        if (wm::env("US_TRACE") && wm::env("US_RING") && f == std::atoi(wm::env("US_RING"))) {
            for (unsigned k = 0; k < 256; ++k) std::fprintf(stderr, "%06X%c", ring[(ri + k) & 255] - us::kProgramBase, (k % 16 == 15) ? '\n' : ' ');
            const uint32_t sp = uint32_t(m.cpu().getA(7));
            std::fprintf(stderr, "STACK");
            for (unsigned k = 0; k < 24; ++k) std::fprintf(stderr, " %08X", unsigned(m.peek32(sp + 4 * k)));
            std::fprintf(stderr, "\n");
        }
        if (f % 250 == 0) std::fprintf(stderr, "frame %d PC=%06X BPLCON0=%04X DIW=%04X-%04X DDF=%04X-%04X INTENA=%04X DMACON=%04X syncs %llu\n", f, unsigned(m.cpu().getPC()),
            m.firstBplCon0, m.customReg(0x08E), m.customReg(0x090), m.customReg(0x092), m.customReg(0x094), m.intenaState(), m.dmaconState(), (unsigned long long)us::game().syncs);
    }
    if (!cover.empty()) {
        std::ofstream o(cover, std::ios::app);
        char b[16];
        for (uint32_t a = us::kProgramBase; a < us::kProgramBase + us::kProgramSize; a += 2)
            if (m.coverage[a >> 1]) { std::snprintf(b, sizeof b, "%X\n", a); o << b; }
    }
    std::fprintf(stderr, "%s\nexceptions:", us::osStats().c_str());
    for (int i = 2; i < 64; ++i) if (m.exceptionCount[i]) std::fprintf(stderr, " %d=%u", i, m.exceptionCount[i]);
    std::fprintf(stderr, "\n");
    return 0;
}

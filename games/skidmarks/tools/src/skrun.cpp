// skrun: SkidMarks Recomp without a window, for tests (developer tool, not shipped).
// Usage: skrun <game folder> <frames> [--shot N file.png]... [--key N hexcode] [--joy N bits length] [--joy1 ...]
//              [--mouse N dx dy buttons length] [--tracks 0|1] [--dump N file] [--random seed]
// joystick bits: 1 up, 2 down, 4 left, 8 right, 16 fire.
#include "amiga/cpu.h"
#include "os/env.h"
#include "amiga/machine.h"
#include "sk/program.h"
#include "sk/amios.h"
#include "sk/files.h"
#include "sk/game.h"
#include "sk/mainmenu.h"
#include "sk/view.h"
#include "sk/options.h"
#include "sk/render.h"
#include "sk/music.h"
#include "sk/sound.h"
#include "sk/remaster.h"
#include "sk/carmodels.h"
#include "sk/trackart.h"
#include "sk/menuart.h"
#include "sk/menugfx.h"
#include <thread>
#include "platform/png_write.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <fstream>
#include <string>
#include <vector>

static void savePng(const amiga::Machine& m, const std::string& path) {
    const auto& fb = m.framebuffer();
    std::vector<uint8_t> rgb;
    rgb.reserve(fb.size() * 3);
    for (uint32_t c : fb) { rgb.push_back(uint8_t(c >> 16)); rgb.push_back(uint8_t(c >> 8)); rgb.push_back(uint8_t(c)); }
    dm::writePng(path, amiga::Machine::kFbWidth, amiga::Machine::kFbHeight, rgb);
}

#ifdef AMIGACORE_STATIC_CPU
extern "C" const rc::Program* rc_get_program(void);       // the generated code, linked in (developer build)
#endif

// SK_REMASTER=[<anything>;]<pool of the 4x tracks> (0.9.0: only the tracks; the part before ';' is ignored)
static std::string poolOf(const char* v) { const std::string s = v ? v : ""; const auto k = s.find(';'); return k == std::string::npos ? s : s.substr(k + 1); }
int main(int argc, char** argv) {
    sk::useMachine();
    if (argc < 3) { std::fprintf(stderr, "usage: skrun <folder> <frames> [options]\n"); return 1; }
    std::string msg;
    if (!sk::Files::instance().locate({argv[1]}, msg)) { std::fprintf(stderr, "%s\n", msg.c_str()); return 1; }
    std::fprintf(stderr, "%s\n", msg.c_str());
    if (wm::env("SK_POOLNAMES")) {               // the names of the 12 remastered track pictures in the shared pool
        for (int st = 0; st < sk::kTrackSets; ++st) for (int t = 0; t < sk::kTracksPerSet; ++t) std::printf("set%d track%d %s\n", st + 1, t + 1, sk::trackPictureName(st, t).c_str());
        return 0;
    }
    amiga::Machine m;
    static amiga::Machine* mp = &m;
    static uint32_t ring[256]; static unsigned ri = 0;
    m.log = [](const std::string& s) {
        std::fprintf(stderr, "[f%llu pc %06X] %s\n", (unsigned long long)mp->frameCount(), unsigned(mp->cpu().getPC()), s.c_str());
        static bool dumped = false;
        if (wm::env("SK_TRACE") && !dumped && (s.find("exception") != std::string::npos || s.find("FATAL") != std::string::npos)) {
            dumped = true;
            for (unsigned k = 0; k < 48; ++k) std::fprintf(stderr, "%06X%c", ring[(ri + 208 + k) & 255], (k % 16 == 15) ? '\n' : ' ');
            for (int r = 0; r < 8; ++r) std::fprintf(stderr, "D%d=%08X A%d=%08X\n", r, unsigned(mp->cpu().getD(r)), r, unsigned(mp->cpu().getA(r)));
            if (s.find("exception") != std::string::npos) mp->abort();
        }
    };
    if (wm::env("SK_TRACE")) m.onStep = [](amiga::Machine& mm) { const uint32_t pc = uint32_t(mm.cpu().getPC()); if (pc >= 0x200000 && ring[(ri - 1) & 255] != pc) ring[ri++ & 255] = pc; };
    if (wm::env("SK_PRIV")) {
        static std::map<uint32_t, int> seen;
        m.onPrivateRead = [](uint32_t a, int n) {
            if (a < sk::kLibArea || a >= sk::kStructArea + 0x1000) return;
            if ((a - sk::kLibArea) % 0x800 < 0x4C0 && a < sk::kStructArea) return;      // vectors
            if (seen[a]++ == 0) std::fprintf(stderr, "PRIVREAD %06X size %d pc %06X\n", a, n, unsigned(mp->cpu().getPC0()));
        };
    }
    const int frames = std::atoi(argv[2]);
    std::multimap<int, std::string> shots, dumps, views, natives;
    std::multimap<int, int> checks;
    int nativeW = 1920, nativeH = 1080;
    std::multimap<int, std::pair<int, bool>> keys;
    struct Joy { int start, len, bits, port; };
    std::vector<Joy> joys;
    struct Mouse { int start, len, dx, dy, buttons; };
    std::vector<Mouse> mice;
    uint32_t randomSeed = 0, rnd = 0, rbits[2] = {0, 0};
    bool mousePort = true;
    int paceBoost = 0;
    std::multimap<int, std::pair<std::string, std::string>> menuShots;
    std::multimap<int, std::string> reqs;
    std::string progDump, cover;
    for (int i = 3; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--shot" && i + 2 < argc) { shots.insert({std::atoi(argv[i + 1]), argv[i + 2]}); i += 2; }
        else if (a == "--native" && i + 2 < argc) { natives.insert({std::atoi(argv[i + 1]), argv[i + 2]}); i += 2; }   // frame, file: the native picture
        else if (a == "--nativesize" && i + 2 < argc) { nativeW = std::atoi(argv[i + 1]); nativeH = std::atoi(argv[i + 2]); i += 2; }
        else if (a == "--nativecheck" && i + 2 < argc) { for (int k = std::atoi(argv[i + 1]); k <= std::atoi(argv[i + 2]); ++k) checks.insert({k, 0}); i += 2; }   // frames from-to
        else if (a == "--view" && i + 2 < argc) { views.insert({std::atoi(argv[i + 1]), argv[i + 2]}); i += 2; }   // frame, file: the game's picture
        else if (a == "--dump" && i + 2 < argc) { dumps.insert({std::atoi(argv[i + 1]), argv[i + 2]}); i += 2; }
        else if (a == "--key" && i + 2 < argc) { const int f = std::atoi(argv[i + 1]); const int k = int(std::strtol(argv[i + 2], nullptr, 16));
            keys.insert({f, {k, true}}); keys.insert({f + 4, {k, false}}); i += 2; }
        else if ((a == "--joy" || a == "--joy1") && i + 3 < argc) {
            joys.push_back({std::atoi(argv[i + 1]), std::atoi(argv[i + 3]), std::atoi(argv[i + 2]), a == "--joy1" ? 0 : 1});
            if (a == "--joy1") mousePort = false; i += 3; }
        else if (a == "--mouse" && i + 5 < argc) { mice.push_back({std::atoi(argv[i + 1]), std::atoi(argv[i + 5]), std::atoi(argv[i + 2]), std::atoi(argv[i + 3]), std::atoi(argv[i + 4])}); i += 5; }
        else if (a == "--random" && i + 1 < argc) randomSeed = uint32_t(std::strtoul(argv[++i], nullptr, 0));
        else if (a == "--progdump" && i + 1 < argc) progDump = argv[++i];
        else if (a == "--cover" && i + 1 < argc) { cover = argv[++i]; m.coverage.assign(1u << 23, 0); }
        else if (a == "--speed" && i + 1 < argc) m.setCpuSpeed(std::atoi(argv[++i]));
        else if (a == "--menushot" && i + 3 < argc) { menuShots.insert({std::atoi(argv[i + 1]), {argv[i + 2], argv[i + 3]}}); i += 3; }   // frame, keys (UDLRAB), file
        else if (a == "--pace" && i + 1 < argc) paceBoost = std::atoi(argv[++i]);          // as the game: base speed, boost while loading
        else if (a == "--req" && i + 2 < argc) { reqs.insert({std::atoi(argv[i + 1]), argv[i + 2]}); i += 2; }   // start1 start2 car options
        else if (a == "--tracks" && i + 1 < argc) sk::options().trackSet = std::atoi(argv[++i]);
    }
    sk::options().logCalls = wm::env("SK_LOGCALLS") != nullptr;
    sk::options().logFiles = wm::env("SK_LOGFILES") != nullptr;
    if (!mousePort) m.setPortDevice(0, amiga::Machine::PortDevice::Joystick);
    if (const char* bp = wm::env("SK_BP")) {           // SK_BP=hex,hex,... (program offsets): log every pass (max 20 each)
        std::string l = bp; size_t p = 0;
        static std::map<uint32_t, int> hits;
        while (p < l.size()) {
            size_t q = l.find(',', p); if (q == std::string::npos) q = l.size();
            const uint32_t a = sk::kProgramBase + uint32_t(std::strtoul(l.substr(p, q - p).c_str(), nullptr, 16)); p = q + 1;
            m.addHook(a, [a](amiga::Machine& mm) {
                static const long from = wm::env("SK_BPFROM") ? std::atol(wm::env("SK_BPFROM")) : 0, maxHits = wm::env("SK_BPMAX") ? std::atol(wm::env("SK_BPMAX")) : 20;
                if (long(mm.frameCount()) >= from && hits[a]++ < maxHits) std::fprintf(stderr, "BP %06X frame %llu ret=%06X d0=%08X d1=%08X a0=%08X a1=%08X\n", a - sk::kProgramBase, (unsigned long long)mm.frameCount(), unsigned(mm.peek32(uint32_t(mm.cpu().getA(7))) - sk::kProgramBase), unsigned(mm.cpu().getD(0)), unsigned(mm.cpu().getD(1)), unsigned(mm.cpu().getA(0)), unsigned(mm.cpu().getA(1)));
                if (0) std::fprintf(stderr, "%d%llu%X%X%X%X", 0, (unsigned long long)mm.frameCount(), unsigned(mm.cpu().getD(0)), unsigned(mm.cpu().getD(1)), unsigned(mm.cpu().getA(0)), unsigned(mm.cpu().getA(1)));
                mm.cpu().execute();
            });
        }
    }
    if (wm::env("SK_AUDLOG")) {
        static std::map<std::string, int> seen;
        m.onCustomWrite = [](uint32_t off, uint16_t v) {
            if (off < 0xA0 || off >= 0xE0) return;
            char b[96]; std::snprintf(b, sizeof b, "AUD reg %03X ipl %d pc %06X", off & 0x0F, int((mp->cpu().getSR() >> 8) & 7), unsigned(mp->cpu().getPC()) & 0xFFFF00);
            if (seen[b]++ == 0) std::fprintf(stderr, "%s frame %llu v %04X\n", b, (unsigned long long)mp->frameCount(), v);
        };
    }
    std::string err;
#ifdef AMIGACORE_STATIC_CPU
    // the generated code: linked in, or a module made by the first start (SK_MODULE=path)
    if (const char* mod = wm::env("SK_MODULE")) {
        if (!sk::loadProgramModule(mod, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    } else sk::setRecompiledProgram(rc_get_program());
#endif
    if (!m.boot(err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    if (!progDump.empty()) {                      // the program as loaded and patched: input of the recompiler
        std::ofstream o(progDump, std::ios::binary);
        for (uint32_t a = sk::kProgramBase; a < sk::kProgramBase + sk::kProgramSize; ++a) o.put(char(m.peek8(a)));
    }
#ifndef AMIGACORE_STATIC_CPU
    if (const char* wv = wm::env("SK_WATCH")) {      // SK_WATCH=address (hex): the instructions that change that word (interpreter only)
        static uint32_t wa = uint32_t(std::strtoul(wv, nullptr, 16)), last = 0, lastPc = 0; static int left = wm::env("SK_WATCHMAX") ? std::atoi(wm::env("SK_WATCHMAX")) : 20;
        m.onInstruction = [](amiga::Machine& mm, uint32_t pc) {
            if (wa < 0x200) {                         // a register: its first MOVE in the copper list in use at frame SK_WATCHFROM
                static const unsigned long long from = wm::env("SK_WATCHFROM") ? std::strtoull(wm::env("SK_WATCHFROM"), nullptr, 10) : 0;
                if (mm.frameCount() < from) return;
                const uint32_t cop = uint32_t(mm.customReg(0x80)) << 16 | mm.customReg(0x82);
                uint32_t e = 0;
                for (uint32_t i = 0; i < 600 && !e; ++i) if (mm.peek16(cop + 4 * i) == wa) e = cop + 4 * i + 2;
                if (!e) return;
                wa = e; last = mm.peek16(wa);
                std::fprintf(stderr, "WATCH at $%X = %04X\n", wa, last);
            }
            const uint32_t v = mm.peek16(wa);
            if (v != last && left > 0) { --left; std::fprintf(stderr, "WATCH $%X: %04X -> %04X before pc %X (after %X) frame %llu\n", wa, last, v, pc, lastPc, (unsigned long long)mm.frameCount()); }
            last = v; lastPc = pc;
        };
    }
#endif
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
        else { int dx = 0, dy = 0, b = 0; for (auto& mo : mice) if (f >= mo.start && f < mo.start + mo.len) { dx += mo.dx; dy += mo.dy; b |= mo.buttons; }
               m.setPortMouse(0, dx, dy, b & 1, b & 2); }
        for (auto it = reqs.lower_bound(f); it != reqs.upper_bound(f); ++it)
            sk::game().request = it->second == "start1" ? sk::Game::Request::Start1 : it->second == "start2" ? sk::Game::Request::Start2
                               : it->second == "car" ? sk::Game::Request::SelectCar : sk::Game::Request::Options;
        if (wm::env("SK_PACE2")) sk::game().raceTwoFrames = sk::game().trackBase != 0;     // race at the pace of an A500 (half speed)
        sk::game().inRace = sk::game().trackBase != 0;
        // SK_HUMANS=<mask>: cars driven by the port (players 3 and 4 = 12); SK_HUMANPAD="x y fire" what they hold
        if (const char* hm = wm::env("SK_HUMANS")) {
            sk::game().humanCars = std::atoi(hm);
            int x = 0, y = 0, fire = 0, from = 0;      // 4th number: fire held only from that frame on
            if (const char* hp = wm::env("SK_HUMANPAD")) std::sscanf(hp, "%d %d %d %d", &x, &y, &fire, &from);
            for (auto& pd : sk::game().pads) { pd.x = x; pd.y = y; pd.fire = fire != 0 && f >= from; pd.present = !wm::env("SK_NOPAD"); }
        }
        if (paceBoost) m.setCpuSpeed(sk::paceSpeed(sk::kCpuBase, paceBoost));
        // SK_WAV=file: the sound of the run (machine + the port's voices, sk/sound.h) as a 48 kHz WAV; SK_SNDPLAYERS=n
        // (human players, default 1), SK_SNDREM=1 (REMASTERED MODE)
        static std::FILE* wav = nullptr; static uint32_t wavBytes = 0;
        static const sk::Sound::Settings sndSet{wm::env("SK_SNDPLAYERS") ? std::atoi(wm::env("SK_SNDPLAYERS")) : 1, wm::env("SK_SNDREM") != nullptr, 256, wm::env("SK_SNDWHOLE") != nullptr};
        if (const char* wp = wm::env("SK_WAV"); wp && !wav) {
            wav = std::fopen(wp, "wb"); m.setAudioRate(48000);
            static const unsigned char hdr[44] = {'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,2,0,0x80,0xBB,0,0,0x00,0xEE,0x02,0,4,0,16,0,'d','a','t','a',0,0,0,0};
            if (wav) std::fwrite(hdr, 1, 44, wav);
        }
        sk::sound().before(m, sndSet);
        sk::music().before(m, !wm::env("SK_PAULAMUSIC"));      // SK_PAULAMUSIC=1: the music as Paula plays it (CLASSIC)
        m.runFrame();
        if (wav) {
            auto& a = m.audioOut();
            sk::sound().after(m, a, 48000, sndSet);
            sk::music().after(m, a, 48000, wm::env("SK_MUSICGAIN") ? std::atoi(wm::env("SK_MUSICGAIN")) : 256, !wm::env("SK_PAULAMUSIC"));
            std::fwrite(a.data(), sizeof(int16_t), a.size(), wav); wavBytes += uint32_t(a.size() * 2);
            if (f + 1 >= frames) {
                const uint32_t riff = wavBytes + 36;
                std::fseek(wav, 4, SEEK_SET); std::fwrite(&riff, 4, 1, wav); std::fseek(wav, 40, SEEK_SET); std::fwrite(&wavBytes, 4, 1, wav);
                std::fclose(wav); wav = nullptr;
                std::fprintf(stderr, "sound: %u crashes\n", sk::sound().crashesSeen);
            }
        }
        // SK_A5DUMP="frame file frame file ...": the program's variables (32 KB below a5) and the 4 car records, raw
        if (const char* ad = wm::env("SK_A5DUMP")) {
            std::istringstream is(ad); int fr; std::string fn;
            while (is >> fr >> fn) if (fr == f && sk::game().a5) {
                std::ofstream o(fn, std::ios::binary);
                const uint32_t a5 = sk::game().a5;
                for (uint32_t k = 0; k < 32768; ++k) o.put(char(m.peek8(a5 - 32768 + k)));
                const uint32_t cars = m.peek32(a5 - 32372);
                for (uint32_t k = 0; k < 4 * 0x13A; ++k) o.put(char(cars ? m.peek8(cars + k) : 0));
            }
        }
        if (const char* st = wm::env("SK_SNDTAB"); st && f == std::atoi(st) && sk::game().a5) {     // the game's sound table (-32560(a5))
            const uint32_t tab = m.peek32(sk::game().a5 + uint32_t(-32560));
            for (int n = 0; n < 20; ++n) { const uint32_t e = tab + uint32_t(n) * 16;
                std::fprintf(stderr, "SND %2d ptr %06X per %4u len %5u loop %06X looplen %5u\n", n, m.peek32(e), m.peek16(e + 4), m.peek16(e + 6) * 2u, m.peek32(e + 8), m.peek16(e + 12) * 2u); }
        }
        if (const char* ml = wm::env("SK_MEDLOG"); ml && f >= std::atoi(ml)) {      // the game's MED player: playing, module, state words
            const uint32_t st = m.peek32(0x228FDE);
            std::fprintf(stderr, "MED %d on %u mod %06X st %06X id %08X len %u song %08X act %d:", f, m.peek16(0x227CEC), m.peek32(0x227CEE), st, st ? m.peek32(st) : 0u, st ? m.peek32(st + 4) : 0u, st ? m.peek32(st + 8) : 0u, int(sk::music().active()));
            for (int k = 32; k < 64; k += 2) std::fprintf(stderr, " %u", st ? m.peek16(st + uint32_t(k)) : 0u);
            std::fprintf(stderr, " | %06X %06X %06X %06X\n", m.channelStart(0), m.channelStart(1), m.channelStart(2), m.channelStart(3));
        }
        if (const char* ap = wm::env("SK_AUDPOLL"); ap && f >= std::atoi(ap)) {     // Paula registers that changed this frame
            static uint16_t last[4][5];
            for (int c = 0; c < 4; ++c) {
                uint16_t r[5];
                for (int k = 0; k < 5; ++k) r[k] = m.customReg(0x0A0 + c * 16 + k * 2);
                if (std::memcmp(r, last[c], sizeof r)) {
                    std::fprintf(stderr, "AUD %d ch%d lc %06X len %5u per %4u vol %2u\n", f, c, unsigned(r[0]) << 16 | r[1], r[2] * 2u, r[3], r[4]);
                    std::memcpy(last[c], r, sizeof r);
                }
            }
        }
        if (wm::env("SK_RACESTATE") && f % 25 == 0 && sk::game().a5)      // the race's state word (10 = finished, $824A)
            std::fprintf(stderr, "RACESTATE %d %d\n", f, int(int16_t(m.peek16(sk::game().a5 + uint32_t(-32080)))));
        if (wm::env("SK_STATE") && f % 50 == 0) std::fprintf(stderr, "STATE %d page %d title %d speed %d syncs %llu\n", f, sk::game().menuPage, int(sk::onTitleMenu(m)), m.cpuSpeed(), (unsigned long long)sk::game().syncs);
        for (auto it = menuShots.lower_bound(f); it != menuShots.upper_bound(f); ++it) {   // the port's main menu over the title page
            sk::MenuSettings ms;
            ms.devices = {"8BitDo Pro 2 Wired Controller", "Logitech Gamepad F310", "KEYBOARD"};
            ms.resolutions = {{1280, 720}, {1920, 1080}, {2560, 1440}}; ms.resolution = 1; ms.display = 2;
            sk::MainMenu::assignDevices(ms);
            sk::MainMenu menu;
            for (char k : it->second.first) {
                using K = sk::MainMenu::Key;
                const auto act = menu.key(k == 'U' ? K::Up : k == 'D' ? K::Down : k == 'L' ? K::Left : k == 'R' ? K::Right : k == 'A' ? K::Accept : K::Back, ms);
                std::fprintf(stderr, "MENU key %c -> action %d focus %d players %d pads %d %d %d %d\n", k, int(act), menu.focus, ms.players, ms.controller[0], ms.controller[1], ms.controller[2], ms.controller[3]);
            }
            std::vector<dm::Rgb> view;
            sk::copyView(m, view);
            std::fprintf(stderr, "MENU title %d\n", int(sk::onTitleMenu(m)));
            menu.draw(view, sk::kViewW, sk::kViewH, ms);
            std::vector<uint8_t> rgb;
            for (const dm::Rgb& c : view) { rgb.push_back(c.r); rgb.push_back(c.g); rgb.push_back(c.b); }
            dm::writePng(it->second.second, sk::kViewW, sk::kViewH, rgb);
        }
        if (wm::env("SK_MISSING") && f >= 500) {       // wide picture: cars in view without a sprite
            static sk::Renderer ren; static std::vector<dm::Rgb> px; static long races = 0, withMissing = 0;
            if (ren.render(m, px, 480, 270)) { ++races; if (ren.missing) { ++withMissing; if (wm::env("SK_MISSINGLIST") && withMissing < 40) std::fprintf(stderr, "missing at %d: %d\n", f, ren.missing); } }
            if (f == frames - 1) std::fprintf(stderr, "wide picture: %ld race frames, %ld with a car in view that has no sprite\n", races, withMissing);
        }
        // SK_CAMLOG=from: camera of the race picture (track x, y) and the car frames, every frame from that one on
        if (const char* cl = wm::env("SK_CAMLOG"); cl && f >= std::atoi(cl)) {
            static sk::Renderer rc; static std::vector<dm::Rgb> px;
            if (wm::env("SK_INTERP")) rc.interp = std::atof(wm::env("SK_INTERP"));
            rc.capture(m);
            const int every = wm::env("SK_CAMEVERY") ? std::max(1, std::atoi(wm::env("SK_CAMEVERY"))) : 1;
            if (f % every == 0 && rc.render(m, px, 192, 108)) {
                std::fprintf(stderr, "cam %d %.2f %.2f raw %.2f %.2f t%.2f", f, rc.camX, rc.camY, rc.camRawX, rc.camRawY, rc.interp);
                const uint32_t a5 = sk::game().a5, cars = a5 ? m.peek32(a5 - 32372) : 0;
                for (uint32_t k = 0; cars && k < 4; ++k) std::fprintf(stderr, " | %.2f %.2f f%d", int32_t(m.peek32(cars + k * 0x13A + 64)) / 65536.0, int32_t(m.peek32(cars + k * 0x13A + 68)) / 65536.0, int(int16_t(m.peek16(cars + k * 0x13A + 120))));
                std::fprintf(stderr, "\n");
            }
        }
        // SK_REMCHECK=from: from that frame on, every frame in both modes: sprites painted by the original and not by
        // the remastered picture (cars that disappear)
        if (const char* rc = wm::env("SK_REMCHECK"); rc && f >= std::atoi(rc) && wm::env("SK_REMASTER")) {
            static sk::Renderer ro, rr; static std::vector<dm::Rgb> po, pr; static long bad = 0, seen = 0;
            static bool set = false;
            if (!set) { sk::Remaster::instance().setFolder(poolOf(wm::env("SK_REMASTER"))); set = true; rr.remastered = rr.wholeTrack = true;
                        for (int k2 = 0; k2 < 300 && rr.render(m, pr, 960, 540) && rr.remasteredCars < int(rr.sprites.size()); ++k2) std::this_thread::sleep_for(std::chrono::milliseconds(100)); }
            if (ro.render(m, po, 960, 540) && rr.render(m, pr, 960, 540)) {
                for (size_t i = 0; i < ro.sprites.size() && i < rr.sprites.size(); ++i) {
                    ++seen;
                    if (ro.sprites[i].painted > 20 && rr.sprites[i].painted < ro.sprites[i].painted / 4) {
                        ++bad;
                        if (bad < 40) std::fprintf(stderr, "frame %d pair %d x %.1f v %d-%d: original %d px, remastered %d px (%s)\n", f, ro.sprites[i].pair, ro.sprites[i].x,
                                                   ro.sprites[i].vstart, ro.sprites[i].vstop, ro.sprites[i].painted, rr.sprites[i].painted, rr.sprites[i].remastered ? "new car" : "original");
                    }
                }
            }
            if (f == frames - 1) std::fprintf(stderr, "remcheck: %ld of %ld sprites lost\n", bad, seen);
        }
        // SK_QUADCHECK=N: at frame N, how well the game's shadow quadrilaterals (game.h) cover the shadow pixels it
        // drew into the cars' pictures, for row offsets -1, 0, +1
        if (const char* qc = wm::env("SK_QUADCHECK"); qc && f == std::atoi(qc)) {
            for (int car = 0; car < 4; ++car) {
                const auto& q = sk::game().shadow[car];
                if (!q.valid) continue;
                std::fprintf(stderr, "car %d quad (%d,%d) (%d,%d) (%d,%d) (%d,%d) buf %X rec140 %X\n", car, q.x[0], q.y[0], q.x[1], q.y[1], q.x[2], q.y[2], q.x[3], q.y[3], q.buf,
                             m.peek32(m.peek32(sk::game().a5 - 32372) + uint32_t(car) * 0x13A + 140));
                for (int r = 0; r < 44; ++r) {
                    char line[70];
                    for (int u = 0; u < 64; ++u) {
                        const uint32_t pe = q.buf + uint32_t(r) * 16, po = pe + 1296;
                        const int sh = 7 - (u & 7); const uint32_t b = uint32_t(u) / 8;
                        const int cc = ((m.peek8(pe + b) >> sh) & 1) | ((m.peek8(pe + 8 + b) >> sh) & 1) << 1 | ((m.peek8(po + b) >> sh) & 1) << 2 | ((m.peek8(po + 8 + b) >> sh) & 1) << 3;
                        line[u] = cc ? "0123456789ABCDEF"[cc] : '.';
                        for (int i = 0; i < 4; ++i) if (q.x[i] == u && q.y[i] == r) line[u] = '*';
                    }
                    line[64] = 0;
                    std::fprintf(stderr, "%2d %s\n", r, line);
                }
                for (int off = -3; off <= 1; ++off) for (int xo = -2; xo <= 2; ++xo) {
                    int in = 0, all = 0, cover = 0, area = 0;
                    auto inside = [&](double x, double y) {
                        int pos = 0, neg = 0;
                        for (int i = 0; i < 4; ++i) {
                            const int j = (i + 1) & 3;
                            const double c = (q.x[j] - q.x[i]) * (y - (q.y[i] + off)) - (q.y[j] - q.y[i]) * (x - q.x[i]);
                            if (c > 0) ++pos; else if (c < 0) ++neg;
                        }
                        return pos == 0 || neg == 0;
                    };
                    for (int r = 0; r < 80; ++r)
                        for (int u = 0; u < 64; ++u) {
                            const uint32_t pe = q.buf + uint32_t(r) * 16, po = pe + 1296;
                            const int sh = 7 - (u & 7); const uint32_t b = uint32_t(u) / 8;
                            const int cc = ((m.peek8(pe + b) >> sh) & 1) | ((m.peek8(pe + 8 + b) >> sh) & 1) << 1 | ((m.peek8(po + b) >> sh) & 1) << 2 | ((m.peek8(po + 8 + b) >> sh) & 1) << 3;
                            const bool ins = inside(u - xo, r);
                            if (cc) { ++all; in += ins; }
                            if (ins) { ++area; cover += cc != 0; }
                        }
                    std::fprintf(stderr, "quad car %d off %+d %+d: %d of %d drawn pixels inside, %d of %d inside drawn\n", car, off, xo, in, all, cover, area);
                }
            }
        }
        for (auto it = natives.lower_bound(f); it != natives.upper_bound(f); ++it) {
            static sk::Renderer ren;
            std::vector<dm::Rgb> px;
            if (wm::env("SK_INTERP")) ren.interp = std::atof(wm::env("SK_INTERP"));
            // SK_SPLIT=stacked|full|8:7|4:3: two players, as the game (stacked) or side by side
            if (const char* sp = wm::env("SK_SPLIT")) {
                const std::string v = sp;
                ren.splitVertical = v != "stacked";
                ren.splitShape = v == "full" ? 0 : v == "4:3" ? 2 : 1;
            }
            // SK_PLAYERS=3|4: the grid of views of the 3-4 player split screen (views follow cars 0-3); SK_LAYOUT=1:
            // the free areas for the race graphics drawn as frames in the players' colours
            if (const char* pl = wm::env("SK_PLAYERS")) ren.players = std::atoi(pl);
            // SK_VIEW=hires|superhires: the race views of the main menu (0.9.0); SK_CARS=<assets/cars>: the models
            // of SUPER HI-RES (sk/carmodels.h)
            if (const char* vw = wm::env("SK_VIEW")) { const std::string v = vw; ren.wholeTrack = v == "hires" || v == "superhires"; ren.remastered = v == "superhires"; }
            if (const char* cd = wm::env("SK_CARS")) {
                static bool cs = false;
                if (!cs) { sk::CarModels::instance().setDir(cd); cs = true; }
                for (int w = 0; w < 300 && sk::CarModels::instance().reading(); ++w) { std::vector<dm::Rgb> tmp; ren.render(m, tmp, 64, 36); std::this_thread::sleep_for(std::chrono::milliseconds(50)); }
            }
            // SK_REMASTER=<pool of the 4x tracks>: the 4x track of SUPER HI-RES (with SK_VIEW=superhires; waits for the
            // picture read in the background)
            if (const char* rm = wm::env("SK_REMASTER")) {
                static bool set = false;
                if (!set) { sk::Remaster::instance().setFolder(poolOf(rm)); set = true; }
                for (int k = 0; k < 600 && ren.render(m, px, nativeW, nativeH); ++k) {
                    if (ren.remasteredTrack || !sk::Remaster::instance().tracksAvailable() || !ren.remastered) break;
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
                std::fprintf(stderr, "remastered: track %d cars %d (%s)\n", int(ren.remasteredTrack), ren.remasteredCars, sk::Remaster::instance().status().c_str());
            }
            const bool raced = ren.render(m, px, nativeW, nativeH);
            if (raced && wm::env("SK_LAYOUT")) ren.drawLayoutGuides(px, nativeW, nativeH);
            if (!raced) {       // not a race: the Amiga picture, centred (as the game shows it)
                static std::vector<dm::Rgb> view; static sk::MenuSettings vms; static sk::MainMenu vmenu;
                if (vms.devices.empty()) { vms.devices = {"KEYBOARD"}; vms.resolutions = {{1920, 1080}}; }
                if (const char* mp = wm::env("SK_MENUPLAYERS")) { vms.players = std::atoi(mp); vmenu.now = 10; if (wm::env("SK_REFUSED")) vmenu.refusedAt = 9.95; }   // warning about controllers
                if (const char* pn = wm::env("SK_PADNAME")) { vms.devices = {pn, "KEYBOARD"}; }   // a controller name for the menu pictures
                if (const char* rv = wm::env("SK_RACEVIEW")) vms.raceView = std::atoi(rv);   // RACE VIEW item of the menu
                sk::copyView(m, view);
                // SK_MENUGFX: the remastered menus in 16:9 (SK_BANDS=0-2 side bands, SK_SECONDS clock of the bands)
                sk::MenuGfx::Page page = sk::MenuGfx::Page::None;
                if (!wm::env("SK_MENUGFX") || std::string(wm::env("SK_MENUGFX")) != "0") {
                    auto& mg = sk::MenuGfx::instance();
                    if (const char* st = wm::env("SK_STYLE")) mg.style = std::atoi(st);
                    if (!mg.ready()) {
                        std::string note;
                        const auto t0 = std::chrono::steady_clock::now();
                        mg.prepare(note);
                        std::fprintf(stderr, "menugfx: ready %d (%s) %.1f ms\n", int(mg.ready()), note.c_str(),
                                     std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
                    }
                    if (const char* b = wm::env("SK_BANDS")) mg.bands = std::atoi(b);
                    if (const char* f = wm::env("SK_FOCUS")) vmenu.focus = std::atoi(f);
                    if (const char* n = wm::env("SK_NOTICE")) vmenu.notice = n;
                    vmenu.confirmQuit = wm::env("SK_QUITPOP") != nullptr;
                    vmenu.confirmStart = wm::env("SK_STARTPOP") != nullptr;
                    sk::carTypes(m, mg.carType); sk::carTypes(m, sk::MenuArt::instance().carType);
                    if (!wm::env("SK_GAMEPAGES")) page = mg.recognise(view, sk::kViewW, sk::kViewH, sk::onTitleMenu(m));   // CLASSIC: the game's pages
                    if (page != sk::MenuGfx::Page::None) {
                        const double sec = wm::env("SK_SECONDS") ? std::atof(wm::env("SK_SECONDS")) : 0.0;
                        const auto t0 = std::chrono::steady_clock::now();
                        mg.compose(page, view, sk::kViewW, sk::kViewH, vmenu, vms, px, nativeW, nativeH, sec);
                        const auto t1 = std::chrono::steady_clock::now();
                        mg.compose(page, view, sk::kViewW, sk::kViewH, vmenu, vms, px, nativeW, nativeH, sec + 1.0);   // animations done
                        // SK_HITMAP=1: the areas the mouse finds (main menu rows, page entries) tinted, and the focus of
                        // the page printed (0.9.0, mouse in the menus)
                        if (wm::env("SK_HITMAP")) {
                            for (int yy = 0; yy < nativeH; yy += 2)
                                for (int xx = 0; xx < nativeW; xx += 2) {
                                    const int it = page == sk::MenuGfx::Page::Title ? mg.mainRowAt(vmenu, vms, nativeW, nativeH, xx, yy)
                                                                                  : sk::MenuGfx::pageItemAt(page, nativeW, nativeH, xx, yy);
                                    if (it < 0) continue;
                                    auto& q = px[size_t(yy) * nativeW + xx];
                                    q = it % 2 ? dm::Rgb{255, 0, 255} : dm::Rgb{0, 255, 0};
                                }
                            std::fprintf(stderr, "HITMAP page %d focus %d\n", int(page), sk::MenuGfx::pageFocus(page, view));
                            sk::MenuGfx::drawPointer(px, nativeW, nativeH, nativeW / 2, nativeH / 2);
                        }
                        std::fprintf(stderr, "menugfx: page %d, first %.1f ms, next %.1f ms\n", int(page), std::chrono::duration<double, std::milli>(t1 - t0).count(),
                                     std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count());
                    }
                }
                if (page != sk::MenuGfx::Page::None) {
                } else {
                if (sk::onTitleMenu(m)) vmenu.draw(view, sk::kViewW, sk::kViewH, vms);
                if (wm::env("SK_REMASTER") && !sk::onTitleMenu(m)) {
                    auto& ma = sk::MenuArt::instance();
                    ma.setTracksDir(sk::Remaster::instance().tracksDir());
                    for (int k = 0; k < 100; ++k) {       // the miniatures are read in the background
                        ma.fit(view, sk::kViewW, sk::kViewH, px, nativeW, nativeH);
                        if (ma.replaced >= 10) break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    }
                    std::fprintf(stderr, "menu: %d parts remastered\n", ma.replaced);
                } else sk::Renderer::fit(view, sk::kViewW, sk::kViewH, px, nativeW, nativeH);
                }
            }
            if (wm::env("SK_BENCH")) {
                const auto t0 = std::chrono::steady_clock::now();
                for (double& p : ren.prof) p = 0;
                for (int k = 0; k < 100; ++k) ren.render(m, px, nativeW, nativeH);
                std::fprintf(stderr, "  mask %.2f (%.2f + %.2f) track %.2f cars %.2f ms winsize\n", ren.prof[0] / 100, ren.prof[3] / 100, ren.prof[4] / 100, ren.prof[1] / 100, ren.prof[2] / 100);
                std::fprintf(stderr, "native %d x %d: %.2f ms per frame\n", nativeW, nativeH, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 100);
            }
            std::vector<uint8_t> rgb;
            for (const dm::Rgb& c : px) { rgb.push_back(c.r); rgb.push_back(c.g); rgb.push_back(c.b); }
            dm::writePng(it->second, nativeW, nativeH, rgb);
            std::fprintf(stderr, "frame %d native: cam %.2f,%.0f left %.2f views %d sprites", f, ren.camX, ren.camY, ren.left, ren.trackViews);
            for (const auto& sp : ren.sprites) std::fprintf(stderr, " [v%d p%d x%.2f %d-%d]", sp.view, sp.pair, sp.x, sp.vstart, sp.vstop);
            std::fprintf(stderr, "\n");
        }
        if (checks.count(f)) {                        // the native picture at the Amiga size against the chipset's
            static sk::Renderer ren;
            static long total = 0, bad = 0, frames = 0;
            std::vector<dm::Rgb> px;
            const int w = 608, h = sk::kScreenLines;
            ren.halfPixels = true;
            if (wm::env("SK_VIEWS")) {
                std::fprintf(stderr, "trackBase %X\n", sk::game().trackBase);
                for (const auto& v : sk::copperViews(m)) std::fprintf(stderr, "view %X-%X con0 %04X con1 %04X fmode %04X ddf %04X bpl %X %X %X %X diw %04X %04X\n", v.first, v.last, v.bplcon0, v.bplcon1, v.fmode, v.ddfstrt, v.bpl[0], v.bpl[1], v.bpl[2], v.bpl[3], v.diwstrt, v.diwstop);
            }
            if (ren.render(m, px, w, h, 304)) {
                const auto& fb = m.framebuffer();
                long diff = 0;
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x) {
                        const int fx = (0x91 - amiga::Machine::kFbFirstLores) * 2 + x, fy = sk::kScreenFirstLine - amiga::Machine::kFbFirstLine + y;
                        const uint32_t c = fb[size_t(fy) * amiga::Machine::kFbWidth + size_t(fx)];
                        const dm::Rgb p = px[size_t(y) * w + x];
                        if ((uint32_t(p.r) << 16 | uint32_t(p.g) << 8 | p.b) != c) ++diff;
                    }
                total += long(w) * h; bad += diff; ++frames;
                static double relMin = 1e9, relMax = -1e9; static long nspr = 0; static int hist[16] = {};
                for (const auto& sp : ren.sprites) {
                    const double rel = sp.x - ren.camX;
                    relMin = std::min(relMin, rel); relMax = std::max(relMax, rel); ++nspr;
                    ++hist[std::clamp(int((rel + 200) / 50), 0, 15)];
                }
                if (f == checks.rbegin()->first || frames % 1000 == 0) {
                    std::fprintf(stderr, "sprites %ld in %ld frames: x - window from %.2f to %.2f; per 50 pixels from -200:", nspr, frames, relMin, relMax);
                    for (int k = 0; k < 16; ++k) std::fprintf(stderr, " %d", hist[k]);
                    std::fprintf(stderr, "\n");
                }
                if (diff || f == checks.rbegin()->first) std::fprintf(stderr, "frame %d nativecheck: %ld different (total %ld of %ld in %ld frames)\n", f, diff, bad, total, frames);
                if (diff && wm::env("SK_CHECKPNG")) {
                    std::vector<uint8_t> rgb;
                    for (const dm::Rgb& c : px) { rgb.push_back(c.r); rgb.push_back(c.g); rgb.push_back(c.b); }
                    dm::writePng(wm::env("SK_CHECKPNG"), w, h, rgb);
                }
            }
        }
        if (!views.empty()) {                         // the picture as the game shows it (main menu, page changes)
            static std::vector<dm::Rgb> view;
            static sk::MenuSettings vms;
            static sk::MainMenu vmenu;
            if (vms.devices.empty()) { vms.devices = {"KEYBOARD"}; vms.resolutions = {{1920, 1080}}; }
            if (!sk::pageChanging(m)) { sk::copyView(m, view); if (sk::onTitleMenu(m)) vmenu.draw(view, sk::kViewW, sk::kViewH, vms); }
            for (auto it = views.lower_bound(f); it != views.upper_bound(f); ++it) {
                std::vector<uint8_t> rgb;
                for (const dm::Rgb& c : view) { rgb.push_back(c.r); rgb.push_back(c.g); rgb.push_back(c.b); }
                dm::writePng(it->second, sk::kViewW, sk::kViewH, rgb);
            }
        }
        for (auto it = shots.lower_bound(f); it != shots.upper_bound(f); ++it) savePng(m, it->second);
        for (auto it = dumps.lower_bound(f); it != dumps.upper_bound(f); ++it) {
            std::ofstream o(it->second, std::ios::binary);
            o.write(reinterpret_cast<const char*>(m.chip()), m.chipSize());
        }
        if (const char* cr = wm::env("SK_CARREL"); cr && f >= std::atoi(cr) && f < std::atoi(cr) + (wm::env("SK_CARRELN") ? std::atoi(wm::env("SK_CARRELN")) : 3)) { static sk::Renderer rr; std::fprintf(stderr, "frame %d\n", f); rr.carRelation(m); }
        if (wm::env("SK_CARS") && f >= std::atoi(wm::env("SK_CARS")) && f < std::atoi(wm::env("SK_CARS")) + (wm::env("SK_CARSN") ? std::atoi(wm::env("SK_CARSN")) : 1)) {
            // the cars as the game keeps them, next to the sprites it set up
            const uint32_t a5 = sk::game().a5, cars = m.peek32(a5 - 32372);
            std::fprintf(stderr, "frame %d camX %d camY %d:", f, int16_t(m.peek16(a5 - 32120)), int16_t(m.peek16(a5 - 32090)));
            for (uint32_t c = 0; c < 4; ++c) {
                const uint32_t p = cars + c * 0x13A;
                std::fprintf(stderr, " car%u sx %.3f sy %.3f buf %X spr# %d |", c, int32_t(m.peek32(p + 64)) / 65536.0, int32_t(m.peek32(p + 68)) / 65536.0, m.peek32(p + 140), m.peek16(p + 144));
            }
            std::fprintf(stderr, "\n");
            for (const auto& v : sk::copperViews(m)) {
                if ((v.bplcon0 & 0xF000) != 0x4000) continue;
                const uint32_t off = v.bpl[0] - (sk::game().trackBase + sk::kTrackBitmap);
                const double delay = (v.bplcon1 & 0xF) + ((v.bplcon1 >> 10) & 3) * 16 + ((v.bplcon1 >> 8) & 3) * 0.25;
                std::fprintf(stderr, "  view %X-%X cx %.2f cy %u:", v.first, v.last, double(off % 128) * 8 + ((v.diwstrt & 0xFF) - 0x81) - delay, off / 128);
                for (int k = 0; k < 8; k += 2) {
                    const double hs = ((v.sprpos[k] & 0xFF) << 1 | (v.sprctl[k] & 1)) + ((v.sprctl[k] >> 4) & 1) * 0.5 + ((v.sprctl[k] >> 3) & 1) * 0.25;
                    std::fprintf(stderr, " p%d rel %.2f v %d-%d pt %X %X |", k / 2, hs - (v.diwstrt & 0xFF), (v.sprpos[k] >> 8) | ((v.sprctl[k] & 4) << 6), (v.sprctl[k] >> 8) | ((v.sprctl[k] & 2) << 7), v.sprpt[k], v.sprpt[k + 1]);
                }
                std::fprintf(stderr, "\n");
            }
        }
        if (wm::env("SK_PAL") && f == std::atoi(wm::env("SK_PAL"))) {      // the 256 colours, as RRGGBB
            for (int c = 0; c < 256; ++c) std::fprintf(stderr, "%06X%c", unsigned(m.colorRgb(c)), c % 16 == 15 ? '\n' : ' ');
        }
        if (wm::env("SK_SPR") && f == std::atoi(wm::env("SK_SPR"))) {
            std::fprintf(stderr, "%s\nBPLCON0=%04X(first %04X) BPLCON1=%04X BPLCON2=%04X FMODE=%04X BPLCON3=%04X BPLCON4=%04X DIW=%04X-%04X DDF=%04X-%04X DMACON=%04X\n", m.debugSprites().c_str(), m.customReg(0x100), m.firstBplCon0, m.customReg(0x102), m.customReg(0x104), m.customReg(0x1FC), m.customReg(0x106), m.customReg(0x10C), m.customReg(0x08E), m.customReg(0x090), m.customReg(0x092), m.customReg(0x094), m.dmaconState());
            const uint32_t cop = (uint32_t(m.customReg(0x080)) << 16 | m.customReg(0x082));
            std::fprintf(stderr, "COP1LC=%06X\n", unsigned(cop));
            for (int i = 0; i < 400; ++i) { const uint16_t a = m.peek16(cop + 4 * i), b = m.peek16(cop + 4 * i + 2); if (a >= 0x180 && a < 0x1C0) continue; std::fprintf(stderr, "%04X %04X  ", a, b); if (a == 0xFFFF) break; }
            std::fprintf(stderr, "\n");
        }
        if (wm::env("SK_SPRLOG") && f >= std::atoi(wm::env("SK_SPRLOG")) && m.customReg(0x1FC) == 0x000C) {
            const uint32_t cop = (uint32_t(m.customReg(0x080)) << 16 | m.customReg(0x082));
            uint32_t e = 0;
            for (uint32_t i = 0; i < 300 && !e; ++i) if (m.peek16(cop + 4 * i) == 0x0140) e = cop + 4 * i;
            if (e) for (int k = 0; k < 8; k += 2) {
                const uint16_t pos = m.peek16(e + 16 * uint32_t(k) + 2), ctl = m.peek16(e + 16 * uint32_t(k) + 6);
                const int vs = (pos >> 8) | ((ctl & 4) << 6), ve = (ctl >> 8) | ((ctl & 2) << 7);
                const bool want = ve > vs && vs < 0x129 && ve > 0x1E;
                if (wm::env("SK_SPRALL")) std::fprintf(stderr, "SPRALL %d %d %d-%d %d\n", f, k, vs, ve, (m.spriteShown >> k) & 1);
                if (want && !(m.spriteShown & (1u << k))) std::fprintf(stderr, "SPRMISS frame %d sprite %d pos %04X ctl %04X v %d-%d\n", f, k, pos, ctl, vs, ve);
            }
        }
        if (f % 250 == 0) std::fprintf(stderr, "frame %d PC=%06X BPLCON0=%04X DIW=%04X-%04X DDF=%04X-%04X INTENA=%04X INTREQ=%04X DMACON=%04X SR=%04X\n", f, unsigned(m.cpu().getPC()),
            m.firstBplCon0, m.customReg(0x08E), m.customReg(0x090), m.customReg(0x092), m.customReg(0x094), m.intenaState(), m.intreqState(), m.dmaconState(), unsigned(m.cpu().getSR()));
    }
    if (!cover.empty()) {                         // executed addresses (appended to the file, one per line)
        std::ofstream o(cover, std::ios::app);
        char b[16];
        for (uint32_t a = sk::kProgramBase; a < sk::kProgramBase + sk::kProgramSize; a += 2)
            if (m.coverage[a >> 1]) { std::snprintf(b, sizeof b, "%X\n", a); o << b; }
    }
    std::fprintf(stderr, "%s\nexceptions:", sk::osStats().c_str());
    for (int i = 2; i < 64; ++i) if (m.exceptionCount[i]) std::fprintf(stderr, " %d=%u", i, m.exceptionCount[i]);
    std::fprintf(stderr, "\n");
    return 0;
}

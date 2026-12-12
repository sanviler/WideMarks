// SkidMarks Recomp loader: starts Skidmarks (AGA) without Kickstart and without disk drives.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The program is an AmigaDOS executable written in Blitz Basic 2 (one hunk). It is loaded at a fixed address and
// started as from the CLI; the AmigaOS calls it makes are answered by sk/amios.cpp. The car and track files, that
// the original reads from its own disks, come from the game files (as the WHDLoad install does).
#include <algorithm>
#include "amiga/cpu.h"
#include "amiga/machine.h"
#include "formats/hunk.h"
#include "sk/amios.h"
#include "sk/files.h"
#include "sk/game.h"
#include "sk/sound.h"
#include "sk/options.h"
#include <cstdio>
#include <cstring>

#include "sk/program.h"

namespace sk {
Options& options() { static Options o; return o; }
Game& game() { static Game g; return g; }

void carTypes(const amiga::Machine& m, int types[4]) {
    const uint32_t a5 = game().a5, cars = a5 ? m.peek32(a5 + uint32_t(-32372)) : 0;
    for (int i = 0; i < 4; ++i) {
        const int t = cars ? int16_t(m.peek16(cars + uint32_t(i) * 0x13A + 158)) : i;
        types[i] = t >= 0 && t <= 3 ? t : i;
    }
}

bool carWaiting(const amiga::Machine& m, int car) {
    const uint32_t a5 = game().a5, cars = a5 ? m.peek32(a5 + uint32_t(-32372)) : 0;
    return cars && int16_t(m.peek16(cars + uint32_t(car) * 0x13A + 118)) == 0;
}

bool onTitleMenu(const amiga::Machine& m) {
    const Game& g = game();
    return g.menuPage == kPageTitle && g.a5 && m.frameCount() - g.menuFrame <= 3;
}

bool pageChanging(const amiga::Machine& m) {
    Game& g = game();
    const uint32_t cop = uint32_t(m.customReg(0x080)) << 16 | m.customReg(0x082);
    if (g.leavingTitle) {
        if (!g.leaveSeen && cop != g.leaveCopper) g.leaveSeen = m.frameCount();
        if ((g.leaveSeen && m.frameCount() > g.leaveSeen) || m.frameCount() - g.leaveFrame > 25) g.leavingTitle = false;
    }
    if (m.frameCount() - g.menuFrame > 50) g.pageChange = g.titleHold = 0;      // the menu loop is not running
    return g.pageChange > 0 || g.titleHold > 0 || g.leavingTitle;
}

int paceSpeed(int base, int boost) {
    Game& g = game();
    if (g.syncs != g.paceSyncs) { g.paceSyncs = g.syncs; g.paceIdle = 0; }
    else if (g.paceIdle < 1000) ++g.paceIdle;
    return g.paceIdle >= 3 ? boost : base;
}
} // namespace sk

namespace amiga {

namespace {
constexpr uint32_t kBase = sk::kProgramBase;
constexpr uint32_t kExpSize = 0x200000;
constexpr uint32_t kStackSize = 0x8000;

void patch32(Machine& m, uint32_t off, uint32_t expect, uint32_t value) {
    if (m.peek32(kBase + off) == expect) m.poke32(kBase + off, value);
    else if (m.log) { char b[96]; std::snprintf(b, sizeof b, "patch skipped at $%X: $%08X", off, m.peek32(kBase + off)); m.log(b); }
}
} // namespace

template <> void Machine::gameHooks<sk::Tag>(uint32_t base);

template <> bool Machine::bootGame<sk::Tag>(std::string& err) {
    // no save folder: the files the game writes stay in memory (Files::write), a new boot starts without them
    sk::game() = sk::Game{};
    auto& files = sk::Files::instance();
    if (!files.ready()) { err = "Skidmarks files not loaded"; return false; }
    files.forgetWritten();
    setAga(true);
    expSize_ = kExpSize;
    exp_.assign(expSize_, 0);
    std::fill(chip_.begin(), chip_.end(), 0);
    std::fill(private_.begin(), private_.end(), 0);

    std::vector<uint8_t> exe;
    if (!files.read("SkidMarks", exe)) { err = "SkidMarks: program not found"; return false; }
    dm::hunk::Loaded prog;
    if (!dm::hunk::load(exe, kBase, prog, err)) return false;
    if (prog.image.size() < 0x2BF44 || prog.image.size() > 0x2BF4C) { err = "SkidMarks: not version 1.06 AGA"; return false; }
    std::copy(prog.image.begin(), prog.image.end(), exp_.begin());
    gameBase_ = kBase;

    const uint32_t progEnd = kBase + ((uint32_t(prog.image.size()) + 15) & ~15u);
    const uint32_t stackTop = kBase + kExpSize;
    sk::osSetPools(0x1000, chipSize(), progEnd, stackTop - kStackSize);
    sk::OsOptions oo; oo.logCalls = sk::options().logCalls; oo.logFiles = sk::options().logFiles;
    sk::osInstall(*this, oo);
    gameHooks<sk::Tag>(kBase);
    // music and sound effects have separate volumes: the music player of the program (Blitz library code at
    // $28000-$28FFF of the hunk, run by an interrupt) writes Paula as group 1, everything else as group 0
    onCustomWrite = [this](uint32_t off, uint16_t) {
        if (off < 0x0A0 || off >= 0x0E0) return;
        const uint32_t pc = uint32_t(cpu_->getPC()) - kBase;
        setAudioGroup(pc >= 0x28000 && pc < 0x29000 ? 1 : 0);
    };
    if (onGamePatched) onGamePatched(*this);
    if (sk::options().imageOnly) return true;      // the program as the recompiler needs it: nothing runs

    // port directions as left by the Kickstart
    ciaA_.ddra = 0x03;
    ciaB_.ddra = 0xC0;
    ciaB_.ddrb = 0xFF;
    customWrite(0x100, 0);
    // the display as AmigaOS leaves it: DMA on, a system copper list (GfxBase->copinit), interrupts enabled
    const uint32_t cop = sk::osSystemCopper(*this);
    customWrite(0x080, uint16_t(cop >> 16)); customWrite(0x082, uint16_t(cop));
    customWrite(0x096, 0x83F0);
    customWrite(0x09A, 0xC02C);
    Cpu& c = *cpu_;
#ifdef AMIGACORE_STATIC_CPU
    if (!sk::recompiledProgram()) { err = "the recompiled game code is not loaded"; return false; }
    c.setProgram(*sk::recompiledProgram());
#endif
    c.reset();
    c.setSR(0x2000);                               // one stack: the program runs in supervisor mode
    const uint32_t cmd = stackTop - 16;            // empty command line
    poke8(cmd, '\n'); poke8(cmd + 1, 0);
    c.setA(7, stackTop - 32);
    poke32(stackTop - 32, sk::kExitAddr);
    c.setA(0, cmd);
    c.setD(0, 1);
    c.setA(6, sk::osExecBase());
    jumpTo(kBase);
    lineStart_ = c.getClock();
    return true;
}

// Changes to the program, all as byte patches (checked against the original bytes): the same patched image is the
// input of the static recompiler (tools/recomp). C++ routines are reached with "jsr $4002xx" (private area).
template <> void Machine::gameHooks<sk::Tag>(uint32_t base) {
    auto patch = [&](uint32_t off, std::initializer_list<uint16_t> expect, std::initializer_list<uint16_t> words) {
        uint32_t a = base + off;
        for (uint16_t e : expect) { if (peek16(a) != e) { if (log) { char b[64]; std::snprintf(b, sizeof b, "patch skipped at $%X", off); log(b); } return; } a += 2; }
        a = base + off;
        for (uint16_t w : words) { poke16(a, w); a += 2; }
    };
    auto native = [&](int n, Hook h) -> uint32_t {
        const uint32_t a = sk::kGameHook + uint32_t(n) * 8;
        poke16(a, 0x4E71); poke16(a + 2, 0x60FC);
        addHook(a, std::move(h));
        return a;
    };
    // as the WHDLoad install: no wait for a button after the "insert disk" messages
    patch(0x80DA, {0x303C, 0x0000}, {0x6000, 0x003C});
    patch(0xD41A, {0x303C, 0x0001}, {0x6000, 0x003C});
    patch(0x17028, {0x303C, 0x0001}, {0x6000, 0x003C});
    // the launcher (a window on the Workbench screen: start, serial link, modem, "AGA cars" and "sound" switches) is
    // skipped: start = -1, AGA cars on, sound on, then on to $1FEE
    patch(0x1F64, {0x4EB9, 0x0020, 0x0DAA}, {0x70FF, 0x3B40, 0x80AC, 0x3B40, 0x80AE, 0x3B40, 0x80B0, 0x6000, 0x007A});
    // disk routine 1 (d0 = name): the original waits for the disk; here the track disk is an option
    const uint32_t h1 = native(0, [](Machine& m) { m.cpu().setD(0, 0xFFFFFFFF); m.returnFromSubroutine(); });
    patch(0x832E, {0x4E54, 0xFFF8}, {0x4EF9, uint16_t(h1 >> 16), uint16_t(h1)});
    // disk routine 2 (d0 = name of 4 letters, d1 = destination): whole file from the car or track disk
    const uint32_t h2 = native(1, [](Machine& m) {
        const uint32_t name = uint32_t(m.cpu().getD(0)), dst = uint32_t(m.cpu().getD(1));
        std::string n;
        for (uint32_t k = 0; k < 4; ++k) n += char(m.peek8(name + k));
        const std::string key = sk::Files::key(n);
        const bool car = key == "pors" || key == "cama" || key == "truc" || key == "bugg";
        const std::string path = (car ? std::string("AGA/") : std::string(sk::options().trackSet ? "TR1/" : "TR0/")) + n;
        std::vector<uint8_t> d;
        const bool ok = sk::Files::instance().read(path, d);
        if (m.log && (sk::options().logFiles || !ok)) { char b[96]; std::snprintf(b, sizeof b, "load %s -> $%X (%zu bytes)%s", path.c_str(), dst, d.size(), ok ? "" : " NOT FOUND"); m.log(b); }
        for (size_t k = 0; k < d.size(); ++k) m.poke8(dst + uint32_t(k), d[k]);
        if (ok && key.compare(0, 3, "map") == 0) sk::game().trackBase = dst;
        m.cpu().setD(0, uint32_t(d.size()));
        m.returnFromSubroutine();
    });
    patch(0x8372, {0x4E54, 0xFFF4}, {0x4EF9, uint16_t(h2 >> 16), uint16_t(h2)});

    // --- the PC version ---
    // no "MEMORY ALLOWS ONLY n TYPE(S) OF CAR AT ONCE" message (and its 30 frames): the routine ends before it
    patch(0x40C6, {0x266D, 0x800C, 0x207C}, {0x4E75, 0x800C, 0x207C});
    // the messages about disks and kinds of cars are all a plain "LOADING" (Blitz strings: length, text)
    auto text = [&](uint32_t off, const char* expect, const char* now) {
        const uint32_t len = peek32(base + off);
        std::string cur;
        for (uint32_t k = 0; k < len && k < 64; ++k) cur += char(peek8(base + off + 4 + k));
        if (cur.find(expect) == std::string::npos) { if (log) { char b[64]; std::snprintf(b, sizeof b, "text patch skipped at $%X", off); log(b); } return; }
        const uint32_t n = uint32_t(std::strlen(now));
        poke32(base + off, n);
        for (uint32_t k = 0; k < n; ++k) poke8(base + off + 4 + k, uint8_t(now[k]));
    };
    text(0x2BA54, "INSERT PROGRAM DISK", "LOADING");
    text(0x2BB56, "PLEASE INSERT AGA CAR DISK", "LOADING");
    text(0x2BB46, "LOADING CARS", "LOADING");
    text(0x2BB8C, "LOADING AGA CARS", "LOADING");
    text(0x2BCAA, "INSERT TRACK DISK", "LOADING");
    text(0x2BCD6, "LOADING DISK INFORMATION", "LOADING");
    text(0x2BD18, "LOADING TRACK", "LOADING");
    // "wait for the next frame" of the Blitz mode (VWait: clr.w flag / wait for the interrupt to set it): counted,
    // so that the port knows when the game is waiting for the display and when it is computing (see paceSpeed)
    const uint32_t h3 = native(2, [base](Machine& m) {
        m.poke16(base + 0x1FB4A, 0);
        sk::Game& g = sk::game();
        ++g.syncs;
        // VWait n waits n + 1 frames (dbra d0 back to here): in the race, a wait for one frame becomes two
        if (g.vwaitExtended) g.vwaitExtended = false;
        else if ((g.inRace || g.raceTwoFrames) && (m.cpu().getD(0) & 0xFFFF) == 0) {
            if (g.raceTwoFrames) { m.cpu().setD(0, (m.cpu().getD(0) & 0xFFFF0000u) | 1); g.vwaitExtended = true; }
            ++g.passes;
            g.passFrame = m.frameCount();
        }
        m.returnFromSubroutine();
    });
    patch(0x1FB62, {0x4279, uint16_t((base + 0x1FB4A) >> 16), uint16_t(base + 0x1FB4A)}, {0x4EB9, uint16_t(h3 >> 16), uint16_t(h3)});
    // the loop of the original menus (title, car selection, options) calls the port once per frame, instead of
    // VWait: the port's main menu takes the place of the title page and tells the program what was chosen
    const uint32_t h4 = native(3, [base](Machine& m) {
        sk::Game& g = sk::game();
        const uint32_t a5 = uint32_t(m.cpu().getA(5));
        auto var = [&](int off) { return a5 + uint32_t(int32_t(off)); };
        g.a5 = a5;
        g.menuFrame = m.frameCount();
        const int prevPage = g.menuPage;
        g.menuPage = int16_t(m.peek16(var(-32092)));
        if (g.menuPage == sk::kPageTitle && prevPage != sk::kPageTitle) g.titleHold = 1;
        else if (g.titleHold > 0) --g.titleHold;
        const sk::Game::Request rq = g.request;
        g.request = sk::Game::Request::None;
        if (g.menuPage != sk::kPageTitle && g.pageChange > 0) --g.pageChange;
        auto leave = [&] { g.menuPage = -1; g.leavingTitle = true; g.leaveFrame = m.frameCount(); g.leaveSeen = 0; g.leaveCopper = uint32_t(m.customReg(0x080)) << 16 | m.customReg(0x082); };
        if (g.menuPage == sk::kPageTitle && int16_t(m.peek16(var(-31992))) < 0) {
            switch (rq) {
                // the title page ends here: the port's menu is no longer drawn over what follows
                case sk::Game::Request::Start1: m.poke16(var(-31992), 1); leave(); break;      // as "1UP"
                case sk::Game::Request::Start2: m.poke16(var(-31992), 2); leave(); break;      // as "2UP"
                case sk::Game::Request::Options: m.poke16(var(-32092), 8); m.poke16(var(-32082), 5); g.pageChange = 2; break;
                case sk::Game::Request::SelectCar: {
                    // as the original: page 5, row 5, its drawing routine ($AC22), then the loop again from the
                    // instruction before this call ($BBE8: moveq #0,d0 / jsr)
                    m.poke16(var(-32092), 5); m.poke16(var(-32082), 5);
                    g.pageChange = 2;
                    m.poke32(uint32_t(m.cpu().getA(7)), base + 0xBBE8);
                    m.jumpTo(base + 0xAC22);
                    return;
                }
                default: break;
            }
        }
        m.jumpTo(base + 0x1FB62);                  // VWait (d0 = 0), returns to the loop
    });
    patch(0xBBEA, {0x4EB9, uint16_t((base + 0x1FB62) >> 16), uint16_t(base + 0x1FB62)}, {0x4EB9, uint16_t(h4 >> 16), uint16_t(h4)});

    // Players 3 and 4 (sk::Game::humanCars): the routines that read the steering ($13DA4) and the throttle ($13FC4)
    // of the car in -32364(a5) begin with "movea.l -32364(a5),a2 / lea 118(a2),a2", replaced by a call to the port
    // and a nop. For a car the port drives, the port writes the value as the game would for a joystick and returns
    // from the routine (its kind of control, 6 = computer, becomes 2 so that the computer no longer steers it);
    // for any other car it does what the two instructions did and the routine goes on.
    auto humanCar = [](Machine& m, uint32_t a5, uint32_t rec) {
        const int mask = sk::game().humanCars;
        if (!mask) return -1;
        const uint32_t cars = m.peek32(a5 + uint32_t(-32372));
        if (!cars || rec < cars) return -1;
        const uint32_t d = rec - cars;
        if (d % 0x13A || d / 0x13A > 3) return -1;
        const int car = int(d / 0x13A);
        return (mask >> car) & 1 ? car : -1;
    };
    auto controls = [humanCar, base](Machine& m, bool steering) {
        const uint32_t a5 = uint32_t(m.cpu().getA(5)), rec = m.peek32(a5 + uint32_t(-32364));
        const int car = humanCar(m, a5, rec);
        if (car < 0) { m.cpu().setA(2, rec + 118); m.returnFromSubroutine(); return; }
        const sk::Game::Pad& p = sk::game().pads[car];
        // A car "waiting" (0, see $FC74) hovers over the grid until its player presses fire: as the game does for
        // players 1 and 2, fire makes it a player's car (here 2, "keyboard") and the throttle 8.0 once (its "ready",
        // the car lands). The race starts when every car has landed.
        const int16_t kind = int16_t(m.peek16(rec + 118));
        if (kind == 6) m.poke16(rec + 118, 2);       // no device for this player (see $FC74): it stays on the grid
        if (kind == 0) {
            if (steering) m.poke32(a5 + uint32_t(-31868), 0x10000);              // straight, as the game for a car waiting
            else if (p.fire || !p.present) { m.poke16(rec + 118, 2); m.poke32(a5 + uint32_t(-31826), 0x80000); }   // (no device: lands at once)
            else m.poke32(a5 + uint32_t(-31826), 0x10000);
            m.cpu().setA(7, m.cpu().getA(7) + 2);
            m.jumpTo(base + (steering ? 0x13F28 : 0x14242));
            return;
        }
        // the value as the game makes it for a joystick, then the end of its routine (limits, loss of control,
        // recording for the replay): steering 0 left, 1 straight, 2 right; throttle 0 accelerate (fire or stick
        // up), 1 roll, 2 brake then reverse (stick down), 16.16
        if (steering) m.poke32(a5 + uint32_t(-31868), uint32_t(1 + std::clamp(p.x, -1, 1)) << 16);
        else m.poke32(a5 + uint32_t(-31826), uint32_t(p.fire ? 0 : std::clamp(1 + p.y, 0, 2)) << 16);
        // the return address of the call to the port is dropped; the end of the routine starts by dropping a word
        // (the kind of control it had pushed): 4 - 2 bytes
        m.cpu().setA(7, m.cpu().getA(7) + 2);
        m.jumpTo(base + (steering ? 0x13F28 : 0x14242));
    };
    // The start of a race ($FC74, for every car: "movea.l -32364(a5),a2 / lea 118(a2),a2", then the kind of control
    // decides): a computer car (6) is ready at once, any other car "waits" (0) over the grid for its player. The
    // cars of players 3 and 4 are computer cars for the game: they become players' cars here, so they wait like the
    // cars of players 1 and 2 (a player without a device of his own - a race started without enough controllers -
    // lands at once, so the race can start: see controls).
    const uint32_t h7 = native(6, [humanCar](Machine& m) {
        const uint32_t a5 = uint32_t(m.cpu().getA(5)), rec = m.peek32(a5 + uint32_t(-32364));
        const int car = humanCar(m, a5, rec);
        if (car >= 0) m.poke16(rec + 118, 0);
        m.cpu().setA(2, rec + 118);
        m.returnFromSubroutine();
    });
    patch(0xFC74, {0x246D, 0x8194, 0x45EA, 0x0076}, {0x4EB9, uint16_t(h7 >> 16), uint16_t(h7), 0x4E71});
    // The shadow of a car ($759C, d0 = the quadrilateral at -32224(a5), d1 = the car's sprite picture +140):
    // "movea.l d0,a2 / movea.l d1,a1 / adda.l #$10,a1" at $75BE becomes a call that does the same and keeps the
    // quadrilateral for the renderer (the remastered shadow is drawn from it).
    const uint32_t h8 = native(7, [](Machine& m) {
        const uint32_t d0 = m.cpu().getD(0), d1 = m.cpu().getD(1);
        m.cpu().setA(2, d0);
        m.cpu().setA(1, d1 + 0x10);
        const uint32_t a5 = uint32_t(m.cpu().getA(5)), cars = m.peek32(a5 + uint32_t(-32372)), rec = m.peek32(a5 + uint32_t(-32364));
        if (cars && rec >= cars && (rec - cars) % 0x13A == 0 && (rec - cars) / 0x13A < 4) {
            auto& q = sk::game().shadow[(rec - cars) / 0x13A];
            q.buf = d1;
            for (int i = 0; i < 4; ++i) {
                const uint32_t v = m.peek32(d0 + uint32_t(i) * 4);
                q.x[i] = int(int16_t(v >> 16)) * 2;
                q.y[i] = std::clamp(int(int16_t(v)), 1, 79);         // as the game limits it
            }
            q.valid = true;
        }
        m.returnFromSubroutine();
    });
    patch(0x75BE, {0x2440, 0x2241, 0xD3FC, 0x0000, 0x0010}, {0x4EB9, uint16_t(h8 >> 16), uint16_t(h8), 0x4E71, 0x4E71});
    // Crash of the current car (-32348(a5)) with another one: "move.w -32122(a5),d0 / move.w #4,d1" at $138CC (the
    // sound and the channel of the game's crash) becomes a call that does the same and tells the port's sound which
    // car it was (the REMASTERED crash is placed on that car's side, or by its distance from the players).
    const uint32_t h9 = native(8, [](Machine& m) {
        const uint32_t a5 = uint32_t(m.cpu().getA(5)), cars = m.peek32(a5 + uint32_t(-32372)), cur = m.peek32(a5 + uint32_t(-32348));
        if (cars && cur >= cars && (cur - cars) % 0x13A == 0) sk::sound().crash(int((cur - cars) / 0x13A), int(int16_t(m.peek16(a5 + uint32_t(-32122)))));
        m.cpu().setD(0, (m.cpu().getD(0) & 0xFFFF0000u) | m.peek16(a5 + uint32_t(-32122)));
        m.cpu().setD(1, (m.cpu().getD(1) & 0xFFFF0000u) | 4u);
        m.returnFromSubroutine();
    });
    patch(0x138CC, {0x302D, 0x8286, 0x323C, 0x0004}, {0x4EB9, uint16_t(h9 >> 16), uint16_t(h9), 0x4E71});
    const uint32_t h5 = native(4, [controls](Machine& m) { controls(m, true); });
    const uint32_t h6 = native(5, [controls](Machine& m) { controls(m, false); });
    patch(0x13DA4, {0x246D, 0x8194, 0x45EA, 0x0076}, {0x4EB9, uint16_t(h5 >> 16), uint16_t(h5), 0x4E71});
    patch(0x13FC4, {0x246D, 0x8194, 0x45EA, 0x0076}, {0x4EB9, uint16_t(h6 >> 16), uint16_t(h6), 0x4E71});
}


} // namespace amiga

namespace sk {
void useMachine() { amiga::Machine::selectedGame = &amiga::Machine::bootGame<Tag>; }
} // namespace sk

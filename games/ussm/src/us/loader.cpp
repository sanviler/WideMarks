// Ultimate SuperSkidMarks Recomp loader: starts Super Skidmarks+ (the CD version, "skid2cd") without Kickstart and
// without a CD drive.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The program is an AmigaDOS executable written in Blitz Basic 2 (one hunk). It is loaded at a fixed address and
// started as from the CLI (the CD starts it from its folder, "SuperSkidmarks+"); the AmigaOS calls it makes are
// answered by us/amios.cpp. Its files come from the player's copy of that folder.
#include <algorithm>
#include <ctime>
#include "amiga/cpu.h"
#include "amiga/machine.h"
#include "formats/hunk.h"
#include "us/amios.h"
#include "us/files.h"
#include "us/game.h"
#include "us/options.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>

#include "us/program.h"

namespace us {
Options& options() { static Options o; return o; }
Game& game() { static Game g; return g; }

// controls of SETUP PLAYERS: the cycle gadgets 12-19 of gadget list 4 (value = control: 0 JOYSTICK 1, 1 JOYSTICK 2,
// 2 ARROW KEYS, 3 CTRL KEYS, 4 KEYPAD, 5 JOYSTICK 3, 6 JOYSTICK 4, 7 REMOTELINK, 8 COMPUTER)
static uint32_t controlGadget(amiga::Machine& m, uint32_t a5, int player) {
    const uint32_t lists = m.peek32(a5 + uint32_t(-31864));
    const uint32_t arr = lists ? m.peek32(lists + 4 * 32 + 4) : 0;
    return arr ? arr + uint32_t(12 + player) * 32 : 0;
}

bool focusIsCycle(amiga::Machine& m, uint32_t a5) {
    if (!a5) return false;
    const uint32_t lists = m.peek32(a5 + uint32_t(-31864));
    const int li = int16_t(m.peek16(a5 + uint32_t(-32624)));
    if (!lists || li < 0 || li >= 10) return false;
    const uint32_t hdr = lists + uint32_t(li) * 32, arr = m.peek32(hdr + 4), cur = m.peek32(hdr + 22);
    if (!arr || cur < arr || (cur - arr) % 32 || (cur - arr) / 32 >= 64) return false;
    const int idx = int((cur - arr) / 32), type = int16_t(m.peek16(cur + 8)), n = m.peek16(cur + 14);
    if (type == 1 && n >= 2) return true;
    if (li == 0 && (idx == 5 || idx == 11)) return true;      // RESOLUTION and DISPLAY MODE (texts of the port)
    if (li == 5 && type == 4) return true;                    // SELECT CARS: the picture of a car
    return false;
}

bool keyboardTaken(amiga::Machine& m, uint32_t a5, int player) {
    for (int p = 0; p < 8; ++p) {
        if (p == player) continue;
        const uint32_t g = controlGadget(m, a5, p);
        const int c = g ? int16_t(m.peek16(g + 12)) : -1;
        if (c == 2 || c == 4) return true;
    }
    return false;
}

void checkControls(amiga::Machine& m, uint32_t a5) {
    // a human player on a joystick that is not connected takes the keyboard (ARROW KEYS) if nobody has it:
    // without controllers the first player plays on the keyboard
    const int pads = game().pads;
    if (pads < 0) return;
    for (int p = 0; p < 8; ++p) {
        const uint32_t g = controlGadget(m, a5, p);
        if (!g) return;
        const int c = int16_t(m.peek16(g + 12));
        int need = c == 0 ? 1 : c == 1 ? 2 : c == 5 ? 3 : c == 6 ? 4 : 0;
        if (game().debugPlayers && (c == 5 || c == 6)) need = 0;            // DEBUG 1 and 2 need no controller
        if (game().debugPlayers && c == 4 && !keyboardTaken(m, a5, p)) { m.poke16(g + 12, 2); continue; }   // no KEYPAD
        if (need && pads < need && !keyboardTaken(m, a5, p)) m.poke16(g + 12, 2);
    }
}

// The texts of the display options always have kDisplayLen characters (centred with spaces): the menu library
// copies a gadget's text into memory of its own when it makes the gadget, and a new value is written over that copy
// (a text pointer of ours in the gadget would be freed by the library when the main menu is made again).
constexpr uint32_t kDisplayLen = 17;

static void writeBlitzText(amiga::Machine& m, uint32_t a, const std::string& t) {
    const std::string x = t.substr(0, kDisplayLen);
    const size_t left = (kDisplayLen - x.size()) / 2;
    const std::string c = std::string(left, ' ') + x + std::string(kDisplayLen - x.size() - left, ' ');
    m.poke32(a, kDisplayLen);
    for (uint32_t k = 0; k <= kDisplayLen; ++k) m.poke8(a + 4 + k, k < kDisplayLen ? uint8_t(c[k]) : 0);
}

void writeDisplayTexts(amiga::Machine& m) {
    // FULLSCREEN is a borderless window as large as the desktop (0.5.0: no exclusive fullscreen, no third choice)
    static const char* const kModes[2] = {"WINDOW", "FULLSCREEN"};
    const auto& d = game().display;
    const int mode = std::clamp(d.mode, 0, 1);
    writeBlitzText(m, kDisplayText, kModes[mode]);
    // only the window has sizes to choose: fullscreen uses the desktop resolution, shown as it is ("2560 X 1440") on a
    // button that cannot be chosen (us/menuskin.cpp draws it switched off)
    std::string r = mode == 1 && !d.names[1].empty() ? d.names[1][0] : "DESKTOP";
    if (mode == 0 && !d.names[0].empty()) r = d.names[0][size_t(std::clamp(d.res[0], 0, int(d.names[0].size()) - 1))];
    else if (mode == 0) r = "RESOLUTION";
    writeBlitzText(m, kResolutionText, r);
}

void setGadgetText(amiga::Machine& m, uint32_t gad, uint32_t text) {
    const uint32_t tp = m.peek32(gad + 24);
    if (!tp || m.peek16(gad + 22) < kDisplayLen) return;       // not one of ours (the length counts the end 0)
    for (uint32_t k = 0; k < kDisplayLen; ++k) m.poke8(tp + k, m.peek8(text + 4 + k));
}

int paceSpeed(int base, int boost) {
    Game& g = game();
    if (g.syncs != g.paceSyncs) { g.paceSyncs = g.syncs; g.paceIdle = 0; }
    else if (g.paceIdle < 1000) ++g.paceIdle;
    return g.paceIdle >= 3 ? boost : base;
}
} // namespace us

namespace us {
// The cars that do not race (fewer than 8 in SETUP PLAYERS) keep, in their records (266 bytes each, array at
// -32384(a5), cars 0-7; -32662(a5) = cars - 1), the state they had in the last race with them: the race does not
// touch them, but the second view of SPLIT SCREEN draws them, "in the air" as they were when that race stopped
// (with their places, 5TH, LAST...). Before a race is loaded they get back the values they have at the start of
// the program (measured: a race with 4 cars as the first race shows no such cars).
void resetUnusedCars(amiga::Machine& m, uint32_t a5) {
    const uint32_t arr = m.peek32(a5 + uint32_t(-32384));
    const int cars = int(int16_t(m.peek16(a5 + uint32_t(-32662)))) + 1;
    if (arr < 0x1000 || arr >= 0x800000 || cars < 1 || cars >= 8) return;
    for (int k = cars; k < 8; ++k) {
        const uint32_t r = arr + uint32_t(k) * 266;
        for (const uint32_t o : {0u, 2u, 4u, 6u, 8u, 10u, 64u, 66u, 68u, 70u, 88u, 90u, 96u, 98u, 100u, 102u, 120u, 148u, 150u, 158u, 160u, 234u})
            m.poke16(r + o, 0);
        m.poke16(r + 8, 0x0074);
        m.poke16(r + 64, 0x0200);
        m.poke16(r + 68, 0xFED6);
        m.poke16(r + 96, 0x0001);
        m.poke16(r + 120, 0x0180);
    }
}
} // namespace us

namespace amiga {

namespace {
constexpr uint32_t kBase = us::kProgramBase;
constexpr uint32_t kExpSize = 0x200000;
constexpr uint32_t kStackSize = 0x8000;
} // namespace

template <> void Machine::gameHooks<us::Tag>(uint32_t base);


template <> bool Machine::bootGame<us::Tag>(std::string& err) {
    // no save folder: the files the game writes stay in memory (Files::write), a new boot starts without them
    const auto display = us::game().display;
    const int pads = us::game().pads;
    const bool debugPlayers = us::game().debugPlayers, reserve = us::game().reserveVehicles;
    us::game() = us::Game{};
    us::game().debugPlayers = debugPlayers;
    us::game().reserveVehicles = reserve;
    us::game().display = display;
    us::game().pads = pads;
    auto& files = us::Files::instance();
    if (!files.ready()) { err = "Ultimate Super Skidmarks files not loaded"; return false; }
    files.forgetWritten();
    setAga(true);
    expSize_ = kExpSize;
    exp_.assign(expSize_, 0);
    std::fill(chip_.begin(), chip_.end(), 0);
    std::fill(private_.begin(), private_.end(), 0);

    std::vector<uint8_t> exe;
    if (!files.read("skid2cd", exe)) { err = "skid2cd: program not found"; return false; }
    dm::hunk::Loaded prog;
    if (!dm::hunk::load(exe, kBase, prog, err)) return false;
    if (prog.image.size() != us::kProgramSize) { err = "skid2cd: not the version of Super Skidmarks+ (CD)"; return false; }
    std::copy(prog.image.begin(), prog.image.end(), exp_.begin());
    gameBase_ = kBase;

    const uint32_t progEnd = kBase + ((uint32_t(prog.image.size()) + 15) & ~15u);
    const uint32_t stackTop = kBase + kExpSize;
    // more memory = more car banks (a type and colour of car each; with 4 MB the game has 7 and the cars of the
    // race change colour while they overtake): 1.5 MB more at $C00000, as an A500 "trapdoor" memory
    setSlowRam(kSlowMax);
    us::osSetPools(0x1000, chipSize(), progEnd, stackTop - kStackSize, kSlowBase, kSlowBase + kSlowMax);
    us::OsOptions oo; oo.logCalls = us::options().logCalls; oo.logFiles = us::options().logFiles;
    us::osInstall(*this, oo);
    gameHooks<us::Tag>(kBase);
    // music apart from the sound effects (us/music.h): the MED library of the program ($22F000-$230FFF, run by an
    // interrupt) writes Paula as audio group 1, everything else as group 0 (a hook set before, by a tool, still runs)
    {
        auto prev = onCustomWrite;
        onCustomWrite = [this, prev](uint32_t off, uint16_t v) {
            if (prev) prev(off, v);
            if (off < 0x0A0 || off >= 0x0E0) return;
            const uint32_t pc = uint32_t(cpu_->getPC()) - kBase;
            setAudioGroup(pc >= 0x2F000 && pc < 0x31000 ? 1 : 0);
        };
    }
    if (onGamePatched) onGamePatched(*this);
    if (us::options().imageOnly) return true;      // the program as the recompiler needs it: nothing runs

    ciaA_.ddra = 0x03;
    ciaB_.ddra = 0xC0;
    ciaB_.ddrb = 0xFF;
    customWrite(0x100, 0);
    const uint32_t cop = us::osSystemCopper(*this);
    customWrite(0x080, uint16_t(cop >> 16)); customWrite(0x082, uint16_t(cop));
    customWrite(0x096, 0x83F0);
    customWrite(0x09A, 0xC02C);
    Cpu& c = *cpu_;
#ifdef AMIGACORE_STATIC_CPU
    if (!us::recompiledProgram()) { err = "the recompiled game code is not loaded"; return false; }
    c.setProgram(*us::recompiledProgram());
#endif
    c.reset();
    c.setSR(0x2000);
    const uint32_t cmd = stackTop - 16;
    poke8(cmd, '\n'); poke8(cmd + 1, 0);
    c.setA(7, stackTop - 32);
    poke32(stackTop - 32, us::kExitAddr);
    c.setA(0, cmd);
    c.setD(0, 1);
    c.setA(6, us::osExecBase());
    jumpTo(kBase);
    lineStart_ = c.getClock();
    return true;
}

// Title of the page that waits for the files of a race (list 9): made at the start with 17 characters (the longest
// "LOADING TRACK #X"), written again, centred, when a track is chosen. Returns the centred title.
static std::string waitTitle(Machine& m, const char* t) {
    const std::string x = t;
    const size_t l = std::min<size_t>(x.size(), 17), left = (17 - l) / 2;
    const std::string title = std::string(left, ' ') + x.substr(0, l) + std::string(17 - l - left, ' ');
    const uint32_t a5 = uint32_t(m.cpu().getA(5));
    if (const uint32_t lists = m.peek32(a5 + uint32_t(-31864))) {
        const uint32_t arr = m.peek32(lists + 9 * 32 + 4);
        for (uint32_t g = 0; arr && g < 16; ++g) {
            const uint32_t ga = arr + g * 32, tp = m.peek32(ga + 24);
            if (!tp || m.peek16(ga + 22) < 17 || m.peek16(ga + 22) > 18) continue;
            std::string cur;
            for (uint32_t k = 0; k < 17; ++k) cur += char(m.peek8(tp + k));
            if (cur.find("LOADING TRACK") == std::string::npos) continue;
            for (uint32_t k = 0; k < 17; ++k) m.poke8(tp + k, uint8_t(title[k]));
        }
    }
    return title;
}

// text of a gadget of the menu library (+22 length, +24 pointer)
static std::string gadgetText(Machine& m, uint32_t gad) {
    std::string t;
    const uint32_t tp = m.peek32(gad + 24);
    const uint32_t n = m.peek16(gad + 22);
    for (uint32_t k = 0; tp && k < n && k < 64; ++k) t += char(m.peek8(tp + k));
    return t;
}

// Changes to the program, all as byte patches (checked against the original bytes): the same patched image is the
// input of the static recompiler. C++ routines are reached with "jsr $4002xx" (private area).
template <> void Machine::gameHooks<us::Tag>(uint32_t base) {
    auto patch = [&](uint32_t off, std::initializer_list<uint16_t> expect, std::initializer_list<uint16_t> words) {
        uint32_t a = base + off;
        for (uint16_t e : expect) { if (peek16(a) != e) { if (log) { char b[64]; std::snprintf(b, sizeof b, "patch skipped at $%X", off); log(b); } return; } a += 2; }
        a = base + off;
        for (uint16_t w : words) { poke16(a, w); a += 2; }
    };
    auto native = [&](int n, Hook h) -> uint32_t {
        const uint32_t a = us::kGameHook + uint32_t(n) * 8;
        poke16(a, 0x4E71); poke16(a + 2, 0x60FC);
        addHook(a, std::move(h));
        return a;
    };
    // Blitz strings (length, text): a text becomes empty (the gadget keeps its box, without a label)
    auto clearText = [&](uint32_t off, const char* expect) {
        const uint32_t len = peek32(base + off);
        std::string cur;
        for (uint32_t k = 0; k < len && k < 64; ++k) cur += char(peek8(base + off + 4 + k));
        if (cur != expect) { if (log) { char b[64]; std::snprintf(b, sizeof b, "text patch skipped at $%X", off); log(b); } return; }
        poke32(base + off, 0);
    };

    // The races wait for the bottom of the picture in a loop of their own ($261BA: VPOSR bit 8 set, then clear),
    // not through graphics.library: each pass is a "sync" for the pace of the CPU (game().syncs), or the port would
    // take the race for a loading and speed the CPU up. The game measures the beam to decide what it can still do
    // in a frame (car sprites, colours): the CPU must run at the speed of the machine it was made for.
    const uint32_t hw = native(4, [](Machine& m) {
        ++us::game().syncs;
        const bool b8 = m.beamLine() >= 256;
        m.cpu().setSR(uint16_t((m.cpu().getSR() & ~0x04u) | (b8 ? 0u : 4u)));
        m.returnFromSubroutine();
    });
    // the engine of the player's car starts at the green light: the race started the looped engine sample 48 passes
    // after the countdown reached zero (-31400(a5) == -$30, $2150F4), while the car already moved in silence; now
    // when the counter reaches zero (decision of the user, 2026-11-22)
    patch(0x150F4, {0x323C, 0x0030, 0x4441}, {0x323C, 0x0000, 0x4441});
    patch(0x261BA, {0x0839, 0x0000, 0x00DF, 0xF005}, {0x4EB9, uint16_t(hw >> 16), uint16_t(hw), 0x4E71});

    // The paddles of the "pong" under the menus (16.16 lines, -31704(a5) left, -31700(a5) right): moved by the
    // mouse ($20900E/$209028) the program adds the speed of the mouse without limits and draws them in the same
    // frame: past the bottom the 8 bit start line comes back at the top (a piece of paddle up there). The sum is
    // kept in 0-$93 lines (measured: at $94 the 32 lines of the paddle end past the bottom of the
    // picture and the sprite wraps to the top; the program's own limit, $94, is reached only for a frame).
    for (const int side : {0, 1}) {
        const uint32_t hp = native(15 + side, [side](Machine& m) {
            int64_t v = int64_t(int32_t(m.cpu().getD(0)));
            v += side ? -int64_t(int32_t(m.cpu().getD(1))) : int64_t(int32_t(m.cpu().getD(1)));
            v = std::clamp<int64_t>(v, 0, 0x930000);
            m.cpu().setD(0, uint32_t(v));
            m.poke32(uint32_t(m.cpu().getA(5)) + uint32_t(side ? -31700 : -31704), uint32_t(v));
            m.returnFromSubroutine();
        });
        if (side == 0) patch(0x900E, {0xD081, 0x2B40, 0x8428}, {0x4EB9, uint16_t(hp >> 16), uint16_t(hp)});
        else patch(0x9028, {0x9081, 0x2B40, 0x842C}, {0x4EB9, uint16_t(hp >> 16), uint16_t(hp)});
    }
    // the other ways the paddles move (the computer's paddle, joystick and keys, $9070 / $9164 / $91B2) keep
    // them in 0-$94 with the program's own limit: at $94 the paddle wraps to the top (seen after a race, with a
    // controller). The limit is $93 there too.
    for (const uint32_t at : {0x9070u, 0x9164u, 0x91B2u}) patch(at, {0x243C, 0x0094, 0x0000}, {0x243C, 0x0093, 0x0000});

    // DISPLAY MODE (decision of the user, 2026-11-22): with the race drawn by the port (us/render.h) the HI-RES modes
    // show the whole track in one view, the same for every player, so the split screen is needed only in LO-RES and
    // the single screen modes (the "tag" mode where the leading car drags the others) are gone:
    //   1 human player      LO-RES, HI-RES                         (modes 0, 3: as the original)
    //   2-4 human players   SPLIT SCREEN (LO-RES), HI-RES          (modes 1, 4: the game runs its split screen, no
    //                                                             car is dragged; the port draws one view in HI-RES)
    // In the original the split modes exist only for 2-3 humans: -32702(a5) = "no split" when -31798(a5) (the human
    // players besides the first one, measured) is below 1 or above 2 ($BA4A in the click of the gadget, $12304 in the
    // check that makes the mode valid); the limit becomes 4 (up to 4 humans in all). Modes (gadget 16 of list 0):
    // 0 LO-RES, 1 SPLIT SCREEN, 2 SINGLE SCREEN, 3 HI-RES, 4 SPLIT HI-RES (shown as "HI-RES"), 5 SINGLE HI-RES.
    patch(0xBA4A, {0x343C, 0x0002}, {0x343C, 0x0004});
    patch(0x12304, {0x343C, 0x0002}, {0x343C, 0x0004});
    auto noSingle = [](Machine& m, int mode) {
        const int others = int16_t(m.peek16(uint32_t(m.cpu().getA(5)) + uint32_t(-31798)));   // humans - 1
        // 2-4 humans: SPLIT SCREEN or HI-RES (1, 4); 1 human: LO-RES or HI-RES (0, 3). The linked modes (6, 7) never.
        const bool hi = mode >= 3 && mode <= 5;
        if (others >= 1) return hi ? 4 : 1;
        return hi ? 3 : 0;
    };
    // the click: the next mode chosen by the program (-32632(a5)), before it is written to the gadget ($BC22). The
    // port chooses it from the mode shown (-32692(a5)) and the SUPER HI-RES step (0.5.0): three steps forward with the
    // left button (or fire), backward with the right one (or the second button of a controller):
    //   1 human      LO-RES -> HI-RES -> SUPER HI-RES -> LO-RES       (modes 0, 3, 3 + superHires)
    //   2-4 humans   SPLIT SCREEN -> HI-RES -> SUPER HI-RES           (modes 1, 4, 4 + superHires)
    // SUPER HI-RES is the game's HI-RES, drawn by the port with the remastered tracks and cars. Without HI-RES
    // (-32728(a5) = 0, not on an AGA machine) the LO-RES mode of the players only. (0.2.8 feedback: the program's
    // table plus the step backwards of the right button gave SINGLE SCREEN / SINGLE HI-RES, and from there the
    // cycle stayed there: the library's step backwards is not applied to this gadget, native 3.)
    const uint32_t hm1 = native(17, [noSingle](Machine& m) {
        const uint32_t a5 = uint32_t(m.cpu().getA(5));
        const int cur = int16_t(m.peek16(a5 + uint32_t(-32692)));
        const bool hiresOk = m.peek16(a5 + uint32_t(-32728)) != 0;
        const bool wasHires = cur >= 3 && cur <= 5;
        const auto& g = us::game();
        const bool fresh = m.frameCount() <= g.menuButtonsFrame + 1;
        const bool back = fresh ? (g.menuButtons & 2) != 0 : g.backNow;
        // without every remastered track (roadmap 10) the cycle has two steps: SUPER HI-RES is never reached
        const int steps = g.superHiresOffered ? 3 : 2;
        int step = !wasHires ? 0 : g.superHires && g.superHiresOffered ? 2 : 1;   // 0 LO-RES / SPLIT, 1 HI-RES, 2 SUPER HI-RES
        step = hiresOk ? (step + (back ? steps - 1 : 1)) % steps : 0;
        us::game().superHires = step == 2;
        if (std::getenv("US_GADLOG") && m.log) { char t[96]; std::snprintf(t, sizeof t, "race display: mode %d -> step %d%s", cur, step, back ? " (back)" : ""); m.log(t); }
        int mode = step ? 3 : 0;
        mode = noSingle(m, mode);
        m.poke16(a5 + uint32_t(-32632), uint16_t(mode));
        m.cpu().setD(0, (m.cpu().getD(0) & 0xFFFF0000u) | 0x10);
        m.cpu().setD(1, (m.cpu().getD(1) & 0xFFFF0000u) | uint16_t(mode));
        m.returnFromSubroutine();
    });
    patch(0xBC22, {0x303C, 0x0010, 0x322D, 0x8088}, {0x4EB9, uint16_t(hm1 >> 16), uint16_t(hm1), 0x4E71});
    // the check of the mode (loop at $1231E: -32692 = -32632, then the table): a single mode becomes the split one
    const uint32_t hm2 = native(18, [noSingle](Machine& m) {
        const uint32_t a5 = uint32_t(m.cpu().getA(5));
        const int mode = noSingle(m, int16_t(m.peek16(a5 + uint32_t(-32632))));
        m.poke16(a5 + uint32_t(-32632), uint16_t(mode));
        m.poke16(a5 + uint32_t(-32692), uint16_t(mode));
        m.cpu().setD(0, (m.cpu().getD(0) & 0xFFFF0000u) | uint16_t(mode));
        m.returnFromSubroutine();
    });
    patch(0x1231E, {0x302D, 0x8088, 0x3B40, 0x804C}, {0x4EB9, uint16_t(hm2 >> 16), uint16_t(hm2), 0x4E71});

    // The countdown beeps with 3-4 human players: the program plays sound 4 on channels 1 and 2 ($15030, jsr $22706A;
    // a3 = entry of the sound table: start, period, length), but with 3-4 humans those channels carry engines and the
    // race loop writes their period and volume at every frame: the beep was not heard (with 1-2 humans the engines
    // are on channels 0 and 3). The port plays it on a voice of its own (us/extravoice.h); Paula still gets it.
    const uint32_t hbeep = native(19, [](Machine& m) {
        const uint32_t a5 = uint32_t(m.cpu().getA(5)), a3 = uint32_t(m.cpu().getA(3));
        const int humans = int16_t(m.peek16(a5 + uint32_t(-31798))) + 1;
        if (humans >= 3) {
            auto& b = us::game().beep;
            b.start = m.peek32(a3);
            b.period = m.peek16(a3 + 4);
            b.words = m.peek16(a3 + 6);
            b.volume = std::clamp(int(m.cpu().getD(2) & 0xFF), 0, 64);
            b.pending = true;
        }
        m.jumpTo(us::kProgramBase + 0x2706A);
    });
    patch(0x15030, {0x4EB9, 0x0022, 0x706A}, {0x4EB9, uint16_t(hbeep >> 16), uint16_t(hbeep)});

    // Tests of 3 and 4 human players without enough controllers (game().debugPlayers): JOYSTICK 3 and JOYSTICK 4
    // of the controls of SETUP PLAYERS are called DEBUG 1 and DEBUG 2 and are always offered; the cycle
    // text of the program (a Blitz string: length, text) is written again, shorter, in its place.
    if (us::game().debugPlayers) {
        const uint32_t at = base + 0x35A3C;
        const uint32_t len = peek32(at);
            std::string cur;
        for (uint32_t k = 0; k < len && k < 128; ++k) cur += char(peek8(at + 4 + k));
        if (cur == "JOYSTICK 1|JOYSTICK 2|ARROW KEYS|CTRL KEYS|KEYPAD|JOYSTICK 3|JOYSTICK 4|REMOTELINK|COMPUTER") {
            const std::string t = "JOYSTICK 1|JOYSTICK 2|ARROW KEYS|CTRL KEYS|KEYPAD|DEBUG 1|DEBUG 2|REMOTELINK|COMPUTER";
            poke32(at, uint32_t(t.size()));
            for (uint32_t k = 0; k < len; ++k) poke8(at + 4 + k, k < t.size() ? uint8_t(t[k]) : 0);
        } else if (log) log("text patch skipped at $35A3C");
    }

    // --- menus of the PC version ---
    // Gadgets without a use on a PC: SETUP MODEM (main menu, gadget 4; its text is "SETUP" or "NO" + " MODEM") and
    // LINK (gadget 11) get new uses below; HDINSTALL (car selection, list 5, gadget 30) keeps an empty box and does
    // nothing. The events of LINK and README (gadget 5) are dropped: their new options act when the value changes.
    clearText(0x3577E, " MODEM");
    // LINK (gadget 11) becomes the display mode (WINDOW / FULLSCREEN, a borderless window) and README (gadget 5) the
    // resolution: the menu is made with texts of ours (private area, $4BC2 and $4A32), and a new value is written
    // over the copy that the menu library keeps (us::setGadgetText). The program also gives LINK its text again
    // when the main menu comes back ($A40E: "LINK", through a library routine that keeps a shorter copy): that is
    // skipped, the gadget is only drawn again.
    us::writeDisplayTexts(*this);
    patch(0x4BC2, {0x207C, 0x0023, 0x57E4}, {0x207C, uint16_t(us::kDisplayText >> 16), uint16_t(us::kDisplayText)});
    patch(0x4A32, {0x207C, 0x0023, 0x5798}, {0x207C, uint16_t(us::kResolutionText >> 16), uint16_t(us::kResolutionText)});
    patch(0xA432, {0x303C, 0x000B, 0x266D}, {0x6000, uint16_t(0xA45E - 0xA434), 0x266D});
    // SETUP MODEM becomes README (0.5.0; from 0.1.1 to 0.4.9 it was the CLASSIC / REMASTERED switch): a button
    // that opens the README page of the game, as F1 (whose button, gadget 5, is RESOLUTION). Its text was "SETUP" or
    // "NO" + " MODEM": both constants are replaced by ours (in the private area).
    {
        const char* t = "README";
        const uint32_t a = us::kGameHook + 0x600, n = uint32_t(std::strlen(t));
        poke32(a, n);
        for (uint32_t k = 0; k <= n; ++k) poke8(a + 4 + k, k < n ? uint8_t(t[k]) : 0);
        patch(0x4928, {0x0023, 0x5788}, {uint16_t(a >> 16), uint16_t(a)});
        patch(0x4972, {0x0023, 0x5792}, {uint16_t(a >> 16), uint16_t(a)});
    }
    // HDINSTALL (SELECT CARS, list 5, gadget 30) becomes RANDOM: a random car for every player (not the colour)
    {
        const uint32_t len = peek32(base + 0x35B86);
        std::string cur;
        for (uint32_t k = 0; k < len && k < 64; ++k) cur += char(peek8(base + 0x35B86 + 4 + k));
        if (cur == "HDINSTALL") {
            const char* t = "RANDOM";
            poke32(base + 0x35B86, uint32_t(std::strlen(t)));
            for (uint32_t k = 0; k <= std::strlen(t); ++k) poke8(base + 0x35B86 + 4 + k, k < std::strlen(t) ? uint8_t(t[k]) : 0);
        } else if (log) log("text patch skipped at $35B86");
    }
    // The main menu in the order of the PC version (the menu library places a gadget where the program asks:
    // $231E8C, d1 gadget, d2 x, d3 y):
    //   SETUP PLAYERS     START MATCH RACE     NORMAL DIRECTION
    //   DISPLAY MODE      START CHAMPIONSHIP   MUSIC+FX
    //   RESOLUTION        SELECT CARS          LAPS
    //   README            LO-RES               EXIT
    patch(0x49BE, {0x263C, 0x0000, 0x0020}, {0x263C, 0x0000, 0x003C});      // README (4): row 4
    patch(0x4A66, {0x343C, 0x0004}, {0x343C, 0x01A8});                        // EXIT (6): third column
    patch(0x4BA6, {0x343C, 0x00D6, 0x263C, 0x0000, 0x003C}, {0x343C, 0x0004, 0x263C, 0x0000, 0x0020});   // DISPLAY MODE (11): first column, row 2
    patch(0x4E4C, {0x343C, 0x01A8}, {0x343C, 0x00D6});                        // LO-RES... (16): second column
    // the display modes that need a serial link (LINKED LEFT, LINKED RIGHT) are left out of the cycle
    {
        // SPLIT HI-RES is shown as HI-RES: with 2-4 humans the port draws it as one view of the whole track
        const char* modes = "LO-RES|SPLIT SCREEN|SINGLE SCREEN|HI-RES|HI-RES|SINGLE HI-RES";
        const uint32_t off = 0x3586A, len = peek32(base + off);
        if (len == 92 && peek8(base + off + 4) == 'L') {
            const uint32_t n = uint32_t(std::strlen(modes));
            poke32(base + off, n);
            for (uint32_t k = 0; k < len; ++k) poke8(base + off + 4 + k, k < n ? uint8_t(modes[k]) : 0);
        } else if (log) log("text patch skipped at $3586A");
    }
    // the event of the menu library ($32BB6: 1 gadget pressed, -1 released, 0 nothing) is dropped for those gadgets
    auto disabled = [](Machine& m) {
        const uint32_t a5 = uint32_t(m.cpu().getA(5)), a3 = uint32_t(m.cpu().getA(3));
        const uint32_t lists = m.peek32(a5 + uint32_t(-31864)), gad = m.peek32(a3 + 22), arr = m.peek32(a3 + 4);
        if (!lists || !gad || gad < arr || a3 < lists || (a3 - lists) % 32 || (gad - arr) % 32) return false;
        const uint32_t list = (a3 - lists) / 32, slot = (gad - arr) / 32;
        if (std::getenv("US_GADLOG") && int16_t(m.cpu().getD(0)) != 0 && m.log) {
            char b[80]; std::snprintf(b, sizeof b, "gadget event %d list %u slot %u", int16_t(m.cpu().getD(0)), list, slot); m.log(b);
        }
        if (list == 0 && slot == 4) {             // README: released = the README event of gadget 5 (as F1)
            if (int16_t(m.cpu().getD(0)) == -1) us::game().readmeKey = true;
            return true;
        }
        if (list == 0 && slot == 5 && us::game().readme) { us::game().readme = false; return false; }   // F1: README
        return list == 0 && (slot == 11 || slot == 5);
    };
    // Esc goes back on every page: the gadget that closes the page (CANCEL, OK, EXIT) is released for it. An
    // Esc of the race (which stops it) closes the leaderboard that follows too.
    auto escape = [](Machine& m, uint32_t& d0) {
        if (us::game().forceList >= 0 && int16_t(d0) == 0) {    // a button of a remastered page (us/menuskin.h)
            const uint32_t a5 = uint32_t(m.cpu().getA(5)), a3 = uint32_t(m.cpu().getA(3));
            const uint32_t lists = m.peek32(a5 + uint32_t(-31864)), arr = m.peek32(a3 + 4);
            if (lists && arr && a3 >= lists && (a3 - lists) % 32 == 0 && int((a3 - lists) / 32) == us::game().forceList) {
                m.poke32(a3 + 22, arr + uint32_t(us::game().forceSlot) * 32);
                d0 = (d0 & 0xFFFF0000u) | 0xFFFFu;
                us::game().forceList = -1;
                return;
            }
        }
        if (us::game().raceAgain && int16_t(d0) == 0) {           // race again (button 3 / F10 at the end of a race)
            const uint32_t a5 = uint32_t(m.cpu().getA(5)), a3 = uint32_t(m.cpu().getA(3));
            const uint32_t lists = m.peek32(a5 + uint32_t(-31864)), arr = m.peek32(a3 + 4);
            const int list = (lists && arr && a3 >= lists && (a3 - lists) % 32 == 0) ? int((a3 - lists) / 32) : -1;
            if (list == 7) {
                // RACE AGAIN (gadget 3 of the leaderboard of a match race; a championship has no such button)
                const uint32_t tp = m.peek32(arr + 3 * 32 + 24);
                std::string t;
                for (uint32_t k = 0; k < 10 && tp; ++k) t += char(m.peek8(tp + k));
                us::game().raceAgain = false;
                if (t == "RACE AGAIN") {
                    us::game().esc = false;
                    m.poke32(a3 + 22, arr + 3 * 32);
                    d0 = (d0 & 0xFFFF0000u) | 0xFFFFu;
                    return;
                }
            } else if (list >= 0 && list != 9) us::game().raceAgain = false;   // another page: not after this race
        }
        if (!us::game().esc || int16_t(d0) != 0) return;
        const uint32_t a5 = uint32_t(m.cpu().getA(5)), a3 = uint32_t(m.cpu().getA(3));
        const uint32_t lists = m.peek32(a5 + uint32_t(-31864)), arr = m.peek32(a3 + 4);
        if (!lists || !arr || a3 < lists || (a3 - lists) % 32) return;
        static const int8_t back[16] = {-1, 12, 13, 13, 29, 3, 6, 5, -1, 7, -1, -1, -1, -1, -1, -1};
        const uint32_t list = (a3 - lists) / 32;
        us::game().esc = false;
        if (std::getenv("US_GADLOG") && m.log) { char b[48]; std::snprintf(b, sizeof b, "escape on list %u", list); m.log(b); }
        if (list >= 16 || back[list] < 0) return;
        int slot = back[list];
        // the Esc that stopped a race (the leaderboard has just opened) stays there: the summary of the race,
        // from which the player goes on (CHANGE TRACK, NEXTRACE, EXIT...); an Esc on the leaderboard is EXIT
        if (list == 7 && us::game().lastList != 7) return;
        // Esc on a track selection opened by CHANGE TRACK: its CANCEL goes back to the leaderboard, which closes
        // at once (EXIT): Esc goes race -> track selection -> main menu
        if (list == 3 && us::game().tracksFrom == 7) us::game().leaveBoard = true;
        m.poke32(a3 + 22, arr + uint32_t(slot) * 32);
        d0 = (d0 & 0xFFFF0000u) | 0xFFFFu;
    };
    // A routine of the program called from a routine of ours: the registers are kept, the routine of the program
    // returns to native 13, which puts them back and returns where our routine was called from.
    static uint32_t saved[16];
    const uint32_t hr = native(13, [](Machine& m) {
        for (int r = 0; r < 8; ++r) { m.cpu().setD(r, saved[r]); m.cpu().setA(r, saved[8 + r]); }
        m.returnFromSubroutine();
    });
    // RANDOM: SAME CAR (list 5, gadget 2) is set to DIFF CAR and drawn again ($32194, a0 gadget, a3 list), then
    // the page shows the cars ($E12E): native 14 runs between the two, with the variables of the program (a5)
    const uint32_t hcars = native(14, [](Machine& m) {
        m.cpu().setA(5, saved[8 + 5]);
        m.jumpTo(us::kProgramBase + 0xE12E);
    });
    auto randomCars = [hr, hcars](Machine& m, uint32_t sameGadget, uint32_t list) {
        for (int r = 0; r < 8; ++r) { saved[r] = uint32_t(m.cpu().getD(r)); saved[8 + r] = uint32_t(m.cpu().getA(r)); }
        m.poke16(sameGadget + 12, 1);
        uint32_t sp = uint32_t(m.cpu().getA(7)) - 4;
        m.poke32(sp, hr);
        sp -= 4;
        m.poke32(sp, hcars);
        m.cpu().setA(7, sp);
        m.cpu().setA(0, sameGadget);
        m.cpu().setA(3, list);
        m.jumpTo(us::kProgramBase + 0x32194);
    };
    // main loop of the menus ($AD18): "move.w d0,-31618(a5) / move.w #0,d0" after the call
    const uint32_t h0 = native(0, [disabled, escape, randomCars](Machine& m) {
        uint32_t d0 = uint32_t(m.cpu().getD(0));
        if (disabled(m)) d0 &= 0xFFFF0000u;
        escape(m, d0);
        {   // the track selection opens on a page of tracks (the current one, else the first)
            const uint32_t a5 = uint32_t(m.cpu().getA(5)), a3 = uint32_t(m.cpu().getA(3));
            const uint32_t lists = m.peek32(a5 + uint32_t(-31864)), arr = m.peek32(a3 + 4);
            const int list = (lists && a3 >= lists && (a3 - lists) % 32 == 0) ? int((a3 - lists) / 32) : -1;
            if (list == 3 && us::game().lastList != 3 && int16_t(d0) == 0 && arr) {
                m.poke32(a3 + 22, arr + 11 * 32);
                d0 = (d0 & 0xFFFF0000u) | 0xFFFFu;
                us::game().pageAuto = true;
            }
            // a track chosen (SELECT#1-6): the waiting page already says which one
            if (list == 3 && int16_t(d0) == -1) {
                const uint32_t gad = m.peek32(a3 + 22);
                const int slot = gad >= arr ? int((gad - arr) / 32) : -1, file = int16_t(m.peek16(a5 + uint32_t(-32636)));
                if (slot >= 14 && slot <= 19 && file >= 1) {
                    char t[32]; std::snprintf(t, sizeof t, "LOADING TRACK #%d", (file - 1) * 6 + slot - 14 + 1);
                    waitTitle(m, t);
                }
            }
            // START MATCH RACE always opens the track selection (the original races again on the track loaded
            // last): as at the first start, no track in memory (-32004(a5) = 0; -32650(a5) = a track to load)
            if (list == 0 && int16_t(d0) == -1 && arr && m.peek32(a3 + 22) == arr + 8 * 32) m.poke16(a5 + uint32_t(-32004), 0);
            if (list == 0 && us::game().lastList != 0) us::checkControls(m, a5);
            us::game().a5 = a5;
            if (list == 0 && us::game().readmeKey && int16_t(d0) == 0 && arr) {     // F1: README
                us::game().readmeKey = false;
                us::game().readme = true;
                m.poke32(a3 + 22, arr + 5 * 32);
                d0 = (d0 & 0xFFFF0000u) | 0xFFFFu;
            }
            if (list != 0) us::game().readmeKey = false;
            if (list == 3 && us::game().lastList != 3) us::game().tracksFrom = us::game().lastList;
            if (list == 7 && us::game().leaveBoard && int16_t(d0) == 0 && arr) {
                us::game().leaveBoard = false;
                m.poke32(a3 + 22, arr + 5 * 32);
                d0 = (d0 & 0xFFFF0000u) | 0xFFFFu;
            }
            if (list != 3 && list != 7) us::game().leaveBoard = false;
            us::game().lastList = list;
            // RANDOM (SELECT CARS, gadget 30, released): every player gets a car type at random, as a click on the
            // picture of the car sets it (+8 of the player's record, 14 bytes each, -32230(a5); types 0 to the
            // high word of -32002(a5), not -31954(a5)); SAME CAR becomes DIFF CAR (each player his own car), then the
            // routine of the page that shows the cars ($E12E, as after a click). The event itself is dropped (the
            // original installed the game on a hard disk).
            if (list == 5 && int16_t(d0) == -1 && arr && m.peek32(a3 + 22) == arr + 30 * 32) {
                const uint32_t recs = m.peek32(a5 + uint32_t(-32230));
                const int last = int16_t(m.peek16(a5 + uint32_t(-32002))), skip = int16_t(m.peek16(a5 + uint32_t(-31954)));
                static uint32_t seed = 0;
                if (!seed) seed = uint32_t(std::time(nullptr)) ^ uint32_t(m.frameCount() * 2654435761u);
                if (recs && last >= 1) {
                    for (uint32_t p = 0; p < 8; ++p) {
                        int t;
                        do { seed = seed * 1664525u + 1013904223u; t = int((seed >> 8) % uint32_t(last + 1)); } while (t == skip);
                        m.poke16(recs + p * 14 + 8, uint16_t(t));
                    }
                    m.poke16(a5 + uint32_t(-31618), 0);
                    m.cpu().setD(0, d0 & 0xFFFF0000u);
                    randomCars(m, arr + 2 * 32, a3);
                    return;
                }
                d0 &= 0xFFFF0000u;
            }
        }
        m.poke16(uint32_t(m.cpu().getA(5)) + uint32_t(-31618), uint16_t(d0));
        m.cpu().setD(0, d0 & 0xFFFF0000u);
        m.returnFromSubroutine();
    });
    patch(0xAD1E, {0x3B40, 0x847E, 0x303C, 0x0000}, {0x4EB9, uint16_t(h0 >> 16), uint16_t(h0), 0x4E71});
    // second loop ($110C4): "move.w #0,d1 / cmp.w d1,d0" after the call
    const uint32_t h1 = native(1, [disabled](Machine& m) {
        uint32_t d0 = uint32_t(m.cpu().getD(0));
        if (disabled(m)) { d0 &= 0xFFFF0000u; m.cpu().setD(0, d0); }
        else if (std::getenv("US_GADLOG") && int16_t(d0) != 0 && m.log) {
            const uint32_t a5 = uint32_t(m.cpu().getA(5)), a3 = uint32_t(m.cpu().getA(3));
            const uint32_t lists = m.peek32(a5 + uint32_t(-31864)), gad = m.peek32(a3 + 22), arr = m.peek32(a3 + 4);
            char b[80]; std::snprintf(b, sizeof b, "gadget event (loop 2) %d list %d slot %d", int16_t(d0), int((a3 - lists) / 32), int((gad - arr) / 32)); m.log(b);
        }
        m.cpu().setD(1, uint32_t(m.cpu().getD(1)) & 0xFFFF0000u);
        const int16_t v = int16_t(d0);
        m.cpu().setSR(uint16_t((m.cpu().getSR() & ~0x0Fu) | (v == 0 ? 4u : 0u) | (v < 0 ? 8u : 0u)));
        m.returnFromSubroutine();
    });
    patch(0x110CA, {0x323C, 0x0000, 0xB041}, {0x4EB9, uint16_t(h1 >> 16), uint16_t(h1)});
    // Right button = backwards. The menu library acts when the buttons are released: "clr.w ($233198)" (the
    // buttons that were held) at $32E7C keeps them for the port, and a cycle gadget ($32EBA: value +1, back to 0
    // after the last) goes back one value when it was the right mouse button.
    const uint32_t h2 = native(2, [](Machine& m) {
        // (a controller's second button on a cycle: the port pressed fire for it, the step goes backwards)
        static const bool h2log = std::getenv("US_H2LOG") != nullptr;
        if (h2log) std::fprintf(stderr, "H2 frame %llu buttons %04X padBack %d\n", (unsigned long long)m.frameCount(), m.peek16(0x233198), int(us::game().padBack));
        us::game().menuButtons = uint16_t(m.peek16(0x233198) | (us::game().padBack ? 2 : 0));
        us::game().padBack = false;
        us::game().menuButtonsFrame = m.frameCount();
        m.poke16(0x233198, 0);
        m.returnFromSubroutine();
    });
    patch(0x32E7C, {0x4279, 0x0023, 0x3198}, {0x4EB9, uint16_t(h2 >> 16), uint16_t(h2)});
    // the display options redraw the other one too: the routine that draws a gadget ($32194, a0 = gadget, a3 =
    // list) is called for it, then this routine puts the registers back and returns where the library was
    const uint32_t h3 = native(3, [hr](Machine& m) {
        const uint32_t a0 = uint32_t(m.cpu().getA(0));
        const uint16_t n = m.peek16(a0 + 14);
        uint16_t v = m.peek16(a0 + 12);
        bool back = (us::game().menuButtons & 2) != 0;
        {   // the controls of SETUP PLAYERS (list 4, gadgets 12-19): the page has already chosen the next control in
            // the direction of the button (native 6) and left value - 1 for this +1 (as in the original): always +1
            const uint32_t a5 = us::game().a5, lists = a5 ? m.peek32(a5 + uint32_t(-31864)) : 0;
            const uint32_t arr4 = lists ? m.peek32(lists + 4 * 32 + 4) : 0;
            if (arr4 && a0 >= arr4 + 12 * 32 && a0 <= arr4 + 19 * 32 && (a0 - arr4) % 32 == 0) back = false;
            // DISPLAY MODE of the race (list 0, gadget 16): two modes in the cycle, chosen by the port (native 17)
            const uint32_t arr0 = lists ? m.peek32(lists + 4) : 0;
            if (arr0 && a0 == arr0 + 16 * 32) back = false;
        }
        if (back && n > 0) v = v == 0 ? uint16_t(n - 1) : uint16_t(v - 1);
        else v = uint16_t(v + 1 < n ? v + 1 : 0);
        m.poke16(a0 + 12, v);
        m.cpu().setD(0, (uint32_t(m.cpu().getD(0)) & 0xFFFF0000u) | v);
        m.cpu().setD(1, (uint32_t(m.cpu().getD(1)) & 0xFFFF0000u) | n);
        // DISPLAY MODE (gadget 11) and RESOLUTION (gadget 5) of the main menu
        const uint32_t a5 = us::game().a5, lists = a5 ? m.peek32(a5 + uint32_t(-31864)) : 0;
        const uint32_t arr = lists ? m.peek32(lists + 4) : 0;
        if (arr && (a0 == arr + 11 * 32 || a0 == arr + 5 * 32)) {
            auto& d = us::game().display;
            const int dir = back ? -1 : 1;
            if (a0 == arr + 11 * 32) d.mode = (d.mode + dir + 2) % 2;
            else if (d.mode == 0 && !d.names[0].empty()) {
                const int k = int(d.names[d.mode].size());
                d.res[d.mode] = ((d.res[d.mode] + dir) % k + k) % k;
            }
            d.changed = true;
            us::writeDisplayTexts(m);
            us::setGadgetText(m, arr + 11 * 32, us::kDisplayText);
            us::setGadgetText(m, arr + 5 * 32, us::kResolutionText);
            if (a0 == arr + 11 * 32) {                 // the resolution shown changes with the mode
                for (int r = 0; r < 8; ++r) { saved[r] = uint32_t(m.cpu().getD(r)); saved[8 + r] = uint32_t(m.cpu().getA(r)); }
                m.cpu().setA(0, arr + 5 * 32);
                const uint32_t sp = uint32_t(m.cpu().getA(7)) - 4;
                m.cpu().setA(7, sp);
                m.poke32(sp, hr);
                m.jumpTo(us::kProgramBase + 0x32194);
                return;
            }
        }
        m.returnFromSubroutine();
    });
    // the car of SELECT CARS is not a cycle of the library: the page adds 1 to the type and skips the types that
    // cannot be raced ($C6C8 "move.l #$10000,d1", the step in 16.16): the step is -1 for the right button
    const uint32_t h6 = native(6, [](Machine& m) {
        // the button of this click: the release just seen by the library, or else the button held now (the page
        // acts on the press)
        const auto& g = us::game();
        const bool fresh = m.frameCount() <= g.menuButtonsFrame + 1;
        const bool back = fresh ? (g.menuButtons & 2) != 0 : g.backNow;
        if (std::getenv("US_H2LOG")) std::fprintf(stderr, "H6 frame %llu fresh %d buttons %04X backNow %d -> %s\n", (unsigned long long)m.frameCount(), int(fresh), g.menuButtons, int(g.backNow), back ? "back" : "forward");
        m.cpu().setD(1, back ? 0xFFFF0000u : 0x00010000u);
        m.returnFromSubroutine();
    });
    patch(0xC6C8, {0x223C, 0x0001, 0x0000}, {0x4EB9, uint16_t(h6 >> 16), uint16_t(h6)});
    patch(0xBEBE, {0x223C, 0x0001, 0x0000}, {0x4EB9, uint16_t(h6 >> 16), uint16_t(h6)});   // controls of SETUP PLAYERS
    // controls on the keyboard: ARROW KEYS and KEYPAD only. The page offers a control when it is free and when
    // enough players are human ($4122): CTRL KEYS (3) after one, KEYPAD (4) after two. CTRL KEYS never, KEYPAD
    // always (the limit becomes 32767 and 0 players).
    patch(0x41DA, {0x323C, 0x0001}, {0x323C, 0x7FFF});
    patch(0x4204, {0x323C, 0x0002}, {0x323C, 0x0000});
    // Which controls SETUP PLAYERS offers ($4122: control -2(a4), player -4(a4); -6(a4) = allowed; then the
    // original checks that no other player has the same control). On a PC: one keyboard player (ARROW KEYS or
    // KEYPAD, not both), the joysticks only as many as the controllers found (JOYSTICK 1-4 = the controllers in
    // the order of the system), CTRL KEYS and REMOTELINK never. COMPUTER and the limit of 4 humans stay as
    // they are (before $4170).
    const uint32_t hc = native(11, [](Machine& m) {
        const uint32_t a4 = uint32_t(m.cpu().getA(4)), a5 = uint32_t(m.cpu().getA(5));
        const int c = int16_t(m.peek16(a4 - 2)), player = int16_t(m.peek16(a4 - 4));
        const int pads = us::game().pads;
        bool ok = false;
        switch (c) {
            case 0: ok = pads < 0 || pads >= 1; break;
            case 1: ok = pads < 0 || pads >= 2; break;
            // debug players: JOYSTICK 3 and 4 are DEBUG 1 and DEBUG 2 (keys 1 and 2), always there; no KEYPAD
            case 5: ok = us::game().debugPlayers || pads < 0 || pads >= 3; break;
            case 6: ok = us::game().debugPlayers || pads < 0 || pads >= 4; break;
            case 2: ok = !us::keyboardTaken(m, a5, player); break;
            case 4: ok = !us::game().debugPlayers && !us::keyboardTaken(m, a5, player); break;
            default: ok = false; break;
        }
        m.poke16(a4 - 6, ok ? 0xFFFF : 0);
        m.cpu().setA(7, uint32_t(m.cpu().getA(7)) + 4);          // the return address: on to $429E instead
        m.jumpTo(us::kProgramBase + 0x429E);
    });
    patch(0x4170, {0x302C, 0xFFFE, 0x3F00}, {0x4EB9, uint16_t(hc >> 16), uint16_t(hc)});
    // The keys of the race (RawStatus, $233EBA, in the controls of ARROW KEYS and KEYPAD): Right Ctrl also
    // accelerates, Right Shift also brakes, and the horn (in the original: left and right together) has keys
    // of its own, the one left of Right Shift ("-" on an Italian keyboard, "/" on an English one) and keypad 0
    const uint32_t hk = native(12, [](Machine& m) {
        const int code = int(m.cpu().getD(0) & 0x7F);
        const uint32_t mx = m.peek32(0x233DE0) + uint32_t(int32_t(int16_t(m.peek16(0x233DEC))));
        bool on = (m.peek8(mx + uint32_t(code >> 3)) >> (code & 7)) & 1;
        const uint8_t pc = us::game().pcKeys;
        if ((code == 0x4C || code == 0x3E) && (pc & us::kPcAccelerate)) on = true;
        if ((code == 0x4D || code == 0x2E) && (pc & us::kPcBrake)) on = true;
        if ((code == 0x4F || code == 0x4E || code == 0x2D || code == 0x2F) && (pc & us::kPcHorn)) on = true;
        m.cpu().setD(0, on ? 0xFFFFu : 0u);
        m.cpu().setD(1, uint32_t(code & 7));
        m.cpu().setA(0, mx);
        m.returnFromSubroutine();
    });
    for (const uint32_t at : {0x1C08Eu, 0x1C09Eu, 0x1C0CAu, 0x1C172u, 0x1C182u, 0x1C1AEu, 0x1C42Eu, 0x1C448u, 0x1C4C6u, 0x1C4E0u})
        patch(at, {0x4EB9, 0x0023, 0x3EBA}, {0x4EB9, uint16_t(hk >> 16), uint16_t(hk)});
    // The horn and the steering together (0.4.5 feedback: the horn stopped the steering). The control routine
    // ($1BEB4, control = car+$76) makes the steering 3 (in 16.16) for the horn: bit 3 of the CD32 pad on JOYSTICK 1-2
    // (the second button of an Amiga joystick sets every bit), left and right together on the keys and on JOYSTICK
    // 3-4; $1C618 then asks for sound 3 (horn.iff) and sets the steering to straight ahead. Each "move.l #$30000,d0"
    // calls this routine: it asks for the horn itself (as $1C62E) and gives the steering of the direction really
    // held (port: us::Game::padDir; keys: the matrix, without the horn key of the port), 0 left 1 straight 2 right.
    const uint32_t hh = native(20, [](Machine& m) {
        const uint32_t a5 = uint32_t(m.cpu().getA(5));
        const uint32_t car = m.peek32(a5 + uint32_t(-32508));               // -$7EFC(a5): the car being controlled
        int dir = 0;
        const int ctl = int16_t(m.peek16(car + 0x76));
        auto key = [&](int code) {
            const uint32_t mx = m.peek32(0x233DE0) + uint32_t(int32_t(int16_t(m.peek16(0x233DEC))));
            return ((m.peek8(mx + uint32_t(code >> 3)) >> (code & 7)) & 1) != 0;
        };
        switch (ctl) {
            case 0: dir = us::game().padDir[0]; break;              // JOYSTICK 1
            case 1: dir = us::game().padDir[1]; break;              // JOYSTICK 2
            case 5: dir = us::game().padDir[2]; break;              // JOYSTICK 3
            case 6: dir = us::game().padDir[3]; break;              // JOYSTICK 4
            case 2: dir = (key(0x4E) ? 1 : 0) - (key(0x4F) ? 1 : 0); break;   // ARROW KEYS: both held = straight
            case 4: dir = (key(0x2F) ? 1 : 0) - (key(0x2D) ? 1 : 0); break;   // KEYPAD
            default: dir = 0; break;
        }
        if (const uint32_t q = m.peek32(a5 + uint32_t(-32258)); q)        // -$7E02(a5): the sound queues of the cars
            m.poke16(q + uint32_t(int32_t(int16_t(m.peek16(car + 0x7C)))) * 16 + 6, 3);
        m.cpu().setD(0, uint32_t(1 + dir) << 16);
        m.returnFromSubroutine();
    });
    for (const uint32_t at : {0x1BEF2u, 0x1BFD2u, 0x1C0AAu, 0x1C18Eu, 0x1C214u, 0x1C2A4u})
        patch(at, {0x203C, 0x0003, 0x0000}, {0x4EB9, uint16_t(hh >> 16), uint16_t(hh)});
    // --- track selection: pages instead of floppy and CD ---
    // READ FLOPPY and READ CD become PREVIOUS PAGE and NEXT PAGE: both read the files of the CD version (TRACK1..4,
    // six tracks each), one page back or forward ($74BC with -32600(a5) = -1; at $7558 the next existing file).
    // The first page is read when the page opens.
    auto blitzText = [&](uint32_t a, const char* t) {
        const uint32_t n = uint32_t(std::strlen(t));
        poke32(a, n);
        for (uint32_t k = 0; k <= n; ++k) poke8(a + 4 + k, k < n ? uint8_t(t[k]) : 0);
        return a;
    };
    {
        const uint32_t prev = blitzText(us::kGameHook + 0x640, "PREVIOUS PAGE"), next = blitzText(us::kGameHook + 0x658, "NEXT PAGE");
        patch(0x558A, {0x207C, 0x0023, 0x59F8}, {0x207C, uint16_t(prev >> 16), uint16_t(prev)});
        patch(0x55D8, {0x207C, 0x0023, 0x5A08}, {0x207C, uint16_t(next >> 16), uint16_t(next)});
    }
    auto page = [](int dir) {
        return [dir](Machine& m) {
            m.poke16(uint32_t(m.cpu().getA(5)) + uint32_t(-32600), 0xFFFF);
            us::game().pageDir = us::game().pageAuto ? 0 : dir;
            us::game().pageAuto = false;
            m.returnFromSubroutine();
        };
    };
    const uint32_t hp = native(7, page(-1)), hn = native(8, page(1));
    patch(0xC12C, {0x303C, 0x0000, 0x3B40, 0x80A8}, {0x4EB9, uint16_t(hp >> 16), uint16_t(hp), 0x4E71});
    patch(0xC14E, {0x303C, 0xFFFF, 0x3B40, 0x80A8}, {0x4EB9, uint16_t(hn >> 16), uint16_t(hn), 0x4E71});
    const uint32_t hf = native(9, [](Machine& m) {
        const uint32_t a5 = uint32_t(m.cpu().getA(5)), table = m.peek32(a5 + uint32_t(-32304));
        int idx = int16_t(m.peek16(a5 + uint32_t(-32636)));
        // the direction is the one of a page button (or 0 = the page that opens), for that read only: the
        // loading of a race comes here too (index = chosen file - 1, then the next existing one) and must go
        // forward as in the original, or after PREVIOUS PAGE the race loads another file of tracks
        const int dir = us::game().pageDir;
        us::game().pageDir = 1;
        if (dir == 0 && idx >= 0 && idx <= 9 && m.peek16(table + uint32_t(idx) * 2)) { m.returnFromSubroutine(); return; }
        for (int k = 0; k < 10; ++k) {
            idx = ((idx + (dir < 0 ? -1 : 1)) % 10 + 10) % 10;
            if (m.peek16(table + uint32_t(idx) * 2)) break;
        }
        m.poke16(a5 + uint32_t(-32636), uint16_t(idx));
        m.returnFromSubroutine();
    });
    patch(0x7558, {0x302D, 0x8084, 0x323C, 0x0001, 0xD041},
          {0x4EB9, uint16_t(hf >> 16), uint16_t(hf), 0x6000, uint16_t(0x759A - 0x7560)});
    // the loading of a race says which track: "LOADING TRACK #X", X = 1..24 (file 1-4, track 1-6 of the file)
    const uint32_t empty = blitzText(us::kGameHook + 0x668, "");
    const uint32_t ht = native(10, [](Machine& m) {
        const uint32_t a5 = uint32_t(m.cpu().getA(5));
        us::resetUnusedCars(m, a5);
        // the chosen file and track (-32640/-32638); being loaded (-32636/-32634) when none is chosen yet
        int file = int16_t(m.peek16(a5 + uint32_t(-32640))), track = int16_t(m.peek16(a5 + uint32_t(-32638)));
        if (file < 1 || track < 0) { file = int16_t(m.peek16(a5 + uint32_t(-32636))); track = int16_t(m.peek16(a5 + uint32_t(-32634))); }
        char t[32];
        if (file >= 1 && track >= 0) std::snprintf(t, sizeof t, "LOADING TRACK #%d", (file - 1) * 6 + track + 1);
        else std::snprintf(t, sizeof t, "LOADING TRACK");
        const std::string title = waitTitle(m, t);
        if (file < 1) std::snprintf(t, sizeof t, "%s", title.c_str());
        const uint32_t a = us::kGameHook + 0x670, n = uint32_t(std::strlen(t));
        m.poke32(a, n);
        for (uint32_t k = 0; k <= n; ++k) m.poke8(a + 4 + k, k < n ? uint8_t(t[k]) : 0);
        m.cpu().setA(0, a);
        m.returnFromSubroutine();
    });
    patch(0x77C6, {0x207C, 0x0023, 0x5D20}, {0x4EB9, uint16_t(ht >> 16), uint16_t(ht)});
    patch(0x7812, {0x207C, 0x0023, 0x5D32}, {0x207C, uint16_t(empty >> 16), uint16_t(empty)});
    patch(0x12072, {0x207C, 0x0023, 0x6136}, {0x4EB9, uint16_t(ht >> 16), uint16_t(ht)});
    patch(0x6B5A, {0x207C, 0x0023, 0x5C9C}, {0x4EB9, uint16_t(ht >> 16), uint16_t(ht)});
    patch(0x32EBA, {0x4CA8, 0x0003, 0x000C, 0x5240, 0xB041, 0x6500, 0x0004, 0x7000, 0x3140, 0x000C},
          {0x4EB9, uint16_t(h3 >> 16), uint16_t(h3), 0x4E71, 0x4E71, 0x4E71, 0x4E71, 0x4E71, 0x4E71, 0x4E71});
}


} // namespace amiga

namespace us {
void useMachine() { amiga::Machine::selectedGame = &amiga::Machine::bootGame<Tag>; }
} // namespace us

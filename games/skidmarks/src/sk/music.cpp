// SkidMarks Recomp: the game's music remastered (see music.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "sk/music.h"
#include "amiga/machine.h"
#include "audio/audiofx.h"
#include "sk/options.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <string>

namespace sk {

namespace {

constexpr uint32_t kPlaying = kProgramBase + 0x27CEC;   // word: the MED library is playing
constexpr uint32_t kModule = kProgramBase + 0x28FDE;    // long: the module the player works on
constexpr double kPaula = 3546895.0;
const int kPeriods[36] = {856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453,
                          428, 404, 381, 360, 340, 320, 302, 285, 269, 254, 240, 226,
                          214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113};
constexpr float kLevel = 0.65f;                                // as loud as Paula's music (measured: see SK_MUSICLEVEL)

struct Inst { std::vector<float> d; uint32_t rep = 0, replen = 0; int vol = 64, strans = 0; std::string name; };

// the mix: each instrument of the module on its own bus with its own equaliser and its place in the stereo picture
// (the module's instruments move between the four tracks, so the place goes with the instrument, not the track).
// Found by name (Tune3: BassSlap, Doob, Thub, PowerGuitar, SoloGuitar, MadSnare, BDrumMeaty, HiHatCl, Arcanus,
// EngineLoop, SkidNoise); anything else in the centre, unchanged.
struct Eq { char kind; double f, q, db; };          // 'h' high pass, 'l' low shelf, 's' high shelf, 'p' peak
struct Role { const char* match; float pan; Eq eq[4]; };
const Role kRoles[] = {
    {"bass",   0.50f, {{'h', 28, 0, 0}, {'l', 90, 0, 3.0}, {'p', 800, 1.0, 1.5}, {}}},
    {"bdrum",  0.50f, {{'h', 30, 0, 0}, {'p', 62, 1.2, 3.0}, {'p', 420, 1.4, -2.5}, {'p', 2600, 1.0, 2.0}}},
    {"kick",   0.50f, {{'h', 30, 0, 0}, {'p', 62, 1.2, 3.0}, {'p', 420, 1.4, -2.5}, {'p', 2600, 1.0, 2.0}}},
    {"snare",  0.48f, {{'h', 80, 0, 0}, {'p', 220, 1.0, 2.0}, {'p', 4500, 1.0, 2.5}, {}}},
    {"hihat",  0.62f, {{'h', 400, 0, 0}, {'s', 6000, 0, 2.0}, {}, {}}},
    {"hat",    0.62f, {{'h', 400, 0, 0}, {'s', 6000, 0, 2.0}, {}, {}}},
    {"powerguitar", 0.39f, {{'h', 70, 0, 0}, {'p', 250, 1.0, -2.0}, {'p', 2500, 1.0, 2.0}, {}}},
    {"sologuitar",  0.71f, {{'h', 120, 0, 0}, {'p', 3000, 1.0, 2.5}, {}, {}}},
    {"guitar", 0.36f, {{'h', 80, 0, 0}, {'p', 2500, 1.0, 1.5}, {}, {}}},
    {"arcanus", 0.58f, {{'h', 60, 0, 0}, {}, {}, {}}},
    {"doob",   0.42f, {{'h', 40, 0, 0}, {}, {}, {}}},
    {"thub",   0.62f, {{'h', 40, 0, 0}, {}, {}, {}}},
};
const Role kDefault = {"", 0.50f, {{'h', 30, 0, 0}, {}, {}, {}}};

const Role& roleOf(const std::string& name) {
    std::string n;
    for (char c : name) n += char(std::tolower(static_cast<unsigned char>(c)));
    for (const Role& r : kRoles) if (n.find(r.match) != std::string::npos) return r;
    return kDefault;
}
struct Cell { uint8_t note, inst, cmd, data; };
struct Block { int tracks = 0, lines = 0; std::vector<Cell> cells; };

struct Track {
    int inst = -1, lastInst = 0; double period = 428, pos = 0; float vol = 0, volNow = 0; bool on = false;
    float env = 0, gate = 1;                // the quiet tails of the 8-bit samples: a gentle downward expander
    Cell row{};
};

} // namespace

struct Music::State {
    uint32_t mod = 0, len = 0;
    bool parsed = false;
    std::vector<Inst> inst;
    std::vector<Block> blocks;
    int transp = 0, tempo2 = 6;
    int lastBlock = -1, lastLine = -1;       // the line played last
    int seenBlock = -1, seenLine = -1, tick = 0;
    std::array<Track, 8> tr{};
    int rate = 0;
    std::vector<float> buf;
    wm::afx::Biquad dcCut[2], presence[2], exHp[2], exHp2[2];
    wm::afx::Room room;
    struct Bus { std::vector<float> x; wm::afx::Biquad eq[4]; float gl = 0.7071f, gr = 0.7071f; };
    std::vector<Bus> bus;                    // one per instrument

    void setupBuses() {
        bus.assign(inst.size(), Bus{});
        for (size_t i = 0; i < inst.size(); ++i) {
            const Role& r = roleOf(inst[i].name);
            Bus& b = bus[i];
            b.gl = float(std::cos(r.pan * wm::afx::kPi / 2)); b.gr = float(std::sin(r.pan * wm::afx::kPi / 2));
            for (int k = 0; k < 4; ++k) {
                const Eq& e = r.eq[k];
                if (e.kind == 'h') b.eq[k].highPass(rate, e.f);
                else if (e.kind == 'l') b.eq[k].lowShelf(rate, e.f, e.db);
                else if (e.kind == 's') b.eq[k].highShelf(rate, e.f, e.db);
                else if (e.kind == 'p') b.eq[k].peak(rate, e.f, e.q, e.db);
            }
        }
    }

    bool parse(const amiga::Machine& m, uint32_t base) {
        parsed = false; inst.clear(); blocks.clear();
        const uint32_t id = m.peek32(base);                                     // "MMD1"; "RMD1" once the player has relocated it
        if (id != 0x4D4D4431u && id != 0x524D4431u) return false;
        len = m.peek32(base + 4);
        if (len < 64 || len > 0x100000) return false;
        // the library relocates the module's pointers to addresses; a module as on disk has offsets
        auto at = [&](uint32_t p) { return p >= base && p < base + len ? p : base + p; };
        const uint32_t song = at(m.peek32(base + 8));
        const int nb = m.peek16(song + 504);
        transp = int8_t(m.peek8(song + 766));
        tempo2 = m.peek8(song + 769) ? m.peek8(song + 769) : 6;
        const int ns = m.peek8(song + 787);
        const uint32_t smpl = at(m.peek32(base + 24)), blk = at(m.peek32(base + 16));
        inst.resize(size_t(std::max(ns, 1)));
        for (int i = 0; i < ns; ++i) {
            Inst& in = inst[size_t(i)];
            const uint32_t o = song + uint32_t(i) * 8;
            in.rep = uint32_t(m.peek16(o)) * 2; in.replen = uint32_t(m.peek16(o + 2)) * 2;
            in.vol = m.peek8(o + 6); in.strans = int8_t(m.peek8(o + 7));
            const uint32_t pp = m.peek32(smpl + uint32_t(i) * 4);
            if (!pp) continue;
            const uint32_t p = at(pp), n = std::min(m.peek32(p), 0x40000u);
            if (int16_t(m.peek16(p + 4)) != 0) continue;                       // synthetic / hybrid instruments: none here
            in.d.resize(n);
            for (uint32_t k = 0; k < n; ++k) in.d[k] = float(int8_t(m.peek8(p + 6 + k)));
        }
        // instrument names (MMD expansion: +20 InstInfo, +24 entries, +26 entry size; the name is the first 40 bytes)
        if (const uint32_t ep = m.peek32(base + 32)) {
            const uint32_t exp = at(ep), ii = m.peek32(exp + 20);
            const int n = m.peek16(exp + 24), sz = m.peek16(exp + 26);
            if (ii && sz >= 40)
                for (int i = 0; i < std::min(n, ns); ++i) {
                    std::string nm;
                    for (int k = 0; k < 40; ++k) { const char c = char(m.peek8(at(ii) + uint32_t(i * sz + k))); if (!c) break; nm += c; }
                    inst[size_t(i)].name = nm;
                }
        }
        blocks.resize(size_t(nb));
        for (int b = 0; b < nb; ++b) {
            const uint32_t p = at(m.peek32(blk + uint32_t(b) * 4));
            Block& bl = blocks[size_t(b)];
            bl.tracks = std::min<int>(m.peek16(p), 8); bl.lines = m.peek16(p + 2) + 1;
            const int stride = m.peek16(p);
            bl.cells.resize(size_t(bl.tracks * bl.lines));
            for (int ln = 0; ln < bl.lines; ++ln)
                for (int t = 0; t < bl.tracks; ++t) {
                    const uint32_t o = p + 8 + uint32_t(ln * stride + t) * 4;
                    bl.cells[size_t(ln * bl.tracks + t)] = {m.peek8(o), m.peek8(o + 1), m.peek8(o + 2), m.peek8(o + 3)};
                }
        }
        mod = base; parsed = true;
        if (rate > 0) setupBuses();
        lastBlock = lastLine = seenBlock = seenLine = -1;
        for (auto& t : tr) t = Track{};
        return true;
    }

    void cutAll() { for (auto& t : tr) { t.on = false; t.volNow = 0; } }

    static int bcd(int v) { return std::min(64, (v >> 4) * 10 + (v & 15)); }

    void playRow(int b, int ln) {
        if (b < 0 || b >= int(blocks.size())) return;
        const Block& bl = blocks[size_t(b)];
        if (ln < 0 || ln >= bl.lines) return;
        for (int t = 0; t < bl.tracks; ++t) {
            Track& k = tr[size_t(t)];
            const Cell c = bl.cells[size_t(ln * bl.tracks + t)];
            k.row = c;
            if (c.inst) k.lastInst = c.inst;
            if (c.note) {
                const int i = (c.inst ? c.inst : k.lastInst) - 1;
                if (i >= 0 && i < int(inst.size())) {
                    const int nn = std::clamp(c.note + transp + inst[size_t(i)].strans - 1, 0, 35);
                    k.inst = i; k.period = kPeriods[nn]; k.vol = float(inst[size_t(i)].vol); k.pos = 0; k.on = true; k.volNow = 0;
                }
            } else if (c.inst && c.inst - 1 < int(inst.size())) {
                k.vol = float(inst[size_t(c.inst - 1)].vol);
            }
            if (c.cmd == 0x0C) k.vol = float(bcd(c.data));
        }
        lastBlock = b; lastLine = ln; tick = 0;
    }

    void effects() {                          // ticks 1.. of the line
        for (auto& k : tr) {
            const Cell& c = k.row;
            if (c.cmd == 0x01) k.period = std::max(57.0, k.period - c.data);
            if (c.cmd == 0x02) k.period = std::min(1712.0, k.period + c.data);
            if (c.cmd == 0x0F && c.data == 0xF1 && c.note && tick == tempo2 / 2) { k.pos = 0; k.on = k.inst >= 0; k.volNow = 0; }
        }
    }

    void setup(int r) {
        rate = r;
        for (int c = 0; c < 2; ++c) { dcCut[c].highPass(r, 25); exHp[c].highPass(r, 2500); exHp2[c].highPass(r, 6000); }
        for (int c = 0; c < 2; ++c) presence[c].peak(r, 3000, 0.9, 2.0);
        room.setup(r, 0.70f, 0.50f, 0.40f);     // a very short room (about 0.3 s), only some air around the mix
        setupBuses();
    }
};

Music::Music() : s_(new State) {}
Music::~Music() { delete s_; }
Music& music() { static Music mu; return mu; }

void Music::before(amiga::Machine& m, bool remastered) {
    for (int c = 0; c < 4; ++c) {
        if (m.channelGroup(c) != 1) continue;
        if (!remastered) m.setChannelPan(c, c == 0 || c == 3 ? 0 : 256);     // CLASSIC: Paula as it is (full separation)
        else if (active_) m.setChannelMute(c, true);                        // REMASTERED: the port plays the music
    }
}

void Music::after(const amiga::Machine& m, std::vector<int16_t>& out, int rate, int gain, bool remastered) {
    State& s = *s_;
    const uint32_t mod = m.peek32(kModule) & 0xFFFFFE;
    const bool on = m.peek16(kPlaying) != 0 && mod != 0;
    if (!on) { active_ = false; for (auto& t : s.tr) t.on = false; s.seenBlock = s.seenLine = -1; return; }
    if (!s.parsed || mod != s.mod) s.parse(m, mod);
    if (!s.parsed || out.size() < 2 || rate <= 0) { active_ = false; return; }
    active_ = true;
    if (s.rate != rate) s.setup(rate);

    // the game's player: the line it has just played (at the tick 0 of a line, +44 already names the next one)
    const int blk = m.peek16(mod + 42), next = m.peek16(mod + 44), counter = m.peek8(mod + 50);
    if (counter == 0 && (blk != s.seenBlock || next != s.seenLine)) {
        // a jump of the game to another piece (JumpMed) or to another line: the notes of the old piece stop, a looped
        // sample (the lead guitar) would otherwise go on under the new piece
        if (next > 0 && s.lastBlock >= 0) {
            const bool endOfBlock = s.lastBlock < int(s.blocks.size()) && s.lastLine >= s.blocks[size_t(s.lastBlock)].lines - 1;
            const bool sequential = blk == s.lastBlock ? next - 1 == s.lastLine + 1 : (endOfBlock && next - 1 == 0);
            if (!sequential) s.cutAll();
        }
        if (next > 0) s.playRow(blk, next - 1);
        else if (s.lastBlock >= 0) s.playRow(s.lastBlock, s.lastLine + 1);     // the last line of a block (or a jump)
    } else if (blk != s.seenBlock || next != s.seenLine) {
        // a jump of the game (JumpMed) between two lines: nothing played yet, the old notes stop
        s.cutAll();
    } else {
        ++s.tick;
        s.effects();
    }
    s.seenBlock = blk; s.seenLine = next;

    const size_t frames = out.size() / 2;
    for (auto& b : s.bus) b.x.assign(frames, 0.0f);
    const float ramp = 1.0f - std::exp(-1.0f / (0.0015f * float(rate)));      // 1.5 ms: no clicks at the notes
    const float envUp = 1.0f - std::exp(-1.0f / (0.0005f * float(rate))), envDown = 1.0f - std::exp(-1.0f / (0.060f * float(rate)));
    const float gateRamp = 1.0f - std::exp(-1.0f / (0.010f * float(rate)));
    constexpr float kGateThr = 3.0f;          // sample units (of 128): below it the quantisation noise is heard
    for (size_t t = 0; t < s.tr.size(); ++t) {
        Track& k = s.tr[t];
        if (!k.on || k.inst < 0) continue;
        const Inst& in = s.inst[size_t(k.inst)];
        if (in.d.size() < 4 || size_t(k.inst) >= s.bus.size()) { k.on = false; continue; }
        std::vector<float>& bx = s.bus[size_t(k.inst)].x;
        const double step = kPaula / k.period / rate;
        const bool loop = in.replen > 2 && in.rep + in.replen <= in.d.size();
        const int n = int(in.d.size()), le = int(in.rep + in.replen);
        auto at = [&](int j) {
            if (loop && j >= le) j = int(in.rep) + (j - int(in.rep)) % int(in.replen);
            return j >= 0 && j < n ? in.d[size_t(j)] : 0.0f;
        };
        for (size_t f = 0; f < frames; ++f) {
            if (loop && k.pos >= double(le)) k.pos = in.rep + std::fmod(k.pos - in.rep, double(in.replen));
            if (!loop && k.pos >= double(n)) { k.on = false; break; }
            const int i = int(k.pos);
            float y[8];
            for (int q = 0; q < 8; ++q) y[q] = at(i - 3 + q);
            const float v = wm::afx::lanczos8(y, float(k.pos - i));
            const float a = std::fabs(v);
            k.env += (a - k.env) * (a > k.env ? envUp : envDown);
            const float want = k.env >= kGateThr ? 1.0f : std::pow(std::max(k.env, 1e-3f) / kGateThr, 0.6f);
            k.gate += (want - k.gate) * gateRamp;
            k.volNow += (k.vol - k.volNow) * ramp;
            bx[f] += v * k.gate * k.volNow * 2.0f;
            k.pos += step;
        }
    }
    // each instrument through its equaliser to its place; then the whole a little more present, a touch of
    // harmonics on top (the samples are 8-16 kHz: Paula's aliasing used to fill that range) and a very short room
    // CLASSIC: the voices above keep following the game (a switch to REMASTERED goes on with the notes playing), but
    // what is heard is Paula
    if (!remastered) return;
    s.buf.assign(out.size(), 0.0f);
    for (auto& b : s.bus)
        for (size_t f = 0; f < frames; ++f) {
            float x = b.x[f];
            for (auto& e : b.eq) x = e.step(x);
            s.buf[f * 2] += x * b.gl; s.buf[f * 2 + 1] += x * b.gr;
        }
    const float g = float(gain) / 256.0f * kLevel;
    for (size_t f = 0; f < frames; ++f) {
        float v[2];
        for (int c = 0; c < 2; ++c) {
            float x = s.presence[c].step(s.dcCut[c].step(s.buf[f * 2 + size_t(c)]));
            const float band = s.exHp[c].step(x);
            x += 0.6f * s.exHp2[c].step(4000.0f * std::tanh(band / 4000.0f * 3.0f));
            v[c] = x;
        }
        float rl, rr;
        s.room.step((v[0] + v[1]) * 0.5f * 0.10f, rl, rr);
        out[f * 2] = wm::afx::limit(float(out[f * 2]) + (v[0] + rl) * g);
        out[f * 2 + 1] = wm::afx::limit(float(out[f * 2 + 1]) + (v[1] + rr) * g);
    }
}

} // namespace sk

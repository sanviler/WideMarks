// SkidMarks Recomp: AmigaOS calls used by Skidmarks, in C++.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every library base lives in the private area; each vector (base - 6n) holds "nop / bra.s *-2" and has a hook:
// the hook does the work in C++ and returns to the caller, or (calls that wait) lets the nop run so that time
// and interrupts go on.
#include "sk/amios.h"
#include "sk/files.h"
#include "sk/game.h"
#include "os/ffp.h"
#include "ui/topaz.h"
#include "amiga/cpu.h"
#include "amiga/machine.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <vector>

using amiga::Machine;

namespace sk {
namespace {

OsOptions gOpt;
bool gEnded = false;

enum LibId { kExec, kDos, kGraphics, kIntuition, kMathFfp, kMathTrans, kDiskFont, kIcon, kConsole, kOther, kLibCount };
const char* kLibNames[kLibCount] = {"exec.library", "dos.library", "graphics.library", "intuition.library", "mathffp.library",
                                    "mathtrans.library", "diskfont.library", "icon.library", "console.device", "?"};
uint32_t gBase[kLibCount] = {};
uint32_t gStructNext = kStructArea;
uint32_t gProcess = 0;

uint32_t D(Machine& m, int n) { return uint32_t(m.cpu().getD(n)); }
uint32_t A(Machine& m, int n) { return uint32_t(m.cpu().getA(n)); }
void ret(Machine& m, uint32_t d0) { m.cpu().setD(0, d0); m.returnFromSubroutine(); }
void wait(Machine& m) { m.cpu().execute(); }           // runs the nop of the vector: called again at the next step

std::string cstr(Machine& m, uint32_t a, int max = 255) {
    std::string s;
    for (int i = 0; i < max; ++i) { const char c = char(m.peek8(a + uint32_t(i))); if (!c) break; s += c; }
    return s;
}

uint32_t structAlloc(uint32_t size) {
    const uint32_t a = gStructNext;
    gStructNext += (size + 7) & ~7u;
    return a;
}

void fatal(Machine& m, const std::string& s) {
    if (m.log) m.log("FATAL: " + s);
    m.abort();
}

// ------------------------------------------------------------------------------------------------
// memory
// ------------------------------------------------------------------------------------------------
struct Pool {
    uint32_t start = 0, end = 0;
    std::map<uint32_t, uint32_t> free;        // address -> size
    void init(uint32_t s, uint32_t e) { start = s; end = e; free.clear(); free[s] = e - s; }
    uint32_t alloc(uint32_t size) {
        for (auto it = free.begin(); it != free.end(); ++it) {
            if (it->second < size) continue;
            const uint32_t a = it->first, rest = it->second - size;
            free.erase(it);
            if (rest) free[a + size] = rest;
            return a;
        }
        return 0;
    }
    bool owns(uint32_t a) const { return a >= start && a < end; }
    void release(uint32_t a, uint32_t size) {
        auto it = free.emplace(a, size).first;
        auto nx = std::next(it);
        if (nx != free.end() && it->first + it->second == nx->first) { it->second += nx->second; free.erase(nx); }
        if (it != free.begin()) {
            auto pv = std::prev(it);
            if (pv->first + pv->second == it->first) { pv->second += it->second; free.erase(it); }
        }
    }
    uint32_t total() const { uint32_t t = 0; for (auto& f : free) t += f.second; return t; }
    uint32_t largest() const { uint32_t t = 0; for (auto& f : free) t = std::max(t, f.second); return t; }
};
Pool gChip, gFast;
uint32_t round8(uint32_t n) { return (n + 7) & ~7u; }

// ------------------------------------------------------------------------------------------------
// files (dos.library)
// ------------------------------------------------------------------------------------------------
struct Handle { std::string name; std::vector<uint8_t> data; uint32_t pos = 0; bool write = false, used = false; };
std::vector<Handle> gHandles(1);
struct LockEntry { std::string name; bool dir = false, used = false; };
std::vector<LockEntry> gLocks(1);
uint32_t gIoErr = 0;
std::string gCurDir;

std::string resolve(const std::string& name) {
    if (name.find(':') != std::string::npos || gCurDir.empty()) return name;
    return gCurDir + "/" + name;
}

// ------------------------------------------------------------------------------------------------
// interrupts
// ------------------------------------------------------------------------------------------------
struct IntVec { uint32_t code = 0, data = 0, node = 0; };
IntVec gIntVector[16];                          // SetIntVector
std::vector<IntVec> gIntServers[16];            // AddIntServer
struct IrqState { uint32_t d0, d1, a0, a1, a5, a6; std::vector<std::pair<IntVec, int>> queue; bool active = false; };
IrqState gIrq[8];

void irqNext(Machine& m, int level) {
    IrqState& s = gIrq[level];
    auto& c = m.cpu();
    if (s.queue.empty()) {
        c.setD(0, s.d0); c.setD(1, s.d1); c.setA(0, s.a0); c.setA(1, s.a1); c.setA(5, s.a5); c.setA(6, s.a6);
        s.active = false;
        const uint32_t sp = A(m, 7);
        const uint16_t sr = m.peek16(sp);
        const uint32_t pc = m.peek32(sp + 2);
        c.setA(7, sp + 6);
        c.setSR(sr);
        m.jumpTo(pc);
        return;
    }
    const auto [v, bit] = s.queue.front();
    s.queue.erase(s.queue.begin());
    if (!v.code) {                               // nothing installed: acknowledge the request
        m.busWrite16(0xDFF09C, uint16_t(1u << bit));
        irqNext(m, level);
        return;
    }
    c.setD(1, uint32_t(m.intenaState() & m.intreqState()));
    c.setA(0, 0xDFF000); c.setA(1, v.data); c.setA(5, v.code); c.setA(6, gBase[kExec]);
    const uint32_t sp = A(m, 7) - 4;
    c.setA(7, sp);
    m.poke32(sp, kIrqReturn + uint32_t(level) * 8);
    m.jumpTo(v.code);
}

void irqEntry(Machine& m, int level) {
    static const int first[8] = {0, 0, 3, 4, 7, 11, 13, 0}, last[8] = {0, 2, 3, 6, 10, 12, 13, 0};
    IrqState& s = gIrq[level];
    s.d0 = D(m, 0); s.d1 = D(m, 1); s.a0 = A(m, 0); s.a1 = A(m, 1); s.a5 = A(m, 5); s.a6 = A(m, 6);
    s.active = true;
    s.queue.clear();
    const uint16_t act = m.intenaState() & m.intreqState();
    for (int b = last[level]; b >= first[level]; --b) {
        if (!(act & (1u << b))) continue;
        if (gIntVector[b].code) { s.queue.push_back({gIntVector[b], b}); continue; }
        for (auto& v : gIntServers[b]) s.queue.push_back({v, b});
        s.queue.push_back({IntVec{}, b});        // then acknowledge
    }
    if (s.queue.empty()) {                       // spurious: acknowledge everything of the level
        for (int b = first[level]; b <= last[level]; ++b) if (m.intreqState() & (1u << b)) m.busWrite16(0xDFF09C, uint16_t(1u << b));
    }
    irqNext(m, level);
}

// ------------------------------------------------------------------------------------------------
// libraries
// ------------------------------------------------------------------------------------------------
std::set<std::pair<int, int>> gSeenUnimpl;
std::map<std::pair<int, int>, uint64_t> gCallCount;
uint64_t gWaitUntil = 0;
bool gWaiting = false;

uint32_t makeLib(Machine& m, int id);

uint32_t openLibrary(Machine& m, const std::string& name) {
    for (int i = 0; i < kConsole; ++i)
        if (name == kLibNames[i]) return gBase[i] ? gBase[i] : makeLib(m, i);
    if (m.log) m.log("OpenLibrary(" + name + "): not available");
    return 0;
}

void execCall(Machine& m, int off) {
    auto& c = m.cpu();
    switch (off) {
    case -198: {                                  // AllocMem(d0 size, d1 flags)
        const uint32_t size = D(m, 0), flags = D(m, 1);
        ret(m, osAlloc(size, (flags & 2) != 0, (flags & 0x10000) != 0, m));
        return;
    }
    case -210: osFree(A(m, 1), D(m, 0)); ret(m, 0); return;                      // FreeMem(a1, d0)
    case -216: {                                  // AvailMem(d1)
        const uint32_t f = D(m, 1);
        Pool& p = (f & 2) ? gChip : gFast;
        uint32_t v = (f & 0x20000) ? p.largest() : p.total();
        if (!(f & 6)) v = (f & 0x20000) ? std::max(gChip.largest(), gFast.largest()) : gChip.total() + gFast.total();
        ret(m, v);
        return;
    }
    case -552: case -408: ret(m, openLibrary(m, cstr(m, A(m, 1)))); return;      // OpenLibrary / OldOpenLibrary
    case -414: ret(m, 0); return;                                                // CloseLibrary
    case -294: ret(m, gProcess); return;                                         // FindTask
    case -120: case -126: case -132: case -138: m.returnFromSubroutine(); return; // Disable/Enable/Forbid/Permit
    case -372: ret(m, 0); return;                                                // GetMsg: no messages
    case -378: ret(m, 0); return;                                                // ReplyMsg
    case -330: ret(m, 16); return;                                               // AllocSignal
    case -336: ret(m, 0); return;                                                // FreeSignal
    case -306: ret(m, 0); return;                                                // SetSignal
    case -168: {                                  // AddIntServer(d0 intNum, a1 interrupt)
        const uint32_t n = D(m, 0) & 15, is = A(m, 1);
        gIntServers[n].push_back({m.peek32(is + 18), m.peek32(is + 14), is});
        if (n == 5) m.busWrite16(0xDFF09A, 0xC020);
        ret(m, 0);
        return;
    }
    case -174: {                                  // RemIntServer(d0, a1)
        auto& v = gIntServers[D(m, 0) & 15];
        for (size_t i = 0; i < v.size(); ++i) if (v[i].node == A(m, 1)) { v.erase(v.begin() + long(i)); break; }
        ret(m, 0);
        return;
    }
    case -162: {                                  // SetIntVector(d0, a1) -> old
        const uint32_t n = D(m, 0) & 15, is = A(m, 1);
        const uint32_t old = gIntVector[n].node;
        gIntVector[n] = is ? IntVec{m.peek32(is + 18), m.peek32(is + 14), is} : IntVec{};
        ret(m, old);
        return;
    }
    case -444: {                                  // OpenDevice(a0 name, d0 unit, a1 ioreq, d1 flags)
        const std::string name = cstr(m, A(m, 0));
        if (name == "console.device") {           // unit -1: only the library base, for RawKeyConvert
            m.poke32(A(m, 1) + 20, gBase[kConsole] ? gBase[kConsole] : makeLib(m, kConsole));
            m.poke8(A(m, 1) + 31, 0);
            ret(m, 0);
            return;
        }
        if (name == "trackdisk.device") {         // opened by the program, only used to move the head: nothing to do
            m.poke32(A(m, 1) + 20, gBase[kOther] ? gBase[kOther] : makeLib(m, kOther));
            m.poke8(A(m, 1) + 31, 0);
            ret(m, 0);
            return;
        }
        if (m.log) m.log("OpenDevice(" + name + "): not available");
        m.poke8(A(m, 1) + 31, 0xFF);              // io_Error = IOERR_OPENFAIL
        ret(m, 0xFFFFFFFF);
        return;
    }
    case -450: ret(m, 0); return;                                                // CloseDevice
    case -456: case -462: m.poke8(A(m, 1) + 31, 0); ret(m, 0); return;           // DoIO / SendIO (trackdisk): done
    case -474: case -480: case -468: ret(m, 0); return;                          // WaitIO / AbortIO / CheckIO
    case -498: {                                  // OpenResource(a1 name)
        if (m.log) m.log("OpenResource(" + cstr(m, A(m, 1)) + "): not available");
        ret(m, 0);
        return;
    }
    default: break;
    }
    (void)c;
    if (gSeenUnimpl.insert({kExec, off}).second && m.log) { char b[80]; std::snprintf(b, sizeof b, "exec %d not implemented (PC of caller $%X)", off, m.peek32(A(m, 7))); fatal(m, b); }
    ret(m, 0);
}

void dosCall(Machine& m, int off) {
    switch (off) {
    case -30: {                                   // Open(d1 name, d2 mode)
        const std::string name = resolve(cstr(m, D(m, 1)));
        const uint32_t mode = D(m, 2);
        Handle h; h.name = name; h.used = true;
        bool ok = true;
        if (mode == 1006) h.write = true;         // MODE_NEWFILE
        else ok = Files::instance().read(name, h.data);
        if (gOpt.logFiles && m.log) m.log(std::string("Open(") + name + (mode == 1006 ? ", new)" : ")") + (ok ? "" : " NOT FOUND"));
        if (!ok) { gIoErr = 205; ret(m, 0); return; }
        size_t slot = 0;
        for (size_t i = 1; i < gHandles.size(); ++i) if (!gHandles[i].used) { slot = i; break; }
        if (!slot) { gHandles.push_back({}); slot = gHandles.size() - 1; }
        gHandles[slot] = std::move(h);
        ret(m, uint32_t(slot) * 4 + 0x00F00000);  // looks like a BPTR, never dereferenced
        return;
    }
    case -36: {                                   // Close(d1)
        const uint32_t i = (D(m, 1) - 0x00F00000) / 4;
        if (i && i < gHandles.size() && gHandles[i].used) {
            if (gHandles[i].write) Files::instance().write(gHandles[i].name, gHandles[i].data);
            gHandles[i] = Handle{};
        }
        ret(m, 0xFFFFFFFF);
        return;
    }
    case -42: {                                   // Read(d1 file, d2 buffer, d3 length)
        const uint32_t i = (D(m, 1) - 0x00F00000) / 4;
        if (!i || i >= gHandles.size() || !gHandles[i].used) { ret(m, 0xFFFFFFFF); return; }
        Handle& h = gHandles[i];
        const uint32_t n = std::min<uint32_t>(D(m, 3), uint32_t(h.data.size()) - h.pos);
        const uint32_t dst = D(m, 2);
        for (uint32_t k = 0; k < n; ++k) m.poke8(dst + k, h.data[h.pos + k]);
        h.pos += n;
        ret(m, n);
        return;
    }
    case -48: {                                   // Write(d1, d2, d3)
        const uint32_t i = (D(m, 1) - 0x00F00000) / 4;
        if (!i || i >= gHandles.size() || !gHandles[i].used) { ret(m, D(m, 3)); return; }   // console output: dropped
        Handle& h = gHandles[i];
        const uint32_t n = D(m, 3), src = D(m, 2);
        if (h.data.size() < h.pos + n) h.data.resize(h.pos + n);
        for (uint32_t k = 0; k < n; ++k) h.data[h.pos + k] = m.peek8(src + k);
        h.pos += n;
        ret(m, n);
        return;
    }
    case -66: {                                   // Seek(d1, d2 position, d3 mode) -> old position
        const uint32_t i = (D(m, 1) - 0x00F00000) / 4;
        if (!i || i >= gHandles.size() || !gHandles[i].used) { ret(m, 0xFFFFFFFF); return; }
        Handle& h = gHandles[i];
        const uint32_t old = h.pos;
        const int32_t p = int32_t(D(m, 2)), mode = int32_t(D(m, 3));
        int64_t np = mode < 0 ? p : mode == 0 ? int64_t(h.pos) + p : int64_t(h.data.size()) + p;
        h.pos = uint32_t(std::clamp<int64_t>(np, 0, int64_t(h.data.size())));
        ret(m, old);
        return;
    }
    case -54: case -60: ret(m, 0); return;                                       // Input / Output: none
    case -84: {                                   // Lock(d1 name, d2 mode)
        const std::string name = resolve(cstr(m, D(m, 1)));
        const bool file = Files::instance().exists(name);
        const bool dir = !file && (name.empty() || !Files::instance().list(name).empty());
        if (gOpt.logFiles && m.log) m.log("Lock(" + name + ")" + (file || dir ? "" : " NOT FOUND"));
        if (!file && !dir) { gIoErr = 205; ret(m, 0); return; }
        gLocks.push_back({name, dir, true});
        ret(m, uint32_t(gLocks.size() - 1) * 4 + 0x00E00000);
        return;
    }
    case -90: ret(m, 0); return;                                                 // UnLock
    case -102: {                                  // Examine(d1 lock, d2 fib)
        const uint32_t i = (D(m, 1) - 0x00E00000) / 4, fib = D(m, 2);
        if (!i || i >= gLocks.size()) { ret(m, 0); return; }
        std::vector<uint8_t> d;
        Files::instance().read(gLocks[i].name, d);
        for (uint32_t k = 0; k < 260; ++k) m.poke8(fib + k, 0);
        m.poke32(fib + 4, gLocks[i].dir ? 2 : uint32_t(-3));
        std::string base = gLocks[i].name;
        const size_t sl = base.find_last_of("/:");
        if (sl != std::string::npos) base = base.substr(sl + 1);
        for (size_t k = 0; k < base.size() && k < 100; ++k) m.poke8(fib + 8 + uint32_t(k), uint8_t(base[k]));
        m.poke32(fib + 120, gLocks[i].dir ? 2 : uint32_t(-3));
        m.poke32(fib + 124, uint32_t(d.size()));
        m.poke32(fib + 128, uint32_t((d.size() + 487) / 488));
        ret(m, 0xFFFFFFFF);
        return;
    }
    case -108: gIoErr = 232; ret(m, 0); return;                                  // ExNext: no more entries
    case -126: {                                  // CurrentDir(d1 lock) -> old lock
        const uint32_t i = (D(m, 1) - 0x00E00000) / 4;
        gCurDir = (i && i < gLocks.size()) ? gLocks[i].name : std::string();
        ret(m, 0);
        return;
    }
    case -132: ret(m, gIoErr); return;                                           // IoErr
    case -198: {                                  // Delay(d1 ticks of 1/50 s)
        if (!gWaiting) { gWaiting = true; gWaitUntil = m.frameCount() + D(m, 1); ++game().syncs; }
        if (m.frameCount() >= gWaitUntil) { gWaiting = false; ret(m, 0); return; }
        wait(m);
        return;
    }
    default: break;
    }
    if (gSeenUnimpl.insert({kDos, off}).second && m.log) { char b[80]; std::snprintf(b, sizeof b, "dos %d not implemented (PC of caller $%X)", off, m.peek32(A(m, 7))); fatal(m, b); }
    ret(m, 0);
}

void ffpCall(Machine& m, int off) {
    const uint32_t a = D(m, 0), b = D(m, 1);
    auto& c = m.cpu();
    uint32_t r = 0;
    switch (off) {
    case -30: r = wm::ffp::fix(a); break;             // SPFix
    case -36: r = wm::ffp::flt(int32_t(a)); break;    // SPFlt
    case -42: {                                   // SPCmp(d0, d1): flags and result -1/0/1 of d0 ? d1
        // GT when d0 > d1, as the FOR loops of Blitz Basic with a float counter expect (d0 = counter, d1 =
        // limit, "bgt" to the end): with the opposite flags the loop at $202ED4 (a table of square roots,
        // -32392(a5)) never ran. Found in Ultimate Super Skidmarks (silent engines), same library.
        const int k = wm::ffp::cmp(a, b);
        r = uint32_t(k);
        c.setD(0, r);
        // condition codes as the library leaves them (N, Z, V=0): callers use them directly
        uint16_t sr = c.getSR() & 0xFFF0;
        if (k == 0) sr |= 4; else if (k < 0) sr |= 8;
        c.setSR(sr);
        m.returnFromSubroutine();
        return;
    }
    case -48: {                                   // SPTst(d1)
        const int k = wm::ffp::tst(b);
        c.setD(0, uint32_t(k));
        uint16_t sr = c.getSR() & 0xFFF0;
        if (k == 0) sr |= 4; else if (k < 0) sr |= 8;
        c.setSR(sr);
        m.returnFromSubroutine();
        return;
    }
    case -54: r = wm::ffp::abs(a); break;
    case -60: r = wm::ffp::neg(a); break;
    case -66: r = wm::ffp::add(a, b); break;          // SPAdd
    case -72: r = wm::ffp::sub(a, b); break;          // SPSub(d0, d1) = d0 - d1
    case -78: r = wm::ffp::mul(a, b); break;          // SPMul
    case -84: r = wm::ffp::div(a, b); break;          // SPDiv(d0, d1) = d0 / d1
    case -90: r = wm::ffp::floor(a); break;
    case -96: r = wm::ffp::ceil(a); break;
    default:
        if (gSeenUnimpl.insert({kMathFfp, off}).second && m.log) { char bf[60]; std::snprintf(bf, sizeof bf, "mathffp %d not implemented", off); fatal(m, bf); }
        break;
    }
    wm::ffp::setFlags(c, r);
    ret(m, r);
}

void transCall(Machine& m, int off) {
    const uint32_t a = D(m, 0), b = D(m, 1);
    const double x = wm::ffp::toDouble(a);
    double y = 0;
    switch (off) {
    case -30: y = std::atan(x); break;
    case -36: y = std::sin(x); break;
    case -42: y = std::cos(x); break;
    case -48: y = std::tan(x); break;
    case -54: {                                   // SPSincos(d1 = pointer to cos, d0) -> sin
        m.poke32(b, wm::ffp::fromDouble(std::cos(x)));
        y = std::sin(x); break;
    }
    case -60: y = std::sinh(x); break;
    case -66: y = std::cosh(x); break;
    case -72: y = std::tanh(x); break;
    case -78: y = std::exp(x); break;
    case -84: y = x > 0 ? std::log(x) : 0; break;
    case -90: y = std::pow(wm::ffp::toDouble(b), x); break;      // SPPow(d1 base? , d0): d0 = d1 ^ d0
    case -96: y = x > 0 ? std::sqrt(x) : 0; break;
    case -126: y = x > 0 ? std::log10(x) : 0; break;
    default:
        if (gSeenUnimpl.insert({kMathTrans, off}).second && m.log) { char bf[60]; std::snprintf(bf, sizeof bf, "mathtrans %d not implemented", off); fatal(m, bf); }
        break;
    }
    const uint32_t r = wm::ffp::fromDouble(y);
    wm::ffp::setFlags(m.cpu(), r);
    ret(m, r);
}

uint32_t gWbBitmap = 0, gFont = 0;

// TextFont "topaz 8": fixed 8x8, characters 32-255 plus the default glyph
uint32_t topazFont(Machine& m) {
    if (gFont) return gFont;
    const uint32_t chars = 225, modulo = 226;
    gFont = structAlloc(60);
    const uint32_t data = structAlloc(modulo * 8), loc = structAlloc(chars * 4);
    for (uint32_t ch = 0; ch < chars; ++ch) {
        // topaz 8 of the player's Kickstart ROM when the first start found one, otherwise our own (ui/topaz.h)
        for (uint32_t y = 0; y < 8; ++y) m.poke8(data + y * modulo + ch, wm::topaz::row(int(ch) + 32, int(y)));
        m.poke16(loc + ch * 4, uint16_t(ch * 8)); m.poke16(loc + ch * 4 + 2, 8);
    }
    m.poke8(gFont + 8, 12);                       // NT_FONT
    m.poke16(gFont + 20, 8);                      // tf_YSize
    m.poke8(gFont + 23, 0x41);                    // tf_Flags: ROMFONT | DESIGNED
    m.poke16(gFont + 24, 8);                      // tf_XSize
    m.poke16(gFont + 26, 6);                      // tf_Baseline
    m.poke16(gFont + 28, 1);                      // tf_BoldSmear
    m.poke8(gFont + 32, 32); m.poke8(gFont + 33, 255);
    m.poke32(gFont + 34, data);
    m.poke16(gFont + 38, uint16_t(modulo));
    m.poke32(gFont + 40, loc);
    return gFont;
}

void intuitionCall(Machine& m, int off) {
    switch (off) {
    case -426: {                                  // GetScreenData(a0 buffer, d0 size, d1 type, a1 screen): the Workbench screen
        const uint32_t buf = A(m, 0), size = D(m, 0);
        for (uint32_t k = 0; k < size; ++k) m.poke8(buf + k, 0);
        if (!gWbBitmap) { gWbBitmap = structAlloc(40); m.poke16(gWbBitmap, 80); m.poke16(gWbBitmap + 2, 256); m.poke8(gWbBitmap + 5, 2); }
        m.poke16(buf + 12, 640); m.poke16(buf + 14, 256);
        m.poke16(buf + 76, 0x8000);               // ViewPort.Modes: HIRES
        m.poke32(buf + 88, gWbBitmap);            // RastPort.BitMap
        ret(m, 1);
        return;
    }
    default: break;
    }
    if (gSeenUnimpl.insert({kIntuition, off}).second && m.log) {
        char b[120]; std::snprintf(b, sizeof b, "intuition %d not implemented (caller $%X) d0=%X d1=%X a0=%X a1=%X", off, m.peek32(A(m, 7)), D(m, 0), D(m, 1), A(m, 0), A(m, 1));
        fatal(m, b);
    }
    ret(m, 0);
}

uint32_t topazFont(Machine& m);
void graphicsCall(Machine& m, int off) {
    switch (off) {
    case -270: {                                  // WaitTOF
        if (!gWaiting) { gWaiting = true; gWaitUntil = m.frameCount() + 1; ++game().syncs; }
        if (m.frameCount() >= gWaitUntil) { gWaiting = false; ret(m, 0); return; }
        wait(m);
        return;
    }
    case -222: m.poke32(gBase[kGraphics] + 34, A(m, 1)); ret(m, 0); return;      // LoadView(a1)
    case -228: case -456: case -462: m.returnFromSubroutine(); return;           // WaitBlit, OwnBlitter, DisownBlitter
    case -78: ret(m, 0); return;                                                 // CloseFont
    case -72: ret(m, topazFont(m)); return;                                      // OpenFont
    default: break;
    }
    if (gSeenUnimpl.insert({kGraphics, off}).second && m.log) {
        char b[120]; std::snprintf(b, sizeof b, "graphics %d not implemented (caller $%X) d0=%X d1=%X a0=%X a1=%X", off, m.peek32(A(m, 7)), D(m, 0), D(m, 1), A(m, 0), A(m, 1));
        fatal(m, b);
    }
    ret(m, 0);
}

void otherCall(Machine& m, int id, int off) {
    if (gSeenUnimpl.insert({id, off}).second && m.log) {
        char b[120]; std::snprintf(b, sizeof b, "%s %d not implemented (caller $%X) d0=%X d1=%X a0=%X a1=%X", kLibNames[id], off, m.peek32(A(m, 7)), D(m, 0), D(m, 1), A(m, 0), A(m, 1));
        fatal(m, b);
    }
    ret(m, 0);
}

void libCall(Machine& m, int id, int off) {
    ++gCallCount[{id, off}];
    if (gOpt.logCalls && m.log && !gWaiting && id != kMathFfp && id != kMathTrans) {
        char b[160]; std::snprintf(b, sizeof b, "%s %d (caller $%X) d0=%X d1=%X d2=%X a0=%X a1=%X", kLibNames[id], off, m.peek32(A(m, 7)), D(m, 0), D(m, 1), D(m, 2), A(m, 0), A(m, 1));
        m.log(b);
    }
    switch (id) {
    case kExec: execCall(m, off); break;
    case kDos: dosCall(m, off); break;
    case kMathFfp: ffpCall(m, off); break;
    case kMathTrans: transCall(m, off); break;
    case kIntuition: intuitionCall(m, off); break;
    case kGraphics: graphicsCall(m, off); break;
    case kConsole:
        if (off == -48) {                         // RawKeyConvert(a0 event, a1 buffer, d1 length, a2 keymap): US keymap
            static const char* lo = "`1234567890-=\\\0" "0qwertyuiop[]\0" "123asdfghjkl;'\0\0" "456\0zxcvbnm,./\0" ".789 \b\t\r\r\x1b\x7f\0\0\0-";
            static const char* hi = "~!@#$%^&*()_+|\0" "0QWERTYUIOP{}\0" "123ASDFGHJKL:\"\0\0" "456\0ZXCVBNM<>?\0" ".789 \b\t\r\r\x1b\x7f\0\0\0-";
            const uint32_t ev = A(m, 0);
            const uint16_t code = m.peek16(ev + 6), qual = m.peek16(ev + 8);
            char ch = 0;
            if (code < 0x4B) ch = (qual & 7) ? hi[code] : lo[code];
            if (!ch) { ret(m, 0); break; }
            m.poke8(A(m, 1), uint8_t(ch));
            ret(m, 1);
            break;
        }
        otherCall(m, id, off); break;
    case kDiskFont:
        if (off == -30) { ret(m, topazFont(m)); break; }       // OpenDiskFont(a0 textAttr)
        otherCall(m, id, off); break;
    default: otherCall(m, id, off); break;
    }
}

uint32_t makeLib(Machine& m, int id) {
    const uint32_t base = kLibArea + uint32_t(id) * 0x800 + 0x4C0;
    gBase[id] = base;
    for (int off = -6; off >= -1206; off -= 6) {
        const uint32_t a = base + uint32_t(off);
        m.poke16(a, 0x4E71); m.poke16(a + 2, 0x60FC);
        m.addHook(a, [id, off](Machine& mm) { libCall(mm, id, off); });
    }
    m.poke8(base + 8, 9);                         // NT_LIBRARY
    m.poke16(base + 20, id == kGraphics || id == kIntuition || id == kExec || id == kDos ? 39 : 34);   // lib_Version
    m.poke16(base + 32, 1);
    if (id == kGraphics) {
        m.poke16(base + 206, 4);                  // DisplayFlags: PAL
        m.poke8(base + 236, 0x0F);                // ChipRevBits0: AGA
        m.poke16(base + 216, 256);                // NormalDisplayRows
        m.poke16(base + 218, 640);                // NormalDisplayColumns
    }
    return base;
}

} // namespace

uint32_t osExecBase() { return gBase[kExec]; }
bool osProgramEnded() { return gEnded; }
uint32_t osProcess() { return gProcess; }

void osSetPools(uint32_t cs, uint32_t ce, uint32_t fs, uint32_t fe) { gChip.init(cs, ce); gFast.init(fs, fe); }

uint32_t osAlloc(uint32_t size, bool chip, bool clear, Machine& m) {
    size = round8(size);
    if (!size) return 0;
    uint32_t a = chip ? gChip.alloc(size) : gFast.alloc(size);
    if (!a && !chip) a = gChip.alloc(size);
    if (!a) { if (m.log) m.log("AllocMem failed: " + std::to_string(size)); return 0; }
    if (clear) for (uint32_t k = 0; k < size; k += 2) m.poke16(a + k, 0);
    return a;
}

void osFree(uint32_t addr, uint32_t size) {
    size = round8(size);
    if (!addr || !size) return;
    if (gChip.owns(addr)) gChip.release(addr, size);
    else if (gFast.owns(addr)) gFast.release(addr, size);
}

uint32_t osSystemCopper(Machine& m) {
    const uint32_t cop = osAlloc(16, true, true, m);
    m.poke32(cop, 0x01000200); m.poke32(cop + 4, 0xFFFFFFFE);
    if (!gBase[kGraphics]) makeLib(m, kGraphics);
    m.poke32(gBase[kGraphics] + 38, cop);          // copinit
    return cop;
}

std::string osStats() {
    std::string s = "library calls:";
    for (auto& [k, n] : gCallCount) { char b[64]; std::snprintf(b, sizeof b, " %s%d=%llu", k.first == kExec ? "exec" : k.first == kDos ? "dos" : k.first == kGraphics ? "gfx" : k.first == kIntuition ? "int" : k.first == kMathFfp ? "ffp" : k.first == kMathTrans ? "trans" : "lib", k.second, static_cast<unsigned long long>(n)); s += b; }
    char b[96]; std::snprintf(b, sizeof b, "\nfree chip %u (largest %u), fast %u", gChip.total(), gChip.largest(), gFast.total());
    return s + b;
}

void osInstall(Machine& m, const OsOptions& o) {
    gOpt = o;
    gEnded = false; gWaiting = false; gIoErr = 0; gCurDir.clear();
    gHandles.assign(1, Handle{}); gLocks.assign(1, LockEntry{});
    for (auto& v : gIntVector) v = IntVec{};
    for (auto& v : gIntServers) v.clear();
    for (auto& b : gBase) b = 0;
    gStructNext = kStructArea;
    gSeenUnimpl.clear(); gCallCount.clear(); gWbBitmap = 0; gFont = 0;
    // exec
    const uint32_t exec = makeLib(m, kExec);
    m.poke32(4, exec);
    m.poke16(exec + 296, 0);                      // AttnFlags: 68000 (no movec in the Blitz libraries)
    m.poke8(exec + 530, 50); m.poke8(exec + 531, 50);
    // the process (started from the CLI)
    gProcess = structAlloc(0x100);
    m.poke8(gProcess + 8, 13);                    // NT_PROCESS
    const uint32_t cli = structAlloc(0x60);
    m.poke32(gProcess + 172, cli / 4);            // pr_CLI (BPTR)
    m.poke32(exec + 276, gProcess);               // ThisTask
    // interrupt autovectors
    for (int level = 1; level <= 6; ++level) {
        const uint32_t e = kIrqEntry + uint32_t(level) * 8, r = kIrqReturn + uint32_t(level) * 8;
        m.poke32(0x60 + uint32_t(level) * 4, e);
        m.poke16(e, 0x4E71); m.poke16(e + 2, 0x60FC); m.poke16(r, 0x4E71); m.poke16(r + 2, 0x60FC);
        m.addHook(e, [level](Machine& mm) { irqEntry(mm, level); });
        m.addHook(r, [level](Machine& mm) { irqNext(mm, level); });
    }
    m.poke16(kExitAddr, 0x4E71); m.poke16(kExitAddr + 2, 0x60FC);
    m.addHook(kExitAddr, [](Machine& mm) { if (!gEnded && mm.log) mm.log("the program returned"); gEnded = true; mm.abort(); });
}

} // namespace sk

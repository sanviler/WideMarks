// Static recompiler: MC68000 -> C (see m68krecomp.h). A line-by-line port of tools/recomp/m68krecomp.py: keep the
// two in step (the developer build checks that they write identical files: tools/recomp/check_port.sh).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "recomp/m68krecomp.h"
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <map>
#include <set>

namespace recomp {

namespace {

enum Flag { X = 16, N = 8, Z = 4, V = 2, C = 1, ALL = 31 };
const int CC_USE[16] = {0, 0, C | Z, C | Z, C, C, Z, Z, V, V, N, N, N | V, N | V, N | V | Z, N | V | Z};
const char* const CC_EXPR[16] = {"1", "0", "(!c.C && !c.Z)", "(c.C || c.Z)", "!c.C", "c.C", "!c.Z", "c.Z", "!c.V", "c.V", "!c.N", "c.N",
                                 "(c.N == c.V)", "(c.N != c.V)", "(!c.Z && c.N == c.V)", "(c.Z || c.N != c.V)"};
const char* const CC_NAME[16] = {"t", "f", "hi", "ls", "cc", "cs", "ne", "eq", "vc", "vs", "pl", "mi", "ge", "lt", "gt", "le"};
const int SZ_BYTES[3] = {1, 2, 4};
const char* const SZ_T[3] = {"u8", "u16", "u32"};
const char* const SZ_MSB[3] = {"0x80u", "0x8000u", "0x80000000u"};
const char* const SZ_MASK[3] = {"0xFFu", "0xFFFFu", "0xFFFFFFFFu"};
const char SZ_CH[4] = "bwl";
constexpr int NONE = -1;                  // flag mask of code that is always emitted

struct Bad { const char* why; };

std::string F(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    const int n = std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n >= 0 && size_t(n) < sizeof buf) return std::string(buf, size_t(n));
    std::string s(size_t(n) + 1, '\0');
    va_start(ap, fmt);
    std::vsnprintf(s.data(), s.size(), fmt, ap);
    va_end(ap);
    s.resize(size_t(n));
    return s;
}

enum class Kind { Seq, Cond, Jump, Call, Dyn, DynCall, Ret, Sr };

struct Ins {
    uint32_t addr = 0;
    uint32_t size = 2;
    std::string text;
    std::vector<std::pair<int, std::string>> code;   // (flag mask or NONE, text)
    int sets = 0, uses = 0;
    Kind kind = Kind::Seq;
    int64_t target = -1;                             // -1 = none
    int cyc = 4;
    bool dyn = false;
    int64_t pcidx = -1;                              // base address of a d8(pc,xn) operand
};

struct Op { char k; uint32_t x; std::string v; };    // k: 'd' 'a' (register x), 'm' (address in variable v), 'i' (value x)

std::string opText(const Op& o) {                     // dst[1] in the Python version: the address expression
    if (o.k == 'm') return o.v;
    return F("%u", o.x);
}

bool startsWith(const std::string& s, const char* p) { return s.compare(0, std::char_traits<char>::length(p), p) == 0; }

struct Decoder {
    const std::vector<uint8_t>& m;
    uint32_t base, end;
    uint32_t p = 0;
    Decoder(const std::vector<uint8_t>& image, uint32_t b) : m(image), base(b), end(b + uint32_t(image.size())) {}

    uint32_t w(uint32_t a) const {
        if (a < base || uint64_t(a) + 2 > end) throw Bad{"outside"};
        return uint32_t(m[a - base] << 8 | m[a - base + 1]);
    }
    int sw(uint32_t a) const { const uint32_t v = w(a); return (v & 0x8000) ? int(v) - 0x10000 : int(v); }
    uint32_t l(uint32_t a) const { return (w(a) << 16) | w(a + 2); }

    // ------------------------------------------------------------------ effective addresses
    std::pair<Op, std::string> ea(Ins& i, int mode, int reg, int size, const char* tag) {
        if (mode == 0) return {Op{'d', uint32_t(reg), ""}, F("d%d", reg)};
        if (mode == 1) return {Op{'a', uint32_t(reg), ""}, F("a%d", reg)};
        const std::string v = std::string("ea") + tag;
        if (mode == 2) {
            i.code.push_back({NONE, F("u32 %s = c.a[%d];", v.c_str(), reg)});
            return {Op{'m', 0, v}, F("(a%d)", reg)};
        }
        const int inc = !(reg == 7 && size == 0) ? SZ_BYTES[size] : 2;
        if (mode == 3) {
            i.code.push_back({NONE, F("u32 %s = c.a[%d]; c.a[%d] += %d;", v.c_str(), reg, reg, inc)});
            return {Op{'m', 0, v}, F("(a%d)+", reg)};
        }
        if (mode == 4) {
            i.code.push_back({NONE, F("c.a[%d] -= %d; u32 %s = c.a[%d];", reg, inc, v.c_str(), reg)});
            return {Op{'m', 0, v}, F("-(a%d)", reg)};
        }
        if (mode == 5) {
            const int d = sw(p); p += 2;
            i.code.push_back({NONE, F("u32 %s = c.a[%d] + %d;", v.c_str(), reg, d)});
            return {Op{'m', 0, v}, F("%d(a%d)", d, reg)};
        }
        if (mode == 6) {
            const uint32_t e = w(p); p += 2;
            if (e & 0x700) throw Bad{"68020 extension word"};
            int d = int(e & 0xFF); if (d & 0x80) d -= 256;
            const std::string xr = F("c.%c[%u]", (e & 0x8000) ? 'a' : 'd', (e >> 12) & 7);
            const std::string xs = (e & 0x800) ? xr : "(u32)(s32)(s16)" + xr;
            i.code.push_back({NONE, F("u32 %s = c.a[%d] + %d + %s;", v.c_str(), reg, d, xs.c_str())});
            return {Op{'m', 0, v}, F("%d(a%d,%c%u.%c)", d, reg, (e & 0x8000) ? 'a' : 'd', (e >> 12) & 7, (e & 0x800) ? 'l' : 'w')};
        }
        if (mode == 7) {
            if (reg == 0) {
                const uint32_t a = uint32_t(sw(p)); p += 2;
                i.code.push_back({NONE, F("u32 %s = 0x%Xu;", v.c_str(), a)});
                return {Op{'m', 0, v}, F("($%X).w", a)};
            }
            if (reg == 1) {
                const uint32_t a = l(p); p += 4;
                i.code.push_back({NONE, F("u32 %s = 0x%Xu;", v.c_str(), a)});
                return {Op{'m', 0, v}, F("($%X).l", a)};
            }
            if (reg == 2) {
                const uint32_t a = uint32_t(int64_t(p) + sw(p)); p += 2;
                i.code.push_back({NONE, F("u32 %s = 0x%Xu;", v.c_str(), a)});
                return {Op{'m', 0, v}, F("$%X(pc)", a)};
            }
            if (reg == 3) {
                const uint32_t pcb = p; const uint32_t e = w(p); p += 2;
                if (e & 0x700) throw Bad{"68020 extension word"};
                int d = int(e & 0xFF); if (d & 0x80) d -= 256;
                i.pcidx = int64_t(uint32_t(int64_t(pcb) + d));
                const std::string xr = F("c.%c[%u]", (e & 0x8000) ? 'a' : 'd', (e >> 12) & 7);
                const std::string xs = (e & 0x800) ? xr : "(u32)(s32)(s16)" + xr;
                i.code.push_back({NONE, F("u32 %s = 0x%Xu + %s;", v.c_str(), uint32_t(int64_t(pcb) + d), xs.c_str())});
                return {Op{'m', 0, v}, F("$%llX(pc,%c%u.%c)", (long long)(int64_t(pcb) + d), (e & 0x8000) ? 'a' : 'd', (e >> 12) & 7, (e & 0x800) ? 'l' : 'w')};
            }
            if (reg == 4) {
                uint32_t val;
                if (size == 0) { val = w(p) & 0xFF; p += 2; }
                else if (size == 1) { val = w(p); p += 2; }
                else { val = l(p); p += 4; }
                return {Op{'i', val, ""}, F("#$%X", val)};
            }
        }
        throw Bad{"ea"};
    }

    std::string rd(Ins& i, const Op& op, int size) {
        if (op.k == 'd') return F("(%s)c.d[%u]", SZ_T[size], op.x);
        if (op.k == 'a') return F("(%s)c.a[%u]", SZ_T[size], op.x);
        if (op.k == 'i') return F("(%s)0x%Xu", SZ_T[size], op.x);
        i.cyc += size < 2 ? 4 : 8;
        return F("rd%d(c, %s)", SZ_BYTES[size] * 8, op.v.c_str());
    }

    std::string wr(Ins& i, const Op& op, int size, const std::string& val) {
        if (op.k == 'd') {
            if (size == 2) return F("c.d[%u] = %s;", op.x, val.c_str());
            return F("c.d[%u] = (c.d[%u] & ~%s) | (%s)(%s);", op.x, op.x, SZ_MASK[size], SZ_T[size], val.c_str());
        }
        if (op.k == 'a') return F("c.a[%u] = %s;", op.x, val.c_str());
        if (op.k == 'i') throw Bad{"write to immediate"};
        i.cyc += size < 2 ? 4 : 8;
        return F("wr%d(c, %s, %s);", SZ_BYTES[size] * 8, op.v.c_str(), val.c_str());
    }

    static bool alterable(int mode, int reg, bool data = true, bool memory = false) {
        if (mode == 1) return !data;
        if (mode == 0) return !memory;
        if (mode == 7 && reg > 1) return false;
        return true;
    }
    static bool control(int mode, int reg) { return mode == 2 || mode == 5 || mode == 6 || (mode == 7 && reg < 4); }

    void nz(Ins& i, int size, const char* r = "r") {
        i.code.push_back({N, F("c.N = (%s & %s) != 0;", r, SZ_MSB[size])});
        i.code.push_back({Z, F("c.Z = (%s)%s == 0;", SZ_T[size], r)});
    }
    void logicFlags(Ins& i, int size, const char* r = "r") {
        nz(i, size, r);
        i.code.push_back({V, "c.V = 0;"}); i.code.push_back({C, "c.C = 0;"});
        i.sets |= N | Z | V | C;
    }
    void addFlags(Ins& i, int size, bool x = true) {
        nz(i, size);
        i.code.push_back({V, F("c.V = (((s ^ r) & (d ^ r)) & %s) != 0;", SZ_MSB[size])});
        i.code.push_back({C | (x ? X : 0), F("c.C = (((s & d) | (~r & (s | d))) & %s) != 0;", SZ_MSB[size])});
        if (x) i.code.push_back({X, "c.X = c.C;"});
        i.sets |= N | Z | V | C | (x ? X : 0);
    }
    void subFlags(Ins& i, int size, bool x = true) {
        nz(i, size);
        i.code.push_back({V, F("c.V = (((s ^ d) & (r ^ d)) & %s) != 0;", SZ_MSB[size])});
        i.code.push_back({C | (x ? X : 0), F("c.C = (((s & ~d) | (r & ~d) | (s & r)) & %s) != 0;", SZ_MSB[size])});
        if (x) i.code.push_back({X, "c.X = c.C;"});
        i.sets |= N | Z | V | C | (x ? X : 0);
    }
    void exitPc(Ins& i, const std::string& expr) { i.code.push_back({NONE, "c.pc = " + expr + ";"}); }

    // ------------------------------------------------------------------ one instruction
    Ins one(uint32_t pc) {
        Ins i; i.addr = pc;
        if (pc & 1) throw Bad{"odd address"};
        const uint32_t op = w(pc); p = pc + 2;
        const uint32_t hi = op >> 12;
        const int mode = int((op >> 3) & 7), reg = int(op & 7);
        auto A = [&](int fm, std::string t) { i.code.push_back({fm, std::move(t)}); };
        std::string T;
        bool decoded = false;

        if (hi == 0) {
            if (op & 0x100) {
                if (mode == 1) {                                      // MOVEP
                    const int d = sw(p); p += 2;
                    const int dn = int((op >> 9) & 7), lng = int((op >> 6) & 1), tomem = int((op >> 7) & 1);
                    const int n = lng ? 4 : 2;
                    A(NONE, F("u32 ea = c.a[%d] + %d;", reg, d));
                    if (tomem) {
                        for (int k = 0; k < n; ++k) A(NONE, F("wr8(c, ea + %d, (u8)(c.d[%d] >> %d));", k * 2, dn, (n - 1 - k) * 8));
                    } else {
                        std::string e;
                        for (int k = 0; k < n; ++k) { if (k) e += " | "; e += F("((u32)rd8(c, ea + %d) << %d)", k * 2, (n - 1 - k) * 8); }
                        A(NONE, lng ? F("c.d[%d] = %s;", dn, e.c_str()) : F("c.d[%d] = (c.d[%d] & 0xFFFF0000u) | (%s);", dn, dn, e.c_str()));
                    }
                    i.cyc += 4 * n;
                    T = "movep"; decoded = true;
                } else {                                              // bit operation, dynamic
                    T = bitop(i, int((op >> 6) & 3), mode, reg, F("c.d[%u]", (op >> 9) & 7), F("d%u", (op >> 9) & 7)); decoded = true;
                }
            } else {
                const int sub = int((op >> 9) & 7), size = int((op >> 6) & 3);
                if (sub == 4) {                                       // bit operation, static
                    const uint32_t bit = w(p) & 0xFF; p += 2;
                    T = bitop(i, int((op >> 6) & 3), mode, reg, F("%uu", bit), F("#%u", bit)); decoded = true;
                } else if (sub == 7 || size == 3) {
                    throw Bad{"illegal group 0"};
                } else if (mode == 7 && reg == 4) {                   // to CCR / SR
                    if (sub != 0 && sub != 1 && sub != 5) throw Bad{"immediate to sr"};
                    const uint32_t val = w(p); p += 2;
                    const char* o = sub == 0 ? "|" : sub == 1 ? "&" : "^";
                    if (size == 0) A(NONE, F("setCCR(c, (getSR(c) %s 0x%Xu) & 0x1F);", o, val & 0xFF));
                    else if (size == 1) { A(NONE, F("setSR(c, getSR(c) %s 0x%Xu);", o, val)); i.kind = Kind::Sr; }
                    else throw Bad{"immediate to sr"};
                    i.sets = ALL; i.uses = ALL; i.cyc = 20;
                    T = F("%s #$%X,%s", sub == 0 ? "ori" : sub == 1 ? "andi" : "eori", val, size == 0 ? "ccr" : "sr"); decoded = true;
                } else {
                    uint32_t imm;
                    if (size == 0) { imm = w(p) & 0xFF; p += 2; }
                    else if (size == 1) { imm = w(p); p += 2; }
                    else { imm = l(p); p += 4; }
                    static const char* const names[7] = {"ori", "andi", "subi", "addi", "", "eori", "cmpi"};
                    if (!alterable(mode, reg)) throw Bad{"ea"};
                    auto [dst, dt] = ea(i, mode, reg, size, "");
                    const char* t = SZ_T[size];
                    const std::string r = rd(i, dst, size);
                    A(NONE, F("%s s = 0x%Xu, d = %s;", t, imm, r.c_str()));
                    if (sub == 0 || sub == 1 || sub == 5) {
                        A(NONE, F("%s r = d %s s;", t, sub == 0 ? "|" : sub == 1 ? "&" : "^"));
                        A(NONE, wr(i, dst, size, "r")); logicFlags(i, size);
                    } else if (sub == 3) {
                        A(NONE, F("%s r = d + s;", t)); A(NONE, wr(i, dst, size, "r")); addFlags(i, size);
                    } else {
                        A(NONE, F("%s r = d - s;", t));
                        if (sub == 2) A(NONE, wr(i, dst, size, "r"));
                        subFlags(i, size, sub == 2);
                    }
                    T = F("%s.%c #$%X,%s", names[sub], SZ_CH[size], imm, dt.c_str()); decoded = true;
                }
            }
        } else if (hi == 1 || hi == 2 || hi == 3) {                  // MOVE / MOVEA
            const int size = hi == 1 ? 0 : hi == 3 ? 1 : 2;
            const int dreg = int((op >> 9) & 7), dmode = int((op >> 6) & 7);
            if (mode == 1 && size == 0) throw Bad{"move.b an"};
            auto [src, st] = ea(i, mode, reg, size, "s");
            const std::string r = rd(i, src, size);
            A(NONE, F("%s r = %s;", SZ_T[size], r.c_str()));
            if (dmode == 1) {
                if (size == 0) throw Bad{"movea.b"};
                A(NONE, F("c.a[%d] = %s;", dreg, size == 2 ? "r" : "(u32)(s32)(s16)r"));
                T = F("movea.%c %s,a%d", SZ_CH[size], st.c_str(), dreg);
            } else {
                if (!alterable(dmode, dreg)) throw Bad{"move dst"};
                auto [dst, dt] = ea(i, dmode, dreg, size, "d");
                A(NONE, wr(i, dst, size, "r")); logicFlags(i, size);
                T = F("move.%c %s,%s", SZ_CH[size], st.c_str(), dt.c_str());
            }
            decoded = true;
        } else if (hi == 4) {
            T = group4(i, op, mode, reg); decoded = true;
        } else if (hi == 5) {
            const int size = int((op >> 6) & 3), cond = int((op >> 8) & 15);
            if (size == 3) {
                if (mode == 1) {                                      // DBcc
                    const uint32_t t = uint32_t(int64_t(p) + sw(p)); p += 2;
                    i.kind = Kind::Cond; i.target = t; i.uses = ALL; i.cyc = 10;
                    A(NONE, "int taken = 0;");
                    A(NONE, F("if (!%s) { u16 t = (u16)(c.d[%d] - 1); c.d[%d] = (c.d[%d] & 0xFFFF0000u) | t; taken = t != 0xFFFF; }", CC_EXPR[cond], reg, reg, reg));
                    T = F("db%s d%d,$%X", cond != 1 ? CC_NAME[cond] : "ra", reg, t);
                } else {                                              // Scc
                    if (!alterable(mode, reg)) throw Bad{"scc"};
                    auto [dst, dt] = ea(i, mode, reg, 0, "");
                    A(NONE, wr(i, dst, 0, F("(%s ? 0xFF : 0x00)", CC_EXPR[cond])));
                    i.uses = CC_USE[cond];
                    T = F("s%s %s", CC_NAME[cond], dt.c_str());
                }
            } else {                                                  // ADDQ / SUBQ
                const int q = int((op >> 9) & 7) ? int((op >> 9) & 7) : 8;
                const int sub = int((op >> 8) & 1);
                if (mode == 1) {
                    if (size == 0) throw Bad{"addq.b an"};
                    A(NONE, F("c.a[%d] %s= %d;", reg, sub ? "-" : "+", q)); i.cyc = 8;
                    T = F("%s.%c #%d,a%d", sub ? "subq" : "addq", SZ_CH[size], q, reg);
                } else {
                    if (!alterable(mode, reg)) throw Bad{"addq"};
                    auto [dst, dt] = ea(i, mode, reg, size, "");
                    const char* t = SZ_T[size];
                    const std::string r = rd(i, dst, size);
                    A(NONE, F("%s s = %d, d = %s;", t, q, r.c_str()));
                    A(NONE, F("%s r = d %s s;", t, sub ? "-" : "+"));
                    A(NONE, wr(i, dst, size, "r"));
                    if (sub) subFlags(i, size); else addFlags(i, size);
                    T = F("%s.%c #%d,%s", sub ? "subq" : "addq", SZ_CH[size], q, dt.c_str());
                }
            }
            decoded = true;
        } else if (hi == 6) {                                         // Bcc / BRA / BSR
            const int cond = int((op >> 8) & 15);
            const uint32_t d = op & 0xFF;
            uint32_t t;
            if (d == 0) { t = uint32_t(int64_t(p) + sw(p)); p += 2; }
            else if (d == 0xFF) throw Bad{"bcc.l"};
            else t = uint32_t(int64_t(pc) + 2 + ((d & 0x80) ? int(d) - 256 : int(d)));
            if (t & 1) throw Bad{"odd branch"};
            i.target = t; i.cyc = 10;
            if (cond == 0) { i.kind = Kind::Jump; T = F("bra $%X", t); }
            else if (cond == 1) {
                i.kind = Kind::Call; T = F("bsr $%X", t); i.cyc = 18;
                A(NONE, F("push32(c, 0x%Xu);", p));
            } else {
                i.kind = Kind::Cond; i.uses = ALL;
                A(NONE, F("int taken = %s;", CC_EXPR[cond]));
                T = F("b%s $%X", CC_NAME[cond], t);
            }
            decoded = true;
        } else if (hi == 7) {
            if (op & 0x100) throw Bad{"moveq"};
            int v = int(op & 0xFF); if (v & 0x80) v -= 256;
            A(NONE, F("c.d[%u] = 0x%Xu;", (op >> 9) & 7, uint32_t(v)));
            A(N, F("c.N = %d;", v < 0 ? 1 : 0)); A(Z, F("c.Z = %d;", v == 0 ? 1 : 0));
            A(V, "c.V = 0;"); A(C, "c.C = 0;"); i.sets = N | Z | V | C;
            T = F("moveq #%d,d%u", v, (op >> 9) & 7); decoded = true;
        } else if (hi == 8 || hi == 9 || hi == 0xB || hi == 0xC || hi == 0xD) {
            T = arith(i, op, hi, mode, reg); decoded = true;
        } else if (hi == 0xE) {
            const int size = int((op >> 6) & 3), left = int((op >> 8) & 1);
            static const char* const names[4] = {"as", "ls", "rox", "ro"};
            int ty;
            if (size == 3) {                                          // memory, one bit
                ty = int((op >> 9) & 3);
                if ((op >> 11) & 1) throw Bad{"bitfield"};
                if (!alterable(mode, reg, true, true)) throw Bad{"shift ea"};
                auto [dst, dt] = ea(i, mode, reg, 1, "");
                const std::string r = rd(i, dst, 1);
                A(NONE, F("u16 r = (u16)shift(c, %d, %s, %s, 1, 16);", ty, left ? "1" : "0", r.c_str()));
                A(NONE, wr(i, dst, 1, "r"));
                T = F("%s%s.w %s", names[ty], left ? "l" : "r", dt.c_str());
            } else {
                ty = int((op >> 3) & 3);
                const int cr = int((op >> 9) & 7);
                const int bits = SZ_BYTES[size] * 8;
                std::string cnt, ct;
                if ((op >> 5) & 1) {
                    cnt = F("(c.d[%d] & 63)", cr); ct = F("d%d", cr);
                    A(NONE, F("c.clock += 2 * %s;", cnt.c_str())); i.dyn = true;
                } else {
                    cnt = F("%du", cr ? cr : 8); ct = F("#%d", cr ? cr : 8); i.cyc += 2 * (cr ? cr : 8);
                }
                const std::string r = rd(i, Op{'d', uint32_t(reg), ""}, size);
                A(NONE, F("%s r = (%s)shift(c, %d, %s, %s, %s, %d);", SZ_T[size], SZ_T[size], ty, left ? "1" : "0", r.c_str(), cnt.c_str(), bits));
                A(NONE, wr(i, Op{'d', uint32_t(reg), ""}, size, "r"));
                i.cyc += size < 2 ? 2 : 4;
                T = F("%s%s.%c %s,d%d", names[ty], left ? "l" : "r", SZ_CH[size], ct.c_str(), reg);
            }
            // the helper always writes N, Z, V, C; X only when the count is not zero: X counts as read too
            i.sets = N | Z | V | C | (ty != 3 ? X : 0);
            i.uses = ty != 3 ? X : 0;
            decoded = true;
        } else {
            throw Bad{"line A/F"};
        }

        if (!decoded) throw Bad{"not decoded"};
        i.size = p - pc;
        i.text = T;
        i.cyc += 4 * (int(i.size / 2) - 1);
        return i;
    }

    std::string bitop(Ins& i, int ty, int mode, int reg, const std::string& bitexpr, const std::string& bittext) {
        static const char* const name[4] = {"btst", "bchg", "bclr", "bset"};
        std::string dt;
        if (mode == 1) throw Bad{"bit op on an"};
        if (mode == 0) {
            static const char* const ops[4] = {"", "^= m", "&= ~m", "|= m"};
            i.code.push_back({NONE, F("u32 m = 1u << (%s & 31);", bitexpr.c_str())});
            i.code.push_back({Z, F("c.Z = (c.d[%d] & m) == 0;", reg)});
            if (ty) i.code.push_back({NONE, F("c.d[%d] %s;", reg, ops[ty])});
            dt = F("d%d", reg); i.cyc += 2;
        } else {
            static const char* const vals[4] = {"", "d ^ m", "d & ~m", "d | m"};
            if (ty && !alterable(mode, reg)) throw Bad{"bit op ea"};
            if (!ty && mode == 7 && reg == 4 && startsWith(bittext, "#")) throw Bad{"btst #,#"};
            auto r = ea(i, mode, reg, 0, "");
            dt = r.second;
            const std::string v = rd(i, r.first, 0);
            i.code.push_back({NONE, F("u8 m = (u8)(1u << (%s & 7)), d = %s;", bitexpr.c_str(), v.c_str())});
            i.code.push_back({Z, "c.Z = (d & m) == 0;"});
            if (ty) i.code.push_back({NONE, wr(i, r.first, 0, vals[ty])});
        }
        i.sets = Z;
        return F("%s %s,%s", name[ty], bittext.c_str(), dt.c_str());
    }

    std::string group4(Ins& i, uint32_t op, int mode, int reg) {
        auto A = [&](int fm, std::string t) { i.code.push_back({fm, std::move(t)}); };
        if (op == 0x4E70) return "reset";
        if (op == 0x4E71) return "nop";
        if (op == 0x4E72) {
            const uint32_t v = w(p); p += 2;
            A(NONE, F("setSR(c, 0x%Xu); c.stopped = 1;", v)); exitPc(i, F("0x%Xu", p));
            i.kind = Kind::Dyn; i.sets = ALL;
            return F("stop #$%X", v);
        }
        if (op == 0x4E73) {
            A(NONE, "{ u16 sr = pop16(c); c.pc = pop32(c); setSR(c, sr); }"); i.kind = Kind::Ret; i.sets = ALL; i.cyc = 20;
            return "rte";
        }
        if (op == 0x4E75) { A(NONE, "c.pc = pop32(c);"); i.kind = Kind::Ret; i.cyc = 16; return "rts"; }
        if (op == 0x4E76) {
            A(NONE, F("if (c.V) { exception(c, 7, 0x%Xu); c.icount = ICOUNT; c.clock += CYCLES; return; }", p)); i.uses = ALL;
            return "trapv";
        }
        if (op == 0x4E77) {
            A(NONE, "{ u16 cc = pop16(c); c.pc = pop32(c); setCCR(c, cc); }"); i.kind = Kind::Ret; i.sets = ALL; i.cyc = 20;
            return "rtr";
        }
        if ((op & 0xFFF0) == 0x4E40) {
            A(NONE, F("exception(c, %u, 0x%Xu);", 32 + (op & 15), p)); i.kind = Kind::Dyn; i.uses = ALL;
            return F("trap #%u", op & 15);
        }
        if ((op & 0xFFF8) == 0x4E50) {
            const int d = sw(p); p += 2;
            A(NONE, F("push32(c, c.a[%d]); c.a[%d] = c.a[7]; c.a[7] += %d;", reg, reg, d)); i.cyc = 12;
            return F("link a%d,#%d", reg, d);
        }
        if ((op & 0xFFF8) == 0x4E58) {
            A(NONE, F("c.a[7] = c.a[%d]; c.a[%d] = pop32(c);", reg, reg)); i.cyc = 12;
            return F("unlk a%d", reg);
        }
        if ((op & 0xFFF0) == 0x4E60) {
            // one stack: the user stack pointer is kept apart and never used
            if (op & 8) { A(NONE, F("c.a[%d] = c.a[7];", reg)); return F("move usp,a%d", reg); }
            return F("move a%d,usp", reg);
        }
        if ((op & 0xFFC0) == 0x4E80 || (op & 0xFFC0) == 0x4EC0) {     // JSR / JMP
            const bool call = (op & 0xFFC0) == 0x4E80;
            if (!control(mode, reg)) throw Bad{"jmp ea"};
            int64_t stat = -1;
            std::string dt;
            Op dst{'?', 0, ""};
            if (mode == 7 && reg == 0) { stat = uint32_t(sw(p)); p += 2; dt = F("($%X).w", uint32_t(stat)); }
            else if (mode == 7 && reg == 1) { stat = l(p); p += 4; dt = F("$%X", uint32_t(stat)); }
            else if (mode == 7 && reg == 2) { stat = uint32_t(int64_t(p) + sw(p)); p += 2; dt = F("$%X(pc)", uint32_t(stat)); }
            else { auto r = ea(i, mode, reg, 2, ""); dst = r.first; dt = r.second; }
            if (call) A(NONE, F("push32(c, 0x%Xu);", p));
            i.cyc = call ? 16 : 8;
            if (stat >= 0) { i.kind = call ? Kind::Call : Kind::Jump; i.target = stat; }
            else { exitPc(i, opText(dst)); i.kind = call ? Kind::DynCall : Kind::Dyn; }
            return F("%s %s", call ? "jsr" : "jmp", dt.c_str());
        }
        if (op == 0x4AFC) throw Bad{"illegal"};
        if ((op & 0xFFC0) == 0x4AC0) {                                 // TAS
            if (!alterable(mode, reg)) throw Bad{"tas"};
            auto [dst, dt] = ea(i, mode, reg, 0, "");
            const std::string r = rd(i, dst, 0);
            A(NONE, F("u8 r = %s;", r.c_str())); A(NONE, wr(i, dst, 0, "r | 0x80")); logicFlags(i, 0);
            return F("tas %s", dt.c_str());
        }
        if ((op & 0xFF00) == 0x4A00) {                                 // TST
            const int size = int((op >> 6) & 3);
            if (mode == 1 || (mode == 7 && reg > 1)) throw Bad{"tst ea"};
            auto [src, st] = ea(i, mode, reg, size, "");
            const std::string r = rd(i, src, size);
            A(NONE, F("%s r = %s;", SZ_T[size], r.c_str())); logicFlags(i, size);
            return F("tst.%c %s", SZ_CH[size], st.c_str());
        }
        if ((op & 0xFFC0) == 0x40C0) {                                 // MOVE SR,ea
            if (!alterable(mode, reg)) throw Bad{"move sr"};
            auto [dst, dt] = ea(i, mode, reg, 1, "");
            A(NONE, wr(i, dst, 1, "getSR(c)")); i.uses = ALL;
            return F("move sr,%s", dt.c_str());
        }
        if ((op & 0xFFC0) == 0x44C0 || (op & 0xFFC0) == 0x46C0) {      // MOVE ea,CCR / SR
            if (mode == 1) throw Bad{"move to sr"};
            auto [src, st] = ea(i, mode, reg, 1, "");
            const std::string r = rd(i, src, 1);
            if ((op & 0xFFC0) == 0x44C0) {
                A(NONE, F("setCCR(c, %s);", r.c_str())); i.sets = ALL; i.cyc = 12;
                return F("move %s,ccr", st.c_str());
            }
            A(NONE, F("setSR(c, %s);", r.c_str())); i.sets = ALL; i.kind = Kind::Sr; i.cyc = 12;
            return F("move %s,sr", st.c_str());
        }
        if (((op & 0xFF00) == 0x4000 || (op & 0xFF00) == 0x4200 || (op & 0xFF00) == 0x4400 || (op & 0xFF00) == 0x4600) && ((op >> 6) & 3) != 3) {
            const int size = int((op >> 6) & 3);
            if (!alterable(mode, reg)) throw Bad{"ea"};
            auto [dst, dt] = ea(i, mode, reg, size, "");
            const char* t = SZ_T[size];
            const int k = int((op >> 9) & 3);
            if (k == 1) {                                              // CLR
                A(NONE, wr(i, dst, size, "0"));
                A(N, "c.N = 0;"); A(Z, "c.Z = 1;"); A(V, "c.V = 0;"); A(C, "c.C = 0;"); i.sets = N | Z | V | C;
                return F("clr.%c %s", SZ_CH[size], dt.c_str());
            }
            const std::string r = rd(i, dst, size);
            A(NONE, F("%s d = %s;", t, r.c_str()));
            if (k == 3) {                                              // NOT
                A(NONE, F("%s r = ~d;", t)); A(NONE, wr(i, dst, size, "r")); logicFlags(i, size);
                return F("not.%c %s", SZ_CH[size], dt.c_str());
            }
            if (k == 2) {                                              // NEG
                A(NONE, F("%s s = d; d = 0; %s r = d - s;", t, t)); A(NONE, wr(i, dst, size, "r")); subFlags(i, size);
                return F("neg.%c %s", SZ_CH[size], dt.c_str());
            }
            // NEGX
            A(NONE, F("%s s = d; d = 0; %s r = d - s - c.X;", t, t)); A(NONE, wr(i, dst, size, "r"));
            A(N, F("c.N = (r & %s) != 0;", SZ_MSB[size])); A(Z, "if (r) c.Z = 0;");
            A(V, F("c.V = (((s ^ d) & (r ^ d)) & %s) != 0;", SZ_MSB[size]));
            A(C | X, F("c.C = (((s & ~d) | (r & ~d) | (s & r)) & %s) != 0;", SZ_MSB[size])); A(X, "c.X = c.C;");
            i.sets = N | V | C | X; i.uses = X | Z;
            return F("negx.%c %s", SZ_CH[size], dt.c_str());
        }
        if ((op & 0xFFC0) == 0x4800) {                                 // NBCD
            if (!alterable(mode, reg)) throw Bad{"nbcd"};
            auto [dst, dt] = ea(i, mode, reg, 0, "");
            const std::string r = rd(i, dst, 0);
            A(NONE, F("u8 r = sbcd(c, %s, 0);", r.c_str())); A(NONE, wr(i, dst, 0, "r"));
            i.sets = N | V | C | X; i.uses = X | Z;
            return F("nbcd %s", dt.c_str());
        }
        if ((op & 0xFFF8) == 0x4840) {                                 // SWAP
            A(NONE, F("u32 r = (c.d[%d] >> 16) | (c.d[%d] << 16); c.d[%d] = r;", reg, reg, reg)); logicFlags(i, 2);
            return F("swap d%d", reg);
        }
        if ((op & 0xFFC0) == 0x4840) {                                 // PEA
            if (!control(mode, reg)) throw Bad{"pea"};
            auto [dst, dt] = ea(i, mode, reg, 2, "");
            A(NONE, F("push32(c, %s);", opText(dst).c_str())); i.cyc = 12;
            return F("pea %s", dt.c_str());
        }
        if ((op & 0xFFB8) == 0x4880) {                                 // EXT
            if (op & 0x40) {
                A(NONE, F("u32 r = (u32)(s32)(s16)c.d[%d]; c.d[%d] = r;", reg, reg)); logicFlags(i, 2);
                return F("ext.l d%d", reg);
            }
            A(NONE, F("u16 r = (u16)(s16)(s8)c.d[%d]; c.d[%d] = (c.d[%d] & 0xFFFF0000u) | r;", reg, reg, reg)); logicFlags(i, 1);
            return F("ext.w d%d", reg);
        }
        if ((op & 0xFB80) == 0x4880) {                                 // MOVEM
            const bool tomem = !(op & 0x400);
            const int size = (op & 0x40) ? 2 : 1;
            const uint32_t mask = w(p); p += 2;
            const int n = SZ_BYTES[size];
            auto name = [](int k) { return k < 8 ? F("d%d", k) : F("a%d", k - 8); };
            auto regx = [](int k) { return k < 8 ? F("c.d[%d]", k) : F("c.a[%d]", k - 8); };
            std::vector<int> regs;
            std::string dt;
            if (tomem) {
                if (mode == 4) {
                    for (int b = 0; b < 16; ++b) if (mask & (1u << b)) regs.push_back(15 - b);      // a7 first ... d0 last
                    A(NONE, F("u32 ea = c.a[%d];", reg));
                    for (int k : regs) A(NONE, F("ea -= %d; wr%d(c, ea, (%s)%s);", n, n * 8, SZ_T[size], regx(k).c_str()));
                    A(NONE, F("c.a[%d] = ea;", reg)); dt = F("-(a%d)", reg);
                } else {
                    if (!control(mode, reg) || (mode == 7 && reg > 1)) throw Bad{"movem ea"};
                    auto r = ea(i, mode, reg, size, "");
                    dt = r.second;
                    for (int b = 0; b < 16; ++b) if (mask & (1u << b)) regs.push_back(b);
                    for (size_t j = 0; j < regs.size(); ++j)
                        A(NONE, F("wr%d(c, %s + %d, (%s)%s);", n * 8, opText(r.first).c_str(), int(j) * n, SZ_T[size], regx(regs[j]).c_str()));
                }
                i.cyc = 8 + int(regs.size()) * (size == 1 ? 4 : 8);
                std::vector<int> sorted = regs; std::sort(sorted.begin(), sorted.end());
                std::string list;
                for (size_t j = 0; j < sorted.size(); ++j) { if (j) list += "/"; list += name(sorted[j]); }
                return F("movem.%c %s,%s", SZ_CH[size], list.c_str(), dt.c_str());
            }
            for (int b = 0; b < 16; ++b) if (mask & (1u << b)) regs.push_back(b);
            std::string base;
            if (mode == 3) { A(NONE, F("u32 ea = c.a[%d];", reg)); base = "ea"; dt = F("(a%d)+", reg); }
            else {
                if (!control(mode, reg)) throw Bad{"movem ea"};
                auto r = ea(i, mode, reg, size, ""); dt = r.second; base = opText(r.first);
            }
            for (size_t j = 0; j < regs.size(); ++j) {
                const std::string v = size == 2 ? F("rd32(c, %s + %d)", base.c_str(), int(j) * n) : F("(u32)(s32)(s16)rd16(c, %s + %d)", base.c_str(), int(j) * n);
                A(NONE, F("%s = %s;", regx(regs[j]).c_str(), v.c_str()));
            }
            if (mode == 3) A(NONE, F("c.a[%d] = ea + %d;", reg, int(regs.size()) * n));
            i.cyc = 12 + int(regs.size()) * (size == 1 ? 4 : 8);
            std::string list;
            for (size_t j = 0; j < regs.size(); ++j) { if (j) list += "/"; list += name(regs[j]); }
            return F("movem.%c %s,%s", SZ_CH[size], dt.c_str(), list.c_str());
        }
        if ((op & 0xF1C0) == 0x41C0) {                                 // LEA
            if (!control(mode, reg)) throw Bad{"lea"};
            auto [dst, dt] = ea(i, mode, reg, 2, "");
            A(NONE, F("c.a[%u] = %s;", (op >> 9) & 7, opText(dst).c_str()));
            return F("lea %s,a%u", dt.c_str(), (op >> 9) & 7);
        }
        if ((op & 0xF1C0) == 0x4180) {                                 // CHK
            if (mode == 1) throw Bad{"chk"};
            auto [src, st] = ea(i, mode, reg, 1, "");
            const int dn = int((op >> 9) & 7);
            const std::string r = rd(i, src, 1);
            A(NONE, F("s16 lim = (s16)%s, v = (s16)c.d[%d];", r.c_str(), dn));
            A(NONE, F("if (v < 0 || v > lim) { c.N = v < 0; exception(c, 6, 0x%Xu); c.icount = ICOUNT; c.clock += CYCLES; return; }", p));
            i.uses = ALL; i.cyc = 10;
            return F("chk %s,d%d", st.c_str(), dn);
        }
        throw Bad{"group 4"};
    }

    std::string arith(Ins& i, uint32_t op, uint32_t hi, int mode, int reg) {
        auto A = [&](int fm, std::string t) { i.code.push_back({fm, std::move(t)}); };
        const int dn = int((op >> 9) & 7), opm = int((op >> 6) & 7);
        const char* base = hi == 8 ? "or" : hi == 9 ? "sub" : hi == 0xB ? "cmp" : hi == 0xC ? "and" : "add";
        if ((hi == 8 || hi == 0xC) && (opm == 3 || opm == 7)) {          // DIVU DIVS MULU MULS
            if (mode == 1) throw Bad{"mul/div ea"};
            auto [src, st] = ea(i, mode, reg, 1, "");
            const bool sgn = opm == 7;
            if (hi == 0xC) {
                const std::string r = rd(i, src, 1);
                if (sgn) A(NONE, F("u32 r = (u32)((s32)(s16)%s * (s32)(s16)c.d[%d]); c.d[%d] = r;", r.c_str(), dn, dn));
                else A(NONE, F("u32 r = (u32)%s * (u32)(u16)c.d[%d]; c.d[%d] = r;", r.c_str(), dn, dn));
                logicFlags(i, 2); i.cyc += 50;
                return F("%s.w %s,d%d", sgn ? "muls" : "mulu", st.c_str(), dn);
            }
            const std::string r = rd(i, src, 1);
            A(NONE, F("if (!%s(c, &c.d[%d], %s)) { exception(c, 5, 0x%Xu); c.icount = ICOUNT; c.clock += CYCLES; return; }", sgn ? "divs" : "divu", dn, r.c_str(), p));
            i.sets = N | Z | V | C; i.cyc += 130; i.uses = ALL;
            return F("%s.w %s,d%d", sgn ? "divs" : "divu", st.c_str(), dn);
        }
        if ((hi == 9 || hi == 0xB || hi == 0xD) && (opm == 3 || opm == 7)) {   // ADDA SUBA CMPA
            const int size = opm == 3 ? 1 : 2;
            auto [src, st] = ea(i, mode, reg, size, "");
            std::string v = rd(i, src, size);
            if (size == 1) v = "(u32)(s32)(s16)" + v;
            if (hi == 0xB) {
                A(NONE, F("u32 s = %s, d = c.a[%d], r = d - s;", v.c_str(), dn)); subFlags(i, 2, false); i.cyc += 2;
                return F("cmpa.%c %s,a%d", SZ_CH[size], st.c_str(), dn);
            }
            A(NONE, F("c.a[%d] %s= %s;", dn, hi == 0xD ? "+" : "-", v.c_str())); i.cyc += 4;
            return F("%sa.%c %s,a%d", base, SZ_CH[size], st.c_str(), dn);
        }
        const int size = opm & 3;
        const char* t = SZ_T[size];
        const char* o = hi == 8 ? "|" : hi == 9 ? "-" : hi == 0xC ? "&" : "+";
        if (opm < 3) {                                                // <ea>,Dn
            if (mode == 1 && (size == 0 || hi == 8 || hi == 0xC)) throw Bad{"an source"};
            auto [src, st] = ea(i, mode, reg, size, "");
            const std::string r = rd(i, src, size);
            A(NONE, F("%s s = %s, d = (%s)c.d[%d];", t, r.c_str(), t, dn));
            if (hi == 0xB) { A(NONE, F("%s r = d - s;", t)); subFlags(i, size, false); }
            else {
                A(NONE, F("%s r = d %s s;", t, o)); A(NONE, wr(i, Op{'d', uint32_t(dn), ""}, size, "r"));
                if (hi == 9) subFlags(i, size);
                else if (hi == 0xD) addFlags(i, size);
                else logicFlags(i, size);
            }
            if (size == 2) i.cyc += 4;
            return F("%s.%c %s,d%d", base, SZ_CH[size], st.c_str(), dn);
        }
        // Dn,<ea> and the special forms
        if (hi == 0xB) {
            if (mode == 1) {                                          // CMPM
                const int inc = SZ_BYTES[size];
                const int iy = (reg == 7 && size == 0) ? 2 : inc, ix = (dn == 7 && size == 0) ? 2 : inc;
                A(NONE, F("%s s = rd%d(c, c.a[%d]); c.a[%d] += %d;", t, inc * 8, reg, reg, iy));
                A(NONE, F("%s d = rd%d(c, c.a[%d]); c.a[%d] += %d;", t, inc * 8, dn, dn, ix));
                A(NONE, F("%s r = d - s;", t)); subFlags(i, size, false); i.cyc += size < 2 ? 8 : 16;
                return F("cmpm.%c (a%d)+,(a%d)+", SZ_CH[size], reg, dn);
            }
            if (!alterable(mode, reg)) throw Bad{"eor ea"};
            auto [dst, dt] = ea(i, mode, reg, size, "");
            const std::string r = rd(i, dst, size);
            A(NONE, F("%s r = %s ^ (%s)c.d[%d];", t, r.c_str(), t, dn)); A(NONE, wr(i, dst, size, "r")); logicFlags(i, size);
            return F("eor.%c d%d,%s", SZ_CH[size], dn, dt.c_str());
        }
        if (mode == 0 || mode == 1) {
            if (hi == 9 || hi == 0xD) {                               // ADDX / SUBX
                const bool sub = hi == 9;
                if (mode == 0) A(NONE, F("%s s = (%s)c.d[%d], d = (%s)c.d[%d];", t, t, reg, t, dn));
                else {
                    const int inc = SZ_BYTES[size];
                    const int iy = (reg == 7 && size == 0) ? 2 : inc, ix = (dn == 7 && size == 0) ? 2 : inc;
                    A(NONE, F("c.a[%d] -= %d; %s s = rd%d(c, c.a[%d]);", reg, iy, t, inc * 8, reg));
                    A(NONE, F("c.a[%d] -= %d; %s d = rd%d(c, c.a[%d]);", dn, ix, t, inc * 8, dn));
                    i.cyc += size < 2 ? 12 : 24;
                }
                A(NONE, F("%s r = d %s s %s c.X;", t, sub ? "-" : "+", sub ? "-" : "+"));
                if (mode == 0) A(NONE, wr(i, Op{'d', uint32_t(dn), ""}, size, "r"));
                else A(NONE, F("wr%d(c, c.a[%d], r);", SZ_BYTES[size] * 8, dn));
                A(N, F("c.N = (r & %s) != 0;", SZ_MSB[size])); A(Z, "if (r) c.Z = 0;");
                if (sub) {
                    A(V, F("c.V = (((s ^ d) & (r ^ d)) & %s) != 0;", SZ_MSB[size]));
                    A(C | X, F("c.C = (((s & ~d) | (r & ~d) | (s & r)) & %s) != 0;", SZ_MSB[size]));
                } else {
                    A(V, F("c.V = (((s ^ r) & (d ^ r)) & %s) != 0;", SZ_MSB[size]));
                    A(C | X, F("c.C = (((s & d) | (~r & (s | d))) & %s) != 0;", SZ_MSB[size]));
                }
                A(X, "c.X = c.C;");
                i.sets = N | V | C | X; i.uses = X | Z;
                return F("%sx.%c %s", base, SZ_CH[size], (mode == 0 ? F("d%d,d%d", reg, dn) : F("-(a%d),-(a%d)", reg, dn)).c_str());
            }
            if (opm == 4) {                                           // ABCD / SBCD
                const char* fn = hi == 0xC ? "abcd" : "sbcd";
                if (mode == 0) {
                    A(NONE, F("u8 r = %s(c, (u8)c.d[%d], (u8)c.d[%d]);", fn, reg, dn)); A(NONE, wr(i, Op{'d', uint32_t(dn), ""}, 0, "r"));
                } else {
                    const int iy = reg == 7 ? 2 : 1, ix = dn == 7 ? 2 : 1;
                    A(NONE, F("c.a[%d] -= %d; u8 s = rd8(c, c.a[%d]); c.a[%d] -= %d; u8 d = rd8(c, c.a[%d]);", reg, iy, reg, dn, ix, dn));
                    A(NONE, F("wr8(c, c.a[%d], %s(c, s, d));", dn, fn));
                }
                i.sets = N | V | C | X; i.uses = X | Z;
                return F("%s %s", fn, (mode == 0 ? F("d%d,d%d", reg, dn) : F("-(a%d),-(a%d)", reg, dn)).c_str());
            }
            if (hi == 0xC) {                                          // EXG
                std::string a, b;
                if (opm == 5 && mode == 0) { a = F("c.d[%d]", dn); b = F("c.d[%d]", reg); }
                else if (opm == 5 && mode == 1) { a = F("c.a[%d]", dn); b = F("c.a[%d]", reg); }
                else if (opm == 6 && mode == 1) { a = F("c.d[%d]", dn); b = F("c.a[%d]", reg); }
                else throw Bad{"exg"};
                A(NONE, F("{ u32 t = %s; %s = %s; %s = t; }", a.c_str(), a.c_str(), b.c_str(), b.c_str())); i.cyc = 6;
                return F("exg %c%c,%c%c", a[2], a[4], b[2], b[4]);
            }
            throw Bad{"ea"};
        }
        if (!alterable(mode, reg, true, true)) throw Bad{"ea"};
        auto [dst, dt] = ea(i, mode, reg, size, "");
        const std::string r = rd(i, dst, size);
        A(NONE, F("%s s = (%s)c.d[%d], d = %s;", t, t, dn, r.c_str()));
        A(NONE, F("%s r = d %s s;", t, o)); A(NONE, wr(i, dst, size, "r"));
        if (hi == 9) subFlags(i, size);
        else if (hi == 0xD) addFlags(i, size);
        else logicFlags(i, size);
        return F("%s.%c d%d,%s", base, SZ_CH[size], dn, dt.c_str());
    }
};

using Insns = std::map<uint32_t, Ins>;

void discover(Decoder& D, const std::vector<uint32_t>& entries, uint32_t lo, uint32_t hi, const std::set<uint32_t>& extraLeaders,
              Insns& insns, std::set<uint32_t>& leaders) {
    for (uint32_t e : entries) leaders.insert(e);
    for (uint32_t e : extraLeaders) leaders.insert(e);
    std::vector<uint32_t> work(leaders.begin(), leaders.end());
    std::set<uint32_t> seen;
    while (!work.empty()) {
        uint32_t pc = work.back(); work.pop_back();
        while (true) {
            if (seen.count(pc) || pc < lo || pc >= hi) break;
            seen.insert(pc);
            Ins i;
            try { i = D.one(pc); } catch (const Bad&) { break; }
            const uint32_t nxt = pc + i.size;
            const Kind k = i.kind;
            const int64_t tg = i.target;
            const bool trapOrStop = startsWith(i.text, "trap") || startsWith(i.text, "stop");
            insns[pc] = std::move(i);
            if (k == Kind::Cond) {
                if (tg >= lo && tg < hi && !leaders.count(uint32_t(tg))) { leaders.insert(uint32_t(tg)); work.push_back(uint32_t(tg)); }
                else if (tg >= lo && tg < hi) work.push_back(uint32_t(tg));
            } else if (k == Kind::Jump || k == Kind::Call) {
                if (tg >= lo && tg < hi) { leaders.insert(uint32_t(tg)); work.push_back(uint32_t(tg)); }
                if (k == Kind::Call) leaders.insert(nxt);
                else break;
            } else if (k == Kind::DynCall) leaders.insert(nxt);
            else if (k == Kind::Dyn || k == Kind::Ret) {
                if (trapOrStop) { leaders.insert(nxt); work.push_back(nxt); }
                break;
            } else if (k == Kind::Sr) leaders.insert(nxt);
            pc = nxt;
        }
    }
}

// code that nothing reaches statically: every gap of the code area that decodes is followed as well
int sweep(Decoder& D, Insns& insns, std::set<uint32_t>& leaders, uint32_t lo, uint32_t hi) {
    uint32_t a = lo; int added = 0;
    while (a < hi) {
        if (auto it = insns.find(a); it != insns.end()) { a += it->second.size; continue; }
        try {
            if (D.w(a) == 0) { a += 2; continue; }
            D.one(a);
        } catch (const Bad&) { a += 2; continue; }
        Insns ins2; std::set<uint32_t> lead2;
        discover(D, {a}, lo, hi, {}, ins2, lead2);
        for (auto& kv : ins2) if (!insns.count(kv.first)) insns.emplace(kv.first, std::move(kv.second));
        leaders.insert(lead2.begin(), lead2.end()); ++added;
        auto it = insns.find(a);
        a += it != insns.end() ? it->second.size : 2;
    }
    return added;
}

// computed jumps "move.w table(pc,dn.w),dm / jmp base(pc,dm.w)": the table holds 16-bit offsets from base
int jumpTables(Decoder& D, Insns& insns, std::set<uint32_t>& leaders, uint32_t lo, uint32_t hi) {
    std::vector<uint32_t> order;
    for (auto& kv : insns) order.push_back(kv.first);
    std::vector<uint32_t> fresh;
    for (size_t n = 0; n < order.size(); ++n) {
        const Ins& i = insns.at(order[n]);
        if (!(startsWith(i.text, "jmp") && i.pcidx >= 0) || n == 0) continue;
        const Ins& p = insns.at(order[n - 1]);
        if (!(startsWith(p.text, "move.w") && p.pcidx >= 0 && p.addr + p.size == order[n])) continue;
        int64_t t = p.pcidx; const int64_t base = i.pcidx;
        const int64_t end = t < base ? base : t + 512;
        while (t < end && t + 2 <= hi) {
            int off;
            try { off = D.sw(uint32_t(t)); } catch (const Bad&) { break; }
            const int64_t tgt = base + off;
            if ((tgt & 1) || !(tgt >= lo && tgt < hi)) break;
            if (!leaders.count(uint32_t(tgt))) fresh.push_back(uint32_t(tgt));
            leaders.insert(uint32_t(tgt)); t += 2;
        }
    }
    for (uint32_t tgt : fresh) {
        Insns ins2; std::set<uint32_t> lead2;
        discover(D, {tgt}, lo, hi, {}, ins2, lead2);
        for (auto& kv : ins2) if (!insns.count(kv.first)) insns.emplace(kv.first, std::move(kv.second));
        leaders.insert(lead2.begin(), lead2.end());
    }
    return int(fresh.size());
}

struct Block { uint32_t leader; std::vector<const Ins*> body; char end; uint32_t endAddr; };   // end: 'f' fall, 'b' bad, 0 none

std::vector<Block> buildBlocks(const Insns& insns, const std::set<uint32_t>& leaders, int maxBlock, std::set<uint32_t>& extra) {
    std::vector<Block> blocks;
    std::vector<uint32_t> todo;
    for (uint32_t l : leaders) if (insns.count(l)) todo.push_back(l);
    std::set<uint32_t> done;
    while (!todo.empty()) {
        std::vector<uint32_t> fresh;
        for (uint32_t l : todo) {
            if (done.count(l)) continue;
            done.insert(l);
            uint32_t pc = l; Block b{l, {}, 0, 0};
            while (true) {
                auto it = insns.find(pc);
                if (it == insns.end()) { b.end = 'b'; b.endAddr = pc; blocks.push_back(std::move(b)); break; }
                const Ins& i = it->second;
                b.body.push_back(&i);
                const uint32_t nxt = pc + i.size;
                if (i.kind == Kind::Jump || i.kind == Kind::Call || i.kind == Kind::Dyn || i.kind == Kind::DynCall || i.kind == Kind::Ret) {
                    blocks.push_back(std::move(b)); break;
                }
                if (i.kind == Kind::Sr || leaders.count(nxt) || extra.count(nxt) || int(b.body.size()) >= maxBlock) {
                    if (!leaders.count(nxt) && !extra.count(nxt)) { extra.insert(nxt); fresh.push_back(nxt); }
                    b.end = 'f'; b.endAddr = nxt; blocks.push_back(std::move(b)); break;
                }
                pc = nxt;
            }
        }
        todo = fresh;
    }
    std::stable_sort(blocks.begin(), blocks.end(), [](const Block& a, const Block& b) { return a.leader < b.leader; });
    return blocks;
}

std::string replaceAll(std::string s, const std::string& from, const std::string& to) {
    for (size_t p = 0; (p = s.find(from, p)) != std::string::npos; p += to.size()) s.replace(p, from.size(), to);
    return s;
}

// the context is a pointer: c.x -> c->x (not after a letter, a digit or '_')
std::string arrow(const std::string& s) {
    std::string o; o.reserve(s.size() + s.size() / 8);
    for (size_t k = 0; k < s.size(); ++k) {
        const char p = k ? s[k - 1] : ' ';
        const bool word = (p >= 'A' && p <= 'Z') || (p >= 'a' && p <= 'z') || (p >= '0' && p <= '9') || p == '_';
        if (s[k] == 'c' && k + 1 < s.size() && s[k + 1] == '.' && !word) { o += "c->"; ++k; continue; }
        o += s[k];
    }
    return o;
}

std::string emitBlock(const Block& b) {
    int need = ALL;                                  // at the end of the block every flag may be read
    std::vector<int> needs(b.body.size(), 0);        // flags read after each instruction
    for (int k = int(b.body.size()) - 1; k >= 0; --k) {
        const Ins& i = *b.body[size_t(k)];
        needs[size_t(k)] = need;
        need = i.kind == Kind::Cond ? ALL : ((need & ~i.sets) | i.uses);
    }
    std::string out = F("static void B_%06X(Ctx* c) {", b.leader);
    int cyc = 0;
    for (size_t k = 0; k < b.body.size(); ++k) {
        const Ins& i = *b.body[k];
        cyc += i.cyc;
        out += F("\n    // %06X  %s", i.addr, i.text.c_str());
        std::string txt;
        bool first = true;
        for (auto& [fm, t] : i.code)
            if (fm == NONE || (fm & needs[k])) { if (!first) txt += ' '; txt += t; first = false; }
        txt = replaceAll(replaceAll(txt, "ICOUNT", std::to_string(k + 1)), "CYCLES", std::to_string(cyc));
        if (i.kind == Kind::Cond)
            out += F("\n    { %s if (taken) { c.pc = 0x%Xu; c.icount = %d; c.clock += %d; return; } }", txt.c_str(), uint32_t(i.target), int(k + 1), cyc + 2);
        else if (i.kind == Kind::Jump || i.kind == Kind::Call)
            out += F("\n    { %s c.pc = 0x%Xu; }", txt.c_str(), uint32_t(i.target));
        else if (!txt.empty())
            out += F("\n    { %s }", txt.c_str());
    }
    if (b.end == 'f') out += F("\n    c.pc = 0x%Xu;", b.endAddr);
    else if (b.end == 'b') out += F("\n    c.pc = 0x%Xu; c.fault(c, \"instruction not recompiled\", 0x%Xu);", b.endAddr, b.endAddr);
    out += F("\n    c.icount = %d; c.clock += %d;", int(b.body.size()), cyc);
    out += "\n}";
    return arrow(out);
}

} // namespace

bool recompile(const std::vector<uint8_t>& image, const std::vector<uint32_t>& seedList, const std::vector<uint32_t>& relocOffsets,
               const Options& o, std::vector<File>& out, std::string& summary, std::string& err) {
    out.clear();
    if (image.empty() || o.files < 1 || o.maxBlock < 1) { err = "recompiler: bad arguments"; return false; }
    const uint32_t base = o.base;
    const uint32_t codeHi = o.codeEnd ? o.codeEnd : base + uint32_t(image.size());
    Decoder D(image, base);
    std::vector<uint32_t> entries = o.entries;
    if (entries.empty()) entries.push_back(base);
    std::set<uint32_t> seeds(seedList.begin(), seedList.end());
    int nrel = 0;
    for (uint32_t off : relocOffsets) {
        if (uint64_t(off) + 4 > image.size()) continue;
        const uint32_t t = uint32_t(image[off] << 24 | image[off + 1] << 16 | image[off + 2] << 8 | image[off + 3]);
        if (base <= t && t < codeHi && !(t & 1)) { seeds.insert(t); ++nrel; }
    }
    for (auto it = seeds.begin(); it != seeds.end();) {
        if (*it >= base && *it < codeHi && !(*it & 1)) ++it; else it = seeds.erase(it);
    }
    Insns insns; std::set<uint32_t> leaders;
    discover(D, entries, base, codeHi, seeds, insns, leaders);
    const size_t nstatic = insns.size();
    int njt = jumpTables(D, insns, leaders, base, codeHi);
    const int nsweep = sweep(D, insns, leaders, base, codeHi);
    njt += jumpTables(D, insns, leaders, base, codeHi);
    if (o.allEntries) for (auto& kv : insns) leaders.insert(kv.first);
    std::set<uint32_t> extra;
    const std::vector<Block> blocks = buildBlocks(insns, leaders, o.maxBlock, extra);

    const int nfiles = std::max(1, o.files);
    const size_t per = (blocks.size() + size_t(nfiles) - 1) / size_t(nfiles);
    const std::string head = "/* Generated by the Skidmarks recompiler from the player's own copy of the program. Do not edit, do not distribute. */\n"
                             "#include \"amiga/recomp_rt.h\"\n";
    for (int n = 0; n < nfiles; ++n) {
        File f; f.name = F("%s_%d.c", o.name.c_str(), n);
        f.text = head;
        const size_t a = std::min(blocks.size(), size_t(n) * per), b = std::min(blocks.size(), size_t(n + 1) * per);
        for (size_t k = a; k < b; ++k) { f.text += emitBlock(blocks[k]); f.text += '\n'; }
        f.text += F("const BlockEntry k_%s_blocks_%d[] = {\n", o.name.c_str(), n);
        for (size_t k = a; k < b; ++k) f.text += F("    {0x%Xu, B_%06X},\n", blocks[k].leader, blocks[k].leader);
        f.text += "    {0, 0}};\n";
        out.push_back(std::move(f));
    }
    {
        File f; f.name = F("%s_table.c", o.name.c_str());
        f.text = head;
        for (int n = 0; n < nfiles; ++n) f.text += F("extern const BlockEntry k_%s_blocks_%d[];\n", o.name.c_str(), n);
        f.text += "static const BlockEntry* const k_parts[] = {";
        for (int n = 0; n < nfiles; ++n) { if (n) f.text += ", "; f.text += F("k_%s_blocks_%d", o.name.c_str(), n); }
        f.text += "};\n";
        f.text += F("static const Program k_program = {RC_ABI, k_parts, %d, 0x%Xu, 0x%Xu};\n", nfiles, base, codeHi);
        f.text += "#if defined(_WIN32) && defined(_MSC_VER)\n__declspec(dllexport)\n#elif defined(_WIN32)\n__attribute__((dllexport))\n#endif\nconst Program* rc_get_program(void) { return &k_program; }\n";
        out.push_back(std::move(f));
    }
    {
        File f; f.name = F("%s_map.txt", o.name.c_str());
        for (const Block& b : blocks) f.text += F("%06X %d %s\n", b.leader, int(b.body.size()), b.end == 'b' ? "BAD" : "");
        out.push_back(std::move(f));
    }
    size_t ncode = 0;
    for (auto& kv : insns) ncode += kv.second.size;
    int nbad = 0;
    for (const Block& b : blocks) if (b.end == 'b') ++nbad;
    summary = F("instructions %d (%d before the sweep, %d gaps followed, %d jump table targets), %d bytes, %.1f%% of the code area, leaders %d (+%d splits), blocks %d (%d end at undecodable code), seeds %d (%d from relocations)",
                int(insns.size()), int(nstatic), nsweep, njt, int(ncode), 100.0 * double(ncode) / double(codeHi - base), int(leaders.size()), int(extra.size()),
                int(blocks.size()), nbad, int(seeds.size()), nrel);
    return true;
}

} // namespace recomp

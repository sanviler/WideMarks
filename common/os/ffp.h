// WideMarks: Motorola Fast Floating Point numbers (mathffp.library format).
// 32 bits: mantissa (24 bits, top bit set), sign (bit 7), exponent (7 bits, excess 64). Zero is 0.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include <cstdint>

namespace wm::ffp {

inline double toDouble(uint32_t v) {
    if (!(v & 0xFFFFFF00u)) return 0.0;
    const double m = double(v >> 8) / 16777216.0;
    const double r = std::ldexp(m, int(v & 0x7F) - 64);
    return (v & 0x80) ? -r : r;
}

// truncates the mantissa (as the library does)
inline uint32_t fromDouble(double d) {
    if (d == 0.0 || std::isnan(d)) return 0;
    const bool neg = d < 0;
    if (neg) d = -d;
    int e = 0;
    const double f = std::frexp(d, &e);              // d = f * 2^e, 0.5 <= f < 1
    uint32_t m = uint32_t(f * 16777216.0);
    if (e > 63) { m = 0xFFFFFF; e = 63; }
    if (e < -64) return 0;
    return (m << 8) | (neg ? 0x80u : 0u) | uint32_t(e + 64);
}

inline uint32_t flt(int32_t i) { return fromDouble(double(i)); }
inline uint32_t fix(uint32_t v) {
    const double d = toDouble(v);
    if (d >= 2147483647.0) return 0x7FFFFFFF;
    if (d <= -2147483648.0) return 0x80000000u;
    return uint32_t(int32_t(d));                     // towards zero
}
inline int cmp(uint32_t a, uint32_t b) { const double x = toDouble(a), y = toDouble(b); return x < y ? -1 : x > y ? 1 : 0; }
inline int tst(uint32_t a) { const double x = toDouble(a); return x < 0 ? -1 : x > 0 ? 1 : 0; }
inline uint32_t abs(uint32_t a) { return a & ~0x80u; }
inline uint32_t neg(uint32_t a) { return (a & 0xFFFFFF00u) ? a ^ 0x80u : 0; }
inline uint32_t add(uint32_t a, uint32_t b) { return fromDouble(toDouble(a) + toDouble(b)); }
inline uint32_t sub(uint32_t a, uint32_t b) { return fromDouble(toDouble(a) - toDouble(b)); }
inline uint32_t mul(uint32_t a, uint32_t b) { return fromDouble(toDouble(a) * toDouble(b)); }
inline uint32_t div(uint32_t a, uint32_t b) { const double y = toDouble(b); return y == 0.0 ? 0xFFFFFF7Fu : fromDouble(toDouble(a) / y); }
inline uint32_t floor(uint32_t a) { return fromDouble(std::floor(toDouble(a))); }
inline uint32_t ceil(uint32_t a) { return fromDouble(std::ceil(toDouble(a))); }

template <class CpuT> inline void setFlags(CpuT& c, uint32_t r) {
    uint16_t sr = uint16_t(c.getSR()) & 0xFFF0;
    if (!(r & 0xFFFFFF00u)) sr |= 4; else if (r & 0x80) sr |= 8;
    c.setSR(sr);
}

} // namespace wm::ffp

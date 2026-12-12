#include "platform/png_read.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

namespace dm {

namespace {

// Inflate (RFC 1951) with table-driven Huffman codes: codes of up to 10 bits in one lookup, longer ones (rare)
// decoded canonically from the same peeked bits; 64-bit bit buffer. (The first version read one bit at a time: 0.4 s
// for a 2048 x 4800 set of remastered cars, 0.4.9 feedback: the menus stopped when a new car was shown.)
struct Bits {
    const uint8_t* p; size_t n, pos = 0; uint64_t acc = 0; int cnt = 0;
    Bits(const uint8_t* d, size_t s) : p(d), n(s) {}
    void fill() { while (cnt <= 56) { const uint64_t v = pos < n ? p[pos] : 0; ++pos; acc |= v << cnt; cnt += 8; } }
    uint32_t peek(int k) { if (cnt < k) fill(); return uint32_t(acc & ((uint64_t(1) << k) - 1)); }
    void drop(int k) { acc >>= k; cnt -= k; }
    uint32_t get(int k) { if (!k) return 0; const uint32_t v = peek(k); drop(k); return v; }
    bool over() const { return pos > n && pos - size_t(cnt / 8) > n; }   // read past the end of the data
};

constexpr int kFast = 10;
struct Huff {
    uint16_t tab[1 << kFast];                     // (symbol << 4) | length, 0 = longer code
    uint16_t count[16] = {}; uint16_t sym[320] = {};
};

void build(Huff& h, const uint8_t* lens, int n) {
    std::memset(h.count, 0, sizeof h.count);
    std::memset(h.tab, 0, sizeof h.tab);
    for (int i = 0; i < n; ++i) h.count[lens[i]]++;
    h.count[0] = 0;
    uint16_t offs[16] = {}, next[16] = {};
    for (int i = 1; i < 16; ++i) offs[i] = uint16_t(offs[i - 1] + h.count[i - 1]);
    int code = 0;
    for (int l = 1; l < 16; ++l) { code = (code + h.count[l - 1]) << 1; next[l] = uint16_t(code); }
    for (int i = 0; i < n; ++i) {
        const int l = lens[i];
        if (!l) continue;
        h.sym[offs[l]++] = uint16_t(i);
        const int c = next[l]++;
        if (l > kFast) continue;
        int r = 0;
        for (int k = 0; k < l; ++k) r |= ((c >> k) & 1) << (l - 1 - k);
        for (int k = r; k < (1 << kFast); k += 1 << l) h.tab[k] = uint16_t(i << 4 | l);
    }
}

int decodeSym(Bits& b, const Huff& h) {
    const uint32_t v = b.peek(15);
    if (const uint16_t e = h.tab[v & ((1u << kFast) - 1)]) { b.drop(e & 15); return e >> 4; }
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; ++len) {
        code |= int((v >> (len - 1)) & 1);
        const int count = h.count[len];
        if (code - count < first) { b.drop(len); return h.sym[index + (code - first)]; }
        index += count; first += count; first <<= 1; code <<= 1;
    }
    return -1;
}

const uint16_t kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const uint16_t kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

// out: the inflated bytes (expect: the size if known, a hint only)
bool inflate(const uint8_t* d, size_t n, std::vector<uint8_t>& out, size_t expect = 0, size_t limit = 0) {
    if (n < 2) return false;
    Bits b(d + 2, n - 2);                                // zlib header
    size_t o = out.size();
    out.resize(std::max(o + expect, o + 65536));
    auto room = [&](size_t k) { if (o + k > out.size()) out.resize(std::max(out.size() * 2, o + k)); };
    Huff lit, dist;
    for (bool last = false; !last;) {
        last = b.get(1) != 0;
        const uint32_t type = b.get(2);
        if (type == 0) {
            b.drop(b.cnt % 8);
            const uint32_t len = b.get(16);
            b.get(16);
            room(len);
            for (uint32_t k = 0; k < len; ++k) out[o++] = uint8_t(b.get(8));
            if (b.over()) return false;
            continue;
        }
        if (type == 1) {
            uint8_t l[288];
            for (int i = 0; i < 144; ++i) l[i] = 8;
            for (int i = 144; i < 256; ++i) l[i] = 9;
            for (int i = 256; i < 280; ++i) l[i] = 7;
            for (int i = 280; i < 288; ++i) l[i] = 8;
            build(lit, l, 288);
            uint8_t dl[30]; for (auto& v : dl) v = 5;
            build(dist, dl, 30);
        } else if (type == 2) {
            const int hlit = int(b.get(5)) + 257, hdist = int(b.get(5)) + 1, hclen = int(b.get(4)) + 4;
            static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            uint8_t cl[19] = {};
            for (int i = 0; i < hclen; ++i) cl[order[i]] = uint8_t(b.get(3));
            Huff ch; build(ch, cl, 19);
            uint8_t lens[320] = {};
            for (int i = 0; i < hlit + hdist;) {
                const int s = decodeSym(b, ch);
                if (s < 0) return false;
                if (s < 16) lens[i++] = uint8_t(s);
                else {
                    int rep = 0; uint8_t v = 0;
                    if (s == 16) { if (!i) return false; v = lens[i - 1]; rep = 3 + int(b.get(2)); }
                    else if (s == 17) rep = 3 + int(b.get(3));
                    else rep = 11 + int(b.get(7));
                    if (i + rep > hlit + hdist) return false;
                    while (rep--) lens[i++] = v;
                }
            }
            build(lit, lens, hlit); build(dist, lens + hlit, hdist);
        } else return false;
        while (true) {
            if (limit && o >= limit) { out.resize(o); return true; }   // enough rows (readPng with maxRows)
            const int s = decodeSym(b, lit);
            if (s < 0) return false;
            if (s < 256) { room(1); out[o++] = uint8_t(s); continue; }
            if (s == 256) break;
            const int li = s - 257;
            if (li >= 29) return false;
            const size_t len = kLenBase[li] + b.get(kLenExtra[li]);
            const int ds = decodeSym(b, dist);
            if (ds < 0 || ds >= 30) return false;
            const size_t dd = kDistBase[ds] + b.get(kDistExtra[ds]);
            if (dd > o) return false;
            room(len);
            uint8_t* q = out.data();
            size_t from = o - dd;
            if (dd >= len) { std::memcpy(q + o, q + from, len); o += len; }
            else for (size_t k = 0; k < len; ++k) q[o++] = q[from++];
            if (b.over()) return false;
        }
    }
    out.resize(o);
    return !b.over();
}

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

} // namespace

bool decodePng(const std::vector<uint8_t>& f, int& w, int& h, std::vector<uint8_t>& rgba, std::string& err, int maxRows) {
    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (f.size() < 33 || std::memcmp(f.data(), sig, 8) != 0) { err = "not a PNG file"; return false; }
    std::vector<uint8_t> z, plte, trns;
    int depth = 0, ctype = 0, interlace = 0;
    w = h = 0;
    for (size_t p = 8; p + 12 <= f.size();) {
        const uint32_t len = be32(&f[p]);
        if (p + 12 + len > f.size()) { err = "damaged PNG file"; return false; }
        const char* type = reinterpret_cast<const char*>(&f[p + 4]);
        const uint8_t* d = &f[p + 8];
        if (!std::memcmp(type, "IHDR", 4) && len >= 13) {
            w = int(be32(d)); h = int(be32(d + 4)); depth = d[8]; ctype = d[9]; interlace = d[12];
        } else if (!std::memcmp(type, "PLTE", 4)) plte.assign(d, d + len);
        else if (!std::memcmp(type, "tRNS", 4)) trns.assign(d, d + len);
        else if (!std::memcmp(type, "IDAT", 4)) z.insert(z.end(), d, d + len);
        else if (!std::memcmp(type, "IEND", 4)) break;
        p += 12 + len;
    }
    if (w <= 0 || h <= 0 || w > 32768 || h > 32768) { err = "PNG: bad size"; return false; }
    if (depth != 8 || interlace) { err = "PNG: only 8-bit, not interlaced"; return false; }
    int ch = 0;
    switch (ctype) { case 0: ch = 1; break; case 2: ch = 3; break; case 3: ch = 1; break; case 4: ch = 2; break; case 6: ch = 4; break; default: err = "PNG: unknown colour type"; return false; }
    const int rows = maxRows > 0 ? std::min(h, maxRows) : h;     // rows made (the first ones only, if asked)
    std::vector<uint8_t> raw;
    const size_t need = size_t(w * ch + 1) * size_t(rows);
    if (!inflate(z.data(), z.size(), raw, need, rows < h ? need : 0) || raw.size() < need) { err = "PNG: damaged image data"; return false; }
    const size_t stride = size_t(w) * size_t(ch);
    std::vector<uint8_t> prev(stride, 0), cur(stride);
    rgba.assign(size_t(w) * size_t(rows) * 4, 255);
    for (int y = 0; y < rows; ++y) {
        const uint8_t* s = &raw[size_t(y) * (stride + 1)];
        const int filter = s[0]; ++s;
        const size_t c = size_t(ch);
        switch (filter) {                                  // one loop per filter (the row's filter is fixed)
            case 0: std::memcpy(cur.data(), s, stride); break;
            case 1: for (size_t x = 0; x < stride; ++x) cur[x] = uint8_t(s[x] + (x >= c ? cur[x - c] : 0)); break;
            case 2: for (size_t x = 0; x < stride; ++x) cur[x] = uint8_t(s[x] + prev[x]); break;
            case 3: for (size_t x = 0; x < stride; ++x) cur[x] = uint8_t(s[x] + ((x >= c ? cur[x - c] : 0) + prev[x]) / 2); break;
            case 4:
                for (size_t x = 0; x < stride; ++x) {
                    const int a = x >= c ? cur[x - c] : 0, b = prev[x], cc = x >= c ? prev[x - c] : 0;
                    const int pp = a + b - cc, pa = std::abs(pp - a), pb = std::abs(pp - b), pc = std::abs(pp - cc);
                    cur[x] = uint8_t(s[x] + ((pa <= pb && pa <= pc) ? a : pb <= pc ? b : cc));
                }
                break;
            default: err = "PNG: bad row filter"; return false;
        }
        if (ctype == 6) { std::memcpy(&rgba[size_t(y) * size_t(w) * 4], cur.data(), stride); std::swap(prev, cur); continue; }
        uint8_t* o = &rgba[size_t(y) * size_t(w) * 4];
        for (int x = 0; x < w; ++x, o += 4) {
            const uint8_t* q = &cur[size_t(x) * size_t(ch)];
            switch (ctype) {
                case 0: o[0] = o[1] = o[2] = q[0]; break;
                case 2: o[0] = q[0]; o[1] = q[1]; o[2] = q[2]; break;
                case 4: o[0] = o[1] = o[2] = q[0]; o[3] = q[1]; break;
                case 6: std::memcpy(o, q, 4); break;
                case 3: {
                    const size_t i = q[0];
                    if (i * 3 + 2 < plte.size()) { o[0] = plte[i * 3]; o[1] = plte[i * 3 + 1]; o[2] = plte[i * 3 + 2]; }
                    if (i < trns.size()) o[3] = trns[i];
                    break;
                }
            }
        }
        std::swap(prev, cur);
    }
    return true;
}

bool readPng(const std::string& path, int& w, int& h, std::vector<uint8_t>& rgba, std::string& err, int maxRows) {
    std::ifstream in(path, std::ios::binary);
    if (!in) { err = "cannot open " + path; return false; }
    std::vector<uint8_t> f((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return decodePng(f, w, h, rgba, err, maxRows) || (err = path + ": " + err, false);
}

} // namespace dm

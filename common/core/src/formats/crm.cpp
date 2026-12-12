// Crunch-Mania depacker, normal mode (see crm.h). The bits are taken from a 32-bit register filled 16 bits at a
// time from the end of the packed data towards its start, and the output is written from its end.
#include "formats/crm.h"
#include <algorithm>
#include <vector>

namespace dm::crm {

namespace {

struct Reader {
    const uint8_t* d;
    size_t pos;                  // next word is at pos - 2
    uint32_t reg = 0;
    int left = 0;                // bits of the current word still in the register (a full word waits above them)

    uint32_t word() {
        if (pos < 2) throw FormatError("Crunch-Mania: packed data too short");
        pos -= 2;
        return uint32_t(d[pos]) << 8 | d[pos + 1];
    }
    uint32_t bit() {
        const uint32_t b = reg & 1;
        reg >>= 1;
        if (--left == 0) { left = 16; reg = (reg & 0xFFFF) | word() << 16; }
        return b;
    }
    uint32_t bits(int n) {
        const uint32_t v = reg & ((1u << n) - 1);
        reg >>= n;
        left -= n;
        if (left <= 0) { left += 16; reg = (reg & ((1u << left) - 1)) | word() << left; }
        return v;
    }
};
} // namespace

bool isPacked(const uint8_t* data, size_t size) {
    return size >= 20 && data[0] == 'C' && data[1] == 'r' && (data[2] == 'M' || data[2] == 'm') && (data[3] == '!' || data[3] == '2');
}

namespace {
// LZH mode: a canonical Huffman table. maxDepth (4 bits), then for each depth 1..maxDepth the number of codes of
// that depth (min(depth, symbolBits) bits), then the symbols (symbolBits bits each), in code order.
struct Huffman {
    int maxDepth = 0;
    int count[16] = {}, first[16] = {}, start[16] = {};      // per depth: codes, first code, index of the first symbol
    std::vector<uint32_t> symbols;
    void read(Reader& r, int symbolBits) {
        maxDepth = int(r.bits(4));
        if (!maxDepth) throw FormatError("Crunch-Mania: damaged Huffman table");
        for (int d = 1; d <= maxDepth; ++d) count[d] = int(r.bits(std::min(d, symbolBits)));
        uint32_t code = 0;
        symbols.clear();
        for (int d = 1; d <= maxDepth; ++d) {
            first[d] = int(code >> (maxDepth - d));
            start[d] = int(symbols.size());
            for (int i = 0; i < count[d]; ++i) { symbols.push_back(r.bits(symbolBits)); code += 1u << (maxDepth - d); }
        }
    }
    uint32_t decode(Reader& r) const {
        int c = 0;
        for (int d = 1; d <= maxDepth; ++d) {
            c = c << 1 | int(r.bit());
            if (c - first[d] >= 0 && c - first[d] < count[d]) return symbols[size_t(start[d] + c - first[d])];
        }
        throw FormatError("Crunch-Mania: damaged Huffman code");
    }
};
} // namespace

Bytes unpack(const uint8_t* data, size_t size) {
    if (!isPacked(data, size)) throw FormatError("Crunch-Mania: not a Crunch-Mania file");
    const uint32_t raw = be32(data + 6), packed = be32(data + 10);
    if (packed < 6 || size_t(packed) + 14 > size) throw FormatError("Crunch-Mania: wrong packed size");
    Reader r{data, size_t(packed) + 14};
    const uint32_t shift = r.word();
    if (shift > 16) throw FormatError("Crunch-Mania: damaged stream");
    r.pos -= 4;
    r.reg = shift == 16 ? be32(data + r.pos) : be32(data + r.pos) >> (16 - shift);
    r.left = int(shift);
    Bytes out(raw);
    size_t o = raw;
    auto put = [&](uint8_t v) { if (o == 0) throw FormatError("Crunch-Mania: damaged stream"); out[--o] = v; };
    if (data[3] == '2') {                            // LZH mode
        Huffman lengths, distances;
        do {
            lengths.read(r, 9);
            distances.read(r, 4);
            const uint32_t items = r.bits(16) + 1;
            for (uint32_t i = 0; i < items && o > 0; ++i) {
                const uint32_t v = lengths.decode(r);
                if (v & 0x100) { put(uint8_t(v)); continue; }
                const uint32_t count = v + 3, db = distances.decode(r);
                const uint32_t dist = db == 0 ? r.bits(1) + 1 : (r.bits(int(db)) | (1u << db)) + 1;
                for (uint32_t k = 0; k < count; ++k) {
                    if (o == 0 || o - 1 + dist >= raw) throw FormatError("Crunch-Mania: damaged stream");
                    --o;
                    out[o] = out[o + dist];
                }
            }
        } while (o > 0 && r.bit());
        if (o != 0) throw FormatError("Crunch-Mania: stream ended early");
        if (data[2] == 'm') { uint8_t acc = 0; for (auto& b : out) { acc = uint8_t(acc + b); b = acc; } }
        return out;
    }
    while (o > 0) {
        if (r.bit()) { put(uint8_t(r.bits(8))); continue; }
        int n, count;
        if (!r.bit()) { n = 1; count = 1; }
        else if (!r.bit()) { n = 2; count = 3; }
        else if (!r.bit()) { n = 4; count = 7; }
        else { n = 8; count = 23; }
        count += int(r.bits(n));
        if (count == 22) {                           // a run of unpacked bytes
            count = 14 + int(r.bit() ? r.bits(5) : r.bits(14));
            for (int k = 0; k <= count; ++k) put(uint8_t(r.bits(8)));
            continue;
        }
        if (count > 22) --count;
        uint32_t dist;
        if (!r.bit()) dist = r.bits(9) + 32;
        else if (!r.bit()) dist = r.bits(5);
        else dist = r.bits(14) + 544;
        for (int k = 0; k <= count; ++k) {
            if (o == 0 || o - 1 + dist >= raw) throw FormatError("Crunch-Mania: damaged stream");
            --o;
            out[o] = out[o + dist];
        }
    }
    if (data[2] == 'm') { uint8_t acc = 0; for (auto& b : out) { acc = uint8_t(acc + b); b = acc; } }
    return out;
}

} // namespace dm::crm

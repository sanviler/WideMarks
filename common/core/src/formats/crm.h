#pragma once
// Crunch-Mania data files, normal mode ("CrM!"; "Crm!" = the same plus a delta pass, used for samples).
// Header: id (4), minimum security distance (2), unpacked size (4), packed size (4); the packed stream follows
// and is read backwards. The LZH mode ("CrM2" / "Crm2": blocks of two Huffman tables, a length/literal table of
// 9-bit symbols and a table of distance bit counts) is handled too (Ultimate Super Skidmarks, 2026-11-23).
#include "formats/common.h"

namespace dm::crm {

bool isPacked(const uint8_t* data, size_t size);          // normal and LZH mode

// Unpacks; throws FormatError if the header is invalid or the stream is damaged.
Bytes unpack(const uint8_t* data, size_t size);
inline Bytes unpack(const Bytes& b) { return unpack(b.data(), b.size()); }

} // namespace dm::crm

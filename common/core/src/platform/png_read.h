#pragma once
// PNG reader without external libraries: 8-bit greyscale, RGB, RGBA, grey+alpha and palette images, not
// interlaced (what the upscaler and our asset tools write). Inflate (stored, fixed and dynamic Huffman blocks)
// and the five PNG row filters.
#include <cstdint>
#include <string>
#include <vector>

namespace dm {

// rgba: width * height * 4 bytes, rows from the top. false (and a message) if the file cannot be read.
// maxRows > 0: only the first maxRows rows are decoded (rgba = width * maxRows * 4; height is the file's)
bool readPng(const std::string& path, int& width, int& height, std::vector<uint8_t>& rgba, std::string& err, int maxRows = 0);
bool decodePng(const std::vector<uint8_t>& file, int& width, int& height, std::vector<uint8_t>& rgba, std::string& err, int maxRows = 0);

} // namespace dm

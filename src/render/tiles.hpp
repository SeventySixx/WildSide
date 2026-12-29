// Tile and tilemap data types (engine-native, not the console's VRAM layout).
#pragma once

#include <cstddef>
#include <array>
#include <cstdint>
#include <vector>

namespace ws {

inline constexpr int kTileSize = 8;

// 8x8 pixels, one byte per pixel holding a colour index 0..15 (0 = transparent).
using Tile = std::array<uint8_t, kTileSize * kTileSize>;

// Cell layout: bits 0..10 tile index, bits 13..14 palette line (0..3).
constexpr uint16_t make_cell(unsigned tile, unsigned palette_line) {
    return static_cast<uint16_t>((tile & 0x7FFu) | ((palette_line & 3u) << 13));
}
constexpr unsigned cell_tile(uint16_t c) { return c & 0x7FFu; }
constexpr unsigned cell_palette(uint16_t c) { return (c >> 13) & 3u; }

struct Tilemap {
    int width = 0;   // in tiles
    int height = 0;  // in tiles
    std::vector<uint16_t> cells;

    Tilemap() = default;
    Tilemap(int w, int h) : width(w), height(h), cells(static_cast<size_t>(w) * static_cast<size_t>(h), 0) {}
    uint16_t& at(int x, int y) {
        return cells[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
    }
    uint16_t at(int x, int y) const {
        return cells[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
    }
};

}  // namespace ws

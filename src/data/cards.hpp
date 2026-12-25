// The cards shown between levels, in the engine's own format (cards.wsc, docs/public/FORMAT.md).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "data/sprites.hpp"

namespace ws {

inline constexpr int kCardWidth = 320, kCardHeight = 224;
inline constexpr int kCardGlyphMax = 128;  // "PLAYER" is 96 wide

// One picture per level kind, with the colours of the picture (0..15) and of the letters (16..31).
struct CardPicture {
    std::array<LevelColour, 32> palette{};
    std::vector<uint8_t> pixels;  // kCardWidth * kCardHeight
};

struct CardLetter {
    uint8_t glyph = 0;
    int16_t x = 0, y = 0;  // where it comes to rest
};

struct LevelCard {
    uint8_t picture = 0;
    std::vector<CardLetter> letters;
};

struct Cards {
    std::vector<CardPicture> pictures;
    std::vector<Frame> glyphs;
    std::vector<LevelCard> levels;  // by level number
    std::array<uint8_t, 3> player{};  // the glyphs of "PLAYER", "1" and "2"
};

// Parses a whole .wsc file. On failure returns false and describes the problem.
bool load_cards(const uint8_t* bytes, size_t size, Cards& out, std::string& error);

}  // namespace ws

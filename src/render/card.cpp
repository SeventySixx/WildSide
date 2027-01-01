#include "render/card.hpp"

#include <cstddef>
#include <algorithm>
#include <cstdint>

namespace ws {

void card_letter_position(const CardLetter& letter, int level, int index, int frame, int& x, int& y, int margin) {
    uint32_t h = static_cast<uint32_t>(level * 251 + index) * 2654435761u;
    h ^= h >> 15;
    const int along = static_cast<int>((h >> 8) & 255);
    const int across = ((along + 0x3E) & ~3);  // a column for the top and bottom edges
    const int down = (along > 0x20 ? along - 0x20 : along + 8) & ~3;
    int from_x = 0, from_y = 0;
    switch (h & 3) {
        case 0: from_x = -0x20; from_y = down; break;
        case 1: from_x = across; from_y = -0x20; break;
        case 2: from_x = 0x160; from_y = down; break;
        default: from_x = across; from_y = 0x100; break;
    }
    // on a wider picture the edges are further out
    if (from_x < 0) from_x -= margin;
    if (from_x >= 0x160) from_x += margin;
    const int t = std::clamp(frame, 0, kCardFlight);
    // 16.16 steps of a 64th of the way, as in the original
    x = (from_x * 65536 + (letter.x - from_x) * 1024 * t) >> 16;
    y = (from_y * 65536 + (letter.y - from_y) * 1024 * t) >> 16;
}

Palette card_palette(const CardPicture& picture) {
    Palette palette;
    for (size_t i = 0; i < picture.palette.size(); ++i)
        palette.colors[i] = {picture.palette[i].r, picture.palette[i].g, picture.palette[i].b};
    return palette;
}

void render_card(Framebuffer& fb, const Cards& cards, int level, int frame, int player) {
    fb.clear(0);
    if (level < 0 || static_cast<size_t>(level) >= cards.levels.size()) return;
    const LevelCard& card = cards.levels[static_cast<size_t>(level)];
    const CardPicture& picture = cards.pictures[card.picture];
    // the card in the middle of a wider picture, its ground (colour 0) out to the sides
    const int margin = std::max(0, (fb.width() - kCardWidth) / 2);
    for (int y = 0; y < kCardHeight; ++y)
        for (int x = 0; x < kCardWidth; ++x)
            fb.set_pixel(margin + x, y, picture.pixels[static_cast<size_t>(y) * kCardWidth + static_cast<size_t>(x)]);
    const auto put = [&](uint8_t glyph, int x, int y) {
        if (glyph >= cards.glyphs.size()) return;
        const Frame& f = cards.glyphs[glyph];
        for (int r = 0; r < f.height; ++r)
            for (int c = 0; c < f.width; ++c) {
                const uint8_t v = f.pixels[static_cast<size_t>(r * f.width + c)];
                if (v != 0) fb.set_pixel(margin + x + f.left + c, y + f.top + r, static_cast<uint8_t>(16 + v));
            }
    };
    for (size_t i = 0; i < card.letters.size(); ++i) {
        int x = 0, y = 0;
        card_letter_position(card.letters[i], level, static_cast<int>(i), frame - kCardDelay, x, y, margin);
        put(card.letters[i].glyph, x, y);
    }
    if (player == 0) return;
    // Once the name has landed, the word comes in from the left and the number from the right, 4 px a frame (0x1AD80).
    const int in = 4 * std::clamp(frame - kCardDelay - kCardFlight, 0, 36);
    const int further = margin * (144 - in) / 144;  // from the edges of the picture shown, to the same places
    put(cards.player[0], -0x30 + in - further, 0xC0);
    put(cards.player[player == 2 ? 2 : 1], 0x160 - in + further, 0xC8);
}

}  // namespace ws

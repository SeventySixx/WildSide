#include "render/text.hpp"

#include <cstring>

namespace ws {

namespace {

// 15 bits, row by row from the top, the high bit is the top-left pixel.
struct Glyph {
    char ch;
    uint16_t bits;
};
constexpr Glyph kGlyphs[] = {
    {'0', 0x7B6F},
    {'1', 0x2C97},
    {'2', 0x73E7},
    {'3', 0x73CF},
    {'4', 0x5BC9},
    {'5', 0x79CF},
    {'6', 0x79EF},
    {'7', 0x7249},
    {'8', 0x7BEF},
    {'9', 0x7BCF},
    {'A', 0x2BED},
    {'B', 0x6BAE},
    {'C', 0x3923},
    {'D', 0x6B6E},
    {'E', 0x79A7},
    {'F', 0x79A4},
    {'G', 0x396B},
    {'H', 0x5BED},
    {'I', 0x7497},
    {'J', 0x126A},
    {'K', 0x5BAD},
    {'L', 0x4927},
    {'M', 0x5FED},
    {'N', 0x6B6D},
    {'O', 0x2B6A},
    {'P', 0x6BA4},
    {'Q', 0x2B7B},
    {'R', 0x6BAD},
    {'S', 0x388E},
    {'T', 0x7492},
    {'U', 0x5B6F},
    {'V', 0x5B6A},
    {'W', 0x5BFD},
    {'X', 0x5AAD},
    {'Y', 0x5A92},
    {'Z', 0x72A7},
    {'-', 0x01C0},
    {'.', 0x0002},
    {':', 0x0410},
    {'!', 0x2482},
    {'+', 0x05D0},
    {'<', 0x1511},
    {'>', 0x4454},
    {'/', 0x12A4},
    {'%', 0x52A5},
};

uint16_t glyph_of(char ch) {
    for (const Glyph& g : kGlyphs)
        if (g.ch == ch) return g.bits;
    return 0;
}

}  // namespace

int text_width(const char* text, int scale) { return static_cast<int>(std::strlen(text)) * 4 * scale; }

int draw_text(Framebuffer& fb, int x, int y, const char* text, uint8_t colour, int scale) {
    for (; *text != 0; ++text, x += 4 * scale) {
        const uint16_t bits = glyph_of(*text);
        for (int r = 0; r < 5; ++r)
            for (int c = 0; c < 3; ++c)
                if ((bits >> (14 - (r * 3 + c))) & 1) fb.fill_rect(x + c * scale, y + r * scale, scale, scale, colour);
    }
    return x;
}

}  // namespace ws

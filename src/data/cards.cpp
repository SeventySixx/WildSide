#include "data/cards.hpp"

#include <cstddef>
#include <cstring>

#include "data/reader.hpp"

namespace ws {
namespace {

bool parse(Reader r, Cards& out) {
    if (!r.has(8) || std::memcmp(r.take(4), "WSCD", 4) != 0 || r.u16() != 2) return false;
    const unsigned pictures = r.u16();
    if (pictures < 1 || pictures > 16) return false;
    out.pictures.resize(pictures);
    constexpr size_t kPixels = size_t{kCardWidth} * kCardHeight;
    for (CardPicture& p : out.pictures) {
        if (!r.has(32 * 3 + kPixels)) return false;
        for (LevelColour& c : p.palette) {
            c.r = r.u8();
            c.g = r.u8();
            c.b = r.u8();
        }
        const uint8_t* at = r.take(kPixels);
        p.pixels.assign(at, at + kPixels);
        for (const uint8_t v : p.pixels)
            if (v > 15) return false;
    }
    if (!r.has(2)) return false;
    out.glyphs.resize(r.u16());
    if (out.glyphs.size() > 64) return false;
    for (Frame& f : out.glyphs) {
        if (!r.has(8)) return false;
        f.left = r.i16();
        f.top = r.i16();
        f.width = r.u16();
        f.height = r.u16();
        const size_t n = static_cast<size_t>(f.width) * static_cast<size_t>(f.height);
        if (f.width > kCardGlyphMax || f.height > kCardGlyphMax || !r.has(n)) return false;
        const uint8_t* at = r.take(n);
        f.pixels.assign(at, at + n);
        for (const uint8_t v : f.pixels)
            if (v > 15) return false;
    }
    if (!r.has(2)) return false;
    out.levels.resize(r.u16());
    if (out.levels.size() > 256) return false;
    for (LevelCard& l : out.levels) {
        if (!r.has(2)) return false;
        l.picture = r.u8();
        l.letters.resize(r.u8());
        if (l.picture >= pictures || !r.has(l.letters.size() * 5)) return false;
        for (CardLetter& letter : l.letters) {
            letter.glyph = r.u8();
            letter.x = r.i16();
            letter.y = r.i16();
            if (letter.glyph >= out.glyphs.size()) return false;
        }
    }
    if (!r.has(out.player.size())) return false;
    for (uint8_t& g : out.player) {
        g = r.u8();
        if (g >= out.glyphs.size()) return false;
    }
    return r.left == 0;
}

}  // namespace

bool load_cards(const uint8_t* bytes, size_t size, Cards& out, std::string& error) {
    out = Cards{};
    if (parse(Reader{bytes, size}, out)) return true;
    out = Cards{};
    error = "not a valid card file";
    return false;
}

}  // namespace ws

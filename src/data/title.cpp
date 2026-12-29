#include "data/title.hpp"

#include <cstddef>
#include <algorithm>
#include <cstring>

namespace ws {

bool load_title(const uint8_t* bytes, size_t size, Title& out, std::string& error) {
    return load_screen(bytes, size, "WSTI", kTitlePictures, out, error);
}

bool load_screen(const uint8_t* bytes, size_t size, const char* magic, int count, Title& out, std::string& error) {
    out = Title{};
    size_t at = 0;
    const auto fail = [&](const char* why) {
        error = why;
        out = Title{};
        return false;
    };
    const auto u16 = [&]() {
        const unsigned v = static_cast<unsigned>(bytes[at] | bytes[at + 1] << 8);
        at += 2;
        return static_cast<uint16_t>(v);
    };
    const size_t head = 4 + 2 + out.palette.size() * 3 + 2;
    if (size < head || std::memcmp(bytes, magic, 4) != 0) return fail("not a screen file of this kind");
    at = 4;
    if (u16() != 1) return fail("unknown version");
    for (LevelColour& c : out.palette) {
        c = LevelColour{bytes[at], bytes[at + 1], bytes[at + 2]};
        at += 3;
    }
    if (u16() != count) return fail("wrong number of pictures");
    out.pictures.resize(static_cast<size_t>(count));
    for (Frame& f : out.pictures) {
        if (size - at < 8) return fail("truncated");
        f.left = static_cast<int16_t>(u16());
        f.top = static_cast<int16_t>(u16());
        f.width = u16();
        f.height = u16();
        const size_t n = static_cast<size_t>(f.width) * static_cast<size_t>(f.height);
        if (f.width > 320 || f.height > 224 || size - at < n) return fail("bad picture");
        f.pixels.assign(bytes + at, bytes + at + n);
        if (std::any_of(f.pixels.begin(), f.pixels.end(), [](uint8_t v) { return v >= 64; }))
            return fail("pixel out of range");
        at += n;
    }
    if (at != size) return fail("extra bytes");
    return true;
}

}  // namespace ws

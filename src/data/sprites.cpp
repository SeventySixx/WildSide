#include "data/sprites.hpp"

#include <cstddef>
#include <cstring>

#include "data/reader.hpp"

namespace ws {

bool load_sprites(const uint8_t* bytes, size_t size, SpriteSet& out, std::string& error, int actions) {
    out = SpriteSet{};
    Reader r{bytes, size};
    const auto fail = [&error](const char* why) {
        error = why;
        return false;
    };
    if (!r.has(8) || std::memcmp(r.take(4), "WSLS", 4) != 0) return fail("not a .wss file");
    if (r.u16() != 1) return fail("unsupported version");
    r.u16();

    if (!r.has(kSpriteColours * 3 + 2)) return fail("truncated");
    for (LevelColour& c : out.palette) {
        c.r = r.u8();
        c.g = r.u8();
        c.b = r.u8();
    }
    const unsigned count = r.u16();
    if (count < 1 || count > 1024) return fail("bad frame count");
    out.frames.resize(count);
    for (Frame& f : out.frames) {
        if (!r.has(8)) return fail("truncated");
        f.left = r.i16();
        f.top = r.i16();
        f.width = r.u16();
        f.height = r.u16();
        if (f.width < 1 || f.width > 256 || f.height < 1 || f.height > 256) return fail("bad frame size");
        const size_t n = static_cast<size_t>(f.width) * static_cast<size_t>(f.height);
        if (!r.has(n)) return fail("truncated");
        const uint8_t* src = r.take(n);
        f.pixels.assign(src, src + n);
        for (uint8_t v : f.pixels)
            if (v >= kSpriteColours) return fail("pixel out of range");
    }
    out.actions.resize(static_cast<size_t>(actions));
    for (auto& action : out.actions) {
        if (!r.has(2)) return fail("truncated");
        const unsigned n = r.u16();
        if (n < 1 || n > 1024 || !r.has(size_t{n} * 2)) return fail("bad animation");
        action.resize(n);
        for (uint16_t& frame : action) {
            frame = r.u16();
            if (frame >= out.frames.size()) return fail("frame index out of range");
        }
    }
    if (r.left != 0) return fail("trailing bytes");
    return true;
}

}  // namespace ws

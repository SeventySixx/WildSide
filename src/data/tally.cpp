#include "data/tally.hpp"

#include <cstddef>
#include <cstring>

#include "data/reader.hpp"

namespace ws {
namespace {

bool parse(Reader r, Tally& out) {
    if (!r.has(6) || std::memcmp(r.take(4), "WSTL", 4) != 0 || r.u16() != 3) return false;
    if (!r.has(15 * 3 + kPlanBlocks * 256)) return false;
    for (size_t i = 1; i < 16; ++i) {
        out.palette[i].r = r.u8();
        out.palette[i].g = r.u8();
        out.palette[i].b = r.u8();
    }
    for (auto& block : out.blocks) {
        const uint8_t* at = r.take(block.size());
        for (size_t i = 0; i < block.size(); ++i) {
            if (at[i] > 15) return false;
            block[i] = at[i];
        }
    }
    constexpr size_t kRoom = 320 * 224;
    if (!r.has(kRoom)) return false;
    const uint8_t* room = r.take(kRoom);
    out.room.assign(room, room + kRoom);
    for (const uint8_t v : out.room)
        if (v > 15) return false;
    if (!r.has(2) || r.u16() != kWordExtraLife + 1) return false;
    out.frames.resize(kWordExtraLife + 1);
    for (Frame& f : out.frames) {
        if (!r.has(8)) return false;
        f.left = r.i16();
        f.top = r.i16();
        f.width = r.u16();
        f.height = r.u16();
        const size_t n = static_cast<size_t>(f.width) * static_cast<size_t>(f.height);
        if (f.width > 128 || f.height > 32 || !r.has(n)) return false;
        const uint8_t* at = r.take(n);
        f.pixels.assign(at, at + n);
        for (const uint8_t v : f.pixels)
            if (v > 15) return false;
    }
    if (!r.has(2)) return false;
    out.levels.resize(r.u16());
    if (out.levels.size() > 256 || r.left != out.levels.size() * 2) return false;
    for (LevelFigures& l : out.levels) {
        l.path = r.u8();
        l.speed = r.u8();
    }
    return true;
}

}  // namespace

bool load_tally(const uint8_t* bytes, size_t size, Tally& out, std::string& error) {
    out = Tally{};
    if (parse(Reader{bytes, size}, out)) return true;
    out = Tally{};
    error = "not a valid tally file";
    return false;
}

}  // namespace ws

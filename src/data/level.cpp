#include "data/level.hpp"

#include <cstring>

#include "data/reader.hpp"

namespace ws {

namespace {

constexpr int kMaxDimension = 1024;
constexpr unsigned kMaxTiles = 2048;

enum ChunkBit : unsigned {
    kInfo = 1, kPalt = 2, kTile = 4, kBlck = 8, kMapb = 16, kColl = 32, kSpwn = 64, kRequired = 127,
    kPhys = 128,  // optional, as are the three below
    kTrig = 256, kNext = 512, kExit = 1024,
};

// Parses one known chunk. INFO must precede MAPB and COLL.
bool parse_chunk(unsigned bit, Reader r, Level& out) {
    const size_t cells = static_cast<size_t>(out.width) * static_cast<size_t>(out.height);
    switch (bit) {
        case kInfo:
            if (r.left != 12) return false;
            out.width = r.u16();
            out.height = r.u16();
            out.start_x = r.i16();
            out.start_y = r.i16();
            out.goal_x = r.i16();
            out.goal_y = r.i16();
            return out.width >= 1 && out.width <= kMaxDimension && out.height >= 1 &&
                   out.height <= kMaxDimension;
        case kPalt:
            if (r.left != kLevelColours * 3) return false;
            for (LevelColour& c : out.palette) {
                c.r = r.u8();
                c.g = r.u8();
                c.b = r.u8();
            }
            return true;
        case kTile: {
            if (!r.has(2)) return false;
            const unsigned n = r.u16();
            if (n < 1 || n > kMaxTiles || r.left != size_t{n} * 64) return false;
            out.tiles.resize(n);
            for (auto& tile : out.tiles) {
                std::memcpy(tile.data(), r.take(64), 64);
                for (uint8_t v : tile)
                    if (v > 15) return false;
            }
            return true;
        }
        case kBlck: {
            if (!r.has(2)) return false;
            const unsigned n = r.u16();
            if (n < 1 || r.left != size_t{n} * 8) return false;
            out.blocks.resize(n);
            for (auto& block : out.blocks)
                for (uint16_t& cell : block) cell = r.u16();
            return true;
        }
        case kMapb:
            if (cells == 0 || r.left != cells * 2) return false;
            out.map.resize(cells);
            for (uint16_t& b : out.map) b = r.u16();
            return true;
        case kColl:
            if (cells == 0 || r.left != cells) return false;
            out.shapes.resize(cells);
            for (Shape& s : out.shapes) {
                const uint8_t v = r.u8();
                if (v > static_cast<uint8_t>(Shape::kHidden)) return false;
                s = static_cast<Shape>(v);
            }
            return true;
        case kSpwn: {
            if (!r.has(2)) return false;
            const unsigned n = r.u16();
            if (r.left != size_t{n} * 6) return false;
            out.spawns.resize(n);
            for (Spawn& s : out.spawns) {
                s.kind = r.u8();
                r.u8();
                s.x = r.i16();
                s.y = r.i16();
            }
            return true;
        }
        case kPhys: {
            if (r.left != size_t{kPhysicsFields} * 4) return false;
            Physics& p = out.physics;
            for (int32_t* field : {&p.walk_max, &p.walk_accel, &p.walk_decel, &p.turn_decel_right, &p.turn_decel,
                                   &p.run_max, &p.run_accel, &p.air_accel, &p.air_max, &p.air_friction,
                                   &p.air_overspeed_decel, &p.gravity, &p.gravity_jump_held, &p.max_fall,
                                   &p.jump_unit, &p.half_width, &p.height, &p.crouch_half_width, &p.crouch_height, &p.crawl_max,
                                   &p.crawl_accel, &p.crawl_overspeed_decel, &p.crawl_friction, &p.crawl_turn_decel}) {
                const uint32_t v = r.u32();
                // Keeps the simulation's 16.16 arithmetic far from overflow.
                if (v > (64u << 16)) return false;
                *field = static_cast<int32_t>(v);
            }
            return p.jump_unit <= (1 << 14) && p.half_width >= 1 && p.half_width <= 32 && p.height >= 8 &&
                   p.height <= 64 && p.crouch_half_width >= 1 && p.crouch_half_width <= 32 && p.crouch_height >= 8 &&
                   p.crouch_height <= p.height;
        }
        case kTrig: {
            if (!r.has(4)) return false;
            out.used_block = r.u16();
            const unsigned n = r.u16();
            if (r.left != size_t{n} * 12) return false;
            out.triggers.resize(n);
            for (size_t i = 0; i < n; ++i) {
                Trigger& t = out.triggers[i];
                t.cell = r.u32();
                const uint8_t kind = r.u8();
                r.u8();
                t.revealed = r.u16();
                t.under = r.u16();
                const uint8_t shape = r.u8();
                r.u8();
                if (kind > static_cast<uint8_t>(Block::kRubber) || shape > static_cast<uint8_t>(Shape::kHidden))
                    return false;
                if (i > 0 && t.cell <= out.triggers[i - 1].cell) return false;
                t.kind = static_cast<Block>(kind);
                t.under_shape = static_cast<Shape>(shape);
            }
            return true;
        }
        case kNext:
            if (r.left != 2) return false;
            out.next_level = r.u16();
            return true;
        case kExit: {
            if (!r.has(2)) return false;
            const unsigned n = r.u16();
            if (r.left != size_t{n} * 10) return false;
            out.exits.resize(n);
            for (Exit& e : out.exits) {
                e.cell = r.u32();
                e.level = r.u16();
                e.x = r.i16();
                e.y = r.i16();
            }
            return true;
        }
        default:
            return false;
    }
}

unsigned chunk_bit(const uint8_t* id) {
    static constexpr const char* kIds[] = {"INFO", "PALT", "TILE", "BLCK", "MAPB", "COLL", "SPWN", "PHYS", "TRIG", "NEXT", "EXIT"};
    for (unsigned i = 0; i < 11; ++i)
        if (std::memcmp(id, kIds[i], 4) == 0) return 1u << i;
    return 0;
}

}  // namespace

bool load_level(const uint8_t* bytes, size_t size, Level& out, std::string& error) {
    out = Level{};
    Reader r{bytes, size};
    if (!r.has(8) || std::memcmp(r.take(4), "WSLV", 4) != 0) {
        error = "not a .wsl file";
        return false;
    }
    if (r.u16() != 1) {
        error = "unsupported version";
        return false;
    }
    r.u16();

    unsigned seen = 0;
    while (r.left > 0) {
        if (!r.has(8)) {
            error = "truncated chunk header";
            return false;
        }
        const uint8_t* id = r.take(4);
        const uint32_t length = r.u32();
        if (!r.has(length)) {
            error = "truncated chunk";
            return false;
        }
        const Reader payload{r.take(length), length};
        const unsigned bit = chunk_bit(id);
        if (bit == 0) continue;
        if ((seen & bit) != 0 || !parse_chunk(bit, payload, out)) {
            error = "bad chunk " + std::string(reinterpret_cast<const char*>(id), 4);
            return false;
        }
        seen |= bit;
    }
    if ((seen & kRequired) != kRequired) {
        error = "missing chunk";
        return false;
    }

    for (const auto& block : out.blocks)
        for (uint16_t cell : block)
            if ((cell & 0x7FFu) >= out.tiles.size()) {
                error = "tile index out of range";
                return false;
            }
    for (uint16_t b : out.map)
        if (b >= out.blocks.size()) {
            error = "block index out of range";
            return false;
        }
    if (!out.triggers.empty() && out.used_block >= out.blocks.size()) {
        error = "block index out of range";
        return false;
    }
    for (const Trigger& t : out.triggers)
        if (t.cell >= out.map.size() || t.revealed >= out.blocks.size() || t.under >= out.blocks.size()) {
            error = "trigger out of range";
            return false;
        }
    for (const Exit& e : out.exits)
        if (e.cell >= out.map.size()) {
            error = "exit out of range";
            return false;
        }
    return true;
}

}  // namespace ws

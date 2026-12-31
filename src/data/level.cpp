#include "data/level.hpp"

#include <cstddef>
#include <algorithm>
#include <cstring>
#include <iterator>

#include "data/reader.hpp"

namespace ws {

namespace {

constexpr int kMaxDimension = 1024;
constexpr unsigned kMaxTiles = 2048;

enum ChunkBit : unsigned {
    kInfo = 1, kPalt = 2, kTile = 4, kBlck = 8, kMapb = 16, kColl = 32, kSpwn = 64, kRequired = 127,
    kPhys = 128,  // optional, as are the four below
    kTrig = 256, kNext = 512, kExit = 1024, kEnmy = 2048, kHurt = 4096, kHelm = 8192, kScpt = 16384, kBgnd = 32768, kTimd = 65536, kGrow = 131072, kSurf = 262144, kChng = 524288, kSpik = 1048576, kAnim = 2097152, kMusc = 4194304, kTrap = 8388608, kFxbk = 16777216, kWall = 33554432, kSlop = 67108864, kPlat = 134217728, kWobl = 268435456, kSlid = 536870912, kWthr = 1073741824,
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
            if (r.left != size_t{n} * 7) return false;
            out.spawns.resize(n);
            for (Spawn& s : out.spawns) {
                s.kind = r.u8();
                const uint8_t packed = r.u8();
                s.extra_hits = packed & 0x3F;
                s.pace = static_cast<uint8_t>(std::min(packed >> 6, 2));
                s.x = r.i16();
                s.y = r.i16();
                s.mode = r.u8();
                if (s.mode >= kSpawnModes) return false;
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
            if (!r.has(6)) return false;
            out.used_block = r.u16();
            out.second_block = r.u16();
            const unsigned n = r.u16();
            if (r.left != size_t{n} * 12) return false;
            out.triggers.resize(n);
            for (size_t i = 0; i < n; ++i) {
                Trigger& t = out.triggers[i];
                t.cell = r.u32();
                const uint8_t kind = r.u8();
                t.content = static_cast<uint8_t>(r.u8() & 15);
                t.revealed = r.u16();
                t.under = r.u16();
                const uint8_t shape = r.u8();
                t.two_hits = (r.u8() & 1) != 0;
                if (kind > static_cast<uint8_t>(Block::kCountdown) || shape > static_cast<uint8_t>(Shape::kHidden))
                    return false;
                if (i > 0 && t.cell <= out.triggers[i - 1].cell) return false;
                t.kind = static_cast<Block>(kind);
                t.under_shape = static_cast<Shape>(shape);
            }
            return true;
        }
        case kHelm: {
            if (r.left != 10 * 4 * 4) return false;
            Physics& p = out.physics;
            for (size_t i = 0; i < 10; ++i) {
                p.helmet_jump[i] = static_cast<int32_t>(r.u32());
                p.helmet_air_accel[i] = static_cast<int32_t>(r.u32());
                p.helmet_air_max[i] = static_cast<int32_t>(r.u32());
                p.helmet_half[i] = static_cast<int32_t>(r.u32());
                if (p.helmet_half[i] < 0 || p.helmet_half[i] > 32) return false;
                if (p.helmet_jump[i] < 0 || p.helmet_jump[i] > (1 << 14) || p.helmet_air_accel[i] < 0 ||
                    p.helmet_air_accel[i] > (1 << 20) || p.helmet_air_max[i] < 0 || p.helmet_air_max[i] > (16 << 16))
                    return false;
            }
            return true;
        }
        case kScpt: {
            if (!r.has(4)) return false;
            const size_t n = r.u32();
            if (n > (1u << 16) || r.left != n * 4) return false;
            out.scripts.resize(n);
            for (int32_t& v : out.scripts) {
                v = static_cast<int32_t>(r.u32());
                if (v < -(1 << 22) || v > (1 << 22)) return false;
            }
            return true;
        }
        case kHurt: {
            if (!r.has(4)) return false;
            const size_t n = r.u32();
            if (r.left != n * 4) return false;
            out.hurting.resize(n);
            for (size_t i = 0; i < n; ++i) {
                out.hurting[i] = r.u32();
                if (i > 0 && out.hurting[i] <= out.hurting[i - 1]) return false;
            }
            return true;
        }
        case kBgnd: {
            Background& b = out.background;
            if (!r.has(4)) return false;
            b.width = r.u16();
            b.height = r.u16();
            const size_t n = static_cast<size_t>(b.width) * static_cast<size_t>(b.height);
            if (b.width < 1 || b.width > 1024 || b.height < 1 || b.height > 1024 ||
                r.left != n * 2 + static_cast<size_t>(b.height))
                return false;
            b.cells.resize(n);
            for (uint16_t& cell : b.cells) cell = r.u16();
            b.speed.resize(static_cast<size_t>(b.height));
            for (uint8_t& speed : b.speed) {
                speed = r.u8();
                if (speed > 18) return false;
            }
            return true;
        }
        case kTimd: {
            if (!r.has(2)) return false;
            out.timed.resize(r.u16());
            for (TimedBlocks& t : out.timed) {
                if (!r.has(12)) return false;
                t.timer = r.u16();
                t.state = r.u16();
                t.on = r.u16();
                t.off = r.u16();
                t.block = r.u16();
                const unsigned n = r.u16();
                if (n < 1 || !r.has(size_t{n} * 6)) return false;  // a wait of 0 wraps round: 65536 frames, as in the game
                t.cells.resize(n);
                for (TimedCell& cell : t.cells) {
                    cell.cell = r.u32();
                    cell.hidden = r.u16();
                }
            }
            return r.left == 0;
        }
        case kChng:
            for (std::vector<ChangeStep>& steps : out.change) {
                if (!r.has(2)) return false;
                const unsigned n = r.u16();
                if (n > 255 || !r.has(size_t{n} * 2)) return false;
                steps.resize(n);
                for (ChangeStep& s : steps) {
                    s.flags = r.u8();
                    s.frame = r.u8();
                }
            }
            return r.left == 0;
        case kSlop: {
            if (r.left != 2 * 13 * 4) return false;
            bool ok = true;
            const auto next = [&r, &ok] {
                const auto v = static_cast<int32_t>(r.u32());
                ok = ok && v >= -0x100000 && v <= 0x100000;
                return v;
            };
            for (size_t group = 0; group < 2; ++group) {
                for (int32_t& field : out.slopes.limits[group]) field = next();
                for (SlopePace& pace : out.slopes.pace[group]) {
                    pace.up_max = next();
                    pace.up_accel = next();
                    pace.down_max = next();
                    pace.down_accel = next();
                }
            }
            out.has_slopes = true;
            return ok;
        }
        case kSurf: {
            if (r.left != (9 * 7 + 3 * 5) * 4) return false;
            const auto read = [&r](auto& tables) {
                for (auto& table : tables)
                    for (int32_t& field : table) {
                        const uint32_t v = r.u32();
                        if (v > 0x100000) return false;
                        field = static_cast<int32_t>(v);
                    }
                return true;
            };
            out.has_surfaces = true;
            return read(out.surfaces.ground) && read(out.surfaces.crawl);
        }
        case kAnim: {
            if (!r.has(2)) return false;
            out.colour_period = r.u8();
            const unsigned n = r.u8();
            if (n > 8) return false;
            out.tile_tracks.resize(n);
            for (TileTrack& t : out.tile_tracks) {
                if (!r.has(4)) return false;
                const size_t tiles = r.u16(), steps = r.u16();
                if (tiles < 1 || tiles > 64 || steps < 1 || steps > 16 || !r.has(2 * (tiles + steps) + steps * tiles * 64))
                    return false;
                t.tiles.resize(tiles);
                for (uint16_t& v : t.tiles) v = r.u16();
                t.ticks.resize(steps);
                for (uint16_t& v : t.ticks) {
                    v = r.u16();
                    if (v == 0) return false;
                }
                const uint8_t* at = r.take(steps * tiles * 64);
                t.pixels.assign(at, at + steps * tiles * 64);
                for (const uint8_t v : t.pixels)
                    if (v > 15) return false;
            }
            if (!r.has(1)) return false;
            out.wave_kind = r.u8();
            if (out.wave_kind != 0) {
                if (out.wave_kind > 2 || !r.has(6)) return false;
                out.wave_line = r.u16();
                out.wave_lines = r.u16();
                const size_t size = r.u16();
                // the phase takes up to 63 entries before the line's own
                if (out.wave_lines > 64 || size < 64 || size > 256 || !r.has(size)) return false;
                if (size < (out.wave_kind == 1 ? 63u : 48u) + static_cast<size_t>(out.wave_lines))
                    return false;
                out.wave.resize(size);
                for (int8_t& v : out.wave) v = static_cast<int8_t>(r.u8());
            }
            return r.left == 0;
        }
        case kMusc:
            if (r.left != 2) return false;
            out.music = r.u8();
            out.music_tempo = r.u8();
            return true;
        case kPlat: {
            if (r.left < 2) return false;
            const size_t n = r.u16();
            if (r.left < n * 26) return false;
            out.platforms.resize(n);
            for (Platform& p : out.platforms) {
                if (r.left < 26) return false;
                p.x0 = r.u16();
                p.y0 = r.u16();
                p.left = r.u16();
                p.right = r.u16();
                p.top = r.u16();
                p.bottom = r.u16();
                p.width = r.u8();
                p.height = r.u8();
                p.shape = r.u8();
                p.behaviour = r.u8();
                for (uint16_t& b : p.blocks) b = r.u16();
                const size_t legs = r.u16();
                p.loop = r.u16();
                if (p.width < 1 || p.height < 1 || p.shape > 6 || p.behaviour > Platform::kCompanion) return false;
                if (r.left < legs * 10 || (legs != 0 && static_cast<size_t>(p.loop) >= legs)) return false;
                p.legs.resize(legs);
                for (PlatformLeg& leg : p.legs) {
                    leg.frames = r.u16();
                    leg.vx = static_cast<int32_t>(r.u32());
                    leg.vy = static_cast<int32_t>(r.u32());
                }
            }
            return r.left == 0;
        }
        case kTrap: {
            if (r.left < 2) return false;
            const size_t n = r.u16();
            if (r.left < n * 9) return false;
            out.traps.resize(n);
            for (Trap& t : out.traps) {
                t.x = r.u16();
                t.y = r.u16();
                t.ball = r.u8() != 0;
                t.length = r.u16();
                t.delay = r.u16();
            }
            for (std::vector<uint8_t>* list : {&out.trap_art.emerge, &out.trap_art.retract}) {
                if (r.left < 2) return false;
                list->resize(r.u16());
                if (r.left < list->size() || list->empty()) return false;
                for (uint8_t& picture : *list)
                    if ((picture = r.u8()) >= kTrapPictures) return false;
            }
            if (r.left < 2) return false;
            out.trap_art.flight.resize(r.u16());
            if (out.trap_art.flight.empty() || r.left != out.trap_art.flight.size() * 3 + kTrapPictures * 4) return false;
            for (TrapArt::Flight& f : out.trap_art.flight) {
                f.picture = r.u8();
                f.y = static_cast<int16_t>(r.u16());
                if (f.picture >= kTrapPictures) return false;
            }
            for (TrapArt::Box& b : out.trap_art.boxes) {
                b.height = r.u16();
                b.top = static_cast<int8_t>(r.u8());
                b.bottom = static_cast<int8_t>(r.u8());
            }
            return true;
        }
        case kSpik:
            if (r.left != 40) return false;
            out.spike_pictures.resize(20);
            for (uint16_t& v : out.spike_pictures) v = r.u16();
            return true;
        case kFxbk: {
            if (r.left != 6) return false;
            out.grow_pictures[0] = r.u16();
            out.grow_pictures[1] = r.u16();
            out.count_picture = r.u16();
            const int blocks = static_cast<int>(out.blocks.size());
            return out.grow_pictures[0] < blocks && out.grow_pictures[1] < blocks && out.count_picture < blocks;
        }
        case kWobl: {
            if (r.left != 8) return false;
            for (int& picture : out.wobble_pictures) picture = r.u16();
            for (const int picture : out.wobble_pictures)
                if (picture >= static_cast<int>(out.blocks.size())) return false;
            return true;
        }
        case kWthr: {
            constexpr size_t kRain = WeatherArt::kRainSide * WeatherArt::kRainSide;
            constexpr size_t kStoneArt = (WeatherArt::kStones + 1) * 256 + 24 * 24;
            if (r.left != 2 + 2 * (1 + 7 + 15 + 1 + 7 + 8) + kRain + kStoneArt) return false;
            WeatherArt& art = out.weather_art;
            art.effect = r.u8();
            art.storm = r.u8() != 0;
            art.night_sky = r.u16();
            for (uint16_t& word : art.night_far) word = r.u16();
            for (uint16_t& word : art.night_near) word = r.u16();
            art.bolt_sky = r.u16();
            for (uint16_t& word : art.bolt_far) word = r.u16();
            for (uint16_t& word : art.drops) word = r.u16();
            art.rain.resize(kRain);
            for (uint8_t& pixel : art.rain) pixel = r.u8();
            art.stones.resize(kStoneArt);
            for (uint8_t& pixel : art.stones) pixel = r.u8();
            return art.effect == 2 || art.effect == 3;
        }
        case kSlid: {
            if (r.left != 10) return false;
            for (int& picture : out.slider_pictures) picture = r.u16();
            for (const int picture : out.slider_pictures)
                if (picture >= static_cast<int>(out.blocks.size())) return false;
            return true;
        }
        case kWall: {
            const size_t pictures = Level::kWallPictures * Level::kWallSize * Level::kWallSize;
            if (r.left != 1 + pictures) return false;
            out.wall = r.u8();
            out.wall_pictures.resize(pictures);
            for (uint8_t& p : out.wall_pictures) p = r.u8() & 15u;
            return out.wall == 1 || out.wall == 2;
        }
        case kGrow:
            if (r.left != 2) return false;
            out.empty_block = r.u16();
            return true;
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
        case kEnmy: {
            if (!r.has(10)) return false;
            out.health = r.u16();
            out.invulnerable_ticks = r.u16();
            out.stomp_speed = static_cast<int32_t>(r.u32());
            const unsigned n = r.u16();
            if (out.health < 1 || out.health > 99 || out.stomp_speed < 0 || out.stomp_speed > (32 << 16) || n > 64 ||
                r.left != size_t{n} * 988)
                return false;
            out.enemy_kinds.resize(n);
            for (EnemyKind& k : out.enemy_kinds) {
                k.kind = r.u8();
                k.variant = r.u8();
                k.speed = static_cast<int32_t>(r.u32());
                k.fast_speed = static_cast<int32_t>(r.u32());
                k.half = r.u16();
                k.height = r.u16();
                k.box_x = r.i16();
                k.box_y = r.i16();
                k.box_w = r.i16();
                k.box_h = r.i16();
                k.turn_first = r.u16();
                k.turn_second = r.u16();
                k.hurt_ticks = r.u16();
                k.die_ticks = r.u16();
                k.attack_first = r.u16();
                k.attack_period = r.u16();
                k.attack_ticks = r.u16();
                k.reach = r.i16();
                k.attack_x = r.i16();
                k.attack_y = r.i16();
                k.attack_w = r.i16();
                k.attack_h = r.i16();
                k.flags = r.u8();
                const uint8_t style = r.u8();
                if (style > static_cast<uint8_t>(EnemyStyle::kFace)) return false;
                k.style = static_cast<EnemyStyle>(style);
                k.fastest_speed = static_cast<int32_t>(r.u32());
                k.fall_accel = static_cast<int32_t>(r.u32());
                k.max_fall = static_cast<int32_t>(r.u32());
                k.head_lift = r.i16();
                k.shot_period = r.u16();
                k.shot_period_fast = r.u16();
                k.shot_delay = r.u16();
                k.shot_speed = static_cast<int32_t>(r.u32());
                k.shot_dx = r.i16();
                k.shot_dy = r.i16();
                k.shot_x = r.i16();
                k.shot_y = r.i16();
                k.shot_w = r.i16();
                k.shot_h = r.i16();
                for (int32_t& v : k.param) {
                    v = static_cast<int32_t>(r.u32());
                    if (v < -(1 << 22) || v > (1 << 22)) return false;
                }
                for (int32_t& v : k.path) {
                    v = static_cast<int32_t>(r.u32());
                    if (v < -(1 << 22) || v > (1 << 22)) return false;
                }
                for (uint8_t& v : k.cues) v = r.u8();
                if (k.attack_ticks != 0 && (k.attack_first < 1 || k.attack_period < 1 || k.attack_w < 1 || k.attack_h < 1))
                    return false;
                const auto speed_ok = [](int32_t v) { return v >= 0 && v <= (16 << 16); };
                if (!speed_ok(k.speed) || !speed_ok(k.fast_speed) || !speed_ok(k.fastest_speed) || !speed_ok(k.shot_speed) ||
                    k.fall_accel < 1 || k.fall_accel > (4 << 16) || k.max_fall < 1 || k.max_fall > (32 << 16) || k.half < 1 || k.half > 64 || k.height < 1 ||
                    k.height > 128 || k.box_w < 1 || k.box_h < 1 || (k.turn_first != 0 && k.turn_second < 1) ||
                    k.hurt_ticks < 1 || k.die_ticks < 1)
                    return false;
                if (k.shot_period != 0 && (k.shot_period_fast < 1 || k.shot_w < 1 || k.shot_h < 1)) return false;
            }
            return true;
        }
        default:
            return false;
    }
}

unsigned chunk_bit(const uint8_t* id) {
    static constexpr const char* kIds[] = {"INFO", "PALT", "TILE", "BLCK", "MAPB", "COLL", "SPWN", "PHYS", "TRIG", "NEXT", "EXIT", "ENMY", "HURT", "HELM", "SCPT", "BGND", "TIMD", "GROW", "SURF", "CHNG", "SPIK", "ANIM", "MUSC", "TRAP", "FXBK", "WALL", "SLOP", "PLAT", "WOBL", "SLID", "WTHR"};
    for (unsigned i = 0; i < std::size(kIds); ++i)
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
    for (uint16_t cell : out.background.cells)
        if ((cell & 0x7FFu) >= out.tiles.size()) {
            error = "tile index out of range";
            return false;
        }
    for (const TileTrack& t : out.tile_tracks)
        for (const uint16_t id : t.tiles)
            if (id >= out.tiles.size()) {
                error = "tile index out of range";
                return false;
            }
    for (uint16_t b : out.map)
        if (b >= out.blocks.size()) {
            error = "block index out of range";
            return false;
        }
    if (!out.triggers.empty() && (out.used_block >= out.blocks.size() || out.second_block >= out.blocks.size())) {
        error = "block index out of range";
        return false;
    }
    if (!out.hurting.empty() && out.hurting.back() >= out.map.size()) {
        error = "hurting cell out of range";
        return false;
    }
    for (const Trigger& t : out.triggers)
        if (t.cell >= out.map.size() || t.revealed >= out.blocks.size() || t.under >= out.blocks.size()) {
            error = "trigger out of range";
            return false;
        }
    if (out.empty_block >= static_cast<int>(out.blocks.size())) {
        error = "block index out of range";
        return false;
    }
    for (const Platform& p : out.platforms)
        for (const uint16_t b : p.blocks)
            if (b >= out.blocks.size()) {
                error = "platform picture out of range";
                return false;
            }
    for (const TimedBlocks& t : out.timed)
        for (const TimedCell& cell : t.cells)
            if (cell.cell >= out.map.size() || cell.hidden >= out.blocks.size() || t.block >= out.blocks.size()) {
                error = "timed block out of range";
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

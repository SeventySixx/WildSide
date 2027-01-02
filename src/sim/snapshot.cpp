#include "sim/snapshot.hpp"

#include <cstddef>
#include <array>
#include <type_traits>
#include <utility>

#include "core/hash.hpp"

namespace ws {

namespace {

// Every struct is listed field by field through a structured binding, which stops compiling when a member is added:
// nothing can be left out of a saved game by forgetting it here.
template <class A> void fields(A& a, Enemy& v) {
    auto& [spared, spared_wait, flash, seen_hits, quick, deflects, home, wait, state, kind, right, falling, second_leg, stopped, stood, pinned, pace, head_right, side,
           crawler, born, thrown, drop_y, floor_y, stage, pose, pose_age, vx, goal_x, goal_y, anchor_y, acc_x, acc_y, step,
           hits, turn_timer, timer, attack_timer, age, x, y, vy] = v;
    a(deflects, home, wait, state, kind, right, falling, second_leg, stopped, stood, pinned, pace, head_right, side, crawler,
      born, thrown, drop_y, floor_y, stage, pose, pose_age, vx, goal_x, goal_y, anchor_y, acc_x, acc_y, step, hits,
      turn_timer, timer, attack_timer, age, x, y, vy);
    if (a.extras) a(spared, spared_wait, quick);
}

template <class A> void fields(A& a, Shot& v) {
    auto& [kind, look, mirrored, box_x, box_y, box_w, box_h, age, life, guide, coast, heading, frame, owner, x, y, vx, vy] = v;
    a(kind, look, mirrored, box_x, box_y, box_w, box_h, age, life, guide, coast, heading, frame, owner, x, y, vx, vy);
}

template <class A> void fields(A& a, Attack& v) {
    auto& [kind, mirrored, box_x, box_y, box_w, box_h, age, bounces, x, y, vx, vy] = v;
    a(kind, mirrored, box_x, box_y, box_w, box_h, age, bounces, x, y, vx, vy);
}

template <class A> void fields(A& a, Chip& v) {
    auto& [kind, art, hits, slope, mirrored, age, x, y, vx, vy] = v;
    a(kind, art, hits, slope, mirrored, age, x, y, vx, vy);
}

template <class A> void fields(A& a, Item& v) {
    auto& [kind, age, wait, x, y, vy, vx] = v;  // vx comes at the end of a saved game, with what two together add
    a(kind, age, wait, x, y, vy);
}

template <class A> void fields(A& a, Peek& v) {
    auto& [cell, was, age] = v;
    a(cell, was, age);
}

template <class A> void fields(A& a, World::Drilled& v) {
    auto& [cell, right] = v;
    a(cell, right);
}

template <class A> void fields(A& a, Rng& v) { a(v.state); }

// Not among a player's fields: it comes at the end of a saved game, and only when there is something to say.
template <class A> void fields(A& a, Gem& v) {
    auto& [x, y, vx, vy, radius, sx, sy, trail, angle, size, state] = v;
    a(x, y, vx, vy, radius, sx, sy, trail, angle, size, state);
}

template <class A> void fields(A& a, DiamondPower& v) {
    auto& [index, timer, count, gems] = v;
    a(index, timer, count, gems);
}

// The second of two playing together (the first is written with the world, in the order below).
template <class A> void fields(A& a, Player& v) {
    auto& [x, y, vx, vy, on_ground, crouching, facing_left, action, anim_phase, exit_timer, health, hurt_timer, dead,
        dying, gone, latched, struck, touching, touched_before, bounce, bounce_x, bounce_y, helmet, picked, change_from,
        change_age, change_length, last_input, stale_input, walking, prev_special, pose, pose_age, spinning, attacks,
        diamond_power, diamonds, health_bonus, mask_bonus, air_jumped, on_mate, against_wall, riding, landing_vy, wants_ledge, stalled, nudge,
        changing_stance, kicked_off, hovered, thrust, surface, charge, lift, flipped, flipping, climbing, climb_accel,
        climb_phase, hoisting, spin_phase, prev_jump, look_down] = v;
    a(x, y, vx, vy, on_ground, crouching, facing_left, action, anim_phase, exit_timer, health, hurt_timer, dead, dying,
      gone, latched, struck, touching, touched_before, bounce, bounce_x, bounce_y, helmet, picked, change_from, change_age,
      change_length, last_input, stale_input, walking, prev_special, pose, pose_age, spinning, attacks, against_wall, riding,
      landing_vy, wants_ledge, stalled, nudge, changing_stance, kicked_off, hovered, thrust, surface, charge, lift, flipped,
      flipping, climbing, climb_accel, climb_phase, hoisting, spin_phase, prev_jump, look_down);
}

template <class A> void fields(A& a, Burst& v) {
    auto& [x, y, age] = v;
    a(x, y, age);
}

template <class A> void fields(A& a, World& v) {
    // Two bindings, so that a field added to either cannot be left out; the order below is that of saved games.
    auto& [x, y, vx, vy, on_ground, crouching, facing_left, action, anim_phase, exit_timer, health, hurt_timer, dead,
        dying, gone, latched, struck, touching, touched_before, bounce, bounce_x, bounce_y, helmet, picked, change_from,
        change_age, change_length, last_input, stale_input, walking, prev_special, pose, pose_age, spinning, attacks,
        diamond_power, diamonds, health_bonus, mask_bonus, air_jumped, on_mate, against_wall, riding, landing_vy, wants_ledge, stalled, nudge,
        changing_stance, kicked_off, hovered, thrust, surface, charge, lift, flipped, flipping, climbing, climb_accel,
        climb_phase, hoisting, spin_phase, prev_jump, look_down] = static_cast<Player&>(v);
    auto& [helmets_found, peeks, frame, finished, warp, to_level, to_point, to_x, to_y, enemies, shots, arriving, lives, continues,
        time_left, was_hit, took_item, play_ticks, game_over, score, items, events, place, emptied, hard_two, hacks, view_width, motor, loops, cues, partner_cues, changes,
        chips, drilled, camera_x, camera_y, wall_x, wall_speed, rng] = static_cast<Match&>(v);
    a(peeks, frame, x, y, vx, vy, on_ground, crouching, facing_left, action, anim_phase, finished, exit_timer, to_level,
      to_point, to_x, to_y, enemies, shots, health, hurt_timer, dead, dying, gone, latched, struck, touching, touched_before,
      bounce, bounce_x, bounce_y, helmet, picked, change_from, change_age, change_length, last_input, stale_input, walking,
      diamonds, prev_special, pose, pose_age, spinning, attacks, arriving, against_wall, riding, landing_vy, wants_ledge,
      stalled, nudge, changing_stance, kicked_off, hovered, thrust, surface, charge, lift, flipped, flipping, climbing,
      climb_accel, climb_phase, hoisting, lives, continues, time_left, was_hit, took_item, play_ticks, game_over, score,
      items, events, place, emptied, motor, spin_phase, cues, changes, chips, drilled, prev_jump, camera_x, camera_y, wall_x,
      wall_speed, look_down, rng);
}

template <class A> void fields(A& a, Trigger& v) {
    auto& [cell, kind, under_shape, revealed, content, two_hits, under] = v;
    a(cell, kind, under_shape, revealed, content, two_hits, under);
}

template <class A> void fields(A& a, Shard& v) {
    auto& [x, y, bx, by, timer, dir] = v;
    a(x, y, bx, by, timer, dir);
}

template <class A> void fields(A& a, Slide& v) {
    auto& [block, picture, x, y, dir] = v;
    a(block, picture, x, y, dir);
}

template <class A> void fields(A& a, Crumble& v) {
    auto& [block, picture, age] = v;
    a(block, picture, age);
}

template <class A> void fields(A& a, Debris& v) {
    auto& [x, y, dir, ice, age] = v;
    a(x, y, dir, ice, age);
}

template <class A> void fields(A& a, Bump& v) {
    auto& [cell, picture, kind, age] = v;
    a(cell, picture, kind, age);
}

template <class A> void fields(A& a, BlockShow& v) {
    auto& [block, kind, age] = v;
    a(block, kind, age);
}

template <class A> void fields(A& a, Lid& v) {
    auto& [x, y, vy, moves] = v;
    a(x, y, vy, moves);
}

template <class A> void fields(A& a, Spiker& v) {
    auto& [cell, sides, state, timer, count] = v;
    a(cell, sides, state, timer, count);
}

template <class A> void fields(A& a, Trap& v) {
    auto& [x, y, ball, length, delay, phase, t, step, size, beats, other_head, shrinking] = v;
    a(x, y, ball, length, delay, phase, t, step, size, beats, other_head, shrinking);
}

template <class A> void fields(A& a, PlatformLeg& v) {
    auto& [frames, vx, vy] = v;
    a(frames, vx, vy);
}

template <class A> void fields(A& a, Platform& v) {
    auto& [x0, y0, left, right, top, bottom, width, height, shape, behaviour, blocks, legs, loop, alive, phase, x, y, vx, vy,
           last_vy, leg, frames_left] = v;
    a(x0, y0, left, right, top, bottom, width, height, shape, behaviour, blocks, legs, loop, alive, phase, x, y, vx, vy,
      last_vy, leg, frames_left);
}

template <class A> void fields(A& a, TimedCell& v) {
    auto& [cell, hidden] = v;
    a(cell, hidden);
}

template <class A> void fields(A& a, TimedBlocks& v) {
    auto& [timer, state, on, off, block, cells] = v;
    a(timer, state, on, off, block, cells);
}

template <class A> void fields(A& a, HailPiece& v) {
    auto& [x, y, timer, frame, live] = v;
    a(x, y, timer, frame, live);
}

// Not among a level's fields below: it comes at the end of a saved game, and only for levels that have weather.
template <class A> void fields(A& a, WeatherState& v) {
    auto& [ticks, bolt, hail_wait, hail_on, spawn_wait, stones, splinters] = v;
    a(ticks, bolt, hail_wait, hail_on, spawn_wait, stones, splinters);
}

template <class A> void fields(A& a, LevelState& v) {
    auto& [start_x, start_y, half_width, platform_cursor, spike_px, spike_py, map, shapes, triggers, shards, slides,
           crumbling, bumps, debris, shows, lids, spikers, traps, weather, platforms, timed] = v;
    a(start_x, start_y, half_width, platform_cursor, spike_px, spike_py, map, shapes, triggers, shards, slides, crumbling,
      bumps, debris, shows, lids, spikers, traps, platforms, timed);
}

template <class T> struct IsVector : std::false_type {};
template <class T> struct IsVector<std::vector<T>> : std::true_type {};
template <class T> struct IsStdArray : std::false_type {};
template <class T, size_t N> struct IsStdArray<std::array<T, N>> : std::true_type {};

// Numbers little-endian in their own width, vectors with their length before them.
struct Writer {
    std::vector<uint8_t> out;
    bool extras = false;  // write what version 3 adds to the creatures

    void number(uint64_t value, size_t bytes) {
        for (size_t i = 0; i < bytes; ++i) out.push_back(static_cast<uint8_t>(value >> (8 * i)));
    }
    template <class T> void one(T& v) {
        if constexpr (std::is_same_v<T, bool>) number(v ? 1 : 0, 1);
        else if constexpr (std::is_enum_v<T>) number(static_cast<uint64_t>(v), sizeof(T));
        else if constexpr (std::is_integral_v<T>) number(static_cast<uint64_t>(v), sizeof(T));
        else if constexpr (std::is_same_v<T, Fixed>) number(static_cast<uint64_t>(v.raw), 4);
        else if constexpr (IsVector<T>::value) {
            number(v.size(), 4);
            for (auto& e : v) one(e);
        } else if constexpr (std::is_array_v<T> || IsStdArray<T>::value) {
            for (auto& e : v) one(e);
        } else {
            fields(*this, v);
        }
    }
    template <class... T> void operator()(T&... v) { (one(v), ...); }
};

struct Reader {
    const uint8_t* at;
    const uint8_t* end;
    bool good = true;
    bool extras = false;

    uint64_t number(size_t bytes) {
        if (static_cast<size_t>(end - at) < bytes) {
            good = false;
            at = end;
            return 0;
        }
        uint64_t value = 0;
        for (size_t i = 0; i < bytes; ++i) value |= static_cast<uint64_t>(at[i]) << (8 * i);
        at += bytes;
        return value;
    }
    template <class T> void one(T& v) {
        if constexpr (std::is_same_v<T, bool>) v = number(1) != 0;
        else if constexpr (std::is_enum_v<T>) v = static_cast<T>(number(sizeof(T)));
        else if constexpr (std::is_integral_v<T>) v = static_cast<T>(number(sizeof(T)));
        else if constexpr (std::is_same_v<T, Fixed>) v.raw = static_cast<int32_t>(number(4));
        else if constexpr (IsVector<T>::value) {
            const uint64_t count = number(4);
            // each element takes a byte at least: a longer count is a broken file
            if (count > static_cast<uint64_t>(end - at)) {
                good = false;
                at = end;
                return;
            }
            v.resize(static_cast<size_t>(count));
            for (auto& e : v) one(e);
        } else if constexpr (std::is_array_v<T> || IsStdArray<T>::value) {
            for (auto& e : v) one(e);
        } else {
            fields(*this, v);
        }
    }
    template <class... T> void operator()(T&... v) { (one(v), ...); }
};

constexpr uint32_t kMagic = 0x56535357;  // "WSSV"
// 1: a game of one, or of two taking turns, as 0.6.0 writes and reads it. 2: the same followed by what two playing
// together add. 3: as 2, each creature also with its spared blow (2 is still read).
constexpr uint32_t kVersion = 1, kVersionTwo = 2, kVersionTogether = 3;
// Added to a version when the weather of the seats follows.
constexpr uint32_t kWithWeather = 0x100;
// And this when the diamond power's effects and gifts follow, after the weather.
constexpr uint32_t kWithPower = 0x200;
// And this when the second player's diamonds, their boxes and the thrown diamonds follow, last (two together).
constexpr uint32_t kWithSplit = 0x400;
// And this when the helmets found so far follow, last.
constexpr uint32_t kWithFound = 0x800;
// And this when the hit points of the mask hack follow, last.
constexpr uint32_t kWithMask = 0x1000;

template <class A> void seat(A& a, SavedSeat& s) { a(s.level_number, s.state.world, s.state.level); }

template <class A> void together(A& a, World& w) {
    a(*w.partner, w.bubble, w.swapped, w.bursts, w.look, w.glide, w.partner_spike);
}

bool has_power(const Player& p) { return p.diamond_power.index != 0 || p.health_bonus != 0; }

bool has_power(const SaveGame& s) {
    const World& w = s.seat.state.world;
    return w.warp != 0 || has_power(w) || (w.partner && has_power(*w.partner)) || (s.two_players && has_power(s.other.state.world));
}

template <class A> void powers(A& a, SaveGame& s) {
    const auto one = [&](Player& p) { a(p.diamond_power, p.health_bonus); };
    one(s.seat.state.world);
    if (s.seat.state.world.partner) one(*s.seat.state.world.partner);
    if (s.two_players) one(s.other.state.world);
    a(s.seat.state.world.warp);
}

template <class A> void split(A& a, SaveGame& s) {
    World& w = s.seat.state.world;
    a(w.partner->diamonds, w.second_boxes);
    for (Item& it : w.items) a(it.vx);
}

template <class A> void found(A& a, SaveGame& s) {
    a(s.seat.state.world.helmets_found);
    if (s.two_players) a(s.other.state.world.helmets_found);
}

bool has_mask(const SaveGame& s) {
    const World& w = s.seat.state.world;
    return w.mask_bonus != 0 || (w.partner && w.partner->mask_bonus != 0) ||
           (s.two_players && s.other.state.world.mask_bonus != 0);
}

template <class A> void masks(A& a, SaveGame& s) {
    a(s.seat.state.world.mask_bonus);
    if (s.seat.state.world.partner) a(s.seat.state.world.partner->mask_bonus);
    if (s.two_players) a(s.other.state.world.mask_bonus);
}

// Those worn count as found: all there is to know of a saved game from before.
void count_worn(World& w) {
    if (w.helmet != 0) w.helmets_found |= static_cast<uint16_t>(1u << w.helmet % 10);
    if (w.partner && w.partner->helmet != 0) w.helmets_found |= static_cast<uint16_t>(1u << w.partner->helmet % 10);
}

template <class A> void body(A& a, SaveGame& s) {
    a(s.year, s.month, s.day, s.hour, s.minute, s.picture_width, s.picture_height, s.picture, s.two_players, s.player);
    seat(a, s.seat);
    if (s.two_players) seat(a, s.other);
}

uint32_t checksum(const uint8_t* bytes, size_t size) {
    Hasher h;
    h.add_bytes(bytes, size);
    return static_cast<uint32_t>(h.value());
}

}  // namespace

Snapshot take_snapshot(const World& world, const Level& level) {
    return {world,
            {level.start_x, level.start_y, level.physics.half_width, static_cast<uint32_t>(level.platform_cursor),
             level.spike_px, level.spike_py, level.map, level.shapes, level.triggers, level.shards, level.slides,
             level.crumbling, level.bumps, level.debris, level.shows, level.lids, level.spikers, level.traps,
             level.weather, level.platforms, level.timed}};
}

void restore_snapshot(const Snapshot& snapshot, World& world, Level& level) {
    world = snapshot.world;
    world.events = 0;
    world.cues.clear();
    world.partner_cues.clear();
    const LevelState& s = snapshot.level;
    level.start_x = s.start_x;
    level.start_y = s.start_y;
    level.physics.half_width = s.half_width;
    level.platform_cursor = s.platform_cursor;
    level.spike_px = s.spike_px;
    level.spike_py = s.spike_py;
    level.map = s.map;
    level.shapes = s.shapes;
    level.triggers = s.triggers;
    level.shards = s.shards;
    level.slides = s.slides;
    level.crumbling = s.crumbling;
    level.bumps = s.bumps;
    level.debris = s.debris;
    level.shows = s.shows;
    level.lids = s.lids;
    level.spikers = s.spikers;
    level.traps = s.traps;
    level.weather = s.weather;
    level.platforms = s.platforms;
    level.timed = s.timed;
}

bool snapshot_fits(const Snapshot& snapshot, const Level& level) {
    const LevelState& s = snapshot.level;
    const World& w = snapshot.world;
    const size_t cells = level.map.size();
    if (s.map.size() != cells || s.shapes.size() != level.shapes.size() || s.platforms.size() != level.platforms.size() ||
        s.traps.size() != level.traps.size() || s.timed.size() != level.timed.size())
        return false;
    for (const uint16_t block : s.map)
        if (block >= level.blocks.size()) return false;
    for (const Trigger& t : s.triggers)
        if (t.cell >= cells) return false;
    for (const Enemy& e : w.enemies)
        if (e.kind >= level.enemy_kinds.size() || (e.home != Enemy::kNoHome && e.home >= level.spawns.size())) return false;
    for (const Shot& shot : w.shots)
        if (shot.kind >= level.enemy_kinds.size()) return false;
    for (const Peek& p : w.peeks)
        if (p.cell >= cells) return false;
    const auto fits = [&](const Player& p) {
        return p.helmet < 10 && p.change_from < 10 && p.riding >= -static_cast<int64_t>(s.lids.size()) &&
               p.riding <= static_cast<int64_t>(level.platforms.size());
    };
    return fits(w) && (!w.partner || fits(*w.partner));
}

std::vector<uint8_t> write_save(const SaveGame& save) {
    Writer w;
    w.number(kMagic, 4);
    const bool two = save.seat.state.world.partner.has_value();
    const bool weather = save.seat.state.level.weather.ticks != 0 || (save.two_players && save.other.state.level.weather.ticks != 0);
    const bool finds = save.seat.state.world.helmets_found != 0 || (save.two_players && save.other.state.world.helmets_found != 0);
    w.number((finds ? kWithFound : 0) | (two ? kVersionTogether : kVersion) | (weather ? kWithWeather : 0) | (has_power(save) ? kWithPower : 0) |
                 (two ? kWithSplit : 0) | (has_mask(save) ? kWithMask : 0), 4);
    w.extras = two;
    SaveGame copy = save;  // the field lists take what they can also read into
    body(w, copy);
    if (two) together(w, copy.seat.state.world);
    if (weather) {
        w(copy.seat.state.level.weather);
        if (copy.two_players) w(copy.other.state.level.weather);
    }
    if (has_power(save)) powers(w, copy);
    if (two) split(w, copy);
    if (finds) found(w, copy);
    if (has_mask(save)) masks(w, copy);
    w.number(checksum(w.out.data(), w.out.size()), 4);
    return std::move(w.out);
}

bool read_save(const uint8_t* bytes, size_t size, SaveGame& out) {
    if (size < 12) return false;
    Reader sum{bytes + size - 4, bytes + size};
    if (sum.number(4) != checksum(bytes, size - 4)) return false;
    Reader r{bytes, bytes + size - 4};
    if (r.number(4) != kMagic) return false;
    uint64_t version = r.number(4);
    const bool weather = (version & kWithWeather) != 0;
    const bool power = (version & kWithPower) != 0;
    const bool shares = (version & kWithSplit) != 0;
    const bool finds = (version & kWithFound) != 0;
    const bool mask = (version & kWithMask) != 0;
    version &= ~static_cast<uint64_t>(kWithWeather | kWithPower | kWithSplit | kWithFound | kWithMask);
    if (version != kVersion && version != kVersionTwo && version != kVersionTogether) return false;
    if (shares && version == kVersion) return false;
    r.extras = version == kVersionTogether;
    out = SaveGame{};
    body(r, out);
    if (version != kVersion) {
        out.seat.state.world.partner.emplace();
        together(r, out.seat.state.world);
    }
    if (weather) {
        r(out.seat.state.level.weather);
        if (out.two_players) r(out.other.state.level.weather);
    }
    if (power) powers(r, out);
    if (shares) split(r, out);
    if (finds) found(r, out);
    if (mask) masks(r, out);
    count_worn(out.seat.state.world);
    if (out.two_players) count_worn(out.other.state.world);
    return r.good && r.at == r.end &&
           out.picture.size() == static_cast<size_t>(out.picture_width) * out.picture_height * 3;
}

}  // namespace ws

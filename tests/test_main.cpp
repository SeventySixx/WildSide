// Minimal dependency-free test runner. Exit code 0 = all passed.
//
// Golden hashes pin the *current* behaviour of the placeholder simulation/renderer. If a change
// intentionally alters behaviour, update them in the same commit and say why in the message.
#include <cstddef>
#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "audio/chips.hpp"
#include "audio/driver.hpp"
#include "core/fixed.hpp"
#include "data/demo.hpp"
#include "data/intro.hpp"
#include "data/level.hpp"
#include "data/sprites.hpp"
#include "render/help.hpp"
#include "render/menu.hpp"
#include "render/select.hpp"
#include "render/card.hpp"
#include "render/intro.hpp"
#include "render/options.hpp"
#include "render/level_view.hpp"
#include "render/tally.hpp"
#include "rewindfx/history.hpp"
#include "rewindfx/tape.hpp"
#include "sim/diamond_power.hpp"
#include "sim/snapshot.hpp"
#include "sim/enemies.hpp"
#include "sim/effects.hpp"
#include "sim/level_sim.hpp"
#include "core/rng.hpp"
#include "render/framebuffer.hpp"
#include "render/placeholder.hpp"
#include "render/text.hpp"
#include "render/scene.hpp"
#include "sim/items.hpp"
#include "sim/powers.hpp"
#include "sim/replay.hpp"
#include "sim/weather.hpp"
#include "sim/world.hpp"

namespace {

int g_failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_failures;                                                        \
        }                                                                        \
    } while (0)

#define CHECK_HASH(actual, golden)                                                       \
    do {                                                                                 \
        const uint64_t a_ = (actual);                                                    \
        if (a_ != (golden)) {                                                            \
            std::printf("FAIL %s:%d  %s = 0x%016" PRIx64 " (golden 0x%016" PRIx64 ")\n", \
                        __FILE__, __LINE__, #actual, a_, uint64_t(golden));              \
            ++g_failures;                                                                \
        }                                                                                \
    } while (0)

constexpr uint32_t kReplayFrames = 600;
constexpr uint64_t kGoldenWorldHash = 0x69dd715514759f22ull;
constexpr uint64_t kGoldenFramebufferHash = 0xf98e4405a3d85ee2ull;

void test_fixed() {
    using ws::Fixed;
    CHECK(Fixed::from_int(3).raw == 3 * 65536);
    CHECK((Fixed::from_int(3) * ws::fx_ratio(1, 2)).raw == 98304);  // 1.5
    CHECK(Fixed::from_raw(-1).to_int() == -1);                       // floor, not truncation
    CHECK(Fixed::from_int(-5).to_int() == -5);
    CHECK((ws::fx_ratio(-37, 8)).raw == -303104);                    // -4.625
    CHECK(ws::fx_clamp(Fixed::from_int(9), Fixed::from_int(0), Fixed::from_int(4)) == Fixed::from_int(4));
}

void test_rng() {
    ws::Rng a, b;
    for (int i = 0; i < 10000; ++i) {
        const uint32_t v = a.next();
        CHECK(v != 0);
        CHECK(v == b.next());
    }
    // Pin the first output: guards against accidental changes to the generator.
    ws::Rng c;
    uint32_t x = 0x2545F491u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    CHECK(c.next() == x);
}

void test_physics() {
    ws::World w;
    ws::world_init(w);
    ws::world_step(w, ws::Input{});
    CHECK(w.on_ground);
    ws::world_step(w, ws::Input{ws::kBtnJump});
    CHECK(!w.on_ground);
    CHECK(w.y < ws::Fixed::from_int(ws::World::kGroundY));
    for (int i = 0; i < 120; ++i) ws::world_step(w, ws::Input{});
    CHECK(w.on_ground);  // must land again
    CHECK(w.y == ws::Fixed::from_int(ws::World::kGroundY));
    // Walk far right: camera stays within the level.
    for (int i = 0; i < 2000; ++i) ws::world_step(w, ws::Input{ws::kBtnRight});
    CHECK(w.camera_x <= ws::Fixed::from_int(ws::World::kLevelWidth - 320));
    CHECK(w.camera_x >= ws::Fixed{});
}

void test_determinism() {
    const ws::Replay r = ws::make_test_replay(kReplayFrames);
    const uint64_t h1 = ws::run_replay(r);
    const uint64_t h2 = ws::run_replay(r);
    CHECK(h1 == h2);
    CHECK(h1 != ws::run_replay(ws::make_test_replay(kReplayFrames - 1)));
    std::printf("world hash after %u frames: 0x%016" PRIx64 "\n", kReplayFrames, h1);
    CHECK_HASH(h1, kGoldenWorldHash);
}

void test_render() {
    const ws::SceneAssets assets = ws::make_placeholder_assets();
    ws::World w;
    ws::world_init(w);
    const ws::Replay r = ws::make_test_replay(kReplayFrames);
    for (const ws::Input& in : r.frames) ws::world_step(w, in);

    ws::Framebuffer fb1, fb2;
    ws::render_scene(fb1, assets, w);
    ws::render_scene(fb2, assets, w);
    CHECK(fb1.hash() == fb2.hash());
    CHECK(fb1.width() == 320 && fb1.height() == 224);
    std::printf("framebuffer hash: 0x%016" PRIx64 "\n", fb1.hash());
    CHECK_HASH(fb1.hash(), kGoldenFramebufferHash);

    // Parallax: moving the camera must shift layer B by half as much as layer A.
    ws::World a = w, b = w;
    a.camera_x = ws::Fixed::from_int(100);
    b.camera_x = ws::Fixed::from_int(200);
    ws::Framebuffer fa, fbb;
    ws::render_scene(fa, assets, a);
    ws::render_scene(fbb, assets, b);
    CHECK(fa.hash() != fbb.hash());
}

// --- level format and level play, on an invented level ------------------------------------------

void put16(std::vector<uint8_t>& out, unsigned v) {
    out.push_back(static_cast<uint8_t>(v));
    out.push_back(static_cast<uint8_t>(v >> 8));
}

void put_chunk(std::vector<uint8_t>& out, const char* id, const std::vector<uint8_t>& payload) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(id[i]));
    put16(out, static_cast<unsigned>(payload.size()));
    put16(out, static_cast<unsigned>(payload.size() >> 16));
    out.insert(out.end(), payload.begin(), payload.end());
}

// '.' empty, '#' solid, '/' rising to the right, '\\' rising to the left, 'h' hidden.
std::vector<uint8_t> make_level_file(const std::vector<std::string>& rows, int start_x, int start_y) {
    const unsigned w = static_cast<unsigned>(rows[0].size()), h = static_cast<unsigned>(rows.size());
    std::vector<uint8_t> info, palette(64 * 3, 0), tiles, blocks, map, shapes, spawns;
    for (unsigned v : {w, h, static_cast<unsigned>(start_x), static_cast<unsigned>(start_y), 0u, 0u}) put16(info, v);
    palette[3] = 200;
    put16(tiles, 2);
    tiles.insert(tiles.end(), 64, 0);
    tiles.insert(tiles.end(), 64, 1);
    put16(blocks, 2);
    for (int i = 0; i < 4; ++i) put16(blocks, 0);
    for (int i = 0; i < 4; ++i) put16(blocks, 1);
    for (const std::string& row : rows) {
        for (char c : row) {
            const std::string kinds = ".#/\\h";
            const auto shape = static_cast<uint8_t>(kinds.find(c));
            put16(map, shape ? 1u : 0u);
            shapes.push_back(shape);
        }
    }
    put16(spawns, 0);
    std::vector<uint8_t> out = {'W', 'S', 'L', 'V', 1, 0, 0, 0};
    put_chunk(out, "INFO", info);
    put_chunk(out, "PALT", palette);
    put_chunk(out, "TILE", tiles);
    put_chunk(out, "BLCK", blocks);
    put_chunk(out, "MAPB", map);
    put_chunk(out, "COLL", shapes);
    put_chunk(out, "SPWN", spawns);
    return out;
}

ws::Level make_level(const std::vector<std::string>& rows, int start_x, int start_y) {
    const std::vector<uint8_t> file = make_level_file(rows, start_x, start_y);
    ws::Level level;
    std::string error;
    CHECK(ws::load_level(file.data(), file.size(), level, error));
    return level;
}

bool only_puffs(const ws::World& w) {
    for (const ws::Attack& a : w.attacks)
        if (a.kind != ws::Attack::Kind::kPuff) return false;
    return true;
}

void run(ws::World& w, ws::Level& level, uint16_t held, int frames) {
    for (int i = 0; i < frames; ++i) ws::level_world_step(w, ws::Input{held}, level);
}

void test_level_format() {
    const std::vector<std::string> rows = {"....", "#/\\h"};
    std::vector<uint8_t> file = make_level_file(rows, 8, 0);
    ws::Level level;
    std::string error;
    CHECK(ws::load_level(file.data(), file.size(), level, error));
    CHECK(level.width == 4 && level.height == 2);
    CHECK(level.shape_at(1, 1) == ws::Shape::kSlopeUpRight);
    CHECK(level.shape_at(3, 1) == ws::Shape::kHidden);
    CHECK(level.shape_at(-1, 0) == ws::Shape::kEmpty);
    // Every truncation must be rejected, and must not read past the end.
    for (size_t n = 0; n < file.size(); ++n) {
        const std::vector<uint8_t> cut(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(n));
        CHECK(!ws::load_level(cut.data(), cut.size(), level, error));
    }
    std::vector<uint8_t> bad = file;
    bad[4] = 2;  // version
    CHECK(!ws::load_level(bad.data(), bad.size(), level, error));

    // The background layer: 2 x 1 cells, one row speed.
    const auto with_background = [&](uint8_t tile, uint8_t speed) {
        std::vector<uint8_t> out = file;
        put_chunk(out, "BGND", {2, 0, 1, 0, 1, 0, tile, 0, speed});
        return ws::load_level(out.data(), out.size(), level, error);
    };
    CHECK(with_background(1, 16));
    CHECK(level.background.width == 2 && level.background.height == 1);
    CHECK(level.background.cells[0] == 1 && level.background.speed[0] == 16);
    CHECK(!with_background(2, 16));  // no such tile
    CHECK(!with_background(1, 19));

    // the last kind of chunk is read too
    std::vector<uint8_t> musical = file;
    put_chunk(musical, "MUSC", {6, 120});
    CHECK(ws::load_level(musical.data(), musical.size(), level, error) && level.music == 6 && level.music_tempo == 120);
}

// A column and a ball next to the player on a flat floor, with made-up pictures.
void test_traps() {
    const std::vector<std::string> rows = {
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
        "################",
    };
    ws::Level level = make_level(rows, 24, 112);
    level.trap_art.emerge = {0, 1};
    level.trap_art.retract = {1, 0};
    level.trap_art.flight = {{9, 0}, {9, -8}};
    for (auto& box : level.trap_art.boxes) box = {16, 0, 0};
    ws::Trap column;
    column.x = 200;  // far from the player
    column.y = 112;
    column.length = 4;
    level.traps = {column};

    ws::World w;
    ws::level_world_init(w, level);
    uint32_t seen = 0;
    int tallest = 0;
    for (int i = 0; i < 600; ++i) {
        run(w, level, 0, 1);
        seen |= w.events;
        tallest = std::max(tallest, level.traps[0].size);
    }
    CHECK(tallest == 4);
    CHECK((seen & ws::kEventTrapStart) != 0 && (seen & ws::kEventTrapStop) != 0);
    CHECK((seen & ws::kEventHurt) == 0);

    ws::Trap ball;
    ball.x = 20;  // over the player
    ball.y = 112;
    ball.ball = true;
    level.traps = {ball};
    ws::level_world_init(w, level);
    seen = 0;
    for (int i = 0; i < 60; ++i) {
        run(w, level, 0, 1);
        seen |= w.events;
    }
    CHECK((seen & ws::kEventTrapBall) != 0 && (seen & ws::kEventHurt) != 0);
}

// The corner of a falling player that has just gone past a slope, into the full block behind it, is caught by the slope:
// the block is no wall there.
void test_block_behind_slope() {
    ws::Level level = make_level({"..........", "..........", "..........", "..........", "..../#....", "..........",
                                  "..........", "##########"}, 24, 112);
    level.has_slopes = true;  // the file of this test carries no paces
    ws::World w;
    ws::level_world_init(w, level);
    w.on_ground = false;
    w.x = ws::Fixed::from_int(80 - level.physics.half_width);
    w.y = ws::Fixed::from_int(66);
    w.vx = ws::Fixed::from_int(2);
    w.vy = ws::Fixed::from_int(4);
    run(w, level, 0, 1);
    CHECK(w.on_ground);
}

// On a slope the player has the climbing or the coming-down animation, and the flat one again after it.
void test_slope_animation() {
    ws::Level level = make_level({"........", "........", "....##..", ".../##..", "../###..", "./####..", "########"}, 12, 96);
    level.has_slopes = true;
    for (auto& group : level.slopes.limits) group = {1 << 15, 3 << 15, 1 << 12, 1 << 12, -(1 << 15)};
    for (auto& group : level.slopes.pace)
        for (auto& pace : group) pace = {1 << 15, 1 << 12, 3 << 15, 1 << 12};
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 2);
    CHECK(w.action == static_cast<uint8_t>(ws::Action::kIdle));
    for (int i = 0; i < 200 && w.y.to_int() > 68; ++i) run(w, level, ws::kBtnRight, 1);
    CHECK(w.on_ground && w.action == static_cast<uint8_t>(ws::Action::kSlopeUp) && !w.facing_left);
    const uint16_t phase = w.anim_phase;
    run(w, level, ws::kBtnRight, 1);
    CHECK(w.anim_phase == (phase + 0x40) % 1536);
    run(w, level, 0, 40);  // let go: he slides back, looking down the slope
    CHECK(w.action == static_cast<uint8_t>(ws::Action::kSlopeDown) && w.facing_left && w.vx.raw < 0);
    run(w, level, 0, 200);
    CHECK(w.action == static_cast<uint8_t>(ws::Action::kIdle));
}

// The hacks: lives, time and diamonds that do not run out, and a hit point for the helmet taken again.
void test_hacks() {
    ws::Level level = make_level({"........", "........", "########"}, 24, 32);
    ws::World w;
    ws::level_world_init(w, level);
    w.hacks = {.lives = true, .time = true, .diamonds = true, .mask = true};
    const uint32_t time = w.time_left;
    run(w, level, 0, 5);
    CHECK(w.time_left == time && w.diamonds == 99);
    w.lives = 1;
    ws::level_player_died(w);
    CHECK(w.lives == 1 && !w.game_over && !ws::last_life(w));
    ws::set_helmet(w, level, 2);
    const int first = w.health;
    w.health = 1;
    ws::set_helmet(w, level, 2);
    CHECK(w.health == first + 1);
    for (int i = 0; i < 20; ++i) ws::set_helmet(w, level, 2);
    CHECK(w.health == ws::kHackHealthCap && w.mask_bonus != 0);
    // for as long as it is worn: kept into the next level and a saved game, gone with another helmet or a death
    ws::level_world_init(w, level);
    CHECK(w.health == ws::kHackHealthCap && ws::max_health(w, level) == ws::kHackHealthCap);
    w.helmets_found = 0;
    const std::vector<uint8_t> file = ws::write_save({.seat = {0, ws::take_snapshot(w, level)}});
    ws::SaveGame read;
    CHECK(ws::read_save(file.data(), file.size(), read) && read.seat.state.world.mask_bonus == w.mask_bonus);
    ws::set_helmet(w, level, 3);
    CHECK(w.mask_bonus == 0 && w.health == ws::max_health(3, level));
    ws::set_helmet(w, level, 3);
    ws::level_player_died(w);
    CHECK(w.mask_bonus == 0);
    w.hacks = {};
    run(w, level, 0, 1);
    CHECK(w.time_left == time - 1);
}

// Invincibility, the two jumps and the items that stay.
void test_more_hacks() {
    const std::vector<std::string> rows = {"........", "........", "........", "........", "........", "........",
                                           "........", "........", "........", "########"};
    // how high a jump takes, with a second press on the way down when asked
    const auto highest = [&](uint8_t jump, bool again) {
        ws::Level level = make_level(rows, 24, 144);
        ws::World w;
        ws::level_world_init(w, level);
        run(w, level, 0, 2);
        w.hacks.jump = jump;
        int top = w.y.to_int();
        for (int i = 0; i < 200; ++i) {
            const bool press = i < 20 || (again && i > 22 && i < 45);
            run(w, level, press ? ws::kBtnJump : 0, 1);
            top = std::min(top, w.y.to_int());
        }
        CHECK(w.on_ground);
        return 144 - top;
    };
    const int plain = highest(ws::World::Hacks::kPlain, false);
    CHECK(plain > 16 && highest(ws::World::Hacks::kPlain, true) == plain);
    CHECK(highest(ws::World::Hacks::kDouble, true) > plain + 16);
    CHECK(highest(ws::World::Hacks::kMoon, false) > plain * 3 / 2);
    ws::Level level = make_level(rows, 24, 144);
    ws::World w;
    ws::level_world_init(w, level);
    w.hacks.invincible = true;
    const int health = w.health;
    ws::hurt_player_from_terrain(w, level);
    CHECK(w.health == health && !w.dead);
    w.hacks.items = true;
    ws::Item diamond;
    diamond.x = ws::Fixed::from_int(100);
    diamond.y = ws::Fixed::from_int(144);
    w.items.push_back(diamond);
    run(w, level, 0, 2000);
    CHECK(w.items.size() == 1 && !ws::item_blinks(w.items[0]));
    w.hacks.items = false;
    run(w, level, 0, 2000);
    CHECK(w.items.empty());
}

// The mirrored picture: every row end to end.
void test_mirror() {
    ws::Framebuffer fb(4, 2);
    fb.set_pixel(0, 0, 1);
    fb.set_pixel(1, 1, 2);
    fb.mirror();
    CHECK((fb.pixels() == std::vector<uint8_t>{0, 0, 0, 1, 0, 0, 2, 0}));
}

// The hack of the solid players: they push each other, and one stands and is carried on the other's head.
void test_solid_players() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "....................", "....................", "####################"}, 100, 80);
    ws::World w;
    ws::level_world_init(w, level);
    ws::join_partner(w, level);
    w.hacks.solid = true;
    const int wide = 2 * level.physics.half_width;
    const auto both = [&](uint16_t first, uint16_t second, int frames) {
        for (int i = 0; i < frames; ++i) ws::level_world_step(w, {first}, {second}, level);
    };
    const auto place = [&](int first, int second) {
        w.x = ws::Fixed::from_int(first);
        w.partner->x = ws::Fixed::from_int(second);
        w.y = w.partner->y = ws::Fixed::from_int(80);
        w.vx = w.partner->vx = w.vy = w.partner->vy = ws::Fixed{};
    };
    both(0, 0, 2);
    place(100, 150);
    both(ws::kBtnRight, 0, 60);  // pushed along, never through
    CHECK(w.partner->x.to_int() > 160 && w.partner->x.to_int() - w.x.to_int() > wide);
    place(100, 150);
    both(ws::kBtnRight, ws::kBtnLeft, 60);  // head on: both stop
    CHECK(w.partner->x.to_int() - w.x.to_int() > wide && std::abs(w.x.to_int() + w.partner->x.to_int() - 250) < 4);
    // from above: the first comes down on the second's head and is carried
    place(150, 150);
    w.y = ws::Fixed::from_int(30);
    w.on_ground = false;
    both(0, 0, 40);
    CHECK(w.on_mate && w.on_ground && w.y.to_int() < 80 - level.physics.height + 2);
    const int x = w.x.to_int(), mate = w.partner->x.to_int();
    both(0, ws::kBtnRight, 15);
    CHECK(w.on_mate && w.partner->x.to_int() > mate + 5 && w.x.to_int() - x == w.partner->x.to_int() - mate);
    w.hacks.solid = false;  // and down they come without it
    both(0, 0, 60);
    CHECK(!w.on_mate && w.y.to_int() == 80);
    place(100, 130);
    both(ws::kBtnRight, 0, 60);
    CHECK(w.x.to_int() > w.partner->x.to_int());
}

void test_level_play() {
    const std::vector<std::string> rows = {
        "................",
        "................",
        "................",
        "................",
        "............#...",
        "......./##\\.#...",
        "....../####\\#...",
        "################",
    };
    ws::Level level = make_level(rows, 24, 80);
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 60);
    CHECK(w.on_ground);
    CHECK(w.y.to_int() == 112);  // top of the floor row

    run(w, level, ws::kBtnRight, 48);  // walks up the two slopes onto the plateau
    CHECK(w.on_ground);
    CHECK(w.y.to_int() == 80);
    CHECK(w.x.to_int() > 128 && w.x.to_int() < 176);

    run(w, level, ws::kBtnRight, 120);  // down the other side, then stopped by the wall
    CHECK(w.on_ground);
    CHECK(w.x.to_int() == 12 * 16 - level.physics.half_width - 1);

    run(w, level, ws::kBtnLeft, 300);  // back over the hill to the left border
    CHECK(w.x.to_int() == level.physics.half_width);
    CHECK(w.y.to_int() == 112);

    ws::Level pit = make_level({"....", "....", "#h.."}, 24, 8);
    ws::level_world_init(w, pit);
    run(w, pit, 0, 30);
    CHECK(!w.on_ground);  // a hidden block does not hold the player
    run(w, pit, 0, 30);
    CHECK(w.dead && w.dying == 2);  // fallen out of the level
    run(w, pit, 0, 60);
    CHECK(w.gone);

    // Struck down: the pose first, then up and to the right, and gone once far below the picture.
    ws::Level flat = make_level({"....", "....", "####"}, 24, 8);
    ws::level_world_init(w, flat);
    run(w, flat, 0, 30);
    w.dead = true;
    const int was_x = w.x.raw, was_y = w.y.raw;
    run(w, flat, 0, 1);
    CHECK(w.dying == 1 && w.x.raw == was_x && w.y.raw == was_y);
    run(w, flat, 0, 1);
    CHECK(w.x.raw == was_x + 0x8000 && w.y.raw == was_y - 0x40000 + 0x3000);
    run(w, flat, 0, 100);
    CHECK(w.gone);

    ws::World a, b;
    ws::level_world_init(a, level);
    ws::level_world_init(b, level);
    const ws::Replay r = ws::make_test_replay(kReplayFrames);
    for (const ws::Input& in : r.frames) {
        ws::level_world_step(a, in, level);
        ws::level_world_step(b, in, level);
    }
    CHECK(ws::world_hash(a) == ws::world_hash(b));

    // Holding jump goes higher only when the level's physics gives a lighter rising gravity.
    ws::Level floaty = level;
    floaty.physics.gravity_jump_held = floaty.physics.gravity / 2;
    const auto peak = [&floaty](int held_frames) {
        ws::World p;
        ws::level_world_init(p, floaty);
        run(p, floaty, 0, 60);
        int top = p.y.to_int();
        for (int i = 0; i < 60; ++i) {
            run(p, floaty, i < held_frames ? ws::kBtnJump : 0, 1);
            top = p.y.to_int() < top ? p.y.to_int() : top;
        }
        return 112 - top;
    };
    CHECK(peak(1) > 16);
    CHECK(peak(60) > peak(1) + 16);

    // PHYS is optional and validated.
    std::vector<uint8_t> file = make_level_file({"....", "####"}, 8, 0);
    std::vector<uint8_t> phys;
    for (int i = 0; i < ws::kPhysicsFields; ++i) {
        put16(phys, 16);
        put16(phys, 0);
    }
    put_chunk(file, "PHYS", phys);
    ws::Level custom;
    std::string error;
    CHECK(ws::load_level(file.data(), file.size(), custom, error));
    CHECK(custom.physics.height == 16 && custom.physics.gravity == 16);
    file[file.size() - 1] = 0x7F;  // absurd height
    CHECK(!ws::load_level(file.data(), file.size(), custom, error));

    // Crouching fits under a one-block gap, cannot jump, and cannot stand up inside it.
    ws::Level tunnel = make_level({"..........", "....###...", "..........", "##########"}, 24, 40);
    ws::level_world_init(w, tunnel);
    run(w, tunnel, 0, 30);
    CHECK(w.y.to_int() == 48);
    run(w, tunnel, ws::kBtnRight, 60);
    CHECK(w.x.to_int() < 64);  // standing, the player stops at the low ceiling
    run(w, tunnel, ws::kBtnDown, 1);
    CHECK(w.crouching);
    for (int i = 0; i < 200 && w.x.to_int() < 88; ++i) run(w, tunnel, ws::kBtnDown | ws::kBtnRight, 1);
    CHECK(w.x.to_int() >= 88);
    run(w, tunnel, 0, 30);
    CHECK(w.crouching);  // no head room
    run(w, tunnel, ws::kBtnJump, 2);
    CHECK(w.y.to_int() == 48);
    run(w, tunnel, ws::kBtnRight, 120);
    CHECK(!w.crouching);  // stood up once out
    CHECK(w.x.to_int() > 112);

    ws::Framebuffer fb;
    ws::level_world_init(w, level);
    run(w, level, 0, 60);
    ws::render_level(fb, level, w);
    CHECK(ws::level_palette(level).colors[1].r == 200);
    CHECK(fb.pixels()[static_cast<size_t>(120 * 320 + 100)] == 1);  // floor tile
    CHECK(fb.pixels()[0] == 0);                                     // sky
}

void test_sprites() {
    std::vector<uint8_t> file = {'W', 'S', 'L', 'S', 1, 0, 0, 0};
    file.resize(8 + 16 * 3, 0);
    file[8 + 3] = 99;  // colour 1
    put16(file, 1);
    // one 2x1 frame, one pixel left of the actor and one above: an opaque pixel then a clear one
    for (unsigned v : {0xFFFFu, 0xFFFFu, 2u, 1u}) put16(file, v);
    file.push_back(1);
    file.push_back(0);
    for (int i = 0; i < ws::kActions; ++i) {
        put16(file, 1);
        put16(file, 0);
    }
    ws::SpriteSet set;
    std::string error;
    CHECK(ws::load_sprites(file.data(), file.size(), set, error));
    CHECK(set.frames.size() == 1 && set.frames[0].left == -1);
    for (size_t n = 0; n < file.size(); ++n) {
        const std::vector<uint8_t> cut(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(n));
        ws::SpriteSet other;
        CHECK(!ws::load_sprites(cut.data(), cut.size(), other, error));
    }

    ws::Level level =
        make_level({"................", "................", "................", "................", "################"}, 40, 56);
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 30);
    CHECK(w.action == static_cast<uint8_t>(ws::Action::kIdle));
    // a looping sound lasts only while something keeps asking for it
    w.loops = ws::kLoopBiter;
    run(w, level, 0, 1);
    CHECK(w.loops == 0);
    ws::Framebuffer fb;
    ws::render_level(fb, level, w, &set);
    // pictures hang from the row above the floor line, w.y - 1
    const int row = (w.y.to_int() - 2) * 320;
    CHECK(fb.pixels()[static_cast<size_t>(row + w.x.to_int() - 1)] == 81);
    CHECK(fb.pixels()[static_cast<size_t>(row + w.x.to_int())] == 0);
    CHECK(ws::level_palette(level, &set).colors[81].r == 99);

    run(w, level, ws::kBtnRight, 5);
    CHECK(w.action == static_cast<uint8_t>(ws::Action::kWalk) && !w.facing_left);
    run(w, level, ws::kBtnRight, 30);
    CHECK(w.anim_phase != 0);
    run(w, level, ws::kBtnLeft, 1);
    CHECK(w.action == static_cast<uint8_t>(ws::Action::kSkid) && w.facing_left);
    run(w, level, ws::kBtnJump, 3);
    CHECK(w.action == static_cast<uint8_t>(ws::Action::kJump));
    ws::render_level(fb, level, w, &set);  // mirrored, must stay inside the buffer
}

void test_items() {
    // A prize with a helmet inside that needs two hits, two rows above the floor.
    const std::vector<std::string> rows = {
        "....................", "......#.............", "....................", "....................",
        "####################"};
    ws::Level level = make_level(rows, 40, 64);
    level.blocks.push_back(level.blocks[0]);  // block 1: after the first hit
    level.blocks.push_back(level.blocks[0]);  // block 2: spent
    level.second_block = 1;
    level.used_block = 2;
    ws::Trigger t;
    t.cell = static_cast<uint32_t>(level.index(6, 1));
    t.kind = ws::Block::kPrize;
    t.content = 3;  // helmet 2
    t.two_hits = true;
    level.triggers.push_back(t);

    ws::World w;
    ws::level_world_init(w, level);
    const auto jump_at = [&](int x) {
        w.x = ws::Fixed::from_int(x);
        w.y = ws::Fixed::from_int(64);
        w.vx = w.vy = ws::Fixed{};
        w.on_ground = true;
        run(w, level, 0, 8);
        run(w, level, ws::kBtnJump, 30);
        w.x = ws::Fixed::from_int(40);  // out of the way of what comes out
        run(w, level, 0, 90);
    };
    jump_at(104);
    CHECK(level.map[level.index(6, 1)] == 1 && w.items.empty());  // the first hit only changes the look
    jump_at(104);
    CHECK(level.map[level.index(6, 1)] == 2 && w.items.size() == 1 && w.items[0].kind == 3);
    CHECK(w.items[0].y.to_int() == 64);  // it fell out of the bottom of the box to the floor
    const uint64_t before = ws::world_hash(w);
    run(w, level, 0, 5);
    CHECK(w.items.size() == 1 && ws::world_hash(w) != before);

    // Walking into it gives the helmet.
    w.x = ws::Fixed::from_int(104);
    w.y = ws::Fixed::from_int(64);
    w.vx = w.vy = ws::Fixed{};
    run(w, level, 0, 1);
    CHECK(w.items.empty() && w.helmet == 0);  // touched: it goes on with the next frame
    run(w, level, 0, 1);
    CHECK(w.helmet == 2);

    // 10000-point items add up, and every 50000 points give a life.
    ws::items_spawn(w, 1, 6, 4);
    CHECK(w.score == 0);
    run(w, level, 0, 1);
    CHECK(w.score == 10000 && w.lives == 3);  // just after the box has opened, without a touch
    CHECK((w.events & ws::kEventItem) == 0 && w.cues.empty());  // and without a sound
    run(w, level, 0, 200);
    CHECK(w.score == 10000 && w.items.empty());
    w.x = ws::Fixed::from_int(104);
    w.y = ws::Fixed::from_int(64);
    ws::add_score(w, 40000);
    CHECK(w.score == 50000 && w.lives == 4);

    // Diamonds are capped at 99; losing a life drops the helmet and the counters stay.
    w.diamonds = 98;
    ws::items_spawn(w, 0, 6, 3);
    run(w, level, 0, 50);
    ws::items_spawn(w, 14, 6, 4);
    run(w, level, 0, 190);
    CHECK(w.diamonds == 99 && w.items.empty());
    // A diamond burst counts its ten as they arrive: four, a pause, then six.
    w.diamonds = 10;
    ws::items_spawn(w, 14, 6, 4);
    run(w, level, 0, 120);  // 1 after the box has opened and 119 of flight
    CHECK(w.diamonds == 10);
    run(w, level, 0, 2);
    CHECK(w.diamonds == 12);
    run(w, level, 0, 2);
    CHECK(w.diamonds == 14);
    run(w, level, 0, 19);
    CHECK(w.diamonds == 14);
    run(w, level, 0, 10);
    CHECK(w.diamonds == 20 && w.items.empty());
    // each of the ten sounds as it leaves
    ws::items_spawn(w, 14, 6, 4);
    int sounds = 0;
    for (int i = 0; i < 60; ++i) {
        run(w, level, 0, 1);
        if ((w.events & ws::kEventItem) != 0) ++sounds;
    }
    CHECK(sounds == 10);
    run(w, level, 0, 130);
    CHECK(w.items.empty());
    w.diamonds = 99;
    ws::level_player_died(w);
    CHECK(w.helmet == 0 && w.lives == 3 && w.score == 50000 && !w.game_over);
    w.lives = 1;
    ws::level_player_died(w);
    CHECK(w.lives == 0 && w.game_over);
    w.lives = 3;
    w.game_over = false;
    ws::level_world_init(w, level);
    CHECK(w.lives == 3 && w.score == 50000 && w.diamonds == 99 && w.items.empty());

    // An item that nobody picks up goes away.
    ws::items_spawn(w, 0, 6, 1);
    run(w, level, 0, 600);
    CHECK(w.items.empty());
}

// Two together: a box of one diamond throws out up to five, which slide and come to rest; each counts for who takes it,
// a burst for who struck the box, and a saved game keeps both counters and the diamonds in the air.
void test_diamonds_for_two() {
    ws::Level level = make_level({"............", "............", "############"}, 8, 32);
    std::array<int, 6> seen{};
    ws::World w;
    ws::level_world_init(w, level);
    ws::join_partner(w, level);
    const int rolls = 2000;
    for (int i = 0; i < rolls; ++i) {
        w.items.clear();
        ws::items_spawn(w, 0, 5, 0);
        const size_t n = w.items.size();
        CHECK(n >= 1 && n <= 5);
        seen[n < 6 ? n : 0]++;
        int sum = 0, straight = 0;
        for (const ws::Item& it : w.items) {
            sum += it.vx.raw;
            straight += it.vx.raw == 0 ? 1 : 0;
        }
        CHECK(sum == 0 && straight == static_cast<int>(n % 2));
    }
    // 25, 45, 15, 8 and 7 in a hundred
    CHECK(seen[1] > 400 && seen[1] < 600 && seen[2] > 800 && seen[2] < 1000 && seen[3] > 230 && seen[3] < 370);
    CHECK(seen[4] > 100 && seen[4] < 220 && seen[5] > 80 && seen[5] < 200);

    // thrown ones come down on the floor, slide and stop
    w.items.clear();
    w.x = w.partner->x = ws::Fixed::from_int(8);
    while (w.items.size() < 2) {
        w.items.clear();
        ws::items_spawn(w, 0, 5, 0);
    }
    const size_t thrown = w.items.size();
    for (int i = 0; i < 120; ++i) ws::items_step(w, level, w.x, w.y);
    CHECK(w.items.size() == thrown);
    for (const ws::Item& it : w.items) CHECK(it.vx.raw == 0 && it.y.to_int() == 32);

    // the second one takes one: it flies to, and counts for, them alone
    w.items.clear();
    w.diamonds = w.partner->diamonds = 0;
    ws::Item one;
    one.x = w.partner->x = ws::Fixed::from_int(104);
    one.y = w.partner->y = ws::Fixed::from_int(32);
    w.x = ws::Fixed::from_int(8);
    w.items.push_back(one);
    const std::pair<ws::Fixed, ws::Fixed> from{w.partner->x, w.partner->y};
    for (int i = 0; i < 40; ++i) ws::items_step(w, level, w.x, w.y, &from);
    CHECK(w.items.empty() && w.diamonds == 0 && w.partner->diamonds == 1);

    // a burst goes to who struck the box
    ws::items_spawn(w, ws::kContentDiamonds, 5, 1, &level, true);
    for (int i = 0; i < 200; ++i) ws::items_step(w, level, w.x, w.y);
    CHECK(w.diamonds == 0 && w.partner->diamonds == 11);

    // both counters and a diamond in the air are saved
    ws::items_spawn(w, 0, 5, 0);
    w.diamonds = 7;
    w.items.front().vx = ws::Fixed::from_raw(0x1234);
    ws::SaveGame save;
    save.seat.state = ws::take_snapshot(w, level);
    const std::vector<uint8_t> bytes = ws::write_save(save);
    ws::SaveGame read;
    CHECK(ws::read_save(bytes.data(), bytes.size(), read));
    const ws::World& back = read.seat.state.world;
    CHECK(back.diamonds == 7 && back.partner && back.partner->diamonds == 11);
    CHECK(!back.items.empty() && back.items.front().vx.raw == 0x1234);
}

// What each of two does is told apart for the sound: their events in `felt`, what they ask for in a list each.
void test_sounds_of_two() {
    ws::Level level = make_level({"............", "............", "############"}, 8, 32);
    ws::World w;
    ws::level_world_init(w, level);
    ws::join_partner(w, level);
    ws::Input still, jump;
    jump.held = ws::kBtnJump;
    for (int i = 0; i < 30; ++i) ws::level_world_step(w, still, still, level);
    ws::level_world_step(w, still, jump, level);
    CHECK((w.felt[1] & ws::kEventJump) != 0 && (w.felt[0] & ws::kEventJump) == 0);
    for (int i = 0; i < 60; ++i) ws::level_world_step(w, still, still, level);
    ws::level_world_step(w, jump, still, level);
    CHECK((w.felt[0] & ws::kEventJump) != 0 && (w.felt[1] & ws::kEventJump) == 0);

    // a continue the second one touches is theirs to hear
    for (int i = 0; i < 60; ++i) ws::level_world_step(w, still, still, level);
    w.x = ws::Fixed::from_int(8);
    w.partner->x = ws::Fixed::from_int(104);
    ws::Item one;
    one.kind = 13;
    one.x = w.partner->x;
    one.y = w.partner->y;
    w.items.push_back(one);
    ws::level_world_step(w, still, still, level);
    CHECK(std::count(w.partner_cues.begin(), w.partner_cues.end(), 0x2C) == 1);
    CHECK(std::count(w.cues.begin(), w.cues.end(), 0x2C) == 0);
}

// The helmets the help at the pause shows: those put on in this game, kept across levels and saved games.
void test_helmets_found() {
    ws::Level level = make_level({"............", "............", "############"}, 8, 32);
    ws::World w;
    ws::level_world_init(w, level);
    CHECK(ws::help_pages(w.helmets_found) == std::vector<uint8_t>{0});
    ws::set_helmet(w, level, 6);
    ws::set_helmet(w, level, 2);
    ws::set_helmet(w, level, 0);  // lost, not forgotten
    CHECK((ws::help_pages(w.helmets_found) == std::vector<uint8_t>{0, 2, 6}));
    w.dead = true;
    ws::level_world_init(w, level);
    CHECK((ws::help_pages(w.helmets_found) == std::vector<uint8_t>{0, 2, 6}));

    const auto saved = [&](const ws::World& world) {
        ws::SaveGame save, read;
        save.seat.state = ws::take_snapshot(world, level);
        const std::vector<uint8_t> bytes = ws::write_save(save);
        CHECK(ws::read_save(bytes.data(), bytes.size(), read));
        return read.seat.state.world.helmets_found;
    };
    CHECK(saved(w) == w.helmets_found);
    // a game from before knows only of the one worn
    w.helmets_found = 0;
    w.helmet = 9;
    CHECK(saved(w) == 1u << 9);
}

// With running set as the rule, run and start are still the run button and start (as the original reads them).
void test_run_and_start_when_running_is_the_rule() {
    ws::Level level = make_level({"............", "............", "############"}, 8, 32);
    const ws::Controls walking, running{false, true};
    for (const ws::Controls& controls : {walking, running}) {
        for (const bool with_run : {false, true}) {
            ws::World w;
            ws::level_world_init(w, level);
            w.diamonds = 60;
            ws::Input still, press;
            still.held = ws::apply_controls(controls, 0);
            press.held = ws::apply_controls(controls, static_cast<uint16_t>(ws::kBtnStart | (with_run ? ws::kBtnAction : 0)));
            for (int i = 0; i < 20; ++i) ws::level_world_step(w, still, still, level);
            ws::level_world_step(w, press, still, level);
            CHECK(w.diamonds == (with_run ? 10 : 60));
        }
    }
}

// Saved games written by earlier versions, each by that version's own code from invented data (tests/data/saves): every
// later version has to load them. What is new in the format goes at the end, behind a flag of its own. A file here is
// never written again; a change of format adds one.
bool read_reference(const char* name, ws::SaveGame& save) {
    const std::string path = std::string(WS_TEST_DATA) + "/saves/" + name;
    std::vector<uint8_t> bytes;
    if (std::FILE* file = std::fopen(path.c_str(), "rb")) {
        for (int c = std::fgetc(file); c != EOF; c = std::fgetc(file)) bytes.push_back(static_cast<uint8_t>(c));
        std::fclose(file);
    }
    return ws::read_save(bytes.data(), bytes.size(), save);
}

void test_old_saves() {
    const std::vector<std::string> rows = {"........", "........", "########"};
    // what all of them hold of the first player and the game
    const auto first = [&](const ws::SaveGame& save) {
        const ws::World& w = save.seat.state.world;
        CHECK(save.year == 2027 && save.picture == (std::vector<uint8_t>{1, 2, 3, 4, 5, 6}));
        CHECK(save.seat.level_number == 7 && w.frame == 777);
        CHECK(w.x.to_int() == 40 && w.y.to_int() == 32 && w.helmet == 3 && w.health == 2);
        CHECK(w.diamonds == 42 && w.lives == 5 && w.continues == 2 && w.score == 123450 && w.time_left == 5000);
        CHECK(w.items.size() == 1 && w.items[0].age == 9 && w.items[0].x.to_int() == 72);
        ws::Level level = make_level(rows, 24, 32);
        CHECK(ws::snapshot_fits(save.seat.state, level));
        ws::World loaded;
        ws::restore_snapshot(save.seat.state, loaded, level);
        for (int i = 0; i < 60; ++i) ws::level_world_step(loaded, ws::Input{}, level);
        CHECK(loaded.diamonds >= 42 && !loaded.dead);
    };
    const auto second = [&](const ws::World& w) {
        CHECK(w.partner && w.partner->x.to_int() == 56 && w.partner->helmet == 8 && w.partner->health == 1);
        CHECK(w.partner && w.partner->diamond_power.index == 1 && w.partner->diamond_power.gems.size() == 1);
        CHECK(w.health_bonus == 1);
    };
    {
        ws::SaveGame save;
        CHECK(read_reference("v0.6.0_turns.wssv", save));
        first(save);
        CHECK(save.two_players && save.player == 1 && save.other.level_number == 3);
        CHECK(save.other.state.world.diamonds == 8 && save.other.state.world.score == 500);
        CHECK(!save.seat.state.world.partner);
    }
    {  // two together while their diamonds were shared: the first keeps them
        ws::SaveGame save;
        CHECK(read_reference("shared_diamonds_together.wssv", save));
        first(save);
        const ws::World& w = save.seat.state.world;
        second(w);
        CHECK(w.partner && w.partner->diamonds == 0 && save.seat.state.level.weather.ticks == 12);
    }
    {
        ws::SaveGame save;
        CHECK(read_reference("v0.7.0_together.wssv", save));
        first(save);
        const ws::World& w = save.seat.state.world;
        second(w);
        CHECK(w.partner && w.partner->diamonds == 17 && save.seat.state.level.weather.ticks == 12);
        CHECK(w.second_boxes == std::vector<uint32_t>{5});
        CHECK(w.items.size() == 1 && w.items[0].vx.raw == 0x1234);
    }
}

void test_timed_blocks() {
    // One block over the floor: solid for 20 frames, gone for 30, after a first wait of 10.
    ws::Level level = make_level({"....", "....", "####"}, 8, 32);
    ws::TimedBlocks blocks;
    blocks.timer = 10;
    blocks.on = 20;
    blocks.off = 30;
    blocks.block = 1;
    blocks.cells.push_back({static_cast<uint32_t>(level.index(2, 0)), 0});
    level.map[level.index(2, 0)] = 1;
    level.shapes[level.index(2, 0)] = ws::Shape::kSolid;
    level.timed.push_back(blocks);
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 9);
    CHECK(level.shape_at(2, 0) == ws::Shape::kSolid);
    run(w, level, 0, 1);
    CHECK(level.shape_at(2, 0) == ws::Shape::kEmpty && level.map[level.index(2, 0)] == 0);
    CHECK(level.timed[0].state == 0x8001);
    run(w, level, 0, 4);
    CHECK(level.timed[0].state == 3 && level.timed[0].timer == 30);
    run(w, level, 0, 33);
    CHECK(level.shape_at(2, 0) == ws::Shape::kEmpty);
    run(w, level, 0, 1);  // 2 + 2 + 30 + 2 + 2 frames after it vanished
    CHECK(level.shape_at(2, 0) == ws::Shape::kSolid && level.timed[0].state == 0 && level.timed[0].timer == 20);
}

void test_time_and_bonuses() {
    ws::Level level = make_level({"..........", "..........", "##########"}, 24, 32);
    ws::World w;
    ws::level_world_init(w, level);
    CHECK(w.time_left == ws::kTimeLimit);
    w.time_left = 2;
    run(w, level, 0, 1);
    CHECK(!w.dead);
    run(w, level, 0, 1);
    CHECK(w.dead);
    CHECK(w.continues == 3);  // a new game's
    w.continues = 0;
    CHECK(!ws::use_continue(w));
    w.continues = 1;
    w.score = 700;
    w.lives = 0;
    CHECK(ws::use_continue(w) && w.lives == 3 && w.continues == 0 && w.time_left == ws::kTimeLimit);
    CHECK(w.score == 0);  // a continue starts the score over
    // A life, a clock and a continue lying on the player are taken.
    ws::level_world_init(w, level);
    for (const uint8_t kind : {uint8_t{11}, uint8_t{12}, uint8_t{13}}) ws::items_spawn(w, kind, 1, 2);
    const uint32_t before = w.time_left;
    run(w, level, 0, 60);  // they are still coming out of their boxes at first
    CHECK(w.lives == 4 && w.continues == 1 && w.time_left > before + ws::kTimeBonus - 62);
}

void test_helmet_change() {
    ws::Level level = make_level({"..........", "..........", "##########"}, 24, 32);
    level.change[1].assign(3, ws::ChangeStep{});
    level.change[2].assign(5, ws::ChangeStep{});
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 8);
    ws::set_helmet(w, level, 1);
    const int x = w.x.to_int();
    const uint32_t clock = w.time_left;
    run(w, level, ws::kBtnRight, 3);  // the player holds still and the clock waits
    CHECK(w.x.to_int() == x && w.time_left == clock);
    ws::set_helmet(w, level, 2);  // off with the old one, on with the new
    CHECK(w.change_length == 8);
    int helmet = 0;
    CHECK(ws::change_step(w, level, helmet) != nullptr && helmet == 1);
    run(w, level, 0, 3);
    CHECK(ws::change_step(w, level, helmet) != nullptr && helmet == 2);
    run(w, level, 0, 5);
    CHECK(ws::change_step(w, level, helmet) == nullptr);
    run(w, level, ws::kBtnRight, 20);
    CHECK(w.x.to_int() > x);
    w.cues.clear();
    ws::set_helmet(w, level, 2);  // the one he wears already: heard, and nothing changes
    CHECK(w.cues.size() == 1 && w.cues[0] == 0x2A);

    w.dead = true;  // struck down with a helmet on: it comes off first, then he is thrown
    run(w, level, 0, 1);
    CHECK(w.dying == 1 && w.helmet == 0 && w.vy == ws::Fixed{});
    CHECK(ws::change_step(w, level, helmet) != nullptr && helmet == 2);
    run(w, level, 0, 5);
    CHECK(w.vy == ws::Fixed::from_int(-4));
    run(w, level, 0, 120);
    CHECK(w.gone);

    // Out of time: the alarm again a second later. Fallen out with a helmet on: its coming off is heard.
    const auto count = [&](ws::World& dead, uint8_t cue, int frames) {
        int heard = 0;
        for (int i = 0; i < frames; ++i) {
            run(dead, level, 0, 1);
            heard += static_cast<int>(std::count(dead.cues.begin(), dead.cues.end(), cue));
        }
        return heard;
    };
    ws::World late;
    ws::level_world_init(late, level);
    run(late, level, 0, 8);
    late.time_left = 1;
    CHECK(count(late, 0x51, 70) == 2);
    ws::World fallen;
    ws::level_world_init(fallen, level);
    run(fallen, level, 0, 8);
    fallen.helmet = 2;
    fallen.y = ws::Fixed::from_int(level.height * ws::kBlockSize + 8);
    CHECK(count(fallen, 0x68, 40) == 1);
}

void test_cards() {
    // A card file with one empty picture, one one-pixel letter and one level.
    std::vector<uint8_t> file = {'W', 'S', 'C', 'D', 2, 0, 1, 0};
    file.insert(file.end(), 32 * 3 + ws::kCardWidth * ws::kCardHeight, 0);
    const uint8_t rest[] = {1, 0, 0, 0, 0, 0, 1, 0, 1, 0, 5, 1, 0, 0, 1, 0, 100, 0, 50, 0,
                            0, 0, 0};  // the player's label
    file.insert(file.end(), std::begin(rest), std::end(rest));
    ws::Cards cards;
    std::string error;
    CHECK(ws::load_cards(file.data(), file.size(), cards, error));
    CHECK(!ws::load_cards(file.data(), file.size() - 1, cards, error));
    CHECK(ws::load_cards(file.data(), file.size(), cards, error));
    // "PLAYER" is one picture 96 pixels wide: a narrower limit once threw the whole file away.
    std::vector<uint8_t> wide = file;
    const size_t glyph = 8 + 32 * 3 + ws::kCardWidth * ws::kCardHeight + 2;
    wide[glyph + 4] = 96;
    wide.insert(wide.begin() + static_cast<std::ptrdiff_t>(glyph + 8), 95, 0);
    ws::Cards labelled;
    CHECK(ws::load_cards(wide.data(), wide.size(), labelled, error));
    int x = 0, y = 0;
    ws::card_letter_position(cards.levels[0].letters[0], 0, 0, 0, x, y);
    CHECK(x < 0 || x >= ws::kCardWidth || y < 0 || y >= ws::kCardHeight);  // comes in from outside
    ws::card_letter_position(cards.levels[0].letters[0], 0, 0, ws::kCardFlight, x, y);
    CHECK(x == 100 && y == 50);
    ws::Framebuffer fb;
    ws::render_card(fb, cards, 0, 1000);
    CHECK(fb.pixels()[50 * 320 + 100] == 21);
    ws::render_card(fb, cards, 0, 1000, 2);  // two playing: the label comes too
    CHECK(fb.pixels()[0xC0 * 320 + 0x60] == 21 && fb.pixels()[0xC8 * 320 + 0xD0] == 21);
}

void test_controls() {
    ws::Controls controls;
    CHECK(ws::apply_controls(controls, ws::kBtnJump | ws::kBtnLeft) == (ws::kBtnJump | ws::kBtnLeft));
    controls.fast = true;  // running unless the button is held
    CHECK(ws::apply_controls(controls, 0) == (ws::kBtnAction | ws::kRunInverted));
    CHECK(ws::apply_controls(controls, ws::kBtnAction) == ws::kRunInverted);

    int cursor = 0;
    bool moved = false;
    controls = ws::Controls{};
    CHECK(ws::options_press(controls, cursor, ws::kBtnRight, moved) && moved && controls.two_pads);
    CHECK(ws::options_press(controls, cursor, ws::kBtnDown, moved) && cursor == 1);
    CHECK(ws::options_press(controls, cursor, ws::kBtnRight, moved) && moved && controls.fast);
    for (int i = 0; i < 9; ++i) ws::options_press(controls, cursor, ws::kBtnDown, moved);
    CHECK(cursor == ws::kOptionsRows - 1);
    CHECK(!ws::options_press(controls, cursor, ws::kBtnLeft, moved));  // out through "exit"
    cursor = 0;
    CHECK(!ws::options_press(controls, cursor, ws::kBtnStart, moved));
}

void test_demos() {
    std::vector<uint8_t> file = {'W', 'S', 'D', 'M', 2, 0, 1, 0, 0x1B, 0, 1, 0, 3, 0, 8, 8, 0x50};
    std::vector<ws::Demo> demos;
    std::string error;
    CHECK(ws::load_demos(file.data(), file.size(), demos, error));
    CHECK(demos.size() == 1 && demos[0].level == 0x1B && demos[0].alone && demos[0].inputs.size() == 3 &&
          demos[0].inputs[2] == 0x50);
    CHECK(!ws::load_demos(file.data(), file.size() - 1, demos, error));
    CHECK(demos.empty());
}

void test_ledge_climb() {
    // In the air against a ledge, a fresh press of jump puts the plain kid on top of it.
    ws::Level level = make_level({"......", "......", "......", "......", "...###", "######"}, 34, 79);
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 20);
    CHECK(w.on_ground);
    w.x = ws::Fixed::from_int(48 - level.physics.half_width - 1);
    w.y = ws::Fixed::from_int(72);  // feet 8 px below the top of the ledge
    w.on_ground = false;
    run(w, level, ws::kBtnRight, 0);
    run(w, level, ws::kBtnJump, 1);
    CHECK(w.on_ground && w.y.to_int() == 64 && w.x.to_int() == 48 - level.physics.half_width - 1 + level.physics.half_width + 5);
}

// The camera eases to the player: feet 160 pixels down, within 4 of the middle.
void test_camera() {
    std::vector<std::string> rows(40, std::string(60, '.'));
    rows[17] = std::string(60, '#');
    ws::Level level = make_level(rows, 480, 271);
    ws::World w;
    ws::level_world_init(w, level);
    CHECK(w.camera_x.to_int() == 320 && w.camera_y.to_int() == 224);  // the screenful holding the start
    run(w, level, 0, 60);
    const int dx = w.x.to_int() - w.camera_x.to_int(), dy = w.y.to_int() - 1 - w.camera_y.to_int();
    CHECK(dx >= 156 && dx <= 165 && dy >= 156 && dy <= 165);
    const int before = w.camera_y.to_int();
    run(w, level, ws::kBtnDown, 29);
    CHECK(w.camera_y.to_int() == before);
    run(w, level, ws::kBtnDown, 60);
    CHECK(w.camera_y.to_int() > before + 30);
}

// The advancing wall drags the camera along and kills the player it reaches.
void test_wall() {
    std::vector<std::string> rows(20, std::string(120, '.'));
    rows[17] = std::string(120, '#');
    ws::Level level = make_level(rows, 480, 271);
    level.wall = 1;
    level.wall_pictures.assign(4 * 48 * 48, 1);
    ws::World w;
    ws::level_world_init(w, level);
    CHECK(w.wall_x.to_int() == 320 + 0x30);
    run(w, level, 0, 8);
    CHECK(!w.dead);
    const int camera = w.camera_x.to_int();
    CHECK(camera >= w.wall_x.to_int());  // pushed along
    run(w, level, 0, 400);
    CHECK(w.dead);
}

void test_walkers_and_slopes() {
    // A walker turns where the floor begins to slope down, as in the original.
    ws::Level level = make_level({"..........", "..........", "##########"}, 24, 32);
    level.shapes[static_cast<size_t>(level.index(5, 2))] = ws::Shape::kSlopeUpLeft;
    ws::EnemyKind kind;
    kind.kind = 1;
    kind.turn_first = 0;
    level.enemy_kinds.push_back(kind);
    ws::Spawn spawn;
    spawn.kind = 1;
    spawn.x = 40;
    spawn.y = 31;
    level.spawns.push_back(spawn);
    ws::World w;
    ws::level_world_init(w, level);
    w.health = 100;  // the walker reaches the player, and a dead one stops the enemies
    int furthest = 0;
    for (int i = 0; i < 200 && !w.enemies.empty(); ++i) {
        run(w, level, 0, 1);
        furthest = std::max(furthest, w.enemies[0].x.to_int());
    }
    CHECK(furthest > 60 && furthest < 5 * ws::kBlockSize);
}

void test_emptied_boxes() {
    ws::World w;
    w.place = 3;
    ws::items_spawn(w, 11, 4, 5);  // an extra life
    ws::items_spawn(w, 11, 4, 5);  // the same box again, after a death
    CHECK(w.items.size() == 2 && w.items[0].kind == 11 && w.items[1].kind == 0);
    w.place = 4;
    ws::items_spawn(w, 11, 4, 5);  // the same cell of another level
    CHECK(w.items.back().kind == 11);
    ws::Level level = make_level({"..........", "##########"}, 24, 32);
    ws::level_world_init(w, level);
    CHECK(w.emptied.size() == 2 && w.place == 4);
}

void test_bumps() {
    int dy = 0;
    CHECK(ws::bump_offset(ws::Bump::Kind::kBox, 0, dy) && dy == -2);
    CHECK(ws::bump_offset(ws::Bump::Kind::kBox, 5, dy) && dy == -12);
    CHECK(ws::bump_offset(ws::Bump::Kind::kBox, 30, dy) && dy == 2);
    CHECK(ws::bump_offset(ws::Bump::Kind::kBox, 32, dy) && dy == 2);
    CHECK(!ws::bump_offset(ws::Bump::Kind::kBox, 33, dy));
    CHECK(ws::bump_offset(ws::Bump::Kind::kSlider, 3, dy) && dy == -8);
    CHECK(ws::bump_offset(ws::Bump::Kind::kSlider, 7, dy) && dy == 0);
    CHECK(ws::bump_offset(ws::Bump::Kind::kSlider, 8, dy) && dy == 0 && !ws::bump_offset(ws::Bump::Kind::kSlider, 52, dy));
    CHECK(ws::bump_offset(ws::Bump::Kind::kRiser, 0, dy) && dy == 14);
    CHECK(ws::bump_offset(ws::Bump::Kind::kRiser, 23, dy) && dy == 0);
}

// The F1 menu: keys and clicks change what they should, and its settings survive being written and read.
void test_menu() {
    ws::Menu menu;
    ws::Settings s;
    ws::Controls c;
    ws::menu_open(menu);
    CHECK(menu.open && menu.tab == ws::kTabGame && menu.row == ws::kRowTabs);
    ws::menu_key(menu, s, c, ws::MenuKey::kAccept);  // into the tab
    CHECK(ws::menu_key(menu, s, c, ws::MenuKey::kAccept) == ws::MenuAction::kClose);
    ws::menu_key(menu, s, c, ws::MenuKey::kUp);
    CHECK(menu.row == ws::kRowTabs);
    ws::menu_key(menu, s, c, ws::MenuKey::kRight);  // on the tabs, left and right change tab
    CHECK(menu.tab == ws::kTabVideo && menu.row == ws::kRowTabs);
    ws::menu_key(menu, s, c, ws::MenuKey::kLeft);
    ws::menu_key(menu, s, c, ws::MenuKey::kAccept);  // into the tab
    CHECK(menu.tab == ws::kTabGame && menu.row == 0);
    ws::menu_key(menu, s, c, ws::MenuKey::kRight);  // a command: left and right do nothing
    CHECK(menu.tab == ws::kTabGame && menu.row == 0);
    ws::menu_key(menu, s, c, ws::MenuKey::kUp);
    ws::menu_key(menu, s, c, ws::MenuKey::kUp);
    CHECK(menu.row == 7 && ws::menu_key(menu, s, c, ws::MenuKey::kAccept) == ws::MenuAction::kQuit);
    ws::menu_key(menu, s, c, ws::MenuKey::kNextTab);  // the cursor goes back to the tabs
    CHECK(menu.row == ws::kRowTabs);
    ws::menu_key(menu, s, c, ws::MenuKey::kDown);
    ws::menu_key(menu, s, c, ws::MenuKey::kDown);
    CHECK(s.widescreen);  // the second line, on unless turned off
    ws::menu_key(menu, s, c, ws::MenuKey::kRight);
    CHECK(!s.widescreen);
    ws::menu_key(menu, s, c, ws::MenuKey::kRight);
    ws::menu_key(menu, s, c, ws::MenuKey::kDown);
    ws::menu_key(menu, s, c, ws::MenuKey::kRight);
    CHECK(menu.tab == ws::kTabVideo && menu.row == 2 && s.widescreen && s.scale == 4);
    for (int i = 0; i < 10; ++i) ws::menu_key(menu, s, c, ws::MenuKey::kRight);
    CHECK(s.scale == ws::kMaxScale);
    ws::menu_key(menu, s, c, ws::MenuKey::kPreviousTab);
    ws::menu_key(menu, s, c, ws::MenuKey::kPreviousTab);
    CHECK(menu.tab == ws::kTabHacks && ws::menu_rows(menu) == 11);
    menu.row = 5;  // the jump hack goes round three, the speed round 50, 75 and 100
    ws::menu_key(menu, s, c, ws::MenuKey::kRight);
    ws::menu_key(menu, s, c, ws::MenuKey::kRight);
    CHECK(s.jump_hack == 2);
    ws::menu_key(menu, s, c, ws::MenuKey::kRight);
    CHECK(s.jump_hack == 0);
    menu.row = 10;
    ws::menu_key(menu, s, c, ws::MenuKey::kLeft);
    CHECK(s.game_speed == 75);
    for (int i = 0; i < 5; ++i) ws::menu_key(menu, s, c, ws::MenuKey::kRight);
    CHECK(s.game_speed == 200);
    ws::menu_key(menu, s, c, ws::MenuKey::kRight);  // round to the slowest
    CHECK(s.game_speed == 50);
    for (int i = 0; i < 2; ++i) ws::menu_key(menu, s, c, ws::MenuKey::kRight);
    CHECK(s.game_speed == 100);  // the last tab: round the end
    menu.row = 0;
    CHECK(s.flash_hits);
    ws::menu_key(menu, s, c, ws::MenuKey::kAccept);
    CHECK(!s.flash_hits);
    ws::menu_key(menu, s, c, ws::MenuKey::kRight);
    CHECK(s.flash_hits && menu.tab == ws::kTabHacks);
    ws::menu_key(menu, s, c, ws::MenuKey::kNextTab);
    CHECK(menu.tab == ws::kTabGame);

    ws::menu_show_slot(menu);  // row 3: the slot
    CHECK(menu.tab == ws::kTabGame && menu.row == 3);

    std::vector<uint8_t> tone = {0, 128, 255, 7};
    ws::adjust_picture(tone, 0, 0);
    CHECK((tone == std::vector<uint8_t>{0, 128, 255, 7}));
    ws::adjust_picture(tone, -10, -20);  // half the contrast, 30 levels darker; alpha is left alone
    CHECK((tone == std::vector<uint8_t>{34, 98, 161, 7}));
    std::vector<uint8_t> colour = {200, 100, 50, 7};
    ws::adjust_picture(colour, 0, 0, -ws::kMaxTone);  // black and white
    CHECK((colour == std::vector<uint8_t>{124, 124, 124, 7}));
    colour = {200, 100, 50, 7};
    ws::adjust_picture(colour, 0, 0, ws::kMaxTone);  // twice the colour, within what there is
    CHECK((colour == std::vector<uint8_t>{255, 76, 0, 7}));
    ws::Framebuffer fb(ws::kMenuWidth, ws::kMenuHeight);
    ws::Framebuffer small(ws::kMenuSmallWidth, ws::kMenuSmallHeight);
    ws::render_menu(fb, small, menu, s, c, ws::MenuView{});
    // clicks: every tab is reached along the strip, and a row of the audio tab changes
    bool reached[ws::kMenuTabs] = {};
    for (int x = 0; x < fb.width(); ++x) {
        ws::menu_click(menu, s, c, x, 136, false);
        reached[menu.tab] = true;
    }
    for (const bool got : reached) CHECK(got);
    menu.tab = ws::kTabAudio;
    ws::menu_click(menu, s, c, 80, 180, true);
    CHECK(s.music == ws::kMaxVolume - 1 && s.effects == ws::kMaxVolume);
    ws::menu_point(menu, s, 80, 210);
    CHECK(menu.row == 1);

    ws::Settings read;
    ws::Controls controls;
    c.fast = true;
    s.mute = true;
    ws::read_settings(ws::write_settings(s, c) + "music_volume\nunknown 3\nscale 99\n", read, controls);
    CHECK(read.music == s.music && read.effects == s.effects && read.mute && read.scale == ws::kMaxScale && controls.fast);
}

// A state taken out, written to a save file and read back goes on exactly as the game it was taken from.
void test_saved_games() {
    const std::vector<std::string> rows = {"..........", "..........", "##########"};
    ws::Level level = make_level(rows, 24, 32);
    ws::World w;
    ws::level_world_init(w, level);
    ws::Input right;
    right.held = ws::kBtnRight;
    for (int i = 0; i < 20; ++i) ws::level_world_step(w, right, level);
    ws::SaveGame save;
    save.year = 2000;
    save.picture_width = save.picture_height = 1;
    save.picture = {1, 2, 3};
    save.seat = {7, ws::take_snapshot(w, level)};
    std::vector<uint8_t> file = ws::write_save(save);
    for (int i = 0; i < 30; ++i) ws::level_world_step(w, right, level);
    const uint64_t went_to = ws::world_hash(w);

    ws::SaveGame read;
    CHECK(ws::read_save(file.data(), file.size(), read));
    CHECK(read.year == 2000 && read.seat.level_number == 7 && read.picture == save.picture && !read.two_players);
    ws::Level again = make_level(rows, 24, 32);
    ws::World loaded;
    CHECK(ws::snapshot_fits(read.seat.state, again));
    ws::restore_snapshot(read.seat.state, loaded, again);
    for (int i = 0; i < 30; ++i) ws::level_world_step(loaded, right, again);
    CHECK(ws::world_hash(loaded) == went_to);
    ws::Level other = make_level({"....", "####"}, 8, 0);
    CHECK(!ws::snapshot_fits(read.seat.state, other));
    file[file.size() / 2] ^= 1;
    CHECK(!ws::read_save(file.data(), file.size(), read));
    CHECK(!ws::read_save(file.data(), 5, read));
}

// The rewind's history goes back two frames a step to the oldest it holds; the tape gives as much sound as it took.
void test_rewind() {
    rewindfx::History<int> history{4, 2};
    for (int i = 1; i <= 6; ++i) history.record(i);
    CHECK(history.size() == 4);
    CHECK(history.back() == 5);
    CHECK(history.back() == 3);
    CHECK(!history.back().has_value());
    rewindfx::Tape tape{4, 2};
    CHECK(tape.rewind().empty());
    const std::vector<float> frame(100, 0.5F);
    tape.record(frame);
    CHECK(tape.rewind().size() == frame.size() && tape.size() == 0);
}

// Filters start off, can be switched, set and moved from the menu; bindings are kept one to an action.
void test_menu_extras() {
    ws::Menu menu;
    ws::Settings s;
    ws::Controls c;
    CHECK(!s.shaders.active() && s.autosave && s.vibration);
    ws::menu_open(menu);
    menu.tab = ws::kTabShaders;
    menu.row = 0;
    // Scale2x is held first: it does not go down, nor does the next one go above it
    const int held = s.shaders.items()[0].effect;
    CHECK(!s.shaders.move(0, 1) && !s.shaders.move(1, -1) && s.shaders.items()[0].effect == held);
    CHECK(retrofx::Chain::parse("crt:1;scale2x:1").items()[0].effect == held);
    // of the two smoothers one at most is on
    s.shaders.toggle(0);
    s.shaders.toggle(1);
    CHECK(!s.shaders.items()[0].enabled && s.shaders.items()[1].enabled && !s.shaders.move(2, -1));
    s.shaders.toggle(1);
    const retrofx::Chain both = retrofx::Chain::parse("crt:1;xbr:1;scale2x:1");
    CHECK(both.items()[0].enabled && !both.items()[1].enabled && both.items()[2].enabled);
    // the fifth filter has nothing to set, the one after it has
    for (int i = 0; i < 5; ++i) ws::menu_key(menu, s, c, ws::MenuKey::kDown);
    ws::menu_key(menu, s, c, ws::MenuKey::kAccept);  // the check box
    CHECK(s.shaders.items()[4].enabled);
    const int first = s.shaders.items()[4].effect;
    ws::menu_key(menu, s, c, ws::MenuKey::kRight);
    ws::menu_key(menu, s, c, ws::MenuKey::kAccept);  // the arrow down
    CHECK(menu.row == 6 && s.shaders.items()[5].effect == first);
    // with nothing to set, the row ends at the arrow up
    for (int i = 0; i < 5; ++i) ws::menu_key(menu, s, c, ws::MenuKey::kRight);
    ws::menu_key(menu, s, c, ws::MenuKey::kAccept);
    CHECK(menu.row == 5 && menu.filter == -1 && s.shaders.items()[4].effect == first);
    ws::menu_key(menu, s, c, ws::MenuKey::kMoveDown);
    ws::menu_key(menu, s, c, ws::MenuKey::kUp);  // the other one, which has options
    ws::menu_key(menu, s, c, ws::MenuKey::kRight);
    ws::menu_key(menu, s, c, ws::MenuKey::kAccept);
    CHECK(menu.filter == 4 && menu.row == 0);
    ws::menu_key(menu, s, c, ws::MenuKey::kBack);
    ws::menu_key(menu, s, c, ws::MenuKey::kDown);
    menu.column = 0;
    menu.filter = 5;  // the page of the one with nothing to set
    menu.row = 0;
    ws::menu_key(menu, s, c, ws::MenuKey::kDown);
    ws::menu_key(menu, s, c, ws::MenuKey::kLeft);
    CHECK(menu.filter == 4 && s.shaders.items()[4].effect == first);
    CHECK(ws::menu_key(menu, s, c, ws::MenuKey::kBack) == ws::MenuAction::kNone && menu.filter == -1 && menu.row == 5);
    menu.row = 0;
    ws::menu_key(menu, s, c, ws::MenuKey::kAccept);
    CHECK(s.see_through);

    menu.tab = ws::kTabGame;
    menu.row = 1;
    CHECK(ws::menu_key(menu, s, c, ws::MenuKey::kAccept) == ws::MenuAction::kSave);
    menu.row = 3;
    ws::menu_key(menu, s, c, ws::MenuKey::kLeft);
    CHECK(s.slot == ws::kAutoSlot);

    menu.tab = ws::kTabControls;
    menu.row = menu.top = 0;
    for (int i = 0; i < 4 + ws::kBindRewind; ++i) ws::menu_key(menu, s, c, ws::MenuKey::kDown);
    ws::menu_key(menu, s, c, ws::MenuKey::kAccept);
    CHECK(menu.binding == ws::kBindRewind);
    ws::menu_bind(menu, s, s.keys[ws::kBindSave]);
    CHECK(menu.binding == -1 && s.keys[ws::kBindRewind] == 62 && s.keys[ws::kBindSave] == ws::kUnbound);
    // the other column binds the controller's button; taking one in use leaves its action without
    ws::menu_key(menu, s, c, ws::MenuKey::kRight);
    ws::menu_key(menu, s, c, ws::MenuKey::kAccept);
    CHECK(menu.binding == ws::kBindRewind + ws::kBinds);
    ws::menu_bind(menu, s, s.pads[ws::kBindJump]);
    CHECK(s.pads[ws::kBindRewind] == 0 && s.pads[ws::kBindJump] == ws::kUnbound);

    ws::Settings read;
    ws::Controls controls;
    s.dead_zone = 50;
    ws::read_settings(ws::write_settings(s, c), read, controls);
    CHECK(read.shaders == s.shaders && read.see_through && read.slot == s.slot && read.dead_zone == 50);
    CHECK(read.keys == s.keys && read.pads == s.pads);
    menu.row = 4 + ws::kBinds;
    ws::menu_key(menu, s, c, ws::MenuKey::kAccept);
    CHECK(s.keys == ws::Settings{}.keys && s.pads == ws::Settings{}.pads);
}

void test_crumbling() {
    // The floor under the player is a crumbling block that fires to the right into another one.
    ws::Level level = make_level({"..........", "..........", "##########"}, 24, 32);
    level.has_surfaces = false;
    for (const int x : {1, 5}) {
        ws::Trigger t;
        t.cell = static_cast<uint32_t>(level.index(x, 2));
        t.kind = ws::Block::kCrumbler;
        t.content = x == 1 ? 2 : 0;
        level.triggers.push_back(t);
    }
    level.map[static_cast<size_t>(level.index(2, 2))] = 0;
    level.shapes[static_cast<size_t>(level.index(2, 2))] = ws::Shape::kEmpty;  // room for the shard to fly
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 8);
    CHECK(level.shape_at(1, 2) == ws::Shape::kSolid && level.crumbling.size() == 1);
    run(w, level, 0, 60);
    CHECK(level.shape_at(1, 2) == ws::Shape::kEmpty);
    CHECK(level.crumbling.empty() && level.shards.empty());

    // A shard looks at the first cell it moves into only on the frame after it gets there.
    ws::Level stack = make_level({"..........", "..........", "##########", "##########"}, 24, 32);
    stack.has_surfaces = false;
    for (const int y : {2, 3}) {
        ws::Trigger t;
        t.cell = static_cast<uint32_t>(stack.index(1, y));
        t.kind = ws::Block::kCrumbler;
        t.content = y == 2 ? 4 : 0;  // the upper one fires downwards
        stack.triggers.push_back(t);
    }
    ws::level_world_init(w, stack);
    int first = 0, second = 0;
    for (int i = 1; i < 30 && second == 0; ++i) {
        run(w, stack, 0, 1);
        if (first == 0 && stack.crumbling.size() == 1) first = i;
        if (stack.crumbling.size() == 2) second = i;
    }
    CHECK(first != 0 && second == first + 2);
}

void test_platforms() {
    // A platform going right carries whoever stands on it; one that falls gives way under him.
    ws::Level level = make_level({"..........", "..........", "..........", "..........", "##########"}, 24, 64);
    level.has_surfaces = false;
    ws::Platform p;
    p.x0 = 16;
    p.y0 = 40;
    p.right = p.bottom = 1000;
    p.width = 3;
    p.legs.push_back({1000, 0x10000, 0});
    level.platforms.push_back(p);
    ws::World w;
    ws::level_world_init(w, level);
    w.y = ws::Fixed::from_int(36);  // just above it
    w.on_ground = false;
    run(w, level, 0, 10);
    CHECK(w.riding == 1 && w.on_ground && w.y.to_int() == 40);
    const int x = w.x.to_int();
    run(w, level, 0, 20);
    CHECK(w.x.to_int() == x + 20 && w.y.to_int() == 40);

    level.platforms[0] = p;
    level.platforms[0].legs.clear();
    level.platforms[0].behaviour = ws::Platform::kFalls;
    ws::level_world_init(w, level);
    w.y = ws::Fixed::from_int(36);
    w.on_ground = false;
    run(w, level, 0, 30);
    CHECK(level.platforms[0].y.to_int() > 40);
    run(w, level, 0, 60);
    CHECK(w.riding == 0 && w.on_ground && w.y.to_int() == 64);  // left on the floor
}

void test_thrown_away() {
    // A charging player beats a walker from the side: it flies up, through everything, and is gone below the picture.
    ws::Level level = make_level({"..........", "..........", "..........", "..........", "..........", "##########"}, 24, 80);
    ws::EnemyKind kind;
    kind.kind = 4;
    kind.turn_first = 0;
    kind.speed = 0;
    level.enemy_kinds.push_back(kind);
    ws::Spawn spawn;
    spawn.kind = 4;
    spawn.x = 60;
    spawn.y = 79;
    level.spawns.push_back(spawn);
    ws::World w;
    ws::level_world_init(w, level);
    for (int i = 0; i < 60 && !w.enemies.empty() && w.enemies[0].state != ws::Enemy::State::kDying; ++i) {
        w.charge = ws::kCharged;
        w.x = ws::Fixed::from_int(58);
        run(w, level, 0, 1);
    }
    CHECK(!w.enemies.empty() && w.enemies[0].thrown);
    const int from = w.enemies.empty() ? 0 : w.enemies[0].y.to_int();
    run(w, level, 0, 10);
    CHECK(!w.enemies.empty() && w.enemies[0].y.to_int() < from - 20);
    run(w, level, 0, 120);
    CHECK(w.enemies.empty() || w.enemies[0].state == ws::Enemy::State::kGone);
}

void test_scorpion_tail() {
    // Landing on a scorpion's tail, above its body, throws the player up and hurts him.
    ws::Level level = make_level({"..........", "..........", "..........", "..........", "..........", "##########"}, 24, 80);
    ws::EnemyKind kind;
    kind.kind = 19;
    kind.style = ws::EnemyStyle::kPursuer;
    kind.turn_first = 0;
    kind.speed = 0;
    kind.box_x = -9, kind.box_y = -22, kind.box_w = 18, kind.box_h = 22;
    level.enemy_kinds.push_back(kind);
    ws::Spawn spawn;
    spawn.kind = 19;
    spawn.x = 80;
    spawn.y = 79;
    level.spawns.push_back(spawn);
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 30);
    CHECK(!w.enemies.empty());
    if (w.enemies.empty()) return;
    const int before = w.health, hits = w.enemies[0].hits;
    w.x = w.enemies[0].x;  // the tail reaches over the middle of the body
    w.y = ws::Fixed::from_int(30);
    w.on_ground = false;
    bool thrown_up = false;
    for (int i = 0; i < 60 && !thrown_up; ++i) {
        run(w, level, 0, 1);
        thrown_up = w.vy.raw < 0;
    }
    CHECK(thrown_up && w.health == before - 1);
    CHECK(!w.enemies.empty() && w.enemies[0].hits == hits);
}

void test_extra_life_banner() {
    // "EXTRA LIFE" comes in from the left of the view and stays round it, turning back at its bounds.
    int x = 0, y = 0;
    ws::extra_life_place(0, x, y);
    CHECK(x == -62 && y == 4);
    bool inside = true;
    for (int age = 40; age < 600; ++age) {
        ws::extra_life_place(age, x, y);
        inside = inside && x >= -10 && x <= 210 && y >= 4 && y <= 220;
    }
    CHECK(inside);
}

void test_shoved_shy_walker() {
    // A charging player only sends the shy walker sliding; he slows down and walks again.
    ws::Level level = make_level({"....................", "....................", "####################"}, 24, 31);
    ws::EnemyKind kind;
    kind.kind = 9;
    kind.style = ws::EnemyStyle::kShy;
    kind.turn_first = 0;
    kind.speed = 0x8000;
    level.enemy_kinds.push_back(kind);
    ws::Spawn spawn;
    spawn.kind = 9;
    spawn.x = 100;
    spawn.y = 31;
    level.spawns.push_back(spawn);
    ws::World w;
    ws::level_world_init(w, level);
    for (int i = 0; i < 90 && !w.enemies.empty() && w.enemies[0].stage != 2; ++i) {
        w.charge = ws::kCharged;
        w.x = w.enemies[0].x - ws::Fixed::from_int(8);
        w.vx = ws::Fixed::from_int(3);
        run(w, level, 0, 1);
    }
    CHECK(!w.enemies.empty() && w.enemies[0].stage == 2);
    if (w.enemies.empty()) return;
    const int from = w.enemies[0].x.to_int();
    w.x = ws::Fixed::from_int(24);
    run(w, level, 0, 40);
    CHECK(w.enemies[0].stage != 2 && w.enemies[0].x.to_int() > from + 40);
}

void test_flames() {
    // The burning walker leaves a flame as it sets out and one every round of its walk; they burn out.
    ws::Level level = make_level({"....................", "....................", "####################"}, 24, 32);
    ws::EnemyKind kind;
    kind.kind = 0;
    kind.turn_first = 0;
    kind.speed = 0x8000;
    kind.param[ws::kFireEvery] = 36;
    kind.param[ws::kFireLife] = 100;
    kind.param[ws::kFireMax] = 7;
    kind.param[ws::kFireBox] = -6, kind.param[ws::kFireBox + 1] = -4;
    kind.param[ws::kFireBox + 2] = 12, kind.param[ws::kFireBox + 3] = 4;
    level.enemy_kinds.push_back(kind);
    ws::Spawn spawn;
    spawn.kind = 0;
    spawn.x = 200;
    spawn.y = 31;
    level.spawns.push_back(spawn);
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 80);
    CHECK(w.shots.size() == 3);
    CHECK(!w.shots.empty() && w.shots[0].y.to_int() == 32 && w.shots[0].life == 100);
    w.enemies.clear();
    run(w, level, 0, 100);
    CHECK(w.shots.empty());
}

void test_spikers() {
    // A spiked block at foot level, spikes to the left, the player just beside it.
    ws::Level level = make_level({"..........", "...#......", "##########"}, 112, 32);
    level.has_surfaces = false;
    ws::Trigger t;
    t.cell = static_cast<uint32_t>(level.index(3, 1));
    t.kind = ws::Block::kSpiker;
    t.content = 8;
    level.triggers.push_back(t);
    ws::World w;
    ws::level_world_init(w, level);
    const int before = w.health;
    run(w, level, 0, 8);
    CHECK(level.spikers.empty());  // it was never seen coming in
    w.x = ws::Fixed::from_int(96);
    run(w, level, 0, 1);  // its column enters the window
    w.x = ws::Fixed::from_int(36);
    run(w, level, 0, 1);
    CHECK(level.spikers.size() == 1 && w.health == before);
    run(w, level, 0, 8);
    CHECK(w.health == before - 1);
}

void test_bonuses() {
    ws::World w;
    w.time_left = 155 * 60;  // 2:35
    w.took_item = true;
    w.play_ticks = 25 * 60;
    ws::BonusCount b = ws::level_bonuses(w, 10, 30);
    CHECK(b.bonuses.size() == 4 && b.speed_limit == 30);
    CHECK(b.bonuses[0].points == 2350 && b.bonuses[1].points == 5000);
    CHECK(b.bonuses[2].points == 10000 && b.bonuses[3].points == 10000);
    int frames = 0;
    while (b.count(w)) ++frames;
    CHECK(w.score == 27350 && frames > 120 && frames < 600);
    CHECK(ws::level_bonuses(w, 0, 20).bonuses.size() == 2);  // too slow, and no path
}

// Zero crossings of the left channel over a tenth of a second.
int crossings(ws::Chips& chips) {
    std::vector<int16_t> out(ws::Chips::kRate / 10 * 2);
    chips.render(out.data(), out.size() / 2);
    int n = 0;
    for (size_t i = 2; i < out.size(); i += 2) n += (out[i - 2] < 0) != (out[i] < 0) ? 1 : 0;
    return n;
}

void test_sound_chips() {
    ws::Chips chips;
    CHECK(crossings(chips) == 0);
    // the square chip: period 254 is 440 Hz
    chips.write_psg(0x80 | (254 & 15));
    chips.write_psg(254 >> 4);
    chips.write_psg(0x90);  // full volume
    int n = crossings(chips);
    CHECK(n >= 86 && n <= 89);
    chips.write_psg(0x9F);
    // the FM chip: one operator of channel 1 as a plain sine
    for (const uint8_t op : {uint8_t{0}, uint8_t{4}, uint8_t{8}, uint8_t{12}}) {
        chips.write_fm(0, static_cast<uint8_t>(0x30 + op), 0x01);
        chips.write_fm(0, static_cast<uint8_t>(0x40 + op), op == 0 ? 0x00 : 0x7F);
        chips.write_fm(0, static_cast<uint8_t>(0x50 + op), 0x1F);
        chips.write_fm(0, static_cast<uint8_t>(0x80 + op), 0x0F);
    }
    chips.write_fm(0, 0xB0, 0x07);
    chips.write_fm(0, 0xB4, 0xC0);
    chips.write_fm(0, 0xA4, 0x22);
    chips.write_fm(0, 0xA0, 0x69);
    chips.write_fm(0, 0x28, 0xF0);
    n = crossings(chips);
    CHECK(n > 40);
    // let go and pressed again at once, as the driver does with a repeated note: the note starts anew. A slow release
    // and a fast second decay make a key that stayed down fall silent
    chips.write_fm(0, 0x70, 0x14);
    chips.write_fm(0, 0x80, 0x00);
    const auto peak = [&] {
        std::vector<int16_t> out(ws::Chips::kRate / 100 * 2);
        chips.render(out.data(), out.size() / 2);
        int low = out[0], high = out[0];
        for (size_t i = 0; i < out.size(); i += 2) {
            low = std::min<int>(low, out[i]);
            high = std::max<int>(high, out[i]);
        }
        return high - low;
    };
    for (int i = 0; i < 100; ++i) peak();
    const int faded = peak();
    chips.write_fm(0, 0x28, 0x00);
    chips.write_fm(0, 0x28, 0xF0);
    CHECK(peak() > 4 * faded + 100);
}

void test_sound_driver() {
    ws::SoundBank bank;
    // one square-wave instrument, and a sequence of one channel: that instrument, length 24, pause 24, note 69, end
    bank.patches = {2, 0, 2, 0, 255, 0, 0, 255, 255};
    bank.sequences = {2, 0, 1, 5, 0, 0x61, 0, 0x98, 0xD8, 69, 0x60};
    for (size_t i = 0; i < bank.psg_period.size(); ++i) bank.psg_period[i] = 254;
    ws::SoundDriver driver(bank);
    std::vector<int16_t> out(ws::Chips::kRate / 4 * 2);
    const auto loudest = [&] {
        driver.render(out.data(), out.size() / 2);
        // peak to peak of the left side: the silent FM chip has a constant offset
        int low = out[0], high = out[0];
        for (size_t i = 0; i < out.size(); i += 2) {
            low = std::min<int>(low, out[i]);
            high = std::max<int>(high, out[i]);
        }
        return high - low;
    };
    CHECK(loudest() == 0);
    driver.start(0);
    CHECK(driver.playing(0) && loudest() > 500);
    loudest();
    loudest();
    CHECK(loudest() == 0 && !driver.playing(0));
}

// An effect is heard on both sides, whatever side its instrument asks for; a tune keeps its place.
void test_sound_centred() {
    ws::SoundBank bank;
    // an FM instrument all on the left, then as an effect (sequence 11) and as a tune (sequence 0)
    bank.patches = {2, 0, 0, 0, 0, 0x07, 0x80};
    for (int op = 0; op < 4; ++op)
        for (const int r : {1, 0, 31, 0, 0, 15}) bank.patches.push_back(static_cast<uint8_t>(r));
    bank.patches.resize(2 + 39, 0);
    bank.patches[2 + 37] = 0x0F;
    bank.sequences.assign(24, 0);
    for (size_t i = 0; i < 12; ++i) bank.sequences[2 * i] = 24;
    for (const uint8_t b : {1, 27, 0, 0x61, 0, 0x98, 0xD8, 69, 0x60}) bank.sequences.push_back(b);
    bank.fm_pitch.fill(644);
    const auto sides = [&](uint8_t sequence) {
        ws::SoundMix mix(bank);
        mix.start(sequence);
        std::vector<int16_t> out(ws::Chips::kRate / 8 * 2);
        mix.render(out.data(), out.size() / 2);
        std::array<int, 2> swing{};
        for (size_t side = 0; side < 2; ++side) {
            int low = out[side], high = out[side];
            for (size_t i = side; i < out.size(); i += 2) {
                low = std::min<int>(low, out[i]);
                high = std::max<int>(high, out[i]);
            }
            swing[side] = high - low;
        }
        return swing;
    };
    const auto effect = sides(11), tune = sides(0);
    CHECK(effect[0] > 500 && effect[1] == effect[0]);
    CHECK(tune[0] > 500 && tune[1] < tune[0] / 4);
}

// Music and effects apart: each has its volume, and an effect takes nothing from the tune.
void test_sound_mix() {
    ws::SoundBank bank;
    bank.patches = {2, 0, 2, 0, 255, 0, 0, 255, 255};
    // twelve sequences, all the same note: 0 is a tune, 11 an effect
    bank.sequences.assign(24, 0);
    for (size_t i = 0; i < 12; ++i) bank.sequences[2 * i] = 24;
    for (const uint8_t b : {1, 27, 0, 0x61, 0, 0x98, 0xD8, 69, 0x60}) bank.sequences.push_back(b);
    for (size_t i = 0; i < bank.psg_period.size(); ++i) bank.psg_period[i] = 254;
    const auto heard = [&](uint8_t sequence, int music, int effects) {
        ws::SoundMix mix(bank);
        mix.set_volumes(music, effects);
        std::vector<int16_t> out(ws::Chips::kRate / 4 * 2);
        mix.start(sequence);
        CHECK(mix.playing(sequence));
        mix.render(out.data(), out.size() / 2);
        int low = out[0], high = out[0];
        for (size_t i = 0; i < out.size(); i += 2) {
            low = std::min<int>(low, out[i]);
            high = std::max<int>(high, out[i]);
        }
        return high - low;
    };
    CHECK(ws::SoundMix::is_music(0) && !ws::SoundMix::is_music(11));
    const int full = heard(0, 10, 10);
    CHECK(full > 500 && heard(11, 10, 10) == full);
    CHECK(heard(0, 0, 10) == 0 && heard(11, 10, 0) == 0);
    CHECK(heard(0, 10, 0) == full && heard(11, 0, 10) == full);
    CHECK(heard(0, 5, 10) > full / 3 && heard(0, 5, 10) < 2 * full / 3);
    // three creatures' sounds hold every square of theirs, and a player's sound is still heard on top of them
    ws::SoundMix mix(bank);
    for (int i = 0; i < 3; ++i) mix.start(11, ws::SoundSource::kWorld);
    mix.start(11);
    mix.start(11, ws::SoundSource::kSecond);
    std::vector<int16_t> out(ws::Chips::kRate / 4 * 2);
    mix.render(out.data(), out.size() / 2);
    int low = out[0], high = out[0];
    for (size_t i = 0; i < out.size(); i += 2) {
        low = std::min<int>(low, out[i]);
        high = std::max<int>(high, out[i]);
    }
    CHECK(high - low > 9 * full / 2);  // five at once, less what the limiter takes
    mix.stop(11);
    CHECK(!mix.playing(11));
    // an effect that sets the tempo goes at its own, as it does alone
    for (const uint8_t b : {1, 36, 0, 0x68, 160, 0x61, 0, 0x98, 0xD8, 69, 0x60}) bank.sequences.push_back(b);
    bank.sequences[22] = static_cast<uint8_t>(bank.sequences.size() - 11);
    ws::SoundDriver alone(bank);
    ws::SoundMix paced(bank);
    alone.start(11);
    paced.start(11);
    std::vector<int16_t> expected(out.size());
    alone.render(expected.data(), expected.size() / 2);
    paced.render(out.data(), out.size() / 2);
    CHECK(out == expected);
}

void test_status_bar() {
    ws::Level level = make_level({"....", "####"}, 24, 16);
    ws::World w;
    w.time_left = 155 * 60;  // 2:35
    w.lives = 7;
    w.diamonds = 42;
    w.health = 1;
    ws::SpriteSet hud;
    hud.frames.resize(ws::kHudPictures + 1);
    for (size_t i = 0; i < hud.frames.size(); ++i)  // picture n is a dot of colour n + 1
        hud.frames[i] = ws::Frame{0, 0, 1, 1, {static_cast<uint8_t>(i % 15 + 1)}};
    hud.actions = {{0}, {0}};
    ws::Framebuffer fb(320, 224);
    ws::render_level(fb, level, w, nullptr, {}, {}, 0, &hud);
    const auto shows = [&](int x, int y, size_t picture) {
        return fb.pixels()[static_cast<size_t>(y * 320 + x)] == picture % 15 + 1;
    };
    CHECK(shows(16, 16, 2) && shows(24, 16, ws::kHudColon) && shows(29, 16, 3) && shows(37, 16, 5));
    CHECK(shows(272, 16, 7) && shows(280, 16, ws::kHudTimes) && shows(272, 36, 4) && shows(280, 36, 2));
    CHECK(shows(16, 36, ws::kHudPoint));
}

void test_scenery() {
    ws::Level level = make_level({"....", "####"}, 24, 16);
    level.tiles.resize(2);
    ws::TileTrack track;
    track.tiles = {1};
    track.ticks = {2, 3};
    track.pixels.assign(128, 1);
    std::fill(track.pixels.begin() + 64, track.pixels.end(), uint8_t{2});
    level.tile_tracks.push_back(track);
    ws::animate_scenery(level, 1);
    CHECK(level.tiles[1][0] == 1);
    ws::animate_scenery(level, 2);
    CHECK(level.tiles[1][63] == 2);
    ws::animate_scenery(level, 5);
    CHECK(level.tiles[1][0] == 1);
    ws::Palette p;
    p.colors[10] = {9, 0, 0};
    level.colour_period = 5;
    CHECK(ws::turned_colours(p, level, 4).colors[10].r == 9);
    CHECK(ws::turned_colours(p, level, 5).colors[7].r == 9);
}

void test_surfaces() {
    const std::vector<std::string> rows = {"....................", "....................", "####################"};
    // The speed after walking right for 30 frames on a floor made of `kind`, and what is left 20 frames after letting go.
    const auto walk = [&](ws::Block kind, int& later) {
        ws::Level level = make_level(rows, 24, 32);
        for (int x = 0; x < level.width; ++x) {
            ws::Trigger t;
            t.cell = static_cast<uint32_t>(level.index(x, 2));
            t.kind = kind;
            level.triggers.push_back(t);
        }
        level.has_surfaces = true;
        for (size_t i = 0; i < 9; ++i)
            level.surfaces.ground[i] = {i / 3 == 1 ? 4 << 16 : 2 << 16, i / 3 == 1 ? 0x200 : 0x2000, i / 3 == 1 ? 0x100 : 0x2000,
                                        0x2000, 4 << 16, 0x2000, 0x2000};
        ws::World w;
        ws::level_world_init(w, level);
        run(w, level, 0, 4);
        run(w, level, ws::kBtnRight, 30);
        const int speed = w.vx.raw;
        run(w, level, 0, 20);
        later = w.vx.raw;
        return speed;
    };
    int ice_left = 0, plain_left = 0;
    const int ice = walk(ws::Block::kIce, ice_left), plain = walk(ws::Block::kPlain, plain_left);
    CHECK(ice > 0 && ice < plain);                  // slow to get going
    CHECK(ice_left > plain_left && plain_left == 0);  // and slow to stop
}

void test_block_types() {
    // One special block over the player's head, two rows above the floor.
    const std::vector<std::string> rows = {"..........", "..........", "..........", "...#......",
                                           "..........", "..........", "##########"};
    const auto make = [&](ws::Block kind) {
        ws::Level level = make_level(rows, 56, 96);
        level.empty_block = 0;
        ws::Trigger t;
        t.cell = static_cast<uint32_t>(level.index(3, 3));
        t.kind = kind;
        level.triggers.push_back(t);
        return level;
    };
    const auto jump = [](ws::World& w, ws::Level& level) {
        ws::level_world_init(w, level);
        run(w, level, 0, 8);
        run(w, level, ws::kBtnJump, 30);
        run(w, level, 0, 30);
    };
    ws::World w;

    ws::Level riser = make(ws::Block::kRiser);
    jump(w, riser);
    CHECK(riser.shape_at(3, 3) == ws::Shape::kEmpty && riser.shape_at(3, 2) == ws::Shape::kSolid);
    CHECK(riser.trigger_at(3, 2) != nullptr && riser.trigger_at(3, 3) == nullptr);

    ws::Level grower = make(ws::Block::kGrower);
    jump(w, grower);
    for (int x = 2; x <= 4; ++x) CHECK(grower.shape_at(x, 2) == ws::Shape::kSolid);
    CHECK(grower.shape_at(3, 3) == ws::Shape::kSolid && grower.triggers.size() == 4);
    CHECK(grower.shows.empty() && grower.trigger_at(2, 2)->kind == ws::Block::kGrower);  // the copies have appeared
    jump(w, grower);  // the copies above leave no room: it disappears
    CHECK(grower.shape_at(3, 3) == ws::Shape::kEmpty && grower.trigger_at(3, 3) == nullptr);

    // A countdown block: blank while it shakes, then it counts, and at the end its lid flies and it is gone.
    ws::Level count = make(ws::Block::kCountdown);
    jump(w, count);
    CHECK(count.shows.size() == 1 && count.shape_at(3, 3) == ws::Shape::kSolid);
    run(w, count, 0, ws::kCountEnd);
    CHECK(count.shows.empty() && count.lids.size() == 1 && count.shape_at(3, 3) == ws::Shape::kEmpty);
    run(w, count, 0, 900);
    CHECK(count.lids.empty());
    CHECK(ws::count_shake_offset(5) == -12 && ws::count_shake_offset(11) == 0 && ws::count_shake_offset(30) == 2);

    // A ice block fires upwards and the shards break what they meet.
    ws::Level ice = make(ws::Block::kIce);
    ws::Trigger target;
    target.cell = static_cast<uint32_t>(ice.index(3, 0));
    target.kind = ws::Block::kBreakable;
    ice.map[target.cell] = 1;
    ice.shapes[target.cell] = ws::Shape::kSolid;
    ice.triggers.insert(ice.triggers.begin(), target);
    jump(w, ice);
    CHECK(ice.shape_at(3, 3) == ws::Shape::kEmpty && ice.shape_at(3, 0) == ws::Shape::kEmpty);
    CHECK(ice.shards.empty());
}

void test_blocks() {
    // A breakable, a prize, a hidden and a rubber cell, each two rows above the floor.
    const std::vector<std::string> rows = {
        "..........h.........", "..#...#.....h.......", "....................", "....................",
        "###############.####"};
    ws::Level level = make_level(rows, 40, 64);
    level.blocks.push_back(level.blocks[0]);  // block 2 stands for a spent prize
    level.used_block = 2;
    const auto add = [&level](int bx, int by, ws::Block kind) {
        ws::Trigger t;
        t.cell = static_cast<uint32_t>(level.index(bx, by));
        t.kind = kind;
        t.revealed = 1;
        level.triggers.push_back(t);
    };
    add(10, 0, ws::Block::kPlain);  // hidden, with room below it
    add(2, 1, ws::Block::kBreakable);
    add(6, 1, ws::Block::kPrize);
    add(12, 1, ws::Block::kPlain);  // hidden, flush above the head
    add(15, 4, ws::Block::kRubber);
    level.shapes[level.index(15, 4)] = ws::Shape::kSolid;

    ws::World w;
    ws::level_world_init(w, level);
    const auto jump_at = [&](int x) {
        w.x = ws::Fixed::from_int(x);
        w.y = ws::Fixed::from_int(64);
        w.vx = w.vy = ws::Fixed{};
        w.on_ground = true;
        run(w, level, 0, 8);
        run(w, level, ws::kBtnJump, 30);
        run(w, level, 0, 60);
    };
    jump_at(40);
    CHECK(level.shape_at(2, 1) == ws::Shape::kEmpty && level.map[level.index(2, 1)] == 0);
    jump_at(104);
    CHECK(level.map[level.index(6, 1)] == 2 && level.shape_at(6, 1) == ws::Shape::kSolid);
    jump_at(104);
    CHECK(level.shape_at(6, 1) == ws::Shape::kEmpty);
    CHECK(level.shape_at(10, 0) == ws::Shape::kHidden);
    jump_at(168);
    CHECK(level.shape_at(10, 0) == ws::Shape::kSolid);
    jump_at(200);
    CHECK(level.shape_at(12, 1) == ws::Shape::kHidden);  // the head never enters its row, as in the original (0xDFB0)
    CHECK(w.changes != 0);

    // Dropping onto rubber bounces back up.
    w.x = ws::Fixed::from_int(248);
    w.y = ws::Fixed::from_int(20);
    w.vx = w.vy = ws::Fixed{};
    w.on_ground = false;
    bool bounced = false;
    for (int i = 0; i < 60; ++i) {
        run(w, level, 0, 1);
        bounced = bounced || w.vy < ws::Fixed{};
    }
    CHECK(bounced);

    // The goal only exists when there is a next level.
    level.goal_x = 40;
    level.goal_y = 56;
    jump_at(40);
    CHECK(!w.finished);
    level.next_level = 1;
    jump_at(40);
    CHECK(w.finished);
}

void test_exit() {
    ws::Level level = make_level({"..........", "..........", "##########"}, 40, 32);
    ws::Exit e;
    e.cell = static_cast<uint32_t>(level.index(2, 2));
    e.level = 7;
    e.x = 100;
    e.y = 16;
    level.exits.push_back(e);
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, ws::kExitFrames - 5);
    CHECK(!w.finished);
    run(w, level, ws::kBtnJump, 1);  // leaving the block restarts the count
    CHECK(w.exit_timer == 0);
    run(w, level, 0, 60);
    CHECK(!w.finished);
    run(w, level, 0, ws::kExitFrames);
    CHECK(w.finished && w.to_level == 7 && w.to_point && w.to_x == 100 && w.to_y == 16);
}

ws::Level make_arena(int enemy_x, uint8_t extra_hits) {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.turn_first = 1000;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.extra_hits = extra_hits;
    s.x = static_cast<int16_t>(enemy_x);
    s.y = 47;
    level.spawns.push_back(s);
    level.health = 2;
    level.invulnerable_ticks = 20;
    return level;
}

void test_ground_pound() {
    // Helmet 6 falls onto a breakable box and breaks it; without the helmet the box stays.
    const std::vector<std::string> rows = {
        "....................", "....................", "....................", "....................",
        "....................", "....................", "....................", "....................",
        "....................", "....................", "####################"};
    for (const uint8_t helmet : {uint8_t{6}, uint8_t{0}}) {
        ws::Level level = make_level(rows, 104, 20);
        level.blocks.push_back(level.blocks[0]);
        level.used_block = 1;
        level.second_block = 1;
        ws::Trigger t;
        t.cell = static_cast<uint32_t>(level.index(6, 10));
        t.kind = ws::Block::kBreakable;
        t.revealed = 1;
        level.triggers.push_back(t);
        ws::World w;
        w.helmet = helmet;
        ws::level_world_init(w, level);
        run(w, level, 0, 120);
        CHECK((level.shape_at(6, 10) == ws::Shape::kEmpty) == (helmet == 6));
    }
}

void test_helmet_speed() {
    // Helmet 1 tops out at 2 pixels per frame walking and 4 running.
    const std::vector<std::string> arena = {std::string(60, '.'), std::string(60, '.'), std::string(60, '#')};
    for (const bool run_button : {false, true}) {
        ws::Level level = make_level(arena, 40, 32);
        ws::World w;
        w.helmet = 1;
        ws::level_world_init(w, level);
        run(w, level, 0, 5);
        run(w, level, ws::kBtnRight | (run_button ? ws::kBtnAction : 0), 40);
        // without run it loses 0x2000 as soon as it is at 2, so it alternates between the two
        if (run_button)
            CHECK(w.vx.raw == 4 * 65536);
        else
            CHECK(w.vx.raw == 2 * 65536 || w.vx.raw == 2 * 65536 - 0x2000);
    }
}

void test_hurting_cells() {
    // Standing on a harmful cell costs hit points, one hit per invulnerability period; a clear cell does not.
    const std::vector<std::string> rows = {"....................", "....................", "....................",
                                           "....................", "####################"};
    for (const bool on_spikes : {true, false}) {
        ws::Level level = make_level(rows, 104, 64);
        level.health = 3;
        level.invulnerable_ticks = 30;
        level.hurting.push_back(static_cast<uint32_t>(level.index(on_spikes ? 6 : 12, 4)));
        ws::World w;
        ws::level_world_init(w, level);
        run(w, level, 0, 10);
        CHECK((w.health == 2) == on_spikes && !w.dead);
        run(w, level, 0, 100);
        CHECK(on_spikes ? w.dead : w.health == 3);
    }
}

void test_text() {
    // The font draws what it knows and leaves the rest blank; a banner puts text on a black box.
    ws::Framebuffer fb;
    fb.clear(0);
    const int end = ws::draw_text(fb, 10, 10, "A1", 9, 2);
    CHECK(end == 10 + 2 * 4 * 2 && ws::text_width("AB", 3) == 24);
    int set = 0;
    for (const uint8_t v : fb.pixels()) set += v == 9;
    CHECK(set > 20);
    ws::Framebuffer blank;
    blank.clear(0);
    ws::draw_text(blank, 0, 0, "~ ", 9);
    CHECK(blank.hash() == ws::Framebuffer{}.hash() || std::all_of(blank.pixels().begin(), blank.pixels().end(), [](uint8_t v) { return v == 0; }));
    ws::Framebuffer banner;
    banner.clear(0);
    ws::render_banner(banner, "GAME OVER", "");
    int lit = 0;
    for (const uint8_t v : banner.pixels()) lit += v != 0;
    CHECK(lit > 1000);
}

void test_helmet_health() {
    // A helmet adds hit points and takes the blow that would have killed; the next one kills.
    ws::Level level = make_arena(70, 0);
    ws::World w;
    w.helmet = 6;  // the armoured one
    ws::level_world_init(w, level);
    CHECK(w.health == 5 && ws::max_health(0, level) == 2 && ws::max_health(3, level) == 3);
    w.health = 1;
    run(w, level, 0, 40);  // the enemy walks into the player
    CHECK(w.helmet == 0 && w.health == 2 && !w.dead);
    w.health = 1;
    w.hurt_timer = 0;
    run(w, level, 0, 60);
    CHECK(w.dead);
}

void test_enemy_walk() {
    ws::Level level = make_arena(200, 0);
    ws::World w;
    ws::level_world_init(w, level);
    CHECK(w.enemies.size() == 1 && !w.enemies[0].right);  // faces the player
    run(w, level, 0, 60);
    CHECK(w.enemies[0].x.to_int() == 170);  // half a pixel per frame
    CHECK(w.enemies[0].y.to_int() == 47 && !w.enemies[0].falling);
}

void test_enemy_contact() {
    ws::Level level = make_arena(70, 0);
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 40);  // it walks into the player
    CHECK(w.health == 1 && w.hurt_timer > 0 && !w.dead);
    run(w, level, 0, 40);
    CHECK(w.dead);
}

void test_enemy_stomp() {
    ws::Level level = make_arena(40, 0);
    ws::World w;
    ws::level_world_init(w, level);
    w.y = ws::Fixed::from_int(4);  // above it
    bool bounced = false;
    for (int i = 0; i < 30 && !bounced; ++i) {
        run(w, level, 0, 1);
        bounced = w.vy < ws::Fixed{};
    }
    CHECK(bounced);
    CHECK(w.health == 2);
    CHECK(w.enemies[0].state == ws::Enemy::State::kDying);
    run(w, level, 0, level.enemy_kinds[0].die_ticks);
    CHECK(w.enemies[0].state == ws::Enemy::State::kGone);
}

void test_enemy_attack() {
    ws::Level level = make_arena(100, 0);
    ws::EnemyKind& k = level.enemy_kinds[0];
    k.attack_first = 10;
    k.attack_period = 200;
    k.attack_ticks = 30;
    k.reach = 40;
    k.attack_x = -8;
    k.attack_y = -16;
    k.attack_w = 16;
    k.attack_h = 16;
    ws::World w;
    ws::level_world_init(w, level);  // enemy 60 pixels to the right, facing left
    run(w, level, 0, 9);
    CHECK(w.health == 2);
    run(w, level, 0, 1);
    CHECK(w.enemies[0].state == ws::Enemy::State::kAttacking);
    const ws::Fixed stood = w.enemies[0].x;
    run(w, level, 0, 5);
    CHECK(w.enemies[0].x == stood);
    CHECK(w.health == 2);  // the attack reaches x 48..64, the player spans 33..47
    w.x = ws::Fixed::from_int(52);
    run(w, level, 0, 1);
    CHECK(w.health == 2);  // touched: the hit is taken on the next frame
    run(w, level, 0, 1);
    CHECK(w.health == 1);
}

void test_enemy_ledge_and_shot() {
    // A platform from x 96 to 191; the player stands on the floor to its left.
    ws::Level level = make_level({"....................", "......######........", "....................",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.flags = ws::kTurnsAtLedges | ws::kStopsWhenHit;
    k.speed = 1 << 16;
    k.turn_first = 0;
    k.shot_period = k.shot_period_fast = 300;
    k.shot_delay = 0;
    k.shot_speed = 2 << 16;
    k.shot_dy = 20;
    k.shot_w = k.shot_h = 8;
    k.shot_x = k.shot_y = -4;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 140;
    s.y = 15;
    level.spawns.push_back(s);
    level.health = 3;
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 1);
    CHECK(w.shots.size() == 1 && w.shots[0].vx < ws::Fixed{});
    for (int i = 0; i < 400; ++i) {
        run(w, level, 0, 1);
        const int x = w.enemies[0].x.to_int();
        CHECK(!w.enemies[0].falling && x >= 100 && x <= 188);  // patrols the platform
    }
    CHECK(w.health < 3);  // the projectile, fired 20 below the platform, reached the player
}

void test_enemy_hopper() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "....................", "####################"}, 40, 63);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kHopper;
    k.turn_first = 0;
    k.half = 5;
    k.height = 11;
    k.fall_accel = 1 << 13;
    k.param[ws::kHopWakeX] = 50;
    k.param[ws::kHopWakeY] = 100;
    k.param[ws::kHopDropSpeed] = 1 << 16;
    k.param[ws::kHopJumpVy] = -(2 << 16);
    k.param[ws::kHopJumpVx] = 1 << 16;
    k.param[ws::kHopSit] = 5;
    k.param[ws::kHopCrouch] = 5;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 160;
    s.y = 15;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 30);
    CHECK(w.enemies[0].state == ws::Enemy::State::kAsleep);  // too far
    w.x = ws::Fixed::from_int(130);
    run(w, level, 0, 1);
    CHECK(w.enemies[0].state != ws::Enemy::State::kAsleep);
    run(w, level, 0, 200);
    CHECK(w.enemies[0].y.to_int() <= 63);  // never sinks into the floor
    CHECK(w.enemies[0].x.to_int() < 160);  // hopped towards the player
    CHECK(w.health < 9);
}

void test_enemy_flyer() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kFlyer;
    k.turn_first = 0;
    k.half = 8;
    k.height = 10;
    k.box_y = -10;
    k.param[ws::kFlyShotSpeed] = 4 << 16;
    k.param[ws::kFlyWindUp] = 5;
    k.param[ws::kFlyLevelBand] = 24;
    k.param[ws::kFlyAimBand] = 16;
    k.param[ws::kFlySideBox + 1] = -4;
    k.param[ws::kFlySideBox + 2] = 8;
    k.param[ws::kFlySideBox + 3] = 8;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 47;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 4);
    CHECK(w.shots.empty());  // still winding up
    run(w, level, 0, 4);
    CHECK(!w.shots.empty() && w.shots[0].vx < ws::Fixed{});
    run(w, level, 0, 60);
    CHECK(w.health < 9);
}

void test_enemy_thrower() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kThrower;
    k.turn_first = 0;
    k.half = 8;
    k.height = 16;
    k.box_x = -8;
    k.box_y = -16;
    k.box_w = 16;
    k.box_h = 16;
    k.head_lift = 8;
    k.shot_period = 20;
    k.shot_delay = 10;
    k.shot_speed = 4 << 16;
    k.shot_dx = 12;
    k.shot_dy = -10;
    k.shot_x = -2;
    k.shot_y = -3;
    k.shot_w = 4;
    k.shot_h = 6;
    k.param[ws::kThrowTurnStep] = 3;
    k.param[ws::kThrowRelease] = 4;
    k.param[ws::kThrowPose] = 8;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 47;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 12);
    CHECK(w.shots.empty());
    // then one head cycle in two, by chance
    for (int i = 0; i < 400 && w.shots.empty(); ++i) run(w, level, 0, 1);
    CHECK(!w.shots.empty() && w.shots[0].vx < ws::Fixed{});
    run(w, level, 0, 60);
    CHECK(w.health < 9);
}

void test_enemy_nest() {
    ws::Level level = make_level({"####################", "....................", "....................",
                                  "####################"}, 100, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kNest;
    k.turn_first = 0;
    k.box_x = -5;
    k.box_y = -6;
    k.box_w = 10;
    k.box_h = 6;
    k.die_ticks = 4;
    k.param[ws::kNestCrawlSpeed] = 1 << 16;
    k.param[ws::kNestDripTicks] = 4;
    k.param[ws::kNestGravity] = 1 << 14;
    k.param[ws::kNestSplashTicks] = 1;
    k.param[ws::kNestPuddleSteps] = 0;
    k.param[ws::kNestHatchTicks] = 4;
    k.param[ws::kNestMaxAlive] = 1;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 30;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    CHECK(w.enemies[0].y.to_int() < 30);  // went up to the ceiling
    run(w, level, 0, 80);
    CHECK(w.enemies.size() == 2);  // one creature, no more than allowed
    CHECK(w.enemies.size() == 2 && w.enemies[1].y.to_int() == 47 && w.enemies[1].x.to_int() < 200);
    run(w, level, 0, 200);
    CHECK(w.health < 9);
}

void test_enemy_turret() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "####################"}, 120, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kTurret;
    k.turn_first = 0;
    k.box_x = -8;
    k.box_y = -20;
    k.box_w = 16;
    k.box_h = 20;
    k.shot_delay = 2;
    k.shot_speed = 4 << 16;
    k.shot_dx = 12;
    k.shot_dy = -10;
    k.shot_x = -4;
    k.shot_y = -4;
    k.shot_w = 8;
    k.shot_h = 8;
    k.param[ws::kTurretRise] = 4;
    for (int i = 0; i < 5; ++i) k.param[static_cast<size_t>(ws::kTurretGlow + i)] = 2;
    k.param[ws::kTurretShotPose] = 6;
    k.param[ws::kTurretAfterShot] = 4;
    k.param[ws::kTurretHidden] = 4;
    k.param[ws::kTurretPeek] = 4;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 47;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 14);
    CHECK(w.shots.empty());
    run(w, level, 0, 6);
    CHECK(!w.shots.empty() && w.shots[0].vx < ws::Fixed{});
    run(w, level, 0, 40);
    CHECK(w.health < 9);
}

void test_enemy_bouncer() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kBouncer;
    k.turn_first = 0;
    k.half = 7;
    k.height = 14;
    k.box_x = -7;
    k.box_y = -7;
    k.box_w = 14;
    k.box_h = 14;
    k.speed = 1 << 16;
    k.fall_accel = 1 << 11;
    k.die_ticks = 3;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 100;
    s.y = 20;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    for (int i = 0; i < 300; ++i) {
        run(w, level, 0, 1);
        CHECK(w.enemies[0].y.to_int() <= 48 - 7);  // never inside the floor (it starts at row 48)
    }
    CHECK(w.enemies[0].x.to_int() > 100);
}

void test_enemy_charger() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kCharger;
    k.speed = 1 << 14;
    k.fast_speed = 1 << 15;
    k.fastest_speed = 1 << 16;
    k.half = 6;
    k.height = 16;
    k.box_x = -6;
    k.box_y = -16;
    k.box_w = 12;
    k.box_h = 16;
    k.hurt_ticks = 5;
    k.die_ticks = 3;
    k.param[ws::kChargeSpeed] = 3 << 16;
    k.param[ws::kChargeNear] = 40;
    k.param[ws::kChargeKeep] = 60;
    k.param[ws::kChargeCooldown] = 20;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 47;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 10);
    CHECK(w.enemies[0].stage == 0);  // the player is far away
    w.x = ws::Fixed::from_int(180);
    run(w, level, 0, 1);
    CHECK(w.enemies[0].stage == 0);  // and a new one does not rush yet
    run(w, level, 0, 10);
    w.x = ws::Fixed::from_int(w.enemies[0].x.to_int() - 20);
    CHECK(w.enemies[0].stage == 1 && !w.enemies[0].right);
    run(w, level, 0, 30);
    CHECK(w.health < 9);
}

// A charger that follows the player and waits at a wall.
void test_enemy_stalwart() {
    ws::Level level = make_level({"....................", "....#...............", "....#...............",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kCharger;
    k.flags = ws::kHoldsAtWalls;
    k.speed = 1 << 16;
    k.half = 6;
    k.height = 16;
    k.box_x = -6;
    k.box_y = -16;
    k.box_w = 12;
    k.box_h = 16;
    k.param[ws::kChargeFollow] = 32;
    k.param[ws::kChargeSpeed] = 3 << 16;
    k.param[ws::kChargeNear] = 96;
    k.param[ws::kChargeKeep] = 112;
    k.param[ws::kChargeCooldown] = 20;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 47;
    level.spawns.push_back(s);
    ws::World w;
    ws::level_world_init(w, level);
    w.x = ws::Fixed::from_int(300);
    run(w, level, 0, 5);
    CHECK(w.enemies[0].right);  // turned to the player
    w.x = ws::Fixed::from_int(16);
    run(w, level, 0, 200);
    CHECK(!w.enemies[0].right && !w.enemies[0].falling);
    CHECK(w.enemies[0].x.to_int() >= 80 && w.enemies[0].x.to_int() < 90);  // waiting at the wall
    CHECK(w.enemies[0].y.to_int() == 47);
    for (int i = 0; i < 60; ++i) {  // pushing at it, it never gets to rush, near as the player is
        run(w, level, 0, 1);
        CHECK(w.enemies[0].stage == 0);
    }
}

// A charger that leaps at a player close by.
void test_enemy_leaper() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kCharger;
    k.speed = 1 << 14;
    k.half = 6;
    k.height = 16;
    k.box_x = -6;
    k.box_y = -16;
    k.box_w = 12;
    k.box_h = 16;
    k.die_ticks = 3;
    k.turn_first = 0;
    k.param[ws::kChargeLeapEvery] = 10;
    k.param[ws::kChargeLeapNear] = 48;
    k.param[ws::kChargeLeapWait] = 3;
    k.param[ws::kChargeLeapVx] = 2 << 16;
    k.param[ws::kChargeLeapVy] = 2 << 16;
    k.param[ws::kChargeLeapGravity] = 1 << 14;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 47;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    w.x = ws::Fixed::from_int(160);
    run(w, level, 0, 17);
    CHECK(w.enemies[0].y.to_int() < 47 && !w.enemies[0].right);  // in the air, towards the player
    run(w, level, 0, 20);
    CHECK(w.enemies[0].y.to_int() == 47);  // landed
    CHECK(w.health < 9);
}

// A pursuer turns after the player and rears up next to one who stands still.
void test_enemy_pursuer() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kPursuer;
    k.turn_first = 0;
    k.speed = 1 << 16;
    k.fast_speed = 1 << 16;
    k.half = 6;
    k.height = 16;
    k.box_x = -6;
    k.box_y = -16;
    k.box_w = 12;
    k.box_h = 16;
    k.param[ws::kPursueFar] = 100;
    k.param[ws::kPursueNear] = 30;
    k.param[ws::kPursueAbove] = 32;
    k.param[ws::kPursueBelow] = 48;
    k.param[ws::kPursueTicks] = 5;
    k.param[ws::kPursueBoxX] = -10;
    k.param[ws::kPursueBoxY] = -30;
    k.param[ws::kPursueBoxW] = 20;
    k.param[ws::kPursueBoxH] = 30;
    k.param[ws::kPursueStingFrom] = 2;
    k.param[ws::kPursueStingTo] = 4;
    k.param[ws::kPursueStingX] = -30;
    k.param[ws::kPursueStingY] = -16;
    k.param[ws::kPursueStingW] = 30;
    k.param[ws::kPursueStingH] = 16;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 47;
    s.pace = 1;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    w.x = ws::Fixed::from_int(300);
    run(w, level, 0, 10);
    CHECK(w.enemies[0].right && w.enemies[0].x.to_int() == 210);
    w.x = ws::Fixed::from_int(100);
    run(w, level, 0, 100);
    CHECK(!w.enemies[0].right);
    CHECK(w.enemies[0].stage == 1 && w.enemies[0].x.to_int() == 130);  // reared, 30 px short
    CHECK(w.health < 9);                                                  // the longer frame reaches
}

// A walker with a drill on each side: the drills hurt and break blocks, the attacks of a helmet do nothing to it.
void test_enemy_driller() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.turn_first = 0;
    k.flags = ws::kStrikeImmune;
    k.speed = 1 << 16;
    k.half = 6;
    k.height = 16;
    k.box_x = -6;
    k.box_y = -16;
    k.box_w = 12;
    k.box_h = 16;
    k.param[ws::kSideNear] = 8;
    k.param[ws::kSideWidth] = 12;
    k.param[ws::kSideY] = -11;
    k.param[ws::kSideHeight] = 9;
    k.param[ws::kSideDrills] = 1;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 47;
    level.spawns.push_back(s);
    const size_t cell = level.index(9, 2);  // a breakable block to its left
    level.map[cell] = 1;
    level.shapes[cell] = ws::Shape::kSolid;
    ws::Trigger block;
    block.cell = static_cast<uint32_t>(cell);
    block.kind = ws::Block::kBreakable;
    level.triggers.push_back(block);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    CHECK(!ws::enemies_strike(w, level, 180, 30, 40, 20));
    run(w, level, 0, 40);
    CHECK(level.shapes[cell] == ws::Shape::kEmpty && !w.enemies[0].right);
    w.x = ws::Fixed::from_int(w.enemies[0].x.to_int() - 20);
    run(w, level, 0, 8);
    CHECK(w.health < 9);
}

// A walker that creeps up behind the player's back and curls up when he looks.
void test_enemy_shy() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kShy;
    k.flags = ws::kStompImmune;
    k.turn_first = 0;
    k.speed = 1 << 16;
    k.half = 6;
    k.height = 16;
    k.box_x = -6;
    k.box_y = -16;
    k.box_w = 12;
    k.box_h = 16;
    k.hurt_ticks = 5;
    k.param[ws::kShyNear] = 64;
    k.param[ws::kShyFar] = 224;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 47;
    s.extra_hits = 1;
    level.spawns.push_back(s);
    ws::World w;
    ws::level_world_init(w, level);
    w.x = ws::Fixed::from_int(150);
    w.facing_left = false;  // looking at it
    run(w, level, 0, 10);
    CHECK(w.enemies[0].stage == 1 && w.enemies[0].x.to_int() == 200);
    CHECK(!ws::enemies_strike(w, level, 180, 30, 40, 20));  // curled up
    w.facing_left = true;
    run(w, level, 0, 10);
    CHECK(w.enemies[0].stage == 0 && w.enemies[0].x.to_int() == 190);
    CHECK(ws::enemies_strike(w, level, 170, 30, 40, 20));
    CHECK(w.enemies[0].hits == 1);
}

// One blow and a splitter becomes two walkers.
void test_enemy_splitter() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kSplitter;
    k.turn_first = 0;
    k.speed = 1 << 16;
    k.half = 6;
    k.height = 16;
    k.box_x = -20;
    k.box_y = -16;
    k.box_w = 40;
    k.box_h = 16;
    k.die_ticks = 3;
    k.param[ws::kSplitOut] = 16;
    k.param[ws::kSplitVx] = 2 << 16;
    k.param[ws::kSplitVy] = 1 << 16;
    k.param[ws::kSplitGravity] = 1 << 14;
    k.param[ws::kSplitDrag] = 1 << 13;
    k.param[ws::kSplitStop] = 1 << 13;
    k.param[ws::kSplitBoxX] = -6;
    k.param[ws::kSplitBoxY] = -16;
    k.param[ws::kSplitBoxW] = 12;
    k.param[ws::kSplitBoxH] = 16;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 160;
    s.y = 47;
    level.spawns.push_back(s);
    ws::World w;
    ws::level_world_init(w, level);
    w.x = ws::Fixed::from_int(16);
    run(w, level, 0, 1);  // it is created by the first step
    CHECK(ws::enemies_strike(w, level, 150, 35, 20, 10));
    run(w, level, 0, 1);
    // the pair goes up in a puff, what circled above it is thrown off once
    CHECK(w.enemies.size() == 3 && w.enemies[0].state == ws::Enemy::State::kDying && w.chips.size() == 1);
    run(w, level, 0, 40);
    CHECK(w.enemies[0].state == ws::Enemy::State::kDying);  // the ball stays 48 frames
    CHECK(w.enemies[1].stage == 2 && w.enemies[2].stage == 2);  // both on foot
    CHECK(!w.enemies[1].right && w.enemies[2].right);
    CHECK(w.enemies[1].y.to_int() == 47 && w.enemies[2].y.to_int() == 47);
    // beating one of the two throws nothing off
    w.chips.clear();
    const ws::Enemy one = w.enemies[1];
    CHECK(ws::enemies_strike(w, level, one.x.to_int() - 2, one.y.to_int() - 12, 4, 4));
    run(w, level, 0, 2);
    CHECK(w.chips.empty());
    run(w, level, 0, 10);
    CHECK(w.enemies[0].state == ws::Enemy::State::kGone);
}

// A walker that throws an orb which finds the player; the orb can be struck down.
void test_enemy_hurler() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kHurler;
    k.turn_first = 0;
    k.speed = 1 << 14;
    k.half = 6;
    k.height = 16;
    k.box_x = -6;
    k.box_y = -16;
    k.box_w = 12;
    k.box_h = 16;
    k.param[ws::kHurlNear] = 40;
    k.param[ws::kHurlFirst] = 5;
    k.param[ws::kHurlEvery] = 100;
    k.param[ws::kHurlPose] = 8;
    k.param[ws::kHurlRelease] = 4;
    k.param[ws::kHurlDy] = -10;
    k.param[ws::kHurlVx] = 2 << 16;
    k.param[ws::kHurlPull] = 1 << 13;
    k.param[ws::kHurlMax] = 3 << 16;
    k.param[ws::kHurlAim] = -8;
    k.param[ws::kHurlCoast] = 4;
    k.param[ws::kHurlBoxX] = -4;
    k.param[ws::kHurlBoxY] = -4;
    k.param[ws::kHurlBoxW] = 8;
    k.param[ws::kHurlBoxH] = 8;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 47;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    w.x = ws::Fixed::from_int(100);
    run(w, level, 0, 10);
    CHECK(w.shots.size() == 1 && w.shots[0].guide == ws::Shot::kOrb);
    CHECK(ws::enemies_strike(w, level, w.shots[0].x.to_int() - 2, w.shots[0].y.to_int() - 2, 4, 4));
    run(w, level, 0, 1);
    CHECK(w.shots.empty());
    run(w, level, 0, 150);
    CHECK(w.health < 9);
}

// A stone head appears over the player, falls, and can be destroyed only while it lies there.
void test_enemy_dropper() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "....................", "....................", "####################"}, 40, 79);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kDropper;
    k.turn_first = 0;
    k.half = 7;
    k.height = 14;
    k.box_x = -7;
    k.box_y = -14;
    k.box_w = 14;
    k.box_h = 14;
    k.param[ws::kDropHeight] = 48;
    k.param[ws::kDropGravity] = 1 << 15;
    k.param[ws::kDropWait] = 4;
    k.param[ws::kDropWaitSpread] = 1;
    k.param[ws::kDropAppear] = 3;
    k.param[ws::kDropLie] = 30;
    k.param[ws::kDropFade] = 3;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 40;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    w.x = ws::Fixed::from_int(100);
    run(w, level, 0, 1 + 4);
    CHECK(w.enemies[0].x.to_int() == 100);
    CHECK(!ws::enemies_strike(w, level, 80, 0, 40, 80));  // still appearing
    w.x = ws::Fixed::from_int(160);
    run(w, level, 0, 3 + 2);
    CHECK(w.enemies[0].x.to_int() == 100);  // it does not follow once it has appeared
    CHECK(ws::enemies_strike(w, level, 80, 0, 40, 80) && w.enemies[0].state == ws::Enemy::State::kWalking);
    run(w, level, 0, 20);
    CHECK(w.enemies[0].y.to_int() == 80);
    CHECK(ws::enemies_strike(w, level, 80, 60, 40, 20) && w.enemies[0].state != ws::Enemy::State::kWalking);
}

// An armoured hopper: blows bounce off it except while it rests.
void test_enemy_bounder() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "....................", "....................", "####################"}, 40, 79);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kBounder;
    k.speed = 1 << 16;
    k.fall_accel = 1 << 13;
    k.turn_first = 0;
    k.half = 8;
    k.height = 20;
    k.box_x = -8;
    k.box_y = -20;
    k.box_w = 16;
    k.box_h = 20;
    k.hurt_ticks = 4;
    k.die_ticks = 4;
    k.param[ws::kBoundVy] = 1 << 16;
    k.param[ws::kBoundRest] = 20;
    k.param[ws::kBoundRise] = 4;
    k.param[ws::kBoundRecoil] = 10;
    k.param[ws::kBoundMargin] = 40;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 80;
    s.extra_hits = 1;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    w.x = ws::Fixed::from_int(40);
    run(w, level, 0, 8);  // it sets out hopping to the right
    const ws::Enemy& e = w.enemies[0];
    CHECK(e.y.to_int() < 80 && e.x.to_int() > 200);
    CHECK(ws::enemies_strike(w, level, 0, 0, 320, 96) && e.hits == 2);  // in the air
    run(w, level, 0, 18);
    CHECK(e.y.to_int() == 80);
    CHECK(ws::enemies_strike(w, level, 0, 0, 320, 96) && e.hits == 1);
    CHECK(!ws::enemies_strike(w, level, 0, 0, 320, 96));  // out of reach while it recoils
    const int x = e.x.to_int();
    run(w, level, 0, 30);
    CHECK(e.x.to_int() > x);  // it hops on
}

// Enemies are created near the camera, removed far from it, and come back as their spawn says.
void test_enemy_spawning() {
    const std::string floor(200, '#'), air(200, '.');
    ws::Level level = make_level({air.c_str(), air.c_str(), air.c_str(), floor.c_str()}, 40, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kWalker;
    k.speed = 0;
    k.turn_first = 0;
    k.half = 6;
    k.height = 16;
    k.box_x = -6;
    k.box_y = -16;
    k.box_w = 12;
    k.box_h = 16;
    k.die_ticks = 2;
    level.enemy_kinds.push_back(k);
    for (const uint8_t mode : {ws::kSpawnOnce, ws::kSpawnAgain, uint8_t{2}}) {
        ws::Spawn s;
        s.kind = 5;
        s.x = static_cast<int16_t>(mode == 2 ? 2500 : 1000 + 20 * mode);
        s.y = 47;
        s.mode = mode;
        level.spawns.push_back(s);
    }
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    CHECK(w.enemies.size() == 5);
    run(w, level, 0, 8);
    using State = ws::Enemy::State;
    // The camera only moves 8 pixels a frame: take it along.
    const auto jump_to = [&w](int x) {
        w.x = ws::Fixed::from_int(x);
        w.camera_x = ws::Fixed::from_int(x > 160 ? x - 160 : 0);
    };
    CHECK(w.enemies[0].state == State::kAbsent);  // too far
    jump_to(740);
    run(w, level, 0, 1);
    CHECK(w.enemies[0].state == State::kWalking && w.enemies[1].state == State::kWalking);
    CHECK(ws::enemies_strike(w, level, 990, 30, 40, 17));
    CHECK(ws::enemies_strike(w, level, 1010, 30, 20, 17));
    jump_to(40);
    run(w, level, 0, 10);
    CHECK(w.enemies[0].state == State::kGone && w.enemies[1].state == State::kAbsent);
    jump_to(740);
    run(w, level, 0, ws::kSpawnDelay);
    CHECK(w.enemies[0].state == State::kGone && w.enemies[1].state == State::kWalking);
    jump_to(2300);
    run(w, level, 0, 4 * ws::kGeneratorPeriod);
    int made = 0;
    for (size_t i = 2; i < 5; ++i) made += w.enemies[i].state == State::kWalking ? 1 : 0;
    CHECK(made == ws::kGeneratorAlive);
}

// Helmet 6 climbs a wall with repeated presses and is thrown over its top.
void test_power_climb() {
    ws::Level level = make_level({"....................", "..........#.........", "..........#.........",
                                  "..........#.........", "..........#.........", "..........#.........",
                                  "..........#.........", "####################"}, 40, 111);
    ws::World w;
    ws::level_world_init(w, level);
    w.helmet = 6;
    run(w, level, 0, 8);
    run(w, level, ws::kBtnRight, 120);  // up against the wall
    CHECK(w.on_ground);
    const int ground = w.y.to_int();
    run(w, level, ws::kBtnSpecial, 1);
    CHECK(w.climbing);
    run(w, level, 0, 1);
    for (int i = 0; i < 20 && w.climbing; ++i) {
        run(w, level, ws::kBtnSpecial, 1);
        run(w, level, 0, 5);
        if (i == 6) CHECK(w.climbing && w.y.to_int() < ground);
    }
    for (int i = 0; i < 40 && w.climbing; ++i) {
        run(w, level, ws::kBtnSpecial, 1);
        run(w, level, 0, 5);
    }
    CHECK(!w.climbing && w.y.to_int() < 40);  // over the top
    ws::level_world_init(w, level);
    w.helmet = 6;
    run(w, level, 0, 8);
    run(w, level, ws::kBtnRight, 120);
    run(w, level, ws::kBtnSpecial, 1);
    run(w, level, ws::kBtnLeft, 1);
    CHECK(!w.climbing && w.facing_left);  // letting go
    ws::level_world_init(w, level);
    w.helmet = 6;
    run(w, level, 0, 8);
    run(w, level, ws::kBtnRight, 120);
    run(w, level, ws::kBtnJump, 8);
    run(w, level, ws::kBtnJump | ws::kBtnSpecial, 1);
    CHECK(!w.on_ground && !w.climbing);  // no grab in the air
}

// Helmet 4's special button alone shows the hidden blocks ahead for five seconds.
void test_power_beam() {
    ws::Level level = make_level({"....................", "....................", "....................", "####################"}, 40, 47);
    ws::Trigger t;
    t.cell = 2 * 20 + 9;
    t.revealed = 1;
    level.shapes[t.cell] = ws::Shape::kHidden;
    level.triggers.push_back(t);
    ws::World w;
    ws::level_world_init(w, level);
    w.helmet = 4;
    run(w, level, 0, 30);
    run(w, level, ws::kBtnSpecial, 1);
    run(w, level, 0, 40);
    CHECK(level.shape_at(9, 2) == ws::Shape::kSolid);
    CHECK(w.diamonds == 0);
    run(w, level, 0, ws::kPeekFrames);
    CHECK(level.shape_at(9, 2) == ws::Shape::kHidden && w.peeks.empty());
}

// Helmet 7 running long enough goes through breakable blocks; a short run-up or another helmet does not.
void test_power_charge() {
    for (const int variant : {0, 1, 2}) {
        ws::Level level = make_level({"..............................", "..............................",
                                      "..............................", "##############################"}, 40, 47);
        for (const int row : {0, 1, 2}) {
            ws::Trigger t;
            t.cell = static_cast<uint32_t>(row * 30 + 20);
            t.kind = ws::Block::kPrize;
            t.under_shape = ws::Shape::kEmpty;
            level.shapes[t.cell] = ws::Shape::kSolid;
            level.triggers.push_back(t);
        }
        ws::World w;
        ws::level_world_init(w, level);
        w.helmet = variant == 2 ? 6 : 7;
        run(w, level, 0, 30);
        if (variant == 1) w.x = ws::Fixed::from_int(20 * 16 - 20);
        run(w, level, ws::kBtnRight, 200);
        CHECK((level.shape_at(20, 2) == ws::Shape::kEmpty) == (variant == 0));
        CHECK((w.x.to_int() > 21 * 16) == (variant == 0));
        CHECK(w.items.empty());
    }
}

// Helmet 1 turns over in the air and rides the ceiling; jumping leaves it downwards.
void test_power_flip() {
    ws::Level level = make_level({"####################", "....................", "....................",
                                  "....................", "....................", "####################"}, 40, 79);
    ws::World w;
    ws::level_world_init(w, level);
    w.helmet = 1;
    run(w, level, 0, 30);
    const int ground = w.y.to_int();
    run(w, level, ws::kBtnJump, 1);
    run(w, level, ws::kBtnSpecial, 1);
    run(w, level, 0, 60);
    CHECK(w.flipped && w.on_ground && w.y.to_int() < ground);
    const int ceiling = w.y.to_int();
    run(w, level, ws::kBtnRight, 30);
    CHECK(w.on_ground && w.y.to_int() == ceiling && w.x.to_int() > 40);
    run(w, level, ws::kBtnJump, 3);
    CHECK(!w.on_ground && w.y.to_int() > ceiling);
    run(w, level, ws::kBtnSpecial, 1);
    run(w, level, 0, 60);
    CHECK(!w.flipped && w.on_ground && w.y.to_int() == ground);
}

// A boss head follows its script, throws a boomerang that comes back, and keeps the goal shut until it dies.
void test_boss_head() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "....................", "....................", "####################"}, 40, 79);
    ws::EnemyKind k;
    k.kind = 35;
    k.style = ws::EnemyStyle::kHead;
    k.box_x = -16;
    k.box_y = -64;
    k.box_w = 32;
    k.box_h = 56;
    k.die_ticks = 20;
    k.param = {10, 64, 20, 40, 24, 3 << 16, 0x7D0, 400, -12, -12, 24, 22};
    level.scripts = {2, 50, 0, -0x8000, 50, 0, 0x8000};
    level.enemy_kinds.push_back(k);
    ws::Spawn sp;
    sp.kind = 35;
    sp.x = 240;
    sp.y = 80;
    level.spawns.push_back(sp);
    level.health = 9;
    level.next_level = 1;
    level.goal_x = 40;
    level.goal_y = 72;
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 30);
    CHECK(w.enemies.size() == 1 && !w.finished);  // standing on the goal does nothing
    CHECK(w.enemies[0].y.to_int() < 80);
    int left = 320, back = 0;  // how far left the orb got, and how far it has come back from there
    for (int i = 0; i < 240; ++i) {
        run(w, level, 0, 1);
        if (w.shots.empty()) continue;
        const int x = w.shots[0].x.to_int();
        left = std::min(left, x);
        back = std::max(back, x - left);
    }
    CHECK(left < 150 && back > 40);  // it went out and came back  // it went out and came back
    {  // two playing together: the heads take half as many blows again
        ws::Level more = level;
        more.spawns[0].extra_hits = 29;
        ws::World one, two;
        ws::level_world_init(one, more);
        ws::level_world_init(two, more);
        ws::join_partner(two, more);
        run(one, more, 0, 30);
        run(two, more, 0, 30);
        CHECK(one.enemies[0].hits == 30 && two.enemies[0].hits == 45);
    }
    // The other head's orb flies, stops where it is and goes after a while.
    ws::Level other = level;
    other.enemy_kinds[0].param[ws::kHeadThrows] = 1;
    other.enemy_kinds[0].param[ws::kHeadShotFlight] = 30;
    other.enemy_kinds[0].param[ws::kHeadShotLife] = 80;
    other.enemy_kinds[0].param[ws::kHeadRestBox + 2] = 32;
    other.enemy_kinds[0].param[ws::kHeadRestBox + 3] = 32;
    ws::World v;
    ws::level_world_init(v, other);
    int frames = 0;
    while (v.shots.empty() && frames++ < 200) run(v, other, 0, 1);
    CHECK(!v.shots.empty() && v.shots[0].guide == ws::Shot::kOrbTrap);
    run(v, other, 0, 40);
    const int rest = v.shots[0].x.to_int();
    run(v, other, 0, 10);
    CHECK(v.shots[0].x.to_int() == rest && v.shots[0].box_w == 32);
    run(v, other, 0, 35);
    CHECK(v.shots.empty() || v.shots[0].x.to_int() != rest);
    // A column moves with the heads, is harmless, and falls apart once none is left.
    ws::Level tall = level;
    ws::EnemyKind pillar;
    pillar.kind = 30;
    pillar.style = ws::EnemyStyle::kPillar;
    pillar.box_w = pillar.box_h = 1;
    tall.enemy_kinds.push_back(pillar);
    ws::Spawn column = sp;
    column.kind = 30;
    tall.spawns.insert(tall.spawns.begin(), column);
    ws::World u;
    ws::level_world_init(u, tall);
    run(u, tall, 0, 30);
    CHECK(u.enemies.size() == 2 && u.enemies[0].stage == 0 && u.enemies[0].y == u.enemies[1].y);
    u.enemies[1].state = ws::Enemy::State::kDying;
    u.enemies[1].timer = 5;
    run(u, tall, 0, 10);
    CHECK(u.enemies[0].stage == 1 && u.enemies[0].timer >= 8 && ws::goal_open(u, tall));
    run(u, tall, 0, 320);
    CHECK(u.enemies[0].state == ws::Enemy::State::kGone);
    // The flag is on as soon as the last head starts to die.
    w.enemies[0].state = ws::Enemy::State::kWalking;
    CHECK(!ws::goal_open(w, level));
    w.enemies[0].state = ws::Enemy::State::kDying;
    CHECK(ws::goal_open(w, level));
    w.enemies[0].state = ws::Enemy::State::kGone;
    CHECK(ws::goal_open(w, level));
    run(w, level, 0, 8);
    CHECK(w.finished && w.to_level == 1);
}

// Helmet 3 with the special button held while falling breaks the block it comes down on and bounces.
void test_power_thrust() {
    for (const uint8_t helmet : {uint8_t{3}, uint8_t{2}}) {
        ws::Level level = make_level({"..........", "..........", "..........", "..........", "..........", "##########"}, 40, 40);
        ws::Trigger t;
        t.cell = 5 * 10 + 2;
        t.kind = ws::Block::kBreakable;
        t.revealed = 1;
        t.under_shape = ws::Shape::kEmpty;
        level.triggers.push_back(t);
        ws::World w;
        ws::level_world_init(w, level);
        w.helmet = helmet;
        bool bounced = false;
        for (int i = 0; i < 60; ++i) {
            run(w, level, ws::kBtnSpecial, 1);
            bounced = bounced || w.vy.raw < 0;
        }
        CHECK(bounced == (helmet == 3));
        CHECK((level.shape_at(2, 5) == ws::Shape::kEmpty) == (helmet == 3));
    }
}

// Helmet 9 is short and kicks off walls.
void test_power_micro() {
    ws::Level level = make_level({"....................", "..........#.........", "..........#.........",
                                  "..........#.........", "..........#.........", "..........#.........",
                                  "..........#.........", "####################"}, 40, 111);
    ws::World w;
    ws::level_world_init(w, level);
    w.helmet = 9;
    run(w, level, 0, 30);
    const int ground = w.y.to_int();
    run(w, level, ws::kBtnDown, 2);
    CHECK(!w.crouching);
    run(w, level, ws::kBtnJump, 1);
    int top = ground, frames = 0;
    for (; frames < 400 && (frames < 2 || !w.on_ground); ++frames) {
        run(w, level, 0, 1);
        top = std::min(top, w.y.to_int());
        CHECK(!w.hovered || w.vy.raw <= (1 << 16) || w.y.to_int() > top);
    }
    CHECK(w.on_ground && frames > 20 && !w.hovered);  // a plain jump does not float
    run(w, level, ws::kBtnRight, 120);
    run(w, level, ws::kBtnJump, 1);
    int caught = 0;  // heard once, as he takes hold
    for (int i = 0; i < 6; ++i) {
        run(w, level, ws::kBtnRight, 1);
        caught += static_cast<int>(std::count(w.cues.begin(), w.cues.end(), 0x22));
    }
    CHECK(caught == 1);
    run(w, level, ws::kBtnRight | ws::kBtnJump, 1);
    CHECK(w.vx.raw < 0 && w.vy.raw < 0);  // kicked off
    CHECK(w.cues.empty() && (w.events & ws::kEventJump) == 0);  // in silence
}

// A guard raises its shield against a player above, can be hurt otherwise, and leaps forward.
void test_enemy_guard() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "....................", "....................", "####################"}, 40, 79);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kGuard;
    k.speed = 1 << 15;
    k.flags = ws::kTurnsAtLedges;
    k.turn_first = 0;
    k.half = 8;
    k.height = 20;
    k.box_x = -8;
    k.box_y = -20;
    k.box_w = 16;
    k.box_h = 20;
    k.hurt_ticks = 4;
    k.die_ticks = 4;
    const int32_t values[] = {60, 20, 128, 32, 80, 16, 96, 48, 4, 90, 1 << 16, 1 << 16, 3 << 16, 1 << 14, 3 << 16};
    for (size_t i = 0; i < 15; ++i) k.param[i] = values[i];
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 79;
    s.extra_hits = 1;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    w.x = ws::Fixed::from_int(40);
    run(w, level, 0, 4);
    const ws::Enemy& e = w.enemies[0];
    CHECK(e.x.to_int() < 200);
    const int stood = e.x.to_int();
    w.x = ws::Fixed::from_int(stood);
    w.y = ws::Fixed::from_int(30);
    w.vy = ws::Fixed{};
    run(w, level, 0, 1);
    CHECK(e.x.to_int() == stood);  // the shield is up, it does not move
    CHECK(ws::enemies_strike(w, level, 0, 0, 320, 96) && e.hits == 2);
    w.x = ws::Fixed::from_int(40);
    w.y = ws::Fixed::from_int(79);
    w.vy = ws::Fixed{};
    run(w, level, 0, 1);
    CHECK(ws::enemies_strike(w, level, 0, 0, 320, 96) && e.hits == 1);
    for (int i = 0; i < 100 && e.y.to_int() >= 78; ++i) run(w, level, 0, 1);  // the wait, then its walk's cycle
    CHECK(e.y.to_int() < 78);  // leaping
    CHECK(ws::enemies_strike(w, level, 0, 0, 320, 96) && e.hits == 1);  // powers do nothing to it up there
    for (int i = 0; i < 100 && e.y.to_int() < 78; ++i) run(w, level, 0, 1);
    CHECK(e.state == ws::Enemy::State::kWalking && e.y.to_int() >= 78);  // it lands, unharmed
    run(w, level, 0, 5);  // the pause after landing
    // A charging player near by makes it leap at once.
    level.enemy_kinds[0].param[ws::kGuardCharge] = 80;
    w.x = ws::Fixed::from_int(e.x.to_int() - 60);
    w.y = ws::Fixed::from_int(79);
    w.charge = ws::kCharged;
    w.helmet = 7;
    w.on_ground = true;
    w.vx = ws::Fixed::from_int(2);
    run(w, level, ws::kBtnRight, 2);
    CHECK(e.y.to_int() < 78);
}

// A fixed archer whose arrow turns towards the player.
void test_enemy_archer() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "....................", "....................", "####################"}, 40, 79);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kArcher;
    k.turn_first = 0;
    k.half = 6;
    k.height = 16;
    k.box_x = -6;
    k.box_y = -16;
    k.box_w = 12;
    k.box_h = 16;
    for (int i = 0; i < 3; ++i) k.param[static_cast<size_t>(ws::kArcherPose + i)] = 2;
    k.param[ws::kArcherRest] = 100;
    k.param[ws::kArcherOffsets + 1] = -40;  // level table: starts 40 up
    k.param[ws::kArcherDirs] = 13;          // leftwards, rightwards
    k.param[ws::kArcherTurn] = 4;
    k.param[ws::kArcherBoxX] = -4;
    k.param[ws::kArcherBoxY] = -3;
    k.param[ws::kArcherBoxW] = 8;
    k.param[ws::kArcherBoxH] = 6;
    for (int i = 0; i < ws::kHeadings; ++i) {  // only left (13, 14) and straight down (21) matter here
        const bool left = i >= 7 && i <= 20;
        k.path[static_cast<size_t>(2 * i)] = left ? -(1 << 16) : (1 << 16);
        k.path[static_cast<size_t>(2 * i + 1)] = i >= 14 ? 1 << 16 : 0;
    }
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 79;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    w.x = ws::Fixed::from_int(40);
    run(w, level, 0, 13 + 7);  // the first wait, then the loading
    CHECK(w.shots.size() == 1 && w.shots[0].guide == ws::Shot::kArrow && w.shots[0].heading == 13);
    run(w, level, 0, 8);
    CHECK(w.shots.size() == 1 && w.shots[0].heading > 13);  // turning down towards the player
    CHECK(ws::enemies_strike(w, level, w.shots[0].x.to_int() - 2, w.shots[0].y.to_int() - 2, 4, 4));
    run(w, level, 0, 1);
    CHECK(w.shots.empty() && w.enemies[0].x.to_int() == 200);
}

void test_enemy_pouncer() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kPouncer;
    k.flags = ws::kTurnsAtLedges;
    k.speed = 1 << 14;
    k.half = 14;
    k.height = 9;
    k.box_x = -14;
    k.box_y = -9;
    k.box_w = 28;
    k.box_h = 9;
    k.hurt_ticks = 1;
    k.die_ticks = 3;
    k.fall_accel = 1 << 14;
    k.max_fall = 8 << 16;
    for (int i = 0; i < 3; ++i) {
        k.param[static_cast<size_t>(ws::kPounceRange + i)] = 60;
        k.param[static_cast<size_t>(ws::kPounceStrength + i)] = 2;
    }
    k.param[ws::kPounceShakes] = 2;
    k.param[ws::kPounceRideDx] = 2;
    k.param[ws::kPounceRideDy] = -4;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 47;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 10);
    CHECK(!w.latched && w.enemies[0].stage == 0);  // the player is level with it: no leap
    // The player stands within its range, ahead of it: it must leap and cling, and the jump gets weaker.
    bool latched = false;
    for (int i = 0; i < 200 && !latched; ++i) {
        w.x = ws::Fixed::from_int(165);
        w.y = ws::Fixed::from_int(47);
        w.vy = ws::Fixed{};
        w.on_ground = true;
        run(w, level, 0, 1);
        latched = w.latched;
    }
    CHECK(latched);
    // Held on to, one cannot get down (0x7778, 0x8C80).
    w.x = ws::Fixed::from_int(165);
    w.y = ws::Fixed::from_int(47);
    w.on_ground = true;
    run(w, level, ws::kBtnDown, 3);
    CHECK(!w.crouching);
    // Standing still, two turns shake it off, and it stays off: thrown, it is still on the player for a frame or two.
    for (int i = 0; i < 2; ++i) {
        w.facing_left = !w.facing_left;
        w.x = ws::Fixed::from_int(165);
        w.y = ws::Fixed::from_int(47);
        w.on_ground = true;
        run(w, level, 0, 1);
    }
    CHECK(!w.latched);
    for (int i = 0; i < 10; ++i) {
        run(w, level, 0, 1);
        CHECK(!w.latched);
    }
}

void test_shell_on_slope() {
    ws::Level level = make_level({"....................", "............\\.......", "....................",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.style = ws::EnemyStyle::kTurret;
    level.enemy_kinds.push_back(k);
    ws::World w;
    // Flying left into a slope that faces it: the two speeds change places and it goes on to the left no more.
    ws::add_chip(w, ws::Chip::Kind::kShell, 0, ws::Fixed::from_int(212), ws::Fixed::from_int(20), -0x20000, 0);
    bool turned = false;
    for (int i = 0; i < 30 && !w.chips.empty(); ++i) {
        ws::step_chips(w, level);
        if (!w.chips.empty() && w.chips[0].vy.raw <= -0x10000) turned = true;
    }
    CHECK(turned);
}

void test_enemy_spike_ball() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.kind = 5;
    k.style = ws::EnemyStyle::kSpikeBall;
    k.turn_first = 0;
    k.half = 4;
    k.height = 8;
    k.box_x = -4;
    k.box_y = -4;
    k.box_w = 8;
    k.box_h = 8;
    k.speed = 1 << 16;
    k.fall_accel = 1 << 12;
    k.die_ticks = 2;
    k.param[ws::kSpikeBounceCap] = -(3 << 16);
    k.param[ws::kSpikeEmberLife] = 20;
    k.param[ws::kSpikeEmberMax] = 2;
    k.param[ws::kSpikeEmberLook] = 1;
    k.param[ws::kSpikeEmberBox] = -6;
    k.param[ws::kSpikeEmberBox + 1] = -4;
    k.param[ws::kSpikeEmberBox + 2] = 12;
    k.param[ws::kSpikeEmberBox + 3] = 4;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 5;
    s.x = 200;
    s.y = 20;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    size_t most = 0;
    for (int i = 0; i < 400; ++i) {
        run(w, level, 0, 1);
        CHECK(w.enemies[0].y.to_int() <= 48 - 4);
        most = std::max(most, w.shots.size());
    }
    CHECK(most >= 1 && most <= 2);  // it leaves embers, never more than allowed

    k.param[ws::kSpikeSparkBox] = -8;
    k.param[ws::kSpikeSparkBox + 1] = -8;
    k.param[ws::kSpikeSparkBox + 2] = 16;
    k.param[ws::kSpikeSparkBox + 3] = 16;
    // Falling on a slope it comes off sideways, the two speeds changed round, and leaves a spark there.
    ws::Level slope = make_level({"....................", "............\\.......", "....................",
                                  "####################"}, 40, 47);
    slope.enemy_kinds.push_back(k);
    s.x = 224;
    s.y = 0;
    slope.spawns.push_back(s);
    slope.health = 9;
    ws::World w2;
    ws::level_world_init(w2, slope);

    run(w2, slope, 0, 1);
    CHECK(!w2.enemies.empty());
    bool sparked = false;
    for (int i = 0; i < 200 && !w2.enemies.empty(); ++i) {
        run(w2, slope, 0, 1);
        for (const ws::Shot& shot : w2.shots)
            sparked = sparked || shot.look == static_cast<uint8_t>(ws::EnemyAction::kEffect);
    }
    CHECK(sparked);
}

void test_enemy_path_flyer() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "....................", "....................", "....................",
                                  "....................", "####################"}, 40, 111);
    ws::EnemyKind k;
    k.kind = 6;
    k.style = ws::EnemyStyle::kPathFlyer;
    k.box_x = -8;
    k.box_y = -12;
    k.box_w = 16;
    k.box_h = 12;
    k.die_ticks = 2;
    k.param[ws::kPfPeriod] = k.param[ws::kPfPeriod + 1] = k.param[ws::kPfPeriod + 2] = 60;
    k.param[ws::kPfBombs] = 3;
    k.param[ws::kPfBombGap] = 5;
    k.param[ws::kPfBombHold] = 50;
    k.param[ws::kPfBombSpeed] = 3 << 16;
    k.param[ws::kPfBombBox] = -3;
    k.param[ws::kPfBombBox + 1] = -8;
    k.param[ws::kPfBombBox + 2] = 6;
    k.param[ws::kPfBombBox + 3] = 8;
    k.param[ws::kPfBombDx] = 4;
    k.param[ws::kPfBombDy] = 10;
    k.param[ws::kPfBombAlign] = 2;
    // every heading is "stay put"; one flies left at a speed that the first test does not use
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 6;
    s.x = 40;
    s.y = 20;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    size_t most = 0, bombs = 0, before = 0;
    for (int i = 0; i < 19; ++i) {  // one round of bombing
        run(w, level, 0, 1);
        if (w.shots.size() > before) bombs += w.shots.size() - before;
        before = w.shots.size();
        most = std::max(most, w.shots.size());
    }
    CHECK(bombs == 3);  // three bombs, five frames apart
    CHECK(most >= 1);
    run(w, level, 0, 60);
    CHECK(w.health < 9);  // they fall on the player below
}

void test_enemy_stomp_immune() {
    for (const bool immune : {false, true}) {
        ws::Level level = make_level({"....................", "....................", "....................",
                                      "....................", "....................", "....................",
                                      "....................", "####################"}, 40, 40);
        ws::EnemyKind k;
        k.kind = 0;
        k.speed = 0;
        k.fast_speed = 0;
        k.turn_first = 0;
        k.flags = immune ? ws::kStompImmune : 0;
        level.enemy_kinds.push_back(k);
        ws::Spawn s;
        s.kind = 0;
        s.x = 40;
        s.y = 111;
        level.spawns.push_back(s);
        level.health = 9;
        ws::World w;
        ws::level_world_init(w, level);
        run(w, level, 0, 40);
        CHECK((w.enemies[0].state == ws::Enemy::State::kWalking) == immune);  // landed on it
    }
}

void test_enemy_bat() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "####################"}, 40, 47);
    ws::EnemyKind k;
    k.kind = 12;
    k.style = ws::EnemyStyle::kBat;
    k.box_x = -8;
    k.box_y = -8;
    k.box_w = 16;
    k.box_h = 16;
    k.die_ticks = 2;
    k.param[ws::kBatEggDx] = 10;
    k.param[ws::kBatEggDy] = 10;
    k.param[ws::kBatEggSpeed] = 3 << 16;
    k.param[ws::kBatEggBox] = -8;
    k.param[ws::kBatEggBox + 1] = -4;
    k.param[ws::kBatEggBox + 2] = 16;
    k.param[ws::kBatEggBox + 3] = 8;
    // script: wait 6 frames, swoop, climb back, then wait for good
    const int32_t script[] = {5, ws::kBatWait, 0, ws::kBatSwoop, 0, ws::kBatRise, 255, ws::kBatWait, 0, ws::kBatEnd};
    std::copy(std::begin(script), std::end(script), k.path.begin());
    // swoop: ten frames left and down, an egg, end
    const int32_t swoop[] = {0, -1, 1, 10, 2, 0, 0, 0, 3, 0, 0, 0};
    std::copy(std::begin(swoop), std::end(swoop), k.path.begin() + ws::kBatSwoopAt);
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 12;
    s.x = 200;
    s.y = 20;
    level.spawns.push_back(s);
    level.health = 9;
    ws::World w;
    ws::level_world_init(w, level);
    bool egg = false;
    int lowest = 0;
    for (int i = 0; i < 160; ++i) {
        run(w, level, 0, 1);
        egg = egg || !w.shots.empty();
        lowest = std::max(lowest, w.enemies[0].y.to_int());
    }
    CHECK(egg);
    CHECK(lowest == 30);                               // it dived ten pixels
    CHECK(w.enemies[0].x.to_int() == 190);             // ten pixels to the left
    CHECK(w.enemies[0].y.to_int() <= 20 && w.enemies[0].y.to_int() >= 18);  // and climbed back

    // a dive right after facing the player keeps the half pixel of that: ten frames at half the list's speed
    const int32_t faced[] = {0, ws::kBatFace, 0, ws::kBatSwoop, 255, ws::kBatWait, 0, ws::kBatEnd};
    std::copy(std::begin(faced), std::end(faced), level.enemy_kinds[0].path.begin());
    ws::World w2;
    ws::level_world_init(w2, level);
    run(w2, level, 0, 20);
    CHECK(w2.enemies[0].x.to_int() == 195);
}

}  // namespace

// Helmet 8: the player stops in a pose, then a bolt flies off; it ends on a wall, on an enemy or outside the window.
void test_power_bolt() {
    const std::vector<std::string> arena = {"....................", "....................", "....................",
                                            "....................", "....................", "....................",
                                            "....................", "####################"};
    // Nothing happens without the helmet.
    {
        ws::Level level = make_level(arena, 40, 111);
        ws::World w;
        ws::level_world_init(w, level);
        run(w, level, ws::kBtnSpecial, 20);
        CHECK(w.pose == 0 && w.attacks.empty());
    }
    ws::Level level = make_level(arena, 40, 111);
    ws::World w;
    w.helmet = 8;
    ws::level_world_init(w, level);
    CHECK(w.helmet == 8);
    run(w, level, 0, 10);
    // The pose holds the player still, even against the direction keys, and lasts 17 frames.
    run(w, level, ws::kBtnSpecial | ws::kBtnRight, 1);
    CHECK(w.pose == 1 && w.attacks.empty());
    run(w, level, ws::kBtnRight, ws::kPowerLag + 5);
    CHECK(w.attacks.empty());
    const int held_x = w.x.to_int();
    run(w, level, ws::kBtnRight, 1);  // 6th frame of the pose: the bolt appears
    CHECK(w.pose != 0 && w.attacks.size() == 1);
    CHECK(w.x.to_int() == held_x && w.vx == ws::Fixed{});
    const ws::Fixed first = w.attacks[0].x;
    CHECK(first == w.x && w.attacks[0].y == w.y - ws::Fixed::from_int(16));
    run(w, level, ws::kBtnRight, 1);
    CHECK(w.attacks[0].x == first + ws::Fixed::from_int(5));  // 5 pixels per frame
    int heard = 0;  // its sound comes again every 8 frames of its flight
    for (int i = 0; i < 11; ++i) {
        run(w, level, 0, 1);
        heard += static_cast<int>(std::count(w.cues.begin(), w.cues.end(), 0x20));
    }
    CHECK(heard == 1);
    CHECK(w.pose == 0);  // 17 frames after the press
    // Held down, the button fires once; a new press fires again.
    run(w, level, ws::kBtnSpecial, 30);
    CHECK(w.pose == 0);
    run(w, level, 0, 1);
    run(w, level, ws::kBtnSpecial, 1);
    CHECK(w.pose != 0);
    // The bolt leaves the window and is gone.
    run(w, level, 0, 100);
    CHECK(w.attacks.empty());

    // A wall ends it.
    {
        std::vector<std::string> walled = arena;
        walled[6][10] = '#';
        ws::Level l2 = make_level(walled, 40, 111);
        ws::World w2;
        w2.helmet = 8;
        ws::level_world_init(w2, l2);
        run(w2, l2, 0, 10);
        run(w2, l2, ws::kBtnSpecial, 1);
        run(w2, l2, 0, ws::kPowerLag + 6);
        CHECK(w2.attacks.size() == 1);
        run(w2, l2, 0, 10);
        CHECK(w2.attacks.size() == 1);  // the block at x 160 is 120 pixels away: 24 frames
        run(w2, l2, 0, 20);
        CHECK(only_puffs(w2));  // what landed has gone up in its puff
    }
    // A beaten winged dragon leaves a dragon on foot, which hurt as its spawn word says.
    {
        ws::Level l4 = make_level(arena, 160, 111);
        ws::EnemyKind bat;
        bat.kind = 12;
        bat.style = ws::EnemyStyle::kBat;
        bat.flags = ws::kStompImmune;
        bat.box_x = -8;
        bat.box_y = 0;
        bat.box_w = 16;
        bat.box_h = 32;
        bat.die_ticks = 8;
        ws::EnemyKind dragon;
        dragon.kind = 13;
        l4.enemy_kinds = {bat, dragon};
        ws::Spawn sp;
        sp.kind = 12;
        sp.x = 220;
        sp.y = 79;  // in the air: the other one is born 16 px lower
        sp.pace = 1;
        l4.spawns.push_back(sp);
        l4.health = 9;
        ws::World w4;
        w4.helmet = 8;
        ws::level_world_init(w4, l4);
        run(w4, l4, 0, 10);
        CHECK(w4.enemies.size() == 1);
        run(w4, l4, ws::kBtnRight | ws::kBtnSpecial, 1);
        run(w4, l4, 0, 40);
        CHECK(w4.enemies.size() == 2 && w4.enemies[1].kind == 1 && w4.enemies[1].hits == 2);
    }
    // An enemy that cannot be stomped dies of it.
    for (const bool facing_left : {false, true}) {
        ws::Level l3 = make_level(arena, 160, 111);
        ws::EnemyKind k;
        k.kind = 0;
        k.speed = 0;
        k.fast_speed = 0;
        k.turn_first = 0;
        k.flags = ws::kStompImmune;
        k.box_x = -8;
        k.box_y = -16;
        k.box_w = 16;
        k.box_h = 16;
        k.die_ticks = 5;
        l3.enemy_kinds.push_back(k);
        ws::Spawn sp;
        sp.kind = 0;
        sp.x = facing_left ? 100 : 220;
        sp.y = 111;
        l3.spawns.push_back(sp);
        l3.health = 9;
        ws::World w3;
        w3.helmet = 8;
        ws::level_world_init(w3, l3);
        run(w3, l3, 0, 10);
        run(w3, l3, (facing_left ? ws::kBtnLeft : ws::kBtnRight) | ws::kBtnSpecial, 1);
        run(w3, l3, 0, ws::kPowerLag + 7);
        CHECK(w3.attacks.size() == 1 && w3.enemies[0].state == ws::Enemy::State::kWalking);
        run(w3, l3, 0, 14);
        CHECK(w3.enemies[0].state == ws::Enemy::State::kDying || w3.enemies[0].state == ws::Enemy::State::kGone);
        CHECK(only_puffs(w3));  // what landed has gone up in its puff
        CHECK(w3.health == ws::max_health(w3.helmet, l3));
    }
}

// Helmet 3: a short strike in front of the player, after a wind-up.
void test_power_strike() {
    const std::vector<std::string> arena = {"....................", "....................", "....................",
                                            "....................", "....................", "....................",
                                            "....................", "####################"};
    for (const int enemy_x : {190, 230, 130}) {
        ws::Level level = make_level(arena, 160, 111);
        ws::EnemyKind k;
        k.kind = 0;
        k.speed = 0;
        k.fast_speed = 0;
        k.turn_first = 0;
        k.flags = ws::kStompImmune;
        k.box_x = -8;
        k.box_y = -16;
        k.box_w = 16;
        k.box_h = 16;
        k.die_ticks = 50;
        level.enemy_kinds.push_back(k);
        ws::Spawn sp;
        sp.kind = 0;
        sp.x = static_cast<int16_t>(enemy_x);
        sp.y = 111;
        level.spawns.push_back(sp);
        level.health = 9;
        ws::World w;
        w.helmet = 3;
        ws::level_world_init(w, level);
        run(w, level, 0, 10);
        run(w, level, ws::kBtnSpecial, 1);
        CHECK(w.pose != 0);
        run(w, level, 0, ws::kPowerLag + 7);
        CHECK(w.attacks.empty());  // wind-up
        run(w, level, 0, 1);
        CHECK(w.attacks.size() == 1 && w.attacks[0].kind == ws::Attack::Kind::kStrike);
        // 28 pixels ahead of the player, facing right
        CHECK(w.attacks[0].x.to_int() == w.x.to_int() + 28);
        run(w, level, 0, 5);
        CHECK(only_puffs(w));  // what landed has gone up in its puff
        const bool hit = w.enemies[0].state != ws::Enemy::State::kWalking;
        CHECK(hit == (enemy_x == 190));  // 130 is behind the player, 230 is out of reach
        CHECK(w.pose == 0);              // 12 frames after the press
        CHECK(w.health == ws::max_health(w.helmet, level));
    }
}

// Helmet 5: a sweep around the player and a toss that falls and bounces.
void test_power_sweep() {
    const std::vector<std::string> arena = {"....................", "....................", "....................",
                                            "....................", "....................", "....................",
                                            "....................", "####################"};
    // The sweep reaches 23 pixels to each side (the enemy's own box adds 8); the toss flies ahead.
    for (const int enemy_x : {185, 125}) {
        ws::Level level = make_level(arena, 160, 111);
        ws::EnemyKind k;
        k.kind = 0;
        k.speed = 0;
        k.fast_speed = 0;
        k.turn_first = 0;
        k.flags = ws::kStompImmune;
        k.box_x = -8;
        k.box_y = -16;
        k.box_w = 16;
        k.box_h = 16;
        k.die_ticks = 50;
        level.enemy_kinds.push_back(k);
        ws::Spawn sp;
        sp.kind = 0;
        sp.x = static_cast<int16_t>(enemy_x);
        sp.y = 111;
        level.spawns.push_back(sp);
        level.health = 9;
        ws::World w;
        w.helmet = 5;
        ws::level_world_init(w, level);
        run(w, level, 0, 10);
        run(w, level, ws::kBtnSpecial, 1);
        CHECK(w.pose != 0 && w.attacks.empty());
        run(w, level, 0, ws::kPowerLag);
        CHECK(w.attacks.size() == 1 && w.attacks[0].kind == ws::Attack::Kind::kSweep);
        run(w, level, 0, 3);
        // the sweep that lands leaves its puff as well
        const auto sent = [&] {
            return std::count_if(w.attacks.begin(), w.attacks.end(),
                                 [](const ws::Attack& a) { return a.kind != ws::Attack::Kind::kPuff; });
        };
        CHECK(sent() == 1);
        run(w, level, 0, 1);  // the 6th frame: the toss
        CHECK(sent() == 2);
        run(w, level, 0, 12);
        const bool hit = w.enemies[0].state != ws::Enemy::State::kWalking;
        CHECK(hit == (enemy_x == 185));
        CHECK(w.pose == 0);
    }
    // In the air too.
    {
        ws::Level level = make_level(arena, 160, 40);
        ws::World w;
        w.helmet = 5;
        ws::level_world_init(w, level);
        run(w, level, ws::kBtnSpecial, 1);
        run(w, level, 0, 6);
        CHECK(w.attacks.size() == 2 && w.attacks.back().kind == ws::Attack::Kind::kToss);
    }
    // The toss: 26 pixels ahead and 8 above the feet, 4 pixels per frame, then it falls and bounces to its end.
    {
        ws::Level level = make_level(arena, 40, 111);
        ws::World w;
        w.helmet = 5;
        ws::level_world_init(w, level);
        run(w, level, 0, 10);
        run(w, level, ws::kBtnSpecial, 1);
        run(w, level, 0, 6);
        CHECK(w.attacks.size() == 2);
        const ws::Attack& t = w.attacks[1];
        CHECK(t.kind == ws::Attack::Kind::kToss && t.x.to_int() == w.x.to_int() + 26 && t.y.to_int() == w.y.to_int() - 8);
        const int x0 = t.x.to_int();
        run(w, level, 0, 1);
        CHECK(w.attacks.back().x.to_int() == x0 + 4);
        int floor_hits = 0;
        bool was_falling = true;
        for (int i = 0; i < 400 && w.attacks.size() > 0; ++i) {
            run(w, level, 0, 1);
            if (w.attacks.empty() || w.attacks.back().kind != ws::Attack::Kind::kToss) continue;
            const bool falling = w.attacks.back().vy >= ws::Fixed{};
            if (was_falling && !falling) ++floor_hits;
            was_falling = falling;
        }
        CHECK(w.attacks.empty());
        CHECK(floor_hits >= 1 && floor_hits <= 3);  // four bounces end it; the fourth is not seen
    }
    // A wall turns it round and slows it by a pixel.
    {
        std::vector<std::string> walled = arena;
        walled[5][14] = '#';
        walled[6][14] = '#';
        ws::Level level = make_level(walled, 160, 111);
        ws::World w;
        w.helmet = 5;
        ws::level_world_init(w, level);
        run(w, level, 0, 10);
        run(w, level, ws::kBtnSpecial, 1);
        run(w, level, 0, 6);
        CHECK(w.attacks.back().vx.to_int() == 4);
        for (int i = 0; i < 20 && w.attacks.back().vx.to_int() > 0; ++i) run(w, level, 0, 1);
        CHECK(w.attacks.back().vx.to_int() == -3 && w.attacks.back().bounces == 3);
        CHECK(w.attacks.back().x.to_int() == 14 * 16 - 1);
    }
}

// Helmet 2: the special button in the air starts a spin, and tapping it flies.
void test_power_spin() {
    const std::vector<std::string> arena = {"....................", "....................", "....................",
                                            "....................", "....................", "....................",
                                            "....................", "....................", "....................",
                                            "....................", "....................", "####################"};
    for (const uint8_t helmet : {uint8_t{0}, uint8_t{2}}) {
        ws::Level level = make_level(arena, 40, 175);
        ws::World w;
        w.helmet = helmet;
        ws::level_world_init(w, level);
        run(w, level, 0, 30);
        run(w, level, ws::kBtnJump, 1);
        CHECK(!w.on_ground && !w.spinning);
        run(w, level, ws::kBtnSpecial, 1);
        CHECK(w.spinning == (helmet == 2));
        const int from = w.y.to_int();
        int top = from;
        for (int i = 0; i < 120; ++i) {
            run(w, level, i % 4 == 0 ? ws::kBtnSpecial : 0, 1);
            top = std::min(top, w.y.to_int());
        }
        CHECK((top < from - 64) == (helmet == 2));  // far above what the jump alone reaches
        run(w, level, 0, 600);
        CHECK(w.on_ground && !w.spinning);
    }
}

// Helmet 4: A and C together, for two diamonds, send a wave along the ground.
void test_power_wave() {
    const std::vector<std::string> arena = {"....................", "....................", "....................",
                                            "....................", "....................", "....................",
                                            "....................", "####################"};
    const uint16_t both = ws::kBtnAction | ws::kBtnStart;  // run held, Start
    // Without two diamonds, with the wrong helmet or with one button only: no wave (C alone is the free beam).
    for (const int variant : {0, 1, 2}) {
        ws::Level level = make_level(arena, 40, 111);
        ws::World w;
        w.helmet = variant == 1 ? 8 : 4;
        w.diamonds = variant == 0 ? 1 : 5;
        ws::level_world_init(w, level);
        run(w, level, variant == 2 ? ws::kBtnSpecial : both, 3);
        for (const ws::Attack& a : w.attacks) CHECK(a.kind != ws::Attack::Kind::kWave);
        CHECK(w.diamonds == (variant == 0 ? 1 : 5));
    }
    for (const bool left : {false, true}) {
        ws::Level level = make_level(arena, 160, 111);
        ws::EnemyKind k;
        k.kind = 0;
        k.speed = 0;
        k.fast_speed = 0;
        k.turn_first = 0;
        k.flags = ws::kStompImmune;
        k.box_x = -8;
        k.box_y = -16;
        k.box_w = 16;
        k.box_h = 16;
        k.die_ticks = 50;
        level.enemy_kinds.push_back(k);
        ws::Spawn sp;
        sp.kind = 0;
        sp.x = static_cast<int16_t>(left ? 160 - 90 : 160 + 90);
        sp.y = 111;
        level.spawns.push_back(sp);
        level.health = 9;
        ws::World w;
        w.helmet = 4;
        w.diamonds = 5;
        ws::level_world_init(w, level);
        run(w, level, left ? ws::kBtnLeft : 0, 10);
        run(w, level, both | (left ? ws::kBtnLeft : 0), 1);
        CHECK(w.diamonds == 3 && w.pose != 0 && w.attacks.size() == 1);
        run(w, level, 0, ws::kPowerLag);  // it starts with the pose
        const ws::Attack& a = w.attacks[0];
        CHECK(a.kind == ws::Attack::Kind::kWave && a.box_h == 16);
        CHECK(a.x.to_int() == w.x.to_int() + (left ? -34 : 34));
        run(w, level, 0, 1);  // not held: it goes on alone
        CHECK(w.attacks.size() == 1 && w.attacks[0].box_h == 16 && w.attacks[0].age == 2);
        CHECK(w.enemies[0].state == ws::Enemy::State::kWalking);
        run(w, level, 0, 6);  // frame 7: 34 + 56 = 90 ahead
        CHECK(w.enemies[0].state != ws::Enemy::State::kWalking);
        CHECK(w.diamonds == 3);
        run(w, level, 0, 60);
        CHECK(w.attacks.empty() && w.pose == 0);
    }
}

// The last boss: only blows on it count, eyes drop out on their third, and it falls apart after the blow that follows.
void test_boss_face() {
    ws::Level level = make_level({"....................", "....................", "....................",
                                  "....................", "....................", "####################"}, 40, 79);
    ws::EnemyKind k;
    k.kind = 32;
    k.style = ws::EnemyStyle::kFace;
    k.flags = ws::kStrikeImmune;
    k.speed = 0x8000;
    k.box_x = -31;
    k.box_y = -112;
    k.box_w = 62;
    k.box_h = 112;
    k.param = {0x5000, 0x4800, -9, 4, 30, 20, 20, 5, 5, 10, 5, 5, 5, 5, -8, -8, 14, 14, -4, -4, 6, 6,
               5, 0x2710, 20, 0x7D0, 10, 0xFA0, 10, 40};
    for (int i = 0; i < ws::kFaceBlows; ++i) k.path[static_cast<size_t>(i)] = i % ws::kFaceEyes;
    level.enemy_kinds.push_back(k);
    ws::EnemyKind parts;
    parts.kind = ws::kBossParts;
    level.enemy_kinds.push_back(parts);
    ws::Spawn sp;
    sp.kind = 32;
    sp.x = 240;
    sp.y = -40;
    sp.extra_hits = 9;
    level.spawns.push_back(sp);
    level.health = 99;
    level.next_level = 1;
    level.goal_x = 40;
    level.goal_y = 72;
    ws::World w;
    ws::level_world_init(w, level);
    run(w, level, 0, 30);
    CHECK(w.enemies.size() == 1 && !w.finished && w.enemies[0].y.to_int() > -40);
    CHECK(w.enemies[0].x.to_int() == 240);  // no sideways movement before the fourth blow
    int spits = 0;
    for (int i = 0; i < 40; ++i) {
        run(w, level, 0, 1);
        for (const ws::Shot& s : w.shots) spits += s.guide == ws::Shot::kSpit ? 1 : 0;
    }
    CHECK(spits > 0);
    w.enemies[0].step = 25;  // the first eye has had three blows
    run(w, level, 0, 1);
    int peeks = 0, eyes = 0;
    for (const ws::Shot& s : w.shots) {
        peeks += s.guide == ws::Shot::kPeek ? 1 : 0;
        eyes += s.guide == ws::Shot::kEyeball ? 1 : 0;
    }
    CHECK(peeks == 1 && eyes == 1);
    const int stopped = w.enemies[0].y.raw;
    run(w, level, 0, 5);
    CHECK(w.enemies[0].y.raw == stopped);  // it stands still while the little face looks out
    w.enemies[0].step = ws::kFaceBlows + 1;
    run(w, level, 0, 8);
    CHECK(w.enemies[0].stage == 1 && !ws::goal_open(w, level));
    run(w, level, 0, 30);
    CHECK(w.enemies[0].stage == 2 && ws::goal_open(w, level));
    run(w, level, 0, 30);
    CHECK(w.enemies[0].state == ws::Enemy::State::kGone);

    // Two playing together: four blows on each eye, 49 in all, the table's third given twice.
    CHECK(ws::face_blows(false) == 36 && ws::face_blows(true) == 48);
    for (int eye = 0; eye < ws::kFaceEyes; ++eye) {
        CHECK(ws::face_eye_hits(k, eye, 36, false) == 3);
        CHECK(ws::face_eye_hits(k, eye, 48, true) == 4);
    }
    CHECK(ws::face_blow_eye(k, 24, true) == 0 && ws::face_blow_eye(k, 25, true) == 0);
    ws::World two;
    ws::level_world_init(two, level);
    ws::join_partner(two, level);
    run(two, level, 0, 30);
    two.enemies[0].step = static_cast<uint8_t>(ws::face_blows(false) + 1);  // what is enough for one is not for two
    run(two, level, 0, 8);
    CHECK(two.enemies[0].stage == 0);
    two.enemies[0].step = static_cast<uint8_t>(ws::face_blows(true) + 1);
    run(two, level, 0, 8);
    CHECK(two.enemies[0].stage == 1);
}

// An invented timeline: a one-pixel picture, a logo scene of three frames and a scene where the picture moves.
void test_intro() {
    std::vector<uint8_t> b;
    const auto u8 = [&](unsigned v) { b.push_back(static_cast<uint8_t>(v)); };
    const auto u16 = [&](unsigned v) {
        u8(v);
        u8(v >> 8);
    };
    const auto u32 = [&](uint32_t v) {
        u16(v & 0xFFFF);
        u16(v >> 16);
    };
    for (const char c : {'W', 'S', 'I', 'N'}) u8(static_cast<unsigned>(c));
    u16(1);
    u16(1);  // one picture, one pixel of colour 1
    u16(0), u16(0), u16(1), u16(1), u8(1);
    u16(2);
    for (int scene = 0; scene < 2; ++scene) {
        u16(scene == 0 ? 3 : 6);
        u16(scene == 0 ? 0 : 2);  // fade in
        u16(scene == 0 ? 0 : 2);  // fade out
        u8(0), u8(100), u8(0);
        for (int i = 0; i < 64; ++i) u8(i == 1 ? 200 : 0), u8(0), u8(0);
        u16(1);
        u16(0), u16(1), u16(scene == 0 ? 3 : 6);
        u32(10u << 16), u32(20u << 16), u32(2u << 16), u32(0), u32(1u << 16);
        u16(1);
        u16(2), u8(0x77);
    }
    ws::Intro intro;
    std::string error;
    CHECK(ws::load_intro(b.data(), b.size(), intro, error));
    CHECK(intro.scenes.size() == 2 && intro.scenes[1].sounds[0].sequence == 0x77);
    ws::Intro bad;
    CHECK(!ws::load_intro(b.data(), b.size() - 1, bad, error));
    CHECK(bad.scenes.empty());
    // A later round: other scenes take the place of some, bringing their own pictures.
    ws::Intro round = intro, part = intro;
    part.scenes.erase(part.scenes.begin() + 1);
    part.scenes[0].length = 9;
    ws::replace_scenes(round, part, 1);
    CHECK(round.scenes.size() == 2 && round.scenes[0].length == 3 && round.scenes[1].length == 9);
    CHECK(round.pictures.size() == 2 && round.scenes[1].elements[0].picture == 1);
    ws::replace_scenes(round, intro, 1);  // they would not fit: nothing changes
    CHECK(round.scenes[1].length == 9 && round.pictures.size() == 2);

    ws::IntroCursor at;
    ws::Framebuffer fb;
    ws::render_intro(fb, intro, at);  // not there yet
    CHECK(fb.pixels()[20 * 320 + 10] == 0);
    CHECK(ws::step_intro(intro, at));
    CHECK(ws::step_intro(intro, at));
    ws::render_intro(fb, intro, at);  // one frame after it appeared: two pixels on
    CHECK(fb.pixels()[20 * 320 + 12] == 1);
    CHECK(ws::step_intro(intro, at));
    CHECK(at.scene == 1 && at.frame == 0);
    CHECK(!ws::skip_intro(intro, at));  // past the logo, start leaves for the title
    at = ws::IntroCursor{};
    CHECK(ws::skip_intro(intro, at));
    CHECK(at.scene == 1 && at.frame == 0);
    CHECK(ws::intro_palette(intro, at).colors[1].r == 0);  // from black
    CHECK(ws::step_intro(intro, at));
    CHECK(ws::intro_palette(intro, at).colors[1].r == 100);
    for (int i = 0; i < 4; ++i) CHECK(ws::step_intro(intro, at));
    CHECK(ws::intro_palette(intro, at).colors[1].g == 100);  // faded out
    ws::render_intro(fb, intro, at);
    CHECK(fb.pixels()[26 * 320 + 18] == 1);  // four frames of speed 2 and gravity 1
    CHECK(!ws::step_intro(intro, at));
}

// Two together: a helmet box gives each their own, and one who falls comes back in a bubble for the price of a life.
static void test_two_helmets_and_bubble() {
    std::vector<std::string> rows(10, std::string(40, '.'));
    rows.push_back(std::string(40, '#'));
    ws::Level level = make_level(rows, 160, 160);
    ws::World w;
    ws::level_world_init(w, level);
    ws::join_partner(w, level);
    for (int i = 0; i < 30; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
    ws::items_spawn(w, 3, 10, 8, &level);
    CHECK(w.items.size() == 2);
    for (int i = 0; i < 200; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
    // thrown apart: neither player stands under the other's
    CHECK(w.items.size() == 2 && (w.items[1].x.to_int() - w.items[0].x.to_int()) == 64);
    for (int i = 0; i < 200 && w.helmet == 0; ++i) ws::level_world_step(w, ws::Input{ws::kBtnLeft}, ws::Input{}, level);
    CHECK(w.helmet == 2 && w.partner->helmet == 0 && w.items.size() == 1);

    const int lives = w.lives;
    w.partner->dead = true;
    ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
    CHECK(w.bubble[1] != 0 && w.lives == lives && !w.dead);
    for (int i = 0; i < 600 && w.bubble[1] != 0; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
    CHECK(w.bubble[1] == 0 && !w.partner->dead);

    for (int i = 0; i < 100; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
    w.y = ws::Fixed::from_int(400);  // the first one falls out of the level: the second goes on
    ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
    CHECK(w.bubble[0] != 0 && !w.dead);
    const int second = w.partner->x.to_int();
    for (int i = 0; i < 20; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{ws::kBtnRight}, level);
    CHECK(w.partner->x.to_int() > second && !w.swapped);
}

// Two playing together: each moves by their own buttons, and one left too far behind is brought back.
static void test_bubble_burst() {
    std::vector<std::string> rows(10, std::string(80, '.'));
    rows.push_back(std::string(80, '#'));
    ws::Level level = make_level(rows, 200, 160);
    ws::World w;
    ws::level_world_init(w, level);
    ws::join_partner(w, level);
    for (int i = 0; i < 30; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
    w.partner->dead = true;
    ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
    CHECK(w.bubble[1] != 0 && w.partner->dying == 1);
    for (int i = 0; i < 900 && w.partner->dying != 0; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
    CHECK(w.partner->dying == 0);  // the death is over and the wait too: now the bubble
    // a press at once does nothing; a later one bursts the bubble where it is, and its drops fly
    ws::level_world_step(w, ws::Input{}, ws::Input{ws::kBtnJump}, level);
    CHECK(w.bubble[1] != 0);
    for (int i = 0; i < 90; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);  // until it is in the picture
    ws::level_world_step(w, ws::Input{}, ws::Input{ws::kBtnJump}, level);
    CHECK(w.bubble[1] == 0 && w.bursts[0].age != 0);
    for (int i = 0; i < 100; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
    CHECK(w.bursts[0].age == 0 && w.partner->on_ground);
}

// A countdown block's lid is a platform: whoever stands on the block goes up with it (measured in the original).
static void test_lid_carries() {
    std::vector<std::string> rows(12, std::string(20, '.'));
    rows.push_back(std::string(20, '#'));
    ws::Level level = make_level(rows, 88, 160);
    ws::World w;
    ws::level_world_init(w, level);
    for (int i = 0; i < 60; ++i) ws::level_world_step(w, ws::Input{}, level);
    CHECK(w.on_ground);
    const int floor = w.y.to_int();
    ws::Lid lid;
    lid.x = 80;
    lid.y = floor << 16;
    level.lids.push_back(lid);
    for (int i = 0; i < 40; ++i) ws::level_world_step(w, ws::Input{}, level);
    CHECK(w.riding == -1 && w.on_ground);
    CHECK(w.y.to_int() < floor - 40 && std::abs(w.y.to_int() - (level.lids[0].y >> 16)) <= 4);
    for (int i = 0; i < 900 && !level.lids.empty(); ++i) ws::level_world_step(w, ws::Input{}, level);
    CHECK(level.lids.empty() && w.riding == 0 && !w.dead);
    CHECK(w.y.to_int() == floor);  // set down where he was taken from
}

// A sliding block strikes the creature in its way, and leaves the player alone (measured in the original).
static void test_sliding_block_strikes() {
    std::vector<std::string> rows(6, std::string(20, '.'));
    rows.push_back(std::string(20, '#'));
    ws::Level level = make_level(rows, 88, 96);
    ws::World w;
    ws::level_world_init(w, level);
    for (int i = 0; i < 30; ++i) ws::level_world_step(w, ws::Input{}, level);
    ws::EnemyKind kind;
    level.enemy_kinds.push_back(kind);
    ws::Enemy e;
    e.kind = static_cast<uint8_t>(level.enemy_kinds.size() - 1);
    e.x = ws::Fixed::from_int(200);
    e.y = ws::Fixed::from_int(96);
    e.hits = 5;  // death at once, however tough
    w.enemies.push_back(e);
    ws::Slide s;
    s.x = 16;
    s.y = 80;
    s.dir = 1;
    level.slides.push_back(s);
    const int health = w.health;
    for (int i = 0; i < 60; ++i) ws::level_world_step(w, ws::Input{}, level);
    CHECK(w.enemies.empty() || w.enemies[0].state == ws::Enemy::State::kDying || w.enemies[0].state == ws::Enemy::State::kGone);
    CHECK(w.health == health && !w.dead);
}

// Two far apart up and down: the camera goes with the one going away, downwards as upwards, and the other is taken
// along in a bubble. One with nothing below them does not lead it down.
static void test_camera_leads_up_and_down() {
    std::vector<std::string> rows(60, std::string(20, '.'));
    rows[20] = "##########..........";  // the ledge they start on
    rows[59] = "###############.....";  // the floor far below, not across the whole level
    ws::Level level = make_level(rows, 100, 320);
    enum { kDown, kUp, kPit };
    for (const int way : {kDown, kUp, kPit}) {
        ws::World w;
        ws::level_world_init(w, level);
        ws::join_partner(w, level);
        for (int i = 0; i < 60; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
        const int was = w.camera_y.to_int();
        // the second is moved off a step at a time, as if falling or climbing
        const int step = way == kUp ? -6 : 6;
        w.partner->x = ws::Fixed::from_int(way == kPit ? 280 : 200);
        for (int i = 0; i < 80 && w.bubble[0] == 0 && w.bubble[1] == 0; ++i) {
            w.partner->on_ground = false;
            w.partner->y += ws::Fixed::from_int(step);
            w.partner->vy = ws::Fixed{};
            ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
        }
        if (way == kPit) {
            CHECK(w.bubble[0] == 0 && std::abs(w.camera_y.to_int() - was) <= 72);  // the camera stayed up
        } else {
            CHECK(w.bubble[0] != 0 && w.bubble[1] == 0);  // the one left standing
            CHECK((w.camera_y.to_int() - was) * step > 0);
        }
    }
}

// A creature that loses a hit point, or is killed, is marked to flash for a few frames; it is not before that.
static void test_hit_flash() {
    std::vector<std::string> rows(6, std::string(20, '.'));
    rows.push_back(std::string(20, '#'));
    ws::Level level = make_level(rows, 40, 96);
    ws::World w;
    ws::level_world_init(w, level);
    level.enemy_kinds.push_back(ws::EnemyKind{});
    ws::Enemy e;
    e.x = ws::Fixed::from_int(240);
    e.y = ws::Fixed::from_int(96);
    e.hits = 3;
    w.enemies.push_back(e);
    for (int i = 0; i < 5; ++i) ws::level_world_step(w, ws::Input{}, level);
    CHECK(w.enemies.size() == 1 && w.enemies[0].flash == 0);
    --w.enemies[0].hits;
    ws::level_world_step(w, ws::Input{}, level);
    CHECK(w.enemies[0].flash == ws::kHitFlash);
    for (int i = 0; i < ws::kHitFlash; ++i) ws::level_world_step(w, ws::Input{}, level);
    CHECK(w.enemies[0].flash == 0);
}

// With the first in a bubble the second's death is shown in the first one's place, and is marked as theirs.
static void test_last_one_falls_second() {
    std::vector<std::string> rows(10, std::string(80, '.'));
    rows.push_back(std::string(80, '#'));
    ws::Level level = make_level(rows, 200, 160);
    ws::World w;
    ws::level_world_init(w, level);
    ws::join_partner(w, level);
    for (int i = 0; i < 30; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
    w.bubble[0] = ws::kBubbleStays;
    CHECK(!w.second_fell);
    w.partner->dead = true;
    ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
    CHECK(w.dead && w.second_fell);
    ws::level_world_init(w, level);
    CHECK(!w.second_fell);
}

// A game of two together is saved with both, and goes on the same from the file; one of one keeps the old format.
static void test_saved_together() {
    std::vector<std::string> rows(10, std::string(80, '.'));
    rows.push_back(std::string(80, '#'));
    ws::Level level = make_level(rows, 200, 160);
    ws::World w;
    ws::level_world_init(w, level);
    ws::SaveGame save;
    save.seat = {0, ws::take_snapshot(w, level)};
    CHECK(ws::write_save(save)[4] == 1);
    ws::join_partner(w, level);
    for (int i = 0; i < 30; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
    w.partner->dead = true;
    for (int i = 0; i < 10; ++i) ws::level_world_step(w, ws::Input{ws::kBtnRight}, ws::Input{}, level);
    CHECK(w.bubble[1] != 0);
    save.seat = {0, ws::take_snapshot(w, level)};
    const std::vector<uint8_t> file = ws::write_save(save);
    CHECK(file[4] == 3);
    ws::SaveGame read;
    CHECK(ws::read_save(file.data(), file.size(), read));
    ws::Level again = make_level(rows, 200, 160);
    ws::World loaded;
    CHECK(ws::snapshot_fits(read.seat.state, again));
    ws::restore_snapshot(read.seat.state, loaded, again);
    CHECK(loaded.partner.has_value() && loaded.bubble == w.bubble);
    for (int i = 0; i < 300; ++i) {
        const ws::Input a{ws::kBtnRight}, b{static_cast<uint16_t>(i % 40 == 0 ? ws::kBtnJump : 0)};
        ws::level_world_step(w, a, b, level);
        ws::level_world_step(loaded, a, b, again);
    }
    CHECK(ws::write_save({.seat = {0, ws::take_snapshot(loaded, again)}}) ==
          ws::write_save({.seat = {0, ws::take_snapshot(w, level)}}));
}

// Weather: thunder from frame 1500 of a mountain level, hail from 2163, which hurts; a save keeps its clock.
static void test_weather() {
    std::vector<std::string> rows(12, std::string(40, '.'));
    rows.push_back(std::string(40, '#'));
    ws::Level level = make_level(rows, 160, 192);
    level.weather_art.effect = 3;
    level.weather_art.storm = true;
    level.health = 50;
    ws::World w;
    ws::level_world_init(w, level);
    const auto thunder = [&] { return std::count(w.cues.begin(), w.cues.end(), ws::kCueWorld | 0x77) != 0; };
    run(w, level, 0, 1500);
    CHECK(!thunder() && !ws::weather_bolt(level) && ws::weather_night_steps(level) == 63);
    run(w, level, 0, 1);
    CHECK(thunder() && ws::weather_bolt(level));
    run(w, level, 0, 27);
    CHECK(!ws::weather_bolt(level) && level.weather.bolt > 0);
    run(w, level, 0, 2163 - 1528);
    CHECK(!level.weather.hail_on);
    const int health = w.health;
    run(w, level, 0, 1200);
    CHECK(level.weather.hail_on && w.health < health);  // in 1200 frames some stone finds him
    run(w, level, 0, 1);
    CHECK(!level.weather.hail_on);

    ws::SaveGame save;
    save.seat = {0, ws::take_snapshot(w, level)};
    const std::vector<uint8_t> file = ws::write_save(save);
    ws::SaveGame read;
    CHECK(ws::read_save(file.data(), file.size(), read));
    CHECK(read.seat.state.level.weather.ticks == level.weather.ticks);
}

// Choosing the controls of two: nothing counts until the words are there; each says OK on their own side.
static void test_selection() {
    ws::Selection s;
    for (unsigned i = 0; i < ws::kSelectWords; ++i) CHECK(ws::step_selection(s, ws::kBtnStart, 0) == ws::SelectAction::kNone);
    CHECK(!s.ok[0]);  // too early, and held since before
    const auto press = [&s](uint16_t a, uint16_t b) {
        ws::step_selection(s, 0, 0);
        return ws::step_selection(s, a, b);
    };
    press(ws::kBtnRight, 0);
    press(ws::kBtnStart, 0);
    CHECK(s.side[0] == ws::kSelectMiddle && !s.allowed(0) && !s.ok[0]);
    press(ws::kBtnRight, 0);
    press(ws::kBtnStart, ws::kBtnStart);
    CHECK(!s.allowed(0) && !s.allowed(1) && !s.ok[0] && !s.ok[1]);  // both on the right
    press(0, ws::kBtnLeft);
    press(0, ws::kBtnLeft);
    press(ws::kBtnAction, 0);
    CHECK(s.ok[0] && !s.ok[1]);
    press(0, ws::kBtnRight);
    press(0, ws::kBtnRight);
    CHECK(s.ok[0] && s.allowed(0) && !s.allowed(1));  // who said it keeps the side
    press(0, ws::kBtnLeft);
    press(0, ws::kBtnLeft);
    CHECK(press(ws::kBtnSpecial, 0) == ws::SelectAction::kNone && !s.ok[0]);
    press(ws::kBtnStart, ws::kBtnStart);
    ws::SelectAction last = ws::SelectAction::kNone;
    for (unsigned i = 0; i < ws::kSelectAgreed && last == ws::SelectAction::kNone; ++i) last = ws::step_selection(s, 0, 0);
    CHECK(last == ws::SelectAction::kStart);
    CHECK(press(0, ws::kBtnSpecial) == ws::SelectAction::kNone);
    CHECK(press(0, ws::kBtnSpecial) == ws::SelectAction::kBack);
}

// Which file one is drawn from: during a change it is the step's, not that of the helmet worn (the second player was
// not seen for a moment on taking a helmet off).
static void test_drawn_helmet() {
    ws::Level level = make_level({"....", "####"}, 8, 0);
    level.change[0] = {ws::ChangeStep{0, 0}};
    level.change[3] = {ws::ChangeStep{1, 0}, ws::ChangeStep{1, 1}};
    ws::Player p;
    p.change_from = 3;
    p.change_length = 3;
    CHECK(ws::shown_helmet_of(p, level) == 3);  // coming off: still the helmet's file, though none is worn
    p.change_age = 2;
    CHECK(ws::shown_helmet_of(p, level) == 0);
    p.change_age = 3;
    CHECK(ws::shown_helmet_of(p, level) == 0);
    p.helmet = 3;
    CHECK(ws::shown_helmet_of(p, level) == 3);
    p.dying = 1;
    CHECK(ws::shown_helmet_of(p, level) == 0);
}

// Two playing together, hard: a creature takes one blow more and moves a pace faster while it acts.
static void test_coop_difficulty() {
    std::vector<std::string> rows(5, std::string(40, '.'));
    rows.push_back(std::string(40, '#'));
    ws::Level level = make_level(rows, 40, 79);
    ws::EnemyKind k;
    k.kind = 2;
    k.speed = 1 << 14;
    k.fast_speed = 1 << 15;
    k.fastest_speed = 1 << 16;
    k.half = 8;
    k.height = 16;
    k.box_x = -8;
    k.box_y = -16;
    k.box_w = 16;
    k.box_h = 16;
    k.die_ticks = 20;
    k.turn_first = 0;
    level.enemy_kinds.push_back(k);
    ws::Spawn s;
    s.kind = 2;
    s.x = 300;
    s.y = 79;
    level.spawns.push_back(s);
    for (const bool hard : {false, true}) {
        ws::World w;
        ws::level_world_init(w, level);
        ws::join_partner(w, level);
        w.hard_two = hard;
        for (int i = 0; i < 4; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
        w.enemies[0].quick = true;
        const int before = w.enemies[0].x.raw;
        ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
        CHECK(std::max(w.enemies[0].x.raw - before, before - w.enemies[0].x.raw) == (hard ? k.fast_speed : k.speed));
        CHECK(w.enemies[0].pace == 0);
        const auto strike = [&] {
            const ws::Enemy& e = w.enemies[0];
            return ws::enemies_strike(w, level, e.x.to_int() - 4, e.y.to_int() - 12, 8, 8);
        };
        CHECK(strike());
        CHECK((w.enemies[0].state == ws::Enemy::State::kDying) == !hard);
        if (!hard) continue;
        CHECK(strike() && w.enemies[0].state == ws::Enemy::State::kWalking);  // still reeling
        for (int i = 0; i < 30; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
        CHECK(strike() && w.enemies[0].state == ws::Enemy::State::kDying);
    }
}

// About one creature in four is a quick one.
static void test_quick_share() {
    ws::Level level = make_level({"........................................", "########################################"}, 40, 15);
    ws::EnemyKind k;
    k.kind = 2;
    k.height = 8;
    level.enemy_kinds.push_back(k);
    for (int i = 0; i < 40; ++i) {
        ws::Spawn s;
        s.kind = 2;
        s.x = static_cast<int16_t>(8 + 4 * i);
        s.y = 15;
        level.spawns.push_back(s);
    }
    int quick = 0, all = 0;
    for (uint32_t score = 0; score < 50; ++score) {
        ws::World w;
        w.score = score * 100;
        ws::level_world_init(w, level);
        for (const ws::Enemy& e : w.enemies) {
            quick += e.quick;
            ++all;
        }
    }
    CHECK(all == 2000 && quick > 420 && quick < 580);
    // but none of those already in the picture when the level starts
    for (uint32_t score = 0; score < 50; ++score) {
        ws::World w;
        w.score = score * 100;
        ws::level_world_init(w, level);
        ws::level_world_step(w, ws::Input{}, level);
        int seen = 0;
        for (const ws::Enemy& e : w.enemies)
            if (e.state == ws::Enemy::State::kWalking) {
                ++seen;
                CHECK(!e.quick);
            }
        CHECK(seen > 0);
    }
}

// Two playing together share their lives and get six after a continue, one three.
static void test_diamond_power() {
    std::vector<std::string> rows(12, std::string(40, '.'));
    rows.push_back(std::string(40, '#'));
    const ws::Input both{static_cast<uint16_t>(ws::kBtnAction | ws::kBtnStart)};
    const auto start = [&](ws::World& w, ws::Level& level, uint8_t helmet, int diamonds) {
        ws::level_world_init(w, level);
        for (int i = 0; i < 30; ++i) ws::level_world_step(w, ws::Input{}, level);
        w.helmet = helmet;
        w.diamonds = diamonds;
        ws::level_world_step(w, both, level);
    };
    struct Case {
        uint8_t helmet;
        int diamonds, left;
        ws::GemEffect effect;
    };
    static constexpr Case kCases[] = {
        {0, 19, 19, ws::GemEffect::kNone},      {0, 20, 0, ws::GemEffect::kOrbit},
        {0, 49, 29, ws::GemEffect::kOrbit},     {0, 50, 0, ws::GemEffect::kChain},
        {4, 60, 58, ws::GemEffect::kNone},  // the wave instead      {5, 4, 4, ws::GemEffect::kNone},
        {5, 60, 55, ws::GemEffect::kBounce},    {1, 25, 5, ws::GemEffect::kShield},
        {2, 25, 5, ws::GemEffect::kRain},       {2, 55, 5, ws::GemEffect::kRainSeeking},
        {3, 25, 5, ws::GemEffect::kSlow},       {6, 55, 5, ws::GemEffect::kHealth},
        {7, 55, 5, ws::GemEffect::kSweep},      {8, 55, 5, ws::GemEffect::kLife},
        {9, 25, 5, ws::GemEffect::kChainShort}, {9, 55, 5, ws::GemEffect::kChainWide},
    };
    for (const Case& c : kCases) {
        ws::Level level = make_level(rows, 200, 190);
        ws::World w;
        start(w, level, c.helmet, c.diamonds);
        CHECK(w.diamonds == c.left && ws::gem_effect(w.diamond_power) == c.effect);
        // every effect ends by itself
        for (int i = 0; i < 3000; ++i) ws::level_world_step(w, ws::Input{}, level);
        CHECK(ws::gem_effect(w.diamond_power) == ws::GemEffect::kNone);
    }
    // The gifts, and a hit point that lasts past a change of level.
    {
        ws::Level level = make_level(rows, 200, 190);
        ws::World w;
        start(w, level, 6, 50);
        const int before = w.health;
        for (int i = 0; i < 200; ++i) ws::level_world_step(w, ws::Input{}, level);
        CHECK(w.health_bonus == 1 && w.health == before + 1);
        ws::level_world_init(w, level);
        CHECK(w.health_bonus == 1);
        w.dead = true;
        ws::level_world_init(w, level);
        CHECK(w.health_bonus == 0);
    }
    {
        ws::Level level = make_level(rows, 200, 190);
        ws::World w;
        start(w, level, 8, 50);
        const int lives = w.lives;
        for (int i = 0; i < 200; ++i) ws::level_world_step(w, ws::Input{}, level);
        CHECK(w.lives == lives + 1);
    }
    // With two, the one who uses the power pays from their own counter.
    {
        ws::Level level = make_level(rows, 200, 190);
        ws::World w;
        ws::level_world_init(w, level);
        ws::join_partner(w, level);
        for (int i = 0; i < 30; ++i) ws::level_world_step(w, ws::Input{}, level);
        w.helmet = w.partner->helmet = 8;
        w.diamonds = 30;
        w.partner->diamonds = 25;
        ws::Input press;
        press.held = ws::kBtnAction | ws::kBtnStart;
        ws::level_world_step(w, ws::Input{}, press, level);
        CHECK(w.diamonds == 30 && w.partner->diamonds == 5);
    }
    // A saved game keeps an effect that is running.
    {
        ws::Level level = make_level(rows, 200, 190);
        ws::SaveGame save;
        start(save.seat.state.world, level, 1, 30);
        save.seat.state = ws::take_snapshot(save.seat.state.world, level);
        const std::vector<uint8_t> bytes = ws::write_save(save);
        ws::SaveGame read;
        CHECK(ws::read_save(bytes.data(), bytes.size(), read));
        CHECK(ws::gem_effect(read.seat.state.world.diamond_power) == ws::GemEffect::kShield &&
              read.seat.state.world.diamond_power.gems.size() == 10);
    }
}

// What the diamond power does to a creature: its gems meet it by its kind, the shield keeps it from hurting, and the
// slow one holds it to a quarter of its pace.
// The pilot who jumps out of a flying machine (0x355E2): up, down, afoot, and one blow finishes them.
static void test_flying_machine_pilot() {
    std::vector<std::string> rows(5, std::string(40, '.'));
    rows.push_back(std::string(40, '#'));
    ws::Level level = make_level(rows, 40, 79);
    ws::EnemyKind k;
    k.kind = 15;
    k.style = ws::EnemyStyle::kPathFlyer;
    k.die_ticks = 20;
    k.path[ws::kPfPilotBox] = -15;
    k.path[ws::kPfPilotBox + 1] = -27;
    k.path[ws::kPfPilotBox + 2] = 19;
    k.path[ws::kPfPilotBox + 3] = 13;
    level.enemy_kinds = {k};
    ws::World w;
    ws::level_world_init(w, level);
    ws::Enemy pilot;
    pilot.born = true;
    pilot.stage = 2;  // in the air
    pilot.right = true;
    pilot.x = ws::Fixed::from_int(200);
    pilot.y = ws::Fixed::from_int(60);
    pilot.vy = ws::Fixed::from_int(-1);
    w.enemies = {pilot};
    for (int i = 0; i < 80; ++i) ws::level_world_step(w, ws::Input{}, level);
    CHECK(w.enemies.size() == 1 && w.enemies[0].stage == 3);
    CHECK(w.enemies[0].y.to_int() == 80);  // on the floor's top
    const int x = w.enemies[0].x.to_int();
    for (int i = 0; i < 20; ++i) ws::level_world_step(w, ws::Input{}, level);
    CHECK(w.enemies[0].x.to_int() == x + 10);  // half a pixel a frame
    CHECK(ws::enemies_strike(w, level, x, 54, 20, 12));
    CHECK(w.enemies[0].state == ws::Enemy::State::kDying);
    for (int i = 0; i < 300; ++i) ws::level_world_step(w, ws::Input{}, level);
    CHECK(w.enemies.empty());
}

static void test_diamond_on_creatures() {
    std::vector<std::string> rows(5, std::string(40, '.'));
    rows.push_back(std::string(40, '#'));
    ws::Level level = make_level(rows, 40, 79);
    ws::EnemyKind k;
    k.speed = 1 << 14;
    k.half = 8;
    k.height = 16;
    k.box_x = -8;
    k.box_y = -16;
    k.box_w = 16;
    k.box_h = 16;
    k.die_ticks = 20;
    k.turn_first = 0;
    ws::Spawn s;
    s.x = 300;
    s.y = 79;
    for (const uint8_t kind : {uint8_t{2}, uint8_t{4}, uint8_t{8}}) {  // swallows, takes a blow, takes a landing
        ws::Level with = level;
        k.kind = kind;
        with.enemy_kinds = {k};
        s.kind = kind;
        with.spawns = {s};
        ws::World w;
        ws::level_world_init(w, with);
        for (int i = 0; i < 4; ++i) ws::level_world_step(w, ws::Input{}, with);
        const ws::Enemy& e = w.enemies[0];
        const ws::GemHit met = ws::enemies_gem(w, with, e.x.to_int() - 4, e.y.to_int() - 12, 8, 8);
        CHECK(met == (kind == 2 ? ws::GemHit::kSpent : ws::GemHit::kHit));
        CHECK((w.enemies[0].state == ws::Enemy::State::kDying) == (kind != 2));
    }
    k.kind = 4;
    level.enemy_kinds = {k};
    s.kind = 4;
    level.spawns = {s};
    const ws::Input both{static_cast<uint16_t>(ws::kBtnAction | ws::kBtnStart)};
    {
        ws::World w;
        ws::level_world_init(w, level);
        for (int i = 0; i < 4; ++i) ws::level_world_step(w, ws::Input{}, level);
        w.helmet = 3;
        w.diamonds = 20;
        ws::level_world_step(w, both, level);
        const int before = w.enemies[0].x.raw;
        for (int i = 0; i < 40; ++i) ws::level_world_step(w, ws::Input{}, level);
        CHECK(std::abs(w.enemies[0].x.raw - before) == 10 * k.speed);
    }
    for (const bool shielded : {false, true}) {
        ws::World w;
        ws::level_world_init(w, level);
        for (int i = 0; i < 4; ++i) ws::level_world_step(w, ws::Input{}, level);
        w.helmet = 1;
        w.diamonds = shielded ? 20 : 0;
        w.health = 3;
        ws::level_world_step(w, both, level);
        w.enemies[0].x = w.x;  // on top of him
        w.enemies[0].y = w.y;
        for (int i = 0; i < 5; ++i) ws::level_world_step(w, ws::Input{}, level);
        CHECK((w.health == 3) == shielded);
    }
}

// The secret way out of level 4.
static void test_secret_warp() {
    // the scenery: nothing before the colours, then a sixteenth every three frames
    CHECK(ws::warp_dissolve(0) == 0 && ws::warp_dissolve(ws::kWarpFrames) == 0);
    CHECK(ws::warp_dissolve(ws::kWarpShow - 2) == 1 && ws::warp_dissolve(ws::kWarpShow - 5) == 2);
    CHECK(ws::warp_dissolve(ws::kWarpShow - 47) == 16 && ws::warp_dissolve(1) == 16);
    ws::Level level = make_level({"........", "########"}, 40, 15);
    for (const uint16_t place : {uint16_t{3}, uint16_t{4}}) {
        ws::World w;
        ws::level_world_init(w, level);
        w.place = place;
        w.score = 100000;
        w.helmet = 3;
        w.warp = place == 4 ? ws::kWarpFrames : 0;
        for (int i = 0; i < ws::kWarpFrames; ++i) ws::level_world_step(w, ws::Input{}, level);
        CHECK(w.finished == (place == 4));
        if (place == 4) CHECK(w.to_level == 0x1F && w.to_point && w.score == 1000001 && w.helmet == 0);
    }
}

static void test_coop_lives() {
    ws::Level level = make_level({"....", "####"}, 8, 0);
    for (const bool two : {false, true}) {
        ws::World w;
        ws::level_world_init(w, level);
        if (two) ws::join_partner(w, level);
        CHECK(ws::use_continue(w) && w.lives == 3);
    }
}

static void test_two_together() {
    std::vector<std::string> rows(10, std::string(80, '.'));
    rows.push_back(std::string(80, '#'));
    ws::Level level = make_level(rows, 200, 160);
    ws::World w;
    ws::level_world_init(w, level);
    ws::join_partner(w, level);
    for (int i = 0; i < 30; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
    const int first = w.x.to_int(), second = w.partner->x.to_int();
    CHECK(second < first && w.partner->on_ground);
    for (int i = 0; i < 30; ++i) ws::level_world_step(w, ws::Input{ws::kBtnRight}, ws::Input{}, level);
    CHECK(w.x.to_int() > first && w.partner->x.to_int() == second);
    // one runs off: the one standing still is taken along in a bubble, comes out of it, and answers again
    const int lives = w.lives;
    for (int i = 0; i < 600 && w.bubble[1] == 0; ++i) ws::level_world_step(w, ws::Input{ws::kBtnRight}, ws::Input{}, level);
    CHECK(w.bubble[1] != 0 && w.bubble[0] == 0);
    int waited_first = 0;
    for (int i = 0; i < 900 && w.bubble[1] != 0; ++i, ++waited_first) ws::level_world_step(w, ws::Input{ws::kBtnRight}, ws::Input{}, level);
    CHECK(w.bubble[1] == 0 && w.lives == lives);
    for (int i = 0; i < 200; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
    CHECK(w.partner->hurt_timer == 0 && w.partner->on_ground);
    const int here = w.partner->x.to_int();
    for (int i = 0; i < 30; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{ws::kBtnLeft}, level);
    CHECK(w.partner->x.to_int() < here);
    // and the same the other way round, the second running off and the first left behind
    for (int i = 0; i < 900 && w.bubble[0] == 0; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{ws::kBtnLeft}, level);
    CHECK(w.bubble[0] != 0 && w.bubble[1] == 0);
    int waited_second = 0;
    for (int i = 0; i < 900 && w.bubble[0] != 0; ++i, ++waited_second) ws::level_world_step(w, ws::Input{}, ws::Input{ws::kBtnLeft}, level);
    CHECK(w.bubble[0] == 0 && !w.swapped);
    for (int i = 0; i < 200; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
    const int first_at = w.x.to_int();
    for (int i = 0; i < 30; ++i) ws::level_world_step(w, ws::Input{ws::kBtnRight}, ws::Input{}, level);
    CHECK(w.x.to_int() > first_at && w.hurt_timer == 0);
    // one who falls is seen to die, is away for four seconds, and comes back in a bubble from above; either of the two
    for (const bool second_falls : {true, false}) {
        for (int i = 0; i < 200; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
        const int before = w.lives;
        const auto one = [&]() -> ws::Player& { return second_falls ? *w.partner : static_cast<ws::Player&>(w); };
        const size_t at = second_falls ? 1 : 0;
        one().y = ws::Fixed::from_int(level.height * ws::kBlockSize + 4);
        one().on_ground = false;
        ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
        CHECK(w.bubble[at] != 0 && one().dying == 2 && w.lives == before);
        int falling = 0, away = 0;
        for (; falling < 600 && one().dying != ws::kDyingAway; ++falling) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
        for (; away < 600 && one().dying != 0; ++away) {
            ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
            CHECK(!w.gone && !w.dead);
        }
        CHECK(falling > 0 && away == ws::kBubbleWait);
        CHECK(one().y < w.camera_y && one().health > 0);
        for (int i = 0; i < 900 && w.bubble[at] != 0; ++i) ws::level_world_step(w, ws::Input{}, ws::Input{}, level);
        CHECK(w.bubble[at] == 0 && !w.swapped);
    }
    ws::level_world_init(w, level);  // a level starting over keeps the two of them
    CHECK(w.partner.has_value());
}

// The wide picture: more to either side, the original's one untouched.
void test_wide_view() {
    // a tower, as wide as the original's picture: in the wide one it stands in the middle
    ws::Level tower = make_level(std::vector<std::string>(14, "#..................#"), 40, 200);
    ws::World w;
    ws::level_world_init(w, tower);
    CHECK(w.camera_x.to_int() == 0);
    ws::set_view_width(w, tower, ws::kViewWidthWide);
    CHECK(w.camera_x.to_int() == -40);
    run(w, tower, 0, 10);
    CHECK(w.camera_x.to_int() == -40);
    ws::level_world_init(w, tower);  // a level starting keeps the width
    CHECK(w.view_width == ws::kViewWidthWide && w.camera_x.to_int() == -40);
    ws::set_view_width(w, tower, ws::kViewWidthClassic);
    CHECK(w.camera_x.to_int() == 0);

    // a long level: the player stays in the middle of either picture, up to its ends
    ws::Level hall = make_level({std::string(60, '.'), std::string(60, '#')}, 500, 16);
    ws::World narrow, wide;
    wide.view_width = ws::kViewWidthWide;
    ws::level_world_init(narrow, hall);
    ws::level_world_init(wide, hall);
    run(narrow, hall, 0, 120);
    run(wide, hall, 0, 120);
    CHECK(std::abs(narrow.camera_x.to_int() - wide.camera_x.to_int() - 40) <= 4);
    CHECK(narrow.x == wide.x);
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash must not swallow the failures before it
    test_fixed();
    test_rng();
    test_physics();
    test_determinism();
    test_render();
    test_level_format();
    test_traps();
    test_block_behind_slope();
    test_slope_animation();
    test_hacks();
    test_more_hacks();
    test_mirror();
    test_solid_players();
    test_level_play();
    test_sprites();
    test_timed_blocks();
    test_block_types();
    test_surfaces();
    test_crumbling();
    test_menu();
    test_menu_extras();
    test_saved_games();
    test_rewind();
    test_platforms();
    test_spikers();
    test_bonuses();
    test_sound_chips();
    test_sound_driver();
    test_sound_mix();
    test_sound_centred();
    test_status_bar();
    test_scenery();
    test_cards();
    test_helmet_change();
    test_time_and_bonuses();
    test_blocks();
    test_items();
    test_exit();
    test_ground_pound();
    test_text();
    test_hurting_cells();
    test_helmet_speed();
    test_helmet_health();
    test_enemy_walk();
    test_enemy_contact();
    test_enemy_stomp();
    test_enemy_attack();
    test_enemy_ledge_and_shot();
    test_enemy_hopper();
    test_enemy_flyer();
    test_enemy_thrower();
    test_enemy_nest();
    test_enemy_turret();
    test_enemy_bouncer();
    test_enemy_charger();
    test_enemy_stalwart();
    test_enemy_leaper();
    test_enemy_pursuer();
    test_enemy_driller();
    test_enemy_shy();
    test_enemy_splitter();
    test_enemy_hurler();
    test_enemy_archer();
    test_enemy_guard();
    test_enemy_spawning();
    test_power_climb();
    test_power_micro();
    test_power_thrust();
    test_power_beam();
    test_power_charge();
    test_power_flip();
    test_weather();
    test_boss_head();
    test_boss_face();
    test_enemy_dropper();
    test_enemy_bounder();
    test_enemy_pouncer();
    test_enemy_spike_ball();
    test_shell_on_slope();
    test_enemy_path_flyer();
    test_enemy_bat();
    test_enemy_stomp_immune();
    test_power_bolt();
    test_power_strike();
    test_power_sweep();
    test_power_spin();
    test_power_wave();
    test_intro();
    test_bumps();
    test_wide_view();
    test_emptied_boxes();
    test_camera();
    test_wall();
    test_walkers_and_slopes();
    test_flames();
    test_shoved_shy_walker();
    test_extra_life_banner();
    test_scorpion_tail();
    test_thrown_away();
    test_ledge_climb();
    test_controls();
    test_demos();
    test_two_together();
    test_last_one_falls_second();
    test_lid_carries();
    test_sliding_block_strikes();
    test_camera_leads_up_and_down();
    test_hit_flash();
    test_saved_together();
    test_selection();
    test_drawn_helmet();
    test_coop_difficulty();
    test_quick_share();
    test_coop_lives();
    test_diamond_power();
    test_diamond_on_creatures();
    test_diamonds_for_two();
    test_sounds_of_two();
    test_helmets_found();
    test_run_and_start_when_running_is_the_rule();
    test_old_saves();
    test_secret_warp();
    test_flying_machine_pilot();
    test_bubble_burst();
    test_two_helmets_and_bubble();
    if (g_failures) {
        std::printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    std::printf("All tests passed\n");
    return 0;
}

#include "sim/stand_in.hpp"
#include "sim/level_sim.hpp"
#include "sim/weather.hpp"

#include "sim/effects.hpp"

#include <cstddef>
#include <algorithm>
#include <cstdlib>

#include "data/sprites.hpp"
#include "sim/enemies.hpp"
#include "sim/items.hpp"
#include "sim/powers.hpp"


namespace ws {

namespace {

constexpr int kViewHeight = 224;
constexpr int kCameraFeet = 160, kLookAfter = 30;
constexpr int kWallSize = 48, kWallFar = 0x110;  // a wall from the right stands 272 pixels into the screen
constexpr int kNoSurface = -1;

struct Body {
    int half;
    int height;
};

Body body_of(const World& w, const Physics& p) {
    return w.crouching ? Body{p.crouch_half_width, p.crouch_height} : Body{p.half_width, standing_height(p, w.helmet)};
}

int floor_block(int px) { return px >= 0 ? px / kBlockSize : -((-px + kBlockSize - 1) / kBlockSize); }

// Topmost walkable surface in column x with from <= surface <= to, or kNoSurface. A surface is the line under the
// lowest pixel of the body: the top of a block, or on a slope one more than the pixel the original keeps the feet on.
int surface_in(const Level& level, int x, int from, int to) {
    const int bx = floor_block(x);
    const int in_block = x - bx * kBlockSize;
    for (int by = floor_block(from - 1); by <= floor_block(to); ++by) {
        int top = by * kBlockSize;
        switch (level.shape_at(bx, by)) {
            case Shape::kSolid: break;
            case Shape::kSlopeUpRight: top += kBlockSize - in_block; break;
            case Shape::kSlopeUpLeft: top += in_block + 1; break;
            default: continue;
        }
        if (top >= from && top <= to) return top;
    }
    return kNoSurface;
}

bool solid_at(const Level& level, int x, int y) {
    return level.shape_at(floor_block(x), floor_block(y)) == Shape::kSolid;
}

// Ground under the body: the centre follows slopes and steps; the two sides only rest on solid
// blocks that are no higher than `support`.
int ground_in(const Level& level, int x, int half, int from, int to, int support, bool slopes = true) {
    int best = surface_in(level, x, from, to);
    // In the air only solid cells are landed on this way; slopes have their own rule (catch_slope).
    if (!slopes && best != kNoSurface && !solid_at(level, x, best)) best = kNoSurface;
    // Every block under the body counts (0xB43A): a wide one must not skip any between its edges.
    for (int side = x - half;; side = std::min(side + kBlockSize, x + half)) {
        for (int by = floor_block(support); by <= floor_block(to); ++by) {
            const int top = by * kBlockSize;
            if (top < support || top > to || !solid_at(level, side, top) || solid_at(level, side, top - 1)) continue;
            if (best == kNoSurface || top < best) best = top;
            break;
        }
        if (side >= x + half) break;
    }
    return best;
}

bool rubber_at(Level& level, int x, int feet, int height, int skip);

// How far the feet follow a surface in one frame. On a 45-degree slope the leading edge is up to
// half a width plus one frame of movement above the feet, so this must exceed that.
int step_up(const Physics& p) { return p.half_width + (std::max(p.run_max, p.air_max) >> 16) + 3; }

// Downwards never a whole block: a wide body must not be drawn down off a ledge.
int follow_down(const Physics& p) { return std::min(step_up(p), kBlockSize - 1); }

int approach_zero(int v, int by) { return v > 0 ? std::max(0, v - by) : std::min(0, v + by); }

// Was the middle on a slope before this frame's step, which went towards its low end?
bool left_low_end(const World& w, const Level& level) {
    if (w.vx == Fixed{}) return false;
    const int before = floor_block((w.x - w.vx).to_int()), y = w.y.to_int() - 1;
    const Shape low = w.vx < Fixed{} ? Shape::kSlopeUpRight : Shape::kSlopeUpLeft;
    return before != floor_block(w.x.to_int()) && level.shape_at(before, floor_block(y)) == low;
}

// The way uphill (1 right, -1 left) on the slope under the player, 0 on anything else (0x93D4).
int uphill(const World& w, const Level& level) {
    const int x = floor_block(w.x.to_int()), y = w.y.to_int() - 1;
    for (const int at : {y, y + kBlockSize, y - 1}) {
        const Shape shape = level.shape_at(x, floor_block(at));
        const int up = shape == Shape::kSlopeUpRight ? 1 : shape == Shape::kSlopeUpLeft ? -1 : 0;
        if (up == 0) continue;
        // Level with the top of a slope a row further down and heading up it: that is still flat ground.
        if (at == y + kBlockSize && floor_block(y) != floor_block(at) && w.y.to_int() % kBlockSize == 0 && w.vx.raw * up > 0)
            continue;
        return up;
    }
    return 0;
}

// Is there a wall in the column x between the head and (feet - skip)?
bool wall_at(const Level& level, int x, int feet, int height, int skip) {
    const int top = feet - height;  // `feet` is the line under the body
    const int bottom = feet - 1 - skip;
    for (int y = top; y < bottom; y += kBlockSize)
        if (solid_at(level, x, y)) return true;
    return solid_at(level, x, bottom);
}

// Room for a body of this size standing on `feet` with its centre at x?
bool fits(const Level& level, int x, int feet, Body body) {
    return !wall_at(level, x - body.half, feet, body.height, 0) && !wall_at(level, x, feet, body.height, 0) &&
           !wall_at(level, x + body.half, feet, body.height, 0);
}

void place(World& w, int x) {
    if (x != w.x.to_int()) w.x = Fixed::from_int(x);
}

// Crouching needs room at the sides; a wall on one side pushes the player away from it.
void try_crouch(World& w, const Level& level) {
    const Body body{level.physics.crouch_half_width, level.physics.crouch_height};
    const int feet = w.y.to_int();
    int x = w.x.to_int();
    // Seen from the flat, the foot of a slope is in the way of the wider body like a wall.
    const auto slope = [&](int at) {
        const Shape s = level.shape_at(floor_block(at), floor_block(feet - 1));
        return s == Shape::kSlopeUpRight || s == Shape::kSlopeUpLeft;
    };
    if (wall_at(level, x - body.half, feet, body.height, 0) || (!slope(x) && slope(x - body.half))) {
        x = (floor_block(x - body.half) + 1) * kBlockSize + body.half;
    } else if (wall_at(level, x + body.half, feet, body.height, 0) || (!slope(x) && slope(x + body.half))) {
        x = floor_block(x + body.half) * kBlockSize - body.half - 1;
    }
    x = std::clamp(x, body.half, level.width * kBlockSize - body.half - 1);  // the edges of the map push too
    if (!fits(level, x, feet, body)) return;
    place(w, x);
    w.crouching = true;
}

// Standing needs head room. As in the original, the player may slide sideways out from under an edge.
void try_stand(World& w, const Level& level) {
    if (w.riding != 0 && !w.crouching) return;  // carried into a block from below, he is not pushed out of it
    const Physics& p = level.physics;
    const Body body{p.half_width, standing_height(p, w.helmet)};
    const int feet = w.y.to_int();
    int x = w.x.to_int();
    if (!fits(level, x, feet, body)) {
        const int head = feet - body.height + 1;
        const int left = x - p.crouch_half_width, right = x + p.crouch_half_width;
        if (!solid_at(level, left, head)) {
            x = floor_block(left) * kBlockSize + kBlockSize - 1 - body.half;
        } else if (!solid_at(level, right, head)) {
            x = floor_block(right) * kBlockSize + body.half;
        }
        if (!fits(level, x, feet, body)) return;
    }
    place(w, x);
    w.crouching = false;
}

int crawl_speed(const Physics& p, int v) {
    if (v < 0) return v + p.crawl_turn_decel;
    v = std::min(v, p.run_max);
    if (v < p.crawl_max) return std::min(v + p.crawl_accel, p.crawl_max);
    return std::max(v - p.crawl_overspeed_decel, p.crawl_max);
}

// Ground speed for one frame, `v` measured towards the held direction. Leftwards the original takes the reversal path
// from a standstill too (`bpl` at 0x9B98, where rightwards takes `bmi`), so it sets off faster to the left.
int ground_speed(const Physics& p, int v, bool run, int turn, bool left) {
    const bool reversing = v < 0 || (left && v == 0);
    if (run) return reversing ? v + p.turn_decel : std::min(v + p.run_accel, p.run_max);
    if (reversing) return v + turn;
    if (v > p.run_max) return p.run_max;
    if (v > p.walk_max) return v - p.walk_decel;
    return std::min(v + p.walk_accel, p.walk_max);
}

// Air speed for one frame, `v` measured towards the held direction.
int air_speed(const Physics& p, int v, bool run) {
    const int accel = run ? p.air_accel + p.air_accel / 2 : p.air_accel;
    const int next = v + accel;
    if (next < 0 || next <= p.air_max) return next;
    // Past the limit: no gain, and a slow loss instead. The speed is not cut down to the limit (0xB0F0).
    return v - p.air_overspeed_decel;
}

// A solid cell 1 pixel beyond the side the player faces, between these heights?
bool wall_beside(const World& w, const Level& level, int from, int to) {
    const int x = w.x.to_int() + (w.facing_left ? -1 : 1) * (level.physics.half_width + 1);
    if (x < 0 || x >= level.width * kBlockSize) return false;
    for (int row = floor_block(from); row <= floor_block(to); ++row)
        if (level.shape_at(floor_block(x), row) == Shape::kSolid) return true;
    return false;
}

// The animation that hauls him onto a ledge (0xAC16..0xAC2C): measured on the running game.
constexpr uint8_t kHoistFrames = 21;

// The plain kid in the air against a wall (0xAB6E..0xAC3E): if there is room 20 px above the feet, ahead and above,
// jump puts him on top of what is ahead.
bool climb_ledge(World& w, const Level& level) {
    const int height = level.physics.height;
    const int last = w.y.to_int() - 1;  // the lowest row of the body, where the original counts its feet
    if (!wall_beside(w, level, last - height + 1, last)) return false;
    const int ahead = w.x.to_int() + (w.facing_left ? -1 : 1) * (level.physics.half_width + 5);
    const int look = last - 20;
    const int column = floor_block(ahead), row = floor_block(look);
    if (ahead < 0 || column >= level.width || row < 1) return false;
    const int behind = column + (w.facing_left ? 1 : -1);
    if (level.shape_at(column, row) == Shape::kSolid || level.shape_at(column, row - 1) == Shape::kSolid ||
        level.shape_at(behind, row - 1) == Shape::kSolid)
        return false;
    int below = row + 1;
    while (below < level.height && level.shape_at(column, below) != Shape::kSolid) ++below;
    const int feet = below * kBlockSize;
    if (below >= level.height || feet <= kBlockSize) return false;
    w.x = Fixed::from_int(ahead);
    w.y = Fixed::from_raw(Fixed::from_int(feet).raw | (w.y.raw & 0xFFFF));  // the fraction of the height stays
    w.vx = w.vy = Fixed{};
    w.on_ground = true;
    w.hoisting = kHoistFrames;
    w.cues.push_back(0x64);
    return true;
}

// What the ground is made of (0x8600): 1 ice if more than half of the solid cells underfoot are ice blocks, 2 if at
// least half are rubber - which is also the case with no solid cell there at all, as on a slope.
int surface_under(const World& w, const Level& level) {
    if (w.riding != 0 || w.on_mate) return 0;  // on a platform: the plain ground's numbers
    const int half = body_of(w, level.physics).half;
    const int x = w.x.to_int(), row = floor_block(w.y.to_int());
    int solid = 0, ice = 0, rubber = 0;
    for (int bx = floor_block(x - half); bx <= floor_block(x + half); ++bx) {
        if (bx < 0 || bx >= level.width || level.shape_at(bx, row) != Shape::kSolid) continue;
        ++solid;
        const uint32_t cell = static_cast<uint32_t>(level.index(bx, row));
        const auto t = std::lower_bound(level.triggers.begin(), level.triggers.end(), cell,
                                        [](const Trigger& a, uint32_t c) { return a.cell < c; });
        if (t == level.triggers.end() || t->cell != cell) continue;
        ice += t->kind == Block::kIce;
        rubber += t->kind == Block::kRubber;
    }
    if (2 * rubber >= solid) return 2;
    return 2 * ice > solid ? 1 : 0;
}

void apply_surface(Physics& p, const Surfaces& s, int surface, int helmet) {
    const int group = helmet == 9 ? 1 : helmet == 5 ? 2 : 0;
    const auto& g = s.ground[static_cast<size_t>(surface * 3 + group)];
    p.walk_max = g[0];
    p.walk_accel = g[1];
    p.walk_decel = g[2];
    p.turn_decel_right = g[3];
    p.run_max = g[4];
    p.run_accel = g[5];
    p.turn_decel = g[6];
    const auto& c = s.crawl[static_cast<size_t>(surface)];
    p.crawl_max = c[0];
    p.crawl_accel = c[1];
    p.crawl_overspeed_decel = c[2];
    p.crawl_friction = c[3];
    p.crawl_turn_decel = c[4];
}

// One frame on a slope (0x9D22): `v` and `held` are measured uphill. Walking up is slow, running down fast, and with
// nothing held the player slides back.
int slope_speed(const Slopes& s, int group, int v, bool run, int held) {
    const auto& [top, bottom, over, idle_accel, idle] = s.limits[static_cast<size_t>(group)];
    const SlopePace& pace = s.pace[static_cast<size_t>(group)][run ? 1 : 0];
    if (held > 0) {
        if (v < 0) return v + 2 * pace.up_accel;
        if (v <= pace.up_max) return std::min(v + pace.up_accel, pace.up_max);
        return std::min(v - over, top);
    }
    if (held < 0) {
        if (v >= 0) return v - 2 * pace.down_accel;
        if (v >= pace.down_max) return std::max(v - pace.down_accel, pace.down_max);
        return std::max(v + over, bottom);
    }
    return v >= idle ? std::max(v - idle_accel, idle) : std::min(v + idle_accel, idle);
}

// The speed for one frame on a slope whose way uphill is `up`.
void walk_slope(World& w, Input in, const Level& level, int up) {
    const int v = w.vx.raw * up;
    const int dir = static_cast<int>(in.pressed(kBtnRight)) - static_cast<int>(in.pressed(kBtnLeft));
    int next = 0;
    if (w.helmet == 3 || w.helmet == 4 || w.helmet == 8) {  // no footing: they slide down
        next = std::min(v - 0x1000, -0x1000);
    } else {
        // up and down on the pad also walk up and down a slope
        const int way = dir != 0 ? dir * up
                                 : static_cast<int>(in.pressed(kBtnUp)) - static_cast<int>(in.pressed(kBtnDown));
        next = slope_speed(level.slopes, w.helmet == 9 ? 1 : 0, v, in.pressed(kBtnAction), way);
    }
    w.vx = Fixed::from_raw(std::clamp(next, -(4 << 16), 4 << 16) * up);
}

void control(World& w, Input in, const Level& level) {
    Physics p = level.physics;
    w.surface = 0;
    if (level.has_surfaces && w.on_ground) {
        w.surface = static_cast<uint8_t>(surface_under(w, level));
        apply_surface(p, level.surfaces, w.surface, w.helmet);
    }
    if (w.helmet != 0) {
        const size_t h = static_cast<size_t>(w.helmet) % p.helmet_jump.size();
        if (p.helmet_jump[h] != 0) p.jump_unit = p.helmet_jump[h];
        if (p.helmet_air_accel[h] != 0) p.air_accel = p.helmet_air_accel[h];
        if (p.helmet_air_max[h] != 0) p.air_max = p.helmet_air_max[h];
    }
    // Helmet 9's float lasts only while it stays on the wall: every way out ends it (0xA6F8, 0xAD34).
    if (w.on_ground || w.helmet != 9 || w.against_wall == 0) w.hovered = false;
    // Helmet 1: the special button in the air turns the board over, which turns gravity over half way (0x98F2).
    if (w.helmet != 1) {
        if (w.flipped) w.on_ground = false;
        w.flipped = false;
        w.flipping = 0;
    } else {
        if (w.flipping != 0) {
            w.flipping = static_cast<uint8_t>(w.flipping + 2);
            if (w.flipping == 0x11) {
                w.flipped = !w.flipped;
                w.on_ground = false;
            }
            if (w.flipping >= 0x20) w.flipping = 0;
        }
        // A new press starts the turn again, even one half made; upside down only with room above (0xA848).
        if (!w.on_ground && in.pressed(kBtnSpecial) && !w.prev_special &&
            !(w.flipped && (w.y.to_int() < 34 || solid_at(level, w.x.to_int(), w.y.to_int() - 34))))
            w.flipping = 1;
    }
    // Hack: lighter in the air, so that a jump goes twice as high and lasts twice as long.
    const bool moon = w.hacks.jump == World::Hacks::kMoon;
    if (moon) {
        p.gravity /= 2;
        p.gravity_jump_held /= 2;
    }
    if (w.on_ground) w.air_jumped = false;
    const bool jump = in.pressed(kBtnJump);
    const bool new_press = jump && !w.prev_jump;
    w.prev_jump = jump;
    const bool run = in.pressed(kBtnAction);
    const int dir = static_cast<int>(in.pressed(kBtnRight)) - static_cast<int>(in.pressed(kBtnLeft));

    // Helmet 8 stops on the press itself, before the step of that frame (0x8CEC); the pose follows.
    const bool throwing = w.helmet == 8 && w.on_ground && !w.crouching && w.pose == 0 && in.pressed(kBtnSpecial) && !w.prev_special;
    if (throwing || power_holds_player(w)) {  // a power's pose: no steering, no jump
        w.vx = Fixed{};
        return;
    }
    if (w.on_ground && !w.crouching && !short_helmet(w.helmet) &&
        !fits(level, w.x.to_int(), w.y.to_int(), body_of(w, level.physics)) &&
        fits(level, w.x.to_int(), w.y.to_int(), Body{p.crouch_half_width, p.crouch_height}))
        w.crouching = true;
    if (w.on_ground && !w.flipped) {
        const bool down = in.pressed(kBtnDown);
        if (w.crouching && !down) {
            try_stand(w, level);
            if (!w.crouching) {  // standing up takes this frame; with no direction held it stops dead
                w.changing_stance = true;
                if (dir == 0 && w.helmet != 1) w.vx = Fixed{};  // the board goes on
                return;
            }
        } else if (!w.crouching && down && !new_press && !short_helmet(w.helmet) && !w.latched &&  // held on to
                   !(level.has_slopes && uphill(w, level) != 0)) {  // on a slope down walks down it
            try_crouch(w, level);
            if (w.crouching) {  // and so does getting down: same speed, no movement
                w.changing_stance = true;
                return;
            }
        }
    }
    if (w.crouching && w.helmet != 1) {  // lying on the board keeps its own pace (0x9A0A)
        w.vx = dir == 0 ? Fixed::from_raw(approach_zero(w.vx.raw, p.crawl_friction))
                        : Fixed::from_raw(crawl_speed(p, w.vx.raw * dir) * dir);
        return;
    }

    if (w.on_ground && new_press && !(w.crouching && w.helmet == 1)) {
        // On a slope the pace of this frame is set before the jump is taken from it (0x9F18).
        if (const int up = level.has_slopes && !w.flipped && w.helmet != 1 && w.helmet != 5 ? uphill(w, level) : 0; up != 0)
            walk_slope(w, in, level, up);
        const int speed = w.vx.raw < 0 ? -w.vx.raw : w.vx.raw;
        // Off a ceiling the jump is downwards, 3 pixels per frame and half the speed (0xA7DE).
        w.vy = Fixed::from_raw(w.flipped ? (3 << 16) + speed / 2 : -p.jump_unit * (256 + (speed >> 12)));
        if (w.latched) w.vy += Fixed::from_int(2);  // a clinging enemy weighs the jump down
        w.vx = Fixed::from_raw((w.vx.raw >> 1) + (w.vx.raw >> 2));
        w.on_ground = false;
        w.events |= kEventJump;
        return;  // gravity starts on the next frame
    }
    // Hauling himself onto a ledge is looked at once this frame's fall or rise is made (0xAA94, then 0xAB62).
    w.wants_ledge = !w.on_ground && w.helmet == 0 && !w.latched && new_press && dir != (w.facing_left ? 1 : -1);
    // Helmet 9 kicks off the wall it is on: up at 4 pixels per frame and away at 2. Pressing away from the wall
    // leaves it first, and then there is nothing to kick (0xAAA0 before 0xAC42).
    if (!w.on_ground && w.helmet == 9 && new_press && w.against_wall != 0 && dir != -w.against_wall &&
        wall_beside(w, level, w.y.to_int() - standing_height(p, w.helmet) + 1, w.y.to_int())) {
        w.vy = Fixed::from_int(-4);
        w.vx = Fixed::from_int(-2 * w.against_wall);
        w.facing_left = w.against_wall > 0;
        w.against_wall = 0;
        w.hovered = false;
        w.kicked_off = true;  // nothing moves on the frame of the kick (0xAC84 goes straight to the next one)
        return;  // and it makes no sound (measured)
    }
    // Hack: a second jump in the air, as strong as one from the ground.
    if (w.hacks.jump == World::Hacks::kDouble && !w.on_ground && new_press && !w.air_jumped) {
        const int speed = w.vx.raw < 0 ? -w.vx.raw : w.vx.raw;
        w.vy = Fixed::from_raw(w.flipped ? (3 << 16) + speed / 2 : -p.jump_unit * (256 + (speed >> 12)));
        w.air_jumped = true;
        w.events |= kEventJump;
    }
    // Helmet 1 is a board that never stands still: on the ground and in the air (0xB092) it goes the way it faces, and only the opposite
    // direction turns it round (0x9A20). 0x2000 a frame up to 2 pixels per frame, or 0x4000 up to 4 with run held;
    // above 2 without run it loses 0x2000 a frame, from exactly 2 as well.
    if (w.helmet == 1 && dir != 0) w.facing_left = dir < 0;
    // The way it is pushing, for the walls met in the air: the board pushes the way it faces.
    const int push = w.helmet == 1 ? (w.facing_left ? -1 : 1) : dir;
    const bool into_wall = !w.on_ground && push != 0 && push == w.against_wall;
    const bool off_wall = !w.on_ground && push != 0 && push == -w.against_wall;
    if (w.helmet == 1 && !into_wall && !off_wall && !(!w.on_ground && w.stalled)) {
        const int way = push;
        int v = w.vx.raw * way;
        if (run)
            v = std::min(v + 0x4000, 4 << 16);
        else if (v >= (2 << 16))
            v = v > (4 << 16) ? 4 << 16 : v - 0x2000;
        else
            v = std::min(v + 0x2000, 2 << 16);
        w.vx = Fixed::from_raw(v * way);
    } else if (const int up = level.has_slopes && w.on_ground && !w.flipped && w.helmet != 1 && w.helmet != 5 ? uphill(w, level) : 0;
               up != 0) {
        walk_slope(w, in, level, up);
    } else if (into_wall) {
        // Pushing into the wall he has bumped into gives no speed while some of it is still beside him (0xAAA0, 0xAF10).
        // Past its end he is first set one pixel on (0xAD34).
        // where this frame's fall, gravity included, takes him
        const int fall = w.spinning  // the spin has its own limit
                             ? std::min(w.vy.raw + w.lift, 0x28000)
                             : std::min(w.vy.raw + (w.vy.raw < 0 && jump ? p.gravity_jump_held : p.gravity), p.max_fall);
        const int beside = w.x.to_int() + push * (body_of(w, p).half + 1), y = (w.y + Fixed::from_raw(fall)).to_int();
        if (!wall_at(level, beside, y, body_of(w, p).height, 0) ||
            rubber_at(const_cast<Level&>(level), beside, y, body_of(w, p).height, 0)) {
            w.nudge = static_cast<int8_t>(push);
            w.against_wall = 0;
        }
        w.vx = Fixed{};
    } else if (off_wall) {
        w.vx = Fixed{};  // the frame that leaves the wall has no sideways step
        w.against_wall = 0;
    } else if (!w.on_ground && w.stalled) {
        w.vx = Fixed{};  // the frame after a bump in the air has no steering (0xA9E4, state 3 skips the move)
    } else if (dir == 0) {
        w.vx = Fixed::from_raw(approach_zero(w.vx.raw, w.on_ground ? p.walk_decel : p.air_friction));
    } else {
        const int v = w.vx.raw * dir;
        const int turn = dir > 0 ? p.turn_decel_right : p.turn_decel;
        int next = w.on_ground ? ground_speed(p, v, run, turn, dir < 0) : air_speed(p, v, run);
        // Braking to exactly no speed hands over to the standing state, which steers again in the same frame (0x8E26).
        if (w.on_ground && v < 0 && next == 0 && w.helmet != 1) next = ground_speed(p, 0, run, turn, dir < 0);
        // Standing still, he first looks one pixel past his side and does not set off into what is solid there
        // (0x77A4). The look does not ask where the map ends: past the right edge it reads the next row's first cell.
        if (w.on_ground && !w.crouching && ((v == 0 && !w.walking) || (v < 0 && w.helmet != 1 && ground_speed(p, v, run, turn, dir < 0) == 0))) {
            int at = w.x.to_int() + dir * (body_of(w, p).half + 1), feet = w.y.to_int();
            if (at == level.width * kBlockSize) {
                at = 0;
                feet += kBlockSize;
            }
            if (at >= 0 && at < level.width * kBlockSize && wall_at(level, at, feet, body_of(w, p).height, 0)) next = 0;
        }
        w.vx = Fixed::from_raw(next * dir);
    }
    // A speed taken away later by the edge of the map leaves him walking; a wall stops him (below).
    w.walking = w.on_ground && w.vx != Fixed{};
    if (!w.on_ground) {
        // Helmet 2: the special button in the air starts a spin, and every further press lifts (0xB214).
        const bool tap = w.helmet == 2 && in.pressed(kBtnSpecial) && !w.prev_special;
        if (w.spinning) {
            // The lift is a 16-bit word that wraps: a press on top of many others turns a strong pull upwards into
            // a push down for a frame (measured in the demo). Only -0x8000 itself meets the code's floor.
            w.lift = static_cast<int16_t>(w.lift + 0x400);
            if (tap)
                w.lift = std::max<int>(static_cast<int16_t>(w.lift - 0x3000), -0x7FFF);
            else
                w.lift = std::min(w.lift, 0x1200);
            w.vy = Fixed::from_raw(std::clamp(w.vy.raw + w.lift, -0x30000, 0x28000));
            // The turn goes faster the harder it pulls up (0xB2AC): three pictures in 0x300.
            const uint16_t pull = static_cast<uint16_t>((0x2000 - w.lift) * 4);
            w.spin_phase = static_cast<uint16_t>((w.spin_phase + (pull >> 8)) % 0x300);
            return;
        }
        if (tap) {
            w.spinning = true;
            w.lift = 0x1200;
        }
        if (w.flipped) {
            // 0xB1A4 tests the flags of jump and of right in one word; upwards it stops at 7.5 pixels per frame.
            const int up = jump || in.pressed(kBtnRight) ? p.gravity_jump_held : p.gravity;
            w.vy = Fixed::from_raw(std::clamp(w.vy.raw - up, -0x78000, p.max_fall));
            return;
        }
        int gravity = w.vy.raw < 0 && jump ? p.gravity_jump_held : p.gravity;
        if (w.helmet == 9) {
            // On a wall it has bumped into, once it is no longer rising it stops, then floats down gathering 0x600
            // per frame up to 1 pixel per frame (0xA9FE, 0xAA5C).
            if (w.against_wall != 0 && !w.hovered && w.vy >= Fixed{}) {
                w.hovered = true;
                w.vy = Fixed{};
            }
            if (w.hovered && w.vy.raw + 0x600 <= (1 << 16)) gravity = 0x600;
        }
        w.vy = Fixed::from_raw(std::clamp(w.vy.raw + gravity, -p.max_fall, moon ? p.max_fall / 2 : p.max_fall));
    }
}

// Helmet 6 on a wall (docs/public/RESEARCH.md, "Helmet 6"): it slides down slowly, each press of the special button gives
// an upward kick, jump leaps off, the opposite direction lets go and the top of the wall throws the player over it.
bool try_grab(World& w, Input in, const Level& level) {
    // Only standing still on the ground, pushing into the wall or not: walking and jumping have no grab (0x766E).
    if (w.helmet != 6 || w.crouching || !w.on_ground || w.vx != Fixed{} || !in.pressed(kBtnSpecial) || w.prev_special) return false;
    if (!wall_beside(w, level, w.y.to_int() - level.physics.height, w.y.to_int() - 1)) return false;  // not the floor
    w.climbing = true;
    w.on_ground = false;
    w.vx = Fixed{};
    w.vy = Fixed::from_raw(-0x4000);
    w.climb_accel = 0;
    w.climb_phase = 0;
    return true;
}

void climb(World& w, Input in, const Level& level) {
    const Physics& p = level.physics;
    const bool jump = in.pressed(kBtnJump);
    const bool new_jump = jump && !w.prev_jump;
    w.prev_jump = jump;
    const bool away = in.pressed(w.facing_left ? kBtnRight : kBtnLeft);
    const bool hurt = w.hurt_timer != 0 && w.hurt_timer == level.invulnerable_ticks;
    if (w.helmet != 6 || hurt || away || new_jump) {
        w.climbing = false;
        if (away) w.facing_left = !w.facing_left;
        if (new_jump) {
            w.vy = Fixed::from_raw(-p.jump_unit * 256);
            w.events |= kEventJump;
        }
        return;
    }
    w.climb_accel += 0x80;
    if (in.pressed(kBtnSpecial) && !w.prev_special) {
        w.climb_accel = std::max(w.climb_accel - 0x1800, -0x800);
        w.cues.push_back(0x1C);  // 0xA364
    } else
        w.climb_accel = std::min(w.climb_accel, 0x1800);
    w.vy = Fixed::from_raw(std::clamp(w.vy.raw + w.climb_accel, -0x18000, 0x40000));

    const int x = w.x.to_int(), before = w.y.to_int();
    w.y += w.vy;
    const int after = w.y.to_int();
    if (w.vy < Fixed{} && solid_at(level, x, after - p.height)) {
        w.y = Fixed::from_int((floor_block(after - p.height) + 1) * kBlockSize + p.height);
        w.vy = Fixed{};
    } else if (w.vy > Fixed{}) {
        const int top = ground_in(level, x, p.half_width, before - 4, after, before);
        if (top != kNoSurface) {
            w.y = Fixed::from_int(top);
            w.vy = Fixed{};
            w.on_ground = true;
            w.climbing = false;
            return;
        }
    }
    if (!wall_beside(w, level, w.y.to_int() - 24, w.y.to_int() - 24)) {  // over the top
        w.climbing = false;
        w.vy = Fixed::from_int(-4);
        return;
    }
    w.climb_phase = static_cast<uint8_t>((w.climb_phase + (w.vy.raw >> 13) + 192) % 192);
}

void note_change(World& w, const Trigger& t) {
    w.changes = (w.changes ^ (t.cell * 8 + static_cast<uint32_t>(t.kind) + 1)) * 16777619u;
}

Block block_kind(Level& level, int bx, int by) {
    const Trigger* t = level.trigger_at(bx, by);
    return t != nullptr && level.shape_at(bx, by) == Shape::kSolid ? t->kind : Block::kPlain;
}

// Reveals the hidden cells the head runs into. True if there was any.
bool reveal(World& w, Level& level, int first, int last, int by) {
    bool found = false;
    for (int bx = first; bx <= last; ++bx) {
        if (level.shape_at(bx, by) != Shape::kHidden) continue;
        Trigger* t = level.trigger_at(bx, by);
        if (t == nullptr) continue;
        level.map[t->cell] = t->revealed;
        level.shapes[t->cell] = Shape::kSolid;
        note_change(w, *t);
        found = true;
    }
    return found;
}

void react(World& w, Level& level, Trigger& t, int dir = 0);
void break_block(World& w, Level& level, Trigger& t, int dir);
void head_hit(World& w, Level& level, Trigger& t, int dir);

// One block reacts per hit: the leftmost solid one, or the next when the player is mostly under it.
// Returns true if the block throws the player back.
bool strike(World& w, Level& level, int first, int last, int by, int dir = 0) {
    int bx = first;
    while (bx <= last && level.shape_at(bx, by) != Shape::kSolid) ++bx;
    if (bx > last) return false;
    if (floor_block(w.x.to_int()) > bx && block_kind(level, bx + 1, by) != Block::kPlain) ++bx;
    const Block kind = block_kind(level, bx, by);
    if (kind == Block::kPlain || kind == Block::kCrumbler || kind == Block::kSpiker) return false;  // nothing moves these by force
    if (kind == Block::kRubber) return true;
    head_hit(w, level, *level.trigger_at(bx, by), dir);
    return false;
}

constexpr int kDirX[4] = {0, 1, 0, -1}, kDirY[4] = {-1, 0, 1, 0};

// The three shards of a ice block, flying the way the blow went (0x11006): none if the cell there is taken.
void launch_shards(Level& level, uint32_t cell, int dir) {
    const int bx = static_cast<int>(cell % static_cast<uint32_t>(level.width));
    const int by = static_cast<int>(cell / static_cast<uint32_t>(level.width));
    const int nx = bx + kDirX[dir], ny = by + kDirY[dir];
    if (nx < 0 || ny < 0 || nx >= level.width || ny >= level.height) return;
    const Shape next = level.shape_at(nx, ny);
    if (next == Shape::kSolid || next == Shape::kSlopeUpRight || next == Shape::kSlopeUpLeft) return;
    static constexpr int kOffsets[4][4] = {{-4, 4, 8, 0}, {-4, -4, 0, 8}, {4, -4, -8, 0}, {4, 4, 0, -8}};
    Shard p;
    p.x = bx * kBlockSize + kBlockSize / 2;
    p.y = by * kBlockSize + kBlockSize / 2;
    p.bx = bx;
    p.by = by;
    p.dir = static_cast<uint8_t>(dir);
    p.timer = -2;
    level.shards.push_back(p);
    for (int i = 0; i < 2; ++i) {
        p.x += kOffsets[dir][2 * i];
        p.y += kOffsets[dir][2 * i + 1];
        p.timer = -3;
        level.shards.push_back(p);
    }
}

// A block that gives way to a charge, a shard or a blow from above; ice fires `dir`-wards.
void burst(World& w, Level& level, Trigger& t, int dir) {
    if (t.kind == Block::kIce) launch_shards(level, t.cell, dir);
    break_block(w, level, t, dir);
}

void sort_triggers(Level& level) {
    std::sort(level.triggers.begin(), level.triggers.end(),
              [](const Trigger& a, const Trigger& b) { return a.cell < b.cell; });
}

// Puts a copy of `block` on `cell`, remembering what was there.
void place_block(Level& level, Trigger block, uint32_t cell, uint16_t picture) {
    const int bx = static_cast<int>(cell % static_cast<uint32_t>(level.width));
    const int by = static_cast<int>(cell / static_cast<uint32_t>(level.width));
    block.cell = cell;
    block.under = level.map[cell];
    block.under_shape = level.shapes[cell];
    level.map[cell] = picture;
    level.shapes[cell] = Shape::kSolid;
    if (Trigger* old = level.trigger_at(bx, by)) {
        *old = block;
    } else {
        level.triggers.push_back(block);
        sort_triggers(level);
    }
}

// Takes a block out of the map (and the list), showing what is behind it.
void lift_block(Level& level, const Trigger& block) {
    level.map[block.cell] = block.under;
    level.shapes[block.cell] = block.under_shape;
    const uint32_t cell = block.cell;
    level.triggers.erase(std::remove_if(level.triggers.begin(), level.triggers.end(),
                                        [cell](const Trigger& t) { return t.cell == cell; }),
                         level.triggers.end());
}

// Type 7 (0x11364): one cell up, unless something solid or sloped is there.
void bump(Level& level, uint32_t cell, uint16_t picture, Bump::Kind kind) {
    level.bumps.erase(std::remove_if(level.bumps.begin(), level.bumps.end(), [&](const Bump& b) { return b.cell == cell; }),
                      level.bumps.end());
    level.bumps.push_back({cell, picture, kind, 0});
}

std::vector<uint32_t> step_bumps(Level& level) {
    for (Debris& d : level.debris) ++d.age;
    level.debris.erase(std::remove_if(level.debris.begin(), level.debris.end(),
                                      [](const Debris& d) { return d.age >= kDebrisLife; }),
                       level.debris.end());
    for (Bump& b : level.bumps) ++b.age;
    std::vector<uint32_t> landed;  // prize boxes whose bounce is over
    for (const Bump& b : level.bumps) {
        int dy = 0;
        if (b.kind == Bump::Kind::kBox && !bump_offset(b.kind, b.age, dy)) landed.push_back(b.cell);
    }
    level.bumps.erase(std::remove_if(level.bumps.begin(), level.bumps.end(),
                                     [](const Bump& b) {
                                         int dy = 0;
                                         return !bump_offset(b.kind, b.age, dy);
                                     }),
                      level.bumps.end());
    return landed;
}

void start_show(Level& level, const Trigger& block, BlockShow::Kind kind) {
    level.shows.push_back({block, kind, 0});
}

void rise(Level& level, const Trigger block) {
    const uint32_t width = static_cast<uint32_t>(level.width);
    if (block.cell < width) return;
    const Shape above = level.shapes[block.cell - width];
    if (above != Shape::kEmpty && above != Shape::kHidden) return;
    const uint16_t picture = level.map[block.cell];
    lift_block(level, block);
    place_block(level, block, block.cell - width, picture);
    bump(level, block.cell - width, picture, Bump::Kind::kRiser);
}

// Type 9 (0x11430): copies in the empty cells above, above left and above right; with no room it disappears.
void grow(World& w, Level& level, const Trigger block) {
    const int bx = static_cast<int>(block.cell % static_cast<uint32_t>(level.width));
    const int by = static_cast<int>(block.cell / static_cast<uint32_t>(level.width));
    if (by == 0) return;
    const uint16_t picture = level.map[block.cell];
    bool grown = false;
    for (const int x : {bx, bx - 1, bx + 1}) {
        if (x < 0 || x >= level.width) continue;
        const uint32_t cell = static_cast<uint32_t>(level.index(x, by - 1));
        if (level.map[cell] != level.empty_block || level.shapes[cell] != Shape::kEmpty) continue;
        Trigger copy = block;
        copy.kind = Block::kPlain;  // inert until it has appeared
        const int first = level.grow_pictures[0];
        place_block(level, copy, cell, first >= 0 ? static_cast<uint16_t>(first) : picture);
        Trigger shown = *level.trigger_at(x, by - 1);
        shown.kind = block.kind;
        shown.revealed = picture;
        start_show(level, shown, BlockShow::Kind::kAppear);
        grown = true;
    }
    if (grown) return;
    Trigger* self = level.trigger_at(bx, by);
    start_show(level, *self, BlockShow::Kind::kVanish);
    self->kind = Block::kPlain;
    if (level.grow_pictures[1] >= 0) level.map[block.cell] = static_cast<uint16_t>(level.grow_pictures[1]);
    note_change(w, *self);
}

// Appearing, vanishing and counting blocks (0x114C0, 0x114F4, 0xFB3E), and the lids of the last.
void shows_step(World& w, Level& level) {
    for (size_t i = 0; i < level.shows.size();) {
        BlockShow& s = level.shows[i];
        const uint32_t cell = s.block.cell;
        ++s.age;
        bool ends = false;
        if (s.kind == BlockShow::Kind::kPuff) {
            ends = s.age >= kPuffLife;
        } else if (s.kind == BlockShow::Kind::kWobble) {
            // The two pictures of its pair by turns; the second comes first and stays for 2, 1, 2 and 3 frames.
            static constexpr char kTurns[] = "BBABAABBAABBBAA";
            const int pair = s.block.content != 0 ? 0 : 2;
            ends = s.age >= static_cast<int>(sizeof kTurns) - 1;
            level.map[cell] = ends ? s.block.revealed
                                   : static_cast<uint16_t>(level.wobble_pictures[pair + (kTurns[s.age] == 'B' ? 1 : 0)]);
        } else if (s.kind == BlockShow::Kind::kCount) {
            if (s.age == kCountShake && level.count_picture >= 0)
                level.map[cell] = static_cast<uint16_t>(level.count_picture);
            if (s.age >= kCountEnd) {
                Lid lid;
                lid.x = static_cast<int>(cell % static_cast<uint32_t>(level.width)) * kBlockSize;
                lid.y = static_cast<int32_t>(cell / static_cast<uint32_t>(level.width)) * kBlockSize * 0x10000;
                level.lids.push_back(lid);
                w.cues.push_back(0x27);
                lift_block(level, s.block);
                ends = true;
            }
        } else if (s.age == kShowStage) {
            const int next = level.grow_pictures[s.kind == BlockShow::Kind::kAppear ? 1 : 0];
            if (next >= 0) level.map[cell] = static_cast<uint16_t>(next);
        } else if (s.age >= 2 * kShowStage) {
            if (s.kind == BlockShow::Kind::kAppear) {
                level.map[cell] = s.block.revealed;
                if (Trigger* t = level.trigger_at(static_cast<int>(cell % static_cast<uint32_t>(level.width)),
                                                  static_cast<int>(cell / static_cast<uint32_t>(level.width))))
                    t->kind = s.block.kind;
            } else {
                lift_block(level, s.block);
            }
            ends = true;
        }
        if (ends)
            level.shows.erase(level.shows.begin() + static_cast<std::ptrdiff_t>(i));
        else
            ++i;
    }
    for (size_t i = 0; i < level.lids.size();) {
        Lid& lid = level.lids[i];
        const int before = lid.y >> 16;
        lid.y += lid.vy;
        if ((lid.y >> 16) != before) ++lid.moves;
        lid.vy += lid.moves <= 50 ? -0x708 : 0x7D0;
        if ((lid.y >> 16) >= level.height * kBlockSize) {
            level.lids.erase(level.lids.begin() + static_cast<std::ptrdiff_t>(i));
            // those on the lids after it are on the same ones still, a number less
            const int32_t gone = -static_cast<int32_t>(i) - 1;
            const auto renumber = [gone](int32_t& riding) {
                if (riding == gone) riding = 0;
                else if (riding < gone) ++riding;
            };
            renumber(w.riding);
            if (w.partner) renumber(w.partner->riding);
        } else {
            ++i;
        }
    }
}

// A blow to the block from the player's head (0xBB54); `dir` is the way it goes, up unless he comes down on it.
void head_hit(World& w, Level& level, Trigger& t, int dir) {
    switch (t.kind) {
        case Block::kIce: burst(w, level, t, dir); return;
        case Block::kRiser: rise(level, t); w.events |= kEventRise; break;
        case Block::kGrower: grow(w, level, t); break;  // no sound of its own found
        case Block::kSlider:  // only bumps
            bump(level, t.cell, level.map[t.cell], Bump::Kind::kSlider);
            w.events |= kEventSlide;
            break;
        case Block::kCountdown:
            start_show(level, t, BlockShow::Kind::kCount);
            level.map[t.cell] = t.under;
            t.kind = Block::kPlain;  // only once
            note_change(w, t);
            break;
        default: react(w, level, t, dir); break;
    }
}

void break_block(World& w, Level& level, Trigger& t, int dir) {
    const bool ice = t.kind == Block::kIce;
    t.kind = Block::kBreakable;
    react(w, level, t, dir);
    if (ice) level.debris.back().ice = true;
}

// What is left of a broken block, and the fragments about to fly from it.
void shatter(Level& level, uint32_t cell, int dir) {
    static constexpr int kKnock[4][2] = {{0, -4}, {4, 0}, {0, 4}, {-4, 0}};
    Debris d;
    d.x = static_cast<int>(cell % static_cast<uint32_t>(level.width)) * kBlockSize + kKnock[dir][0];
    d.y = static_cast<int>(cell / static_cast<uint32_t>(level.width)) * kBlockSize + kKnock[dir][1];
    d.dir = static_cast<uint8_t>(dir);
    if (level.debris.size() == kDebrisGroups) level.debris.erase(level.debris.begin());
    level.debris.push_back(d);
}

constexpr int kCrumbleTicks = 14;  // the block is gone,
constexpr int kDebrisTicks = 22;   // its last pieces too

// A crumbling block is set off (0xDF68): a shard flies from its centre each way its number says.
void set_off(World& w, Level& level, Trigger& t) {
    const int bx = static_cast<int>(t.cell % static_cast<uint32_t>(level.width));
    const int by = static_cast<int>(t.cell / static_cast<uint32_t>(level.width));
    for (int dir = 0; dir < 4; ++dir) {
        if ((t.content & (1 << dir)) == 0) continue;
        Shard s;
        s.x = bx * kBlockSize + kBlockSize / 2;
        s.y = by * kBlockSize + kBlockSize / 2;
        s.bx = bx;
        s.by = by;
        s.dir = static_cast<uint8_t>(dir);
        s.timer = -2;
        level.shards.push_back(s);
    }
    level.crumbling.push_back({t, level.map[t.cell], 0});
    t.kind = Block::kPlain;  // it cannot be set off twice
    note_change(w, t);
    w.events |= kEventCrumble;
}

// Six blinks, then what was behind it (the timer table at 0xECEC).
void crumbling_step(Level& level) {
    for (size_t i = 0; i < level.crumbling.size();) {
        Crumble& c = level.crumbling[i];
        const uint32_t cell = c.block.cell;
        ++c.age;
        if (c.age == kCrumbleTicks) {
            level.map[cell] = c.block.under;
            level.shapes[cell] = c.block.under_shape;
        }
        if (c.age >= kDebrisTicks) {
            level.crumbling.erase(level.crumbling.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        if (c.age < kCrumbleTicks) level.map[cell] = (c.age & 1) != 0 ? c.block.under : c.picture;
        ++i;
    }
}

// The player sets off the first crumbling block he touches, from any side (0xEAE4).
void touch_blocks(World& w, Level& level) {
    const Body body = body_of(w, level.physics);
    const int x = w.x.to_int(), y = w.y.to_int();
    for (int by = std::max(0, floor_block(y - body.height - 1)); by <= std::min(level.height - 1, floor_block(y)); ++by) {
        for (int bx = std::max(0, floor_block(x - body.half - 1)); bx <= std::min(level.width - 1, floor_block(x + body.half + 1)); ++bx) {
            if (block_kind(level, bx, by) != Block::kCrumbler) continue;
            set_off(w, level, *level.trigger_at(bx, by));
            return;
        }
    }
}

// Shards fly 4 pixels a frame; the cell they test moves on every 4 (0xEDFA). A solid cell ends them, and a block
// there takes the blow.
void shards_step(World& w, Level& level) {
    // Those that one of these sets off wait for the next frame: a chain goes a cell every three frames.
    for (size_t i = 0, left = level.shards.size(); left > 0; --left) {
        Shard p = level.shards[i];
        const int dx = kDirX[p.dir], dy = kDirY[p.dir];
        bool ends = false;
        ++p.timer;
        // The first cell it moves into is looked at only from the next frame on (0xEE22); every later one at once.
        const bool wrapped = p.timer == 4;
        if (p.timer == 0 || wrapped) {
            p.timer = 0;
            p.bx += dx;
            p.by += dy;
        }
        if (p.bx < 0 || p.by < 0 || p.bx >= level.width || p.by >= level.height) {
            ends = true;
        } else if (p.timer > 0 || wrapped) {
            const Shape shape = level.shape_at(p.bx, p.by);
            const bool slope = shape == Shape::kSlopeUpRight || shape == Shape::kSlopeUpLeft;
            if (shape == Shape::kSolid || (slope && p.timer < 2)) {
                ends = true;
                const Block kind = block_kind(level, p.bx, p.by);
                if (kind == Block::kBreakable || kind == Block::kPrize || kind == Block::kIce || kind == Block::kGrower)
                    burst(w, level, *level.trigger_at(p.bx, p.by), p.dir);
                if (kind == Block::kCrumbler) set_off(w, level, *level.trigger_at(p.bx, p.by));
            }
        }
        if (ends) {
            level.shards.erase(level.shards.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        p.x += 4 * dx;
        p.y += 4 * dy;
        // One that gets inside the player's box hurts him and is spent (0x219C).
        bool spent = false;
        for_each_player(w, level, [&]() {
            const Body body = body_of(w, level.physics);
            const int left = w.x.to_int() - body.half, feet = w.y.to_int();
            if (!spent && p.x > left && p.x < left + 2 * body.half && p.y > feet - body.height && p.y < feet - 1) {
                w.struck = true;
                spent = true;
            }
        });
        if (spent) {
            level.shards.erase(level.shards.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        level.shards[i] = p;
        ++i;
    }
}

// Type 5 charged from the side (0x111F4): the far end of its row slides off until something solid stops it.
void slide_off(World& w, Level& level, int bx, int by, int dir) {
    while (block_kind(level, bx + dir, by) == Block::kSlider) bx += dir;
    if (bx + dir < 0 || bx + dir >= level.width || level.shape_at(bx + dir, by) == Shape::kSolid) return;
    w.cues.push_back(0x10);  // 0x112DA
    const Trigger block = *level.trigger_at(bx, by);
    Slide s;
    s.block = block;
    s.picture = level.map[block.cell];
    s.x = bx * kBlockSize;
    s.y = by * kBlockSize;
    s.dir = dir;
    lift_block(level, block);
    level.slides.push_back(s);
}

void slides_step(World& w, Level& level) {
    for (size_t i = 0; i < level.slides.size();) {
        Slide& s = level.slides[i];
        s.x += 4 * s.dir;
        // It kills what creatures it meets and goes on; the players it leaves alone.
        enemies_crush(w, level, s.x, s.y, kBlockSize, kBlockSize);
        if (s.x % kBlockSize == 0) {
            const int bx = s.x / kBlockSize, by = s.y / kBlockSize, next = bx + s.dir;
            if (next < 0 || next >= level.width || level.shape_at(next, by) == Shape::kSolid) {
                place_block(level, s.block, static_cast<uint32_t>(level.index(bx, by)), s.picture);
                level.slides.erase(level.slides.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }
        }
        ++i;
    }
}

void wake_spiker(Level& level, int bx, int by) {
    if (bx < 0 || by < 0 || bx >= level.width || by >= level.height || block_kind(level, bx, by) != Block::kSpiker) return;
    const uint32_t cell = static_cast<uint32_t>(level.index(bx, by));
    if (std::any_of(level.spikers.begin(), level.spikers.end(), [cell](const Spiker& s) { return s.cell == cell; })) return;
    Spiker s;
    s.cell = cell;
    s.sides = level.trigger_at(bx, by)->content;
    level.spikers.push_back(s);
}

// Spiked blocks wake as they come into the window around the player, a column or a row at a time (0xF096): one that
// is inside it already, as at the start of a level, sleeps until he goes away and back, put their spikes out, and in, and wait 50 frames (0xF2CE).
// The spikes hurt like an enemy while fully out; their boxes are two rectangles a side (0xF568).
enum TrapPhase : uint8_t { kTrapWait, kTrapRetract, kTrapHidden, kTrapEmerge, kTrapColumn, kTrapFlight, kTrapRest };

constexpr int kTrapPause = 60;  // frames a trap stays away (0x14842, 0x14A4C)
constexpr int kTrapBeats = 30;  // times a full column changes its length (0x147B0)

// Hurts a player whose box meets this one, and says which of the two traps did it.
void trap_touch_one(World& w, Level& level, int left, int right, int top, int bottom, uint32_t event) {
    const Body body = body_of(w, level.physics);
    const int x = w.x.to_int(), y = w.y.to_int();
    // The rectangles are the original's, whose y is the lowest pixel of the body: one above ours (0x1F52).
    if (w.dead || x + body.half < left || x - body.half > right || y - body.height > bottom || y - 1 < top) return;
    const uint32_t before = w.events;
    w.events &= ~static_cast<uint32_t>(kEventHurt);
    hurt_player_from_terrain(w, level);
    if ((w.events & kEventHurt) != 0) w.events |= event;
    w.events |= before;
}

void trap_touch(World& w, Level& level, int left, int right, int top, int bottom, uint32_t event) {
    for_each_player(w, level, [&]() { trap_touch_one(w, level, left, right, top, bottom, event); });
}

// The column that is standing (0x1485E): up to its full length a step every 3 frames, then two segments shorter and
// back thirty times, 7 frames each, then down again a step every 2.
void column_step(Trap& t) {
    if (t.shrinking) {
        if (--t.size > 0) return;
        t.shrinking = false;
        t.phase = kTrapRetract;
        t.t = 0;
        return;
    }
    if (++t.size < t.length) return;
    t.other_head = !t.other_head;
    t.length += t.other_head ? -2 : 2;
    t.size = t.length;
    if (--t.beats == 0) t.shrinking = true;
}

// Traps move on their own clock from the start of the level; they do not wait for the player.
void traps_step(World& w, Level& level) {
    const TrapArt& art = level.trap_art;
    for (Trap& t : level.traps) {
        const auto next = [&t](TrapPhase phase) {
            t.phase = phase;
            t.t = 0;
        };
        switch (t.phase) {
            case kTrapWait:
                if (++t.t <= t.delay) break;
                if (t.ball) {
                    next(kTrapFlight);
                } else {
                    w.events |= kEventTrapStart;
                    t.beats = kTrapBeats;
                    next(kTrapRetract);
                }
                break;
            case kTrapRetract:
                if (++t.t < static_cast<int>(art.retract.size())) break;
                w.events |= kEventTrapStop;
                next(kTrapHidden);
                break;
            case kTrapHidden:
                if (++t.t < kTrapPause) break;
                w.events |= kEventTrapStart;
                t.beats = kTrapBeats;
                next(kTrapEmerge);
                break;
            case kTrapEmerge:
                if (++t.t < static_cast<int>(art.emerge.size())) break;
                t.size = 0;
                t.step = 0;
                t.other_head = false;
                t.shrinking = false;
                next(kTrapColumn);
                break;
            case kTrapColumn:
                if (++t.step < (t.shrinking ? 2 : t.beats < kTrapBeats ? 7 : 3)) break;
                t.step = 0;
                column_step(t);
                break;
            case kTrapFlight:
                if (++t.t >= static_cast<int>(art.flight.size())) next(kTrapRest);
                break;
            default:
                if (++t.t >= kTrapPause) next(kTrapFlight);
                break;
        }
        // what it touches (0x14A58, 0x14AB0)
        if (t.phase == kTrapFlight) {
            const TrapArt::Flight& f = art.flight[static_cast<size_t>(t.t)];
            const TrapArt::Box& b = art.boxes[f.picture];
            const int base = t.y + f.y;
            trap_touch(w, level, t.x + 1, t.x + 7, base - b.height + 1 + b.top, base - 1 + b.bottom, kEventTrapBall);
        } else if (t.phase == kTrapRetract || t.phase == kTrapEmerge || t.phase == kTrapColumn) {
            int top = 0;
            if (t.phase == kTrapColumn) {
                top = t.y - 16 - 16 * (t.size + 1) - art.boxes[kTrapHead].height;
            } else {
                const auto& list = t.phase == kTrapRetract ? art.retract : art.emerge;
                top = t.y - art.boxes[list[static_cast<size_t>(t.t)]].height;
            }
            trap_touch(w, level, t.x + 3, t.x + 29, top + 16, t.y, kEventTrapColumn);
        }
    }
}

void spikers_step(World& w, Level& level) {
    // Spiked blocks wake as a player comes to a new column or row near them: each of the two by their own way there.
    const auto wake_about = [&](const Player& p, int& last_x, int& last_y) {
        const int px = floor_block(p.x.to_int()), py = floor_block(p.y.to_int());
        if (px != last_x) {
            const int column = px > last_x ? std::min(px + 3, level.width - 1) : std::max(px - 3, 0);
            for (int by = py - 5; by <= py + 2; ++by) wake_spiker(level, column, by);
            last_x = px;
        }
        if (py != last_y) {
            const int row = py > last_y ? std::min(py + 2, level.height - 1) : std::max(py - 5, 0);
            for (int bx = px - 3; bx <= px + 3; ++bx) wake_spiker(level, bx, row);
            last_y = py;
        }
    };
    wake_about(w, level.spike_px, level.spike_py);
    if (partner_in_play(w)) wake_about(*w.partner, w.partner_spike[0], w.partner_spike[1]);
    struct Box {
        int left, right, top, bottom;
    };
    static constexpr Box kBoxes[4][2] = {{{2, 14, -9, -1}, {5, 11, -13, -1}},
                                         {{16, 24, 1, 13}, {16, 28, 4, 10}},
                                         {{2, 14, 15, 23}, {5, 11, 15, 27}},
                                         {{-8, 0, 1, 13}, {-12, 0, 4, 10}}};
    for (size_t i = 0; i < level.spikers.size();) {
        Spiker& s = level.spikers[i];
        const int bx = static_cast<int>(s.cell % static_cast<uint32_t>(level.width));
        const int by = static_cast<int>(s.cell / static_cast<uint32_t>(level.width));
        if (--s.timer == 0) {
            const auto close = [&](const Player& p) {
                const int px = floor_block(p.x.to_int()), py = floor_block(p.y.to_int());
                return px - bx >= -4 && px - bx <= 4 && py - by >= -3 && py - by <= 6;
            };
            const bool near = close(w) || (partner_in_play(w) && close(*w.partner));
            const int old = s.state++;
            s.timer = 3;
            if (old == 1) s.count = 10;
            if (old == 5 && near && --s.count != 0) s.state = 2;
            if (old == 6) s.timer = 50;
            if (old >= 7) {
                if (!near) {
                    level.spikers.erase(level.spikers.begin() + static_cast<std::ptrdiff_t>(i));
                    continue;
                }
                s.state = 1;
            }
        }
        ++i;
    }
    for_each_player(w, level, [&]() {
        const Body body = body_of(w, level.physics);
        const int x = w.x.to_int(), y = w.y.to_int();
        bool hit = false;
        for (const Spiker& s : level.spikers) {
            if (s.state < 2 || s.state > 5) continue;
            const int bx = static_cast<int>(s.cell % static_cast<uint32_t>(level.width));
            const int by = static_cast<int>(s.cell / static_cast<uint32_t>(level.width));
            for (int side = 0; side < 4; ++side) {
                if ((s.sides & (1 << side)) == 0) continue;
                for (const Box& b : kBoxes[side])
                    hit = hit || (x - body.half <= bx * kBlockSize + b.right && x + body.half >= bx * kBlockSize + b.left &&
                                  y - body.height <= by * kBlockSize + b.bottom && y - 1 >= by * kBlockSize + b.top);
            }
        }
        if (hit && !w.dead) hurt_player_from_terrain(w, level);
    });
}

// What a breakable block or a prize box does when something runs into it.
void react(World& w, Level& level, Trigger& t, int dir) {
    const Block kind = t.kind;
    if (kind == Block::kPrize) bump(level, t.cell, level.map[t.cell], Bump::Kind::kBox);
    if (kind == Block::kPrize) {
        t.kind = Block::kPlain;  // solid and no more while it bounces (0x1007A); open_box does the rest
    } else {
        level.map[t.cell] = t.under;
        level.shapes[t.cell] = t.under_shape;
        t.kind = Block::kPlain;
        shatter(level, t.cell, dir);
    }
    if (kind != Block::kPrize) note_change(w, t);
    w.events |= kind == Block::kPrize ? kEventPrize : kEventBlock;
}

// The end of a prize box's bounce (0x1012C): a box that takes two blows becomes one that takes one (0x1027A); the
// other gives what it holds and is breakable rock from now on.
void open_box(World& w, Level& level, uint32_t cell) {
    Trigger* t = level.trigger_at(static_cast<int>(cell % static_cast<uint32_t>(level.width)),
                                  static_cast<int>(cell / static_cast<uint32_t>(level.width)));
    if (t == nullptr || t->kind != Block::kPlain) return;
    if (t->two_hits) {
        level.map[cell] = level.second_block;
        t->kind = Block::kPrize;
        t->two_hits = false;
    } else {
        level.map[cell] = level.used_block;
        t->kind = Block::kBreakable;
        start_show(level, *t, BlockShow::Kind::kPuff);  // 0x102B8, started with what comes out
        const auto theirs = std::find(w.second_boxes.begin(), w.second_boxes.end(), cell);
        const bool by_second = theirs != w.second_boxes.end();
        if (by_second) w.second_boxes.erase(theirs);
        items_spawn(w, t->content, static_cast<int>(cell % static_cast<uint32_t>(level.width)),
                    static_cast<int>(cell / static_cast<uint32_t>(level.width)), &level, by_second);
    }
    note_change(w, *t);
}

// Solid cells of class 7 hurt on contact from any side (0x914A and 0x922C set the hit code 0x28 for them): the body, one
// pixel larger all round, touches one.
void check_hurting(World& w, const Level& level) {
    if (level.hurting.empty() || w.dead) return;
    const Body body = body_of(w, level.physics);
    const int x = w.x.to_int(), y = w.y.to_int();
    for (int by = std::max(0, floor_block(y - body.height - 1)); by <= std::min(level.height - 1, floor_block(y)); ++by) {
        for (int bx = std::max(0, floor_block(x - body.half - 1)); bx <= std::min(level.width - 1, floor_block(x + body.half + 1)); ++bx) {
            const uint32_t cell = static_cast<uint32_t>(level.index(bx, by));
            if (std::binary_search(level.hurting.begin(), level.hurting.end(), cell)) {
                w.struck = true;  // the hit code is read on the next frame
                return;
            }
        }
    }
}

void check_goal(World& w, const Level& level) {
    if (level.next_level < 0 || !goal_open(w, level)) return;
    const int dx = w.x.to_int() - level.goal_x;
    const int feet = w.y.to_int();
    const int reach = body_of(w, level.physics).half + 8;
    if (dx > -reach && dx < reach && feet > level.goal_y - kBlockSize && feet - standing_height(level.physics, w.helmet) < level.goal_y + kBlockSize)
    {
        w.finished = true;
        w.to_level = static_cast<uint16_t>(level.next_level);
        w.to_point = false;
    }
}

const Exit* exit_under(const World& w, const Level& level) {
    const int half = body_of(w, level.physics).half;
    const int x = w.x.to_int();
    const int row = floor_block(w.y.to_int());
    for (const int side : {x - half, x, x + half}) {
        const int bx = floor_block(side);
        if (level.shape_at(bx, row) != Shape::kSolid) continue;
        for (const Exit& e : level.exits)
            if (e.cell == level.index(bx, row)) return &e;
    }
    return nullptr;
}

void check_exit(World& w, const Level& level) {
    const Exit* e = w.on_ground ? exit_under(w, level) : nullptr;
    w.exit_timer = static_cast<uint8_t>(e != nullptr ? std::min(w.exit_timer + 1, kExitFrames) : 0);
    if (e == nullptr || w.exit_timer < kExitFrames) return;
    w.finished = true;
    w.to_level = e->level;
    w.to_point = true;
    w.to_x = e->x;
    w.to_y = e->y;
}

// A rubber block a charge has run into shakes (0x10DA4); at most ten do at once.
void wobble(World& w, Level& level, const Trigger& block) {
    w.cues.push_back(0x56);
    size_t shaking = 0;
    for (const BlockShow& s : level.shows) {
        if (s.kind != BlockShow::Kind::kWobble) continue;
        if (s.block.cell == block.cell) return;
        ++shaking;
    }
    const int first = level.wobble_pictures[block.content != 0 ? 0 : 2];
    if (shaking >= 10 || first < 0) return;
    Trigger shown = block;
    shown.revealed = level.map[block.cell];
    start_show(level, shown, BlockShow::Kind::kWobble);
    level.map[block.cell] = static_cast<uint16_t>(level.wobble_pictures[block.content != 0 ? 1 : 3]);
}

// A charge runs through the breakable blocks and prize boxes of the column it meets; a box gives nothing that way.
void charge_into(World& w, Level& level, int bx, int top, int bottom) {
    for (int by = floor_block(top); by <= floor_block(bottom); ++by) {
        const Block kind = block_kind(level, bx, by);
        const int dir = bx * kBlockSize > w.x.to_int() ? 1 : -1;
        if (kind == Block::kSlider) slide_off(w, level, bx, by, dir);
        if (kind == Block::kRubber) wobble(w, level, *level.trigger_at(bx, by));
        if (kind != Block::kBreakable && kind != Block::kPrize && kind != Block::kIce) continue;
        burst(w, level, *level.trigger_at(bx, by), dir > 0 ? 1 : 3);
    }
}

// Is the wall that wall_at() finds there a rubber one? Any rubber cell the body runs into counts.
bool rubber_at(Level& level, int x, int feet, int height, int skip) {
    const int top = feet - height;  // `feet` is the line under the body
    const int bottom = feet - 1 - skip;
    const auto rubber = [&](int y) {
        return solid_at(level, x, y) && block_kind(level, floor_block(x), floor_block(y)) == Block::kRubber;
    };
    for (int y = top; y < bottom; y += kBlockSize)
        if (rubber(y)) return true;
    return rubber(bottom);
}

void move_horizontally(World& w, Level& level) {
    const Body body = body_of(w, level.physics);
    const int half = body.half;
    const Fixed next = w.x + w.vx;
    const int dir = w.vx > Fixed{} ? 1 : -1;
    const int edge = next.to_int() + dir * half;
    // While grounded the lowest pixels are ignored so that the top of a slope is not a wall.
    // A crouching player cannot climb a slope.
    const Shape rising = dir > 0 ? Shape::kSlopeUpRight : Shape::kSlopeUpLeft;
    const bool climb = w.crouching && level.shape_at(floor_block(edge), floor_block(w.y.to_int() - 1)) == rising;
    const int skip = w.on_ground && !w.crouching && !w.flipped
                         ? std::min({step_up(level.physics), standing_height(level.physics, w.helmet) - 1, kBlockSize - 1})
                         : 0;
    // The edges of the map are no walls: they only hold the position, and drop its fraction (0x8F90).
    const bool in_map = edge >= 0 && edge < level.width * kBlockSize;
    if (w.vx != Fixed{} && (climb || (in_map && wall_at(level, edge, w.y.to_int(), body.height, skip)))) {
        const int bx = floor_block(edge);
        const int stop = dir > 0 ? bx * kBlockSize - half - 1 : (bx + 1) * kBlockSize + half;
        // The whole pixels past the wall are taken back and the fraction of x is cleared (0x8F6E..0x8F74).
        w.x = Fixed::from_int(stop);
        // A rubber wall throws the player back.
        const bool rubber = rubber_at(level, edge, w.y.to_int(), body.height, skip);
        w.vx = rubber ? Fixed::from_raw(-w.vx.raw) : Fixed{};
        if (!rubber) w.walking = false;
        if (!w.on_ground && !rubber) {
            w.against_wall = static_cast<int8_t>(dir);
            w.stalled = w.helmet != 9;
        }
        if (w.charge == kCharged) {
            // In the air the charge breaks nothing: it only ends (0x92E4).
            if (w.on_ground) charge_into(w, level, bx, w.y.to_int() - body.height + 1, w.y.to_int() - 1);
            w.charge = 0;
        }
    } else {
        w.x = next;
    }
    // Helmets 1, 3, 4, 5 and 8 cannot walk up onto a slope from the flat: they stop at its foot (0x8E98).
    const bool no_climb = w.helmet == 1 || w.helmet == 3 || w.helmet == 4 || w.helmet == 5 || w.helmet == 8;
    if (w.on_ground && no_climb && w.vx != Fixed{}) {
        const int row = floor_block(w.y.to_int() - 1);
        const auto slope = [&](int x) {
            const Shape s = level.shape_at(floor_block(x), row);
            return s == Shape::kSlopeUpRight || s == Shape::kSlopeUpLeft;
        };
        // Already standing at the foot and pushing on: no speed builds up, as at a wall.
        const int way = w.vx > Fixed{} ? 1 : -1;
        if (w.helmet != 1 && !slope(w.x.to_int()) && slope(w.x.to_int() + way) && w.facing_left == (way < 0)) w.vx = Fixed{};
        if (slope(w.x.to_int()) && !slope((w.x - w.vx).to_int())) {
            const int cell = floor_block(w.x.to_int()) * kBlockSize;
            w.x = Fixed::from_raw(Fixed::from_int(dir > 0 ? cell - 1 : cell + kBlockSize).raw | (w.x.raw & 0xFFFF));
            if (w.helmet != 1) w.vx = Fixed{};
        }
    }
    const Fixed inside = fx_clamp(w.x, Fixed::from_int(half), Fixed::from_int(level.width * kBlockSize - half - 1));
    if (inside.to_int() != w.x.to_int()) {
        w.vx = Fixed{};
        w.x = inside;
    }
}

// Pushing against a wall in the air, a hole in it exactly as high as the body takes him in and stands him on its floor
// (0xAAC8: 0xAE6E rising, 0xADB8 falling). It is looked for on the frame the feet (rising) or the head (falling) pass
// into another row of blocks.
bool enter_gap(World& w, Input in, const Level& level, int before) {
    const int dir = w.against_wall != 0 ? w.against_wall : w.nudge;  // nudge: this frame finds the wall gone beside him
    const int held = static_cast<int>(in.pressed(kBtnRight)) - static_cast<int>(in.pressed(kBtnLeft));
    if (dir == 0 || w.on_ground || w.flipped || held != dir) return false;
    const int tall = standing_height(level.physics, w.helmet);
    const int feet = w.y.to_int() - 1, old = before - 1, beside = w.x.to_int() + dir * (body_of(w, level.physics).half + 1);
    const bool rising = w.vy < Fixed{};
    const int edge = rising ? feet : feet - tall + 1;  // the feet, or the head
    if (rising ? ((-(feet + 1)) & 15) >= old - feet : (edge & 15) >= feet - old) return false;
    const int row = floor_block(edge), away = rising ? -1 : 1;  // from that row towards the other end of the body
    const auto solid = [&](int r) { return solid_at(level, beside, r * kBlockSize); };
    const int rows = tall / kBlockSize;
    for (int i = 0; i < rows; ++i)
        if (solid(row + away * i)) return false;
    if (!solid(row - away) || !solid(row + away * rows)) return false;
    w.y = Fixed::from_int((rising ? row : row + rows - 1) * kBlockSize + kBlockSize);
    w.x += Fixed::from_int(dir);
    w.vy = Fixed{};
    w.on_ground = true;
    w.against_wall = 0;
    return true;
}

// Hits the block under the player as a blow from below would, if it is one that gives way, and throws him up.
bool break_under(World& w, Level& level, int x, int row, int32_t bounce) {
    const int bx = floor_block(x);
    const Block kind = block_kind(level, bx, row);
    if (kind == Block::kIce)
        burst(w, level, *level.trigger_at(bx, row), 2);
    else if (kind == Block::kBreakable || kind == Block::kPrize)
        strike(w, level, bx, bx, row, 2);
    else if (kind == Block::kSlider)  // it only bumps, and still throws him up (tables 0xAFD8, 0xB058)
        head_hit(w, level, *level.trigger_at(bx, row), 2);
    else
        return false;
    w.vy = Fixed::from_raw(bounce);
    return true;
}

// Upside down, the ceiling is the ground: only solid cells hold, and the top of the level stops the player.
void move_on_ceiling(World& w, const Level& level) {
    const int x = w.x.to_int();
    const int tall = standing_height(level.physics, w.helmet);
    const int reach = body_of(w, level.physics).half;
    const auto blocked = [&](int y) {
        return solid_at(level, x - reach, y) || solid_at(level, x, y) || solid_at(level, x + reach, y);
    };
    if (w.on_ground) {
        if (!blocked(w.y.to_int() - tall - 1)) w.on_ground = false;
        return;
    }
    const Fixed next = w.y + w.vy;
    if (w.vy < Fixed{} && blocked(next.to_int() - tall)) {
        w.y = Fixed::from_int((floor_block(next.to_int() - tall) + 1) * kBlockSize + tall);
        w.vy = Fixed{};
        w.on_ground = true;
    } else if (w.vy > Fixed{} && blocked(next.to_int() - 1)) {
        w.y = Fixed::from_int(floor_block(next.to_int() - 1) * kBlockSize);
        w.vy = Fixed{};
    } else {
        w.y = next;
    }
    if (w.y.to_int() < tall) {
        w.y = Fixed::from_int(tall);
        w.vy = Fixed{};
    }
}

// The floor a grounded player stands on, followed up and down slopes; kNoSurface past a ledge.
int floor_under(const World& w, const Level& level) {
    const int y = w.y.to_int();
    // On a slope only the middle of the body counts, also while a side still rests on the block next to it (0xA254).
    // Helmets 1 and 5 do not walk down slopes: they stay level while anything solid is under them (0x8E88).
    const bool slopes = w.helmet != 1 && w.helmet != 5;
    if (slopes && !w.crouching && uphill(w, level) != 0) {
        const int top = surface_in(level, w.x.to_int(), y - step_up(level.physics), y + follow_down(level.physics));
        if (top != kNoSurface) return top;
    }
    // Nor does a side hold the one who has just walked off the low end of a slope: with nothing under the middle they
    // fall, even beside a block they could have stood on.
    if (slopes && !w.crouching && left_low_end(w, level))
        return surface_in(level, w.x.to_int(), y - step_up(level.physics), y + follow_down(level.physics));
    // The standing width also when crouching: a crawler goes over a ledge as soon as a walker would.
    return ground_in(level, w.x.to_int(), level.physics.half_width, y - step_up(level.physics),
                     y + follow_down(level.physics), y, slopes);
}

// The frame that finds no floor only steps one pixel down: no steering, no fall yet, nothing sideways. A crawler
// stands up where he is instead.
void leave_ground(World& w) {
    w.on_ground = false;
    if (!w.crouching) w.y += Fixed::from_int(1);
    w.crouching = false;
}

// Falling onto a slope (0x16F0, 0xB9A2): what meets it is the lower corner of the body on the side of the slope's low
// end, not the middle. Rising, it is only caught if it goes towards the slope faster than it climbs. Returns true if
// this took care of the frame's movement.
bool catch_slope(World& w, Input in, const Level& level) {
    const int half = level.physics.half_width;
    const Fixed nx = w.x + w.vx, ny = w.y + w.vy;
    const int x = nx.to_int(), feet = ny.to_int() - 1;  // the lowest pixel of the body
    for (const int up : {1, -1}) {
        if (w.vy.raw < 0 && w.vx.raw * up < -w.vy.raw) continue;
        const Shape shape = up > 0 ? Shape::kSlopeUpRight : Shape::kSlopeUpLeft;
        const int corner = x + up * half;
        int column = floor_block(corner);
        const int k = corner - column * kBlockSize;
        for (int row = floor_block(feet - standing_height(level.physics, w.helmet) + 1); row <= floor_block(feet); ++row) {
            bool past = false;  // the corner has gone past the slope, into the full block behind it
            if (level.shape_at(column, row) == Shape::kSolid) {
                // A block met as a wall, with such a slope on its low side, counts as that slope (0x1966, 0x19BA).
                if (row != floor_block(feet) || (w.vx.raw >= 0) != (up > 0) || level.shape_at(column - up, row) != shape) break;
                // Floor or wall is told by how deep the corner is against how it moves (0x1844..0x1924): under the top
                // of the block when falling, over its bottom when rising. Under or over another block it is a wall.
                const bool falling = w.vy.raw >= 0;
                const int px = up > 0 ? k : kBlockSize - k;
                const int py = falling ? feet - row * kBlockSize
                                       : (row + 1) * kBlockSize - (feet - standing_height(level.physics, w.helmet) + 1);
                const int vx = (w.vx.raw < 0 ? -w.vx.raw : w.vx.raw) >> 8, vy = (w.vy.raw < 0 ? -w.vy.raw : w.vy.raw) >> 8;
                if (level.shape_at(column, row + (falling ? -1 : 1)) != Shape::kSolid && py * vx <= px * vy) break;
                column -= up;
                past = true;
            }
            if (level.shape_at(column, row) != shape) continue;
            const int top = row * kBlockSize;
            if (!past && feet < top + (up > 0 ? kBlockSize - 1 - k : k)) break;
            if (w.helmet == 1 || w.helmet == 5) {  // these are thrown back off it
                w.x = nx;
                // Only the whole pixels are set: the fraction of y stays.
                w.y = Fixed::from_raw(Fixed::from_int(top + (up > 0 ? kBlockSize - 1 - k : k) + 1).raw | (ny.raw & 0xFFFF));
                w.vx = Fixed::from_int(-2 * up);
                w.vy = Fixed::from_int(-2);
                return true;
            }
            // the slope's line carried on to under the middle of the body
            const int in_cell = x - column * kBlockSize;
            const int line = top + (up > 0 ? kBlockSize - 1 - in_cell : in_cell);
            const Shape under = level.shape_at(floor_block(x), floor_block(line));
            w.x = nx;
            if (under == shape) {
                w.on_ground = true;
                w.vy = Fixed{};
                w.x = Fixed::from_int(x);      // the landing drops the fraction
                walk_slope(w, in, level, up);  // and it walks on in the same frame
                w.x += w.vx;
                w.y = Fixed::from_int(line + (x - w.x.to_int()) * up + 1);
                return true;
            }
            if (under != Shape::kSolid) {  // the middle is still beside it: the low end stops him like a wall
                const int cell = floor_block(x) * kBlockSize;
                const int stop = up > 0 ? cell + kBlockSize - 1 - half : cell + half;
                w.x = Fixed::from_raw(Fixed::from_int(stop).raw | (nx.raw & 0xFFFF));
                w.vx = Fixed{};
                if (level.shape_at(floor_block(stop), floor_block(line)) != Shape::kSolid) {
                    w.stalled = true;
                    w.y = ny;
                    return true;
                }
            }
            w.on_ground = true;
            w.vy = Fixed{};
            w.y = Fixed::from_int(floor_block(line) * kBlockSize);
            return true;
        }
    }
    return false;
}

// Returns true if a slope took the whole of the frame's movement.
// Platforms outside the block map (0x2366, 0x23EA, 0x40D2). One record a frame is looked at: it appears when the
// player is inside its window and goes when he leaves it.
void platforms_step(World& w, Level& level) {
    if (level.platforms.empty()) return;
    const int px = w.x.to_int(), py = w.y.to_int() - 1;
    if (level.platform_cursor >= level.platforms.size()) level.platform_cursor = 0;
    do {
        Platform& p = level.platforms[level.platform_cursor];
        bool wanted = px >= p.left && px <= p.right && py >= p.top && py <= p.bottom;
        if (partner_in_play(w)) {
            const int qx = w.partner->x.to_int(), qy = w.partner->y.to_int() - 1;
            wanted = wanted || (qx >= p.left && qx <= p.right && qy >= p.top && qy <= p.bottom);
        }
        if (wanted && !p.alive) {
            p.alive = true;
            p.phase = 0;
            p.x = Fixed::from_int(p.x0);
            p.y = Fixed::from_int(p.y0);
            p.vx = p.vy = Fixed{};
            p.leg = -1;
            p.frames_left = 1;
        } else if (!wanted) {
            p.alive = false;
        }
        ++level.platform_cursor;
    } while (level.platform_cursor < level.platforms.size() &&
             level.platforms[level.platform_cursor].behaviour == Platform::kCompanion);

    for (size_t i = 0; i < level.platforms.size(); ++i) {
        Platform& p = level.platforms[i];
        if (!p.alive) continue;
        const int32_t mine = static_cast<int32_t>(i) + 1;
        // who weighs on it: the first, else the second
        const Player* rider = w.riding == mine ? static_cast<const Player*>(&w)
                              : partner_in_play(w) && w.partner->riding == mine ? &*w.partner
                                                                                : nullptr;
        const bool stood_on = rider != nullptr;
        p.last_vy = p.vy;
        p.x += p.vx;
        p.y += p.vy;
        if (!p.legs.empty()) {
            if (--p.frames_left == 0) {
                p.leg = p.leg + 1 < static_cast<int>(p.legs.size()) ? p.leg + 1 : p.loop;
                const PlatformLeg& leg = p.legs[static_cast<size_t>(p.leg)];
                p.frames_left = leg.frames == 0 ? 0x10000 : leg.frames;
                p.vx = Fixed::from_raw(leg.vx);
                p.vy = Fixed::from_raw(leg.vy);
            }
        } else if (p.behaviour == Platform::kSinks) {
            // A landing pushes it down with half its speed (all of it in the Iron Knight's armour, a quarter with
            // helmet 9), and it springs back.
            if (p.phase == 0 && stood_on) {
                p.phase = 1;
                p.vy = Fixed::from_raw(rider->landing_vy >> (rider->helmet == 6 ? 0 : rider->helmet == 9 ? 2 : 1));
            } else if (p.phase == 1) {
                p.vy = Fixed::from_raw(std::max(p.vy.raw - 0x7000, -0x18000));
                if (p.y.to_int() <= p.y0) {
                    p.y = Fixed::from_int(p.y0);
                    p.vy = Fixed{};
                    p.phase = 2;
                }
            } else if (p.phase == 2 && !stood_on) {
                p.phase = 0;
            }
        } else if (p.phase == 0 && stood_on) {
            p.phase = 1;
            p.vy = Fixed::from_raw(p.behaviour == Platform::kFalls ? rider->landing_vy >> 2 : 0);
        } else if (p.phase == 1) {
            int away = p.y.to_int() - py;
            if (partner_in_play(w)) {  // it goes on until it is out of both players' sight
                const int theirs = p.y.to_int() - (w.partner->y.to_int() - 1);
                if (std::abs(theirs) < std::abs(away)) away = theirs;
            }
            if (p.behaviour == Platform::kFalls) {
                const int32_t v = p.vy.raw + 0x4000;
                p.vy = Fixed::from_raw(v >= 0x40000 ? 0x20000 : v);
                if (away >= 0xE0) p.phase = 2;
            } else {
                p.vy = Fixed::from_raw(std::max(p.vy.raw - 0x4000, -0x40000));
                if (away <= -0xE0) p.phase = 2;
            }
            if (p.phase == 2) p.vy = Fixed{};
        }
    }
}

// What can be stood on and carries: a platform, by its number from 1, or a countdown block's lid, from -1 down.
struct Deck {
    Fixed x, y, vx, vy, last_vy;
    int width = 0, height = 0;
    bool solid = false;
};

constexpr int kLidWidth = 16, kLidHeight = 8;  // the object of 0xFC4A

static Deck deck_of(const Level& level, int32_t id) {
    if (id > 0) {
        const Platform& p = level.platforms[static_cast<size_t>(id - 1)];
        return {p.x, p.y, p.vx, p.vy, p.last_vy, p.pixel_width(), p.pixel_height(), p.solid()};
    }
    const Lid& lid = level.lids[static_cast<size_t>(-id - 1)];
    const Fixed vy = Fixed::from_raw(lid.vy);
    return {Fixed::from_int(lid.x), Fixed::from_raw(lid.y), Fixed{}, vy, vy, kLidWidth, kLidHeight, true};
}

// Standing on one: it carries the player. Returns false once he is no longer over it.
bool ride(World& w, const Level& level) {
    if (w.riding == 0) return false;
    const Deck p = deck_of(level, w.riding);
    const int half = body_of(w, level.physics).half;
    if (w.on_ground && p.solid) {
        w.x += p.vx;
        const int x = w.x.to_int(), left = p.x.to_int(), before = w.y.to_int();
        const int floor = p.vy > Fixed{} ? ground_in(level, x, level.physics.half_width, before, p.y.to_int(), before,
                                                     !level.has_slopes)
                                         : kNoSurface;
        if (floor != kNoSurface) {  // carried down to the floor, he stays on it
            w.y = Fixed::from_int(floor);
            w.vy = Fixed{};
            w.riding = 0;
            return false;  // still on the ground
        }
        if (x + half >= left && x - half <= left + p.width - 1) {
            w.y = Fixed::from_int(p.y.to_int());
            w.vy = p.last_vy;  // as the original, which gives the rider its speed (0x8DA4)
            // Carried up into a ceiling he is crushed (0x908C).
            const int head = w.y.to_int() - body_of(w, level.physics).height;
            if (p.vy < Fixed{} && head >= 0 && (solid_at(level, x - half + 1, head) || solid_at(level, x + half - 1, head))) {
                w.riding = 0;
                w.dead = true;
            }
            return true;
        }
    }
    w.riding = 0;
    w.on_ground = false;
    return false;
}

// The player and a platform push apart along the side that is in by less (0x2574).
void meet_platforms(World& w, Level& level) {
    unsigned sides = 0;  // pushed both ways along an axis, he is crushed (0x271A)
    for (int round = 0; round < 4; ++round) {
        bool pushed = false;
        const Body body = body_of(w, level.physics);
        const int32_t lids = static_cast<int32_t>(level.lids.size());
        for (int32_t id = -lids; id <= static_cast<int32_t>(level.platforms.size()) && !pushed; ++id) {
            if (id == 0 || w.riding == id) continue;
            const Deck p = deck_of(level, id);
            if (!p.solid) continue;
            const int l = w.x.to_int() - body.half, r = w.x.to_int() + body.half;
            const int t = w.y.to_int() - body.height, b = w.y.to_int() - 1;
            const int x0 = p.x.to_int(), x1 = x0 + p.width - 1;
            const int y0 = p.y.to_int(), y1 = y0 + p.height - 1;
            if (x0 > r || x1 < l || y0 > b || y1 < t) continue;
            const auto out = [](int from, int to, int lo, int hi) {
                const int back = lo - to - 1, on = hi - from + 1;  // to before it, or past it
                if (from <= lo) return back;
                if (to > hi) return on;
                return -back < on ? back : on;
            };
            const int dx = out(l, r, x0, x1), dy = out(t, b, y0, y1);
            pushed = true;
            const bool sideways = std::abs(dy) >= std::abs(dx);
            sides |= sideways ? (dx > 0 ? 1u : 2u) : (dy > 0 ? 4u : 8u);
            if ((sides & 3u) == 3u || (sides & 12u) == 12u) {
                w.dead = true;
                return;
            }
            if (sideways) {
                w.x += Fixed::from_int(dx);
                w.vx = dx > 0 ? std::max(p.vx, Fixed{}) : std::min(p.vx, Fixed{});
            } else if (dy < 0) {
                w.landing_vy = w.vy.raw;
                w.y = Fixed::from_int(y0);  // the speed goes on the next frame, when he rides it
                w.on_ground = true;
                w.riding = id;
            } else {
                w.y += Fixed::from_int(dy);
                w.vy = p.vy + Fixed::from_raw(0x4000);
                if (w.on_ground) w.dead = true;  // pressed between it and the floor
            }
        }
        if (!pushed) break;
    }
}

bool move_vertically(World& w, Input in, Level& level) {
    const int x = w.x.to_int();
    const int before = w.y.to_int();
    if (w.on_ground) {
        if (w.riding != 0 || w.on_mate) return false;
        // Standing where the floor is, the height's fraction stays (seen after hauling onto a ledge).
        const int top = floor_under(w, level);
        if (top != kNoSurface && top != w.y.to_int()) w.y = Fixed::from_int(top);
        return false;
    }
    if (level.has_slopes && catch_slope(w, in, level)) return true;
    w.y += w.vy;
    const int after = w.y.to_int();
    if (w.vy < Fixed{}) {
        // The top of the level is a ceiling too.
        const int head = after - standing_height(level.physics, w.helmet);
        if (head < 0) {
            w.y = Fixed::from_int(standing_height(level.physics, w.helmet));
            w.vy = Fixed{};
            return false;
        }
        const int reach = level.physics.half_width;  // both edges count (0x914A)
        // The original moves him up first and sideways afterwards (0xA75A, 0xA762): the ceiling is looked for where he is.
        const int ahead = x;
        const int first = floor_block(ahead - reach), last = floor_block(ahead + reach);
        int row = floor_block(head);
        // Hidden blocks (0xDFB0) are looked for two pixels higher than a visible ceiling stops the head, only in a row
        // the head is just entering, and across a width of its own for two of the helmets.
        const bool low = w.helmet == 5 || w.helmet == 9;
        const int wide = w.helmet == 5 ? 16 : w.helmet == 9 ? 2 : 4, tall = (low ? 16 : 32) + 2;
        const int above = floor_block(after - tall);
        // They are looked for after the sideways step (0xDFB0 runs on the moved player), unless a wall stops it.
        const int next = (w.x + w.vx).to_int(), side = w.vx < Fixed{} ? -1 : 1;
        const int edge = next + side * level.physics.half_width;
        const bool stopped = wall_at(level, edge, before, standing_height(level.physics, w.helmet), 0);
        const int moved = stopped ? x : next;
        const bool revealed = above < floor_block(before - tall) &&
                              reveal(w, level, floor_block(moved - wide), floor_block(moved + wide - 1), above);
        if (revealed) row = above;
        bool hit = false;
        for (int at = ahead - reach; !hit; at = std::min(at + kBlockSize, ahead + reach)) {
            hit = solid_at(level, at, head);
            if (at >= ahead + reach) break;
        }
        if (revealed || hit || solid_at(level, ahead, head)) {
            const bool bounce = !revealed && strike(w, level, first, last, row);
            w.y = Fixed::from_int((row + 1) * kBlockSize + standing_height(level.physics, w.helmet));
            w.vy = bounce ? Fixed::from_raw(-w.vy.raw) : Fixed{};
            if (bounce) w.events |= kEventBounce;
        }
        return false;
    }
    // A few pixels of tolerance above the old position catch a rising slope entered sideways.
    // The floor has to be passed, not only reached: a fall that ends exactly level with it lands a frame later.
    const int top =
        ground_in(level, x, level.physics.half_width, before - 4, after - 1, before, !level.has_slopes);
    if (top != kNoSurface) {
        w.y = Fixed::from_int(top);
        const int half = level.physics.half_width;
        const int row = floor_block(top);
        for (const int side : {x, x - half, x + half}) {
            if (block_kind(level, floor_block(side), row) != Block::kRubber) continue;
            w.vy = Fixed::from_raw(-w.vy.raw);  // bounce
                w.events |= kEventBounce;
            return false;
        }
        // Helmet 3: the sword pointing down breaks the block it lands on and bounces (0xB00A).
        if (w.thrust != 0 && break_under(w, level, x, row, -0x38000)) return false;
        // Helmet 6: landing at 4.5 pixels per frame or faster breaks the block underneath like a hit from below would
        // (0xAF7A) and bounces the player half a pixel per frame up.
        if (w.helmet == 6 && w.vy.raw >= 0x48000) {
            // The middle block, or failing that one under an edge of the body (0xBBE2).
            for (const int side : {x, x - half, x + half})
                if (break_under(w, level, side, row, -0x8000)) return false;
        }
        w.vy = Fixed{};
        w.on_ground = true;
    }
    return false;
}

// The second sprite of helmets 1 and 5 (0x98F2, 0x975C).
void move_parts(World& w, const Level& level, Input in) {
    if (w.helmet == 1) {
        w.spin_phase = static_cast<uint16_t>((w.spin_phase + (in.pressed(kBtnAction) ? 0x20 : 0x10)) & 0xFF);
    } else if (w.helmet == 5) {
        // The tank's gunner ducks while down is held, a solid cell is where his head is (0x96E8) or a creature comes by at
        // that height, 40 pixels to either side (0x9832).
        const int x = w.x.to_int(), y = w.y.to_int();
        const int left = x - (w.facing_left ? 4 : 11), right = x + (w.facing_left ? 11 : 4);
        bool low = in.pressed(kBtnDown) || enemies_within(w, level, x - 40, y - 32, x + 40, y - 16);
        for (const int row : {y - 32, y - 17})
            for (const int column : {left, right})
                if (row >= 0 && column >= 0 && column < level.width * kBlockSize && solid_at(level, column, row)) low = true;
        const bool ducked = (w.spin_phase & 0x100) != 0;
        if (low != ducked)
            w.spin_phase = static_cast<uint16_t>((low ? 0x100 : 0) | 5);
        else if ((w.spin_phase & 0xFF) != 0)
            --w.spin_phase;
    }
}

// On a slope the legs have two animations of their own, at one pace whatever the speed (0xA13A): going uphill, a
// quicker one with run held, and coming down, which is also how one slides. One never stands there.
void animate_slope(World& w, Input in, int up) {
    const int dir = static_cast<int>(in.pressed(kBtnRight)) - static_cast<int>(in.pressed(kBtnLeft));
    const int way = static_cast<int>(in.pressed(kBtnUp)) - static_cast<int>(in.pressed(kBtnDown));
    if (w.helmet == 3 || w.helmet == 4 || w.helmet == 8)
        w.facing_left = up > 0;  // no footing: they look downhill
    else if (dir != 0)
        w.facing_left = dir < 0;
    else if (way != 0)
        w.facing_left = way * up < 0;
    else if (w.vx.raw != 0)
        w.facing_left = w.vx.raw < 0;
    const bool uphill_now = (w.facing_left ? -1 : 1) == up;
    w.action = static_cast<uint8_t>(uphill_now ? Action::kSlopeUp : Action::kSlopeDown);
    w.anim_phase = static_cast<uint16_t>((w.anim_phase + (uphill_now && in.pressed(kBtnAction) ? 0x50 : 0x40)) % 1536);
    // the charging run does not show there, nor strike; what was built up is there again on the flat
    w.charge = static_cast<uint8_t>(std::min<int>(w.charge, kCharged - 16));
}

// Chooses the animation from the movement state. The cycle advances with the distance covered.
void animate(World& w, Input in, const Level& level) {
    if (level.has_slopes && w.on_ground && !w.flipped && !w.crouching && w.helmet != 1 && w.helmet != 5)
        if (const int up = uphill(w, level); up != 0) {
            animate_slope(w, in, up);
            return;
        }
    if (in.pressed(kBtnRight) && !in.pressed(kBtnLeft)) w.facing_left = false;
    if (in.pressed(kBtnLeft) && !in.pressed(kBtnRight)) w.facing_left = true;
    const int speed = w.vx.raw < 0 ? -w.vx.raw : w.vx.raw;
    const int forward = w.facing_left ? -w.vx.raw : w.vx.raw;

    Action action = Action::kIdle;
    int advance = 0;
    if (!w.on_ground) {
        action = (w.vy.raw < 0) != w.flipped ? Action::kJump : Action::kFall;
    } else if (w.crouching) {
        action = Action::kCrouch;
        advance = speed >> 11;
    } else if (forward < 0 && (w.surface != 1 || w.helmet == 0)) {
        action = Action::kSkid;
    } else if (w.surface == 1) {
        // On ice the legs go at one pace whatever the speed, and he stands when no direction is held (0x95A4).
        action = in.pressed(kBtnLeft) || in.pressed(kBtnRight) ? Action::kWalk : Action::kIdle;
        advance = 0x40;
    } else if (speed != 0) {
        action = Action::kWalk;
        advance = (speed >> 11) * (w.helmet == 9 ? 2 : 1);  // helmet 9 steps twice as fast (0x95EA)
    }
    if (w.helmet == 5) advance = speed >> 12;  // the tank's tracks, on the ground and off it (0x942A)
    w.action = static_cast<uint8_t>(action);
    // The charge of helmet 7: 16 frames of running forwards at a pixel per frame or more; jumps keep it.
    if (w.helmet != 7)
        w.charge = 0;
    else if (w.on_ground) {
        // on ice the charge only builds while a direction is held (0x9512)
        const bool sliding = w.surface == 1 && !in.pressed(kBtnLeft) && !in.pressed(kBtnRight);
        const uint8_t before = w.charge;
        w.charge = static_cast<uint8_t>(forward >= (1 << 16) && !sliding ? std::min(w.charge + 16, int{kCharged}) : 0);
    }
    // 1536 = 6 frames x 256: a whole number of cycles for both 3- and 6-frame animations.
    w.anim_phase = static_cast<uint16_t>((w.anim_phase + advance) % 1536);
}

// One frame of the camera towards `target` (0x7214): an eighth of the way, at most 8 pixels, still within 4 of it.
int camera_towards(int at, int target, int last) {
    if (at <= 4 && target < at) return at - 1;
    if (at >= last - 4 && target > at) return at + 1;
    return at + std::clamp((target - at + 4) >> 3, -8, 8);
}

// The advancing wall (0x7302): it speeds up to 2 pixels a frame (1.5 in level 8), drags the camera along and is
// never left more than half a screen (most of one in level 8) behind it.
void move_wall(World& w, const Level& level, int max_x) {
    // The wall keeps to the side of the picture, and gets as far through the level as in the original's.
    const int far_end = std::max(0, level.width * kBlockSize - kViewWidthClassic);
    const bool slow = w.place == 8;
    w.wall_speed = std::min(w.wall_speed + 0x100, slow ? 0x18000 : 0x20000);
    const int camera = w.camera_x.to_int();
    if (level.wall == 1) {
        w.wall_x = std::min(w.wall_x + Fixed::from_raw(w.wall_speed), Fixed::from_int(far_end));
        const int lead = camera - w.wall_x.to_int(), most = slow ? 0x100 : 0x80;
        if (lead <= 0)
            w.camera_x = Fixed::from_int(std::min(w.wall_x.to_int(), max_x));
        else if (lead >= most)
            w.wall_x = Fixed::from_int(camera - most);
    } else {
        w.wall_x = std::max(w.wall_x - Fixed::from_raw(w.wall_speed), Fixed::from_int(-w.beyond()));
        const int lead = camera - w.wall_x.to_int();
        if (lead >= 0)
            w.camera_x = Fixed::from_int(std::max(w.wall_x.to_int(), 0));
        else if (lead <= -0x80)
            w.wall_x = Fixed::from_int(camera + 0x80);
    }
}

// The two ends of the camera's way across. A level narrower than the picture (a tower, in the wide one) stays in its
// middle.
std::pair<int, int> camera_span(const World& w, const Level& level) {
    const int room = level.width * kBlockSize - w.view_width;
    if (room < 0) {  // only what the wide picture adds is shared between the sides
        const int at = -std::min(w.beyond(), -room) / 2;
        return {at, at};
    }
    return {0, room};
}

// The camera keeps the player in the middle, feet 160 pixels down (0x71E4). Crouching with down held for half a
// second makes it look further down.
void follow_camera(World& w, const Level& level, bool down) {
    const auto [min_x, max_x] = camera_span(w, level);
    const int max_y = std::max(0, level.height * kBlockSize - kViewHeight);
    const int target_x = std::clamp(w.x.to_int() - w.view_width / 2, min_x, max_x);
    const int feet = w.y.to_int() - 1;  // the original counts the lowest pixel of the body
    int target_y = std::clamp(feet - kCameraFeet, 0, max_y);
    if (down && w.crouching)
        ++w.look_down;
    else
        w.look_down = static_cast<uint16_t>(std::max(0, w.look_down - 8));
    if (feet - w.camera_y.to_int() < 32 && w.look_down > 0) --w.look_down;
    if (w.look_down >= kLookAfter) {
        target_y += w.look_down - kLookAfter;
        if (target_y >= max_y) {
            target_y = max_y;
            --w.look_down;
        }
    }
    w.camera_x = Fixed::from_int(camera_towards(std::clamp(w.camera_x.to_int(), min_x, max_x), target_x, max_x));
    w.camera_y = Fixed::from_int(camera_towards(w.camera_y.to_int(), target_y, max_y));
    if (level.wall != 0) move_wall(w, level, max_x);
}

// A level starts, or starts again, with the camera on the screenful that holds the starting point (0x11F50).
void place_camera(World& w, const Level& level) {
    const auto [min_x, max_x] = camera_span(w, level);
    const int max_y = std::max(0, level.height * kBlockSize - kViewHeight);
    // the original's screenful, with as much more of the level to either side
    const int screenful = level.start_x / kViewWidthClassic * kViewWidthClassic;
    w.camera_x = Fixed::from_int(std::clamp(screenful - w.beyond() / 2, min_x, max_x));
    w.camera_y = Fixed::from_int(std::clamp(level.start_y / kViewHeight * kViewHeight, 0, max_y));
    w.look_down = 0;
    w.wall_x = Fixed::from_int(w.camera_x.to_int() + (w.camera_x <= Fixed{} ? -0x30 : 0x30));
    w.wall_speed = 0;
}

void respawn(World& w, const Level& level) {
    w.x = Fixed::from_int(level.start_x);
    w.y = Fixed::from_int(level.start_y);
    w.vx = Fixed{};
    w.vy = Fixed{};
    // A level starts as if on the ground: with none there he drops a pixel first and falls from that. A wall the
    // body overlaps pushes him out sideways.
    w.on_ground = true;
    w.riding = 0;
    // as wide as the helmet he brings along makes him
    const int32_t worn = level.physics.helmet_half[w.helmet % 10];
    const int half = worn != 0 ? static_cast<int>(worn) : static_cast<int>(level.physics.half_width);
    const int tall = level.physics.height;
    if (wall_at(level, level.start_x - half, level.start_y, tall, 0))
        w.x = Fixed::from_int((floor_block(level.start_x - half) + 1) * kBlockSize + half);
    else if (wall_at(level, level.start_x + half, level.start_y, tall, 0))
        w.x = Fixed::from_int(floor_block(level.start_x + half) * kBlockSize - half - 1);
    w.x = fx_clamp(w.x, Fixed::from_int(half), Fixed::from_int(level.width * kBlockSize - half - 1));  // and so do the edges
    w.crouching = false;
    w.facing_left = false;
    w.action = 0;
    w.anim_phase = 0;
    w.climbing = false;
    w.hovered = false;
    w.charge = 0;
    w.flipped = false;
    w.flipping = 0;
    powers_reset(w);
    place_camera(w, level);
}

}  // namespace

void level_player_died(World& w) { lose_life(w); }

// Blocks on a clock (0xF730): solid for `on` frames, two short steps, gone for `off`, two short steps, and back.
// `placed` gets the cells that came back this frame.
void timed_step(Level& level, std::vector<uint32_t>* placed = nullptr) {
    for (TimedBlocks& t : level.timed) {
        if (--t.timer != 0) continue;
        bool place_them = false, remove_them = false;
        t.timer = 2;
        if (t.state == 0) {
            t.state = 0x8001;
            remove_them = true;
        } else if (t.state == 0x8000 || t.state == 0x8001 || t.state == 0x8004) {
            ++t.state;
        } else if (t.state == 0x8002) {
            t.state = 3;
            t.timer = t.off;
        } else if (t.state < 0x8000) {
            t.state = 0x8004;
        } else {
            t.state = 0;
            t.timer = t.on;
            place_them = true;
        }
        if (!place_them && !remove_them) continue;
        for (const TimedCell& cell : t.cells) {
            level.map[cell.cell] = place_them ? t.block : cell.hidden;
            level.shapes[cell.cell] = place_them ? Shape::kSolid : Shape::kEmpty;
            if (place_them && placed != nullptr) placed->push_back(cell.cell);
        }
    }
}

// A block that comes back around the feet of a player who is falling or standing takes them up onto it, if they were no
// more than this far below its top when the frame began (measured on levels 06 and 5d; how the original does it is not
// known).
constexpr int kLiftDepth = 19;  // from the engine's feet line, one pixel under the original's

void land_on_placed(World& w, const Level& level, const std::vector<uint32_t>& placed, Fixed prev_y) {
    if (w.dead || w.vy < Fixed{}) return;
    const int half = body_of(w, level.physics).half, x = w.x.to_int();
    for (const uint32_t cell : placed) {
        const int left = static_cast<int>(cell % static_cast<uint32_t>(level.width)) * kBlockSize;
        const int top = static_cast<int>(cell / static_cast<uint32_t>(level.width)) * kBlockSize;
        const int depth = prev_y.to_int() - top;
        if (x + half < left || x - half >= left + kBlockSize || depth < 0 || depth > kLiftDepth) continue;
        if (solid_at(level, left, top - 1)) continue;
        w.y = Fixed::from_int(top);
        w.vy = Fixed{};
        w.on_ground = true;
        return;
    }
}

// How far to one side of the first player the second one starts.
constexpr int kPartnerGap = 20;
// Up and down, two further apart than this are no longer both kept by looking half way (across it is half the picture).
constexpr int kApartY = 128;
// Where the one who leads is kept, from the middle of the look: a quarter of the picture across, and up and down this
// far below it (going down) or above it (going up).
constexpr int kLeadDown = 24, kLeadUp = 64;

void join_partner(World& w, const Level& level) {
    Player p;
    const int half = static_cast<int>(level.physics.half_width), x = w.x.to_int();
    p.x = wall_at(level, x - kPartnerGap - half, w.y.to_int(), level.physics.height, 0) ? w.x : w.x - Fixed::from_int(kPartnerGap);
    p.x = fx_clamp(p.x, Fixed::from_int(half), Fixed::from_int(level.width * kBlockSize - half - 1));
    p.y = w.y;
    p.on_ground = w.on_ground;
    p.health = max_health(0, level);
    if (!w.partner)  // the boss heads already there when the second one joins (those made later see the two)
        for (Enemy& e : w.enemies)
            if (level.enemy_kinds[e.kind].style == EnemyStyle::kHead) e.hits = static_cast<uint16_t>(head_hits_for_two(e.hits));
    w.partner = std::move(p);
}

// One left too far behind goes into a bubble to be brought back: no life lost, and the helmet stays.
static void take_along(Player& p, uint16_t& bubble) {
    bubble = kBubbleShort;
    Player inside;
    inside.x = p.x;
    inside.y = p.y;
    inside.facing_left = p.facing_left;
    inside.helmet = p.helmet;
    inside.health = p.health;
    inside.diamonds = p.diamonds;
    p = std::move(inside);
}

constexpr int kBeside = 28;  // where a bubble makes for: this far to a side of the other player, clear of them
static void start_dying(World& w, const Level& level);
static void dying_step(World& w);

// One who has fallen while the other plays on comes back in a bubble, at the price of the helmet but of no life: a life
// is spent only when both are down. First the death, as in a game of one.
static void put_in_bubble(World& w, Player& p, uint16_t& bubble, const Level& level) {
    bubble = kBubbleFrames;
    Player inside;
    inside.x = p.x;
    inside.y = p.y;
    inside.vy = p.vy;
    inside.facing_left = p.facing_left;
    inside.helmet = p.helmet;
    inside.diamonds = p.diamonds;
    p = std::move(inside);
    // the death routines work on the first player: the second takes that place for them
    const bool second = &p != static_cast<Player*>(&w);
    if (second) std::swap(static_cast<Player&>(w), p);
    start_dying(w, level);
    w.health = 0;
    if (second) std::swap(static_cast<Player&>(w), p);
}

// The death of one of two, then the wait, then the bubble, coming in from above the picture.
static void before_bubble(World& w, const Level& level, Input in) {
    constexpr uint16_t kFallMost = 300;  // should the camera follow the body down
    Player& p = *w.partner;
    p.last_input = in.held;
    if (p.dying != kDyingAway) {
        std::swap(static_cast<Player&>(w), p);
        dying_step(w);
        std::swap(static_cast<Player&>(w), p);
        if (!p.gone && ++p.pose_age < kFallMost) return;
        p.gone = false;  // `gone` is what ends the level
        p.dying = kDyingAway;
        p.pose_age = 0;
        return;
    }
    if (++p.pose_age < kBubbleWait) return;
    Player inside;
    const int side = p.x < w.x ? -1 : 1;
    inside.x = fx_clamp(w.x + Fixed::from_int(side * kBeside), Fixed{}, Fixed::from_int(level.width * kBlockSize - 1));
    inside.y = w.camera_y - Fixed::from_int(16);
    inside.facing_left = p.facing_left;
    inside.health = max_health(0, level);
    inside.last_input = in.held;
    inside.diamonds = p.diamonds;
    p = std::move(inside);
}

// A bubble drifts at most so fast, or a little faster than who it follows so as to gain on them, and changes its speed by
// at most so much a frame (16.16).
constexpr int32_t kBubbleTop = 3 << 16, kBubbleGain = 0x10000, kBubbleAccel = 0x1000;
constexpr int kBubbleHigh = kViewHeight / 2 + 16;  // and never lower than this in the picture: its middle half way up

// Whether who is in the bubble could stand where it is.
static bool room_for(const Level& level, const Player& p) {
    const int32_t worn = level.physics.helmet_half[p.helmet % 10];
    const int half = worn != 0 ? static_cast<int>(worn) : static_cast<int>(level.physics.half_width);
    const int x = p.x.to_int(), y = p.y.to_int(), tall = level.physics.height;
    if (x - half < 0 || x + half >= level.width * kBlockSize || y - tall < 0 || y > level.height * kBlockSize) return false;
    return !wall_at(level, x - half, y, tall, 0) && !wall_at(level, x, y, tall, 0) && !wall_at(level, x + half, y, tall, 0);
}

// Whether there is anything to land on below.
static bool ground_below(const Level& level, const Player& p) {
    for (int y = p.y.to_int(); y < level.height * kBlockSize; y += kBlockSize)
        if (level.shape_at(floor_block(p.x.to_int()), floor_block(y)) != Shape::kEmpty) return true;
    return false;
}

// The bubble bursts: who was inside is there, falling.
static void burst(World& w, const Level& level, Input in) {
    Player& p = *w.partner;
    Burst& drops = w.bursts[w.bursts[0].age == 0 ? 0 : 1];
    drops = Burst{p.x, p.y, 1};
    Player out;
    out.x = p.x;
    out.y = p.y;
    out.facing_left = p.facing_left;
    out.helmet = p.helmet;
    out.health = p.health;
    out.diamonds = p.diamonds;
    out.hurt_timer = level.invulnerable_ticks;
    out.prev_jump = true;  // the press that burst it is not a jump
    out.last_input = in.held;
    p = std::move(out);
    w.bubble[1] = 0;
    w.partner_cues.push_back(0x56);
}

// The bubble floats after the other player, gathering speed and slowing as it arrives. A button bursts it, and it bursts
// by itself once it has waited and is beside them.
static void carry(World& w, const Level& level, Input in) {
    Player& p = *w.partner;  // inside: its speed is the bubble's, pose_age counts its frames
    if (p.dying != 0) return before_bubble(w, level, in);
    if (p.pose_age < 0xFFFF) ++p.pose_age;
    const bool pressed = (in.held & ~p.last_input & (kBtnJump | kBtnAction | kBtnSpecial)) != 0;
    p.last_input = in.held;
    const int side = p.x < w.x ? -1 : 1;
    const Fixed to_x = w.x + Fixed::from_int(side * kBeside);
    const Fixed to_y = std::min(w.y - Fixed::from_int(16), w.camera_y + Fixed::from_int(kBubbleHigh));
    // the speed wanted is the other's own plus a share of the way still to go
    const auto ease = [](Fixed& speed, Fixed theirs, Fixed away) {
        const int32_t top = std::max(kBubbleTop, std::abs(theirs.raw) + kBubbleGain);
        const int32_t wanted = std::clamp(theirs.raw + away.raw / 24, -top, top);
        speed.raw += std::clamp(wanted - speed.raw, -kBubbleAccel, kBubbleAccel);
    };
    ease(p.vx, w.vx, to_x - p.x);
    ease(p.vy, w.vy, to_y - p.y);
    p.x += p.vx;
    p.y += p.vy;
    uint16_t& left = w.bubble[1];
    if (left == kBubbleStays) return;
    if (left > 1) --left;
    if (pressed && p.pose_age >= kBubbleHold && room_for(level, p)) {
        burst(w, level, in);
        return;
    }
    const int dx = std::abs(p.x.to_int() - w.x.to_int()), dy = std::abs(p.y.to_int() - to_y.to_int());
    if (left > 1 || dx > kBeside + 16 || dy > 20) return;  // beside them, and up where it should be
    if (dx >= 16 && room_for(level, p) && ground_below(level, p)) {
        burst(w, level, in);
    } else if (p.pose_age > 600) {  // no room to either side: where the other stands
        p.x = w.x;
        p.y = w.y;
        burst(w, level, in);
    }
}

// What becomes of two once their frame is done. With the time gone, or nobody left in play, the first one's death goes
// on as in a game of one.
// Who of two far apart led the camera on the last frame: 1 the one further right or down, -1 the other, 0 neither. It
// is read back from where the camera meant to look, so nothing more is kept (or saved).
static int led(const World& w, size_t axis, int mid) {
    if (w.look[axis] < 0) return 0;
    const int off = w.look[axis] - w.glide[axis] - mid;
    return off > 8 ? 1 : off < -8 ? -1 : 0;
}

static void after_both(World& w, const Level& level, Input second) {
    if (w.bubble[1] != 0) {
        if (!w.dead) carry(w, level, second);
        return;
    }
    Player& other = *w.partner;
    if (other.hurt_timer != 0) --other.hurt_timer;  // the enemies' step only counts down the first one's
    const bool other_fell = other.dead || other.y.to_int() > level.height * kBlockSize;
    if (w.time_left == 0) return;
    if (other_fell && !w.dead) {
        put_in_bubble(w, other, w.bubble[1], level);
    } else if (w.dead && !other_fell) {
        put_in_bubble(w, w, w.bubble[0], level);
    } else if (!w.dead) {
        const int dx = other.x.to_int() - w.x.to_int(), dy = other.y.to_int() - w.y.to_int();
        if (std::abs(dx) <= w.view_width / 2 && std::abs(dy) <= kApartY) return;
        // One who has dropped out of the picture goes into a bubble, unless it is the camera that has yet to reach
        // them: on an axis where they lead, they are waited for.
        const auto left_behind = [&](const Player& p, const Player& mate) {
            const int across = p.x.to_int() - w.camera_x.to_int(), down = p.y.to_int() - w.camera_y.to_int();
            const int side_x = p.x > mate.x ? 1 : -1, side_y = p.y > mate.y ? 1 : -1;
            const bool off_x = across < -8 || across > w.view_width + 8, off_y = down < 0 || down > kViewHeight + 32;
            return (off_x && led(w, 0, (p.x.to_int() + mate.x.to_int()) / 2) != side_x) ||
                   (off_y && led(w, 1, (p.y.to_int() + mate.y.to_int()) / 2) != side_y);
        };
        const bool first_behind = left_behind(w, other), second_behind = left_behind(other, w);
        if (!first_behind && !second_behind) return;
        // of two, the one going slower
        const auto speed = [](const Player& p) { return std::abs(p.vx.raw) + std::abs(p.vy.raw); };
        if (first_behind && (!second_behind || speed(other) > speed(w)))
            take_along(w, w.bubble[0]);
        else
            take_along(other, w.bubble[1]);
    }
}

// The picture grows or shrinks by as much on either side.
void set_view_width(World& w, const Level& level, int width) {
    if (width == w.view_width) return;
    const Fixed aside = Fixed::from_int((width - w.view_width) / 2);
    w.view_width = width;
    const auto [min_x, max_x] = camera_span(w, level);
    w.camera_x = Fixed::from_int(std::clamp((w.camera_x - aside).to_int(), min_x, max_x));
    if (level.wall != 0) w.wall_x = w.wall_x - aside;
}

void level_world_init(World& w, const Level& level) {
    const uint8_t helmet = w.helmet;  // the helmet and the diamonds stay when a level starts
    const int diamonds = w.diamonds, lives = w.lives, continues = w.continues;
    const uint32_t time_left = w.time_left;
    const uint32_t score = w.score;
    const uint16_t place = w.place;
    const int view_width = w.view_width;
    uint16_t found = w.helmets_found;
    if (helmet != 0) found |= static_cast<uint16_t>(1u << helmet % 10);
    std::vector<uint32_t> emptied = std::move(w.emptied);
    const std::optional<Player> partner = std::move(w.partner);
    const bool fell = w.dead;  // a death takes both helmets
    // Hit points are written by a new game, a death, a hit and a new helmet, never by a level starting.
    const int health = w.dead ? 0 : w.health;
    const uint8_t health_bonus = fell ? 0 : w.health_bonus, mask_bonus = fell ? 0 : w.mask_bonus;
    w = World{};
    w.helmets_found = found;
    w.health_bonus = health_bonus;
    w.mask_bonus = mask_bonus;
    w.place = place;
    w.view_width = view_width;
    w.emptied = std::move(emptied);
    w.helmet = helmet;
    w.diamonds = diamonds;
    w.lives = lives;
    w.score = score;
    w.continues = continues;
    w.time_left = time_left;
    respawn(w, level);
    enemies_init(w, level);
    if (health > 0) w.health = health;
    if (partner) {  // the second player keeps their helmet and hit points too
        join_partner(w, level);
        w.partner->helmet = fell ? 0 : partner->helmet;
        w.partner->diamonds = partner->diamonds;
        w.partner->health_bonus = fell || partner->dead ? 0 : partner->health_bonus;
        w.partner->mask_bonus = fell || partner->dead ? 0 : partner->mask_bonus;
        if (!fell && !partner->dead && partner->health > 0) w.partner->health = partner->health;
        else w.partner->health = max_health(*w.partner, level);
    }
}

// Struck down: the speed he is thrown off with, up and always to the right.
static void throw_off(World& w) {
    w.vx = Fixed::from_raw(0x8000);
    w.vy = Fixed::from_int(-4);
}

// The death routine (0xB79C) on its first frame: the pose, and the speed it sets off with. Past the bottom of the level
// the player keeps the speed of the fall and only gravity changes. Struck down with a helmet on, he first stands while
// it comes off (0xB7EA), and only then is thrown.
static void start_dying(World& w, const Level& level) {
    w.dying = w.y.to_int() > level.height * kBlockSize ? 2 : 1;
    w.change_age = w.change_length;
    w.hurt_timer = 0;
    w.riding = 0;
    w.on_ground = false;
    w.exit_timer = 0;
    if (w.dying == 1 && w.helmet != 0) {
        set_helmet(w, level, 0);
        w.health = 0;
        w.vx = w.vy = Fixed{};
        if (w.change_age >= w.change_length) throw_off(w);  // nothing to show
    } else if (w.dying == 1) {
        throw_off(w);
    } else {
        w.vx = Fixed{};
    }
    w.cues.push_back(0x60);
}

// One frame of it. The camera stays where it was, and the player is gone once far enough below the picture.
static void dying_step(World& w) {
    constexpr int kGoneBelow = 384;  // of the picture's top (measured on the running game)
    if (w.dying == 1 && w.change_age < w.change_length) {  // the helmet is still coming off
        if (++w.change_age >= w.change_length) throw_off(w);
        return;
    }
    if (w.y.to_int() - 1 - w.camera_y.to_int() >= kGoneBelow) {
        w.gone = true;
        return;
    }
    if (w.dying == 1) {
        w.vy += Fixed::from_raw(0x3000);
        w.x += w.vx;
        w.y += w.vy;
    } else {
        w.y += w.vy;
        w.vy += Fixed::from_raw(0x4000);
    }
}

// What goes on around a dying player: the blocks' clocks and the level's own. The enemies and their shots stand still
// from the moment of death: the death loop (0xB806) does not run the objects.
static void step_around_the_dead(World& w, Level& level) {
    if (w.dying == 0)
        start_dying(w, level);
    else if (!w.gone)
        dying_step(w);
    // Two things are heard later on. Out of time, the alarm sounds again each second (0xBED2); and a helmet worn by
    // one who fell out of the level is still taken off as he falls, unseen.
    if (w.dying != 0 && w.change_age >= w.change_length) {
        w.exit_timer = static_cast<uint8_t>(w.exit_timer % 240 + 1);
        if (w.time_left == 0 && w.exit_timer % 60 == 0) w.cues.push_back(0x51);
        if (w.dying == 2 && w.helmet != 0 && w.exit_timer == level.change[w.helmet % 10].size()) w.cues.push_back(0x68);
    }
    w.motor = false;
    w.loops = 0;
    w.drilled.clear();
    items_step(w, level, w.x, w.y);
    timed_step(level);
    shards_step(w, level);
    shows_step(w, level);
    crumbling_step(level);
    slides_step(w, level);
    spikers_step(w, level);
    traps_step(w, level);
    weather_step(w, level);
    if (w.time_left > 0 && !w.hacks.time) --w.time_left;  // the clock runs on
    w.rng.next();
    ++w.frame;
}

// What one player's frame carries from one part of it to the next.
struct Turn {
    bool was_on_ground = false, was_stalled = false, donned = false, changing = false;
    int8_t was_against = 0;
    uint8_t due = 0;  // a helmet touched on the last frame
    Fixed prev_x{}, prev_y{};
    Fixed start_x{}, start_y{};  // before anything moved them, a platform included
};

// The hack of the solid players. One of two as the rules below see them: where they are, where they were before this
// frame's movement, and their size.
struct Solid {
    Player& p;
    Fixed from_x, from_y;
    Body body;
    int x() const { return p.x.to_int(); }
    int feet() const { return p.y.to_int(); }  // the line under the body
};

static bool overlap(int ax, int afeet, const Body& a, int bx, int bfeet, const Body& b) {
    return std::abs(ax - bx) <= a.half + b.half && afeet - a.height < bfeet && bfeet - b.height < afeet;
}

// Moves one of them a pixel to the side (-1 or 1), unless a wall or the edge of the level is there.
static bool shove(const Level& level, Solid& s, int side) {
    const int next = s.x() + side, edge = next + side * s.body.half;
    const int skip = s.p.on_ground && !s.p.on_mate ? std::min({step_up(level.physics), s.body.height - 1, kBlockSize - 1}) : 0;
    if (edge < 0 || edge >= level.width * kBlockSize || wall_at(level, edge, s.feet(), s.body.height, skip)) return false;
    s.p.x += Fixed::from_int(side);
    return true;
}

static void get_off(Solid& s) {
    s.p.on_mate = false;
    s.p.on_ground = false;
}

// Carries the one who stands on the other's head; false once they are no longer there.
static bool carry_mate(const Level& level, Solid& top, Solid& under) {
    if (!top.p.on_ground) return false;  // they have jumped
    const int moved = under.x() - under.from_x.to_int();
    for (int i = 0; i < std::abs(moved); ++i)
        if (!shove(level, top, moved < 0 ? -1 : 1)) break;
    if (std::abs(top.x() - under.x()) > top.body.half + under.body.half) return false;
    const int feet = under.feet() - under.body.height;
    const int head = feet - top.body.height;
    if (head < 0 || solid_at(level, top.x() - top.body.half, head) || solid_at(level, top.x() + top.body.half, head)) {
        // no room above: the one below is stopped where they were
        under.p.y = under.from_y;
        under.p.vy = Fixed{};
        return true;
    }
    top.p.y = Fixed::from_int(feet);
    top.p.vy = Fixed{};
    return true;
}

static void meet_mates(const Level& level, Solid& a, Solid& b) {
    for (auto [top, under] : {std::pair<Solid*, Solid*>{&a, &b}, std::pair<Solid*, Solid*>{&b, &a}}) {
        if (!top->p.on_mate) continue;
        if (!carry_mate(level, *top, *under)) get_off(*top);
        return;
    }
    if (!overlap(a.x(), a.feet(), a.body, b.x(), b.feet(), b.body)) return;
    // Those who were in each other already (they start on one spot, and come out of bubbles anywhere) walk apart freely.
    if (overlap(a.from_x.to_int(), a.from_y.to_int(), a.body, b.from_x.to_int(), b.from_y.to_int(), b.body)) return;
    // One who was over the other's head comes down on it.
    for (auto [top, under] : {std::pair<Solid*, Solid*>{&a, &b}, std::pair<Solid*, Solid*>{&b, &a}}) {
        if (top->from_y.to_int() > under->from_y.to_int() - under->body.height || top->p.vy < under->p.vy) continue;
        top->p.y = Fixed::from_int(under->feet() - under->body.height);
        top->p.vy = Fixed{};
        top->p.on_ground = true;
        top->p.on_mate = true;
        return;
    }
    // Else they are side by side: pushed apart a pixel each in turn, so that one walking into the other takes them along
    // at half the pace, and two walking into each other stay where they are.
    const int side = a.from_x <= b.from_x ? 1 : -1;  // from a towards b
    for (int i = 0; i < 64 && overlap(a.x(), a.feet(), a.body, b.x(), b.feet(), b.body); ++i) {
        Solid& first = i % 2 == 0 ? b : a;
        Solid& second = i % 2 == 0 ? a : b;
        if (!shove(level, first, &first == &b ? side : -side) && !shove(level, second, &second == &b ? side : -side)) break;
    }
}

// Where the camera looks on one axis with two in play: half way between them while they are close. Further apart it is
// led by the one of them going away from the other the faster, whichever way that is, and stays with them until the
// other is clearly faster. `low` is the one further left or up; `low_away` and `high_away` are the pixels (16.16) each
// has moved away from the other in this frame.
static int between(const World& w, size_t axis, int low, int high, int32_t low_away, int32_t high_away, int close,
                   int low_off, int high_off) {
    constexpr int32_t kClearly = 0x8000;
    const int mid = (low + high) / 2;
    if (high - low <= close) return mid;
    low_away = std::max(low_away, 0);
    high_away = std::max(high_away, 0);
    int side = led(w, axis, mid);
    if (high_away > low_away + kClearly)
        side = 1;
    else if (low_away > high_away + kClearly)
        side = -1;
    else if (side == 0 && high_away != low_away)
        side = high_away > low_away ? 1 : -1;
    if (side > 0) return std::max(mid, high - high_off);
    if (side < 0) return std::min(mid, low + low_off);
    return mid;
}

// The two axes of it. One with nothing at all below them is falling out of the level, and does not lead it downwards.
static std::pair<int, int> look_between(const World& w, const Level& level, std::pair<Fixed, Fixed> first_was,
                                        std::pair<Fixed, Fixed> second_was) {
    const Player &a = w, &b = *w.partner;
    const int32_t ax = (a.x - first_was.first).raw, ay = (a.y - first_was.second).raw;
    const int32_t bx = (b.x - second_was.first).raw, by = (b.y - second_was.second).raw;

    const bool a_left = a.x < b.x;
    const int quarter = w.view_width / 4;
    const int x = between(w, 0, (a_left ? a : b).x.to_int(), (a_left ? b : a).x.to_int(), -(a_left ? ax : bx),
                          a_left ? bx : ax, w.view_width / 2, quarter, quarter);

    const bool a_up = a.y < b.y;
    const Player &up = a_up ? a : b, &down = a_up ? b : a;
    const bool lost = !ground_below(level, down) && ground_below(level, up);
    int y = between(w, 1, up.y.to_int(), down.y.to_int(), -(a_up ? ay : by), lost ? 0 : a_up ? by : ay, kApartY, kLeadUp,
                    kLeadDown);
    if (lost && down.y.to_int() - up.y.to_int() > kApartY) y = up.y.to_int() + kLeadUp;
    return {x, y};
}

// Where to look on an axis, given where the camera should: when that jumps (one going into a bubble or coming out, the
// one followed changing) the difference is made up bit by bit.
static int glide_to(World& w, int axis, int wanted) {
    int& last = w.look[static_cast<size_t>(axis)];
    int& short_of = w.glide[static_cast<size_t>(axis)];
    if (last >= 0 && std::abs(wanted - (last - short_of)) > 8) short_of = last - wanted;
    if (short_of != 0) {
        const int step = std::max(1, std::abs(short_of) / 32);
        short_of -= short_of > 0 ? step : -step;
    }
    return last = std::max(0, wanted + short_of);
}

void level_world_step(World& w, Input in, Level& level) { level_world_step(w, in, Input{}, level); }

// Where the secret way comes out: level 1F, at the foot of the block 2 across and 73 down.
static void take_warp(World& w) {
    w.finished = true;
    w.to_level = 0x1F;
    w.to_point = true;
    w.to_x = 0x20;
    w.to_y = 0x490;
    w.score = 1000001;
    w.helmet = 0;
    if (w.partner) w.partner->helmet = 0;
}

static void step_frame(World& w, Input first, Input second, Level& level) {
    // The body is as wide as the helmet makes it.
    const auto wear = [&]() {
        if (const int32_t half = level.physics.helmet_half[w.helmet % 10]; half != 0) level.physics.half_width = half;
    };
    wear();
    const std::vector<uint32_t> boxes = step_bumps(level);
    step_chips(w, level);
    w.events = 0;
    w.felt = {};
    w.taken = {};
    for (const uint32_t cell : boxes) open_box(w, level, cell);
    w.cues.clear();
    w.partner_cues.clear();
    w.loops = 0;  // what still makes a sound says so again each step: a dead or distant creature does not
    if (w.dead) {
        step_around_the_dead(w, level);
        return;
    }
    if (w.warp != 0 && --w.warp <= kWarpClear) {  // nothing moves any more
        if (w.warp == kWarpClear) {
            w.enemies.clear();
            w.shots.clear();
            w.chips.clear();
        }
        if (w.warp == 0) take_warp(w);
        return;
    }
    const bool together = w.partner.has_value();
    Turn turns[2];
    Input inputs[2] = {first, second};
    // A part of the frame that is each player's own: for the first, then for the second, who takes the first one's place
    // while it is run.
    std::array<uint32_t, 2> raised{};  // the events each one's own parts of the frame have set
    const auto noted = [&](size_t who, auto&& part) {
        const uint32_t before = w.events;
        w.events = 0;
        std::vector<uint32_t> bouncing;  // the boxes struck before this part, on this frame
        const auto struck_now = [](const Bump& b) { return b.kind == Bump::Kind::kBox && b.age == 0; };
        if (together)
            for (const Bump& b : level.bumps)
                if (struck_now(b)) bouncing.push_back(b.cell);
        const size_t cued = w.cues.size();
        part(inputs[who], turns[who], who == 0);
        if (who == 1) hand_over_cues(w, cued);
        raised[who] |= w.events;
        w.events |= before;
        if (!together) return;
        const bool second = (who == 1) != w.swapped;
        for (const Bump& b : level.bumps) {
            if (!struck_now(b) || std::find(bouncing.begin(), bouncing.end(), b.cell) != bouncing.end()) continue;
            w.second_boxes.erase(std::remove(w.second_boxes.begin(), w.second_boxes.end(), b.cell), w.second_boxes.end());
            if (second) w.second_boxes.push_back(b.cell);
        }
    };
    const auto each = [&](auto&& part) {
        noted(0, part);
        if (!together || w.bubble[1] != 0) return;  // nothing happens to one in a bubble
        const auto half = level.physics.half_width;
        std::swap(static_cast<Player&>(w), *w.partner);
        wear();
        noted(1, part);
        std::swap(static_cast<Player&>(w), *w.partner);
        level.physics.half_width = half;
    };
    each([&](Input& in, Turn& t, bool leading) {
        apply_contacts(w, level);
        if (leading) platforms_step(w, level);
        t.was_on_ground = w.on_ground;
        t.was_against = w.against_wall;
        t.start_x = w.x;
        t.start_y = w.y;
        const bool riding = ride(w, level) || w.on_mate;
        const Fixed prev_x = t.prev_x = w.x, prev_y = t.prev_y = w.y;
        t.was_stalled = w.stalled;
        // A helmet touched on the last frame goes on now: on the ground before his step, which is then not taken, in the
        // air after it (measured in the demos and long games).
        const uint8_t due = t.due = w.picked;
        w.picked = 0;
        const bool donned = t.donned = due != 0 && w.on_ground;
        if (donned) set_helmet(w, level, due);
        const bool changing = t.changing = w.change_age < w.change_length;
        // The original reads no controller while a helmet goes on: the first frame after it still acts on what was held
        // when it began.
        if (!changing) {
            if (w.stale_input) in.held = w.last_input;
            w.stale_input = false;
            w.last_input = in.held;
        }
        if (changing) {
            ++w.change_age;
            w.vx = Fixed{};
            w.vy = Fixed{};
            w.stale_input = w.change_age >= w.change_length;
        } else if (w.hoisting != 0) {
            --w.hoisting;
        } else if (w.climbing) {
            climb(w, in, level);
        } else if (w.on_ground && !riding && !w.flipped && floor_under(w, level) == kNoSurface &&
                   !(in.pressed(kBtnJump) && !w.prev_jump && !w.crouching)) {  // a jump pressed now still takes off
            leave_ground(w);
        } else if (!try_grab(w, in, level)) {
            w.changing_stance = false;
            w.kicked_off = false;
            control(w, in, level);
            const bool grounded = w.on_ground;
            const bool from_flat = grounded && level.has_slopes && !w.flipped && uphill(w, level) == 0;
            if (grounded && !w.changing_stance) move_horizontally(w, level);
            const bool thrusting = w.helmet == 3 && !w.on_ground && w.vy >= Fixed{} && in.pressed(kBtnSpecial) && w.pose == 0;
            w.thrust = static_cast<uint8_t>(thrusting ? std::min(w.thrust + 0x10, 0x7F) : 0);
            if (w.thrust == 0x10) w.cues.push_back(0x13);  // the sword turns down (0xB39E)
            bool caught = false;
            const bool rising = w.vy < Fixed{};
            if (w.kicked_off) {
                // the speeds are set; they take effect from the next frame
            } else if (w.flipped)
                move_on_ceiling(w, level);
            else
                caught = move_vertically(w, in, level);
            if (w.wants_ledge && !w.on_ground && !caught) climb_ledge(w, level);
            w.wants_ledge = false;
            if (!grounded && !caught && enter_gap(w, in, level, prev_y.to_int())) w.nudge = 0;
            // A head bump next to a wall: its end is judged from where the bump leaves the player, on the same frame.
            const int held = static_cast<int>(in.pressed(kBtnRight)) - static_cast<int>(in.pressed(kBtnLeft));
            if (!grounded && !caught && rising && w.vy == Fixed{} && w.against_wall != 0 && held == w.against_wall && !w.on_ground &&
                !wall_at(level, w.x.to_int() + held * (body_of(w, level.physics).half + 1), w.y.to_int(),
                         body_of(w, level.physics).height, 0)) {
                w.nudge = w.against_wall;
                w.against_wall = 0;
            }
            if (!caught) w.x += Fixed::from_int(w.nudge);  // unless a slope has just thrown him back
            w.nudge = 0;
            // The frame that walks from flat ground onto a slope leaves y alone (state 2 becomes 6).
            if (from_flat && w.on_ground && uphill(w, level) != 0) w.y = prev_y;
            // In the air vertical comes first, as in the original: the frame that lands does not move sideways.
            if (!grounded && !w.on_ground && !caught && !w.kicked_off) move_horizontally(w, level);
        }
        if (w.riding != 0 && !w.on_ground) {  // jumping off keeps its speed
            w.vx += deck_of(level, w.riding).vx;
            w.riding = 0;
        }
        if (!w.dead) meet_platforms(w, level);
        if (w.y.to_int() > level.height * kBlockSize) w.dead = true;  // out of the bottom of the level (0x9142)
    });
    if (together) {
        Player& other = *w.partner;
        const bool solid = w.hacks.solid && w.bubble[0] == 0 && w.bubble[1] == 0 && !w.dead && !other.dead && !w.climbing &&
                           !other.climbing && w.hoisting == 0 && other.hoisting == 0;
        if (solid) {
            const auto size = [&](const Player& p) {
                const Physics& ph = level.physics;
                if (p.crouching) return Body{ph.crouch_half_width, ph.crouch_height};
                const int32_t half = ph.helmet_half[p.helmet % 10];
                return Body{half != 0 ? half : ph.half_width, standing_height(ph, p.helmet)};
            };
            Solid a{w, turns[0].start_x, turns[0].start_y, size(w)};
            Solid b{other, turns[1].start_x, turns[1].start_y, size(other)};
            meet_mates(level, a, b);
        } else {  // nothing holds anyone up any more
            for (Player* p : {static_cast<Player*>(&w), &other})
                if (p->on_mate) {
                    p->on_mate = false;
                    p->on_ground = false;
                }
        }
    }
    // The camera looks between the two who play; with one in play, at them.
    if (together) {
        const Fixed x = w.x, y = w.y;
        std::pair<int, int> look{x.to_int(), y.to_int()};
        if (w.bubble[1] == 0)
            look = look_between(w, level, {turns[0].prev_x, turns[0].prev_y}, {turns[1].prev_x, turns[1].prev_y});
        w.x = Fixed::from_int(glide_to(w, 0, look.first));
        w.y = Fixed::from_int(glide_to(w, 1, look.second));
        follow_camera(w, level, false);
        w.x = x;
        w.y = y;
    } else {
        follow_camera(w, level, inputs[0].pressed(kBtnDown));  // enemies are created and removed by what the camera sees
    }
    if (!turns[0].changing && !turns[1].changing) {  // they wait while a helmet goes on
        const std::pair<Fixed, Fixed> from{turns[1].prev_x, turns[1].prev_y};
        enemies_step(w, level, turns[0].prev_x, turns[0].prev_y, together && w.bubble[1] == 0 ? &from : nullptr);
    }
    for (const World::Drilled& drilled : w.drilled) {
        const uint32_t cell = drilled.cell;
        const int bx = static_cast<int>(cell % static_cast<uint32_t>(level.width));
        const int by = static_cast<int>(cell / static_cast<uint32_t>(level.width));
        const Block kind = block_kind(level, bx, by);
        // Rock and prize boxes are broken, a box giving nothing; ice fires its shards (0x3BEC8).
        if (kind == Block::kBreakable || kind == Block::kPrize || kind == Block::kIce)
            burst(w, level, *level.trigger_at(bx, by), drilled.right ? 1 : 3);
    }
    w.drilled.clear();
    each([&](Input& in, Turn& t, bool) {
        if (t.was_stalled) w.stalled = false;
        if (w.against_wall != 0 && !w.on_ground) {
            const int held = static_cast<int>(in.pressed(kBtnRight)) - static_cast<int>(in.pressed(kBtnLeft));
            const int beside = w.x.to_int() + w.against_wall * (body_of(w, level.physics).half + 1);
            if (held == -w.against_wall || (held == 0 && !wall_at(level, beside, w.y.to_int(), body_of(w, level.physics).height, 0)))
                w.against_wall = 0;
        }
        // Helmet 9 is heard as it catches a wall, each time (0xA9F6).
        if (w.helmet == 9 && !w.on_ground && w.against_wall != 0 && t.was_against == 0) w.cues.push_back(0x22);
        // Helmet 6 lands with a thud (0xA96E).
        if (w.helmet == 6 && w.on_ground && !t.was_on_ground) w.cues.push_back(0x4C);
        if (w.on_ground) {
            w.hovered = false;
            w.against_wall = 0;
        }
        if (!t.changing) powers_step(w, in, level);
        const bool donned_late = t.due != 0 && !t.donned;
        if (donned_late) set_helmet(w, level, t.due);
    });
    const std::pair<Fixed, Fixed> from{turns[1].prev_x, turns[1].prev_y};
    items_step(w, level, turns[0].prev_x, turns[0].prev_y, together && w.bubble[1] == 0 ? &from : nullptr);
    each([&](Input&, Turn& t, bool) {
        const bool donned = t.donned, donned_late = t.due != 0 && !t.donned;
        const Fixed prev_x = t.prev_x;
        // A helmet just taken off by a blow on the ground stops him before that frame's step, as the original does.
        if (donned || donned_late || (w.change_age == 0 && w.change_length != 0)) {
            if (!donned && !donned_late && w.on_ground && w.vx != Fixed{}) w.x = prev_x;
            // A wider helmet put on beside a wall pushes him clear of it at once.
            Body body = body_of(w, level.physics);
            if (const int32_t half = level.physics.helmet_half[w.helmet % 10]; half != 0) body.half = half;  // the new one's
            const int x = w.x.to_int(), feet = w.y.to_int();
            if (wall_at(level, x - body.half, feet, body.height, 0))
                place(w, (floor_block(x - body.half) + 1) * kBlockSize + body.half);
            else if (wall_at(level, x + body.half, feet, body.height, 0))
                place(w, floor_block(x + body.half) * kBlockSize - body.half - 1);
        }
    });
    std::vector<uint32_t> placed;
    timed_step(level, &placed);
    each([&](Input&, Turn& t, bool) {
        land_on_placed(w, level, placed, t.prev_y);
        // Nothing is set off by a player a helmet is going on (measured: a crumbling block beside him starts when it is on).
        if (!w.dead && w.change_age >= w.change_length) touch_blocks(w, level);
    });
    shards_step(w, level);
    shows_step(w, level);
    crumbling_step(level);
    slides_step(w, level);
    each([&](Input&, Turn&, bool) { check_hurting(w, level); });
    spikers_step(w, level);
    traps_step(w, level);
    weather_step(w, level);
    each([&](Input&, Turn&, bool) {  // either of two reaching the way out takes both
        if (!w.finished) check_goal(w, level);
        if (!w.finished) check_exit(w, level);
    });
    each([&](Input&, Turn&, bool) {
        // The wall kills whoever it reaches (0x5E02).
        if (level.wall != 0 && !w.dead) {
            const int half = body_of(w, level.physics).half, x = w.x.to_int();
            const bool caught = level.wall == 1 ? w.wall_x.to_int() + kWallSize >= x - half
                                                : w.wall_x.to_int() + kWallFar + w.beyond() <= x + half;
            if (caught) {
                w.dead = true;
            }
        }
    });
    const bool changing = turns[0].changing;
    if (!changing) ++w.play_ticks;
    if (!changing && !w.hacks.time && w.time_left > 0 && --w.time_left == 0) {  // 0xBED2
        w.dead = true;
        w.cues.push_back(0x51);
    }
    each([&](Input& in, Turn&, bool) {
        if (!w.climbing) animate(w, in, level);
        move_parts(w, level, in);
    });
    // Each feels what they did and took, and both what the level does; what hurts outside their own parts of the frame
    // is so far only the first one's.
    constexpr uint32_t kDamage = kEventHurt | kEventTrapColumn | kEventTrapBall;
    const uint32_t levels = w.events & ~(raised[0] | raised[1] | w.taken[0] | w.taken[1]);
    w.felt = {raised[0] | w.taken[0] | levels,
              together && w.bubble[1] == 0 ? raised[1] | w.taken[1] | (levels & ~kDamage) : 0};
    if (together) after_both(w, level, inputs[1]);
    if (w.dead) start_dying(w, level);
    w.rng.next();
    ++w.frame;
}

// Hack: both counters of diamonds are full before a step and after it, whatever was spent in between.
static void fill_diamonds(World& w) {
    if (!w.hacks.diamonds) return;
    w.diamonds = kMostDiamonds;
    if (w.partner) w.partner->diamonds = kMostDiamonds;
}

void level_world_step(World& w, Input first, Input second, Level& level) {
    fill_diamonds(w);
    for (Burst& drops : w.bursts)
        if (drops.age != 0 && ++drops.age > kBurstFrames) drops.age = 0;
    // While the first of two is in a bubble the second stands in as the player the rules are run for.
    const bool stand_in = w.partner && w.bubble[0] != 0 && w.bubble[1] == 0 && !w.dead;
    if (!stand_in) {
        step_frame(w, first, second, level);
        fill_diamonds(w);
        return;
    }
    const auto change = [&]() {
        std::swap(static_cast<Player&>(w), *w.partner);
        std::swap(w.bubble[0], w.bubble[1]);
        std::swap(w.felt[0], w.felt[1]);
        w.swapped = !w.swapped;
    };
    change();
    step_frame(w, second, first, level);
    change();
    std::swap(w.cues, w.partner_cues);  // it was the second who was run as the first
    if (w.partner->dead) {  // the last one in play has fallen: the death is shown where they are, as the first's
        const int diamonds = w.diamonds;  // the first one's counter stays the first one's
        static_cast<Player&>(w) = *w.partner;
        w.diamonds = diamonds;
        w.bubble[0] = 0;
        w.second_fell = true;
    }
    fill_diamonds(w);
}

}  // namespace ws

#include "sim/level_sim.hpp"

#include <algorithm>

#include "sim/movement.hpp"

namespace ws {

namespace {

constexpr int kViewWidth = 320;
constexpr int kViewHeight = 224;
// How far the feet follow a surface in one frame. On a 45-degree slope the leading edge is up to
// half a width plus one frame of walking (7 + 3 px) above the feet, so this must exceed that.
constexpr int kStepUp = 12;
constexpr int kNoSurface = -1;

int floor_block(int px) { return px >= 0 ? px / kBlockSize : -((-px + kBlockSize - 1) / kBlockSize); }

// Topmost walkable surface in column x with from <= surface <= to, or kNoSurface.
int surface_in(const Level& level, int x, int from, int to) {
    const int bx = floor_block(x);
    const int in_block = x - bx * kBlockSize;
    for (int by = floor_block(from); by <= floor_block(to); ++by) {
        int top = by * kBlockSize;
        switch (level.shape_at(bx, by)) {
            case Shape::kSolid: break;
            case Shape::kSlopeUpRight: top += kBlockSize - 1 - in_block; break;
            case Shape::kSlopeUpLeft: top += in_block; break;
            default: continue;
        }
        if (top >= from && top <= to) return top;
    }
    return kNoSurface;
}

bool solid_at(const Level& level, int x, int y) {
    return level.shape_at(floor_block(x), floor_block(y)) == Shape::kSolid;
}

// Is there a wall in the column x between the head and (feet - skip)?
bool wall_at(const Level& level, int x, int feet, int skip) {
    const int top = feet - kPlayerHeight + 1;
    const int bottom = feet - 1 - skip;
    for (int y = top; y < bottom; y += kBlockSize)
        if (solid_at(level, x, y)) return true;
    return solid_at(level, x, bottom);
}

void move_horizontally(World& w, const Level& level) {
    const Fixed next = w.x + w.vx;
    const int dir = w.vx > Fixed{} ? 1 : -1;
    const int edge = next.to_int() + dir * kPlayerHalfWidth;
    // While grounded the lowest pixels are ignored so that the top of a slope is not a wall.
    if (w.vx != Fixed{} && wall_at(level, edge, w.y.to_int(), w.on_ground ? kStepUp : 0)) {
        const int bx = floor_block(edge);
        const int stop = dir > 0 ? bx * kBlockSize - kPlayerHalfWidth - 1
                                 : (bx + 1) * kBlockSize + kPlayerHalfWidth;
        w.x = Fixed::from_int(stop);
        w.vx = Fixed{};
    } else {
        w.x = next;
    }
    w.x = fx_clamp(w.x, Fixed::from_int(kPlayerHalfWidth),
                   Fixed::from_int(level.width * kBlockSize - kPlayerHalfWidth - 1));
}

void move_vertically(World& w, const Level& level) {
    const int x = w.x.to_int();
    const int before = w.y.to_int();
    if (w.on_ground) {
        const int top = surface_in(level, x, before - kStepUp, before + kStepUp);
        if (top == kNoSurface) {
            w.on_ground = false;
        } else {
            w.y = Fixed::from_int(top);
        }
        return;
    }
    w.y += w.vy;
    const int after = w.y.to_int();
    if (w.vy < Fixed{}) {
        const int head = after - kPlayerHeight;
        const int reach = kPlayerHalfWidth - 1;
        if (solid_at(level, x - reach, head) || solid_at(level, x, head) || solid_at(level, x + reach, head)) {
            w.y = Fixed::from_int((floor_block(head) + 1) * kBlockSize + kPlayerHeight);
            w.vy = Fixed{};
        }
        return;
    }
    // A few pixels of tolerance above the old position catch a rising slope entered sideways.
    const int top = surface_in(level, x, before - 4, after);
    if (top != kNoSurface) {
        w.y = Fixed::from_int(top);
        w.vy = Fixed{};
        w.on_ground = true;
    }
}

void follow_camera(World& w, const Level& level) {
    const int max_x = std::max(0, level.width * kBlockSize - kViewWidth);
    const int max_y = std::max(0, level.height * kBlockSize - kViewHeight);
    w.camera_x = Fixed::from_int(std::clamp(w.x.to_int() - kViewWidth / 2, 0, max_x));
    w.camera_y = Fixed::from_int(std::clamp(w.y.to_int() - kPlayerHeight - kViewHeight / 2, 0, max_y));
}

void respawn(World& w, const Level& level) {
    w.x = Fixed::from_int(level.start_x);
    w.y = Fixed::from_int(level.start_y);
    w.vx = Fixed{};
    w.vy = Fixed{};
    w.on_ground = false;
}

}  // namespace

void level_world_init(World& w, const Level& level) {
    w = World{};
    respawn(w, level);
    follow_camera(w, level);
}

void level_world_step(World& w, Input in, const Level& level) {
    apply_controls(w, in);
    move_horizontally(w, level);
    move_vertically(w, level);
    if (w.y.to_int() > level.height * kBlockSize + 4 * kBlockSize) respawn(w, level);
    follow_camera(w, level);
    w.rng.next();
    ++w.frame;
}

}  // namespace ws

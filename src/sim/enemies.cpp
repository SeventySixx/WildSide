#include "sim/enemies.hpp"

#include <algorithm>

namespace ws {

namespace {

constexpr int32_t kFallAccel = 1 << 14;  // 16.16 per frame
constexpr int32_t kMaxFallSpeed = 24 << 16;

int block_of(int px) { return px >= 0 ? px / kBlockSize : -((-px + kBlockSize - 1) / kBlockSize); }

bool ground_at(const Level& level, int x, int y) {
    const Shape s = level.shape_at(block_of(x), block_of(y));
    return s == Shape::kSolid || s == Shape::kSlopeUpRight || s == Shape::kSlopeUpLeft;
}

// The body spans [x - half, x + half - 1] horizontally and ends at the feet row.
bool supported(const Level& level, const EnemyKind& k, int x, int feet) {
    return ground_at(level, x - k.half, feet + 1) || ground_at(level, x, feet + 1) ||
           ground_at(level, x + k.half - 1, feet + 1);
}

// Would the leading edge be inside a wall or outside the map with the centre at x?
bool blocked(const Level& level, const EnemyKind& k, int x, int feet, bool right) {
    const int edge = right ? x + k.half - 1 : x - k.half;
    if (edge < 0 || edge >= level.width * kBlockSize) return true;
    for (int y = feet - k.height + 1; y < feet; y += kBlockSize)
        if (ground_at(level, edge, y)) return true;
    return ground_at(level, edge, feet);
}

void walk(Enemy& e, const Level& level, const EnemyKind& k) {
    const int32_t speed = e.fast ? k.fast_speed : k.speed;
    const Fixed next = e.x + Fixed::from_raw(e.right ? speed : -speed);
    const int feet = e.y.to_int();

    if (!e.falling) {
        if (--e.turn_timer == 0) {
            e.second_leg = !e.second_leg;
            e.turn_timer = e.second_leg ? k.turn_second : k.turn_first;
            e.right = !e.right;
            return;
        }
        if (!supported(level, k, e.x.to_int(), feet)) {  // walking off a ledge
            e.falling = true;
            e.vy = Fixed{};
            e.y += Fixed::from_int(1);
            return;
        }
        if (blocked(level, k, next.to_int(), feet, e.right)) e.right = !e.right;
        else e.x = next;
        return;
    }

    if (!blocked(level, k, next.to_int(), feet, e.right)) e.x = next;
    const Fixed fallen = e.y + e.vy;
    for (int row = block_of(feet + 1); row <= block_of(fallen.to_int() + 1); ++row) {
        const int top = row * kBlockSize;
        if (top <= feet || !supported(level, k, e.x.to_int(), top - 1)) continue;
        e.y = Fixed::from_int(top - 1);
        e.vy = Fixed{};
        e.falling = false;
        return;
    }
    e.y = fallen;
    e.vy = Fixed::from_raw(std::min(e.vy.raw + kFallAccel, kMaxFallSpeed));
    if (e.y.to_int() > level.height * kBlockSize + 64) e.state = Enemy::State::kGone;
}

void hit(Enemy& e, const EnemyKind& k) {
    if (--e.hits > 0) {
        e.state = Enemy::State::kStunned;
        e.timer = k.hurt_ticks;
    } else {
        e.state = Enemy::State::kDying;
        e.timer = k.die_ticks;
    }
}

void hurt_player(World& w, const Level& level) {
    if (w.hurt_timer != 0) return;
    if (w.health <= 1) {
        w.health = 0;
        w.dead = true;
        return;
    }
    --w.health;
    w.hurt_timer = level.invulnerable_ticks;
}

// Boxes overlap: landing on the enemy's top hits it and bounces, anything else hurts the player.
void touch(World& w, const Level& level, Enemy& e, const EnemyKind& k, Fixed prev_x, Fixed prev_y) {
    const Physics& p = level.physics;
    const int half = w.crouching ? p.crouch_half_width : p.half_width;
    const int height = w.crouching ? p.crouch_height : p.height;
    const int px = w.x.to_int(), py = w.y.to_int();
    const int left = e.x.to_int() + k.box_x, top = e.y.to_int() + k.box_y;
    const int right = left + k.box_w, bottom = top + k.box_h;
    if (px + half <= left || px - half >= right || py <= top || py - height >= bottom) return;

    if (!w.on_ground && w.vy > Fixed{}) {
        // The overlap was entered through the top face if undoing it vertically takes less time than
        // undoing it horizontally.
        const int64_t depth_y = py - top;
        const int64_t depth_x = w.vx.raw <= 0 ? right - (px - half) : (px + half) - left;
        const int64_t vx = w.vx.raw < 0 ? -int64_t{w.vx.raw} : w.vx.raw;
        if (vx == 0 || depth_y * vx < depth_x * w.vy.raw) {
            w.x = prev_x - w.vx;
            w.y = prev_y;
            w.vx += Fixed::from_raw(w.vx.raw >> 1);
            w.vy = Fixed::from_raw(-level.stomp_speed);
            hit(e, k);
            return;
        }
    }
    hurt_player(w, level);
}

}  // namespace

void enemies_init(World& w, const Level& level) {
    w.health = level.health;
    w.enemies.clear();
    for (const Spawn& s : level.spawns) {
        for (size_t i = 0; i < level.enemy_kinds.size(); ++i) {
            const EnemyKind& k = level.enemy_kinds[i];
            if (k.kind != s.kind) continue;
            Enemy e;
            e.kind = static_cast<uint8_t>(i);
            e.x = Fixed::from_int(s.x);
            e.y = Fixed::from_int(s.y);
            e.right = w.x.to_int() >= s.x;
            e.hits = static_cast<uint16_t>(s.extra_hits + 1);
            e.fast = e.hits == 3;
            e.turn_timer = k.turn_first;
            w.enemies.push_back(e);
            break;
        }
    }
}

void enemies_step(World& w, const Level& level, Fixed prev_x, Fixed prev_y) {
    if (w.hurt_timer != 0) --w.hurt_timer;
    for (Enemy& e : w.enemies) {
        const EnemyKind& k = level.enemy_kinds[e.kind];
        switch (e.state) {
            case Enemy::State::kWalking:
                ++e.age;
                walk(e, level, k);
                break;
            case Enemy::State::kStunned:
                if (--e.timer == 0) e.state = Enemy::State::kWalking;
                break;
            case Enemy::State::kDying:
                if (--e.timer == 0) e.state = Enemy::State::kGone;
                break;
            case Enemy::State::kGone: break;
        }
        if (e.state == Enemy::State::kWalking && !w.dead) touch(w, level, e, k, prev_x, prev_y);
    }
}

}  // namespace ws

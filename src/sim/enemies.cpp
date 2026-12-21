#include "sim/enemies.hpp"

#include <algorithm>

#include "data/sprites.hpp"

namespace ws {

namespace {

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
    const int32_t speed = e.stopped ? 0 : e.pace == 2 ? k.fastest_speed : e.pace == 1 ? k.fast_speed : k.speed;
    const Fixed next = e.x + Fixed::from_raw(e.right ? speed : -speed);
    const int feet = e.y.to_int();

    if (!e.falling) {
        if (k.turn_first != 0 && --e.turn_timer == 0) {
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
        const int lead = next.to_int() + (e.right ? k.half - 1 : -k.half);
        const bool ledge = (k.flags & kTurnsAtLedges) != 0 && speed != 0 && !ground_at(level, lead, feet + 1);
        if (ledge || blocked(level, k, next.to_int(), feet, e.right)) e.right = !e.right;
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
    e.vy = Fixed::from_raw(std::min(e.vy.raw + k.fall_accel, k.max_fall));
    if (e.y.to_int() > level.height * kBlockSize + 64) e.state = Enemy::State::kGone;
}

enum HopStage : uint8_t { kDropping, kSitting, kCrouched, kJumping, kKnocked, kHurtSitting };

void set_pose(Enemy& e, EnemyAction pose) {
    if (e.pose == static_cast<uint8_t>(pose)) return;
    e.pose = static_cast<uint8_t>(pose);
    e.pose_age = 0;
}

void die(Enemy& e, const EnemyKind& k) {
    e.state = Enemy::State::kDying;
    e.timer = k.die_ticks;
    set_pose(e, EnemyAction::kDie);
}

// The walkable surface in column x between the rows `from` and `to`, or -1.
int surface_between(const Level& level, int x, int from, int to) {
    const int bx = block_of(x);
    const int in_block = x - bx * kBlockSize;
    for (int by = block_of(from); by <= block_of(to); ++by) {
        int top = by * kBlockSize;
        switch (level.shape_at(bx, by)) {
            case Shape::kSolid: break;
            case Shape::kSlopeUpRight: top += kBlockSize - 1 - in_block; break;
            case Shape::kSlopeUpLeft: top += in_block; break;
            default: continue;
        }
        if (top >= from && top <= to) return top;
    }
    return -1;
}

void sit(Enemy& e, const EnemyKind& k) {
    e.stage = kSitting;
    e.timer = static_cast<uint16_t>(k.param[kHopSit] + 1);
    e.vx = Fixed{};
    e.vy = Fixed{};
    set_pose(e, EnemyAction::kAttack);  // the sitting pose
}

// Flight under gravity, bouncing off walls and ceilings. Returns true on landing.
bool glide(Enemy& e, const Level& level, const EnemyKind& k) {
    const Fixed next = e.x + e.vx;
    if (e.vx != Fixed{}) {
        const bool right = e.vx > Fixed{};
        const int edge = next.to_int() + (right ? k.half - 1 : -k.half);
        if (edge < 0 || edge >= level.width * kBlockSize || ground_at(level, edge, e.y.to_int() - k.height / 2)) {
            e.vx = Fixed::from_raw(-e.vx.raw);
            e.right = !right;
        } else {
            e.x = next;
        }
    }
    const int before = e.y.to_int();
    e.y += e.vy;
    const int x = e.x.to_int(), after = e.y.to_int();
    if (e.vy > Fixed{}) {
        // feet rows are one above the surface they stand on
        int top = surface_between(level, x, before + 1, after + 1);
        for (const int side : {x - k.half, x + k.half - 1}) {
            const int other = surface_between(level, side, before + 1, after + 1);
            if (other >= 0 && other % kBlockSize == 0 && (top < 0 || other < top)) top = other;
        }
        if (top >= 0) {
            e.y = Fixed::from_int(top - 1);
            return true;
        }
    } else if (e.vy < Fixed{} && ground_at(level, x, after - k.height)) {
        e.vy = Fixed::from_raw(-e.vy.raw);
    }
    e.vy = Fixed::from_raw(std::min(e.vy.raw + k.fall_accel, k.max_fall));
    if (after > level.height * kBlockSize + 64) e.state = Enemy::State::kGone;
    return false;
}

void hop(const World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    switch (e.stage) {
        case kDropping:
        case kJumping:
            if (e.stage == kJumping) set_pose(e, e.vy < Fixed{} ? EnemyAction::kWalkFast : EnemyAction::kHead);
            if (glide(e, level, k)) sit(e, k);
            break;
        case kKnocked:
            if (glide(e, level, k)) {
                if (e.hits == 0) die(e, k);
                else sit(e, k);
            }
            break;
        case kHurtSitting:
            if (--e.timer == 0) sit(e, k);
            break;
        case kSitting: {
            if (--e.timer != 0) break;
            const bool right = w.x > e.x;
            if (right != e.right) {  // turning round costs another rest
                e.right = right;
                e.timer = static_cast<uint16_t>(k.param[kHopSit] + 1);
                break;
            }
            e.stage = kCrouched;
            e.timer = static_cast<uint16_t>(k.param[kHopCrouch] + 1);
            set_pose(e, EnemyAction::kEffect);  // the crouching pose
            break;
        }
        case kCrouched: {
            if (--e.timer != 0) break;
            const bool strong = e.pace != 0;
            const int32_t vx = k.param[strong ? kHopStrongVx : kHopJumpVx];
            e.vx = Fixed::from_raw(e.right ? vx : -vx);
            e.vy = Fixed::from_raw(k.param[strong ? kHopStrongVy : kHopJumpVy]);
            e.stage = kJumping;
            break;
        }
        default: break;
    }
}

void hit_hopper(Enemy& e, const EnemyKind& k) {
    --e.hits;
    if (e.stage == kDropping || e.stage == kJumping) {
        // knocked out of the air: it dies or recovers where it lands
        e.stage = kKnocked;
        e.vx = Fixed{};
        e.vy = Fixed::from_raw(k.param[kHopKnockDown]);
        set_pose(e, EnemyAction::kHurt);
    } else if (e.hits == 0) {
        die(e, k);
    } else {
        e.stage = kHurtSitting;
        e.timer = k.hurt_ticks;
        set_pose(e, EnemyAction::kHurt);
    }
}

void hit(Enemy& e, const EnemyKind& k) {
    if (k.style == EnemyStyle::kHopper) {
        hit_hopper(e, k);
    } else if (--e.hits > 0) {
        e.state = Enemy::State::kStunned;
        e.timer = k.hurt_ticks;
        if ((k.flags & kStopsWhenHit) != 0) e.stopped = true;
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

bool overlaps(const World& w, const Level& level, int left, int top, int width, int height) {
    const Physics& p = level.physics;
    const int half = w.crouching ? p.crouch_half_width : p.half_width;
    const int tall = w.crouching ? p.crouch_height : p.height;
    const int px = w.x.to_int(), py = w.y.to_int();
    return px + half > left && px - half < left + width && py > top && py - tall < top + height;
}

// The attack cannot be stomped: touching it always hurts.
void touch_attack(World& w, const Level& level, const Enemy& e, const EnemyKind& k) {
    // The box is given facing left.
    const int centre = e.x.to_int() + (e.right ? k.reach : -k.reach);
    const int left = e.right ? centre - k.attack_x - k.attack_w : centre + k.attack_x;
    if (overlaps(w, level, left, e.y.to_int() + k.attack_y, k.attack_w, k.attack_h)) hurt_player(w, level);
}

void fire(Enemy& e, const EnemyKind& k) {
    const uint32_t period = e.pace == 2 ? k.shot_period_fast : k.shot_period;
    if (k.shot_period == 0 || e.shot_on || e.age % period != k.shot_delay) return;
    e.shot_on = true;
    e.shot_right = e.right;
    e.shot_x = e.x + Fixed::from_int(e.right ? k.shot_dx : -k.shot_dx);
    e.shot_y = e.y + Fixed::from_int(k.shot_dy);
}

// A projectile flies straight until it meets a wall or the player, or is well out of view.
void fly(World& w, const Level& level, Enemy& e, const EnemyKind& k) {
    e.shot_x += Fixed::from_raw(e.shot_right ? k.shot_speed : -k.shot_speed);
    const int x = e.shot_x.to_int(), y = e.shot_y.to_int();
    const int seen = x - w.camera_x.to_int();
    if (x < 0 || x >= level.width * kBlockSize || seen < -128 || seen > 448 || ground_at(level, x, y - 1)) {
        e.shot_on = false;
        return;
    }
    const int left = e.shot_right ? x - k.shot_x - k.shot_w : x + k.shot_x;
    if (!w.dead && overlaps(w, level, left, y + k.shot_y, k.shot_w, k.shot_h)) {
        hurt_player(w, level);
        e.shot_on = false;
    }
}

// Boxes overlap: landing on the enemy's top hits it and bounces, anything else hurts the player.
void touch(World& w, const Level& level, Enemy& e, const EnemyKind& k, Fixed prev_x, Fixed prev_y) {
    const Physics& p = level.physics;
    const int half = w.crouching ? p.crouch_half_width : p.half_width;
    const int px = w.x.to_int(), py = w.y.to_int();
    // A stopped two-piece enemy carries its head two pixels lower.
    const int sag = e.stopped && k.head_lift != 0 ? 2 : 0;
    const int left = e.x.to_int() + k.box_x, top = e.y.to_int() + k.box_y + sag;
    const int right = left + k.box_w;
    if (!overlaps(w, level, left, top, k.box_w, k.box_h)) return;

    // Only a falling player can stomp; faces are judged by the velocity relative to the enemy.
    const int32_t rel_x = w.vx.raw - e.vx.raw, rel_y = w.vy.raw - e.vy.raw;
    if (!w.on_ground && w.vy > Fixed{} && rel_y > 0 && !(e.stage == kKnocked && k.style == EnemyStyle::kHopper)) {
        // The overlap was entered through the top face if undoing it vertically takes less time than
        // undoing it horizontally.
        const int64_t depth_y = py - top;
        const int64_t depth_x = rel_x <= 0 ? right - (px - half) : (px + half) - left;
        const int64_t vx = rel_x < 0 ? -int64_t{rel_x} : rel_x;
        if (vx == 0 || depth_y * vx < depth_x * rel_y) {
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
            e.pace = s.pace;
            e.turn_timer = k.turn_first;
            if (k.style == EnemyStyle::kHopper) e.state = Enemy::State::kAsleep;
            e.attack_timer = k.attack_first;
            w.enemies.push_back(e);
            break;
        }
    }
}

void enemies_step(World& w, const Level& level, Fixed prev_x, Fixed prev_y) {
    if (w.hurt_timer != 0) --w.hurt_timer;
    for (Enemy& e : w.enemies) {
        const EnemyKind& k = level.enemy_kinds[e.kind];
        if (e.pose_age < 0xFFFF) ++e.pose_age;
        switch (e.state) {
            case Enemy::State::kAsleep: {
                const int dx = w.x.to_int() - e.x.to_int(), dy = w.y.to_int() - e.y.to_int();
                if (dx < -k.param[kHopWakeX] || dx > k.param[kHopWakeX] || dy < 0 || dy > k.param[kHopWakeY]) break;
                e.state = Enemy::State::kWalking;
                e.stage = kDropping;
                e.pose_age = 0;
                e.vy = Fixed::from_raw(k.param[kHopDropSpeed]);
                break;
            }
            case Enemy::State::kWalking:
                if (k.style == EnemyStyle::kHopper) {
                    hop(w, e, level, k);
                    break;
                }
                // Due while in the air, the attack is skipped.
                if (k.attack_ticks != 0 && --e.attack_timer == 0) {
                    e.attack_timer = k.attack_period;
                    if (!e.falling) {
                        e.state = Enemy::State::kAttacking;
                        e.timer = k.attack_ticks;
                        break;
                    }
                }
                fire(e, k);
                ++e.age;
                walk(e, level, k);
                break;
            case Enemy::State::kAttacking:
                if (--e.timer == 0) e.state = Enemy::State::kWalking;
                break;
            case Enemy::State::kStunned:
                fire(e, k);
                ++e.age;
                if (--e.timer == 0) e.state = Enemy::State::kWalking;
                break;
            case Enemy::State::kDying:
                if (--e.timer == 0) e.state = Enemy::State::kGone;
                break;
            case Enemy::State::kGone: break;
        }
        const bool alive = e.state == Enemy::State::kWalking || e.state == Enemy::State::kAttacking;
        if (alive && !w.dead) touch(w, level, e, k, prev_x, prev_y);
        // A stomp ends the attack with it.
        if (e.state == Enemy::State::kAttacking && !w.dead) touch_attack(w, level, e, k);
        // Projectiles outlive whoever fired them.
        if (e.shot_on) fly(w, level, e, k);
    }
}

}  // namespace ws

#include "sim/world.hpp"

#include "core/hash.hpp"

namespace ws {

namespace {
constexpr Fixed kAccel = fx_ratio(3, 16);
constexpr Fixed kFriction = fx_ratio(2, 16);
constexpr Fixed kMaxSpeed = Fixed::from_int(3);
constexpr Fixed kGravity = fx_ratio(3, 16);
constexpr Fixed kJumpSpeed = fx_ratio(-37, 8);  // -4.625 px/frame
constexpr Fixed kMaxFall = Fixed::from_int(6);
constexpr int kViewWidth = 320;
}  // namespace

void world_init(World& w) {
    w = World{};
    w.y = Fixed::from_int(World::kGroundY);
    w.on_ground = true;
}

static void apply_controls(World& w, Input in) {
    const bool left = in.pressed(kBtnLeft);
    const bool right = in.pressed(kBtnRight);
    if (left != right) {
        w.vx += right ? kAccel : -kAccel;
    } else if (w.vx > Fixed{}) {
        w.vx = w.vx > kFriction ? w.vx - kFriction : Fixed{};
    } else if (w.vx < Fixed{}) {
        w.vx = w.vx < -kFriction ? w.vx + kFriction : Fixed{};
    }
    w.vx = fx_clamp(w.vx, -kMaxSpeed, kMaxSpeed);

    const bool jump = in.pressed(kBtnJump);
    if (jump && !w.prev_jump && w.on_ground) {
        w.vy = kJumpSpeed;
        w.on_ground = false;
    }
    w.prev_jump = jump;

    if (!w.on_ground) {
        w.vy = fx_clamp(w.vy + kGravity, -kMaxFall, kMaxFall);
    }
}

void world_step(World& w, Input in) {
    apply_controls(w, in);

    w.x += w.vx;
    w.y += w.vy;
    w.x = fx_clamp(w.x, Fixed::from_int(8), Fixed::from_int(World::kLevelWidth - 8));
    if (w.y >= Fixed::from_int(World::kGroundY)) {
        w.y = Fixed::from_int(World::kGroundY);
        w.vy = Fixed{};
        w.on_ground = true;
    }

    const Fixed target = w.x - Fixed::from_int(kViewWidth / 2);
    w.camera_x = fx_clamp(target, Fixed{}, Fixed::from_int(World::kLevelWidth - kViewWidth));

    w.rng.next();
    ++w.frame;
}

uint64_t world_hash(const World& w) {
    Hasher h;
    h.add_u32(w.frame);
    h.add_u32(static_cast<uint32_t>(w.x.raw));
    h.add_u32(static_cast<uint32_t>(w.y.raw));
    h.add_u32(static_cast<uint32_t>(w.vx.raw));
    h.add_u32(static_cast<uint32_t>(w.vy.raw));
    h.add_u32(static_cast<uint32_t>(w.camera_x.raw));
    h.add_u32(w.on_ground ? 1u : 0u);
    h.add_u32(w.prev_jump ? 1u : 0u);
    h.add_u32(w.rng.state);
    // Added only when used, so the placeholder world keeps its recorded fingerprint.
    if (w.crouching) h.add_u32(1);
    if (w.latched) h.add_u32(3);
    if (w.struck) h.add_u32(4);
    if (w.touching) h.add_u32(8);
    if (w.riding != 0) h.add_u32(static_cast<uint32_t>(w.riding));
    if (w.bounce != 0) {
        h.add_u32(static_cast<uint32_t>(w.bounce));
        h.add_u32(static_cast<uint32_t>(w.bounce_x.raw));
        h.add_u32(static_cast<uint32_t>(w.bounce_y.raw));
    }
    if (w.finished) {
        h.add_u32(2);
        h.add_u32(w.to_level);
    }
    if (w.picked != 0) h.add_u32(w.picked);
    if (w.exit_timer != 0) h.add_u32(w.exit_timer);
    if (w.changes != 0) h.add_u32(w.changes);
    if (w.warp != 0) h.add_u32(w.warp);
    const auto power = [&](const Player& of) {
        if (of.mask_bonus != 0) h.add_u32(of.mask_bonus);
        if (of.diamond_power.index == 0 && of.health_bonus == 0) return;
        h.add_u32(static_cast<uint32_t>(of.diamond_power.index) | (static_cast<uint32_t>(of.health_bonus) << 8) |
                  (static_cast<uint32_t>(static_cast<uint16_t>(of.diamond_power.timer)) << 16));
        for (const Gem& g : of.diamond_power.gems) {
            h.add_u32(static_cast<uint32_t>(g.x.raw));
            h.add_u32(static_cast<uint32_t>(g.y.raw));
            h.add_u32(static_cast<uint32_t>(g.angle) | (static_cast<uint32_t>(static_cast<uint8_t>(g.size)) << 8) |
                      (static_cast<uint32_t>(g.state) << 16));
        }
    };
    power(w);
    if (w.partner) power(*w.partner);
    if (const auto& p = w.partner) {
        for (const Fixed v : {p->x, p->y, p->vx, p->vy}) h.add_u32(static_cast<uint32_t>(v.raw));
        h.add_u32(static_cast<uint32_t>(p->helmet) << 8 | static_cast<uint32_t>(p->health));
        h.add_u32(static_cast<uint32_t>(w.bubble[0]) << 16 | w.bubble[1]);
        if (p->diamonds != 0) h.add_u32(static_cast<uint32_t>(p->diamonds));
    }
    for (const Peek& p : w.peeks) {
        h.add_u32(p.cell);
        h.add_u32(p.age);
    }
    for (const Enemy& e : w.enemies) {
        h.add_u32(static_cast<uint32_t>(e.state) | (e.right ? 8u : 0u) | (e.falling ? 16u : 0u) |
                  (e.second_leg ? 32u : 0u) |
                  (e.stopped ? 64u : 0u) |
                  (e.pinned ? 128u : 0u) | (e.stood ? 256u : 0u));
        h.add_u32(e.age);
        h.add_u32(static_cast<uint32_t>(e.stage) | (static_cast<uint32_t>(e.pose) << 8) |
                  (static_cast<uint32_t>(e.pose_age) << 16));
        h.add_u32(static_cast<uint32_t>(e.vx.raw));
        h.add_u32((e.head_right ? 1u : 0u) | (e.crawler ? 2u : 0u) | (static_cast<uint32_t>(e.side) << 8));
        h.add_u32(static_cast<uint32_t>(e.drop_y.raw));
        h.add_u32(e.hits);
        h.add_u32(e.turn_timer);
        h.add_u32(e.timer);
        h.add_u32(e.attack_timer);
        h.add_u32(e.wait);
        h.add_u32(static_cast<uint32_t>(e.x.raw));
        h.add_u32(static_cast<uint32_t>(e.y.raw));
        h.add_u32(static_cast<uint32_t>(e.vy.raw));
        if (e.goal_x != Fixed{} || e.goal_y != Fixed{} || e.acc_x != 0 || e.acc_y != 0 || e.step != 0 ||
            e.anchor_y != Fixed{}) {
            h.add_u32(static_cast<uint32_t>(e.goal_x.raw));
            h.add_u32(static_cast<uint32_t>(e.goal_y.raw));
            h.add_u32(static_cast<uint32_t>(e.acc_x));
            h.add_u32(static_cast<uint32_t>(e.acc_y));
            h.add_u32(static_cast<uint32_t>(e.anchor_y.raw) ^ e.step);
        }
    }
    for (const Shot& s : w.shots) {
        h.add_u32(static_cast<uint32_t>(s.x.raw));
        h.add_u32(static_cast<uint32_t>(s.y.raw));
        h.add_u32(static_cast<uint32_t>(s.vx.raw));
        h.add_u32(static_cast<uint32_t>(s.vy.raw));
        h.add_u32(static_cast<uint32_t>(s.age) | (static_cast<uint32_t>(s.life) << 16));
        if (s.guide != 0)
            h.add_u32(static_cast<uint32_t>(s.coast) | (static_cast<uint32_t>(s.owner) << 8) |
                      (static_cast<uint32_t>(s.heading) << 24));
    }
    if (w.helmet != 0 || w.pose != 0 || !w.attacks.empty()) {
        h.add_u32(static_cast<uint32_t>(w.helmet) | (w.prev_special ? 0x100u : 0u) | (w.spinning ? 0x200u : 0u) | (w.climbing ? 0x400u : 0u) | (w.hovered ? 0x800u : 0u) | (static_cast<uint32_t>(w.pose) << 16));
        h.add_u32(static_cast<uint32_t>(w.climb_accel));
        h.add_u32(w.climb_phase);
        h.add_u32(w.hoisting);
        h.add_u32(static_cast<uint32_t>(w.last_input) | (w.stale_input ? 0x10000u : 0u) | (w.walking ? 0x20000u : 0u));
        h.add_u32(w.thrust);
        h.add_u32(w.charge);
        h.add_u32((w.flipped ? 0x100u : 0u) | w.flipping);
        h.add_u32(static_cast<uint32_t>(w.lift));
        h.add_u32(w.pose_age);
        if (w.diamonds != 0) h.add_u32(static_cast<uint32_t>(w.diamonds));
        for (const Attack& a : w.attacks) {
            h.add_u32(static_cast<uint32_t>(a.x.raw));
            h.add_u32(static_cast<uint32_t>(a.y.raw));
            h.add_u32(static_cast<uint32_t>(a.vx.raw));
            h.add_u32(static_cast<uint32_t>(a.age) | (a.mirrored ? 0x10000u : 0u) |
                      (static_cast<uint32_t>(a.bounces) << 24));
        }
    }
    if (w.lives != 3 || w.score != 0 || !w.items.empty()) {
        h.add_u32(static_cast<uint32_t>(w.lives) | (w.game_over ? 0x100u : 0u));
        h.add_u32(w.score);
        for (const Item& it : w.items) {
            h.add_u32(static_cast<uint32_t>(it.x.raw));
            h.add_u32(static_cast<uint32_t>(it.y.raw));
            h.add_u32(static_cast<uint32_t>(it.vy.raw));
            if (it.vx.raw != 0) h.add_u32(static_cast<uint32_t>(it.vx.raw));
            h.add_u32(static_cast<uint32_t>(it.age) | (static_cast<uint32_t>(it.kind) << 16) | (static_cast<uint32_t>(it.wait) << 24));
        }
    }
    if (!w.enemies.empty()) {
        h.add_u32(static_cast<uint32_t>(w.health));
        h.add_u32(static_cast<uint32_t>(w.hurt_timer));
        h.add_u32(w.dead ? 1u : 0u);
        if (w.dying != 0) h.add_u32(w.dying + (w.gone ? 4u : 0u));
    }
    if (w.facing_left || w.action != 0 || w.anim_phase != 0) {
        h.add_u32(w.facing_left ? 1u : 0u);
        h.add_u32(w.action);
        h.add_u32(w.anim_phase);
    }
    if (w.camera_y != Fixed{}) h.add_u32(static_cast<uint32_t>(w.camera_y.raw));
    return h.value();
}

}  // namespace ws

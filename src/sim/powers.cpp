#include "sim/powers.hpp"

#include <algorithm>

#include "data/sprites.hpp"
#include "sim/enemies.hpp"

namespace ws {

namespace {

constexpr int kViewWidth = 320;
constexpr int kViewHeight = 224;

// Helmet 8: the player stops in a pose of 17 frames; after 6 of them a bolt flies off at 5 pixels per frame (plus the
// player's own speed), mirrored every 12 frames, until it meets a solid block, leaves the window or hits an enemy.
constexpr uint8_t kBoltHelmet = 8;
constexpr uint16_t kBoltPoseFrames = 17;
constexpr uint16_t kBoltDelay = 6;
constexpr int kBoltSpeed = 5;
constexpr int kBoltHeight = 16;  // above the feet
constexpr uint16_t kBoltFlipEvery = 12;
constexpr int kBoltBoxX = -2, kBoltBoxY = -7, kBoltBoxW = 4, kBoltBoxH = 14;

uint8_t pose_of(PowerAction a) { return static_cast<uint8_t>(static_cast<uint8_t>(a) + 1); }

int floor_block(int px) { return px >= 0 ? px / kBlockSize : -((-px + kBlockSize - 1) / kBlockSize); }

bool solid_at(const Level& level, int x, int y) {
    return level.shape_at(floor_block(x), floor_block(y)) == Shape::kSolid;
}

void throw_bolt(World& w) {
    if (w.attacks.size() >= kMaxAttacks) return;
    Attack a;
    a.kind = Attack::Kind::kBolt;
    a.mirrored = w.facing_left;
    a.box_x = kBoltBoxX;
    a.box_y = kBoltBoxY;
    a.box_w = kBoltBoxW;
    a.box_h = kBoltBoxH;
    a.x = w.x;
    a.y = w.y - Fixed::from_int(kBoltHeight);
    a.vx = Fixed::from_int((w.facing_left ? -kBoltSpeed : kBoltSpeed) + w.vx.to_int());
    w.attacks.push_back(a);
}

// Is the bolt out of the window (with a margin)?
bool outside_view(const World& w, int x, int y) {
    const int cx = w.camera_x.to_int(), cy = w.camera_y.to_int();
    return x < cx - 16 || x > cx - 16 + kViewWidth + 32 || y < cy - 16 || y > cy - 16 + kViewHeight + 32;
}

// Moves one attack. Returns false when it is used up.
bool step_attack(World& w, const Level& level, Attack& a) {
    ++a.age;
    a.x += a.vx;
    a.y += a.vy;
    if (a.age % kBoltFlipEvery == 0) a.mirrored = !a.mirrored;
    const int x = a.x.to_int(), y = a.y.to_int();
    if (solid_at(level, x, y) || outside_view(w, x, y)) return false;
    return !enemies_strike(w, level, x + a.box_x, y + a.box_y, a.box_w, a.box_h);
}

}  // namespace

bool power_holds_player(const World& w) { return w.pose == pose_of(PowerAction::kPoseBolt) && w.on_ground; }

void powers_reset(World& w) {
    w.pose = 0;
    w.pose_age = 0;
    w.attacks.clear();
}

void powers_step(World& w, Input in, const Level& level) {
    const bool special = in.pressed(kBtnSpecial);
    const bool pressed = special && !w.prev_special;
    w.prev_special = special;

    size_t kept = 0;
    for (size_t i = 0; i < w.attacks.size(); ++i) {
        Attack a = w.attacks[i];
        if (!step_attack(w, level, a)) continue;
        w.attacks[kept++] = a;
    }
    w.attacks.resize(kept);
    if (w.dead) return;

    if (w.pose == pose_of(PowerAction::kPoseBolt)) {
        ++w.pose_age;
        if (w.pose_age == kBoltDelay) throw_bolt(w);
        if (w.pose_age >= kBoltPoseFrames) {
            w.pose = 0;
            w.pose_age = 0;
        }
    } else if (pressed && w.helmet == kBoltHelmet && !w.crouching) {
        w.pose = pose_of(PowerAction::kPoseBolt);
        w.pose_age = 0;
        if (w.on_ground) w.vx = Fixed{};
    }
}

}  // namespace ws

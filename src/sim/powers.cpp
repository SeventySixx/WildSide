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
constexpr int kBoltSpeed = 5;
constexpr int kBoltHeight = 16;  // above the feet
constexpr uint16_t kBoltFlipEvery = 12;
constexpr int kBoltBoxX = -2, kBoltBoxY = -7, kBoltBoxW = 4, kBoltBoxH = 14;
// Helmet 3: a pose of 12 frames; after 8 of them an invisible box 28 pixels ahead, 10 above the feet, hurts for 4 frames.
constexpr int kStrikeReach = 28, kStrikeHeight = 10;
constexpr int kStrikeBoxX = -6, kStrikeBoxY = -8, kStrikeBoxW = 12, kStrikeBoxH = 16;
constexpr uint16_t kStrikeFrames = 4;

// One power: the helmet, the pose it shows, how long it lasts, when it fires (frames after the press), whether it keeps the
// player still on the ground.
struct Power {
    uint8_t helmet;
    PowerAction pose;
    uint16_t pose_frames;
    uint16_t fire_at;
    bool holds;
};
constexpr Power kPowers[] = {
    {8, PowerAction::kPoseBolt, 17, 6, true},
    {3, PowerAction::kPoseStrike, 12, 8, false},
};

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

void strike(World& w) {
    if (w.attacks.size() >= kMaxAttacks) return;
    Attack a;
    a.kind = Attack::Kind::kStrike;
    a.mirrored = w.facing_left;
    a.box_x = kStrikeBoxX;
    a.box_y = kStrikeBoxY;
    a.box_w = kStrikeBoxW;
    a.box_h = kStrikeBoxH;
    a.x = w.x + Fixed::from_int(w.facing_left ? -kStrikeReach : kStrikeReach);
    a.y = w.y - Fixed::from_int(kStrikeHeight);
    w.attacks.push_back(a);
}

const Power* power_of_pose(uint8_t pose) {
    for (const Power& p : kPowers)
        if (pose_of(p.pose) == pose) return &p;
    return nullptr;
}

const Power* power_of_helmet(uint8_t helmet) {
    for (const Power& p : kPowers)
        if (p.helmet == helmet) return &p;
    return nullptr;
}

void fire(World& w, const Power& p) {
    switch (p.pose) {
        case PowerAction::kPoseBolt: throw_bolt(w); break;
        case PowerAction::kPoseStrike: strike(w); break;
        default: break;
    }
}

// Is the bolt out of the window (with a margin)?
bool outside_view(const World& w, int x, int y) {
    const int cx = w.camera_x.to_int(), cy = w.camera_y.to_int();
    return x < cx - 16 || x > cx - 16 + kViewWidth + 32 || y < cy - 16 || y > cy - 16 + kViewHeight + 32;
}

// Moves one attack. Returns false when it is used up.
bool step_attack(World& w, const Level& level, Attack& a) {
    ++a.age;
    if (a.kind == Attack::Kind::kStrike) {
        if (enemies_strike(w, level, a.x.to_int() + a.box_x, a.y.to_int() + a.box_y, a.box_w, a.box_h)) return false;
        return a.age < kStrikeFrames;
    }
    a.x += a.vx;
    a.y += a.vy;
    if (a.age % kBoltFlipEvery == 0) a.mirrored = !a.mirrored;
    const int x = a.x.to_int(), y = a.y.to_int();
    if (solid_at(level, x, y) || outside_view(w, x, y)) return false;
    return !enemies_strike(w, level, x + a.box_x, y + a.box_y, a.box_w, a.box_h);
}

}  // namespace

bool power_holds_player(const World& w) {
    const Power* p = power_of_pose(w.pose);
    return p != nullptr && p->holds && w.on_ground;
}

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

    if (const Power* p = power_of_pose(w.pose)) {
        ++w.pose_age;
        if (w.pose_age == p->fire_at) fire(w, *p);
        if (w.pose_age >= p->pose_frames) {
            w.pose = 0;
            w.pose_age = 0;
        }
    } else if (const Power* start = pressed && !w.crouching ? power_of_helmet(w.helmet) : nullptr) {
        w.pose = pose_of(start->pose);
        w.pose_age = 0;
        if (start->holds && w.on_ground) w.vx = Fixed{};
    }
}

}  // namespace ws

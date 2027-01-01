#include "sim/powers.hpp"

#include <cstddef>
#include <algorithm>

#include "data/sprites.hpp"
#include "sim/diamond_power.hpp"
#include "sim/enemies.hpp"

namespace ws {

namespace {

constexpr int kViewHeight = 224;

// Helmet 8: the player stops in a pose of 17 frames; after 6 of them a bolt flies off at 5 pixels per frame (plus the
// player's own speed), mirrored every 12 frames, until it meets a solid block, leaves the window or hits an enemy.
constexpr int kBoltSpeed = 5;
constexpr int kBoltHeight = 16;  // above the feet
constexpr uint16_t kBoltFlipEvery = 12;
constexpr uint16_t kBoltSoundEvery = 8;  // its sound again for as long as it flies (0x8A64)
constexpr int kBoltBoxX = -2, kBoltBoxY = -7, kBoltBoxW = 4, kBoltBoxH = 14;
// Helmet 3: a pose of 12 frames; after 8 of them an invisible box 28 pixels ahead, 10 above the feet, hurts for 4 frames.
constexpr int kStrikeReach = 28, kStrikeHeight = 10;
constexpr int kStrikeBoxX = -6, kStrikeBoxY = -8, kStrikeBoxW = 12, kStrikeBoxH = 16;
constexpr uint16_t kStrikeFrames = 4;
// Helmet 5 (0x86FA): a pose of 11 frames; a box 46x15 around the player hurts for as long, and on the 3rd frame
// a toss starts 26 pixels ahead, 8 above the feet, at 4 pixels per frame. It falls (1/16 pixel per frame squared) and bounces
// four times in all, off walls (losing a pixel of speed) and floors or ceilings (keeping 3/4 of the speed), and ends on the
// fourth, on an enemy or outside the window. At most 8 tosses fly at once.
constexpr int kSweepBoxX = -23, kSweepBoxY = -15, kSweepBoxW = 46, kSweepBoxH = 15;
constexpr uint16_t kSweepFrames = 11;
constexpr uint16_t kSweepAfter = 2;  // the object that fires takes this long to appear (compared with the running game)
constexpr int kTossReach = 26, kTossHeight = 8, kTossSpeed = 4;
constexpr int kTossBoxX = -3, kTossBoxY = -5, kTossBoxW = 6, kTossBoxH = 7;
constexpr uint8_t kTossBounces = 4;
constexpr int32_t kTossGravity = 0x1000;
constexpr size_t kMaxTosses = 8;
// Helmet 4, A+C with two diamonds to spend: a pose of 10 frames and a wave. On frame s its hurt box, 8 pixels wide, is
// (34 + 8 s) pixels ahead of the player and starts 19 + 2 s above the feet; it is 16 + 4 (s & ~1) pixels tall, at most 80.
// It follows the player and ends when its tip leaves the window.
constexpr int kWaveCost = 2;
constexpr uint16_t kWavePoseFrames = 10;
constexpr uint16_t kPuffFrames = 8;  // four pictures of two frames
constexpr int kWaveAhead = 34, kWaveSpeed = 8, kWaveRise = 19;
constexpr int kWaveBoxX = -1, kWaveBoxW = 8, kWaveMinH = 16, kWaveMaxH = 80;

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
    {8, PowerAction::kPoseBolt, kPowerLag + 17, kPowerLag + 6, true},
    {8, PowerAction::kExtra, kPowerLag + 17, kPowerLag + 6, false},  // the same bolt, off the ground (0x8B60)
    {3, PowerAction::kPoseStrike, kPowerLag + 12, kPowerLag + 8, false},
    {5, PowerAction::kPoseSweep, 13, 6, false},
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
    w.cues.push_back(0x20);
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

void sweep(World& w) {
    if (w.attacks.size() >= kMaxAttacks) return;
    Attack a;
    a.kind = Attack::Kind::kSweep;
    a.mirrored = w.facing_left;
    a.box_x = kSweepBoxX;
    a.box_y = kSweepBoxY;
    a.box_w = kSweepBoxW;
    a.box_h = kSweepBoxH;
    a.x = w.x;
    a.y = w.y;
    w.attacks.push_back(a);
}

bool wave_flying(const World& w) {
    for (const Attack& t : w.attacks)
        if (t.kind == Attack::Kind::kWave || t.kind == Attack::Kind::kBeam) return true;
    return false;
}

size_t tosses_flying(const World& w) {
    size_t flying = 0;
    for (const Attack& t : w.attacks) flying += t.kind == Attack::Kind::kToss ? 1u : 0u;
    return flying;
}

void toss(World& w) {
    if (tosses_flying(w) >= kMaxTosses || w.attacks.size() >= kMaxAttacks) return;
    Attack a;
    a.kind = Attack::Kind::kToss;
    a.mirrored = w.facing_left;
    a.box_x = kTossBoxX;
    a.box_y = kTossBoxY;
    a.box_w = kTossBoxW;
    a.box_h = kTossBoxH;
    a.bounces = kTossBounces;
    a.x = w.x + Fixed::from_int(w.facing_left ? -kTossReach : kTossReach);
    a.y = w.y - Fixed::from_int(kTossHeight);
    a.vx = Fixed::from_int(w.facing_left ? -kTossSpeed : kTossSpeed);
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
        case PowerAction::kExtra: throw_bolt(w); break;
        case PowerAction::kPoseStrike: strike(w); break;
        case PowerAction::kPoseSweep: toss(w); break;
        default: break;
    }
}

// Is the bolt out of the window (with a margin)?
bool outside_view(const World& w, int x, int y) {
    const int cx = w.camera_x.to_int(), cy = w.camera_y.to_int();
    return x < cx - 16 || x > cx - 16 + w.view_width + 32 || y < cy - 16 || y > cy - 16 + kViewHeight + 32;
}

// Shows the hidden blocks in one column of cells, between two heights.
void peek(World& w, Level& level, int bx, int top, int bottom) {
    for (int by = floor_block(top); by <= floor_block(bottom); ++by) {
        if (level.shape_at(bx, by) != Shape::kHidden) continue;
        Trigger* t = level.trigger_at(bx, by);
        if (t == nullptr) continue;
        w.peeks.push_back({t->cell, level.map[t->cell], 0});
        level.map[t->cell] = t->revealed;
        level.shapes[t->cell] = Shape::kSolid;
    }
}

void peeks_step(World& w, Level& level) {
    size_t kept = 0;
    for (size_t i = 0; i < w.peeks.size(); ++i) {
        Peek p = w.peeks[i];
        const Trigger* t = level.trigger_at(static_cast<int>(p.cell % static_cast<uint32_t>(level.width)),
                                            static_cast<int>(p.cell / static_cast<uint32_t>(level.width)));
        if (t == nullptr || level.map[p.cell] != t->revealed) continue;  // hit meanwhile: it stays
        if (++p.age >= kPeekFrames) {
            level.map[p.cell] = p.was;
            level.shapes[p.cell] = Shape::kHidden;
            continue;
        }
        w.peeks[kept++] = p;
    }
    w.peeks.resize(kept);
}

// The wave of helmet 4. `a.age` is the frame it is on; its geometry is recomputed from the player each frame.
// The free beam (0xE4EC..0xE79C): four first shapes beside the player, then 12 pixels a frame, growing 12.
bool step_beam(World& w, Level& level, Attack& a) {
    const int s = a.age++;
    const int k = s - 2;
    const int ahead = s < 4 ? kWaveAhead + kWaveSpeed * s : 50 + 12 * k;  // the column it looks at
    const int top = w.y.to_int() - 15 + (s < 4 ? -8 - 4 * s : -6 * k - 16);
    const int bottom = w.y.to_int() - 15 + (s < 4 ? 16 + 4 * s : 6 * k + 24);
    a.x = w.x + Fixed::from_int(a.mirrored ? -ahead : ahead);
    a.y = Fixed::from_int(top);
    a.box_x = kWaveBoxX;
    a.box_y = 0;
    a.box_w = kWaveBoxW;
    a.box_h = static_cast<int16_t>(bottom - top);
    if (s >= 4) {  // its picture has left the screen (0xE672)
        const int near = w.x.to_int() - w.camera_x.to_int() + (a.mirrored ? -18 - 12 * k - 32 : 18 + 12 * k);
        if (a.mirrored ? near <= -32 : near >= w.view_width) return false;
    }
    // It shows hidden blocks: at its tip and, from the third frame, one column behind.
    const int column = floor_block(a.x.to_int());
    peek(w, level, column, top, bottom);
    if (s >= 2) peek(w, level, column + (a.mirrored ? 1 : -1), top, bottom);
    return true;
}

bool step_wave(World& w, Level& level, Attack& a) {
    if (a.kind == Attack::Kind::kBeam) return step_beam(w, level, a);
    const int s = a.age++;
    const int ahead = kWaveAhead + kWaveSpeed * s;
    a.x = w.x + Fixed::from_int(a.mirrored ? -ahead : ahead);
    a.y = w.y - Fixed::from_int(kWaveRise + 2 * s);
    a.box_x = kWaveBoxX;
    a.box_y = 0;
    a.box_w = kWaveBoxW;
    a.box_h = static_cast<int16_t>(std::min(kWaveMaxH, kWaveMinH + 4 * (s & ~1)));
    if (s >= 2) {  // the window test of the original, from the second frame on
        const int along = (w.x.to_int() - w.camera_x.to_int()) + (a.mirrored ? -kWaveSpeed * s : kWaveSpeed * s);
        if (a.mirrored ? along <= 2 : along >= w.view_width - 2) return false;
    }
    // unlike the other attacks, the wave goes by the table of the gems (0x1E4E)
    enemies_gem(w, level, a.x.to_int() + a.box_x, a.y.to_int() + a.box_y, a.box_w, a.box_h);
    return true;
}

// An attack that has landed goes in the common puff, where it is (0x1F08).
void go_up_in_puff(Attack& a) {
    a.kind = Attack::Kind::kPuff;
    a.age = 0;
    a.box_w = a.box_h = 0;
}

// One bounce used up; false when none is left.
bool bounce_left(Attack& a) { return --a.bounces != 0; }

// A toss: gravity, and bounces off whatever solid it runs into (the probes are those of the original: the cell at the
// object's position, looked at when the step crosses a block edge).
bool step_toss(World& w, const Level& level, Attack& a) {
    if (outside_view(w, a.x.to_int(), a.y.to_int())) return false;
    if (enemies_strike(w, level, a.x.to_int() + a.box_x, a.y.to_int() + a.box_y, a.box_w, a.box_h)) return false;
    a.vy += Fixed::from_raw(kTossGravity);

    int x = a.x.to_int();
    const int y = a.y.to_int();
    int vx = a.vx.to_int();
    if (vx >= 0) {
        const int edge = (-(x + 1)) & 0xF;  // pixels to the next block edge on the right
        x += vx;
        if (vx > edge && solid_at(level, x, y)) {
            x = (x & ~0xF) - 1;
            if (!bounce_left(a)) return false;
            if (vx != 1) --vx;
            vx = -vx;
            a.mirrored = !a.mirrored;
        }
    } else {
        const int edge = x & 0xF;
        x += vx;
        if (-vx > edge && solid_at(level, x, y)) {
            x = (x & ~0xF) + kBlockSize;
            if (!bounce_left(a)) return false;
            if (vx != -1) ++vx;
            vx = -vx;
            a.mirrored = !a.mirrored;
        }
    }
    a.x = Fixed::from_int(x);
    a.vx = Fixed::from_int(vx);

    const int top = a.y.to_int();
    if (a.vy >= Fixed{}) {
        a.y += a.vy;
        if (solid_at(level, a.x.to_int(), a.y.to_int())) {
            a.y = Fixed::from_int((a.y.to_int() & ~0xF) - 1);
            if (!bounce_left(a)) return false;
            int32_t v = -a.vy.raw;
            v >>= 1;
            v += v >> 1;
            a.vy = Fixed::from_raw(v);
        }
    } else {
        a.y += a.vy;
        const int moved = top - a.y.to_int();
        if (moved > (top & 0xF) && solid_at(level, a.x.to_int(), a.y.to_int())) {
            a.y = Fixed::from_int((a.y.to_int() & ~0xF) + kBlockSize);
            if (!bounce_left(a)) return false;
            int32_t v = -a.vy.raw;
            v >>= 1;
            v += v >> 1;
            a.vy = Fixed::from_raw(v);
        }
    }
    return true;
}

// Moves one attack. Returns false when it is used up.
bool step_attack(World& w, Level& level, Attack& a) {
    ++a.age;
    if (a.kind == Attack::Kind::kToss) {
        if (step_toss(w, level, a)) return true;
        if (outside_view(w, a.x.to_int(), a.y.to_int())) return false;
        go_up_in_puff(a);  // a skull that hit something or has no bounce left
        w.cues.push_back(0x24);
        return true;
    }
    if (a.kind == Attack::Kind::kPuff) return a.age < kPuffFrames;
    if (a.kind == Attack::Kind::kWave || a.kind == Attack::Kind::kBeam) {
        if (a.bounces != 0 && --a.bounces != 0) {
            --a.age;
            return true;
        }
        --a.age;  // step_wave counts frames from 0
        return step_wave(w, level, a);
    }
    if (a.kind == Attack::Kind::kSweep) {
        a.x = w.x;  // it goes with the player
        a.y = w.y;
        a.mirrored = w.facing_left;
        if (enemies_strike(w, level, a.x.to_int() + a.box_x, a.y.to_int() + a.box_y, a.box_w, a.box_h) &&
            w.attacks.size() < kMaxAttacks) {
            Attack puff = a;  // left where it landed, the sweep going on (0x1F08)
            go_up_in_puff(puff);
            w.attacks.push_back(puff);
        }
        return a.age <= kSweepFrames;
    }
    if (a.kind == Attack::Kind::kStrike) {
        if (enemies_strike(w, level, a.x.to_int() + a.box_x, a.y.to_int() + a.box_y, a.box_w, a.box_h)) {
            w.cues.push_back(0x5A);
            go_up_in_puff(a);
            return true;
        }
        return a.age < kStrikeFrames;
    }
    a.x += a.vx;
    a.y += a.vy;
    if (a.age % kBoltFlipEvery == 0) a.mirrored = !a.mirrored;
    if (a.age % kBoltSoundEvery == 0) w.cues.push_back(0x20);
    const int x = a.x.to_int(), y = a.y.to_int();
    if (solid_at(level, x, y)) {  // a bolt bursts against the wall
        w.cues.push_back(0x4B);
        go_up_in_puff(a);
        return true;
    }
    if (outside_view(w, x, y)) return false;
    if (enemies_strike(w, level, x + a.box_x, y + a.box_y, a.box_w, a.box_h)) {
        w.cues.push_back(0x4B);  // as against a wall (0x8ABC)
        go_up_in_puff(a);
    }
    return true;
}

}  // namespace

bool power_holds_player(const World& w) {
    const Power* p = power_of_pose(w.pose);
    // From the press on, before the pose shows, and he may steer again while its last frames are still up.
    return p != nullptr && p->holds && w.on_ground && w.pose_age + kPowerLag < p->pose_frames;
}

void powers_reset(World& w) {
    w.spinning = false;
    w.diamond_power = DiamondPower{};
    w.pose = 0;
    w.pose_age = 0;
    w.attacks.clear();
}

void powers_step(World& w, Input in, Level& level) {
    const bool special = in.pressed(kBtnSpecial);
    const bool pressed = special && !w.prev_special;
    w.prev_special = special;
    peeks_step(w, level);

    size_t kept = 0;
    for (size_t i = 0; i < w.attacks.size(); ++i) {
        Attack a = w.attacks[i];
        if (!step_attack(w, level, a)) continue;
        w.attacks[kept++] = a;
    }
    w.attacks.resize(kept);
    if (w.spinning) {
        if (w.on_ground) {
            w.spinning = false;
            w.pose_age = 0;
        } else {
            ++w.pose_age;
        }
    }
    diamond_step(w, in, level);
    if (w.dead) return;

    // Helmet 4: Start with run held, as for the diamond power it takes the place of (0x760C: bits 6 and 7 of the buttons),
    // two diamonds to pay, one wave at a time.
    if (w.helmet == 4 && in.run_key() && in.pressed(kBtnStart) && w.diamonds >= kWaveCost && !wave_flying(w) &&
        w.attacks.size() < kMaxAttacks) {
        w.diamonds -= kWaveCost;
        w.events |= kEventWave;
        w.pose = pose_of(PowerAction::kPoseBeam);
        w.pose_age = 0;
        Attack a;
        a.kind = Attack::Kind::kWave;
        a.mirrored = w.facing_left;
        a.bounces = kPowerLag;  // frames before it starts
        w.attacks.push_back(a);
        return;
    }
    // The special button alone: the free beam.
    if (w.helmet == 4 && pressed && !w.crouching && !wave_flying(w) && w.attacks.size() < kMaxAttacks) {
        w.events |= kEventBeam;
        w.pose = pose_of(PowerAction::kPoseBeam);
        w.pose_age = 0;
        Attack a;
        a.kind = Attack::Kind::kBeam;
        a.mirrored = w.facing_left;
        a.bounces = kPowerLag;
        w.attacks.push_back(a);
        return;
    }
    if (w.pose == pose_of(PowerAction::kPoseBeam)) {
        if (++w.pose_age >= kPowerLag + kWavePoseFrames) {
            w.pose = 0;
            w.pose_age = 0;
        }
    } else if (const Power* p = power_of_pose(w.pose)) {
        ++w.pose_age;
        if (p->pose == PowerAction::kPoseSweep && w.pose_age == kSweepAfter) sweep(w);
        if (w.pose_age == p->fire_at) fire(w, *p);
        if (w.pose_age >= p->pose_frames) {
            w.pose = 0;
            w.pose_age = 0;
        }
    } else if (const Power* start = pressed && !w.crouching ? power_of_helmet(w.helmet) : nullptr) {
        // In the air the original has no strike: with C held in a fall the sword turns down instead.
        if (start->pose == PowerAction::kPoseStrike && !w.on_ground) return;
        // The tank fires on the ground and off it (0xA87A), once the last shot's smoke is over.
        if (start->pose == PowerAction::kPoseSweep && (w.pose != 0 || tosses_flying(w) >= kMaxTosses)) return;
        const bool high = start->pose == PowerAction::kPoseBolt && !w.on_ground;
        w.pose = pose_of(high ? PowerAction::kExtra : start->pose);
        w.pose_age = 0;
        w.events |= kEventPower;
    }
}

}  // namespace ws

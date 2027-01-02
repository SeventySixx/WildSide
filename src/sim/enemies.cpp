#include "sim/stand_in.hpp"
#include "sim/effects.hpp"
#include "sim/terrain.hpp"
#include "sim/enemies.hpp"

#include "sim/diamond_power.hpp"
#include "sim/items.hpp"

#include <cstddef>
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

void ember(World& w, const Level& level, const EnemyKind& k, uint8_t kind, int x, int floor_y);

enum ChargeStage : uint8_t { kProwling, kRushing, kCrouching, kLeapingUp, kLanded, kFallingDead };
enum SplitStage : uint8_t { kWhole, kThrownOut, kOnFoot, kBurst };
constexpr uint16_t kPairBallTicks = 48;  // how long the ball the pair goes up in stays (seen in the running game)
enum DropStage : uint8_t { kAwaiting, kAppearing, kPlunging, kLying, kFading };
enum BoundStage : uint8_t { kBounding, kResting, kRecoiling };
void hop_off(Enemy& e, const EnemyKind& k);
constexpr uint8_t kStalker = 0;  // the type of the burning walker

enum GuardStage : uint8_t { kMarching, kShieldUp, kShieldLow, kVaulting, kShotDown, kKnockedDown };
enum BallStage : uint8_t { kBallFree, kBallOnFloor, kBallOnCeiling, kBallOnRise, kBallOnFall };
enum PounceStage : uint8_t { kPatrolling, kLeaping, kLatched, kShakenOff };
enum ThrowStage : uint8_t { kPatrol, kTurningHead, kThrowing, kFlinching, kTransforming, kFleeing };

// A dragon walks on two frames after its flame is out (0x3CFE4, 0x3CFEA; 71 still frames measured).
constexpr uint16_t kAfterFlame = 2;

void walk(Enemy& e, const Level& level, const EnemyKind& k) {
    const bool fleeing = k.style == EnemyStyle::kThrower && e.stage == kFleeing;
    const bool rushing = k.style == EnemyStyle::kCharger && e.stage == 1;
    const bool sprinting = k.style == EnemyStyle::kPursuer && e.stage == 2;
    const int32_t speed = fleeing ? k.param[kThrowFleeSpeed]
                          : sprinting ? k.param[kPursueSprint]
                          : rushing ? k.param[static_cast<size_t>(kChargeSpeed) + e.pace]
                          : e.stopped ? 0
                          : e.pace == 2 ? k.fastest_speed : e.pace == 1 ? k.fast_speed : k.speed;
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
            if (e.stood) e.x = next;  // leaving a ledge still walks, unlike a start in mid-air (measured)
            return;
        }
        e.stood = true;
        const int lead = next.to_int() + (e.right ? k.half - 1 : -k.half);
        const bool ledge = (k.flags & kTurnsAtLedges) != 0 && speed != 0 && !ground_at(level, lead, feet + 1);
        // The walker probes (0x36972, 0x36A58) take a floor that starts to slope down ahead for a wall.
        const Shape downhill = e.right ? Shape::kSlopeUpLeft : Shape::kSlopeUpRight;
        const bool slope = speed != 0 && level.shape_at(block_of(lead), block_of(feet + 1)) == downhill &&
                           block_of(lead) != block_of(lead + (e.right ? -1 : 1));
        if (ledge || slope || blocked(level, k, next.to_int(), feet, e.right)) {
            if ((k.flags & kHoldsAtWalls) == 0) e.right = !e.right;
        } else {
            e.x = next;
        }
        return;
    }

    // The walker shared by these (0x3E392) loses its sideways speed for the whole fall at the first wall (0x3E6EA).
    const bool pins = k.style == EnemyStyle::kCharger || k.style == EnemyStyle::kPursuer ||
                      k.style == EnemyStyle::kHurler || k.style == EnemyStyle::kGuard;
    if (blocked(level, k, next.to_int(), feet, e.right)) e.pinned = e.pinned || pins;
    else if (!e.pinned) e.x = next;
    const Fixed fallen = e.y + e.vy;
    for (int row = block_of(feet + 1); row <= block_of(fallen.to_int() + 1); ++row) {
        const int top = row * kBlockSize;
        if (top <= feet || !supported(level, k, e.x.to_int(), top - 1)) continue;
        e.y = Fixed::from_int(top - 1);
        e.vy = Fixed{};
        e.falling = false;
        e.pinned = false;
        return;
    }
    e.y = fallen;
    e.vy = Fixed::from_raw(std::min(e.vy.raw + k.fall_accel, k.max_fall));
    if (e.y.to_int() > level.height * kBlockSize + 64) e.state = Enemy::State::kGone;
}

enum HopStage : uint8_t { kDropping, kSitting, kCrouched, kJumping, kKnocked, kHurtSitting, kHopAppearing };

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

// Thrown away by a charging player: up and over, through everything, until out of the picture.
void throw_off(const World& w, Enemy& e, const EnemyKind& k) {
    // Type 27 keeps the player's speed, rises less and falls faster (0x362F4); the others go straight up (0x3C8A6).
    const bool sideways = k.kind == 27;
    die(e, k);
    e.flash = kHitFlash;
    e.thrown = true;
    e.vx = sideways ? w.vx : Fixed{};
    e.vy = Fixed::from_raw(sideways ? -0x30000 : -0x48000);
    if (!sideways) set_pose(e, EnemyAction::kChips);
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

// The object routine takes only full cells for walls and ceilings: slopes are never either (0x17C6).
bool solid_cell(const Level& level, int x, int y) { return level.shape_at(block_of(x), block_of(y)) == Shape::kSolid; }

// Whether a ball about to reach x = lead meets a wall (0x16F0). Any part of its side does; its leading corner alone does
// only when it went in further, up or down, than its speeds account for, and otherwise lands or bumps (0x1862).
bool ball_meets_wall(const Level& level, const Enemy& e, int lead, int half) {
    const int y = e.y.to_int();
    if (solid_cell(level, lead, y)) return true;
    for (const int dir : {-1, 1}) {
        const int corner = y + dir * half;
        if (!solid_cell(level, lead, corner)) continue;
        if (e.vy == Fixed{} || (e.vy > Fixed{}) != (dir > 0) || solid_cell(level, lead, corner - dir * kBlockSize))
            return true;
        const int left = block_of(lead) * kBlockSize, top = block_of(corner) * kBlockSize;
        const int px = e.vx > Fixed{} ? lead - left + 1 : left + kBlockSize - lead;
        const int py = dir > 0 ? corner - top + 1 : top + kBlockSize - corner;
        const int vx = (e.vx.raw < 0 ? -e.vx.raw : e.vx.raw) >> 8, vy = (e.vy.raw < 0 ? -e.vy.raw : e.vy.raw) >> 8;
        if (py * vx > px * vy) return true;
    }
    return false;
}

// The floor a ball comes down on: under its middle, or a block that only one of its lower corners has come down on. The
// object routine takes its whole box (0x16F0), so a ball lands on the edge of a pillar it is passing over.
int ball_floor(const Level& level, const Enemy& e, int before, int after, int half) {
    const int x = e.x.to_int();
    const int middle = surface_between(level, x, before + half, after + half);
    if (middle >= 0) return middle;
    // (A corner may have come in sideways by as much as a frame's fall: see ball_meets_wall.)
    const int from = before + half - (e.vy.raw >> 16) - 1;
    for (const int corner : {x - half, x + half}) {
        for (int by = block_of(from); by <= block_of(after + half); ++by) {
            const int top = by * kBlockSize;
            if (top >= from && top <= after + half && level.shape_at(block_of(corner), by) == Shape::kSolid &&
                level.shape_at(block_of(corner), by - 1) != Shape::kSolid)
                return top;
        }
    }
    return -1;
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
    // A hopper falling on a slope is set on it where the slope is as deep as its feet are in the cell (0x3F366, 0x3F3A6).
    if (e.vy > Fixed{} && k.style == EnemyStyle::kHopper && e.stage != kKnocked) {
        const int slope = slope_contact(level, x - k.half, x + k.half, after, e.vx, e.vy);
        if (slope != 0) {
            const int cell = block_of(slope > 0 ? x + k.half : x - k.half) * kBlockSize;
            const int depth = after & (kBlockSize - 1);
            e.x = Fixed::from_int(slope > 0 ? cell + kBlockSize - depth : cell + depth);
            e.y = Fixed::from_int(after);
            return true;
        }
    }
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
            if (glide(e, level, k)) {
                // Landing without sideways speed it faces right, whatever side the player is on (0x3ED74).
                if (e.stage == kDropping) e.right = true;
                sit(e, k);
            }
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
        case kHopAppearing:
            if (--e.timer == 0) e.stage = kDropping;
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

void end_rush(Enemy& e, const EnemyKind& k) {
    e.stage = kProwling;
    e.attack_timer = static_cast<uint16_t>(k.param[kChargeCooldown]);
}

// The crouch, flight and landing of a leaping charger.
void leap(Enemy& e, const Level& level, const EnemyKind& k) {
    if (e.stage == kCrouching) {
        set_pose(e, EnemyAction::kEffect);
        if (--e.timer != 0) return;
        const int32_t vx = k.param[kChargeLeapVx];
        e.vx = Fixed::from_raw(e.right ? vx : -vx);
        e.vy = Fixed::from_raw(-k.param[kChargeLeapVy]);
        e.stage = kLeapingUp;
        return;
    }
    if (e.stage == kLanded) {
        set_pose(e, EnemyAction::kWalkFast);
        if (--e.timer == 0) e.stage = kProwling;
        return;
    }
    set_pose(e, EnemyAction::kHead);
    const int feet = e.y.to_int();
    const Fixed next = e.x + e.vx;
    if (e.vx != Fixed{}) {
        if (blocked(level, k, next.to_int(), feet, e.vx > Fixed{})) {
            e.vx = Fixed{};
        } else {
            e.x = next;
            e.vx += Fixed::from_raw(e.vx > Fixed{} ? k.param[kChargeLeapGain] : -k.param[kChargeLeapGain]);
        }
    }
    const Fixed moved = e.y + e.vy;
    if (e.vy > Fixed{}) {
        for (int row = block_of(feet + 1); row <= block_of(moved.to_int() + 1); ++row) {
            const int top = row * kBlockSize;
            if (top <= feet || !supported(level, k, e.x.to_int(), top - 1)) continue;
            e.y = Fixed::from_int(top - 1);
            e.vx = Fixed{};
            e.vy = Fixed{};
            if (e.stage == kFallingDead) {
                e.stage = kProwling;
                die(e, k);
            } else {
                e.stage = kLanded;
                e.timer = static_cast<uint16_t>(k.param[kChargeLeapWait]);
            }
            return;
        }
        e.y = moved;
    } else if (ground_at(level, e.x.to_int(), moved.to_int() - k.height + 1)) {
        e.vy = Fixed::from_raw(3 << 15);
        return;
    } else {
        e.y = moved;
    }
    e.vy = Fixed::from_raw(std::min(e.vy.raw + k.param[kChargeLeapGravity], k.max_fall));
    if (e.y.to_int() > level.height * kBlockSize + 64) e.state = Enemy::State::kGone;
}

// Patrol and rush, with the leap some kinds have.
void charge(const World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    if (e.stage >= kCrouching) {
        leap(e, level, k);
        return;
    }
    if (e.falling) {  // the walker asks for nothing new in the air
        walk(e, level, k);
        if (!e.falling) end_rush(e, k);  // landing starts the wait between rushes again (0x3E750)
        return;
    }
    const int dx = w.x.to_int() - e.x.to_int();
    const int distance = dx < 0 ? -dx : dx;
    if (k.param[kChargeLeapEvery] != 0 && !e.falling) {
        bool due = e.stage == kRushing;
        if (!due && --e.turn_timer == 0) {  // such a kind has no timed turns: the counter is free
            e.turn_timer = static_cast<uint16_t>(k.param[kChargeLeapEvery]);
            due = true;
        }
        if (due && distance <= k.param[kChargeLeapNear]) {
            if (e.stage == kRushing) end_rush(e, k);
            e.right = dx > 0;
            e.stage = kCrouching;
            e.timer = static_cast<uint16_t>(k.param[kChargeLeapWait]);
            set_pose(e, EnemyAction::kEffect);
            return;
        }
    }
    if (e.stage == kProwling) {
        if (e.attack_timer != 0) {
            --e.attack_timer;
        } else if (distance <= k.param[kChargeNear]) {
            e.right = dx > 0;
            e.stage = kRushing;
            set_pose(e, e.pace == 2 ? EnemyAction::kHeadFast : EnemyAction::kAttack);
            return;  // setting out anew takes a frame without a step (0x3E392, 0x3E546)
        }
    } else if (distance > k.param[kChargeKeep]) {  // given up: it turns round and stands for a frame (0x3E48E)
        end_rush(e, k);
        e.right = !e.right;
        return;
    }
    const int follow = k.param[kChargeFollow];
    if (e.stage == kProwling && follow != 0 && distance > follow && e.right != (dx > 0)) {
        e.right = dx > 0;
        return;  // so does turning round
    }
    const bool was_right = e.right;
    const Fixed was_x = e.x;
    walk(e, level, k);
    const bool held = (k.flags & kHoldsAtWalls) != 0 && !e.falling && e.x == was_x;
    // A wall ends the rush. One that stands pushing at a wall starts the wait again every frame, so it never rushes
    // from there (0x3E41C).
    if (held || (e.stage == kRushing && e.right != was_right)) end_rush(e, k);
    set_pose(e, e.stage == kRushing ? (e.pace == 2 ? EnemyAction::kHeadFast : EnemyAction::kAttack)
                                    : e.pace == 0 ? EnemyAction::kWalk : EnemyAction::kWalkFast);
}

// The kind with the box of the pursuer's strike, which changes with its pose.
EnemyKind reared(const Enemy& e, const EnemyKind& k) {
    // The strike goes round while the player stands still: reared, stinging, reared again and one frame more (measured).
    const int round = k.param[kPursueStingTo] + k.param[kPursueStingFrom] + 1;
    const int age = e.pose_age % round;
    const bool sting = age >= k.param[kPursueStingFrom] && age < k.param[kPursueStingTo];
    const size_t at = static_cast<size_t>(sting ? kPursueStingX : kPursueBoxX);
    EnemyKind tall = k;
    tall.box_x = static_cast<int16_t>(k.param[at]);
    tall.box_y = static_cast<int16_t>(k.param[at + 1]);
    tall.box_w = static_cast<int16_t>(k.param[at + 2]);
    tall.box_h = static_cast<int16_t>(k.param[at + 3]);
    return tall;
}

// Turns to the player unless a wall has just turned it (`side`), and strikes when close.
void pursue(const World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    const int dx = w.x.to_int() - e.x.to_int(), drop = e.y.to_int() - w.y.to_int();
    const int distance = dx < 0 ? -dx : dx;
    if (e.stage == 1) {
        if (e.timer != 0) --e.timer;
        else if (w.vx != Fixed{}) e.stage = 0;
        if (e.stage == 1) return;
    }
    if (e.side == 0) e.right = dx > 0;
    const bool near = distance <= k.param[kPursueFar];
    e.stage = near && e.pace >= 2 ? 2 : 0;
    if (!near && w.vx != Fixed{}) e.side = 0;
    if (distance <= k.param[kPursueNear] && (dx > 0) == e.right) {
        e.side = 1;
        if (e.pace >= 1 && !e.falling && drop >= -k.param[kPursueAbove] && drop <= k.param[kPursueBelow]) {
            e.stage = 1;
            e.timer = static_cast<uint16_t>(k.param[kPursueTicks]);
            set_pose(e, EnemyAction::kAttack);
            return;
        }
    }
    const bool was_right = e.right;
    walk(e, level, k);
    if (e.right != was_right) e.side = 1;  // a wall
    set_pose(e, EnemyAction::kWalk);
}

// The kind with the box of the walkers that come out of a splitter.
EnemyKind halved(const EnemyKind& k) {
    EnemyKind small = k;
    small.box_x = static_cast<int16_t>(k.param[kSplitBoxX]);
    small.box_y = static_cast<int16_t>(k.param[kSplitBoxY]);
    small.box_w = static_cast<int16_t>(k.param[kSplitBoxW]);
    small.box_h = static_cast<int16_t>(k.param[kSplitBoxH]);
    return small;
}

// A walker thrown out of a splitter: an arc that ends at a wall or when it has slowed down, then it walks.
void fly_out(Enemy& e, const Level& level, const EnemyKind& k) {
    set_pose(e, EnemyAction::kWalkFast);
    const int feet = e.y.to_int();
    const Fixed next = e.x + e.vx;
    const bool wall = blocked(level, k, next.to_int(), feet, e.right);
    if (!wall) e.x = next;
    const Fixed moved = e.y + e.vy;
    if (e.vy > Fixed{} && supported(level, k, e.x.to_int(), moved.to_int())) {
        e.vy = Fixed{};
    } else {
        e.y = moved;
        e.vy += Fixed::from_raw(k.param[kSplitGravity]);
    }
    e.vx += Fixed::from_raw(e.vx > Fixed{} ? -k.param[kSplitDrag] : k.param[kSplitDrag]);
    const int32_t slow = k.param[kSplitStop];
    if (wall || (e.vx.raw <= slow && e.vx.raw >= -slow)) {
        e.stage = kOnFoot;
        e.vx = Fixed{};
        e.vy = Fixed{};
        e.falling = true;
    }
}

// Appends the two walkers of a splitter that was hit; they take over its hit points.
void burst(Enemy& e, const EnemyKind& k, std::vector<Enemy>& out) {
    for (const bool right : {false, true}) {
        Enemy half = e;
        half.stage = kThrownOut;
        half.right = right;
        half.x += Fixed::from_int(right ? k.param[kSplitOut] : -k.param[kSplitOut]);
        half.vx = Fixed::from_raw(right ? k.param[kSplitVx] : -k.param[kSplitVx]);
        half.vy = Fixed::from_raw(-k.param[kSplitVy]);
        set_pose(half, EnemyAction::kWalkFast);
        half.pose_age = 0;
        out.push_back(half);
    }
    die(e, k);  // the pair goes up in a ball between them
    e.timer = kPairBallTicks;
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

// Flinching and beaten throwers, and a charger shot down in mid leap, can be neither hit nor hurt anyone.
bool harmless(const Enemy& e, const EnemyKind& k) {
    if (k.style == EnemyStyle::kPillar) return true;
    if (k.style == EnemyStyle::kFace) return e.stage != 0;
    if (k.style == EnemyStyle::kGuard) return e.stage == kShotDown;
    if (k.style == EnemyStyle::kDropper) return e.stage != kPlunging && e.stage != kLying;
    if (k.style == EnemyStyle::kBounder) return e.stage == kRecoiling;
    if (k.style == EnemyStyle::kSplitter && (e.stage == kThrownOut || e.stage == kBurst)) return true;
    if (k.style == EnemyStyle::kCharger && e.stage == kFallingDead) return true;
    if (k.style == EnemyStyle::kShy) return e.stage == 2;  // nothing reaches him while he slides
    return k.style == EnemyStyle::kThrower && e.stage >= kFlinching;
}

void set_stage(Enemy& e, ThrowStage stage, uint16_t timer, EnemyAction pose) {
    e.stage = stage;
    e.timer = timer;
    e.pose = static_cast<uint8_t>(pose);
    e.pose_age = 0;
}

// A blow from a helmet power: a shy walker takes one only while walking with its face to it.
bool hit_shy(const World& w, Enemy& e, const EnemyKind& k) {
    if (e.stage == 1 || e.right != (w.x > e.x)) return false;
    if (--e.hits == 0) {
        die(e, k);
    } else {
        e.state = Enemy::State::kStunned;
        e.timer = k.hurt_ticks;
        set_pose(e, EnemyAction::kHurt);
    }
    return true;
}

// Follows the player unless a wall has just turned it (`side`); curled up (stage 1) while looked at from near.
constexpr uint8_t kShySliding = 2;  // e.stage: shoved along by a charging player (0 walks, 1 is curled up)

// The shove (0x3B188): the speed falls by a quarter pixel a frame on the ground, walls turn it back, and once it is
// down to half a pixel he walks again.
void slide_away(Enemy& e, const Level& level, const EnemyKind& k) {
    constexpr int32_t kBrake = 0x4000, kStop = 0x8000;
    const int feet = e.y.to_int();
    const bool grounded = supported(level, k, e.x.to_int(), feet);
    const int32_t speed = e.vx.raw < 0 ? -e.vx.raw : e.vx.raw;
    if (speed - kBrake <= kStop) {
        e.stage = 0;
        e.vx = e.vy = Fixed{};
        return;
    }
    if (grounded) e.vx = Fixed::from_raw(e.vx.raw < 0 ? -(speed - kBrake) : speed - kBrake);
    const Fixed next = e.x + e.vx;
    if (blocked(level, k, next.to_int(), feet, e.vx.raw > 0))
        e.vx = -e.vx;
    else
        e.x = next;
    if (grounded) return;
    e.vy = Fixed::from_raw(e.vy.raw == 0 ? 0x10000 : std::min(e.vy.raw + kBrake, k.max_fall));
    const Fixed fallen = e.y + e.vy;
    for (int row = block_of(feet + 1); row <= block_of(fallen.to_int() + 1); ++row) {
        const int top = row * kBlockSize;
        if (top <= feet || !supported(level, k, e.x.to_int(), top - 1)) continue;
        e.y = Fixed::from_int(top - 1);
        e.vy = Fixed{};
        return;
    }
    e.y = fallen;
    if (e.y.to_int() > level.height * kBlockSize + 64) e.state = Enemy::State::kGone;
}

void sneak(const World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    if (e.stage == kShySliding) {
        slide_away(e, level, k);
        return;
    }
    const int dx = w.x.to_int() - e.x.to_int();
    const int distance = dx < 0 ? -dx : dx;
    if (e.side != 0 && (distance > k.param[kShyFar] ||
                        (distance <= k.param[kShyNear] && (dx > 0 ? w.vx < Fixed{} : w.vx > Fixed{}))))
        e.side = 0;
    if (e.side == 0) {
        e.right = dx > 0;
        const bool watched = w.facing_left == (dx > 0);  // to the left when he stands right of it
        if (distance <= k.param[kShyNear] && watched) {
            e.stage = 1;
            set_pose(e, EnemyAction::kAttack);
            return;
        }
    }
    e.stage = 0;
    const bool was_right = e.right;
    walk(e, level, k);
    if (e.right != was_right) e.side = 1;
    set_pose(e, EnemyAction::kWalk);
}

// Enemy::stage of a flying machine's pilot, on their own after jumping out (0x355E2); the machine itself is 0 or 1.
enum PilotStage : uint8_t { kPilotAloft = 2, kPilotAfoot };
constexpr uint16_t kPilotDieTicks = 297;  // the one-shot animation at 0x34CAE

bool pilot(const Enemy& e, const EnemyKind& k) { return k.style == EnemyStyle::kPathFlyer && e.stage >= kPilotAloft; }

void hit(Enemy& e, const EnemyKind& k) {
    if ((k.flags & kStompImmune) != 0) return;
    if (k.style == EnemyStyle::kHead) {  // it flinches without stopping
        if (e.attack_timer != 0) return;
        if (--e.hits == 0)
            die(e, k);
        else
            e.attack_timer = static_cast<uint16_t>(k.param[kHeadFlash]);
        return;
    }
    if (k.style == EnemyStyle::kGuard) {
        if (e.stage == kShieldUp || e.stage == kShieldLow) {  // the shield takes it
            ++e.deflects;
            return;
        }
        if (e.stage == kShotDown) return;
        if (e.stage == kVaulting || e.stage == kKnockedDown) {  // in the air a blow stops it where it is (0x3D8BC)
            e.stage = --e.hits == 0 ? kShotDown : kKnockedDown;
            e.vy = Fixed::from_raw(k.param[kGuardKnock]);
        } else if (--e.hits == 0) {
            die(e, k);
        } else if (e.falling) {
            e.vy = Fixed::from_raw(k.param[kGuardKnock]);
        } else {
            e.state = Enemy::State::kStunned;
            e.timer = k.hurt_ticks;
            set_pose(e, EnemyAction::kHurt);
        }
        return;
    }
    if (k.style == EnemyStyle::kFace) {  // counted here, acted on in face_step
        if (e.stage == 0 && e.step <= face_blows(true)) ++e.step;  // face_step knows how many it takes
        return;
    }
    if (k.style == EnemyStyle::kDropper) {  // in the air the blow only bounces off
        if (e.stage == kLying) die(e, k);
        return;
    }
    if (k.style == EnemyStyle::kBounder) {
        if (e.stage != kResting) return;
        if (--e.hits == 0) {
            die(e, k);
        } else {
            e.stage = kRecoiling;
            e.timer = static_cast<uint16_t>(k.param[kBoundRecoil]);
            set_pose(e, EnemyAction::kHurt);
        }
        return;
    }
    if (k.style == EnemyStyle::kSpikeBall) {
        die(e, k);
    } else if (k.style == EnemyStyle::kPouncer) {
        if (e.stage == kPatrolling) die(e, k);  // in the air the stomp only bounces
    } else if (k.style == EnemyStyle::kCharger) {
        if (e.stage == kRushing && k.param[kChargeArmoured] != 0) return;  // rushing: the stomp bounces off
        if (e.stage == kLeapingUp) {  // knocked back down; a last hit drops it dead
            if (--e.hits == 0) e.stage = kFallingDead;
            e.vy = Fixed::from_raw(3 << 15);
            return;
        }
        if (--e.hits > 0) {
            e.stage = kProwling;
            e.state = Enemy::State::kStunned;
            e.timer = k.hurt_ticks;
            e.attack_timer = static_cast<uint16_t>(k.param[kChargeCooldown]);
            e.pose = static_cast<uint8_t>(EnemyAction::kHurt);
            e.pose_age = 0;
        } else {
            die(e, k);
        }
    } else if (k.style == EnemyStyle::kSplitter) {
        if (e.stage == kWhole) {
            e.stage = kBurst;
        } else if (--e.hits == 0) {
            die(e, k);
        } else {
            e.state = Enemy::State::kStunned;
            e.timer = k.hurt_ticks;
            set_pose(e, EnemyAction::kHurt);
        }
    } else if (k.style == EnemyStyle::kPursuer || k.style == EnemyStyle::kHurler) {
        e.stage = 0;
        if (--e.hits == 0) {
            die(e, k);
        } else {
            e.state = Enemy::State::kStunned;
            e.timer = k.hurt_ticks;
            e.pose = static_cast<uint8_t>(EnemyAction::kHurt);
            e.pose_age = 0;
        }
    } else if (k.style == EnemyStyle::kBouncer || k.style == EnemyStyle::kArcher) {
        die(e, k);
    } else if (k.style == EnemyStyle::kTurret) {
        if (--e.hits == 0) {
            die(e, k);
        } else {
            e.state = Enemy::State::kStunned;
            e.timer = k.hurt_ticks;
            e.side = 0;
            e.pose = static_cast<uint8_t>(EnemyAction::kHurt);
            e.pose_age = 0;
        }
    } else if (k.style == EnemyStyle::kNest) {
        die(e, k);
    } else if (k.style == EnemyStyle::kThrower) {
        if (--e.hits > 0) {
            set_stage(e, kFlinching, k.hurt_ticks, EnemyAction::kHurt);
        } else {
            set_stage(e, kTransforming, k.die_ticks, EnemyAction::kDie);
        }
    } else if (k.style == EnemyStyle::kHopper) {
        hit_hopper(e, k);
    } else if (k.style == EnemyStyle::kBat) {
        die(e, k);
    } else if (k.style == EnemyStyle::kPathFlyer) {
        if (pilot(e, k)) {  // one blow: in the air they drop out of the picture, on foot they lie where they are
            die(e, k);
            e.timer = kPilotDieTicks;
            e.vx = Fixed{};
            e.vy = Fixed{};
            return;
        }
        if (--e.hits == 0) {
            die(e, k);
        } else {  // the first hit breaks its cover and knocks it down
            e.stage = 1;
            set_pose(e, EnemyAction::kWalkFast);
            e.vy = Fixed::from_raw(k.param[kPfKnock]);
            e.goal_y = Fixed{};
            e.acc_y = 0xC00;
        }
    } else if (k.style == EnemyStyle::kFlyer) {
        if (--e.hits == 0) die(e, k);
    } else if (--e.hits > 0) {
        e.state = Enemy::State::kStunned;
        e.timer = k.hurt_ticks;
        if ((k.flags & kStopsWhenHit) != 0) e.stopped = true;
    } else {
        e.state = Enemy::State::kDying;
        e.timer = k.die_ticks;
    }
}

// An enemy or a shot has touched the player: the hit is taken on the next frame.
void strike_player(World& w) {
    if (!diamond_shields(w)) w.struck = true;
}

void hurt_player(World& w, const Level& level) {
    if (w.hacks.invincible || w.hurt_timer != 0 || w.change_age < w.change_length) return;
    w.events |= kEventHurt;
    w.was_hit = true;
    if (w.health <= 1) {
        if (w.helmet != 0) {
            // The helmet takes the blow and is lost (0xB786: the helmet is cleared instead of dying).
            set_helmet(w, level, 0);
            w.hurt_timer = level.invulnerable_ticks;
            return;
        }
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
    const int tall = w.crouching ? p.crouch_height : standing_height(p, w.helmet);
    const int px = w.x.to_int(), py = w.y.to_int();
    return px + half > left && px - half < left + width && py > top && py - tall < top + height;
}

// The attack cannot be stomped: touching it always hurts.
void touch_attack(World& w, const Level& level, const Enemy& e, const EnemyKind& k) {
    // The box is given facing left.
    const int centre = e.x.to_int() + (e.right ? k.reach : -k.reach);
    const int left = e.right ? centre - k.attack_x - k.attack_w : centre + k.attack_x;
    if (overlaps(w, level, left, e.y.to_int() + k.attack_y, k.attack_w, k.attack_h)) strike_player(w);
}

// Adds a projectile; `box` is given facing left and turned when `right`.
void shoot(World& w, uint8_t kind, uint8_t look, bool mirrored, bool right, int x, int y, int32_t vx, int32_t vy,
           int box_x, int box_y, int box_w, int box_h) {
    if (w.shots.size() >= kMaxShots) return;
    Shot s;
    s.kind = kind;
    s.look = look;
    s.mirrored = mirrored;
    s.box_x = static_cast<int16_t>(right ? -box_x - box_w : box_x);
    s.box_y = static_cast<int16_t>(box_y);
    s.box_w = static_cast<int16_t>(box_w);
    s.box_h = static_cast<int16_t>(box_h);
    s.x = Fixed::from_int(x);
    s.y = Fixed::from_int(y);
    s.vx = Fixed::from_raw(right ? vx : -vx);
    s.vy = Fixed::from_raw(vy);
    w.shots.push_back(s);
}

void spit(World& w, const Enemy& e, const EnemyKind& k) {
    const uint32_t period = e.pace == 2 ? k.shot_period_fast : k.shot_period;
    if (k.shot_period == 0 || e.age % period != k.shot_delay) return;
    shoot(w, e.kind, static_cast<uint8_t>(EnemyAction::kEffect), e.right, e.right,
          e.x.to_int() + (e.right ? k.shot_dx : -k.shot_dx), e.y.to_int() + k.shot_dy, k.shot_speed, 0, k.shot_x,
          k.shot_y, k.shot_w, k.shot_h);
}

void throw_projectile(World& w, const Enemy& e, const EnemyKind& k) {
    shoot(w, e.kind, static_cast<uint8_t>(EnemyAction::kEffect), e.head_right, e.head_right,
          e.x.to_int() + (e.head_right ? k.shot_dx : -k.shot_dx), e.y.to_int() + k.shot_dy, k.shot_speed, 0, k.shot_x,
          k.shot_y, k.shot_w, k.shot_h);
}

void patrol_and_throw(World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    const int turn = k.param[kThrowTurnStep];
    switch (e.stage) {
        case kPatrol: {
            walk(e, level, k);
            if (e.pace == 0) e.head_right = e.right;
            const uint32_t age = ++e.age;
            if (k.shot_period == 0 || e.falling || age % k.shot_period != k.shot_delay) break;
            // Below the fastest pace it takes its chance: one head cycle in two (0x3C55E).
            if (e.pace < 2 && ((w.rng.next() >> 8) & 1) != 0) break;
            const bool player_right = w.x > e.x;
            if (e.pace == 0 || player_right == e.head_right) {
                set_stage(e, kThrowing, static_cast<uint16_t>(k.param[kThrowPose]), EnemyAction::kAttack);
                e.pose_age = static_cast<uint16_t>(3 * turn);  // already looking: straight to the throw
            } else {
                set_stage(e, kTurningHead, static_cast<uint16_t>(3 * turn), EnemyAction::kAttack);
            }
            break;
        }
        case kTurningHead:
            if (e.timer == turn) e.head_right = !e.head_right;
            if (--e.timer == 0) {
                e.stage = kThrowing;
                e.timer = static_cast<uint16_t>(k.param[kThrowPose]);
            }
            break;
        case kThrowing:
            if (k.param[kThrowPose] - e.timer == k.param[kThrowRelease]) throw_projectile(w, e, k);
            if (--e.timer == 0) set_stage(e, kPatrol, 0, EnemyAction::kWalk);
            break;
        case kFlinching:
            if (--e.timer == 0) set_stage(e, kPatrol, 0, EnemyAction::kWalk);
            break;
        case kTransforming:
            if (--e.timer == 0) set_stage(e, kFleeing, 0, EnemyAction::kWalkFast);
            break;
        case kFleeing: {
            walk(e, level, k);
            const int seen_x = e.x.to_int() - w.camera_x.to_int(), seen_y = e.y.to_int() - w.camera_y.to_int();
            if (seen_x < -128 || seen_x > 448 + w.beyond() || seen_y < -128 || seen_y > 352) e.state = Enemy::State::kGone;
            break;
        }
        default: break;
    }
}

// Embers and sparks of all fireballs together: there is one count for them (0xFFFFFB44).
bool fireball_leftover_free(const World& w, const Level& level, const EnemyKind& k) {
    size_t alive = 0;
    for (const Shot& s : w.shots)
        alive += s.life != 0 && level.enemy_kinds[s.kind].style == EnemyStyle::kSpikeBall ? 1u : 0u;
    return alive < static_cast<size_t>(k.param[kSpikeEmberMax]) && w.shots.size() < kMaxShots;
}

// Leaves an ember on the floor under the ball, if that is flat and there are not too many.
void ember(World& w, const Level& level, const EnemyKind& k, uint8_t kind, int x, int floor_y) {
    if (k.param[kSpikeEmberLook] == 0 || !fireball_leftover_free(w, level, k)) return;
    for (const int dx : {-8, 0, 8})
        if (!ground_at(level, x + dx, floor_y)) return;
    shoot(w, kind, static_cast<uint8_t>(EnemyAction::kAttack), false, false, x, floor_y - 1, 0, 0,
          k.param[kSpikeEmberBox], k.param[kSpikeEmberBox + 1], k.param[kSpikeEmberBox + 2],
          k.param[kSpikeEmberBox + 3]);
    w.shots.back().life = static_cast<uint16_t>(k.param[kSpikeEmberLife]);
}

// The flame the burning walker leaves on the floor at its feet (0x3A63C): only on three solid cells, and only so many
// at once.
void leave_flame(World& w, const Level& level, const Enemy& e) {
    const EnemyKind& k = level.enemy_kinds[e.kind];
    const int x = e.x.to_int(), floor_y = (e.y.to_int() + kBlockSize) & ~(kBlockSize - 1);
    size_t alive = 0;
    for (const Shot& s : w.shots) alive += s.life != 0 && level.enemy_kinds[s.kind].kind == kStalker ? 1u : 0u;
    if (alive >= static_cast<size_t>(k.param[kFireMax]) || w.shots.size() >= kMaxShots) return;
    for (int column = block_of(x - 14), i = 0; i < 3; ++i)
        if (level.shape_at(column + i, block_of(floor_y + kBlockSize / 2)) != Shape::kSolid) return;
    shoot(w, e.kind, static_cast<uint8_t>(EnemyAction::kEffect), false, false, x, floor_y, 0, 0, k.param[kFireBox],
          k.param[kFireBox + 1], k.param[kFireBox + 2], k.param[kFireBox + 3]);
    w.shots.back().life = static_cast<uint16_t>(k.param[kFireLife]);
}

// Walks after the player and, every so often, throws an orb if its last one is gone.
void hurl(World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    const auto index = static_cast<uint16_t>(&e - w.enemies.data());
    if (e.stage == 1) {
        ++e.timer;
        set_pose(e, EnemyAction::kAttack);
        if (e.timer == k.param[kHurlRelease]) {
            shoot(w, e.kind, static_cast<uint8_t>(EnemyAction::kEffect), false, e.right,
                  e.x.to_int() + (e.right ? k.param[kHurlDx] : -k.param[kHurlDx]), e.y.to_int() + k.param[kHurlDy],
                  k.param[kHurlVx], 0, k.param[kHurlBoxX], k.param[kHurlBoxY], k.param[kHurlBoxW],
                  k.param[kHurlBoxH]);
            if (!w.shots.empty()) {
                w.shots.back().guide = Shot::kOrb;
                w.shots.back().owner = index;
            }
        }
        if (e.timer >= k.param[kHurlPose]) e.stage = 0;
        return;
    }
    const int dx = w.x.to_int() - e.x.to_int();
    const int distance = dx < 0 ? -dx : dx;
    if (distance > k.param[kHurlNear]) {
        if (e.side != 0 && distance >= k.param[kHurlFar]) e.side = 0;
        if (e.side == 0) e.right = dx > 0;
    }
    if (!e.falling && --e.turn_timer == 0) {  // it counts on the ground only; no timed turns: the counter is free
        e.turn_timer = static_cast<uint16_t>(k.param[kHurlEvery]);
        const bool flying = std::any_of(w.shots.begin(), w.shots.end(),
                                        [&](const Shot& s) { return s.guide == Shot::kOrb && s.owner == index && s.box_w != 0; });
        if (!flying) {
            e.right = dx > 0;
            e.stage = 1;
            e.timer = 0;
            set_pose(e, EnemyAction::kAttack);
            return;
        }
    }
    const bool was_right = e.right;
    walk(e, level, k);
    if (e.right != was_right) e.side = 1;  // a wall
    set_pose(e, e.pace != 0 ? EnemyAction::kWalkFast : EnemyAction::kWalk);
}

void bounce_off(World& w, int32_t speed, Fixed prev_x, Fixed prev_y) {
    w.cues.push_back(0x4C);  // the sound of landing on an enemy (0xB6A8)
    w.bounce = speed;
    w.bounce_x = prev_x;
    w.bounce_y = prev_y;
}

// Has a falling player entered something of an enemy's (moving at evx, evy) through its top? Faces are judged by the
// velocity relative to it: undoing the overlap vertically takes less time than undoing it horizontally.
bool from_above(const World& w, const Level& level, Fixed evx, Fixed evy, int left, int right, int top) {
    const int32_t rel_x = w.vx.raw - evx.raw, rel_y = w.vy.raw - evy.raw;
    if (w.on_ground || w.vy < Fixed{} || rel_y <= 0) return false;  // falling, from its first frame
    const int half = w.crouching ? level.physics.crouch_half_width : level.physics.half_width;
    const int px = w.x.to_int();
    const int64_t depth_y = w.y.to_int() - top;
    const int64_t depth_x = rel_x <= 0 ? right - (px - half) : (px + half) - left;
    const int64_t vx = rel_x < 0 ? -int64_t{rel_x} : rel_x;
    return vx == 0 || depth_y * vx < depth_x * rel_y;
}

// A guided shot meeting the player: a stomp takes it down, anything else hurts.
// An orb of a boss (0x3A1E0) and the last boss's little head (0x37BC6) pop when struck down; other shots just go.
void pop(Shot& s) {
    if (s.guide != Shot::kOrbTrap && s.guide != Shot::kSpit) {
        s.box_w = 0;
        return;
    }
    const bool orb = s.guide == Shot::kOrbTrap;
    s.look = static_cast<uint8_t>(orb ? EnemyAction::kDie : EnemyAction::kHeadFast);
    s.owner = orb ? 4 : 40;
    s.guide = Shot::kPopping;
    s.age = 0;
    s.vx = s.vy = Fixed{};
}

void meet_guided(World& w, const Level& level, Shot& s, bool spent) {
    const int left = s.x.to_int() + s.box_x, top = s.y.to_int() + s.box_y;
    if (w.dead || !overlaps(w, level, left, top, s.box_w, s.box_h)) return;
    w.touching = true;  // the one-stomp-per-touch rule holds for these too (0x1C30)
    if (!w.touched_before && from_above(w, level, s.vx, s.vy, left, left + s.box_w, top)) {  // stomped
        // The same bounce as off an enemy: it takes hold at the start of the next frame.
        bounce_off(w, level.stomp_speed, w.x - w.vx, w.y - w.vy);
        pop(s);
    } else {
        strike_player(w);
        if (spent) s.box_w = 0;
    }
}

// Moves a boss along its script, whatever is in the way.
void follow_script(Enemy& e, const Level& level, size_t base) {
    const std::vector<int32_t>& script = level.scripts;
    const int legs = base < script.size() ? std::clamp<int>(script[base], 0, 255) : 0;
    if (--e.turn_timer == 0 && legs != 0 && base + 3 * static_cast<size_t>(legs) < script.size()) {
        const size_t at = base + 1 + 3 * static_cast<size_t>(e.step % legs);
        e.turn_timer = static_cast<uint16_t>(std::clamp<int32_t>(script[at], 1, 0xFFFF));
        e.vx = Fixed::from_raw(script[at + 1]);
        e.vy = Fixed::from_raw(script[at + 2]);
        e.step = static_cast<uint8_t>((e.step + 1) % legs);
    }
    e.x += e.vx;
    e.y += e.vy;
}

// The column of a boss moves with the heads. When the last of them dies its pieces fly off (drawn from `timer`).
void pillar_step(const World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    if (e.stage == 0) {
        follow_script(e, level, static_cast<size_t>(k.param[kPillarScript]));
        for (const Enemy& other : w.enemies)
            if (level.enemy_kinds[other.kind].style == EnemyStyle::kHead && other.state == Enemy::State::kWalking)
                return;
        e.stage = 1;
        e.timer = 0;
        return;
    }
    if (++e.timer >= 300) e.state = Enemy::State::kGone;  // long out of sight
}

enum FaceJaw : uint8_t { kJawIdle, kJawSlow, kJawFast };

int face_jaw_length(const EnemyKind& k, uint8_t jaw) {
    const auto p = [&](int i) { return k.param[static_cast<size_t>(kFaceJaw + i)]; };
    const int idle = p(0) + p(1) + p(2);
    return jaw == kJawIdle ? idle : jaw == kJawSlow ? p(3) + idle : p(4) + p(5) + p(6) + p(7);
}

Shot face_shot(const EnemyKind& k, uint8_t kind, uint8_t guide, EnemyAction look, int box, Fixed x, Fixed y) {
    Shot s;
    s.kind = kind;
    s.guide = guide;
    s.look = static_cast<uint8_t>(look);
    s.x = x;
    s.y = y;
    s.box_x = static_cast<int16_t>(k.param[static_cast<size_t>(box)]);
    s.box_y = static_cast<int16_t>(k.param[static_cast<size_t>(box + 1)]);
    s.box_w = static_cast<int16_t>(k.param[static_cast<size_t>(box + 2)]);
    s.box_h = static_cast<int16_t>(k.param[static_cast<size_t>(box + 3)]);
    return s;
}

// An eye drops out of its socket and a little face looks out of it.
void face_lose_eye(World& w, Enemy& e, const Level& level, const EnemyKind& k, int eye) {
    const bool left = eye < kFaceEyes / 2;
    const Fixed x = e.x + Fixed::from_int(left ? -kFaceEyeDx : kFaceEyeDx);
    const Fixed y = e.y + Fixed::from_int(kFaceEyeTop + kFaceEyeStep * (eye % (kFaceEyes / 2)));
    e.attack_timer = static_cast<uint16_t>(k.param[kFacePeek]);
    if (w.shots.size() < kMaxShots) {
        Shot s = face_shot(k, e.kind, Shot::kPeek, EnemyAction::kHead, kFaceSpitBox, x, y);
        s.owner = static_cast<uint16_t>(k.param[kFacePeek]);  // how long it stays
        w.shots.push_back(s);
    }
    for (size_t i = 0; i < level.enemy_kinds.size(); ++i) {
        if (level.enemy_kinds[i].kind != kBossParts || w.shots.size() >= kMaxShots) continue;
        Shot s = face_shot(k, static_cast<uint8_t>(i), Shot::kEyeball, EnemyAction::kWalk, kFaceSpitBox, x, y);
        s.vx = Fixed::from_raw(w.x >= x ? -0x7FFF : 0x7FFF);  // away from the player
        s.vy = Fixed::from_int(-4);
        s.owner = 0xBB8;
        w.shots.push_back(s);
    }
}

// The last boss: it closes in on the player through everything, and spits from its mouth.
void face_step(World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    // It comes to life two frames after the level starts (measured).
    if (e.turn_timer < 2) {
        ++e.turn_timer;
        e.pose_age = 0;
        return;
    }
    const bool two = w.partner.has_value();
    while (e.side < std::min<int>(e.step, face_blows(two))) {
        const int eye = face_blow_eye(k, e.side, two);
        ++e.side;
        if (eye >= 0 && eye < kFaceEyes && face_eye_hits(k, eye, e.side, two) == face_eye_lives(two))
            face_lose_eye(w, e, level, k, eye);
    }
    if (e.stage == 0 && e.step > face_blows(two)) {
        e.stage = 1;
        e.timer = static_cast<uint16_t>(k.param[kFaceShake]);
    }
    if (e.stage != 0 && --e.timer == 0) {
        if (e.stage == 2) {
            e.state = Enemy::State::kGone;
            return;
        }
        e.stage = 2;
        e.timer = static_cast<uint16_t>(k.param[kFaceBreak]);
    }
    e.vx = Fixed::from_raw(e.x > w.x ? -k.speed : k.speed);
    e.vy = Fixed::from_raw(e.y.to_int() + k.param[kFaceAnchor] > w.y.to_int() ? -k.param[kFaceRise] : k.param[kFaceFall]);
    if (e.step < k.param[kFaceSideAfter]) e.vx = Fixed{};
    if (e.attack_timer != 0) {
        --e.attack_timer;
        e.vx = e.vy = Fixed{};
    }
    e.x += e.vx;
    e.y += e.vy;
    if (e.stage != 0 || e.pose_age < face_jaw_length(k, e.pose)) return;
    if (w.shots.size() < kMaxShots)
        w.shots.push_back(face_shot(k, e.kind, Shot::kSpit, EnemyAction::kDie, kFaceSpitBox, e.x,
                                  Fixed::from_int((e.y - e.vy).to_int() + 31)));  // where the mouth was
    if (!w.shots.empty() && w.shots.back().guide == Shot::kSpit && w.shots.back().age == 0) w.shots.back().coast = 2;
    if (--e.hits == 0) e.hits = 10;  // every tenth mouthful starts the count again
    e.pose = e.hits >= 6 && e.hits < 10 ? kJawSlow : kJawFast;
    e.pose_age = 0;
}

void draw_near(Fixed& v, Fixed from, Fixed to, int32_t step) {
    v = Fixed::from_raw(v.raw + (from < to ? step : -step));
}

// A little head of the last boss, or what it fires. A shot it lets off goes to `fired`.
void face_fly(World& w, const Level& level, Shot& s, std::vector<Shot>& fired) {
    const EnemyKind& k = level.enemy_kinds[s.kind];
    s.mirrored = w.x >= s.x;
    if (s.coast != 0) {  // a new little head is still for two frames (compared)
        --s.coast;
        meet_guided(w, level, s, false);
        return;
    }
    ++s.age;
    int32_t accel = k.param[kFaceDartAccel];
    if (s.guide == Shot::kSpit) {
        const int grow = k.param[kFaceGrow], chase = k.param[kFaceChase];
        accel = k.param[kFaceAccel];
        if (s.age <= grow) {
            s.vy += Fixed::from_raw(k.param[kFaceGrowGravity]);
            accel = 0;
            if (s.age == grow) s.vy = Fixed{};
        } else if (s.age >= grow + chase) {
            if (s.age == grow + chase && (w.frame & 1) == 0) w.cues.push_back(kCueWorld | 0x57);
            s.vx = s.vy = Fixed{};
            accel = 0;
            s.look = static_cast<uint8_t>(EnemyAction::kAttack);
            if (s.age >= grow + chase + k.param[kFaceCharge]) {
                fired.push_back(face_shot(k, s.kind, Shot::kDart, EnemyAction::kEffect, kFaceDartBox,
                                          s.x + Fixed::from_int(s.mirrored ? 5 : -5), s.y + Fixed::from_int(8)));
                // it stays where it is for 50 frames and then shrinks away (0x37BFC); harmless here, unverified
                s.guide = Shot::kPopping;
                s.frame = 50;
                return;
            }
        }
    } else if (s.age >= k.param[kFaceDartLife]) {
        s.box_w = 0;
        return;
    }
    if (accel != 0 && !(s.guide == Shot::kSpit && s.age == k.param[kFaceGrow])) {
        // Whole pixels are compared, and level with the player counts as short of him.
        draw_near(s.vx, Fixed::from_int(s.x.to_int()), Fixed::from_int(w.x.to_int() + 1), accel);
        draw_near(s.vy, Fixed::from_int(s.y.to_int()), w.y, accel);  // w.y is one below his feet
    }
    s.x += s.vx;
    s.y += s.vy;
    meet_guided(w, level, s, false);
}

// The harmless leftovers of an eye.
void face_leftover(const World& w, const Level& level, Shot& s) {
    ++s.age;
    if (s.guide == Shot::kPeek) {
        if (s.age >= s.owner) s.box_w = 0;
        return;
    }
    s.vy += Fixed::from_raw(s.owner);
    s.x += s.vx;
    s.y += s.vy;
    const int dx = w.x.to_int() - s.x.to_int(), dy = w.y.to_int() - s.y.to_int();
    s.frame = static_cast<uint16_t>(dy > 4 ? (dx < -4 ? 3 : dx > 4 ? 5 : 4) : dy < -4 ? (dx < -4 ? 1 : dx > 4 ? 7 : 0)
                                                                                 : (dx < -8 ? 2 : 6));
    if (s.age >= 200 || s.y.to_int() > level.height * kBlockSize + 64) s.box_w = 0;
}

// The eyes of a head that has just died drop out (0x38CF2): up at 3 px/frame and apart, then down off the level.
void drop_eyes(World& w, const Level& level, const EnemyKind& k, const Enemy& was, const Enemy& now) {
    if (k.style != EnemyStyle::kHead || was.state == Enemy::State::kDying || now.state != Enemy::State::kDying) return;
    for (size_t i = 0; i < level.enemy_kinds.size(); ++i) {
        if (level.enemy_kinds[i].kind != kBossParts) continue;
        for (const int eye : {0, 5}) {
            if (w.shots.size() >= kMaxShots) return;
            const int dx = k.param[static_cast<size_t>(kHeadEyes + eye)];
            Shot s = face_shot(k, static_cast<uint8_t>(i), Shot::kEyeball, EnemyAction::kWalk, kFaceSpitBox,
                               now.x + Fixed::from_int(now.right ? -dx : dx), now.y + Fixed::from_int(k.param[kHeadEyeY]));
            s.vx = Fixed::from_raw(eye == 0 ? -0x4000 : 0x4000);
            s.vy = Fixed::from_int(-3);
            s.owner = 0x7D0;
            w.shots.push_back(s);
        }
        return;
    }
}

// A head of a boss: it follows its script whatever is in the way, and throws at a player level with it.
void head_step(World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    if (e.attack_timer != 0) --e.attack_timer;  // the flash of the last hit
    follow_script(e, level,
                  static_cast<size_t>(k.param[static_cast<size_t>(kHeadScripts + std::min<int>(e.pace, 2))]));
    if (e.stage == 0) {
        const int above = e.y.to_int() - (w.y.to_int() - 1);  // the original's player y is one less
        if (above >= 0 && above <= k.param[kHeadWatch]) {
            e.right = w.x >= e.x;
            e.stage = 1;
            e.timer = 0;
            set_pose(e, EnemyAction::kAttack);
        }
        return;
    }
    ++e.timer;
    constexpr int kHeadThrowLag = 2;  // the thrown thing appears two frames after the windup (compared)
    if (e.timer == k.param[kHeadThrowAt] + kHeadThrowLag && w.shots.size() < kMaxShots) {
        Shot s;
        s.kind = e.kind;
        s.look = static_cast<uint8_t>(EnemyAction::kEffect);
        s.guide = Shot::kBoomerang;
        s.heading = e.right ? 0 : 1;
        // Made at the windup, so from where the head was then, though it only shows two frames later.
        const Fixed back_x = Fixed::from_raw(e.vx.raw * kHeadThrowLag), back_y = Fixed::from_raw(e.vy.raw * kHeadThrowLag);
        s.x = e.x - back_x + Fixed::from_int(e.right ? k.param[kHeadShotDx] : -k.param[kHeadShotDx]);
        s.y = e.y - back_y;
        s.vx = Fixed::from_raw(e.right ? k.param[kHeadShotSpeed] : -k.param[kHeadShotSpeed]);
        s.box_x = static_cast<int16_t>(k.param[kHeadShotBox]);
        s.box_y = static_cast<int16_t>(k.param[kHeadShotBox + 1]);
        s.box_w = static_cast<int16_t>(k.param[kHeadShotBox + 2]);
        s.box_h = static_cast<int16_t>(k.param[kHeadShotBox + 3]);
        if (k.param[kHeadThrows] != 0) {
            s.guide = Shot::kOrbTrap;
            s.look = static_cast<uint8_t>(EnemyAction::kAttack);
            s.coast = static_cast<uint8_t>(k.param[kHeadShotFlight]);
            s.owner = static_cast<uint16_t>(&e - w.enemies.data());
            for (size_t i = 0; i < level.enemy_kinds.size(); ++i)
                if (level.enemy_kinds[i].kind == kBossParts) s.kind = static_cast<uint8_t>(i);
        }
        w.shots.push_back(s);
    }
    if (e.timer >= k.param[kHeadPose] + kHeadThrowLag) {
        e.stage = 0;
        set_pose(e, EnemyAction::kWalk);
    }
}

// It flies flat, loses speed until it turns back, and leaves at the edge of the level.
void boomerang(World& w, const Level& level, Shot& s) {
    ++s.age;
    int life = 400;
    int32_t back = 2000;
    if (s.kind < level.enemy_kinds.size()) {
        life = level.enemy_kinds[s.kind].param[kHeadShotLife];
        back = level.enemy_kinds[s.kind].param[kHeadShotBack];
    }
    s.x += s.vx;  // moved first, slowed after (0x3A24C)
    s.vx += Fixed::from_raw(s.heading != 0 ? back : -back);
    if (s.age >= life || s.x.to_int() <= 0 || s.x.to_int() > level.width * kBlockSize) {
        s.box_w = 0;
        return;
    }
    meet_guided(w, level, s, false);
}

// The orb of a boss: it flies, stops and stays in the way; a stomp or a power removes it.
void orb_trap(World& w, const Level& level, Shot& s) {
    ++s.age;
    if (s.owner >= w.enemies.size()) {
        s.box_w = 0;
        return;
    }
    const EnemyKind& k = level.enemy_kinds[w.enemies[s.owner].kind];
    if (s.age <= s.coast) {
        s.x += s.vx;
    } else if (s.look != static_cast<uint8_t>(EnemyAction::kEffect)) {
        s.look = static_cast<uint8_t>(EnemyAction::kEffect);
        s.box_x = static_cast<int16_t>(k.param[kHeadRestBox]);
        s.box_y = static_cast<int16_t>(k.param[kHeadRestBox + 1]);
        s.box_w = static_cast<int16_t>(k.param[kHeadRestBox + 2]);
        s.box_h = static_cast<int16_t>(k.param[kHeadRestBox + 3]);
    }
    if (s.age >= k.param[kHeadShotLife]) {
        s.box_w = 0;
        return;
    }
    meet_guided(w, level, s, false);
}

// The orb of a hurler: it steers for the player, bounces off the terrain and can be stomped. It goes when its owner
// does, or when it leaves the view.
void home_in(World& w, const Level& level, Shot& s) {
    const Enemy* owner = s.owner < w.enemies.size() ? &w.enemies[s.owner] : nullptr;
    if (owner == nullptr || (owner->state != Enemy::State::kWalking && owner->state != Enemy::State::kStunned)) {
        s.box_w = 0;
        return;
    }
    const EnemyKind& k = level.enemy_kinds[owner->kind];
    ++s.age;
    const int x = s.x.to_int(), y = s.y.to_int();
    if (ground_at(level, (s.x + s.vx).to_int(), y)) {
        s.vx = Fixed::from_raw(-s.vx.raw);
        s.coast = static_cast<uint8_t>(k.param[kHurlCoast]);
    } else {
        s.x += s.vx;
    }
    if (ground_at(level, x, (s.y + s.vy).to_int())) {
        s.vy = Fixed::from_raw(-s.vy.raw);
        s.coast = static_cast<uint8_t>(k.param[kHurlCoast]);
    } else {
        s.y += s.vy;
    }
    if (s.coast != 0) {
        --s.coast;
    } else {
        const int32_t pull = k.param[kHurlPull], most = k.param[kHurlMax];
        const auto steer = [&](Fixed& v, int off) {  // `off`: how far the orb is past its target
            if (off > 0) v = Fixed::from_raw(std::max(v.raw - pull, -most));
            else if (off < 0) v = Fixed::from_raw(std::min(v.raw + pull, most));
        };
        steer(s.vx, s.x.to_int() - w.x.to_int());
        steer(s.vy, s.y.to_int() - w.y.to_int() - k.param[kHurlAim]);
    }
    const int seen_x = s.x.to_int() - w.camera_x.to_int(), seen_y = s.y.to_int() - w.camera_y.to_int();
    if (seen_x < -64 || seen_x > 384 + w.beyond() || seen_y < -64 || seen_y > 288) {
        s.box_w = 0;
        return;
    }
    meet_guided(w, level, s, false);
}

// The heading (0 = right, counted anticlockwise) from an arrow towards a point dx, dy away.
int heading_to(const EnemyKind& k, int dx, int dy) {
    const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    const int ratio = ax == 0 ? 63 : 8 * ay / ax;
    if (ratio >= 63) return dy < 0 ? 6 : 21;
    const int steps = k.path[static_cast<size_t>(kArcherAngles + ratio)];
    if (dx > 0) return dy < 0 ? steps : 27 - steps;
    return dy < 0 ? 13 - steps : 14 + steps;
}

void set_heading(Shot& s, const EnemyKind& k, int heading) {
    s.heading = static_cast<uint8_t>(heading);
    s.vx = Fixed::from_raw(k.path[static_cast<size_t>(2 * heading)]);
    s.vy = Fixed::from_raw(k.path[static_cast<size_t>(2 * heading + 1)]);
    const int32_t look = k.path[static_cast<size_t>(kArcherFrames + heading)];
    s.frame = static_cast<uint16_t>(look & 0xFF);
    s.mirrored = look > 0xFF;
}

void steer_arrow(World& w, const Level& level, Shot& s) {
    const EnemyKind& k = level.enemy_kinds[s.kind];
    ++s.age;
    s.x += s.vx;
    s.y += s.vy;
    const int x = s.x.to_int(), y = s.y.to_int();
    const int seen_x = x - w.camera_x.to_int(), seen_y = y - w.camera_y.to_int();
    if (ground_at(level, x, y) || seen_x < -64 || seen_x > 384 + w.beyond() || seen_y < -64 || seen_y > 288) {
        s.box_w = 0;
        return;
    }
    if (--s.coast == 0) {
        s.coast = static_cast<uint8_t>(k.param[static_cast<size_t>(kArcherTurn) + s.owner]);
        const int target = heading_to(k, w.x.to_int() - x, w.y.to_int() - 16 - y);
        const int turn = target - s.heading;  // one step the shorter way round
        if (turn != 0) {
            const bool down = turn > 0 ? turn >= 14 : turn >= -14;
            set_heading(s, k, (s.heading + (down ? kHeadings - 1 : 1)) % kHeadings);
        }
    }
    meet_guided(w, level, s, true);
}

// An archer: it takes aim, shows the arrow it nocks through three poses, fires and rests.
void shoot_arrows(World& w, Enemy& e, const EnemyKind& k) {
    if (e.attack_timer != 0) {  // the first wait
        --e.attack_timer;
        return;
    }
    const int load = k.param[kArcherPose] + k.param[kArcherPose + 1] + k.param[kArcherPose + 2];
    if (e.timer == 0) {  // takes aim for the whole round
        e.side = w.y.to_int() - 16 < e.y.to_int() - 30 ? 1 : 0;
        e.right = w.x > e.x;
        set_pose(e, e.side != 0 ? EnemyAction::kWalkFast : EnemyAction::kWalk);
    }
    if (e.timer == load && w.shots.size() < kMaxShots) {
        const size_t at = static_cast<size_t>(kArcherOffsets + 6 * e.side);
        Shot s;
        s.kind = e.kind;
        s.look = static_cast<uint8_t>(EnemyAction::kEffect);
        s.guide = Shot::kArrow;
        s.owner = e.pace;  // of an arrow: the pace that sets how fast it turns
        s.coast = static_cast<uint8_t>(k.param[static_cast<size_t>(kArcherTurn) + e.pace]);
        s.box_x = static_cast<int16_t>(k.param[kArcherBoxX]);
        s.box_y = static_cast<int16_t>(k.param[kArcherBoxY]);
        s.box_w = static_cast<int16_t>(k.param[kArcherBoxW]);
        s.box_h = static_cast<int16_t>(k.param[kArcherBoxH]);
        s.x = e.x + Fixed::from_int(e.right ? -k.param[at] : k.param[at]);
        s.y = e.y + Fixed::from_int(k.param[at + 1]);
        set_heading(s, k, k.param[static_cast<size_t>(kArcherDirs + 2 * e.side + (e.right ? 1 : 0))]);
        w.shots.push_back(s);
    }
    e.timer = static_cast<uint16_t>(e.timer + 1 >= load + k.param[kArcherRest] ? 0 : e.timer + 1);
}

// Projectiles fly straight until they meet a wall or the player, or are well out of view.
void fly_shots(World& w, Level& level) {
    std::vector<Shot> fired;  // added afterwards: the list must not move while it is walked
    for (Shot& s : w.shots) {
        const StandIn minded(w, level, nearer_partner(w, s.x, s.y));  // it flies at, and hits, the closer of the two
        if (s.life != 0) {  // an ember or a flame: stays put, hurts, and burns out
            ++s.age;
            // A flame also goes as soon as it is out of the picture, and so do the leftovers of a fireball.
            const int seen_x = s.x.to_int() - w.camera_x.to_int(), seen_y = s.y.to_int() - w.camera_y.to_int();
            const EnemyKind& from = level.enemy_kinds[s.kind];
            if ((from.kind == kStalker || from.style == EnemyStyle::kSpikeBall) && (seen_x < -16 || seen_x > 336 + w.beyond() || seen_y < -16 || seen_y > 272))
                s.box_w = 0;
            if (!w.dead && overlaps(w, level, s.x.to_int() + s.box_x, s.y.to_int() + s.box_y, s.box_w, s.box_h))
                strike_player(w);
            if (s.age >= s.life) s.box_w = 0;
            continue;
        }
        if (diamond_slows(w) && (w.frame & 3u) != 0) {
            if (!w.dead && overlaps(w, level, s.x.to_int() + s.box_x, s.y.to_int() + s.box_y, s.box_w, s.box_h))
                strike_player(w);
            continue;
        }
        if (s.guide == Shot::kOrb) {
            home_in(w, level, s);
            continue;
        }
        if (s.guide == Shot::kOrbTrap) {
            orb_trap(w, level, s);
            continue;
        }
        if (s.guide == Shot::kBoomerang) {
            boomerang(w, level, s);
            continue;
        }
        if (s.guide == Shot::kArrow) {
            steer_arrow(w, level, s);
            continue;
        }
        if (s.guide == Shot::kSpit || s.guide == Shot::kDart) {
            face_fly(w, level, s, fired);
            continue;
        }
        if (s.guide == Shot::kPopping) {
            if (s.frame != 0) {  // a little head that has fired, still whole
                if (--s.frame == 0) {
                    s.look = static_cast<uint8_t>(EnemyAction::kHeadFast);
                    s.age = 10;  // the shrinking starts past its first picture
                    s.owner = 40;
                }
            } else if (++s.age >= s.owner) {
                s.box_w = 0;
            }
            continue;
        }
        if (s.guide == Shot::kPeek || s.guide == Shot::kEyeball) {
            face_leftover(w, level, s);
            continue;
        }
        s.x += s.vx;
        s.y += s.vy;
        ++s.age;
        const int left = s.x.to_int() + s.box_x, top = s.y.to_int() + s.box_y;
        const int cx = left + s.box_w / 2, cy = top + s.box_h / 2;
        const int seen_x = cx - w.camera_x.to_int(), seen_y = cy - w.camera_y.to_int();
        bool gone = cx < 0 || cx >= level.width * kBlockSize || seen_x < -128 || seen_x > 448 + w.beyond() || seen_y < -128 ||
                    seen_y > 352 || ground_at(level, cx, cy);
        if (!gone && !w.dead && overlaps(w, level, left, top, s.box_w, s.box_h)) {
            strike_player(w);
            gone = true;
        }
        if (gone) {
            const EnemyStyle from = level.enemy_kinds[s.kind].style;
            if (from == EnemyStyle::kTurret) add_turret_shells(w, s.kind, s.x, s.y);
            if (from == EnemyStyle::kBat) add_chip(w, Chip::Kind::kSplash, s.kind, s.x, s.y, 0, 0);
            s.box_w = 0;
        }
    }
    w.shots.erase(std::remove_if(w.shots.begin(), w.shots.end(), [](const Shot& s) { return s.box_w == 0; }),
                  w.shots.end());
    for (const Shot& s : fired)
        if (w.shots.size() < kMaxShots) w.shots.push_back(s);
}

enum FlyStage : uint8_t { kCruising, kAimSide, kAimDown, kAimDiagonal };

// Which shot would reach the player from here, or kCruising.
uint8_t aim(const World& w, const Enemy& e, const EnemyKind& k) {
    // The original compares its own y values: the player's is the lowest pixel of the body, one above ours.
    const int dx = w.x.to_int() - e.x.to_int(), dy = w.y.to_int() - 1 - e.y.to_int();
    const bool ahead = e.right ? dx >= 0 : dx < 0;
    const int away = dx < 0 ? -dx : dx;
    const int band = k.param[kFlyAimBand];
    if (dy >= 0 && ahead && dy <= away && dy >= away - band) return kAimDiagonal;
    if (dy >= 0 && dx > -band && dx <= band) return kAimDown;
    if (dy >= -k.param[kFlyLevelBand] && dy <= k.param[kFlyLevelBand] && ahead) return kAimSide;
    return kCruising;
}

void release(World& w, const Enemy& e, const EnemyKind& k) {
    const bool down = e.stage == kAimDown, diagonal = e.stage == kAimDiagonal;
    const size_t box = down ? kFlyDownBox : diagonal ? kFlyDiagonalBox : kFlySideBox;
    const int32_t speed = k.param[diagonal ? kFlyDiagonalSpeed : kFlyShotSpeed];
    const int shift = diagonal ? (e.right ? k.param[kFlyDiagonalShift] : -k.param[kFlyDiagonalShift]) : 0;
    const size_t before = w.shots.size();
    shoot(w, e.kind, static_cast<uint8_t>(EnemyAction::kHead), !e.right, e.right, e.x.to_int() + shift,
          e.y.to_int() - k.param[kFlyMuzzle], down ? 0 : speed, down || diagonal ? speed : 0, k.param[box],
          k.param[box + 1], k.param[box + 2], k.param[box + 3]);
    if (w.shots.size() > before) w.shots.back().frame = down ? 1 : diagonal ? 2 : 0;  // which picture of the bolt
}

void cruise(World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    const int32_t speed = e.pace == 2 ? k.fastest_speed : e.pace == 1 ? k.fast_speed : k.speed;
    const Fixed next = e.x + Fixed::from_raw(e.right ? speed : -speed);
    if (blocked(level, k, next.to_int(), e.y.to_int() - 6, e.right)) e.right = !e.right;
    else e.x = next;
    e.vx = Fixed::from_raw(e.right ? speed : -speed);

    if (e.stage == kCruising) {
        e.stage = aim(w, e, k);
        if (e.stage == kCruising) return;
        e.timer = static_cast<uint16_t>(k.param[kFlyWindUp]);
        set_pose(e, EnemyAction::kAttack);
    } else if (e.timer == 0 || --e.timer == 0) {
        release(w, e, k);
        e.stage = kCruising;
        set_pose(e, EnemyAction::kWalk);
    }
}

enum NestStage : uint8_t { kWaiting, kDripping, kDropFalling, kSplashing };
enum CrawlStage : uint8_t { kHatching, kCrawling };

// Waits a while, drips, lets the drop fall and splashes it; every few drops the puddle comes alive.
// Returns true when a creature is to hatch.
bool drip(const World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    switch (e.stage) {
        case kWaiting:
            if (--e.timer != 0) break;
            e.stage = kDripping;
            e.timer = static_cast<uint16_t>(k.param[kNestDripTicks]);
            e.pose = static_cast<uint8_t>(EnemyAction::kAttack);
            e.pose_age = 0;
            break;
        case kDripping:
            if (--e.timer != 0) break;
            e.stage = kDropFalling;
            e.drop_y = e.y;
            e.vy = Fixed{};
            break;
        case kDropFalling: {
            const int before = e.drop_y.to_int();
            e.drop_y += e.vy;
            e.vy += Fixed::from_raw(k.param[kNestGravity]);
            const int top = surface_between(level, e.x.to_int(), before + 1, e.drop_y.to_int() + 1);
            if (top >= 0) {
                e.floor_y = Fixed::from_int(top - 1);
                e.stage = kSplashing;
                e.timer = static_cast<uint16_t>(k.param[kNestSplashTicks]);
            } else if (e.drop_y.to_int() > level.height * kBlockSize) {
                e.stage = kWaiting;
                e.timer = 1;
            }
            break;
        }
        case kSplashing: {
            if (--e.timer != 0) break;
            // The wait depends on where the player is, as in the original, without its random part.
            e.stage = kWaiting;
            e.timer = static_cast<uint16_t>(((w.x.to_int() ^ static_cast<int>(w.frame & 0x3F)) & 0xFF) + 1);
            e.pose = static_cast<uint8_t>(EnemyAction::kWalk);
            if (e.side < k.param[kNestPuddleSteps]) {
                ++e.side;
                break;
            }
            e.side = 0;
            return true;
        }
        default: break;
    }
    return false;
}

// The turret's cycle. The lamp is kept in Enemy::side.
enum TurretStep : uint8_t {
    kRise, kGlow1, kGlow2, kGlow3, kGlow4, kGlow5, kFire, kCool, kSink, kRest, kRiseTurned, kPeeking, kSinkAgain,
    kRestAgain, kTurretSteps
};

void begin_step(Enemy& e, const EnemyKind& k, uint8_t step) {
    e.stage = step;
    int ticks = k.param[kTurretRise];
    EnemyAction pose = EnemyAction::kWalk;
    switch (step) {
        case kRiseTurned: e.right = !e.right; [[fallthrough]];
        case kRise: pose = EnemyAction::kWalkFast; break;
        case kSink:
        case kSinkAgain: pose = EnemyAction::kHeadFast; break;
        case kGlow1:
        case kGlow2:
        case kGlow3:
        case kGlow4:
        case kGlow5: ticks = k.param[static_cast<size_t>(kTurretGlow) + (step - kGlow1)]; break;
        case kFire:
            ticks = k.param[kTurretShotPose];
            pose = EnemyAction::kAttack;
            break;
        case kCool: ticks = k.param[kTurretAfterShot]; break;
        case kPeeking: ticks = k.param[kTurretPeek]; break;
        default:  // hidden: the last frame of sinking
            ticks = k.param[kTurretHidden];
            pose = EnemyAction::kHeadFast;
            break;
    }
    e.side = step == kGlow1 || step == kGlow3 || step == kGlow5 || step == kFire ? 1 : 0;
    e.timer = static_cast<uint16_t>(std::max(ticks, 1));
    e.pose = static_cast<uint8_t>(pose);
    e.pose_age = step == kRest || step == kRestAgain ? e.timer : 0;
}

// Only while fully out can it be hit, or touched.
bool out_of_hiding(const Enemy& e) { return e.stage >= kGlow1 && e.stage <= kCool ? true : e.stage == kPeeking; }

void turret(World& w, Enemy& e, const EnemyKind& k) {
    if (e.stage == kFire && k.param[kTurretShotPose] - e.timer == k.shot_delay)
        shoot(w, e.kind, static_cast<uint8_t>(EnemyAction::kEffect), e.right, e.right,
              e.x.to_int() + (e.right ? k.shot_dx : -k.shot_dx), e.y.to_int() + k.shot_dy, k.shot_speed, 0, k.shot_x,
              k.shot_y, k.shot_w, k.shot_h);
    if (--e.timer == 0) begin_step(e, k, static_cast<uint8_t>((e.stage + 1) % kTurretSteps));
}

// The box of a kind that faces the other way.
EnemyKind mirrored_box(const EnemyKind& k, bool right) {
    EnemyKind t = k;
    if (right) t.box_x = static_cast<int16_t>(-k.box_x - k.box_w);
    return t;
}

// A ball centred on (x, y): flies sideways, turns at walls, bounces on floors (keeping its speed) and ceilings
// (losing half of it); a slope turns it aside. As in the original, touching a surface only puts the ball
// against it; the speed turns round on the next frame, after gravity, so the ball gains height at every bounce.
void bounce(Enemy& e, const Level& level, const EnemyKind& k) {
    if (e.stage == kBallOnRise || e.stage == kBallOnFall) {
        // Off a slope (0x36012, 0x36032): the last step is taken back and the two speeds change places.
        e.vy += Fixed::from_raw(k.fall_accel);
        e.x -= e.vx;
        e.y -= e.vy;
        const int32_t sign = e.stage == kBallOnRise ? -1 : 1;
        const int32_t vx = e.vx.raw;
        e.vx = Fixed::from_raw(sign * e.vy.raw);
        e.vy = Fixed::from_raw(sign * vx);
        e.x += e.vx;
    } else {
        const Fixed next = e.x + e.vx;
        const int edge = next.to_int() + (e.vx > Fixed{} ? k.half : -k.half);
        if (edge < 0 || edge >= level.width * kBlockSize || ball_meets_wall(level, e, edge, k.half)) {
            e.vx = Fixed::from_raw(-e.vx.raw);
        } else {
            e.x = next;
        }
        e.vy += Fixed::from_raw(k.fall_accel);
        if (e.stage == kBallOnFloor) e.vy = Fixed::from_raw(-e.vy.raw);
        if (e.stage == kBallOnCeiling) e.vy = Fixed::from_raw(-(e.vy.raw / 2));
    }
    e.stage = kBallFree;
    const int before = e.y.to_int();
    e.y += e.vy;
    const int after = e.y.to_int(), x = e.x.to_int();
    const int slope = slope_contact(level, x - k.half, x + k.half, after + k.half, e.vx, e.vy);
    if (slope != 0) {
        e.stage = slope > 0 ? kBallOnRise : kBallOnFall;
    } else if (e.vy > Fixed{}) {
        // The bottom of the level holds it up too.
        const int end = level.height * kBlockSize;
        int top = ball_floor(level, e, before, after, k.half);
        if (top < 0 && after + k.half >= end) top = end;
        if (top >= 0) {
            e.y = Fixed::from_int(top - 1 - k.half);
            e.stage = kBallOnFloor;
        }
    } else if (e.vy < Fixed{} && solid_cell(level, x, after - k.half)) {
        e.y = Fixed::from_int((block_of(after - k.half) + 1) * kBlockSize + k.half);
        e.stage = kBallOnCeiling;
    }
}

// The player is ahead of it, higher up and no further above than away (a 45 degree cone).
bool in_cone(const World& w, const Enemy& e, const EnemyKind& k) {
    const int up = e.y.to_int() - (w.y.to_int() - 16), dx = w.x.to_int() - e.x.to_int();
    if (up <= 0) return false;
    const int range = k.param[static_cast<size_t>(kPounceRange) + e.pace];
    return e.right ? dx >= 0 && dx <= range && up <= dx : dx < 0 && dx >= -range && up <= -dx;
}

void leap(World& w, Enemy& e, int base) {
    const int r = static_cast<int>(w.rng.next() >> 8);
    e.stage = kLeaping;
    e.vy = Fixed::from_int(-(base + (r & 3)));
    const int sideways = base + ((r >> 2) & 3);
    e.vx = Fixed::from_int(e.right ? sideways : -sideways);
    e.pose = static_cast<uint8_t>(EnemyAction::kAttack);
    e.pose_age = 0;
}

void latch(World& w, Enemy& e, const EnemyKind& k) {
    w.latched = true;
    e.stage = kLatched;
    e.timer = static_cast<uint16_t>(k.param[kPounceShakes]);
    e.side = w.facing_left ? 1 : 0;
    e.pose = static_cast<uint8_t>(EnemyAction::kHurt);
    e.pose_age = 0;
}

void pounce(World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    switch (e.stage) {
        case kPatrolling:
            walk(e, level, k);
            if (!e.falling && in_cone(w, e, k)) leap(w, e, k.param[static_cast<size_t>(kPounceStrength) + e.pace]);
            break;
        case kLeaping:
        case kShakenOff: {
            // Flight: walls stop the sideways motion, ceilings the rise, a floor ends the leap.
            const Fixed next = e.x + e.vx;
            const bool right = e.vx > Fixed{};
            const int edge = next.to_int() + (right ? k.half - 1 : -k.half);
            if (edge < 0 || edge >= level.width * kBlockSize || ground_at(level, edge, e.y.to_int() - k.height / 2))
                e.vx = Fixed{};
            else
                e.x = next;
            const int before = e.y.to_int();
            e.y += e.vy;
            const int x = e.x.to_int(), after = e.y.to_int();
            if (e.vy > Fixed{}) {
                const int top = surface_between(level, x, before + 1, after + 1);
                if (top >= 0) {
                    e.y = Fixed::from_int(top - 1);
                    e.vx = Fixed{};
                    e.vy = Fixed{};
                    e.stage = kPatrolling;
                    e.falling = false;
                    e.pose = static_cast<uint8_t>(EnemyAction::kWalk);
                    break;
                }
            } else if (e.vy < Fixed{} && ground_at(level, x, after - k.height)) {
                e.vy = Fixed{};
            }
            e.vy += Fixed::from_raw(k.fall_accel);
            if (after > level.height * kBlockSize + 64) e.state = Enemy::State::kGone;
            break;
        }
        case kLatched: {
            const bool facing = w.facing_left;
            if (static_cast<uint8_t>(facing ? 1 : 0) != e.side) {  // the player turned
                e.side = facing ? 1 : 0;
                --e.timer;
            }
            const int dx = k.param[kPounceRideDx];
            e.x = Fixed::from_int(w.x.to_int() + (e.right ? -dx : dx));
            e.y = Fixed::from_int(w.y.to_int() + k.param[kPounceRideDy]);
            if (e.timer == 0 || w.dead) {
                w.latched = false;
                leap(w, e, 2);
                e.stage = kShakenOff;  // still on the player: it would cling again on this very frame
            }
            break;
        }
        default: break;
    }
}

// The spark a fireball leaves where it came off a slope (0x32D16, 0x32DD2): on the slope behind it, if the cell there
// is that slope. `rise`: the slope goes up to the right.
void spark(World& w, const Level& level, const EnemyKind& k, const Enemy& e, bool rise) {
    if (k.param[kSpikeEmberLook] == 0 || !fireball_leftover_free(w, level, k)) return;
    int x = e.x.to_int() - (e.vx.raw >> 16);
    if (e.right) x += rise ? -k.box_x : k.box_x;
    const int below = e.y.to_int() - (e.vy.raw >> 16) + k.box_y + k.box_h;
    if (level.shape_at(block_of(x), block_of(below)) != (rise ? Shape::kSlopeUpRight : Shape::kSlopeUpLeft)) return;
    const int top = block_of(below) * kBlockSize, in = x - block_of(x) * kBlockSize;
    shoot(w, e.kind, static_cast<uint8_t>(EnemyAction::kEffect), rise, false, rise ? x + 2 : x - 2,
          top + (rise ? kBlockSize - 1 - in : in) - 2, 0, 0, k.param[kSpikeSparkBox], k.param[kSpikeSparkBox + 1],
          k.param[kSpikeSparkBox + 2], k.param[kSpikeSparkBox + 3]);
    w.shots.back().life = static_cast<uint16_t>(k.param[kSpikeEmberLife]);
}

// The picture follows the direction of flight (0x32F3E): nine angles from straight up to straight down, mirrored when
// flying left, each with two pictures that alternate every 5 frames.
void aim_fireball(Enemy& e, const EnemyKind& k) {
    const int vx = e.vx.raw >> 8, vy = e.vy.raw >> 8;
    int tilt = 4;  // straight up or down
    if (vx != 0) {
        const int angle = ((vy < 0 ? -vy : vy) << 3) / (vx < 0 ? -vx : vx);
        if (angle < 64) {
            tilt = 0;
            for (int i = 0; i < 3; ++i) tilt += angle >= k.param[static_cast<size_t>(kSpikeTilt + i)] ? 1 : 0;
        }
    }
    e.right = vx < 0;  // mirrored: this art faces right
    const int direction = vy < 0 ? 4 - tilt : 4 + tilt;
    e.pose_age = static_cast<uint16_t>((2 * direction + e.timer / 5 % 2) * 5);
    ++e.timer;
}

// Bounces with a little randomness; a floor bounce lets it rise at most `cap` fast and leaves an ember, a slope turns
// it aside as it does the ball, and leaves a spark.
void spike_ball(World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    // A fireball that was placed inside a wall flies out of it.
    const bool buried = ground_at(level, e.x.to_int(), e.y.to_int());
    if (e.stage == kBallOnRise || e.stage == kBallOnFall) {
        // (0x32D16, 0x32DD2): the last step is taken back and the two speeds change places.
        const bool rise = e.stage == kBallOnRise;
        e.vy += Fixed::from_raw(k.fall_accel);
        e.x -= e.vx;
        e.y -= e.vy;
        const int32_t sign = rise ? -1 : 1;
        const int32_t vx = e.vx.raw;
        e.vx = Fixed::from_raw(sign * e.vy.raw);
        e.vy = Fixed::from_raw(sign * vx);
        spark(w, level, k, e, rise);
        e.x += e.vx;
    } else {
        const Fixed next = e.x + e.vx;
        const int edge = next.to_int() + (e.vx > Fixed{} ? k.half : -k.half);
        if (edge < 0 || edge >= level.width * kBlockSize || (!buried && ball_meets_wall(level, e, edge, k.half))) {
            e.vx = Fixed::from_raw(-e.vx.raw);
        } else {
            e.x = next;
        }
        e.vy += Fixed::from_raw(k.fall_accel);
        // As with the ball, the speed turns round on the frame after the touch. The same rule serves floors and
        // ceilings: reverse, plus a little noise.
        if (e.stage != kBallFree) {
            const int noise = static_cast<int8_t>((w.rng.next() ^ static_cast<uint32_t>(w.camera_x.to_int())) & 0xFF) * 128;
            int32_t v = -(e.vy.raw + noise);
            if (v < 0) v = std::max(v, k.param[kSpikeBounceCap]);
            e.vy = Fixed::from_raw(v);
        }
    }
    e.stage = kBallFree;
    const int before = e.y.to_int();
    e.y += e.vy;
    const int after = e.y.to_int(), x = e.x.to_int();
    const int slope = buried ? 0 : slope_contact(level, x - k.half, x + k.half, after + k.half, e.vx, e.vy);
    if (slope != 0) {
        e.stage = slope > 0 ? kBallOnRise : kBallOnFall;
    } else if (e.vy > Fixed{}) {
        const int top = buried ? -1 : ball_floor(level, e, before, after, k.half);
        if (top >= 0) {
            e.y = Fixed::from_int(top - 1 - k.half);
            e.stage = kBallOnFloor;
            ember(w, level, k, e.kind, x + 2 * (e.vx.raw >> 16), top);
        }
    } else if (e.vy < Fixed{} && !buried && solid_cell(level, x, after - k.half)) {
        e.stage = kBallOnCeiling;
    }
    aim_fireball(e, k);
    if (after > level.height * kBlockSize + 64) e.state = Enemy::State::kGone;
}

// Surfaces in quarter turns: the direction away from them.
constexpr int kOutX[4] = {0, -1, 0, 1};  // floor, right wall, ceiling, left wall
constexpr int kOutY[4] = {-1, 0, 1, 0};

// Moves one pixel along the surface, going round inner and outer corners.
void crawl_pixel(Enemy& e, const Level& level) {
    const int nx = kOutX[e.side], ny = kOutY[e.side];
    const int sense = e.right ? 1 : -1;
    const int tx = -ny * sense, ty = nx * sense;  // direction of travel
    int x = e.x.to_int(), y = e.y.to_int();
    if (ground_at(level, x + tx, y + ty)) {  // a wall ahead: climb it
        e.side = static_cast<uint8_t>((e.side + (e.right ? 3 : 1)) & 3);
        return;
    }
    x += tx;
    y += ty;
    if (!ground_at(level, x - nx, y - ny)) {  // the surface ends: round the corner
        e.side = static_cast<uint8_t>((e.side + (e.right ? 1 : 3)) & 3);
        x -= nx;
        y -= ny;
    }
    e.x = Fixed::from_int(x);
    e.y = Fixed::from_int(y);
}

void crawl(const World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    if (e.stage == kHatching) {
        if (--e.timer == 0) {
            e.stage = kCrawling;
            e.pose = static_cast<uint8_t>(EnemyAction::kWalk);
            e.pose_age = 0;
        }
        return;
    }
    // vx accumulates the fraction of a pixel.
    e.vx += Fixed::from_raw(k.param[kNestCrawlSpeed] * (e.pace + 1));
    while (e.vx >= Fixed::from_int(1)) {
        e.vx -= Fixed::from_int(1);
        crawl_pixel(e, level);
    }
    // Out of view they are gone.
    const int seen_x = e.x.to_int() - w.camera_x.to_int(), seen_y = e.y.to_int() - w.camera_y.to_int();
    if (seen_x < -32 || seen_x > 352 + w.beyond() || seen_y < -32 || seen_y > 256) e.state = Enemy::State::kGone;
}

// The contact box of a creature, turned with the surface it clings to.
EnemyKind turned(const EnemyKind& k, uint8_t side) {
    EnemyKind t = k;
    const int x = k.box_x, y = k.box_y, width = k.box_w, height = k.box_h;
    if (side == 1) {
        t.box_x = static_cast<int16_t>(y);
        t.box_y = static_cast<int16_t>(-x - width);
        t.box_w = static_cast<int16_t>(height);
        t.box_h = static_cast<int16_t>(width);
    } else if (side == 2) {
        t.box_x = static_cast<int16_t>(-x - width);
        t.box_y = static_cast<int16_t>(-y - height);
    } else if (side == 3) {
        t.box_x = static_cast<int16_t>(-y - height);
        t.box_y = static_cast<int16_t>(x);
        t.box_w = static_cast<int16_t>(height);
        t.box_h = static_cast<int16_t>(width);
    }
    return t;
}


enum Edge { kLeftEdge, kRightEdge, kTopEdge, kBottomEdge };

// Is the contact box, with the enemy at (x, y), against the terrain along one of its edges?
bool edge_blocked(const Level& level, const EnemyKind& k, int x, int y, Edge edge) {
    const int l = x + k.box_x, r = l + k.box_w - 1, t = y + k.box_y, b = t + k.box_h - 1;
    if (edge == kLeftEdge || edge == kRightEdge) {
        const int c = edge == kLeftEdge ? l : r;
        if (c < 0 || c >= level.width * kBlockSize) return true;
        return ground_at(level, c, t) || ground_at(level, c, (t + b) / 2) || ground_at(level, c, b);
    }
    const int row = edge == kTopEdge ? t : b;
    return ground_at(level, l, row) || ground_at(level, (l + r) / 2, row) || ground_at(level, r, row);
}

void approach(Fixed& v, Fixed goal, int32_t step) {
    if (v < goal) v = Fixed::from_raw(std::min(v.raw + step, goal.raw));
    else if (v > goal) v = Fixed::from_raw(std::max(v.raw - step, goal.raw));
}

int32_t abs32(int32_t v) { return v < 0 ? -v : v; }

// Takes heading number `index` of the kind's list: speeds to reach and how fast.
void take_heading(Enemy& e, const EnemyKind& k, size_t index) {
    const int32_t* p = &k.path[index * 4];
    const size_t pace = std::min<size_t>(e.pace, 2);
    int32_t tx = p[0], ty = p[1];
    int32_t ax = p[2] == 0 ? 0xC00 : abs32(p[2]), ay = p[3] == 0 ? 0xC00 : abs32(p[3]);
    if (k.param[kPfDoubleAccel + pace] != 0) {
        ax *= 2;
        ay *= 2;
    }
    if (k.param[kPfDoubleTarget + pace] != 0) {
        tx *= 2;
        ty *= 2;
    }
    e.goal_x = Fixed::from_raw(tx);
    e.goal_y = Fixed::from_raw(ty);
    e.acc_x = ax;
    e.acc_y = ay;
    e.right = tx >= 0;
}

EnemyKind pilot_shape(const EnemyKind& k, bool right) {
    EnemyKind shaped = k;
    shaped.box_x = static_cast<int16_t>(k.path[kPfPilotBox]);
    shaped.box_y = static_cast<int16_t>(k.path[kPfPilotBox + 1]);
    shaped.box_w = static_cast<int16_t>(k.path[kPfPilotBox + 2]);
    shaped.box_h = static_cast<int16_t>(k.path[kPfPilotBox + 3]);
    return mirrored_box(shaped, right);
}

// They jump out, fall, and then walk; at an edge they mostly turn round and now and then hop on (0x3564C-0x35762).
void pilot_step(World& w, Enemy& e, const Level& level) {
    constexpr int kWall = 10, kHead = 27, kReach = 15;
    ++e.age;
    const auto turn = [&] {
        e.vx = -e.vx;
        e.x += Fixed::from_raw(e.vx.raw * 4);
        e.right = !e.right;
    };
    if (e.stage == kPilotAloft) {
        e.vy += Fixed::from_raw(0x2000);
        e.x += e.vx;
        e.y += e.vy;
        const int x = e.x.to_int(), y = e.y.to_int();
        if (e.vx != Fixed{}) {
            const int side = x + (e.vx > Fixed{} ? kWall : -kWall);
            if (ground_at(level, side, y - 2) || ground_at(level, side, y - kHead + 2)) turn();
        }
        if (e.vy < Fixed{} && ground_at(level, e.x.to_int(), y - kHead)) {
            e.vy = Fixed::from_raw(-e.vy.raw / 2);
        } else if (e.vy > Fixed{} && ground_at(level, e.x.to_int(), y)) {
            e.y = Fixed::from_int(block_of(y) * kBlockSize);
            e.vy = Fixed{};
            e.vx = Fixed::from_raw(e.right ? 0x8000 : -0x8000);
            e.stage = kPilotAfoot;
        }
        return;
    }
    e.x += e.vx;
    const int x = e.x.to_int(), y = e.y.to_int();
    const int ahead = x + (e.right ? kReach : -kReach);
    if (ground_at(level, x + (e.right ? kWall : -kWall), y - 2)) {
        turn();
    } else if (level.shape_at(block_of(ahead), block_of(y + 8)) != Shape::kSolid) {
        const uint32_t roll = w.rng.next() & 0x2F;
        if (roll > 10) {
            turn();
        } else {
            e.vy = Fixed::from_int(-1 - static_cast<int>((w.rng.next() & 6) / 2));
            e.vx = Fixed::from_raw(e.vx.raw * 2);
            e.stage = kPilotAloft;
        }
    }
}

// Only one flyer at a time is dropping bombs.
bool bombing_elsewhere(const World& w, const Enemy& e, const Level& level) {
    for (const Enemy& o : w.enemies)
        if (&o != &e && o.side != 0 && o.state == Enemy::State::kWalking &&
            level.enemy_kinds[o.kind].style == EnemyStyle::kPathFlyer)
            return true;
    return false;
}

void path_fly(World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    ++e.age;
    const size_t pace = std::min<size_t>(e.pace, 2);
    if (e.timer == 0) {
        size_t index = (w.rng.next() ^ static_cast<uint32_t>(e.x.to_int())) & 15;
        if (k.param[kPfSequence] != 0) {
            if (e.step != 0) index = 16 + ((e.step - 1u) & 15u);
            e.step = static_cast<uint8_t>(1 + e.step % 32);
        }
        take_heading(e, k, index);
        e.timer = static_cast<uint16_t>(std::max(k.param[kPfPeriod + pace], 1));
    }
    approach(e.vx, e.goal_x, e.acc_x);
    approach(e.vy, e.goal_y, e.acc_y);

    const int dx = e.x.to_int() - w.x.to_int();
    const bool below = w.y.to_int() > e.y.to_int();
    const bool busy = e.side != 0 || bombing_elsewhere(w, e, level);
    if (k.param[kPfChase + pace] != 0 && !busy && below && dx >= -k.param[kPfChaseRange] &&
        dx <= k.param[kPfChaseRange]) {
        // Homes in sideways, and holds its height.
        const bool left = dx >= 0;
        int32_t speed = k.param[kPfChaseSpeed], accel = k.param[kPfChaseAccel];
        if (k.param[kPfDoubleAccel + pace] != 0) accel *= 2;
        if (k.param[kPfDoubleTarget + pace] != 0) speed *= 2;
        e.vy = Fixed{};
        e.goal_y = Fixed{};
        e.acc_y = 0;
        e.goal_x = Fixed::from_raw(left ? -speed : speed);
        e.acc_x = accel;
        e.right = !left;
    }
    if (k.param[kPfBombs] != 0 && e.side == 0 && !bombing_elsewhere(w, e, level) && below &&
        dx >= -k.param[kPfBombAlign] && dx <= k.param[kPfBombAlign]) {
        e.side = static_cast<uint8_t>(k.param[kPfBombs] + 1);
        e.attack_timer = static_cast<uint16_t>(k.param[kPfBombGap]);
        e.vx = e.vy = e.goal_x = e.goal_y = Fixed{};
        e.acc_x = e.acc_y = 0;
        e.timer = static_cast<uint16_t>(k.param[kPfBombHold]);
    }
    if (e.side != 0 && --e.attack_timer == 0) {
        e.attack_timer = static_cast<uint16_t>(k.param[kPfBombGap]);
        if (--e.side != 0)
            shoot(w, e.kind, static_cast<uint8_t>(EnemyAction::kEffect), false, false,
                  e.x.to_int() + (e.right ? k.param[kPfBombDx] : -k.param[kPfBombDx]),
                  e.y.to_int() + k.param[kPfBombDy], 0, k.param[kPfBombSpeed], k.param[kPfBombBox],
                  k.param[kPfBombBox + 1], k.param[kPfBombBox + 2], k.param[kPfBombBox + 3]);
    }

    // Terrain turns it round and lets it settle.
    e.x += e.vx;
    if (e.vx != Fixed{} &&
        edge_blocked(level, k, e.x.to_int(), e.y.to_int(), e.vx > Fixed{} ? kRightEdge : kLeftEdge)) {
        e.x -= e.vx;
        e.vx = -e.vx;
        e.goal_x = Fixed{};
    }
    e.y += e.vy;
    if (e.vy != Fixed{} &&
        edge_blocked(level, k, e.x.to_int(), e.y.to_int(), e.vy > Fixed{} ? kBottomEdge : kTopEdge)) {
        e.y -= e.vy;
        e.vy = -e.vy;
        e.goal_y = Fixed{};
    }
    if (e.timer != 0) --e.timer;
}

enum BatStage : uint8_t { kBatFlying, kBatSwooping, kBatRecoil, kBatRising };
enum BatMode : uint8_t { kModeWait, kModeMove, kModeWatch };

// The player lies on the line the swoop follows: further down than aside, by the kind's ratio.
bool dive_wanted(const World& w, const Enemy& e, const EnemyKind& k) {
    const int ey = e.y.to_int(), py = w.y.to_int() - 1;  // the original's y of the player
    if (py < ey) return false;
    int d = (e.right ? k.param[kBatDiveBehind] : k.param[kBatDiveFront]) * (e.x.to_int() - w.x.to_int()) + ey;
    if (py > d) return false;
    d -= 8;
    return py >= d;
}

void begin_swoop(Enemy& e) {
    e.stage = kBatSwooping;
    e.turn_timer = 0;
    e.attack_timer = 0;  // the speed stays: the swoop's list replaces only its whole pixels
}

// A move.w to a 16.16 speed: new whole pixels, the fraction stays.
Fixed with_whole(Fixed speed, int whole) { return Fixed::from_raw(whole * 0x10000 + (speed.raw & 0xFFFF)); }

// Off a wall it loses its height speed; off a floor or a ceiling it goes on sideways while it bounces (0x34A00..0x34A88).
void recoil(Enemy& e, Edge edge) {
    e.stage = kBatRecoil;
    e.acc_x = e.acc_y = 0;
    switch (edge) {
        case kLeftEdge: e.vx = with_whole(e.vx, 2); e.vy = Fixed{}; e.acc_x = 0x1000; break;
        case kRightEdge: e.vx = with_whole(e.vx, -2); e.vy = Fixed{}; e.acc_x = 0x1000; break;
        case kTopEdge: e.vy = with_whole(e.vy, 3); e.acc_y = 0x2000; break;
        case kBottomEdge: e.vy = with_whole(e.vy, -3); e.acc_y = 0x5000; break;
    }
}

// On with the next line of its script, standing (0x346C4): after a swoop, a climb home, or a second knock.
void resume_script(Enemy& e) {
    e.stage = kBatFlying;
    e.timer = 0;
    e.vx = e.vy = Fixed{};
}

void bat_act(World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    switch (e.stage) {
        case kBatFlying: {
            for (int guard = 0; guard < 8 && e.timer == 0 && e.stage == kBatFlying; ++guard) {
                const int32_t* word = &k.path[kBatScript + std::min<size_t>(e.pace, 2) * 16 + e.step * 2u];
                const int32_t count = word[0], command = word[1];
                if (command == kBatEnd || e.step >= 7) {
                    e.step = 0;
                    e.vx = e.vy = Fixed{};  // a restart stops it (0x346D2)
                    continue;
                }
                ++e.step;
                switch (command) {
                    case kBatWait:
                        e.timer = static_cast<uint16_t>(count + 1);
                        e.side = kModeWait;
                        e.vx = Fixed{};
                        break;
                    case kBatMove:
                    case kBatMoveWatch:
                        e.timer = static_cast<uint16_t>(count + 1);
                        e.side = command == kBatMove ? kModeMove : kModeWatch;
                        e.vx = Fixed::from_raw(e.right ? 0x800 : -0x800);
                        break;
                    case kBatTurn: e.right = !e.right; e.vx = -e.vx; break;
                    case kBatFace:  // it keeps the half pixel of this into a swoop that follows (0x34758)
                        e.right = e.x < w.x;
                        e.vx = Fixed::from_raw(e.right ? 0x8000 : -0x8000);
                        break;
                    case kBatSwoop: begin_swoop(e); break;
                    case kBatRise: e.stage = kBatRising; break;
                    default: break;
                }
            }
            if (e.stage != kBatFlying || e.timer == 0) break;
            if (e.side != kModeWait) {
                e.x += e.vx;
                if (edge_blocked(level, k, e.x.to_int(), e.y.to_int(), e.vx > Fixed{} ? kRightEdge : kLeftEdge)) {
                    e.x -= e.vx;
                    e.right = !e.right;
                    e.vx = -e.vx;
                }
                const int32_t v = e.vx.raw;
                e.vx = Fixed::from_raw(v >= 0 ? std::min(v + 0x200, 0x18000) : std::max(v - 0x200, -0x18000));
                if (e.side == kModeWatch && dive_wanted(w, e, k)) begin_swoop(e);
            }
            if (e.stage == kBatFlying) --e.timer;
            set_pose(e, EnemyAction::kWalk);
            break;
        }
        case kBatSwooping: {
            while (e.attack_timer == 0 && e.stage == kBatSwooping) {
                static constexpr int32_t kEnd[4] = {3, 0, 0, 0};
                const int32_t* entry = e.turn_timer < 36 ? &k.path[kBatSwoopAt + e.turn_timer * 4u] : kEnd;
                ++e.turn_timer;
                switch (entry[0]) {
                    case 0:
                        e.vx = with_whole(e.vx, e.right ? -entry[1] : entry[1]);
                        e.vy = with_whole(e.vy, entry[2]);
                        e.side = static_cast<uint8_t>(entry[3] >> 16);
                        e.attack_timer = static_cast<uint16_t>(entry[3] & 0xFFFF);
                        break;
                    case 1: e.right = !e.right; break;
                    case 2:
                        shoot(w, e.kind, static_cast<uint8_t>(EnemyAction::kEffect), false, false,
                              e.x.to_int() + (e.right ? k.param[kBatEggDx] : -k.param[kBatEggDx]),
                              e.y.to_int() + k.param[kBatEggDy], -(e.vx.raw & ~0xFFFF), k.param[kBatEggSpeed],
                              k.param[kBatEggBox], k.param[kBatEggBox + 1], k.param[kBatEggBox + 2],
                              k.param[kBatEggBox + 3]);
                        break;
                    default: resume_script(e); break;
                }
            }
            if (e.stage != kBatSwooping) break;
            --e.attack_timer;
            set_pose(e, EnemyAction::kAttack);
            e.x += e.vx;
            if (e.vx != Fixed{} &&
                edge_blocked(level, k, e.x.to_int(), e.y.to_int(), e.vx > Fixed{} ? kRightEdge : kLeftEdge)) {
                const bool moving_right = e.vx > Fixed{};
                e.x -= e.vx;
                recoil(e, moving_right ? kRightEdge : kLeftEdge);
                break;
            }
            e.y += e.vy;
            if (e.vy != Fixed{} &&
                edge_blocked(level, k, e.x.to_int(), e.y.to_int(), e.vy > Fixed{} ? kBottomEdge : kTopEdge)) {
                const bool moving_down = e.vy > Fixed{};
                e.y -= e.vy;
                recoil(e, moving_down ? kBottomEdge : kTopEdge);
            }
            break;
        }
        case kBatRecoil: {
            set_pose(e, EnemyAction::kWalkFast);
            e.x += e.vx;
            if (e.vx != Fixed{} &&
                edge_blocked(level, k, e.x.to_int(), e.y.to_int(), e.vx > Fixed{} ? kRightEdge : kLeftEdge)) {
                e.x -= e.vx;
                resume_script(e);
                break;
            }
            e.y += e.vy;
            if (e.vy != Fixed{} &&
                edge_blocked(level, k, e.x.to_int(), e.y.to_int(), e.vy > Fixed{} ? kBottomEdge : kTopEdge)) {
                e.y -= e.vy;
                resume_script(e);
                break;
            }
            approach(e.vx, Fixed{}, e.acc_x);
            approach(e.vy, Fixed{}, e.acc_y);
            if ((e.acc_x != 0 ? e.vx : e.vy) == Fixed{}) {
                e.vx = Fixed{};
                e.stage = kBatRising;
            }
            break;
        }
        case kBatRising: {
            set_pose(e, EnemyAction::kWalk);
            e.vx = Fixed{};
            if (e.y <= e.anchor_y) {
                resume_script(e);
                break;
            }
            int32_t v = e.vy.raw - 0x400;
            if (v < -0xF000) v = -0x8000;
            e.vy = Fixed::from_raw(v);
            e.y += e.vy;
            if (edge_blocked(level, k, e.x.to_int(), e.y.to_int(), kTopEdge)) {
                e.y -= e.vy;
                resume_script(e);
            }
            break;
        }
    }
}

void bat(World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    ++e.age;
    // The original reads its next line, and sets out climbing, on the very frame the last one ended (0x346E0, 0x34B44).
    for (int guard = 0; guard < 4; ++guard) {
        const uint8_t before = e.stage;
        bat_act(w, e, level, k);
        const bool ended = before != kBatFlying && e.stage == kBatFlying;
        const bool climbs = before == kBatFlying && e.stage == kBatRising;
        if (!ended && !climbs) break;
    }
}

// Room for a dropper: inside the level and no solid block under its box.
bool room_for(const Level& level, const EnemyKind& k, int x, int y) {
    const int left = x + k.box_x, top = y + k.box_y;
    const int right = left + k.box_w - 1, bottom = top + k.box_h - 1;
    if (left < 0 || top < 0 || right >= level.width * kBlockSize || bottom >= level.height * kBlockSize) return false;
    for (int by = block_of(top); by <= block_of(bottom); ++by)
        for (int bx = block_of(left); bx <= block_of(right); ++bx)
            if (level.shape_at(bx, by) == Shape::kSolid) return false;
    return true;
}

void await_drop(World& w, Enemy& e, const EnemyKind& k) {
    e.stage = kAwaiting;
    const uint32_t spread = static_cast<uint32_t>(std::max(k.param[kDropWaitSpread], 1));
    e.timer = static_cast<uint16_t>(k.param[kDropWait] + static_cast<int32_t>((w.rng.next() >> 8) % spread));
}

// A stone head: it appears over the player's head again and again.
void drop_on(World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    if (e.stage == kAwaiting) {
        if (e.timer > 0) --e.timer;
        const int x = w.x.to_int(), y = w.y.to_int() - k.param[kDropHeight + e.pace];
        if (e.timer != 0 || !room_for(level, k, x, y)) return;
        e.x = Fixed::from_int(x);
        e.y = Fixed::from_int(y);
        e.vy = Fixed{};
        e.stage = kAppearing;
        e.timer = static_cast<uint16_t>(k.param[kDropAppear]);
        set_pose(e, EnemyAction::kAttack);
        return;
    }
    if (e.stage == kPlunging) {
        e.vy += Fixed::from_raw(k.param[kDropGravity + e.pace]);
        if (e.vy.raw > k.max_fall) e.vy = Fixed::from_raw(k.max_fall);
        const int before = e.y.to_int();
        e.y += e.vy;
        const int floor = surface_between(level, e.x.to_int(), before, e.y.to_int());
        if (floor >= 0) {
            e.y = Fixed::from_int(floor);
            e.vy = Fixed{};
            e.right = w.x >= e.x;
            e.stage = kLying;
            e.timer = static_cast<uint16_t>(k.param[kDropLie]);
            set_pose(e, EnemyAction::kEffect);
        } else if (e.y.to_int() > level.height * kBlockSize + 64) {
            await_drop(w, e, k);
        }
        return;
    }
    if (--e.timer != 0) return;
    if (e.stage == kAppearing) {
        e.stage = kPlunging;
        set_pose(e, EnemyAction::kWalk);
    } else if (e.stage == kLying) {
        e.stage = kFading;
        e.timer = static_cast<uint16_t>(k.param[kDropFade]);
        set_pose(e, EnemyAction::kHead);
    } else {
        await_drop(w, e, k);
    }
}

// A hopper's probe for what it stands on: one cell, just ahead of its middle and below its feet (0x33286).
bool nothing_under(const Level& level, const Enemy& e) {
    const Shape s = level.shape_at(block_of(e.x.to_int() + 2), block_of(e.y.to_int() + 8));
    return s != Shape::kSolid && s != Shape::kSlopeUpRight && s != Shape::kSlopeUpLeft;
}

// A hop takes the speed it had before resting; at the margins of the level it is set towards the middle (0x36770).
void hop_off(Enemy& e, const EnemyKind& k) {
    e.stage = kBounding;
    e.side = 0;
    e.vy = Fixed::from_raw(-k.param[kBoundVy]);
    set_pose(e, EnemyAction::kWalk);
    e.vx = e.goal_x != Fixed{} ? e.goal_x : Fixed::from_raw(e.right ? k.speed : -k.speed);
    const bool low = e.x.to_int() <= k.param[kBoundMargin];
    if (low || (k.param[kBoundBack] != 0 && e.x.to_int() >= k.param[kBoundBack])) {
        e.right = low;
        e.vx = Fixed::from_raw(low ? k.speed : -k.speed);
    }
}

// An armoured hopper: it can only be hurt in the moments between two hops.
void bound(Enemy& e, const Level& level, const EnemyKind& k) {
    if (e.stage == kBounding) {
        const int y = e.y.to_int();
        e.vy += Fixed::from_raw(k.fall_accel);
        if (e.vy.raw > k.max_fall) e.vy = Fixed::from_raw(k.max_fall);
        if (e.side != 0) {  // off a slope the two speeds change places and it turns round (0x36706, 0x36720)
            const int32_t sign = e.side == 1 ? -1 : 1, vx = e.vx.raw;
            e.vx = Fixed::from_raw(sign * e.vy.raw);
            e.vy = Fixed::from_raw(sign * vx);
            e.right = !e.right;
            e.side = 0;
        }
        const int lead = (e.x + e.vx).to_int() + (e.vx > Fixed{} ? k.half : -k.half);
        if (lead < 0 || lead >= level.width * kBlockSize ||
            level.shape_at(block_of(lead), block_of(y - k.height / 2)) == Shape::kSolid) {
            e.right = !e.right;
            e.vx = -e.vx;
            e.vy = Fixed{};
        } else {
            e.x += e.vx;
        }
        e.y += e.vy;
        const int x = e.x.to_int(), ny = e.y.to_int();
        const int head = ny - k.height;
        if (e.vy < Fixed{} && head >= 0 && level.shape_at(block_of(x), block_of(head)) == Shape::kSolid)
            e.vy = Fixed::from_raw(-e.vy.raw);
        const int slope = slope_contact(level, x - k.half, x + k.half, ny + k.box_y + k.box_h, e.vx, e.vy);
        if (slope != 0) {
            e.side = slope > 0 ? 1 : 2;
        } else if (e.vy > Fixed{}) {
            // Any part of its width lands on a full block; it rests only if there is something under its probe too.
            const int top = block_of(ny) * kBlockSize;
            if (top >= y && (solid_cell(level, x - k.half, top) || solid_cell(level, x, top) ||
                             solid_cell(level, x + k.half - 1, top))) {
                e.y = Fixed::from_int(top);
                if (!solid_cell(level, x + 2, top + 8)) {
                    hop_off(e, k);
                    return;
                }
                e.goal_x = e.vx;
                e.vx = Fixed{};
                e.vy = Fixed{};
                e.stage = kResting;
                e.timer = static_cast<uint16_t>(k.param[kBoundRest]);
                set_pose(e, EnemyAction::kWalkFast);
                return;
            }
        }
        if (ny > level.height * kBlockSize + 64) e.state = Enemy::State::kGone;
        return;
    }
    if (nothing_under(level, e)) {
        hop_off(e, k);  // the ground went from under it
        return;
    }
    if (e.timer > 0) --e.timer;
    if (e.stage == kRecoiling) {
        if (e.timer == 0) {
            e.stage = kResting;
            e.timer = static_cast<uint16_t>(k.param[kBoundRise]);
            set_pose(e, EnemyAction::kAttack);
        }
        return;
    }
    if (e.timer == 0) hop_off(e, k);
}

// The leap of a guard, and its fall when it is shot down on the way.
void vault(Enemy& e, const Level& level, const EnemyKind& k) {
    const int before = e.y.to_int();
    const Fixed side = e.stage != kVaulting ? Fixed{}
                                             : Fixed::from_raw(e.right ? k.param[kGuardLeapOn] : -k.param[kGuardLeapBack]);
    if (side != Fixed{} && blocked(level, k, (e.x + side).to_int(), before, e.right)) {
        e.right = !e.right;
    } else {
        e.x += side;
    }
    e.y += e.vy;
    const Fixed moved = e.vy;  // gravity comes after the step (0x3D9DA)
    e.vy += Fixed::from_raw(e.stage == kVaulting  ? k.param[kGuardGravity]
                            : e.stage == kShotDown ? k.param[kGuardDownGravity]
                                                   : k.fall_accel);
    if (e.vy.raw > k.max_fall) e.vy = Fixed::from_raw(k.max_fall);
    const int head = e.y.to_int() - k.height;
    if (moved < Fixed{} && head >= 0 && level.shape_at(block_of(e.x.to_int()), block_of(head)) == Shape::kSolid)
        e.vy = Fixed::from_raw(-moved.raw);
    // A walker's y is the pixel above the floor, as walk() has it.
    const int floor = moved > Fixed{} ? surface_between(level, e.x.to_int(), before + 1, e.y.to_int() + 1) : -1;
    if (floor >= 0) {
        e.y = Fixed::from_int(floor - 1);
        e.vy = Fixed{};
        if (e.stage == kShotDown) {
            die(e, k);
        } else {
            e.stage = kMarching;
            e.wait = 4;  // the games agree best with this pause, though the original is seen walking on at once: open
            set_pose(e, EnemyAction::kWalk);
        }
    } else if (e.y.to_int() > level.height * kBlockSize + 64) {
        e.state = Enemy::State::kGone;
    } else if (e.stage == kVaulting) {
        set_pose(e, e.vy.raw < -0x8000 ? EnemyAction::kAttack
                    : e.vy.raw > 0x8000 ? EnemyAction::kHead
                                        : EnemyAction::kEffect);
    }
}

void start_vault(Enemy& e, const EnemyKind& k) {
    e.stage = kVaulting;
    e.wait = 0;
    e.vy = Fixed::from_raw(-k.param[kGuardLeapVy]);
    set_pose(e, EnemyAction::kAttack);
}

void guard(const World& w, Enemy& e, const Level& level, const EnemyKind& k) {
    if (e.stage == kVaulting || e.stage == kShotDown || e.stage == kKnockedDown) {
        vault(e, level, k);
        return;
    }
    const int dx = w.x.to_int() - e.x.to_int(), dy = w.y.to_int() - e.y.to_int();
    const int aside = dx < 0 ? -dx : dx;
    // A charging player coming near makes it leap without waiting, the way it faces, unless the shield goes up over
    // its head instead (0x3D74A -> 0x3D9A4).
    const bool under = dy >= -k.param[kGuardAboveFar] && dy <= -k.param[kGuardAboveNear] &&
                       dx >= -k.param[kGuardAboveWide] && dx < k.param[kGuardAboveWide];
    if (w.charge == kCharged && e.stage == kMarching && !e.falling && aside <= k.param[kGuardCharge] && !under) {
        start_vault(e, k);
        return;
    }
    if (e.wait > 0) {
        if (--e.wait == 0) e.pose_age = 0;
        return;
    }
    bool bolt = false;
    int bolt_gap = 0;
    if (w.helmet == 8)
        for (const Attack& a : w.attacks) {
            const int gap = a.x.to_int() - e.x.to_int();
            if (!bolt && gap >= -k.param[kGuardBoltWide] && gap < k.param[kGuardBoltWide]) {
                bolt = true;
                bolt_gap = gap;
            }
        }
    const bool sword = w.helmet == 3 && aside <= k.param[kGuardLowWide];
    const bool overhead = w.helmet == 3 && dy < -k.param[kGuardLowDepth];
    uint8_t next = kMarching;
    if (e.stage == kShieldUp) {
        const bool still = dy >= -k.param[kGuardKeep] && dy < 0 && aside <= k.param[kGuardAboveWide];
        if (still) next = kShieldUp;
    } else if (e.stage == kShieldLow) {
        if (overhead)
            next = kShieldUp;
        else if (!w.attacks.empty() || sword)
            next = kShieldLow;
    } else if (under) {
        next = kShieldUp;
    } else if ((sword && dy >= -k.param[kGuardLowDepth]) || bolt) {
        next = kShieldLow;
    }
    // The way it faces behind the shield is chosen as the shield goes up (0x3D826, 0x3D84E), not every frame.
    if (next != kMarching && next != e.stage) {
        if (e.stage == kShieldLow)
            e.right = true;
        else
            e.right = (next == kShieldLow && !sword ? bolt_gap : dx) >= 0;
    }
    e.stage = next;

    // The wait over, it acts only at one point of its walk's 40-frame cycle (0x3D948).
    if (e.attack_timer > 0 && !e.falling) --e.attack_timer;  // the count stands still in a fall
    if (e.attack_timer == 0 && next == kMarching && e.pose_age % 40 == 0) {
        e.second_leg = !e.second_leg;
        e.attack_timer = static_cast<uint16_t>(k.param[e.second_leg ? kGuardWaitShort : kGuardWaitLong]);
        if (!e.falling) {
            walk(e, level, k);  // that frame's step is still taken
            start_vault(e, k);
            return;
        }
    }
    if (next != kMarching) {
        set_pose(e, next == kShieldUp ? EnemyAction::kWalkFast : EnemyAction::kHeadFast);
        if (!e.falling) return;  // it stands its ground
    } else {
        set_pose(e, EnemyAction::kWalk);
        if (aside > k.param[kGuardFar]) e.right = dx > 0;
    }
    walk(e, level, k);
}

// Boxes overlap: landing on the enemy's top hits it and bounces, anything else hurts the player.
constexpr uint8_t kWhirlwind = 24;
constexpr uint8_t kSwallows = 2;  // takes the gems in its mouth

// The types whose contact code lets a charging player beat them (44 tests of 0xFA6E, matched to the types).
bool run_down(uint8_t type) {
    switch (type) {
        case 0: case 1: case 3: case 4: case 9: case 13: case 16: case 17: case 19: case 20: case 22: case 27: case 28:
        case 34: case 35: case 36: return true;
        default: return false;
    }
}

// Those that reverse a charging player's way: the boss heads, the orbiter, the splitter, types 10 and 11.
bool rebounds(const Enemy& e, const EnemyKind& k) {
    return k.style == EnemyStyle::kHead || k.kind == 10 || k.kind == 11 || k.kind == 18 || k.kind == 20 ||
           (k.style == EnemyStyle::kShy && e.stage != 0);
}

constexpr uint8_t kSparedWait = 30;
constexpr uint8_t kHitCue = 0x5C;

bool hard(const World& w) { return w.partner.has_value() && w.hard_two; }

// The bosses have their own measure (head_hits_for_two, face_eye_lives).
bool boss(EnemyStyle s) { return s == EnemyStyle::kHead || s == EnemyStyle::kPillar || s == EnemyStyle::kFace; }

// Two playing together, hard: true if the blow about to land is the one more the creature takes.
bool spare(World& w, Enemy& e, const EnemyKind& k) {
    if (!hard(w) || boss(k.style)) return false;
    if (e.spared_wait != 0) return true;  // still reeling: a sword or a drill would take both at once
    if (e.spared) return false;
    e.spared = true;
    e.flash = kHitFlash;
    e.spared_wait = kSparedWait;
    w.cues.push_back(kCueWorld | kHitCue);
    return true;
}

// The fastest pace each type has (the converter's enemy_hits_and_pace).
int top_pace(uint8_t type) {
    switch (type) {
        case 1: case 9: case 13: case 18: case 28: return 1;
        case 5: case 6: case 8: case 20: case 29: return 0;
        default: return 2;
    }
}

// A quick one is a pace faster while it acts, its own again after: so that the setting can change at any time.
struct Hurried {
    Enemy& e;
    const uint8_t own;
    Hurried(const World& w, Enemy& enemy, const EnemyKind& k) : e(enemy), own(enemy.pace) {
        if (hard(w) && e.quick && !boss(k.style) && own < top_pace(k.kind)) ++e.pace;
    }
    ~Hurried() { e.pace = own; }
    Hurried(const Hurried&) = delete;
    Hurried& operator=(const Hurried&) = delete;
};

void touch(World& w, const Level& level, Enemy& e, const EnemyKind& k, Fixed prev_x, Fixed prev_y) {
    if (w.bounce != 0) return;  // one stomp at a time
    const int px = w.x.to_int(), py = w.y.to_int();
    // A stopped two-piece enemy carries its head two pixels lower.
    const int sag = e.stopped && k.head_lift != 0 ? 2 : 0;
    const int left = e.x.to_int() + k.box_x, top = e.y.to_int() + k.box_y + sag;
    const int right = left + k.box_w;
    // The original counts edges that only meet (0x1B76): a pixel more than overlaps() to the sides and above (below,
    // where he stands a pixel lower here, it is already there).
    if (!overlaps(w, level, left - 1, top - 1, k.box_w + 2, k.box_h + 1)) return;
    // Still touching since the last frame, nothing reaches the enemy: the player is only hurt (0x1C30).
    w.touching = true;
    if (w.touched_before) {
        if (w.charge != kCharged) strike_player(w);
        return;
    }
    // A bat meeting him goes on with its script if it was bouncing or climbing, and turns away if it was flying level
    // (0x34B30, 0x347D6).
    if (k.style == EnemyStyle::kBat) {
        if (e.stage == kBatRecoil || e.stage == kBatRising) {
            resume_script(e);
        } else if (e.stage == kBatFlying && e.side != kModeWait) {
            e.right = !e.right;
            e.vx = -e.vx;
        }
    }

    // A whirlwind (type 24) throws a spinning player aside at 2 px/frame and itself back at half that (0x35986); from
    // above the player destroys it, level with it or below he is hurt.
    if (k.kind == kWhirlwind && w.spinning) {
        const Fixed push = Fixed::from_int(px >= e.x.to_int() ? 2 : -2);
        w.vx = push;
        e.vx = Fixed::from_raw(-push.raw / 2);
        if (py >= e.y.to_int())
            strike_player(w);
        else if (!spare(w, e, k)) {
            die(e, k);
            e.flash = kHitFlash;
        }
        return;
    }

    if (!(e.stage == kKnocked && k.style == EnemyStyle::kHopper) && from_above(w, level, e.vx, e.vy, left, right, top)) {
        const bool armoured = k.style == EnemyStyle::kBounder && e.stage == kResting;
        bounce_off(w, armoured ? k.param[kBoundBounce] : level.stomp_speed, prev_x, prev_y);
        if ((k.flags & kStompImmune) != 0 || !spare(w, e, k)) hit(e, k);
        // Landing on a walking man or a crystal throws the player up and hurts him (bit 14 of their class word).
        if (k.kind <= 1) strike_player(w);
        return;
    }
    // A charging player is never hurt from the side (0xB680). What happens to the enemy is up to its own code, which
    // tests the flag 0xFA6E; some also throw the player back (bit 15 of their class word).
    if (w.charge == kCharged) {
        const Fixed charged = w.vx;
        if (rebounds(e, k)) w.vx = Fixed::from_raw(-w.vx.raw);
        if (!run_down(k.kind) || spare(w, e, k)) return;
        if (k.style == EnemyStyle::kHead)
            hit(e, k);
        else if (k.style == EnemyStyle::kGuard) {
            // On the ground any touch of a charging player throws it away, shield or not (0x3D698). In the air only
            // the low pose of helmet 7's run counts, as an ordinary blow (0x3D8A8).
            if (e.stage == kMarching || e.stage == kShieldUp || e.stage == kShieldLow)
                throw_off(w, e, k);
            else if (w.helmet == 7 && w.on_ground)
                hit(e, k);
        } else if (k.style == EnemyStyle::kShy) {  // only shoved along, at twice the player's speed
            e.stage = 2;
            e.vx = Fixed::from_raw(2 * charged.raw);
            e.vy = Fixed{};
        } else {
            throw_off(w, e, k);
        }
        return;
    }
    if (k.style == EnemyStyle::kPouncer && e.stage == kLeaping) {
        latch(w, e, k);  // touched in the air: it clings instead of hurting
        return;
    }
    strike_player(w);
}

// The two side parts of a walker: they hurt, and the one in front drills into blocks. Landing on one throws the player
// up as a stomp does, and hurts; the body under it is then not touched (returns true).
bool side_parts(World& w, const Level& level, const Enemy& e, const EnemyKind& k, bool may_hurt, Fixed prev_x,
                Fixed prev_y) {
    const int near = k.param[kSideNear], width = k.param[kSideWidth];
    const int x = e.x.to_int(), top = e.y.to_int() + k.param[kSideY], height = k.param[kSideHeight];
    bool landed = false;
    if (may_hurt)
        for (const int left : {x + near, x - near - width}) {
            if (!overlaps(w, level, left, top, width, height)) continue;
            w.touching = true;
            if (!w.touched_before && from_above(w, level, e.vx, e.vy, left, left + width, top)) {
                bounce_off(w, level.stomp_speed, prev_x, prev_y);
                landed = true;
            }
            strike_player(w);
            break;
        }
    if (k.param[kSideDrills] == 0 || e.state != Enemy::State::kWalking) return landed;
    const int tip = e.right ? x + near + width - 1 : x - near - width;
    const int bx = block_of(tip), by = block_of(e.y.to_int() - k.height / 2);
    if (tip >= 0 && bx < level.width && level.shape_at(bx, by) == Shape::kSolid)
        w.drilled.push_back({static_cast<uint32_t>(level.index(bx, by)), e.right});
    return landed;
}

constexpr uint8_t kScorpion = 19;

// The scorpion's raised tail: an unseen part over its back half (class 0x4013, box of frame 0xA5C at 0x3DC3C), gone
// while it stings. It behaves as the side parts do: landing on it throws the player up and hurts (returns true).
bool tail_part(World& w, const Level& level, const Enemy& e, const EnemyKind& k, Fixed prev_x, Fixed prev_y) {
    const int left = e.x.to_int() - (e.right ? 23 : 2), top = e.y.to_int() - 30, width = 25, height = 8;
    if (w.bounce != 0 || !overlaps(w, level, left, top, width, height)) return false;
    w.touching = true;
    bool landed = false;
    if (!w.touched_before && from_above(w, level, e.vx, e.vy, left, left + width, top)) {
        bounce_off(w, level.stomp_speed, prev_x, prev_y);
        landed = true;
    } else if (w.charge == kCharged) {
        return false;
    }
    strike_player(w);
    return landed;
}

// The walkers of the original step down a pixel as they start and stand on the top of their floor, one row below where
// this engine keeps them: their contact boxes are taken from there.
Fixed floor_drop(const EnemyKind& k) {
    switch (k.kind) {
        case 0: case 1: case 3: case 4: case 8: case 9: case 10: case 11: case 13: case 16: case 17: case 18: case 19: case 26:
            return Fixed::from_int(1);
        default: return Fixed{};
    }
}

// Some enemies of the original are dead as soon as they are made, because of where their spawn point is.
bool dies_at_once(const Level& level, const EnemyKind& k, const Spawn& s) {
    const auto any_ground = [&](int from, int to, int row) {
        for (int bx = block_of(from); bx <= block_of(to); ++bx)
            if (ground_at(level, bx * kBlockSize, row * kBlockSize)) return true;
        return false;
    };
    switch (k.kind) {
        // The walkers of 0x3C026 look for terrain inside the body before their first step (0x36972). A spawn point is one
        // pixel above its floor, so they look at the cells over their own: under a ceiling they die.
        case 0: case 1: case 3: case 9: case 10: case 11: case 20: case 26:
            for (int row = block_of(s.y - k.height); row < block_of(s.y); ++row)
                if (any_ground(s.x - k.half, s.x + k.half - 1, row)) return true;
            return false;
        // Type 23 dies with no floor at all within 14 px of its spawn point (0x32AFE).
        case 23: return !any_ground(s.x - 14, s.x + 14, block_of(s.y - 8) + 1);
        default: return false;
    }
}

// One in four, from where the game stands (not from its generator, which a game of one must find untouched).
bool drawn_quick(const World& w, size_t spawn, size_t slot) {
    uint32_t h = static_cast<uint32_t>(w.score) * 2654435761u ^ static_cast<uint32_t>(w.time_left) * 40503u ^
                 w.frame * 2246822519u ^ static_cast<uint32_t>(spawn) * 3266489917u ^
                 static_cast<uint32_t>(slot) * 668265263u ^ w.place;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return (h & 3u) == 0;
}

// A new enemy for a spawn, in place `slot` of the list. Returns false if its kind has no behaviour.
bool make_enemy(World& w, const Level& level, size_t spawn, size_t slot, Enemy& out) {
    const Spawn& s = level.spawns[spawn];
    for (size_t i = 0; i < level.enemy_kinds.size(); ++i) {
        const EnemyKind& k = level.enemy_kinds[i];
        if (k.kind != s.kind) continue;
        Enemy e;
        e.kind = static_cast<uint8_t>(i);
        e.quick = drawn_quick(w, spawn, slot);
        e.x = Fixed::from_int(s.x);
        e.y = Fixed::from_int(s.y);
        // Some spawn points are the corner of a cell. On a floor that is one pixel inside it: stand on top instead.
        if (k.style != EnemyStyle::kHead && k.style != EnemyStyle::kPillar && s.y % kBlockSize == 0 && supported(level, k, s.x, s.y - 1)) e.y = Fixed::from_int(s.y - 1);
        e.right = w.x.to_int() >= s.x;
        e.hits = static_cast<uint16_t>(s.extra_hits + 1);
        if (k.style == EnemyStyle::kHead && w.partner) e.hits = static_cast<uint16_t>(head_hits_for_two(e.hits));
        e.pace = s.pace;
        e.turn_timer = k.turn_first;
        if (k.style == EnemyStyle::kHead || k.style == EnemyStyle::kPillar) e.turn_timer = 3;  // two frames still first
        if (k.style == EnemyStyle::kCharger && k.param[kChargeLeapEvery] != 0)
            e.turn_timer = static_cast<uint16_t>(k.param[kChargeLeapEvery]);
        if (k.style == EnemyStyle::kHurler) e.turn_timer = static_cast<uint16_t>(k.param[kHurlFirst]);
        e.head_right = e.right;
        if (k.style == EnemyStyle::kHopper) e.state = Enemy::State::kAsleep;
        if (k.style == EnemyStyle::kBounder) e.pose = static_cast<uint8_t>(EnemyAction::kWalk);
        if (k.style == EnemyStyle::kFlyer) e.right = false;  // always sets off leftwards
        if (k.style == EnemyStyle::kPathFlyer || k.style == EnemyStyle::kBat) e.right = false;
        if (k.style == EnemyStyle::kBat) e.anchor_y = e.y;
        if (k.style == EnemyStyle::kNest) {
            // It floats up to the ceiling.
            int y = s.y;
            while (y > 0 && !ground_at(level, s.x, y - 3)) --y;
            e.y = Fixed::from_int(y);
            e.timer = static_cast<uint16_t>((slot * 23 & 0x3F) + 1);
        }
        e.attack_timer = k.attack_first;
        if (k.style == EnemyStyle::kCharger) {  // no rush for the first two seconds, no leap for the first five
            e.attack_timer = static_cast<uint16_t>(k.param[kChargeCooldown]);
            if (k.param[kChargeLeapEvery] != 0) e.turn_timer = static_cast<uint16_t>(k.param[kChargeLeapEvery]);
        }
        if (k.style == EnemyStyle::kBounder) {  // it sets out with a hop to the right, before any rest (0x3651E)
            hop_off(e, k);
            e.right = true;  // the first hop asks about no bounds
            e.vx = Fixed::from_raw(k.speed);
        }
        if (k.style == EnemyStyle::kGuard) e.attack_timer = static_cast<uint16_t>(k.param[kGuardWaitLong]);
        if (k.style == EnemyStyle::kArcher)  // they do not all start together
            e.attack_timer = static_cast<uint16_t>((slot * 37 + 13) & 0xFF);
        if (k.style == EnemyStyle::kBouncer) {
            e.vx = Fixed::from_raw(k.speed);
            // A ball is placed by its centre; one that would stick into the floor is put on it.
            const int top = surface_between(level, s.x, s.y, s.y + k.half);
            if (top >= 0) {
                e.y = Fixed::from_int(top - 1 - k.half);
                e.stage = kBallOnFloor;
            }
        }
        if (k.style == EnemyStyle::kSpikeBall) {
            e.vx = Fixed::from_raw(-k.speed);
            // Placed with its top in a block, it starts on the block.
            if (!ground_at(level, s.x, s.y) && ground_at(level, s.x, s.y - k.half)) {
                e.y = Fixed::from_int(block_of(s.y - k.half) * kBlockSize - 1 - k.half);
                e.stage = kBallOnFloor;
            }
        }
        if (k.style == EnemyStyle::kPouncer) e.right = false;  // always sets out leftwards (0x327BE)
        if (k.style == EnemyStyle::kTurret) {
            e.right = false;
            begin_step(e, k, kRise);
        }
        e.home = static_cast<uint16_t>(spawn);
        if (k.style == EnemyStyle::kDropper) await_drop(w, e, k);
        if (dies_at_once(level, k, s)) die(e, k);
        out = e;
        return true;
    }
    return false;
}

int slots_of(const Spawn& s) { return s.mode > kSpawnAgain ? kGeneratorAlive : 1; }

// Enemies are created when the camera comes near their spawn point, and never inside the picture except on arrival.
void create_nearby(World& w, const Level& level) {
    const auto near = [&](const Spawn& own) {
        const Spawn* at = &own;
        for (const EnemyKind& k : level.enemy_kinds) {
            if (k.kind != own.kind) continue;
            if (k.style == EnemyStyle::kPillar || k.style == EnemyStyle::kFace) return true;  // in view from the start
            if (k.style != EnemyStyle::kHead) continue;
            // The heads of a boss are one object record in the original: they appear together, when the camera
            // comes near the first of them.
            for (const Spawn& first : level.spawns)
                if (first.kind == own.kind) {
                    at = &first;
                    break;
                }
        }
        const Spawn& s = *at;
        const int x = s.x - w.camera_x.to_int(), y = s.y - w.camera_y.to_int();
        if (x < -128 || x > 448 + w.beyond() || y < -128 || y > 352) return false;
        return w.arriving || x < -32 || x > 352 + w.beyond() || y < -32 || y > 256;
    };
    // What is in the picture as a level starts is never a quick one: there would be no time to meet it.
    const auto made = [&](const Spawn& s, size_t spawn, size_t at) {
        if (!make_enemy(w, level, spawn, at, w.enemies[at])) return;
        const int x = s.x - w.camera_x.to_int(), y = s.y - w.camera_y.to_int();
        if (w.arriving && x > -16 && x < w.view_width + 16 && y > 0 && y < 224 + 32) w.enemies[at].quick = false;
    };
    size_t slot = 0;
    while (slot < w.enemies.size() && w.enemies[slot].home != Enemy::kNoHome) {
        const size_t spawn = w.enemies[slot].home;
        const Spawn& s = level.spawns[spawn];
        const size_t count = static_cast<size_t>(slots_of(s));
        if (s.mode > kSpawnAgain) {
            size_t free = slot;
            while (free < slot + count && w.enemies[free].state != Enemy::State::kAbsent) ++free;
            uint16_t timer = w.enemies[slot].wait;
            if (free < slot + count && (timer == 0 || --timer == 0)) {
                timer = static_cast<uint16_t>((s.mode - 1) * kGeneratorPeriod);
                if (near(s)) made(s, spawn, free);
            }
            w.enemies[slot].wait = timer;
        } else if (Enemy& e = w.enemies[slot]; e.state == Enemy::State::kAbsent) {
            if (e.wait > 0)
                --e.wait;
            else if (near(s))
                made(s, spawn, slot);
        }
        slot += count;
    }
    w.arriving = false;
}

// Enemies left far behind are removed; the more there are, the sooner.
void remove_far(World& w, const Level& level) {
    size_t live = 0;
    for (const Enemy& e : w.enemies)
        live += e.state != Enemy::State::kGone && e.state != Enemy::State::kAbsent ? 1u : 0u;
    for (Enemy& e : w.enemies) {
        if (e.state == Enemy::State::kGone || e.state == Enemy::State::kAbsent) continue;
        const int x = e.x.to_int(), y = e.y.to_int();
        const int seen_x = x - w.camera_x.to_int(), seen_y = y - w.camera_y.to_int();
        const bool far = live > 20 ? seen_x < -260 || seen_x > 580 + w.beyond() || seen_y < -260 || seen_y > 484
                                   : seen_x < -420 || seen_x > 740 + w.beyond() || seen_y < -420 || seen_y > 644;
        // The second walker engine keeps its enemies, wherever they are in the level, while few are about.
        const EnemyStyle style = level.enemy_kinds[e.kind].style;
        if (style == EnemyStyle::kHead || style == EnemyStyle::kPillar || style == EnemyStyle::kFace) continue;
        const bool kept = live <= 10 && (style == EnemyStyle::kCharger || style == EnemyStyle::kPursuer ||
                                         style == EnemyStyle::kGuard);
        const bool outside = x <= -32 || y <= -32 || x >= level.width * kBlockSize + 32 ||
                             y >= level.height * kBlockSize + 32;
        if (outside || (far && !kept)) e.state = Enemy::State::kGone;
    }
}

// Frees the slots of removed enemies whose spawn can create them again.
void retire(World& w, const Level& level) {
    for (Enemy& e : w.enemies) {
        if (e.state != Enemy::State::kGone || e.home == Enemy::kNoHome) continue;
        const uint8_t mode = level.spawns[e.home].mode;
        if (mode == kSpawnOnce) continue;
        e.state = Enemy::State::kAbsent;
        if (mode == kSpawnAgain) e.wait = kSpawnDelay;  // a generator keeps its timer here
    }
}

// Turns what has just changed about an enemy into its sounds, if it is in view.
// What an enemy throws off as this frame's blow lands.
void shed(World& w, const EnemyKind& k, const Enemy& was, const Enemy& now, std::vector<Enemy>& young) {
    const bool dies = now.state == Enemy::State::kDying && was.state != Enemy::State::kDying;
    const uint8_t art = now.kind;
    if (k.style == EnemyStyle::kTurret && dies) add_turret_shells(w, art, now.x, now.y - Fixed::from_int(16));
    if (k.style == EnemyStyle::kNest && now.crawler && dies)  // one bit, twice as fast as it crawled (0x325B6)
        add_chip(w, Chip::Kind::kShell, art, now.x, now.y, now.vx.raw * 2, 0);
    if (k.style == EnemyStyle::kPathFlyer && was.hits == 2 && now.hits == 1) {  // the cover (table 0x351C4)
        static constexpr int8_t kPieces[10][2] = {{-5, -3}, {-3, -4}, {-6, -5}, {-4, -7}, {-2, -6},
                                                  {1, -6},  {1, -2},  {3, -4},  {4, -6},  {5, -3}};
        const Fixed x = now.x + Fixed::from_int(now.right ? 11 : -11);
        for (const auto& v : kPieces)
            add_chip(w, Chip::Kind::kCover, art, x, now.y - Fixed::from_int(24), v[0] * 0x8000 + now.vx.raw / 2,
                     v[1] * 0x8000);
    }
    if (k.style == EnemyStyle::kPathFlyer && now.stage == 1 && dies) {  // the pilot was showing: they jump out
        Enemy rider;
        rider.kind = art;
        rider.born = true;
        rider.stage = kPilotAloft;
        rider.pace = now.pace;
        rider.spared = now.spared;  // the one creature
        rider.right = now.right;
        rider.x = now.x;
        rider.y = now.y - Fixed::from_int(11);
        rider.vx = Fixed::from_int(now.vx.raw >> 16);  // only the whole pixels of the machine's speed (0x35196)
        rider.vy = Fixed::from_int(-1);
        young.push_back(rider);
    }
    if (k.style == EnemyStyle::kSplitter && now.stage == kBurst && dies)  // the pair only, not those that came out
        add_chip(w, Chip::Kind::kLeaf, art, was.x - Fixed::from_int(19), was.y - Fixed::from_int(64), 0, 0);
}

constexpr uint8_t kDragonType = 13;

// A beaten winged dragon goes on as a dragon on foot (0x3492C -> 0x3CD16): two frames into its puff, 16 px lower, with
// the speed and hit points its own spawn word gives that kind.
void shed_wings(const World& w, const Level& level, const Enemy& e, std::vector<Enemy>& young) {
    for (size_t i = 0; i < level.enemy_kinds.size(); ++i) {
        const EnemyKind& k = level.enemy_kinds[i];
        if (k.kind != kDragonType) continue;
        Enemy dragon;
        dragon.kind = static_cast<uint8_t>(i);
        dragon.born = true;
        dragon.spared = e.spared;  // the one creature
        dragon.quick = e.quick;
        dragon.x = e.x;
        dragon.y = e.y + Fixed::from_int(16);
        dragon.falling = true;
        dragon.right = e.right || w.x >= e.x;
        dragon.head_right = dragon.right;
        dragon.hits = static_cast<uint16_t>(e.pace + 1);
        dragon.pace = e.pace == 2 ? 1 : 0;
        dragon.turn_timer = k.turn_first;
        dragon.attack_timer = k.attack_first;
        young.push_back(dragon);
        return;
    }
}

void voice(World& w, const EnemyKind& k, const Enemy& was, const Enemy& now, size_t shots_before) {
    const int seen_x = now.x.to_int() - w.camera_x.to_int(), seen_y = now.y.to_int() - w.camera_y.to_int();
    // Creatures are heard while the original counts them as in the picture, a margin round it (byte 0x19: 0x11F0-0x1218).
    if (seen_x < -64 || seen_x > 352 + w.beyond() || seen_y < -128 || seen_y > 352) return;
    if (pilot(now, k)) return;
    const auto say = [&](EnemyCue cue) {
        if (k.cues[cue] != 0) w.cues.push_back(kCueWorld | k.cues[cue]);
    };
    // Types 26, 10 and 11 are heard all the while one of their sort is about (0x3C352, 0x3C474).
    if (now.state == Enemy::State::kWalking || now.state == Enemy::State::kAttacking || now.state == Enemy::State::kStunned) {
        if (k.kind == 26) w.loops |= kLoopDriller;
        if (k.kind == 10 || k.kind == 11) w.loops |= kLoopBiter;
    }
    // Type 10's head, as it starts its turn of 80 frames and as it snaps (0x3B426).
    if (k.kind == 10 && now.age != was.age && now.pose != static_cast<uint8_t>(EnemyAction::kDie) &&
        now.pose != static_cast<uint8_t>(EnemyAction::kHurt) && now.pose != static_cast<uint8_t>(EnemyAction::kAttack) &&
        now.pose != static_cast<uint8_t>(EnemyAction::kWalkFast)) {
        if (now.age % 80 == 0) w.cues.push_back(kCueWorld | 0x42);
        if (now.age % 80 == 55) w.cues.push_back(kCueWorld | 0x3C);
    }
    // A head of a boss, two seconds into its going (0x39F6A).
    if (k.style == EnemyStyle::kHead && now.state == Enemy::State::kDying && now.pose_age == 120) w.cues.push_back(kCueWorld | 0x57);
    if ((now.state == Enemy::State::kDying && was.state != Enemy::State::kDying) ||
        (now.state == Enemy::State::kGone && now.hits < was.hits)) {
        if (k.style != EnemyStyle::kHopper) say(kCueDie);
    } else if (now.hits < was.hits && k.style != EnemyStyle::kBounder) {
        say(kCueHurt);
    }
    // A hopper is heard a quarter of a second after it dies (0x3F3F0).
    if (k.style == EnemyStyle::kHopper && now.state == Enemy::State::kDying && now.pose_age == 15) say(kCueDie);
    // The armoured hopper thrown up by a blow: four times in the air, then once as it comes round (0x3660E, 0x3662A).
    if (k.style == EnemyStyle::kBounder && now.stage == kRecoiling && now.state != Enemy::State::kDying) {
        const int gone = k.param[kBoundRecoil] - now.timer;
        if (gone >= 36 && gone <= 90 && gone % 18 == 0) say(kCueHurt);
        if (gone == 112) w.cues.push_back(kCueWorld | 0x60);
    }
    // The headless walker, as it straightens up from a blow it outlived (0x3A930).
    if (k.style == EnemyStyle::kThrower && was.stage == kFlinching && now.stage != kFlinching &&
        now.state != Enemy::State::kDying)
        w.cues.push_back(kCueWorld | 0x5F);
    if (now.deflects != was.deflects) say(kCueSpecial);
    // Those with stages of hiding say so themselves; the others when they appear.
    if (was.state == Enemy::State::kAsleep && now.state != Enemy::State::kAsleep && k.style != EnemyStyle::kTurret &&
        k.style != EnemyStyle::kDropper)
        say(kCueOut);
    // The headless walker's feet (0x3A890): once in the 54 frames of their animation.
    if (k.style == EnemyStyle::kThrower && now.stage == kPatrol && now.state == Enemy::State::kWalking && !now.falling &&
        now.age % 54 == 5)
        say(kCueStep);
    // The fireball is heard at every surface it touches (0x32C60), on the frame it turns round.
    if (k.style == EnemyStyle::kSpikeBall && now.state == Enemy::State::kWalking &&
        (was.stage != kBallFree || (was.vx != Fixed{} && now.vx.raw == -was.vx.raw)))
        say(kCueStep);
    if (now.stage != was.stage) {
        if (k.style == EnemyStyle::kTurret && (now.stage == kRise || now.stage == kRiseTurned)) say(kCueOut);
        if (k.style == EnemyStyle::kTurret && (now.stage == kSink || now.stage == kSinkAgain)) say(kCueIn);
        if (k.style == EnemyStyle::kDropper && now.stage == kAppearing) say(kCueOut);
        if (k.style == EnemyStyle::kDropper && now.stage == kFading) say(kCueIn);  // as it starts to fade (0x36328)
        if (k.style == EnemyStyle::kFace && now.stage == 2) w.cues.push_back(kCueWorld | 0x57);  // it comes apart (0x378F8)
        if (k.style == EnemyStyle::kNest && !now.crawler && now.stage == kSplashing) say(kCueAttack);
    }
    if ((now.state == Enemy::State::kAttacking && was.state != Enemy::State::kAttacking) ||
        (k.style == EnemyStyle::kPathFlyer && now.side != 0 && was.side == 0))
        say(kCueAttack);
    if (w.shots.size() > shots_before) say(kCueShot);
}

}  // namespace

void enemies_init(World& w, const Level& level) {
    w.health = max_health(w, level);
    w.enemies.clear();
    w.shots.clear();
    w.chips.clear();
    w.latched = false;
    w.arriving = true;
    for (size_t i = 0; i < level.spawns.size(); ++i) {
        const Spawn& s = level.spawns[i];
        for (int copy = 0; copy < slots_of(s); ++copy) {
            Enemy e;
            if (!make_enemy(w, level, i, w.enemies.size(), e)) break;
            e.state = Enemy::State::kAbsent;
            if (s.mode > kSpawnAgain && copy == 0) e.wait = static_cast<uint16_t>((s.mode - 1) * kGeneratorPeriod);
            w.enemies.push_back(e);
        }
    }
}

void hurt_player_from_terrain(World& w, const Level& level) { hurt_player(w, level); }

void apply_contacts(World& w, const Level& level) {
    if (w.bounce != 0) {
        // Only the pixels of the old position come back (0xB6BE); the fractions are those he has now.
        const auto back = [](Fixed pixel, Fixed now) { return Fixed::from_raw((pixel.raw & ~0xFFFF) | (now.raw & 0xFFFF)); };
        w.x = back(w.bounce_x, w.x) - w.vx;
        w.y = back(w.bounce_y, w.y);
        w.vx += Fixed::from_raw(w.vx.raw >> 1);
        w.vy = Fixed::from_raw(-w.bounce);
        w.on_ground = false;
        w.bounce = 0;
    }
    w.touched_before = w.touching;  // 0x844
    w.touching = false;
    if (w.struck) {
        w.struck = false;
        hurt_player(w, level);
    }
}

void enemies_step(World& w, Level& level, Fixed prev_x, Fixed prev_y, const std::pair<Fixed, Fixed>* partner) {
    w.motor = false;
    if (w.hurt_timer != 0) --w.hurt_timer;
    create_nearby(w, level);
    // Hatchlings join after the loop: adding them inside would move the enemies being stepped.
    std::vector<Enemy> hatched;
    size_t alive_crawlers = 0;
    for (const Enemy& e : w.enemies) alive_crawlers += e.crawler && e.state != Enemy::State::kGone ? 1u : 0u;
    for (Enemy& e : w.enemies) {
        const EnemyKind& k = level.enemy_kinds[e.kind];
        const Enemy was = e;
        const size_t shots_before = w.shots.size();
        // Slowed by the diamond power, a creature runs on one frame in four (0xE24); it can still be touched.
        const bool frozen = diamond_slows(w) && (w.frame & 3u) != 0;
        if (e.pose_age < 0xFFFF && !frozen) ++e.pose_age;
        if (e.spared_wait != 0) --e.spared_wait;
        // a blow shows as fewer hit points; the mouth counts its mouthfuls in them
        if (e.flash != 0) --e.flash;
        if (e.hits < e.seen_hits && k.kind != kSwallows) e.flash = kHitFlash;
        e.seen_hits = e.hits;
        const Hurried hurried(w, e, k);
        {
        // what it does, it does about the one of the two who is closer
        const StandIn minded(w, level, nearer_partner(w, e.x, e.y));
        switch (frozen ? Enemy::State::kGone : e.state) {  // kGone: nothing is done
            case Enemy::State::kAsleep: {
                const int dx = w.x.to_int() - e.x.to_int(), dy = w.y.to_int() - e.y.to_int();
                if (dx < -k.param[kHopWakeX] || dx > k.param[kHopWakeX] || dy < 0 || dy > k.param[kHopWakeY]) break;
                e.state = Enemy::State::kWalking;
                e.stage = kHopAppearing;  // it hangs there before it drops (0x3EA52)
                e.timer = 10;
                e.pose_age = 0;
                e.vy = Fixed::from_raw(k.param[kHopDropSpeed] + (e.pace != 0 ? 0x1000 : 0));  // 0x3EA7A
                break;
            }
            case Enemy::State::kWalking:
                if (k.style == EnemyStyle::kBouncer) {
                    bounce(e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kSpikeBall) {
                    spike_ball(w, e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kPouncer) {
                    pounce(w, e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kGuard) {
                    guard(w, e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kDropper) {
                    drop_on(w, e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kBounder) {
                    bound(e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kHead) {
                    head_step(w, e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kFace) {
                    face_step(w, e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kPillar) {
                    pillar_step(w, e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kArcher) {
                    shoot_arrows(w, e, k);
                    break;
                }
                if (k.style == EnemyStyle::kHurler) {
                    hurl(w, e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kSplitter) {
                    if (e.stage == kBurst) {
                        burst(e, k, hatched);
                    } else if (e.stage == kThrownOut) {
                        fly_out(e, level, k);
                    } else {
                        ++e.age;
                        if (e.stage == kOnFoot) walk(e, level, k);
                        set_pose(e, e.stage == kOnFoot ? EnemyAction::kWalkFast : EnemyAction::kWalk);
                    }
                    break;
                }
                if (k.style == EnemyStyle::kShy) {
                    sneak(w, e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kPursuer) {
                    pursue(w, e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kCharger) {
                    charge(w, e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kTurret) {
                    turret(w, e, k);
                    break;
                }
                if (k.style == EnemyStyle::kNest) {
                    if (e.crawler) {
                        crawl(w, e, level, k);
                    } else if (drip(w, e, level, k) &&
                               alive_crawlers < static_cast<size_t>(k.param[kNestMaxAlive])) {
                        Enemy young;
                        young.kind = e.kind;
                        young.crawler = true;
                        young.pace = hurried.own;
                        young.quick = e.quick;
                        young.hits = 1;
                        young.x = e.x;
                        young.y = e.floor_y;
                        young.right = w.x > e.x;
                        young.stage = kHatching;
                        young.timer = static_cast<uint16_t>(k.param[kNestHatchTicks]);
                        young.pose = static_cast<uint8_t>(EnemyAction::kWalkFast);
                        hatched.push_back(young);
                        ++alive_crawlers;
                    }
                    break;
                }
                if (k.style == EnemyStyle::kHopper) {
                    hop(w, e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kFlyer) {
                    cruise(w, e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kPathFlyer) {
                    if (pilot(e, k))
                        pilot_step(w, e, level);
                    else
                        path_fly(w, e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kBat) {
                    bat(w, e, level, k);
                    break;
                }
                if (k.style == EnemyStyle::kThrower) {
                    patrol_and_throw(w, e, level, k);
                    break;
                }
                spit(w, e, k);
                ++e.age;
                walk(e, level, k);
                if (k.kind == kStalker && k.param[kFireEvery] != 0 && e.age % static_cast<uint32_t>(k.param[kFireEvery]) == 1)
                    leave_flame(w, level, e);
                // The count is looked at after the step (the dragons of the second demo); due in the air, the attack
                // is skipped.
                if (k.attack_ticks != 0 && --e.attack_timer == 0) {
                    e.attack_timer = k.attack_period;
                    if (!e.falling) {
                        e.state = Enemy::State::kAttacking;
                        e.timer = static_cast<uint16_t>(k.attack_ticks + kAfterFlame);
                    }
                }
                break;
            case Enemy::State::kAttacking:
                if (--e.timer == 0) e.state = Enemy::State::kWalking;
                break;
            case Enemy::State::kStunned:
                spit(w, e, k);
                ++e.age;
                if (--e.timer == 0) {
                    e.state = Enemy::State::kWalking;
                    // The interrupted pause is not finished.
                    if (k.style == EnemyStyle::kTurret)
                        begin_step(e, k, static_cast<uint8_t>((e.stage + 1) % kTurretSteps));
                }
                break;
            case Enemy::State::kDying:
                if (e.thrown) {
                    e.x += e.vx;
                    e.y += e.vy;
                    e.vy += Fixed::from_raw(k.kind == 27 ? 0x6000 : 0x4000);
                    if (e.vy.raw > 0 && e.y.to_int() - w.camera_y.to_int() > 224 + 64) e.state = Enemy::State::kGone;
                    break;
                }
                // A hopper dying with nothing under it goes down at 2 px a frame, through everything (0x36664).
                if (k.style == EnemyStyle::kBounder) {
                    if (e.vy == Fixed{} && nothing_under(level, e)) e.vy = Fixed::from_int(2);
                    e.y += e.vy;
                }
                if (pilot(e, k)) {
                    if (e.stage == kPilotAloft) {
                        e.vy += Fixed::from_raw(0x4000);
                        e.y += e.vy;
                        if (e.y.to_int() - w.camera_y.to_int() > 224 + 128) e.state = Enemy::State::kGone;
                    }
                } else if (k.style == EnemyStyle::kPathFlyer && k.param[kPfDeathFall] != 0 &&
                    !edge_blocked(level, k, e.x.to_int(), e.y.to_int() + 1, kBottomEdge))
                    e.y += Fixed::from_raw(k.param[kPfDeathFall]);
                if (--e.timer == 0) e.state = Enemy::State::kGone;
                break;
            case Enemy::State::kGone:
            case Enemy::State::kAbsent: break;
        }
        }
        const Fixed drop = floor_drop(k);
        e.y += drop;
        // as it was before anyone touched it
        const bool was_live = e.state == Enemy::State::kWalking || e.state == Enemy::State::kAttacking;
        const auto contacts = [&](Fixed from_x, Fixed from_y) {
            const bool alive = e.state == Enemy::State::kWalking || e.state == Enemy::State::kAttacking;
            bool on_side = false;
            if (k.style == EnemyStyle::kWalker && k.param[kSideWidth] != 0 &&
                (e.state == Enemy::State::kWalking || e.state == Enemy::State::kStunned))
                on_side = side_parts(w, level, e, k, !w.dead && w.vy.raw >= 0, from_x, from_y);  // not while bouncing
            if (k.kind == kScorpion && alive && e.stage != 1 && !w.dead && w.vy.raw >= 0)
                on_side = tail_part(w, level, e, k, from_x, from_y);
            if (k.style == EnemyStyle::kTurret) {
                if (alive && !w.dead && out_of_hiding(e)) touch(w, level, e, mirrored_box(k, e.right), from_x, from_y);
            } else if (k.style == EnemyStyle::kNest) {
                // The nest itself cannot be touched.
                if (alive && e.crawler && !w.dead) touch(w, level, e, turned(k, e.side), from_x, from_y);
            } else if (alive && !w.dead && !on_side && !harmless(e, k) && !(k.style == EnemyStyle::kPouncer && (e.stage == kLatched || e.stage == kShakenOff))) {
                const bool tall = k.style == EnemyStyle::kPursuer && e.stage == 1;
                if (pilot(e, k)) {
                    touch(w, level, e, pilot_shape(k, e.right), from_x, from_y);
                } else if (k.style == EnemyStyle::kSplitter && e.stage == kOnFoot) {
                    touch(w, level, e, halved(k), from_x, from_y);
                } else {
                    touch(w, level, e, tall ? mirrored_box(reared(e, k), e.right) : k, from_x, from_y);
                }
            }
            // A stomp ends the attack with it.
            if (e.state == Enemy::State::kAttacking && e.timer > kAfterFlame && !w.dead) touch_attack(w, level, e, k);
        };
        if (w.strike >= 0 && &e == &w.enemies[static_cast<size_t>(w.strike)]) {  // for the checks
            if (e.state == Enemy::State::kWalking || e.state == Enemy::State::kAttacking) hit(e, k);
        }
        {
            const StandIn first(w, level, false);
            contacts(prev_x, prev_y);
        }
        if (partner != nullptr && partner_in_play(w)) {
            const StandIn second(w, level, true);
            contacts(partner->first, partner->second);
        }
        e.y -= drop;
        e.pace = hurried.own;
        voice(w, k, was, e, shots_before);
        drop_eyes(w, level, level.enemy_kinds[e.kind], was, e);
        shed(w, level.enemy_kinds[e.kind], was, e, hatched);
        if (k.style == EnemyStyle::kBat && e.state == Enemy::State::kDying && e.timer + 2 == k.die_ticks)
            shed_wings(w, level, e, hatched);
        // The motor of a flying machine (0x34F18): heard from 160 px to the sides, 160 above to 80 below.
        if (k.style == EnemyStyle::kPathFlyer && k.cues[kCueSpecial] != 0 && was_live && !pilot(e, k)) {
            const auto hears = [&](const Player& p) {
                const int dx = e.x.to_int() - p.x.to_int(), dy = e.y.to_int() - p.y.to_int();
                return dx >= -160 && dx <= 160 && dy >= -160 && dy <= 80;
            };
            if (hears(w) || (partner_in_play(w) && hears(*w.partner))) w.motor = true;
        }
    }
    w.strike = -1;
    w.enemies.erase(std::remove_if(w.enemies.begin(), w.enemies.end(),
                                   [](const Enemy& e) { return (e.crawler || e.born) && e.state == Enemy::State::kGone; }),
                    w.enemies.end());
    w.enemies.insert(w.enemies.end(), hatched.begin(), hatched.end());
    remove_far(w, level);
    retire(w, level);
    fly_shots(w, level);  // projectiles outlive whoever fired them
}

namespace {

// A blow on whatever is in the box: of a helmet's power, or of a gem. Returns what was met.
// The box by which `e` can be touched, or null: the same for what hurts the player and for what hits the creature.
const EnemyKind* contact_shape(const Enemy& e, const EnemyKind& base, EnemyKind& shaped) {
    const bool alive = e.state == Enemy::State::kWalking || e.state == Enemy::State::kAttacking;
    if (!alive || harmless(e, base) || (base.style == EnemyStyle::kPouncer && e.stage == kLatched)) return nullptr;
    // nests and hiding turrets cannot be touched
    if (base.style == EnemyStyle::kTurret) {
        if (!out_of_hiding(e)) return nullptr;
        shaped = mirrored_box(base, e.right);
    } else if (pilot(e, base)) {
        shaped = pilot_shape(base, e.right);
    } else if (base.style == EnemyStyle::kSplitter && e.stage == kOnFoot) {
        shaped = halved(base);
    } else if (base.style == EnemyStyle::kPursuer && e.stage == 1) {
        shaped = mirrored_box(reared(e, base), e.right);
    } else if (base.style == EnemyStyle::kNest) {
        if (!e.crawler) return nullptr;
        shaped = turned(base, e.side);
    } else {
        return &base;
    }
    return &shaped;
}

// What reaches a creature: a helmet's attack (0x1C whatever it is), a gem or the Eyeclops' wave (by the table), or what
// kills outright (the code -1 a sliding block gives).
enum class Blow : uint8_t { kPower, kGem, kCrush };

GemHit blow(World& w, const Level& level, int left, int top, int width, int height, Blow by) {
    const bool gem = by == Blow::kGem, crush = by == Blow::kCrush;
    // The kinds a gem counts as a landing on (0x2C in the table at 0x1EBE), and the one that only swallows it.
    constexpr uint32_t kLandedOn = 1u << 3 | 1u << 8 | 1u << 9 | 1u << 10 | 1u << 11 | 1u << 13 | 1u << 16 | 1u << 17 |
                                   1u << 18 | 1u << 19 | 1u << 20 | 1u << 26 | 1u << 28;
    for (Shot& s : w.shots) {  // an orb or an arrow can be struck down
        const int sx = s.x.to_int() + s.box_x, sy = s.y.to_int() + s.box_y;
        if (s.guide == 0 || s.guide == Shot::kPeek || s.guide == Shot::kEyeball || s.guide == Shot::kPopping || s.box_w == 0 || sx >= left + width || sx + s.box_w <= left || sy >= top + height ||
            sy + s.box_h <= top)
            continue;
        pop(s);  // without a popping animation it is removed with the next flight of the shots
        return GemHit::kHit;
    }
    for (Enemy& e : w.enemies) {
        const EnemyKind& base = level.enemy_kinds[e.kind];
        EnemyKind shaped;
        const EnemyKind* k = contact_shape(e, base, shaped);
        if (k == nullptr) continue;
        const int sag = e.stopped && k->head_lift != 0 ? 2 : 0;
        const int bx = e.x.to_int() + k->box_x, by = (e.y + floor_drop(base)).to_int() + k->box_y + sag;
        if (bx >= left + width || bx + k->box_w <= left || by >= top + height || by + k->box_h <= top) continue;
        if (gem && base.kind == kSwallows) return GemHit::kSpent;
        const bool landed = gem && base.kind < 32 && (kLandedOn >> base.kind & 1u) != 0;
        // A gem that stays would count again on every frame against the heads' own count: it is used up there.
        const GemHit met = base.style == EnemyStyle::kFace ? GemHit::kSpent : GemHit::kHit;
        if (!landed && (base.flags & kStrikeImmune) != 0) continue;
        // a blow that would do nothing does not count: from the front of a shy one, or at a leaping guard
        const bool counts = !(base.style == EnemyStyle::kShy && (e.stage == 1 || e.right != (w.x > e.x))) &&
                            !(base.style == EnemyStyle::kGuard && (e.stage == kVaulting || e.stage == kKnockedDown));
        if (crush && base.kind >= 32) continue;  // not the last boss and its parts
        if ((counts || landed || crush) && spare(w, e, base)) return met;
        const Enemy was = e;
        if (crush) {
            die(e, base);
            e.flash = kHitFlash;
        } else if (landed) {
            hit(e, base);
        } else if (base.style == EnemyStyle::kShy) {
            if (!hit_shy(w, e, base)) continue;
            voice(w, base, was, e, w.shots.size());
            drop_eyes(w, level, level.enemy_kinds[e.kind], was, e);
            std::vector<Enemy> young;
            shed(w, level.enemy_kinds[e.kind], was, e, young);
            w.enemies.insert(w.enemies.end(), young.begin(), young.end());
            return met;
        } else
        // Unlike a stomp, a power also hurts the kinds that cannot be stomped: one hit point each (0x3A5A0).
        if ((base.flags & kStompImmune) == 0) {
            // A leaping guard takes no notice of powers (0x3D878 looks only for touches and stomps).
            if (base.style != EnemyStyle::kGuard || (e.stage != kVaulting && e.stage != kKnockedDown)) hit(e, base);
        } else if (e.hits <= 1) {
            die(e, base);
            e.flash = kHitFlash;
        } else {
            --e.hits;
            e.state = Enemy::State::kStunned;
            e.timer = base.hurt_ticks;
            set_pose(e, EnemyAction::kHurt);
        }
        voice(w, base, was, e, w.shots.size());
        drop_eyes(w, level, level.enemy_kinds[e.kind], was, e);
        std::vector<Enemy> young;
        shed(w, level.enemy_kinds[e.kind], was, e, young);
        w.enemies.insert(w.enemies.end(), young.begin(), young.end());  // `e` is not used past here
        return met;
    }
    return GemHit::kNone;
}

}  // namespace

bool enemies_within(const World& w, const Level& level, int left, int top, int right, int bottom) {
    for (const Enemy& e : w.enemies) {
        const EnemyKind& base = level.enemy_kinds[e.kind];
        EnemyKind shaped;
        const EnemyKind* k = contact_shape(e, base, shaped);
        if (k == nullptr) continue;
        const int x = e.x.to_int() + k->box_x, y = (e.y + floor_drop(base)).to_int() + k->box_y;
        if (x <= right && x + k->box_w >= left && y <= bottom && y + k->box_h >= top) return true;
    }
    return false;
}

bool enemies_strike(World& w, const Level& level, int left, int top, int width, int height) {
    return blow(w, level, left, top, width, height, Blow::kPower) != GemHit::kNone;
}

GemHit enemies_gem(World& w, const Level& level, int left, int top, int width, int height) {
    return blow(w, level, left, top, width, height, Blow::kGem);
}

void enemies_crush(World& w, const Level& level, int left, int top, int width, int height) {
    blow(w, level, left, top, width, height, Blow::kCrush);
}

}  // namespace ws

// Level data in the engine's own format (docs/public/FORMAT.md). No knowledge of any original game.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/fixed.hpp"

namespace ws {

inline constexpr int kBlockSize = 16;  // pixels
inline constexpr int kLevelColours = 64;

enum class Shape : uint8_t {
    kEmpty = 0,
    kSolid = 1,
    kSlopeUpRight = 2,
    kSlopeUpLeft = 3,
    kHidden = 4,
};

struct LevelColour {
    uint8_t r = 0, g = 0, b = 0;
};

// What a cell does when the player hits it.
enum class Block : uint8_t {
    kPlain = 0,
    kBreakable = 1,  // breaks when hit from below
    kPrize = 2,      // spent by a hit from below, then breakable
    kRubber = 3,     // bounces the player
    kIce = 4,        // slippery; breaks into three shards flying onwards, which break what they hit
    kRiser = 5,      // moves up one cell when hit from below
    kGrower = 6,     // hit from below: copies itself into the free cells above, or vanishes if there are none
    kSlider = 7,     // a charge sends the far end of its row sliding
    kCrumbler = 8,   // touched: fires shards (directions in `content`), blinks and is gone
    kSpiker = 9,     // grows spikes on the sides in `content` while the player is near
    kCountdown = 10,  // hit from below: shakes, counts from 9 to 0 and throws off its lid
};

struct Trigger {
    uint32_t cell = 0;  // map index
    Block kind = Block::kPlain;
    Shape under_shape = Shape::kEmpty;
    uint16_t revealed = 0;  // block shown when a hidden cell is revealed
    uint8_t content = 0;    // prize: what comes out (0..15, see Item in world.hpp)
    bool two_hits = false;  // prize: the first hit only changes the look
    uint16_t under = 0;     // block left when the cell breaks
};

// Standing on this cell long enough leads to another level.
struct Exit {
    uint32_t cell = 0;  // map index
    uint16_t level = 0;
    int16_t x = 0, y = 0;  // arrival point (pixels)
};

struct Spawn {
    uint8_t kind = 0;
    uint8_t extra_hits = 0;  // hits needed beyond the first
    uint8_t pace = 0;        // 0 slow, 1 fast, 2 fastest
    int16_t x = 0, y = 0;
    uint8_t mode = 0;        // kSpawnOnce
};

// What Spawn::mode says about an enemy that has been removed (killed, or left far behind).
inline constexpr uint8_t kSpawnOnce = 0;   // gone for good
inline constexpr uint8_t kSpawnAgain = 1;  // comes back after a while
// 2..5: a generator, which makes one every (mode - 1) periods and keeps up to kGeneratorAlive of them.
inline constexpr uint8_t kSpawnModes = 6;
inline constexpr int kGeneratorAlive = 3;
inline constexpr int kGeneratorPeriod = 240;  // frames
inline constexpr int kSpawnDelay = 360;       // frames before an enemy comes back

inline constexpr uint8_t kTurnsAtLedges = 1;  // otherwise walks off them
inline constexpr uint8_t kStopsWhenHit = 2;   // a hit that does not kill leaves it standing for good
inline constexpr uint8_t kStompImmune = 4;    // landing on it does nothing to it (it is still bounced off)
inline constexpr uint8_t kHoldsAtWalls = 8;   // waits at a wall instead of turning round
inline constexpr uint8_t kStrikeImmune = 16;  // the helmet attacks do nothing to it
inline constexpr uint8_t kPuffDeath = 32;     // goes in the common puff (0x345E4) instead of pictures of its own

// The movement code of a kind.
enum class EnemyStyle : uint8_t {
    kWalker = 0,
    kHopper = 1,  // hidden until the player passes below, then drops and hops towards them
    kFlyer = 2,   // flies to and fro and shoots sideways, down or diagonally at the player
    kThrower = 3,  // two-piece walker that stops to throw, and runs away harmlessly when beaten
    kNest = 4,     // drips from the ceiling; the puddle hatches creatures that crawl along any surface
    kTurret = 5,   // comes out of hiding, takes aim, shoots and hides again
    kBouncer = 6,  // a ball: rolls sideways, falls and bounces for ever; any hit destroys it
    kCharger = 7,  // patrols; rushes at a player who comes near
    kPouncer = 8,  // patrols a floor, leaps at a player above it and latches on until shaken off
    kSpikeBall = 9,  // bounces unevenly, leaving embers on the floor
    kPathFlyer = 10,  // drifts along randomly chosen headings; may chase the player and drop bombs
    kBat = 11,        // follows a script of waiting and flying, and swoops at a player below it
    kPursuer = 12,    // walks after the player and rears up to strike when close
    kShy = 13,        // walks after the player, curls up when looked at from close by, and shrugs off stomps
    kSplitter = 14,   // stands still; one blow and two walkers jump out of it
    kHurler = 15,     // walks after the player and throws an orb that homes in on him
    kArcher = 16,   // a fixed archer whose arrows turn towards the player
    kDropper = 17,  // appears above the player, falls, lies there for a while and fades away
    kBounder = 18,  // hops to and fro; can only be hurt while it rests between two hops
    kGuard = 19,    // walks, raises or lowers its shield against blows, and leaps forward now and then
    kHead = 20,     // one of the flying heads of a boss: follows a script, throws boomerangs, opens the goal when all die
    kPillar = 21,   // the column behind the heads of one boss: follows their script and falls apart after them
    kFace = 22,     // the last boss: a face with twelve eyes that closes in on the player and spits little heads
};
// What an enemy can be heard doing; a kind lists the original's sequence for each, 0 for silence.
enum EnemyCue {
    kCueAttack,  // starts an attack (a nest: its drop splashes; a flyer: starts bombing)
    kCueShot,    // lets something fly
    kCueHurt,
    kCueDie,
    kCueOut,  // comes out of hiding, appears
    kCueIn,   // goes back into hiding
    kCueStep,     // a footfall of a walker
    kCueSpecial,  // a guard's shield taking a blow; a flying machine's motor, on while the player is near
    kEnemyCues = 8
};
inline constexpr int kEnemyParams = 32;
inline constexpr int kPathWords = 192;  // EnemyKind::path
// Meaning of EnemyKind::param for a hopper (distances in pixels, speeds 16.16, times in frames).
enum HopperParam {
    kHopWakeX, kHopWakeY,            // wakes when the player is this near sideways and no further below
    kHopDropSpeed,                   // initial fall
    kHopJumpVy, kHopJumpVx,          // take-off, pace 0
    kHopStrongVy, kHopStrongVx,      // take-off, pace 1
    kHopSit, kHopCrouch,             // rest after landing, then crouch before jumping
    kHopKnockDown,                   // fall speed after being stomped in the air
};

// Meaning of EnemyKind::param for a flyer. Boxes are x, y, width, height from the muzzle, facing left.
enum FlyerParam {
    kFlyShotSpeed, kFlyDiagonalSpeed,
    kFlyMuzzle,     // height of the muzzle above the position
    kFlyDiagonalShift,
    kFlyWindUp,     // frames between aiming and shooting
    kFlyLevelBand,  // shoots sideways when the player is this near in height
    kFlyAimBand,    // tolerance of the downward and diagonal shots
    kFlySideBox = 7, kFlyDownBox = 11, kFlyDiagonalBox = 15,
};

// Meaning of EnemyKind::param for a thrower. It also uses shot_period (head cycle), shot_delay (tick of
// the cycle at which it may throw) and the other shot_* fields.
enum ThrowerParam {
    kThrowTurnStep,  // frames per step of turning the head towards the player
    kThrowRelease,   // frames from the throwing pose to the projectile
    kThrowPose,      // length of the throwing pose
    kThrowEvery,     // unused: below pace 2 the throw is a matter of chance
    kThrowFleeSpeed,
};

// Meaning of EnemyKind::param for a nest. The contact box and die_ticks are those of its creatures.
enum NestParam {
    kNestCrawlSpeed,  // pace 0; pace 1 and 2 are twice and three times as fast
    kNestDripTicks,   // length of the drip animation before the drop falls
    kNestGravity,     // of the drop
    kNestSplashTicks,
    kNestPuddleSteps,  // drops that grow the puddle before one hatches
    kNestHatchTicks,
    kNestMaxAlive,  // creatures alive at once, over all nests
};

// Meaning of EnemyKind::param for a turret (all frames). It also uses the shot_* fields; shot_delay is the
// time from the start of the shooting pose to the projectile.
enum TurretParam {
    kTurretRise,  // coming out and going back
    kTurretGlow,  // the five pauses between the lamp changing, before the shot
    kTurretAfterShot = kTurretGlow + 5,
    kTurretHidden,
    kTurretPeek,  // shown facing the other way, without shooting
    kTurretShotPose,
};

// Meaning of EnemyKind::param for a charger. Speeds are for pace 0, 1 and 2.
enum ChargerParam {
    kChargeSpeed,  // three values
    kChargeNear = 3,  // starts when the player is this near sideways
    kChargeKeep,      // stops when the player gets further than this
    kChargeCooldown,  // frames before the next rush, after a rush or a hit
    kChargeArmoured,  // not 0: cannot be hurt while rushing
    kChargeFollow,    // not 0: while patrolling, turns to a player further away than this sideways
    kChargeLeapEvery,  // not 0: every so many frames (at any time during a rush) it leaps at a player who is near
    kChargeLeapNear,   // ... this near sideways
    kChargeLeapWait,   // frames crouched before the leap, and again after landing
    kChargeLeapVx,     // 16.16, speed, gain per frame and gravity of the leap
    kChargeLeapVy,     // upwards
    kChargeLeapGain,
    kChargeLeapGravity,
};

// Meaning of EnemyKind::param for a dropper (frames; max_fall caps the fall, the box gives the room it needs).
enum DropperParam {
    kDropHeight,  // three values by pace: appears this far above the player
    kDropGravity = 3,  // three values by pace
    kDropWait = 6,    // waits this long, plus a random part up to kDropWaitSpread
    kDropWaitSpread,
    kDropAppear,  // length of appearing, of lying on the ground and of fading
    kDropLie,
    kDropFade,
};

// Meaning of EnemyKind::param for a bounder. `speed` is its sideways speed, gravity is fall_accel.
enum BounderParam {
    kBoundVy,      // upwards speed of a hop, 16.16
    kBoundRest,    // frames on the ground before the next hop
    kBoundRise,    // ... the last of which show it getting ready
    kBoundRecoil,  // frames it is out of reach after a hit
    kBoundBounce,  // upwards speed of the player after hitting it, 16.16
    kBoundMargin,  // turns this far from the sides of the level
    kBoundBack,    // from this x on it sets out leftwards (0: never)
};

// Meaning of EnemyKind::param for a guard (distances in pixels from its feet, speeds 16.16). It walks with the speeds and
// flags of the kind.
enum GuardParam {
    kGuardWaitLong,  // frames between leaps, alternately
    kGuardWaitShort,
    kGuardFar,       // further than this sideways it turns to the player
    kGuardAboveNear, kGuardAboveFar,  // the shield goes up for a player this high above ...
    kGuardAboveWide,                  // ... and this near sideways
    kGuardKeep,       // and stays up while the player is no higher than this
    kGuardLowWide,    // the shield goes low for helmet 3 this near sideways, at about the height of the feet
    kGuardLowDepth,   // ... no higher than this
    kGuardBoltWide,   // ... and for a bolt this near sideways
    kGuardLeapOn, kGuardLeapBack,  // sideways speed of a leap rightwards and leftwards
    kGuardLeapVy, kGuardGravity,
    kGuardKnock,      // downwards speed after a blow in the air
    kGuardCharge,     // a charging player this near sideways makes it leap at once
    kGuardDownGravity,  // gravity of the fall that follows the last blow, taken in the air
};

// Meaning of EnemyKind::param for a boss head. Its movement is a script in Level::scripts: the number of legs, then
// per leg (frames, vx, vy) in 16.16; the legs repeat. Its eyes (and the orb of type 36) are drawn with the art of the
// level's kind kBossParts.
enum HeadParam {
    kHeadFlash,     // frames after a hit during which no other counts
    kHeadWatch,     // it attacks a player whose feet are between its own and this far above
    kHeadThrowAt,   // frames from the start of an attack to the throw
    kHeadPose,      // length of the whole attack pose
    kHeadShotDx,    // the thrown thing starts this far ahead
    kHeadShotSpeed, // 16.16
    kHeadShotBack,  // boomerang: taken from its speed each frame, so that it comes back
    kHeadShotLife,
    kHeadShotBox,   // x, y, width, height
    kHeadThrows = kHeadShotBox + 4,  // 0: a boomerang; 1: an orb that stops and stays
    kHeadShotFlight,                 // orb: frames before it stops
    kHeadRestBox,                    // orb: x, y, width, height once stopped
    kHeadEyeY = kHeadRestBox + 4,    // eyes: height from the head's position
    kHeadEyes,                       // 5 offsets of one eye, then 5 of the other, by how far the head is turned
    kHeadScripts = kHeadEyes + 10,   // 3 offsets into Level::scripts, by Enemy::pace
};
static_assert(kHeadScripts + 3 <= kEnemyParams);

// Meaning of EnemyKind::param for a pillar: per piece (height from the position, then the speed it flies off with, x
// and y, 16.16). The first piece is drawn with frame 0 of its walk, the last with frame 2, the others with frame 1.
inline constexpr int kPillarPieces = 9;
enum PillarParam {
    kPillarPiece,
    kPillarGravity = kPillarPiece + 3 * kPillarPieces,  // of a falling piece
    kPillarScript,                                      // offset into Level::scripts
};
static_assert(kPillarScript < kEnemyParams);

// Meaning of EnemyKind::param for the face (frames; speeds and accelerations 16.16). `speed` is its sideways speed.
// EnemyKind::path holds, for each blow, the eye it lands on (0..5 left, top to bottom, 6..11 right); an eye's first
// blow brings it forward, the second puts it back, the third knocks it out. The blow after the last one kills.
enum FaceParam {
    kFaceRise,        // upwards and
    kFaceFall,        // downwards speed towards the player
    kFaceAnchor,      // it moves down while the player's feet are below its position plus this
    kFaceSideAfter,   // blows before it also moves sideways
    kFaceShake,       // length of the death: shaking,
    kFaceBreak,       // then flying apart
    kFaceJaw,         // mouth: shut, half, open; then the pose before the next one (slow);
    kFaceSpitBox = kFaceJaw + 8,  // ... and fast: that pose, shut, half, open. Box of a little head,
    kFaceDartBox = kFaceSpitBox + 4,  // of what it fires,
    kFaceGrow = kFaceDartBox + 4,     // the little head falls this long
    kFaceGrowGravity,
    kFaceChase,      // then follows the player
    kFaceAccel,
    kFaceCharge,     // then stops and fires
    kFaceDartAccel,
    kFaceDartLife,
    kFacePeek,       // length of the little face in an emptied socket; the boss stands still meanwhile
};
static_assert(kFacePeek < kEnemyParams);
inline constexpr int kFaceEyes = 12;
inline constexpr int kFaceBlows = 36;  // on eyes
// Its colour 15 runs through 32 shades of red (0x379E8); they are in EnemyKind::path from here, as console colour words.
inline constexpr int kFaceColours = 64, kFaceColourCount = 32;
inline constexpr int kFaceEyeDx = 12, kFaceEyeTop = -86, kFaceEyeStep = 16;  // where the eyes are, from its position

inline constexpr uint8_t kBossParts = 33;

// Meaning of EnemyKind::param for a walker (all 0: a plain one). The side boxes are a pair of parts, mirrored ahead and
// behind, that hurt to touch; they are drawn (action kAttack, kEffect when dying) kSideAt pixels out.
enum WalkerParam {
    kSideNear,  // the box starts this far from the middle
    kSideWidth,
    kSideY,
    kSideHeight,
    kSideAt,
    kSideDrills,  // not 0: the part in front breaks the blocks it runs into
};

// Meaning of EnemyKind::param for a pursuer (distances in pixels).
enum PursuerParam {
    kPursueFar,     // nearer than this sideways, pace 2 sprints
    kPursueNear,    // strikes a player this near, in front of it ...
    kPursueAbove,   // ... and no further above
    kPursueBelow,   // ... or below its feet
    kPursueSprint,  // 16.16, speed of pace 2 when near
    kPursueTicks,   // frames a strike lasts at least; it goes on while the player stands still
    kPursueBoxX,    // contact box while striking (x, y, width, height, facing left)
    kPursueBoxY,
    kPursueBoxW,
    kPursueBoxH,
    kPursueStingFrom,  // the frames of the strike in which the box is the longer one below
    kPursueStingTo,
    kPursueStingX,
    kPursueStingY,
    kPursueStingW,
    kPursueStingH,
};

// Meaning of EnemyKind::param for a shy walker.
enum ShyParam {
    kShyNear,  // curls up when the player is this near sideways and looking at it
    kShyFar,   // after a wall turned it, it looks for the player again only from further than this
};

// Meaning of EnemyKind::param for a splitter (speeds 16.16). The box is that of the walkers that come out.
enum SplitterParam {
    kSplitOut,  // they appear this far to either side
    kSplitVx,   // and are thrown outwards ...
    kSplitVy,   // ... and up
    kSplitGravity,
    kSplitDrag,  // sideways slowing per frame
    kSplitStop,  // they start walking when this slow
    kSplitBoxX,
    kSplitBoxY,
    kSplitBoxW,
    kSplitBoxH,
    kSplitCapY,     // the piece that circles above the parent: height and, per step, x
    kSplitCapTicks,
    kSplitCapX,     // eight values
};

// Meaning of EnemyKind::param for a hurler (speeds 16.16, times in frames).
enum HurlerParam {
    kHurlNear,    // nearer than this sideways it does not turn round
    kHurlFar,     // after a wall turned it, it looks for the player again only from this far
    kHurlFirst,   // frames before the first throw, and between throws
    kHurlEvery,
    kHurlPose,    // length of the throw, and the frame of it in which the orb leaves
    kHurlRelease,
    kHurlDx,      // where the orb appears: ahead, and relative to the feet
    kHurlDy,
    kHurlVx,
    kHurlPull,    // gain per frame towards the target, per axis, and its cap
    kHurlMax,
    kHurlAim,     // the target is this far below the player's feet
    kHurlCoast,   // frames without steering after a bounce
    kHurlBoxX,    // box of the orb
    kHurlBoxY,
    kHurlBoxW,
    kHurlBoxH,
};

// Meaning of EnemyKind::param for an archer. It aims level (table 0) or upwards (table 1).
enum ArcherParam {
    kArcherPose,       // three values: frames of each of the three poses before the shot
    kArcherRest = 3,   // frames after it
    kArcherOffsets,    // two tables of three (x, y): where the loaded arrow sits in each pose, facing left
    kArcherDirs = 16,  // two tables of two: heading of the arrow, facing left and right
    kArcherTurn = 20,  // three values by pace: frames between turns of an arrow
    kArcherBoxX = 23,  // box of an arrow
    kArcherBoxY,
    kArcherBoxW,
    kArcherBoxH,
};
// Its EnemyKind::path: the 28 headings of an arrow (vx, vy, 16.16), the angle table (steps from level for
// 8 * |dy| / |dx| = 0..63) and per heading the arrow's frame index, plus 256 when mirrored.
inline constexpr int kHeadings = 28;
inline constexpr int kArcherAngles = 2 * kHeadings;
inline constexpr int kArcherFrames = kArcherAngles + 64;

// Meaning of EnemyKind::param for a pouncer. Values are indexed by pace (0..2), speeds are those of the kind.
enum PouncerParam {
    kPounceRange,       // three values: how far ahead it notices the player
    kPounceStrength = 3,  // three values: base of the leap's speed in px/frame
    kPounceShakes = 6,    // turns of the player needed to shake it off
    kPounceRideDx,        // where it sits on the player, in front of the facing
    kPounceRideDy,
};

// Meaning of EnemyKind::param for a spike ball (the bouncing fireball). Gravity is fall_accel, the sideways speed is `speed`.
enum SpikeBallParam {
    kSpikeBounceCap,  // fastest upward speed after a bounce (negative)
    kSpikeEmberLife,  // frames an ember stays
    kSpikeEmberMax,   // embers alive at once
    kSpikeEmberLook,  // 1: floor embers exist
    kSpikeEmberBox = 4,  // x, y, w, h of an ember, facing left
    kSpikeSparkBox = 8,  // the same for the spark left on a slope (pictures: EnemyAction::kEffect)
    // Flight angle 8 * |vy| / |vx| (0..63) at which the picture tilts one, two and three steps from level.
    kSpikeTilt = 12,
};

// Meaning of EnemyKind::param for the walker that leaves flames behind (type 0); zero for the other walkers.
enum FireWalkerParam {
    kFireEvery = 8,  // past the walker's side parts; frames of a round of its walk: a flame at the start of each
    kFireLife,   // frames a flame stays
    kFireMax,    // flames alive at once
    kFireBox = 12,  // x, y, w, h of a flame
};

// EnemyKind::path of that walker: three sets of the colours 1..7 of its pictures, as console colour words. They turn
// in the order 0, 1, 2, 1, three frames each.
inline constexpr int kFireColours = 7, kFireColourSets = 3, kFireColourFrames = 3;

// Meaning of EnemyKind::param for a path flyer. Values marked [3] are indexed by pace. EnemyKind::path holds
// 16 headings to pick from at random (target vx, target vy, acceleration x, acceleration y, 16.16) and,
// from word 64, 16 more to take in turn.
enum PathFlyerParam {
    kPfPeriod,           // [3] frames a heading lasts
    kPfDoubleAccel = 3,  // [3] 1: accelerations are doubled
    kPfDoubleTarget = 6, // [3] 1: target speeds are doubled
    kPfChase = 9,        // [3] 1: homes in sideways on a player below
    kPfBombs = 12,       // 0: no bombs; else drops this many, one after the other
    kPfBombGap,          // frames between bombs
    kPfBombHold,         // frames it hovers after the first bomb
    kPfBombSpeed,
    kPfBombBox,          // x, y, w, h of a bomb (4 values)
    kPfBombDx = 20,      // where the bomb starts, ahead of the facing, and below the position
    kPfBombDy,
    kPfSequence,         // 1: after the first heading, take the second list in turn
    kPfChaseRange,       // chases a player this near sideways
    kPfChaseSpeed,
    kPfChaseAccel,
    kPfBombAlign,        // drops bombs when this near sideways
    kPfKnock,            // speed it is pushed down at after the first hit; 0 = a single hit kills
    kPfRiderDx,          // the rider shown after the first hit, ahead of the facing and above the position
    kPfRiderDy,
    kPfDeathFall,        // how fast it falls while it dies
};
// The pilot who jumps out of a flying machine brought down (0x355E2): its contact box facing left (x, y, width,
// height) is in EnemyKind::path from this word.
inline constexpr int kPfPilotBox = 128;

// Meaning of EnemyKind::param for a bat. EnemyKind::path holds, from word 0, three scripts of eight words
// each: (frames, command) pairs ending with command 255; from word 48 the swoop, as entries of four
// words: (0, vx, vy, frame << 16 | frames), (1) turn round, (2) drop an egg, (3) end.
enum BatCommand { kBatWait, kBatMove, kBatTurn, kBatFace, kBatSwoop, kBatMoveWatch, kBatRise, kBatEnd = 255 };
enum BatParam {
    kBatDiveFront,   // the player is this many times further down than aside, in front of a bat facing left
    kBatDiveBehind,  // the same for a bat facing right
    kBatEggDx,       // where the egg appears
    kBatEggDy,
    kBatEggSpeed,
    kBatEggBox,      // x, y, w, h (4 values)
};
inline constexpr int kBatScript = 0, kBatSwoopAt = 48;

// How one kind of enemy behaves in this level. Spawns of kinds not listed stay inert.
struct EnemyKind {
    uint8_t kind = 0;
    uint8_t variant = 0;                    // colour variant: picks the sprite file
    int32_t speed = 1 << 15;                // 16.16 pixels per frame
    int32_t fast_speed = 3 << 15;           // tougher individuals (pace 1)
    uint16_t half = 8, height = 16;         // body against the terrain
    int16_t box_x = -8, box_y = -16;        // contact box from the position (bottom centre)
    int16_t box_w = 16, box_h = 16;
    uint16_t turn_first = 240, turn_second = 60;  // frames before turning round, alternating; 0 = never
    uint16_t hurt_ticks = 30;               // standstill after a hit that did not kill
    uint16_t die_ticks = 60;
    // Ranged attack: every so often it stands still while something hurtful appears in front of it.
    uint16_t attack_first = 0, attack_period = 0;  // frames of walking between attacks
    uint16_t attack_ticks = 0;                     // how long it lasts; 0 = no attack
    int16_t reach = 0;                             // distance of the attack from the enemy
    int16_t attack_x = 0, attack_y = 0, attack_w = 0, attack_h = 0;  // its hurting box
    uint8_t flags = 0;                  // kTurnsAtLedges, kStopsWhenHit
    int32_t fastest_speed = 3 << 15;    // pace 2
    int32_t fall_accel = 1 << 14;       // 16.16 per frame
    int32_t max_fall = 16 << 16;
    int16_t head_lift = 0;              // 0: one piece; else a head drawn this far above the legs
    // Projectiles, fired every `shot_period` frames (pace 2: `shot_period_fast`), `shot_delay` into each.
    uint16_t shot_period = 0, shot_period_fast = 0, shot_delay = 0;  // period 0 = none
    int32_t shot_speed = 0;
    int16_t shot_dx = 0, shot_dy = 0;   // start: ahead of the enemy, and relative to its feet
    int16_t shot_x = 0, shot_y = 0, shot_w = 0, shot_h = 0;  // hurting box (facing left)
    EnemyStyle style = EnemyStyle::kWalker;
    std::array<int32_t, kEnemyParams> param{};  // style specific
    std::array<int32_t, kPathWords> path{};     // style specific tables
    std::array<uint8_t, kEnemyCues> cues{};     // EnemyCue
};

// Two playing together have more to do against the bosses (the port's own balance): the heads take half as many blows
// again, and each of the last one's eyes takes four in place of three.
inline int head_hits_for_two(int hits) { return hits * 3 / 2; }
inline int face_eye_lives(bool two) { return two ? 4 : 3; }
inline int face_blows(bool two) { return two ? kFaceBlows + kFaceEyes : kFaceBlows; }

// The eye the blow numbered `blow` (from 0) lands on, or -1: the order is the original's table; for two, the third
// blow of each eye is given twice over.
inline int face_blow_eye(const EnemyKind& k, int blow, bool two) {
    std::array<int, kFaceEyes> named{};
    for (int i = 0, at = 0; i < kFaceBlows; ++i) {
        const int eye = k.path[static_cast<size_t>(i)];
        const bool third = eye >= 0 && eye < kFaceEyes && ++named[static_cast<size_t>(eye)] == 3;
        for (int times = two && third ? 2 : 1; times > 0; --times, ++at)
            if (at == blow) return eye;
    }
    return -1;
}

// How often eye `eye` has been hit after `blows` blows: 0 as new, odd forward, even back, face_eye_lives() gone.
inline int face_eye_hits(const EnemyKind& k, int eye, int blows, bool two) {
    int hits = 0;
    for (int i = 0; i < blows && i < face_blows(two); ++i)
        if (face_blow_eye(k, i, two) == eye) ++hits;
    return hits;
}

// Player movement parameters. Speeds and accelerations are 16.16 pixels per frame (per frame). The
// defaults are the engine's own; a level file may override them (PHYS chunk).
struct Physics {
    int32_t walk_max = 3 << 16;
    int32_t walk_accel = 3 << 12;
    int32_t walk_decel = 2 << 12;        // also friction with no direction held
    int32_t turn_decel_right = 4 << 12;  // walking right while still moving left
    int32_t turn_decel = 4 << 12;        // every other reversal
    int32_t run_max = 3 << 16;           // run button held
    int32_t run_accel = 3 << 12;
    int32_t air_accel = 3 << 12;         // x1.5 with the run button held
    int32_t air_max = 3 << 16;
    int32_t air_friction = 2 << 12;
    int32_t air_overspeed_decel = 1 << 10;
    int32_t gravity = 3 << 12;
    int32_t gravity_jump_held = 3 << 12;  // while rising with jump held
    int32_t max_fall = 6 << 16;
    int32_t jump_unit = 1184;             // take-off speed = unit * (256 + |vx| * 16)
    int32_t half_width = 7;               // pixels
    int32_t height = 24;
    // Crouching (down held): no jumping, its own body and speeds.
    int32_t crouch_half_width = 7;
    int32_t crouch_height = 16;
    int32_t crawl_max = 1 << 16;
    int32_t crawl_accel = 3 << 12;
    int32_t crawl_overspeed_decel = 1 << 12;
    int32_t crawl_friction = 2 << 12;
    int32_t crawl_turn_decel = 4 << 12;
    // Values that differ by helmet (chunk HELM); 0 means the value above.
    std::array<int32_t, 10> helmet_jump{}, helmet_air_accel{}, helmet_air_max{};
    std::array<int32_t, 10> helmet_half{};  // the body's half width under each helmet (0xB408); 0 = half_width stands
};
inline constexpr int kPhysicsFields = 24;

// Helmets 5 and 9 make the player short (the height of a crouch) and he cannot crawl in them.
inline bool short_helmet(int helmet) { return helmet == 5 || helmet == 9; }
inline int standing_height(const Physics& p, int helmet) { return short_helmet(helmet) ? p.crouch_height : p.height; }

// The layer behind the blocks: a map of 8x8 cells (as in BLCK), a quarter as fine vertically, each row of which
// scrolls at its own speed: `speed` sixteenths of the camera. Sideways it repeats.
struct Background {
    int width = 0, height = 0;  // cells; 0 = no background
    std::vector<uint16_t> cells;
    std::vector<uint8_t> speed;  // one per row
};

// A run of blocks that vanishes and comes back on its own clock (level object 3; runtime 0xF730). The level file
// gives the starting state; `timer` and `state` then change in play, like the map.
struct TimedCell {
    uint32_t cell = 0;    // map index
    uint16_t hidden = 0;  // block shown (and no collision) while it is gone
};
struct TimedBlocks {
    uint16_t timer = 0;  // frames until the next change
    uint16_t state = 0;  // as the game: 0 solid, 3 gone; bit 15 set = in between, drawn with a small picture
    uint16_t on = 0, off = 0;  // 0 = 65536 frames, the counter wraps
    uint16_t block = 0;  // block shown while solid
    std::vector<TimedCell> cells;
};

// Things the blocks throw around in play; a level file has none. Positions in pixels.
struct Shard {
    int x = 0, y = 0;
    int bx = 0, by = 0;  // the cell it is testing
    int timer = 0;       // the cell advances every 4 frames from 0
    uint8_t dir = 0;     // 0 up, 1 right, 2 down, 3 left
};
struct Slide {
    Trigger block;       // the sliding block, out of the map while it moves
    uint16_t picture = 0;
    int x = 0, y = 0;    // top left
    int dir = 0;         // -1 or 1
};

// Ground movement by what is underfoot (chunk SURF): 0 normal, 1 ice, 2 rubber.
struct Surfaces {
    // [surface * 3 + helmet group (0 others, 1 helmet 9, 2 helmet 5)]: walk max, walk accel, walk decel, turn decel
    // rightwards, run max, run accel, turn decel
    std::array<std::array<int32_t, 7>, 9> ground{};
    // [surface]: crawl max, accel, overspeed decel, friction, turn decel
    std::array<std::array<int32_t, 5>, 3> crawl{};
};

// Walking on a 45-degree slope (chunk SLOP). Speeds are measured uphill; downhill ones are negative.
struct SlopePace {
    int32_t up_max, up_accel, down_max, down_accel;
};
struct Slopes {
    // [0 others, 1 helmet 9]: speed limit up, limit down, loss above the walking limit, idle acceleration, idle speed
    std::array<std::array<int32_t, 5>, 2> limits{};
    std::array<std::array<SlopePace, 2>, 2> pace{};  // [group][walking, running]
};

// One frame of the helmet-change animation (chunk CHNG).
struct ChangeStep {
    uint8_t flags = 0;  // 1 = a frame of the helmet's sprite file, else of the helmet-less one; 2 = the helmet above
    uint8_t frame = 0;  // number within that file's change animation
};

// A touched crumbling block on its way out; `block` is as it was, its `under` what is left behind.
struct Crumble {
    Trigger block;
    uint16_t picture = 0;
    int age = 0;
};

// A broken block, for the eye only (0x10E86, ice 0x10F44): what is left of it stays a moment, knocked 4 px the way of the
// blow, then five fragments fly from there.
struct Debris {
    int x = 0, y = 0;  // top left of the knocked picture
    uint8_t dir = 0;   // of the blow: 0 up, 1 right, 2 down, 3 left
    bool ice = false;
    int age = 0;
};

constexpr int kDebrisPieces = 5;
constexpr size_t kDebrisGroups = 6;  // a new one takes the place of the oldest
constexpr int kDebrisLife = 120;     // by then every piece has left the screen

inline int debris_hold(const Debris& d) { return d.ice ? 3 : 2; }  // frames before the fragments appear

// Top left of fragment `piece` after `steps` frames of flight (1 when it appears), from the tables at 0x29E8..0x2A42.
inline void debris_piece(const Debris& d, int piece, int steps, int& x, int& y) {
    static constexpr int8_t kX[kDebrisPieces] = {0, 0, 8, 8, 4}, kY[kDebrisPieces] = {0, 8, 8, 0, 4};
    static constexpr int8_t kVx[4][kDebrisPieces] = {{-1, -1, 1, 1, 1}, {5, 4, 3, 2, 1}, {-1, -2, 1, 1, -1}, {-5, -4, -3, -2, -1}};
    static constexpr int8_t kVy[4][kDebrisPieces] = {{-4, -3, -3, -4, -5}, {-3, -3, -3, -3, -3}, {-2, 0, 0, -1, -2}, {-3, -3, -3, -3, -3}};
    constexpr int kGravity = 0x36B0;  // 16.16 per frame
    x = d.x + kX[piece] + kVx[d.dir][piece] * steps;
    y = d.y + kY[piece] + ((kVy[d.dir][piece] * 65536 * steps + kGravity * (steps * (steps - 1) / 2)) >> 16);
}

// A block on the move for the eye only: the cell is already what it will be; the old picture is drawn bouncing over it.
struct Bump {
    enum class Kind : uint8_t { kBox, kSlider, kRiser };
    uint32_t cell = 0;
    uint16_t picture = 0;  // map block index
    Kind kind = Kind::kBox;
    uint16_t age = 0;
};

// How far below its cell the picture is drawn at that age; false when it is over.
inline bool bump_offset(Bump::Kind kind, int age, int& dy) {
    // Runs of two-pixel steps: the prize box (0x100D8), the slider hit from below (0x11196).
    static constexpr int8_t kBoxRuns[] = {-6, 6, -5, 5, -4, 5}, kSliderRuns[] = {-4, 4};
    constexpr int kSliderFrames = 52;  // the slider goes on turning where it is until its stream ends (0x111CE)
    // The box stands still two more frames before it opens: its object starts the frame after the blow and writes
    // the block the frame after its last step (measured in the first demo).
    if (kind == Bump::Kind::kRiser) {  // 0x113F4: up to its new cell, back down, then up again at half the pace
        dy = age < 8 ? 16 - 2 * (age + 1) : 16 - (age - 7);
        return age < 24;
    }
    const int8_t* run = kind == Bump::Kind::kBox ? kBoxRuns : kSliderRuns;
    const int runs = kind == Bump::Kind::kBox ? 6 : 2;
    dy = 0;
    for (int i = 0; i < runs; ++i) {
        const int length = run[i] < 0 ? -run[i] : run[i], step = run[i] < 0 ? -2 : 2;
        if (age < length) {
            dy += step * (age + 1);
            return true;
        }
        dy += step * length;
        age -= length;
    }
    // The box stands still two more frames before it opens: its object starts the frame after the blow and writes the
    // block the frame after its last step (measured in the first demo).
    if (kind == Bump::Kind::kSlider) return age < kSliderFrames - 8;  // of which 8 were the bounce
    return kind == Bump::Kind::kBox && age < 2;
}

// Which of Level::slider_pictures a bumped slider shows at that age: a turn, 20 frames on its face, another turn.
inline int slider_picture(int age) {
    if (age < 16) return age / 4;
    if (age < 36) return 4;
    return (age - 36) / 4 % 4;
}

// A spiked block that has noticed the player (list 0xF8C2). `state` steps through the table at 0xF2CE.
// A timed trap (level effect 1, 0x14730): a column that comes out of its base, grows, pulses and goes back, or a ball
// that leaps from it. x, y: left edge and base line.
struct Trap {
    int x = 0, y = 0;
    bool ball = false;
    int length = 0, delay = 0;  // segments of the full column; frames before the first time
    // while playing
    uint8_t phase = 0;
    int t = 0, step = 0, size = 0, beats = 0;
    bool other_head = false, shrinking = false;
};

// A platform outside the block map (0x2366, chunk PLAT). It exists only while the player is inside its window; then it
// runs its script of constant speeds, or one of the behaviours below. x, y: top left corner.
struct PlatformLeg {
    uint16_t frames = 0;  // 0 = 65536, the counter wraps
    int32_t vx = 0, vy = 0;  // 16.16
};

struct Platform {
    enum : uint8_t { kScript = 0, kSinks = 1, kFalls = 2, kRises = 3, kCompanion = 4 };  // companion: made with the one before
    int x0 = 0, y0 = 0;
    int left = 0, right = 0, top = 0, bottom = 0;  // the window, in pixels
    int width = 1, height = 1;                     // in blocks
    uint8_t shape = 0;                             // 0 single row, 2 capped row, 4 capped column, 6 tiled
    uint8_t behaviour = 0;
    uint16_t blocks[3] = {0, 0, 0};
    std::vector<PlatformLeg> legs;
    int loop = 0;  // the leg that follows the last one
    // while playing
    bool alive = false;
    uint8_t phase = 0;
    Fixed x{}, y{}, vx{}, vy{};
    Fixed last_vy{};  // what a rider is given: the original moves the player before the platform
    int leg = 0, frames_left = 0;
    int pixel_width() const { return width * kBlockSize; }
    int pixel_height() const { return height * kBlockSize - (shape == 0 ? 2 : 0); }
    bool solid() const { return alive && !(phase == 2 && (behaviour == kFalls || behaviour == kRises)); }
};

inline constexpr int kTrapPictures = 15;      // pictures of trap.wss: the column coming out, then the parts below
inline constexpr int kTrapHead = 5;           // and 6
inline constexpr int kTrapMiddle = 7, kTrapFoot = 8;

// What the traps of a level show, read from the game's data.
struct TrapArt {
    struct Flight {
        uint8_t picture = 0;
        int y = 0;  // from the base line
    };
    struct Box {
        int height = 0, top = 0, bottom = 0;  // the picture's height; what the ball's box adds to its edges
    };
    std::vector<uint8_t> emerge, retract;  // one picture per frame
    std::vector<Flight> flight;
    std::array<Box, kTrapPictures> boxes{};
};

// The weather of levels with effect 2 or 3 (chunk WTHR). Colours are the original's words.
struct WeatherArt {
    static constexpr int kRainSide = 64, kStones = 6;
    uint8_t effect = 0;  // 0 none, 2 night and rain, 3 those and hail
    bool storm = false;  // mountains: they darken too, and there is lightning
    uint16_t night_sky = 0;                   // colour 0 at night
    std::array<uint16_t, 7> night_far{};      // colours 25..31
    std::array<uint16_t, 15> night_near{};    // colours 1..15, storm only
    uint16_t bolt_sky = 0;                    // colour 0 and 25..31 while lightning shows
    std::array<uint16_t, 7> bolt_far{};
    std::array<uint16_t, 8> drops{};          // colours 16..23: rain and hail
    std::vector<uint8_t> rain;                // kRainSide squared palette entries, 0 clear
    // Palette entries 0..15, 0 clear: kStones pictures of 16x16, a splinter of 16x16 and one of 24x24.
    std::vector<uint8_t> stones;
};

struct HailPiece {
    int16_t x = 0, y = 0;  // top left
    uint8_t timer = 0, frame = 0;
    bool live = false;
};

struct WeatherState {
    uint32_t ticks = 0;      // frames of the level
    int16_t bolt = 1;        // counts down to lightning; 0 and below while it shows
    uint16_t hail_wait = 1;  // until hail starts or stops
    bool hail_on = false;
    uint8_t spawn_wait = 1;
    std::array<HailPiece, 5> stones{};
    std::array<HailPiece, 10> splinters{};
};

struct Spiker {
    uint32_t cell = 0;
    uint8_t sides = 0;  // bit 0 up, 1 right, 2 down, 3 left
    uint8_t state = 0;
    uint8_t timer = 1;
    uint8_t count = 0;  // animation loops left
};

// Tiles that change by themselves: at each step the tiles `tiles` take the next picture.
struct TileTrack {
    std::vector<uint16_t> tiles;
    std::vector<uint16_t> ticks;   // frames each step lasts
    std::vector<uint8_t> pixels;   // ticks.size() x tiles.size() x 64
};

// A block going through a change of its looks: a growing block's copy appearing, one with no room vanishing, a
// countdown block counting, or a rubber one wobbling after a charge (`block.revealed` is its own picture).
struct BlockShow {
    enum class Kind : uint8_t { kAppear, kVanish, kCount, kWobble, kPuff };  // kPuff: the flash over an opened box
    Trigger block;  // as it was (and, for a copy, as it will be)
    Kind kind = Kind::kAppear;
    int age = 0;
};
constexpr int kShowStage = 8;                  // frames of each of the two pictures of appearing or vanishing
constexpr int kCountShake = 31;                // a countdown block: frames it shakes,
constexpr int kCountDigit = 40;                // shows each of the ten digits
constexpr int kCountFlash = 24;                // and flashes before the lid flies
constexpr int kCountEnd = kCountShake + 10 * kCountDigit + kCountFlash;
// How far the shaking picture is off its cell (0xFB92..0xFBE2).
inline int count_shake_offset(int age) {
    static constexpr int kRuns[6] = {6, 6, 5, 5, 4, 5};
    int y = 0, dir = -2;
    for (const int run : kRuns) {
        const int n = age < run ? age + 1 : run;
        y += dir * n;
        if (age < run) break;
        age -= run;
        dir = -dir;
    }
    return y;
}
// The lid of a countdown block (0xFCA6): it rises ever faster for 50 pixel moves, then slows and falls off the level.
struct Lid {
    int x = 0;
    int32_t y = 0, vy = -0x10000;  // 16.16
    int moves = 0;
};

struct Level {
    int width = 0;  // in blocks
    int height = 0;
    int start_x = 0, start_y = 0;  // pixels
    int goal_x = 0, goal_y = 0;
    std::array<LevelColour, kLevelColours> palette{};
    std::vector<std::array<uint8_t, 64>> tiles;
    std::vector<std::array<uint16_t, 4>> blocks;  // TL, TR, BL, BR cells
    std::vector<uint16_t> map;                    // width * height block indices
    std::vector<Shape> shapes;                    // width * height
    std::vector<Spawn> spawns;
    std::vector<int32_t> scripts;  // movement scripts of bosses (chunk SCPT)
    Physics physics;
    std::vector<Trigger> triggers;  // sorted by cell
    std::vector<uint32_t> hurting;  // sorted map indices of the solid cells that hurt on contact
    std::vector<Exit> exits;
    Background background;
    std::vector<TimedBlocks> timed;
    std::array<std::vector<ChangeStep>, 10> change;  // by helmet; empty = helmets change at once
    bool has_surfaces = false;
    Surfaces surfaces;
    bool has_slopes = false;
    Slopes slopes;
    std::vector<Shard> shards;
    std::vector<Slide> slides;
    std::vector<Crumble> crumbling;
    std::vector<Bump> bumps;
    std::vector<Debris> debris;
    std::vector<BlockShow> shows;
    std::vector<Lid> lids;
    // Pictures for them (chunk FXBK): the two stages of appearing, and the face a countdown shows; -1 = none.
    // The wall that advances through some levels and kills on touch: 0 none, 1 from the left, 2 from the right;
    // and its four pictures of kWallSize pixels squared, colours of the second line (0 is clear).
    static constexpr int kWallSize = 48, kWallPictures = 4;
    uint8_t wall = 0;
    std::vector<uint8_t> wall_pictures;
    int grow_pictures[2] = {-1, -1};
    int count_picture = -1;
    int wobble_pictures[4] = {-1, -1, -1, -1};  // chunk WOBL: two pairs of a rubber block's wobble
    int slider_pictures[5] = {-1, -1, -1, -1, -1};  // chunk SLID: four of a bumped slider turning, then its face
    std::vector<Spiker> spikers;
    std::vector<Trap> traps;
    WeatherArt weather_art;
    WeatherState weather;
    std::vector<Platform> platforms;
    size_t platform_cursor = 0;  // one record a frame is looked at
    TrapArt trap_art;
    int spike_px = 0, spike_py = 0;      // the player's block when spiked blocks were last looked for
    std::vector<uint16_t> spike_pictures;  // 5 stages x 4 sides (chunk SPIK)
    uint8_t colour_period = 0;             // frames between turns of colours 7..10; 0 = they stand (chunk ANIM)
    std::vector<TileTrack> tile_tracks;
    // Lines of the background that move sideways: 1 water, 2 hot air, 0 none; from `wave_line` of the background for
    // `wave_lines`, by the offsets of `wave` (chunk ANIM).
    int music = -1, music_tempo = 0;  // the original's sequence number and beats a minute (chunk MUSC)
    uint8_t wave_kind = 0;
    int wave_line = 0, wave_lines = 0;
    std::vector<int8_t> wave;
    uint32_t scenery_frame = 0;  // set by the renderer: the frame the moving scenery is drawn at
    int empty_block = -1;  // the block of a cell with nothing in it, which a growing block may take (chunk GROW)
    std::vector<EnemyKind> enemy_kinds;
    int health = 2;               // hits the player takes before dying
    int invulnerable_ticks = 66;  // after being hurt: 11 blinks of 6 frames (levels without enemies keep this)
    int32_t stomp_speed = 4 << 16;  // upward speed after landing on an enemy
    uint16_t used_block = 0;        // what a spent prize looks like
    uint16_t second_block = 0;      // what a two-hit prize looks like after the first hit
    int next_level = -1;            // level entered at the goal; -1 = no goal

    size_t index(int bx, int by) const {
        return static_cast<size_t>(by) * static_cast<size_t>(width) + static_cast<size_t>(bx);
    }
    Trigger* trigger_at(int bx, int by) {
        if (bx < 0 || by < 0 || bx >= width || by >= height) return nullptr;
        const uint32_t cell = static_cast<uint32_t>(index(bx, by));
        size_t lo = 0, hi = triggers.size();
        while (lo < hi) {
            const size_t mid = (lo + hi) / 2;
            if (triggers[mid].cell < cell) lo = mid + 1;
            else hi = mid;
        }
        return lo < triggers.size() && triggers[lo].cell == cell ? &triggers[lo] : nullptr;
    }
    const Trigger* trigger_at(int bx, int by) const { return const_cast<Level*>(this)->trigger_at(bx, by); }
    // Outside the map everything is empty.
    Shape shape_at(int bx, int by) const {
        if (bx < 0 || by < 0 || bx >= width || by >= height) return Shape::kEmpty;
        return shapes[index(bx, by)];
    }
};

// Parses a whole .wsl file. On failure returns false and describes the problem in `error`;
// `out` is then unspecified.
bool load_level(const uint8_t* bytes, size_t size, Level& out, std::string& error);

}  // namespace ws

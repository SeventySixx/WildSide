// Player sprites in the engine's own format (docs/public/FORMAT.md).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "data/level.hpp"

namespace ws {

enum class Action : uint8_t { kIdle, kWalk, kSkid, kJump, kFall, kCrouch };
inline constexpr int kActions = 6;
// A helmet's sprite file holds these animations after the six above, one frame index per simulation frame:
// the player's poses while a power runs and the objects it sends out. kExtra is the helmet's own movement: the three poses on a wall (6), the
// flutter (9), the sword pointing down (3) or the charging run (7).
enum class PowerAction : uint8_t { kPoseBolt, kBolt, kPoseStrike, kPoseSweep, kSweep, kPoseBeam, kToss, kSpin, kExtra };
inline constexpr int kPowerActions = 9;
// Enemy sprite files hold these actions instead, one frame index per simulation frame.
// kWalk is the body (the legs of a two-piece enemy); kEffect is the attack effect or the projectile.
enum class EnemyAction : uint8_t { kWalk, kWalkFast, kDie, kAttack, kEffect, kHead, kHeadFast, kHurt, kChips };
inline constexpr int kEnemyActions = 9;
inline constexpr int kSpriteColours = 16;

struct Frame {
    int left = 0, top = 0;  // from the actor position (bottom centre) when facing right
    int width = 0, height = 0;
    std::vector<uint8_t> pixels;  // row-major, values 0..15, 0 = transparent
};

struct SpriteSet {
    std::array<LevelColour, kSpriteColours> palette{};
    std::vector<Frame> frames;
    std::vector<std::vector<uint16_t>> actions;  // frame indices, never empty
};

// Parses a whole .wss file with `actions` animations. On failure returns false and describes the problem.
bool load_sprites(const uint8_t* bytes, size_t size, SpriteSet& out, std::string& error,
                  int actions = kActions);

}  // namespace ws

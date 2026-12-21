// Player sprites in the engine's own format (docs/FORMAT.md).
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
inline constexpr int kSpriteColours = 16;

struct Frame {
    int left = 0, top = 0;  // from the actor position (bottom centre) when facing right
    int width = 0, height = 0;
    std::vector<uint8_t> pixels;  // row-major, values 0..15, 0 = transparent
};

struct SpriteSet {
    std::array<LevelColour, kSpriteColours> palette{};
    std::vector<Frame> frames;
    std::array<std::vector<uint16_t>, kActions> actions;  // frame indices, never empty
};

// Parses a whole .wss file. On failure returns false and describes the problem in `error`.
bool load_sprites(const uint8_t* bytes, size_t size, SpriteSet& out, std::string& error);

}  // namespace ws

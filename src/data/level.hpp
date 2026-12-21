// Level data in the engine's own format (docs/FORMAT.md). No knowledge of any original game.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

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

struct Spawn {
    uint8_t kind = 0;
    int16_t x = 0, y = 0;
};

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
};
inline constexpr int kPhysicsFields = 24;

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
    Physics physics;

    size_t index(int bx, int by) const {
        return static_cast<size_t>(by) * static_cast<size_t>(width) + static_cast<size_t>(bx);
    }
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

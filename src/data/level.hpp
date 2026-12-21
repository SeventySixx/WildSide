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

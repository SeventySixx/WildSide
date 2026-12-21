// Player movement through a loaded level: block collision, 45-degree slopes, two-axis camera.
// The movement constants are the engine's own placeholders, not the original game's physics.
#pragma once

#include "data/level.hpp"
#include "sim/input.hpp"
#include "sim/world.hpp"

namespace ws {

inline constexpr int kPlayerHalfWidth = 7;
inline constexpr int kPlayerHeight = 24;

// Places the player at the level start.
void level_world_init(World& w, const Level& level);
void level_world_step(World& w, Input in, const Level& level);

}  // namespace ws

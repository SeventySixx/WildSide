// Player movement through a loaded level: block collision, 45-degree slopes, two-axis camera.
// Movement parameters come from Level::physics.
#pragma once

#include "data/level.hpp"
#include "sim/input.hpp"
#include "sim/world.hpp"

namespace ws {

// Places the player at the level start.
void level_world_init(World& w, const Level& level);
void level_world_step(World& w, Input in, const Level& level);

}  // namespace ws

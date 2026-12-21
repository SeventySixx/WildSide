// Enemies walking a loaded level and their contact with the player. Numbers come from Level::enemy_kinds.
#pragma once

#include "data/level.hpp"
#include "sim/world.hpp"

namespace ws {

// One enemy per spawn point whose kind the level describes; they face the player.
void enemies_init(World& w, const Level& level);
// Moves the enemies, then resolves contact. `prev_x/y` is where the player was before this frame.
void enemies_step(World& w, const Level& level, Fixed prev_x, Fixed prev_y);

}  // namespace ws

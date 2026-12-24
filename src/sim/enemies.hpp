// Enemies walking a loaded level and their contact with the player. Numbers come from Level::enemy_kinds.
#pragma once

#include "data/level.hpp"
#include "sim/world.hpp"

namespace ws {

// The player takes a hit from something that is not an enemy (a harmful block): the same rules as an enemy contact.
void hurt_player_from_terrain(World& w, const Level& level);

// What the last frame's contacts do to the player; before he moves.
void apply_contacts(World& w, const Level& level);

// One enemy per spawn point whose kind the level describes; they face the player.

void enemies_init(World& w, const Level& level);
// Moves the enemies, then resolves contact. `prev_x/y` is where the player was before this frame.
void enemies_step(World& w, const Level& level, Fixed prev_x, Fixed prev_y);

// A helmet power touches the rectangle (pixels, top left corner): the first enemy it can hurt takes the hit.
// Returns true if one did (the attack is then used up).
bool enemies_strike(World& w, const Level& level, int left, int top, int width, int height);

}  // namespace ws

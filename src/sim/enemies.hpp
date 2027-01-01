// Enemies walking a loaded level and their contact with the player. Numbers come from Level::enemy_kinds.
#pragma once

#include <utility>

#include "data/level.hpp"
#include "sim/world.hpp"

namespace ws {

// The player takes a hit from something that is not an enemy (a harmful block): the same rules as an enemy contact.
void hurt_player_from_terrain(World& w, const Level& level);

// What the last frame's contacts do to the player; before he moves.
void apply_contacts(World& w, const Level& level);

// One enemy per spawn point whose kind the level describes; they face the player.

void enemies_init(World& w, const Level& level);
// Moves the enemies, then resolves contact. `prev_x/y` is where the player was before this frame; `partner` the same of
// the second player, when there is one in play. Each creature minds whoever of the two is closer, and touches both.
void enemies_step(World& w, Level& level, Fixed prev_x, Fixed prev_y, const std::pair<Fixed, Fixed>* partner = nullptr);

// A helmet power touches the rectangle (pixels, top left corner): the first enemy it can hurt takes the hit.
// Returns true if one did (the attack is then used up).
bool enemies_strike(World& w, const Level& level, int left, int top, int width, int height);
// The same for a gem of the diamond power, which each kind of creature takes its own way: as a helmet's blow, as a
// landing on its head, or not at all (the table at 0x1EBE). kSpent: the gem is used up whatever its effect.
// Whether a creature that can be touched has its box on the rectangle, edges included.
bool enemies_within(const World& w, const Level& level, int left, int top, int right, int bottom);
// Kills outright a creature on the rectangle.
void enemies_crush(World& w, const Level& level, int left, int top, int width, int height);
enum class GemHit : uint8_t { kNone, kHit, kSpent };
GemHit enemies_gem(World& w, const Level& level, int left, int top, int width, int height);

}  // namespace ws

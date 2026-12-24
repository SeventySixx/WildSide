// Bits thrown off by enemies and what they shoot. They hurt nobody and do not touch the simulation.
#pragma once

#include <cstddef>
#include <cstdint>

#include "data/level.hpp"
#include "sim/world.hpp"

namespace ws {

void add_chip(World& w, Chip::Kind kind, uint8_t art, Fixed x, Fixed y, int32_t vx, int32_t vy);
// The five pieces of a turret's projectile or of the turret itself (0x324F8).
void add_turret_shells(World& w, uint8_t art, Fixed x, Fixed y);
void step_chips(World& w, const Level& level);

}  // namespace ws

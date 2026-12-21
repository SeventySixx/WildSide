// Input-to-velocity rules shared by the placeholder world and level play.
#pragma once

#include "sim/input.hpp"
#include "sim/world.hpp"

namespace ws {

// Walking, friction, jumping and gravity: updates velocity and on_ground, not position.
void apply_controls(World& w, Input in);

}  // namespace ws

// Helmet powers: the special button (C) starts the power of the helmet the player wears. A power is a pose of the
// player plus objects (World::attacks) that hurt enemies. Values are those of the original (docs/public/RESEARCH.md,
// "Helmet powers"); where the notes say UNVERIFIED the engine's rule is a best reading.
#pragma once

#include "data/level.hpp"
#include "sim/input.hpp"
#include "sim/world.hpp"

namespace ws {

// Runs one frame of the powers: starts a power on a fresh press of the special button, advances the pose and moves
// the attacks. Called after the enemies have moved.
void powers_step(World& w, Input in, Level& level);

// A power keeps the player where he stands (no steering on the ground) while its pose lasts.
// Frames between the press of the special button and the power showing: pose, hold, shot and wave all start this
// late (compared with the running game, frame by frame).
constexpr uint16_t kPowerLag = 2;

bool power_holds_player(const World& w);

// Ends every pose and attack (a level starting over).
void powers_reset(World& w);

}  // namespace ws

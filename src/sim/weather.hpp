#pragma once

#include "data/level.hpp"
#include "sim/world.hpp"

namespace ws {

// The weather of the levels with effect 2 or 3 (0x6048..0x64B8, docs/public/RESEARCH.md, "Weather"): once a level step.
void weather_step(World& w, Level& level);

// What the clock of the weather says, for the picture.
int weather_night_steps(const Level& level);  // frames of the fade into night done, 0 = it is day
bool weather_bolt(const Level& level);        // lightning is lighting the sky
int weather_rain_step(const Level& level);    // how many times rain has shown, if it shows on this frame; else -1

}  // namespace ws

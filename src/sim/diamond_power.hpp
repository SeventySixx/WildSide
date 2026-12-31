// The diamond power: run held and Start spends 20 diamonds (50, for the stronger form, when there are as many) on what
// the helmet worn does with them (0x3F656, table 0x3F6CE; docs/public/RESEARCH.md, "Diamond power").
#pragma once

#include "data/level.hpp"
#include "sim/input.hpp"
#include "sim/world.hpp"

namespace ws {

// What the gems of an effect do.
enum class GemEffect : uint8_t {
    kNone,
    kOrbit,      // circle the player and close in; each is spent on what it meets
    kShield,     // circle in three rings: no creature or shot can hurt
    kRain,       // fall from above
    kRainSeeking,  // the same, turning on what is near
    kSlow,       // circle slowly: the level's creatures move at a quarter of their pace
    kBounce,     // helmet 5: five thrown ahead that bounce about the picture
    kChain,      // a train of six that seeks out creatures
    kChainWide,  // the same, turning faster
    kChainShort,  // the same, smaller, slower and shorter lived
    kSweep,      // rows crossing the picture back and forth
    kHealth,     // helmet 6: one more hit point, up to four
    kLife,       // helmet 8: a life
};

GemEffect gem_effect(const DiamondPower& power);

// One frame for the player the rules are being run for: moves their gems, or starts an effect.
void diamond_step(World& w, Input in, Level& level);

bool diamond_active(const World& w);   // either player has gems about
bool diamond_shields(const World& w);  // nothing that lives can hurt this player
bool diamond_slows(const World& w);    // either player's creatures run at a quarter of their pace

}  // namespace ws

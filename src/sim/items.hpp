// Pick-ups that come out of prize boxes. What each content kind is follows docs/public/RESEARCH.md ("Prize box contents");
// where the notes say UNVERIFIED the engine's rule is a best reading.
#pragma once

#include "data/level.hpp"
#include "sim/world.hpp"

namespace ws {

// The content kinds of a prize box (the low four bits of its word in the level data).
inline constexpr uint8_t kContentScore = 1;       // 10000 points
inline constexpr uint8_t kContentFirstHelmet = 2;  // kinds 2..10 are the helmets 1..9 (UNVERIFIED mapping)
inline constexpr uint8_t kContentLastHelmet = 10;
inline constexpr uint8_t kContentDiamonds = 14;   // a handful of diamonds (UNVERIFIED count)

// Puts the content of the prize at cell (bx, by) on top of it.
void items_spawn(World& w, uint8_t content, int bx, int by);

// One frame: items fall, wait, are picked up by the player or expire.
void items_step(World& w, const Level& level);

// Adds to the score; every 50000 points crossed give a life (cap 99).
void add_score(World& w, uint32_t points);

// A lost life: the helmet is gone; with no lives left the counters start over.
void lose_life(World& w);

}  // namespace ws

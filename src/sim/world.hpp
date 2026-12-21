// Milestone-0 simulation: a placeholder player on flat ground with a scrolling camera.
// It exists to exercise the fixed timestep, fixed-point maths, RNG and replay machinery.
#pragma once

#include <cstdint>

#include "core/fixed.hpp"
#include "core/rng.hpp"
#include "sim/input.hpp"

namespace ws {

inline constexpr int kSimHz = 60;  // fixed timestep rate

struct World {
    uint32_t frame = 0;
    Fixed x = Fixed::from_int(32);  // horizontal centre of the player
    Fixed y = Fixed::from_int(0);   // feet position, set to ground on first step
    Fixed vx{};
    Fixed vy{};
    bool on_ground = false;
    bool crouching = false;  // level play only, as are the fields below
    bool facing_left = false;
    uint8_t action = 0;       // ws::Action
    uint16_t anim_phase = 0;  // 8.8 frame counter of the current walk/crawl cycle
    bool finished = false;    // the level has been left: go to `to_level`
    uint8_t exit_timer = 0;   // frames spent standing on an exit
    uint16_t to_level = 0;
    bool to_point = false;    // arrive at (to_x, to_y) instead of the level's start
    int16_t to_x = 0, to_y = 0;
    uint32_t changes = 0;     // running hash of the blocks changed in the level
    bool prev_jump = false;
    Fixed camera_x{};
    Fixed camera_y{};  // only moves in level play
    Rng rng{};

    static constexpr int kGroundY = 160;  // pixel row of the ground surface
    static constexpr int kLevelWidth = 1024;  // pixels
};

void world_init(World& w);
void world_step(World& w, Input in);
uint64_t world_hash(const World& w);

}  // namespace ws

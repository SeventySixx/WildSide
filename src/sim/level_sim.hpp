// Player movement through a loaded level: block collision, 45-degree slopes, two-axis camera.
// Movement parameters come from Level::physics.
#pragma once

#include "data/level.hpp"
#include "sim/input.hpp"
#include "sim/world.hpp"

namespace ws {

inline constexpr int kExitFrames = 90;  // time on an exit before it is taken

// The goal of a boss level does not open while a head of the boss is left, or while the last boss holds together.
inline bool goal_open(const World& w, const Level& level) {
    for (const Enemy& e : w.enemies) {
        if (e.state == Enemy::State::kGone || e.kind >= level.enemy_kinds.size()) continue;
        const EnemyStyle style = level.enemy_kinds[e.kind].style;
        // A head counts from the moment it dies, not when its death is over (0x39EC2).
        if ((style == EnemyStyle::kHead && e.state != Enemy::State::kDying) || (style == EnemyStyle::kFace && e.stage < 2)) return false;
    }
    return true;
}

// Places the player at the level start.
// The player died: a life and the helmet are lost (see lose_life in items.hpp). The caller then starts the level over.
void level_player_died(World& w);

void level_world_init(World& w, const Level& level);

// Plays on in a picture `width` wide (kViewWidthClassic or kViewWidthWide): the camera moves over at once. To be called
// before a step whenever the world's width is not the one wanted; a level starting keeps it.
void set_view_width(World& w, const Level& level, int width);
// Hitting blocks changes `level`: play on a copy if the original is needed again.
void level_world_step(World& w, Input in, Level& level);
// The same frame with two playing together: `second` is what the partner holds (ignored without one).
void level_world_step(World& w, Input in, Input second, Level& level);
// Puts a second player beside the first: from then on the two play together (World::partner).
void join_partner(World& w, const Level& level);

}  // namespace ws

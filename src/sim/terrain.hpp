// Terrain tests shared by the enemies and the effects.
#pragma once

#include "data/level.hpp"

namespace ws {

// The slopes as the object routine 0x16F0 sees them: only the lower corner of the body on the slope's low side is tried,
// and it catches a body moving vx, vy when that is falling, or going towards the slope faster than it climbs (0x1A94).
// Returns +1 for a slope rising to the right, -1 for one rising to the left, 0 for none.
inline int slope_contact(const Level& level, int left, int right, int bottom, Fixed vx, Fixed vy) {
    const auto cell = [](int p) { return p < 0 ? (p - kBlockSize + 1) / kBlockSize : p / kBlockSize; };
    const int depth = bottom & (kBlockSize - 1);
    if (level.shape_at(cell(right), cell(bottom)) == Shape::kSlopeUpRight &&
        depth + (right & (kBlockSize - 1)) > kBlockSize - 2 && (vy >= Fixed{} || vx.raw >= -vy.raw))
        return 1;
    if (level.shape_at(cell(left), cell(bottom)) == Shape::kSlopeUpLeft && depth >= (left & (kBlockSize - 1)) &&
        (vy >= Fixed{} || vx.raw <= vy.raw))
        return -1;
    return 0;
}

}  // namespace ws

// The original's controller settings (options screen), applied to the live input only.
#pragma once

#include <cstdint>

#include "sim/world.hpp"

namespace ws {

struct Controls {
    bool two_pads = false;  // the second player plays with a controller of their own
    bool fast = false;      // the run button is inverted: running unless it is held
};

// `raw` holds the three buttons as they are bound (run = A, jump = B, special = C of the original).
inline uint16_t apply_controls(const Controls& controls, uint16_t raw) {
    return controls.fast ? static_cast<uint16_t>((raw ^ kBtnAction) | kRunInverted) : raw;
}

}  // namespace ws

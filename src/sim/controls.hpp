// The original's controller settings (options screen): which button does what, applied to the live input only.
#pragma once

#include <cstdint>

#include "sim/world.hpp"

namespace ws {

struct Controls {
    bool two_pads = false;  // the second player plays with a controller of their own
    int mode = 0;           // 0..5: which of the three buttons runs, jumps and uses the power
    bool fast = false;      // the run button is inverted: running unless it is held
};

inline constexpr int kControlModes = 6;

// `raw` holds the three buttons as the default mode names them (run = A, jump = B, special = C of the original).
inline uint16_t apply_controls(const Controls& controls, uint16_t raw) {
    constexpr uint16_t kButtons[3] = {kBtnAction, kBtnJump, kBtnSpecial};
    // What the buttons A, B and C do in each mode (table 0x1CF28): 0 runs, 1 jumps, 2 is the special one.
    constexpr uint8_t kRoles[kControlModes][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
    uint16_t out = static_cast<uint16_t>(raw & ~(kBtnAction | kBtnJump | kBtnSpecial));
    for (int button = 0; button < 3; ++button)
        if ((raw & kButtons[button]) != 0)
            out = static_cast<uint16_t>(out | kButtons[kRoles[controls.mode % kControlModes][button]]);
    if (controls.fast) out = static_cast<uint16_t>(out ^ kBtnAction);
    return out;
}

}  // namespace ws

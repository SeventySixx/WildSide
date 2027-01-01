// Per-frame input as seen by the simulation. Platform code maps devices to these bits.
#pragma once

#include <cstdint>

namespace ws {

enum Button : uint16_t {
    kBtnUp = 1 << 0,
    kBtnDown = 1 << 1,
    kBtnLeft = 1 << 2,
    kBtnRight = 1 << 3,
    kBtnJump = 1 << 4,
    kBtnAction = 1 << 5,
    kBtnStart = 1 << 6,
    kBtnSpecial = 1 << 7,  // the helmet's power
};

// Set with the buttons when running is the rule and the button walks: kBtnAction then says the opposite of the button.
inline constexpr uint16_t kRunInverted = 1 << 15;

struct Input {
    uint16_t held = 0;
    bool pressed(Button b) const { return (held & b) != 0; }
    // Whether the run button itself is down, whichever way running is set: what goes with start reads this.
    bool run_key() const { return pressed(kBtnAction) != ((held & kRunInverted) != 0); }
};

}  // namespace ws

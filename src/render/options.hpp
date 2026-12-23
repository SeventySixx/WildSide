// The options screen (state 0x14): the three settings and the way out.
#pragma once

#include <cstdint>

#include "data/title.hpp"
#include "render/framebuffer.hpp"
#include "sim/controls.hpp"

namespace ws {

// The pictures of options.wsi, in order; each row has one per value, in the plain and in the chosen colour.
enum OptionsPicture {
    kOptionsBack = 0,
    kOptionsOrnament = 1,  // two, for alternate frames
    kOptionsPads = 3,      // one controller, two
    kOptionsModes = 7,     // six modes
    kOptionsFast = 19,     // the run button as it is, inverted
    kOptionsExit = 23,
    kOptionsPictures = 25
};

inline constexpr int kOptionsRows = 4;

// Moves the cursor and changes the values for the buttons newly pressed. `moved` says whether anything happened (the
// menu's sound). False when the screen is left: left or right on "exit", or start.
bool options_press(Controls& controls, int& cursor, uint16_t fresh, bool& moved);

void render_options(Framebuffer& fb, const Title& pictures, const Controls& controls, int cursor, unsigned frames);

}  // namespace ws

// The options screen (state 0x14): two settings and the way out. The original's button modes are not offered.
#pragma once

#include <cstdint>

#include "data/title.hpp"
#include "render/framebuffer.hpp"
#include "sim/controls.hpp"

namespace ws {

// The pictures of options.wsi, in order; each row has one per value, in the plain and in the chosen colour.
enum OptionsPicture {
    kOptionsBack = 0,      // the grid
    kOptionsPanel = 1,     // the panel in front of it
    kOptionsFace = 2,      // two, for alternate frames
    kOptionsPads = 4,      // one controller, two
    kOptionsModes = 8,     // six modes, not shown: keys and buttons are bound in the menu
    kOptionsFast = 20,     // the run button as it is, inverted
    kOptionsExit = 24,
    kOptionsPictures = 26
};

// Frames counted from the press that opens the screen (measured on the running game): the title fades out, the
// screen stays black, then the panel comes down and its text appears. Buttons count from the first frame seen.
inline constexpr unsigned kOptionsBlackFrom = 16, kOptionsSeenFrom = 53, kOptionsDownAt = 165, kOptionsTextFrom = 166;
// And from the press that leaves it: it fades out, then black until the title is back at once.
inline constexpr unsigned kOptionsGoneAt = 60;

inline constexpr int kOptionsRows = 3;

// Moves the cursor and changes the values for the buttons newly pressed. `moved` says whether anything happened (the
// menu's sound). False when the screen is left: left or right on "exit", or start.
bool options_press(Controls& controls, int& cursor, uint16_t fresh, bool& moved);

// `frames` since the press that opened the screen, from kOptionsSeenFrom on.
void render_options(Framebuffer& fb, const Title& pictures, const Controls& controls, int cursor, unsigned frames);

}  // namespace ws

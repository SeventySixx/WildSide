// Draws the title screen.
#pragma once

#include "data/title.hpp"
#include "render/framebuffer.hpp"

namespace ws {

inline constexpr int kTitleItems = 3;  // start one, start two, options

// `frames` counts the screen's age; the menu with its cursor on `item` is drawn once it is open.
void render_title(Framebuffer& fb, const Title& title, unsigned frames, bool menu, int item);
Palette title_palette(const Title& title);

}  // namespace ws

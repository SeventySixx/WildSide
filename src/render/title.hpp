// Draws the title screen.
#pragma once

#include "data/intro.hpp"
#include "data/title.hpp"
#include "render/framebuffer.hpp"

namespace ws {

enum TitleItem { kItemOnePlayer, kItemTurns, kItemCoop, kItemOptions, kTitleItems };

// `frames` counts the screen's age; the menu with its cursor on `item` is drawn once it is open.
// `coop` false: there is no controller, and the two-at-once entry is shown dim. `letters` as in render_intro.
void render_title(Framebuffer& fb, const Title& title, unsigned frames, bool menu, int item, bool coop = true,
                  const Intro* letters = nullptr);
Palette title_palette(const Title& title);

}  // namespace ws

// "Helmet help", reached from the pause: a page for the bare player and one for each helmet they have put on, saying
// what it does and with which keys and buttons. The port's own; the room behind it is the options screen's.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "data/intro.hpp"
#include "data/sprites.hpp"
#include "data/title.hpp"
#include "render/framebuffer.hpp"

namespace ws {

// The pages for the helmets in `found` (bit n: helmet n has been worn): 0, the player without one, then those.
std::vector<uint8_t> help_pages(uint16_t found);

// What is bound to an action, as it is to be read.
struct HelpBound {
    std::string pad, key;
};
struct HelpKeys {
    HelpBound jump, run, power, start;
};

// The room, over the whole width of `fb` (carried to the sides as in the ending, with the same pictures `sides` if
// given). `options` may be empty: black.
// At the top corners, an arrow towards each side where `page` of `pages` has another; in the two palette entries below.
void render_help_room(Framebuffer& fb, const Title& options, const Intro* sides, int page, int pages);
inline constexpr uint8_t kArrowFill = 200, kArrowEdge = 201;
// The player of `sprites` standing, cut to what is drawn, in the player's palette entries; empty without pictures. It is
// laid over the room 1.4 times as large, its middle at kHelpFigureX, kHelpFigureY of the game's 320x224.
Framebuffer help_figure(const SpriteSet& sprites);
inline constexpr float kHelpFigureScale = 1.4F, kHelpFigureX = 58.3F, kHelpFigureY = 71.7F;
// The words, on the menu's finer picture (menu_colour).
void render_help_text(Framebuffer& fb, uint8_t helmet, int page, int pages, const HelpKeys& keys);

}  // namespace ws

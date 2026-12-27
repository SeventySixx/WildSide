// The original's game over and continue screen (0xD052): the level dims and lettering slides in over it.
#pragma once

#include <cstdint>

#include "data/sprites.hpp"
#include "render/framebuffer.hpp"

namespace ws {

// The pictures of over.wss, one animation that lists them.
enum OverPicture { kOverGame, kOverOver, kOverContinue, kOverScore, kOverDigit0, kOverPictures = kOverDigit0 + 10 };

// Times of the screen, in frames from the death.
inline constexpr int kOverDim = 38;      // the level starts to dim
inline constexpr int kOverLetters = 47;  // the lettering starts to slide in
inline constexpr int kOverBarLeaves = 37;  // the status bar starts out to the sides, a pixel a frame
// Start is heard from here on; without a continue the screen then lasts until kOverEnd.
int over_listens(bool continues);
int over_end(bool continues);

// Adds the lettering to the picture of the level. `continues` is the number in hand, 0 for a plain game over.
void render_over(Framebuffer& fb, const SpriteSet& set, int frame, int continues, uint32_t score);
// The level's colours dimmed as far as the frame asks, and the lettering's own.
Palette over_palette(const Palette& level, const SpriteSet& set, int frame);

}  // namespace ws

// A tiny 3x5 pixel font for the counters and the title screens (capitals, digits and a few marks).
#pragma once

#include <cstdint>

#include "render/framebuffer.hpp"

namespace ws {

// Draws `text` with its top-left corner at (x, y); every font pixel becomes a scale x scale square. Characters the font
// does not have are drawn as spaces. Returns the x after the last character.
int draw_text(Framebuffer& fb, int x, int y, const char* text, uint8_t colour, int scale = 1);

// Width in pixels of `text` at `scale`.
int text_width(const char* text, int scale = 1);

}  // namespace ws

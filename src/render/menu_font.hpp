// The menu's lettering: 10x14 pixels a character, shaded from top to bottom as the console's later games do it.
#pragma once

#include <cstdint>

#include "render/framebuffer.hpp"

namespace ws {

inline constexpr int kMenuTextHeight = 14;

// Three tones from the top of a letter to its foot, and its shadow (0: none).
struct MenuInk {
    uint8_t top, middle, foot, shadow;
};

// Capitals, digits, punctuation and the small letters c e i n t v x y; anything else is a space.
void draw_menu_text(Framebuffer& fb, int x, int y, const char* text, const MenuInk& ink);
int menu_text_width(const char* text);

}  // namespace ws

// The bubble of two playing together: not in the original, so drawn by the port. Everything follows from the frame
// count or from the age of the burst, so it needs no state of its own and goes back with a rewind.
#pragma once

#include <cstdint>

#include "render/framebuffer.hpp"

namespace ws {

inline constexpr uint8_t kBubbleLight = 208, kBubbleRim = 209;  // palette entries the bubble alone uses

// The skin, never still, and the little ones that form and pop around it. (cx, cy) is its middle.
void draw_bubble(Framebuffer& fb, int cx, int cy, uint32_t frame);

// `age` frames after it burst (from 1): it breaks into bubbles, and each of those into specks.
void draw_bubble_burst(Framebuffer& fb, int cx, int cy, int age);

}  // namespace ws

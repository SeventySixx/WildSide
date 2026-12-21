// Draws a loaded level and the player into an indexed framebuffer. Reads only.
#pragma once

#include "data/level.hpp"
#include "data/sprites.hpp"
#include "render/framebuffer.hpp"
#include "sim/world.hpp"

namespace ws {

// Palette with the level colours in 0..63 and the engine's own actor colours above them.
// `sprites` may be null: the player is then drawn as a plain box.
Palette level_palette(const Level& level, const SpriteSet* sprites = nullptr);

void render_level(Framebuffer& fb, const Level& level, const World& world, const SpriteSet* sprites = nullptr);

}  // namespace ws

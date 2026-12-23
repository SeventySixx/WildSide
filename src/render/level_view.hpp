// Draws a loaded level and the player into an indexed framebuffer. Reads only.
#pragma once

#include <array>
#include <vector>

#include "data/level.hpp"
#include "data/sprites.hpp"
#include "render/framebuffer.hpp"
#include "sim/world.hpp"

namespace ws {

// Graphics of the enemies, one per entry of Level::enemy_kinds; a null entry draws a marker.
using EnemyArt = std::vector<const SpriteSet*>;
// The pick-up pictures (items.wss, items_a.wss, items_b.wss); missing ones are drawn as boxes.
using ItemArt = std::array<const SpriteSet*, 3>;

// Palette with the level colours in 0..63 and the engine's own actor colours above them.
// `sprites` may be null: the player is then drawn as a plain box.
Palette level_palette(const Level& level, const SpriteSet* sprites = nullptr, const EnemyArt& enemies = {}, const ItemArt& items = {});

void render_level(Framebuffer& fb, const Level& level, const World& world, const SpriteSet* sprites = nullptr,
                  const EnemyArt& enemies = {}, const ItemArt& items = {});

// A box of text over what has been drawn: a big title and a smaller line (title and game over screens).
void render_banner(Framebuffer& fb, const char* title, const char* line);

}  // namespace ws

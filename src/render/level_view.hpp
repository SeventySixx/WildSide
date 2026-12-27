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
// A sprite frame with its origin at (x, y), in the palette entries from `base`.
void draw_sprite(Framebuffer& fb, const Frame& f, int x, int y, bool mirrored, int base);

// The player alone, as render_level draws them.
void draw_player(Framebuffer& fb, const Level& level, const World& world, const SpriteSet* sprites = nullptr,
                 const ItemArt& items = {});

// What moves by itself in the picture, `frame` frames into the session: animated tiles are written into the level and
// the frame noted for the drifting and waving rows; the turning colours are returned separately.
void animate_scenery(Level& level, uint32_t frame);
Palette turned_colours(const Palette& palette, const Level& level, uint32_t frame);

Palette level_palette(const Level& level, const SpriteSet* sprites = nullptr, const EnemyArt& enemies = {}, const ItemArt& items = {});

void render_level(Framebuffer& fb, const Level& level, const World& world, const SpriteSet* sprites = nullptr,
                  const EnemyArt& enemies = {}, const ItemArt& items = {},
                  int dissolve = 0, const SpriteSet* hud = nullptr, const SpriteSet* traps = nullptr, bool status = true,  // status: draw the bar
                  int status_slide = 0);  // pixels the bar's parts have moved out to the sides (game over, 0xC428)
// The animations and the 8x8 pictures of the status bar's file (hud.wss).
inline constexpr int kHudActions = 2;
enum HudPicture { kHudDigit = 0, kHudColon = 10, kHudTimes, kHudPoint, kHudPointLost, kHudPictures };

// A box of text over what has been drawn: a big title and a smaller line (title and game over screens).
void render_banner(Framebuffer& fb, const char* title, const char* line);

}  // namespace ws

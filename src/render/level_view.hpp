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
inline constexpr int kSpriteBase = 80;  // palette entries of the player sprite

void draw_sprite(Framebuffer& fb, const Frame& f, int x, int y, bool mirrored, int base);

// The player alone, as render_level draws them.
void draw_player(Framebuffer& fb, const Level& level, const World& world, const SpriteSet* sprites = nullptr,
                 const ItemArt& items = {});

// The original's status bar alone, its parts `slide` pixels out towards the sides.
void render_status(Framebuffer& fb, const Level& level, const World& world, const SpriteSet& hud, int slide,
                   const ItemArt& items = {});

// What moves by itself in the picture, `frame` frames into the session: animated tiles are written into the level and
// the frame noted for the drifting and waving rows; the turning colours are returned separately.
void animate_scenery(Level& level, uint32_t frame);
Palette turned_colours(const Palette& palette, const Level& level, uint32_t frame);

Palette level_palette(const Level& level, const SpriteSet* sprites = nullptr, const EnemyArt& enemies = {}, const ItemArt& items = {});

// What differs while a level is being left at its flag (0xC048). Scenery and objects stop where they are.
struct Leaving {
    const uint8_t* room = nullptr;  // palette entries for the whole picture in place of the background, or nullptr
    bool objects_gone = false;      // flag, enemies and every other object have been removed
    int object_rows = 0;            // wiped from the objects' pictures
    int player_rows = 0;            // and from the player's
};

void render_level(Framebuffer& fb, const Level& level, const World& world, const SpriteSet* sprites = nullptr,
                  const EnemyArt& enemies = {}, const ItemArt& items = {},
                  int dissolve = 0, const SpriteSet* hud = nullptr, const SpriteSet* traps = nullptr, bool status = true,  // status: draw the bar
                  int status_slide = 0,
                  const Leaving* leaving = nullptr,  // pixels the bar's parts have moved out to the sides (game over, 0xC428)
                  const SpriteSet* partner = nullptr,  // the second player's sprites, when two play together
                  bool flash_hits = false);  // a creature just struck is drawn much lighter (not in the original)
// The colours render_level draws the second player in, made from their sprites' and the helmet items' own.
// How the second player is told apart: the kid and the knight (helmet 6) in colours of their own, from partner_outfit and
// partner_knight; the other helmets by colours chosen for each (see helmet_colour in level_view.cpp).
enum class PartnerLook { kKid, kKnight, kSmall, kTinted };
inline PartnerLook partner_look(int helmet) {
    return helmet == 0   ? PartnerLook::kKid
           : helmet == 6 ? PartnerLook::kKnight
           : helmet == 9 ? PartnerLook::kSmall
                         : PartnerLook::kTinted;
}
// `partner`: their sprites as they are worn now (from partner_outfit or partner_knight for those two).
void add_partner_colours(Palette& palette, const SpriteSet* partner, const World& world, const Level& level,
                         const ItemArt& items = {});
// The knight as the second player wears it: red armour, gold helmet, blue plume, the bare arms and legs grey.
SpriteSet partner_knight(const SpriteSet& knight);
// The small one of helmet 9 as the second player wears it: its head told apart from its body, to be a paler colour.
SpriteSet partner_small(const SpriteSet& small);
// The kid's picture as the second player wears it: lighter hair, white shirt, red trousers, magenta lenses, blue shoes.
SpriteSet partner_outfit(const SpriteSet& kid);
// The animations and the 8x8 pictures of the status bar's file (hud.wss).
inline constexpr int kHudActions = 2;
enum HudPicture { kHudDigit = 0, kHudColon = 10, kHudTimes, kHudPoint, kHudPointLost, kHudPictures };

// A box of text over what has been drawn: a big title and a smaller line (title and game over screens).
void render_banner(Framebuffer& fb, const char* title, const char* line);

}  // namespace ws

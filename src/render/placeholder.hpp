// Placeholder assets generated entirely from code. No data from any original game.
#pragma once

#include <vector>

#include "render/framebuffer.hpp"
#include "render/tiles.hpp"

namespace ws {

struct SceneAssets {
    Palette palette;
    std::vector<Tile> tiles;
    Tilemap layer_a;  // foreground, scrolls 1:1 with the camera
    Tilemap layer_b;  // background, scrolls slower (parallax) and wraps horizontally
};

SceneAssets make_placeholder_assets();

}  // namespace ws

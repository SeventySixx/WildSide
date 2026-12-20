#include "render/placeholder.hpp"

#include "sim/world.hpp"

namespace ws {

namespace {

Tile solid(uint8_t c) {
    Tile t{};
    t.fill(c);
    return t;
}

Tile checker(uint8_t a, uint8_t b) {
    Tile t{};
    for (int y = 0; y < kTileSize; ++y)
        for (int x = 0; x < kTileSize; ++x)
            t[static_cast<size_t>(y * kTileSize + x)] = ((x / 2 + y / 2) & 1) ? a : b;
    return t;
}

Tile ground_top() {
    Tile t = checker(3, 4);
    for (int x = 0; x < kTileSize; ++x) {
        t[static_cast<size_t>(x)] = 2;
        t[static_cast<size_t>(kTileSize + x)] = 2;
        t[static_cast<size_t>(2 * kTileSize + x)] = 1;
    }
    return t;
}

Tile brick() {
    Tile t = solid(7);
    for (int i = 0; i < kTileSize; ++i) {
        t[static_cast<size_t>(i)] = 8;                              // top edge
        t[static_cast<size_t>((kTileSize - 1) * kTileSize + i)] = 8;  // bottom edge
        t[static_cast<size_t>(i * kTileSize + (kTileSize - 1))] = 8;  // right edge
    }
    return t;
}

}  // namespace

enum PlaceholderTile : unsigned {
    kTileEmpty = 0,
    kTileGroundTop = 1,
    kTileGroundFill = 2,
    kTileStripe = 3,
    kTileCloud = 4,
    kTileBrick = 5,
};

SceneAssets make_placeholder_assets() {
    SceneAssets a;

    // Palette line 0 (foreground / sprites); colour 0 is the backdrop.
    a.palette.set_3bit(0, 1, 3, 6);
    a.palette.set_3bit(1, 1, 3, 1);
    a.palette.set_3bit(2, 2, 5, 2);
    a.palette.set_3bit(3, 4, 2, 1);
    a.palette.set_3bit(4, 3, 1, 1);
    a.palette.set_3bit(7, 6, 3, 1);
    a.palette.set_3bit(8, 4, 2, 0);
    a.palette.set_3bit(12, 7, 1, 1);
    a.palette.set_3bit(13, 7, 7, 7);
    a.palette.set_3bit(14, 0, 0, 0);
    // Palette line 1 (background layer).
    a.palette.set_3bit(16 + 1, 2, 4, 7);
    a.palette.set_3bit(16 + 2, 6, 7, 7);

    a.tiles = {solid(0),        ground_top(), checker(3, 4), solid(1) /*stripe*/,
               solid(2) /*cloud*/, brick()};

    // Layer B: 64x28 tiles, horizontal stripes plus a few clouds. Wraps horizontally.
    a.layer_b = Tilemap(64, 28);
    for (int y = 10; y < 20; ++y)
        if (y % 3 != 0)
            for (int x = 0; x < 64; ++x) a.layer_b.at(x, y) = make_cell(kTileStripe, 1);
    for (int c = 0; c < 8; ++c)
        for (int dx = 0; dx < 4; ++dx)
            a.layer_b.at(c * 8 + dx, 3 + (c % 3) * 2) = make_cell(kTileCloud, 1);

    // Layer A: level-wide ground plus some floating bricks.
    const int cols = World::kLevelWidth / kTileSize;
    a.layer_a = Tilemap(cols, 28);
    const int ground_row = World::kGroundY / kTileSize;
    for (int x = 0; x < cols; ++x) {
        a.layer_a.at(x, ground_row) = make_cell(kTileGroundTop, 0);
        for (int y = ground_row + 1; y < 28; ++y) a.layer_a.at(x, y) = make_cell(kTileGroundFill, 0);
    }
    for (int start : {20, 50, 80, 105})
        for (int dx = 0; dx < 5; ++dx) a.layer_a.at(start + dx, ground_row - 5) = make_cell(kTileBrick, 0);

    return a;
}

}  // namespace ws

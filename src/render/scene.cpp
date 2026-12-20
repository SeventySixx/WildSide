#include "render/scene.hpp"

namespace ws {

namespace {

int floor_mod(int a, int m) {
    const int r = a % m;
    return r < 0 ? r + m : r;
}

// Draws one tilemap layer. Colour index 0 of any tile is transparent.
// wrap_x: repeat the map horizontally (used for the parallax background).
void draw_layer(Framebuffer& fb, const SceneAssets& assets, const Tilemap& map, int scroll_x,
                bool wrap_x) {
    const int map_px_w = map.width * kTileSize;
    for (int sy = 0; sy < fb.height(); ++sy) {
        const int ty = sy / kTileSize;
        if (ty >= map.height) break;
        const int row_in_tile = sy % kTileSize;
        for (int sx = 0; sx < fb.width(); ++sx) {
            int wx = sx + scroll_x;
            if (wrap_x) {
                wx = floor_mod(wx, map_px_w);
            } else if (wx < 0 || wx >= map_px_w) {
                continue;
            }
            const uint16_t cell = map.at(wx / kTileSize, ty);
            const unsigned tile_index = cell_tile(cell);
            if (tile_index >= assets.tiles.size()) continue;
            const Tile& t = assets.tiles[tile_index];
            const uint8_t px = t[static_cast<size_t>(row_in_tile * kTileSize + wx % kTileSize)];
            if (px != 0) fb.set_pixel(sx, sy, static_cast<uint8_t>(cell_palette(cell) * 16 + px));
        }
    }
}

void draw_player(Framebuffer& fb, const World& w) {
    const int cam = w.camera_x.to_int();
    const int x = w.x.to_int() - cam - 8;
    const int y = w.y.to_int() - 24;
    fb.fill_rect(x, y, 16, 24, 14);          // outline
    fb.fill_rect(x + 1, y + 1, 14, 22, 12);  // body
    fb.fill_rect(x + 9, y + 5, 4, 4, 13);    // eye (faces right)
}

}  // namespace

void render_scene(Framebuffer& fb, const SceneAssets& assets, const World& world) {
    fb.clear(0);
    const int cam = world.camera_x.to_int();
    draw_layer(fb, assets, assets.layer_b, cam / 2, true);
    draw_layer(fb, assets, assets.layer_a, cam, false);
    draw_player(fb, world);
}

}  // namespace ws

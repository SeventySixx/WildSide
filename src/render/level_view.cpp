#include "render/level_view.hpp"

#include <algorithm>

namespace ws {

namespace {

constexpr uint8_t kPlayerOutline = 64;
constexpr uint8_t kPlayerBody = 65;
constexpr uint8_t kPlayerEye = 66;
constexpr uint8_t kSpawnMarker = 67;

void draw_cell(Framebuffer& fb, const Level& level, uint16_t cell, int x, int y) {
    const auto& tile = level.tiles[cell & 0x7FFu];
    const int line = ((cell >> 13) & 3) * 16;
    const bool flip_x = (cell & 0x0800) != 0;
    const bool flip_y = (cell & 0x1000) != 0;
    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            const uint8_t v = tile[static_cast<size_t>((flip_y ? 7 - r : r) * 8 + (flip_x ? 7 - c : c))];
            if (v != 0) fb.set_pixel(x + c, y + r, static_cast<uint8_t>(line + v));
        }
    }
}

// Draws the visible cells whose priority bit equals `front`.
void draw_cells(Framebuffer& fb, const Level& level, int cam_x, int cam_y, bool front) {
    const int first_x = std::max(0, cam_x / kBlockSize);
    const int first_y = std::max(0, cam_y / kBlockSize);
    const int last_x = std::min(level.width - 1, (cam_x + fb.width() - 1) / kBlockSize);
    const int last_y = std::min(level.height - 1, (cam_y + fb.height() - 1) / kBlockSize);
    for (int by = first_y; by <= last_y; ++by) {
        for (int bx = first_x; bx <= last_x; ++bx) {
            const auto& block = level.blocks[level.map[level.index(bx, by)]];
            for (int q = 0; q < 4; ++q) {
                const uint16_t cell = block[static_cast<size_t>(q)];
                if (((cell & 0x8000) != 0) != front) continue;
                draw_cell(fb, level, cell, bx * kBlockSize + (q & 1) * 8 - cam_x,
                          by * kBlockSize + (q >> 1) * 8 - cam_y);
            }
        }
    }
}

}  // namespace

Palette level_palette(const Level& level) {
    Palette pal;
    for (size_t i = 0; i < level.palette.size(); ++i)
        pal.colors[i] = Rgb{level.palette[i].r, level.palette[i].g, level.palette[i].b};
    pal.colors[kPlayerOutline] = Rgb{0, 0, 0};
    pal.colors[kPlayerBody] = Rgb{255, 219, 0};
    pal.colors[kPlayerEye] = Rgb{255, 255, 255};
    pal.colors[kSpawnMarker] = Rgb{255, 0, 255};
    return pal;
}

void render_level(Framebuffer& fb, const Level& level, const World& world) {
    const int cam_x = world.camera_x.to_int();
    const int cam_y = world.camera_y.to_int();
    fb.clear(0);
    draw_cells(fb, level, cam_x, cam_y, false);

    // Enemies are not simulated yet: show where they would appear.
    for (const Spawn& s : level.spawns) fb.fill_rect(s.x - cam_x - 4, s.y - cam_y - 8, 8, 8, kSpawnMarker);

    const int half = world.crouching ? level.physics.crouch_half_width : level.physics.half_width;
    const int height = world.crouching ? level.physics.crouch_height : level.physics.height;
    const int x = world.x.to_int() - cam_x - half;
    const int y = world.y.to_int() - cam_y - height;
    fb.fill_rect(x, y, 2 * half + 1, height, kPlayerOutline);
    fb.fill_rect(x + 1, y + 1, 2 * half - 1, height - 2, kPlayerBody);
    fb.fill_rect(x + half + 1, y + 5, 3, 3, kPlayerEye);

    draw_cells(fb, level, cam_x, cam_y, true);
}

}  // namespace ws

#include "render/options.hpp"

#include "render/level_view.hpp"

namespace ws {

bool options_press(Controls& controls, int& cursor, uint16_t fresh, bool& moved) {
    moved = false;
    if ((fresh & kBtnStart) != 0) return false;
    if ((fresh & kBtnUp) != 0 && cursor > 0) {
        --cursor;
        moved = true;
    }
    if ((fresh & kBtnDown) != 0 && cursor < kOptionsRows - 1) {
        ++cursor;
        moved = true;
    }
    const bool left = (fresh & kBtnLeft) != 0, right = (fresh & kBtnRight) != 0;
    if (!left && !right) return true;
    switch (cursor) {
        case 0:
            controls.two_pads = !controls.two_pads;
            moved = true;
            break;
        case 1:
            if (left && controls.mode > 0) {
                --controls.mode;
                moved = true;
            } else if (right && controls.mode < kControlModes - 1) {
                ++controls.mode;
                moved = true;
            }
            break;
        case 2:
            controls.fast = !controls.fast;
            moved = true;
            break;
        default: return false;
    }
    return true;
}

void render_options(Framebuffer& fb, const Title& pictures, const Controls& controls, int cursor, unsigned frames) {
    fb.clear(0);
    if (pictures.pictures.size() < static_cast<size_t>(kOptionsPictures)) return;
    const auto put = [&](int picture) { draw_sprite(fb, pictures.pictures[static_cast<size_t>(picture)], 0, 0, false, 0); };
    put(kOptionsBack);
    // The panel and the face on it come down two pixels a frame.
    const int up = frames < kOptionsDownAt ? static_cast<int>(2 * (kOptionsDownAt - frames)) : 0;
    const auto hang = [&](int picture) { draw_sprite(fb, pictures.pictures[static_cast<size_t>(picture)], 0, -up, false, 0); };
    hang(kOptionsPanel);
    // The two halves take turns; while the panel comes down the original is one frame out of step with later.
    hang(kOptionsFace + static_cast<int>((frames + (frames < kOptionsTextFrom ? 1 : 0)) % 2));
    if (frames < kOptionsTextFrom) return;
    put(kOptionsPads + 2 * (controls.two_pads ? 1 : 0) + (cursor == 0 ? 1 : 0));
    put(kOptionsModes + 2 * (controls.mode % kControlModes) + (cursor == 1 ? 1 : 0));
    put(kOptionsFast + 2 * (controls.fast ? 1 : 0) + (cursor == 2 ? 1 : 0));
    put(kOptionsExit + (cursor == 3 ? 1 : 0));
}

}  // namespace ws

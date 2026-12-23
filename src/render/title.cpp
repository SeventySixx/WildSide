#include "render/title.hpp"

#include "render/level_view.hpp"

namespace ws {

void render_title(Framebuffer& fb, const Title& title, unsigned frames, bool menu, int item) {
    constexpr unsigned kSparkleStart = 93;  // "KID" falls and rests first (0x1B5E4)
    constexpr int kRow[kTitleItems] = {0, 10, 20};  // the cursor's steps (0x1BC20)
    fb.clear(0);
    if (title.pictures.size() < static_cast<size_t>(kTitlePictures)) return;
    const auto put = [&](int picture, int y) {
        draw_sprite(fb, title.pictures[static_cast<size_t>(picture)], 0, y, false, 0);
    };
    put(kTitleBack, 0);
    put(kTitleLogo + static_cast<int>(frames / 4 % 4), 0);  // a picture every four frames (0x1B71A)
    put(kTitleName, 0);
    put(kTitleMark, 0);
    // Two sparkles over the lettering (0x1B68A): two drawings, a long gap, two more, again and again. The second is
    // ten frames behind and at another place.
    const auto sparkle = [&](unsigned late, int x, int y) {
        if (frames < kSparkleStart + late) return;
        const unsigned t = (frames - kSparkleStart - late) % 116;
        const int drawing = t < 4 ? 0 : t < 8 ? 1 : t < 108 ? -1 : t < 112 ? 2 : 3;
        if (drawing >= 0)
            draw_sprite(fb, title.pictures[static_cast<size_t>(kTitleSparkle + drawing)], x, y, false, 0);
    };
    sparkle(0, 0, 0);
    sparkle(10, 0x5A - 0x2E, 0x98 - 0x8C);
    if (!menu) return;
    put(kTitleMenu, 0);
    put(kTitleCursor, kRow[item % kTitleItems]);
}

Palette title_palette(const Title& title) {
    Palette pal;
    for (size_t i = 0; i < title.palette.size(); ++i)
        pal.colors[i] = Rgb{title.palette[i].r, title.palette[i].g, title.palette[i].b};
    return pal;
}

}  // namespace ws

#include "render/intro.hpp"

#include <cstddef>
#include <algorithm>

#include "render/level_view.hpp"

namespace ws {

bool step_intro(const Intro& intro, IntroCursor& at) {
    if (at.scene >= intro.scenes.size()) return false;
    if (at.frame + 1 < intro.scenes[at.scene].length) {
        ++at.frame;
        return true;
    }
    if (at.scene + 1 >= intro.scenes.size()) return false;
    ++at.scene;
    at.frame = 0;
    return true;
}

bool skip_intro(const Intro& intro, IntroCursor& at) {
    size_t story = 1;  // the first scene with a picture after the logo: waits have none
    while (story < intro.scenes.size() && intro.scenes[story].elements.empty()) ++story;
    if (story >= intro.scenes.size() || at.scene >= story) return false;
    at = IntroCursor{story, 0};
    return true;
}

void render_intro(Framebuffer& fb, const Intro& intro, const IntroCursor& at) {
    fb.clear(0);
    if (at.scene >= intro.scenes.size()) return;
    for (const IntroElement& e : intro.scenes[at.scene].elements) {
        if (at.frame < e.first || at.frame >= e.end) continue;
        const int64_t n = at.frame - e.first;
        const int64_t x = e.x + e.vx * n;
        const int64_t y = e.y + e.vy * n + e.gravity * (n * (n - 1) / 2);
        // Whole pixels, rounded down; what is far off the screen stays off it.
        const auto pixel = [](int64_t v) { return static_cast<int>(std::clamp<int64_t>(v >> 16, -1024, 1024)); };
        draw_sprite(fb, intro.pictures[e.picture], pixel(x), pixel(y), false, 0);
    }
}

Palette intro_palette(const Intro& intro, const IntroCursor& at) {
    Palette pal;
    if (at.scene >= intro.scenes.size()) return pal;
    const IntroScene& s = intro.scenes[at.scene];
    const int left = s.length - static_cast<int>(at.frame);  // frames still to be shown, this one included
    for (size_t i = 0; i < s.palette.size(); ++i) {
        int r = s.palette[i].r, g = s.palette[i].g, b = s.palette[i].b;
        if (at.frame < s.fade_in) {
            const int k = static_cast<int>(at.frame), n = s.fade_in;
            r = r * k / n;
            g = g * k / n;
            b = b * k / n;
        } else if (left <= s.fade_out) {
            const int k = s.fade_out - left + 1, n = s.fade_out;
            r += (s.out.r - r) * k / n;
            g += (s.out.g - g) * k / n;
            b += (s.out.b - b) * k / n;
        }
        pal.colors[i] = Rgb{static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b)};
    }
    return pal;
}

}  // namespace ws

#include "render/over.hpp"

#include <cstddef>
#include <algorithm>

#include "render/level_view.hpp"

namespace ws {

namespace {

constexpr int kSlide = 28;            // frames the lettering takes to come in
constexpr int kOfferSlides = 367;     // an unanswered offer of a continue starts to leave
constexpr int kColourBase = 32;       // palette entries no level art uses
constexpr int kDimColours = 32;     // the two colour lines of the level's own art
constexpr int kDimSteps = 8;          // of 0x10 in 0x100: half is left of each colour

// One component, `keep` of 0x100 left of it, on the console's scale of eight levels (the rest is dropped).
uint8_t dimmed(uint8_t value, int keep) {
    const int level = (value * 7 + 127) / 255;
    return static_cast<uint8_t>((level * keep / 0x100) * 255 / 7);
}

}  // namespace

int over_listens(bool continues) { return continues ? kOverLetters + kSlide : kOverLetters + 60; }

int over_end(bool continues) { return continues ? kOfferSlides + 240 : over_listens(false) + 420; }

void render_over(Framebuffer& fb, const SpriteSet& set, int frame, int continues, uint32_t score) {
    if (frame < kOverLetters || set.frames.size() < kOverPictures) return;
    const int in = std::min(frame - kOverLetters, kSlide);
    const int out = continues > 0 ? std::max(0, frame - kOfferSlides) : 0;
    // laid out on the original's picture, in the middle of a wider one
    const int left = (fb.width() - kDefaultWidth) / 2;
    const auto put = [&](int picture, int x, int y) {
        draw_sprite(fb, set.frames[static_cast<size_t>(picture)], x + left + (out > 0 ? out + left * std::min(out, 8) / 8 : 0),
                    y, false, kColourBase);
    };
    // Seven places, leading zeros left empty.
    const auto number = [&](uint32_t value, int x, int y) {
        value = std::min<uint32_t>(value, 9999999);
        for (int place = 6; place >= 0; --place) {
            put(kOverDigit0 + static_cast<int>(value % 10), x + 12 * place, y);
            value /= 10;
            if (value == 0) break;
        }
    };
    put(kOverScore, 0x58, 0x100 - 2 * in);
    number(score, 0x98, 0x100 - 2 * in);
    if (continues > 0) {
        put(kOverContinue, -0x78 + 8 * in, 0x60);
        number(static_cast<uint32_t>(continues), 0x134 - 8 * in, 0x80);
    } else {
        put(kOverGame, -0x68 + 8 * in, 0x60);
        put(kOverOver, 0x158 - 8 * in, 0x80);
    }
}

Palette over_palette(const Palette& level, const SpriteSet& set, int frame) {
    Palette pal = level;
    const int steps = std::clamp(frame - kOverDim, 0, kDimSteps);
    const int keep = 0x100 - 0x10 * steps;
    for (int i = 0; i < kDimColours; ++i) {
        Rgb& c = pal.colors[static_cast<size_t>(i)];
        if (steps > 0) c = Rgb{dimmed(c.r, keep), dimmed(c.g, keep), dimmed(c.b, keep)};
    }
    for (size_t i = 0; i < set.palette.size(); ++i)
        pal.colors[kColourBase + i] = Rgb{set.palette[i].r, set.palette[i].g, set.palette[i].b};
    return pal;
}

}  // namespace ws

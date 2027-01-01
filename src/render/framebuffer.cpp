#include "render/framebuffer.hpp"

#include <algorithm>

#include "core/hash.hpp"

namespace ws {

void Palette::set_3bit(int index, int r3, int g3, int b3) {
    auto scale = [](int v) { return static_cast<uint8_t>(v * 255 / 7); };
    colors[static_cast<size_t>(index)] = Rgb{scale(r3), scale(g3), scale(b3)};
}

void Framebuffer::fill_rect(int x, int y, int w, int h, uint8_t index) {
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) set_pixel(x + i, y + j, index);
}

void Framebuffer::to_rgba(const Palette& pal, uint8_t* out) const {
    const Rgb white = pal.colors[15];  // it fades along with the rest
    for (size_t at = 0; at < pix_.size(); ++at) {
        Rgb c = pal.colors[pix_[at] % kPaletteSize];
        if (!light_.empty() && light_[at] != 0) {
            // near white, but by how bright the pixel was, more sharply than before: the drawing stays readable
            const int bright = std::min(255, 140 + (c.r * 3 + c.g * 6 + c.b) / 10 * 5 / 4);
            const auto part = [bright](int of) { return static_cast<uint8_t>(bright * of / 255); };
            c = Rgb{part(white.r), part(white.g), part(white.b)};
        }
        *out++ = c.r;
        *out++ = c.g;
        *out++ = c.b;
        *out++ = 255;
    }
}

uint64_t Framebuffer::hash() const {
    Hasher h;
    h.add_u32(static_cast<uint32_t>(w_));
    h.add_u32(static_cast<uint32_t>(h_));
    h.add_bytes(pix_.data(), pix_.size());
    return h.value();
}

}  // namespace ws

#include "render/framebuffer.hpp"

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
    for (uint8_t p : pix_) {
        const Rgb& c = pal.colors[p % kPaletteSize];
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

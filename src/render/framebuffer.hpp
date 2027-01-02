// Software indexed-colour framebuffer. Each pixel is an index into a 256-entry palette; the first
// 64 are used as 4 lines x 16 colours (the layout idea of the original console, not emulating it).
#pragma once

#include <algorithm>
#include <cstddef>
#include <array>
#include <cstdint>
#include <vector>

namespace ws {

inline constexpr int kDefaultWidth = 320;
inline constexpr int kDefaultHeight = 224;
inline constexpr int kPaletteSize = 256;  // 0..63 tile colours, the rest for actors and effects

struct Rgb {
    uint8_t r = 0, g = 0, b = 0;
};

struct Palette {
    std::array<Rgb, kPaletteSize> colors{};

    // Sets a colour from 3-bit-per-channel components (0..7), scaled linearly to 8 bits.
    // NOTE: the real console's DAC output levels are not exactly linear; this is an
    // approximation chosen for simplicity (see docs/public/DECISIONS.md).
    void set_3bit(int index, int r3, int g3, int b3);
};

class Framebuffer {
public:
    explicit Framebuffer(int w = kDefaultWidth, int h = kDefaultHeight)
        : w_(w), h_(h), pix_(static_cast<size_t>(w) * static_cast<size_t>(h), 0) {}

    // Rows at the top of every 8-pixel tile that pictures drawn from now on leave out: the original takes its
    // figures away by wiping their tiles a row at a time (0xC346). 0 draws whole.
    int erased_rows = 0;
    // Everything drawn from now on is shown much lighter (a creature that has just been struck): each pixel keeps its
    // colour in the picture and becomes a shade of colour 15, the level's white, by its brightness, when turned into RGBA.
    bool lighten = false;
    // The picture of a level is turned left to right before what is read on it is drawn (the hack of the mirror).
    bool mirrored = false;
    void mirror() {
        for (std::vector<uint8_t>* rows : {&pix_, &light_})
            for (size_t at = 0; at < rows->size(); at += static_cast<size_t>(w_))
                std::reverse(rows->begin() + static_cast<std::ptrdiff_t>(at),
                             rows->begin() + static_cast<std::ptrdiff_t>(at) + w_);
    }

    int width() const { return w_; }
    int height() const { return h_; }
    const std::vector<uint8_t>& pixels() const { return pix_; }

    void clear(uint8_t index) {
        pix_.assign(pix_.size(), index);
        light_.clear();
    }
    // Clipped. Out-of-bounds writes are ignored.
    void set_pixel(int x, int y, uint8_t index) {
        if (x < 0 || y < 0 || x >= w_ || y >= h_) return;
        const size_t at = static_cast<size_t>(y) * static_cast<size_t>(w_) + static_cast<size_t>(x);
        pix_[at] = index;
        if (lighten && light_.empty()) light_.assign(pix_.size(), 0);
        if (!light_.empty()) light_[at] = lighten ? 1 : 0;
    }
    void fill_rect(int x, int y, int w, int h, uint8_t index);

    // Converts to tightly packed RGBA bytes (R,G,B,A order in memory); out has w*h*4 bytes.
    void to_rgba(const Palette& pal, uint8_t* out) const;
    uint64_t hash() const;

private:
    int w_, h_;
    std::vector<uint8_t> pix_;
    std::vector<uint8_t> light_;  // 1 where a pixel is shown lighter; empty while none is
};

}  // namespace ws

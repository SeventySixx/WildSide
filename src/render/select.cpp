#include "render/select.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "render/framebuffer.hpp"
#include "render/level_view.hpp"
#include "sim/input.hpp"

namespace ws {

namespace {

constexpr int kWidth = 320, kHeight = 224;
constexpr int kDarkest = 100 - 50;  // per cent of its light the picture keeps under the veil
// Colours of the controllers' drawings, above the 64 of the file.
constexpr IconInk kIcons{200, 201, 202, 203, 204};

// Where a character of the story's set is among the pictures: 1 + its tile (A-Z, a dot, 1-9, 0, punctuation).
int tile_of(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= '1' && c <= '9') return 27 + c - '1';
    if (c == '0') return 36;
    return -1;
}

void write(Framebuffer& fb, const Intro& art, int centre, int y, const char* text, int scale) {
    int x = centre - static_cast<int>(std::strlen(text)) * 4 * scale;
    for (const char* c = text; *c != 0; ++c, x += 8 * scale) {
        const int tile = tile_of(*c);
        if (tile < 0 || static_cast<size_t>(tile + 1) >= art.pictures.size()) continue;
        const Frame& f = art.pictures[static_cast<size_t>(tile + 1)];
        for (int r = 0; r < f.height; ++r)
            for (int k = 0; k < f.width; ++k) {
                const uint8_t v = f.pixels[static_cast<size_t>(r * f.width + k)];
                if (v != 0) fb.fill_rect(x + (f.left + k) * scale, y + (f.top + r) * scale, scale, scale, v);
            }
    }
}

int ramp(unsigned frame, unsigned from) {
    return frame <= from ? 0 : static_cast<int>(std::min(frame - from, kSelectFade) * 256 / kSelectFade);
}

}  // namespace

// A controller 36 x 20, its middle at `cx`.
void draw_pad(Framebuffer& fb, int cx, int y, const IconInk& ink) {
    const int x = cx - 18;
    fb.fill_rect(x + 3, y, 30, 15, ink.line);
    fb.fill_rect(x, y + 3, 36, 12, ink.line);
    fb.fill_rect(x, y + 14, 11, 6, ink.line);
    fb.fill_rect(x + 25, y + 14, 11, 6, ink.line);
    fb.fill_rect(x + 4, y + 1, 28, 13, ink.body);
    fb.fill_rect(x + 1, y + 4, 34, 10, ink.body);
    fb.fill_rect(x + 1, y + 13, 9, 6, ink.body);
    fb.fill_rect(x + 26, y + 13, 9, 6, ink.body);
    fb.fill_rect(x + 4, y + 1, 28, 2, ink.light);
    fb.fill_rect(x + 8, y + 4, 3, 9, ink.line);  // the cross
    fb.fill_rect(x + 5, y + 7, 9, 3, ink.line);
    fb.fill_rect(x + 27, y + 4, 4, 4, ink.red);  // the buttons
    fb.fill_rect(x + 23, y + 9, 4, 4, ink.red);
    fb.fill_rect(x + 16, y + 9, 4, 2, ink.shade);
}

// The four arrow keys, 35 x 22.
void draw_keys(Framebuffer& fb, int cx, int y, const IconInk& ink) {
    const auto key = [&](int x, int top, int dx, int dy) {
        fb.fill_rect(x, top, 11, 11, ink.line);
        fb.fill_rect(x + 1, top + 1, 9, 9, ink.body);
        fb.fill_rect(x + 1, top + 1, 9, 1, ink.light);
        for (int i = 0; i < 3; ++i) {  // an arrow head, pointing (dx, dy)
            const int across = 2 * i + 1;
            if (dy != 0)
                fb.fill_rect(x + 5 - i, top + 5 + dy * (1 - i), across, 1, ink.line);
            else
                fb.fill_rect(x + 5 + dx * (1 - i), top + 5 - i, 1, across, ink.line);
        }
    };
    key(cx - 5, y, 0, -1);
    key(cx - 17, y + 11, -1, 0);
    key(cx - 5, y + 11, 0, 1);
    key(cx + 7, y + 11, 1, 0);
}

SelectAction step_selection(Selection& s, uint16_t first, uint16_t second) {
    const std::array<uint16_t, 2> held{first, second};
    const bool listening = s.frame >= kSelectWords;
    ++s.frame;
    SelectAction action = SelectAction::kNone;
    for (size_t d = 0; d < 2; ++d) {
        const uint16_t fresh = static_cast<uint16_t>(held[d] & ~s.before[d]);
        s.before[d] = held[d];
        if (!listening) continue;
        const int was = s.side[d];
        if ((fresh & kBtnLeft) != 0 && s.side[d] > kSelectLeft) --s.side[d];
        if ((fresh & kBtnRight) != 0 && s.side[d] < kSelectRight) ++s.side[d];
        if (s.side[d] != was) s.ok[d] = false;  // moving takes the OK back
        if ((fresh & kBtnSpecial) != 0) {
            if (s.ok[d])
                s.ok[d] = false;
            else
                action = SelectAction::kBack;
        }
        if ((fresh & (kBtnStart | kBtnJump | kBtnAction)) != 0 && s.allowed(d)) s.ok[d] = true;
    }
    s.agreed = s.ok[0] && s.ok[1] ? s.agreed + 1 : 0;
    if (action == SelectAction::kNone && s.agreed >= kSelectAgreed) action = SelectAction::kStart;
    return action;
}

void render_selection(const Intro& art, const Selection& s, bool two_pads, uint8_t* rgba, int width) {
    Framebuffer picture(kWidth, kHeight), over(kWidth, kHeight);
    if (art.scenes.empty() || art.pictures.empty()) return;
    draw_sprite(picture, art.pictures[0], 0, 0, false, 0);

    write(over, art, kWidth / 2, 10, "CHOOSE YOUR CONTROLS", 1);
    write(over, art, 26, 40, "P1", 2);
    write(over, art, kWidth - 26, 40, "P2", 2);
    static constexpr int kColumn[] = {52, kWidth / 2, kWidth - 52};
    for (size_t d = 0; d < 2; ++d) {
        const int x = kColumn[s.side[d]], y = d == 0 ? 88 : 124;
        const bool keys = d == 1 && !two_pads;
        if (keys)
            draw_keys(over, x, y, kIcons);
        else
            draw_pad(over, x, y + 1, kIcons);
        write(over, art, x, y + 24, keys ? "KEYBOARD" : two_pads && d == 1 ? "PAD 2" : "PAD 1", 1);
    }
    for (size_t d = 0; d < 2; ++d) {  // at the foot of the side each stands on
        if (!s.allowed(d)) continue;
        const int x = kColumn[s.side[d]];
        if (s.ok[d]) {
            write(over, art, x, 202, "OK", 2);
        } else {
            write(over, art, x, 200, "PRESS START", 1);
            write(over, art, x, 212, "WHEN READY", 1);
        }
    }

    Palette pal;
    const auto& colours = art.scenes[0].palette;
    for (size_t i = 0; i < colours.size(); ++i) pal.colors[i] = Rgb{colours[i].r, colours[i].g, colours[i].b};
    pal.colors[kIcons.body] = Rgb{182, 182, 200};
    pal.colors[kIcons.light] = Rgb{236, 236, 255};
    pal.colors[kIcons.shade] = Rgb{110, 110, 130};
    pal.colors[kIcons.line] = Rgb{18, 12, 36};
    pal.colors[kIcons.red] = Rgb{218, 36, 72};

    const int light = ramp(s.frame, 0), veil = ramp(s.frame, kSelectVeil), words = ramp(s.frame, kSelectWords);
    const int kept = light * (100 - (100 - kDarkest) * veil / 256) / 100;
    // In a wider picture the screen is in the middle, and the box at the foot of its pile (48 x 48, at (88, 176)) is
    // stacked up both sides of it.
    constexpr int kBox = 48, kBoxX = 88;
    const int margin = std::max(0, (width - kWidth) / 2);
    Framebuffer back(width, kHeight), front(width, kHeight);
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < width; ++x) {
            const int in = x - margin;
            const size_t row = static_cast<size_t>(y * kWidth);
            if (in >= 0 && in < kWidth) {
                back.set_pixel(x, y, picture.pixels()[row + static_cast<size_t>(in)]);
                front.set_pixel(x, y, over.pixels()[row + static_cast<size_t>(in)]);
                continue;
            }
            // each column of boxes touches the screen; the piles stand on its bottom line
            const int across = in < 0 ? (in % kBox + kBox) % kBox : (in - kWidth) % kBox;
            const int down = (y - kHeight % kBox + kBox) % kBox;
            const size_t from = static_cast<size_t>((kHeight - kBox + down) * kWidth + kBoxX + across);
            back.set_pixel(x, y, picture.pixels()[from]);
        }
    back.to_rgba(pal, rgba);
    for (size_t i = 0; i < static_cast<size_t>(width) * kHeight; ++i) {
        const uint8_t v = front.pixels()[i];
        for (size_t c = 0; c < 3; ++c) {
            const Rgb top = pal.colors[v];
            const int under = rgba[4 * i + c] * kept / 256;
            const int on = c == 0 ? top.r : c == 1 ? top.g : top.b;
            rgba[4 * i + c] = static_cast<uint8_t>(v == 0 ? under : under + (on - under) * words / 256);
        }
    }
}

}  // namespace ws

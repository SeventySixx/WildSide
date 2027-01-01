// The screen on which two playing at once choose their controls: not in the original (docs/public/DECISIONS.md, D22).
// Its picture and letters come from select.wsi (tools/md_select.py); the drawings of the controllers are the port's.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "data/intro.hpp"
#include "render/framebuffer.hpp"

namespace ws {

inline constexpr int kSelectLeft = 0, kSelectMiddle = 1, kSelectRight = 2;
// The picture comes in from black; a second in, a veil falls over it; a second after that come the words and the
// controllers, and only then do the buttons count.
inline constexpr unsigned kSelectFade = 30, kSelectVeil = 60, kSelectWords = 120;
inline constexpr unsigned kSelectAgreed = 40;  // both have said OK: the frames it is shown before the game starts

// The colours of the drawings of the controllers, as palette entries of whoever draws them.
struct IconInk {
    uint8_t body, light, shade, line, red;
};
// A controller 36 x 20 and the four arrow keys 35 x 22, the middle of each at `cx`.
void draw_pad(Framebuffer& fb, int cx, int y, const IconInk& ink);
void draw_keys(Framebuffer& fb, int cx, int y, const IconInk& ink);

// The first device is the first controller; the second is the second controller, or the keyboard without one.
struct Selection {
    unsigned frame = 0;
    std::array<int, 2> side{kSelectLeft, kSelectRight};
    std::array<uint16_t, 2> before{0xFFFF, 0xFFFF};  // held on the last frame: what was down on arrival does nothing
    std::array<bool, 2> ok{};  // has pressed start where it stands
    unsigned agreed = 0;       // frames both have been OK
    // Whether a device may say OK: on a side, and that side not the other's. One who has said it keeps the side.
    bool allowed(size_t d) const { return side[d] != kSelectMiddle && (side[d] != side[1 - d] || ok[d]); }
};

enum class SelectAction { kNone, kStart, kBack };

// One frame with what each device holds: left and right move it a place, start, jump or run says OK where it may, special takes the
// OK back or, with none to take, goes back to the title. The game starts a moment after both are OK.
SelectAction step_selection(Selection& s, uint16_t first, uint16_t second);

// The whole screen, `width` (320 or more) x 224, four bytes a pixel. In a wider picture boxes are stacked at its sides.
void render_selection(const Intro& art, const Selection& s, bool two_pads, uint8_t* rgba, int width = 320);

}  // namespace ws

#include "render/bubble.hpp"

namespace ws {
namespace {

// A turn is 256 steps, a sine is in 1024ths, a radius in 256ths of a pixel.
constexpr int kQuarter[65] = {0,   25,  50,  75,  100,  125,  150,  175,  200,  224,  249,  273,  297,
                              321, 345, 369, 392, 415,  438,  460,  483,  505,  526,  548,  569,  590,
                              610, 630, 650, 669, 688,  706,  724,  742,  759,  775,  792,  807,  822,
                              837, 851, 865, 878, 891,  903,  915,  926,  936,  946,  955,  964,  972,
                              980, 987, 993, 999, 1004, 1009, 1013, 1016, 1019, 1021, 1023, 1024, 1024};

int sine(int a) {
    a &= 255;
    const int b = a & 127, v = kQuarter[b <= 64 ? b : 128 - b];
    return a < 128 ? v : -v;
}
int cosine(int a) { return sine(a + 64); }

// The pixel `radius` away from (cx, cy), `a` going round anticlockwise from the right.
struct Dot {
    int x, y;
};
Dot around(int cx, int cy, int a, int radius) {
    return {cx + ((cosine(a) * radius + (1 << 17)) >> 18), cy - ((sine(a) * radius + (1 << 17)) >> 18)};
}
void put(Framebuffer& fb, Dot d, uint8_t c) { fb.set_pixel(d.x, d.y, c); }

uint32_t scatter(uint32_t n) {
    n *= 2654435761u;
    return n ^ (n >> 13);
}

// The skin's radius at `a`: three waves running round it at their own speeds.
int skin(int a, int t) {
    return 21 * 256 + sine(3 * a + 5 * t) * 340 / 1024 + sine(5 * a - 7 * t) * 200 / 1024 +
           sine(2 * a + 64) * sine(3 * t) / 1024 * 380 / 1024;
}

void small_bubble(Framebuffer& fb, int cx, int cy, int r) {
    if (r <= 1) {
        fb.fill_rect(cx - 1, cy - 1, 2, 2, kBubbleLight);
        return;
    }
    for (int a = 0; a < 256; a += 8) put(fb, around(cx, cy, a, r * 256), a >= 56 && a < 136 ? kBubbleRim : kBubbleLight);
    fb.set_pixel(cx - r / 2, cy - r / 2, kBubbleRim);
}

// What is left of one that has popped, `k` frames later: specks that fly apart and sink.
void specks(Framebuffer& fb, int cx, int cy, int r, int k, uint32_t seed) {
    for (int i = 0; i < 6; ++i) {
        const int a = static_cast<int>(seed % 43) + i * 43;
        const Dot d = around(cx, cy, a, (r + k) * 256 + static_cast<int>((seed >> (i + 3)) & 3) * k * 40);
        const int y = d.y + k * k / 24;
        if (k > 8 && ((k + i) & 1) != 0) continue;  // they flicker out
        const int size = k < 4 ? 2 : 1;
        fb.fill_rect(d.x, y, size, size, (i & 1) != 0 ? kBubbleRim : kBubbleLight);
    }
}

}  // namespace

void draw_bubble(Framebuffer& fb, int cx, int cy, uint32_t frame) {
    const int t = static_cast<int>(frame & 0xFFFF);
    for (int a = 0; a < 256; ++a) {
        const int r = skin(a, t);
        const uint8_t rim = a >= 43 && a < 142 ? kBubbleRim : kBubbleLight;
        put(fb, around(cx, cy, a, r), rim);
        put(fb, around(cx, cy, a, r - 192), rim);
        for (int in = 512; in <= 768; in += 256) {  // a thinner film inside, one pixel in two
            const Dot d = around(cx, cy, a, r - in);
            if (((d.x - cx + d.y - cy) & 1) == 0) put(fb, d, kBubbleLight);
        }
    }
    // the shine, high on the left, carried by the skin
    const int sway = sine(3 * t) * 6 / 1024;
    for (int a = 80 + sway; a <= 110 + sway; ++a) {
        put(fb, around(cx, cy, a, skin(a, t) - 5 * 256), kBubbleRim);
        put(fb, around(cx, cy, a, skin(a, t) - 6 * 256), kBubbleRim);
    }
    const Dot glint = around(cx, cy, 122 + sway, skin(122 + sway, t) - 5 * 256);
    fb.fill_rect(glint.x, glint.y, 2, 2, kBubbleRim);

    // the little ones: each grows, drifts up, pops, and after a while another forms elsewhere
    for (int slot = 0; slot < 5; ++slot) {
        const int period = 52 + slot * 7, since = t + slot * 23, age = since % period;
        const uint32_t seed = scatter(static_cast<uint32_t>(since / period * 8 + slot));
        const int a = static_cast<int>(seed & 255), away = (27 + static_cast<int>((seed >> 8) % 6)) * 256;
        const int biggest = 2 + static_cast<int>((seed >> 16) % 3), alive = period - 18;
        const Dot d = around(cx, cy, a, away);
        const int sideways = sine(age * 9 + slot * 50) / 700;
        if (age < alive) {
            const int r = 1 + age / 5;
            small_bubble(fb, d.x + sideways, d.y - age / 5, r < biggest ? r : biggest);
        } else if (age < alive + 10) {
            specks(fb, d.x, d.y - alive / 5, biggest, age - alive + 1, seed);
        }
    }
}

void draw_bubble_burst(Framebuffer& fb, int cx, int cy, int age) {
    if (age < 5)  // the skin tears into pieces that open out
        for (int a = 0; a < 256; ++a)
            if ((a + 8) % 32 < 24 - age * 4) {
                const int r = skin(a, age) + age * 2 * 256;
                put(fb, around(cx, cy, a, r), kBubbleRim);
                put(fb, around(cx, cy, a, r - 192), kBubbleLight);
            }
    for (int i = 0; i < 11; ++i) {
        const uint32_t seed = scatter(static_cast<uint32_t>(i + 1));
        const int a = i * 256 / 11 + static_cast<int>(seed % 14);
        const int pops = 14 + i * 5 % 13;  // each at its own time
        const int flown = age < pops ? age : pops;
        const int reach = 14 + static_cast<int>((seed >> 8) % 16);
        // fast at first, then slowing, and floating up
        const int away = (14 + reach * flown * (2 * pops - flown) / (pops * pops)) * 256;
        const Dot d = around(cx, cy, a, away);
        const int y = d.y - flown / 4, r = 2 + static_cast<int>((seed >> 16) % 3);
        if (age < pops)
            small_bubble(fb, d.x, y, r);
        else if (age < pops + 14)
            specks(fb, d.x, y, r, age - pops + 1, seed);
    }
}

}  // namespace ws

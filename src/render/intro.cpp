#include "render/intro.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <utility>
#include <vector>

#include "render/level_view.hpp"

namespace ws {

namespace {

// Where an element is at frame `frame` of its scene, in whole pixels rounded down; what is far off the screen stays
// off it.
void place(const IntroElement& e, unsigned frame, int& x, int& y) {
    const int64_t n = frame - e.first;
    const auto pixel = [](int64_t v) { return static_cast<int>(std::clamp<int64_t>(v >> 16, -1024, 1024)); };
    x = pixel(e.x + e.vx * n);
    y = pixel(e.y + e.vy * n + e.gravity * (n * (n - 1) / 2));
}

// The game's name, which comes sliding in from the left at the end: its size whole, and its top line. On the way in
// only its right part is there, so it is placed by its right edge.
constexpr int kNameWidth = 218, kNameHeight = 47, kNameTop = 150;
constexpr int kNameSpeed = 8;  // columns a frame, on the way in

uint8_t brightest(const IntroScene& scene) {
    size_t best = 1;
    const auto light = [&](size_t i) { return scene.palette[i].r + scene.palette[i].g + scene.palette[i].b; };
    for (size_t i = 2; i < scene.palette.size(); ++i)
        if (light(i) > light(best)) best = i;
    return static_cast<uint8_t>(best);
}

// The name in its scene, whole, the first time: null in any other scene.
const IntroElement* whole_name(const Intro& intro, const IntroScene& scene) {
    const IntroElement* first = nullptr;
    for (const IntroElement& e : scene.elements) {
        const Frame& picture = intro.pictures[e.picture];
        if (picture.width == kNameWidth && picture.height == kNameHeight && (first == nullptr || e.first < first->first))
            first = &e;
    }
    return first;
}

// The little "TM", which goes in ahead of the name.
bool is_mark(const IntroElement& e, const Frame& picture) { return picture.width == 16 && picture.height == 8 && e.vx > 0; }

// In the wider picture the name, and the mark ahead of it, come from beyond its left side and not from the screen's: they
// are left out of the screen (`apart`) and drawn over the whole width by draw_name.
void draw_elements(Framebuffer& fb, const Intro& intro, const IntroCursor& at, int left, bool apart = false) {
    for (const IntroElement& e : intro.scenes[at.scene].elements) {
        if (at.frame < e.first || at.frame >= e.end) continue;
        int x = 0, y = 0;
        place(e, at.frame, x, y);
        const Frame& picture = intro.pictures[e.picture];
        if (apart) {
            // the pieces of the name as it shows at the screen's side: narrower than it, along its lines
            const int top = y + picture.top;
            const IntroElement* whole = whole_name(intro, intro.scenes[at.scene]);
            const bool piece = whole != nullptr && at.frame < whole->first && x == 0 && picture.left == 0 &&
                               picture.width < kNameWidth && top >= kNameTop && top <= kNameTop + 2;
            if (piece || (whole != nullptr && is_mark(e, picture))) continue;
        }
        draw_sprite(fb, picture, left + x, y, false, 0);
    }
}

// The name and its mark over the wider picture, the screen `margin` columns in; `letters` signs it as the wider one.
void draw_name(Framebuffer& fb, const Intro& intro, const IntroCursor& at, int margin, const Intro& letters) {
    const IntroScene& scene = intro.scenes[at.scene];
    const IntroElement* whole = whole_name(intro, scene);
    if (whole == nullptr) return;
    const Frame& name = intro.pictures[whole->picture];
    int x = 0, y = 0;
    place(*whole, whole->first, x, y);
    // the column after its last, on the screen
    int right = x + name.left + name.width - kNameSpeed * (static_cast<int>(whole->first) - static_cast<int>(at.frame));
    bool there = at.frame < whole->first && right > -margin;
    if (there) draw_sprite(fb, name, margin + right - name.width - name.left, y, false, 0);
    for (const IntroElement& e : scene.elements) {
        const Frame& picture = intro.pictures[e.picture];
        if (at.frame >= whole->first && at.frame >= e.first && at.frame < e.end && picture.width == kNameWidth &&
            picture.height == kNameHeight) {
            place(e, at.frame, x, y);
            right = x + picture.left + picture.width;
            there = true;
        }
        if (!is_mark(e, picture) || at.frame >= e.end) continue;
        // before its time it is where its own speed would have had it
        const int early = std::max(0, static_cast<int>(e.first) - static_cast<int>(at.frame));
        place(e, at.frame + early, x, y);
        draw_sprite(fb, picture, margin + x - early * (e.vx >> 16), y, false, 0);
    }
    if (there) draw_wide_tag(fb, letters, margin + right - kNameWidth, brightest(scene));
}

// The castle's sky: one plain dark blue behind clouds and stars. Returns that blue's colour number, or 0 when the
// screen is not mostly such a sky.
uint8_t sky_blue(const IntroScene& scene, const Framebuffer& scenery) {
    std::array<int, 256> count{};
    for (const uint8_t pixel : scenery.pixels()) ++count[pixel];
    const auto most = static_cast<size_t>(std::max_element(count.begin() + 1, count.end()) - count.begin());
    const LevelColour& c = scene.palette[most % scene.palette.size()];
    const bool blue = c.r == 0 && c.g == 0 && c.b != 0;
    return blue && count[most] * 5 > static_cast<int>(scenery.pixels().size()) ? static_cast<uint8_t>(most) : 0;
}

// One side of that sky: the blue, a few stars, and what the edge cuts of the clouds, finished off with its mirror image.
void draw_sky_side(Framebuffer& fb, const IntroScene& scene, const Framebuffer& scenery, uint8_t blue, int side,
                   int margin) {
    const int height = fb.height();
    const auto pixel = [&](int in, int y) {  // `in` columns inwards from this edge
        return scenery.pixels()[static_cast<size_t>(y * kDefaultWidth + (side == 0 ? in : kDefaultWidth - 1 - in))];
    };
    const auto colour = [&](uint8_t p) { return scene.palette[p % scene.palette.size()]; };
    const auto cloud = [&](uint8_t p) {  // the clouds are the blues; the castle and the stars are not
        const LevelColour c = colour(p);
        return p != 0 && p != blue && c.b > c.r && c.b > c.g;
    };
    // The picture's own stars are dots of two dim blues, the darker ones the commoner: those of its cloud colours.
    uint8_t dim = 0, faint = 0;
    for (const uint8_t p : scenery.pixels()) {
        const LevelColour c = colour(p);
        if (p != 0 && c.r == 0 && c.g > 0x10 && c.g < 0x30 && c.b > c.g) faint = p;
        if (p != 0 && c.r > 0x10 && c.r < 0x30 && c.g > c.r && c.b > c.g) dim = p;
    }
    const auto put = [&](int out, int y, uint8_t p) {  // `out` pixels beyond the edge, from 1
        fb.set_pixel(side == 0 ? margin - out : margin + kDefaultWidth - 1 + out, y, p);
    };
    for (int y = 0; y < height; ++y)
        for (int out = 1; out <= margin; ++out) {
            // scattered, but in the same places every time
            uint32_t h = static_cast<uint32_t>(y * 331 + out * 7919 + side * 104729);
            h = (h ^ (h >> 7)) * 2654435761u;
            const uint8_t star = (h >> 8) % 3 == 0 ? dim : faint;
            put(out, y, star != 0 && (h >> 12) % 700 == 0 ? star : blue);
        }
    // Every piece of cloud the edge cuts, followed inwards over the small gaps of its dithering.
    std::vector<bool> taken(static_cast<size_t>(margin * height));
    std::vector<std::pair<int, int>> open;
    const auto take = [&](int in, int y) {
        if (in < 0 || in >= margin || y < 0 || y >= height) return;
        const size_t at = static_cast<size_t>(y * margin + in);
        if (taken[at] || !cloud(pixel(in, y))) return;
        taken[at] = true;
        open.emplace_back(in, y);
    };
    const auto sky = std::count(scenery.pixels().begin(), scenery.pixels().end(), blue);
    if (sky * 2 < static_cast<long>(scenery.pixels().size())) return;  // still forming: no clouds to finish yet
    for (int y = 0; y < height; ++y) take(0, y);
    while (!open.empty()) {
        const auto [in, y] = open.back();
        open.pop_back();
        put(in + 1, y, pixel(in, y));
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -2; dx <= 2; ++dx) take(in + dx, y + dy);
    }
}

// The sides of a picture wider than the original's screens, `margin` pixels each. Only the scenery (the pictures as
// wide as the screen) runs on into them: figures and blocks on top of it stay where they are.
// How far the screen is thrown by a shake, at most.
constexpr int kJolt = 8;

// Where the full-screen picture stands off its place, in a shake.
struct Jolt {
    int x = 0, y = 0;
};

// The sides of the wider picture, `margin` wide each, and between them the longest-standing full-screen picture: all of
// it as at rest. Returns how far a shake has thrown the screen.
Jolt draw_intro_sides(Framebuffer& fb, const Intro& intro, const IntroCursor& at, int margin) {
    Jolt jolt;
    const IntroScene& scene = intro.scenes[at.scene];
    Framebuffer scenery(kDefaultWidth, fb.height()), back(kDefaultWidth, fb.height());
    const Frame* crate = nullptr;
    int crate_y = 0;
    int standing = 0;  // how long the picture kept in `back` stays
    int shown = 0;     // how many full-screen pictures lie one over the other
    for (const IntroElement& e : scene.elements) {
        if (at.frame < e.first || at.frame >= e.end) continue;
        const Frame& picture = intro.pictures[e.picture];
        int x = 0, y = 0;
        place(e, at.frame, x, y);
        if (picture.width >= kDefaultWidth) {
            const bool whole = picture.width == kDefaultWidth && picture.left == 0 && picture.top == 0;
            if (whole && std::abs(x) <= kJolt && std::abs(y) <= kJolt) {
                jolt = Jolt{x, y};
                x = y = 0;
            }
            ++shown;
            draw_sprite(scenery, picture, x, y, false, 0);
            if (e.end - e.first > standing) {
                standing = e.end - e.first;
                back.clear(0);
                draw_sprite(back, picture, x, y, false, 0);
            }
        } else if (picture.width == 48 && picture.height == 48 && x + picture.left == 0 &&
                   y + picture.top + picture.height == fb.height()) {
            crate = &picture;  // the one in the bottom left corner of the alley
            crate_y = y;
        }
    }
    const auto from = [](const Framebuffer& f, int x, int y) {
        return f.pixels()[static_cast<size_t>(y * kDefaultWidth + x)];
    };
    // The room of yellow lines on black: a side of it is known by the top of its edge column, which is mostly black
    // with lines reaching it.
    const auto room = [&](const Framebuffer& f, int edge) {
        constexpr int kTop = 100;  // below this the blocks stand on the left
        int lit = 0;
        for (int y = 0; y < std::min(kTop, fb.height()); ++y) {
            const uint8_t pixel = from(f, edge, y);
            const LevelColour& c = scene.palette[pixel % scene.palette.size()];
            lit += pixel != 0 && (c.r | c.g | c.b) != 0 ? 1 : 0;
        }
        return lit >= 3 && lit * 2 < kTop;
    };
    bool grid[2] = {room(scenery, 0), room(scenery, kDefaultWidth - 1)};
    uint8_t blue = sky_blue(scene, scenery);

    // The sky comes over the room a piece at a time, the left first. The sides go from one to the other together, as much
    // as there is of the sky on the screen: `dissolved` sixteenths of their pixels are sky.
    Framebuffer sky(kDefaultWidth, fb.height());
    int dissolved = 0;
    if (shown > 1 && room(back, 0) && room(back, kDefaultWidth - 1)) {
        const IntroElement* last = nullptr;  // the sky as it will be
        for (const IntroElement& e : scene.elements)
            if (intro.pictures[e.picture].width >= kDefaultWidth && (last == nullptr || e.first > last->first)) last = &e;
        int x = 0, y = 0;
        place(*last, static_cast<int>(last->first), x, y);
        draw_sprite(sky, intro.pictures[last->picture], x, y, false, 0);
        if (const uint8_t to = sky_blue(scene, sky); to != 0) {
            const auto count = [&](const Framebuffer& f) { return std::count(f.pixels().begin(), f.pixels().end(), to); };
            dissolved = static_cast<int>(std::min<std::ptrdiff_t>(16, (16 * count(scenery) + count(sky) / 2) / count(sky)));
            grid[0] = grid[1] = true;
            blue = to;
        }
    }
    // The room's lines all lead to the middle of its picture at rest.
    constexpr int kCentreY = 112;
    // The next of its upright lines, further out than the last one in the picture: that one's three columns, this far
    // beyond the edge.
    constexpr int kLineFrom = 5, kLineOut = 18, kLineRow = 101;
    // It is a side of the rectangle whose top and bottom are this far from the middle row; they, and the outermost
    // ones, whose own sides are beyond any picture, run across the edge of the screen and on to meet them.
    constexpr int kLineHalfHeight = 98, kOuterRows = 80, kRun = 12;
    const auto brightness = [&](uint8_t p) {
        const LevelColour& c = scene.palette[p % scene.palette.size()];
        return p == 0 ? 0 : c.r + c.g + c.b;
    };
    const auto runs_across = [&](int edge, int y) {  // a row lit all along its end: one of those lines
        if (std::abs(y - kCentreY) < kOuterRows) return false;
        for (int k = 0; k < kRun; ++k)  // black may be a colour of the picture, not only the lack of one
            if (brightness(from(back, edge == 0 ? k : edge - k, y)) == 0) return false;
        return true;
    };

    // The lines that lead to the middle are drawn, not copied, so that they stay as thin as in the picture: each one
    // that reaches the edge goes on along the straight line from the middle, with its dark border above and below.
    const auto draw_to_middle = [&](int side) {
        constexpr int kMiddle2 = 223, kAcross2 = kDefaultWidth - 1;  // twice the middle row, and the middle column
        const int edge = side == 1 || grid[1] ? kDefaultWidth - 1 : 0;
        const auto yellow = [&](int y) { return brightness(from(back, edge, y)) > 300 && !runs_across(edge, y); };
        const auto put = [&](int x, int y, uint8_t p) {
            if (y >= 0 && y < fb.height() && brightness(p) > brightness(fb.pixels()[static_cast<size_t>(y * fb.width() + x)]))
                fb.set_pixel(x, y, p);
        };
        for (int y = 1; y + 1 < fb.height(); ++y) {
            if (!yellow(y)) continue;
            int last = y;
            while (last + 2 < fb.height() && yellow(last + 1)) ++last;
            const int rise = y + last - kMiddle2;  // twice the height from the middle
            const uint8_t core = from(back, edge, y), border = from(back, edge, y - 1);
            for (int i = 1; i <= margin; ++i) {
                const int out = std::abs(rise) * (kAcross2 + 2 * i) / kAcross2;
                const int at_y = rise < 0 ? (kMiddle2 - out) / 2 : (kMiddle2 + out + 1) / 2;
                const int x = side == 0 ? margin - i : margin + kDefaultWidth - 1 + i;
                put(x, at_y, core);
                put(x, at_y - 1, border);
                put(x, at_y + 1, border);
            }
            y = last;
        }
    };

    for (int side = 0; side < 2; ++side) {
        if (blue != 0 && !grid[side]) {
            draw_sky_side(fb, scene, scenery, blue, side, margin);
            continue;
        }
        for (int i = 1; i <= margin; ++i) {  // i pixels beyond the edge
            const int x = side == 0 ? margin - i : margin + kDefaultWidth - 1 + i;
            // The room is the same on both sides, and nothing stands before its right one: the lines are taken there.
            const bool right = side == 1 || grid[1];
            const int edge = !grid[side] ? (side == 0 ? 0 : kDefaultWidth - 1) : right ? kDefaultWidth - 1 : 0;
            for (int y = 0; y < fb.height(); ++y) {
                uint8_t pixel = 0;
                if (grid[side]) {
                    const int from_middle = std::abs(y - kCentreY);
                    const bool to_the_corner = std::abs(from_middle - kLineHalfHeight) <= 2;
                    if (runs_across(edge, y) && (!to_the_corner || i <= kLineOut)) {
                        const uint8_t line = from(back, edge, y);
                        if (brightness(line) > brightness(pixel)) pixel = line;
                    }
                    if (const int across = i - kLineOut;
                        across >= -1 && across <= 1 && std::abs(2 * y - 223) <= 195) {  // not past its corners
                        const int column = right ? kDefaultWidth - kLineFrom - 2 + across : kLineFrom + 1 - across;
                        const uint8_t line = from(back, column, kLineRow);
                        if (brightness(line) != 0 && (across == 0 || brightness(pixel) == 0)) pixel = line;
                    }
                } else {
                    pixel = from(scenery, edge, y);
                }
                fb.set_pixel(x, y, pixel);
            }
        }
        if (grid[side]) draw_to_middle(side);
    }
    if (dissolved != 0) {
        static constexpr int kOrder[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
        Framebuffer over(fb.width(), fb.height());
        for (int side = 0; side < 2; ++side) draw_sky_side(over, scene, sky, blue, side, margin);
        for (int y = 0; y < fb.height(); ++y)
            for (int x = 0; x < fb.width(); ++x)
                if ((x < margin || x >= margin + kDefaultWidth) && kOrder[y & 3][x & 3] < dissolved)
                    fb.set_pixel(x, y, over.pixels()[static_cast<size_t>(y * fb.width() + x)]);
    }
    for (int y = 0; y < fb.height(); ++y)
        for (int x = 0; x < kDefaultWidth; ++x) fb.set_pixel(margin + x, y, from(back, x, y));
    if (crate == nullptr) return jolt;
    for (int y = crate_y; y + crate->top + crate->height > 0; y -= crate->height) {
        draw_sprite(fb, *crate, margin - crate->width - crate->left, y, false, 0);
        draw_sprite(fb, *crate, margin + kDefaultWidth - crate->left, y, false, 0);
    }
    return jolt;
}

}  // namespace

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

std::vector<uint8_t> widen_room(const std::vector<uint8_t>& room, const std::array<LevelColour, 16>& colours, int width) {
    // the room as a scene of one picture, for the introduction's own sides
    Intro still;
    still.pictures.push_back(Frame{0, 0, kDefaultWidth, static_cast<int>(room.size()) / kDefaultWidth, room});
    IntroScene scene;
    scene.length = 1;
    std::copy(colours.begin(), colours.end(), scene.palette.begin());
    scene.elements.push_back(IntroElement{0, 0, 1, 0, 0, 0, 0, 0});
    still.scenes.push_back(scene);
    Framebuffer fb(width, still.pictures[0].height);
    draw_intro_sides(fb, still, IntroCursor{}, (width - kDefaultWidth) / 2);
    return fb.pixels();
}

void draw_wide_tag(Framebuffer& fb, const Intro& letters, int x, uint8_t colour) {
    constexpr int kY = 200;  // the line of "(c) 1992 SEGA"
    for (const char* c = "WIDESCREEN"; *c != 0; ++c, x += 8) {
        const auto tile = static_cast<size_t>(1 + *c - 'A');  // picture 0 is the selection screen, then the letters
        if (tile >= letters.pictures.size()) return;
        const Frame& f = letters.pictures[tile];
        for (int r = 0; r < f.height; ++r)
            for (int k = 0; k < f.width; ++k)
                if (f.pixels[static_cast<size_t>(r * f.width + k)] != 0) fb.set_pixel(x + f.left + k, kY + f.top + r, colour);
    }
}

void render_intro(Framebuffer& fb, const Intro& intro, const IntroCursor& at, const Intro* letters) {
    fb.clear(0);
    if (at.scene >= intro.scenes.size()) return;
    const int margin = std::max(0, (fb.width() - kDefaultWidth) / 2);
    if (margin > 0) {
        // The screen itself is drawn alone first, so that nothing of it spills into the sides.
        Framebuffer middle(kDefaultWidth, fb.height());
        draw_elements(middle, intro, at, 0, letters != nullptr);
        // The background is laid out at rest, a shake's throw wider than asked, then moved as the screen is: so what a
        // shake uncovers, at the sides or where the screen was, is more of the same background.
        const int wide = margin + kJolt;
        Framebuffer still(kDefaultWidth + 2 * wide, fb.height());
        const Jolt jolt = draw_intro_sides(still, intro, at, wide);
        for (int y = 0; y < fb.height(); ++y) {
            const int from_y = y - jolt.y;
            if (from_y < 0 || from_y >= fb.height()) continue;
            for (int x = 0; x < fb.width(); ++x) {
                const uint8_t behind = still.pixels()[static_cast<size_t>(from_y * still.width() + x + kJolt - jolt.x)];
                const int in = x - margin;
                uint8_t pixel = 0;
                if (in >= 0 && in < kDefaultWidth)
                    pixel = middle.pixels()[static_cast<size_t>(y * kDefaultWidth + in)];
                // where the screen itself has nothing: its sides, and the strip a shake leaves empty
                const bool uncovered = in < 0 || in >= kDefaultWidth || (pixel == 0 && (in < jolt.x || in >= kDefaultWidth + jolt.x));
                fb.set_pixel(x, y, uncovered ? behind : pixel);
            }
        }
        if (letters != nullptr) draw_name(fb, intro, at, margin, *letters);
        return;
    }
    draw_elements(fb, intro, at, 0);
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

#include "render/title.hpp"

#include <algorithm>
#include <string_view>

#include "render/intro.hpp"
#include "render/level_view.hpp"

namespace ws {

namespace {

// The menu's box of the port: four entries where the original has three, and longer ones. It is put together from the
// original's picture, stretched, with its letters cut out of it; the few it does not have are drawn here in their style.
constexpr const char* kEntries[kTitleItems] = {"ONE PLAYER", "2P TURNS MODE", "2P CO-OP MODE", "OPTIONS"};
constexpr int kLetterHeight = 6, kLinePitch = 10, kLetterGap = 2, kSpace = 6;  // the space, besides the gap
constexpr int kBoxLeft = 24, kBoxTop = 32, kTextLeft = 20, kTextTop = 7, kTextRight = 10;
constexpr int kBoxHeight = 50;
constexpr int kSourceWidth = 104, kSourceHeight = 40;

// Where a letter lies in the original picture: its first column, its width and its line of text.
struct Cut {
    char letter;
    int x, width, line;
};
constexpr Cut kCuts[] = {{'S', 20, 7, 0}, {'T', 28, 7, 0}, {'A', 36, 7, 0}, {'R', 45, 6, 0}, {'E', 87, 6, 0},
                         {'N', 77, 8, 0}, {'W', 76, 9, 1}, {'O', 87, 7, 1}, {'P', 29, 6, 2}, {'I', 45, 1, 2}};
// The others, in the same strokes: rows of dots and '#', one after another.
struct Drawn {
    char letter;
    int width;
    std::string_view rows;
};
constexpr Drawn kDrawn[] = {
    {'L', 6, "#....." "#....." "#....." "#....." "#....." "######"},
    {'U', 7, "#.....#" "#.....#" "#.....#" "#.....#" "#.....#" ".#####."},
    {'Y', 7, "#.....#" "#.....#" ".#...#." "..###.." "...#..." "...#..."},
    {'C', 7, ".#####." "#.....#" "#......" "#......" "#.....#" ".#####."},
    {'-', 5, "....." "....." "#####" "....." "....." "....."},
    {'D', 7, "#####.." "#....#." "#.....#" "#.....#" "#....#." "#####.."},
    {'M', 9, "#.......#" "##.....##" "#.#...#.#" "#..#.#..#" "#...#...#" "#.......#"},
    {'2', 7, ".#####." "#.....#" "....##." "..##..." ".#....." "#######"},
};

int letter_width(char letter) {
    for (const Cut& cut : kCuts)
        if (cut.letter == letter) return cut.width;
    for (const Drawn& drawn : kDrawn)
        if (drawn.letter == letter) return drawn.width;
    return 0;
}

// How far writing `text` moves along.
int text_width(const char* text) {
    int width = 0;
    for (const char* c = text; *c != '\0'; ++c) width += *c == ' ' ? kSpace : letter_width(*c) + kLetterGap;
    return width - kLetterGap;
}

Frame menu_box(const Frame& original, bool coop) {
    const auto at = [&](int x, int y) { return original.pixels[static_cast<size_t>(y * original.width + x)]; };
    int longest = 0;
    for (const char* entry : kEntries) longest = std::max(longest, text_width(entry));
    const int width = kTextLeft + longest + kTextRight;
    Frame box;
    box.left = kBoxLeft;
    box.top = kBoxTop;
    box.width = width;
    box.height = kBoxHeight;
    box.pixels.resize(static_cast<size_t>(width) * kBoxHeight);
    const auto put = [&](int x, int y, uint8_t v) { box.pixels[static_cast<size_t>(y * width + x)] = v; };
    // The frame: its corners as they are, the middle repeated.
    for (int y = 0; y < kBoxHeight; ++y) {
        const int sy = y < 5 ? y : y >= kBoxHeight - 5 ? kSourceHeight - (kBoxHeight - y) : 5;
        for (int x = 0; x < width; ++x) {
            const int sx = x < 8 ? x : x >= width - 8 ? kSourceWidth - (width - x) : 8;
            put(x, y, at(sx, sy));
        }
    }
    const uint8_t ink = at(0, 0);
    for (int item = 0; item < kTitleItems; ++item) {
        // an entry that cannot be chosen is drawn every other pixel
        const bool dim = item == kItemCoop && !coop;
        const auto dot = [&](int px, int py) {
            if (!dim || (px + py) % 2 == 0) put(px, py, ink);
        };
        int x = kTextLeft;
        for (const char* c = kEntries[item]; *c != '\0'; ++c) {
            if (*c == ' ') {
                x += kSpace;
                continue;
            }
            const int y = kTextTop + item * kLinePitch;
            for (const Cut& from : kCuts)
                if (from.letter == *c)
                    for (int dy = 0; dy < kLetterHeight; ++dy)
                        for (int dx = 0; dx < from.width; ++dx)
                            if (at(from.x + dx, kTextTop + from.line * kLinePitch + dy) == ink) dot(x + dx, y + dy);
            for (const Drawn& drawn : kDrawn)
                if (drawn.letter == *c)
                    for (int dy = 0; dy < kLetterHeight; ++dy)
                        for (int dx = 0; dx < drawn.width; ++dx)
                            if (drawn.rows[static_cast<size_t>(dy * drawn.width + dx)] == '#') dot(x + dx, y + dy);
            x += letter_width(*c) + kLetterGap;
        }
    }
    return box;
}

}  // namespace

void render_title(Framebuffer& fb, const Title& title, unsigned frames, bool menu, int item, bool coop,
                  const Intro* letters) {
    constexpr unsigned kSparkleStart = 93;  // "KID" falls and rests first (0x1B5E4)
    if (fb.width() > kDefaultWidth) {
        // In a wider picture the screen stays in the middle, and its outermost columns of pixels run on to the edges.
        Framebuffer middle(kDefaultWidth, fb.height());
        render_title(middle, title, frames, menu, item, coop, letters);
        const int margin = (fb.width() - kDefaultWidth) / 2;
        for (int y = 0; y < fb.height(); ++y)
            for (int x = 0; x < fb.width(); ++x)
                fb.set_pixel(x, y, middle.pixels()[static_cast<size_t>(y * kDefaultWidth +
                                                                       std::clamp(x - margin, 0, kDefaultWidth - 1))]);
        return;
    }
    fb.clear(0);
    if (title.pictures.size() < static_cast<size_t>(kTitlePictures)) return;
    const auto put = [&](int picture, int y) {
        draw_sprite(fb, title.pictures[static_cast<size_t>(picture)], 0, y, false, 0);
    };
    put(kTitleBack, 0);
    put(kTitleLogo + static_cast<int>(frames / 4 % 4), 0);  // a picture every four frames (0x1B71A)
    put(kTitleName, 0);
    put(kTitleMark, 0);
    if (letters != nullptr && title.palette.size() > 1) {
        size_t best = 1;
        const auto light = [&](size_t i) { return title.palette[i].r + title.palette[i].g + title.palette[i].b; };
        for (size_t i = 2; i < title.palette.size(); ++i)
            if (light(i) > light(best)) best = i;
        draw_wide_tag(fb, *letters, 47, static_cast<uint8_t>(best));
    }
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
    const Frame& original = title.pictures[kTitleMenu];
    if (original.width != kSourceWidth || original.height != kSourceHeight) return;
    draw_sprite(fb, menu_box(original, coop), 0, 0, false, 0);
    // the cursor keeps its place beside the letters, one line a step (0x1BC20)
    draw_sprite(fb, title.pictures[kTitleCursor], kBoxLeft - original.left, kLinePitch * (item % kTitleItems), false, 0);
}

Palette title_palette(const Title& title) {
    Palette pal;
    for (size_t i = 0; i < title.palette.size(); ++i)
        pal.colors[i] = Rgb{title.palette[i].r, title.palette[i].g, title.palette[i].b};
    return pal;
}

}  // namespace ws

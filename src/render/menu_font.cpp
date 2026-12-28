#include "render/menu_font.hpp"

#include <cstring>

namespace ws {

namespace {

constexpr int kColumns = 5, kRows = 7, kAdvance = 2 * kColumns + 2;

// The master shapes, 5x7, row by row. They are drawn twice the size with the steps of the slants filled in.
struct Shape {
    char ch;
    const char* rows;
};
constexpr Shape kShapes[] = {
    {'A', ".###. #...# #...# ##### #...# #...# #...#"}, {'B', "####. #...# #...# ####. #...# #...# ####."},
    {'C', ".###. #...# #.... #.... #.... #...# .###."}, {'D', "####. #...# #...# #...# #...# #...# ####."},
    {'E', "##### #.... #.... ####. #.... #.... #####"}, {'F', "##### #.... #.... ####. #.... #.... #...."},
    {'G', ".###. #...# #.... #.### #...# #...# .####"}, {'H', "#...# #...# #...# ##### #...# #...# #...#"},
    {'I', ".###. ..#.. ..#.. ..#.. ..#.. ..#.. .###."}, {'J', "..### ...#. ...#. ...#. ...#. #..#. .##.."},
    {'K', "#...# #..#. #.#.. ##... #.#.. #..#. #...#"}, {'L', "#.... #.... #.... #.... #.... #.... #####"},
    {'M', "#...# ##.## #.#.# #.#.# #...# #...# #...#"}, {'N', "#...# #...# ##..# #.#.# #..## #...# #...#"},
    {'O', ".###. #...# #...# #...# #...# #...# .###."}, {'P', "####. #...# #...# ####. #.... #.... #...."},
    {'Q', ".###. #...# #...# #...# #.#.# #..#. .##.#"}, {'R', "####. #...# #...# ####. #.#.. #..#. #...#"},
    {'S', ".#### #.... #.... .###. ....# ....# ####."}, {'T', "##### ..#.. ..#.. ..#.. ..#.. ..#.. ..#.."},
    {'U', "#...# #...# #...# #...# #...# #...# .###."}, {'V', "#...# #...# #...# #...# #...# .#.#. ..#.."},
    {'W', "#...# #...# #...# #.#.# #.#.# #.#.# .#.#."}, {'X', "#...# #...# .#.#. ..#.. .#.#. #...# #...#"},
    {'Y', "#...# #...# .#.#. ..#.. ..#.. ..#.. ..#.."}, {'Z', "##### ....# ...#. ..#.. .#... #.... #####"},
    {'0', ".###. #...# #..## #.#.# ##..# #...# .###."}, {'1', "..#.. .##.. ..#.. ..#.. ..#.. ..#.. .###."},
    {'2', ".###. #...# ....# ...#. ..#.. .#... #####"}, {'3', "####. ....# ....# .###. ....# ....# ####."},
    {'4', "...#. ..##. .#.#. #..#. ##### ...#. ...#."}, {'5', "##### #.... ####. ....# ....# #...# .###."},
    {'6', "..##. .#... #.... ####. #...# #...# .###."}, {'7', "##### ....# ...#. ..#.. .#... .#... .#..."},
    {'8', ".###. #...# #...# .###. #...# #...# .###."}, {'9', ".###. #...# #...# .#### ....# ...#. .##.."},
    {'-', "..... ..... ..... .###. ..... ..... ....."}, {'.', "..... ..... ..... ..... ..... .##.. .##.."},
    {':', "..... .##.. .##.. ..... .##.. .##.. ....."}, {'!', "..#.. ..#.. ..#.. ..#.. ..#.. ..... ..#.."},
    {'+', "..... ..#.. ..#.. ##### ..#.. ..#.. ....."}, {'<', "...#. ..#.. .#... #.... .#... ..#.. ...#."},
    {'>', ".#... ..#.. ...#. ....# ...#. ..#.. .#..."}, {'/', "..... ....# ...#. ..#.. .#... #.... ....."},
    {'%', "##..# ##..# ...#. ..#.. .#... #..## #..##"},
    {'(', "...#. ..#.. .#... .#... .#... ..#.. ...#."}, {')', ".#... ..#.. ...#. ...#. ...#. ..#.. .#..."},
    {',', "..... ..... ..... ..... .##.. .##.. .#..."}, {'\'', "..#.. ..#.. ..... ..... ..... ..... ....."},
    {'_', "..... ..... ..... ..... ..... ..... #####"}, {'=', "..... ..... ##### ..... ##### ..... ....."},
    {'[', ".###. .#... .#... .#... .#... .#... .###."}, {']', ".###. ...#. ...#. ...#. ...#. ...#. .###."},
    {';', "..... .##.. .##.. ..... .##.. .##.. .#..."}, {'`', ".#... ..#.. ..... ..... ..... ..... ....."},
    {'\\', "..... #.... .#... ..#.. ...#. ....# ....."}, {'#', ".#.#. .#.#. ##### .#.#. ##### .#.#. .#.#."},
};

const char* shape_of(char ch) {
    for (const Shape& s : kShapes)
        if (s.ch == ch) return s.rows;
    return nullptr;
}

bool lit(const char* rows, int x, int y) {
    return x >= 0 && x < kColumns && y >= 0 && y < kRows && rows[y * (kColumns + 1) + x] == '#';
}

// The four pixels a master pixel becomes: a corner takes its two neighbours' value when they agree against the rest
// (the EPX rule), which turns staircases into slants.
void draw_shape(Framebuffer& fb, int x, int y, char ch, const char* rows, const MenuInk& ink, bool shadow) {
    const bool stem = std::strchr("BDPR", ch) != nullptr;  // its left side stays square, or D reads as O
    for (int r = 0; r < kRows; ++r)
        for (int c = 0; c < kColumns; ++c) {
            const bool p = lit(rows, c, r), up = lit(rows, c, r - 1), down = lit(rows, c, r + 1),
                       left = lit(rows, c - 1, r), right = lit(rows, c + 1, r);
            const bool corners[4] = {left == up && left != down && up != right ? up : p,
                                     up == right && up != left && right != down ? right : p,
                                     down == left && down != right && left != up ? left : p,
                                     right == down && right != up && down != left ? down : p};
            for (int i = 0; i < 4; ++i) {
                if (!corners[i] && !(stem && c == 0 && p)) continue;
                const int px = 2 * c + i % 2, py = 2 * r + i / 2;
                const uint8_t colour = shadow ? ink.shadow : py < 5 ? ink.top : py < 9 ? ink.middle : ink.foot;
                fb.fill_rect(x + px, y + py, 1, 1, colour);
            }
        }
}

}  // namespace

int menu_text_width(const char* text) {
    const int n = static_cast<int>(std::strlen(text));
    return n > 0 ? n * kAdvance - 2 : 0;
}

void draw_menu_text(Framebuffer& fb, int x, int y, const char* text, const MenuInk& ink) {
    for (; *text != 0; ++text, x += kAdvance) {
        const char* rows = shape_of(*text);
        if (rows == nullptr) continue;
        if (ink.shadow != 0) draw_shape(fb, x + 2, y + 2, *text, rows, ink, true);
        draw_shape(fb, x, y, *text, rows, ink, false);
    }
}

}  // namespace ws

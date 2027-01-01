#include "render/help.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

#include "render/intro.hpp"
#include "render/level_view.hpp"
#include "render/menu_font.hpp"
#include "render/select.hpp"

namespace ws {

namespace {

// Colours of menu_colour.
constexpr uint8_t kShade = 1, kPanelColour = 2, kEdge = 4, kEdgeDark = 5, kBright = 6, kText = 7, kDim = 8, kShadow = 9;
constexpr MenuInk kPlain{kBright, kText, kEdge, kShadow}, kHead{kBright, kEdge, kEdge, kShadow},
    kFaint{kText, kDim, kEdgeDark, kShadow};

// The helmets' names are from common knowledge of the game (docs/public/RESEARCH.md: not read from the ROM); what each
// does is what the engine does.
struct Page {
    const char* name;
    std::array<const char*, 5> moves;  // lines; nullptr ends them
    const char* gems;                  // with 20 diamonds
    const char* more;                  // with 50
};
// A description to a line, each no longer than the box holds beside its dot (39 letters).
constexpr Page kPages[10] = {
    {"NO HELMET",
     {"JUMP ON CREATURES TO BEAT THEM", "HOLD RUN TO GO FASTER", "DOWN: CROUCH AND CRAWL", "JUMP AT A LEDGE: HAUL YOURSELF UP", nullptr},
     "GEMS CIRCLE AROUND YOU", "A CHAIN OF GEMS"},
    {"SKYCUTTER",
     {"RIDES A BOARD THAT NEVER STOPS", "LEFT AND RIGHT TURN IT ROUND", "POWER IN THE AIR: RIDE THE CEILING", nullptr},
     "SHIELD: NOTHING HURTS YOU", "A CHAIN OF GEMS"},
    {"CYCLONE",
     {"POWER IN THE AIR: SPIN", "TAP POWER AGAIN AND AGAIN TO FLY", nullptr},
     "GEMS RAIN DOWN", "SEEKING GEM RAIN"},
    {"RED STEALTH",
     {"JUMPS HIGHER", "POWER ON THE GROUND: A SWORD STROKE", "HOLD POWER FALLING: BREAK BLOCKS BELOW", nullptr},
     "CREATURES SLOW DOWN", "A CHAIN OF GEMS"},
    {"EYECLOPS",
     {"POWER: FREE BEAM SHOWS HIDDEN BLOCKS", "HOLD RUN, PRESS START: A HURTING RAY", "THE RAY COSTS 2 DIAMONDS", nullptr},
     nullptr, nullptr},
    {"JUGGERNAUT",
     {"A LOW TANK THAT DOES NOT CRAWL", "POWER: FIRE BOUNCING SKULLS", "DOWN: DUCK", nullptr},
     "GEMS BOUNCE ABOUT", nullptr},
    {"IRON KNIGHT",
     {"TAKES TWO MORE HITS THAN THE OTHERS", "POWER STILL BESIDE A WALL: CLIMB IT", "TAP POWER TO CLIMB HIGHER", "A LONG FALL BREAKS THE BLOCK BELOW", nullptr},
     "GEMS CIRCLE AROUND YOU", "ONE MORE HIT POINT"},
    {"BERZERKER",
     {"KEEP GOING FORWARD AND YOU CHARGE", "THE HORNS BREAK BLOCKS AND HURT", " MOST CREATURES", nullptr},
     "SHIELD: NOTHING HURTS YOU", "GEM ROWS SWEEP THE SCREEN"},
    {"MANIAXE",
     {"POWER: THROW AN AXE", nullptr},
     "GEMS CIRCLE AROUND YOU", "AN EXTRA LIFE"},
    {"MICROMAX",
     {"TINY: FITS THROUGH LOW GAPS", "FLOATS AT THE TOP OF A JUMP", "AT A WALL IN THE AIR, JUMP KICKS OFF", nullptr},
     "A SHORT CHAIN OF GEMS", "A WIDE CHAIN OF GEMS"},
};

// The box of the words, on the finer picture (856x600 over the game's 320x224).
constexpr int kLeft = 308, kTop = 66, kWide = 532, kTall = 474, kIn = 20, kLine = 30, kIndent = 20;
// The table of the controls, at the left of it under the player: a column for the controller and one for the keyboard.
constexpr int kTableWide = 280, kTableTop = 318, kPadColumn = 134, kKeyColumn = 231, kRow = 37;
constexpr IconInk kIcons{8, kBright, kEdgeDark, kShadow, 14};

void panel(Framebuffer& fb, int x, int y, int w, int h, uint8_t fill) {
    fb.fill_rect(x, y, w, h, kEdge);
    fb.fill_rect(x + 3, y + 3, w - 6, h - 6, fill);
}

void centred(Framebuffer& fb, int middle, int y, const char* text, const MenuInk& ink) {
    draw_menu_text(fb, middle - menu_text_width(text) / 2, y, text, ink);
}

// A big triangle of the room's picture, 15 x 21 with its outline, pointing to the side `way`; its point is at `x`.
void arrow(Framebuffer& fb, int x, int way) {
    constexpr int kAcross = 13, kHalf = 10, kTop = 2;
    for (int i = -1; i <= kAcross; ++i) {  // i columns from the point
        const int half = std::clamp(i, 0, kAcross - 1) * kHalf / (kAcross - 1);
        for (int dy = -half - 1; dy <= half + 1; ++dy) {
            const bool edge = i < 0 || i >= kAcross || dy < -half || dy > half;
            fb.set_pixel(x - way * i, kTop + kHalf + 1 + dy, edge ? kArrowEdge : kArrowFill);
        }
    }
}

// An entry of a list, behind its dot; a line starting with a space goes on from the one above and has none.
void entry(Framebuffer& fb, int x, int y, const char* text) {
    if (*text == ' ')
        ++text;
    else
        fb.fill_rect(x + 2, y + 4, 6, 6, kEdge);
    draw_menu_text(fb, x + kIndent, y, text, kPlain);
}

// A name in a column of the table: one too wide for it goes on two lines, broken at a space.
void named(Framebuffer& fb, int middle, int y, const std::string& text, int wide) {
    const size_t space = text.rfind(' ');
    if (text.empty()) {
        centred(fb, middle, y, "-", kFaint);
    } else if (menu_text_width(text.c_str()) > wide && space != std::string::npos) {
        centred(fb, middle, y - 8, text.substr(0, space).c_str(), kPlain);
        centred(fb, middle, y + 8, text.substr(space + 1).c_str(), kPlain);
    } else {
        centred(fb, middle, y, text.c_str(), kPlain);
    }
}

}  // namespace

std::vector<uint8_t> help_pages(uint16_t found) {
    std::vector<uint8_t> pages{0};
    for (uint8_t h = 1; h < 10; ++h)
        if ((found >> h & 1) != 0) pages.push_back(h);
    return pages;
}

void render_help_room(Framebuffer& fb, const Title& options, const Intro* sides, int page, int pages) {
    fb.clear(0);
    // near the edges of the whole picture, where there is a page further on
    const auto arrows = [&] {
        if (page > 0) arrow(fb, 5, -1);
        if (page + 1 < pages) arrow(fb, fb.width() - 6, 1);
    };
    if (options.pictures.empty()) {
        arrows();
        return;
    }
    // the room as a scene of one picture, so that it is widened as the ending's is
    Intro room;
    room.pictures.push_back(options.pictures[0]);
    room.scenes.emplace_back();
    room.scenes[0].length = 2;
    room.scenes[0].palette = options.palette;
    room.scenes[0].elements.push_back(IntroElement{0, 0, 2, 0, 0, 0, 0, 0});
    render_intro(fb, room, IntroCursor{}, sides);
    arrows();
}

Framebuffer help_figure(const SpriteSet& sprites) {
    if (sprites.frames.empty() || sprites.actions.empty() || sprites.actions[0].empty()) return Framebuffer(0, 0);
    Framebuffer whole(128, 128);
    draw_sprite(whole, sprites.frames[static_cast<size_t>(sprites.actions[0][0])], 64, 96, false, kSpriteBase);
    int left = whole.width(), top = whole.height(), right = 0, bottom = 0;
    const auto at = [&](int x, int y) { return whole.pixels()[static_cast<size_t>(y * whole.width() + x)]; };
    for (int y = 0; y < whole.height(); ++y)
        for (int x = 0; x < whole.width(); ++x)
            if (at(x, y) != 0) {
                left = std::min(left, x);
                top = std::min(top, y);
                right = std::max(right, x + 1);
                bottom = std::max(bottom, y + 1);
            }
    if (right <= left) return Framebuffer(0, 0);
    Framebuffer out(right - left, bottom - top);
    for (int y = top; y < bottom; ++y)
        for (int x = left; x < right; ++x) out.set_pixel(x - left, y - top, at(x, y));
    return out;
}

void render_help_text(Framebuffer& fb, uint8_t helmet, int page, int pages, const HelpKeys& keys) {
    const Page& p = kPages[helmet % 10];
    fb.clear(0);
    panel(fb, 84, 10, fb.width() - 168, 44, kPanelColour);  // room for the arrows beside it
    centred(fb, fb.width() / 2, 25, "HELMET HELP", kHead);

    panel(fb, 16, kTableTop, kTableWide, 222, kPanelColour);
    draw_pad(fb, kPadColumn, kTableTop + 13, kIcons);
    draw_keys(fb, kKeyColumn, kTableTop + 12, kIcons);
    fb.fill_rect(28, kTableTop + 40, kTableWide - 24, 2, kEdgeDark);
    int y = kTableTop + 53;
    const auto row = [&](const char* action, const HelpBound& bound) {
        draw_menu_text(fb, 28, y, action, kHead);
        named(fb, kPadColumn, y, bound.pad, 84);
        named(fb, kKeyColumn, y, bound.key, 104);
        y += kRow;
    };
    row("JUMP", keys.jump);
    row("RUN", keys.run);
    row("POWER", keys.power);
    row("START", keys.start);
    centred(fb, 16 + kTableWide / 2, kTableTop + 200, (std::to_string(page + 1) + " / " + std::to_string(pages)).c_str(),
            kFaint);

    panel(fb, kLeft, kTop, kWide, kTall, kPanelColour);
    const int x = kLeft + kIn;
    centred(fb, kLeft + kWide / 2, kTop + 18, p.name, kHead);
    fb.fill_rect(x, kTop + 42, kWide - 2 * kIn, 2, kEdgeDark);
    y = kTop + 60;
    for (const char* line : p.moves) {
        if (line == nullptr) break;
        entry(fb, x, y, line);
        y += kLine;
    }

    y = kTop + 228;
    draw_menu_text(fb, x, y, "DIAMOND POWER", kHead);
    fb.fill_rect(x, y + 22, kWide - 2 * kIn, 2, kEdgeDark);
    y += 40;
    if (helmet % 10 == 4) {
        entry(fb, x, y, "NONE BUT THE RAY ABOVE");
    } else {
        draw_menu_text(fb, x, y, "HOLD RUN AND PRESS START", kFaint);
        y += kLine + 4;
        if (helmet % 10 == 5) {
            entry(fb, x, y, (std::string("5 DIAMONDS: ") + p.gems).c_str());
        } else {
            entry(fb, x, y, (std::string("20 DIAMONDS: ") + p.gems).c_str());
            entry(fb, x, y + kLine, (std::string("50 DIAMONDS: ") + p.more).c_str());
        }
    }
    panel(fb, 16, 552, fb.width() - 32, 38, kPanelColour);
    centred(fb, fb.width() / 2, 564, "LEFT/RIGHT: PAGE   POWER: BACK", kPlain);
}

}  // namespace ws

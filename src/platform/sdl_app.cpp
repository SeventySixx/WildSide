#include "platform/sdl_app.hpp"

#include <cstddef>
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "data/cards.hpp"
#include "data/level.hpp"
#include "data/sprites.hpp"
#include "data/intro.hpp"
#include "data/demo.hpp"
#include "data/title.hpp"
#include "platform/folders.hpp"
#include "platform/rumble.hpp"
#include "platform/saves.hpp"
#include "platform/sound.hpp"
#include "retrofx/filters.hpp"
#include "rewindfx/history.hpp"
#include "sim/snapshot.hpp"
#include "render/card.hpp"
#include "render/select.hpp"
#include "render/tally.hpp"
#include "render/intro.hpp"
#include "render/options.hpp"
#include "render/over.hpp"
#include "render/title.hpp"
#include "sim/controls.hpp"
#include "render/framebuffer.hpp"
#include "render/help.hpp"
#include "render/level_view.hpp"
#include "render/menu.hpp"
#include "render/menu_font.hpp"
#include "render/placeholder.hpp"
#include "render/scene.hpp"
#include "sim/items.hpp"
#include "sim/level_sim.hpp"
#include "sim/replay.hpp"
#include "sim/world.hpp"

namespace ws {

namespace {

// Set by Alt+Enter: that press of Enter is not the game's start, however long it is held.
bool enter_taken = false;

// The menu's numbers for keys and buttons are SDL's.
static_assert(SDL_SCANCODE_UP == 82 && SDL_SCANCODE_DOWN == 81 && SDL_SCANCODE_LEFT == 80 && SDL_SCANCODE_RIGHT == 79);
static_assert(SDL_SCANCODE_X == 27 && SDL_SCANCODE_Z == 29 && SDL_SCANCODE_SPACE == 44 && SDL_SCANCODE_C == 6);
static_assert(SDL_SCANCODE_RETURN == 40 && SDL_SCANCODE_BACKSPACE == 42 && SDL_SCANCODE_F5 == 62 && SDL_SCANCODE_F9 == 66);
static_assert(SDL_GAMEPAD_BUTTON_SOUTH == 0 && SDL_GAMEPAD_BUTTON_EAST == 1 && SDL_GAMEPAD_BUTTON_WEST == 2 &&
              SDL_GAMEPAD_BUTTON_START == 6 && SDL_GAMEPAD_BUTTON_LEFT_SHOULDER == 9);
static_assert(SDL_GAMEPAD_BUTTON_DPAD_UP == 11 && SDL_GAMEPAD_BUTTON_DPAD_DOWN == 12 && SDL_GAMEPAD_BUTTON_DPAD_LEFT == 13 &&
              SDL_GAMEPAD_BUTTON_DPAD_RIGHT == 14);

bool key_down(int code) {
    int keys = 0;
    const bool* k = SDL_GetKeyboardState(&keys);
    return code >= 0 && code < keys && k[code];
}

bool button_down(SDL_Gamepad* pad, int code) {
    if (pad == nullptr || code == kUnbound) return false;
    if (code == kPadLeftTrigger) return SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 16000;
    if (code == kPadRightTrigger) return SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 16000;
    return SDL_GetGamepadButton(pad, static_cast<SDL_GamepadButton>(code));
}

// The game's buttons, in the order of the bindings from kBindUp to kBindStart.
constexpr uint16_t kBoundButtons[] = {kBtnUp,   kBtnDown,    kBtnLeft,  kBtnRight, kBtnAction,
                                      kBtnJump, kBtnJump,    kBtnSpecial, kBtnStart};

uint16_t read_keyboard(const Settings& s) {
    if (!key_down(SDL_SCANCODE_RETURN)) enter_taken = false;
    uint16_t h = 0;
    for (size_t i = 0; i <= kBindStart; ++i)
        if (key_down(s.keys[i]) && !(enter_taken && s.keys[i] == SDL_SCANCODE_RETURN)) h |= kBoundButtons[i];
    return h;
}

// What a --script may ask for besides the game's buttons; taken out before the game sees them.
constexpr uint16_t kScriptRewind = 0x100, kScriptSave = 0x200, kScriptLoad = 0x400, kScriptDrop = 0x800, kScriptSafe = 0x1000,
                   kScriptStrike = 0x2000;

// The left stick moves left and right whatever is bound.
uint16_t read_gamepad(SDL_Gamepad* pad, const Settings& s) {
    if (!pad) return 0;
    uint16_t h = 0;
    for (size_t i = 0; i <= kBindStart; ++i)
        if (button_down(pad, s.pads[i])) h |= kBoundButtons[i];
    const Sint16 ax = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
    const int dead = s.dead_zone * 32767 / 100;
    if (ax < -dead) h |= kBtnLeft;
    if (ax > dead) h |= kBtnRight;
    // Up and down want at least half the stick's travel, so that running with it a little askew does not crouch.
    const Sint16 ay = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
    const int tall = std::max(dead, 16384);
    if (ay < -tall) h |= kBtnUp;
    if (ay > tall) h |= kBtnDown;
    return h;
}


size_t rgba_size(const Framebuffer& fb) { return static_cast<size_t>(fb.width()) * static_cast<size_t>(fb.height()) * 4; }

bool write_ppm(const char* path, const Framebuffer& fb, const Palette& pal) {
    std::vector<uint8_t> rgba(static_cast<size_t>(fb.width()) * static_cast<size_t>(fb.height()) * 4);
    fb.to_rgba(pal, rgba.data());
    std::FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    std::fprintf(f, "P6\n%d %d\n255\n", fb.width(), fb.height());
    for (size_t i = 0; i < rgba.size(); i += 4) std::fwrite(&rgba[i], 1, 3, f);
    std::fclose(f);
    return true;
}

bool read_level(const std::string& path, Level& level) {
    size_t size = 0;
    void* bytes = SDL_LoadFile(path.c_str(), &size);
    if (!bytes) {
        std::fprintf(stderr, "Could not read %s: %s\n", path.c_str(), SDL_GetError());
        return false;
    }
    std::string error;
    const bool ok = load_level(static_cast<const uint8_t*>(bytes), size, level, error);
    SDL_free(bytes);
    if (!ok) std::fprintf(stderr, "Bad level %s: %s\n", path.c_str(), error.c_str());
    return ok;
}

// The directory part of a path, with its separator; empty for a bare file name.
std::string folder_of(const std::string& path) {
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
}

std::string level_file(const std::string& folder, int number) {
    char name[32];
    std::snprintf(name, sizeof name, "level_%02x.wsl", static_cast<unsigned>(number));
    return folder + name;
}

// The words for two players both down, drawn by lot, in gold over the level, which darkens behind them. Their letters
// fly in from the edges as those of a level's name do.
constexpr int kBothDownFrames = 360;

Palette both_down_palette() {
    Palette palette;
    palette.colors[0] = {0, 0, 0};
    palette.colors[1] = {255, 238, 136};
    palette.colors[2] = {255, 170, 34};
    palette.colors[3] = {204, 85, 0};
    palette.colors[4] = {102, 0, 0};
    return palette;
}

constexpr const char* kBothDownWords[] = {"SO MUCH FOR TEAMWORK",    "TWO KIDS, ZERO PLANS", "WELL, THAT WENT WELL",
                                          "SYNCHRONIZED FAILING",    "AT LEAST YOU AGREED",  "WHOSE IDEA WAS THAT",
                                          "IT WAS THE OTHER KID",    "BLAME THE CONTROLLER", "TOGETHER TO THE END",
                                          "NO ONE LEFT TO SAVE YOU", "THE WILD SIDE WINS",   "BOTH KIDS HAVE FALLEN",
                                          "SILENCE IN THE WILD",     "DOUBLE K.O.",          "TRY AGAIN, TOGETHER"};

// Every one of them comes up, in an order drawn by lot, before any comes again. The lot is the platform's own: nothing
// of the game depends on it.
struct WordsBag {
    std::array<uint8_t, std::size(kBothDownWords)> left{};
    size_t count = 0;
    size_t last = std::size(kBothDownWords);
    const char* draw() {
        if (count == 0)
            for (; count < left.size(); ++count) left[count] = static_cast<uint8_t>(count);
        size_t at = static_cast<size_t>(SDL_rand(static_cast<Sint32>(count)));
        if (left[at] == last) at = (at + 1) % count;  // not the same one twice running, over a refill
        last = left[at];
        left[at] = left[--count];
        return kBothDownWords[last];
    }
};

// The cards between levels sit next to the level files; without them one level follows the other at once.
Cards read_cards(const std::string& level_path) {
    Cards cards;
    const std::string path = folder_of(level_path) + "cards.wsc";
    size_t size = 0;
    void* bytes = SDL_LoadFile(path.c_str(), &size);
    if (!bytes) return cards;
    std::string error;
    if (!load_cards(static_cast<const uint8_t*>(bytes), size, cards, error))
        std::fprintf(stderr, "Ignoring %s: %s\n", path.c_str(), error.c_str());
    SDL_free(bytes);
    return cards;
}

// Without title.wsi the engine's own banner stands in for the title screen.
Title read_title(const std::string& level_path, const char* name) {
    Title title;
    size_t size = 0;
    void* bytes = SDL_LoadFile((folder_of(level_path) + name).c_str(), &size);
    if (bytes != nullptr) {
        std::string error;
        if (!load_title(static_cast<const uint8_t*>(bytes), size, title, error))
            std::fprintf(stderr, "Ignoring %s: %s\n", name, error.c_str());
        SDL_free(bytes);
    }
    return title;
}

// The scenes before the title (intro.wsi) and after the last level (ending.wsi). Without the first the title comes at
// once; without the second the ending is a plain banner.
Title read_pause(const std::string& level_path) {
    Title pictures;
    size_t size = 0;
    void* bytes = SDL_LoadFile((folder_of(level_path) + "pause.wsi").c_str(), &size);
    if (bytes != nullptr) {
        std::string error;
        if (!load_screen(static_cast<const uint8_t*>(bytes), size, "WSPA", kPausePictures, pictures, error))
            std::fprintf(stderr, "Ignoring pause.wsi: %s\n", error.c_str());
        SDL_free(bytes);
    }
    return pictures;
}

// The pause's box made a line longer for "HELMET HELP", in the box's own 8x8 letters: E, M, T and P are taken from the
// words of the two boxes (`box` is the one shown, `other` the other), H and L are drawn to match.
Frame with_help_line(const Frame& box, const Frame& other) {
    constexpr int kWidth = 128, kHeight = 40, kAdded = 16;
    if (box.width != kWidth || box.height != kHeight || other.width != kWidth || other.height != kHeight) return box;
    const bool restarts = [&] {  // which of the two says RESTART ROUND: its second line reaches further right
        const auto right = [](const Frame& f) {
            for (int x = kWidth - 8; x > 0; --x)
                for (int y = 24; y < 32; ++y)
                    if (f.pixels[static_cast<size_t>(y * kWidth + x)] == f.pixels[0]) return x;
            return 0;
        };
        return right(box) > right(other);
    }();
    const Frame& restart = restarts ? box : other;
    const Frame& give_up = restarts ? other : box;
    const uint8_t ink = box.pixels[0], paper = box.pixels[static_cast<size_t>(5 * kWidth + 5)];

    Frame out = box;
    out.height = kHeight + kAdded;
    out.pixels.assign(static_cast<size_t>(kWidth * (kHeight + kAdded)), 0);
    const auto row = [&](int to, int from) {
        std::copy_n(box.pixels.begin() + from * kWidth, kWidth, out.pixels.begin() + to * kWidth);
    };
    for (int y = 0; y < 32; ++y) row(y, y);
    for (int y = 32; y < 32 + kAdded; ++y) row(y, 5);  // empty inside
    for (int y = 32; y < kHeight; ++y) row(y + kAdded, y);

    static constexpr const char* kH[8] = {"###..#..", "###..#..", "###..#..", "######..", "###..#..", "###..#..", "###..#..", "###..#.."};
    static constexpr const char* kL[8] = {"###.....", "###.....", "###.....", "###.....", "###.....", "###.....", "######..", "######.."};
    const auto drawn = [&](int cell, const char* const (&glyph)[8]) {
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 8; ++x)
                out.pixels[static_cast<size_t>((40 + y) * kWidth + 16 + 8 * cell + x)] = glyph[y][x] == '#' ? ink : paper;
    };
    const auto taken = [&](int cell, const Frame& from, int x0, int y0) {
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 8; ++x)
                out.pixels[static_cast<size_t>((40 + y) * kWidth + 16 + 8 * cell + x)] =
                    from.pixels[static_cast<size_t>((y0 + y) * kWidth + x0 + x)];
    };
    drawn(0, kH);
    taken(1, restart, 24, 8);   // E of RESUME
    drawn(2, kL);
    taken(3, restart, 48, 8);   // M of RESUME
    taken(4, restart, 24, 8);
    taken(5, restart, 40, 24);  // T of RESTART
    drawn(7, kH);
    taken(8, restart, 24, 8);
    drawn(9, kL);
    taken(10, give_up, 64, 24);  // P of GIVE UP
    return out;
}

// The pause as the original shows it (0x6874): every colour at half its value, and the menu's box with the cursor on
// `item`, on the grid of the foreground's cells.
void draw_pause(std::vector<uint8_t>& rgba, int width, int height, const Title& menu, const World& world, int item) {
    for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
        // The original spares colour 15 of the first line, the white of the counters at the top.
        const bool counter = i / 4 / static_cast<size_t>(width) < 48 && rgba[i] == 255 && rgba[i + 1] == 255 && rgba[i + 2] == 255;
        for (size_t c = i; c < i + 3 && !counter; ++c)
            rgba[c] = static_cast<uint8_t>((rgba[c] * 7 + 127) / 255 / 2 * 255 / 7);
    }
    const auto put = [&](const Frame& f, int left, int top) {
        for (int y = 0; y < f.height; ++y)
            for (int x = 0; x < f.width; ++x) {
                const uint8_t v = f.pixels[static_cast<size_t>(y) * f.width + static_cast<size_t>(x)];
                if (v == 0 || left + x < 0 || left + x >= width || top + y < 0 || top + y >= height) continue;
                const size_t at = (static_cast<size_t>(top + y) * width + static_cast<size_t>(left + x)) * 4;
                const LevelColour& colour = menu.palette[v];
                rgba[at] = colour.r;
                rgba[at + 1] = colour.g;
                rgba[at + 2] = colour.b;
            }
    };
    const int left = (width - kViewWidthClassic) / 2 + 96 - ((world.camera_x.to_int() + 96) & 7);
    const int top = 64 - ((world.camera_y.to_int() + 64) & 7);
    const Frame& box = menu.pictures[last_life(world) ? kPauseGiveUp : kPauseRestart];
    put(with_help_line(box, menu.pictures[last_life(world) ? kPauseRestart : kPauseGiveUp]), left, top);
    put(menu.pictures[kPauseCursor], left + 8, top + 8 + 16 * item);
}

Intro read_scenes(const std::string& level_path, const char* name) {
    Intro intro;
    size_t size = 0;
    void* bytes = SDL_LoadFile((folder_of(level_path) + name).c_str(), &size);
    if (bytes != nullptr) {
        std::string error;
        if (!load_intro(static_cast<const uint8_t*>(bytes), size, intro, error))
            std::fprintf(stderr, "Ignoring %s: %s\n", name, error.c_str());
        SDL_free(bytes);
    }
    return intro;
}

// The options screen's pictures and the recorded demos; both are optional.
Title read_options(const std::string& level_path) {
    Title pictures;
    size_t size = 0;
    void* bytes = SDL_LoadFile((folder_of(level_path) + "options.wsi").c_str(), &size);
    if (bytes != nullptr) {
        std::string error;
        if (!load_screen(static_cast<const uint8_t*>(bytes), size, "WSOP", kOptionsPictures, pictures, error))
            std::fprintf(stderr, "Ignoring options.wsi: %s\n", error.c_str());
        SDL_free(bytes);
    }
    return pictures;
}

std::vector<Demo> read_demos(const std::string& level_path) {
    std::vector<Demo> demos;
    size_t size = 0;
    void* bytes = SDL_LoadFile((folder_of(level_path) + "demo.wsd").c_str(), &size);
    if (bytes != nullptr) {
        std::string error;
        if (!load_demos(static_cast<const uint8_t*>(bytes), size, demos, error))
            std::fprintf(stderr, "Ignoring demo.wsd: %s\n", error.c_str());
        SDL_free(bytes);
    }
    return demos;
}

// A recorded controller byte as the engine's buttons.
uint16_t demo_buttons(uint8_t byte) {
    constexpr uint16_t kBits[7] = {kBtnUp, kBtnDown, kBtnLeft, kBtnRight, kBtnJump, kBtnSpecial, kBtnAction};
    uint16_t held = 0;
    for (int i = 0; i < 7; ++i)
        if ((byte >> i & 1) != 0) held = static_cast<uint16_t>(held | kBits[i]);
    return held;
}

Tally read_tally(const std::string& level_path) {
    Tally tally;
    const std::string path = folder_of(level_path) + "tally.wst";
    size_t size = 0;
    void* bytes = SDL_LoadFile(path.c_str(), &size);
    if (!bytes) return tally;
    std::string error;
    if (!load_tally(static_cast<const uint8_t*>(bytes), size, tally, error))
        std::fprintf(stderr, "Ignoring %s: %s\n", path.c_str(), error.c_str());
    SDL_free(bytes);
    return tally;
}

// The number in a level file's name (level_XX.wsl), or -1.
// "right+jump 20; wait 5" as the buttons of each step.
std::vector<uint16_t> read_script(const std::string& script) {
    static constexpr struct { const char* name; uint16_t bit; } kNames[] = {
        {"up", kBtnUp},       {"down", kBtnDown},      {"left", kBtnLeft},    {"right", kBtnRight},
        {"jump", kBtnJump},   {"run", kBtnAction},     {"special", kBtnSpecial}, {"start", kBtnStart},
        {"rewind", kScriptRewind}, {"save", kScriptSave}, {"load", kScriptLoad}, {"drop", kScriptDrop}, {"safe", kScriptSafe},
        {"strike", kScriptStrike}};
    std::vector<uint16_t> steps;
    std::istringstream parts(script);
    std::string part;
    while (std::getline(parts, part, ';')) {
        std::istringstream words(part);
        std::string names, name;
        int count = 0;
        if (!(words >> names >> count) || count <= 0) continue;
        uint16_t held = 0;
        std::istringstream each(names);
        while (std::getline(each, name, '+'))
            for (const auto& n : kNames)
                if (name == n.name) held = static_cast<uint16_t>(held | n.bit);
        steps.insert(steps.end(), static_cast<size_t>(count), held);
    }
    return steps;
}

int level_number(const std::string& path) {
    const std::string name = path.substr(folder_of(path).size());
    unsigned number = 0;
    return std::sscanf(name.c_str(), "level_%x.wsl", &number) == 1 ? static_cast<int>(number) : -1;
}

// The colours of the secret way out of level 4, `age` frames into it. The original runs its palette blend far past its
// end (0x14C0): each of the console's 3-bit levels keeps moving towards a shade 0x888 below its own, and on past it,
// wrapping round, while what spills out of one channel runs into the next.
Palette warp_colours(const Palette& palette, int age) {
    const int x = 17 * std::clamp(age - 1, 0, 299);
    Palette out = palette;
    for (Rgb& c : out.colors) {
        const auto level = [](int v) { return ((v * 7 + 127) / 255) << 1; };
        const unsigned source = static_cast<unsigned>(level(c.r) | level(c.g) << 4 | level(c.b) << 8);
        const unsigned target = (source - 0x888u) & 0xEEEu;
        unsigned channel[3];
        for (int i = 0; i < 3; ++i) {
            const int a = static_cast<int>(source >> (4 * i) & 15u);
            const int d = (static_cast<int>(target >> (4 * i) & 15u) - a) >> 1;
            channel[i] = static_cast<unsigned>(a - (((-d * x + 64) >> 7) & 0xFF)) & 0xFFu;
        }
        const auto ror = [](unsigned v, int n) { return (v >> n | v << (16 - n)) & 0xFFFFu; };
        unsigned v = ror(channel[0], 4) | channel[1];
        v = ror(v, 4) | channel[2];
        v = ror(v, 8);
        const auto shade = [v](int shift) { return static_cast<uint8_t>((v >> shift & 7u) * 255u / 7u); };
        c = Rgb{shade(1), shade(5), shade(9)};
    }
    return out;
}

// `palette` part way (0..kFadeFrames) towards one colour.
constexpr int kFadeFrames = 16;
// Frames the screen stays of the fade's colour while the original loads what comes next (measured): a level, then a
// card. A level is already running for the last frames of that, still black, and then comes in over kFadeFrames.
constexpr int kLevelLoadFrames = 53;
constexpr int kLevelDarkFrames = 5;
constexpr int kCardLoadFrames = 20;
// From the title or the game over to a card (measured, 37 to 39): the picture left fades out, then black.
constexpr int kLeaveForCardFrames = 38;
Palette faded(const Palette& palette, Rgb to, int step) {
    Palette out = palette;
    for (Rgb& c : out.colors) {
        c.r = static_cast<uint8_t>(c.r + (to.r - c.r) * step / kFadeFrames);
        c.g = static_cast<uint8_t>(c.g + (to.g - c.g) * step / kFadeFrames);
        c.b = static_cast<uint8_t>(c.b + (to.b - c.b) * step / kFadeFrames);
    }
    return out;
}

// Over the picture already in `rgba`, `age` frames after the two went down; `fade` is how far gone it all is.
void draw_both_down(std::vector<uint8_t>& rgba, int width, int height, const char* words, int level, int age, int fade) {
    Framebuffer over(width, height);
    const int margin = (width - kViewWidthClassic) / 2;
    const int first = (kViewWidthClassic - menu_text_width(words)) / 2;
    const int advance = menu_text_width("AA") - menu_text_width("A");
    for (int i = 0; words[i] != 0; ++i) {
        const char letter[2] = {words[i], 0};
        const CardLetter at{0, static_cast<int16_t>(first + i * advance), static_cast<int16_t>(height / 2 - 7)};
        int x = 0, y = 0;
        card_letter_position(at, std::max(level, 0), i, age, x, y, margin);
        draw_menu_text(over, margin + x, y, letter, MenuInk{1, 2, 3, 4});
    }
    // the level goes down to half its light while the letters are on their way
    const int shade = 128 - 64 * std::min(age, kCardFlight) / kCardFlight;
    for (size_t p = 0; p + 3 < rgba.size(); p += 4)
        for (size_t c = 0; c < 3; ++c) rgba[p + c] = static_cast<uint8_t>(rgba[p + c] * shade / 128);
    const Palette gold = faded(both_down_palette(), Rgb{}, fade);
    for (size_t p = 0; p < over.pixels().size(); ++p) {
        const uint8_t index = over.pixels()[p];
        if (index == 0 || p * 4 + 2 >= rgba.size()) continue;
        const Rgb c = gold.colors[index];
        rgba[p * 4] = c.r;
        rgba[p * 4 + 1] = c.g;
        rgba[p * 4 + 2] = c.b;
    }
}

// A sprite file sitting next to the level file. They are optional.
bool read_sprites(const std::string& level_path, const std::string& name, SpriteSet& sprites, int actions) {
    const std::string path = folder_of(level_path) + name;
    size_t size = 0;
    void* bytes = SDL_LoadFile(path.c_str(), &size);
    if (!bytes) return false;
    std::string error;
    const bool ok = load_sprites(static_cast<const uint8_t*>(bytes), size, sprites, error, actions);
    SDL_free(bytes);
    if (!ok) std::fprintf(stderr, "Ignoring %s: %s\n", path.c_str(), error.c_str());
    return ok;
}

// A player's file; one converted by an earlier version has no slope animations and walks there as on the flat.
bool read_player(const std::string& level_path, const std::string& name, SpriteSet& sprites, int actions) {
    const std::string path = folder_of(level_path) + name;
    size_t size = 0;
    void* bytes = SDL_LoadFile(path.c_str(), &size);
    if (!bytes) return false;
    std::string error;
    const auto* data = static_cast<const uint8_t*>(bytes);
    const bool ok = load_sprites(data, size, sprites, error, actions) ||
                    load_sprites(data, size, sprites, error, actions - kSlopeActions);
    SDL_free(bytes);
    if (!ok) std::fprintf(stderr, "Ignoring %s: %s\n", path.c_str(), error.c_str());
    return ok;
}

// The graphics of the level's enemy kinds; `sets` owns them.
EnemyArt read_enemy_art(const std::string& level_path, const Level& level, std::vector<SpriteSet>& sets) {
    sets.assign(level.enemy_kinds.size(), SpriteSet{});
    EnemyArt art(level.enemy_kinds.size(), nullptr);
    for (size_t i = 0; i < sets.size(); ++i) {
        char name[32];
        std::snprintf(name, sizeof name, "enemy_%02x_%x.wss", static_cast<unsigned>(level.enemy_kinds[i].kind),
                      static_cast<unsigned>(level.enemy_kinds[i].variant));
        if (read_sprites(level_path, name, sets[i], kEnemyActions)) art[i] = &sets[i];
    }
    return art;
}

// The F1 menu's buttons on a controller.
bool menu_button(Uint8 button, MenuKey& key) {
    switch (button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: key = MenuKey::kUp; return true;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: key = MenuKey::kDown; return true;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: key = MenuKey::kLeft; return true;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: key = MenuKey::kRight; return true;
        case SDL_GAMEPAD_BUTTON_SOUTH: key = MenuKey::kAccept; return true;
        case SDL_GAMEPAD_BUTTON_EAST: key = MenuKey::kBack; return true;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: key = MenuKey::kPreviousTab; return true;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: key = MenuKey::kNextTab; return true;
        case SDL_GAMEPAD_BUTTON_WEST: key = MenuKey::kMoveUp; return true;
        case SDL_GAMEPAD_BUTTON_NORTH: key = MenuKey::kMoveDown; return true;
        default: return false;
    }
}

bool menu_scancode(SDL_Scancode code, MenuKey& key) {
    switch (code) {
        case SDL_SCANCODE_UP: key = MenuKey::kUp; return true;
        case SDL_SCANCODE_DOWN: key = MenuKey::kDown; return true;
        case SDL_SCANCODE_LEFT: key = MenuKey::kLeft; return true;
        case SDL_SCANCODE_RIGHT: key = MenuKey::kRight; return true;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_SPACE:
        case SDL_SCANCODE_Z: key = MenuKey::kAccept; return true;
        case SDL_SCANCODE_ESCAPE:
        case SDL_SCANCODE_BACKSPACE: key = MenuKey::kBack; return true;
        case SDL_SCANCODE_Q:
        case SDL_SCANCODE_PAGEUP: key = MenuKey::kPreviousTab; return true;
        case SDL_SCANCODE_E:
        case SDL_SCANCODE_TAB:
        case SDL_SCANCODE_PAGEDOWN: key = MenuKey::kNextTab; return true;
        case SDL_SCANCODE_R: key = MenuKey::kMoveUp; return true;
        case SDL_SCANCODE_F: key = MenuKey::kMoveDown; return true;
        default: return false;
    }
}

// Kept back: they cancel, unbind or open the menu, or are part of Alt+Enter and of the pair that opens the menu.
bool reserved_key(SDL_Scancode code) {
    for (const SDL_Scancode taken :
         {SDL_SCANCODE_ESCAPE, SDL_SCANCODE_DELETE, SDL_SCANCODE_F1, SDL_SCANCODE_LALT, SDL_SCANCODE_RALT})
        if (code == taken) return true;
    return false;
}

bool reserved_button(Uint8 button) {
    return button == SDL_GAMEPAD_BUTTON_LEFT_STICK || button == SDL_GAMEPAD_BUTTON_RIGHT_STICK ||
           button == SDL_GAMEPAD_BUTTON_GUIDE;
}

std::string key_label(int code) {
    return code == kUnbound ? std::string() : std::string(SDL_GetScancodeName(static_cast<SDL_Scancode>(code)));
}

std::string button_label(int code) {
    switch (code) {
        case kUnbound: return "";
        case kPadLeftTrigger: return "L2";
        case kPadRightTrigger: return "R2";
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return "L1";
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return "R1";
        case SDL_GAMEPAD_BUTTON_SOUTH: return "A";
        case SDL_GAMEPAD_BUTTON_EAST: return "B";
        case SDL_GAMEPAD_BUTTON_WEST: return "X";
        case SDL_GAMEPAD_BUTTON_NORTH: return "Y";
        case SDL_GAMEPAD_BUTTON_START: return "START";
        case SDL_GAMEPAD_BUTTON_BACK: return "BACK";
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return "PAD UP";
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return "PAD DOWN";
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return "PAD LEFT";
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return "PAD RIGHT";
        default: {
            const char* name = SDL_GetGamepadStringForButton(static_cast<SDL_GamepadButton>(code));
            return name != nullptr ? name : "BUTTON " + std::to_string(code);
        }
    }
}

// Whether the key or the button bound to an action is down.
bool bound_down(const Settings& s, BindAction action, SDL_Gamepad* pad) {
    return key_down(s.keys[action]) || button_down(pad, s.pads[action]);
}

constexpr int kPictureWidth = 320, kPictureHeight = 224;  // of a saved game: the game's screen

// Earlier saves hold a picture of half that size: every pixel of it is doubled both ways.
std::vector<uint8_t> doubled(const std::vector<uint8_t>& small) {
    std::vector<uint8_t> full(static_cast<size_t>(kPictureWidth * kPictureHeight * 3));
    for (size_t i = 0; i < full.size(); ++i) {
        const size_t pixel = i / 3, x = pixel % kPictureWidth, y = pixel / kPictureWidth;
        full[i] = small[(y / 2 * (kPictureWidth / 2) + x / 2) * 3 + i % 3];
    }
    return full;
}

}  // namespace

// The story changes from one round to the next, as in the original: one of three sets of art for the hero's scene and
// the title, and one of four groups of figures for the third scene (docs/public/FORMAT.md, "Before the title").
constexpr unsigned kTitleSets = 3, kFigureGroups = 4;
constexpr size_t kFiguresScene = 6, kHeroScene = 10;

// The frame of the arrival from which a press opens the menu rather than only showing the title.
constexpr unsigned kIntroMenuFrame = 0xB9 + 14;  // as late as the title slides on the running game

int run_app(const AppOptions& given) {
    AppOptions opts = given;
    // Started with nothing to say what to play: the levels the installer converted, or else the installer, which also
    // comes up when they were converted by an older version (from it they can still be played as they are).
    if (opts.level_path.empty() && !opts.use_test_replay && opts.max_frames == 0) {
        const std::string level = install_folder() + "data/level_00.wsl", setup = program_path("wildside-setup");
        const bool there = SDL_GetPathInfo(level.c_str(), nullptr);
        if ((!there || !data_current(install_folder() + "data/")) && SDL_GetPathInfo(setup.c_str(), nullptr)) {
            const char* args[] = {setup.c_str(), nullptr};
            if (start_program(args)) return 0;
        }
        if (there) opts.level_path = level;
    }
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    Framebuffer fb;
    const SceneAssets assets = make_placeholder_assets();
    Level level;
    const bool playing_level = !opts.level_path.empty();
    if (playing_level && !read_level(opts.level_path, level)) {
        SDL_Quit();
        return 1;
    }
    if (playing_level && opts.at_x >= 0) {  // for checks: the level starts there
        level.start_x = static_cast<decltype(level.start_x)>(opts.at_x);
        level.start_y = static_cast<decltype(level.start_y)>(opts.at_y);
    }
    // Every helmet has its own sprites and power poses (index 0: the helmet-less player). A missing file falls back to
    // the helmet-less sprites; the set in use follows the helmet the player wears.
    std::array<SpriteSet, 10> player_sets;
    std::array<bool, 10> have_player{};
    const SpriteSet* sprites = nullptr;
    // the kid, the knight and the small one as the second of two playing together wears them
    SpriteSet partner_kid, partner_steel, partner_tiny;
    int shown_helmet = -1;
    const auto choose_sprites = [&](int helmet) {
        shown_helmet = helmet;
        sprites = have_player[static_cast<size_t>(helmet)] ? &player_sets[static_cast<size_t>(helmet)]
                  : have_player[0]                         ? &player_sets[0]
                                                           : nullptr;
    };
    if (playing_level) {
        have_player[0] = read_player(opts.level_path, "player.wss", player_sets[0], kPlayerActions);
        if (have_player[0]) partner_kid = partner_outfit(player_sets[0]);
        for (int h = 1; h < 10; ++h) {
            char name[32];
            std::snprintf(name, sizeof name, "player_%d.wss", h);
            have_player[static_cast<size_t>(h)] =
                read_player(opts.level_path, name, player_sets[static_cast<size_t>(h)], kHelmetActions);
        }
        if (have_player[6]) partner_steel = partner_knight(player_sets[6]);
        if (have_player[9]) partner_tiny = partner_small(player_sets[9]);
    }
    std::vector<SpriteSet> enemy_sets;
    EnemyArt enemy_art;
    if (playing_level) enemy_art = read_enemy_art(opts.level_path, level, enemy_sets);
    std::array<SpriteSet, 3> item_sets;
    ItemArt item_art{};
    if (playing_level) {
        static constexpr const char* kNames[3] = {"items.wss", "items_a.wss", "items_b.wss"};
        static constexpr int kActionsOf[3] = {29, 4, 5};
        for (size_t i = 0; i < 3; ++i)
            if (read_sprites(opts.level_path, kNames[i], item_sets[i], kActionsOf[i])) item_art[i] = &item_sets[i];
    }
    SpriteSet hud_set;
    const SpriteSet* hud = nullptr;  // without hud.wss the engine's own status bar is drawn
    if (playing_level && read_sprites(opts.level_path, "hud.wss", hud_set, kHudActions) &&
        hud_set.frames.size() >= kHudPictures)
        hud = &hud_set;
    SpriteSet trap_set;  // only the levels with timed traps draw from it
    const SpriteSet* traps = nullptr;
    if (playing_level && read_sprites(opts.level_path, "trap.wss", trap_set, kTrapPictures)) traps = &trap_set;
    Palette palette = playing_level ? level_palette(level, sprites, enemy_art, item_art) : assets.palette;
    std::string level_path = opts.level_path;
    World world;
    const auto partner_sprites = [&]() -> const SpriteSet* {
        if (!world.partner) return nullptr;
        const size_t helmet = static_cast<size_t>(shown_helmet_of(*world.partner, level));
        if (helmet == 0 && have_player[0]) return &partner_kid;
        if (helmet == 6 && have_player[6]) return &partner_steel;
        if (helmet == 9 && have_player[9]) return &partner_tiny;
        return have_player[helmet] ? &player_sets[helmet] : have_player[0] ? &player_sets[0] : nullptr;
    };
    world.helmet = static_cast<uint8_t>(std::clamp(opts.helmet, 0, 9));
    world.diamonds = std::clamp(opts.diamonds, 0, 99);
    if (opts.lives > 0) world.lives = opts.lives;
    if (playing_level) {
        level_world_init(world, level);
        if (opts.coop) {
            join_partner(world, level);
            world.partner->diamonds = world.diamonds;
        }
        choose_sprites(world.helmet);
        palette = level_palette(level, sprites, enemy_art, item_art);
    } else {
        world_init(world);
    }
    // The title screen waits for start (windowed play only; runs with --frames go straight to the game); a game over
    // shows its screen for a while and then starts a new game from the first level.
    enum class Screen { kIntro, kTitle, kOptions, kDemo, kPlay, kGameOver, kFade, kCard, kTally, kEnding, kPaused, kLoad, kCardOut,
                        kSelect, kHelp, kBothDown };
    int help_page = 0;
    // Runs with --frames are headless checks: no sound.
    const std::vector<uint16_t> script = read_script(opts.script);
    const bool scripted = !script.empty();
    size_t step_at = 0;  // of the script
    std::FILE* shot_log = nullptr;
    if (scripted && !opts.shots.empty()) shot_log = std::fopen((opts.shots + "/log.txt").c_str(), "w");
    GameSound sound(playing_level && opts.max_frames == 0 && !scripted ? folder_of(opts.level_path) + "sound.wsa" : std::string{});
    Screen screen = playing_level && opts.max_frames == 0 && !opts.use_test_replay ? Screen::kTitle : Screen::kPlay;
    unsigned screen_frames = 0;
    uint32_t scenery_frames = 0;  // for what moves by itself in the picture
    // Between levels, as in the original: the screen fades out (black, or yellow through an exit block), the next level
    // is loaded, and after a death or a flag its card is shown until start is pressed.
    // The original's game over screen lies over the level as it was left, without its enemies.
    SpriteSet over_set;
    const bool have_over = playing_level && opts.max_frames == 0 &&
                           read_sprites(opts.level_path, "over.wss", over_set, 1) && over_set.frames.size() >= kOverPictures;
    World left_world;
    Level left_level;
    const Cards cards = playing_level && opts.max_frames == 0 ? read_cards(opts.level_path) : Cards{};
    // Reaching the flag brings up the screen of bonuses first.
    const Tally tally = playing_level && opts.max_frames == 0 ? read_tally(opts.level_path) : Tally{};
    BonusCount bonuses;
    TallyTimes tally_at;
    unsigned tally_frames = 0, tally_rest = 0;
    int life_at = -1;            // the frame of the bonus screen on which the count earned a life
    bool tallied = false;  // the picture that is fading out is the bonus screen
    // Before the title: the logo and the story (windowed play, or asked for with --intro).
    const bool before_title = playing_level && (screen == Screen::kTitle || opts.intro);
    const Intro first_round = before_title ? read_scenes(opts.level_path, "intro.wsi") : Intro{};
    Intro intro = first_round;
    IntroCursor intro_at;
    if (!intro.scenes.empty()) screen = Screen::kIntro;
    if (opts.play) screen = Screen::kPlay;
    unsigned intro_steps = 0;  // of a --intro or --ending run, which counts them for --frames
    const Intro ending = playing_level ? read_scenes(opts.level_path, "ending.wsi") : Intro{};
    IntroCursor ending_at;
    if (opts.ending && playing_level) screen = Screen::kEnding;
    Title title =
        playing_level && (opts.max_frames == 0 || opts.intro) ? read_title(opts.level_path, "title.wsi") : Title{};
    // Stories told so far, and those that got as far as the figures: they choose what the next one shows.
    unsigned stories = opts.round, crowds = opts.round;
    bool crowd_seen = false;
    // Dresses the story and the title for the next round.
    const auto dress = [&]() {
        if (first_round.scenes.empty()) return;
        intro = first_round;
        crowd_seen = false;
        const unsigned set = stories % kTitleSets, group = crowds % kFigureGroups;
        if (set != 0) {
            const std::string name = "intro_" + std::to_string(set) + ".wsi";
            replace_scenes(intro, read_scenes(opts.level_path, name.c_str()), kHeroScene);
        }
        if (group != 0) {
            const std::string name = "intro_figures_" + std::to_string(group) + ".wsi";
            replace_scenes(intro, read_scenes(opts.level_path, name.c_str()), kFiguresScene);
        }
        if (!title.pictures.empty()) {
            const std::string name = set != 0 ? "title_" + std::to_string(set) + ".wsi" : "title.wsi";
            Title dressed = read_title(opts.level_path, name.c_str());
            if (!dressed.pictures.empty()) title = std::move(dressed);
        }
    };
    dress();
    const Title pause = playing_level && opts.max_frames == 0 ? read_pause(opts.level_path) : Title{};
    int pause_item = 0;
    bool restarted = false;  // the round is being left through the pause menu
    Screen after_load = Screen::kPlay;
    int load_left = 0, fade_in = 0;  // fade_in: steps of black still over the level
    unsigned card_frames = 0;        // the card's age when it started to leave
    bool menu = false;  // the title's menu is open, with the cursor on menu_item
    int menu_item = 0;
    unsigned title_frames = 0;
    const Title options = title.pictures.empty() ? Title{} : read_options(opts.level_path);
    const std::vector<Demo> demos = title.pictures.empty() ? std::vector<Demo>{} : read_demos(opts.level_path);
    Controls controls;
    int options_cursor = 0;
    unsigned options_frames = 0, idle_frames = 0;  // idle: of the title, without a press
    unsigned options_left = 0;                     // frames since the options screen was left, 0 while on it
    size_t next_demo = 0, demo_at = 0, demo_frame = 0;
    // Two players take turns, a life each (0xB872): the one waiting keeps their place here.
    struct Seat {
        World world;
        Level level;
        std::string path;
    };
    Seat other;
    bool two_players = false;
    bool together = opts.coop;  // two players in the level at once (World::partner)
    // Two at once: who holds what is chosen on a screen of its own. Swapped, the second device plays first.
    const Intro select_art = playing_level ? read_scenes(opts.level_path, "select.wsi") : Intro{};
    Palette help_colours;  // of the helmet help's picture
    Selection selection;
    bool seats_swapped = false;
    if (opts.select && !select_art.scenes.empty()) screen = Screen::kSelect;
    int player = 0;
    constexpr unsigned kIdleBeforeDemo = 0x280;
    // The recording already runs while the level fades in: the world moves, the player cannot yet. The figure is how
    // much later than the engine's start the original's player sets off in both demos (measured).
    constexpr size_t kDemoLead = 16;
    constexpr int kLastLevel = 0x33;  // its flag ends the game (0xD806); the numbers above it are side areas
    Rgb fade_to;
    uint16_t held_before = 0;
    const auto show_card = [&](const std::string& path) {
        const int number = level_number(path);
        if (number < 0 || static_cast<size_t>(number) >= cards.levels.size()) return false;
        screen = Screen::kCard;
        screen_frames = 0;
        return true;
    };
    // Both of two down: the words for it come over the level, which then fades and starts over.
    bool mourned = false;
    WordsBag words_bag;
    const char* words = kBothDownWords[0];

    // The title and the game over fade out before the card: the picture they leave, and whether one is fading.
    std::vector<uint8_t> left_picture;
    bool leaving = false;
    const auto leave_for_card = [&](const std::string& path) {
        if (!show_card(path)) return false;
        screen = Screen::kLoad;
        after_load = Screen::kCard;
        load_left = kLeaveForCardFrames;
        fade_to = Rgb{};
        leaving = true;
        return true;
    };
    const std::string first_level_path = opts.level_path;
    const Replay replay = make_test_replay(opts.max_frames ? opts.max_frames : 1);

    // The rewind: ten seconds of states, gone back through at twice the speed while its key is held.
    rewindfx::History<Snapshot> history{600, 2};
    bool rewinding = false, rewind_spent = false;  // spent: the key has to be let go before it does anything again
    bool rewound_from_death = false;
    unsigned rewind_steps = 0;
    const auto forget_history = [&]() {
        history.clear();
        sound.forget();
    };
    bool autosave_due = false;  // another level has been reached: no start, death or load of the same one asks for it

    // A new game: the first level, the helmet-less player, the counters start over.
    const auto new_game = [&](bool story = true) {
        level_path = first_level_path;
        Level loaded;
        if (read_level(level_path, loaded)) level = std::move(loaded);
        world = World{};
        world.helmet = static_cast<uint8_t>(std::clamp(opts.helmet, 0, 9));
        enemy_art = read_enemy_art(level_path, level, enemy_sets);
        level_world_init(world, level);
        palette = level_palette(level, sprites, enemy_art, item_art);
        // After a game over the original starts again with its logo.
        screen = story && !intro.scenes.empty() ? Screen::kIntro : Screen::kTitle;
        if (screen == Screen::kIntro) dress();
        intro_at = IntroCursor{};
        ending_at = IntroCursor{};
        title_frames = 0;
        idle_frames = 0;
        menu = false;
        menu_item = 0;
        two_players = false;
        together = false;
        player = 0;
        fade_in = 0;
        autosave_due = false;
        forget_history();
    };

    // The other player's turn, if they have a life left.
    const auto swap_players = [&]() {
        if (!two_players || other.world.lives <= 0) return false;
        const uint32_t elapsed = world.frame;
        std::swap(world, other.world);
        std::swap(level, other.level);
        std::swap(level_path, other.path);
        world.frame = elapsed;
        player ^= 1;
        forget_history();
        enemy_art = read_enemy_art(level_path, level, enemy_sets);
        palette = level_palette(level, sprites, enemy_art, item_art);
        return true;
    };

    // The first level, for a game of one or two.
    const auto start_game = [&](bool two, bool at_once = false) {
        two_players = two;
        together = at_once;
        player = 0;
        if (together) {
            join_partner(world, level);
        }
        if (two) other = Seat{world, level, level_path};
        if (!leave_for_card(level_path)) screen = Screen::kPlay;
    };

    // A recorded demo in place of the player, on the level it was recorded on.
    const auto start_demo = [&]() {
        demo_at = next_demo++ % demos.size();
        const std::string path = level_file(folder_of(first_level_path), demos[demo_at].level);
        Level loaded;
        if (!read_level(path, loaded)) return;
        level_path = path;
        level = std::move(loaded);
        if (demos[demo_at].alone) level.spawns.clear();
        world = World{};
        enemy_art = read_enemy_art(level_path, level, enemy_sets);
        level_world_init(world, level);
        palette = level_palette(level, sprites, enemy_art, item_art);
        demo_frame = 0;
        forget_history();
        screen = Screen::kDemo;
    };

    // What leaving a level does: a lost life, or the destination loaded.
    const auto change_level = [&]() {
        forget_history();
        if (world.gone) {
            // A life and the helmet are lost; the level starts over.
            autosave_due = false;
            level_player_died(world);
            if (world.game_over) {
                screen = Screen::kGameOver;
                screen_frames = 0;
            }
            Level loaded;
            if (read_level(level_path, loaded)) {
                loaded.start_x = level.start_x;
                loaded.start_y = level.start_y;
                level = std::move(loaded);
            }
            level_world_init(world, level);
            world.time_left = kTimeLimit;
        } else if (world.finished) {
            // On to the destination; if its file is missing, this level starts over.
            const std::string left = level_path;
            const std::string next = level_file(folder_of(level_path), world.to_level);
            Level loaded;
            if (read_level(next, loaded)) {
                level_path = next;
                if (world.to_point) {
                    loaded.start_x = world.to_x;
                    loaded.start_y = world.to_y;
                }
            } else if (!read_level(level_path, loaded)) {
                loaded = level;
            }
            level = std::move(loaded);
            enemy_art = read_enemy_art(level_path, level, enemy_sets);
            palette = level_palette(level, sprites, enemy_art, item_art);
            level_world_init(world, level);
            if (level_path != left) {
                world.time_left = kTimeLimit;
                autosave_due = true;
            }
        }
    };

    // The last life: the screen of the game over comes over the level as it was, without its enemies.
    const auto to_game_over = [&]() {
        left_world = world;
        left_level = level;
        left_world.enemies.clear();
        left_world.shots.clear();
        left_world.attacks.clear();
        left_world.diamond_power = {};
        left_world.items.clear();
        if (left_world.partner) left_world.partner->attacks.clear();
        if (left_world.partner) left_world.partner->diamond_power = {};
        left_world.lives = 0;  // the last one is taken before the screen comes (0xB838)
        change_level();
    };

    // The F1 menu's settings and the saves are the player's, in their own folder; headless and scripted runs neither read
    // nor write them.
    const bool interactive = opts.max_frames == 0 && !scripted;
    const char* base = SDL_GetBasePath();
    const std::string home = base != nullptr ? base : "";
    const std::string user = interactive ? user_folder(home) : home;
    const std::string settings_path = user + "wildside.cfg";
    Settings settings;
    if (!interactive) settings.widescreen = false;  // checks are held against the original: its width unless asked
    const bool checking = scripted && !opts.shots.empty();  // keeps its settings and saves beside its pictures
    if (interactive || checking) {
        size_t size = 0;
        const std::string from = checking ? opts.shots + "/wildside.cfg" : settings_path;
        if (void* bytes = SDL_LoadFile(from.c_str(), &size)) {
            read_settings(std::string(static_cast<const char*>(bytes), size), settings, controls);
            SDL_free(bytes);
        }
    }
    if (opts.scale > 0) settings.scale = std::min(opts.scale, kMaxScale);
    if (opts.fullscreen) settings.fullscreen = true;
    if (opts.widescreen) settings.widescreen = true;
    // The width of the picture as it is shown. What is drawn for the original's, narrower, sits in the middle.
    const auto shown_width = [&]() { return settings.widescreen ? kViewWidthWide : kViewWidthClassic; };

    const auto save_settings = [&]() {
        if (!interactive) return;
        const std::string text = write_settings(settings, controls);
        if (!SDL_SaveFile(settings_path.c_str(), text.data(), text.size()))
            std::fprintf(stderr, "Could not save the settings: %s\n", SDL_GetError());
    };

    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    const SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | (settings.fullscreen ? SDL_WINDOW_FULLSCREEN : 0);
    window = SDL_CreateWindow("WildSide", shown_width() * settings.scale, fb.height() * settings.scale, flags);
    // The screen filters and the rewind's picture need the "gpu" renderer; without it the game runs, plain.
    if (window != nullptr) renderer = SDL_CreateRenderer(window, "gpu");
    if (window != nullptr && renderer == nullptr) renderer = SDL_CreateRenderer(window, nullptr);
    if (renderer == nullptr) {
        std::fprintf(stderr, "Window creation failed: %s\n", SDL_GetError());
        sound.close();
        SDL_Quit();
        return 1;
    }
    const auto picture_texture = [&]() {
        return SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, shown_width(), fb.height());
    };
    SDL_Texture* tex = picture_texture();

    // Integer scaling with letterboxing keeps pixels square and crisp; the menu can ask for something else. At 4:3 the
    // picture's 224 lines are stretched over 240 (the widescreen picture keeps the same shape of pixel).
    const auto logical_height = [&]() { return settings.wide_pixels ? kViewWidthClassic * 3 / 4 : fb.height(); };
    // Where the original's 320 begin in the picture shown.
    const auto margin = [&]() { return (shown_width() - kViewWidthClassic) / 2; };
    const auto presentation = [&]() {
        SDL_SetRenderLogicalPresentation(renderer, shown_width(), logical_height(),
                                         settings.integer_scale ? SDL_LOGICAL_PRESENTATION_INTEGER_SCALE
                                                                : SDL_LOGICAL_PRESENTATION_LETTERBOX);
    };
    const auto apply_settings = [&](const Settings& before, bool all) {
        if (all || settings.vsync != before.vsync) SDL_SetRenderVSync(renderer, scripted || !settings.vsync ? 0 : 1);
        const bool widened = !all && settings.widescreen != before.widescreen;
        if (widened) {
            SDL_DestroyTexture(tex);
            tex = picture_texture();
        }
        if (all || widened || settings.wide_pixels != before.wide_pixels || settings.integer_scale != before.integer_scale)
            presentation();
        if (all || widened || settings.smooth != before.smooth)
            SDL_SetTextureScaleMode(tex, settings.smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
        if (!all && settings.fullscreen != before.fullscreen) SDL_SetWindowFullscreen(window, settings.fullscreen);
        if (!all && settings.scale != before.scale && !settings.fullscreen)
            SDL_SetWindowSize(window, shown_width() * settings.scale, fb.height() * settings.scale);
        sound.set_volume(settings.music, settings.effects, settings.mute);
    };
    apply_settings(settings, true);

    Menu menu_box;
    Framebuffer menu_fb(kMenuWidth, kMenuHeight);
    Framebuffer menu_small(kMenuSmallWidth, kMenuSmallHeight);
    const auto menu_layer = [&](const Framebuffer& picture) {
        SDL_Texture* layer = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                               picture.width(), picture.height());
        SDL_SetTextureScaleMode(layer, SDL_SCALEMODE_PIXELART);
        SDL_SetTextureBlendMode(layer, SDL_BLENDMODE_BLEND);
        return layer;
    };
    SDL_Texture* menu_tex = menu_layer(menu_fb);
    SDL_Texture* menu_small_tex = menu_layer(menu_small);
    Framebuffer menu_sign(kMenuSignWidth, kMenuSignHeight);
    render_menu_signature(menu_sign);  // it never changes
    SDL_Texture* menu_sign_tex = menu_layer(menu_sign);
    SDL_SetTextureScaleMode(menu_sign_tex, SDL_SCALEMODE_LINEAR);  // usually shown smaller than it is
    Framebuffer menu_warning(kMenuSmallWidth, kMenuSmallHeight);
    render_slot_warning(menu_warning);
    SDL_Texture* menu_warning_tex = menu_layer(menu_warning);
    std::vector<uint8_t> menu_rgba;
    const auto show_layer = [&](SDL_Texture* layer, const Framebuffer& picture) {
        menu_rgba.resize(rgba_size(picture));
        for (size_t i = 0; i < picture.pixels().size(); ++i) {
            const MenuColour c = menu_colour(picture.pixels()[i]);
            menu_rgba[i * 4] = c.r;
            menu_rgba[i * 4 + 1] = c.g;
            menu_rgba[i * 4 + 2] = c.b;
            menu_rgba[i * 4 + 3] = c.a;
        }
        SDL_UpdateTexture(layer, nullptr, menu_rgba.data(), picture.width() * 4);
        const SDL_FRect middle{static_cast<float>(margin()), 0, kViewWidthClassic, static_cast<float>(logical_height())};
        SDL_RenderTexture(renderer, layer, nullptr, &middle);
        // what a layer lays over the whole of its 320 (the shade behind the menu) goes on to the sides
        const MenuColour edge = menu_colour(picture.pixels()[0]);
        if (margin() > 0 && edge.a != 0) {
            const float aside = static_cast<float>(margin()), tall = static_cast<float>(logical_height());
            const SDL_FRect sides[2]{{0, 0, aside, tall}, {aside + kViewWidthClassic, 0, aside, tall}};
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, edge.r, edge.g, edge.b, edge.a);
            SDL_RenderFillRects(renderer, sides, 2);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        }
    };
    {
        std::vector<uint8_t> pixels(rgba_size(menu_warning));
        for (size_t i = 0; i < menu_warning.pixels().size(); ++i) {
            const MenuColour c = menu_colour(menu_warning.pixels()[i]);
            pixels[i * 4] = c.r;
            pixels[i * 4 + 1] = c.g;
            pixels[i * 4 + 2] = c.b;
            pixels[i * 4 + 3] = c.a;
        }
        SDL_UpdateTexture(menu_warning_tex, nullptr, pixels.data(), menu_warning.width() * 4);
    }
    SDL_Texture* logo = nullptr;  // without logo.png beside the program the name is written instead
    if (SDL_Surface* picture = SDL_LoadPNG((home + "logo.png").c_str())) {
        logo = SDL_CreateTextureFromSurface(renderer, picture);
        SDL_DestroySurface(picture);
        if (logo != nullptr) SDL_SetTextureScaleMode(logo, SDL_SCALEMODE_LINEAR);
    }
    std::optional<retrofx::Filters> filters;
    filters.emplace(renderer);

    // Saved games: what the menu shows of each slot, and a short message over the game.
    const std::string saves = (checking ? opts.shots + "/" : user) + "saves/";
    const bool can_store = playing_level && (interactive || checking);
    MenuView view;
    SDL_Gamepad* pad = nullptr;
    SDL_Gamepad* second_pad = nullptr;
    // Two playing together have slots of their own, the automatic one included. On the title screen it is the entry
    // under the cursor that says which are meant.
    const auto two_slots = [&]() { return screen == Screen::kTitle ? menu && menu_item == kItemCoop : together; };
    // The controller of each of two at once; the keyboard's player has none.
    const auto first_pad = [&]() { return seats_swapped ? second_pad : pad; };
    const auto other_pad = [&]() { return seats_swapped ? pad : second_pad; };
    const auto slots_folder = [&]() { return two_slots() ? saves + "two/" : saves; };
    std::array<std::vector<uint8_t>, kSlots> slot_pictures;
    SDL_Texture* preview =
        SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STREAMING, kPictureWidth, kPictureHeight);
    std::string notice;
    Uint64 notice_until = 0;
    // A save the automatic slot refused: first the usual notice; when that goes, the menu on the slot with a warning
    // that stays until another slot is chosen or the menu is closed.
    bool slot_refused = false, asking_slot = false;
    const auto say = [&](const std::string& text) {
        slot_refused = false;
        notice = text;
        notice_until = SDL_GetTicks() + 1800;
    };
    const auto slot_title = [](int slot) { return slot == kAutoSlot ? std::string("AUTO") : std::to_string(slot + 1); };
    const auto refresh_slot = [&](int slot) {
        const size_t i = static_cast<size_t>(slot);
        view.slots[i] = SlotText{};
        slot_pictures[i].clear();
        SaveGame game;
        if (!can_store || !fetch_save(slots_folder(), slot, game)) return;
        char what[48], date[24], time[16];
        std::snprintf(what, sizeof what, "LEVEL %02X - LIVES %d", static_cast<unsigned>(game.seat.level_number),
                      game.seat.state.world.lives);
        std::snprintf(date, sizeof date, "%02d/%02d/%04d", game.day, game.month, game.year);
        std::snprintf(time, sizeof time, "%02d:%02d", game.hour, game.minute);
        view.slots[i] = {true, what, date, time};
        if (game.picture_width == kPictureWidth && game.picture_height == kPictureHeight)
            slot_pictures[i] = std::move(game.picture);
        else if (game.picture_width == kPictureWidth / 2 && game.picture_height == kPictureHeight / 2)
            slot_pictures[i] = doubled(game.picture);
    };
    const auto refresh_menu = [&]() {
        view.two_slots = two_slots();
        for (int slot = 0; slot < kSlots; ++slot) refresh_slot(slot);
    };
    // The same moment as the original would frame it, for what is laid out on its picture.
    const auto classic = [](World w) {
        if (w.beyond() != 0) {
            w.camera_x += Fixed::from_int(w.beyond() / 2);
            w.view_width = kViewWidthClassic;
        }
        return w;
    };
    // The level played takes the width of the picture, the recorded demos included: both go the same way in the wide one
    // (their paths were compared).
    const auto fit_view = [&]() {
        if (!playing_level) return;
        world.place = static_cast<uint16_t>(std::max(level_number(level_path), 0));
        set_view_width(world, level, shown_width());
    };
    Framebuffer moment;
    const auto store = [&](int slot) {
        const int number = level_number(level_path);
        if (!can_store || number < 0) return false;
        SaveGame game;
        SDL_Time now = 0;
        SDL_DateTime date{};
        if (SDL_GetCurrentTime(&now) && SDL_TimeToDateTime(now, &date, true)) {
            game.year = static_cast<uint16_t>(date.year);
            game.month = static_cast<uint8_t>(date.month);
            game.day = static_cast<uint8_t>(date.day);
            game.hour = static_cast<uint8_t>(date.hour);
            game.minute = static_cast<uint8_t>(date.minute);
        }
        // the picture is drawn for the purpose: what is on the screen may be fading or paused
        render_level(moment, level, classic(world), sprites, enemy_art, item_art, 0, hud, traps, true, 0, nullptr, partner_sprites());
        std::vector<uint8_t> colours(rgba_size(moment));
        Palette shades = turned_colours(palette, level, scenery_frames);
        if (world.partner) add_partner_colours(shades, partner_sprites(), world, level, item_art);
        moment.to_rgba(shades, colours.data());
        game.picture_width = kPictureWidth;
        game.picture_height = kPictureHeight;
        for (int y = 0; y < kPictureHeight; ++y)
            for (int x = 0; x < kPictureWidth; ++x) {
                const size_t at = static_cast<size_t>(y * moment.width() + x) * 4;
                game.picture.insert(game.picture.end(), {colours[at], colours[at + 1], colours[at + 2]});
            }
        game.seat = {static_cast<uint8_t>(number), take_snapshot(world, level)};
        game.two_players = two_players;
        game.player = static_cast<uint8_t>(player);
        if (two_players)
            game.other = {static_cast<uint8_t>(std::max(level_number(other.path), 0)), take_snapshot(other.world, other.level)};
        if (!store_save(slots_folder(), slot, game)) return false;
        refresh_slot(slot);
        return true;
    };
    const auto slot_words = [&](int slot) { return (two_slots() ? "2P SLOT " : "SLOT ") + slot_title(slot); };
    const auto save_game = [&]() {
        if (settings.slot == kAutoSlot) {
            say("THE AUTO SLOT IS WRITTEN BY THE GAME");
            slot_refused = true;
        } else if ((screen != Screen::kPlay && screen != Screen::kPaused) || world.dead || !store(settings.slot))
            say("CANNOT SAVE NOW");
        else
            say("SAVED IN " + slot_words(settings.slot));
    };
    // Goes on from a saved game; nothing changes if the slot or its level cannot be read.
    const auto load_game = [&]() {
        SaveGame game;
        if (!can_store || !fetch_save(slots_folder(), settings.slot, game)) {
            say(slot_words(settings.slot) + " IS EMPTY");
            return false;
        }
        const auto bring = [&](const SavedSeat& seat, Seat& into) {
            into.path = level_file(folder_of(first_level_path), seat.level_number);
            if (!read_level(into.path, into.level) || !snapshot_fits(seat.state, into.level)) return false;
            restore_snapshot(seat.state, into.world, into.level);
            return true;
        };
        // with no controller the second player would have nothing to play with
        if (game.seat.state.world.partner && interactive && pad == nullptr) {
            say("TWO AT ONCE NEEDS A CONTROLLER");
            return false;
        }
        Seat now, waiting;
        if (!bring(game.seat, now) || (game.two_players && !bring(game.other, waiting))) {
            say("THIS SAVE DOES NOT FIT THE GAME'S FILES");
            return false;
        }
        world = std::move(now.world);
        level = std::move(now.level);
        level_path = now.path;
        two_players = game.two_players;
        together = world.partner.has_value();
        player = game.two_players ? game.player & 1 : 0;
        if (two_players) other = std::move(waiting);
        enemy_art = read_enemy_art(level_path, level, enemy_sets);
        palette = level_palette(level, sprites, enemy_art, item_art);
        shown_helmet = -1;  // its sprites are chosen again
        screen = Screen::kPlay;
        fade_in = 0;
        menu = leaving = tallied = restarted = false;
        history.clear();
        sound.jump();
        rewinding = false;
        autosave_due = false;
        say("LOADED " + slot_words(settings.slot));
        return true;
    };

    Rumble rumble, partner_rumble;
    bool triggers[2] = {false, false};  // held, on any controller
    int waited_for = -1;                // the binding the menu is waiting for, and since when
    Uint64 waited_since = 0;
    uint16_t swallowed = 0;  // held when the menu closed: not the game's until let go
    int stick_x = 0, stick_y = 0;  // the direction the left stick is held in, for the menu
    if (opts.menu >= 0) {
        refresh_menu();
        menu_open(menu_box);
        menu_box.tab = std::min(opts.menu, kMenuTabs - 1);
    }

    std::vector<uint8_t> rgba(rgba_size(fb));

    constexpr Uint64 kStepNs = 1'000'000'000ull / kSimHz;
    Uint64 last = SDL_GetTicksNS();
    Uint64 acc = 0;
    bool running = true;

    while (running) {
        // A run with --frames ends at a game over: nothing counts frames there.
        if (opts.max_frames != 0 && screen == Screen::kGameOver) running = false;
        SDL_Event ev;
        const Settings before = settings;
        const auto close_menu = [&]() {
            menu_box.open = false;
            menu_box.binding = -1;
            slot_refused = asking_slot = false;
            swallowed = static_cast<uint16_t>(read_keyboard(settings) | read_gamepad(pad, settings) |
                                              read_gamepad(second_pad, settings) | kBtnStart);
            rewind_spent = true;  // the key that closed the menu may be the rewind's
            save_settings();
        };
        const auto toggle_menu = [&]() {
            if (menu_box.open)
                close_menu();
            else {
                refresh_menu();
                menu_open(menu_box);
                rumble.stop(pad);
                rumble.stop(second_pad);
                partner_rumble.stop(second_pad);
                partner_rumble.stop(pad);
            }
        };
        bool want_save = false, want_load = false;
        const auto act = [&](MenuAction action) {
            if (action == MenuAction::kQuit) running = false;
            if (action == MenuAction::kTitle && playing_level) {
                leaving = tallied = restarted = false;  // whatever was on its way is dropped
                new_game(false);
            }
            if (action == MenuAction::kSave) save_game();  // the menu stays, showing the slot
            if (action == MenuAction::kLoad && load_game()) close_menu();
            if (action == MenuAction::kClose || action == MenuAction::kTitle || action == MenuAction::kQuit) close_menu();
        };
        // Where the pointer is, in the menu's picture.
        const auto pointed = [&](SDL_Event e, int& x, int& y) {
            SDL_ConvertEventToRenderCoordinates(renderer, &e);
            const float ex = e.type == SDL_EVENT_MOUSE_MOTION ? e.motion.x : e.button.x;
            const float ey = e.type == SDL_EVENT_MOUSE_MOTION ? e.motion.y : e.button.y;
            x = static_cast<int>((ex - static_cast<float>(margin())) * static_cast<float>(kMenuWidth) / kViewWidthClassic);
            y = static_cast<int>(ey * static_cast<float>(kMenuHeight) / static_cast<float>(logical_height()));
        };
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) running = false;
            if (ev.type == SDL_EVENT_KEY_DOWN && ev.key.scancode == SDL_SCANCODE_RETURN && (ev.key.mod & SDL_KMOD_ALT)) {
                enter_taken = true;
                if (!ev.key.repeat) settings.fullscreen = !settings.fullscreen;
                continue;
            }
            // The F1 menu answers to the keyboard and to the first player's controller only. With two playing and a single
            // controller that may be the second's, who then has no say in it.
            const SDL_Gamepad* const menu_pad = !together ? pad : second_pad != nullptr ? first_pad() : seats_swapped ? nullptr : pad;
            const SDL_JoystickID menu_id = menu_pad != nullptr ? SDL_GetGamepadID(const_cast<SDL_Gamepad*>(menu_pad)) : 0;
            const bool foreign = (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && ev.gbutton.which != menu_id) ||
                                 (ev.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && ev.gaxis.which != menu_id);
            if (foreign) {  // their quick save and load still work
                if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && !menu_box.open) {
                    want_save = want_save || settings.pads[kBindSave] == ev.gbutton.button;
                    want_load = want_load || settings.pads[kBindLoad] == ev.gbutton.button;
                }
                continue;
            }
            MenuKey key{};
            const bool capturing = menu_box.open && menu_box.binding >= 0;
            if (ev.type == SDL_EVENT_KEY_DOWN && capturing && ev.key.scancode != SDL_SCANCODE_F1) {
                // Waiting for a key, or for a button with the keyboard only to give up or unbind.
                if (ev.key.repeat) continue;
                if (ev.key.scancode == SDL_SCANCODE_ESCAPE)
                    menu_box.binding = -1;
                else if (ev.key.scancode == SDL_SCANCODE_DELETE)
                    menu_bind(menu_box, settings, kUnbound);
                else if (menu_box.binding < kBinds && !reserved_key(ev.key.scancode))
                    menu_bind(menu_box, settings, ev.key.scancode);
                continue;
            }
            if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && capturing) {
                if (menu_box.binding < kBinds)
                    menu_box.binding = -1;  // a key was waited for
                else if (!reserved_button(ev.gbutton.button))
                    menu_bind(menu_box, settings, ev.gbutton.button);
                continue;
            }
            if (ev.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && (ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ||
                                                             ev.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
                const int side = ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? 0 : 1;
                const int code = side == 0 ? kPadLeftTrigger : kPadRightTrigger;
                const bool down = ev.gaxis.value > 16000;
                if (down && !triggers[side]) {
                    if (capturing && menu_box.binding >= kBinds)
                        menu_bind(menu_box, settings, code);
                    else if (settings.pads[kBindMenu] == code)
                        toggle_menu();
                    else if (!menu_box.open) {
                        want_save = want_save || settings.pads[kBindSave] == code;
                        want_load = want_load || settings.pads[kBindLoad] == code;
                    }
                }
                triggers[side] = down;
            }
            if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && ev.key.scancode == settings.keys[kBindMenu]) {
                toggle_menu();
                continue;
            }
            if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && ev.gbutton.button == settings.pads[kBindMenu]) {
                toggle_menu();
                continue;
            }
            if (ev.type == SDL_EVENT_KEY_DOWN && !menu_box.open && !ev.key.repeat) {
                want_save = want_save || settings.keys[kBindSave] == ev.key.scancode;
                want_load = want_load || settings.keys[kBindLoad] == ev.key.scancode;
            }
            if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && !menu_box.open) {
                want_save = want_save || settings.pads[kBindSave] == ev.gbutton.button;
                want_load = want_load || settings.pads[kBindLoad] == ev.gbutton.button;
            }
            if (ev.type == SDL_EVENT_MOUSE_WHEEL && menu_box.open && ev.wheel.y != 0)
                act(menu_key(menu_box, settings, controls, ev.wheel.y > 0 ? MenuKey::kUp : MenuKey::kDown));
            if (ev.type == SDL_EVENT_KEY_DOWN) {
                if (ev.key.scancode == SDL_SCANCODE_F1) {
                    if (!ev.key.repeat) toggle_menu();
                } else if (menu_box.open) {
                    if (menu_scancode(ev.key.scancode, key)) act(menu_key(menu_box, settings, controls, key));
                } else if (ev.key.scancode == SDL_SCANCODE_ESCAPE) {
                    running = false;
                }
            }
            if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                // both sticks pressed together open and close the menu
                const bool left = ev.gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_STICK;
                const bool right = ev.gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_STICK;
                SDL_Gamepad* from = SDL_GetGamepadFromID(ev.gbutton.which);
                if ((left || right) && from != nullptr &&
                    SDL_GetGamepadButton(from, left ? SDL_GAMEPAD_BUTTON_RIGHT_STICK : SDL_GAMEPAD_BUTTON_LEFT_STICK))
                    toggle_menu();
                else if (menu_box.open && menu_button(ev.gbutton.button, key))
                    act(menu_key(menu_box, settings, controls, key));
            }
            if (ev.type == SDL_EVENT_GAMEPAD_AXIS_MOTION &&
                (ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX || ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY)) {
                const bool across = ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX;
                const int way = ev.gaxis.value < -20000 ? -1 : ev.gaxis.value > 20000 ? 1 : 0;
                int& held = across ? stick_x : stick_y;
                if (way != held && way != 0 && menu_box.open) {
                    key = across ? (way < 0 ? MenuKey::kLeft : MenuKey::kRight) : (way < 0 ? MenuKey::kUp : MenuKey::kDown);
                    act(menu_key(menu_box, settings, controls, key));
                }
                held = way;
            }
            int x = 0, y = 0;
            if (ev.type == SDL_EVENT_MOUSE_MOTION && menu_box.open) {
                pointed(ev, x, y);
                menu_point(menu_box, settings, x, y);
            }
            if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && menu_box.open &&
                (ev.button.button == SDL_BUTTON_LEFT || ev.button.button == SDL_BUTTON_RIGHT)) {
                pointed(ev, x, y);
                act(menu_click(menu_box, settings, controls, x, y, ev.button.button == SDL_BUTTON_RIGHT));
            }
            if (ev.type == SDL_EVENT_GAMEPAD_ADDED) {
                if (!pad)
                    pad = SDL_OpenGamepad(ev.gdevice.which);
                else if (!second_pad && SDL_GetGamepadID(pad) != ev.gdevice.which)
                    second_pad = SDL_OpenGamepad(ev.gdevice.which);
            }
            if (ev.type == SDL_EVENT_GAMEPAD_REMOVED && second_pad && SDL_GetGamepadID(second_pad) == ev.gdevice.which) {
                SDL_CloseGamepad(second_pad);
                second_pad = nullptr;
            }
            if (ev.type == SDL_EVENT_GAMEPAD_REMOVED && pad &&
                SDL_GetGamepadID(pad) == ev.gdevice.which) {
                SDL_CloseGamepad(pad);
                pad = nullptr;
            }
        }

        apply_settings(before, false);
        // a key or button waited for too long is given up: a controller alone has no other way out
        if (menu_box.binding != waited_for) {
            waited_for = menu_box.binding;
            waited_since = SDL_GetTicks();
        } else if (menu_box.binding >= 0 && SDL_GetTicks() - waited_since > 5000) {
            menu_box.binding = -1;
        }
        if (want_save) save_game();
        if (want_load) load_game();
        if (slot_refused && SDL_GetTicks() >= notice_until) {
            slot_refused = false;
            if (settings.slot == kAutoSlot) {
                if (!menu_box.open) toggle_menu();
                menu_show_slot(menu_box);
                asking_slot = true;
            }
        }

        const Uint64 now = SDL_GetTicksNS();
        // the hack of the game's speed is for the play alone: time comes to it more slowly or faster
        const Uint64 pace = screen == Screen::kPlay ? static_cast<Uint64>(settings.game_speed) : 100;
        acc += std::min<Uint64>(now - last, 5 * kStepNs) * pace / 100;  // avoid a spiral of death
        last = now;
        if (scripted) acc = kStepNs;  // one step a picture, however long it takes
        if (menu_box.open) acc = 0;    // the game waits

        while (acc >= kStepNs && running) {
            if (screen != Screen::kPaused && screen != Screen::kHelp) ++scenery_frames;
            if (opts.intro || opts.ending) ++intro_steps;
            Input in;
            if (opts.use_test_replay) {
                in = replay.frames[std::min<size_t>(world.frame, replay.frames.size() - 1)];
            } else {
                // With two controllers the second player's turn is played on the second one.
                const bool own_pad = player == 1 && controls.two_pads && second_pad != nullptr;
                in.held = own_pad ? read_gamepad(second_pad, settings)
                                  : static_cast<uint16_t>(read_keyboard(settings) | read_gamepad(pad, settings));
            }
            // Two at once: with two controllers one each, with one the second player has the keyboard.
            Input second;
            if (together) {
                if (second_pad != nullptr) {
                    in.held = static_cast<uint16_t>(read_keyboard(settings) | read_gamepad(first_pad(), settings));
                    second.held = read_gamepad(other_pad(), settings);
                } else {
                    in.held = read_gamepad(pad, settings);
                    second.held = read_keyboard(settings);
                    if (seats_swapped) std::swap(in.held, second.held);
                }
            }
            if (opts.max_frames != 0 && !opts.use_test_replay) in.held = second.held = 0;  // a headless check must repeat
            if (scripted) in.held = script[step_at];
            if (scripted && together) second.held = static_cast<uint16_t>(script[step_at < 30 ? 0 : step_at - 30] & 0xFF);
            in.held = static_cast<uint16_t>(in.held | (second.held & kBtnStart));  // either of the two can pause
            SDL_Gamepad* const playing_pad =
                together ? first_pad() : player == 1 && controls.two_pads && second_pad != nullptr ? second_pad : pad;
            bool rewind_held = opts.max_frames == 0 && !scripted && bound_down(settings, kBindRewind, playing_pad);
            if (scripted) {
                rewind_held = (in.held & kScriptRewind) != 0;
                const bool first = step_at == 0 || script[step_at - 1] != in.held;
                if (first && (in.held & kScriptSave) != 0) save_game();
                if (first && (in.held & kScriptLoad) != 0) load_game();
                if ((in.held & kScriptSafe) != 0) world.health = std::max(world.health, 2);  // for checks
                if (first && (in.held & kScriptDrop) != 0) {  // for checks: over the nearest creature, falling on it
                    const Enemy* nearest = nullptr;
                    const auto away = [&](const Enemy& e) {
                        return std::abs((e.x - world.x).to_int()) + std::abs((e.y - world.y).to_int());
                    };
                    for (const Enemy& e : world.enemies)
                        if (e.state != Enemy::State::kAbsent && e.state != Enemy::State::kGone &&
                            e.state != Enemy::State::kAsleep && e.state != Enemy::State::kDying &&
                            (nearest == nullptr || away(e) < away(*nearest)))
                            nearest = &e;
                    if (nearest != nullptr) {
                        world.x = nearest->x;
                        world.y = nearest->y - Fixed::from_int(40);
                        world.vx = world.vy = Fixed{};
                        world.on_ground = false;
                        world.riding = 0;
                        world.bounce = 0;
                    }
                }
                if (first && (in.held & kScriptStrike) != 0) {  // for checks: a blow on the nearest creature of --strike
                    int nearest = -1, least = 0;
                    for (size_t i = 0; i < world.enemies.size(); ++i) {
                        const Enemy& e = world.enemies[i];
                        const int away = std::abs((e.x - world.x).to_int()) + std::abs((e.y - world.y).to_int());
                        if ((e.state != Enemy::State::kWalking && e.state != Enemy::State::kAttacking) ||
                            level.enemy_kinds[e.kind].kind != opts.strike || (nearest >= 0 && away >= least))
                            continue;
                        nearest = static_cast<int>(i);
                        least = away;
                    }
                    world.strike = nearest;
                    if (nearest >= 0) {
                        const Enemy& e = world.enemies[static_cast<size_t>(nearest)];
                        std::fprintf(stderr, "strike %u at %d %d\n", static_cast<unsigned>(world.frame), e.x.to_int(), e.y.to_int());
                    }
                }
                in.held = static_cast<uint16_t>(in.held & 0xFF);
            }
            swallowed = static_cast<uint16_t>(swallowed & in.held);
            in.held = static_cast<uint16_t>(in.held & ~swallowed);
            if (opts.auto_special != 0 && world.frame != 0 && world.frame % opts.auto_special == 0)
                in.held |= kBtnSpecial;
            // start or jump, newly pressed
            const uint16_t fresh = static_cast<uint16_t>(in.held & ~held_before);
            held_before = in.held;
            const bool go = (fresh & (kBtnStart | kBtnJump)) != 0;
            if (!rewind_held) rewind_spent = false;
            bool went_back = false;
            if (playing_level && screen == Screen::kPlay && rewind_held && !rewind_spent) {
                const bool was_dead = world.dead;
                if (std::optional<Snapshot> earlier = history.back()) {
                    restore_snapshot(*earlier, world, level);
                    went_back = true;
                    if (!rewinding) {
                        rewinding = true;
                        rewound_from_death = false;
                        rewind_steps = 0;
                        rumble.stop(playing_pad);
                        partner_rumble.stop(other_pad());
                    }
                    rewound_from_death = rewound_from_death || was_dead;
                    ++rewind_steps;
                } else {
                    rewind_spent = true;  // the ten seconds are used up: the game goes on, the key still held
                }
            }
            if (!went_back && rewinding) {
                rewinding = false;
                sound.rewind_end(rewound_from_death, world);
            }
            // the hacks of the menu, before anything of this frame that goes by them
            world.hacks = {settings.infinite_lives, settings.infinite_time, settings.infinite_diamonds, settings.mask_life,
                           settings.keep_items, settings.invincible, static_cast<uint8_t>(settings.jump_hack), settings.solid_players};
            if (went_back) {
                sound.rewind_step();
                scenery_frames = scenery_frames > 3 ? scenery_frames - 3 : 0;  // the scenery runs backwards too
            } else if (screen == Screen::kIntro) {
                                if (go) {
                    if (!skip_intro(intro, intro_at)) {
                        idle_frames = 0;
                        // Out to the title; a press once the lettering is coming in opens the menu as well (0x1BB52).
                        menu = intro_at.scene + 1 == intro.scenes.size() && intro_at.frame >= kIntroMenuFrame;
                        screen = Screen::kTitle;
                        sound.follow(SoundScene::kQuiet, level_number(level_path), level, world, false);
                        ++stories;  // a skipped story counts as told (0x1C260)
                    }
                } else if (!step_intro(intro, intro_at)) {
                    screen = Screen::kTitle;
                    ++stories;
                    idle_frames = intro.scenes.back().length - kIntroMenuFrame;  // the title's clock runs already
                } else {
                    if (!crowd_seen && intro_at.scene == kFiguresScene) {
                        crowd_seen = true;
                        ++crowds;
                    }
                    for (const IntroSound& s : intro.scenes[intro_at.scene].sounds)
                        if (s.frame == intro_at.frame) sound.cue(s.sequence);
                }
            } else if (screen == Screen::kTitle) {
                ++title_frames;
                idle_frames = fresh != 0 ? 0 : idle_frames + 1;
                if (idle_frames >= kIdleBeforeDemo && !demos.empty()) {
                    start_demo();
                } else if (title.pictures.empty()) {
                    if (go && !show_card(level_path)) screen = Screen::kPlay;
                } else if (!menu) {
                    menu = go;
                } else if ((fresh & kBtnUp) != 0 && menu_item > 0) {
                    --menu_item;
                    sound.menu_move();
                } else if ((fresh & kBtnDown) != 0 && menu_item < kTitleItems - 1) {
                    ++menu_item;
                    sound.menu_move();
                } else if (go && (menu_item == kItemOnePlayer || menu_item == kItemTurns)) {
                    start_game(menu_item == kItemTurns);
                } else if (go && menu_item == kItemCoop) {
                    if (pad != nullptr) {  // the keyboard is one player's: a controller for the other
                        if (select_art.scenes.empty()) {
                            start_game(false, true);
                        } else {
                            selection = Selection{};
                            screen = Screen::kSelect;
                        }
                    }
                } else if (go && menu_item == kItemOptions && !options.pictures.empty()) {
                    screen = Screen::kOptions;
                    options_cursor = 0;
                    options_frames = 0;
                    options_left = 0;
                }
            } else if (screen == Screen::kSelect) {
                uint16_t one = read_gamepad(pad, settings);
                uint16_t two = second_pad != nullptr ? read_gamepad(second_pad, settings) : read_keyboard(settings);
                if (scripted) {
                    one = static_cast<uint16_t>(script[step_at] & 0xFF);
                    two = static_cast<uint16_t>(script[step_at < 30 ? 0 : step_at - 30] & 0xFF);
                }
                const SelectAction chosen = step_selection(selection, one, two);
                if (chosen == SelectAction::kStart) {
                    seats_swapped = selection.side[0] == kSelectRight;
                    start_game(false, true);
                } else if (chosen == SelectAction::kBack) {
                    screen = Screen::kTitle;
                    idle_frames = 0;
                }
            } else if (screen == Screen::kOptions) {
                ++options_frames;
                bool moved = false;
                if (options_left != 0) {
                    if (++options_left >= kOptionsGoneAt) {
                        screen = Screen::kTitle;
                        idle_frames = 0;
                        menu = false;
                    }
                } else if (options_frames >= kOptionsSeenFrom && !options_press(controls, options_cursor, fresh, moved)) {
                    options_left = 1;
                }
                if (moved) sound.menu_move();
            } else if (screen == Screen::kDemo) {
                if ((fresh & kBtnStart) != 0) {
                    new_game(false);
                } else {
                    Input recorded;
                    if (demo_frame >= kDemoLead) recorded.held = demo_buttons(demos[demo_at].inputs[demo_frame]);
                    level_world_step(world, recorded, level);
                    // A death, the flag or the end of the recording: back to the start (0x0BF0).
                    // The recording waits from the touch of a helmet until it is on (measured on the running game).
                    if (world.picked == 0 && world.change_age >= world.change_length) ++demo_frame;
                    if (demo_frame >= demos[demo_at].inputs.size() || world.gone || world.finished) new_game();
                }
            } else if (screen == Screen::kFade) {
                if (++screen_frames >= kFadeFrames) {
                    mourned = false;
                    // A round given up from the pause menu starts again at once: no card, and the turn stays.
                    const bool card = !restarted && (world.dead || !world.to_point);
                    screen = Screen::kPlay;
                    if (tallied && level_number(level_path) == kLastLevel) {
                        screen = Screen::kEnding;
                        ending_at = IntroCursor{};
                        screen_frames = 0;
                    } else {
                        const uint32_t elapsed = world.frame;
                        const bool died = world.dead && !restarted;
                        change_level();
                        world.frame = elapsed;
                        if (died && screen == Screen::kPlay) swap_players();
                        if (screen == Screen::kPlay && card) show_card(level_path);
                    }
                    tallied = false;
                    restarted = false;
                    if (screen == Screen::kPlay || screen == Screen::kCard) {
                        after_load = screen;
                        load_left = screen == Screen::kCard ? kCardLoadFrames : kLevelLoadFrames;
                        screen = Screen::kLoad;
                    }
                }
            } else if (screen == Screen::kBothDown) {
                if (++screen_frames >= kBothDownFrames) {
                    if (last_life(world) && have_over) {
                        to_game_over();
                    } else {
                        mourned = true;
                        fade_to = Rgb{};
                        screen = Screen::kFade;
                        screen_frames = 0;
                    }
                }
            } else if (screen == Screen::kEnding) {
                // The scene plays out and the game starts over; as in the original, no button cuts it short.
                ++screen_frames;
                const bool over = ending.scenes.empty() ? screen_frames >= 1200 : !step_intro(ending, ending_at);
                if (over) new_game();
            } else if (screen == Screen::kTally) {
                ++tally_frames;
                const int lives_before = world.lives;
                const bool counted = tally_frames >= static_cast<unsigned>(tally_at.count) && bonuses.count(world);
                if (world.lives > lives_before && life_at < 0) life_at = static_cast<int>(tally_frames);
                if (world.lives > lives_before) sound.cue(0x29);  // 0xD7B2
                sound.counting(counted);                          // 0xD760
                if (tally_frames >= static_cast<unsigned>(tally_at.count) && !counted && ++tally_rest >= 60) {
                    fade_to = Rgb{};
                    screen = Screen::kFade;
                    screen_frames = 0;
                    tallied = true;
                }
            } else if (screen == Screen::kCard) {
                ++screen_frames;
                if (go) {
                    card_frames = screen_frames;
                    screen = Screen::kCardOut;
                    screen_frames = 0;
                }
            } else if (screen == Screen::kCardOut) {
                if (++screen_frames >= kFadeFrames) {
                    fade_to = Rgb{};
                    after_load = Screen::kPlay;
                    load_left = kLevelLoadFrames;
                    screen = Screen::kLoad;
                }
            } else if (screen == Screen::kLoad) {
                if (--load_left <= 0) {
                    screen = after_load;
                    screen_frames = 0;
                    leaving = false;
                    if (screen == Screen::kPlay) fade_in = kFadeFrames + kLevelDarkFrames;
                }
            } else if (screen == Screen::kGameOver) {
                // With a continue in hand start carries on in the same level; without one it, or time, ends the game.
                ++screen_frames;
                if (left_world.partner) ++left_world.frame;  // one of them may be in a bubble, which keeps moving
                const bool offered = world.continues > 0;
                const int at = static_cast<int>(screen_frames);
                const bool pressed = go && (!have_over || at >= over_listens(offered));
                if (pressed && use_continue(world)) {
                    screen = Screen::kPlay;
                    swap_players();
                    leave_for_card(level_path);
                } else if ((pressed && have_over) || at >= (have_over ? over_end(offered) : offered ? 600 : 240)) {
                    if (swap_players()) {
                        screen = Screen::kPlay;
                        leave_for_card(level_path);
                    } else {
                        new_game();
                    }
                }
            } else if (screen == Screen::kPaused) {
                if ((fresh & kBtnUp) != 0) pause_item = std::max(pause_item - 1, 0);
                if ((fresh & kBtnDown) != 0) pause_item = std::min(pause_item + 1, 2);
                if (pause_item == 2 && (fresh & (kBtnStart | kBtnJump)) != 0) {
                    screen = Screen::kHelp;
                    // it opens at the helmet worn
                    const std::vector<uint8_t> pages = help_pages(world.helmets_found);
                    const auto at = std::find(pages.begin(), pages.end(), world.helmet % 10);
                    help_page = at != pages.end() ? static_cast<int>(at - pages.begin()) : 0;
                } else if ((fresh & kBtnStart) != 0) {
                    screen = Screen::kPlay;
                    if (pause_item != 0 && !last_life(world)) {
                        // Restart round (0x6B40): a life is gone, with the helmet.
                        world.dead = world.gone = restarted = true;  // at once, without the death
                        fade_to = Rgb{};
                        screen = Screen::kFade;
                        screen_frames = 0;
                    } else if (pause_item != 0) {
                        world.dead = true;  // give up: the last life is lost, with the death shown
                        // of two, the second is left in a bubble nothing brings back: nobody goes on
                        if (world.partner) world.bubble = {0, kBubbleStays};
                    }
                }
            } else if (screen == Screen::kHelp) {
                const int pages = static_cast<int>(help_pages(world.helmets_found).size());
                const int was = help_page;  // the pages do not go round: the arrows say which way there are more
                if ((fresh & kBtnLeft) != 0) help_page = std::max(help_page - 1, 0);
                if ((fresh & kBtnRight) != 0) help_page = std::min(help_page + 1, pages - 1);
                if (help_page != was) sound.menu_move();
                if ((fresh & (kBtnStart | kBtnSpecial)) != 0) screen = Screen::kPaused;
            } else if (playing_level && (fresh & kBtnStart) != 0 && (in.held & kBtnAction) == 0 && fade_in == 0 && !world.dead &&
                       !pause.pictures.empty()) {
                // Not with A held (the console's A is our run button): the original ignores that press (0x74C8).
                screen = Screen::kPaused;
                pause_item = 0;
            } else if (playing_level) {
                if (fade_in > 0) --fade_in;
                fit_view();
                Input pressed_now = in;
                if (opts.max_frames == 0) pressed_now.held = apply_controls(controls, in.held);
                if (opts.max_frames == 0) second.held = apply_controls(controls, second.held);
                if (settings.mirror)  // what is seen to the right is to the left in the level
                    for (Input* seen : {&pressed_now, &second}) {
                        const uint16_t sides = seen->held & (kBtnLeft | kBtnRight);
                        if (sides == kBtnLeft || sides == kBtnRight)
                            seen->held = static_cast<uint16_t>(seen->held ^ (kBtnLeft | kBtnRight));
                    }
                if (opts.max_frames == 0) history.record(take_snapshot(world, level));
                if (opts.boxes >= 1 && opts.boxes <= 9)  // whatever level is in play
                    for (Trigger& box : level.triggers)
                        if (box.kind == Block::kPrize)
                            box.content = static_cast<uint8_t>(kContentFirstHelmet + opts.boxes - 1);
                world.hard_two = settings.coop_hard;
                level_world_step(world, pressed_now, second, level);
                if (settings.vibration && opts.max_frames == 0 && !scripted) {  // nobody holds the pad of a scripted run
                    const bool two = world.partner.has_value();
                    rumble.follow(playing_pad, world, two ? world.felt[0] : world.events, two ? world.bubble[0] : 0);
                    // the second of two on their own controller, when there is one
                    if (two) partner_rumble.follow(other_pad(), *world.partner, world.felt[1], world.bubble[1]);
                }
                // the automatic save: on reaching another level, as soon as its picture has come in, without a word
                if (autosave_due && settings.autosave && fade_in == 0 && !world.dead && !world.finished && !world.gone &&
                    store(kAutoSlot)) {
                    autosave_due = false;
                }
                if (opts.max_frames == 0)
                    sound.follow(SoundScene::kPlay, level_number(level_path), level, world, true);
                // Restarting or changing level resets the world; the session's frame count goes on.
                const uint32_t elapsed = world.frame;
                if (opts.max_frames != 0) {
                    change_level();
                } else if (world.finished && !world.to_point && !tally.frames.empty()) {
                    const int number = level_number(level_path);
                    const bool figures = number >= 0 && static_cast<size_t>(number) < tally.levels.size();
                    const LevelFigures f = figures ? tally.levels[static_cast<size_t>(number)] : LevelFigures{};
                    bonuses = level_bonuses(world, f.path, f.speed);
                    tally_at = tally_times(level, world, bonuses);
                    tally_frames = tally_rest = 0;
                    life_at = -1;
                    screen = Screen::kTally;
                } else if (world.gone && last_life(world) && have_over && !world.partner) {
                    // The last life: no fade, the screen of the game over comes over the level (0xB838).
                    to_game_over();
                } else if (world.gone && world.partner) {
                    screen = Screen::kBothDown;
                    screen_frames = 0;
                    words = words_bag.draw();
                } else if (world.gone || world.finished) {
                    fade_to = world.finished && world.to_point ? Rgb{255, 255, 0} : Rgb{};
                    screen = Screen::kFade;
                    screen_frames = 0;
                }
                world.frame = elapsed;
            } else {
                world_step(world, in);
            }
            // While something loads the sound is left as it is.
            if (playing_level && opts.max_frames == 0 && screen != Screen::kLoad && screen != Screen::kCardOut) {
                const SoundScene scene = screen == Screen::kPlay     ? SoundScene::kPlay
                                         : screen == Screen::kPaused || screen == Screen::kHelp ? SoundScene::kPaused
                                         : screen == Screen::kGameOver ? SoundScene::kGameOver
                                         : screen == Screen::kFade || screen == Screen::kBothDown ? SoundScene::kLeaving
                                         : screen == Screen::kTally  ? SoundScene::kTally
                                         : screen == Screen::kEnding ? SoundScene::kEnding
                                         : screen == Screen::kTitle || screen == Screen::kSelect ? SoundScene::kTitle
                                         : screen == Screen::kOptions ? SoundScene::kOptions
                                         // the music starts with the story, after the silent logo
                                         : screen == Screen::kIntro && intro_at.scene > 0 ? SoundScene::kTitle
                                                                     : SoundScene::kQuiet;
                sound.follow(scene, level_number(level_path), level, world, false);
            }
            acc -= kStepNs;
            if (opts.max_frames && (world.frame >= opts.max_frames || intro_steps >= opts.max_frames)) running = false;
        }

        if (!menu_box.open) sound.pump();
        if (playing_level) animate_scenery(level, scenery_frames);
        fb.mirrored = settings.mirror;  // the demos too
        const bool titled = screen == Screen::kTitle && !title.pictures.empty();
        fit_view();
        // Levels fill the wide picture, and so do the cards before them, the tally at their end, the introduction, the title, the ending and the
        // choice of controls. The other screens drawn for the original's 320 are drawn at that width and put in the middle.
        const bool title_shown = titled || (screen == Screen::kOptions && options_left == 0 &&
                                            options_frames <= kOptionsBlackFrom && !title.pictures.empty());
        const bool of_320 = !title_shown && screen != Screen::kIntro && (!playing_level || screen == Screen::kOptions ||
                            (screen == Screen::kEnding && ending.scenes.empty()));
        if (const int width = of_320 ? kViewWidthClassic : shown_width(); width != fb.width())
            fb = Framebuffer(width, fb.height());
        rgba.resize(rgba_size(fb));
        if (screen == Screen::kIntro) {
            render_intro(fb, intro, intro_at, fb.width() > kViewWidthClassic ? &select_art : nullptr);
        } else if (screen == Screen::kSelect) {
            fb.clear(0);  // it is drawn straight to colours, below
        } else if (screen == Screen::kEnding && !ending.scenes.empty()) {
            render_intro(fb, ending, ending_at);
        } else if (screen == Screen::kHelp) {
            const std::vector<uint8_t> pages = help_pages(world.helmets_found);
            const uint8_t helmet = pages[static_cast<size_t>(help_page) % pages.size()];
            const SpriteSet* figure = have_player[helmet] ? &player_sets[helmet] : nullptr;
            render_help_room(fb, options, fb.width() > kViewWidthClassic ? &select_art : nullptr,
                             static_cast<int>(static_cast<size_t>(help_page) % pages.size()), static_cast<int>(pages.size()));
            Palette colours = title_palette(options);
            if (figure != nullptr) {
                const Palette worn = level_palette(level, figure);
                for (size_t i = 0; i < figure->palette.size(); ++i)
                    colours.colors[kSpriteBase + i] = worn.colors[kSpriteBase + i];
            }
            colours.colors[kArrowFill] = Rgb{235, 255, 255};
            colours.colors[kArrowEdge] = Rgb{14, 112, 122};
            help_colours = colours;
        } else if (screen == Screen::kOptions && options_left == 0 && options_frames <= kOptionsBlackFrom &&
                   !title.pictures.empty()) {
            render_title(fb, title, title_frames, menu, menu_item, pad != nullptr,
                         fb.width() > kViewWidthClassic ? &select_art : nullptr);  // fading out
        } else if (screen == Screen::kOptions) {
            if (options_frames >= kOptionsSeenFrom)
                render_options(fb, options, controls, options_cursor, options_frames);
            else
                fb.clear(0);
        } else if (titled) {
            render_title(fb, title, title_frames, menu, menu_item, pad != nullptr,
                         fb.width() > kViewWidthClassic ? &select_art : nullptr);
        } else if (screen == Screen::kGameOver && have_over) {
            render_level(fb, left_level, left_world, sprites, enemy_art, item_art, 0, hud, nullptr, hud != nullptr,
                         std::max(0, static_cast<int>(screen_frames) - kOverBarLeaves), nullptr, partner_sprites());
            render_over(fb, over_set, static_cast<int>(screen_frames), world.continues, left_world.score);
        } else if (playing_level && (screen == Screen::kCard || screen == Screen::kCardOut)) {
            const int number = level_number(level_path);
            const unsigned age = screen == Screen::kCard ? screen_frames : card_frames;
            render_card(fb, cards, number, static_cast<int>(age), two_players ? player + 1 : 0);
        } else if (playing_level) {
            const int wanted = shown_helmet_of(world, level);
            if (wanted != shown_helmet) {  // a new helmet brings its own sprites and colours
                choose_sprites(wanted);
                palette = level_palette(level, sprites, enemy_art, item_art);
            }
            if (screen == Screen::kTally || (screen == Screen::kFade && tallied))
                render_tally(fb, level, world, sprites, enemy_art, item_art, traps, tally, bonuses,
                             static_cast<int>(tally_frames), hud,
                             life_at < 0 ? -1 : static_cast<int>(tally_frames) - life_at, partner_sprites());
            else
                render_level(fb, level, world, sprites, enemy_art, item_art, 0, hud, traps, true, 0, nullptr,
                             partner_sprites(), settings.flash_hits);
            if (screen == Screen::kTitle) render_banner(fb, "WILDSIDE", "PRESS START");
            if (screen == Screen::kEnding) {
                char line[32];
                std::snprintf(line, sizeof line, "SCORE %u", world.score);
                render_banner(fb, "THE END", line);
            }
            if (screen == Screen::kGameOver) render_banner(fb, "GAME OVER", world.continues > 0 ? "START TO CONTINUE" : "");
        } else {
            render_scene(fb, assets, world);
        }
        Palette moving = playing_level ? turned_colours(palette, level, scenery_frames) : palette;
        if (playing_level && world.warp != 0 && world.warp < kWarpShow) moving = warp_colours(moving, kWarpShow - world.warp - warp_dissolve(world.warp));
        if (world.partner) add_partner_colours(moving, partner_sprites(), world, level, item_art);
        if (screen == Screen::kHelp) {
            fb.to_rgba(help_colours, rgba.data());
        } else if (screen == Screen::kSelect) {
            render_selection(select_art, selection, second_pad != nullptr, rgba.data(), fb.width());
        } else if (screen == Screen::kIntro) {
            fb.to_rgba(intro_palette(intro, intro_at), rgba.data());
        } else if (screen == Screen::kEnding && !ending.scenes.empty()) {
            fb.to_rgba(intro_palette(ending, ending_at), rgba.data());
        } else if (screen == Screen::kOptions) {
            const int step = static_cast<int>(std::min(options_left != 0 ? options_left : options_frames, kOptionsBlackFrom));
            if (options_left != 0)
                fb.to_rgba(faded(title_palette(options), Rgb{}, step), rgba.data());
            else if (options_frames < kOptionsSeenFrom)
                fb.to_rgba(faded(title_palette(title), Rgb{}, step), rgba.data());
            else
                fb.to_rgba(title_palette(options), rgba.data());
        } else if (titled) {
            fb.to_rgba(title_palette(title), rgba.data());
        } else if (screen == Screen::kGameOver && have_over) {
            fb.to_rgba(over_palette(moving, over_set, static_cast<int>(screen_frames)), rgba.data());
        } else if (screen == Screen::kCard || screen == Screen::kCardOut) {
            const LevelCard& card = cards.levels[static_cast<size_t>(level_number(level_path))];
            const Palette shown = card_palette(cards.pictures[card.picture]);
            fb.to_rgba(screen == Screen::kCard ? shown : faded(shown, Rgb{}, static_cast<int>(screen_frames)), rgba.data());
        } else if (screen == Screen::kFade) {
            const Palette now_showing = tallied ? tally_palette(moving, tally, tally_at, static_cast<int>(tally_frames)) : moving;
            fb.to_rgba(faded(now_showing, fade_to, static_cast<int>(screen_frames)), rgba.data());
        } else if (screen == Screen::kTally) {
            fb.to_rgba(tally_palette(moving, tally, tally_at, static_cast<int>(tally_frames)), rgba.data());
        } else if (screen == Screen::kPlay && fade_in > 0) {
            fb.to_rgba(faded(moving, Rgb{}, std::min(fade_in, kFadeFrames)), rgba.data());
        } else {
            fb.to_rgba(moving, rgba.data());
        }
        if (screen == Screen::kBothDown || (screen == Screen::kFade && mourned)) {
            const bool leaving_it = screen == Screen::kFade;
            draw_both_down(rgba, fb.width(), fb.height(), words, level_number(level_path),
                           leaving_it ? kBothDownFrames : static_cast<int>(screen_frames),
                           leaving_it ? static_cast<int>(screen_frames) : 0);
        }
        if (fb.width() < shown_width()) {  // black at either side
            const size_t row = static_cast<size_t>(fb.width()) * 4, across = static_cast<size_t>(shown_width()) * 4;
            std::vector<uint8_t> whole(across * static_cast<size_t>(fb.height()), 0);
            for (size_t i = 3; i < whole.size(); i += 4) whole[i] = 255;
            for (size_t y = 0; y < static_cast<size_t>(fb.height()); ++y)
                std::copy_n(rgba.begin() + static_cast<std::ptrdiff_t>(y * row), row,
                            whole.begin() + static_cast<std::ptrdiff_t>(y * across + static_cast<size_t>(margin()) * 4));
            rgba.swap(whole);
        }
        if (screen == Screen::kLoad)
            for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
                rgba[i] = fade_to.r;
                rgba[i + 1] = fade_to.g;
                rgba[i + 2] = fade_to.b;
            }
        if (screen == Screen::kLoad && leaving && left_picture.size() == rgba.size()) {
            const int still = std::max(0, kFadeFrames - (kLeaveForCardFrames - load_left));
            for (size_t i = 0; i + 3 < rgba.size(); i += 4)
                for (size_t c = 0; c < 3; ++c) rgba[i + c] = static_cast<uint8_t>(left_picture[i + c] * still / kFadeFrames);
        } else if (screen != Screen::kLoad) {
            left_picture.assign(rgba.begin(), rgba.end());
        }
        if (screen == Screen::kPaused) draw_pause(rgba, shown_width(), fb.height(), pause, world, pause_item);
        if (scripted) {
            if (shot_log != nullptr && step_at % std::max(opts.shots_every, 1u) == 0) {
                static constexpr const char* kScreens[] = {"intro", "title",    "options", "demo",  "play",
                                                           "gameover", "fade",  "card",    "tally", "ending",
                                                           "pause", "load",     "cardout", "select",
                                                           "help",     "bothdown"};
                std::fprintf(shot_log, "%zu %s level %02x x %d y %d hp %d vx %d vy %d yraw %d", step_at,
                             kScreens[static_cast<int>(screen)], static_cast<unsigned>(std::max(level_number(level_path), 0)),
                             world.x.to_int(), world.y.to_int() - 1, world.health, static_cast<int>(world.vx.raw),
                             static_cast<int>(world.vy.raw), static_cast<int>(world.y.raw));
                // what the step asked to be heard: the events, then sequence numbers
                std::fprintf(shot_log, " events %u cues", static_cast<unsigned>(world.events));
                for (const uint8_t cue : world.cues) std::fprintf(shot_log, " %02x", cue);
                std::fprintf(shot_log, " cam %d %d", world.camera_x.to_int(), world.camera_y.to_int());
                std::fputc('\n', shot_log);
                char name[32];
                std::snprintf(name, sizeof name, "/shot_%05u.ppm", static_cast<unsigned>(step_at));
                if (std::FILE* out = std::fopen((opts.shots + name).c_str(), "wb")) {
                    std::fprintf(out, "P6\n%d %d\n255\n", shown_width(), fb.height());
                    for (size_t i = 0; i + 3 < rgba.size(); i += 4) std::fwrite(&rgba[i], 1, 3, out);
                    std::fclose(out);
                }
            }
            if (++step_at >= script.size()) running = false;
        }
        // after the pause and the shots: the player's tone is for the screen only
        adjust_picture(rgba, kBaseBrightness + settings.brightness, kBaseContrast + settings.contrast, settings.saturation);
        SDL_UpdateTexture(tex, nullptr, rgba.data(), shown_width() * 4);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        // the player's filters, then the rewind's picture, at the size the game is shown
        SDL_Texture* picture = tex;
        SDL_FRect area{};
        if (SDL_GetRenderLogicalPresentationRect(renderer, &area)) {
            const int wide = static_cast<int>(area.w), tall = static_cast<int>(area.h);
            picture = filters->apply(picture, wide, tall, settings.shaders);
            if (rewinding) {
                const float parameters[]{static_cast<float>(rewind_steps) / static_cast<float>(kSimHz), 1.0F,
                                         static_cast<float>(fb.height())};
                picture = filters->apply_effect("vhs", picture, wide, tall, parameters);
            }
        }
        SDL_RenderTexture(renderer, picture, nullptr, nullptr);
        if (settings.slot != kAutoSlot) asking_slot = false;
        const bool noticed = !notice.empty() && SDL_GetTicks() < notice_until;
        if (screen == Screen::kHelp && !menu_box.open) {
            const auto bound = [&](BindAction action) {
                HelpBound names{button_label(settings.pads[action]), key_label(settings.keys[action])};
                for (std::string* name : {&names.pad, &names.key})
                    for (char& c : *name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                return names;
            };
            const std::vector<uint8_t> pages = help_pages(world.helmets_found);
            const size_t at = static_cast<size_t>(help_page) % pages.size();
            render_help_text(menu_small, pages[at], static_cast<int>(at), static_cast<int>(pages.size()),
                             HelpKeys{bound(kBindJump), bound(kBindRun), bound(kBindPower), bound(kBindStart)});
            // the player, between the title and the table, finer than the game's picture could hold them
            const uint8_t helmet = pages[at];
            if (have_player[helmet]) {
                const Framebuffer figure = help_figure(player_sets[helmet]);
                if (figure.width() > 0) {
                    std::vector<uint8_t> pixels(rgba_size(figure));
                    figure.to_rgba(help_colours, pixels.data());
                    for (size_t i = 0; i < figure.pixels().size(); ++i)
                        if (figure.pixels()[i] == 0) pixels[4 * i + 3] = 0;
                    SDL_Texture* drawn = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
                                                           figure.width(), figure.height());
                    SDL_SetTextureScaleMode(drawn, SDL_SCALEMODE_NEAREST);
                    SDL_SetTextureBlendMode(drawn, SDL_BLENDMODE_BLEND);
                    SDL_UpdateTexture(drawn, nullptr, pixels.data(), figure.width() * 4);
                    const float wide = static_cast<float>(figure.width()) * kHelpFigureScale,
                                tall = static_cast<float>(figure.height()) * kHelpFigureScale,
                                down = static_cast<float>(logical_height()) / 224.0F;
                    const SDL_FRect place{static_cast<float>(margin()) + kHelpFigureX - wide / 2,
                                          (kHelpFigureY - tall / 2) * down, wide, tall * down};
                    SDL_RenderTexture(renderer, drawn, nullptr, &place);
                    SDL_DestroyTexture(drawn);
                }
            }
            show_layer(menu_small_tex, menu_small);
        }
        if (menu_box.open) {
            render_menu(menu_fb, menu_small, menu_box, settings, controls, [&]() -> const MenuView& {
                for (size_t i = 0; i < kBinds; ++i) {
                    view.keys[i] = key_label(settings.keys[i]);
                    view.pads[i] = button_label(settings.pads[i]);
                }
                return view;
            }());
            if (noticed) render_notice(menu_small, notice.c_str());
            show_layer(menu_tex, menu_fb);
            show_layer(menu_small_tex, menu_small);
            show_layer(menu_sign_tex, menu_sign);
            const std::vector<uint8_t>& slot = slot_pictures[static_cast<size_t>(settings.slot)];
            if (menu_box.tab == kTabGame && !slot.empty()) {
                SDL_UpdateTexture(preview, nullptr, slot.data(), kPictureWidth * 3);
                const float across = static_cast<float>(kViewWidthClassic) / kMenuWidth,
                            down = static_cast<float>(logical_height()) / kMenuHeight;
                const SDL_FRect at{static_cast<float>(margin()) + kPreviewLeft * across, kPreviewTop * down, kPreviewWidth * across, kPreviewHeight * down};
                SDL_RenderTexture(renderer, preview, nullptr, &at);
            }
            if (menu_box.tab == kTabGame && asking_slot) {
                // it pulses, growing and brightening about the middle of the picture, to be seen
                const float phase = static_cast<float>(SDL_GetTicks() % 800) / 800.0F;
                const float beat = phase < 0.5F ? 2.0F * phase : 2.0F - 2.0F * phase;
                const float wide = kViewWidthClassic, tall = static_cast<float>(logical_height());
                const float x = wide * (kPreviewLeft + kPreviewWidth / 2) / kMenuWidth;
                const float y = tall * (kPreviewTop + kPreviewHeight / 2) / kMenuHeight;
                const float grown = 1.0F + 0.07F * beat;
                const SDL_FRect over{static_cast<float>(margin()) + x - x * grown, y - y * grown, wide * grown, tall * grown};
                SDL_SetTextureAlphaMod(menu_warning_tex, static_cast<Uint8>(150.0F + 105.0F * beat));
                // drawn once: the layer is only laid again
                SDL_RenderTexture(renderer, menu_warning_tex, nullptr, &over);
            }
            // drawn at the window's own resolution, so it stays sharp
            const float tall = static_cast<float>(logical_height()) / static_cast<float>(fb.height());
            const SDL_FRect at{static_cast<float>(shown_width() - kMenuLogoWidth) / 2, static_cast<float>(kMenuLogoTop) * tall,
                               static_cast<float>(kMenuLogoWidth), static_cast<float>(kMenuLogoHeight) * tall};
            if (logo != nullptr) SDL_RenderTexture(renderer, logo, nullptr, &at);
        } else if (noticed) {
            menu_small.clear(0);
            render_notice(menu_small, notice.c_str());
            show_layer(menu_small_tex, menu_small);
        }
        if (!running && checking) {  // the composed picture, with filters and menu
            if (SDL_Surface* shown = SDL_RenderReadPixels(renderer, nullptr)) {
                SDL_SavePNG(shown, (opts.shots + (opts.menu >= 0 ? "/menu.png" : "/screen.png")).c_str());
                SDL_DestroySurface(shown);
            }
        }
        SDL_RenderPresent(renderer);
    }

    int rc = 0;
    Palette last_shown = screen == Screen::kIntro  ? intro_palette(intro, intro_at)
                               : screen == Screen::kEnding && !ending.scenes.empty() ? intro_palette(ending, ending_at)
                               : screen == Screen::kTitle && !title.pictures.empty() ? title_palette(title)
                               : screen == Screen::kGameOver && have_over
                                   ? over_palette(turned_colours(palette, level, scenery_frames), over_set,
                                                  static_cast<int>(screen_frames))
                                                                        : turned_colours(palette, level, scenery_frames);
    if (world.partner && screen == Screen::kPlay) add_partner_colours(last_shown, partner_sprites(), world, level, item_art);
    if (!opts.dump_ppm.empty() && !write_ppm(opts.dump_ppm.c_str(), fb, last_shown)) {
        std::fprintf(stderr, "Could not write %s\n", opts.dump_ppm.c_str());
        rc = 1;
    }
    if (opts.max_frames) std::printf("frames=%u world_hash=%016llx\n", world.frame,
                                     static_cast<unsigned long long>(world_hash(world)));

    save_settings();  // also what was changed with Alt+Enter or on the options screen
    if (shot_log != nullptr) std::fclose(shot_log);
    if (pad) SDL_CloseGamepad(pad);
    if (second_pad) SDL_CloseGamepad(second_pad);
    rumble.stop(pad);
    rumble.stop(second_pad);
    partner_rumble.stop(second_pad);
    filters.reset();  // before its renderer
    SDL_DestroyTexture(preview);
    SDL_DestroyTexture(tex);
    SDL_DestroyTexture(menu_tex);
    SDL_DestroyTexture(menu_small_tex);
    SDL_DestroyTexture(menu_sign_tex);
    SDL_DestroyTexture(menu_warning_tex);
    if (logo != nullptr) SDL_DestroyTexture(logo);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    sound.close();
    SDL_Quit();
    return rc;
}

}  // namespace ws

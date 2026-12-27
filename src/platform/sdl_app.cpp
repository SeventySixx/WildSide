#include "platform/sdl_app.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cstdio>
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
#include "platform/sound.hpp"
#include "render/card.hpp"
#include "render/tally.hpp"
#include "render/intro.hpp"
#include "render/options.hpp"
#include "render/over.hpp"
#include "render/title.hpp"
#include "sim/controls.hpp"
#include "render/framebuffer.hpp"
#include "render/level_view.hpp"
#include "render/menu.hpp"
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

uint16_t read_keyboard() {
    const bool* k = SDL_GetKeyboardState(nullptr);
    uint16_t h = 0;
    if (k[SDL_SCANCODE_UP]) h |= kBtnUp;
    if (k[SDL_SCANCODE_DOWN]) h |= kBtnDown;
    if (k[SDL_SCANCODE_LEFT]) h |= kBtnLeft;
    if (k[SDL_SCANCODE_RIGHT]) h |= kBtnRight;
    if (k[SDL_SCANCODE_Z] || k[SDL_SCANCODE_SPACE]) h |= kBtnJump;
    if (k[SDL_SCANCODE_X]) h |= kBtnAction;
    if (k[SDL_SCANCODE_C]) h |= kBtnSpecial;
    if (!k[SDL_SCANCODE_RETURN])
        enter_taken = false;
    else if (!enter_taken)
        h |= kBtnStart;
    return h;
}

uint16_t read_gamepad(SDL_Gamepad* pad) {
    if (!pad) return 0;
    uint16_t h = 0;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP)) h |= kBtnUp;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) h |= kBtnDown;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) h |= kBtnLeft;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) h |= kBtnRight;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_SOUTH)) h |= kBtnJump;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_WEST)) h |= kBtnAction;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_EAST)) h |= kBtnSpecial;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START)) h |= kBtnStart;
    const Sint16 ax = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
    if (ax < -12000) h |= kBtnLeft;
    if (ax > 12000) h |= kBtnRight;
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
    const int left = 96 - ((world.camera_x.to_int() + 96) & 7);
    const int top = 64 - ((world.camera_y.to_int() + 64) & 7);
    put(menu.pictures[world.lives > 1 ? kPauseRestart : kPauseGiveUp], left, top);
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
        {"jump", kBtnJump},   {"run", kBtnAction},     {"special", kBtnSpecial}, {"start", kBtnStart}};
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
        default: return false;
    }
}

// The effect over the game's picture, drawn in the window's own pixels: `area` is where the picture is shown, of
// `columns` x `rows` of its pixels.
void draw_filter(SDL_Renderer* renderer, int filter, const SDL_FRect& area, int columns, int rows) {
    if (filter == kFilterNone) return;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    const float line = area.h / static_cast<float>(rows), column = area.w / static_cast<float>(columns);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, filter == kFilterGrid ? 70 : 90);
    for (int y = 0; y < rows; ++y) {
        const SDL_FRect r{area.x, area.y + (static_cast<float>(y) + 0.67F) * line, area.w, std::max(1.0F, line / 3)};
        SDL_RenderFillRect(renderer, &r);
    }
    if (filter == kFilterGrid)
        for (int x = 0; x < columns; ++x) {
            const SDL_FRect r{area.x + (static_cast<float>(x) + 0.67F) * column, area.y, std::max(1.0F, column / 3), area.h};
            SDL_RenderFillRect(renderer, &r);
        }
    if (filter == kFilterCrt) {  // darker towards the edges of the tube
        for (int ring = 0; ring < 8; ++ring) {
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, static_cast<Uint8>(72 - ring * 9));
            const float deep = area.h / 90, in = static_cast<float>(ring) * deep;
            const SDL_FRect edges[4] = {{area.x + in, area.y + in, area.w - 2 * in, deep},
                                        {area.x + in, area.y + area.h - in - deep, area.w - 2 * in, deep},
                                        {area.x + in, area.y + in + deep, deep, area.h - 2 * (in + deep)},
                                        {area.x + area.w - in - deep, area.y + in + deep, deep, area.h - 2 * (in + deep)}};
            SDL_RenderFillRects(renderer, edges, 4);
        }
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

}  // namespace

// The story changes from one round to the next, as in the original: one of three sets of art for the hero's scene and
// the title, and one of four groups of figures for the third scene (docs/public/FORMAT.md, "Before the title").
constexpr unsigned kTitleSets = 3, kFigureGroups = 4;
constexpr size_t kFiguresScene = 6, kHeroScene = 10;

// The frame of the arrival from which a press opens the menu rather than only showing the title.
constexpr unsigned kIntroMenuFrame = 0xB9 + 14;  // as late as the title slides on the running game

int run_app(const AppOptions& opts) {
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
    // Every helmet has its own sprites and power poses (index 0: the helmet-less player). A missing file falls back to
    // the helmet-less sprites; the set in use follows the helmet the player wears.
    std::array<SpriteSet, 10> player_sets;
    std::array<bool, 10> have_player{};
    const SpriteSet* sprites = nullptr;
    int shown_helmet = -1;
    const auto choose_sprites = [&](int helmet) {
        shown_helmet = helmet;
        sprites = have_player[static_cast<size_t>(helmet)] ? &player_sets[static_cast<size_t>(helmet)]
                  : have_player[0]                         ? &player_sets[0]
                                                           : nullptr;
    };
    if (playing_level) {
        have_player[0] = read_sprites(opts.level_path, "player.wss", player_sets[0], kActions + 3);  // helmet change, death, hauling
        for (int h = 1; h < 10; ++h) {
            char name[32];
            std::snprintf(name, sizeof name, "player_%d.wss", h);
            have_player[static_cast<size_t>(h)] =
                read_sprites(opts.level_path, name, player_sets[static_cast<size_t>(h)], kActions + kPowerActions + 1);
        }
    }
    std::vector<SpriteSet> enemy_sets;
    EnemyArt enemy_art;
    if (playing_level) enemy_art = read_enemy_art(opts.level_path, level, enemy_sets);
    std::array<SpriteSet, 3> item_sets;
    ItemArt item_art{};
    if (playing_level) {
        static constexpr const char* kNames[3] = {"items.wss", "items_a.wss", "items_b.wss"};
        static constexpr int kActionsOf[3] = {27, 4, 5};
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
    world.helmet = static_cast<uint8_t>(std::clamp(opts.helmet, 0, 9));
    world.diamonds = std::clamp(opts.diamonds, 0, 99);
    if (opts.lives > 0) world.lives = opts.lives;
    if (playing_level) {
        level_world_init(world, level);
        choose_sprites(world.helmet);
        palette = level_palette(level, sprites, enemy_art, item_art);
    } else {
        world_init(world);
    }
    // The title screen waits for start (windowed play only; runs with --frames go straight to the game); a game over
    // shows its screen for a while and then starts a new game from the first level.
    enum class Screen { kIntro, kTitle, kOptions, kDemo, kPlay, kGameOver, kFade, kCard, kTally, kEnding, kPaused, kLoad, kCardOut };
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
        player = 0;
        fade_in = 0;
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
        enemy_art = read_enemy_art(level_path, level, enemy_sets);
        palette = level_palette(level, sprites, enemy_art, item_art);
        return true;
    };

    // The first level, for a game of one or two.
    const auto start_game = [&](bool two) {
        two_players = two;
        player = 0;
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
        screen = Screen::kDemo;
    };

    // What leaving a level does: a lost life, or the destination loaded.
    const auto change_level = [&]() {
        if (world.gone) {
            // A life and the helmet are lost; the level starts over.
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
            if (level_path != left) world.time_left = kTimeLimit;
        }
    };

    // The last life: the screen of the game over comes over the level as it was, without its enemies.
    const auto to_game_over = [&]() {
        left_world = world;
        left_level = level;
        left_world.enemies.clear();
        left_world.shots.clear();
        left_world.attacks.clear();
        left_world.items.clear();
        left_world.lives = 0;  // the last one is taken before the screen comes (0xB838)
        change_level();
    };

    // The F1 menu's settings are kept beside the program; headless and scripted runs neither read nor write them.
    const bool interactive = opts.max_frames == 0 && !scripted;
    const char* base = SDL_GetBasePath();
    const std::string home = base != nullptr ? base : "";
    const std::string settings_path = home + "wildside.cfg";
    Settings settings;
    if (interactive) {
        size_t size = 0;
        if (void* bytes = SDL_LoadFile(settings_path.c_str(), &size)) {
            read_settings(std::string(static_cast<const char*>(bytes), size), settings, controls);
            SDL_free(bytes);
        }
    }
    if (opts.scale > 0) settings.scale = std::min(opts.scale, kMaxScale);
    if (opts.fullscreen) settings.fullscreen = true;

    const auto save_settings = [&]() {
        if (!interactive) return;
        const std::string text = write_settings(settings, controls);
        if (!SDL_SaveFile(settings_path.c_str(), text.data(), text.size()))
            std::fprintf(stderr, "Could not save the settings: %s\n", SDL_GetError());
    };

    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    const SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | (settings.fullscreen ? SDL_WINDOW_FULLSCREEN : 0);
    if (!SDL_CreateWindowAndRenderer("WildSide", fb.width() * settings.scale, fb.height() * settings.scale,
                                     flags, &window, &renderer)) {
        std::fprintf(stderr, "Window creation failed: %s\n", SDL_GetError());
        sound.close();
        SDL_Quit();
        return 1;
    }
    SDL_Texture* tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                         fb.width(), fb.height());

    // Integer scaling with letterboxing keeps pixels square and crisp; the menu can ask for something else. At 4:3 the
    // picture's 224 lines are stretched over 240.
    const auto logical_height = [&]() { return settings.wide_pixels ? fb.width() * 3 / 4 : fb.height(); };
    const auto presentation = [&]() {
        SDL_SetRenderLogicalPresentation(renderer, fb.width(), logical_height(),
                                         settings.integer_scale ? SDL_LOGICAL_PRESENTATION_INTEGER_SCALE
                                                                : SDL_LOGICAL_PRESENTATION_LETTERBOX);
    };
    const auto apply_settings = [&](const Settings& before, bool all) {
        if (all || settings.vsync != before.vsync) SDL_SetRenderVSync(renderer, scripted || !settings.vsync ? 0 : 1);
        if (all || settings.wide_pixels != before.wide_pixels || settings.integer_scale != before.integer_scale)
            presentation();
        if (all || settings.smooth != before.smooth)
            SDL_SetTextureScaleMode(tex, settings.smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
        if (!all && settings.fullscreen != before.fullscreen) SDL_SetWindowFullscreen(window, settings.fullscreen);
        if (!all && settings.scale != before.scale && !settings.fullscreen)
            SDL_SetWindowSize(window, fb.width() * settings.scale, fb.height() * settings.scale);
        sound.set_volume(settings.mute ? 0 : settings.volume);
    };
    apply_settings(settings, true);

    Menu menu_box;
    Framebuffer menu_fb;
    std::vector<uint8_t> menu_rgba(rgba_size(fb));
    SDL_Texture* menu_tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                              fb.width(), fb.height());
    SDL_SetTextureScaleMode(menu_tex, SDL_SCALEMODE_NEAREST);
    SDL_SetTextureBlendMode(menu_tex, SDL_BLENDMODE_BLEND);
    SDL_Texture* logo = nullptr;  // without logo.png beside the program the name is written instead
    if (SDL_Surface* picture = SDL_LoadPNG((home + "logo.png").c_str())) {
        logo = SDL_CreateTextureFromSurface(renderer, picture);
        SDL_DestroySurface(picture);
        if (logo != nullptr) SDL_SetTextureScaleMode(logo, SDL_SCALEMODE_LINEAR);
    }
    uint16_t swallowed = 0;  // held when the menu closed: not the game's until let go
    int stick_x = 0, stick_y = 0;  // the direction the left stick is held in, for the menu
    if (opts.menu >= 0) {
        menu_open(menu_box);
        menu_box.tab = std::min(opts.menu, kMenuTabs - 1);
    }

    SDL_Gamepad* pad = nullptr;
    SDL_Gamepad* second_pad = nullptr;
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
            swallowed = static_cast<uint16_t>(read_keyboard() | read_gamepad(pad) | read_gamepad(second_pad) | kBtnStart);
            save_settings();
        };
        const auto toggle_menu = [&]() {
            if (menu_box.open)
                close_menu();
            else
                menu_open(menu_box);
        };
        const auto act = [&](MenuAction action) {
            if (action == MenuAction::kQuit) running = false;
            if (action == MenuAction::kTitle && playing_level) {
                leaving = tallied = restarted = false;  // whatever was on its way is dropped
                new_game(false);
            }
            if (action != MenuAction::kNone) close_menu();
        };
        // Where the pointer is, in the menu's picture.
        const auto pointed = [&](SDL_Event e, int& x, int& y) {
            SDL_ConvertEventToRenderCoordinates(renderer, &e);
            const float ex = e.type == SDL_EVENT_MOUSE_MOTION ? e.motion.x : e.button.x;
            const float ey = e.type == SDL_EVENT_MOUSE_MOTION ? e.motion.y : e.button.y;
            x = static_cast<int>(ex);
            y = static_cast<int>(ey * static_cast<float>(fb.height()) / static_cast<float>(logical_height()));
        };
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) running = false;
            if (ev.type == SDL_EVENT_KEY_DOWN && ev.key.scancode == SDL_SCANCODE_RETURN && (ev.key.mod & SDL_KMOD_ALT)) {
                enter_taken = true;
                if (!ev.key.repeat) settings.fullscreen = !settings.fullscreen;
                continue;
            }
            MenuKey key{};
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
                menu_point(menu_box, x, y);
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

        const Uint64 now = SDL_GetTicksNS();
        acc += std::min<Uint64>(now - last, 5 * kStepNs);  // avoid a spiral of death
        last = now;
        if (scripted) acc = kStepNs;  // one step a picture, however long it takes
        if (menu_box.open) acc = 0;    // the game waits

        while (acc >= kStepNs && running) {
            if (screen != Screen::kPaused) ++scenery_frames;
            if (opts.intro || opts.ending) ++intro_steps;
            Input in;
            if (opts.use_test_replay) {
                in = replay.frames[std::min<size_t>(world.frame, replay.frames.size() - 1)];
            } else {
                // With two controllers the second player's turn is played on the second one.
                const bool own_pad = player == 1 && controls.two_pads && second_pad != nullptr;
                in.held = own_pad ? read_gamepad(second_pad) : static_cast<uint16_t>(read_keyboard() | read_gamepad(pad));
            }
            if (opts.max_frames != 0 && !opts.use_test_replay) in.held = 0;  // a headless check must repeat: no live input
            if (scripted) in.held = script[step_at];
            swallowed = static_cast<uint16_t>(swallowed & in.held);
            in.held = static_cast<uint16_t>(in.held & ~swallowed);
            if (opts.auto_special != 0 && world.frame != 0 && world.frame % opts.auto_special == 0)
                in.held |= kBtnSpecial;
            // start or jump, newly pressed
            const uint16_t fresh = static_cast<uint16_t>(in.held & ~held_before);
            held_before = in.held;
            const bool go = (fresh & (kBtnStart | kBtnJump)) != 0;
            if (screen == Screen::kIntro) {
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
                } else if (go && menu_item < 2) {
                    start_game(menu_item == 1);
                } else if (go && !options.pictures.empty()) {
                    screen = Screen::kOptions;
                    options_cursor = 0;
                    options_frames = 0;
                    options_left = 0;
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
                if ((fresh & kBtnUp) != 0) pause_item = 0;
                if ((fresh & kBtnDown) != 0) pause_item = 1;
                if ((fresh & kBtnStart) != 0) {
                    screen = Screen::kPlay;
                    if (pause_item != 0 && world.lives > 1) {
                        // Restart round (0x6B40): a life is gone, with the helmet.
                        world.dead = world.gone = restarted = true;  // at once, without the death
                        fade_to = Rgb{};
                        screen = Screen::kFade;
                        screen_frames = 0;
                    } else if (pause_item != 0) {
                        world.dead = true;  // give up: the last life is lost, with the death shown
                    }
                }
            } else if (playing_level && (fresh & kBtnStart) != 0 && (in.held & kBtnAction) == 0 && fade_in == 0 && !world.dead &&
                       !pause.pictures.empty()) {
                // Not with A held (the console's A is our run button): the original ignores that press (0x74C8).
                screen = Screen::kPaused;
                pause_item = 0;
            } else if (playing_level) {
                if (fade_in > 0) --fade_in;
                world.place = static_cast<uint16_t>(std::max(level_number(level_path), 0));
                Input pressed_now = in;
                if (opts.max_frames == 0) pressed_now.held = apply_controls(controls, in.held);
                level_world_step(world, pressed_now, level);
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
                } else if (world.gone && world.lives <= 1 && have_over) {
                    // The last life: no fade, the screen of the game over comes over the level (0xB838).
                    to_game_over();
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
                                         : screen == Screen::kPaused ? SoundScene::kPaused
                                         : screen == Screen::kGameOver ? SoundScene::kGameOver
                                         : screen == Screen::kFade   ? SoundScene::kLeaving
                                         : screen == Screen::kTally  ? SoundScene::kTally
                                         : screen == Screen::kEnding ? SoundScene::kEnding
                                         : screen == Screen::kTitle  ? SoundScene::kTitle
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
        const bool titled = screen == Screen::kTitle && !title.pictures.empty();
        if (screen == Screen::kIntro) {
            render_intro(fb, intro, intro_at);
        } else if (screen == Screen::kEnding && !ending.scenes.empty()) {
            render_intro(fb, ending, ending_at);
        } else if (screen == Screen::kOptions && options_left == 0 && options_frames <= kOptionsBlackFrom &&
                   !title.pictures.empty()) {
            render_title(fb, title, title_frames, menu, menu_item);  // fading out
        } else if (screen == Screen::kOptions) {
            if (options_frames >= kOptionsSeenFrom)
                render_options(fb, options, controls, options_cursor, options_frames);
            else
                fb.clear(0);
        } else if (titled) {
            render_title(fb, title, title_frames, menu, menu_item);
        } else if (screen == Screen::kGameOver && have_over) {
            render_level(fb, left_level, left_world, sprites, enemy_art, item_art, 0, hud, nullptr, hud != nullptr,
                         std::max(0, static_cast<int>(screen_frames) - kOverBarLeaves));
            render_over(fb, over_set, static_cast<int>(screen_frames), world.continues, left_world.score);
        } else if (playing_level && (screen == Screen::kCard || screen == Screen::kCardOut)) {
            const int number = level_number(level_path);
            const unsigned age = screen == Screen::kCard ? screen_frames : card_frames;
            render_card(fb, cards, number, static_cast<int>(age), two_players ? player + 1 : 0);
        } else if (playing_level) {
            int change_helmet = 0;
            const ChangeStep* change = change_step(world, level, change_helmet);
            // struck down, the player is shown without the helmet (0xB7EA)
            const int wanted = world.dying == 1 ? 0 : change == nullptr ? world.helmet : (change->flags & 1) != 0 ? change_helmet : 0;
            if (wanted != shown_helmet) {  // a new helmet brings its own sprites and colours
                choose_sprites(wanted);
                palette = level_palette(level, sprites, enemy_art, item_art);
            }
            if (screen == Screen::kTally || (screen == Screen::kFade && tallied))
                render_tally(fb, level, world, sprites, tally, bonuses, static_cast<int>(tally_frames), hud,
                             life_at < 0 ? -1 : static_cast<int>(tally_frames) - life_at);
            else
                render_level(fb, level, world, sprites, enemy_art, item_art, 0, hud, traps);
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
        const Palette moving = playing_level ? turned_colours(palette, level, scenery_frames) : palette;
        if (screen == Screen::kIntro) {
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
        if (screen == Screen::kPaused) draw_pause(rgba, fb.width(), fb.height(), pause, world, pause_item);
        if (scripted) {
            if (shot_log != nullptr && step_at % std::max(opts.shots_every, 1u) == 0) {
                static constexpr const char* kScreens[] = {"intro", "title",    "options", "demo",  "play",
                                                           "gameover", "fade",  "card",    "tally", "ending",
                                                           "pause", "load",     "cardout"};
                std::fprintf(shot_log, "%zu %s level %02x x %d y %d hp %d vx %d vy %d yraw %d", step_at,
                             kScreens[static_cast<int>(screen)], static_cast<unsigned>(std::max(level_number(level_path), 0)),
                             world.x.to_int(), world.y.to_int() - 1, world.health, static_cast<int>(world.vx.raw),
                             static_cast<int>(world.vy.raw), static_cast<int>(world.y.raw));
                // what the step asked to be heard: the events, then sequence numbers
                std::fprintf(shot_log, " events %u cues", static_cast<unsigned>(world.events));
                for (const uint8_t cue : world.cues) std::fprintf(shot_log, " %02x", cue);
                std::fputc('\n', shot_log);
                char name[32];
                std::snprintf(name, sizeof name, "/shot_%05u.ppm", static_cast<unsigned>(step_at));
                if (std::FILE* out = std::fopen((opts.shots + name).c_str(), "wb")) {
                    std::fprintf(out, "P6\n%d %d\n255\n", fb.width(), fb.height());
                    for (size_t i = 0; i + 3 < rgba.size(); i += 4) std::fwrite(&rgba[i], 1, 3, out);
                    std::fclose(out);
                }
            }
            if (++step_at >= script.size()) running = false;
        }
        SDL_UpdateTexture(tex, nullptr, rgba.data(), fb.width() * 4);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        SDL_RenderTexture(renderer, tex, nullptr, nullptr);
        SDL_FRect area{};
        if (settings.filter != kFilterNone && SDL_GetRenderLogicalPresentationRect(renderer, &area)) {
            SDL_SetRenderLogicalPresentation(renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
            draw_filter(renderer, settings.filter, area, fb.width(), fb.height());
            presentation();
        }
        if (menu_box.open) {
            render_menu(menu_fb, menu_box, settings, controls);
            for (size_t i = 0; i < menu_fb.pixels().size(); ++i) {
                const MenuColour c = menu_colour(menu_fb.pixels()[i]);
                menu_rgba[i * 4] = c.r;
                menu_rgba[i * 4 + 1] = c.g;
                menu_rgba[i * 4 + 2] = c.b;
                menu_rgba[i * 4 + 3] = c.a;
            }
            SDL_UpdateTexture(menu_tex, nullptr, menu_rgba.data(), fb.width() * 4);
            SDL_RenderTexture(renderer, menu_tex, nullptr, nullptr);
            // drawn at the window's own resolution, so it stays sharp
            const float tall = static_cast<float>(logical_height()) / static_cast<float>(fb.height());
            const SDL_FRect at{static_cast<float>(fb.width() - kMenuLogoWidth) / 2, static_cast<float>(kMenuLogoTop) * tall,
                               static_cast<float>(kMenuLogoWidth), static_cast<float>(kMenuLogoHeight) * tall};
            if (logo != nullptr) SDL_RenderTexture(renderer, logo, nullptr, &at);
            if (opts.menu >= 0 && !running && !opts.shots.empty()) {  // the composed picture, for checks
                if (SDL_Surface* shown = SDL_RenderReadPixels(renderer, nullptr)) {
                    SDL_SavePNG(shown, (opts.shots + "/menu.png").c_str());
                    SDL_DestroySurface(shown);
                }
            }
        }
        SDL_RenderPresent(renderer);
    }

    int rc = 0;
    const Palette last_shown = screen == Screen::kIntro  ? intro_palette(intro, intro_at)
                               : screen == Screen::kEnding && !ending.scenes.empty() ? intro_palette(ending, ending_at)
                               : screen == Screen::kTitle && !title.pictures.empty() ? title_palette(title)
                               : screen == Screen::kGameOver && have_over
                                   ? over_palette(turned_colours(palette, level, scenery_frames), over_set,
                                                  static_cast<int>(screen_frames))
                                                                        : turned_colours(palette, level, scenery_frames);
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
    SDL_DestroyTexture(tex);
    SDL_DestroyTexture(menu_tex);
    if (logo != nullptr) SDL_DestroyTexture(logo);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    sound.close();
    SDL_Quit();
    return rc;
}

}  // namespace ws

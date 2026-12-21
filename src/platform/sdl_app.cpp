#include "platform/sdl_app.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "data/level.hpp"
#include "data/sprites.hpp"
#include "render/framebuffer.hpp"
#include "render/level_view.hpp"
#include "render/placeholder.hpp"
#include "render/scene.hpp"
#include "sim/level_sim.hpp"
#include "sim/replay.hpp"
#include "sim/world.hpp"

namespace ws {

namespace {

uint16_t read_keyboard() {
    const bool* k = SDL_GetKeyboardState(nullptr);
    uint16_t h = 0;
    if (k[SDL_SCANCODE_UP]) h |= kBtnUp;
    if (k[SDL_SCANCODE_DOWN]) h |= kBtnDown;
    if (k[SDL_SCANCODE_LEFT]) h |= kBtnLeft;
    if (k[SDL_SCANCODE_RIGHT]) h |= kBtnRight;
    if (k[SDL_SCANCODE_Z] || k[SDL_SCANCODE_SPACE]) h |= kBtnJump;
    if (k[SDL_SCANCODE_X]) h |= kBtnAction;
    if (k[SDL_SCANCODE_RETURN]) h |= kBtnStart;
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
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START)) h |= kBtnStart;
    const Sint16 ax = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
    if (ax < -12000) h |= kBtnLeft;
    if (ax > 12000) h |= kBtnRight;
    return h;
}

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

// The player's sprites sit next to the level file. They are optional.
bool read_sprites(const std::string& level_path, SpriteSet& sprites) {
    const std::string path = folder_of(level_path) + "player.wss";
    size_t size = 0;
    void* bytes = SDL_LoadFile(path.c_str(), &size);
    if (!bytes) return false;
    std::string error;
    const bool ok = load_sprites(static_cast<const uint8_t*>(bytes), size, sprites, error);
    SDL_free(bytes);
    if (!ok) std::fprintf(stderr, "Ignoring %s: %s\n", path.c_str(), error.c_str());
    return ok;
}

}  // namespace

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
    SpriteSet sprite_set;
    const SpriteSet* sprites = playing_level && read_sprites(opts.level_path, sprite_set) ? &sprite_set : nullptr;
    Palette palette = playing_level ? level_palette(level, sprites) : assets.palette;
    std::string level_path = opts.level_path;
    World world;
    if (playing_level) {
        level_world_init(world, level);
    } else {
        world_init(world);
    }
    const Replay replay = make_test_replay(opts.max_frames ? opts.max_frames : 1);

    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    const SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | (opts.fullscreen ? SDL_WINDOW_FULLSCREEN : 0);
    if (!SDL_CreateWindowAndRenderer("WildSide", fb.width() * opts.scale, fb.height() * opts.scale,
                                     flags, &window, &renderer)) {
        std::fprintf(stderr, "Window creation failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);
    // Integer scaling with letterboxing: pixels stay square and crisp.
    SDL_SetRenderLogicalPresentation(renderer, fb.width(), fb.height(),
                                     SDL_LOGICAL_PRESENTATION_INTEGER_SCALE);
    SDL_Texture* tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                         fb.width(), fb.height());
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);

    SDL_Gamepad* pad = nullptr;
    std::vector<uint8_t> rgba(static_cast<size_t>(fb.width()) * static_cast<size_t>(fb.height()) * 4);

    constexpr Uint64 kStepNs = 1'000'000'000ull / kSimHz;
    Uint64 last = SDL_GetTicksNS();
    Uint64 acc = 0;
    bool running = true;

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) running = false;
            if (ev.type == SDL_EVENT_KEY_DOWN && ev.key.scancode == SDL_SCANCODE_ESCAPE) running = false;
            if (ev.type == SDL_EVENT_GAMEPAD_ADDED && !pad) pad = SDL_OpenGamepad(ev.gdevice.which);
            if (ev.type == SDL_EVENT_GAMEPAD_REMOVED && pad &&
                SDL_GetGamepadID(pad) == ev.gdevice.which) {
                SDL_CloseGamepad(pad);
                pad = nullptr;
            }
        }

        const Uint64 now = SDL_GetTicksNS();
        acc += std::min<Uint64>(now - last, 5 * kStepNs);  // avoid a spiral of death
        last = now;

        while (acc >= kStepNs && running) {
            Input in;
            if (opts.use_test_replay) {
                in = replay.frames[std::min<size_t>(world.frame, replay.frames.size() - 1)];
            } else {
                in.held = static_cast<uint16_t>(read_keyboard() | read_gamepad(pad));
            }
            if (playing_level) {
                level_world_step(world, in, level);
                if (world.finished) {
                    // On to the destination; if its file is missing, this level starts over.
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
                    palette = level_palette(level, sprites);
                    level_world_init(world, level);
                }
            } else {
                world_step(world, in);
            }
            acc -= kStepNs;
            if (opts.max_frames && world.frame >= opts.max_frames) running = false;
        }

        if (playing_level) {
            render_level(fb, level, world, sprites);
        } else {
            render_scene(fb, assets, world);
        }
        fb.to_rgba(palette, rgba.data());
        SDL_UpdateTexture(tex, nullptr, rgba.data(), fb.width() * 4);
        SDL_RenderClear(renderer);
        SDL_RenderTexture(renderer, tex, nullptr, nullptr);
        SDL_RenderPresent(renderer);
    }

    int rc = 0;
    if (!opts.dump_ppm.empty() && !write_ppm(opts.dump_ppm.c_str(), fb, palette)) {
        std::fprintf(stderr, "Could not write %s\n", opts.dump_ppm.c_str());
        rc = 1;
    }
    if (opts.max_frames) std::printf("frames=%u world_hash=%016llx\n", world.frame,
                                     static_cast<unsigned long long>(world_hash(world)));

    if (pad) SDL_CloseGamepad(pad);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return rc;
}

}  // namespace ws

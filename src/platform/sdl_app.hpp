// SDL3 front-end: window, input devices, fixed-timestep loop. The only module that includes SDL.
#pragma once

#include <string>

namespace ws {

struct AppOptions {
    int scale = 3;               // initial window scale (rendering still uses integer scaling)
    unsigned max_frames = 0;     // 0 = run until closed; otherwise exit after N simulation frames
    bool use_test_replay = false;  // feed the built-in replay instead of live input
    std::string dump_ppm;        // if set, write the last framebuffer to this PPM file on exit
    bool fullscreen = false;
    std::string level_path;      // .wsl level to play; empty = built-in placeholder scene
};

// Returns the process exit code.
int run_app(const AppOptions& opts);

}  // namespace ws

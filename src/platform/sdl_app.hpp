// SDL3 front-end: window, input devices, fixed-timestep loop. The only module that includes SDL.
#pragma once

#include <string>

namespace ws {

struct AppOptions {
    int scale = 0;               // initial window scale; 0 = as saved, or 3
    unsigned max_frames = 0;     // 0 = run until closed; otherwise exit after N simulation frames
    bool use_test_replay = false;  // feed the built-in replay instead of live input
    std::string dump_ppm;        // if set, write the last framebuffer to this PPM file on exit
    bool fullscreen = false;
    int at_x = -1, at_y = 0;
    int strike = -1;  // the creature type the script word "strike" lands a blow on  // the level given starts there instead (for checks)
    bool widescreen = false;  // the wide picture, whatever the settings say
    bool select = false;  // start on the screen where two at once choose their controls (for testing)
    bool coop = false;  // start the level given with two playing together (for trying and testing)
    int boxes = 0;      // 1..9: every prize box holds that helmet (for trying the pictures)
    std::string level_path;      // .wsl level to play; empty = built-in placeholder scene
    bool intro = false;          // start with what comes before the title, also in a run with --frames
    unsigned round = 0;          // the story starts as in this round of the original's attract loop (0 the first)
    bool ending = false;         // start with what follows the last level
    int diamonds = 0;            // diamonds in hand at the start (helmet 4's wave costs two)
    int lives = 0;               // lives at the start, 0 for the game's own count (to reach the game over)
    int helmet = 0;              // helmet worn at the start (1..9), 0 = none
    unsigned auto_special = 0;   // press the special button every N frames (0 = never), for headless checks
    // For tools/play.py: the whole game as in a window, but its buttons come from this script ("right+jump 20; wait 5"),
    // one step a picture and no sound; it ends with the script.
    std::string script;
    std::string shots;           // folder for a picture (shot_NNNNN.ppm) and a log line every `shots_every` steps
    unsigned shots_every = 4;
    bool play = false;           // go straight into the level, past intro, title and card
    int menu = -1;               // open the F1 menu on this tab (0..5) from the start, for checks
};

// Returns the process exit code.
int run_app(const AppOptions& opts);

}  // namespace ws

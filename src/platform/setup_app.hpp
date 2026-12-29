// The installer's window: takes the player's ROM, has it converted beside the program and starts the game.
#pragma once

#include <string>

namespace ws {

struct SetupOptions {
    std::string python;     // the interpreter; empty: the one shipped beside the program
    std::string converter;  // convert_levels.py; empty: the one shipped beside the program
    std::string folder;     // where the game is; empty: the program's own
    std::string rom;        // install this at once
    std::string shot;       // save a picture of the window here and leave, when the work is over
};

int run_setup(const SetupOptions& options);

}  // namespace ws

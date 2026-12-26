// What is shown before the title screen, in the engine's own format (intro.wsi, docs/public/FORMAT.md): a timeline
// of scenes, each a palette and pictures that appear, move and go.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "data/sprites.hpp"

namespace ws {

// A picture on screen from frame `first` to the one before `end`. Position and speed are 16.16 fixed point; the
// vertical speed grows by `gravity` every frame.
struct IntroElement {
    uint16_t picture = 0, first = 0, end = 0;
    int32_t x = 0, y = 0, vx = 0, vy = 0, gravity = 0;
};

struct IntroSound {
    uint16_t frame = 0;
    uint8_t sequence = 0;
};

struct IntroScene {
    uint16_t length = 0;    // frames
    uint16_t fade_in = 0;   // frames from black at its start
    uint16_t fade_out = 0;  // frames to `out` at its end
    LevelColour out;
    std::array<LevelColour, 64> palette{};
    std::vector<IntroElement> elements;  // drawn in this order
    std::vector<IntroSound> sounds;
};

struct Intro {
    // Each picture is drawn at its element's position plus its left and top; colour 0 is transparent.
    std::vector<Frame> pictures;
    std::vector<IntroScene> scenes;  // the first is the maker's logo, the last ends as the title screen
};

// Puts the scenes of `part` in place of those of `intro` from `first` on, with their pictures: the story is not the same
// every round. Does nothing if they would not all fit.
void replace_scenes(Intro& intro, const Intro& part, size_t first);

// Parses a whole intro.wsi. On failure returns false and describes the problem.
bool load_intro(const uint8_t* bytes, size_t size, Intro& out, std::string& error);

}  // namespace ws

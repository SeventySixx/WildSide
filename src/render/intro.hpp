// Plays the timeline of what is shown before the title screen.
#pragma once

#include "data/intro.hpp"
#include "render/framebuffer.hpp"

namespace ws {

// Where the intro has got to.
struct IntroCursor {
    size_t scene = 0;
    unsigned frame = 0;
};

// One frame on. False once the last scene is over (the cursor then stays on its last frame).
bool step_intro(const Intro& intro, IntroCursor& at);

// What start does: from the logo to the story's first scene (true), from anywhere else out to the title (false).
bool skip_intro(const Intro& intro, IntroCursor& at);

// `letters`: the story's set (select.wsi); given, the wider picture is signed as such under the game's name.
void render_intro(Framebuffer& fb, const Intro& intro, const IntroCursor& at, const Intro* letters = nullptr);
Palette intro_palette(const Intro& intro, const IntroCursor& at);

// The port's "WIDESCREEN" under the name, its left edge at `x` (where the name's is when it has come to rest: 47), in
// colour `colour` of the palette.
void draw_wide_tag(Framebuffer& fb, const Intro& letters, int x, uint8_t colour);

}  // namespace ws

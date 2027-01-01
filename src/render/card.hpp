// The card between levels: the picture of the level's kind, and its name flying in from the edges.
#pragma once

#include "data/cards.hpp"
#include "render/framebuffer.hpp"

namespace ws {

inline constexpr int kCardFlight = 64;  // frames until every letter is in place
inline constexpr int kCardDelay = 5;    // frames after the card appears before they set off (measured)

// Where a letter is `frame` frames after the card appears. The original picks an edge and a point on it at random;
// here they follow from the level and the letter's place in the name.
void card_letter_position(const CardLetter& letter, int level, int index, int frame, int& x, int& y, int margin = 0);

// The colours the card needs, in entries 0..31.
Palette card_palette(const CardPicture& picture);

// With two playing, `player` is 1 or 2 and the card says whose turn it is; 0 leaves that out.
void render_card(Framebuffer& fb, const Cards& cards, int level, int frame, int player = 0);

}  // namespace ws

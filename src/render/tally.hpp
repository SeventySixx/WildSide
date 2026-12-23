// The screen at the end of a level (0xC048, 0xD468): the scenery dissolves, the view is redrawn cell by cell as a plan,
// and the bonuses come in and are counted into the score.
#pragma once

#include "data/level.hpp"
#include "data/tally.hpp"
#include "render/level_view.hpp"
#include "sim/items.hpp"

namespace ws {

struct TallyTimes {
    int plan = 36;   // the first cell of the plan
    int words = 0;   // the words set off
    int count = 0;   // the counting starts
};

TallyTimes tally_times(const Level& level, const World& world, const BonusCount& bonuses);

// The colours of the screen `frame` frames in: the level's, with the plan's in entries 32..47.
Palette tally_palette(const Palette& level, const Tally& tally, const TallyTimes& times, int frame);

void render_tally(Framebuffer& fb, const Level& level, const World& world, const SpriteSet* sprites, const Tally& tally,
                  const BonusCount& bonuses, int frame, const SpriteSet* hud = nullptr);

}  // namespace ws

// The screen at the end of a level (0xC048, 0xD468): the scenery dissolves, the view is redrawn cell by cell as a plan,
// and the bonuses come in and are counted into the score.
#pragma once

#include "data/level.hpp"
#include "data/tally.hpp"
#include "render/level_view.hpp"
#include "sim/items.hpp"

namespace ws {

// The first figures are measured: the original takes more than a frame a step while it dissolves the level.
struct TallyTimes {
    int room = 68;   // the background is gone: the room comes in its place over 16 frames
    int plan = 85;   // the first cell of the plan
    int words = 0;   // the words set off
    int count = 0;   // the counting starts
};

TallyTimes tally_times(const Level& level, const World& world, const BonusCount& bonuses);

// The colours of the screen `frame` frames in: the level's, with the room's and the plan's in entries 32..47 and the
// words' in 48..63.
Palette tally_palette(const Palette& level, const Tally& tally, const TallyTimes& times, int frame);

void render_tally(Framebuffer& fb, const Level& level, const World& world, const SpriteSet* sprites,
                  const EnemyArt& enemies, const ItemArt& items, const SpriteSet* traps, const Tally& tally,
                  const BonusCount& bonuses, int frame, const SpriteSet* hud = nullptr, int life_age = -1,
                  const SpriteSet* partner = nullptr);  // of two playing together

// Where "EXTRA LIFE" is `age` frames after the count earned it: it bounces round the screen (0xC5DE).
void extra_life_place(int age, int& x, int& y);

}  // namespace ws

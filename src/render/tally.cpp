#include "render/tally.hpp"

#include "render/intro.hpp"

#include <cstddef>
#include <algorithm>
#include <vector>

namespace ws {
namespace {

constexpr int kPlanBase = 32;  // palette lines 2 and 3, which no level art uses
constexpr int kWordBase = 48;
constexpr int kBudget = 12;    // the plan's work a frame: an empty cell costs 2, any other 6 (0xC254)
constexpr int kColumns = 21, kRows = 15;

PlanBlock plan_of(const Level& level, int bx, int by) {
    const uint32_t cell = static_cast<uint32_t>(level.index(bx, by));
    const Shape shape = level.shape_at(bx, by);
    bool special = false;
    for (const Trigger& t : level.triggers) special = special || (t.cell == cell && t.kind != Block::kPlain);
    for (const Exit& e : level.exits) special = special || e.cell == cell;
    for (const TimedBlocks& t : level.timed)
        for (const TimedCell& c : t.cells) special = special || (c.cell == cell && shape == Shape::kSolid);
    if (special && shape != Shape::kHidden) return kPlanSpecial;
    if (std::binary_search(level.hurting.begin(), level.hurting.end(), cell)) return kPlanSpikes;
    if (shape == Shape::kSolid) return kPlanSolid;
    if (shape == Shape::kSlopeUpRight) return kPlanUpRight;
    if (shape == Shape::kSlopeUpLeft) return kPlanUpLeft;
    return kPlanEmpty;
}

// Calls `visit(column, row, block)` for every cell of the view drawn by `frames` frames of work, and returns the
// frames the whole view takes. The work is that of the original's view; what the wider picture shows beside it is drawn
// along with its row, at no cost.
template <class Visit>
int for_plan(const Level& level, const World& world, int frames, Visit visit) {
    const int camera = world.camera_x.to_int(), width = kDefaultWidth + world.beyond();
    const int first_x = std::max(0, (camera + world.beyond() / 2) / kBlockSize);
    const int shown_from = camera >= 0 ? camera / kBlockSize : -((-camera + kBlockSize - 1) / kBlockSize);
    const int shown_to = (camera + width - 1) / kBlockSize;
    // The columns from `from` to before `to` of the wider picture's own; past the level's ends only the room shows. (The
    // towers, whose sides the port fills, have no flag.)
    const auto beside = [&](int from, int to, int by) {
        for (int bx = from; bx < to; ++bx)
            visit(bx, by, bx >= 0 && bx < level.width ? plan_of(level, bx, by) : kPlanEmpty);
    };
    const int first_y = std::max(0, world.camera_y.to_int() / kBlockSize);
    int frame = 0, budget = kBudget;
    for (int row = 0; row < kRows && first_y + row < level.height; ++row) {
        for (int column = 0; column < kColumns && first_x + column < level.width; ++column) {
            const PlanBlock block = plan_of(level, first_x + column, first_y + row);
            if (frame < frames) {
                visit(first_x + column, first_y + row, block);
                if (world.beyond() != 0) {
                    const bool last = column + 1 == kColumns || first_x + column + 1 >= level.width;
                    if (column == 0) beside(shown_from, first_x, first_y + row);
                    if (last) beside(first_x + column + 1, shown_to + 1, first_y + row);
                }
            }
            budget -= block == kPlanEmpty ? 2 : 6;
            if (budget < 0) {
                ++frame;
                budget = kBudget;
            }
        }
    }
    return frame + 1;
}

// Measured against the original, in frames after the flag (it takes more than a frame a step here).
constexpr int kObjectsFirst = 8, kObjectsRow = 6;  // the objects' pictures lose a row
constexpr int kObjectsGone = 60;                   // the flag and the objects are removed
constexpr int kStatusLeaves = 69;                  // the status bar starts out, a pixel a frame
constexpr int kPlayerFirst = 72, kPlayerRow = 4;   // the player's picture loses a row

int rows_wiped(int frame, int first, int every) { return frame < first ? 0 : std::min((frame - first) / every + 1, 8); }

int fly_frames(int line) { return 28 + 8 * line; }

void draw_word(Framebuffer& fb, const Tally& tally, int word, int x, int y) {
    draw_sprite(fb, tally.frames[static_cast<size_t>(word)], x, y, false, kWordBase);
}

// Seven places, leading noughts left out (0xC460).
void draw_number(Framebuffer& fb, const Tally& tally, uint32_t value, int x, int y) {
    value = std::min<uint32_t>(value, 9999999);
    uint32_t place = 1000000;
    bool started = false;
    for (int i = 0; i < 7; ++i, place /= 10) {
        const uint32_t digit = value / place % 10;
        started = started || digit != 0 || i == 6;
        if (started) draw_word(fb, tally, kWordDigit + static_cast<int>(digit), x + 12 * i, y);
    }
}

}  // namespace

TallyTimes tally_times(const Level& level, const World& world, const BonusCount& bonuses) {
    TallyTimes t;
    const int drawn = for_plan(level, world, 0, [](int, int, PlanBlock) {});
    t.words = t.plan + drawn + 20;
    // from when the words set off: a wait of 90 frames, the plan dims over 8 and 20 more go by (0xD702)
    t.count = t.words + 90 + 8 + 20;
    return t;
}

Palette tally_palette(const Palette& level, const Tally& tally, const TallyTimes& times, int frame) {
    Palette out = level;
    if (frame < times.room) return out;  // the level still has all its own colours
    const int dim = std::clamp(frame - (times.count - 28), 0, 8);  // to half
    const int in = std::clamp(frame - times.room, 0, 16);
    out.colors[kPlanBase] = {};
    // the backdrop fades out as the room fades in
    const auto fade = [&](uint8_t v) { return static_cast<uint8_t>(v * (16 - in) / 16); };
    out.colors[0] = {fade(level.colors[0].r), fade(level.colors[0].g), fade(level.colors[0].b)};
    for (size_t i = 1; i < 16; ++i) {
        const LevelColour& c = tally.palette[i];
        const auto shade = [&](uint8_t v) { return static_cast<uint8_t>(v * in * (16 - dim) / 256); };
        out.colors[kPlanBase + i] = {shade(c.r), shade(c.g), shade(c.b)};
        out.colors[kWordBase + i] = {c.r, c.g, c.b};
    }
    return out;
}

void extra_life_place(int age, int& x, int& y) {
    int vx = 2, vy = 4;
    x = -64;
    y = 0;
    for (int i = 0; i <= age; ++i) {
        x += vx;
        if ((x < -8 && vx < 0) || (x > 208 && vx > 0)) vx = -vx;
        y += vy;
        if ((y < 8 && vy < 0) || (y > 216 && vy > 0)) vy = -vy;
    }
}

void render_tally(Framebuffer& fb, const Level& level, const World& world, const SpriteSet* sprites,
                  const EnemyArt& enemies, const ItemArt& items, const SpriteSet* traps, const Tally& tally,
                  const BonusCount& bonuses, int frame, const SpriteSet* hud, int life_age, const SpriteSet* partner) {
    const TallyTimes times = tally_times(level, world, bonuses);
    const int width = fb.width(), margin = (width - kDefaultWidth) / 2;
    std::vector<uint8_t> room(static_cast<size_t>(width) * 224, 0);  // entry 0 is the backdrop
    const bool in_room = frame >= times.room && tally.room.size() == size_t{320} * 224;
    if (in_room) {
        const std::vector<uint8_t> wide =
            margin > 0 ? widen_room(tally.room, tally.palette, width) : std::vector<uint8_t>{};
        const std::vector<uint8_t>& shown = margin > 0 ? wide : tally.room;
        for (size_t i = 0; i < room.size(); ++i)
            if (shown[i] != 0) room[i] = static_cast<uint8_t>(kPlanBase + shown[i]);
    }
    Leaving leaving;
    leaving.room = in_room ? room.data() : nullptr;
    leaving.objects_gone = frame >= kObjectsGone;
    leaving.object_rows = rows_wiped(frame, kObjectsFirst, kObjectsRow);
    leaving.player_rows = rows_wiped(frame, kPlayerFirst, kPlayerRow);
    render_level(fb, level, world, sprites, enemies, items, std::clamp((frame - 4) * 16 / 50, 0, 16), hud, traps,
                 false, 0, &leaving, partner);
    const int cam_x = world.camera_x.to_int(), cam_y = world.camera_y.to_int();
    // A cell of the plan takes the place of the level's, its empty parts showing the room.
    for_plan(level, world, frame - times.plan, [&](int bx, int by, PlanBlock block) {
        const auto& pixels = tally.blocks[static_cast<size_t>(block)];
        for (int y = 0; y < kBlockSize; ++y)
            for (int x = 0; x < kBlockSize; ++x) {
                const uint8_t v = pixels[static_cast<size_t>(y * kBlockSize + x)];
                const int sx = bx * kBlockSize + x - cam_x, sy = by * kBlockSize + y - cam_y;
                if (sx < 0 || sy < 0 || sx >= width || sy >= 224) continue;
                fb.set_pixel(sx, sy, v != 0 ? static_cast<uint8_t>(kPlanBase + v)
                                            : room[static_cast<size_t>(sy * width + sx)]);
            }
    });
    // the bar is made of sprites, in front of the plan
    if (hud != nullptr) render_status(fb, level, world, *hud, std::max(0, frame - kStatusLeaves), items);
    if (frame < times.words) return;

    const int age = frame - times.words;
    // the words are laid out on the original's picture, in the middle; they still come from beyond the sides
    const auto word = [&](int which, int x, int y) { draw_word(fb, tally, which, margin + x, y); };
    const auto number = [&](uint32_t value, int x, int y) { draw_number(fb, tally, value, margin + x, y); };
    int line = 0;
    // How far a line still has to go, at 8 pixels a frame.
    const auto away = [&]() { return 8 * std::max(0, fly_frames(line) - age); };
    const auto next_y = [&]() { return 204 - 24 * line; };

    word(kWordContinues, 40 - away(), next_y());
    number(static_cast<uint32_t>(std::max(0, world.continues)), 208 + away(), next_y());
    ++line;
    word(kWordScore, 120 - away(), next_y());
    number(world.score, 208 + away(), next_y());
    ++line;
    for (const Bonus& b : bonuses.bonuses) {
        static constexpr struct {
            int word, x;
        } kNames[] = {{kWordTime, 64}, {kWordNoHit, 24}, {kWordNoPrize, 0}, {kWordPath, 56}, {kWordSpeed, 48}};
        word(kNames[b.kind].word, kNames[b.kind].x - away(), next_y());
        word(kWordBonus, 120 - away(), next_y());
        number(b.points, 208 + away(), next_y());
        ++line;
        if (b.kind == kBonusSpeed) {
            word(kWordUnder, 48 - away(), next_y());
            number(bonuses.speed_limit, 60 - away(), next_y());
            word(kWordSeconds, 148 - away(), next_y());
            ++line;
        }
    }
    if (life_age >= 0) {
        int x = 0, y = 0;
        extra_life_place(life_age, x, y);
        word(kWordExtraLife, x, y);
    }
}

}  // namespace ws

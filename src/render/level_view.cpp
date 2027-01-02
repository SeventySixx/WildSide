#include "render/level_view.hpp"
#include "render/bubble.hpp"
#include "render/text.hpp"
#include "sim/diamond_power.hpp"
#include "sim/level_sim.hpp"
#include "sim/items.hpp"
#include "sim/powers.hpp"
#include "sim/weather.hpp"

#include <cstddef>
#include <algorithm>
#include <string>
#include <tuple>
#include <utility>

namespace ws {

void draw_sprite(Framebuffer& fb, const Frame& f, int x, int y, bool mirrored, int base) {
    // Mirroring is about the actor position: the right edge becomes x - left.
    const int left = mirrored ? x - f.left - f.width : x + f.left;
    for (int r = 0; r < f.height; ++r) {
        if (r % 8 < fb.erased_rows) continue;
        for (int c = 0; c < f.width; ++c) {
            const uint8_t v = f.pixels[static_cast<size_t>(r * f.width + (mirrored ? f.width - 1 - c : c))];
            if (v != 0) fb.set_pixel(left + c, y + f.top + r, static_cast<uint8_t>(base + v));
        }
    }
}

namespace {

constexpr uint8_t kPlayerOutline = 64;
constexpr uint8_t kPlayerBody = 65;
constexpr uint8_t kPlayerEye = 66;
constexpr uint8_t kSpawnMarker = 67;
constexpr uint8_t kFlagPole = 68;
constexpr uint8_t kFlagCloth = 69;
constexpr uint8_t kHealth = 70;
constexpr uint8_t kBolt = 71;
constexpr uint8_t kItemDiamond = 72;
constexpr uint8_t kItemScore = 73;
constexpr uint8_t kItemHelmet = 74;
constexpr uint8_t kItemOther = 75;
constexpr uint8_t kHudText = 76;
constexpr uint8_t kWhite = 15;  // the last colour of the first line, the white of the counters
constexpr int kFlashLine = 48;

// A dying head's pictures are mirrored for stretches of its turning (the eori of byte 0x16, 0x39EF0..0x39FBA).
bool spin_mirrored(int age) {
    if (age < 120) return (age >= 30 && age < 70) || (age >= 96 && age < 112);
    const int turn = (age - 120) % 17;
    return turn >= 5 && turn < 13;
}   // the fourth line, silver where a boss's heads are
constexpr int kEnemyBase = 96;   // then 16 per enemy kind
constexpr int kHelmetItemBase = 32;  // palette lines 2 and 3, which no level art uses: the two helmet files
constexpr size_t kEnemyPalettes = 4;  // the levels have four kinds at most
constexpr int kPartnerLying = 160;  // the second player's helmet as it lies on the ground: one at a time
// What helmets 4 and 5 of theirs send out, in a colour of its own: from their sprite's colours, and from the level's
// first line.
constexpr int kPartnerShot = 176, kPartnerWave = 192;
// The second player's colours, above the enemies': their sprite and the status mark.
constexpr int kPartnerBase = 224;
constexpr uint8_t kPartnerMark = 255;
// Their hit points in the status bar: the inside of the point in reds, by the colour it has for the first player (the
// first fourteen of the level's first line, then the last two), and a ring of gold, lit from above.
constexpr int kPointRed = 210, kPointRedRest = 248;
constexpr uint8_t kPointGold = 250, kPointGoldShade = 251;
constexpr int point_red(int colour) { return colour < 14 ? kPointRed + colour : kPointRedRest + colour - 14; }
// With two, a player's diamonds on their counter and on the way to it have a colour of their own whatever the level's
// are: the first's the green and the second's the blue that the original's levels give them (colours 7..10 of the first
// line).
constexpr uint8_t kGreenGem[4] = {176, 192, 253, 254};
constexpr uint8_t kBlueGem[4] = {77, 78, 79, 252};
constexpr size_t kSmallDiamond = 6;  // items.wss: the diamond of a burst, the size of a row of the status bar

// How far up or down a bubble is, and who is inside it.
int bubble_bob(uint32_t frame) {
    static constexpr int kBob[] = {0, -3, -5, -7, -8, -7, -5, -3, 0, 3, 5, 7, 8, 7, 5, 3};
    return kBob[frame / 7 % (sizeof kBob / sizeof kBob[0])];
}

void draw_cell(Framebuffer& fb, const Level& level, uint16_t cell, int x, int y) {
    const auto& tile = level.tiles[cell & 0x7FFu];
    const int line = ((cell >> 13) & 3) * 16;
    const bool flip_x = (cell & 0x0800) != 0;
    const bool flip_y = (cell & 0x1000) != 0;
    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            const uint8_t v = tile[static_cast<size_t>((flip_y ? 7 - r : r) * 8 + (flip_x ? 7 - c : c))];
            if (v != 0) fb.set_pixel(x + c, y + r, static_cast<uint8_t>(line + v));
        }
    }
}

// The background: it moves a quarter as fast as the camera vertically, and each row sideways at its own speed.
void draw_background(Framebuffer& fb, const Level& level, int cam_x, int cam_y) {
    const Background& b = level.background;
    if (b.width == 0) return;
    // Rain: one frame in four the whole plane is another, which falls 8 pixels down and to the left each time (0x30110).
    if (const int step = weather_rain_step(level); step >= 0) {
        constexpr int kSide = WeatherArt::kRainSide;
        for (int y = 0; y < fb.height(); ++y)
            for (int x = 0; x < fb.width(); ++x) {
                const int rx = (x + 8 * step) & (kSide - 1), ry = (y - 8 * step) & (kSide - 1);
                const uint8_t pixel = level.weather_art.rain[static_cast<size_t>(ry * kSide + rx)];
                if (pixel != 0) fb.set_pixel(x, y, pixel);
            }
        return;
    }
    const int top = std::max(cam_y, 0) / 4;
    // A row of cells into `to`, which may reach `margin` pixels past the picture on either side: the plane goes round.
    const auto draw_row = [&](Framebuffer& to, int row, int y, int margin) {
        const int speed = b.speed[static_cast<size_t>(row)];
        // the two slowest bands also drift on their own
        const int scrolled = speed <= 16 ? std::max(cam_x, 0) * speed / 16
                                         : std::max(cam_x, 0) / 8 + static_cast<int>(level.scenery_frame >> (speed - 17));
        const int before = (margin + 7) / 8;  // whole cells left of the picture
        for (int i = -before; i * 8 - scrolled % 8 < fb.width() + margin; ++i) {
            const int column = ((scrolled / 8 + i) % b.width + b.width) % b.width;
            draw_cell(to, level, b.cells[static_cast<size_t>(row * b.width + column)], margin + i * 8 - scrolled % 8, y);
        }
    };
    for (int row = top / 8; row < b.height && row * 8 - top < fb.height(); ++row) draw_row(fb, row, row * 8 - top, 0);
    if (level.wave_kind == 0) return;
    // Water goes on every 4 frames, hot air jumps every 16 (0x305AC, 0x3069A).
    const size_t phase = level.wave_kind == 1 ? (level.scenery_frame >> 2) & 63u : level.scenery_frame & 0x30u;
    // A line moved aside brings in what lies past the edge of the picture.
    constexpr int kMargin = 128;  // as far as an offset can reach
    Framebuffer wide(fb.width() + 2 * kMargin, 8);
    int drawn = -1;  // the row of cells `wide` holds
    for (int i = 0; i < level.wave_lines; ++i) {
        const int y = level.wave_line - top + i;
        const int line = level.wave_line + i;  // of the background
        if (y < 0 || y >= fb.height() || line / 8 >= b.height) continue;
        if (line / 8 != drawn) {
            drawn = line / 8;
            wide.clear(0);
            draw_row(wide, drawn, 0, kMargin);
        }
        const int shift = level.wave[phase + static_cast<size_t>(i)];
        const size_t at = static_cast<size_t>((line % 8) * wide.width() + kMargin - shift);
        for (int x = 0; x < fb.width(); ++x) fb.set_pixel(x, y, wide.pixels()[at + static_cast<size_t>(x)]);
    }
}

// A level narrower than the picture (a tower, in the wide one) has at its sides one of the blocks its own walls are
// made of, over and over: chosen by eye for each tower. In level 0x63 it is two by turns, down the posts of its houses.
int side_block(int place, int row) {
    switch (place) {
        case 0x4E: return 49;
        case 0x50: return 6;
        case 0x51: return 0;
        case 0x54: return 6;
        case 0x58: return 6;
        case 0x5A: return 36;
        case 0x63: return row % 2 == 0 ? 30 : 28;
        case 0x65: return 4;
        case 0x67: return 1;
        default: return -1;
    }
}

void draw_sides(Framebuffer& fb, const Level& level, int place, int cam_x, int cam_y) {
    const int wide = level.width * kBlockSize;
    if (cam_x >= 0 && cam_x + fb.width() <= wide) return;
    const int first_x = cam_x >= 0 ? 0 : -((-cam_x + kBlockSize - 1) / kBlockSize);
    const int last_x = (cam_x + fb.width() - 1) / kBlockSize;
    for (int by = std::max(0, cam_y / kBlockSize); by <= std::min(level.height - 1, (cam_y + fb.height() - 1) / kBlockSize); ++by) {
        const int n = side_block(place, by);
        if (n < 0 || static_cast<size_t>(n) >= level.blocks.size()) continue;
        const auto& block = level.blocks[static_cast<size_t>(n)];
        for (int bx = first_x; bx <= last_x; ++bx) {
            if (bx >= 0 && bx < level.width) continue;
            for (int q = 0; q < 4; ++q)
                draw_cell(fb, level, block[static_cast<size_t>(q)], bx * kBlockSize + (q & 1) * 8 - cam_x,
                          by * kBlockSize + (q >> 1) * 8 - cam_y);
        }
    }
}

// Draws the visible cells whose priority bit equals `front`.
void draw_cells(Framebuffer& fb, const Level& level, int cam_x, int cam_y, bool front) {
    const int first_x = std::max(0, cam_x / kBlockSize);
    const int first_y = std::max(0, cam_y / kBlockSize);
    const int last_x = std::min(level.width - 1, (cam_x + fb.width() - 1) / kBlockSize);
    const int last_y = std::min(level.height - 1, (cam_y + fb.height() - 1) / kBlockSize);
    for (int by = first_y; by <= last_y; ++by) {
        for (int bx = first_x; bx <= last_x; ++bx) {
            const uint32_t at = static_cast<uint32_t>(level.index(bx, by));
            size_t look = level.map[level.index(bx, by)];
            if (std::any_of(level.bumps.begin(), level.bumps.end(), [at](const Bump& b) { return b.cell == at; })) {
                // the block is away from its cell (draw_bumps): the wall behind it shows, not the far background
                const Trigger* t = level.trigger_at(bx, by);
                if (t == nullptr || t->under >= level.blocks.size()) continue;
                look = t->under;
            }
            const auto& block = level.blocks[look];
            for (int q = 0; q < 4; ++q) {
                const uint16_t cell = block[static_cast<size_t>(q)];
                if (((cell & 0x8000) != 0) != front) continue;
                draw_cell(fb, level, cell, bx * kBlockSize + (q & 1) * 8 - cam_x,
                          by * kBlockSize + (q >> 1) * 8 - cam_y);
            }
        }
    }
}

// The blocks that are bouncing, at their height of the moment.
void draw_bumps(Framebuffer& fb, const Level& level, int cam_x, int cam_y) {
    for (const Bump& b : level.bumps) {
        int dy = 0;
        if (!bump_offset(b.kind, b.age, dy) || b.picture >= level.blocks.size()) continue;
        const int bx = static_cast<int>(b.cell % static_cast<uint32_t>(level.width));
        const int by = static_cast<int>(b.cell / static_cast<uint32_t>(level.width));
        size_t look = b.picture;
        // A prize box flickers between the spent rock and its own face, three frames each (0x101B6); a slider turns
        // (0x111CE).
        if (b.kind == Bump::Kind::kBox && b.age / 3 % 2 == 0 && level.used_block < level.blocks.size())
            look = level.used_block;
        if (b.kind == Bump::Kind::kSlider && level.slider_pictures[slider_picture(b.age)] >= 0)
            look = static_cast<size_t>(level.slider_pictures[slider_picture(b.age)]);
        const auto& block = level.blocks[look];
        for (int q = 0; q < 4; ++q)
            draw_cell(fb, level, block[static_cast<size_t>(q)], bx * kBlockSize + (q & 1) * 8 - cam_x,
                      by * kBlockSize + (q >> 1) * 8 + dy - cam_y);
    }
}

void draw_box(Framebuffer& fb, const Level& level, const World& world, int px, int py) {
    const int half = world.crouching ? level.physics.crouch_half_width : level.physics.half_width;
    const int height = world.crouching ? level.physics.crouch_height : standing_height(level.physics, world.helmet);
    const int x = px - half;
    const int y = py - height;
    fb.fill_rect(x, y, 2 * half + 1, height, kPlayerOutline);
    fb.fill_rect(x + 1, y + 1, 2 * half - 1, height - 2, kPlayerBody);
    fb.fill_rect(x + half + 1, y + 5, 3, 3, kPlayerEye);
}

void set_colours(Palette& pal, int base, const SpriteSet& sprites) {
    for (size_t i = 0; i < sprites.palette.size(); ++i)
        pal.colors[static_cast<size_t>(base) + i] = Rgb{sprites.palette[i].r, sprites.palette[i].g, sprites.palette[i].b};
}

// Like draw_sprite, the whole shape in one colour.
void draw_solid(Framebuffer& fb, const Frame& f, int x, int y, bool mirrored, uint8_t colour) {
    const int left = mirrored ? x - f.left - f.width : x + f.left;
    for (int r = 0; r < f.height; ++r) {
        if (r % 8 < fb.erased_rows) continue;
        for (int c = 0; c < f.width; ++c)
            if (f.pixels[static_cast<size_t>(r * f.width + (mirrored ? f.width - 1 - c : c))] != 0)
                fb.set_pixel(left + c, y + f.top + r, colour);
    }
}

// Like draw_sprite, turned by quarter turns around the anchor (1: clinging to a wall on the right).
void draw_turned(Framebuffer& fb, const Frame& f, int x, int y, bool mirrored, int quarter, int palette_base) {
    for (int row = 0; row < f.height; ++row) {
        if (row % 8 < fb.erased_rows) continue;
        for (int column = 0; column < f.width; ++column) {
            const uint8_t v = f.pixels[static_cast<size_t>(row * f.width + column)];
            if (v == 0) continue;
            const int dx = mirrored ? -f.left - 1 - column : f.left + column;
            const int dy = f.top + row;
            const int sx = quarter == 1 ? dy : quarter == 2 ? -dx - 1 : quarter == 3 ? -dy - 1 : dx;
            const int sy = quarter == 1 ? -dx - 1 : quarter == 2 ? -dy - 1 : quarter == 3 ? dx : dy;
            fb.set_pixel(x + sx, y + sy, static_cast<uint8_t>(palette_base + v));
        }
    }
}

// Which of eight ways an eye at (ex, ey) looks to see the player (0 up, then anticlockwise).
int eye_look(const World& world, int ex, int ey) {
    const int px = world.x.to_int(), py = world.y.to_int();
    if (py > ey + 4) return px < ex - 4 ? 3 : px > ex + 4 ? 5 : 4;
    if (py < ey - 4) return px < ex - 4 ? 1 : px > ex + 4 ? 7 : 0;
    return px < ex - 8 ? 2 : 6;
}

// The last boss: red flesh, the eyes behind the face, the two halves of the face, eyes pushed forward and the mouth.
// When it dies it shakes, then comes apart.
void draw_face(Framebuffer& fb, const Level& level, const World& world, const EnemyArt& art, const Enemy& e,
               const EnemyKind& k, int x, int y) {
    const SpriteSet& set = *art[e.kind];
    const auto& pieces = set.actions[static_cast<size_t>(EnemyAction::kWalk)];
    const auto& mouths = set.actions[static_cast<size_t>(EnemyAction::kWalkFast)];
    if (pieces.size() < 2 || mouths.size() < 4) return;
    const int palette = kEnemyBase + 16 * e.kind;
    int side = 0, strip = 0, sag = 0;  // how far the halves, the flesh and the mouth have strayed
    int jaw = 0;
    const auto p = [&](int i) { return k.param[static_cast<size_t>(kFaceJaw + i)]; };
    if (e.stage == 1) {  // to and fro, harder towards the end
        const int left = e.timer;
        const int amp = left > 350 ? 3 : left > 250 ? 5 : left > 150 ? 6 : left > 100 ? 8 : 9;
        const int swing = (left & 2) != 0 ? amp : 0;
        side = strip = sag = swing;
    } else if (e.stage == 2) {
        const int t = k.param[kFaceBreak] - e.timer;
        side = strip = static_cast<int>((int64_t{0x26D18} * t) >> 16);
        sag = static_cast<int>((int64_t{0x13880} * t) >> 16);
        jaw = 3;
    }
    if (e.stage != 2) {
        int t = e.pose_age;
        if (e.pose == 2) {
            t -= p(4);
            jaw = t < 0 ? 3 : t < p(5) ? 0 : t < p(5) + p(6) ? 1 : 2;
        } else {
            if (e.pose == 1) t -= p(3);
            jaw = t < 0 ? 3 : t < p(0) ? 0 : t < p(0) + p(1) ? 1 : 2;
        }
    }
    draw_sprite(fb, set.frames[pieces[1]], x - 11 - strip, y - 3, false, palette);
    draw_sprite(fb, set.frames[pieces[1]], x + 12 + strip, y - 3, false, palette);
    const auto eyes = [&](bool forward) {
        for (size_t i = 0; i < level.enemy_kinds.size() && i < kEnemyPalettes && i < art.size(); ++i) {
            if (level.enemy_kinds[i].kind != kBossParts || art[i] == nullptr) continue;
            const auto& looks = art[i]->actions[static_cast<size_t>(EnemyAction::kWalk)];
            if (looks.size() < 8) return;
            for (int eye = 0; eye < kFaceEyes; ++eye) {
                const bool two = world.partner.has_value();
                const int hits = face_eye_hits(k, eye, e.side, two);
                if (hits >= face_eye_lives(two) || (hits % 2 == 1) != forward) continue;
                const int dx = eye < kFaceEyes / 2 ? -kFaceEyeDx : kFaceEyeDx;
                const int dy = kFaceEyeTop + kFaceEyeStep * (eye % (kFaceEyes / 2));
                const int look = eye_look(world, e.x.to_int() + dx, e.y.to_int() + dy);
                draw_sprite(fb, art[i]->frames[looks[static_cast<size_t>(look)]], x + dx, y + dy, false,
                            kEnemyBase + 16 * static_cast<int>(i));
            }
            return;
        }
    };
    eyes(false);
    draw_sprite(fb, set.frames[pieces[0]], x - side, y, false, palette);
    draw_sprite(fb, set.frames[pieces[0]], x + side, y, true, palette);
    eyes(true);
    draw_sprite(fb, set.frames[mouths[static_cast<size_t>(jaw)]], x, y + 31 + sag, false, palette);
}

// The two eyes of a boss head, each looking at the player in one of eight directions (0 up, then anticlockwise).
void draw_eyes(Framebuffer& fb, const Level& level, const World& world, const EnemyArt& art, const Enemy& e,
               const EnemyKind& k, int turned, int x, int y) {
    for (size_t i = 0; i < level.enemy_kinds.size() && i < kEnemyPalettes && i < art.size(); ++i) {
        if (level.enemy_kinds[i].kind != kBossParts || art[i] == nullptr) continue;
        const auto& looks = art[i]->actions[static_cast<size_t>(EnemyAction::kWalk)];
        if (looks.size() < 8) return;
        const int at = std::clamp(turned, 0, 4);
        for (const int eye : {0, 5}) {
            int dx = k.param[static_cast<size_t>(kHeadEyes + eye + at)];
            if (e.right) dx = -dx;
            const int ex = e.x.to_int() + dx, ey = e.y.to_int() + k.param[kHeadEyeY];
            // While a diamond power is about they roll up and down, every eight frames (flag 0xF5B8, 0x37A22).
            const int look = diamond_active(world) ? ((world.frame & 8u) != 0 ? 0 : 4) : eye_look(world, ex, ey);
            draw_sprite(fb, art[i]->frames[looks[static_cast<size_t>(look)]], x + dx, y + k.param[kHeadEyeY], false,
                        kEnemyBase + 16 * static_cast<int>(i));
        }
        return;
    }
}

// The engine keeps every creature's y one row above the floor line, and the pictures' last row hangs from it. In the
// original these types keep theirs on the line itself, so their pictures belong a row lower (docs/public/RESEARCH.md,
// "Where a creature's y is").
constexpr bool hangs_from_the_floor_line(uint8_t kind) {
    constexpr uint8_t kOnTheLine[] = {0, 1, 3, 4, 8, 9, 10, 11, 13, 16, 17, 18, 19, 26};
    for (const uint8_t k : kOnTheLine)
        if (k == kind) return true;
    return false;
}

void draw_enemies(Framebuffer& fb, const Level& level, const World& world, const EnemyArt& art, const SpriteSet* items,
                  int cam_x, int cam_y, bool flash_hits) {
    // A winged dragon bursts in its own colours, over the dragon on foot that comes out of it.
    constexpr uint8_t kWingedDragon = 12;
    std::vector<const Enemy*> bursts;
    for (const Enemy& e : world.enemies) {
        const EnemyKind& k = level.enemy_kinds[e.kind];
        if (e.state == Enemy::State::kGone || e.state == Enemy::State::kAbsent || e.state == Enemy::State::kAsleep) continue;
        const int x = e.x.to_int() - cam_x;
        const int y = e.y.to_int() - cam_y + (hangs_from_the_floor_line(k.kind) ? 1 : 0);
        if (e.state == Enemy::State::kDying && k.kind == kWingedDragon && e.kind < kEnemyPalettes) {
            bursts.push_back(&e);
            continue;
        }
        if (e.state == Enemy::State::kDying && (k.flags & kPuffDeath) != 0 && items != nullptr && items->actions.size() > 16) {
            const auto& puff = items->actions[16];
            const size_t at = std::min<size_t>(static_cast<size_t>(k.die_ticks - e.timer) / 2u, puff.size() - 1);
            draw_sprite(fb, items->frames[puff[at]], x, y, false, 0);
            continue;
        }
        const SpriteSet* set = e.kind < art.size() && e.kind < kEnemyPalettes ? art[e.kind] : nullptr;
        if (set == nullptr) {
            fb.fill_rect(x + k.box_x, y + k.box_y, k.box_w, k.box_h, kSpawnMarker);
            continue;
        }
        if (k.style == EnemyStyle::kSplitter && e.stage == 3 && e.state == Enemy::State::kDying) {  // the pair, burst
            const auto& ball = set->actions[static_cast<size_t>(EnemyAction::kEffect)];
            draw_sprite(fb, set->frames[ball[0]], x, y, false, kEnemyBase + 16 * e.kind);
            continue;
        }
        if (k.style == EnemyStyle::kFace) {
            draw_face(fb, level, world, art, e, k, x, y);
            continue;
        }
        if (k.style == EnemyStyle::kPillar) {
            const auto& list = set->actions[static_cast<size_t>(EnemyAction::kWalk)];
            const int64_t t = e.stage != 0 ? e.timer : 0, fallen = k.param[kPillarGravity] * (t * (t + 1) / 2);
            for (int i = 0; i < kPillarPieces; ++i) {
                const size_t at = static_cast<size_t>(kPillarPiece + 3 * i);
                const int dx = static_cast<int>((k.param[at + 1] * t) >> 16);
                const int dy = k.param[at] + static_cast<int>((k.param[at + 2] * t + fallen) >> 16);
                const size_t frame = i == 0 ? 0 : i == kPillarPieces - 1 ? 2 : 1;
                draw_sprite(fb, set->frames[list[std::min(frame, list.size() - 1)]], x + dx, y + dy, false,
                            kEnemyBase + 16 * e.kind);
            }
            continue;
        }
        if (e.thrown) {  // one picture as it flies off
            const auto& list = set->actions[static_cast<size_t>(EnemyAction::kChips)];
            draw_sprite(fb, set->frames[list[0]], x, y, e.right, kEnemyBase + 16 * e.kind);
            continue;
        }
        if (k.style == EnemyStyle::kSpikeBall) {
            const auto& list = set->actions[e.pose % set->actions.size()];
            const size_t step = e.pose == static_cast<uint8_t>(EnemyAction::kDie)
                                    ? std::min<size_t>(e.pose_age, list.size() - 1)
                                    : e.pose_age % list.size();  // set by the simulation: the direction of flight
            draw_sprite(fb, set->frames[list[step]], x, y, e.right, kEnemyBase + 16 * e.kind);
            continue;
        }
        if (k.style == EnemyStyle::kPathFlyer || k.style == EnemyStyle::kBat) {
            const int palette = kEnemyBase + 16 * e.kind;
            if (k.style == EnemyStyle::kPathFlyer && e.stage >= 2) {
                // The pilot on their own: after the cover's piece, their pictures aloft and afoot, then dying.
                const auto& list = set->actions[static_cast<size_t>(EnemyAction::kChips)];
                constexpr size_t kGoing = 72;
                const size_t at = e.state == Enemy::State::kDying ? 1 + kGoing + e.pose_age : 1 + e.age % kGoing;
                draw_sprite(fb, set->frames[list[std::min(at, list.size() - 1)]], x, y, e.right, palette);
                continue;
            }
            const auto& list = set->actions[e.pose % set->actions.size()];
            size_t step = e.age % list.size();
            if (e.pose == static_cast<uint8_t>(EnemyAction::kDie)) step = std::min<size_t>(e.pose_age, list.size() - 1);
            if (e.pose == static_cast<uint8_t>(EnemyAction::kAttack)) step = std::min<size_t>(e.side, list.size() - 1);
            draw_sprite(fb, set->frames[list[step]], x, y, e.right, palette);
            if (k.style == EnemyStyle::kPathFlyer && e.stage == 1 && e.state != Enemy::State::kDying) {
                const auto& rider = set->actions[static_cast<size_t>(EnemyAction::kHead)];
                draw_sprite(fb, set->frames[rider[e.age % rider.size()]],
                            x + (e.right ? k.param[kPfRiderDx] : -k.param[kPfRiderDx]), y + k.param[kPfRiderDy],
                            e.right, palette);
            }
            continue;
        }
        if (k.style == EnemyStyle::kPouncer && e.pose == static_cast<uint8_t>(EnemyAction::kWalk)) {
            const auto& list = set->actions[static_cast<size_t>(EnemyAction::kWalk)];
            draw_sprite(fb, set->frames[list[(e.age + e.pose_age) % list.size()]], x, y, e.right,
                        kEnemyBase + 16 * e.kind);
            continue;
        }
        if (k.style == EnemyStyle::kTurret) {
            const auto& list = set->actions[e.pose % set->actions.size()];
            const int palette = kEnemyBase + 16 * e.kind;
            draw_sprite(fb, set->frames[list[std::min<size_t>(e.pose_age, list.size() - 1)]], x, y, e.right, palette);
            // its lamp is a picture of its own, put out as it dies (0x323E6)
            if (e.side != 0 && e.state != Enemy::State::kDying) {
                const auto& lamp = set->actions[static_cast<size_t>(EnemyAction::kHead)];
                draw_sprite(fb, set->frames[lamp[0]], x, y, e.right, palette);
            }
            continue;
        }
        if (k.style == EnemyStyle::kNest) {
            const auto frame = [&](EnemyAction action, size_t tick) -> const Frame& {
                const auto& list = set->actions[static_cast<size_t>(action)];
                return set->frames[list[std::min(tick, list.size() - 1)]];
            };
            const int palette = kEnemyBase + 16 * e.kind;
            const EnemyAction pose = static_cast<EnemyAction>(e.pose);
            if (e.crawler) {
                const size_t length = set->actions[static_cast<size_t>(pose)].size();
                const size_t tick = pose == EnemyAction::kWalk ? e.pose_age % length : e.pose_age;
                // The anchor is the free pixel next to the surface.
                const int ax = x + (e.side == 1 ? 1 : 0), ay = y + (e.side == 0 ? 1 : 0);
                draw_turned(fb, frame(pose, tick), ax, ay, e.right, e.side, palette);
                continue;
            }
            // Nest, puddle and drop.
            const bool dripping = pose == EnemyAction::kAttack;
            draw_sprite(fb, frame(EnemyAction::kAttack, dripping ? e.pose_age : 0), x, y, false, palette);
            const int floor = e.floor_y.to_int() + 1 - cam_y;
            if (e.side != 0)
                draw_sprite(fb, frame(EnemyAction::kHeadFast, static_cast<size_t>(e.side) - 1), x, floor, false,
                            palette);
            if (e.stage == 2) draw_sprite(fb, frame(EnemyAction::kEffect, 0), x, e.drop_y.to_int() - cam_y, false, palette);
            if (e.stage == 3) draw_sprite(fb, frame(EnemyAction::kHead, 0), x, floor, false, palette);
            continue;
        }
        if (k.style == EnemyStyle::kThrower) {
            // Legs and head; the pose says what the head, or the whole body, is doing.
            const auto frame = [&](EnemyAction action, size_t tick) -> const Frame& {
                const auto& list = set->actions[static_cast<size_t>(action)];
                return set->frames[list[tick % list.size()]];
            };
            const EnemyAction pose = static_cast<EnemyAction>(e.pose);
            const int palette = kEnemyBase + 16 * e.kind;
            if (pose == EnemyAction::kDie) {
                draw_sprite(fb, frame(pose, e.pose_age), x, y, e.right, palette);
                continue;
            }
            const bool fleeing = pose == EnemyAction::kWalkFast;
            draw_sprite(fb, frame(fleeing ? pose : EnemyAction::kWalk, pose == EnemyAction::kAttack ? 0 : e.age + (fleeing ? e.pose_age : 0u)),
                        x, y, e.right, palette);
            const Frame* head = nullptr;
            if (pose == EnemyAction::kAttack) {
                const auto& list = set->actions[static_cast<size_t>(pose)];
                head = &set->frames[list[std::min<size_t>(e.pose_age, list.size() - 1)]];
            } else if (pose == EnemyAction::kHurt) {
                head = &frame(pose, 0);
            } else {
                head = &frame(fleeing ? EnemyAction::kHeadFast : EnemyAction::kHead, fleeing ? e.pose_age : e.age);
            }
            draw_sprite(fb, *head, x, y - k.head_lift + (pose == EnemyAction::kHurt ? 4 : 0),
                        fleeing ? e.right : e.head_right, palette);
            continue;
        }
        if (k.style == EnemyStyle::kSplitter && e.stage == 0 && e.state == Enemy::State::kWalking) {
            const auto& cap = set->actions[static_cast<size_t>(EnemyAction::kAttack)];
            const size_t step = e.age / static_cast<uint32_t>(std::max(k.param[kSplitCapTicks], 1)) % 8;
            const auto& body = set->actions[static_cast<size_t>(EnemyAction::kWalk)];
            draw_sprite(fb, set->frames[body[e.age % body.size()]], x, y, false, kEnemyBase + 16 * e.kind);
            draw_sprite(fb, set->frames[cap[0]], x + k.param[kSplitCapX + step], y + k.param[kSplitCapY], false,
                        kEnemyBase + 16 * e.kind);
            continue;
        }
        if (k.style == EnemyStyle::kArcher && e.state == Enemy::State::kWalking) {
            const int palette = kEnemyBase + 16 * e.kind;
            const auto& body = set->actions[static_cast<size_t>(e.side != 0 ? EnemyAction::kWalkFast : EnemyAction::kWalk)];
            int pose = 0, until = k.param[kArcherPose];
            while (pose < 3 && e.timer > until) until += ++pose < 3 ? k.param[static_cast<size_t>(kArcherPose) + static_cast<size_t>(pose)] : 0;
            draw_sprite(fb, set->frames[body[static_cast<size_t>(pose) % body.size()]], x, y, e.right, palette);
            if (pose < 3) {  // the loaded arrow
                const size_t at = static_cast<size_t>(kArcherOffsets + 6 * e.side + 2 * pose);
                const int heading = k.param[static_cast<size_t>(kArcherDirs + 2 * e.side + (e.right ? 1 : 0))];
                const int32_t look = k.path[static_cast<size_t>(kArcherFrames + heading)];
                const auto& arrows = set->actions[static_cast<size_t>(EnemyAction::kEffect)];
                draw_sprite(fb, set->frames[arrows[static_cast<size_t>(look & 0xFF) % arrows.size()]],
                            x + (e.right ? -k.param[at] : k.param[at]), y + k.param[at + 1], look > 0xFF, palette);
            }
            continue;
        }
        if (k.style == EnemyStyle::kDropper && e.state == Enemy::State::kWalking && e.stage == 0) continue;  // not there
        fb.lighten = flash_hits && e.flash != 0 && k.style != EnemyStyle::kHead;  // heads have their own
        if (k.style != EnemyStyle::kWalker) {
            const auto& list = set->actions[e.pose % set->actions.size()];
            const bool once = e.pose == static_cast<uint8_t>(EnemyAction::kDie) ||
                              (k.style == EnemyStyle::kFlyer && e.pose == static_cast<uint8_t>(EnemyAction::kAttack));
            const size_t step = once
                                    ? std::min<size_t>(e.pose_age, list.size() - 1)
                                    : e.pose_age % list.size();
            if (k.style == EnemyStyle::kHead && e.state != Enemy::State::kDying)  // seen through the empty sockets
                draw_eyes(fb, level, world, art, e, k, static_cast<int>(list[step]) -
                          static_cast<int>(set->actions[static_cast<size_t>(EnemyAction::kWalk)][0]), x, y);
            if (k.style == EnemyStyle::kHead && e.state != Enemy::State::kDying && e.attack_timer != 0) {
                // A head that has been hit flashes: silver, and white two frames out of six (measured).
                const int since = k.param[kHeadFlash] - e.attack_timer;
                if (since % 6 == 1 || since % 6 == 2)
                    draw_solid(fb, set->frames[list[step]], x, y, e.right, kWhite);
                else
                    draw_sprite(fb, set->frames[list[step]], x, y, e.right, kFlashLine);
                continue;
            }
            const bool turned = k.style == EnemyStyle::kHead && e.state == Enemy::State::kDying && spin_mirrored(e.pose_age);
            draw_sprite(fb, set->frames[list[step]], x, y, e.right != turned, kEnemyBase + 16 * e.kind);
            continue;
        }
        EnemyAction action = e.pace != 0 ? EnemyAction::kWalkFast : EnemyAction::kWalk;
        size_t tick = e.age;
        const bool attacking = e.state == Enemy::State::kAttacking;
        if (attacking) {
            action = EnemyAction::kAttack;
            tick = 0;
        } else if (k.head_lift != 0 && e.state != Enemy::State::kDying) {
            if (e.stopped) action = EnemyAction::kHurt;
        } else if (e.state != Enemy::State::kWalking) {
            action = EnemyAction::kDie;
            tick = e.state == Enemy::State::kDying ? size_t{k.die_ticks} - e.timer : 0;
        }
        if (k.style == EnemyStyle::kWalker && k.param[kSideWidth] != 0) {
            const bool dying = e.state == Enemy::State::kDying;
            const auto& side = set->actions[static_cast<size_t>(dying ? EnemyAction::kEffect : EnemyAction::kAttack)];
            const size_t step = dying ? std::min<size_t>(size_t{k.die_ticks} - e.timer, side.size() - 1)
                                      : e.age % side.size();
            const Frame& part = set->frames[side[step]];
            draw_sprite(fb, part, x - k.param[kSideAt], y, false, kEnemyBase + 16 * e.kind);
            draw_sprite(fb, part, x + k.param[kSideAt], y, true, kEnemyBase + 16 * e.kind);
        }
        const auto& frames = set->actions[static_cast<size_t>(action)];
        const size_t at = action == EnemyAction::kDie ? std::min(tick, frames.size() - 1) : tick % frames.size();
        // Enemy art faces left.
        draw_sprite(fb, set->frames[frames[at]], x, y, e.right, kEnemyBase + 16 * e.kind);
        if (k.head_lift != 0 && e.state != Enemy::State::kDying) {
            const auto& head =
                set->actions[static_cast<size_t>(e.pace == 2 ? EnemyAction::kHeadFast : EnemyAction::kHead)];
            draw_sprite(fb, set->frames[head[e.age % head.size()]], x, y - k.head_lift + (e.stopped ? 2 : 0), e.right,
                        kEnemyBase + 16 * e.kind);
        }
        if (attacking) {
            const auto& effect = set->actions[static_cast<size_t>(EnemyAction::kEffect)];
            const size_t step = std::min<size_t>(size_t{k.attack_ticks} - e.timer, effect.size() - 1);
            draw_sprite(fb, set->frames[effect[step]], x + (e.right ? k.reach : -k.reach), y, e.right,
                        kEnemyBase + 16 * e.kind);
        }
    }
    fb.lighten = false;
    if (items == nullptr || items->actions.size() <= 16) return;
    for (const Enemy* e : bursts) {
        const auto& puff = items->actions[16];
        const size_t at = std::min<size_t>(static_cast<size_t>(level.enemy_kinds[e->kind].die_ticks - e->timer) / 2u, puff.size() - 1);
        draw_sprite(fb, items->frames[puff[at]], e->x.to_int() - cam_x, e->y.to_int() - cam_y, false,
                    kEnemyBase + 16 * e->kind);
    }
}

void draw_shots(Framebuffer& fb, const World& world, const EnemyArt& art, int cam_x, int cam_y) {
    for (const Shot& s : world.shots) {
        const int x = s.x.to_int() - cam_x, y = s.y.to_int() - cam_y;
        const SpriteSet* set = s.kind < art.size() && s.kind < kEnemyPalettes ? art[s.kind] : nullptr;
        if (set == nullptr || s.look == Shot::kPlain) {
            fb.fill_rect(x + s.box_x, y + s.box_y, s.box_w, s.box_h, kBolt);
            continue;
        }
        const auto& list = set->actions[s.look % set->actions.size()];
        const bool aimed = s.guide == 0 && s.look == static_cast<uint8_t>(EnemyAction::kHead);  // a flyer's bolt
        size_t step = s.guide == Shot::kArrow || s.guide == Shot::kEyeball || aimed ? s.frame : s.age;
        if (s.guide == Shot::kSpit || s.guide == Shot::kPeek) step = std::min(step, list.size() - 1);
        draw_sprite(fb, set->frames[list[step % list.size()]], x, y, s.mirrored, kEnemyBase + 16 * s.kind);
    }
}

// Bits of turrets, flying machines, splitters and eggs, in the art of what they came from.
void draw_chips(Framebuffer& fb, const World& world, const EnemyArt& art, int cam_x, int cam_y) {
    for (const Chip& c : world.chips) {
        const SpriteSet* set = c.art < art.size() && c.art < kEnemyPalettes ? art[c.art] : nullptr;
        if (set == nullptr) continue;
        const auto& list = set->actions[static_cast<size_t>(EnemyAction::kChips)];
        // A shell changes its picture at its first bounce; the splash of an egg is two pictures of 3 frames.
        const size_t at = c.kind == Chip::Kind::kShell ? (c.hits != 0 ? 1 : 0)
                          : c.kind == Chip::Kind::kSplash ? c.age
                          : c.kind == Chip::Kind::kLeaf   ? list.size() - 1
                                                          : 0;
        draw_sprite(fb, set->frames[list[std::min(at, list.size() - 1)]], c.x.to_int() - cam_x, c.y.to_int() - cam_y,
                    c.mirrored, kEnemyBase + 16 * c.art);
    }
}

// What the helmet powers send out: the art of the player's helmet file when it has some, else the box.
// The skull of helmet 5 and the wave and beam of helmet 4, from items.wss. The skull and the wave take the level's
// colour line, the beam the player's.
bool draw_thrown(Framebuffer& fb, const World& world, const Attack& a, const SpriteSet* items, int cam_x, int cam_y) {
    if (items == nullptr || items->actions.size() <= 21) return false;
    const auto put = [&](size_t action, size_t frame, int x, int y, int base) {
        const auto& list = items->actions[action];
        if (frame < list.size()) draw_sprite(fb, items->frames[list[frame]], x, y, a.mirrored, base);
    };
    const int x = a.x.to_int() - cam_x, y = a.y.to_int() - cam_y;
    if (a.kind == Attack::Kind::kToss) {
        put(18, static_cast<size_t>(a.age / 7 % 2), x, y, kSpriteBase);  // the player's colour line
        return true;
    }
    if (a.age == 0) return false;
    const int s = a.age - 1;  // the original's frame number
    if (a.kind == Attack::Kind::kWave) {
        const size_t wide = static_cast<size_t>(std::min(s, 2)) * 3;
        int at = s < 2 ? world.y.to_int() - 23 - cam_y : y;
        put(19, wide, x, at, 0);
        at += 8;
        for (int i = 0; i < std::max(1, s / 2); ++i, at += 8) put(19, wide + 1, x, at, 0);
        if (s > 2 && (s & 1) != 0) {
            put(19, wide + 1, x, at - 4, 0);
            at += 4;
        }
        put(19, wide + 2, x, at, 0);
        return true;
    }
    const int ahead = a.mirrored ? -18 : 18;
    const int px = world.x.to_int() - cam_x + ahead, py = world.y.to_int() - 15 - cam_y;
    if (s < 4) {
        put(20, static_cast<size_t>(s), px, py, kSpriteBase);
        return true;
    }
    const int k = s - 2;
    // drawn from its near edge: mirrored pictures lie to the left of where they are put
    const int near = px + (a.mirrored ? -12 * k : 12 * k);
    int at = py - 6 * k - 16;
    put(21, 0, near, at, kSpriteBase);
    at += 16;
    int left = 3 * k + 2;  // in fours of pixels
    for (; left >= 8; left -= 8, at += 32) put(21, 1, near, at, kSpriteBase);
    if (left != 0) {
        at += 4 * (left - 8);
        put(21, 1, near, at, kSpriteBase);
        at += 32;
    }
    put(21, 2, near, at, kSpriteBase);
    return true;
}

// The gems of the diamond power of both players; `behind` draws the small ones of the rings, which pass behind.
void draw_gems(Framebuffer& fb, const World& world, const SpriteSet* items, int cam_x, int cam_y, bool behind) {
    if (items == nullptr || items->actions.size() <= 28) return;
    const auto& gems = items->actions[27];    // seven sizes, four pictures in turn
    const auto& gifts = items->actions[28];  // a hit point, then the life turning, tick by tick
    const auto draw = [&](const Player& p) {
        const GemEffect effect = gem_effect(p.diamond_power);
        const bool rings = effect == GemEffect::kShield || effect == GemEffect::kSlow;
        for (const Gem& g : p.diamond_power.gems) {
            if (g.size < 0 || (rings && g.size < 3) != behind) continue;
            const size_t id = g.size == kGemHealth ? gifts[0]
                              : g.size == kGemLife ? gifts[1 + world.frame % (gifts.size() - 1)]
                                                   : gems[(world.frame / 6 % 4) * 7 + static_cast<size_t>(g.size)];
            draw_sprite(fb, items->frames[id], g.x.to_int() - cam_x, g.y.to_int() - cam_y, false, 0);
        }
    };
    draw(world);
    if (world.partner && world.bubble[1] == 0) draw(*world.partner);
}

void draw_attacks(Framebuffer& fb, const World& world, const SpriteSet* sprites, const SpriteSet* items, int cam_x,
                  int cam_y) {
    for (const Attack& a : world.attacks) {
        if (a.kind == Attack::Kind::kStrike) continue;  // only a box that hurts, nothing to see
        if (a.kind == Attack::Kind::kPuff) {
            if (items != nullptr && items->actions.size() > 16) {
                const auto& puff = items->actions[16];
                draw_sprite(fb, items->frames[puff[a.age / 2u % puff.size()]], a.x.to_int() - cam_x, a.y.to_int() - cam_y,
                            false, 0);
            }
            continue;
        }
        const int x = a.x.to_int() - cam_x, y = a.y.to_int() - cam_y;
        const bool thrown = a.kind == Attack::Kind::kToss || a.kind == Attack::Kind::kWave || a.kind == Attack::Kind::kBeam;
        if (thrown && draw_thrown(fb, world, a, items, cam_x, cam_y)) continue;  // without its picture: the box
        const PowerAction look = a.kind == Attack::Kind::kSweep ? PowerAction::kSweep : PowerAction::kBolt;
        const size_t slot = size_t{kActions} + static_cast<size_t>(look);
        if (sprites == nullptr || sprites->actions.size() <= slot || a.kind == Attack::Kind::kToss ||
            a.kind == Attack::Kind::kWave || a.kind == Attack::Kind::kBeam) {
            if (a.kind != Attack::Kind::kSweep) fb.fill_rect(x + a.box_x, y + a.box_y, a.box_w, a.box_h, kBolt);
            continue;
        }
        const auto& list = sprites->actions[slot];
        const size_t at = a.kind == Attack::Kind::kSweep ? std::min<size_t>(a.age, list.size() - 1) : a.age % list.size();
        draw_sprite(fb, sprites->frames[list[at]], x, y, a.mirrored, kSpriteBase);
    }
}

void draw_item(Framebuffer& fb, const SpriteSet& set, size_t action, unsigned step, int x, int y, int base) {
    const auto& frames = set.actions[action];
    draw_sprite(fb, set.frames[frames[step % frames.size()]], x, y, false, base);
}

// The colours of a counter's diamond; null: the level's, as in a game of one.
const uint8_t* gem_of(bool two, bool second) { return !two ? nullptr : second ? kBlueGem : kGreenGem; }

// A diamond's picture with its origin at (x, y), in the colours `gem`.
void draw_diamond(Framebuffer& fb, const Frame& f, int x, int y, const uint8_t* gem) {
    if (gem == nullptr) return draw_sprite(fb, f, x, y, false, 0);
    Frame own = f;
    for (uint8_t& v : own.pixels)
        if (v >= 7 && v <= 10) v = gem[v - 7];
    draw_sprite(fb, own, x, y, false, 0);
}

// Where a diamond taken or bursting makes for, as an origin for `f`: the counter's picture. With two, each counter has
// its row, level with the hit points of who it belongs to.
std::pair<int, int> diamond_counter(const Framebuffer& fb, const Frame& f, bool two, bool second) {
    const int right = fb.width() - kDefaultWidth;
    if (!two) return {294 + right, 48};
    return {292 + right - f.left - f.width / 2, (second ? 44 : 34) - f.top - f.height / 2};
}

// Score and diamond bursts: pieces fly out for 8 frames, hang, and at 88 leave: the digits of "10000" to the left, the
// diamonds to the counter (0x10A90, 0x108CA). Where they are follows from the age alone.
void draw_burst(Framebuffer& fb, const Item& it, const SpriteSet& set, int cam_x, int cam_y, bool two) {
    const bool score = (it.kind & kItemKind) == kContentScore, second = (it.kind & kItemForPartner) != 0;
    // where each diamond is 8 frames after leaving (0x10A52): a column of four, then a diamond shape of six
    static constexpr int kOut[10][2] = {{-20, -36}, {-20, -27}, {-20, -18}, {-20, -9}, {6, -36},
                                        {-4, -28},  {16, -28},  {-4, -16},  {16, -16}, {6, -8}};
    for (int i = 0; i < (score ? 5 : 10); ++i) {
        const int t = it.age - (score ? i * 6 : i < 4 ? i : i + 20);
        if (t < 0 || (!score && t >= 120)) continue;
        const int out = std::min(t, 8);
        const int vx = score ? -16 + 8 * i : kOut[i][0], vy = score ? -20 : kOut[i][1];  // pixels in the 8 frames
        int x = it.x.to_int() - cam_x + vx * out / 8, y = it.y.to_int() - cam_y + vy * out / 8;
        if (score) {
            if (t >= 88) x -= 6 * (t - 88);
            draw_item(fb, set, i == 0 ? 4 : 5, it.age, x, y, 0);
            continue;
        }
        const auto& frames = set.actions[kSmallDiamond];
        const Frame& picture = set.frames[frames[it.age % frames.size()]];
        if (t >= 88) {
            const auto [tx, ty] = diamond_counter(fb, picture, two, second);
            x += (tx - x) * (t - 87) / 32;
            y += (ty - y) * (t - 87) / 32;
        }
        draw_diamond(fb, picture, x, y, gem_of(two, second));
    }
}

// Timed blocks on their way out or back: a small picture over each cell (tiles 0x24A and 0x24E, sprite of 0xF9CC).
// The advancing wall: a column of its picture, anchored to the level, over everything but the status bar.
void draw_wall(Framebuffer& fb, const Level& level, const World& world, int cam_x, int cam_y) {
    if (level.wall == 0) return;
    constexpr int size = Level::kWallSize;
    const int left = world.wall_x.to_int() + (level.wall == 2 ? 0x110 + fb.width() - kDefaultWidth : 0) - cam_x;
    if (left >= fb.width() || left + size <= 0) return;
    const uint8_t* picture = level.wall_pictures.data() +
                             static_cast<size_t>(world.frame / 5 % Level::kWallPictures) * size * size;
    for (int y = 0; y < fb.height(); ++y) {
        const int row = (y + cam_y) % size;
        for (int x = 0; x < size; ++x) {
            const uint8_t v = picture[row * size + (level.wall == 2 ? size - 1 - x : x)];
            if (v != 0 && left + x >= 0 && left + x < fb.width())
                fb.set_pixel(left + x, y, static_cast<uint8_t>(16 + v));
        }
    }
}

// The goal: the foot of the pole and the waving cloth above it (0xBFA6), in the level's first colour line.
void draw_flag(Framebuffer& fb, const Level& level, const SpriteSet* items, int x, int y) {
    constexpr size_t kCloth = 25, kFoot = 26;
    if (items == nullptr || items->actions.size() <= kFoot) {
        fb.fill_rect(x - 1, y - 16, 2, 32, kFlagPole);
        fb.fill_rect(x + 1, y - 16, 12, 9, kFlagCloth);
        return;
    }
    const auto& cloth = items->actions[kCloth];
    draw_sprite(fb, items->frames[items->actions[kFoot][0]], x, y, false, 0);
    draw_sprite(fb, items->frames[cloth[level.scenery_frame % cloth.size()]], x, y, false, 0);
}

void draw_timed(Framebuffer& fb, const Level& level, const ItemArt& art, int cam_x, int cam_y) {
    if (art[0] == nullptr) return;
    for (const TimedBlocks& t : level.timed) {
        if ((t.state & 0x8000u) == 0) continue;
        for (const TimedCell& cell : t.cells) {
            const int x = static_cast<int>(cell.cell % static_cast<uint32_t>(level.width)) * kBlockSize - cam_x;
            const int y = static_cast<int>(cell.cell / static_cast<uint32_t>(level.width)) * kBlockSize - cam_y;
            if (x > -kBlockSize && y > -kBlockSize && x < fb.width() && y < fb.height())
                draw_item(fb, *art[0], (t.state & 1u) != 0 ? 7 : 8, 0, x, y, 0);
        }
    }
}

// The platforms outside the block map: their own sprites (0x2444), in front of the blocks.
void draw_platforms(Framebuffer& fb, const Level& level, int cam_x, int cam_y) {
    for (const Platform& p : level.platforms) {
        if (!p.solid()) continue;
        const int ox = p.x.to_int() - cam_x, oy = p.y.to_int() - cam_y - (p.shape == 0 ? 2 : 0);
        if (ox >= fb.width() || oy >= fb.height() || ox + p.pixel_width() <= 0 || oy + p.height * kBlockSize <= 0)
            continue;
        const auto draw = [&](int picture, int dx, int dy) {
            const auto& block = level.blocks[p.blocks[picture]];
            for (int q = 0; q < 4; ++q)
                draw_cell(fb, level, block[static_cast<size_t>(q)], ox + dx + (q & 1) * 8, oy + dy + (q >> 1) * 8);
        };
        const auto part = [](int at, int count) { return at == 0 ? 0 : at == count - 1 ? 2 : 1; };
        for (int c = 0; c < p.width; ++c) {
            if (p.shape == 0) {
                draw(0, c * kBlockSize, 0);
                draw(1, c * kBlockSize, kBlockSize);
                continue;
            }
            for (int r = 0; r < (p.shape == 2 ? 1 : p.height); ++r)
                draw(p.shape == 2 ? part(c, p.width) : p.shape == 4 ? part(r, p.height) : 0, c * kBlockSize, r * kBlockSize);
        }
    }
}

// Sliding blocks, and the shards of shooting ones (tiles 0x295 and 0x296).
void draw_loose(Framebuffer& fb, const Level& level, const ItemArt& art, int cam_x, int cam_y) {
    for (const Slide& s : level.slides) {
        const auto& block = level.blocks[s.picture];
        for (int q = 0; q < 4; ++q)
            draw_cell(fb, level, block[static_cast<size_t>(q)], s.x - cam_x + (q & 1) * 8, s.y - cam_y + (q >> 1) * 8);
    }
    for (const Spiker& s : level.spikers) {
        const int stage = s.state >= 1 && s.state <= 5 ? s.state - 1 : s.state == 6 ? 0 : -1;
        if (stage < 0 || level.spike_pictures.empty()) continue;
        const int ox = static_cast<int>(s.cell % static_cast<uint32_t>(level.width)) * kBlockSize - cam_x;
        const int oy = static_cast<int>(s.cell / static_cast<uint32_t>(level.width)) * kBlockSize - cam_y;
        static constexpr int kSide[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
        for (int side = 0; side < 4; ++side) {
            if ((s.sides & (1 << side)) == 0) continue;
            const auto& block = level.blocks[level.spike_pictures[static_cast<size_t>(stage * 4 + side)]];
            for (int q = 0; q < 4; ++q)
                draw_cell(fb, level, block[static_cast<size_t>(q)], ox + kSide[side][0] * kBlockSize + (q & 1) * 8,
                          oy + kSide[side][1] * kBlockSize + (q >> 1) * 8);
        }
    }
    for (const Shard& p : level.shards) {
        if (art[0] != nullptr)
            draw_item(fb, *art[0], 9u + p.dir, 0, p.x - cam_x, p.y - cam_y, 0);
        else
            fb.fill_rect(p.x - cam_x - 2, p.y - cam_y - 2, 4, 4, kBolt);
    }
}

// Broken blocks: what is left of one, then its fragments. A group is gone once the last of the five (the one the
// original checks, 0x2A94) is off the screen.
void draw_debris(Framebuffer& fb, const Level& level, const SpriteSet* set, int cam_x, int cam_y) {
    if (set == nullptr || set->actions.size() <= 24) return;
    for (const Debris& d : level.debris) {
        if (d.age < debris_hold(d)) {
            draw_item(fb, *set, d.ice ? 23 : 22, 0, d.x - cam_x, d.y - cam_y, 0);
            continue;
        }
        const int steps = d.age - debris_hold(d) + 1;
        int x = 0, y = 0;
        debris_piece(d, kDebrisPieces - 1, steps, x, y);
        if (x - cam_x < 0 || x - cam_x >= fb.width() || y - cam_y < -100 || y - cam_y >= fb.height()) continue;
        for (int piece = 0; piece < kDebrisPieces; ++piece) {
            debris_piece(d, piece, steps, x, y);
            draw_item(fb, *set, 24, 0, x - cam_x, y - cam_y, 0);
        }
    }
}

// The pictures over changing blocks: what is left of a crumbled one, and a countdown's shaking copy, digits, flash
// and lid.
void draw_block_shows(Framebuffer& fb, const Level& level, const SpriteSet* set, int cam_x, int cam_y) {
    if (set == nullptr || set->actions.size() <= 17) return;
    const auto column = [&](uint32_t cell) { return static_cast<int>(cell % static_cast<uint32_t>(level.width)) * kBlockSize - cam_x; };
    const auto row = [&](uint32_t cell) { return static_cast<int>(cell / static_cast<uint32_t>(level.width)) * kBlockSize - cam_y; };
    for (const Crumble& c : level.crumbling)
        if ((c.age & 1) != 0) draw_item(fb, *set, 13, 0, column(c.block.cell) + 4, row(c.block.cell) + 4, 0);
    for (const BlockShow& s : level.shows) {
        if (s.kind != BlockShow::Kind::kCount) continue;
        const int x = column(s.block.cell), y = row(s.block.cell);
        const int digits = s.age - kCountShake;
        if (digits < 0) {
            draw_item(fb, *set, 14, 0, x, y + count_shake_offset(s.age), 0);
        } else if (digits < 10 * kCountDigit) {
            draw_item(fb, *set, 15, static_cast<unsigned>(digits / kCountDigit), x + 4, y + 7, 0);
        } else {
            const int t = digits - 10 * kCountDigit;
            draw_item(fb, *set, 16, t < 4 ? 0 : t < 10 ? 1 : t < 20 ? 2 : 3, x + 8, y + 8, 0);
        }
    }
    for (const Lid& lid : level.lids) draw_item(fb, *set, 17, 0, lid.x - cam_x, (lid.y >> 16) - cam_y, 0);
}

// The flash over a box that has just been opened, one block above it.
void draw_puffs(Framebuffer& fb, const Level& level, const SpriteSet* set, int cam_x, int cam_y) {
    if (set == nullptr || set->actions.size() <= 16) return;
    for (const BlockShow& s : level.shows) {
        if (s.kind != BlockShow::Kind::kPuff) continue;
        const int x = static_cast<int>(s.block.cell % static_cast<uint32_t>(level.width)) * kBlockSize + 8 - cam_x;
        const int y = static_cast<int>(s.block.cell / static_cast<uint32_t>(level.width)) * kBlockSize - 8 - cam_y;
        draw_item(fb, *set, 16, s.age < 4 ? 0 : s.age < 10 ? 1 : s.age < 20 ? 2 : 3, x, y, 0);
    }
}

// Without its picture a pick-up is a box, coloured by what it is.
void draw_items(Framebuffer& fb, const World& world, const ItemArt& art, int cam_x, int cam_y) {
    for (const Item& it : world.items) {
        // nothing of a burst shows before its box has finished bouncing
        const uint8_t kind = it.kind & kItemKind;
        const bool burst = kind == kContentScore || kind == kContentDiamonds;
        if (item_blinks(it) || (it.wait > 0 && burst)) continue;
        const int x = it.x.to_int() - cam_x, y = it.y.to_int() - cam_y;
        if ((it.kind & kItemKind) >= kContentTaken) {  // over the screen, not the level: to its counter
            const bool life = kind == kContentTakenLife, clock = kind == kContentTakenTime;
            const bool diamond = !life && !clock, second = (it.kind & kItemForPartner) != 0;
            int tx = clock ? 56 : 295 + fb.width() - kDefaultWidth, ty = 31;
            const Frame* picture = nullptr;
            if (art[0] != nullptr) {
                const auto& frames = art[0]->actions[life ? 1u : clock ? 2u : 0u];
                picture = &art[0]->frames[frames[it.age % frames.size()]];
            }
            if (diamond) {
                std::tie(tx, ty) = picture != nullptr
                                       ? diamond_counter(fb, *picture, world.partner.has_value(), second)
                                       : std::pair<int, int>{294 + fb.width() - kDefaultWidth, second ? 44 : 48};
            }
            const int t = std::min<int>(it.age, kTakenFlight - 1);
            const int sx = it.x.to_int() + (tx - it.x.to_int()) * t / (kTakenFlight - 1);
            const int sy = it.y.to_int() + (ty - it.y.to_int()) * t / (kTakenFlight - 1);
            if (picture != nullptr)
                draw_diamond(fb, *picture, sx, sy, diamond ? gem_of(world.partner.has_value(), second) : nullptr);
            else
                fb.fill_rect(sx - 6, sy - 13, 12, 12, kItemDiamond);
            continue;
        }
        const bool helmet = kind >= kContentFirstHelmet && kind <= kContentLastHelmet;
        if (helmet) {
            const int n = kind - kContentFirstHelmet;  // 0..8
            const size_t file = n < 4 ? 1 : 2;
            if (art[file] != nullptr) {
                draw_item(fb, *art[file], static_cast<size_t>(n < 4 ? n : n - 4), 0, x, y,
                          (it.kind & kItemForPartner) != 0 ? kPartnerLying : kHelmetItemBase + 16 * static_cast<int>(file - 1));
                continue;
            }
        } else if (art[0] != nullptr) {
            if (burst)
                draw_burst(fb, it, *art[0], cam_x, cam_y, world.partner.has_value());
            else if (it.kind >= 11 && it.kind <= 13)
                draw_item(fb, *art[0], it.kind - 10u, it.age, x, y, 0);
            else
                draw_item(fb, *art[0], 0, it.age, x, y, 0);
            continue;
        }
        const uint8_t colour = helmet                        ? kItemHelmet
                               : kind == kContentScore       ? kItemScore
                               : it.kind >= 11 && it.kind <= 13 ? kItemOther
                                                             : kItemDiamond;
        fb.fill_rect(x - 6, y - 13, 12, 12, colour);
    }
}

int draw_number(Framebuffer& fb, int x, int y, uint32_t value) {
    const std::string text = std::to_string(value);
    return draw_text(fb, x, y, text.c_str(), kHudText);
}

// A status bar picture at (x, y), in the level's first colour line. `slide` moves it towards its side of the picture.
void draw_hud_picture(Framebuffer& fb, const SpriteSet& hud, size_t n, int x, int y, int slide) {
    draw_sprite(fb, hud.frames[n], x < fb.width() / 2 ? x - slide : x + slide, y, false, 0);
}

// The original's status bar (0x1427C, 0xBD0A-0xBFA4): the time top left, lives and diamonds top right, the hit points
// below the time. Under 30 seconds the seconds hang over the player's head instead.
void draw_status_bar(Framebuffer& fb, const Level& level, const World& world, const SpriteSet& hud, int slide,
                     const ItemArt& art) {
    const auto put = [&](size_t n, int x, int y) { draw_hud_picture(fb, hud, n, x, y, slide); };
    const auto digit = [&](uint32_t d, int x, int y) { put(kHudDigit + d % 10, x, y); };
    const uint32_t seconds = (world.time_left + 59) / 60;
    if (seconds >= 30) {
        digit(std::min(seconds / 60, 9u), 16, 16);
        put(kHudColon, 24, 16);
        digit(seconds % 60 / 10, 29, 16);
        digit(seconds % 60, 37, 16);
    } else {
        const int x = world.x.to_int() - world.camera_x.to_int();
        const int y = world.y.to_int() - world.camera_y.to_int() - 44;
        digit(seconds / 10, x - 7, y);
        digit(seconds, x + 1, y);
    }

    // With two, each row says whose it is: the first player's a little higher, the second's under it.
    const bool two = world.partner.has_value();
    const int row = two ? 30 : 36, left = two ? 27 : 16;
    const auto label = [&](const char* who, int x, int y) {  // x: slid already
        draw_text(fb, x + 1, y + 2, who, kPlayerOutline);  // its shadow
        draw_text(fb, x, y + 1, who, kWhite);
    };
    const int full = std::clamp(world.health, 0, max_health(world, level));
    for (int i = 0; i < max_health(world, level); ++i)
        put(i < full ? kHudPoint : kHudPointLost, left + 8 * i, row);
    if (two) {
        const Player& other = *world.partner;
        const int most = max_health(other, level);
        label("P1", 16 - slide, row);
        label("P2", 16 - slide, row + 10);
        for (int i = 0; i < most; ++i) {
            const bool there = i < std::clamp(other.health, 0, most);
            const Frame& point = hud.frames[there ? kHudPoint : kHudPointLost];
            const auto at = [&](int x, int y) {
                return x < 0 || y < 0 || x >= point.width || y >= point.height
                           ? 0
                           : static_cast<int>(point.pixels[static_cast<size_t>(y * point.width + x)]);
            };
            for (int y = 0; y < point.height; ++y)
                for (int x = 0; x < point.width; ++x) {
                    int c = at(x, y);
                    if (c == 0) continue;
                    if (!at(x - 1, y) || !at(x + 1, y) || !at(x, y - 1) || !at(x, y + 1))
                        c = y < point.height / 2 ? kPointGold : kPointGoldShade;
                    else if (there)
                        c = point_red(c % 16);
                    fb.set_pixel(left + 8 * i + point.left + x - slide, row + 10 + point.top + y, static_cast<uint8_t>(c));
                }
        }
    }

    // a single digit is followed by "x"; these keep to the right side of the picture
    const int right = fb.width() - kDefaultWidth;
    const auto count = [&](int value, int y) {
        const uint32_t n = static_cast<uint32_t>(std::clamp(value, 0, 99));
        digit(n < 10 ? n : n / 10, 272 + right, y);
        if (n < 10) put(kHudTimes, 280 + right, y);
        else digit(n, 280 + right, y);
    };
    count(world.lives, 16);
    const auto icon = [&](size_t action, int x, int y) {
        const auto& ticks = hud.actions[action];
        put(ticks[level.scenery_frame % ticks.size()], x, y);
    };
    icon(0, 289 + right, 13);
    if (!two) {
        count(world.diamonds, 36);
        icon(1, 288 + right, 34);
        return;
    }
    // A counter each, level with that player's hit points: the first's where theirs are, the second's under it.
    for (const bool second : {false, true}) {
        const int y = second ? row + 10 : row;
        count(second ? world.partner->diamonds : world.diamonds, y);
        label(second ? "P2" : "P1", 258 + right + slide, y);
        if (art[0] != nullptr && art[0]->actions.size() > kSmallDiamond) {
            const auto& ticks = art[0]->actions[kSmallDiamond];
            const Frame& f = art[0]->frames[ticks[level.scenery_frame % ticks.size()]];
            draw_diamond(fb, f, 292 + right + slide - f.left - f.width / 2, y + 4 - f.top - f.height / 2, gem_of(true, second));
        } else {
            fb.fill_rect(289 + right + slide, y + 1, 6, 6, gem_of(true, second)[3]);
        }
    }
}

// Without the original's pictures: diamonds, lives and the helmet number, top left under the hit points.
void draw_hud(Framebuffer& fb, const World& world) {
    int x = 4;
    fb.fill_rect(x, 14, 5, 5, kItemDiamond);
    x = draw_number(fb, x + 7, 14, static_cast<uint32_t>(world.diamonds)) + 4;
    if (world.partner) {
        fb.fill_rect(x, 14, 5, 5, kBlueGem[3]);
        x = draw_number(fb, x + 7, 14, static_cast<uint32_t>(world.partner->diamonds)) + 4;
    }
    fb.fill_rect(x, 14, 5, 5, kHealth);
    x = draw_number(fb, x + 7, 14, static_cast<uint32_t>(world.lives)) + 4;
    fb.fill_rect(x, 14, 5, 5, kItemHelmet);
    draw_number(fb, x + 7, 14, world.helmet);

    // time left, top right
    const uint32_t seconds = (world.time_left + 59) / 60;
    const std::string time = std::to_string(seconds / 60) + (seconds % 60 < 10 ? ":0" : ":") + std::to_string(seconds % 60);
    draw_text(fb, fb.width() - 4 - text_width(time.c_str(), 1), 4, time.c_str(), seconds < 30 ? kHealth : kHudText);
}

}  // namespace

Palette level_palette(const Level& level, const SpriteSet* sprites, const EnemyArt& enemies, const ItemArt& items) {
    Palette pal;
    for (size_t i = 0; i < level.palette.size(); ++i)
        pal.colors[i] = Rgb{level.palette[i].r, level.palette[i].g, level.palette[i].b};
    pal.colors[kPlayerOutline] = Rgb{0, 0, 0};
    pal.colors[kPlayerBody] = Rgb{255, 219, 0};
    pal.colors[kPlayerEye] = Rgb{255, 255, 255};
    pal.colors[kSpawnMarker] = Rgb{255, 0, 255};
    pal.colors[kFlagPole] = Rgb{230, 230, 230};
    pal.colors[kFlagCloth] = Rgb{220, 40, 40};
    pal.colors[kHealth] = Rgb{240, 60, 60};
    pal.colors[kBolt] = Rgb{255, 240, 120};
    pal.colors[kItemDiamond] = Rgb{80, 220, 255};
    static constexpr Rgb kBlue[4] = {{0, 36, 255}, {0, 72, 255}, {36, 109, 255}, {72, 218, 255}};
    static constexpr Rgb kGreen[4] = {{72, 0, 0}, {0, 109, 0}, {0, 182, 72}, {72, 255, 72}};
    for (int i = 0; i < 4; ++i) {
        pal.colors[kBlueGem[i]] = kBlue[i];
        pal.colors[kGreenGem[i]] = kGreen[i];
    }
    pal.colors[kItemScore] = Rgb{255, 200, 0};
    pal.colors[kItemHelmet] = Rgb{255, 120, 40};
    pal.colors[kItemOther] = Rgb{200, 200, 200};
    pal.colors[kHudText] = Rgb{255, 255, 255};
    for (int i = 0; i < 2; ++i)
        if (items[static_cast<size_t>(i + 1)] != nullptr)
            set_colours(pal, kHelmetItemBase + 16 * i, *items[static_cast<size_t>(i + 1)]);
    if (sprites != nullptr) set_colours(pal, kSpriteBase, *sprites);
    for (size_t i = 0; i < enemies.size() && i < kEnemyPalettes; ++i)
        if (enemies[i] != nullptr) set_colours(pal, kEnemyBase + 16 * static_cast<int>(i), *enemies[i]);
    return pal;
}

// The frames of the player's movement: on a slope the last two lists of the file, where it has them.
const std::vector<uint16_t>& movement_cycle(const SpriteSet& sprites, const World& world) {
    const size_t n = sprites.actions.size();
    if (world.action < kActions) return sprites.actions[world.action];
    if (n != size_t{kPlayerActions} && n != size_t{kHelmetActions}) return sprites.actions[static_cast<size_t>(Action::kWalk)];
    return sprites.actions[n - kSlopeActions + (world.action - static_cast<size_t>(Action::kSlopeUp)) % kSlopeActions];
}

// Helmets 1 and 5 are two sprites: the board's rider and the flame behind it, the tank and its gunner.
void draw_mounted(Framebuffer& fb, const Level& level, const World& world, const SpriteSet& sprites, int px, int py) {
    const auto list = [&](PowerAction a) -> const auto& {
        return sprites.actions[size_t{kActions} + static_cast<size_t>(a)];
    };
    const auto put = [&](int frame) {
        if (world.flipped)
            draw_turned(fb, sprites.frames[static_cast<size_t>(frame)], px,
                        py + 1 - standing_height(level.physics, world.helmet), !world.facing_left, 2, kSpriteBase);
        else
            draw_sprite(fb, sprites.frames[static_cast<size_t>(frame)], px, py, world.facing_left, kSpriteBase);
    };
    const auto& cycle = movement_cycle(sprites, world);
    if (world.helmet == 1) {
        if (world.flipping != 0) {  // no flame while it turns over
            const auto& turn = list(PowerAction::kSpin);
            put(turn[std::min<size_t>(world.flipping >> 3u, turn.size() - 1)]);
            return;
        }
        const auto& flame = list(PowerAction::kToss);
        const unsigned phase = (world.spin_phase * 2u) & 0xFFu;
        put(flame[phase < 0x55 ? 0 : phase < 0xAA ? 1 : 2]);
        const auto& ride = list(PowerAction::kExtra);
        put(world.crouching ? cycle[(world.anim_phase >> 8) % cycle.size()] : ride[world.frame % ride.size()]);
        return;
    }
    const auto& duck = list(PowerAction::kPoseStrike);
    const auto& flag = list(PowerAction::kToss);
    int gunner = flag[world.on_ground ? 0 : (world.anim_phase >> 8u) % flag.size()];
    if ((world.spin_phase & 0xFF) != 0)
        gunner = duck[0];
    else if ((world.spin_phase & 0x100) != 0)
        gunner = duck[1];
    else if (world.pose != 0 && duck.size() > 2)
        gunner = duck[2];  // firing (0x8BD2)
    put(gunner);
    const auto& tank = list(PowerAction::kExtra);
    int body = tank[(world.anim_phase >> 8u) % tank.size()];
    if (world.pose != 0 && world.pose_age >= kPowerLag) {
        const auto& pose = sprites.actions[size_t{kActions} + world.pose - 1];
        body = pose[std::min<size_t>(world.pose_age - kPowerLag, pose.size() - 1)];
    }
    put(body);
}

void draw_player(Framebuffer& fb, const Level& level, const World& world, const SpriteSet* sprites,
                 const ItemArt& items) {
    const int cam_x = world.camera_x.to_int();
    const int cam_y = world.camera_y.to_int();
    const int px = world.x.to_int() - cam_x;
    // world.y is the floor line, one below the feet; the pictures hang from the original's y, their last row
    const int py = world.y.to_int() - 1 - cam_y;
    int change_helmet = 0;
    const ChangeStep* change = change_step(world, level, change_helmet);
    if (world.dying == 1 && change == nullptr && sprites != nullptr && sprites->actions.size() > size_t{kActions} + 1) {
        const auto& death = sprites->actions[size_t{kActions} + 1];  // of the file without a helmet
        draw_sprite(fb, sprites->frames[death[0]], px, py, world.facing_left, kSpriteBase);
    } else if (change != nullptr && sprites != nullptr) {
        // The caller passes the sprite file the step asks for (see change_step).
        const size_t action = size_t{kActions} + ((change->flags & 1) != 0 ? size_t{kPowerActions} : 0);
        if (action < sprites->actions.size()) {
            const auto& frames = sprites->actions[action];
            draw_sprite(fb, sprites->frames[frames[change->frame % frames.size()]], px, py, world.facing_left, kSpriteBase);
        }
        if ((change->flags & 2) != 0 && change_helmet >= 1 && change_helmet <= 9) {
            const int n = change_helmet - 1;
            const size_t file = n < 4 ? 1 : 2;
            if (items[file] != nullptr) {
                // it faces as the player does, the other way round for helmets 3, 6 and 7 (0x7DB6)
                const bool other = change_helmet == 3 || change_helmet == 6 || change_helmet == 7;
                const auto& list = items[file]->actions[static_cast<size_t>(n < 4 ? n : n - 4)];
                draw_sprite(fb, items[file]->frames[list[0]], px, py - 14, world.facing_left != other,
                            kHelmetItemBase + 16 * static_cast<int>(file - 1));
            }
        }
    } else if (sprites != nullptr && world.hoisting != 0 && world.helmet == 0 &&
               sprites->actions.size() > size_t{kActions} + 2) {
        // Hauling onto a ledge: he is up there already, the pictures climb there (only in the file without a helmet).
        const auto& haul = sprites->actions[size_t{kActions} + 2];
        const size_t left = std::min<size_t>(world.hoisting, haul.size());
        draw_sprite(fb, sprites->frames[haul[haul.size() - left]], px, py, world.facing_left, kSpriteBase);
    } else if (sprites != nullptr && (world.helmet == 1 || world.helmet == 5) &&
               sprites->actions.size() > size_t{kActions} + static_cast<size_t>(PowerAction::kExtra)) {
        draw_mounted(fb, level, world, *sprites, px, py);
    } else if (sprites != nullptr && world.spinning && !world.on_ground &&
               sprites->actions.size() > size_t{kActions} + static_cast<size_t>(PowerAction::kSpin)) {
        // The spin of helmet 2 replaces the jump and fall frames.
        const auto& spin = sprites->actions[size_t{kActions} + static_cast<size_t>(PowerAction::kSpin)];
        draw_sprite(fb, sprites->frames[spin[(world.spin_phase >> 8u) % spin.size()]], px, py, world.facing_left, kSpriteBase);
    } else if (sprites != nullptr && world.climbing &&
               sprites->actions.size() > size_t{kActions} + static_cast<size_t>(PowerAction::kExtra)) {
        const auto& poses = sprites->actions[size_t{kActions} + static_cast<size_t>(PowerAction::kExtra)];
        draw_sprite(fb, sprites->frames[poses[(world.climb_phase / 64u) % poses.size()]], px, py, world.facing_left,
                    kSpriteBase);
    } else if (sprites != nullptr && world.thrust != 0 && !world.on_ground &&
               sprites->actions.size() > size_t{kActions} + static_cast<size_t>(PowerAction::kExtra)) {
        const auto& blade = sprites->actions[size_t{kActions} + static_cast<size_t>(PowerAction::kExtra)];
        draw_sprite(fb, sprites->frames[blade[(world.thrust / 32u) % blade.size()]], px, py, world.facing_left, kSpriteBase);
    } else if (sprites != nullptr && world.hovered && !world.on_ground && world.pose == 0 &&
               sprites->actions.size() > size_t{kActions} + static_cast<size_t>(PowerAction::kExtra)) {
        const auto& flutter = sprites->actions[size_t{kActions} + static_cast<size_t>(PowerAction::kExtra)];
        draw_sprite(fb, sprites->frames[flutter[world.frame % flutter.size()]], px, py, world.facing_left, kSpriteBase);
    } else if (sprites != nullptr && world.pose != 0 && world.pose_age >= kPowerLag &&
               sprites->actions.size() >= size_t{kActions} + world.pose) {
        // A power's pose: one frame per simulation frame, the last one held.
        const auto& pose = sprites->actions[size_t{kActions} + world.pose - 1];
        draw_sprite(fb, sprites->frames[pose[std::min<size_t>(world.pose_age - kPowerLag, pose.size() - 1)]], px, py,
                    world.facing_left, kSpriteBase);
    } else if (sprites != nullptr && world.charge == kCharged && world.on_ground &&
               sprites->actions.size() > size_t{kActions} + static_cast<size_t>(PowerAction::kExtra)) {
        const auto& rush = sprites->actions[size_t{kActions} + static_cast<size_t>(PowerAction::kExtra)];
        draw_sprite(fb, sprites->frames[rush[(world.anim_phase >> 8) % rush.size()]], px, py, world.facing_left, kSpriteBase);
    } else if (sprites != nullptr && world.flipped) {
        // Upside down: the frame turned half a turn around the head.
        const auto& cycle = movement_cycle(*sprites, world);
        draw_turned(fb, sprites->frames[cycle[(world.anim_phase >> 8) % cycle.size()]], px,
                    py + 1 - standing_height(level.physics, world.helmet), !world.facing_left, 2, kSpriteBase);
    } else if (sprites != nullptr) {
        const auto& cycle = movement_cycle(*sprites, world);
        draw_sprite(fb, sprites->frames[cycle[(world.anim_phase >> 8) % cycle.size()]], px, py, world.facing_left,
                    kSpriteBase);
    } else {
        draw_box(fb, level, world, px, py);
    }
}

// Hail: the stones and what they break into, with the level's colour line 1.
void draw_hail(Framebuffer& fb, const Level& level, int cam_x, int cam_y) {
    const WeatherArt& art = level.weather_art;
    if (art.stones.empty()) return;
    const auto draw = [&](const HailPiece& p, size_t at, int side) {
        if (!p.live) return;
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) {
                const uint8_t v = art.stones[at + static_cast<size_t>(y * side + x)];
                const int sx = p.x - cam_x + x, sy = p.y - cam_y + y;
                if (v != 0 && sx >= 0 && sy >= 0 && sx < fb.width() && sy < fb.height())
                    fb.set_pixel(sx, sy, static_cast<uint8_t>(16 + v));
            }
    };
    constexpr size_t kPicture = 256, kSplinter = WeatherArt::kStones * kPicture;
    for (const HailPiece& p : level.weather.splinters)
        draw(p, p.frame == 0 ? kSplinter : kSplinter + kPicture, p.frame == 0 ? 16 : 24);
    for (const HailPiece& p : level.weather.stones) draw(p, p.frame * kPicture, 16);
}

// The timed traps, with the level's colour line 1 (their sprites' attribute).
void draw_traps(Framebuffer& fb, const Level& level, const SpriteSet& set, int cam_x, int cam_y) {
    if (set.frames.size() < static_cast<size_t>(kTrapPictures)) return;
    const TrapArt& art = level.trap_art;
    for (const Trap& t : level.traps) {
        const auto put = [&](int picture, int base) {
            draw_sprite(fb, set.frames[static_cast<size_t>(picture)], t.x - cam_x, base - cam_y, false, 16);
        };
        // phases as in traps_step: 1 going back, 3 coming out, 4 standing, 5 the ball
        if (t.phase == 1) put(art.retract[static_cast<size_t>(t.t)], t.y);
        if (t.phase == 3) put(art.emerge[static_cast<size_t>(t.t)], t.y);
        if (t.phase == 5) {
            const TrapArt::Flight& f = art.flight[static_cast<size_t>(t.t)];
            put(f.picture, t.y + f.y);
        }
        if (t.phase == 4) {
            put(kTrapFoot, t.y);
            for (int k = 1; k <= t.size + 1; ++k) put(kTrapMiddle, t.y - 16 * k);
            put(kTrapHead + (t.other_head ? 1 : 0), t.y - 16 - 16 * (t.size + 1));
        }
    }
}

void render_level(Framebuffer& fb, const Level& level, const World& world, const SpriteSet* sprites,
                  const EnemyArt& enemies, const ItemArt& items, int dissolve,
                  const SpriteSet* hud, const SpriteSet* traps, bool status, int status_slide, const Leaving* leaving,
                  const SpriteSet* partner, bool flash_hits) {
    const int cam_x = world.camera_x.to_int();
    const int cam_y = world.camera_y.to_int();
    fb.clear(0);
    draw_background(fb, level, cam_x, cam_y);
    dissolve = std::max(dissolve, warp_dissolve(world.warp));
    if (dissolve > 0) {
        // The scenery goes a sixteenth at a time, in the order of the table at 0xC418.
        static constexpr uint8_t kOrder[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
        for (int y = 0; y < fb.height(); ++y)
            for (int x = 0; x < fb.width(); ++x)
                if (kOrder[y % 4][x % 4] < dissolve) fb.set_pixel(x, y, 0);
    }
    const bool gone = leaving != nullptr && leaving->objects_gone;
    const int object_rows = leaving != nullptr ? leaving->object_rows : 0;
    if (leaving != nullptr && leaving->room != nullptr)
        for (int y = 0; y < std::min(fb.height(), 224); ++y)
            for (int x = 0; x < fb.width(); ++x)
                fb.set_pixel(x, y, leaving->room[static_cast<size_t>(y * fb.width() + x)]);
    draw_sides(fb, level, world.place, cam_x, cam_y);
    draw_cells(fb, level, cam_x, cam_y, false);
    draw_bumps(fb, level, cam_x, cam_y);
    draw_block_shows(fb, level, items[0], cam_x, cam_y);

    // Kinds without behaviour yet: show where they would appear.
    for (const Spawn& s : level.spawns) {
        bool known = false;
        for (const EnemyKind& k : level.enemy_kinds) known = known || k.kind == s.kind;
        if (!known && !gone) fb.fill_rect(s.x - cam_x - 4, s.y - cam_y - 8, 8, 8, kSpawnMarker);
    }
    if (!gone) {
        fb.erased_rows = object_rows;
        draw_enemies(fb, level, world, enemies, items[0], cam_x, cam_y, flash_hits);
        draw_shots(fb, world, enemies, cam_x, cam_y);
        fb.erased_rows = 0;

        if (level.next_level >= 0 && goal_open(world, level)) {
            const int gx = level.goal_x - cam_x, gy = level.goal_y - cam_y;
            draw_flag(fb, level, items[0], gx, gy);
        }
        draw_platforms(fb, level, cam_x, cam_y);
    }

    // those in a bubble bob up and down with it
    const int bob = bubble_bob(world.frame);
    World shown;
    const bool bubbles = world.partner && (world.bubble[0] != 0 || world.bubble[1] != 0);
    if (bubbles) {
        shown = world;
        // inside it one is curled up, in the first picture of a jump
        const auto inside = [&](Player& p) {
            p.y += Fixed::from_int(bob);
            p.action = static_cast<uint8_t>(Action::kJump);
            p.anim_phase = 0;
        };
        if (shown.bubble[0] != 0 && shown.dying == 0) inside(shown);
        if (shown.bubble[1] != 0 && shown.partner->dying == 0) inside(*shown.partner);
    }
    const World& drawn = bubbles ? shown : world;

    fb.erased_rows = leaving != nullptr ? leaving->player_rows : 0;
    if (!gone) draw_gems(fb, world, items[0], cam_x, cam_y, true);
    // A hit player turns plain white for 2 frames out of every 6 while nothing can hurt him again (seen in the original).
    const bool white = world.hurt_timer != 0 && world.change_age >= world.change_length &&
                       (level.invulnerable_ticks - world.hurt_timer - 1) % 6 < 2;
    if (world.partner && world.dying == kDyingAway) {
        // dead, and not yet back in the bubble
    } else if (world.second_fell) {
        // the second player's death, drawn below as theirs
    } else if (white) {
        Framebuffer shape(fb.width(), fb.height());  // cleared to 0, which no picture writes
        shape.erased_rows = fb.erased_rows;
        draw_player(shape, level, drawn, sprites, items);
        for (int y = 0; y < fb.height(); ++y)
            for (int x = 0; x < fb.width(); ++x)
                if (shape.pixels()[static_cast<size_t>(y * fb.width() + x)] != 0) fb.set_pixel(x, y, kWhite);
    } else {
        draw_player(fb, level, drawn, sprites, items);
    }
    const bool theirs = world.second_fell;  // the first one's place holds the second's death
    if (world.partner && (theirs || (world.partner->dying != kDyingAway && !(world.dead && world.partner->dead)))) {
        // Drawn as the first is, apart, then moved onto their own colours.
        World other = drawn;
        if (!theirs) static_cast<Player&>(other) = *drawn.partner;
        other.partner.reset();
        Framebuffer shape(fb.width(), fb.height());  // cleared to 0, which no picture writes
        shape.erased_rows = fb.erased_rows;
        draw_player(shape, level, other, partner, items);
        const bool hit = other.hurt_timer != 0 && other.hurt_timer % 6 < 2;
        for (int y = 0; y < fb.height(); ++y)
            for (int x = 0; x < fb.width(); ++x) {
                int c = shape.pixels()[static_cast<size_t>(y * fb.width() + x)];
                if (c == 0) continue;
                if (c >= kSpriteBase && c < kSpriteBase + 32)
                    c += kPartnerBase - kSpriteBase;
                else if (c >= kHelmetItemBase && c < kHelmetItemBase + 32)  // the helmet going on, over their head
                    c = kPartnerLying + (c - kHelmetItemBase) % 16;
                fb.set_pixel(x, y, hit ? kWhite : static_cast<uint8_t>(c));
            }
    }
    for (int who = 0; who < 2 && world.partner; ++who) {  // the bubbles round those waiting in one
        if (world.bubble[static_cast<size_t>(who)] == 0) continue;
        const Player& p = who == 0 ? static_cast<const Player&>(drawn) : *drawn.partner;
        if (p.dying != 0) continue;  // no bubble yet
        draw_bubble(fb, p.x.to_int() - cam_x, p.y.to_int() - cam_y - 16, world.frame + static_cast<uint32_t>(who * 40));
    }
    for (const Burst& drops : world.bursts) {
        if (drops.age == 0) continue;
        // where the bubble was seen when it burst, its bobbing included
        draw_bubble_burst(fb, drops.x.to_int() - cam_x,
                          drops.y.to_int() - cam_y - 16 + bubble_bob(world.frame - drops.age), drops.age);
    }
    fb.erased_rows = 0;

    if (!gone) {
        fb.erased_rows = object_rows;
        draw_timed(fb, level, items, cam_x, cam_y);
        draw_loose(fb, level, items, cam_x, cam_y);
        draw_items(fb, world, items, cam_x, cam_y);
        draw_puffs(fb, level, items[0], cam_x, cam_y);
        if (traps != nullptr) draw_traps(fb, level, *traps, cam_x, cam_y);
        draw_hail(fb, level, cam_x, cam_y);
        draw_attacks(fb, world, sprites, items[0], cam_x, cam_y);
        draw_gems(fb, world, items[0], cam_x, cam_y, false);
        if (world.partner && world.bubble[1] == 0 && !world.partner->attacks.empty()) {
            // The second player's, drawn apart and moved onto their colours.
            World other = world;
            static_cast<Player&>(other) = *world.partner;
            other.partner.reset();
            Framebuffer shape(fb.width(), fb.height());
            shape.erased_rows = fb.erased_rows;
            draw_attacks(shape, other, partner, items[0], cam_x, cam_y);
            const bool own_colour = other.helmet == 4 || other.helmet == 5;
            for (int y = 0; y < fb.height(); ++y)
                for (int x = 0; x < fb.width(); ++x) {
                    int c = shape.pixels()[static_cast<size_t>(y * fb.width() + x)];
                    if (c == 0) continue;
                    if (c >= kSpriteBase && c < kSpriteBase + 32)
                        c = own_colour ? kPartnerShot + (c - kSpriteBase) % 16 : c + kPartnerBase - kSpriteBase;
                    else if (own_colour && c < 16)
                        c += kPartnerWave;
                    fb.set_pixel(x, y, static_cast<uint8_t>(c));
                }
        }
        draw_chips(fb, world, enemies, cam_x, cam_y);
        fb.erased_rows = 0;
    }
    draw_cells(fb, level, cam_x, cam_y, true);
    draw_debris(fb, level, items[0], cam_x, cam_y);
    draw_wall(fb, level, world, cam_x, cam_y);
    if (fb.mirrored) fb.mirror();  // the level, not the status bar over it
    if (!status) return;
    if (hud == nullptr && world.partner && world.bubble[1] == 0)  // their hit points, in their colour, under the first's
        for (int i = 0; i < world.partner->health; ++i) fb.fill_rect(9 + 9 * i - status_slide, 52, 6, 6, kPartnerMark);
    if (hud != nullptr) {
        draw_status_bar(fb, level, world, *hud, status_slide, items);
        return;
    }
    draw_hud(fb, world);

    if (!world.enemies.empty())
        for (int i = 0; i < world.health; ++i) fb.fill_rect(4 + 8 * i, 4, 6, 6, kHealth);
}

void render_status(Framebuffer& fb, const Level& level, const World& world, const SpriteSet& hud, int slide,
                   const ItemArt& items) {
    draw_status_bar(fb, level, world, hud, slide, items);
}

namespace {

// The colours of the kid's own picture: greys (shirt and shoes), blues (jeans and lenses) and skin.
bool grey(uint8_t v) { return v >= 2 && v <= 5; }
bool blue(uint8_t v) { return v == 6 || v == 7; }
bool skin(uint8_t v) { return v >= 8 && v <= 10; }
bool hair(uint8_t v) { return v == 11 || v == 12; }
// Codes of the second player's picture past the sixteen of the original's.
constexpr uint8_t kLens = 16, kShoe = 18, kHair = 22;

// The touching pixels of `f` that `wanted` accepts, one group after another.
template <class Wanted> std::vector<std::vector<int>> areas(const Frame& f, Wanted wanted) {
    std::vector<std::vector<int>> found;
    std::vector<bool> seen(f.pixels.size(), false);
    for (int at = 0; at < static_cast<int>(f.pixels.size()); ++at) {
        if (seen[static_cast<size_t>(at)] || !wanted(f.pixels[static_cast<size_t>(at)])) continue;
        std::vector<int> area{at};
        seen[static_cast<size_t>(at)] = true;
        for (size_t next = 0; next < area.size(); ++next) {
            const int x = area[next] % f.width, y = area[next] / f.width;
            for (int ny = std::max(0, y - 1); ny <= std::min(f.height - 1, y + 1); ++ny)
                for (int nx = std::max(0, x - 1); nx <= std::min(f.width - 1, x + 1); ++nx) {
                    const size_t beside = static_cast<size_t>(ny * f.width + nx);
                    if (seen[beside] || !wanted(f.pixels[beside])) continue;
                    seen[beside] = true;
                    area.push_back(static_cast<int>(beside));
                }
        }
        found.push_back(std::move(area));
    }
    return found;
}

}  // namespace

SpriteSet partner_outfit(const SpriteSet& kid) {
    SpriteSet other = kid;
    for (Frame& f : other.frames) {
        // Lenses are small blue spots beside skin; the rest of the blue is the trousers.
        const auto beside_skin = [&](int at) {
            const int x = at % f.width, y = at / f.width;
            for (int nx = std::max(0, x - 2); nx <= std::min(f.width - 1, x + 2); ++nx)
                if (skin(f.pixels[static_cast<size_t>(y * f.width + nx)])) return true;
            return false;
        };
        std::vector<int> lenses, trousers;
        for (const auto& area : areas(f, blue)) {
            const bool lens = area.size() >= 2 && area.size() <= 6 && std::any_of(area.begin(), area.end(), beside_skin);
            (lens ? lenses : trousers).insert((lens ? lenses : trousers).end(), area.begin(), area.end());
        }
        // Shoes are the greys on the far side of the trousers from the hair, whichever way up he is.
        std::vector<int> hair_at;
        for (int at = 0; at < static_cast<int>(f.pixels.size()); ++at)
            if (hair(f.pixels[static_cast<size_t>(at)])) hair_at.push_back(at);
        std::vector<int> shoes;
        if (!trousers.empty() && !hair_at.empty()) {
            const auto middle = [&](const std::vector<int>& at, bool across) {
                int sum = 0;
                for (const int i : at) sum += across ? i % f.width : i / f.width;
                return 16 * sum / static_cast<int>(at.size());  // in sixteenths of a pixel
            };
            const int tx = middle(trousers, true), ty = middle(trousers, false);
            const int down_x = tx - middle(hair_at, true), down_y = ty - middle(hair_at, false);
            for (const auto& area : areas(f, grey))
                if ((middle(area, true) - tx) * down_x + (middle(area, false) - ty) * down_y > 0)
                    shoes.insert(shoes.end(), area.begin(), area.end());
        }
        // The hair is the large brown area; the same browns in small spots shade the skin, and stay.
        std::vector<int> locks;
        for (const auto& area : areas(f, hair))
            if (area.size() >= 16) locks.insert(locks.end(), area.begin(), area.end());
        for (const int at : locks) {
            uint8_t& v = f.pixels[static_cast<size_t>(at)];
            v = static_cast<uint8_t>(kHair + (v - 11));
        }
        for (const int at : lenses) {
            uint8_t& v = f.pixels[static_cast<size_t>(at)];
            v = static_cast<uint8_t>(kLens + (v - 6));
        }
        for (const int at : shoes) {
            uint8_t& v = f.pixels[static_cast<size_t>(at)];
            v = static_cast<uint8_t>(kShoe + (v - 2));
        }
    }
    other.palette[6] = LevelColour{218, 36, 36};  // red trousers
    other.palette[7] = LevelColour{145, 0, 0};
    return other;
}

SpriteSet partner_knight(const SpriteSet& knight) {
    SpriteSet other = knight;
    const auto steel = [](uint8_t v) { return v >= 2 && v <= 7; };
    const auto gilt = [](uint8_t v) { return v >= 8 && v <= 10; };
    for (Frame& f : other.frames) {
        // The helmet is the grey that begins above the armour; the grey further down is bare arms and legs.
        int armour_top = f.height;
        for (int at = static_cast<int>(f.pixels.size()) - 1; at >= 0; --at)
            if (gilt(f.pixels[static_cast<size_t>(at)])) armour_top = at / f.width;
        for (const auto& area : areas(f, steel)) {
            if (*std::min_element(area.begin(), area.end()) / f.width >= armour_top) continue;
            for (const int at : area) {
                uint8_t& v = f.pixels[static_cast<size_t>(at)];
                v = static_cast<uint8_t>(16 + (v - 2));
            }
        }
    }
    other.palette[8] = LevelColour{109, 0, 0};  // red armour
    other.palette[9] = LevelColour{182, 18, 18};
    other.palette[10] = LevelColour{230, 54, 54};
    other.palette[11] = LevelColour{0, 36, 145};  // blue plume
    other.palette[12] = LevelColour{72, 109, 255};
    return other;
}

namespace {

// The colour the second player wears for `c` of helmet `helmet`.
Rgb helmet_colour(int helmet, Rgb c) {
    const int low = std::min({c.r, c.g, c.b}), high = std::max({c.r, c.g, c.b});
    const auto part = [](int v) { return static_cast<uint8_t>(v); };
    // helmet 8: the green shirt turns red, its darkest shade too
    if (helmet == 8 && c.g > c.r && c.g >= c.b) return Rgb{part(std::min(255, c.g * 3 / 2)), part(c.r / 3), part(c.r / 3)};
    if (high < 48) return c;  // black stays
    if (helmet == 6) {  // the knight lying on the ground (worn, it is partner_knight's): gold, with a blue plume
        if (high == low) {
            static constexpr Rgb kGold[] = {{91, 45, 0}, {145, 72, 0}, {182, 109, 0}, {218, 145, 0}, {255, 182, 36}, {255, 218, 109}};
            return c.r >= 60 ? kGold[std::min((c.r - 60) / 36, 5)] : c;
        }
        if (c.b > c.r && c.g < c.r + 1) return c.r < 90 ? Rgb{0, 36, 145} : Rgb{72, 109, 255};
        return c;
    }
    // helmet 1: its green turns yellow
    if (helmet == 1 && c.g > c.r && c.g > c.b) return Rgb{c.g, part(c.g * 7 / 8), part(c.b / 4)};
    const bool red = c.g < c.r / 3 && c.b < c.r / 3, greyish = high - low < 40;
    const auto light_blue = [&]() {
        return Rgb{part(c.r * 5 / 8 + 20), part(std::min(255, c.g * 7 / 8 + 40)), part(std::min(255, c.b + 90))};
    };
    // helmet 2: red turns orange, the grey of the visor light blue
    if (helmet == 2 && red) return Rgb{c.r, part(c.r * 9 / 16), 0};
    if (helmet == 2 && greyish) return light_blue();
    // helmet 3: grey turns light blue, red lilac
    if (helmet == 3 && red) return Rgb{part(c.r * 13 / 16), part(c.r * 9 / 16), part(std::min(255, c.r + 36))};
    if (helmet == 3 && greyish) return light_blue();
    // helmet 4: green turns blue, grey a very pale red
    if (helmet == 4 && c.g > c.r && c.g > c.b) return Rgb{part(c.r / 4), part(c.g * 7 / 16), c.g};
    if (helmet == 4 && greyish) {
        const int v = c.g;
        return Rgb{part(std::min(255, v * 9 / 8 + 20)), part(v * 7 / 8 + 8), part(v * 7 / 8 + 8)};
    }
    // helmet 5: the tank's green turns light brown, the helmet's blue red, its greys stay
    if (helmet == 5) {
        if (greyish) return c;
        if (c.g > c.r && c.g > c.b)
            return Rgb{part(std::min(255, c.g + 30)), part(c.g * 18 / 25 + 20), part(c.g * 21 / 50 + 10)};
        if (c.b > c.r && c.b >= c.g) return Rgb{c.b, part(c.r / 3), part(c.r / 3)};
        return c;
    }
    // helmet 7: its greys turn light green
    if (helmet == 7)
        return greyish ? Rgb{part(c.r * 5 / 8 + 10), part(std::min(255, c.g + 40)), part(c.b * 5 / 8 + 10)} : c;
    // helmet 8: the mask's and the axe's whites and greys turn a light gold
    if (helmet == 8) {
        if (greyish) return Rgb{part(std::min(255, c.r + 30)), part(std::min(255, c.g * 9 / 10 + 14)), part(c.b * 9 / 20)};
        return c;
    }
    // helmet 9: what would be red (its reds, and its whites and greys) is lilac
    if (helmet == 9 && (red || greyish))
        return Rgb{part(c.r * 13 / 16), part(c.r * 9 / 16), part(std::min(255, c.r + 36))};
    // helmet 9: what would be green (its greens and its blues) is azure
    if (helmet == 9 && !greyish && ((c.g > c.r && c.g >= c.b) || (c.b >= c.r && c.b >= c.g)))
        return Rgb{part(high * 2 / 5), part(high * 4 / 5), part(std::min(255, high + 40))};
    // the rest, until each has its own: whites and greys turn red, blues turn green
    if (high - low < 40) return Rgb{c.r, part(c.g / 5), part(c.b / 5)};
    if (c.b >= c.r && c.b >= c.g) return Rgb{part(c.r / 2), c.b, part(c.g / 3)};
    return c;
}

}  // namespace

// Helmet 9's head: a lighter, duller lilac than its body's.
static Rgb pale_lilac(int grey) {
    const auto part = [](int v) { return static_cast<uint8_t>(std::min(255, v)); };
    return Rgb{part(grey * 11 / 20 + 90), part(grey * 11 / 20 + 75), part(grey * 11 / 20 + 108)};
}

SpriteSet partner_small(const SpriteSet& small) {
    constexpr int kHeadRows = 9;  // from the top of the figure down to the neck
    SpriteSet other = small;
    for (Frame& f : other.frames) {
        int top = -1;
        for (int at = 0; at < static_cast<int>(f.pixels.size()); ++at) {
            uint8_t& v = f.pixels[static_cast<size_t>(at)];
            if (v == 0) continue;
            if (top < 0) top = at / f.width;
            if (at / f.width < top + kHeadRows && v >= 2 && v <= 5) v = static_cast<uint8_t>(16 + (v - 2));
        }
    }
    return other;
}

void add_partner_colours(Palette& pal, const SpriteSet* partner, const World& world, const Level& level,
                         const ItemArt& items) {
    if (!world.partner) return;
    // The colours go with the sprites in use, which during a change are not those of the helmet worn.
    const int drawn = shown_helmet_of(*world.partner, level), worn = world.partner->helmet % 10;
    const PartnerLook look = partner_look(drawn);
    if (partner != nullptr) {
        set_colours(pal, kPartnerBase, *partner);
        if (look == PartnerLook::kTinted || look == PartnerLook::kSmall)
            for (int i = kPartnerBase; i < kPartnerBase + 16; ++i)
                pal.colors[static_cast<size_t>(i)] = helmet_colour(drawn, pal.colors[static_cast<size_t>(i)]);
    }
    if (look == PartnerLook::kKid) {  // the magenta lenses, the blue shoes and the lighter hair
        static constexpr Rgb kExtra[] = {{255, 72, 255}, {182, 0, 182}, {36, 36, 145}, {36, 72, 182}, {72, 109, 255},
                                         {145, 182, 255}, {159, 100, 36}, {109, 63, 18}};
        for (int i = 0; i < 8; ++i) pal.colors[static_cast<size_t>(kPartnerBase + kLens + i)] = kExtra[i];
    } else if (look == PartnerLook::kKnight) {  // the gold helmet, for the greys 2 to 7
        static constexpr Rgb kGold[] = {{145, 72, 0}, {182, 109, 0}, {255, 182, 36}, {255, 218, 109}, {218, 145, 0}, {91, 45, 0}};
        for (int i = 0; i < 6; ++i) pal.colors[static_cast<size_t>(kPartnerBase + 16 + i)] = kGold[i];
    }
    if (look == PartnerLook::kSmall) {  // the head, for the greys 2 to 5
        static constexpr int kGreys[] = {109, 145, 218, 255};
        for (int i = 0; i < 4; ++i) pal.colors[static_cast<size_t>(kPartnerBase + 16 + i)] = pale_lilac(kGreys[i]);
    }
    if (worn == 4 || worn == 5) {  // their shots: helmet 4's light red, helmet 5's a very dull red
        const auto shot = [worn](Rgb c) {
            const int light = (c.r + c.g + c.b) / 3;
            if (light < 24) return c;
            const auto part = [](int v) { return static_cast<uint8_t>(std::min(255, v)); };
            if (worn == 4) return Rgb{255, part(96 + light * 5 / 8), part(96 + light * 5 / 8)};
            return Rgb{part(112 + light / 2), part(72 + light / 2), part(72 + light / 2)};
        };
        for (int i = 1; i < kSpriteColours; ++i) {
            if (partner != nullptr) {
                const LevelColour c = partner->palette[static_cast<size_t>(i)];
                pal.colors[static_cast<size_t>(kPartnerShot + i)] = shot(Rgb{c.r, c.g, c.b});
            }
            pal.colors[static_cast<size_t>(kPartnerWave + i)] = shot(pal.colors[static_cast<size_t>(i)]);
        }
    }
    // Their helmet on its way: the one lying on the ground, or else the one going on or coming off.
    int shown = 0;
    for (const Item& it : world.items) {
        const int kind = it.kind & kItemKind;
        if ((it.kind & kItemForPartner) != 0 && kind >= kContentFirstHelmet && kind <= kContentLastHelmet)
            shown = kind - kContentFirstHelmet + 1;
    }
    int changing = 0;  // the one going on or coming off comes before one still lying
    if (change_step(*world.partner, level, changing) != nullptr && changing != 0) shown = changing;
    const size_t file = shown <= 4 ? 1 : 2;  // the item files hold helmets 1..4 and 5..9
    if (shown != 0 && items[file] != nullptr) {
        set_colours(pal, kPartnerLying, *items[file]);
        for (int i = kPartnerLying + 1; i < kPartnerLying + 16; ++i) {
            const Rgb c = pal.colors[static_cast<size_t>(i)];
            // helmet 9's lying one is all head: pale throughout what turns lilac
            const bool greyish = std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b}) < 40 && c.r >= 48;
            const bool red = c.g < c.r / 3 && c.b < c.r / 3 && c.r >= 48;
            pal.colors[static_cast<size_t>(i)] = shown == 9 && (greyish || red) ? pale_lilac(c.r) : helmet_colour(shown, c);
        }
    }
    pal.colors[kPartnerMark] = Rgb{218, 36, 36};
    for (int i = 0; i < 16; ++i) {
        const Rgb c = pal.colors[static_cast<size_t>(i)];
        const int light = (c.r * 3 + c.g * 6 + c.b) / 10;
        const auto part = [](int n) { return static_cast<uint8_t>(std::min(255, n)); };
        pal.colors[static_cast<size_t>(point_red(i))] =
            light > 230 ? Rgb{255, 182, 182} : Rgb{part(light + 80), part(light / 6), part(light / 8)};
    }
    pal.colors[kPointGold] = Rgb{255, 218, 72};
    pal.colors[kPointGoldShade] = Rgb{182, 123, 0};
    pal.colors[kBubbleLight] = Rgb{146, 255, 255};
    pal.colors[kBubbleRim] = Rgb{255, 255, 255};
}

void animate_scenery(Level& level, uint32_t frame) {
    level.scenery_frame = frame;
    for (const TileTrack& t : level.tile_tracks) {
        uint32_t total = 0;
        for (const uint16_t ticks : t.ticks) total += ticks;
        uint32_t at = frame % total;
        size_t step = 0;
        while (at >= t.ticks[step]) at -= t.ticks[step++];
        const uint8_t* from = t.pixels.data() + step * t.tiles.size() * 64;
        for (size_t i = 0; i < t.tiles.size(); ++i) std::copy_n(from + 64 * i, 64, level.tiles[t.tiles[i]].begin());
    }
}

// A level's colours as its weather has them. The fade into night is the original's fader run on its own output, a
// frame at a time, with its 4 of 256 more each frame (0x6064, 0x14C0); the channels have 3 bits.
Palette weathered(const Palette& palette, const Level& level) {
    const WeatherArt& art = level.weather_art;
    Palette out = palette;
    if (art.effect < 2) return out;
    const auto channels = [](uint16_t word) {
        return std::array<int, 3>{(word >> 1) & 7, (word >> 5) & 7, (word >> 9) & 7};
    };
    const auto colour = [](const std::array<int, 3>& c) {
        return Rgb{static_cast<uint8_t>(c[0] * 255 / 7), static_cast<uint8_t>(c[1] * 255 / 7),
                   static_cast<uint8_t>(c[2] * 255 / 7)};
    };
    for (size_t i = 0; i < art.drops.size(); ++i) out.colors[16 + i] = colour(channels(art.drops[i]));
    const int steps = weather_night_steps(level);
    const auto fade = [&](size_t entry, uint16_t target) {
        const Rgb& now = out.colors[entry];
        std::array<int, 3> c{(now.r * 7 + 127) / 255, (now.g * 7 + 127) / 255, (now.b * 7 + 127) / 255};
        const std::array<int, 3> to = channels(target);
        for (size_t k = 0; k < 3; ++k)
            for (int n = 1; n <= steps; ++n) c[k] = (2 * c[k] - ((64 - 4 * n * (to[k] - c[k])) >> 7)) >> 1;
        out.colors[entry] = colour(c);
    };
    if (steps > 0) {
        fade(0, art.night_sky);
        for (size_t i = 0; i < art.night_far.size(); ++i) fade(25 + i, art.night_far[i]);
        if (art.storm)
            for (size_t i = 0; i < art.night_near.size(); ++i) fade(1 + i, art.night_near[i]);
    }
    if (weather_bolt(level)) {
        out.colors[0] = colour(channels(art.bolt_sky));
        for (size_t i = 0; i < art.bolt_far.size(); ++i) out.colors[25 + i] = colour(channels(art.bolt_far[i]));
    }
    return out;
}

Palette turned_colours(const Palette& palette, const Level& level, uint32_t frame) {
    const Palette base = weathered(palette, level);
    Palette out = base;
    for (size_t i = 0; i < level.enemy_kinds.size() && i < kEnemyPalettes; ++i) {
        const EnemyKind& k = level.enemy_kinds[i];
        const auto colour = [](int32_t word) {
            const auto channel = [word](unsigned shift) {
                return static_cast<uint8_t>(((static_cast<uint32_t>(word) >> shift) & 7u) * 255u / 7u);
            };
            return Rgb{channel(1), channel(5), channel(9)};
        };
        if (k.style == EnemyStyle::kWalker && k.param[kFireEvery] != 0) {  // the burning walker and its flames
            const uint32_t turn = frame / kFireColourFrames % 4;
            const uint32_t set = turn == 3 ? 1 : turn;
            for (uint32_t c = 0; c < kFireColours; ++c)
                out.colors[kEnemyBase + 16 * i + 1 + c] = colour(k.path[set * kFireColours + c]);
        }
        if (k.style != EnemyStyle::kFace) continue;
        out.colors[kEnemyBase + 16 * i + 15] =
            colour(k.path[static_cast<size_t>(kFaceColours) + frame % kFaceColourCount]);
    }
    // the traps turn colours 4..7 of line 1 every five frames (0x14B28)
    if (!level.traps.empty())
        for (uint32_t k = 0; k < 4; ++k) out.colors[20 + k] = palette.colors[20 + (k + 4 - frame / 5 % 4) % 4];
    if (level.colour_period == 0) return out;
    const uint32_t turn = frame / level.colour_period % 4;
    for (uint32_t k = 0; k < 4; ++k) out.colors[7 + k] = base.colors[7 + (k + 4 - turn) % 4];
    return out;
}

void render_banner(Framebuffer& fb, const char* title, const char* line) {
    const int title_w = text_width(title, 4), line_w = text_width(line, 2);
    const int w = std::max(title_w, line_w) + 24;
    const int x = (fb.width() - w) / 2, y = fb.height() / 2 - 30;
    fb.fill_rect(x, y, w, 60, kPlayerOutline);
    draw_text(fb, (fb.width() - title_w) / 2, y + 10, title, kBolt, 4);
    draw_text(fb, (fb.width() - line_w) / 2, y + 38, line, kHudText, 2);
}

}  // namespace ws

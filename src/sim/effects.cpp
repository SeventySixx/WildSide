#include "sim/effects.hpp"

#include <algorithm>

namespace ws {
namespace {

constexpr int32_t kShellGravity = 0x1000, kCoverGravity = 0x3000;  // 16.16 per frame
constexpr int kSplashFrames = 6;
constexpr int kChipLife = 600;

bool solid(const Level& level, Fixed x, Fixed y) {
    const int px = x.to_int(), py = y.to_int();
    return px >= 0 && py >= 0 && px < level.width * kBlockSize && py < level.height * kBlockSize &&
           level.shape_at(px / kBlockSize, py / kBlockSize) == Shape::kSolid;
}

// A shell turns back with half its speed from what it meets (0x326AA, 0x326B8); the third meeting ends it. Slopes are
// taken as air.
bool step_shell(const Level& level, Chip& c) {
    c.vy += Fixed::from_raw(kShellGravity);
    if (solid(level, c.x + c.vx, c.y)) {
        c.vx = Fixed::from_raw(-(c.vx.raw >> 1));
        if (++c.hits > 2) return false;
    }
    c.x += c.vx;
    if (solid(level, c.x, c.y + c.vy)) {
        c.vy = Fixed::from_raw(-(c.vy.raw >> 1));
        if (++c.hits > 2) return false;
    }
    c.y += c.vy;
    return true;
}

// Sways one way and the other, sinking a pixel a frame (0x3BA00, speeds at 0x3BA60).
void step_leaf(Chip& c) {
    static constexpr int32_t kSway[5] = {0x12000, 0x12000, 0x18000, 0x24000, 0x30000};
    const int step = (c.age - 1) / 4;
    const bool back = (step / 5 & 1) != 0;
    c.x += Fixed::from_raw(back ? -kSway[step % 5] : kSway[step % 5]);
    c.y += Fixed::from_int(1);
}

bool step_chip(const World& w, const Level& level, Chip& c) {
    if (++c.age > kChipLife) return false;
    switch (c.kind) {
        case Chip::Kind::kShell:
            if (!step_shell(level, c)) return false;
            break;
        case Chip::Kind::kCover:  // mirrored after 5 frames, then every 10 (0x3554A)
            if (c.age == 5 || (c.age > 5 && (c.age - 5) % 10 == 0)) c.mirrored = !c.mirrored;
            c.vy += Fixed::from_raw(kCoverGravity);
            c.x += c.vx;
            c.y += c.vy;
            break;
        case Chip::Kind::kLeaf: step_leaf(c); break;
        case Chip::Kind::kSplash: return c.age < kSplashFrames;
    }
    const int sx = c.x.to_int() - w.camera_x.to_int(), sy = c.y.to_int() - w.camera_y.to_int();
    return sx >= -32 && sx < 352 && sy >= -96 && sy < 256;
}

}  // namespace

void add_chip(World& w, Chip::Kind kind, uint8_t art, Fixed x, Fixed y, int32_t vx, int32_t vy) {
    if (w.chips.size() >= kMaxChips) return;
    Chip c;
    c.kind = kind;
    c.art = art;
    c.x = x;
    c.y = y;
    c.vx = Fixed::from_raw(vx);
    c.vy = Fixed::from_raw(vy);
    w.chips.push_back(c);
}

void add_turret_shells(World& w, uint8_t art, Fixed x, Fixed y) {
    static constexpr int32_t kSpeeds[5][2] = {
        {0x10000, -0x10000}, {-0x10000, -0x10000}, {0x8000, -0x20000}, {-0x8000, -0x20000}, {0x2000, -0x1C000}};
    for (const auto& v : kSpeeds) add_chip(w, Chip::Kind::kShell, art, x, y, v[0], v[1]);
}

void step_chips(World& w, const Level& level) {
    w.chips.erase(std::remove_if(w.chips.begin(), w.chips.end(), [&](Chip& c) { return !step_chip(w, level, c); }),
                  w.chips.end());
}

}  // namespace ws

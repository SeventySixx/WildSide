#include "sim/weather.hpp"

#include <algorithm>

#include "sim/enemies.hpp"
#include "sim/items.hpp"
#include "sim/stand_in.hpp"

namespace ws {
namespace {

// Frames of the level, the original's counter 0xF808.
constexpr uint32_t kNight = 1200, kLightning = 1500, kRain = 2100, kHail = 2163;
constexpr int kNightFrames = 63;  // 4 of 256 a frame; the last step is not taken
constexpr int kBoltFrames = 27, kBoltWait = 247;
constexpr uint32_t kBoltRandom = 0xF5;
constexpr int kHailFirst = 1200, kHailGap = 600;  // on and off by turns
constexpr int kStoneDown = 4, kStoneLeft = 1, kStoneFrames = 6, kStoneTicks = 6;
constexpr int kSpawnWait = 37, kSpawnAcross = 40;
constexpr uint8_t kSeqThunder = 0x77;

bool ground(Shape s) { return s != Shape::kEmpty && s != Shape::kHidden; }

void splinter(WeatherState& state, int x, int y) {
    for (HailPiece& p : state.splinters) {
        if (p.live) continue;
        p = {static_cast<int16_t>(x), static_cast<int16_t>(y), kStoneTicks, 0, true};
        return;
    }
}

void hail_step(World& w, Level& level) {
    WeatherState& s = level.weather;
    if (--s.hail_wait == 0) {
        s.hail_wait = static_cast<uint16_t>(s.hail_on ? kHailGap : kHailFirst);
        s.hail_on = !s.hail_on;
    }
    const bool falling = std::any_of(s.stones.begin(), s.stones.end(), [](const HailPiece& p) { return p.live; });
    if (!s.hail_on && !falling) return;  // what is left of the last splinters stays as it is (0x61B4)
    const int cam_x = w.camera_x.to_int(), cam_y = w.camera_y.to_int();
    for (HailPiece& p : s.stones) {
        if (!p.live) continue;
        p.y = static_cast<int16_t>(p.y + kStoneDown);
        p.x = static_cast<int16_t>(p.x - kStoneLeft);
        if (--p.timer == 0) {
            p.timer = kStoneTicks;
            p.frame = static_cast<uint8_t>((p.frame + 1) % kStoneFrames);
        }
        if (p.y > cam_y + 224 || p.x < cam_x - 16) p.live = false;
    }
    if (!s.hail_on) {
        s.spawn_wait = 2;
    }
    if (--s.spawn_wait == 0) {
        s.spawn_wait = static_cast<uint8_t>(kSpawnWait - (w.rng.next() & 15));
        for (HailPiece& p : s.stones) {
            if (p.live) continue;
            int x = cam_x + static_cast<int>(w.rng.next() & 0xFF) + kSpawnAcross;
            if (w.beyond() > 0) x += static_cast<int>(w.rng.next() % static_cast<uint32_t>(w.beyond() + 1));
            const int row = (cam_y + 15) >> 4;
            if (!ground(level.shape_at(x >> 4, row)) && !ground(level.shape_at((x + 15) >> 4, row)))
                p = {static_cast<int16_t>(x), static_cast<int16_t>(cam_y), 1, 0, true};
            break;
        }
    }
    // A stone hurts whoever it is inside the height of, and goes on through (0x62CE).
    for_each_player(w, level, [&]() {
        if (w.dead) return;
        const int half = w.crouching ? level.physics.crouch_half_width : level.physics.half_width;
        const int tall = w.crouching ? level.physics.crouch_height : standing_height(level.physics, w.helmet);
        const int x = w.x.to_int(), y = w.y.to_int();
        for (const HailPiece& p : s.stones)
            if (p.live && p.y + 2 >= y - tall && p.y + 14 <= y - 1 && p.x + 2 <= x + half && p.x + 14 >= x - half)
                hurt_player_from_terrain(w, level);
    });
    for (HailPiece& p : s.stones) {
        if (!p.live) continue;
        const Shape under = level.shape_at(p.x >> 4, (p.y + 15) >> 4);
        if (!ground(under)) continue;
        splinter(s, p.x, under == Shape::kSolid ? p.y : p.y + 12);
        p.live = false;
    }
    for (HailPiece& p : s.splinters) {
        if (!p.live || --p.timer != 0) continue;
        p.timer = kStoneTicks;
        p.x = static_cast<int16_t>(p.x - 4);
        p.y = static_cast<int16_t>(p.y - 4);
        if (++p.frame >= 2) p.live = false;
    }
}

}  // namespace

void weather_step(World& w, Level& level) {
    const WeatherArt& art = level.weather_art;
    if (art.effect < 2) return;
    WeatherState& s = level.weather;
    const uint32_t t = ++s.ticks;
    if (art.storm && t > kLightning) {
        if (--s.bolt == 0) {
            w.cues.push_back(kCueWorld | kSeqThunder);
        } else if (s.bolt == -kBoltFrames) {
            s.bolt = static_cast<int16_t>(kBoltWait - static_cast<int>(w.rng.next() & kBoltRandom));
        }
    }
    if (art.effect == 3 && t > kHail) hail_step(w, level);
}

int weather_night_steps(const Level& level) {
    if (level.weather_art.effect < 2 || level.weather.ticks <= kNight) return 0;
    return static_cast<int>(std::min<uint32_t>(level.weather.ticks - kNight - 1, kNightFrames));  // the fader runs a frame behind
}

bool weather_bolt(const Level& level) {
    return level.weather_art.storm && level.weather.ticks > kLightning && level.weather.bolt <= 0 &&
           level.weather.bolt > -kBoltFrames;
}

int weather_rain_step(const Level& level) {
    const uint32_t t = level.weather.ticks;
    if (level.weather_art.effect < 2 || t <= kRain || t % 4 != 0) return -1;
    return static_cast<int>((t - kRain) / 4);
}

}  // namespace ws

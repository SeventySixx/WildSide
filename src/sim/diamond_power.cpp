#include "sim/diamond_power.hpp"

#include <algorithm>
#include <array>

#include "sim/enemies.hpp"
#include "sim/items.hpp"

namespace ws {

namespace {

constexpr int kCost = 20, kCostMore = 30, kCostHelmet5 = 5;
constexpr int kMaxHealthBonus = 4;
constexpr int kViewHigh = 224;

// The table of effects, by helmet: the first ten for 20 diamonds, the others for 50.
constexpr GemEffect kEffects[20] = {
    GemEffect::kOrbit, GemEffect::kShield, GemEffect::kRain,        GemEffect::kSlow,   GemEffect::kNone,
    GemEffect::kBounce, GemEffect::kOrbit, GemEffect::kShield,      GemEffect::kOrbit,  GemEffect::kChainShort,
    GemEffect::kChain, GemEffect::kChain,  GemEffect::kRainSeeking, GemEffect::kChain,  GemEffect::kNone,
    GemEffect::kBounce, GemEffect::kHealth, GemEffect::kSweep,      GemEffect::kLife,   GemEffect::kChainWide,
};

// Angles are in 256ths of a turn, anticlockwise from the right; values in 16384ths (Bhaskara's approximation).
int sine(int angle) {
    const int a = angle & 0x7F, p = a * (128 - a);
    const int value = 16384 * 16 * p / (5 * 128 * 128 - 4 * p);
    return (angle & 0x80) != 0 ? -value : value;
}
int cosine(int angle) { return sine(angle + 64); }

Fixed px(int v) { return Fixed::from_int(v); }

struct Target {
    bool found = false;
    int x = 0, y = 0, away = 0;
};

// The creature in the picture closest to (x, y), measured across plus down to `up` pixels above its feet (0x3F9BC).
Target nearest(const World& w, int x, int y, int up) {
    Target best;
    const int camera_x = w.camera_x.to_int(), camera_y = w.camera_y.to_int();
    for (const Enemy& e : w.enemies) {
        if (e.state == Enemy::State::kGone || e.state == Enemy::State::kAbsent || e.state == Enemy::State::kDying) continue;
        const int ex = e.x.to_int(), ey = e.y.to_int() - up;
        if (ex - camera_x < -8 || ex - camera_x >= 328 + w.beyond() || ey - camera_y < 16 || ey - camera_y >= 240) continue;
        const int away = (ex > x ? ex - x : x - ex) + (ey > y ? ey - y : y - ey);
        if (!best.found || away < best.away) best = {true, ex, ey, away};
    }
    return best;
}

Gem& add(DiamondPower& power) { return *power.gems.insert(power.gems.begin(), Gem{}); }  // the newest is walked first

void set_up(World& w, int index) {
    DiamondPower& d = w.diamond_power;
    d = DiamondPower{};
    d.index = static_cast<uint8_t>(index + 1);
    const GemEffect effect = kEffects[index];
    const int x = w.x.to_int(), y = w.y.to_int();
    switch (effect) {
        case GemEffect::kOrbit:
            for (int i = 0; i < 8; ++i) {
                Gem& g = add(d);
                g.radius = 33 << 16;
                g.angle = static_cast<uint8_t>(i * 32);
                g.size = -1;
            }
            break;
        case GemEffect::kShield:
        case GemEffect::kSlow: {
            // radius, height from the feet, angle: two rings of four and one of two
            struct Ring { int8_t radius, rise; uint8_t angle; };
            static constexpr Ring kShield[10] = {{12, -36, 0x00}, {12, -36, 0x80}, {12, 4, 0x40},  {12, 4, 0xC0},
                                                 {21, -26, 0x10}, {21, -26, 0x90}, {21, -6, 0x30}, {21, -6, 0xB0},
                                                 {24, -16, 0x20}, {24, -16, 0xA0}};
            static constexpr Ring kSlow[10] = {{12, -36, 0x00}, {12, -36, 0x80}, {12, 4, 0x80},  {12, 4, 0x00},
                                               {21, -26, 0x20}, {21, -26, 0xA0}, {21, -6, 0x60}, {21, -6, 0xE0},
                                               {24, -16, 0x40}, {24, -16, 0xC0}};
            d.timer = 480;
            for (const Ring& ring : effect == GemEffect::kShield ? kShield : kSlow) {
                Gem& g = add(d);
                g.radius = ring.radius << 16;
                g.angle = ring.angle;
                g.sy = ring.rise;
                g.size = -1;
            }
            break;
        }
        case GemEffect::kRain: d.timer = 720; break;
        case GemEffect::kRainSeeking: d.timer = 1800; break;
        case GemEffect::kBounce: {
            static constexpr int kThrow[5][2] = {{6, -4}, {7, -2}, {8, 0}, {7, 2}, {6, 4}};
            d.timer = 80;
            for (const auto& v : kThrow) {
                Gem& g = add(d);
                g.sx = static_cast<int16_t>(x - w.camera_x.to_int() + (w.facing_left ? -32 : 32));
                g.sy = static_cast<int16_t>(y - w.camera_y.to_int());
                g.vx = px(w.facing_left ? -v[0] : v[0]);
                g.vy = px(v[1]);
                g.x = w.camera_x + px(g.sx);
                g.y = w.camera_y + px(g.sy);
                g.size = 5;
            }
            break;
        }
        case GemEffect::kChain:
        case GemEffect::kChainWide:
        case GemEffect::kChainShort: {
            static constexpr int8_t kSizes[3][6] = {{6, 6, 5, 4, 3, 2}, {5, 4, 3, 2, 1, 1}, {4, 3, 2, 1, 1, 1}};
            const int which = effect == GemEffect::kChain ? 0 : effect == GemEffect::kChainWide ? 1 : 2;
            d.timer = which == 2 ? 480 : 1200;
            for (int i = 0; i < 6; ++i) {
                Gem& g = add(d);
                g.state = i == 0 ? 1 : 0;  // the first leads
                g.angle = 64;
                g.size = kSizes[which][i];
                g.x = px(x);
                g.y = px(y);
                for (int k = 0; k < 3; ++k) {
                    g.trail[static_cast<size_t>(2 * k)] = static_cast<int16_t>(x);
                    g.trail[static_cast<size_t>(2 * k + 1)] = static_cast<int16_t>(y);
                }
            }
            break;
        }
        case GemEffect::kSweep:
            d.timer = 1200;
            for (int i = 0; i < 10; ++i) {
                Gem& g = add(d);
                g.sx = static_cast<int16_t>(-8 * i);
                g.sy = static_cast<int16_t>(13 + 22 * i);
                g.size = 6;
                g.x = w.camera_x + px(g.sx);
                g.y = w.camera_y + px(g.sy);
            }
            break;
        case GemEffect::kHealth:
        case GemEffect::kLife:
            for (int i = 0; i < 10; ++i) {
                Gem& g = add(d);
                g.radius = 64 << 16;
                g.angle = static_cast<uint8_t>((i * 0x199999) >> 16);
                g.size = effect == GemEffect::kHealth ? kGemHealth : kGemLife;
                g.x = px(x);
                g.y = px(y - 16);
            }
            break;
        case GemEffect::kNone: d = DiamondPower{}; break;
    }
}

void try_start(World& w, Input in) {
    if (!in.pressed(kBtnAction) || !in.pressed(kBtnStart) || w.helmet == 4) return;
    int index = w.helmet % 10;
    if (index == 5) {  // helmet 5 has its own price, and nothing stronger
        if (w.diamonds < kCostHelmet5) return;
        w.diamonds -= kCostHelmet5;
    } else {
        if (w.diamonds < kCost) return;
        w.diamonds -= kCost;
        if (w.diamonds >= kCostMore) {
            w.diamonds -= kCostMore;
            index += 10;
        }
    }
    set_up(w, index);
}

// Takes away the gems marked for it (state 0xFF); the effect is over when the last one has gone.
void drop_spent(DiamondPower& d) {
    const size_t before = d.gems.size();
    d.gems.erase(std::remove_if(d.gems.begin(), d.gems.end(), [](const Gem& g) { return g.state == 0xFF; }), d.gems.end());
    if (d.gems.empty() && before != 0) d = DiamondPower{};
}

void orbit_step(World& w) {
    for (Gem& g : w.diamond_power.gems) {
        const int half = (g.radius >> 16) >> 1;
        const int size = half < 6 ? 0 : half < 8 ? 1 : half < 10 ? 2 : half < 11 ? 3 : half < 14 ? 4 : half < 18 ? 5 : 6;
        const int reach = g.radius >> 8;
        g.x = px(w.x.to_int() + ((cosine(g.angle) * reach) >> 22));
        g.y = px(w.y.to_int() - ((sine(g.angle) * reach) >> 22) - 16);
        g.size = static_cast<int8_t>(size);
        g.radius -= 0x400;
        if (half < 12) {  // the last of the way in
            g.radius -= 0x19000;
            if (g.radius < 0) g.state = 0xFF;
        }
        g.angle = static_cast<uint8_t>(g.angle - 4);
    }
}

void ring_step(World& w, int speed) {
    DiamondPower& d = w.diamond_power;
    if (--d.timer < -27) {
        d = DiamondPower{};
        return;
    }
    static constexpr int8_t kDepth[12] = {1, 1, 2, 2, 3, 3, 3, 3, 4, 4, 5, 5};
    const int shrink = std::max(0, -d.timer) >> 2;
    for (Gem& g : d.gems) {
        if (shrink == 0) g.angle = static_cast<uint8_t>(g.angle + speed);
        const int radius = g.radius >> 16;
        const int depth = std::clamp(((sine(g.angle) * radius) >> 14) + 24, 0, 47) >> 2;
        g.x = px(w.x.to_int() + ((cosine(g.angle) * radius) >> 14));
        g.y = px(w.y.to_int() + g.sy);
        g.size = static_cast<int8_t>(std::max(-1, kDepth[depth] - shrink));
    }
}

void rain_step(World& w, bool seeking) {
    DiamondPower& d = w.diamond_power;
    --d.timer;
    const int camera_x = w.camera_x.to_int(), camera_y = w.camera_y.to_int();
    if (d.timer >= 0 && d.count < 6 && (w.frame & 15) == 0) {
        ++d.count;
        Gem& g = add(d);
        g.x = px(camera_x + static_cast<int>(w.rng.next() % static_cast<uint32_t>(w.view_width)));
        g.y = px(camera_y - 8);
        g.vy = px(2);
        g.size = 4;
    }
    int turn = static_cast<int>(w.frame & 7);  // one gem looks about it on a frame
    const Fixed carried = Fixed::from_raw(w.vx.raw - (w.vx.raw >> 2));
    for (Gem& g : d.gems) {
        bool locked = g.state == 1;
        if (!locked && --turn == 0) {
            turn = 20;
            if (seeking) {
                const Target t = nearest(w, g.x.to_int(), g.y.to_int(), 8);
                if (t.found && t.away >= 8 && t.away < 64) {
                    int shift = 0;
                    for (int left = t.away >> 3; left != 0; left >>= 1) ++shift;
                    g.vx = Fixed::from_raw((px(t.x) - g.x).raw >> shift);
                    g.vy = Fixed::from_raw((px(t.y) - g.y).raw >> shift);
                    g.state = 1;
                    locked = true;
                }
            }
        }
        g.x += g.vx;
        if (!locked) g.x += carried;
        g.y += g.vy;
        const int sx = g.x.to_int() - camera_x, sy = g.y.to_int() - camera_y;
        if (sx <= g.size - 127 || sx >= 329 + g.size + w.beyond() || sy <= -19 || sy > 237) {
            g.state = 0xFF;
            --d.count;
        }
    }
    const bool over = d.timer < 0;
    drop_spent(d);
    if (over && d.gems.empty()) d = DiamondPower{};
}

// The leader turns toward the nearest creature, or the player, an eighth of a turn at a time judged.
void lead(World& w, Gem& g, int turn) {
    const int x = g.x.to_int(), y = g.y.to_int();
    Target t = nearest(w, x, y, 16);
    if (!t.found) t = {true, w.x.to_int(), w.y.to_int() - 16, 0};
    const int dx = t.x - x, up = y - t.y;
    const int wide = dx < 0 ? -dx : dx, high = up < 0 ? -up : up;
    int want = up < 0 ? 6 : 0;
    if (dx < 0) want ^= 2;
    if (high < wide) ++want;
    if ((want & 2) == 0) want ^= 1;
    const int heading = g.angle >> 5;
    bool left;  // anticlockwise
    if (want == heading) {
        if (dx == 0 && up == 0) return;
        left = cosine(g.angle) * up - sine(g.angle) * dx >= 0;
    } else {
        const int ahead = (want - heading) & 7;
        left = ahead < 4;
    }
    g.angle = static_cast<uint8_t>(g.angle + (left ? turn : -turn));
}

void chain_step(World& w, int turn, int speed) {
    DiamondPower& d = w.diamond_power;
    --d.timer;
    // Each follows the one made before it, three frames behind.
    for (size_t i = 0; i + 1 < d.gems.size(); ++i) {
        Gem& g = d.gems[i];
        const Gem& next = d.gems[i + 1];
        g.x = px(g.trail[0]);
        g.y = px(g.trail[1]);
        for (size_t k = 0; k < 4; ++k) g.trail[k] = g.trail[k + 2];
        g.trail[4] = static_cast<int16_t>(next.x.to_int());
        g.trail[5] = static_cast<int16_t>(next.y.to_int());
    }
    for (Gem& g : d.gems) {
        if (g.state != 1) continue;
        lead(w, g, turn);
        g.x += Fixed::from_raw((cosine(g.angle) * speed) >> 6);
        g.y -= Fixed::from_raw((sine(g.angle) * speed) >> 6);
        g.x += Fixed::from_raw(w.vx.raw >> 1);
        g.y += Fixed::from_raw(w.vy.raw >> 1);
    }
    if (d.timer < 0 && (w.frame & 15) == 0)
        for (Gem& g : d.gems)
            if (--g.size <= 0) g.state = 0xFF;
    drop_spent(d);
}

// A gem past its time loses a size every eighth frame.
void wither(const DiamondPower& d, Gem& g) {
    if (d.timer < 0 && (d.timer & 7) == 0 && --g.size < 0) g.state = 0xFF;
}

void bounce_step(World& w) {
    DiamondPower& d = w.diamond_power;
    --d.timer;
    const int wide = w.view_width;
    for (Gem& g : d.gems) {
        const int x = g.sx + g.vx.to_int(), y = g.sy + g.vy.to_int();
        if ((x < 0 && g.vx < Fixed{}) || (x >= wide && g.vx > Fixed{})) g.vx = -g.vx;
        if ((y < 0 && g.vy < Fixed{}) || (y >= kViewHigh && g.vy > Fixed{})) g.vy = -g.vy;
        g.sx = static_cast<int16_t>(x);
        g.sy = static_cast<int16_t>(y);
        g.x = w.camera_x + px(g.sx);
        g.y = w.camera_y + px(g.sy);
        wither(d, g);
    }
    drop_spent(d);
}

void sweep_step(World& w) {
    DiamondPower& d = w.diamond_power;
    --d.timer;
    for (Gem& g : d.gems) {
        const int at = g.sx;
        bool back = g.state == 1;
        if (!back) {
            g.sx = static_cast<int16_t>(at + 8);
            if (at >= 313 + w.beyond()) back = true;
        }
        if (back) {
            g.state = 1;
            g.sx = static_cast<int16_t>(g.sx - 8);
            if (at <= 7) g.state = 0;
            wither(d, g);
        }
        g.x = w.camera_x + px(at);
        g.y = w.camera_y + px(g.sy);
    }
    drop_spent(d);
}

// Ten circle out and come back in; then the gift is made.
void gift_step(World& w, const Level& level, bool life) {
    DiamondPower& d = w.diamond_power;
    ++d.timer;
    for (Gem& g : d.gems) {
        const int radius = g.radius >> 16;
        g.x = px(w.x.to_int() + ((cosine(g.angle) * radius) >> 14));
        g.y = px(w.y.to_int() - 16 - ((sine(g.angle) * radius) >> 14));
        if (d.timer < 64) {
            g.radius += 2 << 16;
            g.angle = static_cast<uint8_t>(g.angle - 2);
        } else {
            g.angle = static_cast<uint8_t>(g.angle + 1);
            g.radius -= 6 << 16;
            if (g.radius >= 0) continue;
            if (life) {
                ++w.lives;
            } else if (w.health_bonus < kMaxHealthBonus) {
                ++w.health_bonus;
                w.health = std::min(w.health + 1, max_health(w, level));
            }
            d = DiamondPower{};
            return;
        }
    }
}

// What the gems meet. Those of the rings and of the gifts touch nothing.
void collide(World& w, const Level& level) {
    DiamondPower& d = w.diamond_power;
    const GemEffect effect = gem_effect(d);
    if (effect == GemEffect::kNone || effect == GemEffect::kShield || effect == GemEffect::kSlow ||
        effect == GemEffect::kHealth || effect == GemEffect::kLife)
        return;
    for (Gem& g : d.gems) {
        if (g.size < 0 || g.state == 0xFF) continue;
        const int reach = g.size + 1;
        const GemHit hit = enemies_gem(w, level, g.x.to_int() - reach, g.y.to_int() - reach, 2 * reach, 2 * reach);
        if (hit == GemHit::kSpent || (hit == GemHit::kHit && effect == GemEffect::kOrbit)) g.state = 0xFF;
    }
    drop_spent(d);
}

}  // namespace

GemEffect gem_effect(const DiamondPower& power) {
    return power.index == 0 || power.index > 20 ? GemEffect::kNone : kEffects[power.index - 1];
}

void diamond_step(World& w, Input in, Level& level) {
    if (w.dead) {
        w.diamond_power = DiamondPower{};
        return;
    }
    switch (gem_effect(w.diamond_power)) {
        case GemEffect::kNone: try_start(w, in); return;
        case GemEffect::kOrbit: orbit_step(w); drop_spent(w.diamond_power); break;
        case GemEffect::kShield: ring_step(w, 6); break;
        case GemEffect::kSlow: ring_step(w, 2); break;
        case GemEffect::kRain: rain_step(w, false); break;
        case GemEffect::kRainSeeking: rain_step(w, true); break;
        case GemEffect::kBounce: bounce_step(w); break;
        case GemEffect::kChain: chain_step(w, 6, 0x400); break;
        case GemEffect::kChainWide: chain_step(w, 16, 0x480); break;
        case GemEffect::kChainShort: chain_step(w, 6, 0x300); break;
        case GemEffect::kSweep: sweep_step(w); break;
        case GemEffect::kHealth: gift_step(w, level, false); break;
        case GemEffect::kLife: gift_step(w, level, true); break;
    }
    collide(w, level);
}

bool diamond_shields(const World& w) { return gem_effect(w.diamond_power) == GemEffect::kShield; }

bool diamond_active(const World& w) {
    return gem_effect(w.diamond_power) != GemEffect::kNone ||
           (w.partner && gem_effect(w.partner->diamond_power) != GemEffect::kNone);
}

bool diamond_slows(const World& w) {
    return gem_effect(w.diamond_power) == GemEffect::kSlow ||
           (w.partner && gem_effect(w.partner->diamond_power) == GemEffect::kSlow);
}

}  // namespace ws

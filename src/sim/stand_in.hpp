// Two playing together: the rules are written for one player, so the second takes the first one's place while a rule
// is run for them (World is the Player it is run for, see D20 in docs/public/DECISIONS.md).
#pragma once

#include <utility>

#include "data/level.hpp"
#include "sim/world.hpp"

namespace ws {

// Whether there is a second player for the world's doings to reach: one in a bubble is out of it.
inline bool partner_in_play(const World& w) { return w.partner.has_value() && w.bubble[1] == 0; }

// Whether the second player is closer to (x, y) than the first: the one a creature or a shot there minds.
inline bool nearer_partner(const World& w, Fixed x, Fixed y) {
    if (!partner_in_play(w) || w.partner->dead) return false;
    const auto away = [&](const Player& p) {
        const int dx = p.x.to_int() - x.to_int(), dy = p.y.to_int() - y.to_int();
        return (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
    };
    return w.dead || away(*w.partner) < away(w);
}

// The sounds asked for since there were `from` of them were the second player's: they are heard apart.
inline void hand_over_cues(World& w, size_t from) {
    const auto first = w.cues.begin() + static_cast<std::ptrdiff_t>(from);
    w.partner_cues.insert(w.partner_cues.end(), first, w.cues.end());
    w.cues.erase(first, w.cues.end());
}

// While it lives, what is done is done for one of the two: for the partner (`second`) they stand in the first one's
// place, as wide as their helmet makes them. What happens meanwhile is theirs to feel.
class StandIn {
public:
    StandIn(World& world, Level& level, bool second)
        : world_(world), level_(level), second_(second), half_(level.physics.half_width), before_(world.events),
          cued_(world.cues.size()) {
        world_.events = 0;
        if (!second_) return;
        std::swap(static_cast<Player&>(world_), *world_.partner);
        if (const int32_t worn = level_.physics.helmet_half[world_.helmet % 10]; worn != 0) level_.physics.half_width = worn;
    }
    ~StandIn() {
        world_.taken[second_ ? 1 : 0] |= world_.events;
        world_.events |= before_;
        if (!second_) return;
        hand_over_cues(world_, cued_);
        std::swap(static_cast<Player&>(world_), *world_.partner);
        level_.physics.half_width = half_;
    }
    StandIn(const StandIn&) = delete;
    StandIn& operator=(const StandIn&) = delete;

private:
    World& world_;
    Level& level_;
    const bool second_;
    decltype(Physics::half_width) half_;
    const uint32_t before_;
    const size_t cued_;
};

// Does `part` for each of the two in play: for the first, then for the second.
template <class Part> void for_each_player(World& w, Level& level, Part&& part) {
    {
        const StandIn first(w, level, false);
        part();
    }
    if (partner_in_play(w)) {
        const StandIn second(w, level, true);
        part();
    }
}

}  // namespace ws

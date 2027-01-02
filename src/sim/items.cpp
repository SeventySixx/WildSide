#include "sim/items.hpp"

#include <cstddef>
#include <algorithm>
#include <cstdlib>

namespace ws {

namespace {

constexpr int32_t kGravity = 0x1388;  // per frame, 16.16 (read from the item code)
// The item appears 34 frames after the blow (measured): 33 of them pass before the box opens.
constexpr uint8_t kBoxFrames = 1;
constexpr int kHalf = 8;      // the item's box is 16x16 on its feet
constexpr int kContactHalf = 7, kContactTop = 12;  // what the player has to reach
constexpr int kDiamondCap = 99;
// Two together, a box of one diamond (the port's own rule): out of 100 rolls, 7 give five, 15 at least four, 30 at
// least three and 75 at least two. They are thrown out to the sides, an odd one falling straight down as ever.
constexpr int kMostThrown = 5;
constexpr int32_t kThrownAcross[kMostThrown][kMostThrown] = {
    {0},
    {-0x10000, 0x10000},
    {-0x10000, 0, 0x10000},
    {-0x18000, -0xC000, 0xC000, 0x18000},
    {-0x18000, -0xC000, 0, 0xC000, 0x18000},
};
constexpr int32_t kThrownUp = -0x18000;
constexpr int32_t kSlideDrag = 0x0C00;  // what a sliding diamond loses each frame
constexpr int kThrownSide = 6, kThrownTop = 12;  // its reach to each side and above its feet

int thrown_count(World& w) {
    const uint32_t roll = w.rng.next() % 100;
    return roll < 7 ? 5 : roll < 15 ? 4 : roll < 30 ? 3 : roll < 75 ? 2 : 1;
}
constexpr int kLifeCap = 99;
constexpr size_t kEmptiedKept = 40;  // the original's list is this long, the oldest forgotten first
constexpr uint32_t kScoreCap = 9999999;
constexpr uint32_t kLifeEvery = 50000;
constexpr uint32_t kScoreItem = 10000;
constexpr uint16_t kWarpLevel = 4;
constexpr uint32_t kWarpScore = 100000;

// The score of a burst; on level 4 it can open the secret way.
void take_score_item(World& w) {
    add_score(w, kScoreItem);
    if (w.place == kWarpLevel && w.score >= kWarpScore && w.warp == 0) w.warp = kWarpFrames;
}
// A diamond burst is ten (0x108CA): four leave on its first four frames and six more from the 24th (table 0x108AC).
constexpr int kBurstDiamonds = 10, kBurstFirst = 4, kBurstSecondAt = 24;
// Each is counted when it reaches the counter, 120 frames after it left.
constexpr uint16_t kKeptAge = 17;  // past the 16 frames of being thrown out
constexpr int kBurstFlight = 120;
constexpr int kScoreBurstLife = 180;  // long enough for the last digit to leave the screen

bool is_burst(uint8_t kind) {
    kind &= kItemKind;
    return kind == kContentScore || kind == kContentDiamonds;
}

int floor_block(int px) { return px >= 0 ? px / kBlockSize : -((-px + kBlockSize - 1) / kBlockSize); }

bool is_helmet(uint8_t kind) { return kind >= kContentFirstHelmet && kind <= kContentLastHelmet; }

// The sounds of `who` among those playing, as they stand now.
std::vector<uint8_t>& cues_of(World& w, const Player& who) {
    return &who == static_cast<const Player*>(&w) ? w.cues : w.partner_cues;
}

// A diamond's sound is the one's whose it is: `second` is the second player, as counters go. With them out of play it is
// left to all.
void heard_by_owner(World& w, bool second) {
    w.events |= kEventItem;
    if (!w.partner) return;
    const size_t at = second != w.swapped ? 1 : 0;
    if (at == 0 || w.bubble[1] == 0) w.taken[at] |= kEventItem;
}

// Kind 0 and 15 are diamonds, 11 an extra life, 12 a clock, 13 a continue. Kinds 1 and 14 are never picked up.
void collect(World& w, Player& who, uint8_t kind) {
    if (is_helmet(kind)) {
        who.picked = static_cast<uint8_t>(kind - kContentFirstHelmet + 1);  // put on on the next frame
    } else if (kind == 11) {
        w.lives = std::min(kLifeCap, w.lives + 1);  // heard at the touch, not here
    } else if (kind == 12) {
        w.time_left = std::min(kTimeCap, w.time_left + kTimeBonus);
    } else if (kind == 13) {
        ++w.continues;
        cues_of(w, who).push_back(0x2C);
    }
}

}  // namespace

int& diamonds_of(World& w, bool second) {
    return w.partner && second != w.swapped ? w.partner->diamonds : w.diamonds;
}

int max_health(uint8_t helmet, const Level& level) {
    // The original's table, minus its helmet-less entry (2).
    static constexpr int kHelmetHealth[10] = {2, 3, 3, 3, 3, 3, 5, 3, 3, 3};
    return level.health + kHelmetHealth[helmet % 10] - kHelmetHealth[0];
}

int max_health(const Player& p, const Level& level) { return max_health(p.helmet, level) + p.health_bonus + p.mask_bonus; }

void set_helmet(World& w, const Level& level, uint8_t helmet) {
    // Hack: the same helmet again is a hit point more, for as long as it is worn.
    if (helmet != w.helmet)
        w.mask_bonus = 0;
    else if (w.hacks.mask && helmet != 0 && max_health(helmet, level) + w.health_bonus + w.mask_bonus < kHackHealthCap)
        ++w.mask_bonus;
    if (helmet != w.helmet) {
        w.change_from = w.helmet;
        w.change_age = 0;
        w.change_length = static_cast<uint16_t>(level.change[w.helmet % 10].size() + level.change[helmet % 10].size());
    } else {
        if (helmet != 0) w.cues.push_back(0x2A);  // 0x7C86: the one he wears already
        w.vx = Fixed{};  // the same helmet again is put on anew: he starts over from standing still
    }
    w.helmet = helmet;
    if (helmet != 0) w.helmets_found |= static_cast<uint16_t>(1u << helmet % 10);
    w.health = max_health(helmet, level) + w.health_bonus + w.mask_bonus;
    w.pose = 0;
    w.spinning = false;
}

uint16_t item_life(uint8_t kind) {
    kind &= kItemKind;
    // 500 frames for a diamond (0x10368), 800 for bonuses 11..13 (0x10C8A). A helmet waits for ever: its routine
    // (0x10464) has no count.
    if (kind == kContentDiamonds) return kBurstFlight + kBurstSecondAt + (kBurstDiamonds - kBurstFirst) - 1;
    if (kind == kContentScore) return kScoreBurstLife;
    return kind == 0 || kind == 15 ? 500 : 800;
}

bool item_blinks(const Item& item) {
    // For the last 200 frames of a diamond (0x103A0) its picture goes 3 frames on, 3 off (script 0x10D80); for the
    // last 300 of a bonus (0x10726) 6 and 6 (script 0x10C0E). Both start on.
    if (is_burst(item.kind) || is_helmet(item.kind) || (item.kind & kItemKind) >= kContentTaken) return false;
    const bool diamond = item.kind == 0 || item.kind == 15;
    const int since = (diamond ? 200 : 300) - (item_life(item.kind) - item.age);
    return since >= 0 && since / (diamond ? 3 : 6) % 2 != 0;
}

void add_score(World& w, uint32_t points) {
    const uint32_t before = w.score;
    w.score = std::min(kScoreCap, w.score + points);
    if (w.score / kLifeEvery != before / kLifeEvery) {
        w.lives = std::min(kLifeCap, w.lives + 1);  // silent (0x10ABE); the tally sounds its own (0xD7B2)
    }
}

void lose_life(World& w) {
    w.helmet = 0;
    w.mask_bonus = 0;
    if (w.lives > 0 && !w.hacks.lives) --w.lives;
    w.game_over = w.lives == 0;  // 0xB838: the death routine leaves for the game over screen when the count reaches zero
}

bool last_life(const World& w) { return !w.hacks.lives && w.lives <= 1; }

BonusCount level_bonuses(const World& w, int path, int speed) {
    BonusCount out;
    const uint32_t seconds = w.time_left / 60;
    // the digits of the clock, minutes then seconds, times ten
    out.bonuses.push_back({kBonusTime, (seconds / 60 * 100 + seconds % 60) * 10});
    if (!w.was_hit) out.bonuses.push_back({kBonusNoHit, 5000});
    if (!w.took_item) out.bonuses.push_back({kBonusNoPrize, 5000});
    if (path > 0) out.bonuses.push_back({kBonusPath, static_cast<uint32_t>(path) * 1000});
    if (speed > 0 && std::min(w.play_ticks / 60, 255u) <= static_cast<uint32_t>(speed)) {
        out.bonuses.push_back({kBonusSpeed, 10000});
        out.speed_limit = static_cast<uint32_t>(speed);
    }
    return out;
}

bool BonusCount::count(World& w) {
    for (Bonus& b : bonuses) {
        if (b.points == 0) continue;
        const uint32_t moved = std::min(b.points, step);
        b.points -= moved;
        add_score(w, moved);
        if (++frames == 120) {
            frames = 0;
            step *= 4;
        }
        return true;
    }
    return false;
}

bool use_continue(World& w) {
    if (w.continues <= 0) return false;
    --w.continues;
    w.lives = kStartLives;
    w.diamonds = 0;
    if (w.partner) w.partner->diamonds = 0;
    w.helmet = 0;
    w.score = 0;  // 0xD1DA
    w.game_over = false;
    w.time_left = kTimeLimit;
    return true;
}

int shown_helmet_of(const Player& p, const Level& level) {
    int helmet = 0;
    const ChangeStep* change = change_step(p, level, helmet);
    if (p.dying == 1) return 0;
    if (change == nullptr) return p.helmet % 10;
    return (change->flags & 1) != 0 ? helmet % 10 : 0;
}

const ChangeStep* change_step(const Player& w, const Level& level, int& helmet) {
    if (w.change_age >= w.change_length) return nullptr;
    const auto& off = level.change[w.change_from % 10];
    if (w.change_age < off.size()) {
        helmet = w.change_from;
        return &off[off.size() - 1 - w.change_age];
    }
    helmet = w.helmet;
    const auto& on = level.change[w.helmet % 10];
    const size_t at = w.change_age - off.size();
    return at < on.size() ? &on[at] : nullptr;
}

void items_spawn(World& w, uint8_t content, int bx, int by, const Level* level, bool by_second) {
    if (is_helmet(content)) {
        // Only one helmet lies around at a time (two, one each, when two play together).
        w.items.erase(std::remove_if(w.items.begin(), w.items.end(),
                                     [](const Item& i) { return is_helmet(i.kind & kItemKind); }),
                      w.items.end());
    }
    content &= 15;
    if (is_helmet(content) && w.partner) {
        // to a side if the two cells that way are open; else it drops under the box
        const auto open = [&](int step) {
            if (level == nullptr) return true;
            for (const int x : {bx + step, bx + 2 * step}) {
                const Shape s = level->shape_at(x, by);
                if (x < 0 || x >= level->width || (s != Shape::kEmpty && s != Shape::kHidden)) return false;
            }
            return true;
        };
        const bool left = open(-1), right = open(1);
        for (const int who : {0, 1}) {
            const bool aside = who == 0 ? left : right;
            Item helmet;
            helmet.kind = static_cast<uint8_t>(content | (who != 0 ? kItemForPartner : 0) | (aside ? kItemSideways : 0));
            const int apart = !left && !right ? (who != 0 ? 8 : -8) : 0;  // side by side under the box
            helmet.x = Fixed::from_int(bx * kBlockSize + kBlockSize / 2 + apart);
            helmet.y = Fixed::from_int(by * kBlockSize + 1);
            helmet.wait = kBoxFrames;
            if (w.items.size() < kMaxItems) w.items.push_back(helmet);
        }
        return;
    }
    if (content >= 11 && content <= 13) {
        const uint32_t key = static_cast<uint32_t>(w.place) << 24 | static_cast<uint32_t>(content) << 20 |
                             static_cast<uint32_t>(by) << 10 | static_cast<uint32_t>(bx);
        if (std::find(w.emptied.begin(), w.emptied.end(), key) != w.emptied.end()) {
            content = 0;
        } else {
            if (w.emptied.size() >= kEmptiedKept) w.emptied.erase(w.emptied.begin());
            w.emptied.push_back(key);
        }
    }
    // With the hack that keeps them they pile up: the oldest left lying makes room.
    if (w.hacks.items && w.items.size() >= kMaxItems) {
        const auto lying = std::find_if(w.items.begin(), w.items.end(), [](const Item& it) {
            return (it.kind & kItemKind) < kContentTaken && !is_burst(it.kind) && !is_helmet(it.kind & kItemKind);
        });
        if (lying != w.items.end()) w.items.erase(lying);
    }
    // Both bursts need no touch.
    if (w.items.size() >= kMaxItems) {
        if (content == kContentScore) take_score_item(w);
        if (content == kContentDiamonds) {
            int& counter = diamonds_of(w, by_second);
            counter = std::min(kDiamondCap, counter + kBurstDiamonds);
        }
        return;
    }
    Item it;
    it.kind = content;
    it.x = Fixed::from_int(bx * kBlockSize + kBlockSize / 2);
    // Just inside the top of the box, which it falls out of the bottom of (original y = the box's top row).
    it.y = Fixed::from_int(by * kBlockSize + (is_burst(content) ? 0 : 1));
    it.wait = kBoxFrames;  // a burst too
    if (content == kContentDiamonds && by_second) it.kind |= kItemForPartner;
    if (w.partner && (content == 0 || content == 15)) {
        const int count = thrown_count(w);
        for (int i = 0; i < count && w.items.size() < kMaxItems; ++i) {
            Item one = it;
            one.vx = Fixed::from_raw(kThrownAcross[count - 1][i]);
            if (one.vx.raw != 0) one.vy = Fixed::from_raw(kThrownUp);
            w.items.push_back(one);
        }
        return;
    }
    w.items.push_back(it);
}

void items_step(World& w, const Level& level, Fixed x, Fixed y, const std::pair<Fixed, Fixed>* partner) {
    if (w.items.empty()) return;
    // Who can reach: the player, and the second one if in play. A crouching player is lower and narrower.
    struct Reach {
        Player* who;
        bool second;  // whose helmets they take
        int px, py, half, height;
    };
    // The original tests contact before it moves the player, so against where the frame started (measured).
    const auto reach_of = [&](Player& p, bool second, Fixed from_x, Fixed from_y) {
        const int32_t worn = level.physics.helmet_half[p.helmet % 10];
        const int standing = &p == static_cast<Player*>(&w) || worn == 0 ? static_cast<int>(level.physics.half_width)
                                                                        : static_cast<int>(worn);
        return Reach{&p, second, from_x.to_int(), from_y.to_int(),
                     p.crouching ? static_cast<int>(level.physics.crouch_half_width) : standing,
                     p.crouching ? static_cast<int>(level.physics.crouch_height) : standing_height(level.physics, p.helmet)};
    };
    std::vector<Reach> reaches{reach_of(w, w.swapped, x, y)};
    if (w.partner && partner != nullptr) reaches.push_back(reach_of(*w.partner, !w.swapped, partner->first, partner->second));
    for (size_t i = 0; i < w.items.size();) {
        Item& it = w.items[i];
        if (it.wait > 0) {
            // the score of its burst counts as soon as the box has finished (0x10A90)
            if (--it.wait == 0 && it.kind == kContentScore) take_score_item(w);  // without a sound
            if (it.wait == 0 && (it.kind & kItemKind) == kContentDiamonds)
                heard_by_owner(w, (it.kind & kItemForPartner) != 0);  // the first of the ten leaves
            ++i;
            continue;
        }
        if (it.age < 0xFFFF) ++it.age;  // a helmet can lie there longer than the count goes
        const uint8_t kind = it.kind & kItemKind;
        const bool for_second = (it.kind & kItemForPartner) != 0;
        if ((it.kind & kItemSideways) != 0 && it.age <= 16) it.x += Fixed::from_int(for_second ? 2 : -2);  // thrown out
        if (kind >= kContentTaken) {
            if (it.age >= kTakenFlight) {
                if (kind == kContentTaken) {
                    int& counter = diamonds_of(w, for_second);
                    counter = std::min(kDiamondCap, counter + 1);
                } else {
                    collect(w, w, kind == kContentTakenLife ? 11 : 12);
                }
                w.items.erase(w.items.begin() + static_cast<std::ptrdiff_t>(i));
            } else {
                ++i;
            }
            continue;
        }
        if (is_burst(it.kind)) {
            // each diamond of the ten sounds as it leaves (0x1090C)
            if (kind == kContentDiamonds &&
                (it.age < kBurstFirst || (it.age >= kBurstSecondAt && it.age < kBurstSecondAt + kBurstDiamonds - kBurstFirst)))
                heard_by_owner(w, for_second);
            const int arrived = it.age - kBurstFlight;  // frames since the first one reached the counter
            if (kind == kContentDiamonds && arrived >= 0 && (arrived < kBurstFirst || arrived >= kBurstSecondAt)) {
                int& counter = diamonds_of(w, for_second);
                counter = std::min(kDiamondCap, counter + 1);
            }
            if (it.age >= item_life(it.kind))
                w.items.erase(w.items.begin() + static_cast<std::ptrdiff_t>(i));
            else
                ++i;
            continue;
        }
        // Kept by the hack: its age stops once it is out of the box, short of the blinking and of the end.
        if (w.hacks.items && !is_helmet(kind)) it.age = std::min<uint16_t>(it.age, kKeptAge);
        // Falls until it comes down on a cell that is not open (empty or hidden: 0x10C38), slopes included; the box it
        // starts in does not hold it.
        const auto holds = [&](int cell_x, int cell_y) {
            const Shape s = level.shape_at(cell_x, cell_y);
            return s != Shape::kEmpty && s != Shape::kHidden;
        };
        if (it.vx.raw != 0) {  // thrown: sideways first, and back off whatever is in the way
            const int side = it.vx.raw > 0 ? kThrownSide : -kThrownSide;
            const Fixed next = it.x + it.vx;
            const int row = floor_block(it.y.to_int() - 1), to = floor_block(next.to_int() + side);
            if (to != floor_block(it.x.to_int() + side) && (to < 0 || to >= level.width || holds(to, row)))
                it.vx.raw = -it.vx.raw / 2;
            else
                it.x = next;
        }
        const int fx = floor_block(it.x.to_int());
        const int below = floor_block(it.y.to_int());
        if (it.vy.raw >= 0 && it.y.raw == Fixed::from_int(below * kBlockSize).raw && holds(fx, below)) {
            it.vy = Fixed{};
            it.vx.raw = it.vx.raw > 0 ? std::max(0, it.vx.raw - kSlideDrag) : std::min(0, it.vx.raw + kSlideDrag);
        } else {
            it.vy.raw += kGravity;
            if (it.vy.raw < 0) {  // on the way up: a ceiling stops it
                const Fixed up = it.y + it.vy;
                if (holds(fx, floor_block(up.to_int() - kThrownTop)))
                    it.vy = Fixed{};
                else
                    it.y = up;
            } else {
                it.y.raw += it.vy.raw;
                const int landed = floor_block(it.y.to_int());
                if (landed != below && holds(fx, landed)) {
                    it.y = Fixed::from_int(landed * kBlockSize);
                    it.vy = Fixed{};
                    it.vx.raw = it.vx.raw * 3 / 4;
                }
            }
        }
        const bool gone = (!is_helmet(kind) && it.age >= item_life(kind)) || it.y.to_int() > level.height * kBlockSize + kBlockSize;
        // Contact is narrower than the picture: measured in the original, 7 pixels to each side and 12 above its
        // origin. An item at rest has that origin 2 pixels lower there than here; a falling one does not.
        const int iy = it.y.to_int() + (it.vy.raw == 0 ? 2 : 0);
        // A helmet goes on a frame after the touch, so its touch is tried where he is now: the same moment as above.
        Player* toucher = nullptr;
        for (const Reach& r : reaches) {
            if (is_helmet(kind) && w.partner && r.second != for_second) continue;  // each takes their own
            if ((it.kind & kItemSideways) != 0 && it.age <= 16) continue;  // still in the air, on its way out
            const int qx = is_helmet(kind) ? r.who->x.to_int() : r.px, qy = is_helmet(kind) ? r.who->y.to_int() : r.py;
            if (!r.who->dead && std::abs(it.x.to_int() - qx) < r.half + kContactHalf && qy >= iy - kContactTop &&
                qy - r.height < iy) {
                toucher = r.who;
                break;
            }
        }
        const bool touched = toucher != nullptr;
        const bool flies = kind == 0 || kind == 15 || kind == 11 || kind == 12;
        if (touched) {
            if (!flies) collect(w, *toucher, kind);
            w.took_item = true;
            // a new helmet has its own sound, played while it is put on
            if (kind >= 11 && kind <= 13) {
                if (kind == 11) cues_of(w, *toucher).push_back(0x29);  // 0xB94C
                w.events |= kEventBonus;  // felt only: a clock is silent when taken, the others have their cue
                w.taken[toucher == static_cast<Player*>(&w) ? 0 : 1] |= kEventBonus;  // felt by who took it
            }
            else if (!is_helmet(kind)) {
                w.events |= kEventItem;
                w.taken[toucher == static_cast<Player*>(&w) ? 0 : 1] |= kEventItem;
            }
        }
        // The item of a continue sounds as it goes, however it goes (0x10838).
        if (it.kind == 13 && (touched || gone)) (toucher != nullptr ? cues_of(w, *toucher) : w.cues).push_back(0x6A);
        if (touched && flies) {  // it flies to its counter and is counted there
            bool second = false;
            for (const Reach& r : reaches)
                if (r.who == toucher) second = r.second;
            it.kind = it.kind == 11   ? kContentTakenLife
                      : it.kind == 12 ? kContentTakenTime
                                      : static_cast<uint8_t>(kContentTaken | (second ? kItemForPartner : 0));
            it.vx = Fixed{};
            it.age = 0;
            it.x -= Fixed::from_int(w.camera_x.to_int());
            it.y -= Fixed::from_int(w.camera_y.to_int());
            ++i;
        } else if (touched || gone) {
            w.items.erase(w.items.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
    for (const Item& it : w.items)
        if (it.kind == 12) w.loops |= kLoopClock;  // 0x10780, 0x107E0
}

}  // namespace ws

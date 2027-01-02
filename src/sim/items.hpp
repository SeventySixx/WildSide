// Pick-ups that come out of prize boxes. What each content kind is follows docs/public/RESEARCH.md ("Prize box contents");
// where the notes say UNVERIFIED the engine's rule is a best reading.
#pragma once

#include <utility>

#include "data/level.hpp"
#include "sim/world.hpp"

namespace ws {

// The content kinds of a prize box (the low four bits of its word in the level data).
inline constexpr uint8_t kContentScore = 1;       // 10000 points
inline constexpr uint8_t kContentFirstHelmet = 2;  // kinds 2..10 are the helmets 1..9 (UNVERIFIED mapping)
inline constexpr uint8_t kContentLastHelmet = 10;
inline constexpr uint8_t kContentDiamonds = 14;   // a handful of diamonds (UNVERIFIED count)
// A diamond just taken, on its way to the counter (not a box content): its x and y are places on the screen.
inline constexpr uint8_t kContentTaken = 16;
// An extra life and a clock fly to their counters in the same way (0xFE7A, 0xFF1E), and count on arrival.
inline constexpr uint8_t kContentTakenLife = 17;
inline constexpr uint8_t kContentTakenTime = 18;
inline constexpr int kPuffLife = 24;  // frames the flash over an opened box lasts (script at 0x102DE)
inline constexpr int kTakenFlight = 33;  // frames until it is counted (measured)

// Puts the content of the prize at cell (bx, by) on top of it.
// With two playing together a helmet comes out twice, one for each, thrown to the sides where `level` shows room; a
// box of one diamond throws out up to five; and `by_second` says the second player struck the box.
void items_spawn(World& w, uint8_t content, int bx, int by, const Level* level = nullptr, bool by_second = false);

// The counter of the first player or of the second, whoever is standing in as which.
int& diamonds_of(World& w, bool second);

// One frame: items fall, wait, are picked up by the player or expire.
// x, y: where the player started the frame; `partner`: the same of the second player, when they are in play.
void items_step(World& w, const Level& level, Fixed x, Fixed y, const std::pair<Fixed, Fixed>* partner = nullptr);

// How many frames an item waits (a helmet: no limit, this is not used), and whether its picture is hidden this frame (the last frames flicker).
uint16_t item_life(uint8_t kind);
bool item_blinks(const Item& item);

// Adds to the score; every 50000 points crossed give a life (cap 99).
void add_score(World& w, uint32_t points);

// The bonuses for reaching the flag (0xD468), in the order shown.
enum BonusKind { kBonusTime, kBonusNoHit, kBonusNoPrize, kBonusPath, kBonusSpeed };

struct Bonus {
    int kind = kBonusTime;
    uint32_t points = 0;  // still to be counted into the score
};

struct BonusCount {
    std::vector<Bonus> bonuses;
    uint32_t speed_limit = 0;  // seconds
    uint32_t step = 40;        // points a frame, four times as many every 120 frames
    int frames = 0;

    // Moves some points into the score. False when there are none left.
    bool count(World& w);
};

// `path` is in thousands and `speed` in seconds; 0 means the level has no such bonus.
BonusCount level_bonuses(const World& w, int path, int speed);

// Hit points of a helmet: the level's base value plus what the helmet adds (table at 0xBDB6 of the original: 2 without a
// helmet, 3 with most, 5 with helmet 7).
int max_health(uint8_t helmet, const Level& level);
int max_health(const Player& p, const Level& level);  // with what the diamond power has added

inline constexpr int kMostDiamonds = 99;
inline constexpr int kHackHealthCap = 10;  // hit points the hack of the helmet taken again goes up to

// The player puts a helmet on (0 = none): the hit points are full again.
void set_helmet(World& w, const Level& level, uint8_t helmet);

inline constexpr uint32_t kTimeLimit = 3 * 60 * 60;   // frames a level number starts with (0x6532)
inline constexpr uint32_t kTimeCap = 10 * 60 * 60;
inline constexpr uint32_t kTimeBonus = 181 * 60;       // the clock: three minutes and a second (0xFF9A)

// Spends a continue after a game over: three lives, no helmet, no diamonds, no score. False if there is none.
bool use_continue(World& w);

// The frame of the helmet change being shown, and whose it is; null when the helmet is not changing.
const ChangeStep* change_step(const Player& p, const Level& level, int& helmet);

// The helmet whose sprites and colours one is drawn with now: during a change, the one the step asks for; struck down,
// none (0xB7EA).
int shown_helmet_of(const Player& p, const Level& level);

// A lost life: the helmet is gone; with the last one `game_over` is set.
void lose_life(World& w);
// Is the life being played the last one? Never with the hack of infinite lives.
bool last_life(const World& w);

}  // namespace ws

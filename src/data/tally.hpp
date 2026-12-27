// What the screen at the end of a level needs (tally.wst, docs/public/FORMAT.md): the pictures of the plan the level
// is redrawn as, the words and digits of the bonuses, and each level's figures.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "data/sprites.hpp"

namespace ws {

// The blocks of the plan, 16x16.
enum PlanBlock { kPlanEmpty, kPlanUpRight, kPlanUpLeft, kPlanSolid, kPlanSpikes, kPlanSpecial, kPlanBlocks };

// The words, in the order of Tally::frames; the ten digits follow.
enum TallyWord {
    kWordBonus, kWordContinues, kWordNoHit, kWordNoPrize, kWordPath,
    kWordScore, kWordSeconds, kWordSpeed, kWordTime, kWordUnder, kWordDigit,
    kWordExtraLife = kWordDigit + 10  // after the ten digits
};

struct LevelFigures {
    uint8_t path = 0;   // path bonus in thousands
    uint8_t speed = 0;  // the speed bonus is for this many seconds or fewer
};

struct Tally {
    std::array<LevelColour, 16> palette{};  // of the plan; entry 0 is unused
    std::array<std::array<uint8_t, 256>, kPlanBlocks> blocks{};
    std::vector<uint8_t> room;         // 320x224 in the plan's colours, behind the plan
    std::vector<Frame> frames;         // in the plan's colours, never dimmed
    std::vector<LevelFigures> levels;  // by level number; levels past the end have neither bonus
};

// Parses a whole .wst file. On failure returns false and describes the problem.
bool load_tally(const uint8_t* bytes, size_t size, Tally& out, std::string& error);

}  // namespace ws

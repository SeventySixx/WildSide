// Recorded input sequences, used for deterministic regression tests.
#pragma once

#include <cstdint>
#include <vector>

#include "sim/world.hpp"

namespace ws {

struct Replay {
    std::vector<Input> frames;
};

// Procedurally generated input pattern (no external data): runs right, jumps, turns back.
Replay make_test_replay(uint32_t frame_count);

// Runs the replay from a fresh world and returns the final world hash.
uint64_t run_replay(const Replay& r);

}  // namespace ws

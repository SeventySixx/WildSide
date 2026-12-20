// Small deterministic PRNG (xorshift32). Part of the simulation state.
#pragma once

#include <cstdint>

namespace ws {

struct Rng {
    uint32_t state = 0x2545F491u;  // must never be 0

    constexpr uint32_t next() {
        uint32_t x = state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state = x;
        return x;
    }
};

}  // namespace ws

// The original's recorded demos, in the engine's own format (demo.wsd, docs/public/FORMAT.md).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ws {

struct Demo {
    uint16_t level = 0;           // the number of the level file
    bool alone = false;           // the level is played without its enemies
    std::vector<uint8_t> inputs;  // a controller byte a frame: up, down, left, right, B, C, A, start from bit 0
};

// Parses a whole .wsd file. On failure returns false and describes the problem.
bool load_demos(const uint8_t* bytes, size_t size, std::vector<Demo>& out, std::string& error);

}  // namespace ws

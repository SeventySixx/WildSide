// FNV-1a 64-bit hashing, used for state/framebuffer fingerprints in regression tests.
#pragma once

#include <cstddef>
#include <cstdint>

namespace ws {

class Hasher {
public:
    constexpr void add_byte(uint8_t b) {
        h_ ^= b;
        h_ *= 0x100000001B3ull;
    }
    constexpr void add_u32(uint32_t v) {
        for (int i = 0; i < 4; ++i) add_byte(static_cast<uint8_t>(v >> (8 * i)));
    }
    constexpr void add_bytes(const uint8_t* p, size_t n) {
        for (size_t i = 0; i < n; ++i) add_byte(p[i]);
    }
    constexpr uint64_t value() const { return h_; }

private:
    uint64_t h_ = 0xCBF29CE484222325ull;
};

}  // namespace ws

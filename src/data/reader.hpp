// Little-endian cursor over a memory buffer. Callers check has() before reading.
#pragma once

#include <cstddef>
#include <cstdint>

namespace ws {

struct Reader {
    const uint8_t* p;
    size_t left;

    bool has(size_t n) const { return left >= n; }
    const uint8_t* take(size_t n) {
        const uint8_t* at = p;
        p += n;
        left -= n;
        return at;
    }
    uint8_t u8() { return *take(1); }
    uint16_t u16() {
        const uint8_t* b = take(2);
        return static_cast<uint16_t>(b[0] | (b[1] << 8));
    }
    int16_t i16() { return static_cast<int16_t>(u16()); }
    uint32_t u32() {
        const uint32_t lo = u16();
        return lo | (static_cast<uint32_t>(u16()) << 16);
    }
};

}  // namespace ws

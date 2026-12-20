// Fixed-point arithmetic (16.16) used by the deterministic simulation.
// Integer-only: results are identical on every platform and compiler.
#pragma once

#include <cstdint>

namespace ws {

struct Fixed {
    static constexpr int kFracBits = 16;
    static constexpr int32_t kOne = 1 << kFracBits;

    int32_t raw = 0;

    constexpr Fixed() = default;
    static constexpr Fixed from_raw(int32_t r) {
        Fixed f;
        f.raw = r;
        return f;
    }
    static constexpr Fixed from_int(int32_t v) { return from_raw(static_cast<int32_t>(
        static_cast<uint32_t>(v) << kFracBits)); }

    // Floor division by 2^16 (arithmetic shift; well defined since C++20).
    constexpr int32_t to_int() const { return raw >> kFracBits; }

    friend constexpr Fixed operator+(Fixed a, Fixed b) {
        return from_raw(static_cast<int32_t>(static_cast<uint32_t>(a.raw) +
                                             static_cast<uint32_t>(b.raw)));
    }
    friend constexpr Fixed operator-(Fixed a, Fixed b) {
        return from_raw(static_cast<int32_t>(static_cast<uint32_t>(a.raw) -
                                             static_cast<uint32_t>(b.raw)));
    }
    friend constexpr Fixed operator-(Fixed a) { return from_raw(0) - a; }
    friend constexpr Fixed operator*(Fixed a, Fixed b) {
        return from_raw(static_cast<int32_t>((static_cast<int64_t>(a.raw) * b.raw) >> kFracBits));
    }
    constexpr Fixed& operator+=(Fixed o) { return *this = *this + o; }
    constexpr Fixed& operator-=(Fixed o) { return *this = *this - o; }

    friend constexpr bool operator==(Fixed a, Fixed b) { return a.raw == b.raw; }
    friend constexpr bool operator!=(Fixed a, Fixed b) { return a.raw != b.raw; }
    friend constexpr bool operator<(Fixed a, Fixed b) { return a.raw < b.raw; }
    friend constexpr bool operator>(Fixed a, Fixed b) { return a.raw > b.raw; }
    friend constexpr bool operator<=(Fixed a, Fixed b) { return a.raw <= b.raw; }
    friend constexpr bool operator>=(Fixed a, Fixed b) { return a.raw >= b.raw; }
};

// Builds a Fixed from a rational number num/den (den > 0), truncating toward zero.
constexpr Fixed fx_ratio(int32_t num, int32_t den) {
    return Fixed::from_raw(static_cast<int32_t>((static_cast<int64_t>(num) << Fixed::kFracBits) / den));
}

constexpr Fixed fx_clamp(Fixed v, Fixed lo, Fixed hi) { return v < lo ? lo : (v > hi ? hi : v); }

}  // namespace ws

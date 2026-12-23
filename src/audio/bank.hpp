// The sound data of a game in the engine's own file (sound.wsa, docs/public/FORMAT.md), taken from the user's ROM by the
// converter: instruments, pitch envelopes, sequences, samples and the two pitch tables of the driver.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ws {

struct SoundBank {
    // As in the ROM; each begins with a table of 16-bit offsets, except the samples' 12-byte records.
    std::vector<uint8_t> patches, envelopes, sequences, samples;
    std::array<uint16_t, 13> fm_pitch{};    // FM frequency numbers of one octave and the next C
    std::array<uint16_t, 64> psg_period{};  // square wave periods, from note 33 up
};

// Parses a whole .wsa file. On failure returns false and describes the problem.
bool load_sound_bank(const uint8_t* bytes, size_t size, SoundBank& out, std::string& error);

}  // namespace ws

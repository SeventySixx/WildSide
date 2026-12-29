#include "audio/bank.hpp"

#include <cstddef>
#include <cstring>

#include "data/reader.hpp"

namespace ws {
namespace {

bool parse(Reader r, SoundBank& out) {
    if (!r.has(6) || std::memcmp(r.take(4), "WSAU", 4) != 0 || r.u16() != 1) return false;
    for (std::vector<uint8_t>* part : {&out.patches, &out.envelopes, &out.sequences, &out.samples}) {
        if (!r.has(4)) return false;
        const size_t n = r.u32();
        if (n > (1u << 20) || !r.has(n)) return false;
        const uint8_t* at = r.take(n);
        part->assign(at, at + n);
    }
    if (r.left != 2 * (out.fm_pitch.size() + out.psg_period.size())) return false;
    for (uint16_t& v : out.fm_pitch) v = r.u16();
    for (uint16_t& v : out.psg_period) v = r.u16();
    return true;
}

}  // namespace

bool load_sound_bank(const uint8_t* bytes, size_t size, SoundBank& out, std::string& error) {
    out = SoundBank{};
    if (parse(Reader{bytes, size}, out)) return true;
    out = SoundBank{};
    error = "not a valid sound file";
    return false;
}

}  // namespace ws

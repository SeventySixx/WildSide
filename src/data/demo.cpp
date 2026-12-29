#include "data/demo.hpp"

#include <cstddef>
#include <cstring>

namespace ws {

bool load_demos(const uint8_t* bytes, size_t size, std::vector<Demo>& out, std::string& error) {
    out.clear();
    size_t at = 0;
    const auto fail = [&](const char* why) {
        error = why;
        out.clear();
        return false;
    };
    const auto u16 = [&]() {
        const unsigned v = static_cast<unsigned>(bytes[at] | bytes[at + 1] << 8);
        at += 2;
        return static_cast<uint16_t>(v);
    };
    if (size < 8 || std::memcmp(bytes, "WSDM", 4) != 0) return fail("not a demo file");
    at = 4;
    if (u16() != 2) return fail("unknown version");
    const uint16_t count = u16();
    if (count == 0 || count > 16) return fail("bad demo count");
    out.resize(count);
    for (Demo& demo : out) {
        if (size - at < 6) return fail("truncated");
        demo.level = u16();
        demo.alone = (u16() & 1) != 0;
        const size_t frames = u16();
        if (frames == 0 || size - at < frames) return fail("truncated");
        demo.inputs.assign(bytes + at, bytes + at + frames);
        at += frames;
    }
    if (at != size) return fail("extra bytes");
    return true;
}

}  // namespace ws

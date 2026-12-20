#include "sim/replay.hpp"

namespace ws {

Replay make_test_replay(uint32_t frame_count) {
    Replay r;
    r.frames.reserve(frame_count);
    for (uint32_t f = 0; f < frame_count; ++f) {
        uint16_t held = 0;
        const uint32_t phase = (f / 150) % 4;  // 2.5 s per phase
        if (phase == 0 || phase == 1) held |= kBtnRight;
        if (phase == 3) held |= kBtnLeft;
        if (f % 45 < 20) held |= kBtnJump;
        r.frames.push_back(Input{held});
    }
    return r;
}

uint64_t run_replay(const Replay& r) {
    World w;
    world_init(w);
    for (const Input& in : r.frames) world_step(w, in);
    return world_hash(w);
}

}  // namespace ws

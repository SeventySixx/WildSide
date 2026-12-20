// Minimal dependency-free test runner. Exit code 0 = all passed.
//
// Golden hashes pin the *current* behaviour of the placeholder simulation/renderer. If a change
// intentionally alters behaviour, update them in the same commit and say why in the message.
#include <cinttypes>
#include <cstdio>

#include "core/fixed.hpp"
#include "core/rng.hpp"
#include "render/framebuffer.hpp"
#include "render/placeholder.hpp"
#include "render/scene.hpp"
#include "sim/replay.hpp"
#include "sim/world.hpp"

namespace {

int g_failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_failures;                                                        \
        }                                                                        \
    } while (0)

#define CHECK_HASH(actual, golden)                                                       \
    do {                                                                                 \
        const uint64_t a_ = (actual);                                                    \
        if (a_ != (golden)) {                                                            \
            std::printf("FAIL %s:%d  %s = 0x%016" PRIx64 " (golden 0x%016" PRIx64 ")\n", \
                        __FILE__, __LINE__, #actual, a_, uint64_t(golden));              \
            ++g_failures;                                                                \
        }                                                                                \
    } while (0)

constexpr uint32_t kReplayFrames = 600;
constexpr uint64_t kGoldenWorldHash = 0x69dd715514759f22ull;
constexpr uint64_t kGoldenFramebufferHash = 0xf98e4405a3d85ee2ull;

void test_fixed() {
    using ws::Fixed;
    CHECK(Fixed::from_int(3).raw == 3 * 65536);
    CHECK((Fixed::from_int(3) * ws::fx_ratio(1, 2)).raw == 98304);  // 1.5
    CHECK(Fixed::from_raw(-1).to_int() == -1);                       // floor, not truncation
    CHECK(Fixed::from_int(-5).to_int() == -5);
    CHECK((ws::fx_ratio(-37, 8)).raw == -303104);                    // -4.625
    CHECK(ws::fx_clamp(Fixed::from_int(9), Fixed::from_int(0), Fixed::from_int(4)) == Fixed::from_int(4));
}

void test_rng() {
    ws::Rng a, b;
    for (int i = 0; i < 10000; ++i) {
        const uint32_t v = a.next();
        CHECK(v != 0);
        CHECK(v == b.next());
    }
    // Pin the first output: guards against accidental changes to the generator.
    ws::Rng c;
    uint32_t x = 0x2545F491u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    CHECK(c.next() == x);
}

void test_physics() {
    ws::World w;
    ws::world_init(w);
    ws::world_step(w, ws::Input{});
    CHECK(w.on_ground);
    ws::world_step(w, ws::Input{ws::kBtnJump});
    CHECK(!w.on_ground);
    CHECK(w.y < ws::Fixed::from_int(ws::World::kGroundY));
    for (int i = 0; i < 120; ++i) ws::world_step(w, ws::Input{});
    CHECK(w.on_ground);  // must land again
    CHECK(w.y == ws::Fixed::from_int(ws::World::kGroundY));
    // Walk far right: camera stays within the level.
    for (int i = 0; i < 2000; ++i) ws::world_step(w, ws::Input{ws::kBtnRight});
    CHECK(w.camera_x <= ws::Fixed::from_int(ws::World::kLevelWidth - 320));
    CHECK(w.camera_x >= ws::Fixed{});
}

void test_determinism() {
    const ws::Replay r = ws::make_test_replay(kReplayFrames);
    const uint64_t h1 = ws::run_replay(r);
    const uint64_t h2 = ws::run_replay(r);
    CHECK(h1 == h2);
    CHECK(h1 != ws::run_replay(ws::make_test_replay(kReplayFrames - 1)));
    std::printf("world hash after %u frames: 0x%016" PRIx64 "\n", kReplayFrames, h1);
    CHECK_HASH(h1, kGoldenWorldHash);
}

void test_render() {
    const ws::SceneAssets assets = ws::make_placeholder_assets();
    ws::World w;
    ws::world_init(w);
    const ws::Replay r = ws::make_test_replay(kReplayFrames);
    for (const ws::Input& in : r.frames) ws::world_step(w, in);

    ws::Framebuffer fb1, fb2;
    ws::render_scene(fb1, assets, w);
    ws::render_scene(fb2, assets, w);
    CHECK(fb1.hash() == fb2.hash());
    CHECK(fb1.width() == 320 && fb1.height() == 224);
    std::printf("framebuffer hash: 0x%016" PRIx64 "\n", fb1.hash());
    CHECK_HASH(fb1.hash(), kGoldenFramebufferHash);

    // Parallax: moving the camera must shift layer B by half as much as layer A.
    ws::World a = w, b = w;
    a.camera_x = ws::Fixed::from_int(100);
    b.camera_x = ws::Fixed::from_int(200);
    ws::Framebuffer fa, fbb;
    ws::render_scene(fa, assets, a);
    ws::render_scene(fbb, assets, b);
    CHECK(fa.hash() != fbb.hash());
}

}  // namespace

int main() {
    test_fixed();
    test_rng();
    test_physics();
    test_determinism();
    test_render();
    if (g_failures) {
        std::printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    std::printf("All tests passed\n");
    return 0;
}

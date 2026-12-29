#include "data/intro.hpp"

#include <cstddef>
#include <algorithm>
#include <cstring>

namespace ws {

namespace {

// Reads little-endian values; reading past the end clears `ok` and gives zeros.
struct Reader {
    const uint8_t* bytes;
    size_t size;
    size_t at = 0;
    bool ok = true;

    const uint8_t* take(size_t n) {
        if (!ok || size - at < n) {
            ok = false;
            return nullptr;
        }
        at += n;
        return bytes + at - n;
    }
    uint32_t number(int width) {
        const uint8_t* p = take(static_cast<size_t>(width));
        uint32_t v = 0;
        for (int i = 0; p != nullptr && i < width; ++i) v |= static_cast<uint32_t>(p[i]) << (8 * i);
        return v;
    }
    uint16_t u16() { return static_cast<uint16_t>(number(2)); }
    int16_t s16() { return static_cast<int16_t>(u16()); }
    int32_t s32() { return static_cast<int32_t>(number(4)); }
    LevelColour colour() {
        const uint8_t* p = take(3);
        return p != nullptr ? LevelColour{p[0], p[1], p[2]} : LevelColour{};
    }
};

}  // namespace

void replace_scenes(Intro& intro, const Intro& part, size_t first) {
    if (first + part.scenes.size() > intro.scenes.size() || intro.pictures.size() + part.pictures.size() > 0xFFFF) return;
    const uint16_t moved = static_cast<uint16_t>(intro.pictures.size());
    intro.pictures.insert(intro.pictures.end(), part.pictures.begin(), part.pictures.end());
    for (size_t i = 0; i < part.scenes.size(); ++i) {
        IntroScene scene = part.scenes[i];
        for (IntroElement& e : scene.elements) e.picture = static_cast<uint16_t>(e.picture + moved);
        intro.scenes[first + i] = std::move(scene);
    }
}

bool load_intro(const uint8_t* bytes, size_t size, Intro& out, std::string& error) {
    out = Intro{};
    const auto fail = [&](const char* why) {
        error = why;
        out = Intro{};
        return false;
    };
    Reader in{bytes, size};
    const uint8_t* magic = in.take(4);
    if (magic == nullptr || std::memcmp(magic, "WSIN", 4) != 0) return fail("not an intro file");
    if (in.u16() != 1) return fail("unknown version");

    out.pictures.resize(in.u16());
    for (Frame& f : out.pictures) {
        f.left = in.s16();
        f.top = in.s16();
        f.width = in.u16();
        f.height = in.u16();
        if (f.width > 320 || f.height > 224) return fail("bad picture");
        const size_t n = static_cast<size_t>(f.width) * static_cast<size_t>(f.height);
        const uint8_t* pixels = in.take(n);
        if (pixels == nullptr) return fail("truncated");
        f.pixels.assign(pixels, pixels + n);
        if (std::any_of(f.pixels.begin(), f.pixels.end(), [](uint8_t v) { return v >= 64; }))
            return fail("pixel out of range");
    }

    const uint16_t scenes = in.u16();
    if (!in.ok || scenes == 0 || scenes > 16) return fail("bad scene count");
    out.scenes.resize(scenes);
    for (IntroScene& s : out.scenes) {
        s.length = in.u16();
        s.fade_in = in.u16();
        s.fade_out = in.u16();
        s.out = in.colour();
        for (LevelColour& c : s.palette) c = in.colour();
        s.elements.resize(in.u16());
        for (IntroElement& e : s.elements) {
            e.picture = in.u16();
            e.first = in.u16();
            e.end = in.u16();
            e.x = in.s32();
            e.y = in.s32();
            e.vx = in.s32();
            e.vy = in.s32();
            e.gravity = in.s32();
            if (e.picture >= out.pictures.size()) return fail("bad element");
        }
        s.sounds.resize(in.u16());
        for (IntroSound& sound : s.sounds) {
            sound.frame = in.u16();
            sound.sequence = static_cast<uint8_t>(in.number(1));
        }
        if (!in.ok) return fail("truncated");
        if (s.length == 0) return fail("empty scene");
    }
    if (in.at != size) return fail("extra bytes");
    return true;
}

}  // namespace ws

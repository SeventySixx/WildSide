// Plays a level with scripted input and prints the player frame by frame, to compare with the original
// (tools/compare_play.py).
//   ws_trace <level.wsl> <settle frames> <script> [helmet]
// The script is "buttons count" parts joined by ';', buttons joined by '+': "right 60; right+jump 20; wait 10".
// A part "at x y" moves the player there first; "arrive x y" starts the level there; "alone" removes the enemies and holds the health; "safe" only holds it; "weak" leaves every enemy one hit.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "data/level.hpp"
#include "sim/level_sim.hpp"

namespace {

int buttons(const std::string& names) {
    std::istringstream parts(names);
    std::string name;
    int held = 0;
    while (std::getline(parts, name, '+')) {
        if (name == "up") held |= ws::kBtnUp;
        else if (name == "down") held |= ws::kBtnDown;
        else if (name == "left") held |= ws::kBtnLeft;
        else if (name == "right") held |= ws::kBtnRight;
        else if (name == "jump") held |= ws::kBtnJump;
        else if (name == "run") held |= ws::kBtnAction;
        else if (name == "special") held |= ws::kBtnSpecial;
    }
    return held;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: ws_trace <level.wsl> <settle frames> <script> [helmet]\n");
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    const std::vector<uint8_t> file{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    ws::Level level;
    std::string error;
    if (!ws::load_level(file.data(), file.size(), level, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    ws::World w;
    ws::level_world_init(w, level);
    bool safe = false;
    const auto step = [&](int held) {
        if (safe) w.health = 3;
        ws::Input input;
        input.held = static_cast<uint16_t>(held);
        ws::level_world_step(w, input, level);
    };
    // "+N": worn from the start of the level; "N": put on after the settling.
    const bool from_start = argc > 4 && argv[4][0] == '+';
    if (from_start) {
        w.helmet = static_cast<uint8_t>(std::atoi(argv[4] + 1));
        ws::level_world_init(w, level);  // a level starts with the helmet brought along
    }
    for (int i = std::atoi(argv[2]); i > 0; --i) step(0);
    if (argc > 4 && !from_start) w.helmet = static_cast<uint8_t>(std::atoi(argv[4]));
    std::istringstream parts(argv[3]);
    std::string part;
    int frame = 0;
    while (std::getline(parts, part, ';')) {
        std::istringstream words(part);
        std::string names;
        int count = 0;
        if (!(words >> names)) continue;
        if (names == "alone") {  // no enemies, and his health is held
            safe = true;
            w.enemies.clear();
            w.shots.clear();
            continue;
        }
        if (names == "safe") {  // his health is held, the enemies stay
            safe = true;
            continue;
        }
        if (names == "weak") {  // one blow left to every enemy that is there
            for (auto& e : w.enemies) {
                if (e.hits > 1) e.hits = 1;
                if (level.enemy_kinds[e.kind].style == ws::EnemyStyle::kFace)  // the last boss counts its blows
                    e.step = e.side = static_cast<uint8_t>(ws::kFaceBlows);
            }
            continue;
        }
        if (!(words >> count)) continue;
        if (names == "arrive") {  // "arrive x y": the level as entered through an exit block
            int y = 0;
            if (words >> y) {
                level.start_x = static_cast<decltype(level.start_x)>(count);
                level.start_y = static_cast<decltype(level.start_y)>(y);
                ws::level_world_init(w, level);
            }
            continue;
        }
        if (names == "at") {  // "at x y": puts him there, falling, with the original's y
            int y = 0;
            if (words >> y) {
                w.x = ws::Fixed::from_int(count);
                w.y = ws::Fixed::from_int(y + 1);
                w.vx = ws::Fixed{};
                // Put there while standing, the original spends a frame finding no floor before it falls.
                w.vy = ws::Fixed::from_raw(w.on_ground ? -level.physics.gravity : 0);
                w.on_ground = false;
                w.riding = 0;
                w.bounce = 0;  // a bounce still to be taken would put him back where it happened
            }
            continue;
        }
        for (int i = 0; i < count; ++i, ++frame) {
            const bool was_finished = w.finished;
            step(buttons(names));
            if (w.finished && !was_finished)  // left the level: where to (the point only for an exit block)
                std::fprintf(stderr, "finish %d %d %d %d\n", static_cast<int>(w.to_level), static_cast<int>(w.to_point),
                             static_cast<int>(w.to_x), static_cast<int>(w.to_y));
            if (argc > 5) {
                for (const auto& it : w.items)
                    std::fprintf(stderr, "f%d item %d at %d %d\n", frame, static_cast<int>(it.kind), it.x.to_int(),
                                 it.y.to_int() - 1);
                for (const auto& e : w.enemies) {
                    if (e.state == ws::Enemy::State::kAbsent || e.state == ws::Enemy::State::kGone ||
                        e.state == ws::Enemy::State::kAsleep)
                        continue;  // not there yet
                    std::fprintf(stderr, "f%d type %d at %d %d state %d hits %d step %d\n", frame, static_cast<int>(level.enemy_kinds[e.kind].kind),
                                 e.x.to_int(), e.y.to_int() - 1, static_cast<int>(e.state),
                                 static_cast<int>(e.hits), static_cast<int>(e.step));
                }
            }
            if (argc > 5)
                for (const auto& s : w.shots)
                    if (s.life != 0)
                        std::fprintf(stderr, "f%d flame %d at %d %d age %d\n", frame,
                                     static_cast<int>(level.enemy_kinds[s.kind].kind), s.x.to_int(), s.y.to_int(),
                                     static_cast<int>(s.age));
            if (argc > 5 && ws::goal_open(w, level))
                std::fprintf(stderr, "f%d flag shown\n", frame);
            if (argc > 5)
                std::fprintf(stderr, "f%d camera %d %d\n", frame, w.camera_x.to_int(), w.camera_y.to_int());
            if (argc > 5)
                for (const auto& s : w.shots)
                    std::fprintf(stderr, "f%d shot %d at %d %d age %d\n", frame, static_cast<int>(s.guide), s.x.to_int(),
                                 s.y.to_int(), static_cast<int>(s.age));
            // the original's y is the lowest pixel of the body
            std::printf("%d %d %d %.3f %.3f %d %d %d %u\n", frame, w.x.to_int(), w.y.to_int() - 1, w.vx.raw / 65536.0,
                        w.vy.raw / 65536.0, w.health, static_cast<int>(w.helmet), static_cast<int>(w.diamonds),
                        static_cast<unsigned>(w.score));
        }
    }
    return 0;
}

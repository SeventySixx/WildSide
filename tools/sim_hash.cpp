// Long scripted run of the simulation alone on every level given: prints a hash of the state and of its saved bytes.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "core/hash.hpp"
#include "sim/items.hpp"
#include "sim/level_sim.hpp"
#include "sim/snapshot.hpp"

using namespace ws;

int main(int argc, char** argv) {
    const uint16_t U = kBtnUp, D = kBtnDown, L = kBtnLeft, R = kBtnRight, J = kBtnJump, A = kBtnAction, S = kBtnSpecial;
    const struct { uint16_t held; int frames; } steps[] = {
        {R, 90}, {R | J, 25}, {R | A, 120}, {R | A | J, 30}, {S, 4}, {R, 40}, {R | S, 30}, {L, 50}, {L | J, 30},
        {D, 45}, {D | S, 10}, {U, 20}, {J, 15}, {R | A, 90}, {U | J, 40}, {S, 4}, {L | A, 60}, {R | J | A, 45}, {0, 20}};
    const bool together = argc > 1 && std::strcmp(argv[1], "--together") == 0;  // two at once
    for (int i = together ? 2 : 1; i < argc; ++i) {
        std::ifstream in(argv[i], std::ios::binary);
        const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
        Level original;
        std::string error;
        if (!load_level(bytes.data(), bytes.size(), original, error)) return 1;
        for (int helmet = 0; helmet <= 9; ++helmet) {
            Level level = original;
            World w;
            w.helmet = static_cast<uint8_t>(helmet);
            w.diamonds = 50;
            level_world_init(w, level);
            if (together) join_partner(w, level);
            uint64_t total = 1469598103934665603ull;
            const auto mix = [&](uint64_t v) { total = (total ^ v) * 1099511628211ull; };
            int deaths = 0, frame = 0;
            for (int round = 0; round < 4; ++round)
                for (const auto& step : steps)
                    for (int f = 0; f < step.frames; ++f, ++frame) {
                        // the second player does the same, turned the other way every other round
                        const uint16_t mirrored = static_cast<uint16_t>((step.held & ~(L | R)) | (step.held & L ? R : 0) | (step.held & R ? L : 0));
                        level_world_step(w, Input{step.held}, Input{round % 2 ? mirrored : step.held}, level);
                        if (frame % 200 == 0) {
                            mix(world_hash(w));
                            SaveGame save;
                            save.seat.state = take_snapshot(w, level);
                            for (uint8_t b : write_save(save)) mix(b);
                        }
                        if (w.gone || w.finished) {  // start the level over
                            if (w.gone) level_player_died(w), ++deaths;
                            if (w.game_over) w.game_over = false, w.lives = 3;
                            w.finished = false;
                            level = original;
                            level_world_init(w, level);
                        }
                    }
            mix(world_hash(w));
            std::printf("%s %d deaths=%d %016llx\n", argv[i], helmet, deaths, static_cast<unsigned long long>(total));
        }
    }
}

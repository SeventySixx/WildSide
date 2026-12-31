// Everything play changes, taken out as one value: for the rewind and for saved games. A snapshot goes back over the
// level it was taken on, loaded again from its file or still in memory.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "data/level.hpp"
#include "sim/world.hpp"

namespace ws {

// The parts of a Level that change while it is played.
struct LevelState {
    int start_x = 0, start_y = 0;  // a level reached through an exit starts elsewhere
    int32_t half_width = 0;        // of the player's body, which the helmet sets
    uint32_t platform_cursor = 0;
    int spike_px = 0, spike_py = 0;
    std::vector<uint16_t> map;
    std::vector<Shape> shapes;
    std::vector<Trigger> triggers;
    std::vector<Shard> shards;
    std::vector<Slide> slides;
    std::vector<Crumble> crumbling;
    std::vector<Bump> bumps;
    std::vector<Debris> debris;
    std::vector<BlockShow> shows;
    std::vector<Lid> lids;
    std::vector<Spiker> spikers;
    std::vector<Trap> traps;
    WeatherState weather;
    std::vector<Platform> platforms;
    std::vector<TimedBlocks> timed;
};

struct Snapshot {
    World world;
    LevelState level;
};

Snapshot take_snapshot(const World& world, const Level& level);
void restore_snapshot(const Snapshot& snapshot, World& world, Level& level);
// Whether it can have come from this level: sizes and every index in it are within the level's tables.
bool snapshot_fits(const Snapshot& snapshot, const Level& level);

// A saved game: what the player is told about it, and the states to go on from.
struct SavedSeat {
    uint8_t level_number = 0;
    Snapshot state;
};

struct SaveGame {
    // Local date and time of saving.
    uint16_t year = 0;
    uint8_t month = 0, day = 0, hour = 0, minute = 0;
    // A small picture of the moment, three bytes a pixel.
    uint16_t picture_width = 0, picture_height = 0;
    std::vector<uint8_t> picture;
    SavedSeat seat;
    // A game of two: who was playing and the one waiting.
    bool two_players = false;
    uint8_t player = 0;
    SavedSeat other;
};

std::vector<uint8_t> write_save(const SaveGame& save);
// False, with `out` unspecified, on anything but a whole file of this version with a good checksum.
bool read_save(const uint8_t* bytes, size_t size, SaveGame& out);

}  // namespace ws

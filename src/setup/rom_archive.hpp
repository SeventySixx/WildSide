// Gets the cartridge's bytes out of the file the player gave: the dump itself, or an archive holding it. No SDL.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ws {

inline constexpr std::size_t kRomBytes = 1024 * 1024;  // the size of the one dump this game is converted from

struct RomFile {
    std::vector<uint8_t> data;  // kRomBytes of them, or none
    std::string problem;        // why there is none, for the player
};

// zip, rar, 7z, tar (plain, gz, bz2, xz) or a single compressed file. Whether it is the right game is not judged here.
RomFile read_rom(const std::filesystem::path& path);

}  // namespace ws

// The title screen, in the engine's own format (title.wsi, docs/public/FORMAT.md): its pictures and their colours.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "data/sprites.hpp"

namespace ws {

// The pictures of a title file, in order. The logo flickers through four of them.
enum TitlePicture {
    kTitleBack = 0,
    kTitleLogo,  // and the next three
    kTitleName = kTitleLogo + 4,
    kTitleMark,
    kTitleMenu,
    kTitleCursor,
    kTitlePictures
};

struct Title {
    std::array<LevelColour, 64> palette{};
    // Each picture is drawn where its left and top say; colour 0 is transparent.
    std::vector<Frame> pictures;
};

// Parses a whole .wsi file. On failure returns false and describes the problem.
bool load_title(const uint8_t* bytes, size_t size, Title& out, std::string& error);

}  // namespace ws

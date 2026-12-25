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
    kTitleSparkle,  // and the next three
    kTitlePictures = kTitleSparkle + 4
};

struct Title {
    std::array<LevelColour, 64> palette{};
    // Each picture is drawn where its left and top say; colour 0 is transparent.
    std::vector<Frame> pictures;
};

// The pictures of pause.wsi (magic "WSPA").
enum PausePicture { kPauseRestart = 0, kPauseGiveUp, kPauseCursor, kPausePictures };

// Parses a file of this layout with the given four letters and picture count (the options screen's is another).
bool load_screen(const uint8_t* bytes, size_t size, const char* magic, int count, Title& out, std::string& error);

// Parses a whole title.wsi. On failure returns false and describes the problem.
bool load_title(const uint8_t* bytes, size_t size, Title& out, std::string& error);

}  // namespace ws

#include "platform/saves.hpp"

#include <SDL3/SDL.h>

#include <cstdio>

#include "render/menu.hpp"

namespace ws {

namespace {

std::string slot_path(const std::string& folder, int slot) {
    return folder + (slot == kAutoSlot ? std::string("auto") : "slot" + std::to_string(slot + 1)) + ".wssave";
}

}  // namespace

bool store_save(const std::string& folder, int slot, const SaveGame& save) {
    const std::vector<uint8_t> bytes = write_save(save);
    const std::string path = slot_path(folder, slot), fresh = path + ".new";
    if (!SDL_CreateDirectory(folder.c_str()) || !SDL_SaveFile(fresh.c_str(), bytes.data(), bytes.size()) ||
        !SDL_RenamePath(fresh.c_str(), path.c_str())) {
        std::fprintf(stderr, "Could not save the game: %s\n", SDL_GetError());
        return false;
    }
    return true;
}

bool fetch_save(const std::string& folder, int slot, SaveGame& save) {
    size_t size = 0;
    void* bytes = SDL_LoadFile(slot_path(folder, slot).c_str(), &size);
    if (bytes == nullptr) return false;
    const bool ok = read_save(static_cast<const uint8_t*>(bytes), size, save);
    SDL_free(bytes);
    return ok;
}

}  // namespace ws

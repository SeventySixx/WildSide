#include "platform/saves.hpp"

#include <cstddef>
#include <SDL3/SDL.h>

#include "platform/folders.hpp"

#include <cstdio>

#include "render/menu.hpp"

namespace ws {

namespace {

std::string slot_path(const std::string& folder, int slot) {
    return folder + (slot == kAutoSlot ? std::string("auto") : "slot" + std::to_string(slot + 1)) + ".wssave";
}

}  // namespace

std::string user_folder(const std::string& fallback) {
    std::string folder = launcher_folder();
    if (folder.empty()) {
        char* given = SDL_GetPrefPath("SeventySixx", "WildSide");
        if (given == nullptr) return fallback;
        folder = given;
        SDL_free(given);
    }
    const auto there = [](const std::string& path) { return SDL_GetPathInfo(path.c_str(), nullptr); };
    const std::string settings = "wildside.cfg";
    if (!there(folder + settings) && there(fallback + settings))
        SDL_CopyFile((fallback + settings).c_str(), (folder + settings).c_str());
    const std::string before = fallback + "saves/", after = folder + "saves/";
    if (!there(folder + "saves") && there(fallback + "saves") && SDL_CreateDirectory(after.c_str()))
        for (int slot = 0; slot < kSlots; ++slot) {
            const std::string old = slot_path(before, slot);
            if (there(old)) SDL_CopyFile(old.c_str(), slot_path(after, slot).c_str());
        }
    return folder;
}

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

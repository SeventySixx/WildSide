// Where the programs are and where the converted game goes. Shared by the game and the installer.
#pragma once

#include <SDL3/SDL.h>

#include <string>

namespace ws {

// The folder of the programs, with its separator.
inline std::string program_folder() {
    const char* base = SDL_GetBasePath();
    return base != nullptr ? base : "./";
}

// The path of a program that stands beside this one.
inline std::string program_path(const char* name) {
#ifdef _WIN32
    return program_folder() + name + ".exe";
#else
    return program_folder() + name;
#endif
}

// The folder RecompLauncher gives the game, with its separator; empty when it was not that which started the program.
// Under it everything the game writes goes there (see packaging/recomplauncher.json).
inline std::string launcher_folder() {
    const char* given = SDL_getenv("RECOMPLAUNCHER_DATA");
    if (given == nullptr || *given == '\0') return {};
    std::string folder = given;
    if (folder.back() != '/' && folder.back() != '\\') folder += '/';
    SDL_CreateDirectory(folder.c_str());
    return folder;
}

// The folder holding "data", the game converted from the player's ROM: the launcher's if there is one; else the
// programs' own, except in an AppImage, whose inside cannot be written (its AppRun says so), where it is the player's.
inline std::string install_folder() {
    if (std::string given = launcher_folder(); !given.empty()) return given;
    if (SDL_getenv("WILDSIDE_APPIMAGE") != nullptr) {
        if (char* own = SDL_GetPrefPath("SeventySixx", "WildSide")) {
            const std::string folder = own;
            SDL_free(own);
            return folder;
        }
    }
    return program_folder();
}

// Whether the converted game in `data` (with its separator) is as this build needs it: an older one, or one from before the
// files were numbered, has to be converted again. WS_DATA_VERSION is the converter's (see CMakeLists.txt).
inline bool data_current(const std::string& data) {
    size_t size = 0;
    void* bytes = SDL_LoadFile((data + "data.ver").c_str(), &size);
    if (bytes == nullptr) return false;
    const int version = SDL_atoi(static_cast<const char*>(bytes));  // SDL ends what it loads with a zero
    SDL_free(bytes);
    return version >= WS_DATA_VERSION;
}

// Starts a program beside this one. Outside Windows this one stays until the other ends: an AppImage is unmounted when
// its first program does.
inline bool start_program(const char* const* arguments) {
    SDL_Process* process = SDL_CreateProcess(arguments, false);
    if (process == nullptr) return false;
#ifndef _WIN32
    SDL_WaitProcess(process, true, nullptr);
#endif
    SDL_DestroyProcess(process);
    return true;
}

}  // namespace ws

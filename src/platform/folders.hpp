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

// The folder holding "data", the game converted from the player's ROM: the programs' own, except in an AppImage, whose
// inside cannot be written (its AppRun says so); then the player's folder.
inline std::string install_folder() {
    if (SDL_getenv("WILDSIDE_APPIMAGE") != nullptr) {
        if (char* own = SDL_GetPrefPath("SeventySixx", "WildSide")) {
            const std::string folder = own;
            SDL_free(own);
            return folder;
        }
    }
    return program_folder();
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

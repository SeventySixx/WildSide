cmake_minimum_required(VERSION 3.21)
# The version is shown in the F1 menu: check it and raise it before every release.
project(WildSide VERSION 0.8.4 LANGUAGES CXX)

# The version of the converted files, which the converter states: the programs ask for at least that.
file(STRINGS tools/convert_levels.py ws_data_line REGEX "^DATA_VERSION = [0-9]+")
string(REGEX REPLACE "[^0-9]" "" WS_DATA_VERSION "${ws_data_line}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS tools/convert_levels.py)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(WILDSIDE_BUILD_GAME "Build the SDL3 game executable" ON)
option(WILDSIDE_BUILD_TESTS "Build the regression tests" ON)

function(wildside_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()
endfunction()

# core: header-only, no dependencies (fixed-point, RNG, hashing).
add_library(ws_core INTERFACE)
target_include_directories(ws_core INTERFACE src)
target_compile_features(ws_core INTERFACE cxx_std_20)

# data: the engine's own file formats (parsing from memory, no file or device access).
add_library(ws_data STATIC src/data/level.cpp src/data/sprites.cpp src/data/cards.cpp src/data/tally.cpp src/data/title.cpp
                           src/data/intro.cpp src/data/demo.cpp)
target_link_libraries(ws_data PUBLIC ws_core)
wildside_warnings(ws_data)

# sim: deterministic simulation. Must never depend on render/platform/SDL.
add_library(ws_sim STATIC src/sim/world.cpp src/sim/replay.cpp src/sim/level_sim.cpp src/sim/enemies.cpp src/sim/powers.cpp src/sim/diamond_power.cpp src/sim/items.cpp src/sim/effects.cpp
                          src/sim/snapshot.cpp src/sim/weather.cpp)
target_link_libraries(ws_sim PUBLIC ws_core ws_data)
wildside_warnings(ws_sim)

# For the release: the compiler's runtime inside the programs, so that no DLL of the toolchain has to go with them.
option(WILDSIDE_STATIC_RUNTIME "Link the compiler's runtime into the programs" OFF)
if(WILDSIDE_STATIC_RUNTIME)
    if(WIN32)
        add_link_options(-static)
    else()  # the system's C library stays outside
        add_link_options(-static-libstdc++ -static-libgcc)
    endif()
endif()

if(WILDSIDE_BUILD_GAME)
    find_package(SDL3 3.4 REQUIRED CONFIG)
    include(cmake/archive.cmake)  # for the installer
endif()
# libs: the screen filters and the parts of the rewind (libs/*/README.md), built without our warnings.
add_subdirectory(libs/retrofx)
add_subdirectory(libs/rewindfx)

# render: software indexed-colour renderer. No SDL.
add_library(ws_render STATIC src/render/framebuffer.cpp src/render/placeholder.cpp src/render/text.cpp
                             src/render/scene.cpp src/render/level_view.cpp src/render/bubble.cpp src/render/select.cpp
                             src/render/card.cpp src/render/tally.cpp src/render/title.cpp
                             src/render/intro.cpp src/render/over.cpp src/render/options.cpp src/render/menu.cpp src/render/menu_font.cpp
                             src/render/help.cpp)
target_link_libraries(ws_render PUBLIC ws_core ws_sim retrofx_chain)
target_compile_definitions(ws_render PRIVATE WS_VERSION="${PROJECT_VERSION}")
wildside_warnings(ws_render)

# ymfm: third-party FM synthesis (third_party/ymfm), built without our warnings.
add_library(ymfm STATIC third_party/ymfm/ymfm_opn.cpp third_party/ymfm/ymfm_adpcm.cpp third_party/ymfm/ymfm_ssg.cpp)
target_include_directories(ymfm SYSTEM PUBLIC third_party/ymfm)

# audio: the sound chips and, later, the sound driver. No SDL; the simulation does not depend on it.
add_library(ws_audio STATIC src/audio/chips.cpp src/audio/bank.cpp src/audio/driver.cpp)
target_link_libraries(ws_audio PUBLIC ws_core ws_data PRIVATE ymfm)
wildside_warnings(ws_audio)

# plays a level from a script and prints the player, to compare with the original
add_executable(ws_trace apps/trace/main.cpp)
target_link_libraries(ws_trace PRIVATE ws_sim)
wildside_warnings(ws_trace)

add_executable(wildside_sound apps/sound/main.cpp)
target_link_libraries(wildside_sound PRIVATE ws_audio)
wildside_warnings(wildside_sound)

if(WILDSIDE_BUILD_GAME)
    add_library(ws_platform STATIC src/platform/sdl_app.cpp src/platform/sound.cpp src/platform/saves.cpp)
    target_link_libraries(ws_platform PUBLIC ws_core ws_sim ws_render ws_audio retrofx rewindfx SDL3::SDL3)
    wildside_warnings(ws_platform)

    add_executable(wildside apps/game/main.cpp)
    if(WILDSIDE_STATIC_RUNTIME)  # the release opens no console window beside the game
        set_target_properties(wildside PROPERTIES WIN32_EXECUTABLE TRUE)
    endif()
    if(WIN32)  # the icon of images/
        enable_language(RC)
        configure_file(apps/game/wildside.rc.in wildside.rc @ONLY)
        target_sources(wildside PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/wildside.rc)
    endif()
    target_link_libraries(wildside PRIVATE ws_platform)
    wildside_warnings(wildside)
    if(WIN32)
        add_custom_command(TARGET wildside POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:wildside>
                    $<TARGET_FILE_DIR:wildside>
            COMMAND_EXPAND_LISTS)
    else()  # SDL travels beside the programs, which look for it there
        set_target_properties(wildside PROPERTIES BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "$ORIGIN")
    endif()
    add_custom_command(TARGET wildside POST_BUILD  # the menu's logo, read from beside the program
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_CURRENT_SOURCE_DIR}/images/logo.png
                $<TARGET_FILE_DIR:wildside>)

    # The installer: reads the player's ROM, also from an archive, and has tools/convert_levels.py convert it.
    add_library(ws_setup STATIC src/setup/rom_archive.cpp)
    target_link_libraries(ws_setup PUBLIC ws_core ws_libarchive)
    wildside_warnings(ws_setup)
    add_executable(wildside-setup WIN32 apps/setup/main.cpp src/platform/setup_app.cpp)
    target_link_libraries(wildside-setup PRIVATE ws_setup ws_render SDL3::SDL3)
    target_compile_definitions(wildside-setup PRIVATE WS_VERSION="${PROJECT_VERSION}" WS_DATA_VERSION=${WS_DATA_VERSION})
    target_compile_definitions(ws_platform PRIVATE WS_DATA_VERSION=${WS_DATA_VERSION})
    if(NOT WIN32)
        set_target_properties(wildside-setup PROPERTIES BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "$ORIGIN")
    endif()
    if(WIN32)
        target_sources(wildside-setup PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/wildside.rc)
    endif()
    wildside_warnings(wildside-setup)
endif()

if(WILDSIDE_BUILD_TESTS)
    enable_testing()
    add_executable(ws_tests tests/test_main.cpp)
    target_link_libraries(ws_tests PRIVATE ws_core ws_data ws_sim ws_render ws_audio rewindfx)
    target_compile_definitions(ws_tests PRIVATE WS_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    wildside_warnings(ws_tests)
    add_test(NAME ws_tests COMMAND ws_tests)
endif()

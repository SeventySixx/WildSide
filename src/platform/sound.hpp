// The game's sound: the original's music and effects through the rewritten driver when sound.wsa is there, otherwise
// synthesised beeps. It follows the game from outside and changes nothing in it. Audio is optional: without a device
// the game stays silent.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <memory>
#include <string>

#include "data/level.hpp"
#include "sim/world.hpp"

namespace ws {

// What the screen shows, as far as the sound is concerned. kLeaving is a level fading out, kQuiet the screens without
// sound of their own (title, card, game over).
enum class SoundScene { kQuiet, kTitle, kOptions, kPlay, kPaused, kLeaving, kTally, kEnding, kGameOver };

class GameSound {
public:
    // Opens the audio device and reads `bank_path`; with an empty path nothing is ever heard.
    explicit GameSound(const std::string& bank_path);
    ~GameSound();
    GameSound(const GameSound&) = delete;
    GameSound& operator=(const GameSound&) = delete;
    // Must run before SDL_Quit: destroying the stream afterwards corrupts the heap.
    void close();

    // Once a simulation step: `level_number` names the level file being played, `stepped` says the world has just moved.
    void follow(SoundScene scene, int level_number, const Level& level, const World& world, bool stepped);
    void menu_move();  // the cursor of the title's menu
    void cue(uint8_t sequence);  // a sound a scene asks for
    void set_volume(int tenths);  // of the full volume
    // Once a displayed frame: keeps the device fed.
    void pump();

private:
    struct Original;
    void effects(const Level& level, const World& world);
    void play(uint8_t sequence);
    void beeps(uint32_t events);
    void beep(int from, int to, int ms);

    std::unique_ptr<Original> original_;  // the driver and its bank, if sound.wsa was read
    SDL_AudioStream* stream_ = nullptr;
    SoundScene scene_ = SoundScene::kQuiet;
    int music_level_ = -1;  // the level whose music is loaded, -1 = it has to start again
    bool changing_ = false;  // a helmet is being put on
    bool motor_ = false;     // a flying machine is being heard
    int diamonds_ = 0;
};

}  // namespace ws

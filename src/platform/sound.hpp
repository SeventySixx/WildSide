// The game's sound: the original's music and effects through the rewritten driver when sound.wsa is there, otherwise
// synthesised beeps. It follows the game from outside and changes nothing in it. Audio is optional: without a device
// the game stays silent.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "data/level.hpp"
#include "rewindfx/tape.hpp"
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
    void counting(bool on);      // the bonus is being counted
    void set_volume(int music, int effects, bool mute);  // in tenths of the full volume
    // Once a displayed frame: keeps the device fed.
    void pump();
    // In place of follow() on a step of rewinding: what was heard, backwards.
    void rewind_step();
    // The rewind is over. `restart`: the level's music begins again (it was rewound out of a death).
    void rewind_end(bool restart, const World& world);
    // The game has jumped somewhere else (a saved game): everything heard stops and the music starts anew.
    void jump();
    // Nothing heard so far can be rewound to.
    void forget() { tape_.clear(); }

private:
    struct Original;
    void effects(const Level& level, const World& world);
    // A sequence number, kCueWorld with it for the level's own; `second`: the second player's.
    void play(uint8_t cue, bool second = false);
    void beeps(uint32_t events);
    void beep(int from, int to, int ms);

    std::unique_ptr<Original> original_;  // the driver and its bank, if sound.wsa was read
    SDL_AudioStream* stream_ = nullptr;
    SoundScene scene_ = SoundScene::kQuiet;
    int music_level_ = -1;  // the level whose music is loaded, -1 = it has to start again
    bool changing_ = false, partner_changing_ = false;  // a helmet is changing, for each of those playing
    bool due_ = false, partner_due_ = false;  // its sound is still to come
    bool held_ = false;                       // the music waits for the new one to be on
    bool motor_ = false;     // a flying machine is being heard
    int diamonds_ = 0, partner_diamonds_ = 0;
    // Ten seconds at sixty frames a second, gone back at twice the speed: as the states (platform/sdl_app.cpp).
    rewindfx::Tape tape_{600, 2};
    std::vector<float> heard_;  // of play, not yet a whole frame of the tape
    bool rewinding_ = false;
};

}  // namespace ws

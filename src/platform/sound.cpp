#include "platform/sound.hpp"

#include <cstddef>
#include <algorithm>
#include <cstdio>
#include <vector>

#include "audio/driver.hpp"

namespace ws {
namespace {

// The original's sequence numbers (docs/public/RESEARCH.md, "Which sound is which").
constexpr uint8_t kSeqTitle = 0x03, kSeqOptions = 0x65, kSeqMenu = 0x2D, kSeqEnding = 0x05, kSeqPrize = 0x0D, kSeqBreak = 0x11, kSeqSlide = 0x12,
                  kSeqCrumble = 0x14, kSeqRise = 0x15, kSeqJump = 0x17, kSeqStrike = 0x23,
                  kSeqDiamond = 0x2D, kSeqDiamondMark = 0x28, kSeqBeam = 0x35, kSeqWave = 0x3B,
                  kSeqSweep = 0x3E, kSeqBounce = 0x56, kSeqHurt = 0x61, kSeqTally = 0x74,
                  kSeqExit = 0x76, kSeqGiveUp = 0x68, kSeqTrap = 0x1E, kSeqColumnHurt = 0x6C, kSeqBallHurt = 0x6B;
// Putting on each helmet (table 0x7ED8); the first is for losing the one worn (0x7E3E).
constexpr uint8_t kSeqHelmet[10] = {kSeqGiveUp, 0x30, 0x32, 0x2E, 0x31, 0x34, 0x1A, 0x2F, 0x1B, 0x33};
constexpr uint8_t kSeqMotor = 0x19, kSeqCount = 0x0C;
// World::loops: each goes on until what makes it has gone.
constexpr struct { uint8_t bit, sequence; } kSeqLoops[] = {{kLoopDriller, 0x0B}, {kLoopBiter, 0x1F}, {kLoopClock, 0x0E}};
constexpr int kBeepRate = 22050;
constexpr size_t kTapeFrame = Chips::kRate / kSimHz;  // samples

}  // namespace

struct GameSound::Original {
    SoundBank bank;
    SoundMix driver{bank};
};

GameSound::GameSound(const std::string& bank_path) {
    if (bank_path.empty()) return;
    size_t size = 0;
    void* bytes = SDL_LoadFile(bank_path.c_str(), &size);
    if (bytes != nullptr) {
        SoundBank bank;
        std::string error;
        if (load_sound_bank(static_cast<const uint8_t*>(bytes), size, bank, error)) {
            original_ = std::make_unique<Original>();
            original_->bank = std::move(bank);
        } else {
            std::fprintf(stderr, "Ignoring %s: %s\n", bank_path.c_str(), error.c_str());
        }
        SDL_free(bytes);
    }
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return;
    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_S16;
    spec.channels = original_ ? 2 : 1;
    spec.freq = original_ ? static_cast<int>(Chips::kRate) : kBeepRate;
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (stream_ != nullptr) SDL_ResumeAudioStreamDevice(stream_);
}

GameSound::~GameSound() { close(); }

void GameSound::close() {
    if (stream_ != nullptr) SDL_DestroyAudioStream(stream_);
    stream_ = nullptr;
}

void GameSound::play(uint8_t cue, bool second) {
    const SoundSource source = (cue & kCueWorld) != 0 ? SoundSource::kWorld : second ? SoundSource::kSecond : SoundSource::kPlayer;
    original_->driver.start(static_cast<uint8_t>(cue & ~kCueWorld), source);
}

void GameSound::menu_move() {
    if (original_) play(kSeqMenu);
}

void GameSound::cue(uint8_t sequence) {
    if (original_) play(sequence);
}

// Leaving a level pauses the music (0xB852); arriving in the same one lets it go on, any other start begins it anew.
void GameSound::follow(SoundScene scene, int level_number, const Level& level, const World& world, bool stepped) {
    if (!original_) {
        if (stepped) beeps(world.events);
        return;
    }
    SoundMix& driver = original_->driver;
    if (scene != scene_) {
        const SoundScene before = scene_;
        scene_ = scene;
        switch (scene) {
            case SoundScene::kPlay:
                if (music_level_ == level_number) {
                    if (before == SoundScene::kPaused && world.dead)
                        play(kSeqGiveUp);  // the music stays held
                    else
                        driver.resume();
                } else {
                    driver.stop_all();
                    if (level.music >= 0) play(static_cast<uint8_t>(level.music));
                    music_level_ = level_number;
                }
                if (before != SoundScene::kPaused)
                    changing_ = partner_changing_ = due_ = partner_due_ = held_ = false;
                motor_ = false;
                diamonds_ = world.diamonds;
                partner_diamonds_ = world.partner ? world.partner->diamonds : 0;
                break;
            case SoundScene::kPaused:
                driver.pause();
                break;
            case SoundScene::kLeaving:
                if (before == SoundScene::kPaused) music_level_ = -1;  // the round starts again, music and all
                if (before != SoundScene::kPlay) break;  // the bonus screen keeps its sound while it fades
                driver.pause();
                if (world.dead) {
                    music_level_ = -1;  // its sound was heard as the player fell
                } else if (world.to_point) {
                    play(kSeqExit);
                }
                break;
            case SoundScene::kGameOver:
                // No command silences the screen of the game over: after the last death the level's music plays on;
                // after "give up" it stays held, as the pause left it.
                music_level_ = -1;
                break;
            case SoundScene::kTally:
            case SoundScene::kEnding:
                driver.stop_all();
                play(scene == SoundScene::kTally ? kSeqTally : kSeqEnding);
                music_level_ = -1;
                break;
            case SoundScene::kTitle:
                driver.stop_all();
                play(kSeqTitle);
                music_level_ = -1;
                break;
            case SoundScene::kOptions:
                driver.stop_all();
                play(kSeqOptions);
                music_level_ = -1;
                break;
            case SoundScene::kQuiet:
                driver.stop_all();
                music_level_ = -1;
                break;
        }
    }
    if (stepped && scene == SoundScene::kPlay) effects(level, world);
}

void GameSound::effects(const Level& level, const World& world) {
    // A helmet changes in two halves: the old one comes off with the music going on, then the new one's sound plays
    // with the music held until it is on (0x7C40, 0x7CE4, 0x7E14). One that is only lost sounds once it is off.
    // With two playing together each has their own; the music waits while either is changing.
    const auto half = [&](const Player& p, bool& was, bool& due, bool second) {
        const bool changing = p.change_age < p.change_length;
        if (changing && !was) due = true;
        was = changing;
        if (due && p.change_age >= level.change[p.change_from % 10].size()) {
            due = false;
            if (p.helmet != 0 && !held_) {
                original_->driver.pause();
                held_ = true;
            }
            play(kSeqHelmet[p.helmet % 10], second);
        }
    };
    half(world, changing_, due_, false);
    if (world.partner)
        half(*world.partner, partner_changing_, partner_due_, true);
    else
        partner_changing_ = partner_due_ = false;
    if (held_ && !changing_ && !partner_changing_) {
        held_ = false;
        original_->driver.resume();
        if (level.music_tempo > 0) original_->driver.set_tempo(static_cast<uint8_t>(level.music_tempo));
    }
    for (const uint8_t sequence : world.cues) play(sequence);
    for (const uint8_t sequence : world.partner_cues) play(sequence, true);
    if (world.motor != motor_) {
        motor_ = world.motor;
        if (motor_)
            play(kCueWorld | kSeqMotor);
        else
            original_->driver.stop(kSeqMotor);
    }
    for (const auto& loop : kSeqLoops) {
        const bool wanted = (world.loops & loop.bit) != 0, heard = original_->driver.playing(loop.sequence);
        if (wanted && !heard) play(kCueWorld | loop.sequence);
        if (!wanted && heard) original_->driver.stop(loop.sequence);
    }
    const uint32_t e = world.events;
    // what the second felt and the first did not is the second's alone
    const uint32_t theirs_alone = world.partner ? world.felt[1] & ~world.felt[0] : 0;
    const auto on = [&](uint32_t bit, uint8_t sequence) {
        if ((e & bit) != 0) play(sequence, (theirs_alone & bit) != 0);
    };
    on(kEventJump, kSeqJump);
    on(kEventItem, kSeqDiamond);
    if ((e & kEventTrapStop) != 0) original_->driver.stop(kSeqTrap);
    on(kEventTrapStart, kCueWorld | kSeqTrap);
    if (!world.dead) {
        // the traps have hurt sounds of their own (0xB73C)
        if ((e & kEventTrapColumn) != 0) on(kEventTrapColumn, kSeqColumnHurt);
        else if ((e & kEventTrapBall) != 0) on(kEventTrapBall, kSeqBallHurt);
        else on(kEventHurt, kSeqHurt);  // the blow that kills has the death's sound
    }
    on(kEventBlock, kSeqBreak);
    on(kEventPrize, kSeqPrize);
    on(kEventSlide, kSeqSlide);
    on(kEventRise, kSeqRise);
    on(kEventCrumble, kSeqCrumble);
    on(kEventBounce, kSeqBounce);
    on(kEventBeam, kSeqBeam);
    on(kEventWave, kSeqWave);
    // each one's power, by the helmet they wear
    const auto power = [&](const Player& p, bool second) {
        if (p.helmet == 3) play(kSeqStrike, second);
        if (p.helmet == 5) play(kSeqSweep, second);  // helmet 8's is the bolt's own, a cue for as long as it flies
    };
    if (!world.partner) {
        if ((e & kEventPower) != 0) power(world, false);
    } else {
        if ((world.felt[0] & kEventPower) != 0) power(world, false);
        if ((world.felt[1] & kEventPower) != 0) power(*world.partner, true);
    }
    // the 20th and the 50th diamond have a sound (0x109F2), on either player's counter
    const int theirs = world.partner ? world.partner->diamonds : 0;
    for (const int mark : {20, 50}) {
            if (diamonds_ < mark && world.diamonds >= mark) play(kSeqDiamondMark);
            if (partner_diamonds_ < mark && theirs >= mark) play(kSeqDiamondMark, true);
        }
    diamonds_ = world.diamonds;
    partner_diamonds_ = theirs;
}

void GameSound::counting(bool on) {
    if (!original_) return;
    const bool heard = original_->driver.playing(kSeqCount);
    if (on && !heard) play(kSeqCount);
    if (!on && heard) original_->driver.stop(kSeqCount);
}

void GameSound::set_volume(int music, int effects, bool mute) {
    if (original_) original_->driver.set_volumes(music, effects);
    // the beeps are all effects
    const int whole = mute ? 0 : original_ ? 10 : effects;
    if (stream_ != nullptr) SDL_SetAudioStreamGain(stream_, static_cast<float>(whole) / 10.0F);
}

void GameSound::pump() {
    if (stream_ == nullptr || !original_ || rewinding_) return;
    // about a twentieth of a second ahead of the device
    constexpr int kAhead = static_cast<int>(Chips::kRate / 20), kFrameBytes = 2 * sizeof(int16_t);
    const int want = kAhead - SDL_GetAudioStreamQueued(stream_) / kFrameBytes;
    if (want <= 0) return;
    std::vector<int16_t> samples(static_cast<size_t>(want) * 2);
    original_->driver.render(samples.data(), static_cast<size_t>(want));
    SDL_PutAudioStreamData(stream_, samples.data(), want * kFrameBytes);
    if (scene_ != SoundScene::kPlay) return;
    for (size_t i = 0; i < static_cast<size_t>(want); ++i)
        heard_.push_back(static_cast<float>(samples[2 * i] + samples[2 * i + 1]) / 65536.0F);
    size_t used = 0;
    for (; heard_.size() - used >= kTapeFrame; used += kTapeFrame) tape_.record({heard_.data() + used, kTapeFrame});
    heard_.erase(heard_.begin(), heard_.begin() + static_cast<std::ptrdiff_t>(used));
}

void GameSound::rewind_step() {
    if (stream_ == nullptr || !original_) return;
    if (!rewinding_) {
        rewinding_ = true;
        SDL_ClearAudioStream(stream_);  // what was still to be heard of the game
        heard_.clear();
    }
    const std::span<const float> back = tape_.rewind();
    if (back.empty() || SDL_GetAudioStreamQueued(stream_) > static_cast<int>(Chips::kRate / 2)) return;
    std::vector<int16_t> samples(back.size() * 2);
    for (size_t i = 0; i < back.size(); ++i)
        samples[2 * i] = samples[2 * i + 1] = static_cast<int16_t>(std::clamp(back[i], -1.0F, 1.0F) * 32767.0F);
    SDL_PutAudioStreamData(stream_, samples.data(), static_cast<int>(samples.size() * sizeof(int16_t)));
}

void GameSound::rewind_end(bool restart, const World& world) {
    diamonds_ = world.diamonds;
    partner_diamonds_ = world.partner ? world.partner->diamonds : 0;
    if (!rewinding_) return;
    rewinding_ = false;
    SDL_ClearAudioStream(stream_);
    original_->driver.stop(kSeqTrap);
    if (restart) {
        music_level_ = -1;
        scene_ = SoundScene::kQuiet;  // the next follow() starts the music
    }
}

void GameSound::jump() {
    tape_.clear();
    heard_.clear();
    music_level_ = -1;
    scene_ = SoundScene::kQuiet;
    if (original_) original_->driver.stop_all();
    if (stream_ != nullptr) SDL_ClearAudioStream(stream_);
}

// A tone sliding from `from` to `to` Hz over `ms` milliseconds.
void GameSound::beep(int from, int to, int ms) {
    if (stream_ == nullptr || SDL_GetAudioStreamQueued(stream_) > kBeepRate / 2) return;  // never pile up
    const int n = kBeepRate * ms / 1000;
    std::vector<int16_t> samples(static_cast<size_t>(n));
    int phase = 0;
    for (int i = 0; i < n; ++i) {
        const int hz = from + (to - from) * i / n;
        phase = (phase + hz) % kBeepRate;
        const int level = 2500 * (n - i) / n;  // fades out
        samples[static_cast<size_t>(i)] = static_cast<int16_t>(phase < kBeepRate / 2 ? level : -level);
    }
    SDL_PutAudioStreamData(stream_, samples.data(), n * static_cast<int>(sizeof(int16_t)));
}

// Without the original's sound: a short tone for each kind of event.
void GameSound::beeps(uint32_t events) {
    if (events & kEventJump) beep(300, 600, 90);
    if (events & (kEventBlock | kEventPrize | kEventSlide | kEventRise | kEventCrumble | kEventBounce)) beep(200, 120, 80);
    if (events & (kEventItem | kEventBonus)) beep(700, 1400, 150);
    if (events & (kEventPower | kEventBeam | kEventWave)) beep(500, 250, 120);
    if (events & kEventHurt) beep(400, 80, 250);
}

}  // namespace ws

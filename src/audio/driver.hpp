// The sound driver, rewritten from the program the original loads into its second processor (docs/public/RESEARCH.md,
// "The sound driver"): it plays the sequences of a SoundBank on the two chips. Integers only, no clock of its own:
// time passes only as samples are asked for.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "audio/bank.hpp"
#include "audio/chips.hpp"

namespace ws {

class SoundDriver {
public:
    explicit SoundDriver(const SoundBank& bank);

    void start(uint8_t sequence);  // adds its channels to what is playing
    void stop(uint8_t sequence);   // notes already sounding run out
    void stop_all();
    // What is playing now is held (notes sounding run out); sequences started afterwards play. resume() lets all go on.
    void pause();
    void resume();
    void set_tempo(uint8_t beats);  // beats a minute, for everything that plays
    bool playing(uint8_t sequence) const;
    // The pace as it stands, in ticks a picture frame (8.8): a sequence can change it.
    uint16_t pace() const { return tempo_; }
    void set_pace(uint16_t ticks) { tempo_ = ticks; }
    // Fills `frames` pairs of stereo samples at Chips::kRate, advancing the music.
    void render(int16_t* out, size_t frames);

    Chips& chips() { return chips_; }
    // Everything it plays is heard on both sides alike, whatever side its instrument asks for.
    void centre() { centred_ = true; }

private:
    static constexpr size_t kChannels = 16;
    static constexpr size_t kPatchSize = 39;

    // One line of a sequence.
    struct Channel {
        bool active = false, paused = false, muted = false, env_each_note = false, steal_own = false;
        uint8_t sequence = 0, index = 0, patch_number = 0, envelope = 0, priority = 0;
        uint32_t at = 0;                  // next byte in the sequence bank
        uint16_t wait = 0;                // ticks to go before the next event
        uint16_t delay = 0, length = 0;   // of the next events and notes; length 0 = until a note off
        struct Loop {
            uint8_t count = 0;
            uint32_t at = 0;
        };
        std::array<Loop, 3> loops{};
        std::array<uint8_t, kPatchSize> patch{};
    };
    // A voice of a chip. FM: 0..4 are channels 1, 2, 4, 5 and 6, 5 is channel 3; then three squares and the noise.
    struct Voice {
        bool free = true, releasing = false, timed = false, sample = false;
        uint8_t priority = 0, note = 80, channel = 0, age = 0;
        uint16_t length = 0;
    };
    // The envelope of a square or the noise, stepped once a picture frame.
    struct Square {
        bool on = false, off = false, stop = false, dirty = false;
        uint8_t state = 0, level = 0xFF, attack = 0, decay = 0, release = 0, sustain = 0, peak = 0, low = 0, high = 0;
    };
    // A pitch envelope running on a channel.
    struct Sweep {
        bool used = false;
        uint8_t channel = 0, left = 0;
        uint16_t step = 0;
        uint32_t at = 0;
    };

    void picture_frame();
    void tick();
    void advance(size_t c);
    void command(size_t c, uint8_t code);
    void note_on(size_t c, uint8_t note);
    void fm_note(size_t c, uint8_t note);
    void square_note(size_t c, uint8_t note, bool noise);
    void sample_note(size_t c, uint8_t note);
    void set_patch(Channel& ch, uint8_t number);
    void take(Voice& v, size_t c, uint8_t note);
    int pick(size_t first, size_t count, const Channel& ch, size_t c) const;
    void release(size_t voice);
    void trigger_sweep(size_t c, uint8_t number);
    void apply_bends();
    uint16_t fm_frequency(size_t c, uint8_t note) const;
    uint16_t square_period(size_t c, uint8_t note) const;
    void key(size_t voice, uint8_t operators);
    void stop_sample();
    uint8_t byte(const std::vector<uint8_t>& from, uint32_t at) const { return at < from.size() ? from[at] : 0; }
    uint16_t word(const std::vector<uint8_t>& from, uint32_t at) const {
        return static_cast<uint16_t>(byte(from, at) | byte(from, at + 1) << 8);
    }

    const SoundBank& bank_;
    Chips chips_;
    bool centred_ = false;
    std::array<Channel, kChannels> channels_{};
    std::array<Voice, 10> voices_{};
    std::array<Square, 4> squares_{};
    std::array<Sweep, 4> sweeps_{};
    std::array<uint16_t, kChannels> bend_{}, sweep_bend_{};  // semitones, 8.8, two's complement
    bool bends_dirty_ = false;
    uint16_t tempo_ = 0, clock_ = 0;  // ticks per picture frame and their sum, 8.8
    uint32_t frame_left_ = 0;         // time to the next picture frame, in 1/1008 of a sample

    struct Sample {
        bool on = false, loop = false;
        uint32_t at = 0, end = 0, loop_length = 0;
        uint8_t period = 1, wait = 0;  // output samples per byte
    } dac_;
};

// Who a sound is of: kSecond is the second of two playing together.
enum class SoundSource { kPlayer, kSecond, kWorld };

// Music, the sounds of each who plays and the sounds of the level, each on a pair of chips of its own, with a volume for
// the music and one for the effects. Not as on the console, where all share one pair and take voices and the sample
// channel from each other: here the tune is never cut, nor a player's sound by a creature's. The tempo stays one for
// all, as there: whichever sequence sets it, music or effect, sets it for everything.
class SoundMix {
public:
    explicit SoundMix(const SoundBank& bank);

    // The tunes: the first eleven sequences (the levels', the title's, the ending's), the options' and the bonus count's.
    static constexpr bool is_music(uint8_t sequence) { return sequence <= 0x0A || sequence == 0x65 || sequence == 0x74; }

    void set_volumes(int music, int effects);  // in tenths
    // `source` says whose sound it is; the level's are those of creatures, traps and weather. A tune is a tune anyway.
    void start(uint8_t sequence, SoundSource source = SoundSource::kPlayer) {
        (is_music(sequence) ? music_ : source == SoundSource::kWorld ? world_ : source == SoundSource::kSecond ? second_ : player_)
            .start(sequence);
    }
    void stop(uint8_t sequence);  // wherever it plays
    bool playing(uint8_t sequence) const {
        return music_.playing(sequence) || player_.playing(sequence) || second_.playing(sequence) ||
               world_.playing(sequence);
    }
    void stop_all();
    void pause();
    void resume();
    void set_tempo(uint8_t beats);
    void render(int16_t* out, size_t frames);

private:
    std::array<SoundDriver*, 4> all() { return {&music_, &player_, &second_, &world_}; }

    SoundDriver music_, player_, second_, world_;
    uint16_t pace_;  // the tempo of all four
    int music_volume_ = 10, effects_volume_ = 10;
    std::array<int, 2> idle_{};  // what a silent pair of chips puts out, per side: counted once, not twice
};

}  // namespace ws

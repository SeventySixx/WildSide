#include "audio/driver.hpp"

#include <cstddef>
#include <algorithm>

namespace ws {
namespace {

// Voice numbers (see SoundDriver::Voice).
constexpr size_t kFmVoices = 6, kSampleVoice = 4, kSpecialVoice = 5, kSquares = 6, kNoiseVoice = 9;
// What register 0x28 and the channel registers call the FM voices.
constexpr uint8_t kFmChannel[kFmVoices] = {0, 1, 4, 5, 6, 2};
// A picture frame of an NTSC console lasts 896040 / 1008 samples.
constexpr uint32_t kFrameTime = 896040, kSampleTime = 1008;
constexpr uint8_t kDefaultTempo = 120;

// Several pairs of chips together can go past what a sample holds: above the knee the mix is eased towards the top instead
// of being cut off. A tune alone stays below it.
constexpr int kKnee = 24576, kRoom = 32767 - kKnee;
constexpr int limited(int level) {
    const int size = level < 0 ? -level : level;
    if (size <= kKnee) return level;
    const int eased = kKnee + kRoom * (size - kKnee) / (size - kKnee + kRoom);
    return level < 0 ? -eased : eased;
}

constexpr int fm_port(uint8_t channel) { return channel >= 4 ? 1 : 0; }
constexpr uint8_t fm_index(uint8_t channel) { return channel >= 4 ? static_cast<uint8_t>(channel - 4) : channel; }
// 0x0A81: ticks per picture frame in 1/256, 24 ticks to a beat.
constexpr uint16_t tempo_step(uint8_t beats) { return static_cast<uint16_t>(beats * 436 >> 8); }

}  // namespace

SoundDriver::SoundDriver(const SoundBank& bank) : bank_(bank), tempo_(tempo_step(kDefaultTempo)) {
    for (Channel& ch : channels_) ch.patch.fill(0xFF);
    chips_.write_fm(0, 0x27, 0);
}

void SoundDriver::start(uint8_t sequence) {
    if (2u * sequence + 2 > bank_.sequences.size()) return;
    const uint32_t header = word(bank_.sequences, 2u * sequence);
    const uint8_t count = byte(bank_.sequences, header);
    uint8_t index = 0;
    for (size_t c = 0; c < kChannels && index < count; ++c) {
        if (channels_[c].active) continue;
        Channel ch;
        ch.active = true;
        ch.sequence = sequence;
        ch.index = index;
        ch.at = word(bank_.sequences, header + 1 + 2u * index);
        ch.patch.fill(0xFF);
        channels_[c] = ch;
        ++index;
    }
}

void SoundDriver::stop(uint8_t sequence) {
    for (Channel& ch : channels_)
        if (ch.active && ch.sequence == sequence) {
            ch.active = false;
            ch.length = 0;
        }
}

void SoundDriver::stop_all() {
    for (Channel& ch : channels_) ch.active = false;
    for (size_t v = 0; v < voices_.size(); ++v) release(v);
    for (Square& s : squares_) s.stop = true;
    stop_sample();
}

void SoundDriver::pause() {
    for (Channel& ch : channels_) ch.paused = ch.active;
}

void SoundDriver::resume() {
    for (Channel& ch : channels_) ch.paused = false;
}

void SoundDriver::set_tempo(uint8_t beats) { tempo_ = tempo_step(beats); }

bool SoundDriver::playing(uint8_t sequence) const {
    return std::any_of(channels_.begin(), channels_.end(),
                       [&](const Channel& ch) { return ch.active && ch.sequence == sequence; });
}

void SoundDriver::render(int16_t* out, size_t frames) {
    for (size_t i = 0; i < frames; ++i) {
        if (frame_left_ < kSampleTime) {
            frame_left_ += kFrameTime;
            picture_frame();
        }
        frame_left_ -= kSampleTime;
        if (dac_.on && dac_.wait-- == 0) {
            dac_.wait = static_cast<uint8_t>(dac_.period - 1);
            if (dac_.at >= dac_.end && dac_.loop && dac_.loop_length > 0) dac_.at = dac_.end - dac_.loop_length;
            if (dac_.at >= dac_.end) {
                stop_sample();
            } else {
                chips_.write_fm(0, 0x2A, byte(bank_.samples, dac_.at++));
            }
        }
        chips_.render(out + 2 * i, 1);
    }
}

// The squares' envelopes (0x005D), then as many ticks as the tempo has let pass.
void SoundDriver::picture_frame() {
    for (size_t n = 0; n < squares_.size(); ++n) {
        Square& s = squares_[n];
        const uint8_t select = static_cast<uint8_t>(0x80 + 0x20 * n);
        if (s.stop) {
            s.level = 0xFF;
            s.state = 0;
            s.dirty = true;
        }
        if (s.off && s.state != 0) {
            s.state = 4;
            s.dirty = true;
        }
        if (s.on) {
            s.level = 0xFF;
            chips_.write_psg(static_cast<uint8_t>(s.low | select));
            if (n != 3) chips_.write_psg(s.high);
            s.state = 1;
            s.dirty = true;
        }
        s.on = s.off = s.stop = false;
        if (s.state == 1) {  // attack: towards the peak, 0 being loudest
            s.dirty = true;
            if (s.level - s.attack > s.peak) {
                s.level = static_cast<uint8_t>(s.level - s.attack);
            } else {
                s.level = s.peak;
                s.state = 2;
            }
        } else if (s.state == 2) {  // decay: towards the sustain level
            s.dirty = true;
            const int next = s.level < s.sustain ? std::min<int>(s.level + s.decay, s.sustain)
                                                 : std::max<int>(s.level - s.decay, s.sustain);
            s.level = static_cast<uint8_t>(next);
            if (next == s.sustain) s.state = 3;
        } else if (s.state == 4) {  // release
            s.dirty = true;
            if (s.level + s.release > 0xFF) {
                s.level = 0xFF;
                s.state = 0;
            } else {
                s.level = static_cast<uint8_t>(s.level + s.release);
            }
        }
        if (s.dirty) chips_.write_psg(static_cast<uint8_t>(0x90 | select | s.level >> 4));
        s.dirty = false;
    }
    clock_ = static_cast<uint16_t>(clock_ + tempo_);
    for (; clock_ >= 256; clock_ = static_cast<uint16_t>(clock_ - 256)) tick();
    apply_bends();
}

// Pitch envelopes (0x0B44), the lengths of the notes (0x06C9), then the sequences (0x0421).
void SoundDriver::tick() {
    for (Sweep& w : sweeps_) {
        if (!w.used) continue;
        if (w.left == 0) {
            const uint8_t count = byte(bank_.envelopes, w.at);
            if (count == 0) {
                sweep_bend_[w.channel] = 0;
                w.used = false;
                bends_dirty_ = true;
                continue;
            }
            w.step = word(bank_.envelopes, w.at + 1);
            w.at += 3;
            w.left = count;
        }
        --w.left;
        sweep_bend_[w.channel] = static_cast<uint16_t>(sweep_bend_[w.channel] + w.step);
        bends_dirty_ = true;
    }
    for (size_t i = 0; i < voices_.size(); ++i) {
        Voice& v = voices_[i];
        if (v.releasing) {
            if (--v.age == 0) v.releasing = false;
        } else if (v.timed && --v.length == 0) {
            v.timed = false;
            if (!v.sample) release(i);
        }
    }
    for (size_t c = 0; c < kChannels; ++c) advance(c);
}

void SoundDriver::advance(size_t c) {
    Channel& ch = channels_[c];
    if (!ch.active || ch.paused) return;
    if (ch.wait > 0 && --ch.wait > 0) return;
    // A run of bytes without a pause is bounded, so that broken data cannot hang the program.
    for (int guard = 0; guard < 4096 && ch.active; ++guard) {
        uint8_t code = byte(bank_.sequences, ch.at++);
        if ((code & 0x80) != 0) {  // 0xC0..0xFF: the pause after events; 0x80..0xBF: the length of notes; six bits a byte
            const uint8_t kind = code & 0xC0;
            uint32_t value = code & 0x3Fu;
            while ((byte(bank_.sequences, ch.at) & 0xC0) == kind)
                value = (value << 6 | (byte(bank_.sequences, ch.at++) & 0x3Fu)) & 0xFFFFu;
            (kind == 0xC0 ? ch.delay : ch.length) = static_cast<uint16_t>(value);
            continue;
        }
        if (code < 0x60) {
            if (!ch.muted) note_on(c, code);
        } else {
            command(c, code);
            if (code == 0x64 || code == 0x65 || code > 0x6E) continue;  // these take no pause
        }
        if (ch.delay != 0) {
            ch.wait = ch.delay;
            return;
        }
    }
}

void SoundDriver::command(size_t c, uint8_t code) {
    Channel& ch = channels_[c];
    const auto next = [&] { return byte(bank_.sequences, ch.at++); };
    switch (code) {
        case 0x60:  // end
            ch.active = false;
            ch.length = 0;
            break;
        case 0x61: set_patch(ch, next()); break;
        case 0x62:  // pitch envelope, at once or with every note
            ch.envelope = next();
            if (!ch.env_each_note) trigger_sweep(c, ch.envelope);
            break;
        case 0x64: {  // loop start
            const uint8_t count = next();
            for (Channel::Loop& l : ch.loops)
                if (l.count == 0) {
                    l = {count, ch.at};
                    break;
                }
            break;
        }
        case 0x65:  // loop end; a count of 127 repeats for ever
            for (size_t i = ch.loops.size(); i-- > 0;) {
                Channel::Loop& l = ch.loops[i];
                if (l.count == 0) continue;
                if (l.count == 0x7F || --l.count != 0) ch.at = l.at;
                break;
            }
            break;
        case 0x66: ch.env_each_note = next() != 0; break;
        case 0x67: ch.steal_own = next() == 0; break;
        case 0x68: tempo_ = tempo_step(static_cast<uint8_t>(next() + 40)); break;
        case 0x69: {  // mute or unmute channel n of this sequence
            const uint8_t what = next();
            for (Channel& other : channels_)
                if (other.active && other.sequence == ch.sequence && other.index == (what & 15))
                    other.muted = (what & 16) == 0;
            break;
        }
        case 0x6A: ch.priority = next(); break;
        case 0x6B: start(next()); break;
        case 0x6C: {  // pitch bend
            const uint8_t low = next();
            bend_[c] = static_cast<uint16_t>(low | next() << 8);
            bends_dirty_ = true;
            break;
        }
        case 0x6D: break;  // marks the channel; nothing that is played reads it
        case 0x6E: {       // the rate of a sample instrument
            const uint8_t rate = next();
            if (ch.patch[0] == 1) ch.patch[1] = rate;
            break;
        }
        default: break;
    }
}

void SoundDriver::set_patch(Channel& ch, uint8_t number) {
    ch.patch_number = number;
    const uint32_t at = word(bank_.patches, 2u * number);
    for (size_t i = 0; i < kPatchSize; ++i) ch.patch[i] = byte(bank_.patches, at + static_cast<uint32_t>(i));
}

void SoundDriver::note_on(size_t c, uint8_t note) {
    switch (channels_[c].patch[0]) {
        case 0: fm_note(c, note); break;
        case 1: sample_note(c, note); break;
        case 2: square_note(c, note, false); break;
        case 3: square_note(c, note, true); break;
        default: break;
    }
}

// The voice for a new note among `count` from `first` (0x15D9): the channel's own released one, else the free one
// released longest ago, else the busy one of least priority if that is not above the channel's; -1 = none.
int SoundDriver::pick(size_t first, size_t count, const Channel& ch, size_t c) const {
    int oldest = -1, weakest = -1;
    for (size_t i = first; i < first + count; ++i) {
        const Voice& v = voices_[i];
        if (v.sample) continue;
        if (v.free) {
            if (v.channel == c && !ch.steal_own) return static_cast<int>(i);
            if (oldest < 0 || v.age < voices_[static_cast<size_t>(oldest)].age) oldest = static_cast<int>(i);
        } else if (weakest < 0 || v.priority < voices_[static_cast<size_t>(weakest)].priority) {
            weakest = static_cast<int>(i);
        }
    }
    if (oldest >= 0) return oldest;
    if (weakest >= 0 && voices_[static_cast<size_t>(weakest)].priority <= ch.priority) return weakest;
    return -1;
}

// 0x1452
void SoundDriver::take(Voice& v, size_t c, uint8_t note) {
    const Channel& ch = channels_[c];
    v = Voice{};
    v.free = false;
    v.priority = ch.priority;
    v.note = note;
    v.channel = static_cast<uint8_t>(c);
    v.age = 0xFE;
    v.length = ch.length;
    v.timed = ch.length != 0;
    if (ch.env_each_note) trigger_sweep(c, ch.envelope);
}

void SoundDriver::key(size_t voice, uint8_t operators) {
    chips_.write_fm(0, 0x28, static_cast<uint8_t>(operators << 4 | kFmChannel[voice]));
}

void SoundDriver::release(size_t i) {
    Voice& v = voices_[i];
    if (v.free) return;
    if (v.sample) {
        stop_sample();
        return;
    }
    v.free = v.releasing = true;
    v.timed = false;
    if (i < kFmVoices) key(i, 0);
    else squares_[i - kSquares].off = true;
}

// 0x1029: the instrument's registers, the pitch and the key.
void SoundDriver::fm_note(size_t c, uint8_t note) {
    const Channel& ch = channels_[c];
    const auto& p = ch.patch;
    const bool special = (p[2] & 0x40) != 0;  // channel 3 with a pitch for each operator
    int i = -1;
    if (special) {
        const Voice& v = voices_[kSpecialVoice];
        if (v.free || v.priority <= ch.priority) i = static_cast<int>(kSpecialVoice);
    } else {
        i = pick(0, kFmVoices, ch, c);
    }
    if (i < 0) return;
    const size_t voice = static_cast<size_t>(i);
    if (!voices_[voice].free) key(voice, 0);
    take(voices_[voice], c, note);

    const uint8_t channel = kFmChannel[voice];
    const int port = fm_port(channel);
    const uint8_t n = fm_index(channel);
    if (channel == 2) chips_.write_fm(0, 0x27, p[2] & 0x40);
    chips_.write_fm(0, 0x22, p[1]);
    chips_.write_fm(port, static_cast<uint8_t>(0xB0 + n), p[3]);
    chips_.write_fm(port, static_cast<uint8_t>(0xB4 + n), static_cast<uint8_t>(centred_ ? p[4] | 0xC0 : p[4]));
    for (size_t op = 0; op < 4; ++op) {
        const uint8_t at = static_cast<uint8_t>(n + 4 * op);
        for (size_t r = 0; r < 6; ++r)
            chips_.write_fm(port, static_cast<uint8_t>(0x30 + 0x10 * r + at), p[5 + 6 * op + r]);
        chips_.write_fm(port, static_cast<uint8_t>(0x90 + at), 0);
    }
    if (special) {
        static constexpr uint8_t kRegisters[8] = {0xA6, 0xA2, 0xAC, 0xA8, 0xAD, 0xA9, 0xAE, 0xAA};
        for (size_t r = 0; r < 8; ++r) chips_.write_fm(0, kRegisters[r], p[29 + r]);
    } else {
        const uint16_t f = fm_frequency(c, note);
        chips_.write_fm(port, static_cast<uint8_t>(0xA4 + n), static_cast<uint8_t>(f >> 8));
        chips_.write_fm(port, static_cast<uint8_t>(0xA0 + n), static_cast<uint8_t>(f));
    }
    key(voice, p[37] & 15);
}

// 0x0E7F: instrument is type, noise control, attack rate, sustain level, peak level, decay rate, release rate.
void SoundDriver::square_note(size_t c, uint8_t note, bool noise) {
    const Channel& ch = channels_[c];
    int i = -1;
    if (noise) {
        const Voice& v = voices_[kNoiseVoice];
        if (v.free || v.priority <= ch.priority) i = static_cast<int>(kNoiseVoice);
    } else {
        i = pick(kSquares, 3, ch, c);
    }
    if (i < 0) return;
    const size_t voice = static_cast<size_t>(i), n = voice - kSquares;
    take(voices_[voice], c, note);
    Square& s = squares_[n];
    const uint16_t period = square_period(c, note);
    s.low = period & 15;
    s.high = static_cast<uint8_t>(period >> 4);
    const auto& p = ch.patch;
    if (noise) {
        Voice& third = voices_[kSquares + 2];
        third.sample = false;
        if ((p[1] & 3) == 3) {  // the noise follows the third square, which is then kept silent for it
            chips_.write_psg(static_cast<uint8_t>(0xC0 | s.low));
            chips_.write_psg(s.high);
            third = Voice{};
            third.sample = true;  // not to be taken
            third.note = note;
            third.channel = static_cast<uint8_t>(c);
            squares_[2].stop = true;
        }
        s.low = p[1];
    }
    s.attack = p[2];
    s.sustain = static_cast<uint8_t>(p[3] << 4);
    s.peak = static_cast<uint8_t>(p[4] << 4);
    s.decay = p[5];
    s.release = p[6];
    s.on = true;
}

// 0x0F34: notes from 48 up pick a sample; it plays on channel 6 in place of its FM voice.
void SoundDriver::sample_note(size_t c, uint8_t note) {
    const Channel& ch = channels_[c];
    Voice& v = voices_[kSampleVoice];
    if (!v.free && v.priority > ch.priority) return;
    if (!v.free && !v.sample) key(kSampleVoice, 0);
    take(v, c, note);
    const uint32_t record = 12u * static_cast<uint32_t>(note >= 48 ? note - 48 : note + 48);
    const uint16_t length = word(bank_.samples, record + 6);
    if (length == 0) {
        v.free = true;
        v.timed = false;
        return;
    }
    v.sample = true;
    const uint8_t flags = byte(bank_.samples, record);
    const uint32_t base = word(bank_.samples, record + 1) | static_cast<uint32_t>(byte(bank_.samples, record + 3)) << 16;
    const uint8_t rate = ch.patch[1] != 4 ? ch.patch[1] : static_cast<uint8_t>(flags & 15);
    dac_.on = true;
    dac_.loop = (flags & 0x10) != 0;
    dac_.at = base + word(bank_.samples, record + 4);
    dac_.end = dac_.at + length;
    dac_.loop_length = std::min<uint32_t>(word(bank_.samples, record + 8), length);
    dac_.period = std::max<uint8_t>(rate & 15, 1);
    dac_.wait = 0;
    // a sample takes the side of whatever instrument had channel 6 before it
    if (centred_) chips_.write_fm(1, 0xB6, 0xC0);
    chips_.write_fm(0, 0x2B, 0x80);
}

void SoundDriver::stop_sample() {
    if (!dac_.on) return;
    dac_.on = false;
    chips_.write_fm(0, 0x2B, 0);
    Voice& v = voices_[kSampleVoice];
    v.sample = v.timed = false;
    v.free = true;
}

// 0x0AB2: an envelope is its starting offset, then runs of (ticks, step a tick); 0 ticks ends it.
void SoundDriver::trigger_sweep(size_t c, uint8_t number) {
    Sweep* slot = nullptr;
    for (Sweep& w : sweeps_)
        if (w.used && w.channel == c) slot = &w;
    for (Sweep& w : sweeps_)
        if (slot == nullptr && !w.used) slot = &w;
    if (slot == nullptr) return;
    const uint32_t at = word(bank_.envelopes, 2u * number);
    *slot = Sweep{true, static_cast<uint8_t>(c), 0, 0, at + 2};
    sweep_bend_[c] = word(bank_.envelopes, at);
}

// 0x0CE0: the note moved by the channel's bends; the fraction goes part of the way to the next semitone.
uint16_t SoundDriver::fm_frequency(size_t c, uint8_t note) const {
    const uint16_t bend = static_cast<uint16_t>(bend_[c] + sweep_bend_[c]);
    int semitone = note + static_cast<int8_t>(bend >> 8), fraction = bend & 0xFF;
    if (semitone < 0 || semitone >= 96) {
        fraction = semitone < 0 ? 0 : 0xFF;
        semitone = semitone < 0 ? 0 : 95;
    }
    const size_t i = static_cast<size_t>(semitone % 12);
    const int low = bank_.fm_pitch[i], step = bank_.fm_pitch[i + 1] - low;
    return static_cast<uint16_t>((semitone / 12) << 11 | ((low + ((step * fraction) >> 8)) & 0x7FF));
}

uint16_t SoundDriver::square_period(size_t c, uint8_t note) const {
    const uint16_t bend = static_cast<uint16_t>(bend_[c] + sweep_bend_[c]);
    int semitone = note + static_cast<int8_t>(bend >> 8), fraction = bend & 0xFF;
    if (semitone < 0 || semitone >= 96) {
        fraction = semitone < 0 ? 0 : 0xFF;
        semitone = semitone < 0 ? 0 : 95;
    }
    if (semitone < 33) fraction = 0;
    const size_t i = static_cast<size_t>(std::clamp(semitone - 33, 0, 62));
    const int low = bank_.psg_period[i], step = bank_.psg_period[i + 1] - low;
    return static_cast<uint16_t>((low + ((step * fraction) >> 8)) & 0x3FF);
}

// 0x0C28: the sounding voices follow the bends.
void SoundDriver::apply_bends() {
    if (!bends_dirty_) return;
    bends_dirty_ = false;
    for (size_t i = 0; i < kSquares + 3; ++i) {
        const Voice& v = voices_[i];
        if (i < kFmVoices) {
            const uint8_t channel = kFmChannel[i];
            if (i == kSpecialVoice && (channels_[v.channel].patch[2] & 0x40) != 0) continue;
            const uint16_t f = fm_frequency(v.channel, v.note);
            chips_.write_fm(fm_port(channel), static_cast<uint8_t>(0xA4 + fm_index(channel)), static_cast<uint8_t>(f >> 8));
            chips_.write_fm(fm_port(channel), static_cast<uint8_t>(0xA0 + fm_index(channel)), static_cast<uint8_t>(f));
        } else {
            const uint16_t period = square_period(v.channel, v.note);
            chips_.write_psg(static_cast<uint8_t>(0x80 | (i - kSquares) << 5 | (period & 15)));
            chips_.write_psg(static_cast<uint8_t>(period >> 4));
        }
    }
}

SoundMix::SoundMix(const SoundBank& bank) : music_(bank), player_(bank), second_(bank), world_(bank), pace_(music_.pace()) {
    // The effects are heard on both sides: the tune alone keeps its own places. With chips of their own, what one
    // effect left on a channel stayed there, and the samples that came after it (a landing in armour) were on one side.
    for (SoundDriver* d : {&player_, &second_, &world_}) d->centre();
    Chips silent;
    int16_t sample[2];
    silent.write_fm(0, 0x27, 0);
    silent.render(sample, 1);
    idle_ = {sample[0], sample[1]};
}

void SoundMix::set_volumes(int music, int effects) {
    music_volume_ = std::clamp(music, 0, 10);
    effects_volume_ = std::clamp(effects, 0, 10);
}

void SoundMix::stop(uint8_t sequence) {
    for (SoundDriver* d : all()) d->stop(sequence);
}

void SoundMix::stop_all() {
    for (SoundDriver* d : all()) d->stop_all();
}

void SoundMix::pause() {
    for (SoundDriver* d : all()) d->pause();
}

void SoundMix::resume() {
    for (SoundDriver* d : all()) d->resume();
}

void SoundMix::set_tempo(uint8_t beats) {
    for (SoundDriver* d : all()) d->set_tempo(beats);
    pace_ = music_.pace();
}

void SoundMix::render(int16_t* out, size_t frames) {
    for (size_t i = 0; i < frames; ++i) {
        int16_t tune[2], own[2], other[2], around[2];
        const auto step = [&](SoundDriver& d, int16_t* sample) {
            d.set_pace(pace_);
            d.render(sample, 1);
            pace_ = d.pace();  // a sequence of this one may have changed it
        };
        step(music_, tune);
        step(player_, own);
        step(second_, other);
        step(world_, around);
        for (size_t side = 0; side < 2; ++side) {
            const int mixed = (tune[side] - idle_[side]) * music_volume_ + (own[side] + other[side] + around[side] - 3 * idle_[side]) * effects_volume_;
            out[2 * i + side] = static_cast<int16_t>(limited(mixed / 10 + idle_[side]));
        }
    }
}

}  // namespace ws

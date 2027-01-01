// The two sound chips of the console as the sound driver sees them: registers in, stereo samples out. The FM chip is
// synthesised by ymfm (third_party/ymfm), the square wave and noise chip (SN76489) here.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace ws {

class Chips {
public:
    static constexpr uint32_t kFmClock = 7670453;   // NTSC console
    static constexpr uint32_t kPsgClock = 3579545;
    static constexpr uint32_t kRate = kFmClock / 144;  // samples per second

    Chips();
    ~Chips();
    Chips(const Chips&) = delete;
    Chips& operator=(const Chips&) = delete;

    void reset();
    // YM2612: port 0 holds channels 1-3 and the global registers, port 1 channels 4-6.
    void write_fm(int port, uint8_t reg, uint8_t value);
    void write_psg(uint8_t value);
    // Fills `frames` pairs of left and right samples.
    void render(int16_t* out, size_t frames);

private:
    struct Fm;
    std::unique_ptr<Fm> fm_;
    // The chip only sees a key pressed again if it was clocked since the release. On the console the driver's writes are
    // apart in time; here they come together, so such a press waits for the next sample.
    uint8_t released_ = 0;               // channels (low 3 bits of register 0x28) let go since the last sample
    std::array<uint8_t, 8> pressing_{};  // the press each of them is waiting to make, 0 = none

    struct Psg {
        std::array<uint16_t, 4> period{};  // of the three squares; [3] is the noise control
        std::array<uint8_t, 4> quiet{15, 15, 15, 15};  // attenuation, 15 = silent
        std::array<uint16_t, 4> count{};
        std::array<bool, 4> high{};
        uint16_t shift = 0x8000;
        uint8_t latched = 0;  // channel * 2 + 1 if the volume
        uint32_t clock = 0;   // remainder of the chip's ticks per sample

        void tick();
        int level() const;
    } psg_;
};

}  // namespace ws

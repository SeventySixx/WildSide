#include "audio/chips.hpp"

#include <cstddef>
#include <algorithm>

#include "ymfm_opn.h"

namespace ws {

struct Chips::Fm {
    ymfm::ymfm_interface host;  // timers and interrupts are not used
    ymfm::ym2612 chip{host};
};

Chips::Chips() : fm_(std::make_unique<Fm>()) { reset(); }
Chips::~Chips() = default;

void Chips::reset() {
    fm_->chip.reset();
    psg_ = Psg{};
    released_ = 0;
    pressing_ = {};
}

void Chips::write_fm(int port, uint8_t reg, uint8_t value) {
    const uint32_t base = port != 0 ? 2u : 0u;
    if (port == 0 && reg == 0x28) {
        const unsigned channel = value & 7u;
        if ((value >> 4) == 0) {
            released_ |= static_cast<uint8_t>(1u << channel);
            pressing_[channel] = 0;
        } else if ((released_ & (1u << channel)) != 0) {
            pressing_[channel] = value;
            return;
        }
    }
    fm_->chip.write(base, reg);
    fm_->chip.write(base + 1, value);
}

// A byte with bit 7 set picks a register and gives its low four bits; one without gives the upper six of a period.
void Chips::write_psg(uint8_t value) {
    const bool latch = (value & 0x80) != 0;
    if (latch) psg_.latched = (value >> 4) & 7;
    const size_t channel = psg_.latched >> 1;
    if ((psg_.latched & 1) != 0) {
        psg_.quiet[channel] = value & 15;
    } else if (channel == 3) {
        psg_.period[3] = value & 7;
        psg_.shift = 0x8000;
    } else if (latch) {
        psg_.period[channel] = static_cast<uint16_t>((psg_.period[channel] & 0x3F0) | (value & 15));
    } else {
        psg_.period[channel] = static_cast<uint16_t>((psg_.period[channel] & 15) | ((value & 0x3F) << 4));
    }
}

void Chips::Psg::tick() {
    for (size_t i = 0; i < 4; ++i) {
        if (count[i] > 0) --count[i];
        if (count[i] > 0) continue;
        // the noise steps at one of three fixed periods or with the third square
        const uint16_t reload = i < 3 ? period[i] : (period[3] & 3) == 3 ? period[2] : static_cast<uint16_t>(16 << (period[3] & 3));
        count[i] = std::max<uint16_t>(reload, 1);
        high[i] = !high[i];
        if (i == 3 && high[i]) {
            const unsigned white = (period[3] >> 2) & 1u;
            const unsigned in = (shift ^ (white != 0 ? shift >> 3 : 0u)) & 1u;
            shift = static_cast<uint16_t>((shift >> 1) | (in << 15));
        }
    }
}

int Chips::Psg::level() const {
    // 2 dB a step
    static constexpr int kVolume[16] = {2800, 2224, 1767, 1403, 1115, 885, 703, 559, 444, 352, 280, 222, 177, 140, 111, 0};
    int sum = 0;
    for (size_t i = 0; i < 3; ++i)
        if (period[i] > 1) sum += high[i] ? kVolume[quiet[i]] : -kVolume[quiet[i]];
    sum += (shift & 1) != 0 ? kVolume[quiet[3]] : -kVolume[quiet[3]];
    return sum / 2;
}

void Chips::render(int16_t* out, size_t frames) {
    for (size_t i = 0; i < frames; ++i) {
        ymfm::ym2612::output_data fm;
        fm_->chip.generate(&fm);
        if (released_ != 0) {
            released_ = 0;
            for (uint8_t& value : pressing_) {
                if (value != 0) write_fm(0, 0x28, value);
                value = 0;
            }
        }
        psg_.clock += kPsgClock / 16;
        while (psg_.clock >= kRate) {
            psg_.clock -= kRate;
            psg_.tick();
        }
        const int psg = psg_.level();
        for (int side = 0; side < 2; ++side)
            out[2 * i + static_cast<size_t>(side)] = static_cast<int16_t>(std::clamp(fm.data[side] + psg, -32768, 32767));
    }
}

}  // namespace ws

// Vibration of the controller, from what happens in the game. The original had none: these are the port's own.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>

#include "sim/world.hpp"

namespace ws {

class Rumble {
public:
    // Once for every step the world has taken, for the one who plays with `pad` (which may be null): `events` are those
    // they are to feel, `bubble` the frames they have left in one (two playing together).
    void follow(SDL_Gamepad* pad, const Player& w, uint32_t e, uint16_t bubble = 0) {
        const bool changing = w.change_age < w.change_length, dying = w.dying != 0, bounced = w.bounce != 0;
        if (left_ > 0) --left_;
        if (dying && !was_dying_) pulse(pad, 0xFFFF, 0xC000, 450, 5);
        // Going into a bubble (as hard as a death when it is one, softer for being left behind) and its bursting:
        // both over anything else going on.
        if (bubble != 0 && bubble_ == 0) {
            const bool fell = bubble > kBubbleShort;
            pulse(pad, fell ? 0xFFFF : 0x8000, fell ? 0xC000 : 0x6000, fell ? 450 : 200, 6);
        }
        if (bubble == 0 && bubble_ != 0) {
            left_ = 0;
            pulse(pad, 0x6000, 0xC000, 160, 6);
        }
        bubble_ = bubble;
        if ((e & (kEventHurt | kEventTrapColumn | kEventTrapBall)) != 0) pulse(pad, 0xC000, 0x8000, 220, 4);
        // A helmet going on or off is felt to its end. Short pulses, renewed every step, so that it stops by itself when
        // the game does, and comes back after a stronger one.
        if (changing) {
            const Uint32 rest = static_cast<Uint32>(w.change_length - w.change_age) * 1000 / kSimHz;
            pulse(pad, 0x4000, 0x7000, rest < 100 ? rest : 100, 3);
        }
        if ((e & (kEventBlock | kEventCrumble | kEventSlide | kEventRise)) != 0) pulse(pad, 0x6000, 0x3000, 90, 2);
        if ((e & kEventBounce) != 0 || (bounced && !was_bounced_)) pulse(pad, 0x3000, 0x6000, 90, 2);
        if ((e & (kEventPower | kEventBeam | kEventWave)) != 0) pulse(pad, 0x4000, 0x8000, 130, 2);
        if ((e & (kEventPrize | kEventBonus)) != 0) pulse(pad, 0, 0x5000, 60, 1);
        was_dying_ = dying;
        was_bounced_ = bounced;
    }

    void stop(SDL_Gamepad* pad) {
        if (left_ > 0 && pad != nullptr) SDL_RumbleGamepad(pad, 0, 0, 0);
        left_ = 0;
    }

private:
    // A weaker one does not cut a stronger one short.
    void pulse(SDL_Gamepad* pad, Uint16 low, Uint16 high, Uint32 ms, int rank) {
        if (pad == nullptr || (left_ > 0 && rank < rank_)) return;
        SDL_RumbleGamepad(pad, low, high, ms);
        left_ = static_cast<int>(ms * kSimHz / 1000);
        rank_ = rank;
    }

    int left_ = 0, rank_ = 0;  // steps of the pulse still to run
    bool was_dying_ = false, was_bounced_ = false;
    uint16_t bubble_ = 0;
};

}  // namespace ws

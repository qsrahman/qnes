/* The APU: https://www.nesdev.org/wiki/APU */
#include <apu.h>

namespace qnes {

namespace {

/* The length counter's loads, by the 5-bit value of $4003 bits 7-3. */
constexpr std::uint8_t length_table[32] = {10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60,
                                           10, 14,  12, 26, 14, 12, 16, 24, 18,  48, 20,
                                           96, 22,  192, 24, 72, 26, 16, 28, 32,  30};

/* The duty waveforms as the wiki stores them: the sequencer reads them from entry 0, then 7 down
 * to 1, which gives the familiar 01000000, 01100000, 01111000 and 10011111. */
constexpr std::uint8_t duty_table[4][8] = {{0, 0, 0, 0, 0, 0, 0, 1},
                                           {0, 0, 0, 0, 0, 0, 1, 1},
                                           {0, 0, 0, 0, 1, 1, 1, 1},
                                           {1, 1, 1, 1, 1, 1, 0, 0}};

/*
 * The frame counter's steps in CPU cycles after its reset: the wiki's APU-cycle numbers doubled,
 * and one more for the quarter and half frame clocks, which it says come a cycle after their step.
 * 4-step: quarter at 7457, quarter and half at 14913, quarter at 22371, the interrupt flag at
 * 29828, 29829 (with the quarter and half) and 29830, where the count wraps. 5-step: the same
 * three, then quarter and half at 37281, wrapping at 37282, and no flag.
 */
constexpr std::uint32_t quarter_1 = 7457;
constexpr std::uint32_t half_1 = 14913;
constexpr std::uint32_t quarter_2 = 22371;
constexpr std::uint32_t irq_first = 29828;
constexpr std::uint32_t four_step_clock = 29829;
constexpr std::uint32_t four_step_wrap = 29830;
constexpr std::uint32_t five_step_clock = 37281;
constexpr std::uint32_t five_step_wrap = 37282;

}  // namespace

void Pulse::write(unsigned reg, std::uint8_t value) {
    switch (reg) {
    case 0:
        duty_ = value >> 6;
        halt_ = (value & 0x20U) != 0;
        constant_volume_ = (value & 0x10U) != 0;
        volume_ = value & 0x0FU;
        break;
    case 1:
        sweep_enabled_ = (value & 0x80U) != 0;
        sweep_period_ = (value >> 4) & 7U;
        sweep_negate_ = (value & 0x08U) != 0;
        sweep_shift_ = value & 7U;
        sweep_reload_ = true;
        break;
    case 2:
        period_ = static_cast<std::uint16_t>((period_ & 0x700U) | value);
        break;
    default:
        period_ = static_cast<std::uint16_t>((period_ & 0x0FFU) | ((value & 7U) << 8));
        if (enabled_) {
            length_ = length_table[value >> 3];
        }
        envelope_start_ = true;
        step_ = 0;
        break;
    }
}

void Pulse::set_enabled(bool enabled) {
    enabled_ = enabled;
    if (!enabled) {
        length_ = 0;
    }
}

void Pulse::clock_timer() {
    if (timer_ == 0) {
        timer_ = period_;
        step_ = static_cast<std::uint8_t>((step_ + 7U) & 7U);
    } else {
        --timer_;
    }
}

void Pulse::clock_quarter_frame() {
    if (envelope_start_) {
        envelope_start_ = false;
        decay_ = 15;
        envelope_divider_ = volume_;
    } else if (envelope_divider_ == 0) {
        envelope_divider_ = volume_;
        if (decay_ != 0) {
            --decay_;
        } else if (halt_) {
            decay_ = 15;
        }
    } else {
        --envelope_divider_;
    }
}

unsigned Pulse::target_period() const {
    const int change = period_ >> sweep_shift_;
    const int signed_change = sweep_negate_ ? -change - (ones_complement_ ? 1 : 0) : change;
    const int target = static_cast<int>(period_) + signed_change;

    return target < 0 ? 0U : static_cast<unsigned>(target);
}

bool Pulse::muted() const {
    return period_ < 8 || target_period() > 0x7FF;
}

void Pulse::clock_half_frame() {
    if (!halt_ && length_ != 0) {
        --length_;
    }
    if (sweep_divider_ == 0 && sweep_enabled_ && sweep_shift_ != 0 && !muted()) {
        period_ = static_cast<std::uint16_t>(target_period());
    }
    if (sweep_divider_ == 0 || sweep_reload_) {
        sweep_divider_ = sweep_period_;
        sweep_reload_ = false;
    } else {
        --sweep_divider_;
    }
}

std::uint8_t Pulse::output() const {
    if (duty_table[duty_][step_] == 0 || length_ == 0 || muted()) {
        return 0;
    }
    return constant_volume_ ? volume_ : decay_;
}

void Apu::write(std::uint16_t address, std::uint8_t value) {
    if (address >= 0x4000 && address <= 0x4007) {
        pulse_[(address >> 2) & 1U].write(address & 3U, value);
    } else if (address == status_register) {
        pulse_[0].set_enabled((value & 0x01U) != 0);
        pulse_[1].set_enabled((value & 0x02U) != 0);
    } else if (address == frame_counter_register) {
        irq_inhibit_ = (value & 0x40U) != 0;
        if (irq_inhibit_) {
            frame_irq_ = false;
        }
        pending_five_step_ = (value & 0x80U) != 0;
        /* The wiki: the effect comes 3 CPU cycles after the write if it lands during an APU cycle
         * and 4 if between two. It does not say which parity is which; here the cycles with an
         * even number are the first. */
        reset_delay_ = (cycles_ & 1U) == 0 ? 3U : 4U;
    }
}

std::uint8_t Apu::peek_status() const {
    std::uint8_t status = 0;

    status |= pulse_[0].length_active() ? 0x01U : 0U;
    status |= pulse_[1].length_active() ? 0x02U : 0U;
    status |= frame_irq_ ? 0x40U : 0U;
    return status;
}

std::uint8_t Apu::read_status() {
    const std::uint8_t status = peek_status();

    frame_irq_ = false;
    return status;
}

void Apu::clock_quarter_frame() {
    for (Pulse& pulse : pulse_) {
        pulse.clock_quarter_frame();
    }
}

void Apu::clock_half_frame() {
    for (Pulse& pulse : pulse_) {
        pulse.clock_half_frame();
    }
}

void Apu::step_frame_counter() {
    ++frame_cycle_;
    switch (frame_cycle_) {
    case quarter_1:
    case quarter_2:
        clock_quarter_frame();
        break;
    case half_1:
        clock_quarter_frame();
        clock_half_frame();
        break;
    default:
        break;
    }
    if (!five_step_) {
        if (frame_cycle_ >= irq_first && frame_cycle_ <= four_step_wrap && !irq_inhibit_) {
            frame_irq_ = true;
        }
        if (frame_cycle_ == four_step_clock) {
            clock_quarter_frame();
            clock_half_frame();
        } else if (frame_cycle_ == four_step_wrap) {
            frame_cycle_ = 0;
        }
    } else if (frame_cycle_ == five_step_clock) {
        clock_quarter_frame();
        clock_half_frame();
    } else if (frame_cycle_ == five_step_wrap) {
        frame_cycle_ = 0;
    }
}

void Apu::tick() {
    ++cycles_;
    if ((cycles_ & 1U) == 0) {
        for (Pulse& pulse : pulse_) {
            pulse.clock_timer();
        }
    }
    if (reset_delay_ != 0 && --reset_delay_ == 0) {
        /* The cycle of the reset is the counter's cycle 0: the next one counts 1. */
        five_step_ = pending_five_step_;
        frame_cycle_ = 0;
        if (five_step_) {
            clock_quarter_frame();
            clock_half_frame();
        }
        return;
    }
    step_frame_counter();
}

}  // namespace qnes

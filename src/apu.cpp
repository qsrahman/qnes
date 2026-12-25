/* The APU: https://www.nesdev.org/wiki/APU */
#include <apu.h>
#include <state.h>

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
 * and one more for the quarter and half frame clocks, which it says come a cycle after their step
 * (https://www.nesdev.org/wiki/APU_Frame_Counter). The 4-step sequence has a quarter frame clock
 * at `quarter_1`, quarter and half at `half_1`, quarter at `quarter_2`, the interrupt flag from
 * `irq_first`, `four_step_clock` (with the quarter and half) and `four_step_wrap`, where the count
 * wraps. The 5-step one has the same three, then quarter and half at `five_step_clock`, wrapping at
 * `five_step_wrap`, and no flag.
 */
struct FrameSteps {
    std::uint32_t quarter_1, half_1, quarter_2, irq_first, four_step_clock, four_step_wrap,
        five_step_clock, five_step_wrap;
};

/* NTSC: the wiki's 3728, 7456, 11185, 14914 (flag, then quarter and half) and 14915, and 18640 and
 * 18641 for the 5-step sequence. */
constexpr FrameSteps ntsc_steps{7457, 14913, 22371, 29828, 29829, 29830, 37281, 37282};
/* PAL, from the wiki's 4156, 8313, 12469, 16626 and 16627 (and 20782, 20783 for the 5-step one);
 * the flag is set every 33254 CPU cycles, as the wiki says. */
constexpr FrameSteps pal_steps{8313, 16627, 24939, 33252, 33253, 33254, 41565, 41566};

const FrameSteps& frame_steps(Region region) {
    return region == Region::pal ? pal_steps : ntsc_steps;
}

/* The triangle's 32 steps: down from 15 to 0, then up again. */
std::uint8_t triangle_level(unsigned step) {
    return static_cast<std::uint8_t>(step < 16 ? 15 - step : step - 16);
}

/* The noise timer's periods in CPU cycles, by the index in $400E's low nibble (the wiki's APU
 * Noise page; for NTSC it notes 2046 instead of 4068 for the last on early RP2A03 revisions). */
constexpr std::uint16_t ntsc_noise_periods[16] = {4,   8,   16,  32,  64,  96,   128,  160,
                                                  202, 254, 380, 508, 762, 1016, 2034, 4068};
constexpr std::uint16_t pal_noise_periods[16] = {4,   8,   14,  30,  60,  88,   118,  148,
                                                 188, 236, 354, 472, 708, 944,  1890, 3778};

/* The DMC's periods in CPU cycles between output steps, by the rate index of $4010 (the wiki's APU
 * DMC page; it says the "Dendy" clones use the NTSC table, and that two of the 2A07's entries,
 * $4 and $C, are off their intended pitch, which does not change what the chip does). */
constexpr std::uint16_t ntsc_dmc_periods[16] = {428, 380, 340, 320, 286, 254, 226, 214,
                                                190, 160, 142, 128, 106, 84,  72,  54};
constexpr std::uint16_t pal_dmc_periods[16] = {398, 354, 316, 298, 276, 236, 210, 198,
                                               176, 148, 132, 118, 98,  78,  66,  50};

/* A load's halt comes on the third or fourth CPU cycle after the $4015 write (the wiki: the second
 * APU cycle after it); the Console picks the cycle of the right half-clock from this. */
constexpr unsigned dmc_load_delay = 3;

}  // namespace

void LengthCounter::set_enabled(bool enabled) {
    enabled_ = enabled;
    if (!enabled) {
        value_ = 0;
    }
}

void LengthCounter::load(unsigned index) {
    if (enabled_ && !load_blocked_) {
        value_ = length_table[index];
    }
}

void LengthCounter::clock(bool halt, bool early) {
    if (!halt && value_ != 0) {
        --value_;
        load_blocked_ = early;
    }
}

void Envelope::clock(std::uint8_t volume, bool loop) {
    if (start_) {
        start_ = false;
        decay_ = 15;
        divider_ = volume;
    } else if (divider_ == 0) {
        divider_ = volume;
        if (decay_ != 0) {
            --decay_;
        } else if (loop) {
            decay_ = 15;
        }
    } else {
        --divider_;
    }
}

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
        length_.load(value >> 3);
        envelope_.restart();
        step_ = 0;
        break;
    }
}

void Pulse::set_enabled(bool enabled) {
    length_.set_enabled(enabled);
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
    envelope_.clock(volume_, halt_);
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

void Pulse::clock_length(bool early) {
    length_.clock(halt_, early);
}

void Pulse::clock_half_frame() {
    clock_length();
    clock_sweep();
}

void Pulse::clock_sweep() {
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
    if (duty_table[duty_][step_] == 0 || length_.value() == 0 || muted()) {
        return 0;
    }
    return constant_volume_ ? volume_ : envelope_.decay();
}

void Triangle::write(unsigned reg, std::uint8_t value) {
    switch (reg) {
    case 0:
        control_ = (value & 0x80U) != 0;
        reload_value_ = value & 0x7FU;
        break;
    case 2:
        period_ = static_cast<std::uint16_t>((period_ & 0x700U) | value);
        break;
    case 3:
        period_ = static_cast<std::uint16_t>((period_ & 0x0FFU) | ((value & 7U) << 8));
        length_.load(value >> 3);
        reload_flag_ = true;
        break;
    default:
        break;
    }
}

void Triangle::clock_timer() {
    if (timer_ == 0) {
        timer_ = period_;
        if (length_.value() != 0 && linear_ != 0) {
            step_ = static_cast<std::uint8_t>((step_ + 1U) & 31U);
        }
    } else {
        --timer_;
    }
}

void Triangle::clock_quarter_frame() {
    if (reload_flag_) {
        linear_ = reload_value_;
    } else if (linear_ != 0) {
        --linear_;
    }
    if (!control_) {
        reload_flag_ = false;
    }
}

void Triangle::clock_length(bool early) {
    length_.clock(control_, early);
}

std::uint8_t Triangle::output() const {
    return triangle_level(step_);
}

void Noise::write(unsigned reg, std::uint8_t value) {
    switch (reg) {
    case 0:
        halt_ = (value & 0x20U) != 0;
        constant_volume_ = (value & 0x10U) != 0;
        volume_ = value & 0x0FU;
        break;
    case 2:
        short_mode_ = (value & 0x80U) != 0;
        period_ = (region_ == Region::pal ? pal_noise_periods : ntsc_noise_periods)[value & 0x0FU];
        break;
    case 3:
        length_.load(value >> 3);
        envelope_.restart();
        break;
    default:
        break;
    }
}

void Noise::clock_timer() {
    if (timer_ == 0) {
        timer_ = static_cast<std::uint16_t>(period_ - 1U);
        const unsigned tap = short_mode_ ? 6U : 1U;
        const unsigned feedback = (shift_ ^ (shift_ >> tap)) & 1U;

        shift_ = static_cast<std::uint16_t>((shift_ >> 1) | (feedback << 14));
    } else {
        --timer_;
    }
}

std::uint8_t Noise::output() const {
    if ((shift_ & 1U) != 0 || length_.value() == 0) {
        return 0;
    }
    return constant_volume_ ? volume_ : envelope_.decay();
}

Dmc::Dmc(Region region)
    : region_(region), period_((region == Region::pal ? pal_dmc_periods : ntsc_dmc_periods)[0]) {}

void Dmc::write(unsigned reg, std::uint8_t value) {
    switch (reg) {
    case 0:
        irq_enabled_ = (value & 0x80U) != 0;
        loop_ = (value & 0x40U) != 0;
        period_ = (region_ == Region::pal ? pal_dmc_periods : ntsc_dmc_periods)[value & 0x0FU];
        if (!irq_enabled_) {
            irq_ = false;
        }
        break;
    case 1:
        level_ = value & 0x7FU;
        break;
    case 2:
        address_register_ = value;
        break;
    default:
        length_register_ = value;
        break;
    }
}

void Dmc::restart() {
    address_ = static_cast<std::uint16_t>(0xC000U + address_register_ * 64U);
    bytes_remaining_ = static_cast<std::uint16_t>(length_register_ * 16U + 1U);
}

void Dmc::set_enabled(bool enabled) {
    if (!enabled) {
        bytes_remaining_ = 0;
        load_delay_ = 0;
        request_ = Dma::none;
    } else if (bytes_remaining_ == 0) {
        restart();
        load_delay_ = dmc_load_delay;  // asks for a fetch then, if the buffer is still empty
    }
}

void Dmc::supply(std::uint8_t byte) {
    buffer_ = byte;
    buffer_full_ = true;
    request_ = Dma::none;
    address_ = address_ == 0xFFFF ? std::uint16_t{0x8000}
                                  : static_cast<std::uint16_t>(address_ + 1U);
    if (--bytes_remaining_ == 0) {
        if (loop_) {
            restart();
        } else if (irq_enabled_) {
            irq_ = true;
        }
    }
}

void Dmc::clock_output() {
    if (!silent_) {
        if ((shift_ & 1U) != 0) {
            if (level_ <= 125) {
                level_ = static_cast<std::uint8_t>(level_ + 2U);
            }
        } else if (level_ >= 2) {
            level_ = static_cast<std::uint8_t>(level_ - 2U);
        }
    }
    shift_ = static_cast<std::uint8_t>(shift_ >> 1);
    if (--bits_remaining_ == 0) {
        bits_remaining_ = 8;
        silent_ = !buffer_full_;
        if (buffer_full_) {
            shift_ = buffer_;
            buffer_full_ = false;
            if (bytes_remaining_ != 0 && request_ == Dma::none) {
                request_ = Dma::reload;
            }
        }
    }
}

void Dmc::tick() {
    if (load_delay_ != 0 && --load_delay_ == 0 && request_ == Dma::none && !buffer_full_) {
        request_ = Dma::load;
    }
    if (timer_ == 0) {
        timer_ = static_cast<std::uint16_t>(period_ - 1U);
        clock_output();
    } else {
        --timer_;
    }
}

void Resampler::set_rate(double cpu_hz, double sample_hz) {
    *this = Resampler{};
    if (sample_hz > 0.0) {
        step_ = cpu_hz / sample_hz;
    }
}

void OutputFilter::set_rate(double sample_hz) {
    *this = OutputFilter{};
    if (sample_hz <= 0.0) {
        return;
    }
    constexpr double two_pi = 6.283185307179586;
    const double dt = 1.0 / sample_hz;
    const double high_rc = 1.0 / (two_pi * 90.0);
    const double low_rc = 1.0 / (two_pi * 14000.0);

    high_pass_k_ = high_rc / (high_rc + dt);
    low_pass_k_ = dt / (low_rc + dt);
}

float OutputFilter::process(float input) {
    high_ = high_pass_k_ * (high_ + input - last_input_);
    last_input_ = input;
    low_ += low_pass_k_ * (high_ - low_);
    return static_cast<float>(low_);
}

void Resampler::add(float value) {
    double weight = 1.0;

    while (filled_ + weight >= step_) {
        const double part = step_ - filled_;

        sum_ += value * part;
        samples_.push_back(static_cast<float>(sum_ / step_));
        weight -= part;
        sum_ = 0.0;
        filled_ = 0.0;
    }
    sum_ += value * weight;
    filled_ += weight;
}

void Apu::set_sample_rate(unsigned sample_hz) {
    sample_hz_ = sample_hz;
    resampler_.set_rate(clock_hz(), sample_hz);
    filter_.set_rate(sample_hz);
}

std::vector<float> Apu::take_samples() {
    std::vector<float> samples = resampler_.take();

    for (float& sample : samples) {
        sample = filter_.process(sample);
    }
    return samples;
}

namespace {

/*
 * What the mixer's formulas make of each channel level, worked out once: the pulse group by the sum
 * of its two levels, and the terms of the triangle, noise and DMC group's sum by each level. They
 * are the same doubles the formulas give, added in the same order, so the output is the same bits
 * as computing it each time (the wiki's own 203-entry table for that group is a linear
 * approximation, which these are not).
 */
struct MixTables {
    std::array<double, 31> pulse{};
    std::array<double, 16> triangle{};
    std::array<double, 16> noise{};
    std::array<double, 128> dmc{};

    constexpr MixTables() {
        /* Entry 0 stays 0: the formula divides by zero there. */
        for (unsigned i = 1; i < pulse.size(); ++i) {
            pulse[i] = 95.88 / (8128.0 / i + 100.0);
        }
        for (unsigned i = 0; i < triangle.size(); ++i) {
            triangle[i] = i / 8227.0;
            noise[i] = i / 12241.0;
        }
        for (unsigned i = 0; i < dmc.size(); ++i) {
            dmc[i] = i / 22638.0;
        }
    }
};

constexpr MixTables mix_tables;

}  // namespace

float Apu::mix(unsigned pulse_1, unsigned pulse_2, unsigned triangle, unsigned noise,
               unsigned dmc) {
    const double sum =
        mix_tables.triangle[triangle] + mix_tables.noise[noise] + mix_tables.dmc[dmc];
    /* A sum of zero is 0: the formula divides by zero there. */
    const double tnd_out = sum == 0.0 ? 0.0 : 159.79 / (1.0 / sum + 100.0);

    return static_cast<float>(mix_tables.pulse[pulse_1 + pulse_2] + tnd_out);
}

float Apu::mix() const {
    return mix(pulse_[0].output(), pulse_[1].output(), triangle_.output(), noise_.output(),
               dmc_.output());
}

void Apu::write(std::uint16_t address, std::uint8_t value) {
    /* The halt flag (register 0) and the length load (register 3) of a channel, written in the
     * cycle in which the frame counter clocks the lengths, take effect after that clock; a load is
     * ignored if the clock changed the counter. The bus runs ahead of this tick, so the clock is
     * made now and the tick leaves the lengths alone. Evidence: blargg's pal_apu_tests
     * 10.len_halt_timing and 11.len_reload_timing, whose readme says the same. The wiki's APU
     * Length Counter page does not describe the cycle; the other registers of the cycle (the
     * envelope restart, the timer) are not ordered here, as nothing documents them. */
    if (address >= 0x4000 && address <= 0x400F && ((address & 3U) == 0 || (address & 3U) == 3) &&
        !lengths_clocked_ && half_frame_next()) {
        clock_lengths(true);
        lengths_clocked_ = true;
    }
    if (address >= 0x4000 && address <= 0x4007) {
        pulse_[(address >> 2) & 1U].write(address & 3U, value);
    } else if (address >= 0x4008 && address <= 0x400B) {
        triangle_.write(address & 3U, value);
    } else if (address >= 0x400C && address <= 0x400F) {
        noise_.write(address & 3U, value);
    } else if (address >= 0x4010 && address <= 0x4013) {
        dmc_.write(address & 3U, value);
    } else if (address == status_register) {
        dmc_.clear_irq();
        dmc_.set_enabled((value & 0x10U) != 0);
        pulse_[0].set_enabled((value & 0x01U) != 0);
        pulse_[1].set_enabled((value & 0x02U) != 0);
        triangle_.set_enabled((value & 0x04U) != 0);
        noise_.set_enabled((value & 0x08U) != 0);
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
    unsigned status = 0;

    status |= pulse_[0].length_active() ? 0x01U : 0U;
    status |= pulse_[1].length_active() ? 0x02U : 0U;
    status |= triangle_.length_active() ? 0x04U : 0U;
    status |= noise_.length_active() ? 0x08U : 0U;
    status |= dmc_.active() ? 0x10U : 0U;
    status |= frame_irq_ ? 0x40U : 0U;
    status |= dmc_.irq() ? 0x80U : 0U;
    return static_cast<std::uint8_t>(status);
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
    triangle_.clock_quarter_frame();
    noise_.clock_quarter_frame();
}

void Apu::clock_lengths(bool early) {
    for (Pulse& pulse : pulse_) {
        pulse.clock_length(early);
    }
    triangle_.clock_length(early);
    noise_.clock_length(early);
}

void Apu::clock_half_frame() {
    if (!lengths_clocked_) {
        clock_lengths(false);
    }
    for (Pulse& pulse : pulse_) {
        pulse.clock_sweep();
    }
}

bool Apu::half_frame_at(std::uint32_t cycle) const {
    const FrameSteps& steps = frame_steps(region_);

    return cycle == steps.half_1 ||
           cycle == (five_step_ ? steps.five_step_clock : steps.four_step_clock);
}

bool Apu::half_frame_next() const {
    /* The tick that completes a $4017 reset does not step the counter. */
    return reset_delay_ != 1 && half_frame_at(frame_cycle_ + 1);
}

void Apu::step_frame_counter() {
    const FrameSteps& steps = frame_steps(region_);

    ++frame_cycle_;
    const bool half = half_frame_at(frame_cycle_);
    if (half || frame_cycle_ == steps.quarter_1 || frame_cycle_ == steps.quarter_2) {
        clock_quarter_frame();
    }
    if (half) {
        clock_half_frame();
    }
    if (!five_step_) {
        if (frame_cycle_ >= steps.irq_first && frame_cycle_ <= steps.four_step_wrap &&
            !irq_inhibit_) {
            frame_irq_ = true;
        }
        if (frame_cycle_ == steps.four_step_wrap) {
            frame_cycle_ = 0;
        }
    } else if (frame_cycle_ == steps.five_step_wrap) {
        frame_cycle_ = 0;
    }
}

void Apu::tick() {
    ++cycles_;
    triangle_.clock_timer();
    noise_.clock_timer();
    dmc_.tick();
    if ((cycles_ & 1U) == 0) {
        for (Pulse& pulse : pulse_) {
            pulse.clock_timer();
        }
    }
    if (resampler_.enabled()) {
        resampler_.add(mix());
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
    if (lengths_clocked_) {
        lengths_clocked_ = false;
        for (Pulse& pulse : pulse_) {
            pulse.end_cycle();
        }
        triangle_.end_cycle();
        noise_.end_cycle();
    }
}

void LengthCounter::state(StateIo& io) {
    io.value(enabled_);
    io.value(value_);
}

void Envelope::state(StateIo& io) {
    io.value(start_);
    io.value(divider_);
    io.bounded(decay_, 16);  // the mixer indexes its tables with it
}

void Pulse::state(StateIo& io) {
    io.bounded(duty_, 4);
    io.value(halt_);
    io.value(constant_volume_);
    io.bounded(volume_, 16);
    io.value(sweep_enabled_);
    io.value(sweep_period_);
    io.value(sweep_negate_);
    io.value(sweep_shift_);
    io.value(sweep_divider_);
    io.value(sweep_reload_);
    io.value(period_);
    io.value(timer_);
    io.bounded(step_, 8);
    length_.state(io);
    envelope_.state(io);
}

void Triangle::state(StateIo& io) {
    io.value(control_);
    io.value(reload_value_);
    io.value(linear_);
    io.value(reload_flag_);
    io.value(period_);
    io.value(timer_);
    io.bounded(step_, 32);
    length_.state(io);
}

void Noise::state(StateIo& io) {
    io.value(halt_);
    io.value(constant_volume_);
    io.bounded(volume_, 16);
    io.value(short_mode_);
    io.value(period_);
    io.value(timer_);
    io.value(shift_);
    length_.state(io);
    envelope_.state(io);
}

void Dmc::state(StateIo& io) {
    io.value(irq_enabled_);
    io.value(irq_);
    io.value(loop_);
    io.value(period_);
    io.value(timer_);
    io.value(address_register_);
    io.value(length_register_);
    io.value(address_);
    io.value(bytes_remaining_);
    io.value(buffer_full_);
    io.value(buffer_);
    io.choice(request_, Dma::reload);
    io.value(load_delay_);
    io.bounded(level_, 128);
    io.value(shift_);
    io.bounded(bits_remaining_, 9);
    io.value(silent_);
}

/* The sample pipeline (resampler, filters, the samples waiting) is the host's and starts over on a
 * load, at the rate it had. */
void Apu::state(StateIo& io) {
    pulse_[0].state(io);
    pulse_[1].state(io);
    triangle_.state(io);
    noise_.state(io);
    dmc_.state(io);
    io.value(five_step_);
    io.value(irq_inhibit_);
    io.value(frame_irq_);
    io.value(frame_cycle_);
    io.value(cycles_);
    io.value(reset_delay_);
    io.value(pending_five_step_);
    if (io.loading()) {
        set_sample_rate(sample_hz_);
    }
}

}  // namespace qnes

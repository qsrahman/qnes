#ifndef APU_H
#define APU_H

#include <irq_source.h>

#include <array>
#include <cstdint>

namespace qnes {

/* The length counter of all channels but the DMC (nesdev wiki: APU Length Counter). */
class LengthCounter {
public:
    /* $4015: a cleared enable empties the counter and keeps loads out until it is set again. */
    void set_enabled(bool enabled);
    /* A write of the length index (bits 7-3 of the channel's last register). */
    void load(unsigned index);
    /* A half-frame clock; halt is the channel's halt flag. */
    void clock(bool halt);
    std::uint8_t value() const { return value_; }

private:
    bool enabled_ = false;
    std::uint8_t value_ = 0;
};

/* The envelope of the pulse and noise channels (https://www.nesdev.org/wiki/APU_Envelope). */
class Envelope {
public:
    /* A write of the channel's length register sets the start flag. */
    void restart() { start_ = true; }
    /* A quarter-frame clock; volume reloads the divider and loop is the channel's loop flag. */
    void clock(std::uint8_t volume, bool loop);
    std::uint8_t decay() const { return decay_; }

private:
    bool start_ = false;
    std::uint8_t divider_ = 0;
    std::uint8_t decay_ = 0;
};

/*
 * One of the two pulse channels ($4000-$4003, $4004-$4007), with its envelope, sweep and length
 * counter (https://www.nesdev.org/wiki/APU_Pulse). The Apu clocks it; output() is the 0-15 value
 * the mixer will take.
 */
class Pulse {
public:
    /* The two channels differ in one thing: the sweep's negate adds the one's complement of the
     * change on pulse 1 and the two's complement on pulse 2. */
    explicit Pulse(bool ones_complement_sweep) : ones_complement_(ones_complement_sweep) {}

    /* A write to the channel's register reg (0-3). */
    void write(unsigned reg, std::uint8_t value);
    /* $4015: a cleared bit empties the length counter and keeps it empty. */
    void set_enabled(bool enabled);

    /* The timer runs at half the CPU's rate: call once per APU cycle. */
    void clock_timer();
    void clock_quarter_frame();  // the envelope
    void clock_half_frame();     // the length counter and the sweep

    bool length_active() const { return length_.value() != 0; }
    std::uint8_t output() const;
    /* The units' state, for tests and a debugger. */
    std::uint8_t length_counter() const { return length_.value(); }
    std::uint8_t envelope_decay() const { return envelope_.decay(); }
    unsigned period() const { return period_; }

private:
    unsigned target_period() const;
    bool muted() const;

    bool ones_complement_;

    std::uint8_t duty_ = 0;
    bool halt_ = false;  // also the envelope's loop flag
    bool constant_volume_ = false;
    std::uint8_t volume_ = 0;  // also the envelope's period

    bool sweep_enabled_ = false;
    std::uint8_t sweep_period_ = 0;
    bool sweep_negate_ = false;
    std::uint8_t sweep_shift_ = 0;
    std::uint8_t sweep_divider_ = 0;
    bool sweep_reload_ = false;

    std::uint16_t period_ = 0;  // the 11-bit timer period
    std::uint16_t timer_ = 0;
    std::uint8_t step_ = 0;  // 0 to 7, counting down

    LengthCounter length_;
    Envelope envelope_;
};

/*
 * The triangle channel ($4008-$400B, https://www.nesdev.org/wiki/APU_Triangle): a 32-step
 * waveform stepped by the timer while both the linear counter and the length counter are nonzero.
 */
class Triangle {
public:
    /* A write to the channel's register reg (0-3; 1 is unused). */
    void write(unsigned reg, std::uint8_t value);
    void set_enabled(bool enabled) { length_.set_enabled(enabled); }

    /* The timer runs at the CPU's rate: call once per CPU cycle. */
    void clock_timer();
    void clock_quarter_frame();  // the linear counter
    void clock_half_frame();     // the length counter

    bool length_active() const { return length_.value() != 0; }
    /* 0-15: the waveform at its current step, which holds while the channel is stopped. */
    std::uint8_t output() const;
    std::uint8_t length_counter() const { return length_.value(); }
    std::uint8_t linear_counter() const { return linear_; }
    unsigned period() const { return period_; }

private:
    bool control_ = false;  // also the length counter's halt flag
    std::uint8_t reload_value_ = 0;
    std::uint8_t linear_ = 0;
    bool reload_flag_ = false;
    std::uint16_t period_ = 0;
    std::uint16_t timer_ = 0;
    std::uint8_t step_ = 0;  // 0 to 31
    LengthCounter length_;
};

/*
 * The noise channel ($400C-$400F, https://www.nesdev.org/wiki/APU_Noise): a 15-bit shift register
 * with a feedback tap that depends on the mode, gated by the length counter and an envelope.
 */
class Noise {
public:
    /* A write to the channel's register reg (0-3; 1 is unused). */
    void write(unsigned reg, std::uint8_t value);
    void set_enabled(bool enabled) { length_.set_enabled(enabled); }

    /* The timer runs at the CPU's rate: call once per CPU cycle. */
    void clock_timer();
    void clock_quarter_frame() { envelope_.clock(volume_, halt_); }
    void clock_half_frame() { length_.clock(halt_); }

    bool length_active() const { return length_.value() != 0; }
    std::uint8_t output() const;
    std::uint8_t length_counter() const { return length_.value(); }
    std::uint8_t envelope_decay() const { return envelope_.decay(); }
    std::uint16_t shift_register() const { return shift_; }

private:
    bool halt_ = false;  // also the envelope's loop flag
    bool constant_volume_ = false;
    std::uint8_t volume_ = 0;
    bool short_mode_ = false;
    std::uint16_t period_ = 4;  // in CPU cycles, from the table
    std::uint16_t timer_ = 0;
    std::uint16_t shift_ = 1;
    LengthCounter length_;
    Envelope envelope_;
};

/*
 * The 2A03's sound unit as far as it is built (steps 7.1 on): the frame counter and the two pulse
 * channels, the triangle and the noise channel. It is clocked once per CPU cycle, after the
 * cycle's bus access. As an IrqSource it is the frame counter's interrupt.
 *
 * Registers: $4000-$400F the four channels, $4015 status and enables, $4017 the frame counter's
 * mode and interrupt inhibit. The other registers are accepted and ignored for now.
 */
class Apu final : public IrqSource {
public:
    /* The registers' addresses. */
    static constexpr std::uint16_t first_register = 0x4000;
    static constexpr std::uint16_t status_register = 0x4015;
    static constexpr std::uint16_t frame_counter_register = 0x4017;

    /* A write to $4000-$4013, $4015 or $4017. */
    void write(std::uint16_t address, std::uint8_t value);

    /* A read of $4015: bit 0 and 1 are pulse 1 and 2's length counters being nonzero, bit 6 the
     * frame interrupt flag, which the read clears. The other bits are 0: bit 5 is open bus, which
     * the caller fills in. */
    std::uint8_t read_status();
    /* The same without clearing the flag. */
    std::uint8_t peek_status() const;

    /* Runs one CPU cycle. */
    void tick();

    bool irq_asserted() const override { return frame_irq_; }

    const Pulse& pulse(unsigned n) const { return pulse_[n]; }
    const Triangle& triangle() const { return triangle_; }
    const Noise& noise() const { return noise_; }
    /* The frame counter's CPU cycles since its last reset, for tests and a debugger. */
    std::uint32_t frame_cycle() const { return frame_cycle_; }

private:
    void clock_quarter_frame();
    void clock_half_frame();
    void step_frame_counter();

    std::array<Pulse, 2> pulse_{Pulse(true), Pulse(false)};
    Triangle triangle_;
    Noise noise_;

    bool five_step_ = false;
    bool irq_inhibit_ = false;
    bool frame_irq_ = false;
    std::uint32_t frame_cycle_ = 0;  // CPU cycles since the counter last reset
    std::uint64_t cycles_ = 0;       // CPU cycles run: its parity says which half of an APU cycle
    /* A write of $4017 resets the counter some cycles later; 0 when none is waiting. */
    unsigned reset_delay_ = 0;
    bool pending_five_step_ = false;
};

}  // namespace qnes

#endif

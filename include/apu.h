#ifndef APU_H
#define APU_H

#include <irq_source.h>
#include <region.h>

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace qnes {

class StateIo;

/* The length counter of all channels but the DMC (nesdev wiki: APU Length Counter). */
class LengthCounter {
public:
    /* $4015: a cleared enable empties the counter and keeps loads out until it is set again. */
    void set_enabled(bool enabled);
    /* A write of the length index (bits 7-3 of the channel's last register). */
    void load(unsigned index);
    /* A half-frame clock; halt is the channel's halt flag. An early clock is one made before a
     * register write of its own cycle (the write comes after the clock): until `end_cycle` a load
     * is then ignored if the clock changed the counter. */
    void clock(bool halt, bool early = false);
    void end_cycle() { load_blocked_ = false; }
    std::uint8_t value() const { return value_; }

    /* Saves or loads the state (state.h). */
    void state(StateIo& io);

private:
    bool enabled_ = false;
    std::uint8_t value_ = 0;
    bool load_blocked_ = false;  // within one cycle, so not part of the state
};

/* The envelope of the pulse and noise channels (https://www.nesdev.org/wiki/APU_Envelope). */
class Envelope {
public:
    /* A write of the channel's length register sets the start flag. */
    void restart() { start_ = true; }
    /* A quarter-frame clock; volume reloads the divider and loop is the channel's loop flag. */
    void clock(std::uint8_t volume, bool loop);
    std::uint8_t decay() const { return decay_; }

    /* Saves or loads the state (state.h). */
    void state(StateIo& io);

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
    void clock_length(bool early = false);
    void clock_sweep();
    void clock_half_frame();  // both
    void end_cycle() { length_.end_cycle(); }

    bool length_active() const { return length_.value() != 0; }
    std::uint8_t output() const;
    /* The units' state, for tests and a debugger. */
    std::uint8_t length_counter() const { return length_.value(); }
    std::uint8_t envelope_decay() const { return envelope_.decay(); }
    unsigned period() const { return period_; }

    /* Saves or loads the state (state.h). */
    void state(StateIo& io);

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
    void clock_length(bool early = false);  // a half-frame clock
    void end_cycle() { length_.end_cycle(); }

    bool length_active() const { return length_.value() != 0; }
    /* 0-15: the waveform at its current step, which holds while the channel is stopped. */
    std::uint8_t output() const;
    std::uint8_t length_counter() const { return length_.value(); }
    std::uint8_t linear_counter() const { return linear_; }
    unsigned period() const { return period_; }

    /* Saves or loads the state (state.h). */
    void state(StateIo& io);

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
    explicit Noise(Region region = Region::ntsc) : region_(region) {}

    /* A write to the channel's register reg (0-3; 1 is unused). */
    void write(unsigned reg, std::uint8_t value);
    void set_enabled(bool enabled) { length_.set_enabled(enabled); }

    /* The timer runs at the CPU's rate: call once per CPU cycle. */
    void clock_timer();
    void clock_quarter_frame() { envelope_.clock(volume_, halt_); }
    void clock_length(bool early = false) { length_.clock(halt_, early); }
    void end_cycle() { length_.end_cycle(); }

    bool length_active() const { return length_.value() != 0; }
    std::uint8_t output() const;
    std::uint8_t length_counter() const { return length_.value(); }
    std::uint8_t envelope_decay() const { return envelope_.decay(); }
    std::uint16_t shift_register() const { return shift_; }

    /* Saves or loads the state (state.h). */
    void state(StateIo& io);

private:
    Region region_;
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
 * The delta modulation channel ($4010-$4013, https://www.nesdev.org/wiki/APU_DMC): a memory reader
 * that fetches the sample a byte at a time, and an output unit that shifts the bits out as steps of
 * +2 or -2 on a 7-bit level. The fetch is a DMA that steals CPU cycles, which the Console does:
 * this class only says when it wants one (dma_request), where from (fetch_address) and takes the
 * byte (supply).
 */
class Dmc {
public:
    explicit Dmc(Region region = Region::ntsc);

    /* Why a fetch is wanted: a load follows a $4015 write that starts a sample, a reload is the
     * output unit having emptied the buffer. They are halted on different halves of the APU
     * clock, and so differ in length by a cycle. */
    enum class Dma { none, load, reload };

    /* A write to the channel's register reg (0-3). */
    void write(unsigned reg, std::uint8_t value);
    /* $4015 bit 4: 0 ends the sample, 1 starts it if none is playing. */
    void set_enabled(bool enabled);
    /* Any $4015 write clears the interrupt flag. */
    void clear_irq() { irq_ = false; }

    /* Runs one CPU cycle: the output unit's timer and the delay of a load. */
    void tick();

    Dma dma_request() const { return request_; }
    std::uint16_t fetch_address() const { return address_; }
    /* The DMA's byte: fills the buffer, steps the reader, and ends or repeats the sample. */
    void supply(std::uint8_t byte);

    bool irq() const { return irq_; }
    bool active() const { return bytes_remaining_ != 0; }
    std::uint8_t output() const { return level_; }
    unsigned bytes_remaining() const { return bytes_remaining_; }
    std::uint8_t sample_buffer() const { return buffer_; }

    /* Saves or loads the state (state.h). */
    void state(StateIo& io);

private:
    void restart();
    void clock_output();

    Region region_;
    bool irq_enabled_ = false;
    bool irq_ = false;
    bool loop_ = false;
    std::uint16_t period_;  // CPU cycles per output step; the table's first entry at power-on
    std::uint16_t timer_ = 0;

    std::uint8_t address_register_ = 0;
    std::uint8_t length_register_ = 0;
    std::uint16_t address_ = 0xC000;
    std::uint16_t bytes_remaining_ = 0;
    bool buffer_full_ = false;
    std::uint8_t buffer_ = 0;
    Dma request_ = Dma::none;
    unsigned load_delay_ = 0;

    std::uint8_t level_ = 0;
    std::uint8_t shift_ = 0;
    std::uint8_t bits_remaining_ = 8;
    bool silent_ = true;
};

/*
 * Turns the mixer's value on every CPU cycle into samples at the caller's rate: each sample is the
 * mean of the cycles it spans (a box filter, with the cycle on a boundary split in proportion).
 */
class Resampler {
public:
    /* Output samples per second; 0, the start, turns sampling off. */
    void set_rate(double cpu_hz, double sample_hz);
    bool enabled() const { return step_ > 0.0; }

    /* The mixer's value for one more CPU cycle. */
    void add(float value);

    /* The samples made so far, which it forgets. */
    std::vector<float> take() { return std::exchange(samples_, {}); }

private:
    double step_ = 0.0;  // CPU cycles per sample
    double sum_ = 0.0;
    double filled_ = 0.0;  // cycles in sum_
    std::vector<float> samples_;
};

/*
 * The console's output filters, run on the samples: a first-order high-pass at 90 Hz and a
 * first-order low-pass at 14 kHz (the wiki's APU Mixer page, for the NES; the Famicom's is a
 * 37 Hz high-pass alone). The wiki gives the cut-off frequencies only: these are the usual
 * one-pole forms, run at the sample rate and not the CPU's.
 */
class OutputFilter {
public:
    void set_rate(double sample_hz);
    float process(float input);

private:
    double high_pass_k_ = 0.0;
    double low_pass_k_ = 0.0;
    double last_input_ = 0.0;
    double high_ = 0.0;
    double low_ = 0.0;
};

/*
 * The 2A03's sound unit as far as it is built (steps 7.1 on): the frame counter and the five
 * channels. It is clocked once per CPU cycle, after the cycle's bus access. As an IrqSource it is
 * the frame counter's interrupt and the DMC's.
 *
 * Registers: $4000-$400F the four channels, $4015 status and enables, $4017 the frame counter's
 * mode and interrupt inhibit, $4010-$4013 the DMC.
 */
class Apu final : public IrqSource {
public:
    /* The registers' addresses. */
    static constexpr std::uint16_t first_register = 0x4000;
    static constexpr std::uint16_t status_register = 0x4015;
    static constexpr std::uint16_t frame_counter_register = 0x4017;

    explicit Apu(Region region = Region::ntsc)
        : region_(region), noise_(region), dmc_(region) {}

    Region region() const { return region_; }

    /* A write to $4000-$4013, $4015 or $4017. */
    void write(std::uint16_t address, std::uint8_t value);

    /* A read of $4015: bits 0-3 are the length counters of pulse 1, pulse 2, the triangle and the
     * noise channel being nonzero, bit 4 the DMC having bytes left, bit 6 the frame interrupt flag
     * (which the read clears) and bit 7 the DMC's. Bit 5 is open bus, which the caller fills in. */
    std::uint8_t read_status();
    /* The same without clearing the flag. */
    std::uint8_t peek_status() const;

    /* Runs one CPU cycle. */
    void tick();

    /* The NTSC CPU's clock in Hz, and the PAL one's: 26.6017125 MHz by the wiki's definition,
     * divided by 16 (https://www.nesdev.org/wiki/Cycle_reference_chart). */
    static constexpr double cpu_hz = 39375000.0 / 22.0;
    static constexpr double pal_cpu_hz = 26601712.5 / 16.0;
    /* This APU's CPU clock in Hz, which the resampler runs from. */
    double clock_hz() const { return region_ == Region::pal ? pal_cpu_hz : cpu_hz; }

    /*
     * The mixer's output for channel levels (pulse 0-15 each, triangle and noise 0-15, DMC 0-127),
     * 0.0 to about 1.0, by the wiki's nonlinear formulas (https://www.nesdev.org/wiki/APU_Mixer),
     * which are tabulated: a level outside the ranges is not allowed.
     */
    static float mix(unsigned pulse_1, unsigned pulse_2, unsigned triangle, unsigned noise,
                     unsigned dmc);
    /* The mixer's output now. */
    float mix() const;

    /* Starts making samples at this rate (0 stops), one per `sample_hz`-th of a second of CPU
     * cycles run from now, kept until `take_samples`. */
    void set_sample_rate(unsigned sample_hz);
    /* The samples made since the last call, filtered. */
    std::vector<float> take_samples();

    bool irq_asserted() const override { return frame_irq_ || dmc_.irq(); }

    const Pulse& pulse(unsigned n) const { return pulse_[n]; }
    const Triangle& triangle() const { return triangle_; }
    const Noise& noise() const { return noise_; }
    const Dmc& dmc() const { return dmc_; }
    Dmc& dmc() { return dmc_; }
    /* The frame counter's CPU cycles since its last reset, for tests and a debugger. */
    std::uint32_t frame_cycle() const { return frame_cycle_; }

    /* Saves or loads the state (state.h). */
    void state(StateIo& io);

private:
    void clock_quarter_frame();
    void clock_half_frame();
    /* The length counters' half of a half-frame clock, and what makes the rest of it skip them. */
    void clock_lengths(bool early);
    void step_frame_counter();
    /* Whether the frame counter's cycle `cycle` clocks the half-frame units, and whether the next
     * tick does. */
    bool half_frame_at(std::uint32_t cycle) const;
    bool half_frame_next() const;

    Region region_;
    std::array<Pulse, 2> pulse_{Pulse(true), Pulse(false)};
    Triangle triangle_;
    Noise noise_;
    Dmc dmc_;
    Resampler resampler_;
    OutputFilter filter_;

    bool five_step_ = false;
    bool irq_inhibit_ = false;
    bool frame_irq_ = false;
    std::uint32_t frame_cycle_ = 0;  // CPU cycles since the counter last reset
    std::uint64_t cycles_ = 0;       // CPU cycles run: its parity says which half of an APU cycle
    /* A write of $4017 resets the counter some cycles later; 0 when none is waiting. */
    unsigned reset_delay_ = 0;
    unsigned sample_hz_ = 0;  // as set_sample_rate was last given
    bool pending_five_step_ = false;
    /* The length counters were clocked by a write's cycle ahead of this tick (see Apu::write). */
    bool lengths_clocked_ = false;
};

}  // namespace qnes

#endif

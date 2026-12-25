/* The APU: its frame counter, the pulse channels' units, and its registers on the CPU bus. */
#include <apu.h>
#include <console.h>

#include <cstdint>
#include <memory>

#include "test_common.h"

namespace {

using qnes::Apu;
using qnes::Pulse;

void tick(Apu& apu, unsigned cycles) {
    for (unsigned i = 0; i < cycles; ++i) {
        apu.tick();
    }
}

/* Pulse 1 enabled, with a long length counter (254), envelope on, period 0x100. */
void start_pulse_1(Apu& apu, std::uint8_t volume_byte = 0x00) {
    apu.write(0x4015, 0x01);
    apu.write(0x4000, volume_byte);
    apu.write(0x4001, 0x08);  // sweep off, and negate so that it never mutes
    apu.write(0x4002, 0x00);
    apu.write(0x4003, 0x09);  // length index 1 (254), period high 1
}

/* The frame counter */

TEST(four_step_quarter_frame_clocks_fall_at_7457_14913_22371_and_29829) {
    Apu apu;

    start_pulse_1(apu);  // envelope period 1 (V = 0): the decay level falls at each quarter clock
    CHECK(apu.pulse(0).envelope_decay() == 0);
    tick(apu, 7456);
    CHECK(apu.pulse(0).envelope_decay() == 0);
    tick(apu, 1);
    CHECK(apu.pulse(0).envelope_decay() == 15);  // the start flag: reload to 15
    tick(apu, 14913 - 7457 - 1);
    CHECK(apu.pulse(0).envelope_decay() == 15);
    tick(apu, 1);
    CHECK(apu.pulse(0).envelope_decay() == 14);
    tick(apu, 22371 - 14913 - 1);
    CHECK(apu.pulse(0).envelope_decay() == 14);
    tick(apu, 1);
    CHECK(apu.pulse(0).envelope_decay() == 13);
    tick(apu, 29829 - 22371 - 1);
    CHECK(apu.pulse(0).envelope_decay() == 13);
    tick(apu, 1);
    CHECK(apu.pulse(0).envelope_decay() == 12);
    return true;
}

TEST(four_step_half_frame_clocks_fall_at_14913_and_29829) {
    Apu apu;

    start_pulse_1(apu);
    CHECK(apu.pulse(0).length_counter() == 254);
    tick(apu, 14912);
    CHECK(apu.pulse(0).length_counter() == 254);
    tick(apu, 1);
    CHECK(apu.pulse(0).length_counter() == 253);
    tick(apu, 29828 - 14913);
    CHECK(apu.pulse(0).length_counter() == 253);
    tick(apu, 1);
    CHECK(apu.pulse(0).length_counter() == 252);
    return true;
}

TEST(the_four_step_sequence_repeats_every_29830_cycles) {
    Apu apu;

    start_pulse_1(apu);
    tick(apu, 29829);
    CHECK(apu.frame_cycle() == 29829);
    tick(apu, 1);
    CHECK(apu.frame_cycle() == 0);
    tick(apu, 14913);
    CHECK(apu.pulse(0).length_counter() == 254 - 2 - 1);  // the half clocks of both frames
    return true;
}

TEST(the_frame_interrupt_flag_is_set_at_29828_29829_and_29830) {
    Apu apu;

    tick(apu, 29827);
    CHECK(!apu.irq_asserted());
    tick(apu, 1);
    CHECK(apu.irq_asserted());
    CHECK(apu.peek_status() == 0x40);
    tick(apu, 5);
    CHECK(apu.irq_asserted());  // a level: it stays until read or inhibited
    return true;
}

TEST(a_status_read_clears_the_flag_but_the_flag_is_set_again_over_the_next_two_cycles) {
    Apu apu;

    tick(apu, 29828);
    CHECK(apu.read_status() == 0x40);
    CHECK(!apu.irq_asserted());
    tick(apu, 1);
    CHECK(apu.irq_asserted());  // 29829 sets it again, and 29830 once more
    CHECK(apu.read_status() == 0x40);
    tick(apu, 1);
    CHECK(apu.irq_asserted());
    CHECK(apu.read_status() == 0x40);
    tick(apu, 1);
    CHECK(!apu.irq_asserted());  // the counter wrapped: no more until the next frame
    return true;
}

TEST(peeking_at_the_status_does_not_clear_the_flag) {
    Apu apu;

    tick(apu, 29900);
    CHECK(apu.peek_status() == 0x40 && apu.peek_status() == 0x40 && apu.irq_asserted());
    return true;
}

TEST(inhibit_stops_the_flag_and_clears_it) {
    Apu apu;

    tick(apu, 29900);
    CHECK(apu.irq_asserted());
    apu.write(0x4017, 0x40);
    CHECK(!apu.irq_asserted());  // at once, not after the 3 or 4 cycles
    tick(apu, 70000);
    CHECK(!apu.irq_asserted());
    apu.write(0x4017, 0x00);
    tick(apu, 29830 + 8);
    CHECK(apu.irq_asserted());
    return true;
}

TEST(the_flag_comes_again_every_frame_once_acknowledged) {
    Apu apu;

    tick(apu, 29900);
    (void)apu.read_status();
    tick(apu, 29830 - 29900 % 29830 + 29830 - 70);  // to just before the second frame's flag
    (void)apu.read_status();
    CHECK(!apu.irq_asserted());
    tick(apu, 200);
    CHECK(apu.irq_asserted());
    return true;
}

TEST(five_step_mode_has_no_flag_and_clocks_at_7457_14913_22371_and_37281) {
    Apu apu;

    start_pulse_1(apu);
    apu.write(0x4017, 0x80);
    tick(apu, 3);  // the write's delay, and the clocks it makes at once
    CHECK(apu.pulse(0).length_counter() == 253);  // a half-frame clock
    CHECK(apu.pulse(0).envelope_decay() == 15);   // and a quarter one: the start flag
    tick(apu, 7457);
    CHECK(apu.pulse(0).envelope_decay() == 14);
    tick(apu, 14913 - 7457);
    CHECK(apu.pulse(0).length_counter() == 252);
    tick(apu, 29829 - 14913);  // where the 4-step mode would clock again
    CHECK(apu.pulse(0).length_counter() == 252 && !apu.irq_asserted());
    tick(apu, 37281 - 29829 - 1);
    CHECK(apu.pulse(0).length_counter() == 252);
    tick(apu, 1);
    CHECK(apu.pulse(0).length_counter() == 251);
    tick(apu, 1000);
    CHECK(!apu.irq_asserted());
    return true;
}

TEST(in_five_step_mode_the_sequence_is_37282_cycles) {
    Apu apu;

    apu.write(0x4017, 0x80);
    tick(apu, 3);
    tick(apu, 37281);
    CHECK(apu.frame_cycle() == 37281);
    tick(apu, 1);
    CHECK(apu.frame_cycle() == 0);
    return true;
}

TEST(a_4017_write_resets_the_counter_3_or_4_cycles_later_by_parity) {
    for (unsigned lead : {10U, 11U}) {
        Apu apu;

        tick(apu, lead);
        apu.write(0x4017, 0x00);
        const unsigned delay = lead % 2 == 0 ? 3 : 4;

        tick(apu, delay - 1);
        CHECK(apu.frame_cycle() == lead + delay - 1);
        tick(apu, 1);
        CHECK(apu.frame_cycle() == 0);
        tick(apu, 5);
        CHECK(apu.frame_cycle() == 5);
    }
    return true;
}

TEST(a_4017_write_with_bit_7_clocks_both_units_at_the_reset) {
    Apu apu;

    start_pulse_1(apu);
    apu.write(0x4017, 0x80);
    tick(apu, 2);
    CHECK(apu.pulse(0).length_counter() == 254);
    tick(apu, 1);
    CHECK(apu.pulse(0).length_counter() == 253);
    return true;
}

/* The pulse channels */

/* PAL: the wiki's APU Frame Counter steps (4156, 8313, 12469, 16626 and 16627 APU cycles) in CPU cycles. */
TEST(pal_four_step_quarter_and_half_clocks_fall_at_8313_16627_24939_and_33253) {
    Apu apu(qnes::Region::pal);

    start_pulse_1(apu);
    tick(apu, 8312);
    CHECK(apu.pulse(0).envelope_decay() == 0 && apu.pulse(0).length_counter() == 254);
    tick(apu, 1);
    CHECK(apu.pulse(0).envelope_decay() == 15 && apu.pulse(0).length_counter() == 254);  // quarter
    tick(apu, 16627 - 8313 - 1);
    CHECK(apu.pulse(0).envelope_decay() == 15);
    tick(apu, 1);
    CHECK(apu.pulse(0).envelope_decay() == 14 && apu.pulse(0).length_counter() == 253);  // both
    tick(apu, 24939 - 16627 - 1);
    CHECK(apu.pulse(0).envelope_decay() == 14);
    tick(apu, 1);
    CHECK(apu.pulse(0).envelope_decay() == 13 && apu.pulse(0).length_counter() == 253);  // quarter
    tick(apu, 33253 - 24939 - 1);
    CHECK(apu.pulse(0).envelope_decay() == 13);
    tick(apu, 1);
    CHECK(apu.pulse(0).envelope_decay() == 12 && apu.pulse(0).length_counter() == 252);  // both
    return true;
}

/* The flag from 33252, and the sequence wraps at 33254: the wiki's "every 33254 CPU cycles". */
TEST(the_pal_frame_interrupt_flag_is_set_at_33252_and_the_sequence_is_33254_cycles) {
    Apu apu(qnes::Region::pal);

    tick(apu, 33251);
    CHECK(!apu.irq_asserted());
    tick(apu, 1);
    CHECK(apu.irq_asserted());
    tick(apu, 2);
    CHECK(apu.frame_cycle() == 0);
    tick(apu, 33254);
    CHECK(apu.frame_cycle() == 0);
    return true;
}

TEST(the_pal_five_step_sequence_clocks_at_41565_and_wraps_at_41566_with_no_flag) {
    Apu apu(qnes::Region::pal);

    start_pulse_1(apu);
    apu.write(0x4017, 0x80);
    tick(apu, 3);  // the write's delay, and the clocks it makes at once
    CHECK(apu.pulse(0).length_counter() == 253);
    tick(apu, 33253);  // where the 4-step mode would clock: the first two half clocks come at 16627
    CHECK(apu.pulse(0).length_counter() == 252 && !apu.irq_asserted());
    tick(apu, 41565 - 33253 - 1);
    CHECK(apu.pulse(0).length_counter() == 252);
    tick(apu, 1);
    CHECK(apu.pulse(0).length_counter() == 251);
    CHECK(apu.frame_cycle() == 41565);
    tick(apu, 1);
    CHECK(apu.frame_cycle() == 0 && !apu.irq_asserted());
    return true;
}

TEST(the_length_table_has_the_wikis_32_entries) {
    const std::uint8_t expected[32] = {10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60,
                                       10, 14,  12, 26, 14, 12, 16, 24, 18,  48, 20,
                                       96, 22,  192, 24, 72, 26, 16, 28, 32,  30};

    for (unsigned i = 0; i < 32; ++i) {
        Apu apu;

        apu.write(0x4015, 0x01);
        apu.write(0x4003, static_cast<std::uint8_t>(i << 3));
        CHECK(apu.pulse(0).length_counter() == expected[i]);
        apu.write(0x4015, 0x02);
        apu.write(0x4007, static_cast<std::uint8_t>(i << 3));
        CHECK(apu.pulse(1).length_counter() == expected[i]);
    }
    return true;
}

TEST(a_disabled_channel_ignores_its_length_load_and_a_cleared_enable_empties_it) {
    Apu apu;

    apu.write(0x4003, 0x08);  // not enabled yet
    CHECK(apu.pulse(0).length_counter() == 0 && apu.peek_status() == 0);
    apu.write(0x4015, 0x01);
    CHECK(apu.pulse(0).length_counter() == 0);  // enabling does not load
    apu.write(0x4003, 0x08);
    CHECK(apu.pulse(0).length_counter() == 254 && apu.peek_status() == 0x01);
    apu.write(0x4015, 0x00);
    CHECK(apu.pulse(0).length_counter() == 0 && apu.peek_status() == 0);
    apu.write(0x4015, 0x01);
    CHECK(apu.pulse(0).length_counter() == 0);  // it is not given back
    return true;
}

TEST(the_status_bits_follow_each_channels_length_counter) {
    Apu apu;

    apu.write(0x4015, 0x03);
    apu.write(0x4003, 0x08);
    CHECK(apu.peek_status() == 0x01);
    apu.write(0x4007, 0x08);
    CHECK(apu.peek_status() == 0x03);
    apu.write(0x4015, 0x01);
    CHECK(apu.peek_status() == 0x01);
    return true;
}

TEST(the_halt_flag_stops_the_length_counter) {
    Apu apu;

    start_pulse_1(apu, 0x20);  // halt, which is also the envelope's loop
    tick(apu, 40000);
    CHECK(apu.pulse(0).length_counter() == 254);
    apu.write(0x4000, 0x00);
    tick(apu, 29830);
    CHECK(apu.pulse(0).length_counter() < 254);
    return true;
}

/* A write of a channel's halt flag or length load in the cycle in which the frame counter clocks
 * the lengths takes effect after the clock (blargg's pal_apu_tests 10.len_halt_timing and
 * 11.len_reload_timing). `offset` is the write's cycle relative to the clock's: the clock is made
 * by the tick that brings the counter to `clock_at`, which the write one cycle ahead of it (offset
 * 0) comes before. */
struct LengthChannel {
    std::uint16_t base;
    std::uint8_t halt_bit;
    unsigned enable_bit;
};

constexpr LengthChannel length_channels[] = {
    {0x4000, 0x20, 0x01}, {0x4004, 0x20, 0x02}, {0x4008, 0x80, 0x04}, {0x400C, 0x20, 0x08}};

unsigned length_of(const Apu& apu, unsigned channel) {
    switch (channel) {
    case 0:
        return apu.pulse(0).length_counter();
    case 1:
        return apu.pulse(1).length_counter();
    case 2:
        return apu.triangle().length_counter();
    default:
        return apu.noise().length_counter();
    }
}

void tick_to(Apu& apu, std::uint32_t frame_cycle) {
    while (apu.frame_cycle() != frame_cycle) {
        apu.tick();
    }
}

/* Runs to the cycle `offset` cycles from the write that comes just before the clock at
 * `clock_at`, writes, and runs past the clock. */
template <typename Write>
void write_around_clock(Apu& apu, std::uint32_t clock_at, int offset, Write write) {
    tick_to(apu, static_cast<std::uint32_t>(static_cast<int>(clock_at) - 1 + offset));
    write();
    tick(apu, static_cast<unsigned>(2 - offset));  // to two cycles past the clock
}

struct ClockedFrame {
    qnes::Region region;
    std::uint32_t clock_at;  // the half-frame clock of the four-step sequence
    std::uint32_t five_step_clock_at;
};

constexpr ClockedFrame clocked_frames[] = {
    {qnes::Region::ntsc, 14913, 37281}, {qnes::Region::pal, 16627, 41565}};

TEST(a_halt_written_before_the_length_clock_stops_it_and_one_written_in_or_after_its_cycle_does_not) {
    for (const ClockedFrame& frame : clocked_frames) {
        for (unsigned channel = 0; channel < 4; ++channel) {
            const LengthChannel& c = length_channels[channel];
            const int offsets[] = {-1, 0, 1};
            const unsigned halted_lengths[] = {6, 5, 5};  // a clock takes 6 to 5
            for (unsigned i = 0; i < 3; ++i) {
                Apu apu(frame.region);
                apu.write(0x4015, 0x0F);
                apu.write(static_cast<std::uint16_t>(c.base + 3), 0x38);  // index 7: 6
                write_around_clock(apu, frame.clock_at, offsets[i], [&] {
                    apu.write(c.base, c.halt_bit);
                });
                CHECK(length_of(apu, channel) == halted_lengths[i]);
            }
            /* A halt cleared in the cycle of the clock does not let it through; one cleared before
             * it does. */
            const unsigned freed_lengths[] = {5, 6, 6};
            for (unsigned i = 0; i < 3; ++i) {
                Apu apu(frame.region);
                apu.write(0x4015, 0x0F);
                apu.write(c.base, c.halt_bit);
                apu.write(static_cast<std::uint16_t>(c.base + 3), 0x38);
                write_around_clock(apu, frame.clock_at, offsets[i], [&] {
                    apu.write(c.base, 0x00);
                });
                CHECK(length_of(apu, channel) == freed_lengths[i]);
            }
        }
    }
    return true;
}

TEST(a_length_load_in_the_cycle_of_the_clock_is_ignored_if_the_clock_changed_the_counter) {
    for (const ClockedFrame& frame : clocked_frames) {
        for (unsigned channel = 0; channel < 4; ++channel) {
            const LengthChannel& c = length_channels[channel];
            const std::uint16_t reg3 = static_cast<std::uint16_t>(c.base + 3);
            const int offsets[] = {-1, 0, 1};
            /* Counter 6 and a load of 2: before the clock the load is clocked (1), in its cycle it
             * is ignored (the counter is just clocked: 5), after it it stands (2). */
            const unsigned loaded[] = {1, 5, 2};
            /* Counter 0: the clock changes nothing, so a load in its cycle is taken (2); before it,
             * the load is clocked (1). */
            const unsigned loaded_from_zero[] = {1, 2, 2};
            for (unsigned i = 0; i < 3; ++i) {
                Apu apu(frame.region);
                apu.write(0x4015, 0x0F);
                apu.write(reg3, 0x38);
                write_around_clock(apu, frame.clock_at, offsets[i], [&] {
                    apu.write(reg3, 0x18);  // index 3: 2
                });
                CHECK(length_of(apu, channel) == loaded[i]);

                Apu from_zero(frame.region);
                from_zero.write(0x4015, 0x0F);
                write_around_clock(from_zero, frame.clock_at, offsets[i], [&] {
                    from_zero.write(reg3, 0x18);
                });
                CHECK(length_of(from_zero, channel) == loaded_from_zero[i]);
            }
        }
    }
    return true;
}

TEST(a_write_in_a_length_clocks_cycle_does_not_block_the_next_cycles_load) {
    for (const ClockedFrame& frame : clocked_frames) {
        Apu apu(frame.region);
        apu.write(0x4015, 0x01);
        apu.write(0x4003, 0x38);
        write_around_clock(apu, frame.clock_at, 0, [&] { apu.write(0x4003, 0x18); });
        CHECK(apu.pulse(0).length_counter() == 5);
        apu.write(0x4003, 0x18);
        CHECK(apu.pulse(0).length_counter() == 2);
    }
    return true;
}

TEST(the_five_step_sequences_length_clock_orders_writes_the_same_way) {
    for (const ClockedFrame& frame : clocked_frames) {
        Apu apu(frame.region);
        apu.write(0x4015, 0x01);
        apu.write(0x4017, 0x80);
        tick(apu, 5);  // past the reset, which clocks once
        apu.write(0x4003, 0x38);
        /* The counter is clocked at the sequence's second step (6 to 5) and again at its last
         * (4); the load in that cycle is ignored. */
        write_around_clock(apu, frame.five_step_clock_at, 0, [&] { apu.write(0x4003, 0x18); });
        CHECK(apu.pulse(0).length_counter() == 4);
    }
    return true;
}

TEST(the_length_counter_stops_at_zero) {
    Apu apu;

    apu.write(0x4015, 0x01);
    apu.write(0x4003, 0x18);  // index 3: 2
    tick(apu, 29830 * 3);
    CHECK(apu.pulse(0).length_counter() == 0);
    CHECK(apu.peek_status() == (0x40 | 0));
    return true;
}

TEST(constant_volume_is_the_output_and_the_envelope_decays_otherwise) {
    Pulse pulse(true);

    pulse.set_enabled(true);
    pulse.write(0, 0xBF);  // duty 2, halt, constant volume, V = 15
    pulse.write(1, 0x08);
    pulse.write(2, 0x00);
    pulse.write(3, 0x09);  // period 0x100
    CHECK(pulse.output() == 0);  // duty 2 begins at entry 0, a low one
    pulse.clock_timer();  // the timer starts at 0: the first clock steps to entry 7, a high one
    CHECK(pulse.output() == 15);
    pulse.write(0, 0xAA);  // duty 2, halt, no constant volume, V = 10: the decay level
    pulse.clock_quarter_frame();  // the start flag set by the $4003 write: the level is 15
    pulse.write(3, 0x09);         // restarts the sequencer at entry 0
    pulse.clock_quarter_frame();
    for (unsigned i = 0; i < 0x101; ++i) {
        pulse.clock_timer();  // the timer runs 0x100 down, then the step to entry 7
    }
    CHECK(pulse.envelope_decay() == 15 && pulse.output() == 15);
    for (unsigned i = 0; i < 11; ++i) {
        pulse.clock_quarter_frame();  // the divider has period 11
    }
    CHECK(pulse.envelope_decay() == 14 && pulse.output() == 14);
    return true;
}

TEST(the_envelope_loops_to_15_with_the_halt_flag_and_stops_at_0_without) {
    Pulse looping(true);
    Pulse stopping(true);

    for (Pulse* pulse : {&looping, &stopping}) {
        pulse->set_enabled(true);
        pulse->write(0, pulse == &looping ? 0x20 : 0x00);  // V = 0: a step each quarter clock
        pulse->write(3, 0x08);
        pulse->clock_quarter_frame();  // start
    }
    for (unsigned i = 0; i < 15; ++i) {
        looping.clock_quarter_frame();
        stopping.clock_quarter_frame();
    }
    CHECK(looping.envelope_decay() == 0 && stopping.envelope_decay() == 0);
    looping.clock_quarter_frame();
    stopping.clock_quarter_frame();
    CHECK(looping.envelope_decay() == 15);
    CHECK(stopping.envelope_decay() == 0);
    return true;
}

TEST(a_write_to_the_high_period_register_restarts_the_envelope) {
    Pulse pulse(true);

    pulse.set_enabled(true);
    pulse.write(0, 0x03);
    pulse.write(3, 0x08);
    pulse.clock_quarter_frame();
    for (unsigned i = 0; i < 4; ++i) {
        pulse.clock_quarter_frame();
    }
    CHECK(pulse.envelope_decay() == 14);
    pulse.write(3, 0x08);
    pulse.clock_quarter_frame();
    CHECK(pulse.envelope_decay() == 15);
    return true;
}

/* The waveform: the sequencer reads the stored table from entry 0, then 7 down to 1. */
TEST(the_duty_waveforms_come_out_as_the_wiki_gives_them) {
    const std::uint8_t waveform[4][8] = {{0, 1, 0, 0, 0, 0, 0, 0},
                                         {0, 1, 1, 0, 0, 0, 0, 0},
                                         {0, 1, 1, 1, 1, 0, 0, 0},
                                         {1, 0, 0, 1, 1, 1, 1, 1}};

    for (unsigned duty = 0; duty < 4; ++duty) {
        Pulse pulse(true);

        pulse.set_enabled(true);
        pulse.write(0, static_cast<std::uint8_t>((duty << 6) | 0x30 | 0x0F));  // halt, constant 15
        pulse.write(1, 0x08);
        pulse.write(2, 0x10);  // period 16
        pulse.write(3, 0x08);
        for (unsigned step = 0; step < 8; ++step) {
            /* The timer starts at 0, so the first step comes at once; the rest take 16 + 1. */
            for (unsigned i = 0; i < (step == 0 ? 0U : step == 1 ? 1U : 17U); ++i) {
                pulse.clock_timer();
            }
            CHECK((pulse.output() != 0) == (waveform[duty][step] != 0));
        }
    }
    return true;
}

TEST(the_sequencer_steps_every_period_plus_1_apu_cycles) {
    Apu apu;

    apu.write(0x4015, 0x01);
    apu.write(0x4000, 0x3F);  // duty 0, halt, constant 15
    apu.write(0x4001, 0x08);
    apu.write(0x4002, 0x08);  // period 8
    apu.write(0x4003, 0x08);
    unsigned high_run = 0;
    unsigned longest = 0;

    for (unsigned cycle = 0; cycle < 400; ++cycle) {
        apu.tick();
        if (apu.pulse(0).output() != 0) {
            ++high_run;
            longest = high_run > longest ? high_run : longest;
        } else {
            high_run = 0;
        }
    }
    CHECK(longest == 2 * (8 + 1));  // the one high entry lasts 9 APU cycles, 18 CPU cycles
    return true;
}

TEST(a_period_under_8_silences_the_channel) {
    Pulse pulse(true);

    pulse.set_enabled(true);
    pulse.write(0, 0xBF);
    pulse.write(1, 0x08);
    pulse.write(2, 0x07);
    pulse.write(3, 0x08);
    for (unsigned i = 0; i < 100; ++i) {
        pulse.clock_timer();
        CHECK(pulse.output() == 0);
    }
    pulse.write(2, 0x08);
    bool heard = false;

    for (unsigned i = 0; i < 100; ++i) {
        pulse.clock_timer();
        heard = heard || pulse.output() != 0;
    }
    CHECK(heard);
    return true;
}

/* The sweep */

TEST(negate_adds_the_ones_complement_on_pulse_1_and_the_twos_complement_on_pulse_2) {
    Pulse one(true);
    Pulse two(false);

    for (Pulse* pulse : {&one, &two}) {
        pulse->set_enabled(true);
        pulse->write(0, 0x3F);
        pulse->write(1, 0x89);  // enabled, period 0, negate, shift 1
        pulse->write(2, 0x00);
        pulse->write(3, 0x09);  // period 0x100
        pulse->clock_half_frame();
    }
    CHECK(one.period() == 0x100 - 0x80 - 1);
    CHECK(two.period() == 0x100 - 0x80);
    return true;
}

TEST(a_sweep_that_adds_raises_the_period_by_period_shifted) {
    Pulse pulse(true);

    pulse.set_enabled(true);
    pulse.write(0, 0x3F);
    pulse.write(1, 0x82);  // enabled, add, shift 2
    pulse.write(2, 0x00);
    pulse.write(3, 0x09);  // 0x100
    pulse.clock_half_frame();
    CHECK(pulse.period() == 0x140);
    return true;
}

TEST(the_sweep_divider_runs_period_plus_1_half_frames_and_reloads_on_a_write) {
    Pulse pulse(true);

    pulse.set_enabled(true);
    pulse.write(0, 0x3F);
    pulse.write(1, 0xA2);  // enabled, divider period 2, add, shift 2
    pulse.write(2, 0x00);
    pulse.write(3, 0x09);
    pulse.clock_half_frame();  // the divider is 0: the period changes, and the divider loads 2
    CHECK(pulse.period() == 0x140);
    pulse.clock_half_frame();  // 1
    pulse.clock_half_frame();  // 0
    CHECK(pulse.period() == 0x140);
    pulse.clock_half_frame();  // at 0 again: the period changes by the new period shifted
    CHECK(pulse.period() == 0x140 + (0x140 >> 2));
    return true;
}

TEST(a_shift_of_0_or_a_disabled_sweep_never_changes_the_period) {
    Pulse zero(true);
    Pulse off(true);

    for (Pulse* pulse : {&zero, &off}) {
        pulse->set_enabled(true);
        pulse->write(0, 0x3F);
        pulse->write(1, pulse == &zero ? 0x80 : 0x02);  // enabled with shift 0; disabled
        pulse->write(2, 0x00);
        pulse->write(3, 0x09);
        for (unsigned i = 0; i < 5; ++i) {
            pulse->clock_half_frame();
        }
        CHECK(pulse->period() == 0x100);
    }
    return true;
}

TEST(a_target_above_7ff_silences_the_channel_and_blocks_the_update) {
    Pulse pulse(true);

    pulse.set_enabled(true);
    pulse.write(0, 0xBF);
    pulse.write(1, 0x80);  // enabled, add, shift 0: the target is twice the period
    pulse.write(2, 0x00);
    pulse.write(3, 0x0D);  // 0x500: target 0xA00
    for (unsigned i = 0; i < 300; ++i) {
        pulse.clock_timer();
        CHECK(pulse.output() == 0);
    }
    pulse.clock_half_frame();
    pulse.clock_half_frame();
    CHECK(pulse.period() == 0x500);
    return true;
}

TEST(a_sweep_write_reloads_the_divider_at_the_next_half_frame) {
    Pulse pulse(true);

    pulse.set_enabled(true);
    pulse.write(0, 0x3F);
    pulse.write(1, 0xB2);  // enabled, divider period 3, add, shift 2
    pulse.write(2, 0x00);
    pulse.write(3, 0x09);
    pulse.clock_half_frame();  // changes the period and loads the divider with 3
    pulse.clock_half_frame();  // 2
    CHECK(pulse.period() == 0x140);
    pulse.write(1, 0xB2);      // again: the reload flag is set, though the divider is not 0
    pulse.clock_half_frame();  // reloads (no change)
    pulse.clock_half_frame();  // 2
    pulse.clock_half_frame();  // 1
    pulse.clock_half_frame();  // 0
    CHECK(pulse.period() == 0x140);
    pulse.clock_half_frame();  // at 0
    CHECK(pulse.period() > 0x140);
    return true;
}

TEST(a_target_of_exactly_800_silences_but_7ff_does_not) {
    for (unsigned period : {0x3FFU, 0x400U}) {
        Pulse pulse(true);

        pulse.set_enabled(true);
        pulse.write(0, 0xBF);  // duty 2, halt, constant volume 15
        pulse.write(1, 0x00);  // add, shift 0: the target is twice the period
        pulse.write(2, static_cast<std::uint8_t>(period & 0xFF));
        pulse.write(3, static_cast<std::uint8_t>(0x08 | (period >> 8)));
        pulse.clock_timer();  // to entry 7 of duty 2, a high one
        CHECK((pulse.output() != 0) == (period == 0x3FF));
    }
    return true;
}

TEST(a_length_counter_of_zero_silences_the_channel) {
    Pulse pulse(true);

    pulse.set_enabled(true);
    pulse.write(0, 0xBF);
    pulse.write(1, 0x08);
    pulse.write(2, 0x20);
    pulse.write(3, 0x18);  // length 2
    pulse.clock_timer();
    CHECK(pulse.output() == 15);
    pulse.set_enabled(false);
    CHECK(pulse.output() == 0);
    return true;
}

TEST(a_period_high_write_restarts_the_sequencer_and_the_envelope_divider) {
    Pulse pulse(true);

    pulse.set_enabled(true);
    pulse.write(0, 0x93);  // duty 2, constant volume 3
    pulse.write(1, 0x08);
    pulse.write(2, 0x20);
    pulse.write(3, 0x08);
    pulse.clock_timer();  // entry 7 of duty 2
    CHECK(pulse.output() == 3);
    pulse.write(3, 0x08);  // back to entry 0, a low one
    CHECK(pulse.output() == 0);
    pulse.write(0, 0x83);  // the envelope, V = 3: the divider counts 4
    pulse.clock_quarter_frame();  // the start flag: decay 15, the divider loads 3
    for (unsigned i = 0; i < 3; ++i) {
        pulse.clock_quarter_frame();
        CHECK(pulse.envelope_decay() == 15);
    }
    pulse.clock_quarter_frame();
    CHECK(pulse.envelope_decay() == 14);
    return true;
}

/* The triangle */

/* Triangle enabled, control clear, linear reload value 'linear', period 'period'. */
void start_triangle(Apu& apu, std::uint8_t linear, unsigned period, std::uint8_t control = 0) {
    apu.write(0x4015, 0x04);
    apu.write(0x4008, static_cast<std::uint8_t>(control | linear));
    apu.write(0x400A, static_cast<std::uint8_t>(period & 0xFF));
    apu.write(0x400B, static_cast<std::uint8_t>(0x08 | (period >> 8)));  // length index 1: 254
}

TEST(the_triangle_steps_through_its_32_values_one_per_period_plus_1_cpu_cycles) {
    Apu apu;

    start_triangle(apu, 0x7F, 3, 0x80);  // control set: the reload flag stays up
    apu.write(0x4017, 0x80);             // the 5-step reset clocks the linear counter
    tick(apu, 4);
    CHECK(apu.triangle().linear_counter() == 0x7F);
    const std::uint8_t expected[32] = {15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0,
                                       0,  1,  2,  3,  4,  5,  6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    unsigned guard = 0;

    while (apu.triangle().output() == 15 && ++guard < 100) {
        apu.tick();  // to the first step, which is the cycle the timer first reaches 0
    }
    for (unsigned k = 0; k < 64; ++k) {
        CHECK(apu.triangle().output() == expected[(1 + k) % 32]);
        tick(apu, 4);  // period 3 + 1
    }
    return true;
}

TEST(the_triangle_stops_when_the_linear_counter_is_zero_and_holds_its_step) {
    Apu apu;

    start_triangle(apu, 0, 0);  // reload value 0
    tick(apu, 7457);            // the first quarter-frame clock reloads the counter with 0
    const std::uint8_t held = apu.triangle().output();

    CHECK(apu.triangle().linear_counter() == 0);
    tick(apu, 100);
    CHECK(apu.triangle().output() == held);
    return true;
}

TEST(the_triangle_stops_when_the_length_counter_is_zero) {
    Apu apu;

    start_triangle(apu, 0x7F, 0);
    apu.write(0x4015, 0x00);  // empties the length counter
    tick(apu, 7457);          // the linear counter has a value now
    const std::uint8_t held = apu.triangle().output();

    CHECK(apu.triangle().linear_counter() == 0x7F);
    tick(apu, 100);
    CHECK(apu.triangle().output() == held);
    return true;
}

TEST(the_linear_counter_reloads_then_counts_down_a_quarter_frame_at_a_time) {
    Apu apu;

    start_triangle(apu, 5, 0x100);
    tick(apu, 7457);
    CHECK(apu.triangle().linear_counter() == 5);
    tick(apu, 14913 - 7457);
    CHECK(apu.triangle().linear_counter() == 4);
    tick(apu, 22371 - 14913);
    CHECK(apu.triangle().linear_counter() == 3);
    return true;
}

TEST(the_linear_counter_stops_at_zero_without_wrapping) {
    Apu apu;

    start_triangle(apu, 1, 0x100);
    tick(apu, 7457);
    CHECK(apu.triangle().linear_counter() == 1);
    tick(apu, 14913 - 7457);
    CHECK(apu.triangle().linear_counter() == 0);
    tick(apu, 22371 - 14913);
    CHECK(apu.triangle().linear_counter() == 0);
    tick(apu, 29829 - 22371);
    CHECK(apu.triangle().linear_counter() == 0);
    return true;
}

TEST(the_reload_flag_stays_set_while_control_is_set_and_clears_when_it_is_not) {
    Apu control;
    Apu plain;

    start_triangle(control, 5, 0x100, 0x80);
    start_triangle(plain, 5, 0x100, 0x00);
    tick(control, 29829);
    tick(plain, 29829);
    CHECK(control.triangle().linear_counter() == 5);  // reloaded at every quarter clock
    CHECK(plain.triangle().linear_counter() == 2);    // 5, 4, 3, 2 over four clocks
    return true;
}

TEST(the_control_flag_halts_the_triangles_length_counter) {
    Apu apu;

    start_triangle(apu, 5, 0x100, 0x80);
    tick(apu, 40000);
    CHECK(apu.triangle().length_counter() == 254);
    apu.write(0x4008, 0x05);
    tick(apu, 29830);
    CHECK(apu.triangle().length_counter() < 254);
    return true;
}

TEST(a_triangle_period_write_sets_both_halves_and_the_reload_flag) {
    Apu apu;

    apu.write(0x4015, 0x04);
    apu.write(0x4008, 0x03);
    apu.write(0x400A, 0x34);
    apu.write(0x400B, 0x0A);  // length index 1, period high 2
    CHECK(apu.triangle().period() == 0x234);
    apu.write(0x400B, 0x0F);  // period high 7
    CHECK(apu.triangle().period() == 0x734);
    CHECK(apu.triangle().length_counter() == 254);
    tick(apu, 7457);
    CHECK(apu.triangle().linear_counter() == 3);
    return true;
}

TEST(a_disabled_triangle_ignores_its_length_load) {
    Apu apu;

    apu.write(0x400B, 0x08);
    CHECK(apu.triangle().length_counter() == 0 && apu.peek_status() == 0);
    apu.write(0x4015, 0x04);
    apu.write(0x400B, 0x08);
    CHECK(apu.peek_status() == 0x04);
    apu.write(0x4015, 0x00);
    CHECK(apu.peek_status() == 0);
    return true;
}

/* The noise channel */

/* The shift register stepped by hand: feedback is bit 0 xor bit 1 (bit 6 in short mode). */
unsigned next_shift(unsigned shift, bool short_mode) {
    const unsigned feedback = (shift ^ (shift >> (short_mode ? 6 : 1))) & 1U;

    return (shift >> 1) | (feedback << 14);
}

TEST(the_noise_shift_register_starts_at_1_and_follows_the_long_sequence) {
    Apu apu;

    apu.write(0x4015, 0x08);
    apu.write(0x400E, 0x00);  // period 4
    CHECK(apu.noise().shift_register() == 1);
    unsigned expected = 1;

    for (unsigned i = 0; i < 40; ++i) {
        tick(apu, 4);
        expected = next_shift(expected, false);
        CHECK(apu.noise().shift_register() == expected);
    }
    return true;
}

TEST(the_noise_short_mode_taps_bit_6) {
    Apu apu;

    apu.write(0x400E, 0x80);
    unsigned expected = 1;

    for (unsigned i = 0; i < 100; ++i) {
        tick(apu, 4);
        expected = next_shift(expected, true);
        CHECK(apu.noise().shift_register() == expected);
    }
    return true;
}

TEST(the_noise_long_sequence_has_32767_steps) {
    unsigned shift = 1;
    unsigned steps = 0;

    do {
        shift = next_shift(shift, false);
        ++steps;
    } while (shift != 1);
    CHECK(steps == 32767);
    return true;
}

TEST(the_noise_period_table_gives_the_cycles_between_shifts) {
    const unsigned periods[16] = {4,   8,   16,  32,  64,  96,   128,  160,
                                  202, 254, 380, 508, 762, 1016, 2034, 4068};

    for (unsigned index = 0; index < 16; ++index) {
        Apu apu;

        apu.write(0x400E, static_cast<std::uint8_t>(index));
        tick(apu, 1);  // the timer starts at 0: the first shift is at once
        CHECK(apu.noise().shift_register() != 1);
        const unsigned after_first = apu.noise().shift_register();

        tick(apu, periods[index] - 1);
        CHECK(apu.noise().shift_register() == after_first);
        tick(apu, 1);
        CHECK(apu.noise().shift_register() != after_first);
    }
    return true;
}

/* The wiki's PAL column of the APU Noise table. */
TEST(the_pal_noise_period_table_gives_the_cycles_between_shifts) {
    const unsigned periods[16] = {4,   8,   14,  30,  60,  88,   118,  148,
                                  188, 236, 354, 472, 708, 944,  1890, 3778};

    for (unsigned index = 0; index < 16; ++index) {
        Apu apu(qnes::Region::pal);

        apu.write(0x400E, static_cast<std::uint8_t>(index));
        tick(apu, 1);
        const unsigned after_first = apu.noise().shift_register();

        CHECK(after_first != 1);
        tick(apu, periods[index] - 1);
        CHECK(apu.noise().shift_register() == after_first);
        tick(apu, 1);
        CHECK(apu.noise().shift_register() != after_first);
    }
    return true;
}

TEST(the_noise_output_is_zero_when_bit_0_is_set_or_the_length_is_zero) {
    Apu apu;

    apu.write(0x4015, 0x08);
    apu.write(0x400C, 0x3F);  // halt, constant volume 15
    apu.write(0x400E, 0x00);
    apu.write(0x400F, 0x08);
    bool saw_high = false;
    bool saw_low = false;

    for (unsigned i = 0; i < 400; ++i) {
        apu.tick();
        const bool bit0 = (apu.noise().shift_register() & 1U) != 0;

        CHECK(apu.noise().output() == (bit0 ? 0 : 15));
        saw_high = saw_high || !bit0;
        saw_low = saw_low || bit0;
    }
    CHECK(saw_high && saw_low);
    apu.write(0x4015, 0x00);
    for (unsigned i = 0; i < 100; ++i) {
        apu.tick();
        CHECK(apu.noise().output() == 0);
    }
    return true;
}

TEST(the_noise_envelope_works_like_the_pulses) {
    Apu apu;

    apu.write(0x4015, 0x08);
    apu.write(0x400C, 0x00);  // envelope, V = 0
    apu.write(0x400F, 0x08);
    tick(apu, 7457);
    CHECK(apu.noise().envelope_decay() == 15);
    tick(apu, 14913 - 7457);
    CHECK(apu.noise().envelope_decay() == 14);
    apu.write(0x400F, 0x08);  // restarts it
    tick(apu, 22371 - 14913);
    CHECK(apu.noise().envelope_decay() == 15);
    for (unsigned i = 0; i < 100; ++i) {  // the output is the decay level while bit 0 is clear
        apu.tick();
        CHECK(apu.noise().output() ==
              ((apu.noise().shift_register() & 1U) != 0 ? 0 : apu.noise().envelope_decay()));
    }
    return true;
}

TEST(the_noise_halt_flag_stops_its_length_counter_and_loops_its_envelope) {
    Apu apu;

    apu.write(0x4015, 0x08);
    apu.write(0x400C, 0x20);
    apu.write(0x400F, 0x08);
    tick(apu, 40000);
    CHECK(apu.noise().length_counter() == 254);
    apu.write(0x400C, 0x00);
    tick(apu, 29830);
    CHECK(apu.noise().length_counter() < 254);
    return true;
}

TEST(the_status_bits_2_and_3_are_the_triangle_and_noise_length_counters) {
    Apu apu;

    apu.write(0x4015, 0x0C);
    apu.write(0x400B, 0x08);
    CHECK(apu.peek_status() == 0x04);
    apu.write(0x400F, 0x08);
    CHECK(apu.peek_status() == 0x0C);
    apu.write(0x4015, 0x04);
    CHECK(apu.peek_status() == 0x04);
    return true;
}

TEST(the_triangle_and_noise_registers_on_the_bus_reach_the_apu) {
    auto nrom = board({0xEA});
    qnes::Console console(std::move(nrom));
    qnes::CpuBus& bus = console.bus();

    bus.write(0x4015, 0x0C, qnes::Access::data);
    bus.write(0x400B, 0x08, qnes::Access::data);
    bus.write(0x400F, 0x08, qnes::Access::data);
    CHECK(bus.apu().triangle().length_counter() == 254);
    CHECK(bus.apu().noise().length_counter() == 254);
    CHECK((bus.read(0x4015, qnes::Access::data) & 0x0F) == 0x0C);
    return true;
}

/* The registers on the CPU bus, and the interrupt in the console */

TEST(status_reads_leave_bit_5_to_the_data_bus_and_do_not_load_it) {
    auto nrom = board({0xEA});
    qnes::Console console(std::move(nrom));
    qnes::CpuBus& bus = console.bus();

    bus.write(0x0000, 0x20, qnes::Access::data);  // 0x20 on the data bus
    CHECK((bus.read(0x4015, qnes::Access::data) & 0x20) == 0x20);
    CHECK(bus.data_bus() == 0x20);
    bus.write(0x0000, 0x00, qnes::Access::data);
    CHECK((bus.read(0x4015, qnes::Access::data) & 0x20) == 0);
    bus.write(0x0000, 0xFF, qnes::Access::data);
    bus.write(0x4015, 0x01, qnes::Access::data);
    bus.write(0x4003, 0x08, qnes::Access::data);
    bus.write(0x0000, 0x00, qnes::Access::data);
    CHECK(bus.read(0x4015, qnes::Access::data) == 0x01);  // the length counter, nothing else
    CHECK(bus.data_bus() == 0x00);
    return true;
}

TEST(a_4017_read_is_still_the_second_controller) {
    auto nrom = board({0xEA});
    qnes::Console console(std::move(nrom));
    qnes::CpuBus& bus = console.bus();

    console.controller(1).set_buttons(qnes::button::a);
    bus.write(0x4016, 1, qnes::Access::data);
    bus.write(0x4016, 0, qnes::Access::data);
    CHECK((bus.read(0x4017, qnes::Access::data) & 1) == 1);
    return true;
}

TEST(register_writes_on_the_bus_reach_the_apu) {
    auto nrom = board({0xEA});
    qnes::Console console(std::move(nrom));
    qnes::CpuBus& bus = console.bus();

    bus.write(0x4015, 0x02, qnes::Access::data);
    bus.write(0x4007, 0x08, qnes::Access::data);
    CHECK(bus.apu().pulse(1).length_counter() == 254);
    bus.write(0x4017, 0x40, qnes::Access::data);
    return true;
}

/* LDA $4015; INC $10; RTI: acknowledges the interrupt and counts it. */
std::unique_ptr<qnes::Console> console_with_irq_handler(bool inhibit) {
    const std::uint8_t first = inhibit ? 0xA9 : 0x58;  // LDA #$40 ... or CLI
    // inhibit: LDA #$40; STA $4017; CLI; JMP *   else: CLI; JMP *
    std::vector<std::uint8_t> program =
        inhibit ? std::vector<std::uint8_t>{first, 0x40, 0x8D, 0x17, 0x40, 0x58, 0x4C, 0x06, 0x80}
                : std::vector<std::uint8_t>{first, 0x4C, 0x01, 0x80};
    auto nrom = board(program, {}, {0xAD, 0x15, 0x40, 0xE6, 0x10, 0x40});

    return nrom ? std::make_unique<qnes::Console>(std::move(nrom)) : nullptr;
}

TEST(the_frame_interrupt_reaches_the_cpu_once_a_frame_when_it_is_acknowledged) {
    auto console = console_with_irq_handler(false);

    CHECK(console != nullptr);
    for (unsigned i = 0; i < 29830 * 2 + 1000; ++i) {
        (void)console->tick();
    }
    CHECK(console->bus().peek(0x0010) == 2);
    return true;
}

TEST(with_the_inhibit_bit_set_the_cpu_is_never_interrupted) {
    auto console = console_with_irq_handler(true);

    CHECK(console != nullptr);
    for (unsigned i = 0; i < 29830 * 3; ++i) {
        (void)console->tick();
    }
    CHECK(console->bus().peek(0x0010) == 0);
    return true;
}

}  // namespace

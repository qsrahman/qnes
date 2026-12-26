/* The DMC: its registers and output unit on their own, then its DMA on the console's clock. */
#include <apu.h>
#include <console.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "test_common.h"

namespace {

using qnes::Apu;
using qnes::Console;
using qnes::Dmc;
using qnes::Tick;

void tick(Apu& apu, unsigned cycles) {
    for (unsigned i = 0; i < cycles; ++i) {
        apu.tick();
    }
}

/* The sample at $C000 of 1 byte, rate index 15 (54 cycles per step), no interrupt, no loop. */
void start_sample(Apu& apu, std::uint8_t rate_byte = 0x0F, std::uint8_t length = 0) {
    apu.write(0x4010, rate_byte);
    apu.write(0x4011, 0x40);
    apu.write(0x4012, 0x00);
    apu.write(0x4013, length);
    apu.write(0x4015, 0x10);
}

/* The registers and the memory reader */

TEST(the_sample_address_is_c000_plus_64_a_and_its_length_16_l_plus_1) {
    Apu apu;

    apu.write(0x4012, 0x01);
    apu.write(0x4013, 0x02);
    apu.write(0x4015, 0x10);
    CHECK(apu.dmc().fetch_address() == 0xC040);
    CHECK(apu.dmc().bytes_remaining() == 33);
    apu.write(0x4012, 0xFF);
    apu.write(0x4013, 0xFF);
    apu.write(0x4015, 0x00);
    apu.write(0x4015, 0x10);
    CHECK(apu.dmc().fetch_address() == 0xFFC0);
    CHECK(apu.dmc().bytes_remaining() == 4081);
    return true;
}

TEST(the_fetch_address_wraps_from_ffff_to_8000) {
    Apu apu;

    start_sample(apu, 0x0F, 0xFF);
    apu.write(0x4015, 0x00);
    apu.write(0x4012, 0xFF);
    apu.write(0x4015, 0x10);
    for (unsigned i = 0; i < 63; ++i) {
        apu.dmc().supply(0);
    }
    CHECK(apu.dmc().fetch_address() == 0xFFFF);
    apu.dmc().supply(0);
    CHECK(apu.dmc().fetch_address() == 0x8000);
    return true;
}

TEST(a_status_read_shows_the_bytes_left_and_enabling_does_not_restart_a_playing_sample) {
    Apu apu;

    start_sample(apu, 0x0F, 1);  // 17 bytes
    CHECK((apu.peek_status() & 0x10) == 0x10);
    apu.dmc().supply(0);
    apu.dmc().supply(0);
    CHECK(apu.dmc().fetch_address() == 0xC002);
    apu.write(0x4015, 0x10);  // still playing: nothing restarts
    CHECK(apu.dmc().fetch_address() == 0xC002 && apu.dmc().bytes_remaining() == 15);
    apu.write(0x4015, 0x00);
    CHECK((apu.peek_status() & 0x10) == 0);
    return true;
}

TEST(a_sample_that_ends_sets_the_flag_only_with_the_interrupt_enabled_and_no_loop) {
    Apu none;
    Apu irq;
    Apu loop;

    start_sample(none, 0x0F);
    start_sample(irq, 0x8F);
    start_sample(loop, 0xCF);  // loop, and the interrupt enabled
    for (Apu* apu : {&none, &irq, &loop}) {
        apu->dmc().supply(0);
    }
    CHECK(!none.irq_asserted() && (none.peek_status() & 0x90) == 0);
    CHECK(irq.irq_asserted() && (irq.peek_status() & 0x90) == 0x80);  // flag set, no bytes left
    CHECK(!loop.irq_asserted() && loop.dmc().fetch_address() == 0xC000);
    CHECK(loop.dmc().bytes_remaining() == 1);  // restarted
    return true;
}

TEST(the_flag_is_cleared_by_any_4015_write_or_a_4010_write_with_the_enable_clear) {
    for (unsigned way = 0; way < 3; ++way) {
        Apu apu;

        start_sample(apu, 0x8F);
        apu.dmc().supply(0);
        CHECK(apu.irq_asserted());
        (void)apu.read_status();
        CHECK(apu.irq_asserted());  // reading does not clear it
        if (way == 0) {
            apu.write(0x4015, 0x00);
        } else if (way == 1) {
            apu.write(0x4015, 0x1F);
        } else {
            apu.write(0x4010, 0x0F);
        }
        CHECK(!apu.irq_asserted());
    }
    return true;
}

TEST(a_4010_write_that_keeps_the_enable_leaves_the_flag) {
    Apu apu;

    start_sample(apu, 0x8F);
    apu.dmc().supply(0);
    apu.write(0x4010, 0x8A);
    CHECK(apu.irq_asserted());
    return true;
}

TEST(a_load_wants_a_fetch_three_cycles_after_the_4015_write) {
    Apu apu;

    start_sample(apu);
    CHECK(apu.dmc().dma_request() == Dmc::Dma::none);
    tick(apu, 2);
    CHECK(apu.dmc().dma_request() == Dmc::Dma::none);
    tick(apu, 1);
    CHECK(apu.dmc().dma_request() == Dmc::Dma::load);
    apu.dmc().supply(0xFF);
    CHECK(apu.dmc().dma_request() == Dmc::Dma::none);
    return true;
}

TEST(a_full_buffer_or_a_disabled_channel_asks_for_no_load) {
    Apu apu;

    start_sample(apu, 0x0F, 1);
    tick(apu, 3);
    apu.dmc().supply(0xFF);  // the buffer is full
    apu.write(0x4015, 0x00);
    apu.write(0x4015, 0x10);  // restarts, but the buffer is not empty
    tick(apu, 10);
    CHECK(apu.dmc().dma_request() == Dmc::Dma::none);
    Apu off;

    start_sample(off);
    off.write(0x4015, 0x00);  // before the load's delay is up
    tick(off, 10);
    CHECK(off.dmc().dma_request() == Dmc::Dma::none);
    return true;
}

/* The output unit */

TEST(the_output_steps_every_period_cycles_after_eight_silent_steps) {
    Apu apu;

    start_sample(apu);  // rate 15: 54 cycles
    apu.dmc().supply(0xFF);
    tick(apu, 1 + 54 * 8 - 1);
    CHECK(apu.dmc().output() == 0x40);  // 8 silent clocks, the buffer loads at the 8th
    tick(apu, 1);
    CHECK(apu.dmc().output() == 0x42);
    tick(apu, 53);
    CHECK(apu.dmc().output() == 0x42);
    tick(apu, 1);
    CHECK(apu.dmc().output() == 0x44);
    tick(apu, 54 * 6);
    CHECK(apu.dmc().output() == 0x50);  // the eighth bit
    tick(apu, 54 * 8);
    CHECK(apu.dmc().output() == 0x50);  // the buffer was empty: silent for 8 more
    return true;
}

TEST(the_output_unit_asks_for_a_reload_when_it_empties_the_buffer) {
    Apu apu;

    start_sample(apu, 0x0F, 1);
    tick(apu, 3);
    apu.dmc().supply(0xFF);  // the load's byte
    tick(apu, 54 * 7 - 3);
    CHECK(apu.dmc().dma_request() == Dmc::Dma::none);  // the 8th clock loads the buffer: tick 379
    tick(apu, 1);
    CHECK(apu.dmc().dma_request() == Dmc::Dma::reload);
    return true;
}

TEST(zero_bits_step_down_and_the_level_stops_at_the_ends) {
    Apu apu;

    start_sample(apu, 0x0F, 1);
    apu.write(0x4011, 0x03);
    apu.dmc().supply(0x00);
    tick(apu, 1 + 54 * 8 + 54 * 2);
    CHECK(apu.dmc().output() == 1);  // 3 to 1 and no lower: a step down needs a level of 2
    Apu top;

    start_sample(top, 0x0F, 1);
    top.write(0x4011, 0x7D);
    top.dmc().supply(0xFF);
    tick(top, 1 + 54 * 8 + 54);
    CHECK(top.dmc().output() == 0x7F);
    tick(top, 54 * 3);
    CHECK(top.dmc().output() == 0x7F);
    return true;
}

TEST(a_4011_write_loads_seven_bits_of_the_level) {
    Apu apu;

    apu.write(0x4011, 0xFF);
    CHECK(apu.dmc().output() == 0x7F);
    return true;
}

TEST(every_rate_index_gives_its_period_in_cpu_cycles) {
    const unsigned periods[16] = {428, 380, 340, 320, 286, 254, 226, 214,
                                  190, 160, 142, 128, 106, 84,  72,  54};

    for (unsigned index = 0; index < 16; ++index) {
        Apu apu;

        start_sample(apu, static_cast<std::uint8_t>(index), 1);
        tick(apu, 3);
        apu.dmc().supply(0xFF);
        tick(apu, periods[index] * 8 - 3);  // the supply was at tick 3, the first step is at 8P + 1
        CHECK(apu.dmc().output() == 0x40);
        tick(apu, 1);
        CHECK(apu.dmc().output() == 0x42);
        tick(apu, periods[index] - 1);
        CHECK(apu.dmc().output() == 0x42);
        tick(apu, 1);
        CHECK(apu.dmc().output() == 0x44);
    }
    return true;
}

/* The wiki's PAL column of the APU DMC pitch table. */
TEST(every_pal_rate_index_gives_its_period_in_cpu_cycles) {
    const unsigned periods[16] = {398, 354, 316, 298, 276, 236, 210, 198,
                                  176, 148, 132, 118, 98,  78,  66,  50};

    for (unsigned index = 0; index < 16; ++index) {
        Apu apu(qnes::Region::pal);

        start_sample(apu, static_cast<std::uint8_t>(index), 1);
        tick(apu, 3);
        apu.dmc().supply(0xFF);
        tick(apu, periods[index] * 8 - 3);
        CHECK(apu.dmc().output() == 0x40);
        tick(apu, 1);
        CHECK(apu.dmc().output() == 0x42);
        tick(apu, periods[index] - 1);
        CHECK(apu.dmc().output() == 0x42);
        tick(apu, 1);
        CHECK(apu.dmc().output() == 0x44);
    }
    return true;
}

TEST(a_4015_write_that_ends_the_sample_cancels_a_load_that_is_wanted) {
    Apu apu;

    start_sample(apu);
    tick(apu, 3);
    CHECK(apu.dmc().dma_request() == Dmc::Dma::load);
    apu.write(0x4015, 0x00);
    CHECK(apu.dmc().dma_request() == Dmc::Dma::none);
    return true;
}

TEST(the_levels_stop_at_126_and_0_and_step_by_two) {
    Apu up;
    Apu down;

    start_sample(up, 0x0F, 1);
    up.write(0x4011, 0x7E);
    up.dmc().supply(0xFF);
    tick(up, 1 + 54 * 8 + 54 * 3);
    CHECK(up.dmc().output() == 0x7E);  // above 125 no step up
    start_sample(down, 0x0F, 1);
    down.write(0x4011, 0x42);
    down.dmc().supply(0x00);
    tick(down, 54 * 8);
    CHECK(down.dmc().output() == 0x42);
    tick(down, 1);
    CHECK(down.dmc().output() == 0x40);  // down by 2
    down.write(0x4011, 0x02);
    tick(down, 54);
    CHECK(down.dmc().output() == 0x00);  // 2 can still step down
    return true;
}

TEST(the_shift_register_gives_its_bits_low_first) {
    Apu apu;

    start_sample(apu, 0x0F, 1);
    apu.dmc().supply(0x55);  // 0101 0101: up, down, up, down...
    tick(apu, 1 + 54 * 8);
    const std::uint8_t expected[8] = {0x42, 0x40, 0x42, 0x40, 0x42, 0x40, 0x42, 0x40};

    for (unsigned i = 0; i < 8; ++i) {
        CHECK(apu.dmc().output() == expected[i]);
        tick(apu, 54);
    }
    return true;
}

TEST(no_reload_is_asked_for_when_no_bytes_are_left) {
    Apu apu;

    start_sample(apu);  // one byte
    tick(apu, 3);
    apu.dmc().supply(0xFF);  // the last
    tick(apu, 54 * 8 + 1);
    CHECK(apu.dmc().dma_request() == Dmc::Dma::none);
    return true;
}

/* The DMA on the console's clock */

std::unique_ptr<Console> console_with(const std::vector<std::uint8_t>& program) {
    auto nrom = board(program);

    return nrom ? std::make_unique<Console>(std::move(nrom)) : nullptr;
}

/* The held cycles in a run of ticks: where each stretch began and how long it was. */
struct Stretch {
    std::uint64_t first_cycle;
    unsigned length;
};

std::vector<Stretch> stretches(Console& console, unsigned cycles) {
    std::vector<Stretch> found;
    bool inside = false;

    for (unsigned i = 0; i < cycles; ++i) {
        const Tick t = console.tick();

        if (t.cycle.held) {
            if (!inside) {
                found.push_back({t.cycle.cycle, 0});
            }
            ++found.back().length;
        }
        inside = t.cycle.held;
    }
    return found;
}

/* LDA #$10; STA $4015 (rate 15, 1 byte of 17 is the length register 1), then JMP *. */
std::vector<std::uint8_t> sample_program(const std::vector<std::uint8_t>& loop) {
    std::vector<std::uint8_t> program = {0xA9, 0x0F, 0x8D, 0x10, 0x40,   // rate 15
                                         0xA9, 0xFF, 0x8D, 0x13, 0x40,   // length 4081
                                         0xA9, 0x10, 0x8D, 0x15, 0x40};  // start
    program.insert(program.end(), loop.begin(), loop.end());
    return program;
}

TEST(a_load_dma_is_3_cycles_and_reloads_are_4_when_the_cpu_is_only_reading) {
    // JMP * at $800F
    auto console = console_with(sample_program({0x4C, 0x0F, 0x80}));

    CHECK(console != nullptr);
    const auto found = stretches(*console, 54 * 8 * 5);

    CHECK(found.size() >= 4);
    CHECK(found[0].length == 3);
    for (std::size_t i = 1; i < found.size(); ++i) {
        CHECK(found[i].length == 4);
    }
    return true;
}

TEST(the_reloads_come_every_eight_steps) {
    auto console = console_with(sample_program({0x4C, 0x0F, 0x80}));

    CHECK(console != nullptr);
    const auto found = stretches(*console, 54 * 8 * 5);

    CHECK(found.size() >= 4);
    for (std::size_t i = 2; i < found.size(); ++i) {
        CHECK(found[i].first_cycle - found[i - 1].first_cycle == 54 * 8);
    }
    return true;
}

TEST(a_halt_on_a_write_cycle_waits_and_changes_the_length_by_the_half_it_lands_on) {
    // STA $10; LDA $10; JMP $800F: 3 + 3 + 3 = 9 cycles, so the writes slide against the halts
    auto console = console_with(sample_program({0x85, 0x10, 0xA5, 0x10, 0x4C, 0x0F, 0x80}));

    CHECK(console != nullptr);
    unsigned threes = 0;
    unsigned fours = 0;
    unsigned held_writes = 0;

    for (unsigned i = 0; i < 54 * 8 * 40; ++i) {
        const Tick t = console->tick();

        held_writes += (t.cycle.held && t.cycle.rw == M6502_BUS_WRITE) ? 1U : 0U;
    }
    Console again(board(sample_program({0x85, 0x10, 0xA5, 0x10, 0x4C, 0x0F, 0x80})));
    const auto found = stretches(again, 54 * 8 * 40);

    for (std::size_t i = 1; i < found.size(); ++i) {
        CHECK(found[i].length == 3 || found[i].length == 4);
        threes += found[i].length == 3 ? 1U : 0U;
        fours += found[i].length == 4 ? 1U : 0U;
    }
    CHECK(held_writes == 0);
    CHECK(threes > 0 && fours > 0);
    return true;
}

TEST(the_fetched_byte_comes_from_the_sample_address_and_the_reader_steps) {
    auto console = console_with(sample_program({0x4C, 0x0F, 0x80}));

    CHECK(console != nullptr);
    const Dmc& dmc = console->bus().apu().dmc();

    CHECK(dmc.bytes_remaining() == 0);
    (void)stretches(*console, 80);
    CHECK(dmc.bytes_remaining() == 4080);  // the first fetch is done
    CHECK(dmc.fetch_address() == 0xC001);
    return true;
}

/* A halted CPU repeats its read, so the PPU sees the repeats: each is one more increment of v. A
 * stretch that begins on a read of $2007 moves v by its length, the cycles that repeat the read
 * (all but the fetch) and the CPU's own read at the end. */
TEST(the_halted_cpu_repeats_a_ppu_data_read_and_each_repeat_moves_the_address) {
    // LDA #$3F; STA $2006; LDA #$00; STA $2006; then loop: LDA $2007; JMP loop
    std::vector<std::uint8_t> loop = {0xA9, 0x3F, 0x8D, 0x06, 0x20, 0xA9, 0x00, 0x8D, 0x06, 0x20,
                                      0xAD, 0x07, 0x20, 0x4C, 0x19, 0x80};
    auto console = console_with(sample_program(loop));

    CHECK(console != nullptr);
    unsigned checked = 0;
    unsigned in_stretch = 0;
    unsigned before = 0;
    unsigned v = console->ppu().v();

    for (unsigned i = 0; i < 54 * 8 * 400; ++i) {
        const unsigned v_before = v;
        const Tick t = console->tick();

        v = console->ppu().v();
        if (t.cycle.held) {
            if (in_stretch == 0) {
                before = v_before;
            }
            ++in_stretch;
        } else if (in_stretch != 0) {
            if (t.cycle.addr == 0x2007 && console->cpu_cycles() > 40) {
                CHECK(((v - before) & 0x3FFF) == in_stretch);  // 3 or 4 reads in all
                ++checked;
            }
            in_stretch = 0;
        }
    }
    CHECK(checked >= 10);
    return true;
}

/* LDA #$02; STA $4014 after the sample has started: the OAM DMA is stretched by the fetches. */
TEST(a_dmc_fetch_during_an_oam_dma_costs_it_two_cycles) {
    /* A delay of 256 times DEX; BNE, for the sample to be well under way, then the OAM DMA. */
    std::vector<std::uint8_t> loop = {0xA2, 0x00, 0xCA, 0xD0, 0xFD, 0xA9, 0x02,
                                      0x8D, 0x14, 0x40, 0x4C, 0x19, 0x80};
    auto console = console_with(sample_program(loop));

    CHECK(console != nullptr);
    Tick t{};

    do {
        t = console->tick();
    } while (!(t.cycle.rw == M6502_BUS_WRITE && t.cycle.addr == 0x4014));
    const std::uint64_t write_cycle = t.cycle.cycle;
    const unsigned before = console->bus().apu().dmc().bytes_remaining();
    unsigned held = 0;
    unsigned left = before;

    t = console->tick();
    while (t.cycle.held) {
        ++held;
        if (console->bus().apu().dmc().bytes_remaining() != left) {
            CHECK(t.cycle.cycle % 2 == 0);  // the fetch is on a get cycle
            left = console->bus().apu().dmc().bytes_remaining();
        }
        t = console->tick();
    }
    const unsigned fetched = before - console->bus().apu().dmc().bytes_remaining();

    CHECK(fetched >= 1);
    CHECK(held == 513 + write_cycle % 2 + 2 * fetched);
    return true;
}

TEST(the_fetched_bytes_are_the_ones_at_the_sample_address) {
    auto console = console_with(sample_program({0x4C, 0x0F, 0x80}));

    CHECK(console != nullptr);
    const Dmc& dmc = console->bus().apu().dmc();
    const auto found = stretches(*console, 54 * 8 * 2 + 20);

    CHECK(found.size() >= 2);
    CHECK(dmc.sample_buffer() == 0x0F);  // $C001: the second byte of the PRG (mirrored at $C000)
    return true;
}

/* A halted CPU repeats a controller read, but the controller clocks once for the whole set of
 * reads: so the halt's read and the CPU's own after the DMA are the two clocks of the stretch. */
TEST(a_dma_on_a_controller_read_clocks_it_twice) {
    // LDA $00 (a 3-cycle instruction to put the $4015 write on an even cycle), the setup, then
    // loop: LDA $4016; JMP loop
    const std::vector<std::uint8_t> program = {0xA5, 0x00, 0xA9, 0x0F, 0x8D, 0x10, 0x40, 0xA9,
                                               0xFF, 0x8D, 0x13, 0x40, 0xA9, 0x10, 0x8D, 0x15,
                                               0x40, 0xAD, 0x16, 0x40, 0x4C, 0x11, 0x80};
    auto console = console_with(program);

    CHECK(console != nullptr);
    console->bus().write(0x4016, 1, qnes::Access::data);
    console->bus().write(0x4016, 0, qnes::Access::data);  // no buttons: zeros, then ones
    bool held = false;
    Tick t{};

    do {
        t = console->tick();
        held = held || (t.cycle.held && t.cycle.addr == 0x4016);
    } while (!held || t.cycle.held);
    CHECK(held);
    unsigned zeros = 0;

    while ((console->bus().read(0x4016, qnes::Access::data) & 1U) == 0 && zeros < 8) {
        ++zeros;
    }
    CHECK(zeros == 6);  // 8 - 2 clocks: the first held read, and the CPU's own at the end
    return true;
}

/* The sample is started, the CPU idles for `padding` NOPs (and one 3-cycle instruction if
 * `odd`), then starts an OAM DMA; true if the sample goes on being fetched after it. */
bool sample_goes_on_after_oam_dma(unsigned padding, bool odd) {
    std::vector<std::uint8_t> program = {0xA9, 0x0F, 0x8D, 0x10, 0x40, 0xA9, 0xFF, 0x8D,
                                         0x13, 0x40, 0xA9, 0x10, 0x8D, 0x15, 0x40};

    program.reserve(program.size() + padding + 10);  // room for the rest, too
    program.insert(program.end(), padding, 0xEA);
    if (odd) {
        program.insert(program.end(), {0xA5, 0x00});  // LDA $00
    }
    program.insert(program.end(), {0xA9, 0x02, 0x8D, 0x14, 0x40, 0x4C, 0x00, 0x00});
    const std::size_t jump = 0x8000 + program.size() - 3;

    program[program.size() - 2] = static_cast<std::uint8_t>(jump & 0xFF);
    program[program.size() - 1] = static_cast<std::uint8_t>(jump >> 8);
    auto console = console_with(program);
    Tick t{};

    do {
        t = console->tick();
    } while (!(t.cycle.rw == M6502_BUS_WRITE && t.cycle.addr == 0x4014));
    do {
        t = console->tick();
    } while (t.cycle.held);
    const unsigned after_dma = console->bus().apu().dmc().bytes_remaining();

    for (unsigned i = 0; i < 54 * 8 * 3; ++i) {
        (void)console->tick();
    }
    return console->bus().apu().dmc().bytes_remaining() + 2 <= after_dma;
}

/* Wherever the OAM DMA lands against the sample's timing (these paddings sweep it across several
 * fetch requests, for both parities), the sample keeps being fetched after it. */
TEST(the_sample_goes_on_after_an_oam_dma_wherever_it_lands) {
    for (unsigned padding = 100; padding < 190; ++padding) {
        CHECK(sample_goes_on_after_oam_dma(padding, false));
        CHECK(sample_goes_on_after_oam_dma(padding, true));
    }
    return true;
}

/* The same program, run to the OAM DMA: the cycles it holds the CPU, minus the 513 or 514 of an
 * OAM DMA alone, and whether the sample was fetched in it. */
bool oam_dma_overhead(unsigned padding, bool odd, unsigned& overhead) {
    std::vector<std::uint8_t> program = {0xA9, 0x0F, 0x8D, 0x10, 0x40, 0xA9, 0xFF, 0x8D,
                                         0x13, 0x40, 0xA9, 0x10, 0x8D, 0x15, 0x40};

    program.insert(program.end(), padding, 0xEA);
    if (odd) {
        program.insert(program.end(), {0xA5, 0x00});
    }
    program.insert(program.end(), {0xA9, 0x02, 0x8D, 0x14, 0x40, 0x4C, 0x00, 0x00});
    const std::size_t jump = 0x8000 + program.size() - 3;

    program[program.size() - 2] = static_cast<std::uint8_t>(jump & 0xFF);
    program[program.size() - 1] = static_cast<std::uint8_t>(jump >> 8);
    auto console = console_with(program);
    Tick t{};

    do {
        t = console->tick();
    } while (!(t.cycle.rw == M6502_BUS_WRITE && t.cycle.addr == 0x4014));
    const std::uint64_t write_cycle = t.cycle.cycle;
    const unsigned before = console->bus().apu().dmc().bytes_remaining();
    unsigned held = 0;

    for (t = console->tick(); t.cycle.held; t = console->tick()) {
        ++held;
    }
    overhead = held - 513 - static_cast<unsigned>(write_cycle % 2);
    return console->bus().apu().dmc().bytes_remaining() + 1 == before;
}

/* The wiki's DMC DMA during an OAM DMA (and blargg's sprdma_and_dmc_dma, which measures it): 2
 * cycles in the middle and at the start, 1 on the OAM DMA's next-to-next-to-last cycle and 3 on its
 * last. The sweep puts the sample's fetch request on every cycle of the OAM DMA, for both parities. */
TEST(a_dmc_fetch_costs_an_oam_dma_one_two_or_three_cycles_by_where_it_lands) {
    unsigned seen[8] = {};

    for (unsigned padding = 100; padding < 900; ++padding) {
        for (const bool odd : {false, true}) {
            unsigned overhead = 0;

            if (oam_dma_overhead(padding, odd, overhead)) {
                CHECK(overhead >= 1 && overhead <= 3);
                ++seen[overhead];
            }
        }
    }
    CHECK(seen[2] > 100);
    CHECK(seen[1] > 0);
    CHECK(seen[3] > 0);
    return true;
}

}  // namespace

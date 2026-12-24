/* OAM DMA: what a write to $4014 does to the CPU's clock and to OAM. */
#include <console.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "test_common.h"

namespace {

using qnes::Console;
using qnes::Tick;

constexpr std::uint16_t dma_port = 0x4014;

std::unique_ptr<Console> console_with(const std::vector<std::uint8_t>& program) {
    auto nrom = board(program);

    return nrom ? std::make_unique<Console>(std::move(nrom)) : nullptr;
}

/* What a run to the DMA's end found: the cycle the write was on, and the cycles held after it. */
struct Stall {
    std::uint64_t write_cycle = 0;
    unsigned held = 0;
};

/* Ticks to the write of $4014, then through the held cycles, to the first one that is not. */
Stall run_through_dma(Console& console) {
    Stall stall;
    Tick tick{};

    do {
        tick = console.tick();
    } while (!(tick.cycle.rw == M6502_BUS_WRITE && tick.cycle.addr == dma_port));
    stall.write_cycle = tick.cycle.cycle;
    tick = console.tick();
    while (tick.cycle.held) {
        ++stall.held;
        tick = console.tick();
    }
    return stall;
}

/* The stall is 513 cycles, and 514 when the write is on an odd cycle: the same program with a
 * 3-cycle instruction in front lands the write on the other parity. */
TEST(a_dma_stalls_the_cpu_for_513_or_514_cycles_by_parity) {
    // LDA #$02; STA $4014; JMP *
    auto even = console_with({0xA9, 0x02, 0x8D, 0x14, 0x40, 0x4C, 0x05, 0x80});
    // LDA $00; LDA #$02; STA $4014; JMP *
    auto odd = console_with({0xA5, 0x00, 0xA9, 0x02, 0x8D, 0x14, 0x40, 0x4C, 0x07, 0x80});

    CHECK(even != nullptr && odd != nullptr);
    const Stall a = run_through_dma(*even);
    const Stall b = run_through_dma(*odd);

    CHECK(a.write_cycle % 2 != b.write_cycle % 2);  // the extra instruction moved it
    CHECK(a.held == 513 + a.write_cycle % 2);
    CHECK(b.held == 513 + b.write_cycle % 2);
    CHECK((a.held == 513 && b.held == 514) || (a.held == 514 && b.held == 513));
    return true;
}

/* The program goes on as if nothing happened but the time: the instruction after the write runs
 * once the DMA is over, and the PPU ran its three dots in every held cycle. */
TEST(the_program_resumes_after_the_dma_and_the_dots_kept_running) {
    // LDA #$02; STA $4014; LDX #$77; JMP *
    auto console = console_with({0xA9, 0x02, 0x8D, 0x14, 0x40, 0xA2, 0x77, 0x4C, 0x07, 0x80});

    CHECK(console != nullptr);
    Tick tick{};

    do {
        tick = console->tick();
    } while (!(tick.cycle.rw == M6502_BUS_WRITE && tick.cycle.addr == dma_port));
    const std::uint64_t dots = console->ppu_dots();
    const std::uint64_t cycles = console->cpu_cycles();
    const std::uint64_t write_cycle = tick.cycle.cycle;

    for (unsigned i = 0; i < 513 + write_cycle % 2; ++i) {
        CHECK(console->tick().cycle.held);
    }
    CHECK(console->ppu_dots() - dots == 3 * (513 + write_cycle % 2));
    CHECK(console->cpu_cycles() >= cycles);
    CHECK(!console->tick().cycle.held);  // the LDX's opcode fetch, the read the CPU was held on
    for (unsigned i = 0; i < 4; ++i) {
        (void)console->tick();
    }
    CHECK(console->cpu().registers().x == 0x77);
    return true;
}

/* The page's 256 bytes go to OAM in order from OAMADDR, which wraps; OAMADDR is where it began. */
TEST(the_page_is_copied_to_oam_from_oamaddr_and_wraps) {
    auto console = console_with({0xA9, 0x02, 0x8D, 0x14, 0x40, 0x4C, 0x05, 0x80});

    CHECK(console != nullptr);
    for (unsigned i = 0; i < 256; ++i) {
        const auto address = static_cast<std::uint16_t>(0x200 + i);

        console->bus().write(address, static_cast<std::uint8_t>(i ^ 0x5A), qnes::Access::data);
    }
    console->ppu().write_register(3, 0x10);
    (void)run_through_dma(*console);
    for (unsigned i = 0; i < 256; ++i) {
        // the attribute bytes (third of each four) are stored whole; compare what was written
        CHECK(console->ppu().oam()[(0x10 + i) & 255] == static_cast<std::uint8_t>(i ^ 0x5A));
    }
    CHECK(console->ppu().oam_addr() == 0x10);
    return true;
}

/* Any page: from ROM ($80), with the cartridge answering the reads. */
TEST(the_source_page_is_the_value_written) {
    // LDA #$80; STA $4014; JMP *
    auto console = console_with({0xA9, 0x80, 0x8D, 0x14, 0x40, 0x4C, 0x05, 0x80});

    CHECK(console != nullptr);
    (void)run_through_dma(*console);
    for (unsigned i = 0; i < 256; ++i) {
        const auto address = static_cast<std::uint16_t>(0x8000 + i);

        CHECK(console->ppu().oam()[i] == console->bus().peek(address));
    }
    return true;
}

/* A write to $4014 is not RAM, the PPU or a mapper write, and without it nothing is held. */
TEST(other_writes_hold_nothing) {
    // LDA #$02; STA $4015; STA $4013; JMP *
    auto console =
        console_with({0xA9, 0x02, 0x8D, 0x15, 0x40, 0x8D, 0x13, 0x40, 0x4C, 0x08, 0x80});

    CHECK(console != nullptr);
    for (unsigned i = 0; i < 100; ++i) {
        CHECK(!console->tick().cycle.held);
    }
    return true;
}

}  // namespace

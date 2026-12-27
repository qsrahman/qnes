/* The console: one master clock for the CPU and the PPU's dots. */
#include <console.h>

#include <cstdint>
#include <memory>

#include "test_common.h"

namespace {

using qnes::Console;

std::unique_ptr<Console> console_with(const std::vector<std::uint8_t>& program,
                                      const std::vector<std::uint8_t>& nmi_handler = {}) {
    auto nrom = board(program, nmi_handler);
    auto console = nrom ? std::make_unique<Console>(std::move(nrom)) : nullptr;

    if (console) {
        console->ppu().end_write_ignore();  // programs here write the PPU's registers at once
    }
    return console;
}

/* A console, and the PPU and APU in it, are NTSC unless built with a region. */
TEST(the_region_defaults_to_ntsc_and_reaches_the_ppu_and_apu) {
    auto ntsc = console_with({0xEA});
    auto pal = std::make_unique<Console>(board({0xEA}), qnes::Region::pal);

    CHECK(ntsc != nullptr && pal != nullptr);
    CHECK(ntsc->region() == qnes::Region::ntsc);
    CHECK(ntsc->ppu().region() == qnes::Region::ntsc);
    CHECK(ntsc->bus().apu().region() == qnes::Region::ntsc);
    CHECK(pal->region() == qnes::Region::pal);
    CHECK(pal->ppu().region() == qnes::Region::pal);
    CHECK(pal->bus().apu().region() == qnes::Region::pal);
    return true;
}

/* The dots are three per CPU cycle: after every tick, whatever the CPU is doing. */
TEST(every_cpu_cycle_brings_three_dots) {
    auto console = console_with({0xA9, 0x01, 0x8D, 0x00, 0x02, 0x4C, 0x05, 0x80});
    // LDA #$01, STA $0200, JMP $8005

    CHECK(console != nullptr);
    CHECK(console->cpu_cycles() == 0 && console->ppu_dots() == 0);
    console->reset();
    for (int i = 1; i <= 500; ++i) {
        const qnes::Tick tick = console->tick();

        CHECK(tick.cycle.cycle == static_cast<std::uint64_t>(i));
        CHECK(console->cpu_cycles() == static_cast<std::uint64_t>(i));
        CHECK(console->ppu_dots() == 3 * static_cast<std::uint64_t>(i));
    }
    return true;
}

std::unique_ptr<Console> pal_console_with(const std::vector<std::uint8_t>& program,
                                          const std::vector<std::uint8_t>& nmi_handler = {}) {
    auto nrom = board(program, nmi_handler);
    auto console = nrom ? std::make_unique<Console>(std::move(nrom), qnes::Region::pal) : nullptr;

    if (console) {
        console->ppu().end_write_ignore();
    }
    return console;
}

/* PAL: 3.2 dots a cycle, so 16 dots in every 5 cycles, as three, three, three, three and four. */
TEST(a_pal_console_runs_16_dots_to_5_cycles) {
    auto console = pal_console_with({0xA9, 0x01, 0x8D, 0x00, 0x02, 0x4C, 0x05, 0x80});

    CHECK(console != nullptr);
    console->reset();
    std::uint64_t before = console->ppu_dots();

    for (std::uint64_t i = 1; i <= 1000; ++i) {
        (void)console->tick();
        const std::uint64_t ran = console->ppu_dots() - before;

        CHECK(ran == (i % 5 == 0 ? 4U : 3U));
        before = console->ppu_dots();
        CHECK(console->ppu_dots() == i * 16 / 5);
    }
    CHECK(console->ppu_dots() == 3200);
    return true;
}

/* Held cycles keep the same ratio: a whole OAM DMA and the cycles around it never leave 16:5. */
TEST(a_pal_oam_dma_keeps_the_dot_ratio) {
    // LDA #$02; STA $4014; JMP *
    auto console = pal_console_with({0xA9, 0x02, 0x8D, 0x14, 0x40, 0x4C, 0x05, 0x80});
    bool held = false;

    CHECK(console != nullptr);
    for (int i = 0; i < 700; ++i) {
        const qnes::Tick tick = console->tick();

        held = held || tick.cycle.held;
        CHECK(console->ppu_dots() == console->cpu_cycles() * 16 / 5);
    }
    CHECK(held);
    return true;
}

/* A state keeps where in the five cycles the console is, so a loaded one runs the same dots. */
TEST(a_pal_state_keeps_the_dot_phase) {
    auto console = pal_console_with({0xEA});
    auto other = pal_console_with({0xEA});

    CHECK(console != nullptr && other != nullptr);
    for (int i = 0; i < 12; ++i) {  // 12 cycles: 38 dots, two fifths of a dot left over
        (void)console->tick();
    }
    CHECK(other->load_state(console->save_state()));
    for (int i = 0; i < 30; ++i) {
        (void)console->tick();
        (void)other->tick();
        CHECK(other->ppu_dots() == console->ppu_dots());
    }
    return true;
}

/* Reset is seven cycles, the same 21 dots at which the nestest log's first line sits. */
TEST(a_known_program_is_counted_instruction_by_instruction) {
    auto console = console_with({0xA9, 0x01, 0x8D, 0x00, 0x02, 0x4C, 0x05, 0x80});

    CHECK(console != nullptr);
    console->reset();
    CHECK(console->step_instruction() == M6502_TICK_RESET_COMPLETE);
    CHECK(console->cpu_cycles() == 7 && console->ppu_dots() == 21);
    CHECK(console->cpu().registers().pc == 0x8000);

    CHECK(console->step_instruction() == M6502_TICK_INSTRUCTION_COMPLETE);  // LDA #$01: 2
    CHECK(console->cpu_cycles() == 9 && console->ppu_dots() == 27);
    CHECK(console->cpu().registers().a == 0x01);

    CHECK(console->step_instruction() == M6502_TICK_INSTRUCTION_COMPLETE);  // STA $0200: 4
    CHECK(console->cpu_cycles() == 13 && console->ppu_dots() == 39);
    CHECK(console->bus().read(0x0200, qnes::Access::data) == 0x01);

    CHECK(console->step_instruction() == M6502_TICK_INSTRUCTION_COMPLETE);  // JMP $8005: 3
    CHECK(console->cpu_cycles() == 16 && console->ppu_dots() == 48);
    CHECK(console->cpu().registers().pc == 0x8005);
    return true;
}

/* Power-on is a reset: a console that is never given one still starts at the reset vector. */
/* A frame is the 89,342 dots (89,341 when the skip applies) from one leaving of line 239 to the
 * next, within the 3 dots of the cycle that ends it. */
TEST(a_frame_ends_as_the_beam_leaves_the_visible_lines) {
    auto console = console_with({0x4C, 0x00, 0x80});  // JMP $8000

    CHECK(console != nullptr);
    console->run_frame();
    CHECK(console->ppu().scanline() == 240 && console->ppu().dot() < 3);
    const std::uint64_t first = console->ppu_dots();

    console->run_frame();
    CHECK(console->ppu().scanline() == 240 && console->ppu().dot() < 3);
    const std::uint64_t length = console->ppu_dots() - first;

    CHECK(length > 89341 - 3 && length < 89342 + 3);
    return true;
}

TEST(a_new_console_starts_by_itself) {
    auto console = console_with({0xE8});  // 8000 INX

    CHECK(console != nullptr);
    CHECK(console->step_instruction() == M6502_TICK_RESET_COMPLETE);
    CHECK(console->cpu_cycles() == 7 && console->ppu_dots() == 21);
    CHECK(console->cpu().registers().pc == 0x8000);
    CHECK(console->step_instruction() == M6502_TICK_INSTRUCTION_COMPLETE);
    CHECK(console->cpu().registers().x == 1);
    return true;
}

/* A reset in the middle of the run costs its seven cycles and the dots, and the clock goes on. */
TEST(a_later_reset_does_not_restart_the_clock) {
    auto console = console_with({0xEA});

    CHECK(console != nullptr);
    console->reset();
    (void)console->step_instruction();
    for (int i = 0; i < 10; ++i) {
        (void)console->tick();
    }
    CHECK(console->cpu_cycles() == 17 && console->ppu_dots() == 51);
    console->reset();
    CHECK(console->step_instruction() == M6502_TICK_RESET_COMPLETE);
    CHECK(console->cpu_cycles() == 24 && console->ppu_dots() == 72);
    return true;
}

/* The CPU's stores and loads reach the PPU's registers, and its clock is the console's. */
TEST(a_program_drives_the_ppu_registers) {
    auto console = console_with({0xA9, 0x18,        // 8000 LDA #$18
                                 0x8D, 0x01, 0x20,  // 8002 STA $2001  (background and sprites on)
                                 0xAD, 0x02, 0x20,  // 8005 LDA $2002
                                 0x4C, 0x05, 0x80});  // 8008 JMP $8005, polling the status
    CHECK(console != nullptr);
    console->reset();
    console->ppu().end_write_ignore();
    (void)console->step_instruction();  // the reset
    (void)console->step_instruction();  // LDA #$18
    CHECK(!console->ppu().rendering_enabled());
    (void)console->step_instruction();  // STA $2001
    CHECK(console->ppu().mask() == 0x18 && console->ppu().rendering_enabled());

    /* Poll $2002 until bit 7 shows. The loop is 7 cycles, 21 dots, and the read is the last cycle
     * of the LDA, so when the LDA ends the beam is within one loop and the last cycle's 3 dots of
     * the flag's rising dot, line 241 dot 1. The read cleared the flag. */
    unsigned iterations = 0;
    while ((console->cpu().registers().a & 0x80) == 0 && iterations++ < 20000) {
        (void)console->step_instruction();
    }
    CHECK((console->cpu().registers().a & 0x80) != 0);
    CHECK(console->ppu().scanline() == 241 && console->ppu().dot() >= 1 &&
          console->ppu().dot() <= 1 + 21 + 3);
    CHECK(!console->ppu().vblank());

    /* A reset through the console clears the mask again. */
    console->reset();
    console->ppu().end_write_ignore();
    CHECK(console->ppu().mask() == 0);
    return true;
}

/*
 * The NMI, as the CPU sees it. The program is the NOPs the board is filled with, run from reset,
 * and the NMI handler at $9000 is a lone RTI; the tests enable NMI and read $2002 through the bus
 * between ticks, so each happens at a cycle they choose.
 */
constexpr std::uint8_t rti = 0x40;

struct Nmis {
    std::vector<std::uint64_t> completed;  // the cycle on which each NMI entry ended
};

/* Ticks until the CPU has run `cycles` cycles in all, noting each interrupt entry that ends. */
void run_to(Console& console, std::uint64_t cycles, Nmis& nmis) {
    while (console.cpu_cycles() < cycles) {
        const qnes::Tick tick = console.tick();

        if (tick.result == M6502_TICK_INTERRUPT_COMPLETE) {
            nmis.completed.push_back(tick.cycle.cycle);
        }
    }
}

constexpr std::uint64_t cycles_per_frame = 29781;  // 89342 dots / 3, near enough for counting

/*
 * Enabled from the start, the first frame: the flag rises at line 241, dot 1, the pin 2 dots
 * later, at the 82,184th dot, which the CPU's cycle 27,395 runs (dots 82,183-82,185). The CPU polls
 * for the NMI in the first cycle of a two-cycle NOP, after the dots of that cycle, so a pin that
 * rises in the cycle is seen by that cycle's poll. The NOPs start on even cycles after the reset's
 * seven, so 27,395 is the last cycle of one, which does not poll; the next, from 27,396, does and
 * finds the NMI, and the entry's seven cycles are 27,398-27,404.
 */
TEST(the_nmi_enters_the_handler_at_the_cycle_the_pin_and_the_polling_give) {
    auto console = console_with({}, {rti});
    Nmis nmis;

    CHECK(console != nullptr);
    console->reset();
    console->ppu().end_write_ignore();
    console->bus().write(0x2000, 0x80, qnes::Access::data);
    run_to(*console, 27390, nmis);
    CHECK(nmis.completed.empty() && !console->ppu().nmi_line());
    run_to(*console, 27404, nmis);
    CHECK(nmis.completed.size() == 1);
    CHECK(nmis.completed[0] == 27404);  // 7 cycles from 27,398
    CHECK(console->cpu().registers().pc == 0x9000);  // about to fetch the handler's RTI
    run_to(*console, 27420, nmis);
    CHECK(nmis.completed.size() == 1);  // the RTI returned, and the pin does not trigger it again
    return true;
}

/*
 * The same, with a three-cycle LDA first, which moves the NOPs to odd cycles: now 27,395 is a NOP's
 * first cycle, whose poll comes after its dots and sees the pin they raised. The NMI is taken after
 * that NOP and the entry is 27,397-27,403, one cycle earlier than if the poll ran before the dots
 * (what the blargg ppu_vbl_nmi tests 05 and 07 rule out).
 */
TEST(a_pin_raised_in_a_cycle_is_seen_by_that_cycles_poll) {
    auto console = console_with({0xA5, 0x00}, {rti});  // LDA $00
    Nmis nmis;

    CHECK(console != nullptr);
    console->reset();
    console->ppu().end_write_ignore();
    console->bus().write(0x2000, 0x80, qnes::Access::data);
    run_to(*console, 27395, nmis);
    CHECK(nmis.completed.empty() && console->ppu().nmi_line());  // the pin rose in cycle 27,395
    run_to(*console, 27403, nmis);
    CHECK(nmis.completed.size() == 1 && nmis.completed[0] == 27403);
    return true;
}

TEST(with_nmi_disabled_no_nmi_comes) {
    auto console = console_with({}, {rti});
    Nmis nmis;

    CHECK(console != nullptr);
    console->reset();
    run_to(*console, 3 * cycles_per_frame, nmis);
    CHECK(nmis.completed.empty());
    return true;
}

/* One NMI a frame: the pin stays up through vblank, and only its rising edge counts. */
TEST(one_nmi_per_vblank) {
    auto console = console_with({}, {rti});
    Nmis nmis;

    CHECK(console != nullptr);
    console->reset();
    console->ppu().end_write_ignore();
    console->bus().write(0x2000, 0x80, qnes::Access::data);
    run_to(*console, 3 * cycles_per_frame, nmis);
    CHECK(nmis.completed.size() == 3);
    CHECK(nmis.completed[0] == 27404);
    /* A frame is 89,342 dots, 29,780.67 cycles; the entries are 29,780 to 29,782 cycles apart. */
    CHECK(nmis.completed[1] - nmis.completed[0] >= 29780 &&
          nmis.completed[1] - nmis.completed[0] <= 29782);
    return true;
}

/* A status read as the flag rises, before the pin: the flag is read and the frame has no NMI. */
TEST(a_status_read_at_241_1_keeps_the_nmi_from_firing) {
    auto console = console_with({}, {rti});
    Nmis nmis;

    CHECK(console != nullptr);
    console->reset();
    console->ppu().end_write_ignore();
    console->bus().write(0x2000, 0x80, qnes::Access::data);
    run_to(*console, 27394, nmis);  // 82,182 dots: the beam is at (241,1)
    CHECK(console->ppu().scanline() == 241 && console->ppu().dot() == 1);
    CHECK((console->bus().read(0x2002, qnes::Access::data) & 0x80) != 0);
    CHECK(!console->ppu().vblank());
    run_to(*console, 28500, nmis);
    CHECK(nmis.completed.empty());
    /* The next frame is as usual. */
    run_to(*console, 27404 + cycles_per_frame + 10, nmis);
    CHECK(nmis.completed.size() == 1);
    return true;
}

/* A read three dots later, (241,4), finds the pin up and the CPU holding the edge: NMI comes. */
TEST(a_status_read_at_241_4_is_too_late) {
    auto console = console_with({}, {rti});
    Nmis nmis;

    CHECK(console != nullptr);
    console->reset();
    console->ppu().end_write_ignore();
    console->bus().write(0x2000, 0x80, qnes::Access::data);
    run_to(*console, 27395, nmis);  // 82,185 dots: (241,4)
    CHECK(console->ppu().scanline() == 241 && console->ppu().dot() == 4);
    CHECK((console->bus().read(0x2002, qnes::Access::data) & 0x80) != 0);
    run_to(*console, 27410, nmis);
    CHECK(nmis.completed.size() == 1 && nmis.completed[0] == 27404);
    return true;
}

/* NMI enabled in the middle of vblank: it comes at once, and again for each new enable. */
TEST(enabling_nmi_in_vblank_gives_an_immediate_nmi) {
    auto console = console_with({}, {rti});
    Nmis nmis;

    CHECK(console != nullptr);
    console->reset();
    console->ppu().end_write_ignore();
    run_to(*console, 27500, nmis);
    CHECK(console->ppu().vblank() && nmis.completed.empty());
    /* Enabled after cycle 27,500, the first of a NOP (even cycles start them), so the pin is seen
     * by 27,501, the second. The poll of the next NOP, in its first cycle 27,502, finds it: the
     * entry is 27,504-27,510. */
    console->bus().write(0x2000, 0x80, qnes::Access::data);
    run_to(*console, 27520, nmis);
    CHECK(nmis.completed.size() == 1);
    CHECK(nmis.completed[0] == 27510);

    /* Toggling the bit off and on in the same vblank is another edge, if the CPU sees the pin
     * down for a cycle in between, as it would with two stores. */
    console->bus().write(0x2000, 0x00, qnes::Access::data);
    run_to(*console, console->cpu_cycles() + 1, nmis);
    console->bus().write(0x2000, 0x80, qnes::Access::data);
    run_to(*console, 27560, nmis);
    CHECK(nmis.completed.size() == 2);
    return true;
}

/*
 * The first frame's NMI on PAL, worked as the NTSC one below: the flag rises at line 241, dot 1,
 * the pin 2 dots later, at the 82,184th dot. A PAL cycle c has run 16c/5 dots (rounded down), so
 * cycle 25,683 runs dots 82,183-82,185 and the pin rises in it. The NOPs start on even cycles
 * after the reset, so 25,683 ends one and the poll of the next, 25,684, takes the NMI; the entry's
 * seven cycles are 25,686-25,692.
 */
TEST(the_pal_nmi_enters_the_handler_at_the_cycle_the_pin_and_the_polling_give) {
    auto console = pal_console_with({}, {rti});
    Nmis nmis;

    CHECK(console != nullptr);
    console->reset();
    console->ppu().end_write_ignore();
    console->bus().write(0x2000, 0x80, qnes::Access::data);
    run_to(*console, 25680, nmis);
    CHECK(nmis.completed.empty() && !console->ppu().nmi_line());
    run_to(*console, 25692, nmis);
    CHECK(nmis.completed.size() == 1);
    CHECK(nmis.completed[0] == 25692);
    return true;
}

}  // namespace

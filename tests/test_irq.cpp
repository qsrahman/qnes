/* The CPU's IRQ line as the OR of every source, and what the CPU does with it. */
#include <console.h>
#include <irq_source.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "test_common.h"

namespace {

using qnes::Console;

/* A source the test raises and clears by hand. */
class FakeSource : public qnes::IrqSource {
public:
    bool irq_asserted() const override { return asserted; }

    bool asserted = false;
};

/* CLI; JMP * at $8000, and a handler at $A000 that counts its entries in $10: INC $10; RTI. */
std::unique_ptr<Console> console_with_handler(bool enable_interrupts = true) {
    const std::uint8_t first = enable_interrupts ? 0x58 : 0xEA;
    const std::vector<std::uint8_t> program = {first, 0x4C, 0x01, 0x80};  // CLI or NOP; JMP $8001
    auto nrom = board(program, {}, {0xE6, 0x10, 0x40});      // INC $10; RTI

    return nrom ? std::make_unique<Console>(std::move(nrom)) : nullptr;
}

unsigned entries(Console& console) {
    return console.bus().peek(0x0010);
}

void run(Console& console, unsigned cycles) {
    for (unsigned i = 0; i < cycles; ++i) {
        (void)console.tick();
    }
}

/* The line follows the sources a cycle behind: up with one, down with none. */
TEST(the_line_is_asserted_while_a_source_is_and_released_when_it_clears) {
    auto console = console_with_handler(false);
    FakeSource source;

    CHECK(console != nullptr);
    console->add_irq_source(source);
    run(*console, 20);
    CHECK(!console->cpu().snapshot().irq);
    source.asserted = true;
    (void)console->tick();
    CHECK(!console->cpu().snapshot().irq);  // not yet: the CPU sees the line a cycle late
    (void)console->tick();
    CHECK(console->cpu().snapshot().irq);
    run(*console, 5);
    CHECK(console->cpu().snapshot().irq);  // level, not an edge
    source.asserted = false;
    (void)console->tick();
    CHECK(console->cpu().snapshot().irq);
    (void)console->tick();
    CHECK(!console->cpu().snapshot().irq);
    return true;
}

/* Open-collector: the line is low while any source holds it. */
TEST(the_line_is_the_or_of_all_sources) {
    auto console = console_with_handler(false);
    FakeSource a;
    FakeSource b;
    FakeSource c;

    CHECK(console != nullptr);
    console->add_irq_source(a);
    console->add_irq_source(b);
    console->add_irq_source(c);
    run(*console, 20);
    b.asserted = true;
    run(*console, 2);
    CHECK(console->cpu().snapshot().irq);
    c.asserted = true;
    run(*console, 2);
    CHECK(console->cpu().snapshot().irq);
    b.asserted = false;
    run(*console, 2);
    CHECK(console->cpu().snapshot().irq);  // c still holds it
    c.asserted = false;
    run(*console, 2);
    CHECK(!console->cpu().snapshot().irq);
    return true;
}

/* A source added in the middle of a run counts from then on. */
TEST(a_source_added_later_is_polled_from_then_on) {
    auto console = console_with_handler(false);
    FakeSource early;
    FakeSource late;

    CHECK(console != nullptr);
    console->add_irq_source(early);
    run(*console, 10);
    late.asserted = true;
    console->add_irq_source(late);
    run(*console, 2);
    CHECK(console->cpu().snapshot().irq);
    return true;
}

/* The CPU takes it: with I clear, the handler runs; it runs again while the source still holds the
 * line (level-triggered), and stops when the source is cleared. */
TEST(the_cpu_takes_an_irq_while_the_line_is_held_and_not_after) {
    auto console = console_with_handler();
    FakeSource source;

    CHECK(console != nullptr);
    console->add_irq_source(source);
    run(*console, 30);
    CHECK(entries(*console) == 0);
    source.asserted = true;
    run(*console, 200);
    const unsigned held = entries(*console);

    CHECK(held > 3);  // every ~13 cycles, as nothing acknowledged it
    source.asserted = false;
    run(*console, 20);  // an entry in progress finishes
    const unsigned after = entries(*console);

    run(*console, 200);
    CHECK(entries(*console) == after);
    return true;
}

TEST(a_pulse_of_one_cycle_gives_one_irq_if_it_is_seen) {
    auto console = console_with_handler();
    FakeSource source;

    CHECK(console != nullptr);
    console->add_irq_source(source);
    run(*console, 30);
    source.asserted = true;
    for (unsigned i = 0; i < 40 && entries(*console) == 0; ++i) {
        (void)console->tick();
        if (i == 2) {
            source.asserted = false;  // held for three cycles, which an instruction poll sees
        }
    }
    source.asserted = false;
    run(*console, 100);
    CHECK(entries(*console) == 1);
    return true;
}

/* While I is set the CPU leaves it, however long it is held, and takes it once I is cleared. */
TEST(the_i_flag_masks_the_line) {
    // SEI; (a long wait); CLI; JMP *
    auto nrom = board({0x78, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0x58, 0x4C, 0x09, 0x80},
                      {}, {0xE6, 0x10, 0x40});
    FakeSource source;

    CHECK(nrom != nullptr);
    Console console(std::move(nrom));

    console.add_irq_source(source);
    source.asserted = true;
    run(console, 14 + 7);  // reset, SEI and the NOPs up to CLI
    CHECK(entries(console) == 0);
    run(console, 100);
    CHECK(entries(console) > 0);  // CLI ran: now taken
    return true;
}

}  // namespace

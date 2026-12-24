/* The standard controller's shift register and its ports on the CPU's bus. */
#include <console.h>
#include <controller.h>
#include <cpu_bus.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "test_common.h"

namespace {

using qnes::Access;
using qnes::Controller;
using qnes::CpuBus;
using qnes::Ppu;
namespace button = qnes::button;

constexpr Access kind = Access::data;

/* All eight serial reads, as a mask with the first read in bit 0. */
std::uint8_t read_eight(Controller& controller) {
    std::uint8_t out = 0;

    for (unsigned i = 0; i < 8; ++i) {
        out = static_cast<std::uint8_t>(out | (controller.read() << i));
    }
    return out;
}

/* The latch: strobe high then low holds the buttons, and the reads give A first, then B, Select,
 * Start, Up, Down, Left, Right. */
TEST(the_buttons_come_out_in_order_after_a_strobe) {
    Controller controller;

    controller.set_buttons(button::a | button::select | button::up | button::right);
    controller.set_strobe(true);
    controller.set_strobe(false);
    const bool want[8] = {true, false, true, false, true, false, false, true};

    for (unsigned i = 0; i < 8; ++i) {
        CHECK((controller.read() == 1) == want[i]);
    }
    return true;
}

TEST(each_button_is_its_own_position) {
    for (unsigned i = 0; i < 8; ++i) {
        Controller controller;

        controller.set_buttons(static_cast<std::uint8_t>(1U << i));
        controller.set_strobe(true);
        controller.set_strobe(false);
        CHECK(read_eight(controller) == 1U << i);
    }
    return true;
}

TEST(after_eight_reads_an_official_controller_gives_ones) {
    Controller controller;

    controller.set_buttons(0x00);
    controller.set_strobe(true);
    controller.set_strobe(false);
    CHECK(read_eight(controller) == 0x00);
    for (unsigned i = 0; i < 20; ++i) {
        CHECK(controller.read() == 1);
    }
    return true;
}

TEST(the_buttons_are_frozen_when_the_strobe_falls) {
    Controller controller;

    controller.set_buttons(button::b);
    controller.set_strobe(true);
    controller.set_strobe(false);
    controller.set_buttons(button::a | button::start);  // pressed after the latch: not seen
    CHECK(read_eight(controller) == button::b);
    return true;
}

TEST(while_the_strobe_is_high_a_read_gives_the_current_a) {
    Controller controller;

    controller.set_strobe(true);
    controller.set_buttons(0x00);
    CHECK(controller.read() == 0 && controller.read() == 0);
    controller.set_buttons(button::a);  // the register follows the buttons while it is loading
    CHECK(controller.read() == 1 && controller.read() == 1);
    controller.set_buttons(button::b);
    CHECK(controller.read() == 0);
    controller.set_strobe(false);       // holds what it has: B
    CHECK(read_eight(controller) == button::b);
    return true;
}

TEST(a_new_strobe_starts_the_read_out_again) {
    Controller controller;

    controller.set_buttons(button::start);
    controller.set_strobe(true);
    controller.set_strobe(false);
    (void)controller.read();
    (void)controller.read();
    controller.set_strobe(true);
    controller.set_strobe(false);
    CHECK(read_eight(controller) == button::start);
    return true;
}

/* The ports on the bus. A write to $4016 strobes both controllers, and a read of $4016 or $4017
 * is the one controller's bit 0 over the bus's bits 7-5, with bits 4-1 clear. */
struct Rig {
    std::unique_ptr<qnes::Nrom> nrom = board({});
    Ppu ppu;
    CpuBus bus{*nrom, ppu};

    void latch() {
        bus.write(0x4016, 0x01, kind);
        bus.write(0x4016, 0x00, kind);
    }
};

TEST(the_ports_read_the_two_controllers_after_one_strobe) {
    Rig rig;

    rig.bus.controller(0).set_buttons(button::a);
    rig.bus.controller(1).set_buttons(button::b);
    rig.latch();
    CHECK((rig.bus.read(0x4016, kind) & 1) == 1);  // A of controller 1
    CHECK((rig.bus.read(0x4017, kind) & 1) == 0);  // A of controller 2
    CHECK((rig.bus.read(0x4016, kind) & 1) == 0);  // B of controller 1
    CHECK((rig.bus.read(0x4017, kind) & 1) == 1);  // B of controller 2
    return true;
}

TEST(a_port_read_has_the_bus_in_bits_7_to_5_and_zeros_in_bits_4_to_1) {
    Rig rig;

    rig.bus.controller(0).set_buttons(button::a);
    rig.bus.write(0x0000, 0xFE, kind);  // the bus holds $FE
    rig.latch();                        // and then $00 from the strobe's second write
    rig.bus.write(0x0000, 0xFE, kind);
    CHECK(rig.bus.read(0x4016, kind) == 0xE1);  // bits 7-5 from the bus, bit 0 the button
    /* That read left $E1 on the bus; the next sees its upper bits ("the previous read"). */
    CHECK(rig.bus.read(0x4016, kind) == 0xE0);
    rig.bus.write(0x0000, 0x40, kind);
    CHECK(rig.bus.read(0x4017, kind) == 0x40);  // the usual $40 from a read of the high byte
    return true;
}

TEST(the_strobe_is_bit_0_only_and_a_write_to_4017_does_not_reach_the_controllers) {
    Rig rig;

    rig.bus.controller(0).set_buttons(button::b);
    rig.bus.write(0x4016, 0xFE, kind);  // bit 0 clear: not a strobe
    rig.bus.write(0x4016, 0x00, kind);
    CHECK((rig.bus.read(0x4016, kind) & 1) == 0);  // nothing was latched
    rig.bus.write(0x4016, 0x03, kind);             // bit 0 set with others: a strobe
    rig.bus.write(0x4016, 0x02, kind);             // and bit 0 clear again
    (void)rig.bus.read(0x4016, kind);
    CHECK((rig.bus.read(0x4016, kind) & 1) == 1);  // B
    rig.latch();
    rig.bus.write(0x4017, 0x01, kind);  // the APU's, not a strobe: no reload while shifting
    CHECK((rig.bus.read(0x4016, kind) & 1) == 0);
    CHECK((rig.bus.read(0x4016, kind) & 1) == 1);  // B, still on its way out
    return true;
}

TEST(peek_does_not_shift_the_controller) {
    Rig rig;

    rig.bus.controller(0).set_buttons(button::a | button::b);
    rig.latch();
    (void)rig.bus.peek(0x4016);
    (void)rig.bus.peek(0x4016);
    CHECK((rig.bus.read(0x4016, kind) & 1) == 1);  // still A
    CHECK((rig.bus.read(0x4016, kind) & 1) == 1);  // then B
    return true;
}

/* A program reads the controller the way games do: strobe, then eight reads of $4016, each LSR'd
 * into a byte in RAM (the ROM's code is the test; its result is the buttons). */
TEST(a_program_reads_the_buttons_through_the_console) {
    // LDA #1; STA $4016; LDA #0; STA $4016; LDX #8
    // loop: LDA $4016; LSR A; ROR $00; DEX; BNE loop; JMP *
    const std::vector<std::uint8_t> program = {
        0xA9, 0x01, 0x8D, 0x16, 0x40, 0xA9, 0x00, 0x8D, 0x16, 0x40, 0xA2, 0x08,
        0xAD, 0x16, 0x40, 0x4A, 0x66, 0x00, 0xCA, 0xD0, 0xF7, 0x4C, 0x15, 0x80,
    };
    auto nrom = board(program);

    CHECK(nrom != nullptr);
    qnes::Console console(std::move(nrom));

    console.controller(0).set_buttons(button::a | button::start | button::left);
    for (unsigned i = 0; i < 400; ++i) {
        (void)console.tick();
    }
    CHECK(console.bus().peek(0x0000) == (button::a | button::start | button::left));
    return true;
}

}  // namespace

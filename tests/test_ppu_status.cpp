/* The PPU's $2000-$2002 registers, the vblank flag and the NMI pin. */
#include <ppu.h>

#include <cstdint>

#include "test_common.h"
#include "test_ppu.h"

namespace {

using qnes::Ppu;

TEST(control_and_mask_keep_what_was_written) {
    Ppu ppu;
    ppu.end_write_ignore();

    ppu.write_register(0, 0xA5);
    ppu.write_register(1, 0x5A);
    CHECK(ppu.ctrl() == 0xA5 && ppu.mask() == 0x5A);
    ppu.write_register(0, 0x00);
    CHECK(ppu.ctrl() == 0x00 && ppu.mask() == 0x5A);
    return true;
}

/* Write-only ports return the latch, and any write, $2002's included, loads it. */
TEST(the_io_latch_is_what_write_only_ports_return) {
    Ppu ppu;
    ppu.end_write_ignore();

    for (const unsigned reg : {0u, 1u, 3u, 5u, 6u}) {
        CHECK(ppu.read_register(reg) == ppu.io_bus());
    }
    for (unsigned reg = 0; reg < 8; ++reg) {
        const auto value = static_cast<std::uint8_t>(0x10 + reg);

        ppu.write_register(reg, value);
        CHECK(ppu.io_bus() == value);
        CHECK(ppu.read_register(0) == value && ppu.read_register(5) == value);
    }
    ppu.write_register(2, 0xC3);  // the status register ignores the value but the latch takes it
    CHECK(ppu.io_bus() == 0xC3);
    CHECK(ppu.ctrl() == 0x10 && ppu.mask() == 0x11);
    return true;
}

void run_dots(Ppu& ppu, std::uint64_t dots) {
    for (std::uint64_t i = 0; i < dots; ++i) {
        ppu.tick();
    }
}

/* A bit not refreshed with a 1 for `io_decay_dots` reads 0: still 1 at that age, 0 a dot later. */
TEST(the_latch_decays_to_zero) {
    Ppu ppu;

    ppu.write_register(2, 0xFF);
    run_dots(ppu, Ppu::io_decay_dots);
    CHECK(ppu.read_register(0) == 0xFF);
    run_dots(ppu, 1);
    CHECK(ppu.read_register(0) == 0x00);
    CHECK(ppu.io_bus() == 0x00);
    return true;
}

/* Reading a write-only port returns the latch and does not refresh it; a write does. */
TEST(a_read_of_a_write_only_port_does_not_refresh_the_latch_but_a_write_does) {
    Ppu ppu;

    ppu.write_register(2, 0xFF);
    run_dots(ppu, Ppu::io_decay_dots / 2);
    CHECK(ppu.read_register(0) == 0xFF);
    run_dots(ppu, Ppu::io_decay_dots / 2 + 2);
    CHECK(ppu.read_register(0) == 0x00);

    ppu.write_register(2, 0xFF);
    run_dots(ppu, Ppu::io_decay_dots / 2);
    ppu.write_register(2, 0xFF);
    run_dots(ppu, Ppu::io_decay_dots / 2 + 2);
    CHECK(ppu.read_register(0) == 0xFF);
    return true;
}

/* A bit written as 0 has nothing to decay, and one that is 1 decays on its own schedule. */
TEST(each_bit_of_the_latch_decays_from_when_it_was_last_set) {
    Ppu ppu;

    ppu.write_register(2, 0x0F);
    run_dots(ppu, Ppu::io_decay_dots * 2 / 3);
    ppu.write_register(2, 0xF1);  // bits 7-4 and 0 set now, bits 3-1 cleared
    run_dots(ppu, Ppu::io_decay_dots * 2 / 3);
    CHECK(ppu.read_register(0) == 0xF1);
    return true;
}

/* A palette read answers with the latch in bits 7-6 and refreshes only the six it defines. */
TEST(a_palette_read_refreshes_the_low_six_bits_of_the_latch_only) {
    Ppu ppu;
    ppu.end_write_ignore();

    ppu.write_register(6, 0x3F);
    ppu.write_register(6, 0x00);
    ppu.write_register(7, 0x3F);  // entry 0 is $3F
    ppu.write_register(6, 0x3F);
    ppu.write_register(6, 0x00);
    ppu.write_register(2, 0xFF);
    run_dots(ppu, Ppu::io_decay_dots * 2 / 3);
    CHECK(ppu.read_register(7) == 0xFF);  // the latch is still whole
    run_dots(ppu, Ppu::io_decay_dots * 2 / 3);
    CHECK(ppu.read_register(0) == 0x3F);  // bits 7-6 decayed, bits 5-0 were refreshed
    return true;
}

/* The flag in bit 7, the latch in bits 4-0, and the flags only in the latch's bits 7-5. */
TEST(a_status_read_returns_the_flag_over_the_latch_and_clears_it) {
    Ppu ppu = at(241, 1);

    CHECK(ppu.vblank());
    ppu.write_register(0, 0x1F);
    CHECK(ppu.read_register(2) == 0x9F);
    CHECK(!ppu.vblank());
    CHECK(ppu.io_bus() == 0x9F);  // the flag went onto the latch
    CHECK(ppu.read_register(0) == 0x9F);
    CHECK(ppu.read_register(2) == 0x1F);  // clear now: bit 7 off, the low five bits stay
    CHECK(ppu.io_bus() == 0x1F);
    CHECK(ppu.read_register(2) == 0x1F);

    /* Bits 6 and 5, the sprite flags, are not set by anything yet. */
    Ppu fresh;
    fresh.write_register(0, 0xFF);
    CHECK(fresh.read_register(2) == 0x1F);
    return true;
}

TEST(the_status_read_clears_the_write_toggle_and_the_others_do_not) {
    Ppu ppu;
    ppu.end_write_ignore();

    CHECK(!ppu.write_toggle());
    ppu.write_register(5, 0x00);
    CHECK(ppu.write_toggle());
    ppu.write_register(6, 0x00);
    CHECK(!ppu.write_toggle());
    ppu.write_register(6, 0x00);
    CHECK(ppu.write_toggle());
    /* The other registers and other reads leave it alone. */
    ppu.write_register(0, 0xFF);
    ppu.write_register(1, 0xFF);
    ppu.write_register(3, 0xFF);
    (void)ppu.read_register(0);
    CHECK(ppu.write_toggle());
    (void)ppu.read_register(2);
    CHECK(!ppu.write_toggle());
    return true;
}

/*
 * A status read on the dot before the flag is set returns it clear and stops it being set; on the
 * dots after, it returns it set and clears it. (What the NMI does in these cases is step 3.3.)
 */
TEST(the_vblank_race) {
    Ppu before = at(241, 0);

    CHECK(!before.vblank());
    CHECK((before.read_register(2) & 0x80) == 0);
    before.tick();
    CHECK(before.scanline() == 241 && before.dot() == 1);
    CHECK(!before.vblank());  // never set this frame
    for (unsigned i = 0; i < 20; ++i) {
        before.tick();
    }
    CHECK(!before.vblank());
    /* The next frame is not affected. */
    const Trace next = run(before, Ppu::dots_per_line * Ppu::lines_per_frame);
    CHECK(next.rises.size() == 1 && next.rises[0].scanline == 241 && next.rises[0].dot == 1);

    for (unsigned dot = 1; dot <= 3; ++dot) {
        Ppu after = at(241, dot);

        CHECK(after.vblank());
        CHECK((after.read_register(2) & 0x80) != 0);
        CHECK(!after.vblank());
        after.tick();
        CHECK(!after.vblank());  // it stays cleared until the next frame
    }
    /* A read a dot earlier still, on line 240, has nothing to do with it. */
    Ppu early = at(240, 340);

    CHECK((early.read_register(2) & 0x80) == 0);
    early.tick();
    early.tick();
    CHECK(early.vblank());
    return true;
}

/* The flag falls by itself on the pre-render line, and a read of a clear flag changes nothing. */
TEST(a_status_read_after_the_flag_has_fallen_changes_nothing_else) {
    Ppu ppu = at(261, 2);

    CHECK(!ppu.vblank());
    CHECK((ppu.read_register(2) & 0x80) == 0);
    ppu.tick();
    CHECK(ppu.scanline() == 261 && ppu.dot() == 3 && !ppu.vblank());
    return true;
}

TEST(reset_clears_control_mask_toggle_and_flag_and_puts_the_beam_at_the_origin) {
    Ppu ppu = at(241, 1);

    ppu.write_register(0, 0x80);
    ppu.write_register(1, 0x1E);
    ppu.write_register(5, 0x00);
    ppu.reset();
    CHECK(ppu.ctrl() == 0 && ppu.mask() == 0 && !ppu.write_toggle());
    CHECK(!ppu.vblank() && ppu.scanline() == 0 && ppu.dot() == 0);
    ppu.tick();
    CHECK(ppu.scanline() == 0 && ppu.dot() == 1);
    return true;
}

/* The pin rises 2 dots after the flag when NMI is enabled, and stays up until the flag goes. */
TEST(the_nmi_line_rises_two_dots_after_the_flag_and_falls_with_it) {
    Ppu ppu;
    ppu.end_write_ignore();

    ppu.write_register(0, 0x80);
    CHECK(!ppu.nmi_line());
    const Trace trace = run(ppu, Ppu::dots_per_line * Ppu::lines_per_frame);
    CHECK(trace.rises.size() == 1);

    Ppu probe;
    probe.end_write_ignore();
    probe.write_register(0, 0x80);
    for (unsigned i = 0; i < 241 * Ppu::dots_per_line + 2; ++i) {
        probe.tick();
        CHECK(!probe.nmi_line());  // not yet: the flag is up at (241,1), the pin only at (241,3)
    }
    CHECK(probe.scanline() == 241 && probe.dot() == 2 && probe.vblank());
    probe.tick();
    CHECK(probe.dot() == 3 && probe.nmi_line());
    while (probe.scanline() != 261 || probe.dot() != 1) {
        CHECK(probe.nmi_line());  // up through the whole of vblank
        probe.tick();
    }
    CHECK(!probe.vblank() && !probe.nmi_line());  // down with the flag on the pre-render line
    return true;
}

TEST(without_the_enable_bit_the_pin_stays_down) {
    Ppu ppu;
    const Trace trace = run(ppu, 2 * Ppu::dots_per_line * Ppu::lines_per_frame);

    CHECK(trace.rises.size() == 2 && !ppu.nmi_line());
    Ppu probe;
    for (unsigned i = 0; i < 242 * Ppu::dots_per_line; ++i) {
        probe.tick();
        CHECK(!probe.nmi_line());
    }
    return true;
}

/* A status read in the first dots after the flag is set keeps the pin from ever rising. */
TEST(a_status_read_in_the_first_three_dots_cancels_the_nmi) {
    for (unsigned dot = 0; dot <= 2; ++dot) {
        Ppu ppu = at(241, dot);

        ppu.write_register(0, 0x80);
        (void)ppu.read_register(2);
        for (unsigned i = 0; i < 100; ++i) {
            ppu.tick();
            CHECK(!ppu.nmi_line());
        }
    }
    /* From the dot after that the pin is up already, and a read only takes it down. */
    Ppu late = at(241, 3);

    late.write_register(0, 0x80);  // (with the flag up, this raises it at once, as it should)
    CHECK(late.nmi_line());
    Ppu enabled_before;
    enabled_before.end_write_ignore();
    enabled_before.write_register(0, 0x80);
    for (unsigned i = 0; i < 241 * Ppu::dots_per_line + 3; ++i) {
        enabled_before.tick();
    }
    CHECK(enabled_before.nmi_line());
    (void)enabled_before.read_register(2);
    CHECK(!enabled_before.nmi_line());
    return true;
}

/* Setting bit 7 while the flag is up raises the pin at once; clearing it, or toggling, follows. */
TEST(enabling_nmi_during_vblank_raises_the_pin_at_once) {
    Ppu ppu = at(250, 10);

    CHECK(ppu.vblank() && !ppu.nmi_line());
    ppu.write_register(0, 0x80);
    CHECK(ppu.nmi_line());
    ppu.write_register(0, 0x00);
    CHECK(!ppu.nmi_line());
    ppu.write_register(0, 0x81);  // a second enable is a second rising edge
    CHECK(ppu.nmi_line());
    ppu.write_register(0, 0x80);  // already enabled: no change
    CHECK(ppu.nmi_line());

    /* With the flag clear, enabling does nothing yet. */
    Ppu outside = at(100, 0);
    outside.write_register(0, 0x80);
    CHECK(!outside.nmi_line());
    /* A read that clears the flag takes the pin down, and enabling again then does nothing. */
    (void)ppu.read_register(2);
    CHECK(!ppu.nmi_line());
    ppu.write_register(0, 0x00);
    ppu.write_register(0, 0x80);
    CHECK(!ppu.nmi_line());
    return true;
}

/* Disabling in the two dots before the pin rises means it never does. */
TEST(disabling_before_the_pin_rises_cancels_it) {
    Ppu ppu;

    ppu.write_register(0, 0x80);
    for (unsigned i = 0; i < 241 * Ppu::dots_per_line + 2; ++i) {
        ppu.tick();
    }
    ppu.write_register(0, 0x00);
    for (unsigned i = 0; i < 10; ++i) {
        ppu.tick();
        CHECK(!ppu.nmi_line());
    }
    return true;
}

/* Modeled, not documented: a write that leaves the enable bit set does not hurry the pin. */
TEST(a_write_that_keeps_nmi_enabled_does_not_raise_the_pin_early) {
    Ppu ppu;
    ppu.end_write_ignore();

    ppu.write_register(0, 0x80);
    for (unsigned i = 0; i < 241 * Ppu::dots_per_line + 2; ++i) {
        ppu.tick();
    }
    CHECK(ppu.vblank() && !ppu.nmi_line());
    ppu.write_register(0, 0x81);
    CHECK(!ppu.nmi_line());
    ppu.tick();
    CHECK(ppu.nmi_line());
    return true;
}

TEST(reset_drops_the_pin) {
    Ppu ppu = at(250, 0);

    ppu.write_register(0, 0x80);
    CHECK(ppu.nmi_line());
    ppu.reset();
    CHECK(!ppu.nmi_line() && !ppu.vblank());
    return true;
}

/*
 * The write-ignore window after power-on (PLAN.md, Open decisions): $2000, $2001, $2005 and $2006
 * do nothing until 261 * 341 - 1 dots have run, and the first write that counts is the one whose
 * cycle starts at that dot (the pre-render line's dot 340 before it, absolute dot 89,000).
 */
constexpr unsigned window = 261 * Ppu::dots_per_line - 1;

Ppu after_dots(unsigned dots) {
    Ppu ppu;

    for (unsigned i = 0; i < dots; ++i) {
        ppu.tick();
    }
    return ppu;
}

TEST(writes_to_the_four_registers_are_ignored_until_the_window_ends) {
    Ppu early = after_dots(window - 1);
    Ppu on_time = after_dots(window);

    early.write_register(0, 0x83);
    early.write_register(1, 0x1E);
    early.write_register(5, 0x7D);
    early.write_register(6, 0x21);
    CHECK(early.ctrl() == 0 && early.mask() == 0 && !early.write_toggle());
    CHECK(early.t() == 0 && early.v() == 0 && early.fine_x() == 0);
    CHECK(early.io_bus() == 0x21);  // the latch still took the value
    on_time.write_register(0, 0x83);
    on_time.write_register(1, 0x1E);
    on_time.write_register(5, 0x7D);
    CHECK(on_time.ctrl() == 0x83 && on_time.mask() == 0x1E && on_time.write_toggle());
    CHECK(on_time.fine_x() == 5);
    return true;
}

/* An ignored write is no first write: the next one that counts is taken as the first. */
TEST(an_ignored_write_does_not_flip_the_toggle) {
    Ppu ppu = after_dots(window - 3);

    ppu.write_register(6, 0x21);
    ppu.write_register(5, 0x08);
    CHECK(!ppu.write_toggle());
    for (unsigned i = 0; i < 3; ++i) {
        ppu.tick();
    }
    ppu.write_register(6, 0x21);
    CHECK(ppu.write_toggle());
    ppu.write_register(6, 0x34);
    CHECK(!ppu.write_toggle() && ppu.v() == 0x2134);
    return true;
}

TEST(the_window_does_not_cover_the_other_ports) {
    Ppu ppu;

    ppu.write_register(3, 0x10);
    ppu.write_register(4, 0xAB);
    CHECK(ppu.oam_addr() == 0x11);
    ppu.write_register(7, 0x55);  // $2007 writes count in the window
    CHECK(ppu.v() == 1);
    return true;
}

/* The reset button starts the window again, whatever the beam is doing. */
TEST(reset_starts_the_window_again) {
    Ppu ppu = after_dots(window + 500);

    ppu.write_register(0, 0x80);
    CHECK(ppu.ctrl() == 0x80 && ppu.write_ignore_dots() == 0);
    ppu.reset();
    ppu.write_register(1, 0x1E);
    CHECK(ppu.mask() == 0 && ppu.write_ignore_dots() == window);
    for (unsigned i = 0; i < window; ++i) {
        ppu.tick();
    }
    ppu.write_register(1, 0x1E);
    CHECK(ppu.mask() == 0x1E);
    return true;
}

TEST(the_pal_window_ends_at_its_own_pre_render_line) {
    auto nrom = board({});
    Ppu ppu(*nrom, qnes::Region::pal);

    CHECK(ppu.write_ignore_dots() == 311 * Ppu::dots_per_line - 1);
    return true;
}

}  // namespace

/* The PPU's frame timing, one dot at a time. */
#include <ppu.h>

#include <cstdint>
#include <vector>

#include "test_common.h"

namespace {

using qnes::Ppu;

constexpr std::uint64_t full_frame = 341 * 262;  // 89342

struct Edge {
    std::uint64_t dots;  // the dots run, counting the tick that did it
    unsigned scanline;
    unsigned dot;
};

/* Runs `frames` frames' worth of dots and records where the vblank flag rose and fell, and where
 * the beam wrapped to the top of the picture. */
struct Trace {
    std::vector<Edge> rises, falls, wraps;
};

Trace run(Ppu& ppu, std::uint64_t dots) {
    Trace trace;
    bool vblank = ppu.vblank();
    unsigned previous_line = ppu.scanline();

    for (std::uint64_t i = 0; i < dots; ++i) {
        ppu.tick();
        const Edge now{ppu.dots(), ppu.scanline(), ppu.dot()};

        if (ppu.vblank() && !vblank) {
            trace.rises.push_back(now);
        } else if (!ppu.vblank() && vblank) {
            trace.falls.push_back(now);
        }
        if (now.scanline == 0 && previous_line != 0) {
            trace.wraps.push_back(now);
        }
        vblank = ppu.vblank();
        previous_line = now.scanline;
    }
    return trace;
}

bool starts_at_the_top_left_with_vblank_clear() {
    Ppu ppu;

    CHECK(ppu.scanline() == 0 && ppu.dot() == 0 && ppu.dots() == 0 && !ppu.vblank());
    ppu.tick();
    CHECK(ppu.scanline() == 0 && ppu.dot() == 1 && ppu.dots() == 1);
    return true;
}

bool a_line_is_341_dots_and_a_frame_262_lines() {
    Ppu ppu;

    for (int i = 0; i < 340; ++i) {
        ppu.tick();
    }
    CHECK(ppu.scanline() == 0 && ppu.dot() == 340);
    ppu.tick();
    CHECK(ppu.scanline() == 1 && ppu.dot() == 0);
    for (std::uint64_t i = 341; i < full_frame; ++i) {
        ppu.tick();
    }
    CHECK(ppu.scanline() == 0 && ppu.dot() == 0 && ppu.dots() == full_frame);
    return true;
}

/* Vblank is set at line 241, dot 1, and cleared at line 261, dot 1: 20 lines (6820 dots) later. */
bool vblank_rises_at_241_1_and_falls_at_261_1() {
    Ppu ppu;
    const Trace trace = run(ppu, 2 * full_frame);

    CHECK(trace.rises.size() == 2 && trace.falls.size() == 2);
    CHECK(trace.rises[0].scanline == 241 && trace.rises[0].dot == 1);
    CHECK(trace.rises[0].dots == 241 * 341 + 1);  // that many ticks take (0,0) to (241,1)
    CHECK(trace.falls[0].scanline == 261 && trace.falls[0].dot == 1);
    CHECK(trace.falls[0].dots - trace.rises[0].dots == 6820);
    CHECK(trace.rises[1].scanline == 241 && trace.rises[1].dot == 1);
    CHECK(trace.rises[1].dots - trace.rises[0].dots == full_frame);
    CHECK(trace.falls[1].dots - trace.falls[0].dots == full_frame);
    return true;
}

/* Rendering off: every frame is 89342 dots, however many go by. */
bool without_rendering_no_frame_is_short() {
    Ppu ppu;
    const Trace trace = run(ppu, 5 * full_frame);

    CHECK(trace.wraps.size() == 5);
    for (std::size_t i = 1; i < trace.wraps.size(); ++i) {
        CHECK(trace.wraps[i].dots - trace.wraps[i - 1].dots == full_frame);
    }
    CHECK(ppu.dots() == 5 * full_frame && ppu.scanline() == 0 && ppu.dot() == 0);
    return true;
}

/* Rendering on: every other frame is one dot short, and (339,261) is followed by (0,0). */
bool with_rendering_every_other_frame_is_one_dot_short() {
    Ppu ppu;

    ppu.write_register(1, 0x08);
    const Trace trace = run(ppu, 4 * full_frame);

    CHECK(trace.wraps.size() == 4);
    CHECK(trace.wraps[0].dots == full_frame - 1);  // the first frame is even; its end is the skip
    CHECK(trace.wraps[1].dots - trace.wraps[0].dots == full_frame);
    CHECK(trace.wraps[2].dots - trace.wraps[1].dots == full_frame - 1);
    CHECK(trace.wraps[3].dots - trace.wraps[2].dots == full_frame);

    /* The dot itself: the tick at (339,261) lands on (0,0), and (340,261) is never visited. */
    Ppu next;
    next.write_register(1, 0x18);
    for (std::uint64_t i = 0; i < full_frame - 2; ++i) {
        next.tick();
    }
    CHECK(next.scanline() == 261 && next.dot() == 339);
    next.tick();
    CHECK(next.scanline() == 0 && next.dot() == 0);
    return true;
}

/* The skip looks at the rendering switch when it reaches the dot, not before. */
bool the_skip_follows_the_rendering_switch_at_the_last_moment() {
    Ppu ppu;

    for (std::uint64_t i = 0; i < full_frame - 3; ++i) {
        ppu.tick();
    }
    CHECK(ppu.scanline() == 261 && ppu.dot() == 338);
    ppu.write_register(1, 0x10);
    ppu.tick();
    ppu.tick();
    CHECK(ppu.scanline() == 0 && ppu.dot() == 0 && ppu.dots() == full_frame - 1);  // skipped

    Ppu late;  // switched on once dot 339 has run, at (340,261): the frame is a whole one
    for (std::uint64_t i = 0; i < full_frame - 1; ++i) {
        late.tick();
    }
    CHECK(late.scanline() == 261 && late.dot() == 340);
    late.write_register(1, 0x08);
    late.tick();
    CHECK(late.scanline() == 0 && late.dot() == 0 && late.dots() == full_frame);
    return true;
}

/* $2001 bits 3 and 4 are what turn rendering on; the left-edge and other bits do not. */
bool rendering_is_on_with_background_or_sprites() {
    Ppu ppu;

    CHECK(!ppu.rendering_enabled());
    ppu.write_register(1, 0x08);
    CHECK(ppu.rendering_enabled());
    ppu.write_register(1, 0x10);
    CHECK(ppu.rendering_enabled());
    ppu.write_register(1, 0x18);
    CHECK(ppu.rendering_enabled());
    ppu.write_register(1, 0xE7);  // everything else: greyscale, left columns, emphasis
    CHECK(!ppu.rendering_enabled());
    ppu.write_register(1, 0x00);
    CHECK(!ppu.rendering_enabled());
    return true;
}

bool control_and_mask_keep_what_was_written() {
    Ppu ppu;

    ppu.write_register(0, 0xA5);
    ppu.write_register(1, 0x5A);
    CHECK(ppu.ctrl() == 0xA5 && ppu.mask() == 0x5A);
    ppu.write_register(0, 0x00);
    CHECK(ppu.ctrl() == 0x00 && ppu.mask() == 0x5A);
    return true;
}

/* Write-only ports return the latch, and any write, $2002's included, loads it. */
bool the_io_latch_is_what_write_only_ports_return() {
    Ppu ppu;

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

/* Moves a fresh PPU to the given position with rendering off. */
Ppu at(unsigned scanline, unsigned dot) {
    Ppu ppu;

    for (unsigned i = 0; i < scanline * Ppu::dots_per_line + dot; ++i) {
        ppu.tick();
    }
    return ppu;
}

/* The flag in bit 7, the latch in bits 4-0, and the flags only in the latch's bits 7-5. */
bool a_status_read_returns_the_flag_over_the_latch_and_clears_it() {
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

bool the_status_read_clears_the_write_toggle_and_the_others_do_not() {
    Ppu ppu;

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
bool the_vblank_race() {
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
bool a_status_read_after_the_flag_has_fallen_changes_nothing_else() {
    Ppu ppu = at(261, 2);

    CHECK(!ppu.vblank());
    CHECK((ppu.read_register(2) & 0x80) == 0);
    ppu.tick();
    CHECK(ppu.scanline() == 261 && ppu.dot() == 3 && !ppu.vblank());
    return true;
}

bool reset_clears_control_mask_and_toggle_but_not_the_flag_or_beam() {
    Ppu ppu = at(241, 1);

    ppu.write_register(0, 0x80);
    ppu.write_register(1, 0x1E);
    ppu.write_register(5, 0x00);
    ppu.reset();
    CHECK(ppu.ctrl() == 0 && ppu.mask() == 0 && !ppu.write_toggle());
    CHECK(ppu.vblank() && ppu.scanline() == 241 && ppu.dot() == 1);
    return true;
}

/* The pin rises 2 dots after the flag when NMI is enabled, and stays up until the flag goes. */
bool the_nmi_line_rises_two_dots_after_the_flag_and_falls_with_it() {
    Ppu ppu;

    ppu.write_register(0, 0x80);
    CHECK(!ppu.nmi_line());
    const Trace trace = run(ppu, Ppu::dots_per_line * Ppu::lines_per_frame);
    CHECK(trace.rises.size() == 1);

    Ppu probe;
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

bool without_the_enable_bit_the_pin_stays_down() {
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
bool a_status_read_in_the_first_three_dots_cancels_the_nmi() {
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
bool enabling_nmi_during_vblank_raises_the_pin_at_once() {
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
bool disabling_before_the_pin_rises_cancels_it() {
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
bool a_write_that_keeps_nmi_enabled_does_not_raise_the_pin_early() {
    Ppu ppu;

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

bool reset_drops_the_pin() {
    Ppu ppu = at(250, 0);

    ppu.write_register(0, 0x80);
    CHECK(ppu.nmi_line());
    ppu.reset();
    CHECK(!ppu.nmi_line() && ppu.vblank());
    return true;
}

}  // namespace

bool test_ppu() {
    return starts_at_the_top_left_with_vblank_clear() &&
           a_line_is_341_dots_and_a_frame_262_lines() &&
           vblank_rises_at_241_1_and_falls_at_261_1() && without_rendering_no_frame_is_short() &&
           with_rendering_every_other_frame_is_one_dot_short() &&
           the_skip_follows_the_rendering_switch_at_the_last_moment() &&
           rendering_is_on_with_background_or_sprites() &&
           control_and_mask_keep_what_was_written() &&
           the_io_latch_is_what_write_only_ports_return() &&
           a_status_read_returns_the_flag_over_the_latch_and_clears_it() &&
           the_status_read_clears_the_write_toggle_and_the_others_do_not() && the_vblank_race() &&
           a_status_read_after_the_flag_has_fallen_changes_nothing_else() &&
           reset_clears_control_mask_and_toggle_but_not_the_flag_or_beam() &&
           the_nmi_line_rises_two_dots_after_the_flag_and_falls_with_it() &&
           without_the_enable_bit_the_pin_stays_down() &&
           a_status_read_in_the_first_three_dots_cancels_the_nmi() &&
           enabling_nmi_during_vblank_raises_the_pin_at_once() &&
           disabling_before_the_pin_rises_cancels_it() &&
           a_write_that_keeps_nmi_enabled_does_not_raise_the_pin_early() && reset_drops_the_pin();
}

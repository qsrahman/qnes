/* The PPU's frame timing, one dot at a time. */
#include <ppu.h>

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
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

/* Writes the two bytes of $2006 and so sets v (and t). */
void set_address(Ppu& ppu, std::uint16_t address) {
    ppu.write_register(6, static_cast<std::uint8_t>(address >> 8));
    ppu.write_register(6, static_cast<std::uint8_t>(address & 0xFF));
}

/* $2003 sets the address, $2004 stores at it and moves on, and reads leave it where it is. */
bool oam_data_stores_and_increments_the_address_on_a_write_only() {
    Ppu ppu;

    ppu.write_register(3, 0x05);
    CHECK(ppu.oam_addr() == 0x05);
    ppu.write_register(4, 0x11);
    ppu.write_register(4, 0x22);
    CHECK(ppu.oam_addr() == 0x07);
    ppu.write_register(3, 0x05);
    CHECK(ppu.read_register(4) == 0x11 && ppu.oam_addr() == 0x05);
    CHECK(ppu.read_register(4) == 0x11);
    ppu.write_register(3, 0x06);
    CHECK(ppu.read_register(4) == 0x22);
    CHECK(ppu.io_bus() == 0x22);  // the read loaded the latch
    ppu.write_register(3, 0xFF);
    ppu.write_register(4, 0x33);
    CHECK(ppu.oam_addr() == 0x00);  // the 8-bit address wraps
    ppu.write_register(3, 0xFF);
    CHECK(ppu.read_register(4) == 0x33);
    return true;
}

/* Bits 2-4 of a sprite's attribute byte (the third of each four) are not stored. */
bool oam_attribute_bits_2_to_4_read_as_zero() {
    Ppu ppu;

    for (unsigned i = 0; i < 8; ++i) {
        ppu.write_register(4, 0xFF);
    }
    for (unsigned i = 0; i < 8; ++i) {
        ppu.write_register(3, static_cast<std::uint8_t>(i));
        CHECK(ppu.read_register(4) == ((i & 3) == 2 ? 0xE3 : 0xFF));
    }
    return true;
}

bool a_control_write_sets_the_nametable_bits_of_t() {
    Ppu ppu;

    ppu.write_register(0, 0x03);
    CHECK(ppu.t() == 0x0C00 && ppu.v() == 0);
    ppu.write_register(0, 0x01);
    CHECK(ppu.t() == 0x0400);
    ppu.write_register(0, 0xFC);  // every other bit: nothing in t
    CHECK(ppu.t() == 0x0000);
    return true;
}

bool the_two_scroll_writes_fill_t_and_fine_x() {
    Ppu ppu;

    ppu.write_register(0, 0x02);  // t keeps the nametable bits it has
    ppu.write_register(5, 0xAB);  // 10101 011: coarse X 0x15, fine X 3
    CHECK(ppu.t() == 0x0815 && ppu.fine_x() == 3 && ppu.write_toggle() && ppu.v() == 0);
    ppu.write_register(5, 0x5E);  // 01011 110: coarse Y 0x0B, fine Y 6
    CHECK(ppu.t() == (0x6000 | 0x0800 | (0x0B << 5) | 0x15) && ppu.fine_x() == 3);
    CHECK(!ppu.write_toggle() && ppu.v() == 0);

    ppu.write_register(5, 0xFF);
    ppu.write_register(5, 0xFF);
    /* Every scroll bit is set, and nametable bit 10 (a $2000 bit) is not. */
    CHECK(ppu.t() == 0x7FFF - 0x0400 && ppu.fine_x() == 7);
    return true;
}

bool the_two_address_writes_fill_t_and_then_v() {
    Ppu ppu;

    ppu.write_register(5, 0x00);
    ppu.write_register(5, 0xFF);  // t bits 14-12 and 9-5 set
    CHECK(ppu.t() == 0x73E0);
    ppu.write_register(6, 0xFF);  // the first write: bits 5-0 to t 13-8, bit 14 cleared
    CHECK(ppu.t() == (0x3F00 | 0x00E0) && ppu.write_toggle());
    CHECK(ppu.v() == 0);          // v waits for the second
    ppu.write_register(6, 0x34);
    CHECK(ppu.t() == 0x3F34 && ppu.v() == 0x3F34 && !ppu.write_toggle());

    /* Bits 6 and 7 of the first byte are not used. */
    ppu.write_register(6, 0xC0);
    ppu.write_register(6, 0x00);
    CHECK(ppu.v() == 0x0000);
    return true;
}

bool a_status_read_makes_the_next_address_write_a_first_one() {
    Ppu ppu;

    ppu.write_register(6, 0x21);
    CHECK(ppu.write_toggle());
    (void)ppu.read_register(2);
    CHECK(!ppu.write_toggle());
    ppu.write_register(6, 0x3F);  // a first write again
    ppu.write_register(6, 0x10);
    CHECK(ppu.v() == 0x3F10);
    return true;
}

/* A fresh PPU on a board with CHR RAM, for the ports that reach the cartridge. */
struct Rig {
    std::unique_ptr<qnes::Nrom> nrom = board({});
    Ppu ppu{*nrom};
};

/* Reads below the palettes are one behind: the first returns the buffer, then refills it. */
bool data_reads_are_one_behind_and_advance_the_address() {
    Rig rig;
    Ppu& ppu = rig.ppu;

    set_address(ppu, 0x0000);
    ppu.write_register(7, 0xAA);
    ppu.write_register(7, 0xBB);
    ppu.write_register(7, 0xCC);
    CHECK(ppu.v() == 0x0003);
    CHECK(rig.nrom->ppu_read(0x0000) == 0xAA && rig.nrom->ppu_read(0x0002) == 0xCC);

    set_address(ppu, 0x0000);
    CHECK(ppu.read_register(7) == 0x00);  // the buffer's old contents
    CHECK(ppu.read_register(7) == 0xAA);
    CHECK(ppu.read_register(7) == 0xBB);
    CHECK(ppu.v() == 0x0003);
    CHECK(ppu.io_bus() == 0xBB);
    return true;
}

bool a_write_does_not_touch_the_read_buffer() {
    Rig rig;
    Ppu& ppu = rig.ppu;

    set_address(ppu, 0x0010);
    ppu.write_register(7, 0x77);
    set_address(ppu, 0x0010);
    ppu.write_register(7, 0x88);  // a write between two sets of the address
    set_address(ppu, 0x0010);
    CHECK(ppu.read_register(7) == 0x00);  // still the initial buffer, not 0x77 or 0x88
    CHECK(ppu.read_register(7) == 0x88);  // what the first read fetched from $0010
    return true;
}

bool control_bit_2_makes_the_address_step_by_32() {
    Rig rig;
    Ppu& ppu = rig.ppu;

    ppu.write_register(0, 0x04);
    set_address(ppu, 0x0000);
    ppu.write_register(7, 0x01);
    CHECK(ppu.v() == 0x0020);
    ppu.write_register(7, 0x02);
    CHECK(ppu.v() == 0x0040);
    CHECK(rig.nrom->ppu_read(0x0000) == 0x01 && rig.nrom->ppu_read(0x0020) == 0x02);
    set_address(ppu, 0x0000);
    (void)ppu.read_register(7);
    CHECK(ppu.v() == 0x0020);
    ppu.write_register(0, 0x00);
    ppu.write_register(7, 0x03);
    CHECK(ppu.v() == 0x0021);
    return true;
}

/* v is 15 bits, and the address the port uses is its low 14. */
bool the_address_wraps_at_15_bits_and_the_port_uses_14() {
    Rig rig;
    Ppu& ppu = rig.ppu;

    set_address(ppu, 0x3FFF);
    ppu.write_register(7, 0x12);  // the last palette entry (a mirror of entry $1F)
    CHECK(ppu.v() == 0x4000);
    ppu.write_register(7, 0x34);  // bit 14 is not part of the address: this is $0000
    CHECK(rig.nrom->ppu_read(0x0000) == 0x34 && ppu.v() == 0x4001);

    Ppu high(*rig.nrom);
    high.write_register(6, 0x3F);
    high.write_register(6, 0xFF);
    for (unsigned i = 0; i < 0x4001; ++i) {
        high.write_register(7, 0x00);
    }
    CHECK(high.v() == 0x0000);  // 0x3FFF + 0x4001 = 0x8000, back to 0 in 15 bits
    return true;
}

bool nametable_memory_is_two_kilobytes_with_the_upper_range_mirrored() {
    Rig rig;
    Ppu& ppu = rig.ppu;

    set_address(ppu, 0x2123);
    ppu.write_register(7, 0x5C);
    set_address(ppu, 0x3123);  // $3000-$3EFF repeats $2000-$2EFF
    (void)ppu.read_register(7);
    CHECK(ppu.read_register(7) == 0x5C);
    return true;
}

bool the_palette_is_32_bytes_repeated_with_four_mirrored_backdrops() {
    Rig rig;
    Ppu& ppu = rig.ppu;

    auto write = [&ppu](std::uint16_t address, std::uint8_t value) {
        set_address(ppu, address);
        ppu.write_register(7, value);
    };
    auto read = [&ppu](std::uint16_t address) {
        set_address(ppu, address);
        return ppu.read_register(7) & 0x3F;
    };

    for (unsigned i = 0; i < 32; ++i) {
        write(static_cast<std::uint16_t>(0x3F00 + i), static_cast<std::uint8_t>(i));
    }
    /* The entries $10, $14, $18 and $1C are $00, $04, $08 and $0C: the last write wins. */
    CHECK(read(0x3F00) == 0x10 && read(0x3F04) == 0x14 && read(0x3F08) == 0x18 &&
          read(0x3F0C) == 0x1C);
    CHECK(read(0x3F10) == 0x10 && read(0x3F14) == 0x14 && read(0x3F18) == 0x18 &&
          read(0x3F1C) == 0x1C);
    /* The others are their own. */
    for (const unsigned entry : {1u, 2u, 3u, 5u, 6u, 7u, 9u, 0x0Du, 0x11u, 0x13u, 0x15u, 0x1Fu}) {
        CHECK(read(static_cast<std::uint16_t>(0x3F00 + entry)) == static_cast<int>(entry));
    }
    /* Writing through the background side is seen by the sprite side. */
    write(0x3F00, 0x2A);
    CHECK(read(0x3F10) == 0x2A);
    write(0x3F1C, 0x01);
    CHECK(read(0x3F0C) == 0x01);
    /* The 32 bytes repeat up to $3FFF. */
    write(0x3F01, 0x0F);
    CHECK(read(0x3F21) == 0x0F && read(0x3FE1) == 0x0F);
    write(0x3FFF, 0x05);
    CHECK(read(0x3F1F) == 0x05);
    /* Entries are 6 bits. */
    write(0x3F02, 0xFF);
    CHECK(read(0x3F02) == 0x3F);
    return true;
}

/* A palette read answers at once, with the latch in bits 7-6, and fills the buffer from beneath. */
bool a_palette_read_is_immediate_and_the_buffer_takes_the_nametable_beneath() {
    Rig rig;
    Ppu& ppu = rig.ppu;

    set_address(ppu, 0x2F05);
    ppu.write_register(7, 0x6E);  // the nametable byte under palette entry 5
    set_address(ppu, 0x3F05);
    ppu.write_register(7, 0x15);
    set_address(ppu, 0x3F05);
    ppu.write_register(3, 0xC0);  // puts 0xC0 on the latch
    CHECK(ppu.read_register(7) == (0xC0 | 0x15));
    CHECK(ppu.v() == 0x3F06);
    /* The buffer now has $6E: a read from the pattern tables returns it first. */
    set_address(ppu, 0x0000);
    CHECK(ppu.read_register(7) == 0x6E);

    /* An entry has 6 bits: a byte written with all eight comes back as 0x3F, and the latch (0)
     * fills the top two. */
    set_address(ppu, 0x3F02);
    ppu.write_register(7, 0xFF);
    set_address(ppu, 0x3F02);
    ppu.write_register(3, 0x00);
    CHECK(ppu.read_register(7) == 0x3F);
    return true;
}

bool greyscale_masks_palette_reads_and_not_writes() {
    Rig rig;
    Ppu& ppu = rig.ppu;

    set_address(ppu, 0x3F00);
    ppu.write_register(7, 0x2D);
    ppu.write_register(1, 0x01);  // greyscale
    set_address(ppu, 0x3F00);
    ppu.write_register(3, 0x00);
    CHECK(ppu.read_register(7) == 0x20);  // 0x2D & 0x30
    ppu.write_register(1, 0x00);
    set_address(ppu, 0x3F00);
    ppu.write_register(3, 0x00);
    CHECK(ppu.read_register(7) == 0x2D);  // the stored value is as written
    return true;
}

/* A PPU with no cartridge has no pattern tables: reads are 0 and writes are lost. */
bool without_a_cartridge_the_pattern_tables_are_empty() {
    Ppu ppu;

    set_address(ppu, 0x0010);
    ppu.write_register(7, 0x99);
    set_address(ppu, 0x0010);
    (void)ppu.read_register(7);
    CHECK(ppu.read_register(7) == 0x00);
    return true;
}

/* A board with nothing but a settable mirroring, to try every arrangement. */
class MirrorBoard final : public qnes::Mapper {
public:
    qnes::Mirroring mode = qnes::Mirroring::horizontal;

    std::optional<std::uint8_t> cpu_read(std::uint16_t) override { return std::nullopt; }
    void cpu_write(std::uint16_t, std::uint8_t) override {}
    std::uint8_t ppu_read(std::uint16_t) override { return 0; }
    void ppu_write(std::uint16_t, std::uint8_t) override {}
    qnes::Mirroring mirroring() const override { return mode; }
};

using Offsets = std::initializer_list<std::uint16_t>;

constexpr std::uint16_t nametable_base[4] = {0x2000, 0x2400, 0x2800, 0x2C00};

/* A byte of nametable memory through $2006 and $2007: the second read returns what the first
 * fetched. */
std::uint8_t read_vram(Ppu& ppu, std::uint16_t address) {
    set_address(ppu, address);
    (void)ppu.read_register(7);
    return ppu.read_register(7);
}

void write_vram(Ppu& ppu, std::uint16_t address, std::uint8_t value) {
    set_address(ppu, address);
    ppu.write_register(7, value);
}

/*
 * Writes a different byte to the same offset of each nametable, in order, and reads them back: the
 * tables that share memory all show the last byte written to any of them. Offsets in the tile
 * bytes, the attribute bytes and the last byte are tried, as is the repeat at $3000.
 */
bool each_arrangement_shares_the_tables_it_should() {
    struct Case {
        qnes::Mirroring mode;
        std::uint8_t expected[4];  // what $2000, $2400, $2800 and $2C00 read back
    };
    const Case cases[] = {
        {qnes::Mirroring::horizontal, {0x11, 0x11, 0x13, 0x13}},
        {qnes::Mirroring::vertical, {0x12, 0x13, 0x12, 0x13}},
        {qnes::Mirroring::single_low, {0x13, 0x13, 0x13, 0x13}},
        {qnes::Mirroring::single_high, {0x13, 0x13, 0x13, 0x13}},
        {qnes::Mirroring::four_screen, {0x10, 0x11, 0x12, 0x13}},
    };

    for (const Case& c : cases) {
        for (const std::uint16_t offset : Offsets{0x000, 0x123, 0x3C0, 0x3C5, 0x3FF}) {
            MirrorBoard board;
            Ppu ppu(board);

            board.mode = c.mode;
            for (unsigned table = 0; table < 4; ++table) {
                write_vram(ppu, static_cast<std::uint16_t>(nametable_base[table] + offset),
                           static_cast<std::uint8_t>(0x10 + table));
            }
            for (unsigned table = 0; table < 4; ++table) {
                const auto address = static_cast<std::uint16_t>(nametable_base[table] + offset);

                CHECK(read_vram(ppu, address) == c.expected[table]);
                /* $3000-$3EFF repeats it (not the last 256 bytes, which are the palette). */
                if (address < 0x2F00) {
                    CHECK(read_vram(ppu, static_cast<std::uint16_t>(address + 0x1000)) ==
                          c.expected[table]);
                }
            }
        }
    }
    return true;
}

/* Every one of the 4096 bytes on a four-screen board is its own: none is lost to the offset. */
bool every_byte_of_four_tables_is_its_own() {
    MirrorBoard board;
    Ppu ppu(board);

    board.mode = qnes::Mirroring::four_screen;
    auto pattern = [](unsigned i) {
        return static_cast<std::uint8_t>(i * 37 + (i >> 8) * 11 + (i >> 10));
    };
    set_address(ppu, 0x2000);
    for (unsigned i = 0; i < 0x1000; ++i) {
        ppu.write_register(7, pattern(i));
    }
    set_address(ppu, 0x2000);
    (void)ppu.read_register(7);
    for (unsigned i = 0; i < 0x1000; ++i) {
        CHECK(ppu.read_register(7) == pattern(i));
    }
    return true;
}

/* The two single-screen boards are different tables, and four-screen uses four of its own. */
bool the_single_screen_boards_use_different_tables() {
    MirrorBoard board;
    Ppu ppu(board);

    board.mode = qnes::Mirroring::single_low;
    write_vram(ppu, 0x2000, 0xA1);
    board.mode = qnes::Mirroring::single_high;
    CHECK(read_vram(ppu, 0x2000) == 0x00);  // the other table is untouched
    write_vram(ppu, 0x2C00, 0xB2);
    CHECK(read_vram(ppu, 0x2400) == 0xB2);
    board.mode = qnes::Mirroring::single_low;
    CHECK(read_vram(ppu, 0x2800) == 0xA1);  // and the first is as it was
    return true;
}

/* A mapper that changes the arrangement keeps the memory: only the wiring moves. */
bool changing_the_arrangement_keeps_the_memory() {
    MirrorBoard board;
    Ppu ppu(board);

    board.mode = qnes::Mirroring::vertical;  // $2000=$2800 (the first table), $2400=$2C00
    write_vram(ppu, 0x2000, 0x41);
    write_vram(ppu, 0x2400, 0x42);
    board.mode = qnes::Mirroring::horizontal;  // $2000=$2400 (the first table), $2800=$2C00
    CHECK(read_vram(ppu, 0x2000) == 0x41 && read_vram(ppu, 0x2400) == 0x41);  // the first table
    CHECK(read_vram(ppu, 0x2800) == 0x42 && read_vram(ppu, 0x2C00) == 0x42);  // the second
    return true;
}

/* The iNES header's bit, through a real board: set means vertical, clear horizontal. */
bool a_cartridge_decides_through_its_mirroring() {
    for (const qnes::Mirroring mode : {qnes::Mirroring::vertical, qnes::Mirroring::horizontal}) {
        qnes::Cartridge cart;

        cart.prg.assign(16384, 0xEA);
        cart.chr_ram = true;
        cart.mirroring = mode;
        auto nrom = qnes::Nrom::create(std::move(cart));
        CHECK(nrom != nullptr);
        Ppu ppu(*nrom);

        write_vram(ppu, 0x2000, 0x77);
        const bool vertical = mode == qnes::Mirroring::vertical;
        CHECK((read_vram(ppu, 0x2800) == 0x77) == vertical);  // vertical: $2000 is $2800
        CHECK((read_vram(ppu, 0x2400) == 0x77) == !vertical);
    }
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
           a_write_that_keeps_nmi_enabled_does_not_raise_the_pin_early() && reset_drops_the_pin() &&
           oam_data_stores_and_increments_the_address_on_a_write_only() &&
           oam_attribute_bits_2_to_4_read_as_zero() &&
           a_control_write_sets_the_nametable_bits_of_t() &&
           the_two_scroll_writes_fill_t_and_fine_x() &&
           the_two_address_writes_fill_t_and_then_v() &&
           a_status_read_makes_the_next_address_write_a_first_one() &&
           data_reads_are_one_behind_and_advance_the_address() &&
           a_write_does_not_touch_the_read_buffer() &&
           control_bit_2_makes_the_address_step_by_32() &&
           the_address_wraps_at_15_bits_and_the_port_uses_14() &&
           nametable_memory_is_two_kilobytes_with_the_upper_range_mirrored() &&
           the_palette_is_32_bytes_repeated_with_four_mirrored_backdrops() &&
           a_palette_read_is_immediate_and_the_buffer_takes_the_nametable_beneath() &&
           greyscale_masks_palette_reads_and_not_writes() &&
           without_a_cartridge_the_pattern_tables_are_empty() &&
           each_arrangement_shares_the_tables_it_should() &&
           every_byte_of_four_tables_is_its_own() &&
           the_single_screen_boards_use_different_tables() &&
           changing_the_arrangement_keeps_the_memory() &&
           a_cartridge_decides_through_its_mirroring();
}

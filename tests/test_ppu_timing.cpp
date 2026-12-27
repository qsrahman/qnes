/* The PPU's frame timing, one dot at a time. */
#include <ppu.h>

#include <cstdint>
#include <memory>

#include "test_common.h"
#include "test_ppu.h"

namespace {

using qnes::Ppu;

constexpr std::uint64_t full_frame = 341 * 262;  // 89342

TEST(starts_at_the_top_left_with_vblank_clear) {
    Ppu ppu;

    CHECK(ppu.scanline() == 0 && ppu.dot() == 0 && ppu.dots() == 0 && !ppu.vblank());
    ppu.tick();
    CHECK(ppu.scanline() == 0 && ppu.dot() == 1 && ppu.dots() == 1);
    return true;
}

TEST(a_line_is_341_dots_and_a_frame_262_lines) {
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
TEST(vblank_rises_at_241_1_and_falls_at_261_1) {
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
TEST(without_rendering_no_frame_is_short) {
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
TEST(with_rendering_every_other_frame_is_one_dot_short) {
    Ppu ppu;
    ppu.end_write_ignore();

    ppu.write_register(1, 0x08);
    const Trace trace = run(ppu, 4 * full_frame);

    CHECK(trace.wraps.size() == 4);
    CHECK(trace.wraps[0].dots == full_frame - 1);  // the first frame is even; its end is the skip
    CHECK(trace.wraps[1].dots - trace.wraps[0].dots == full_frame);
    CHECK(trace.wraps[2].dots - trace.wraps[1].dots == full_frame - 1);
    CHECK(trace.wraps[3].dots - trace.wraps[2].dots == full_frame);

    /* The dot itself: the tick at (339,261) lands on (0,0), and (340,261) is never visited. */
    Ppu next;
    next.end_write_ignore();
    next.write_register(1, 0x18);
    for (std::uint64_t i = 0; i < full_frame - 2; ++i) {
        next.tick();
    }
    CHECK(next.scanline() == 261 && next.dot() == 339);
    next.tick();
    CHECK(next.scanline() == 0 && next.dot() == 0);
    return true;
}

/* Whether the first frame's last dot is skipped, with $2001 set to `value` when the beam is at
 * (dot, 261) after it was `before`. */
bool skipped_with_switch(std::uint8_t before, std::uint8_t value, unsigned dot) {
    Ppu ppu;
    ppu.end_write_ignore();

    ppu.write_register(1, before);
    while (ppu.scanline() != 261 || ppu.dot() != dot) {
        ppu.tick();
    }
    ppu.write_register(1, value);
    do {
        ppu.tick();
    } while (ppu.scanline() != 0);
    return ppu.dots() == full_frame - 1;
}

/*
 * The skip sees a $2001 write 3 dots after it, turning rendering on or off alike: a switch made at
 * dot 337 of the pre-render line is seen by the skip at dot 339, one at dot 338 is not. These
 * are the one-dot steps of blargg's `10-even_odd_timing` (its tests 2 to 5).
 */
TEST(the_skip_sees_a_rendering_switch_three_dots_late) {
    CHECK(skipped_with_switch(0x00, 0x08, 337));
    CHECK(!skipped_with_switch(0x00, 0x08, 338));
    CHECK(skipped_with_switch(0x00, 0x10, 337));
    CHECK(!skipped_with_switch(0x00, 0x10, 338));
    CHECK(!skipped_with_switch(0x08, 0x00, 337));
    CHECK(skipped_with_switch(0x08, 0x00, 338));
    CHECK(!skipped_with_switch(0x10, 0x00, 337));
    CHECK(skipped_with_switch(0x10, 0x00, 338));
    CHECK(!skipped_with_switch(0x00, 0x08, 340));  // switched on once the dot would have run
    return true;
}

constexpr std::uint64_t pal_frame = 341 * 312;  // 106392, the Cycle reference chart's figure

/* A PAL PPU on a cartridge-less board (the PPU's own default is private). */
struct PalRig {
    std::unique_ptr<qnes::Mapper> mapper = board({0xEA});
    Ppu ppu{*mapper, qnes::Region::pal};

    PalRig() { ppu.end_write_ignore(); }
};

/* A PAL frame is 312 lines, with vblank set at (241,1) as on NTSC and cleared 70 lines later at the
 * start of the pre-render line, 311. */
TEST(a_pal_frame_is_312_lines_with_vblank_70_lines_long) {
    PalRig rig;
    const Trace trace = run(rig.ppu, 3 * pal_frame);

    CHECK(rig.ppu.frame_lines() == 312 && Ppu(*rig.mapper).frame_lines() == 262);
    CHECK(trace.wraps.size() == 3);
    for (std::size_t i = 0; i < trace.wraps.size(); ++i) {
        CHECK(trace.wraps[i].dots == (i + 1) * pal_frame);
    }
    CHECK(trace.rises.size() == 3 && trace.falls.size() == 3);
    CHECK(trace.rises[0].scanline == 241 && trace.rises[0].dot == 1);
    CHECK(trace.falls[0].scanline == 311 && trace.falls[0].dot == 1);
    CHECK(trace.falls[0].dots - trace.rises[0].dots == 70 * 341);
    CHECK(trace.rises[1].dots - trace.rises[0].dots == pal_frame);
    return true;
}

/* The 2C07 refreshes OAM itself from 24 lines after NMI, lines 265 to 310, and OAM cannot be written
 * then (the wiki's PPU registers and PPU OAM pages): a $2004 write is dropped and OAMADDR stays, with
 * rendering off or on, and it is stored again from the pre-render line. */
void tick_to(Ppu& ppu, unsigned line, unsigned dot) {
    while (ppu.scanline() != line || ppu.dot() != dot) {
        ppu.tick();
    }
}

TEST(a_pal_ppu_drops_oam_writes_in_lines_265_to_310) {
    PalRig rig;
    Ppu& ppu = rig.ppu;

    tick_to(ppu, 264, 340);  // the last dot before the refresh: a write is stored
    ppu.write_register(3, 0x10);
    ppu.write_register(4, 0xAA);
    CHECK(ppu.oam()[0x10] == 0xAA && ppu.oam_addr() == 0x11);

    for (const unsigned line : {265U, 266U, 288U, 310U}) {
        tick_to(ppu, line, 0);
        ppu.write_register(3, 0x20);
        ppu.write_register(4, 0xBB);
        CHECK(ppu.oam()[0x20] == 0 && ppu.oam_addr() == 0x20);  // dropped, and the address stays
        tick_to(ppu, line, 340);
        ppu.write_register(4, 0xBB);
        CHECK(ppu.oam()[0x20] == 0);
    }
    ppu.write_register(1, 0x18);  // rendering on makes no difference (the picture is not drawn here)
    tick_to(ppu, 300, 100);
    ppu.write_register(4, 0xCC);
    CHECK(ppu.oam()[0x20] == 0);

    ppu.write_register(1, 0x00);
    tick_to(ppu, 311, 5);  // the pre-render line, rendering off: stored again
    ppu.write_register(3, 0x20);
    ppu.write_register(4, 0xDD);
    CHECK(ppu.oam()[0x20] == 0xDD && ppu.oam_addr() == 0x21);
    return true;
}

/* An NTSC PPU has no such lines: vblank there ends at line 261, and writes in vblank are stored. */
TEST(an_ntsc_ppu_stores_oam_writes_through_vblank) {
    auto mapper = board({0xEA});
    Ppu ppu(*mapper);

    for (const unsigned line : {241U, 250U, 260U}) {
        tick_to(ppu, line, 10);
        ppu.write_register(3, 0x30);
        ppu.write_register(4, 0x5A);
        CHECK(ppu.oam()[0x30] == 0x5A && ppu.oam_addr() == 0x31);
        ppu.poke_oam(0x30, 0);
    }
    return true;
}

/* PAL has no skipped dot: with rendering on, no frame is short and (339,311) is followed by (340,311). */
TEST(a_pal_frame_has_no_skipped_dot_with_rendering_on) {
    PalRig rig;

    rig.ppu.write_register(1, 0x18);
    const Trace trace = run(rig.ppu, 4 * pal_frame);

    CHECK(trace.wraps.size() == 4);
    for (std::size_t i = 0; i < trace.wraps.size(); ++i) {
        CHECK(trace.wraps[i].dots == (i + 1) * pal_frame);
    }

    PalRig next;

    next.ppu.write_register(1, 0x18);
    for (std::uint64_t i = 0; i < 2 * pal_frame - 2; ++i) {  // the second, odd, frame's last dots
        next.ppu.tick();
    }
    CHECK(next.ppu.scanline() == 311 && next.ppu.dot() == 339);
    next.ppu.tick();
    CHECK(next.ppu.scanline() == 311 && next.ppu.dot() == 340);
    return true;
}

/* $2001 bits 3 and 4 are what turn rendering on; the left-edge and other bits do not. */
TEST(rendering_is_on_with_background_or_sprites) {
    Ppu ppu;
    ppu.end_write_ignore();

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

}  // namespace

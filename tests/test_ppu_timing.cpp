/* The PPU's frame timing, one dot at a time. */
#include <ppu.h>

#include <cstdint>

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
TEST(the_skip_follows_the_rendering_switch_at_the_last_moment) {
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
TEST(rendering_is_on_with_background_or_sprites) {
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

}  // namespace

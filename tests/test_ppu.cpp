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

    ppu.set_rendering_enabled(true);
    const Trace trace = run(ppu, 4 * full_frame);

    CHECK(trace.wraps.size() == 4);
    CHECK(trace.wraps[0].dots == full_frame - 1);  // the first frame is even; its end is the skip
    CHECK(trace.wraps[1].dots - trace.wraps[0].dots == full_frame);
    CHECK(trace.wraps[2].dots - trace.wraps[1].dots == full_frame - 1);
    CHECK(trace.wraps[3].dots - trace.wraps[2].dots == full_frame);

    /* The dot itself: the tick at (339,261) lands on (0,0), and (340,261) is never visited. */
    Ppu next;
    next.set_rendering_enabled(true);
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
    ppu.set_rendering_enabled(true);
    ppu.tick();
    ppu.tick();
    CHECK(ppu.scanline() == 0 && ppu.dot() == 0 && ppu.dots() == full_frame - 1);  // skipped

    Ppu late;  // switched on once dot 339 has run, at (340,261): the frame is a whole one
    for (std::uint64_t i = 0; i < full_frame - 1; ++i) {
        late.tick();
    }
    CHECK(late.scanline() == 261 && late.dot() == 340);
    late.set_rendering_enabled(true);
    late.tick();
    CHECK(late.scanline() == 0 && late.dot() == 0 && late.dots() == full_frame);
    return true;
}

}  // namespace

bool test_ppu() {
    return starts_at_the_top_left_with_vblank_clear() &&
           a_line_is_341_dots_and_a_frame_262_lines() &&
           vblank_rises_at_241_1_and_falls_at_261_1() && without_rendering_no_frame_is_short() &&
           with_rendering_every_other_frame_is_one_dot_short() &&
           the_skip_follows_the_rendering_switch_at_the_last_moment();
}

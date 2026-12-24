#ifndef PPU_H
#define PPU_H

#include <cstdint>

namespace qnes {

/*
 * The NTSC 2C02's frame timing so far: where the beam is, the odd-frame skipped dot, and the
 * vblank flag. Frames are 262 lines of 341 dots: lines 0-239 are visible, 240 is idle, 241-260 are
 * vblank and 261 is the pre-render line (https://www.nesdev.org/wiki/PPU_frame_timing).
 * Dots count from 0, as on the wiki. One call of tick is one dot.
 */
class Ppu {
public:
    static constexpr unsigned dots_per_line = 341;
    static constexpr unsigned lines_per_frame = 262;
    static constexpr unsigned vblank_line = 241;
    static constexpr unsigned pre_render_line = 261;

    /* Runs one dot. */
    void tick();

    unsigned scanline() const { return scanline_; }
    unsigned dot() const { return dot_; }
    /* The PPU dots run since power-on, counting every dot the skip takes away as not run. */
    std::uint64_t dots() const { return dots_; }
    bool vblank() const { return vblank_; }

    /*
     * Whether background or sprite rendering is on, which decides the odd-frame skip. This stands
     * in for the mask register until it exists ($2001, PLAN.md step 3.2).
     */
    void set_rendering_enabled(bool enabled) { rendering_ = enabled; }

private:
    unsigned scanline_ = 0;
    unsigned dot_ = 0;
    std::uint64_t dots_ = 0;
    bool vblank_ = false;
    bool rendering_ = false;
    /* The parity of the frame that runs from one (0,0) to the next; the pre-render line at its end
     * belongs to the next frame, as on the wiki. The first frame is even. */
    bool odd_frame_ = false;
};

}  // namespace qnes

#endif

#include <ppu.h>

namespace qnes {

void Ppu::tick() {
    ++dots_;
    /*
     * The skip is the jump from the pre-render line's dot 339 to dot 0 of line 0 when the frame it
     * leads into is odd and rendering is enabled. The wiki does not say whether the first frame
     * after power-on is odd or even, so it is taken as even here, which makes the next one the
     * first to be short: provisional, to be settled with a test ROM (PLAN.md, Open decisions).
     */
    if (scanline_ == pre_render_line && dot_ == 339 && !odd_frame_ && rendering_) {
        dot_ = 0;
        scanline_ = 0;
        odd_frame_ = true;
        return;
    }
    if (++dot_ == dots_per_line) {
        dot_ = 0;
        if (++scanline_ == lines_per_frame) {
            scanline_ = 0;
            odd_frame_ = !odd_frame_;
        }
    }
    if (dot_ == 1) {
        if (scanline_ == vblank_line) {
            vblank_ = true;
        } else if (scanline_ == pre_render_line) {
            vblank_ = false;
        }
    }
}

}  // namespace qnes

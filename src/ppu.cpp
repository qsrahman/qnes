#include <ppu.h>

namespace qnes {

namespace {

constexpr unsigned status_register = 2;
constexpr std::uint8_t nmi_enable = 0x80;  // $2000 bit 7

}  // namespace

void Ppu::tick() {
    ++dots_;
    if (nmi_delay_ != 0 && --nmi_delay_ == 0) {
        nmi_line_ = true;
    }
    /*
     * The skip is the jump from the pre-render line's dot 339 to dot 0 of line 0 when the frame it
     * leads into is odd and rendering is enabled. The wiki does not say whether the first frame
     * after power-on is odd or even, so it is taken as even here, which makes the next one the
     * first to be short: provisional, to be settled with a test ROM (PLAN.md, Open decisions).
     */
    if (scanline_ == pre_render_line && dot_ == 339 && !odd_frame_ && rendering_enabled()) {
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
            vblank_ = !vblank_suppressed_;
            vblank_suppressed_ = false;
            if (vblank_ && (ctrl_ & nmi_enable) != 0) {
                nmi_delay_ = nmi_rise_delay;
            }
        } else if (scanline_ == pre_render_line) {
            vblank_ = false;
            nmi_line_ = false;
            nmi_delay_ = 0;
        }
    }
}

std::uint8_t Ppu::read_register(unsigned reg) {
    if (reg == status_register) {
        /* Only the flags go onto the latch (bits 7-5); the low five bits keep what it held. Sprite
         * 0 and overflow, bits 6 and 5, are clear until sprites exist (PLAN.md, step 4.3). */
        io_bus_ = static_cast<std::uint8_t>((io_bus_ & 0x1F) | (vblank_ ? 0x80 : 0));
        vblank_ = false;
        write_toggle_ = false;
        nmi_line_ = false;
        nmi_delay_ = 0;
        /* A read at the dot before the flag would be set returns it clear and keeps it from being
         * set. The reads on the dots after it return it set and clear it as usual; what they do to
         * the NMI is PLAN.md, step 3.3. */
        if (scanline_ == vblank_line && dot_ == 0) {
            vblank_suppressed_ = true;
        }
    }
    return io_bus_;
}

void Ppu::write_register(unsigned reg, std::uint8_t value) {
    io_bus_ = value;
    switch (reg) {
    case 0: {
        const bool was_enabled = (ctrl_ & nmi_enable) != 0;

        ctrl_ = value;
        if ((value & nmi_enable) == 0) {
            nmi_line_ = false;
            nmi_delay_ = 0;
        } else if (!was_enabled && vblank_) {
            nmi_line_ = true;
        }
        break;
    }
    case 1:
        mask_ = value;
        break;
    case 5:
    case 6:
        write_toggle_ = !write_toggle_;
        break;
    default:
        break;
    }
}

void Ppu::reset() {
    ctrl_ = 0;
    mask_ = 0;
    write_toggle_ = false;
    nmi_line_ = false;
    nmi_delay_ = 0;
}

}  // namespace qnes

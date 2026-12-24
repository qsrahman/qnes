#include <ppu.h>

namespace qnes {

namespace {

constexpr unsigned status_register = 2;
constexpr std::uint8_t nmi_enable = 0x80;  // $2000 bit 7
constexpr std::uint8_t increment_by_32 = 0x04;  // $2000 bit 2
constexpr std::uint16_t address_mask = 0x3FFF;  // the PPU's address space is 14 bits
constexpr std::uint16_t v_mask = 0x7FFF;        // v and t are 15

/* A cartridge socket with nothing in it. */
class EmptySocket final : public Mapper {
public:
    std::optional<std::uint8_t> cpu_read(std::uint16_t) override { return std::nullopt; }
    void cpu_write(std::uint16_t, std::uint8_t) override {}
    std::uint8_t ppu_read(std::uint16_t) override { return 0; }
    void ppu_write(std::uint16_t, std::uint8_t) override {}
    Mirroring mirroring() const override { return Mirroring::horizontal; }
};

/* The palette's 32 bytes repeat to $3FFF, and the sprite palettes' backdrop entries ($10, $14, $18
 * and $1C) are the background's ($00, $04, $08, $0C). */
std::size_t palette_index(std::uint16_t address) {
    const std::size_t index = address & 0x1F;

    return (index & 0x13) == 0x10 ? index & 0x0F : index;
}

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

Mapper& Ppu::no_cartridge() {
    static EmptySocket socket;

    return socket;
}

/*
 * Where a nametable address lands in vram_. The cartridge wires the PPU's address lines to the
 * console's two tables: line A10 for vertical mirroring, A11 for horizontal, neither for the
 * single-screen boards, and the cartridge's own RAM for four screens
 * (https://www.nesdev.org/wiki/Mirroring). The attribute bytes at the end of each 1 KB follow the
 * same rule as the tile bytes, as they are the same table. $3000-$3EFF is $2000-$2EFF.
 */
std::size_t Ppu::nametable_index(std::uint16_t address) const {
    const unsigned table = (address >> 10) & 3;
    unsigned page = table;

    switch (mapper_->mirroring()) {
    case Mirroring::horizontal:
        page = table >> 1;
        break;
    case Mirroring::vertical:
        page = table & 1;
        break;
    case Mirroring::single_low:
        page = 0;
        break;
    case Mirroring::single_high:
        page = 1;
        break;
    case Mirroring::four_screen:
        break;
    }
    return page * 0x400 + (address & 0x3FF);
}

std::uint8_t Ppu::memory_read(std::uint16_t address) {
    address &= address_mask;
    if (address < 0x2000) {
        return mapper_->ppu_read(address);
    }
    if (address < 0x3F00) {
        return vram_[nametable_index(address)];
    }
    return palette_[palette_index(address)];
}

void Ppu::memory_write(std::uint16_t address, std::uint8_t value) {
    address &= address_mask;
    if (address < 0x2000) {
        mapper_->ppu_write(address, value);
    } else if (address < 0x3F00) {
        vram_[nametable_index(address)] = value;
    } else {
        palette_[palette_index(address)] = value & 0x3F;
    }
}

std::uint8_t Ppu::read_register(unsigned reg) {
    if (reg == 4) {
        /* Bits 2-4 of a sprite's attribute byte are not stored, and read as 0. */
        const bool attribute = (oam_addr_ & 3) == 2;

        io_bus_ = attribute ? oam_[oam_addr_] & 0xE3 : oam_[oam_addr_];
    } else if (reg == 7) {
        const std::uint16_t address = v_ & address_mask;

        if (address >= 0x3F00) {
            /* The palette answers at once, with the latch in the two bits it has no entry for,
             * while the buffer takes the nametable byte underneath ($2Fxx). */
            const std::uint8_t entry = palette_[palette_index(address)];

            io_bus_ = static_cast<std::uint8_t>(((mask_ & 1) != 0 ? entry & 0x30 : entry) |
                                                (io_bus_ & 0xC0));
            read_buffer_ = memory_read(address & 0x2FFF);
        } else {
            io_bus_ = read_buffer_;
            read_buffer_ = memory_read(address);
        }
        v_ = (v_ + ((ctrl_ & increment_by_32) != 0 ? 32 : 1)) & v_mask;
    }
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
        t_ = static_cast<std::uint16_t>((t_ & ~0x0C00) | ((value & 3) << 10));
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
    case 3:
        oam_addr_ = value;
        break;
    case 4:
        oam_[oam_addr_++] = value;
        break;
    case 5:
        if (!write_toggle_) {
            fine_x_ = value & 7;
            t_ = static_cast<std::uint16_t>((t_ & ~0x001F) | (value >> 3));
        } else {
            t_ = static_cast<std::uint16_t>((t_ & ~0x73E0) | ((value & 7) << 12) |
                                            ((value >> 3) << 5));
        }
        write_toggle_ = !write_toggle_;
        break;
    case 6:
        if (!write_toggle_) {
            /* Bits 14 of t is cleared, and bits 6 and 7 of the byte are not used. */
            t_ = static_cast<std::uint16_t>((t_ & 0x00FF) | ((value & 0x3F) << 8));
        } else {
            t_ = static_cast<std::uint16_t>((t_ & 0xFF00) | value);
            v_ = t_;
        }
        write_toggle_ = !write_toggle_;
        break;
    case 7:
        memory_write(v_, value);
        v_ = (v_ + ((ctrl_ & increment_by_32) != 0 ? 32 : 1)) & v_mask;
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

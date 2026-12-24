#include <ppu.h>

namespace qnes {

namespace {

/* The eight registers, by the number the CPU's address selects. */
namespace port {
constexpr unsigned control = 0;
constexpr unsigned mask = 1;
constexpr unsigned status = 2;
constexpr unsigned oam_address = 3;
constexpr unsigned oam_data = 4;
constexpr unsigned scroll = 5;
constexpr unsigned address = 6;
constexpr unsigned data = 7;
}  // namespace port

constexpr std::uint8_t nmi_enable = 0x80;  // $2000 bit 7
constexpr std::uint8_t increment_by_32 = 0x04;  // $2000 bit 2
constexpr std::uint8_t background_table = 0x10;  // $2000 bit 4: the background's pattern table
constexpr std::uint8_t show_left_background = 0x02;  // $2001 bit 1: in the leftmost 8 pixels
constexpr std::uint8_t show_background = 0x08;       // $2001 bit 3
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

/* v's two increments, as the rendering steps them (https://www.nesdev.org/wiki/PPU_scrolling). */
void increment_coarse_x(std::uint16_t& v) {
    if ((v & 0x001F) == 31) {
        v = static_cast<std::uint16_t>((v & ~0x001F) ^ 0x0400);  // the next table across
    } else {
        ++v;
    }
}

void increment_y(std::uint16_t& v) {
    if ((v & 0x7000) != 0x7000) {
        v = static_cast<std::uint16_t>(v + 0x1000);  // fine Y
        return;
    }
    unsigned y = (v & 0x03E0) >> 5;  // coarse Y

    v = static_cast<std::uint16_t>(v & ~0x7000);
    if (y == 29) {  // the last row of tiles: the next table down
        y = 0;
        v ^= 0x0800;
    } else if (y == 31) {  // the attribute rows: wrap without a switch
        y = 0;
    } else {
        ++y;
    }
    v = static_cast<std::uint16_t>((v & ~0x03E0) | (y << 5));
}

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
    render_dot();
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

/*
 * The background, a dot at a time. A tile is 8 dots: the nametable, attribute and two pattern
 * bytes, each fetched in 2 dots with the read on the second, then the shifters take them on the
 * next dot and v steps one tile right. Dots 321-336 fetch the first two tiles of the next line.
 * Only when the background or the sprites are on does any of this happen to the registers
 * (https://www.nesdev.org/wiki/PPU_rendering). The pixel is taken after the shift and the reload of
 * its dot: with the tile's bits in the high byte, dot 1 draws bit 15 less the fine X.
 */
void Ppu::render_dot() {
    const bool visible = scanline_ < frame_height;

    if (!visible && scanline_ != pre_render_line) {
        return;
    }
    if (rendering_enabled()) {
        const bool tile_dot = (dot_ >= 1 && dot_ <= 256) || (dot_ >= 321 && dot_ <= 336);

        if ((dot_ >= 2 && dot_ <= 257) || (dot_ >= 322 && dot_ <= 337)) {
            shift_background();
        }
        /* The tile fetched in the 8 dots before takes its place; 329 and 337 bring in the two tiles
         * of the pre-fetch (321 would take what the sprite fetches' lull left, and 1 and 257 are
         * not needed). */
        if (dot_ % 8 == 1 && ((dot_ >= 9 && dot_ <= 249) || dot_ == 329 || dot_ == 337)) {
            reload_background();
        }
        if (tile_dot) {
            fetch_tile_byte();
            if (dot_ % 8 == 0) {
                increment_coarse_x(v_);
            }
            if (dot_ == 256) {
                increment_y(v_);
            }
        }
        if (dot_ == 257) {
            v_ = static_cast<std::uint16_t>((v_ & ~0x041F) | (t_ & 0x041F));
        } else if (scanline_ == pre_render_line && dot_ >= 280 && dot_ <= 304) {
            v_ = static_cast<std::uint16_t>((v_ & ~0x7BE0) | (t_ & 0x7BE0));
        }
    }
    if (visible && dot_ >= 1 && dot_ <= 256) {
        draw_pixel();
    }
}

void Ppu::fetch_tile_byte() {
    switch (dot_ % 8) {
    case 2:
        next_tile_ = memory_read(static_cast<std::uint16_t>(0x2000 | (v_ & 0x0FFF)));
        break;
    case 4: {
        const std::uint16_t address = static_cast<std::uint16_t>(
            0x23C0 | (v_ & 0x0C00) | ((v_ >> 4) & 0x38) | ((v_ >> 2) & 0x07));
        /* The byte holds four palettes, one per 2x2 tiles: coarse X bit 1 and coarse Y bit 1 pick
         * which, as a shift of 0, 2, 4 or 6. */
        const unsigned shift = ((v_ >> 4) & 4) | (v_ & 2);

        next_attribute_ = (memory_read(address) >> shift) & 3;
        break;
    }
    case 6:
    case 0: {
        const std::uint16_t table = (ctrl_ & background_table) != 0 ? 0x1000 : 0x0000;
        const std::uint16_t address = static_cast<std::uint16_t>(
            table + next_tile_ * 16 + ((v_ >> 12) & 7) + (dot_ % 8 == 0 ? 8 : 0));

        (dot_ % 8 == 0 ? next_pattern_high_ : next_pattern_low_) = memory_read(address);
        break;
    }
    default:
        break;
    }
}

void Ppu::shift_background() {
    pattern_low_ = static_cast<std::uint16_t>(pattern_low_ << 1);
    pattern_high_ = static_cast<std::uint16_t>(pattern_high_ << 1);
    attribute_low_ = static_cast<std::uint16_t>(attribute_low_ << 1);
    attribute_high_ = static_cast<std::uint16_t>(attribute_high_ << 1);
}

/* The fetched tile goes into the low bytes; its palette bits fill a whole byte each, as they apply
 * to all 8 of its pixels. */
void Ppu::reload_background() {
    pattern_low_ = static_cast<std::uint16_t>((pattern_low_ & 0xFF00) | next_pattern_low_);
    pattern_high_ = static_cast<std::uint16_t>((pattern_high_ & 0xFF00) | next_pattern_high_);
    const unsigned low = (next_attribute_ & 1) != 0 ? 0xFF : 0;
    const unsigned high = (next_attribute_ & 2) != 0 ? 0xFF : 0;

    attribute_low_ = static_cast<std::uint16_t>((attribute_low_ & 0xFF00) | low);
    attribute_high_ = static_cast<std::uint16_t>((attribute_high_ & 0xFF00) | high);
}

void Ppu::draw_pixel() {
    std::uint8_t color = palette_[0];
    const unsigned x = dot_ - 1;

    if (!rendering_enabled()) {
        /* With the picture off, the PPU draws the color v points at if that is in the palette,
         * and the backdrop otherwise (PPU_rendering). */
        const std::uint16_t address = v_ & address_mask;

        if (address >= 0x3F00) {
            color = palette_[palette_index(address)];
        }
    } else if ((mask_ & show_background) != 0 && (x >= 8 || (mask_ & show_left_background) != 0)) {
        const unsigned tap = 0x8000U >> fine_x_;
        const unsigned pixel =
            ((pattern_high_ & tap) != 0 ? 2U : 0U) | ((pattern_low_ & tap) != 0 ? 1U : 0U);

        if (pixel != 0) {
            const unsigned palette =
                ((attribute_high_ & tap) != 0 ? 2U : 0U) | ((attribute_low_ & tap) != 0 ? 1U : 0U);

            color = palette_[palette_index(static_cast<std::uint16_t>(palette * 4 + pixel))];
        }
    }
    frame_[scanline_ * frame_width + x] = color;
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

void Ppu::advance_address() {
    /* While the picture is being drawn, an access of $2007 steps v the way the drawing does, one
     * tile right and one row down at once, whatever $2000 bit 2 says (PPU_registers). */
    if (rendering_enabled() && (scanline_ < frame_height || scanline_ == pre_render_line)) {
        increment_coarse_x(v_);
        increment_y(v_);
        return;
    }
    v_ = (v_ + ((ctrl_ & increment_by_32) != 0 ? 32 : 1)) & v_mask;
}

std::uint8_t Ppu::read_register(unsigned reg) {
    switch (reg) {
    case port::status:
        /* Only the flags go onto the latch (bits 7-5); the low five bits keep what it held. Sprite
         * 0 and overflow, bits 6 and 5, are clear until sprites exist (PLAN.md, step 4.3). */
        io_bus_ = static_cast<std::uint8_t>((io_bus_ & 0x1F) | (vblank_ ? 0x80 : 0));
        vblank_ = false;
        write_toggle_ = false;
        nmi_line_ = false;
        nmi_delay_ = 0;
        /* A read at the dot before the flag would be set returns it clear and keeps it from being
         * set. The reads on the dots after it return it set and clear it as usual, and a read in
         * the first dots also takes the NMI away (see nmi_line). */
        if (scanline_ == vblank_line && dot_ == 0) {
            vblank_suppressed_ = true;
        }
        break;
    case port::oam_data: {
        /* Bits 2-4 of a sprite's attribute byte are not stored, and read as 0. */
        const bool attribute = (oam_addr_ & 3) == 2;

        io_bus_ = attribute ? oam_[oam_addr_] & 0xE3 : oam_[oam_addr_];
        break;
    }
    case port::data: {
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
        advance_address();
        break;
    }
    default:
        break;  // the write-only ports: the latch is the answer
    }
    return io_bus_;
}

void Ppu::write_register(unsigned reg, std::uint8_t value) {
    io_bus_ = value;
    switch (reg) {
    case port::control: {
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
    case port::mask:
        mask_ = value;
        break;
    case port::oam_address:
        oam_addr_ = value;
        break;
    case port::oam_data:
        oam_[oam_addr_++] = value;
        break;
    case port::scroll:
        if (!write_toggle_) {
            fine_x_ = value & 7;
            t_ = static_cast<std::uint16_t>((t_ & ~0x001F) | (value >> 3));
        } else {
            t_ = static_cast<std::uint16_t>((t_ & ~0x73E0) | ((value & 7) << 12) |
                                            ((value >> 3) << 5));
        }
        write_toggle_ = !write_toggle_;
        break;
    case port::address:
        if (!write_toggle_) {
            /* Bit 14 of t is cleared, and bits 6 and 7 of the byte are not used. */
            t_ = static_cast<std::uint16_t>((t_ & 0x00FF) | ((value & 0x3F) << 8));
        } else {
            t_ = static_cast<std::uint16_t>((t_ & 0xFF00) | value);
            v_ = t_;
        }
        write_toggle_ = !write_toggle_;
        break;
    case port::data:
        memory_write(v_, value);
        advance_address();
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
    vblank_suppressed_ = false;
}

}  // namespace qnes

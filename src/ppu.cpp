#include <ppu.h>
#include <state.h>

#include <palette.h>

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
constexpr std::uint8_t greyscale = 0x01;             // $2001 bit 0
constexpr std::uint8_t show_left_background = 0x02;  // $2001 bit 1: in the leftmost 8 pixels
constexpr std::uint8_t show_left_sprites = 0x04;     // $2001 bit 2
constexpr std::uint8_t show_background = 0x08;       // $2001 bit 3
constexpr std::uint8_t show_sprites = 0x10;          // $2001 bit 4
constexpr std::uint8_t sprite_table = 0x08;          // $2000 bit 3: the 8x8 sprites' pattern table
constexpr std::uint8_t tall_sprites = 0x20;          // $2000 bit 5: 8x16 sprites
constexpr std::uint8_t sprite_behind = 0x20;         // an attribute byte's bit 5
constexpr std::uint8_t sprite_flip_x = 0x40;         // bit 6
constexpr std::uint8_t sprite_flip_y = 0x80;         // bit 7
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
    void state(StateIo&) override {}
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

std::uint8_t reverse_bits(std::uint8_t byte) {
    std::uint8_t reversed = 0;

    for (unsigned i = 0; i < 8; ++i) {
        reversed = static_cast<std::uint8_t>((reversed << 1) | ((byte >> i) & 1));
    }
    return reversed;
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
    if (write_ignore_ != 0) {
        --write_ignore_;
    }
    if (nmi_delay_ != 0 && --nmi_delay_ == 0) {
        nmi_line_ = true;
    }
    /*
     * The skip is the jump from the pre-render line's dot 339 to dot 0 of line 0 when the frame it
     * leads into is odd and rendering is enabled. The wiki does not say whether the first frame
     * after power-on is odd or even, so it is taken as even here, which makes the next one the
     * first to be short. `10-even_odd_timing` fixes the rest: it passes only if the skip sees a
     * $2001 write 3 dots late, for turning rendering on and off alike (PLAN.md, Open decisions).
     */
    if (region_ == Region::ntsc && scanline_ == pre_render_line_ && dot_ == 339 && !odd_frame_ &&
        (skip_mask() & 0x18) != 0) {
        dot_ = 0;
        scanline_ = 0;
        odd_frame_ = true;
        return;
    }
    if (++dot_ == dots_per_line) {
        dot_ = 0;
        if (++scanline_ == lines_per_frame_) {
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
        } else if (scanline_ == pre_render_line_) {
            vblank_ = false;
            nmi_line_ = false;
            nmi_delay_ = 0;
            sprite_zero_hit_ = false;
            sprite_zero_hit_pending_ = false;
            sprite_overflow_ = false;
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

    if (!visible && scanline_ != pre_render_line_) {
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
        } else if (scanline_ == pre_render_line_ && dot_ >= 280 && dot_ <= 304) {
            v_ = static_cast<std::uint16_t>((v_ & ~0x7BE0) | (t_ & 0x7BE0));
        }
    }
    if (sprite_zero_hit_pending_) {
        sprite_zero_hit_ = true;
        sprite_zero_hit_pending_ = false;
    }
    if (rendering_enabled()) {
        if (visible && dot_ <= 256) {
            evaluate_sprites();
        } else if (dot_ >= 257 && dot_ <= 320) {
            fetch_sprite();
        }
    }
    if (visible && dot_ >= 1 && dot_ <= 256) {
        draw_pixel();
    }
}

/* Whether a sprite whose Y byte is y shows on the line after this one: it is drawn from the line
 * below y, for its height. */
bool Ppu::in_sprite_range(std::uint8_t y) const {
    const unsigned height = (ctrl_ & tall_sprites) != 0 ? 16 : 8;

    return static_cast<unsigned>(scanline_ - y) < height;
}

/*
 * Sprite evaluation (https://www.nesdev.org/wiki/PPU_sprite_evaluation). Dots 1-64 fill the
 * secondary OAM with $FF. From dot 65 an odd dot reads a byte of OAM and the even dot after it acts
 * on it: it looks for sprites in range from the start of OAM, copying the 4 bytes of each into the
 * secondary OAM, until it has 8. Then it goes on for a ninth to set the overflow flag, but wrongly:
 * when a byte is not in range it moves on to the next sprite and to the next byte of it, so it
 * compares the Y position with tile, attribute and X bytes. Once it has gone through all of OAM it
 * only reads. The lines after dot 256 draw what it found.
 */
void Ppu::evaluate_sprites() {
    if (dot_ == 0) {
        return;
    }
    if (dot_ <= 64) {
        if (dot_ % 2 == 0) {
            secondary_oam_[dot_ / 2 - 1] = 0xFF;
        }
        return;
    }
    if (dot_ == 65) {
        eval_phase_ = Evaluation::scan;
        eval_addr_ = oam_addr_;
        eval_found_ = 0;
        eval_sprite_zero_ = false;
    }
    if (eval_phase_ == Evaluation::done) {
        return;
    }
    if (dot_ % 2 == 1) {
        eval_latch_ = oam_[eval_addr_];
        return;
    }
    switch (eval_phase_) {
    case Evaluation::scan:
        secondary_oam_[eval_found_ * 4] = eval_latch_;
        if (in_sprite_range(eval_latch_)) {
            eval_sprite_zero_ = eval_sprite_zero_ || (eval_found_ == 0 && eval_addr_ < 4);
            eval_phase_ = Evaluation::copy;
            eval_copied_ = 1;
            ++eval_addr_;
        } else {
            eval_addr_ += 4;
        }
        break;
    case Evaluation::copy:
        secondary_oam_[eval_found_ * 4 + eval_copied_] = eval_latch_;
        ++eval_addr_;
        if (++eval_copied_ == 4) {
            ++eval_found_;
            eval_phase_ = eval_found_ < 8 ? Evaluation::scan : Evaluation::overflow;
            eval_addr_ &= ~3U;  // the check for a ninth starts at the first byte of an entry
        }
        break;
    case Evaluation::overflow:
        if (in_sprite_range(eval_latch_)) {
            /* The flag is all it can change from here, so the rest of the line is not looked at. */
            sprite_overflow_ = true;
            eval_phase_ = Evaluation::done;
        } else {
            /* The bug: n and m both move on, m without carry, instead of n alone. */
            eval_addr_ = (((eval_addr_ >> 2) + 1) << 2) | (((eval_addr_ & 3) + 1) & 3);
        }
        break;
    case Evaluation::done:
        break;
    }
    if (eval_addr_ >= 256) {
        eval_phase_ = Evaluation::done;
    }
}

/*
 * The pattern fetches of the sprites found, 8 dots each from dot 257, the reads on the second dot
 * of their two like the background's: the low plane on the sixth dot, the high one on the eighth.
 * The slots with no sprite fetch tile $FF and are transparent. The pre-render line has no
 * evaluation before it, so its slots are all empty (no sprites on the first line). The row is that
 * of the line just evaluated, as the sprite is drawn on the one after it. OAMADDR is 0 throughout
 * (https://www.nesdev.org/wiki/PPU_OAM).
 */
void Ppu::fetch_sprite() {
    oam_addr_ = 0;
    const unsigned slot = (dot_ - 257) / 8;
    const unsigned step = (dot_ - 257) % 8;
    const bool present = scanline_ != pre_render_line_ && slot < eval_found_;
    const bool tall = (ctrl_ & tall_sprites) != 0;

    if (step == 5) {
        const std::uint8_t y = secondary_oam_[slot * 4];
        const std::uint8_t tile = present ? secondary_oam_[slot * 4 + 1] : 0xFF;
        const std::uint8_t attribute = present ? secondary_oam_[slot * 4 + 2] : 0;
        unsigned row = present ? static_cast<unsigned>(scanline_ - y) : 0;

        sprite_present_[slot] = present;
        sprite_attribute_[slot] = attribute;
        sprite_x_[slot] = present ? secondary_oam_[slot * 4 + 3] : 0xFF;
        if (slot == 0) {
            sprite_zero_in_slot_ = present && eval_sprite_zero_;
        }
        if ((attribute & sprite_flip_y) != 0) {
            row = (tall ? 15 : 7) - row;
        }
        if (tall) {
            /* The tile's bit 0 picks the table; the two halves are tile and tile + 1. */
            const unsigned half = (tile & 0xFEU) + (row >= 8 ? 1U : 0U);

            const unsigned table = (tile & 1U) << 12;

            sprite_address_ = static_cast<std::uint16_t>(table + half * 16 + (row & 7));
        } else {
            sprite_address_ = static_cast<std::uint16_t>(
                ((ctrl_ & sprite_table) != 0 ? 0x1000 : 0) + tile * 16 + row);
        }
        sprite_low_[slot] = memory_read(sprite_address_);
    } else if (step == 7) {
        sprite_high_[slot] = memory_read(static_cast<std::uint16_t>(sprite_address_ + 8));
        if (!present) {
            sprite_low_[slot] = 0;
            sprite_high_[slot] = 0;
        } else if ((sprite_attribute_[slot] & sprite_flip_x) != 0) {
            sprite_low_[slot] = reverse_bits(sprite_low_[slot]);
            sprite_high_[slot] = reverse_bits(sprite_high_[slot]);
        }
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

/*
 * The pixel of this dot: the background's and the first sprite's that is not transparent, put
 * together by the priority table (https://www.nesdev.org/wiki/PPU_sprite_priority). A pixel is
 * transparent when its pattern bits are 0, and the backdrop shows through two transparent ones.
 * Sprite 0's opaque pixel over an opaque background one sets the hit flag, from the next dot on, as
 * the wiki has the image start at dot 2; never at x = 255.
 */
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
        store_pixel(x, color);
        return;
    }
    const Layer background = background_pixel(x);
    const Layer sprite = sprite_pixel(x);

    if (sprite.zero && sprite.pattern != 0 && background.pattern != 0 && x != 255) {
        sprite_zero_hit_pending_ = true;
    }
    if (sprite.pattern != 0 && (background.pattern == 0 || !sprite.behind)) {
        const unsigned entry = 0x10 + sprite.palette * 4 + sprite.pattern;

        color = palette_[palette_index(static_cast<std::uint16_t>(entry))];
    } else if (background.pattern != 0) {
        const unsigned entry = background.palette * 4 + background.pattern;

        color = palette_[palette_index(static_cast<std::uint16_t>(entry))];
    }
    store_pixel(x, color);
}

Ppu::Layer Ppu::background_pixel(unsigned x) const {
    Layer layer;

    if ((mask_ & show_background) != 0 && (x >= 8 || (mask_ & show_left_background) != 0)) {
        const unsigned tap = 0x8000U >> fine_x_;

        layer.pattern =
            ((pattern_high_ & tap) != 0 ? 2U : 0U) | ((pattern_low_ & tap) != 0 ? 1U : 0U);
        layer.palette =
            ((attribute_high_ & tap) != 0 ? 2U : 0U) | ((attribute_low_ & tap) != 0 ? 1U : 0U);
    }
    return layer;
}

/* The first of the eight slots with an opaque pixel here; none gives a transparent layer. */
Ppu::Layer Ppu::sprite_pixel(unsigned x) const {
    Layer layer;

    if ((mask_ & show_sprites) == 0 || (x < 8 && (mask_ & show_left_sprites) == 0)) {
        return layer;
    }
    for (unsigned slot = 0; slot < 8; ++slot) {
        const unsigned across = x - sprite_x_[slot];  // wraps for a sprite to the right

        if (!sprite_present_[slot] || across >= 8) {
            continue;
        }
        const unsigned bit = 7 - across;
        const unsigned pattern =
            (((sprite_high_[slot] >> bit) & 1U) << 1) | ((sprite_low_[slot] >> bit) & 1U);

        if (pattern != 0) {
            layer.pattern = pattern;
            layer.palette = sprite_attribute_[slot] & 3U;
            layer.behind = (sprite_attribute_[slot] & sprite_behind) != 0;
            layer.zero = slot == 0 && sprite_zero_in_slot_;
            break;
        }
    }
    return layer;
}

/* Greyscale (`$2001` bit 0) keeps only the color's column, and the emphasis bits go with the pixel,
 * as both are read at the dot it is drawn on; the stored palette is never changed. The pixel's
 * emphasis bits are blue, green and red (bits 2-0 of `emphasis`) whatever the region: on PAL the
 * mask's bit 5 is green and bit 6 is red, the wiki's "PPU registers" (PPUMASK) and "Cycle
 * reference chart", so the two are exchanged. */
void Ppu::store_pixel(unsigned x, std::uint8_t color) {
    /* PAL's border (wiki "PAL video", "Larger border"; "PPU rendering"): black, not the backdrop,
     * on the top line and the left and right 2 pixels, with rendering on or off, and neither
     * greyscale nor emphasis applies. Sprite 0's hit is unchanged, so it is set before this. */
    if (region_ == Region::pal && (scanline_ == 0 || x < 2 || x >= frame_width - 2)) {
        frame_[scanline_ * frame_width + x] = 0x0F;
        return;
    }
    if ((mask_ & greyscale) != 0) {
        color &= 0x30;
    }
    unsigned emphasis = mask_ >> 5;

    if (region_ == Region::pal) {
        emphasis = (emphasis & 4U) | ((emphasis & 1U) << 1) | ((emphasis >> 1) & 1U);
    }
    frame_[scanline_ * frame_width + x] = static_cast<std::uint16_t>(color | (emphasis << 6));
}

void Ppu::copy_rgb(std::uint32_t* out) const {
    for (std::size_t i = 0; i < frame_.size(); ++i) {
        out[i] = rgb(frame_[i]);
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

std::uint8_t Ppu::peek_palette(unsigned index) const {
    return palette_[palette_index(static_cast<std::uint16_t>(index))];
}

std::uint8_t Ppu::memory_read(std::uint16_t address) {
    address &= address_mask;
    mapper_->ppu_address(address, dots_);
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
    mapper_->ppu_address(address, dots_);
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
    if (rendering_now()) {
        increment_coarse_x(v_);
        increment_y(v_);
        return;
    }
    v_ = (v_ + ((ctrl_ & increment_by_32) != 0 ? 32 : 1)) & v_mask;
}

void Ppu::drive_io_bus(std::uint8_t value, std::uint8_t mask) {
    io_bus_ = static_cast<std::uint8_t>((io_bus_ & ~mask) | (value & mask));
    for (unsigned bit = 0; bit < 8; ++bit) {
        if (((value & mask) >> bit & 1) != 0) {
            io_refreshed_[bit] = dots_;
        }
    }
}

void Ppu::decay_io_bus() {
    for (unsigned bit = 0; bit < 8; ++bit) {
        if (dots_ - io_refreshed_[bit] > io_decay_dots) {
            io_bus_ = static_cast<std::uint8_t>(io_bus_ & ~(1u << bit));
        }
    }
}

std::uint8_t Ppu::read_register(unsigned reg) {
    decay_io_bus();
    switch (reg) {
    case port::status:
        /* Only the flags go onto the latch (bits 7-5); the low five bits keep what it held. */
        drive_io_bus(static_cast<std::uint8_t>((vblank_ ? 0x80 : 0) | (sprite_zero_hit_ ? 0x40 : 0) |
                                               (sprite_overflow_ ? 0x20 : 0)),
                     0xE0);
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

        std::uint8_t value = attribute ? oam_[oam_addr_] & 0xE3 : oam_[oam_addr_];

        /* The secondary OAM is being cleared, and the read sees that, $FF. */
        if (rendering_enabled() && scanline_ < frame_height && dot_ >= 1 && dot_ <= 64) {
            value = 0xFF;
        }
        drive_io_bus(value, 0xFF);
        break;
    }
    case port::data: {
        const std::uint16_t address = v_ & address_mask;

        if (address >= 0x3F00) {
            /* The palette answers at once, with the latch in the two bits it has no entry for,
             * while the buffer takes the nametable byte underneath ($2Fxx). */
            const std::uint8_t entry = palette_[palette_index(address)];

            drive_io_bus(static_cast<std::uint8_t>((mask_ & 1) != 0 ? entry & 0x30 : entry), 0x3F);
            read_buffer_ = memory_read(address & 0x2FFF);
        } else {
            drive_io_bus(read_buffer_, 0xFF);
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
    drive_io_bus(value, 0xFF);
    if (write_ignore_ != 0 && (reg <= port::mask || reg == port::scroll || reg == port::address)) {
        return;  // the window after power-on or reset; the latch was still loaded
    }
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
        mask_before_ = skip_mask();
        mask_ = value;
        mask_written_ = dots_;
        break;
    case port::oam_address:
        oam_addr_ = value;
        break;
    case port::oam_data:
        /* While the picture is drawn the PPU is using OAM, and a write changes nothing; nor does it
         * during the 2C07's forced refresh (see oam_refreshing). */
        if (!rendering_now() && !oam_refreshing()) {
            oam_[oam_addr_++] = value;
        }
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
            mapper_->ppu_address(v_ & address_mask, dots_);  // v is on the address bus now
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
    mask_before_ = 0;
    write_toggle_ = false;
    nmi_line_ = false;
    nmi_delay_ = 0;
    vblank_suppressed_ = false;
    /* The netlist's reset puts the beam at (0,0) (PLAN.md, Open decisions). It clears a set vblank
     * flag at (0,73), for a reason not found; here it goes with the beam, 73 dots early. */
    vblank_ = false;
    scanline_ = 0;
    dot_ = 0;
    write_ignore_ = window_dots();
}

void Ppu::state(StateIo& io) {
    io.bounded(scanline_, lines_per_frame_);
    io.bounded(dot_, dots_per_line);
    io.value(dots_);
    io.value(vblank_);
    io.value(vblank_suppressed_);
    io.value(ctrl_);
    io.value(mask_);
    io.value(io_bus_);
    io.value(io_refreshed_);
    io.value(write_toggle_);
    io.bounded(write_ignore_, window_dots() + 1);
    io.value(nmi_line_);
    io.value(nmi_delay_);
    io.bounded(v_, 0x8000);
    io.bounded(t_, 0x8000);
    io.bounded(fine_x_, 8);
    io.value(oam_addr_);
    io.value(read_buffer_);
    io.value(oam_);
    io.value(vram_);
    io.value(palette_);
    io.value(next_tile_);
    io.value(next_attribute_);
    io.value(next_pattern_low_);
    io.value(next_pattern_high_);
    io.value(pattern_low_);
    io.value(pattern_high_);
    io.value(attribute_low_);
    io.value(attribute_high_);
    io.value(frame_);
    io.value(secondary_oam_);
    io.choice(eval_phase_, Evaluation::done);
    io.bounded(eval_addr_, 260);
    io.bounded(eval_found_, 9);
    io.bounded(eval_copied_, 5);  // it stops at 4 until the next sprite starts
    io.value(eval_latch_);
    io.value(eval_sprite_zero_);
    io.value(sprite_low_);
    io.value(sprite_high_);
    io.value(sprite_attribute_);
    io.value(sprite_x_);
    io.value(sprite_present_);
    io.bounded(sprite_address_, 0x2000);
    io.value(sprite_zero_in_slot_);
    io.value(sprite_zero_hit_);
    io.value(sprite_zero_hit_pending_);
    io.value(sprite_overflow_);
    io.value(odd_frame_);
    io.value(mask_before_);
    io.value(mask_written_);
    /* What the evaluation indexes the OAM and the secondary OAM with while it runs. */
    io.require(eval_phase_ == Evaluation::done || eval_addr_ < oam_.size());
    io.require((eval_phase_ != Evaluation::scan && eval_phase_ != Evaluation::copy) ||
               eval_found_ < 8);
}

}  // namespace qnes

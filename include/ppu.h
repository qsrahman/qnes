#ifndef PPU_H
#define PPU_H

#include <mapper.h>
#include <region.h>

#include <array>
#include <cstddef>
#include <cstdint>

namespace qnes {

class StateIo;

/*
 * The 2C02 (and the PAL 2C07, which differs in its line count and has no skipped dot) so far: where the beam is, the odd-frame skipped dot, the vblank flag, the NMI pin,
 * the registers $2000-$2007, the OAM and address space behind them, and the background: the tile
 * fetches, the shifters and the steps of v (https://www.nesdev.org/wiki/PPU_rendering), and the
 * sprites: the evaluation of OAM into the secondary OAM on dots 65-256, the pattern fetches on
 * dots 257-320 and the pixels (https://www.nesdev.org/wiki/PPU_sprite_evaluation). Frames are 262
 * lines of 341 dots: lines 0-239 are visible, 240 is idle, 241-260
 * are vblank and 261 is the pre-render line (https://www.nesdev.org/wiki/PPU_frame_timing). Dots
 * count from 0, as on the wiki. One call of tick is one dot.
 *
 * The CPU reaches the registers through read_register and write_register, with the register number
 * 0-7 that its address selects (the bus does the repeat of the eight every 8 bytes). The PPU's
 * I/O bus latch, the byte the CPU sees from write-only ports, is modeled, with each bit decaying
 * to 0 if it is not refreshed with a 1 for `io_decay_dots` (https://www.nesdev.org/wiki/Open_bus_behavior).
 */
class Ppu {
public:
    static constexpr unsigned dots_per_line = 341;
    /* The NTSC frame's lines and its pre-render line; `frame_lines()` and the region give the
     * console's own. */
    static constexpr unsigned lines_per_frame = 262;
    static constexpr unsigned vblank_line = 241;
    static constexpr unsigned pre_render_line = 261;
    /*
     * The PAL frame: the same 240 visible lines, one post-render line and the vblank flag set at
     * line 241 as on NTSC, but 70 vblank lines instead of 20, so 312 lines and the pre-render line
     * is 311; 341 * 312 = 106,392 dots, with no skipped dot on odd frames. The wiki's Cycle
     * reference chart gives the totals and "PPU rendering" the 70 lines
     * (https://www.nesdev.org/wiki/Cycle_reference_chart). That the flag falls at the start of
     * the pre-render line, as on NTSC, is not confirmed for PAL: "PPU frame timing" lists it as a
     * to-do.
     */
    static constexpr unsigned pal_lines_per_frame = 312;
    static constexpr unsigned nmi_rise_delay = 2;
    /* How many dots after a $2001 write the odd-frame skip sees the new mask. */
    static constexpr unsigned skip_mask_lag = 3;
    /* 600 ms of dots (5,369,318 a second): the wiki and blargg's ppu_open_bus say about that, and
     * that it varies from console to console and with the temperature. */
    static constexpr std::uint64_t io_decay_dots = 3'221'591;
    static constexpr unsigned frame_width = 256;
    static constexpr unsigned frame_height = 240;

    /* The cartridge answers the pattern tables at $0000-$1FFF; it must outlive the PPU. A PPU
     * built without one has none: reads there are 0 and writes are lost. */
    explicit Ppu(Mapper& mapper = no_cartridge(), Region region = Region::ntsc)
        : mapper_(&mapper), region_(region) {}

    Region region() const { return region_; }
    /* Lines in a frame: 262 for NTSC, 312 for PAL; the pre-render line is the last. */
    unsigned frame_lines() const { return lines_per_frame_; }

    /* Runs one dot. */
    void tick();

    /* A read of register 0-7. The write-only ones return the I/O bus latch. */
    std::uint8_t read_register(unsigned reg);
    /* A write to register 0-7: it loads the latch, whatever the register. */
    void write_register(unsigned reg, std::uint8_t value);

    /* What the reset button does: clears $2000, $2001, the write toggle and the NMI pin, and starts
     * the write-ignore window again, and puts the beam at line 0, dot 0 with the vblank flag clear. The
     * address registers and the memories are left as they are. */
    void reset();

    unsigned scanline() const { return scanline_; }
    unsigned dot() const { return dot_; }
    /* The PPU dots run since power-on, counting every dot the skip takes away as not run. */
    std::uint64_t dots() const { return dots_; }
    bool vblank() const { return vblank_; }

    std::uint8_t ctrl() const { return ctrl_; }  // $2000
    std::uint8_t mask() const { return mask_; }  // $2001
    /* Whether the background (mask bit 3) or the sprites (bit 4) are on. */
    bool rendering_enabled() const { return (mask_ & 0x18) != 0; }
    /* The write toggle ("w") $2005 and $2006 share: set by the first of a pair of writes, cleared
     * by the second and by a $2002 read. */
    bool write_toggle() const { return write_toggle_; }
    /* Dots left of the window after power-on or reset in which writes to $2000, $2001, $2005 and
     * $2006 are ignored; 0 once it is over. */
    unsigned write_ignore_dots() const { return write_ignore_; }
    /* Ends the window at once, leaving the beam where it is: for a caller that wants a console as
     * it is after the first frame (tests that write to the registers before running one). */
    void end_write_ignore() { write_ignore_ = 0; }
    /* The VRAM address ("v") and the temporary one ("t"), 15 bits each, and the fine X scroll
     * (3 bits): https://www.nesdev.org/wiki/PPU_scrolling */
    std::uint16_t v() const { return v_; }
    std::uint16_t t() const { return t_; }
    std::uint8_t fine_x() const { return fine_x_; }
    std::uint8_t oam_addr() const { return oam_addr_; }
    /* The 256 bytes of sprite memory, as stored (bits 2-4 of attribute bytes included). */
    const std::array<std::uint8_t, 256>& oam() const { return oam_; }
    std::uint8_t io_bus() const { return io_bus_; }
    /* $2002 bit 6, set when an opaque pixel of sprite 0 is drawn over an opaque background one, and
     * bit 5, set when the evaluation finds a ninth sprite on a line (with the hardware's bug in
     * where it looks). Both are cleared on dot 1 of the pre-render line. */
    bool sprite_zero_hit() const { return sprite_zero_hit_; }
    bool sprite_overflow() const { return sprite_overflow_; }
    /* The up to 8 sprites found on the line just evaluated, 4 bytes each, $FF where there are
     * none. */
    const std::array<std::uint8_t, 32>& secondary_oam() const { return secondary_oam_; }

    /*
     * The picture so far, row by row: for each pixel drawn on its dot, so a line is complete after
     * dot 256 and the frame after line 239, the NES color (0-63, the palette's own number, ANDed
     * with $30 if $2001 bit 0 was set) with the emphasis bits ($2001 bits 7-5: blue, green, red;
     * on PAL red and green are bits 6 and 5, so they are exchanged) above it as bits 8-6 (blue,
     * green, red), which is an entry of `rgb` (palette.h). Where the background is off the pixel is the
     * backdrop, palette entry 0.
     */
    const std::array<std::uint16_t, frame_width * frame_height>& frame() const { return frame_; }

    /* The byte of a nametable ($2000-$2FFF, mirrored as the board says) as a read of $2007 would
     * get it, with no side effect: for a test runner and a debugger. */
    std::uint8_t peek_nametable(std::uint16_t address) const { return vram_[nametable_index(address)]; }

    /* A byte of the pattern tables ($0000-$1FFF, as the board maps them now) and an entry of the
     * palette RAM (0-31, with the sprite palettes' backdrop entries as the background's), read with no
     * side effect: not through the PPU's own bus, which tells the board the address (its A12
     * filter and the MMC2 latches watch it): for a debugger. */
    std::uint8_t peek_pattern(std::uint16_t address) const {
        return mapper_->ppu_read(address & 0x1FFF);
    }
    std::uint8_t peek_palette(unsigned index) const;

    /* Sets a byte of a nametable as `peek_nametable` reads it, or of sprite memory, with no side
     * effect: for a debugger. */
    void poke_nametable(std::uint16_t address, std::uint8_t value) {
        vram_[nametable_index(address)] = value;
    }
    void poke_oam(std::uint8_t index, std::uint8_t value) { oam_[index] = value; }

    /* The picture as 0x00RRGGBB pixels, into the caller's buffer of frame_width * frame_height. */
    void copy_rgb(std::uint32_t* out) const;

    /*
     * The NMI pin the CPU is wired to: true while the vblank flag and $2000 bit 7 are both set, so
     * the CPU's edge detector sees it rise once per vblank. It rises 2 dots after the flag does,
     * and a status read before then takes the flag and the NMI away together: the wiki says a read
     * on the dot before the flag rises, or on the same dot or the one after, keeps the NMI from
     * firing, and one two or more dots after does not (PPU_frame_timing and PPU_registers on the
     * wiki). It rises at once when $2000 bit 7 is set while the flag is. Where the 2 dots come from
     * is the wiki's relative wording, not a measured delay: to be checked with the blargg
     * ppu_vbl_nmi tests (PLAN.md, Open decisions).
     */
    bool nmi_line() const { return nmi_line_; }

    /* Saves or loads the state (state.h). */
    void state(StateIo& io);

private:
    /* The PPU's own 14-bit address space, as $2007 sees it. */
    std::uint8_t memory_read(std::uint16_t address);
    std::size_t nametable_index(std::uint16_t address) const;
    void memory_write(std::uint16_t address, std::uint8_t value);
    /* Moves v on by one access of $2007: 1, or 32 with $2000 bit 2. */
    void advance_address();
    /* Puts the bits of `value` selected by `mask` on the I/O bus latch, refreshing the ones that are
     * 1; `decay_io_bus` clears those not refreshed for `io_decay_dots`. */
    void drive_io_bus(std::uint8_t value, std::uint8_t mask);
    void decay_io_bus();
    /* What the background does on the dot just reached, on a visible or the pre-render line. */
    void render_dot();
    void fetch_tile_byte();
    void shift_background();
    void reload_background();
    /* One layer's pixel at column x: a pattern value of 0 is transparent. `behind` and `zero` are
     * the sprite's own: it is drawn behind an opaque background pixel, and it is sprite 0. */
    struct Layer {
        unsigned pattern = 0;
        unsigned palette = 0;
        bool behind = false;
        bool zero = false;
    };
    void draw_pixel();
    Layer background_pixel(unsigned x) const;
    Layer sprite_pixel(unsigned x) const;
    void store_pixel(unsigned x, std::uint8_t color);
    /* The 2C07 refreshes OAM by itself from 24 scanlines after NMI (241), so lines 265 to 310, up to
     * the pre-render line, and OAM cannot be written then (the wiki's PPU registers, OAMDMA, and PPU
     * OAM, Dynamic RAM decay). The pages give no dot for the start, so whole lines are used, and
     * say nothing of rendering being off, which the wiki's "sprite evaluation can never be fully
     * disabled" on the 2C07 is taken to cover: it applies whatever $2001 holds. A dropped write
     * does not move OAMADDR, as during the picture. */
    bool oam_refreshing() const {
        return region_ == Region::pal && scanline_ >= vblank_line + 24 && scanline_ < pre_render_line_;
    }

    /* Rendering is on and the beam is on a line that fetches (visible or pre-render), so the PPU
     * itself is using v and the OAM. */
    bool rendering_now() const {
        return rendering_enabled() && (scanline_ < frame_height || scanline_ == pre_render_line_);
    }
    /* The mask as the odd-frame skip sees it: what it was skip_mask_lag dots ago. */
    std::uint8_t skip_mask() const {
        return dots_ - mask_written_ >= skip_mask_lag ? mask_ : mask_before_;
    }
    void evaluate_sprites();
    void fetch_sprite();
    bool in_sprite_range(std::uint8_t y) const;
    static Mapper& no_cartridge();
    /*
     * The write-ignore window, in dots from power-on or from the reset button's release: writes to
     * $2000, $2001, $2005 and $2006 have no effect, the write toggle included, until the pre-render
     * line's dot 1 (https://www.nesdev.org/wiki/PPU_power_up_state: "about 29658" CPU cycles,
     * 33,132 on PAL). A transistor-level simulation (metalnes, PLAN.md, Open decisions) shows the
     * release at (261,1) for each of the four registers, the same after the reset button; a write
     * whose strobe (the second half of its CPU cycle) is still on then counts, so a write whose
     * cycle starts at (260,340) or later is taken, and one before it is not: 261 * 341 - 1 dots
     * have run before the first taken write. The PAL line is the wiki's, from its cycle count.
     */
    unsigned window_dots() const { return pre_render_line_ * dots_per_line - 1; }

    Mapper* mapper_;
    Region region_;
    unsigned lines_per_frame_ = region_ == Region::pal ? pal_lines_per_frame : lines_per_frame;
    unsigned pre_render_line_ = lines_per_frame_ - 1;
    unsigned scanline_ = 0;
    unsigned dot_ = 0;
    std::uint64_t dots_ = 0;
    bool vblank_ = false;
    /* A $2002 read on the dot before vblank would rise: the flag is then not set at all. */
    bool vblank_suppressed_ = false;
    std::uint8_t ctrl_ = 0;
    std::uint8_t mask_ = 0;
    /* The mask before the last $2001 write, and the dot of that write: the odd-frame skip sees the
     * old one until skip_mask_lag dots have run. */
    std::uint8_t mask_before_ = 0;
    std::uint64_t mask_written_ = 0;
    std::uint8_t io_bus_ = 0;
    std::array<std::uint64_t, 8> io_refreshed_{};  // the dot each bit of io_bus_ was last set at
    bool write_toggle_ = false;
    unsigned write_ignore_ = window_dots();
    bool nmi_line_ = false;
    unsigned nmi_delay_ = 0;  // dots until a risen flag raises the line
    std::uint16_t v_ = 0;
    std::uint16_t t_ = 0;
    std::uint8_t fine_x_ = 0;
    std::uint8_t oam_addr_ = 0;
    std::uint8_t read_buffer_ = 0;  // what the next $2007 read below the palettes returns
    std::array<std::uint8_t, 256> oam_{};
    /* The nametables' RAM: four 1 KB tables. The console has two (CIRAM); the other two exist
     * only on a four-screen board, where the cartridge supplies them. */
    std::array<std::uint8_t, 4096> vram_{};
    std::array<std::uint8_t, 32> palette_{};
    /* The background's pipeline: the four bytes fetched for the next tile, the pattern shifters
     * (the tile being drawn in the high byte, the next in the low) and the attribute ones. */
    std::uint8_t next_tile_ = 0;
    std::uint8_t next_attribute_ = 0;  // the 2 palette bits of the next tile
    std::uint8_t next_pattern_low_ = 0;
    std::uint8_t next_pattern_high_ = 0;
    std::uint16_t pattern_low_ = 0;
    std::uint16_t pattern_high_ = 0;
    std::uint16_t attribute_low_ = 0;
    std::uint16_t attribute_high_ = 0;
    std::array<std::uint16_t, frame_width * frame_height> frame_{};

    /* Sprites. The evaluation of a line fills secondary_oam_ (eval_* is where it has got to), the
     * fetches of the same line turn it into the sprite_* slots, and those are drawn on the next. */
    enum class Evaluation { scan, copy, overflow, done };
    std::array<std::uint8_t, 32> secondary_oam_{};
    Evaluation eval_phase_ = Evaluation::done;
    unsigned eval_addr_ = 0;  // the byte of primary OAM being looked at; 256 or more is the end
    unsigned eval_found_ = 0;
    unsigned eval_copied_ = 0;  // bytes of the sprite being copied that are done
    std::uint8_t eval_latch_ = 0;
    bool eval_sprite_zero_ = false;  // sprite 0 is the first found
    std::array<std::uint8_t, 8> sprite_low_{};
    std::array<std::uint8_t, 8> sprite_high_{};
    std::array<std::uint8_t, 8> sprite_attribute_{};
    std::array<std::uint8_t, 8> sprite_x_{};
    std::array<bool, 8> sprite_present_{};
    std::uint16_t sprite_address_ = 0;
    bool sprite_zero_in_slot_ = false;  // slot 0 holds sprite 0
    bool sprite_zero_hit_ = false;
    bool sprite_zero_hit_pending_ = false;  // an overlap drawn on the last dot, raised on this one
    bool sprite_overflow_ = false;
    /* The parity of the frame that runs from one (0,0) to the next; the pre-render line at its end
     * belongs to the next frame, as on the wiki. The first frame is even. */
    bool odd_frame_ = false;
};

}  // namespace qnes

#endif

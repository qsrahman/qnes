#ifndef PPU_H
#define PPU_H

#include <mapper.h>

#include <array>
#include <cstddef>
#include <cstdint>

namespace qnes {

/*
 * The NTSC 2C02 so far: where the beam is, the odd-frame skipped dot, the vblank flag, the NMI pin,
 * the registers $2000-$2007, the OAM and address space behind them, and the background: the tile
 * fetches, the shifters and the steps of v (https://www.nesdev.org/wiki/PPU_rendering). Sprites,
 * the left-edge mask and what a register access in mid-frame does are not done. Frames are 262
 * lines of 341 dots: lines 0-239 are visible, 240 is idle, 241-260 are vblank and 261 is the
 * pre-render line (https://www.nesdev.org/wiki/PPU_frame_timing). Dots count from 0, as on the
 * wiki. One call of tick is one dot.
 *
 * The CPU reaches the registers through read_register and write_register, with the register number
 * 0-7 that its address selects (the bus does the repeat of the eight every 8 bytes). The PPU's
 * I/O bus latch, the byte the CPU sees from write-only ports, is modeled; its decay over some
 * milliseconds is not (https://www.nesdev.org/wiki/Open_bus_behavior).
 */
class Ppu {
public:
    static constexpr unsigned dots_per_line = 341;
    static constexpr unsigned lines_per_frame = 262;
    static constexpr unsigned vblank_line = 241;
    static constexpr unsigned pre_render_line = 261;
    static constexpr unsigned nmi_rise_delay = 2;
    static constexpr unsigned frame_width = 256;
    static constexpr unsigned frame_height = 240;

    /* The cartridge answers the pattern tables at $0000-$1FFF; it must outlive the PPU. A PPU
     * built without one has none: reads there are 0 and writes are lost. */
    explicit Ppu(Mapper& mapper = no_cartridge()) : mapper_(&mapper) {}

    /* Runs one dot. */
    void tick();

    /* A read of register 0-7. The write-only ones return the I/O bus latch. */
    std::uint8_t read_register(unsigned reg);
    /* A write to register 0-7: it loads the latch, whatever the register. */
    void write_register(unsigned reg, std::uint8_t value);

    /* What the reset button does: clears $2000, $2001, the write toggle and the NMI pin. The vblank
     * flag, the beam, the address registers and the memories are left as they are. */
    void reset();

    unsigned scanline() const { return scanline_; }
    unsigned dot() const { return dot_; }
    /* The PPU dots run since power-on, counting every dot the skip takes away as not run. */
    std::uint64_t dots() const { return dots_; }
    bool vblank() const { return vblank_; }

    std::uint8_t ctrl() const { return ctrl_; }  // $2000
    std::uint8_t mask() const { return mask_; }  // $2001
    /* Whether the background (mask bit 3) or the sprites (bit 4) are on, which decides the
     * odd-frame skip. */
    bool rendering_enabled() const { return (mask_ & 0x18) != 0; }
    /* The write toggle ("w") $2005 and $2006 share: set by the first of a pair of writes, cleared
     * by the second and by a $2002 read. */
    bool write_toggle() const { return write_toggle_; }
    /* The VRAM address ("v") and the temporary one ("t"), 15 bits each, and the fine X scroll
     * (3 bits): https://www.nesdev.org/wiki/PPU_scrolling */
    std::uint16_t v() const { return v_; }
    std::uint16_t t() const { return t_; }
    std::uint8_t fine_x() const { return fine_x_; }
    std::uint8_t oam_addr() const { return oam_addr_; }
    std::uint8_t io_bus() const { return io_bus_; }

    /*
     * The picture so far, row by row: the NES color (0-63, the palette's own number) of each pixel
     * drawn on its dot, so a line is complete after dot 256 and the frame after line 239. Where the
     * background is off the pixel is the backdrop, palette entry 0. Turning these numbers into RGB
     * and a buffer the caller owns is PLAN.md, step 4.4.
     */
    const std::array<std::uint8_t, frame_width * frame_height>& frame() const { return frame_; }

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

private:
    /* The PPU's own 14-bit address space, as $2007 sees it. */
    std::uint8_t memory_read(std::uint16_t address);
    std::size_t nametable_index(std::uint16_t address) const;
    void memory_write(std::uint16_t address, std::uint8_t value);
    /* Moves v on by one access of $2007: 1, or 32 with $2000 bit 2. */
    void advance_address();
    /* What the background does on the dot just reached, on a visible or the pre-render line. */
    void render_dot();
    void fetch_tile_byte();
    void shift_background();
    void reload_background();
    void draw_pixel();
    static Mapper& no_cartridge();

    Mapper* mapper_;
    unsigned scanline_ = 0;
    unsigned dot_ = 0;
    std::uint64_t dots_ = 0;
    bool vblank_ = false;
    /* A $2002 read on the dot before vblank would rise: the flag is then not set at all. */
    bool vblank_suppressed_ = false;
    std::uint8_t ctrl_ = 0;
    std::uint8_t mask_ = 0;
    std::uint8_t io_bus_ = 0;
    bool write_toggle_ = false;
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
    std::array<std::uint8_t, frame_width * frame_height> frame_{};
    /* The parity of the frame that runs from one (0,0) to the next; the pre-render line at its end
     * belongs to the next frame, as on the wiki. The first frame is even. */
    bool odd_frame_ = false;
};

}  // namespace qnes

#endif

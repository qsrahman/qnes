/* The PPU's background: the picture, and the steps of v that draw it. */
#include <ppu.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <memory>
#include <vector>

#include "test_common.h"
#include "test_ppu.h"

namespace {

using qnes::Ppu;
using qnes::Mirroring;

using Bytes = std::initializer_list<std::uint8_t>;

/* A repeatable stream of bytes, so a scene needs no data files. */
class Noise {
public:
    explicit Noise(std::uint32_t seed) : state_(seed) {}
    std::uint8_t next() {
        state_ = state_ * 1664525U + 1013904223U;
        return static_cast<std::uint8_t>(state_ >> 24);
    }

private:
    std::uint32_t state_;
};

/*
 * A scene: 8 KB of patterns, two 1 KB nametable pages (960 tile bytes then 64 attribute bytes
 * each) and the 16 background palette entries, all noise, written to the PPU through its ports. The
 * reference picture is drawn from these arrays alone, by looking each pixel up: no scrolling
 * registers, fetch or shifter is involved, so it is a check of the PPU against the definition of
 * what the tables mean.
 */
struct Scene {
    std::array<std::uint8_t, 8192> pattern{};
    std::array<std::array<std::uint8_t, 1024>, 2> page{};
    std::array<std::uint8_t, 16> palette{};
    Mirroring mirroring;
    std::unique_ptr<qnes::Nrom> nrom;
    std::unique_ptr<Ppu> ppu;

    explicit Scene(Mirroring mode, std::uint32_t seed) : mirroring(mode) {
        Noise noise(seed);

        for (auto& byte : pattern) {
            byte = noise.next();
        }
        for (auto& one : page) {
            for (auto& byte : one) {
                byte = noise.next();
            }
        }
        for (auto& entry : palette) {
            entry = noise.next() & 0x3F;
        }
        qnes::Cartridge cart;

        cart.prg.assign(16384, 0xEA);
        cart.chr_ram = true;
        cart.mirroring = mode;
        nrom = qnes::Nrom::create(std::move(cart));
        ppu = std::make_unique<Ppu>(*nrom);
        store(0x0000, pattern.data(), pattern.size());
        store(0x2000, page[0].data(), 1024);
        store(mode == Mirroring::vertical ? 0x2400 : 0x2800, page[1].data(), 1024);
        store(0x3F00, palette.data(), palette.size());
    }

    void store(std::uint16_t address, const std::uint8_t* bytes, std::size_t size) {
        set_address(*ppu, address);
        for (std::size_t i = 0; i < size; ++i) {
            ppu->write_register(7, bytes[i]);
        }
    }

    /* The color of the pixel at (x, y) of the 512 x 480 world of four tables, as the tables say. */
    std::uint8_t world(unsigned x, unsigned y, bool second_pattern_table) const {
        const unsigned table = (y / 240) * 2 + x / 256;
        const auto& nt = page[mirroring == Mirroring::vertical ? table & 1 : table >> 1];
        const unsigned tile_x = (x % 256) / 8;
        const unsigned tile_y = (y % 240) / 8;
        const unsigned tile = nt[tile_y * 32 + tile_x];
        /* One attribute byte per 4x4 tiles, a palette in each 2x2: bits 1-0 top left, 3-2 top
         * right, 5-4 bottom left and 7-6 bottom right. */
        const unsigned quadrant = ((tile_y / 2) % 2) * 2 + (tile_x / 2) % 2;
        const unsigned attribute = (nt[960 + (tile_y / 4) * 8 + tile_x / 4] >> (2 * quadrant)) & 3U;
        const unsigned base = (second_pattern_table ? 0x1000U : 0U) + tile * 16 + y % 8;
        const unsigned bit = 7 - x % 8;
        const unsigned low = (pattern[base] >> bit) & 1U;
        const unsigned high = (pattern[base + 8] >> bit) & 1U;
        const unsigned pixel = low | (high << 1);

        return palette[pixel == 0 ? 0 : attribute * 4 + pixel];
    }

    /* Draws the frame the scroll registers should give, with the nametable bits of $2000 as
     * `ctrl & 3`: the first of the (x, y) scroll values is the horizontal. The mask shows the
     * background, with or without its leftmost 8 pixels. */
    bool render(std::uint8_t ctrl, std::uint8_t scroll_x, std::uint8_t scroll_y,
                std::uint8_t mask = 0x0A) {
        ppu->write_register(0, ctrl);
        ppu->write_register(5, scroll_x);
        ppu->write_register(5, scroll_y);
        ppu->write_register(1, mask);
        /* The frame under way is a partial one; v is set from t on the pre-render line, so the
         * frame after it is the one to look at: run until the beam is past line 240 again. */
        bool seen_pre_render = false;

        for (unsigned i = 0; i < 3 * Ppu::dots_per_line * Ppu::lines_per_frame; ++i) {
            ppu->tick();
            seen_pre_render = seen_pre_render || ppu->scanline() == Ppu::pre_render_line;
            if (seen_pre_render && ppu->scanline() == 240) {
                break;
            }
        }
        CHECK(ppu->scanline() == 240);
        const unsigned world_x = (ctrl & 1) * 256U + scroll_x;
        const unsigned world_y = ((ctrl >> 1) & 1) * 240U + scroll_y;

        for (unsigned y = 0; y < Ppu::frame_height; ++y) {
            for (unsigned x = 0; x < Ppu::frame_width; ++x) {
                const bool clipped = x < 8 && (mask & 0x02) == 0;
                const std::uint8_t want =
                    clipped ? palette[0]
                            : world((world_x + x) % 512, (world_y + y) % 480, (ctrl & 0x10) != 0);

                if (ppu->frame()[y * Ppu::frame_width + x] != want) {
                    std::fprintf(stderr, "pixel (%u,%u): got %02X, want %02X\n", x, y,
                                 ppu->frame()[y * Ppu::frame_width + x], want);
                    return false;
                }
            }
        }
        return true;
    }
};

TEST(the_background_is_the_tables_looked_up_with_no_scroll) {
    Scene scene(Mirroring::vertical, 1);

    CHECK(scene.render(0x00, 0, 0));
    return true;
}

TEST(the_second_pattern_table_is_chosen_by_control_bit_4) {
    Scene scene(Mirroring::vertical, 2);

    CHECK(scene.render(0x10, 0, 0));
    return true;
}

/* Fine X moves the picture by single pixels and coarse X by tiles; the right edge runs into the
 * next table, which with vertical mirroring is the other page. */
TEST(horizontal_scrolling_moves_the_picture_across_the_tables) {
    for (const std::uint8_t scroll_x : Bytes{1, 3, 7, 8, 13, 200, 255}) {
        Scene scene(Mirroring::vertical, 10U + scroll_x);

        CHECK(scene.render(0x00, scroll_x, 0));
    }
    return true;
}

TEST(the_control_nametable_bits_choose_the_starting_table) {
    for (const std::uint8_t ctrl : Bytes{0x01, 0x02, 0x03}) {
        for (const Mirroring mode : {Mirroring::vertical, Mirroring::horizontal}) {
            Scene scene(mode, 20U + ctrl);

            CHECK(scene.render(ctrl, 5, 9));
        }
    }
    return true;
}

/* Fine Y moves by rows of pixels; row 29 is the last tile row of a table, so a vertical scroll
 * past it reads the table below (horizontal mirroring makes that the other page). */
TEST(vertical_scrolling_moves_the_picture_down_the_tables) {
    for (const std::uint8_t scroll_y : Bytes{1, 7, 8, 100, 233, 239}) {
        Scene scene(Mirroring::horizontal, 40U + scroll_y);

        CHECK(scene.render(0x00, 0, scroll_y));
    }
    return true;
}

TEST(both_scrolls_together_and_a_far_table) {
    Scene scene(Mirroring::vertical, 77);

    CHECK(scene.render(0x13, 250, 235));
    return true;
}

/* Rendering off: the frame is the backdrop, and v is left alone. */
TEST(with_rendering_off_the_frame_is_the_backdrop_and_v_stays) {
    Scene scene(Mirroring::vertical, 5);
    Ppu& ppu = *scene.ppu;

    set_address(ppu, 0x1234);
    for (unsigned i = 0; i < Ppu::dots_per_line * Ppu::lines_per_frame; ++i) {
        ppu.tick();
    }
    CHECK(ppu.v() == 0x1234);
    for (const std::uint8_t pixel : ppu.frame()) {
        CHECK(pixel == scene.palette[0]);
    }
    return true;
}

/* Sprites alone make the registers step, as they do with the background, but nothing is drawn of
 * the background. */
TEST(with_only_sprites_on_v_steps_and_the_background_is_not_drawn) {
    Scene scene(Mirroring::vertical, 6);
    Ppu& ppu = *scene.ppu;

    set_address(ppu, 0);
    ppu.write_register(1, 0x10);
    while (ppu.scanline() != 0 || ppu.dot() != 9) {
        ppu.tick();
    }
    CHECK((ppu.v() & 0x1F) == 1);
    for (unsigned i = 0; i < Ppu::dots_per_line * 20; ++i) {
        ppu.tick();
    }
    for (unsigned x = 0; x < Ppu::frame_width; ++x) {
        CHECK(ppu.frame()[x] == scene.palette[0]);
    }
    return true;
}

/* Ticks (with rendering on) until the PPU is at the given line and dot. */
void run_to(Ppu& ppu, unsigned scanline, unsigned dot) {
    for (unsigned i = 0; i < 2 * Ppu::dots_per_line * Ppu::lines_per_frame; ++i) {
        if (ppu.scanline() == scanline && ppu.dot() == dot) {
            return;
        }
        ppu.tick();
    }
}

/* Sets t as $2000, $2005 and $2005 would, and turns the background on with v equal to t. */
void start_with(Ppu& ppu, std::uint8_t ctrl, std::uint8_t scroll_x, std::uint8_t scroll_y) {
    ppu.write_register(0, ctrl);
    ppu.write_register(5, scroll_x);
    ppu.write_register(5, scroll_y);
    ppu.write_register(1, 0x08);
    run_to(ppu, Ppu::pre_render_line, 305);  // v is t from dot 280 on
}

/* The documented steps of v on a visible line, from v = t = 0: coarse X after each tile (dots 8,
 * 16, ...), Y at dot 256, the horizontal bits back from t at 257, and two tiles on at 328 and 336.
 * The line starts at tile 2, the two before it having been fetched on the line before. */
TEST(v_steps_at_the_dots_the_wiki_gives) {
    Ppu ppu;

    start_with(ppu, 0x00, 0, 0);
    CHECK(ppu.v() == 0);
    run_to(ppu, 0, 7);
    CHECK(ppu.v() == 2);
    run_to(ppu, 0, 8);
    CHECK(ppu.v() == 3);
    run_to(ppu, 0, 16);
    CHECK(ppu.v() == 4);
    run_to(ppu, 0, 255);
    CHECK(ppu.v() == 0x0401);  // 33 steps since the line began, so past the table's end
    run_to(ppu, 0, 256);
    CHECK(ppu.v() == 0x1402);  // the 32nd tile of the line; fine Y is 1
    run_to(ppu, 0, 257);
    CHECK(ppu.v() == 0x1000);  // the horizontal bits are t's again
    run_to(ppu, 0, 328);
    CHECK(ppu.v() == 0x1001);
    run_to(ppu, 0, 336);
    CHECK(ppu.v() == 0x1002);
    run_to(ppu, 1, 8);
    CHECK(ppu.v() == 0x1003);
    return true;
}

/* Y: fine Y 0-7, then coarse Y; row 29 wraps to 0 and switches the table, row 31 wraps without. */
TEST(y_wraps_at_row_29_with_a_table_switch_and_at_31_without) {
    Ppu ppu;

    /* Y scroll 239: fine Y 7 of row 29, so v = t has 0x73A0 in its vertical bits. */
    ppu.write_register(5, 0);
    ppu.write_register(5, 239);
    ppu.write_register(1, 0x08);
    run_to(ppu, Ppu::pre_render_line, 305);
    CHECK((ppu.v() & 0x7BE0) == 0x73A0);
    run_to(ppu, 0, 255);
    CHECK((ppu.v() & 0x7BE0) == 0x73A0);
    run_to(ppu, 0, 256);
    CHECK((ppu.v() & 0x7BE0) == 0x0800);  // fine Y and row 0, the table below
    run_to(ppu, 0, 257);
    CHECK(ppu.v() == 0x0800);  // vertical bits are not t's until the pre-render line

    Ppu other;

    /* Y scroll 255: fine Y 7 of row 31, 0x73E0. X scroll 240, coarse X 30, makes the line's tiles
     * wrap past the table's end twice, so bit 10 is back to 0 at dot 256 and a carry out of the
     * row into it would show. */
    other.write_register(5, 240);
    other.write_register(5, 255);
    other.write_register(1, 0x08);
    run_to(other, Ppu::pre_render_line, 305);
    run_to(other, 0, 256);
    CHECK(other.v() == 0x0000);  // row 0, the same table, nothing carried into the other bits
    return true;
}

/* The pre-render line copies t's vertical bits into v from dot 280 to 304, and not before. */
TEST(the_pre_render_line_copies_the_vertical_bits_from_dot_280) {
    Ppu ppu;

    ppu.write_register(1, 0x08);
    ppu.write_register(5, 0);
    ppu.write_register(5, 0x5A);  // y scroll: fine 2, coarse 11
    run_to(ppu, Ppu::pre_render_line, 279);
    CHECK((ppu.v() & 0x7BE0) != (ppu.t() & 0x7BE0));
    run_to(ppu, Ppu::pre_render_line, 280);
    CHECK((ppu.v() & 0x7BE0) == (ppu.t() & 0x7BE0));
    return true;
}

/* The leftmost 8 pixels are the backdrop unless $2001 bit 1 shows them. */
TEST(the_leftmost_8_pixels_are_hidden_unless_mask_bit_1_shows_them) {
    for (const std::uint8_t scroll_x : Bytes{0, 5}) {
        Scene hidden(Mirroring::vertical, 60U + scroll_x);
        Scene shown(Mirroring::vertical, 60U + scroll_x);

        CHECK(hidden.render(0x00, scroll_x, 3, 0x08));
        CHECK(shown.render(0x00, scroll_x, 3, 0x0A));
    }
    return true;
}

/* A frame of one color: the first pixel and the last are the same, and so is everything between. */
bool all_pixels_are(const Ppu& ppu, std::uint8_t color) {
    for (const std::uint8_t pixel : ppu.frame()) {
        if (pixel != color) {
            return false;
        }
    }
    return true;
}

void run_a_frame(Ppu& ppu) {
    for (unsigned i = 0; i < Ppu::dots_per_line * Ppu::lines_per_frame; ++i) {
        ppu.tick();
    }
}

/* With the picture off, the PPU draws the palette entry v points at, with the sprite backdrops
 * mirrored to the background's, and the backdrop where v is not in the palette. */
TEST(with_rendering_off_v_in_the_palette_draws_that_entry) {
    Scene scene(Mirroring::vertical, 70);
    Ppu& ppu = *scene.ppu;
    /* Entries 0, 4, 8 and 12 are the backdrops of each palette, the sprites' mirrored; the last
     * is a sprite palette's own. */
    const std::uint8_t entries[32] = {
        0x11, 1, 2, 3, 0x22, 5, 6, 7, 0x33, 9, 10, 11, 0x44, 13, 14, 15,
        0x11, 1, 2, 3, 0x22, 5, 6, 7, 0x33, 9, 10, 11, 0x44, 13, 14, 0x2A};

    scene.store(0x3F00, entries, sizeof entries);
    set_address(ppu, 0x3F1F);
    run_a_frame(ppu);
    CHECK(ppu.v() == 0x3F1F && all_pixels_are(ppu, 0x2A));  // not mirrored: a sprite palette's own
    set_address(ppu, 0x3F08);
    run_a_frame(ppu);
    CHECK(all_pixels_are(ppu, 0x33));
    set_address(ppu, 0x3F14);  // a sprite backdrop is the background's entry 4
    run_a_frame(ppu);
    CHECK(all_pixels_are(ppu, 0x22));
    set_address(ppu, 0x2345);  // not the palette: the backdrop
    run_a_frame(ppu);
    CHECK(all_pixels_are(ppu, 0x11));
    return true;
}

/* With the picture on, even without the background, it is the backdrop that shows. */
TEST(with_rendering_on_v_in_the_palette_is_not_drawn) {
    Scene scene(Mirroring::vertical, 71);
    Ppu& ppu = *scene.ppu;
    const std::uint8_t entries[8] = {0x11, 1, 2, 3, 4, 0x2A, 6, 7};

    scene.store(0x3F00, entries, sizeof entries);
    set_address(ppu, 0x3F05);
    ppu.write_register(1, 0x10);  // sprites only
    ppu.tick();
    CHECK(ppu.v() == 0x3F05);
    CHECK(ppu.frame()[0] == 0x11);
    return true;
}

/*
 * A $2007 access while the picture is drawn steps v by a tile and a row at once, whatever
 * $2000 bit 2 says; in vblank, or with the picture off, it is 1 or 32 as usual. From v = t = 0,
 * dot 100 of line 0 is 12 tiles on from the two prefetched: coarse X 14, fine Y 0.
 */
TEST(a_data_access_while_rendering_steps_x_and_y_together) {
    Ppu ppu;

    start_with(ppu, 0x04, 0, 0);  // $2000 bit 2: the usual step is 32
    run_to(ppu, 0, 100);
    CHECK(ppu.v() == 0x000E);
    (void)ppu.read_register(7);
    CHECK(ppu.v() == 0x100F);  // coarse X 15, fine Y 1
    ppu.write_register(7, 0x00);
    CHECK(ppu.v() == 0x2010);  // a write steps it the same way

    /* The pre-render line is drawn too; vblank is not. */
    run_to(ppu, Ppu::pre_render_line, 100);
    const std::uint16_t before = ppu.v();

    (void)ppu.read_register(7);
    CHECK(ppu.v() != before + 32 && ppu.v() != before + 1);  // as drawing steps it, not as usual
    run_to(ppu, 245, 100);
    const std::uint16_t in_vblank = ppu.v();

    (void)ppu.read_register(7);
    CHECK(ppu.v() == in_vblank + 32);
    return true;
}

TEST(a_data_access_with_the_picture_off_steps_as_usual) {
    Ppu ppu;

    set_address(ppu, 0x0000);
    run_to(ppu, 100, 100);
    (void)ppu.read_register(7);
    CHECK(ppu.v() == 1);
    ppu.write_register(0, 0x04);
    (void)ppu.read_register(7);
    CHECK(ppu.v() == 33);
    return true;
}

/*
 * The wiki's example of changing both scrolls in mid-frame, as a register sequence: $2006 $04,
 * $2005 $3E, $2005 $7D, $2006 $EF, which ends with v = t = $64EF: fine Y 6, table 1, coarse Y 7,
 * coarse X 15 and fine X 5, that is (x, y) = (381, 62) in the four tables. A later $2000 write
 * changes t's table bits and leaves v alone.
 */
TEST(the_documented_split_sequence_sets_t_and_v) {
    Ppu ppu;

    ppu.write_register(6, 0x04);
    CHECK(ppu.t() == 0x0400 && ppu.write_toggle());
    ppu.write_register(5, 0x3E);
    CHECK(ppu.t() == 0x64E0 && !ppu.write_toggle());  // the second-write form: fine Y and coarse Y
    ppu.write_register(5, 0x7D);
    CHECK(ppu.t() == 0x64EF && ppu.fine_x() == 5 && ppu.write_toggle());
    CHECK(ppu.v() == 0);  // $2005 never touches v
    ppu.write_register(6, 0xEF);
    CHECK(ppu.t() == 0x64EF && ppu.v() == 0x64EF && !ppu.write_toggle());
    ppu.write_register(0, 0x02);
    CHECK(ppu.t() == 0x68EF && ppu.v() == 0x64EF);
    return true;
}

/* The same sequence run in hblank of line 100 (after dot 257 has copied t's X bits): the picture
 * goes on from the new place on line 101, as a reference of two lookups says. */
TEST(the_documented_split_moves_the_picture_below_the_line) {
    Scene scene(Mirroring::vertical, 91);
    Ppu& ppu = *scene.ppu;

    ppu.write_register(0, 0x00);
    ppu.write_register(5, 0);
    ppu.write_register(5, 0);
    ppu.write_register(1, 0x0A);
    bool seen_pre_render = false;

    while (!seen_pre_render || ppu.scanline() != 100 || ppu.dot() != 260) {
        ppu.tick();
        seen_pre_render = seen_pre_render || ppu.scanline() == Ppu::pre_render_line;
    }
    ppu.write_register(6, 0x04);
    ppu.write_register(5, 0x3E);
    ppu.write_register(5, 0x7D);
    ppu.write_register(6, 0xEF);
    while (ppu.scanline() != 240) {
        ppu.tick();
    }
    for (unsigned y = 0; y < Ppu::frame_height; ++y) {
        for (unsigned x = 0; x < Ppu::frame_width; ++x) {
            const std::uint8_t want = y <= 100
                                          ? scene.world(x, y, false)
                                          : scene.world((381 + x) % 512, 62 + (y - 101), false);

            CHECK(ppu.frame()[y * Ppu::frame_width + x] == want);
        }
    }
    return true;
}

/* Turning the picture off in mid-frame stops v and shows the backdrop from then on. */
TEST(turning_rendering_off_mid_frame_freezes_v_and_shows_the_backdrop) {
    Scene scene(Mirroring::vertical, 92);
    Ppu& ppu = *scene.ppu;

    ppu.write_register(0, 0x00);
    ppu.write_register(5, 0);
    ppu.write_register(5, 0);
    ppu.write_register(1, 0x0A);
    bool seen_pre_render = false;

    while (!seen_pre_render || ppu.scanline() != 50 || ppu.dot() != 100) {
        ppu.tick();
        seen_pre_render = seen_pre_render || ppu.scanline() == Ppu::pre_render_line;
    }
    ppu.write_register(1, 0x00);
    const std::uint16_t frozen = ppu.v();

    while (ppu.scanline() != 240) {
        ppu.tick();
    }
    CHECK(ppu.v() == frozen);
    CHECK(ppu.frame()[51 * Ppu::frame_width + 200] == scene.palette[0]);
    CHECK(ppu.frame()[239 * Ppu::frame_width] == scene.palette[0]);
    CHECK(ppu.frame()[49 * Ppu::frame_width + 200] == scene.world(200, 49, false));
    return true;
}

}  // namespace

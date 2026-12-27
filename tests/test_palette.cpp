/* The colors: the RGB table made from the signal, and how the PPU puts greyscale and emphasis into
 * the frame. */
#include <palette.h>
#include <ppu.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "test_common.h"
#include "test_ppu.h"

namespace {

using qnes::rgb;

unsigned red(std::uint32_t c) { return (c >> 16) & 255; }
unsigned green(std::uint32_t c) { return (c >> 8) & 255; }
unsigned blue(std::uint32_t c) { return c & 255; }

TEST(the_greys_have_equal_channels_and_rise_with_the_column) {
    unsigned last = 0;

    for (unsigned entry : {0x00U, 0x10U, 0x20U, 0x30U}) {
        const std::uint32_t c = rgb(entry);

        CHECK(red(c) == green(c) && green(c) == blue(c));
        CHECK(red(c) >= last);
        last = red(c);
    }
    CHECK(rgb(0x20) == 0xFFFFFF && rgb(0x30) == 0xFFFFFF);  // the wiki: exactly the same
    return true;
}

TEST(black_is_black_in_every_column_e_and_f_and_below_black_clips) {
    for (unsigned luma = 0; luma < 4; ++luma) {
        CHECK(rgb(luma * 16 + 0x0E) == 0 && rgb(luma * 16 + 0x0F) == 0);
    }
    CHECK(rgb(0x0D) == 0);  // the blacker than black signal is below the black level
    CHECK(rgb(0x1D) == 0);
    return true;
}

/* The hues go round the circle: the ones the NES shows as blue, red, green are those. */
TEST(the_hues_are_where_the_nes_has_them) {
    const std::uint32_t blue_ish = rgb(0x12);
    const std::uint32_t red_ish = rgb(0x16);
    const std::uint32_t green_ish = rgb(0x1A);
    const std::uint32_t cyan_ish = rgb(0x1C);
    const std::uint32_t yellow_ish = rgb(0x28);

    CHECK(blue(blue_ish) > red(blue_ish) && blue(blue_ish) > green(blue_ish));
    CHECK(red(red_ish) > green(red_ish) && red(red_ish) > blue(red_ish));
    CHECK(green(green_ish) > red(green_ish) && green(green_ish) > blue(green_ish));
    CHECK(blue(cyan_ish) > red(cyan_ish) && green(cyan_ish) > red(cyan_ish));
    CHECK(red(yellow_ish) > blue(yellow_ish) && green(yellow_ish) > blue(yellow_ish));
    return true;
}

/* This profile's own values (what the formula in palette.cpp gives), kept so a change to a constant
 * is seen; they are not a reference. */
TEST(the_table_keeps_this_profiles_values) {
    CHECK(rgb(0x00) == 0x626262 && rgb(0x10) == 0xABABAB && rgb(0x2D) == 0x4E4E4E);
    CHECK(rgb(0x01) == 0x001FB2 && rgb(0x11) == 0x1750FF && rgb(0x16) == 0xC23400);
    CHECK(rgb(0x1A) == 0x00A200 && rgb(0x1C) == 0x0077C5 && rgb(0x2A) == 0x36F632);
    CHECK(rgb(0x1D5) == 0x960032 && rgb(0x043) == 0x500087);
    return true;
}

TEST(the_index_wraps_at_512) {
    for (unsigned entry = 0; entry < 512; ++entry) {
        CHECK(rgb(entry + 512) == rgb(entry));
    }
    return true;
}

/* Emphasis darkens the other two colors: with one bit set only the channels of the others can
 * only fall, and with all three every channel does. */
TEST(emphasis_darkens_the_others_and_leaves_columns_e_and_f_alone) {
    for (unsigned entry = 0; entry < 0x0E; ++entry) {
        const std::uint32_t plain = rgb(0x20 + entry);
        const std::uint32_t r = rgb(0x040 | (0x20 + entry));
        const std::uint32_t g = rgb(0x080 | (0x20 + entry));
        const std::uint32_t b = rgb(0x100 | (0x20 + entry));
        const std::uint32_t all = rgb(0x1C0 | (0x20 + entry));

        CHECK(green(r) <= green(plain) && blue(r) <= blue(plain));
        CHECK(red(g) <= red(plain) && blue(g) <= blue(plain));
        CHECK(red(b) <= red(plain) && green(b) <= green(plain));
        CHECK(red(all) <= red(plain) && green(all) <= green(plain) && blue(all) <= blue(plain));
    }
    for (unsigned bits = 1; bits < 8; ++bits) {
        CHECK(rgb((bits << 6) | 0x2E) == rgb(0x2E) && rgb((bits << 6) | 0x3F) == rgb(0x3F));
    }
    /* The grey of column $D is tinted, as the wiki says; all three dim it without blacking it. */
    CHECK(red(rgb(0x1C0 | 0x30)) < red(rgb(0x30)) && red(rgb(0x1C0 | 0x30)) > 0);
    return true;
}

TEST(each_emphasis_bit_raises_its_own_color_over_the_others) {
    const std::uint32_t grey = rgb(0x20);
    const std::uint32_t r = rgb(0x040 | 0x20);  // $2001 bit 5
    const std::uint32_t g = rgb(0x080 | 0x20);  // bit 6
    const std::uint32_t b = rgb(0x100 | 0x20);  // bit 7

    CHECK(red(r) > green(r) && red(r) > blue(r) && red(r) <= red(grey));
    CHECK(green(g) > red(g) && green(g) > blue(g));
    CHECK(blue(b) > red(b) && blue(b) > green(b));
    return true;
}

/* How the PPU records them: a frame of the backdrop with each mask. */
std::uint16_t backdrop_pixel(std::uint8_t mask, std::uint8_t color) {
    auto nrom = board({});
    qnes::Ppu ppu(*nrom);
    ppu.end_write_ignore();

    set_address(ppu, 0x3F00);
    ppu.write_register(7, color);
    set_address(ppu, 0x0000);
    ppu.write_register(1, mask);
    run(ppu, qnes::Ppu::dots_per_line * 3);
    return ppu.frame()[qnes::Ppu::frame_width + 5];
}

TEST(greyscale_keeps_the_column_of_the_color_and_leaves_the_palette) {
    CHECK(backdrop_pixel(0x00, 0x2A) == 0x2A);
    CHECK(backdrop_pixel(0x01, 0x2A) == 0x20);
    CHECK(backdrop_pixel(0x01, 0x16) == 0x10);
    CHECK(backdrop_pixel(0x01, 0x0F) == 0x00);  // black becomes the dark grey, as the wiki warns
    return true;
}

TEST(emphasis_bits_go_with_the_pixel_above_the_color) {
    CHECK(backdrop_pixel(0x20, 0x11) == (0x11 | 1 << 6));
    CHECK(backdrop_pixel(0x40, 0x11) == (0x11 | 2 << 6));
    CHECK(backdrop_pixel(0x80, 0x11) == (0x11 | 4 << 6));
    CHECK(backdrop_pixel(0xE1, 0x2A) == (0x20 | 7 << 6));  // with greyscale, tinted
    return true;
}

/* PAL: the mask's bit 5 emphasizes green and bit 6 red; blue stays on bit 7. The entry is the same
 * as NTSC's for the same color, so `rgb` needs no region. */
std::uint16_t pal_backdrop_pixel(std::uint8_t mask, std::uint8_t color) {
    auto nrom = board({});
    qnes::Ppu ppu(*nrom, qnes::Region::pal);
    ppu.end_write_ignore();
    ppu.end_write_ignore();

    set_address(ppu, 0x3F00);
    ppu.write_register(7, color);
    set_address(ppu, 0x0000);
    ppu.write_register(1, mask);
    run(ppu, qnes::Ppu::dots_per_line * 3);
    return ppu.frame()[qnes::Ppu::frame_width + 5];
}

TEST(pal_exchanges_the_red_and_green_emphasis_bits) {
    CHECK(pal_backdrop_pixel(0x20, 0x11) == (0x11 | 2 << 6));  // bit 5: green, entry bit 7
    CHECK(pal_backdrop_pixel(0x40, 0x11) == (0x11 | 1 << 6));  // bit 6: red, entry bit 6
    CHECK(pal_backdrop_pixel(0x80, 0x11) == (0x11 | 4 << 6));  // bit 7: blue, as on NTSC
    CHECK(pal_backdrop_pixel(0x60, 0x11) == (0x11 | 3 << 6));  // both stay both
    CHECK(pal_backdrop_pixel(0xE1, 0x2A) == (0x20 | 7 << 6));  // all three, with greyscale
    CHECK(pal_backdrop_pixel(0x00, 0x11) == 0x11);
    /* A PAL console's red emphasis (mask bit 6) is the same entry, so the same RGB, as NTSC's bit 5. */
    CHECK(rgb(pal_backdrop_pixel(0x40, 0x2A)) == rgb(backdrop_pixel(0x20, 0x2A)));
    return true;
}

/* PAL's border (wiki "PAL video", "PPU rendering"): always black, the top line and the left and right
 * 2 pixels of every line, with rendering on or off, and neither emphasis nor greyscale touches it. */
std::uint16_t pal_pixel_at(std::uint8_t mask, unsigned x, unsigned y) {
    auto nrom = board({});
    qnes::Ppu ppu(*nrom, qnes::Region::pal);
    ppu.end_write_ignore();
    ppu.end_write_ignore();

    set_address(ppu, 0x3F00);
    ppu.write_register(7, 0x2A);
    set_address(ppu, 0x0000);
    ppu.write_register(1, mask);
    run(ppu, qnes::Ppu::dots_per_line * (y + 2));
    return ppu.frame()[y * qnes::Ppu::frame_width + x];
}

TEST(pal_border_is_black_on_the_top_line_and_two_pixels_each_side) {
    for (const int mask : {0x00, 0x08, 0xE9}) {
        const auto m = static_cast<std::uint8_t>(mask);

        CHECK(pal_pixel_at(m, 100, 0) == 0x0F);  // the whole top line
        CHECK(pal_pixel_at(m, 0, 5) == 0x0F);
        CHECK(pal_pixel_at(m, 1, 5) == 0x0F);
        CHECK(pal_pixel_at(m, 254, 5) == 0x0F);
        CHECK(pal_pixel_at(m, 255, 5) == 0x0F);
    }
    CHECK(rgb(0x0F) == 0x000000);
    /* Inside, the backdrop, with the mask's own emphasis and greyscale. */
    CHECK(pal_pixel_at(0x00, 2, 5) == 0x2A);
    CHECK(pal_pixel_at(0x00, 253, 5) == 0x2A);
    CHECK(pal_pixel_at(0x00, 100, 1) == 0x2A);
    CHECK(pal_pixel_at(0x21, 100, 5) == (0x20 | 2 << 6));
    return true;
}

TEST(ntsc_has_no_border) {
    CHECK(backdrop_pixel(0x00, 0x2A) == 0x2A);  // x = 5, line 1
    auto nrom = board({});
    qnes::Ppu ppu(*nrom);
    ppu.end_write_ignore();
    ppu.end_write_ignore();

    set_address(ppu, 0x3F00);
    ppu.write_register(7, 0x2A);
    set_address(ppu, 0x0000);
    run(ppu, qnes::Ppu::dots_per_line * 3);
    CHECK(ppu.frame()[0] == 0x2A);
    CHECK(ppu.frame()[255] == 0x2A);
    CHECK(ppu.frame()[qnes::Ppu::frame_width + 255] == 0x2A);
    return true;
}

TEST(copy_rgb_fills_the_callers_buffer_from_the_frame) {
    auto nrom = board({});
    qnes::Ppu ppu(*nrom);
    ppu.end_write_ignore();
    ppu.end_write_ignore();

    set_address(ppu, 0x3F00);
    ppu.write_register(7, 0x11);
    set_address(ppu, 0x0000);
    ppu.write_register(1, 0x80);
    run(ppu, qnes::Ppu::dots_per_line * qnes::Ppu::lines_per_frame);
    std::vector<std::uint32_t> out(qnes::Ppu::frame_width * qnes::Ppu::frame_height, 1);

    ppu.copy_rgb(out.data());
    for (const std::uint32_t pixel : out) {
        CHECK(pixel == rgb(0x11 | 4 << 6));
    }
    return true;
}

}  // namespace

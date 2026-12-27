/* The PPU's sprites: evaluation, the pictures they make, sprite 0's hit and the overflow flag. */
#include <ppu.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>

#include "test_common.h"
#include "test_ppu.h"

namespace {

using qnes::Ppu;

/* A PPU on a board with CHR RAM, with helpers to load what a scene needs through the ports. */
struct Rig {
    std::unique_ptr<qnes::Nrom> nrom = board({});
    Ppu ppu{*nrom};
    std::array<std::uint8_t, 256> oam{};
    std::array<std::uint8_t, 8192> pattern{};
    std::array<std::uint8_t, 32> palette{};

    Rig() {
        oam.fill(0xFF);  // every sprite off the bottom of the screen
        ppu.end_write_ignore();
    }

    void sprite(unsigned index, std::uint8_t y, std::uint8_t tile, std::uint8_t attribute,
                std::uint8_t x) {
        oam[index * 4] = y;
        oam[index * 4 + 1] = tile;
        oam[index * 4 + 2] = attribute;
        oam[index * 4 + 3] = x;
    }

    /* A tile of the pattern tables: the same 8 rows' bytes in each plane, as given. */
    void tile(unsigned table, unsigned index, std::uint8_t low, std::uint8_t high) {
        for (unsigned row = 0; row < 8; ++row) {
            pattern[table * 0x1000 + index * 16 + row] = low;
            pattern[table * 0x1000 + index * 16 + 8 + row] = high;
        }
    }

    /* Writes everything to the PPU and leaves v and t at 0, with rendering off. */
    void load() {
        ppu.write_register(3, 0);
        for (const std::uint8_t byte : oam) {
            ppu.write_register(4, byte);
        }
        set_address(ppu, 0x0000);
        for (const std::uint8_t byte : pattern) {
            ppu.write_register(7, byte);
        }
        /* $3F10, $3F14, $3F18 and $3F1C are the same bytes as $3F00, $3F04, ...: the sprite
         * entries given there win, as they are written last. */
        for (unsigned i = 0; i < 16; i += 4) {
            palette[i] = palette[0x10 + i];
        }
        set_address(ppu, 0x3F00);
        for (const std::uint8_t byte : palette) {
            ppu.write_register(7, byte);
        }
        set_address(ppu, 0x0000);
        ppu.write_register(3, 0);
    }

    /* Fills the first nametable with one tile. */
    void fill_nametable(std::uint8_t tile_index) {
        set_address(ppu, 0x2000);
        for (unsigned i = 0; i < 960; ++i) {
            ppu.write_register(7, tile_index);
        }
        set_address(ppu, 0x0000);
    }

    /* Runs the frame after the pre-render line to its last visible line. */
    void run_frame() {
        bool seen_pre_render = false;

        for (unsigned i = 0; i < 3 * Ppu::dots_per_line * Ppu::lines_per_frame; ++i) {
            ppu.tick();
            seen_pre_render = seen_pre_render || ppu.scanline() == Ppu::pre_render_line;
            if (seen_pre_render && ppu.scanline() == 240) {
                return;
            }
        }
    }
};

/* Ticks to the given position, whatever frame it comes in. */
void go_to(Ppu& ppu, unsigned scanline, unsigned dot) {
    for (unsigned i = 0; i < 2 * Ppu::dots_per_line * Ppu::lines_per_frame; ++i) {
        if (ppu.scanline() == scanline && ppu.dot() == dot) {
            return;
        }
        ppu.tick();
    }
}

/*
 * The picture of 64 noise sprites, which put well over 8 on many lines, with the background off,
 * against a reference that lists each line's sprites in OAM order, keeps the first 8 and takes the
 * first with an opaque pixel at each x: the definition of what the OAM and the pattern tables say,
 * with no evaluation, fetch or counter in it. The sprites' Y bytes run from 20 to 83.
 */
bool noise_frame_matches(std::uint8_t ctrl, std::uint8_t mask, std::uint32_t seed) {
    Rig rig;
    Noise noise(seed);

    for (auto& byte : rig.pattern) {
        byte = noise.next();
    }
    for (unsigned i = 0; i < 64; ++i) {
        rig.sprite(i, static_cast<std::uint8_t>(20 + noise.next() % 64), noise.next(), noise.next(),
                   noise.next());
    }
    for (auto& entry : rig.palette) {
        entry = noise.next() & 0x3F;
    }
    rig.load();
    rig.ppu.write_register(0, ctrl);
    rig.ppu.write_register(1, mask);
    rig.run_frame();
    const unsigned height = (ctrl & 0x20) != 0 ? 16 : 8;

    for (unsigned y = 0; y < Ppu::frame_height; ++y) {
        unsigned found[8];
        unsigned count = 0;

        for (unsigned i = 0; i < 64 && count < 8; ++i) {
            const unsigned row = y - 1 - rig.oam[i * 4];  // wraps if the sprite is below

            if (y >= 1 && row < height) {
                found[count++] = i;
            }
        }
        for (unsigned x = 0; x < Ppu::frame_width; ++x) {
            std::uint8_t want = rig.palette[0];

            for (unsigned k = 0; k < count; ++k) {
                const unsigned i = found[k];
                const std::uint8_t tile = rig.oam[i * 4 + 1];
                const std::uint8_t attribute = rig.oam[i * 4 + 2];
                const unsigned across = x - rig.oam[i * 4 + 3];
                unsigned row = y - 1 - rig.oam[i * 4];

                if (across >= 8) {
                    continue;
                }
                if ((attribute & 0x80) != 0) {
                    row = height - 1 - row;
                }
                const unsigned column = (attribute & 0x40) != 0 ? 7 - across : across;
                unsigned base = 0;

                if (height == 16) {
                    const unsigned half = (tile & 0xFEU) + (row >= 8 ? 1 : 0);

                    base = (tile & 1U) * 0x1000 + half * 16 + row % 8;
                } else {
                    base = ((ctrl & 0x08) != 0 ? 0x1000U : 0U) + tile * 16 + row;
                }
                const unsigned bit = 7 - column;
                const unsigned pixel = ((rig.pattern[base] >> bit) & 1U) |
                                       (((rig.pattern[base + 8] >> bit) & 1U) << 1);

                if (pixel != 0) {
                    want = rig.palette[0x10 + (attribute & 3U) * 4 + pixel];
                    break;
                }
            }
            if (x < 8 && (mask & 0x04) == 0) {
                want = rig.palette[0];
            }
            if (rig.ppu.frame()[y * Ppu::frame_width + x] != want) {
                std::fprintf(stderr, "pixel (%u,%u): got %02X, want %02X\n", x, y,
                             rig.ppu.frame()[y * Ppu::frame_width + x], want);
                return false;
            }
        }
    }
    return true;
}

TEST(a_frame_of_8x8_sprites_matches_the_reference) {
    CHECK(noise_frame_matches(0x00, 0x14, 1));
    CHECK(noise_frame_matches(0x08, 0x14, 2));  // the other pattern table
    return true;
}

TEST(a_frame_of_8x16_sprites_matches_the_reference) {
    CHECK(noise_frame_matches(0x20, 0x14, 3));
    CHECK(noise_frame_matches(0x28, 0x14, 4));  // bit 3 does nothing here
    return true;
}

TEST(the_left_edge_hides_sprites_unless_mask_bit_2_shows_them) {
    CHECK(noise_frame_matches(0x00, 0x10, 5));
    CHECK(noise_frame_matches(0x20, 0x10, 6));
    return true;
}

/* The OAM is 64 sprites of Y, tile, attribute and X. A sprite is on line Y+1 to Y+8 (or 16), so the
 * evaluation of line N, which readies line N+1, takes those with Y from N-7 (N-15) to N. */
TEST(the_evaluation_copies_the_sprites_in_range_in_order) {
    Rig rig;

    rig.sprite(5, 50, 0x11, 0x01, 0x21);
    rig.sprite(10, 43, 0x12, 0x02, 0x22);  // the first line is 44, N - 7
    rig.sprite(11, 42, 0x13, 0x03, 0x23);  // one too high
    rig.sprite(20, 51, 0x14, 0x04, 0x24);  // one too low
    rig.sprite(30, 47, 0x15, 0x05, 0x25);
    rig.load();
    rig.ppu.write_register(1, 0x18);
    go_to(rig.ppu, 50, 256);
    const std::array<std::uint8_t, 32>& found = rig.ppu.secondary_oam();
    const std::array<std::uint8_t, 12> want = {50, 0x11, 0x01, 0x21, 43, 0x12,
                                               0x02, 0x22, 47, 0x15, 0x05, 0x25};

    for (unsigned i = 0; i < 12; ++i) {
        CHECK(found[i] == want[i]);
    }
    for (unsigned i = 12; i < 32; ++i) {
        CHECK(found[i] == 0xFF);
    }
    go_to(rig.ppu, 100, 0);
    CHECK(!rig.ppu.sprite_overflow());
    return true;
}

TEST(the_evaluation_of_8x16_sprites_takes_16_lines) {
    Rig rig;

    rig.sprite(0, 35, 0x01, 0x00, 0x10);  // lines 36 to 51: found at N = 35 to 50
    rig.sprite(1, 34, 0x01, 0x00, 0x10);  // found to N = 49
    rig.load();
    rig.ppu.write_register(0, 0x20);
    rig.ppu.write_register(1, 0x18);
    go_to(rig.ppu, 50, 256);
    CHECK(rig.ppu.secondary_oam()[0] == 35 && rig.ppu.secondary_oam()[4] == 0xFF);
    return true;
}

TEST(only_eight_sprites_are_kept_and_a_ninth_sets_the_overflow_flag) {
    Rig rig;

    for (unsigned i = 0; i < 9; ++i) {
        rig.sprite(i, 50, static_cast<std::uint8_t>(i), 0x00, static_cast<std::uint8_t>(i * 8));
    }
    rig.load();
    rig.ppu.write_register(1, 0x18);
    go_to(rig.ppu, 49, 256);
    CHECK(!rig.ppu.sprite_overflow());
    go_to(rig.ppu, 50, 256);
    CHECK(rig.ppu.sprite_overflow());
    for (unsigned i = 0; i < 8; ++i) {
        CHECK(rig.ppu.secondary_oam()[i * 4 + 1] == i);  // the ninth was not copied
    }
    CHECK((rig.ppu.read_register(2) & 0x20) != 0);
    CHECK((rig.ppu.read_register(2) & 0x20) != 0);  // a read does not clear it
    go_to(rig.ppu, Ppu::pre_render_line, 0);
    CHECK(rig.ppu.sprite_overflow());
    go_to(rig.ppu, Ppu::pre_render_line, 1);
    CHECK(!rig.ppu.sprite_overflow());
    return true;
}

/* After 8 sprites the search for a ninth steps n and m together (m without carry), so it reads the
 * sprites' tile, attribute and X bytes as Y positions, and misses a real ninth. Entry 8 is out of
 * range; the search then looks at entry 9's byte 1, entry 10's 2, entry 11's 3 and entry 12's Y. */
bool overflow_with_the_ninth_at(unsigned entry, unsigned byte) {
    Rig rig;

    for (unsigned i = 0; i < 8; ++i) {
        rig.sprite(i, 50, 0x00, 0x00, static_cast<std::uint8_t>(i * 8));
    }
    rig.oam[entry * 4 + byte] = 50;
    rig.load();
    rig.ppu.write_register(1, 0x18);
    go_to(rig.ppu, 100, 0);
    return rig.ppu.sprite_overflow();
}

TEST(the_overflow_search_walks_diagonally_and_misses_some_ninth_sprites) {
    CHECK(overflow_with_the_ninth_at(8, 0));    // found at once
    CHECK(!overflow_with_the_ninth_at(9, 0));   // missed: it looks at byte 1 of entry 9
    CHECK(overflow_with_the_ninth_at(9, 1));    // a tile byte in range counts, falsely
    CHECK(!overflow_with_the_ninth_at(10, 0));
    CHECK(overflow_with_the_ninth_at(10, 2));
    CHECK(!overflow_with_the_ninth_at(11, 0));
    CHECK(overflow_with_the_ninth_at(11, 3));
    CHECK(overflow_with_the_ninth_at(12, 0));   // the diagonal is back at a Y byte
    return true;
}

/* Rendering: a 1-pixel-wide column pattern and solid tiles, to look at pixels one by one. */
struct Scene : Rig {
    Scene() {
        palette[0x10] = 0x0F;  // the backdrop, the same byte as entry 0
        palette[0x01] = 0x01;  // background palette 0, color 1
        palette[0x13] = 0x30;  // sprite palette 0, color 3
        palette[0x17] = 0x31;  // sprite palette 1, color 3
        tile(0, 1, 0xAA, 0x00);  // background tile: color 1 on even columns
        tile(0, 2, 0xFF, 0xFF);  // solid sprite tile, color 3
        tile(0, 3, 0xF0, 0xF0);  // color 3 on its left half
        tile(0, 4, 0x01, 0x01);  // color 3 on its last column only
        tile(0, 5, 0xFF, 0x00);  // background tile: color 1 on every column
    }

    std::uint16_t pixel(unsigned x, unsigned y) const {
        return ppu.frame()[y * Ppu::frame_width + x];
    }
};

TEST(sprites_go_over_or_behind_the_background_and_the_first_wins) {
    Scene s;

    s.sprite(0, 49, 2, 0x00, 16);   // in front
    s.sprite(1, 49, 2, 0x20, 40);   // behind: shows only where the background is transparent
    s.sprite(2, 49, 2, 0x01, 64);   // palette 1, index 2
    s.sprite(3, 49, 2, 0x00, 68);   // overlaps it, from 68
    s.sprite(4, 49, 3, 0x00, 96);   // transparent on its right half...
    s.sprite(5, 49, 2, 0x01, 96);   // ...which shows this one
    s.load();
    s.fill_nametable(1);
    s.ppu.write_register(1, 0x1E);
    s.run_frame();
    CHECK(s.pixel(0, 50) == 0x01 && s.pixel(1, 50) == 0x0F);  // the background alone
    for (unsigned x = 16; x < 24; ++x) {
        CHECK(s.pixel(x, 50) == 0x30);
    }
    for (unsigned x = 40; x < 48; ++x) {
        CHECK(s.pixel(x, 50) == (x % 2 == 0 ? 0x01 : 0x30));
    }
    for (unsigned x = 64; x < 72; ++x) {
        CHECK(s.pixel(x, 50) == 0x31);  // the lower index wins where they overlap
    }
    for (unsigned x = 72; x < 76; ++x) {
        CHECK(s.pixel(x, 50) == 0x30);
    }
    for (unsigned x = 96; x < 100; ++x) {
        CHECK(s.pixel(x, 50) == 0x30);
    }
    for (unsigned x = 100; x < 104; ++x) {
        CHECK(s.pixel(x, 50) == 0x31);  // a transparent pixel lets the next sprite through
    }
    CHECK(s.pixel(16, 49) == (16 % 2 == 0 ? 0x01 : 0x0F));  // the line above: no sprite yet
    CHECK(s.pixel(16, 58) == 0x01);                         // and the line after its 8
    return true;
}

/* The pre-render line has no evaluation, so the first line draws no sprite, even for one found on
 * the last line. */
TEST(no_sprite_is_drawn_on_the_first_line) {
    Scene s;

    s.sprite(0, 235, 2, 0x00, 16);  // on lines 236 to 243: it is found on 239 as well
    s.sprite(1, 0xFF, 2, 0x00, 40);
    s.load();
    s.ppu.write_register(1, 0x14);
    s.run_frame();
    CHECK(s.pixel(16, 239) == 0x30);
    CHECK(s.pixel(16, 0) == 0x0F && s.pixel(40, 1) == 0x0F);
    return true;
}

TEST(the_background_hides_nothing_when_it_is_off) {
    Scene s;

    s.sprite(0, 49, 2, 0x20, 16);  // behind the background, which is off
    s.load();
    s.fill_nametable(1);
    s.ppu.write_register(1, 0x14);
    s.run_frame();
    CHECK(s.pixel(16, 50) == 0x30 && s.pixel(17, 50) == 0x30);
    return true;
}

/* The first line where sprite 0's hit shows, and the dot of it, with the board of Scene, the
 * background a field of tile 1 (or 0, which is blank) and sprite 0 as given. */
std::optional<Edge> first_hit(std::uint8_t background_tile, std::uint8_t mask, std::uint8_t tile,
                              std::uint8_t attribute, std::uint8_t x,
                              bool sprite_zero_first = true) {
    Scene s;

    if (sprite_zero_first) {
        s.sprite(0, 50, tile, attribute, x);
    } else {
        s.sprite(1, 50, tile, attribute, x);
    }
    s.load();
    s.fill_nametable(background_tile);
    s.ppu.write_register(1, mask);
    while (s.ppu.scanline() < 55) {
        s.ppu.tick();
        if (s.ppu.sprite_zero_hit()) {
            return Edge{s.ppu.dots(), s.ppu.scanline(), s.ppu.dot()};
        }
    }
    return std::nullopt;
}

/* The pixel at x = 100 is drawn on dot 101 of line 51 (the sprite's first line) and the flag is
 * up from the dot after, where the wiki has the image start (cycle 2 for the first pixel). */
TEST(sprite_zero_hit_is_raised_the_dot_after_the_pixel) {
    const auto hit = first_hit(1, 0x1E, 2, 0x00, 100);

    CHECK(hit.has_value() && hit->scanline == 51 && hit->dot == 102);
    const auto left = first_hit(1, 0x1E, 2, 0x00, 0);

    CHECK(left.has_value() && left->scanline == 51 && left->dot == 2);
    const auto right = first_hit(1, 0x1E, 2, 0x00, 250);

    CHECK(right.has_value() && right->scanline == 51 && right->dot == 252);
    return true;
}

TEST(sprite_zero_hit_needs_both_pixels_opaque_and_the_right_x) {
    CHECK(!first_hit(0, 0x1E, 2, 0x00, 100).has_value());   // a transparent background
    CHECK(!first_hit(1, 0x1E, 0, 0x00, 100).has_value());   // a transparent sprite
    CHECK(!first_hit(1, 0x1E, 4, 0x00, 248).has_value());   // only x = 255, which cannot hit
    CHECK(first_hit(1, 0x1E, 4, 0x00, 247).has_value());    // x = 254 can
    /* Tile 1 is transparent on its odd columns, x = 255 among them: with a solid background it is
     * the rule itself that keeps the hit away. */
    CHECK(!first_hit(5, 0x1E, 4, 0x00, 248).has_value());
    CHECK(first_hit(5, 0x1E, 4, 0x00, 247).has_value());
    return true;
}

TEST(sprite_zero_hit_ignores_priority_and_needs_the_mask) {
    CHECK(first_hit(1, 0x1E, 2, 0x20, 100).has_value());    // behind the background still hits
    CHECK(!first_hit(1, 0x0A, 2, 0x00, 100).has_value());   // no sprites
    CHECK(!first_hit(1, 0x14, 2, 0x00, 100).has_value());   // no background
    CHECK(!first_hit(1, 0x1C, 2, 0x00, 0).has_value());     // the left 8 of the background hidden
    CHECK(!first_hit(1, 0x1A, 2, 0x00, 0).has_value());     // the left 8 of the sprites hidden
    CHECK(!first_hit(1, 0x18, 2, 0x00, 0).has_value());
    return true;
}

/* Only sprite 0 hits: with it off the screen, sprite 1 on the same pixels does not. */
TEST(only_sprite_zero_makes_the_hit) {
    CHECK(!first_hit(1, 0x1E, 2, 0x00, 100, false).has_value());
    return true;
}

/* Sprite 1 is the one drawn where sprite 0 is transparent, so it is not sprite 0 that hit. */
TEST(a_transparent_sprite_zero_gives_no_hit_for_the_sprite_over_it) {
    Scene s;

    s.sprite(0, 50, 0, 0x00, 100);  // tile 0 is blank
    s.sprite(1, 50, 2, 0x00, 100);  // solid, on the same pixels
    s.load();
    s.fill_nametable(5);
    s.ppu.write_register(1, 0x1E);
    while (s.ppu.scanline() < 55) {
        s.ppu.tick();
        CHECK(!s.ppu.sprite_zero_hit());
    }
    CHECK(s.pixel(100, 51) == 0x30);  // the sprite is drawn, only there is no hit
    return true;
}

TEST(the_hit_stays_until_the_pre_render_line_and_a_read_does_not_clear_it) {
    Scene s;

    s.sprite(0, 50, 2, 0x00, 100);
    s.load();
    s.fill_nametable(1);
    s.ppu.write_register(1, 0x1E);
    go_to(s.ppu, 51, 101);
    CHECK(!s.ppu.sprite_zero_hit() && (s.ppu.read_register(2) & 0x40) == 0);
    go_to(s.ppu, 51, 102);
    CHECK(s.ppu.sprite_zero_hit() && (s.ppu.read_register(2) & 0x40) != 0);
    CHECK((s.ppu.read_register(2) & 0x40) != 0);
    go_to(s.ppu, Ppu::pre_render_line, 0);
    CHECK(s.ppu.sprite_zero_hit());
    go_to(s.ppu, Ppu::pre_render_line, 1);
    CHECK(!s.ppu.sprite_zero_hit() && (s.ppu.read_register(2) & 0x40) == 0);
    return true;
}

/* OAM while the picture is drawn: reads see $FF while the secondary OAM is cleared, writes do
 * nothing, and OAMADDR is 0 from dot 257 to 320. */
TEST(oam_data_during_rendering) {
    Rig rig;

    rig.oam[7] = 0x66;
    rig.load();
    rig.ppu.write_register(1, 0x18);
    go_to(rig.ppu, 10, 30);
    rig.ppu.write_register(3, 7);  // OAMADDR is 0 after the previous line's fetches
    CHECK(rig.ppu.read_register(4) == 0xFF);
    go_to(rig.ppu, 10, 100);
    CHECK(rig.ppu.read_register(4) == 0x66);
    rig.ppu.write_register(4, 0x77);
    CHECK(rig.ppu.oam_addr() == 7);
    go_to(rig.ppu, 10, 300);
    CHECK(rig.ppu.oam_addr() == 0);
    go_to(rig.ppu, 245, 0);  // vblank: the picture is not being drawn
    rig.ppu.write_register(1, 0x00);
    rig.ppu.write_register(3, 7);
    CHECK(rig.ppu.read_register(4) == 0x66);
    rig.ppu.write_register(3, 7);
    rig.ppu.write_register(4, 0x77);
    rig.ppu.write_register(3, 7);
    CHECK(rig.ppu.read_register(4) == 0x77);
    return true;
}

}  // namespace

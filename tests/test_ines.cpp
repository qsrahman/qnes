/* The iNES loader, on headers built by hand: no ROM file is needed. */
#include <ines.h>

#include <algorithm>
#include <array>
#include <cstdint>

#include "test_common.h"

namespace {

using qnes::Cartridge;
using qnes::InesError;
using qnes::Mirroring;
using qnes::parse_ines;

constexpr std::size_t header = 16;
constexpr std::size_t trainer = 512;
constexpr std::size_t prg_unit = 16384;
constexpr std::size_t chr_unit = 8192;

struct ImageSpec {
    std::uint8_t prg_units = 0;
    std::uint8_t chr_units = 0;
    std::uint8_t flags6 = 0;
    std::uint8_t flags7 = 0;
    std::array<std::uint8_t, 4> tail{};  // bytes 12 to 15
    std::size_t extra = 0;               // bytes after the CHR ROM
};

/*
 * Builds a file: the header, the trainer if flags6 says so, then PRG and CHR filled with 0x10 + n
 * and 0x20 + n so that a copy from the wrong part is noticed.
 */
std::vector<std::uint8_t> build(const ImageSpec& spec) {
    const std::size_t trainer_bytes = (spec.flags6 & 0x04) ? trainer : 0;
    const std::size_t prg = spec.prg_units * prg_unit;
    const std::size_t chr = spec.chr_units * chr_unit;
    std::vector<std::uint8_t> image(header + trainer_bytes + prg + chr + spec.extra);
    std::size_t at = header;

    const std::array<std::uint8_t, 8> start = {'N', 'E', 'S', 0x1A, spec.prg_units, spec.chr_units,
                                               spec.flags6, spec.flags7};
    std::copy(start.begin(), start.end(), image.begin());
    std::copy(spec.tail.begin(), spec.tail.end(), image.begin() + 12);
    std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(at), trainer_bytes, 0xAA);
    at += trainer_bytes;
    for (std::size_t i = 0; i < prg; ++i) {
        image[at + i] = static_cast<std::uint8_t>(0x10 + (i & 0x0F));
    }
    at += prg;
    for (std::size_t i = 0; i < chr; ++i) {
        image[at + i] = static_cast<std::uint8_t>(0x20 + (i & 0x0F));
    }
    return image;
}

/* The expected error is returned and out is left exactly as it was. */
bool rejects(const std::vector<std::uint8_t>& data, InesError error) {
    Cartridge cart;

    cart.mapper = 0x5A;
    cart.prg = {1, 2, 3};
    return parse_ines(data, cart) == error && cart.mapper == 0x5A &&
           cart.prg == std::vector<std::uint8_t>{1, 2, 3} && cart.chr.empty();
}

TEST(a_plain_image_is_located) {
    ImageSpec spec;
    spec.prg_units = 2;
    spec.chr_units = 1;
    spec.flags6 = 0x01;
    const auto image = build(spec);
    Cartridge cart;

    CHECK(parse_ines(image, cart) == InesError::ok);
    CHECK(cart.mapper == 0 && cart.mirroring == Mirroring::vertical);
    CHECK(!cart.battery && !cart.chr_ram && cart.trainer.empty());
    CHECK(cart.prg.size() == 2 * prg_unit && cart.chr.size() == chr_unit);
    CHECK(std::equal(cart.prg.begin(), cart.prg.end(), image.begin() + header));
    CHECK(std::equal(cart.chr.begin(), cart.chr.end(), image.begin() + header + 2 * prg_unit));
    CHECK(cart.prg[0] == 0x10 && cart.chr[0] == 0x20);
    return true;
}

TEST(no_chr_rom_means_chr_ram) {
    ImageSpec spec;
    spec.prg_units = 1;
    Cartridge cart;

    CHECK(parse_ines(build(spec), cart) == InesError::ok);
    CHECK(cart.chr_ram && cart.chr.empty());
    CHECK(cart.prg.size() == prg_unit && cart.mirroring == Mirroring::horizontal);
    return true;
}

TEST(battery_trainer_and_four_screen_flags) {
    ImageSpec spec;
    spec.prg_units = 1;
    spec.chr_units = 1;
    spec.flags6 = 0x02 | 0x04;
    Cartridge cart;

    CHECK(parse_ines(build(spec), cart) == InesError::ok);
    CHECK(cart.battery && cart.trainer.size() == trainer);
    CHECK(cart.trainer.front() == 0xAA && cart.trainer.back() == 0xAA);
    CHECK(cart.prg.size() == prg_unit && cart.prg[0] == 0x10);

    /* Four-screen wins over the vertical bit, whichever way it is set. */
    for (const int flags6 : {0x08, 0x09}) {
        spec.flags6 = static_cast<std::uint8_t>(flags6);
        CHECK(parse_ines(build(spec), cart) == InesError::ok);
        CHECK(cart.mirroring == Mirroring::four_screen);
    }
    return true;
}

TEST(the_mapper_comes_from_both_flag_bytes) {
    ImageSpec spec;
    spec.prg_units = 1;
    spec.flags6 = 0x10;
    spec.flags7 = 0x40;
    Cartridge cart;

    CHECK(parse_ines(build(spec), cart) == InesError::ok);
    CHECK(cart.mapper == 0x41);

    /* "DiskDude!" in bytes 7 to 15 once made the upper nibble 4 on a mapper-1 game; the clean
     * bytes 12 to 15 are what say whether the nibble can be believed. */
    spec.tail = {'u', 'd', 'e', '!'};
    CHECK(parse_ines(build(spec), cart) == InesError::ok);
    CHECK(cart.mapper == 0x01);
    return true;
}

TEST(extra_bytes_after_the_chr_rom_are_ignored) {
    ImageSpec spec;
    spec.prg_units = 1;
    spec.chr_units = 1;
    spec.extra = 64;
    Cartridge cart;

    CHECK(parse_ines(build(spec), cart) == InesError::ok);
    CHECK(cart.chr.size() == chr_unit);
    return true;
}

/* A file with an NES 2.0 header over a body that build() made for the given sizes in units. */
std::vector<std::uint8_t> build_nes2(std::uint8_t prg_units, std::uint8_t chr_units) {
    ImageSpec spec;
    spec.prg_units = prg_units;
    spec.chr_units = chr_units;
    spec.flags7 = 0x08;
    return build(spec);
}

TEST(an_nes_2_0_header_gives_a_12_bit_mapper_and_a_submapper) {
    auto image = build_nes2(1, 1);
    Cartridge cart;

    image[6] = 0xA0;  // mapper bits 3 to 0
    image[7] = 0x58;  // bits 7 to 4, and the NES 2.0 marker
    image[8] = 0x93;  // submapper 9, mapper bits 11 to 8 = 3
    CHECK(parse_ines(image, cart) == InesError::ok);
    CHECK(cart.mapper == 0x35A && cart.submapper == 9);

    /* Bytes 12 to 15 are not a clean zero, and the NES 2.0 identifier is what says the nibble can
     * be believed. */
    image[15] = 'x';
    CHECK(parse_ines(image, cart) == InesError::ok);
    CHECK(cart.mapper == 0x35A);

    image[7] = 0x50;  // iNES again: byte 8 is not read, and the dirty tail drops bits 7 to 4
    CHECK(parse_ines(image, cart) == InesError::ok);
    CHECK(cart.mapper == 0x0A && cart.submapper == 0);
    return true;
}

TEST(an_nes_2_0_header_keeps_the_flags_and_the_data_layout_of_ines) {
    ImageSpec spec;
    spec.prg_units = 2;
    spec.chr_units = 1;
    spec.flags6 = 0x07;  // vertical, battery, trainer
    spec.flags7 = 0x08;
    Cartridge cart;

    CHECK(parse_ines(build(spec), cart) == InesError::ok);
    CHECK(cart.mirroring == Mirroring::vertical && cart.battery && cart.trainer.size() == trainer);
    CHECK(cart.prg.size() == 2 * prg_unit && cart.prg[0] == 0x10 && cart.chr[0] == 0x20);
    CHECK(!cart.chr_ram);

    spec.chr_units = 0;
    CHECK(parse_ines(build(spec), cart) == InesError::ok);
    CHECK(cart.chr_ram && cart.chr.empty());
    return true;
}

TEST(an_nes_2_0_size_can_be_an_exponent_and_a_multiplier) {
    Cartridge cart;
    auto image = build_nes2(3, 1);

    /* 2^E * (2M + 1) bytes, with E and M in the low byte as EEEEEEMM and a high nibble of $F. */
    image[4] = (14 << 2) | 1;  // 16 KB * 3
    image[5] = 13 << 2;        // 8 KB * 1
    image[9] = 0xFF;
    CHECK(parse_ines(image, cart) == InesError::ok);
    CHECK(cart.prg.size() == 3 * prg_unit && cart.chr.size() == chr_unit);

    image[4] = (14 << 2) | 3;  // 16 KB * 7: the image holds only 3
    CHECK(rejects(image, InesError::truncated));

    image[9] = 0xF0;  // CHR in the exponent form, PRG in units
    image[4] = 3;
    image[5] = 13 << 2;
    CHECK(parse_ines(image, cart) == InesError::ok);
    CHECK(cart.prg.size() == 3 * prg_unit && cart.chr.size() == chr_unit);

    image[9] = 0x0F;  // PRG in the exponent form, CHR in units
    image[4] = (14 << 2) | 1;
    image[5] = 1;
    CHECK(parse_ines(image, cart) == InesError::ok);
    CHECK(cart.prg.size() == 3 * prg_unit && cart.chr.size() == chr_unit);

    image[9] = 0xFF;
    image[4] = 63 << 2;  // 2^63 bytes: no file holds it, and the arithmetic must not wrap
    image[5] = 1;
    CHECK(rejects(image, InesError::truncated));
    image[5] = 63 << 2;  // two of them add up to 2^64, which is 0 if the sizes are not capped
    CHECK(rejects(image, InesError::truncated));
    return true;
}

TEST(an_nes_2_0_size_has_a_high_nibble_of_units) {
    auto image = build_nes2(1, 1);

    image[9] = 0x01;  // PRG is 256 + 1 units, which the image does not hold
    CHECK(rejects(image, InesError::truncated));
    image[9] = 0x10;  // and CHR
    CHECK(rejects(image, InesError::truncated));
    image[9] = 0;
    Cartridge cart;
    CHECK(parse_ines(image, cart) == InesError::ok);

    image[4] = 0;
    CHECK(rejects(image, InesError::no_prg));
    return true;
}

/* Byte 12's low two bits are the timing of an NES 2.0 header: the wiki's 0 to 3. */
TEST(an_nes_2_0_header_gives_the_timing_from_byte_12) {
    const qnes::Timing expected[4] = {qnes::Timing::ntsc, qnes::Timing::pal, qnes::Timing::multiple,
                                      qnes::Timing::dendy};

    for (std::uint8_t value = 0; value < 4; ++value) {
        Cartridge cart;
        ImageSpec spec;

        spec.prg_units = 1;
        spec.flags7 = 0x08;
        spec.tail = {static_cast<std::uint8_t>(value | 0xFCU), 0, 0, 0};  // the other bits are not timing
        CHECK(parse_ines(build(spec), cart) == InesError::ok);
        CHECK(cart.timing == expected[value]);
    }
    return true;
}

/* Bytes 10 and 11 hold four shift counts: PRG RAM and PRG NVRAM, CHR RAM and CHR NVRAM, the low
 * nibble of each byte being the volatile one. A count of 0 is no RAM, else the size is 64 << n. */
TEST(an_nes_2_0_header_gives_the_ram_sizes_from_bytes_10_and_11) {
    for (unsigned n = 0; n < 16; ++n) {
        const std::uint32_t size = n == 0 ? 0U : 64U << n;
        Cartridge cart;
        ImageSpec spec;

        spec.prg_units = 1;
        spec.flags7 = 0x08;
        std::vector<std::uint8_t> image = build(spec);

        image[10] = static_cast<std::uint8_t>(n);  // PRG RAM n, no NVRAM
        image[11] = static_cast<std::uint8_t>(n << 4);  // no CHR RAM, CHR NVRAM n
        CHECK(parse_ines(image, cart) == InesError::ok);
        CHECK(cart.prg_ram_size == size && cart.prg_nvram_size == 0);
        CHECK(cart.chr_ram_size == 0 && cart.chr_nvram_size == size);
        image[10] = static_cast<std::uint8_t>(n << 4);  // PRG NVRAM n
        image[11] = static_cast<std::uint8_t>(n);       // CHR RAM n
        CHECK(parse_ines(image, cart) == InesError::ok);
        CHECK(cart.prg_ram_size == 0 && cart.prg_nvram_size == size);
        CHECK(cart.chr_ram_size == size && cart.chr_nvram_size == 0);
    }
    return true;
}

/* 8 KB of PRG RAM is 7 and 32 KB of it is 9, the sizes the wiki's examples use. */
TEST(an_nes_2_0_ram_size_of_7_is_8_kb_and_of_9_is_32_kb) {
    Cartridge cart;
    ImageSpec spec;

    spec.prg_units = 1;
    spec.flags7 = 0x08;
    std::vector<std::uint8_t> image = build(spec);

    image[10] = 0x97;  // 32 KB of NVRAM, 8 KB of RAM
    CHECK(parse_ines(image, cart) == InesError::ok);
    CHECK(cart.prg_ram_size == 8192 && cart.prg_nvram_size == 32768);
    return true;
}

/* iNES has no such field (byte 10 is unofficial there and byte 11 is padding): none. */
TEST(an_ines_header_gives_no_ram_sizes_whatever_bytes_10_and_11_hold) {
    Cartridge cart;
    ImageSpec spec;

    spec.prg_units = 1;
    std::vector<std::uint8_t> image = build(spec);

    image[10] = 0x77;
    image[11] = 0x77;
    CHECK(parse_ines(image, cart) == InesError::ok);
    CHECK(cart.prg_ram_size == 0 && cart.prg_nvram_size == 0);
    CHECK(cart.chr_ram_size == 0 && cart.chr_nvram_size == 0);
    return true;
}

/* iNES has no such field, and the bytes at 12 of an old header may hold anything: NTSC. */
TEST(an_ines_header_is_ntsc_whatever_byte_12_holds) {
    Cartridge cart;
    ImageSpec spec;

    spec.prg_units = 1;
    spec.tail = {1, 0, 0, 0};
    CHECK(parse_ines(build(spec), cart) == InesError::ok);
    CHECK(cart.timing == qnes::Timing::ntsc);
    return true;
}

/* NTSC and PAL run as themselves, "multiple" as NTSC, and Dendy has no region to run in. */
TEST(a_timing_maps_to_the_region_the_console_has_for_it) {
    using qnes::Region;
    using qnes::Timing;

    CHECK(qnes::region_of(Timing::ntsc) == Region::ntsc);
    CHECK(qnes::region_of(Timing::pal) == Region::pal);
    CHECK(qnes::region_of(Timing::multiple) == Region::ntsc);
    CHECK(!qnes::region_of(Timing::dendy).has_value());
    return true;
}

TEST(bad_images_are_rejected) {
    ImageSpec spec;
    spec.prg_units = 2;
    spec.chr_units = 1;
    auto image = build(spec);
    Cartridge cart;

    CHECK(rejects({}, InesError::too_short));
    CHECK(rejects(std::vector<std::uint8_t>(image.begin(), image.begin() + header - 1),
                  InesError::too_short));

    image[3] = 0x1B;
    CHECK(rejects(image, InesError::magic));
    image[3] = 0x1A;
    image[0] = 'M';
    CHECK(rejects(image, InesError::magic));
    image[0] = 'N';

    image[4] = 0;
    CHECK(rejects(image, InesError::no_prg));
    image[4] = 2;
    CHECK(parse_ines(image, cart) == InesError::ok);
    return true;
}

TEST(truncated_images_are_rejected) {
    ImageSpec spec;
    spec.prg_units = 2;
    spec.chr_units = 1;
    auto image = build(spec);
    auto cut = [](std::vector<std::uint8_t> data, std::size_t size) {
        data.resize(size);
        return data;
    };

    /* One byte short of the CHR ROM, then of the PRG ROM, then the file of just a header. */
    CHECK(rejects(cut(image, image.size() - 1), InesError::truncated));
    CHECK(rejects(cut(image, header + 2 * prg_unit - 1), InesError::truncated));
    CHECK(rejects(cut(image, header), InesError::truncated));

    /* The trainer counts too: a file that fits without it does not fit with it. */
    spec.flags6 = 0x04;
    image = build(spec);
    CHECK(rejects(cut(image, image.size() - trainer), InesError::truncated));
    CHECK(rejects(cut(image, header + trainer - 1), InesError::truncated));
    return true;
}

}  // namespace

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

bool a_plain_image_is_located() {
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

bool no_chr_rom_means_chr_ram() {
    ImageSpec spec;
    spec.prg_units = 1;
    Cartridge cart;

    CHECK(parse_ines(build(spec), cart) == InesError::ok);
    CHECK(cart.chr_ram && cart.chr.empty());
    CHECK(cart.prg.size() == prg_unit && cart.mirroring == Mirroring::horizontal);
    return true;
}

bool battery_trainer_and_four_screen_flags() {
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

bool the_mapper_comes_from_both_flag_bytes() {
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

bool extra_bytes_after_the_chr_rom_are_ignored() {
    ImageSpec spec;
    spec.prg_units = 1;
    spec.chr_units = 1;
    spec.extra = 64;
    Cartridge cart;

    CHECK(parse_ines(build(spec), cart) == InesError::ok);
    CHECK(cart.chr.size() == chr_unit);
    return true;
}

bool bad_images_are_rejected() {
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

    image[7] = 0x08;
    CHECK(rejects(image, InesError::nes2));
    image[7] = 0;

    image[4] = 0;
    CHECK(rejects(image, InesError::no_prg));
    image[4] = 2;
    CHECK(parse_ines(image, cart) == InesError::ok);
    return true;
}

bool truncated_images_are_rejected() {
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

bool test_ines_loader() {
    return a_plain_image_is_located() && no_chr_rom_means_chr_ram() &&
           battery_trainer_and_four_screen_flags() && the_mapper_comes_from_both_flag_bytes() &&
           extra_bytes_after_the_chr_rom_are_ignored() && bad_images_are_rejected() &&
           truncated_images_are_rejected();
}

/*
 * Runs a ROM for some frames and writes the last one as a binary PPM (P6), the first way to see
 * what the emulator draws.
 *
 *     qnes_dump [--region ntsc|pal] rom.nes frames out.ppm
 *
 * A frame ends as the beam reaches line 240 (`Console::run_frame`). The region is the one the ROM's
 * NES 2.0 header names (NTSC for an iNES one, and for "multiple"), unless given; a ROM of Dendy
 * timing needs one. It is printed to the standard output. Exit status: 0 on success, 2 on bad input.
 */
#include <console.h>
#include <ines.h>
#include <mapper.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>
#include <vector>

int main(int argc, char** argv) {
    std::optional<qnes::Region> requested;

    if (argc == 6 && std::strcmp(argv[1], "--region") == 0) {
        if (std::strcmp(argv[2], "ntsc") == 0) {
            requested = qnes::Region::ntsc;
        } else if (std::strcmp(argv[2], "pal") == 0) {
            requested = qnes::Region::pal;
        } else {
            std::fputs("the region is ntsc or pal\n", stderr);
            return 2;
        }
        argc -= 2;
        argv += 2;
    }
    if (argc != 4) {
        std::fputs("usage: qnes_dump [--region ntsc|pal] rom.nes frames out.ppm\n", stderr);
        return 2;
    }
    char* end = nullptr;
    const unsigned long frames = std::strtoul(argv[2], &end, 10);

    if (*argv[2] == '\0' || *end != '\0' || frames == 0) {
        std::fputs("frames must be a positive number\n", stderr);
        return 2;
    }
    std::ifstream file(argv[1], std::ios::binary);
    const std::vector<std::uint8_t> image((std::istreambuf_iterator<char>(file)),
                                          std::istreambuf_iterator<char>());
    qnes::Cartridge cart;

    if (!file || qnes::parse_ines(image, cart) != qnes::InesError::ok) {
        std::fputs("cannot read the ROM as an iNES image\n", stderr);
        return 2;
    }
    const std::optional<qnes::Region> region =
        requested.has_value() ? requested : qnes::region_of(cart.timing);

    if (!region) {
        std::fputs("the ROM has Dendy timing, which this does not run: give --region ntsc or pal\n",
                   stderr);
        return 2;
    }
    const unsigned mapper = cart.mapper;
    auto board = qnes::make_mapper(std::move(cart));

    if (!board) {
        std::fprintf(stderr, "the ROM needs a board this does not have (mapper %u; it has %s)\n",
                     mapper, qnes::supported_mappers().c_str());
        return 2;
    }

    qnes::Console console(std::move(board), *region);

    std::printf("region %s\n", *region == qnes::Region::pal ? "pal" : "ntsc");

    for (unsigned long done = 0; done < frames; ++done) {
        console.run_frame();
    }
    std::vector<std::uint32_t> rgb(qnes::Ppu::frame_width * qnes::Ppu::frame_height);

    console.ppu().copy_rgb(rgb.data());
    std::vector<char> bytes;

    for (const std::uint32_t pixel : rgb) {
        bytes.push_back(static_cast<char>(pixel >> 16));
        bytes.push_back(static_cast<char>(pixel >> 8));
        bytes.push_back(static_cast<char>(pixel));
    }
    std::ofstream out(argv[3], std::ios::binary);

    out << "P6\n" << qnes::Ppu::frame_width << ' ' << qnes::Ppu::frame_height << "\n255\n";
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!out) {
        std::fputs("cannot write the image\n", stderr);
        return 2;
    }
    return 0;
}

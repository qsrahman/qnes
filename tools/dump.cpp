/*
 * Runs a ROM for some frames and writes the last one as a binary PPM (P6), the first way to see
 * what the emulator draws.
 *
 *     qnes_dump rom.nes frames out.ppm
 *
 * A frame ends when the beam reaches line 240, so frame 1 is the picture the PPU has drawn by the
 * end of its first visible lines after power-on. Exit status: 0 on success, 2 on bad input.
 */
#include <console.h>
#include <ines.h>
#include <nrom.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 4) {
        std::fputs("usage: qnes_dump rom.nes frames out.ppm\n", stderr);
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
    auto nrom = qnes::Nrom::create(std::move(cart));
    if (!nrom) {
        std::fputs("the ROM is not an NROM board\n", stderr);
        return 2;
    }

    qnes::Console console(std::move(nrom));
    const qnes::Ppu& ppu = console.ppu();

    for (unsigned long done = 0; done < frames;) {
        const bool was_drawing = ppu.scanline() < qnes::Ppu::frame_height;

        (void)console.tick();
        if (was_drawing && ppu.scanline() >= qnes::Ppu::frame_height) {
            ++done;
        }
    }
    std::vector<std::uint32_t> rgb(qnes::Ppu::frame_width * qnes::Ppu::frame_height);

    ppu.copy_rgb(rgb.data());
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

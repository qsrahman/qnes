/*
 * Runs Kevin Horton's nestest ROM on the CPU and compares every instruction with the reference log
 * (Nintendulator's format), registers, cycle count and the PPU's scanline and dot, which the
 * console's dot counter has to match. The ROM is started in its "automation" mode, at $C000, as the
 * log was made. Not a unit test: the files are not part of this repository and are given on the
 * command line.
 *
 *     qnes_nestest nestest.nes nestest.log
 *
 * Exit status: 0 when every logged instruction matches, 1 on the first mismatch, 2 on bad input.
 */
#include <console.h>
#include <ines.h>
#include <nrom.h>

#include <charconv>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

/* What one line of the log says about the machine before that instruction. */
struct Expected {
    std::uint16_t pc = 0;
    std::uint8_t a = 0;
    std::uint8_t x = 0;
    std::uint8_t y = 0;
    std::uint8_t p = 0;
    std::uint8_t sp = 0;
    std::uint64_t cycles = 0;
    unsigned scanline = 0;
    unsigned dot = 0;
};

/* Reads the number after "label" in line, in base 16 or 10; false if it is not there. */
template <class T>
bool field(const std::string& line, const char* label, int base, T& out) {
    const std::size_t at = line.find(label);

    if (at == std::string::npos) {
        return false;
    }
    const char* first = line.data() + at + std::char_traits<char>::length(label);
    const char* last = line.data() + line.size();
    unsigned long long value = 0;
    const auto result = std::from_chars(first, last, value, base);

    out = static_cast<T>(value);
    return result.ec == std::errc();
}

/* The "PPU:" column, "PPU:  0, 21" or "PPU:233,191": padded numbers around a comma. */
bool ppu_position(const std::string& line, unsigned& scanline, unsigned& dot) {
    const std::size_t at = line.find("PPU:");

    if (at == std::string::npos) {
        return false;
    }
    const char* p = line.data() + at + 4;
    const char* const end = line.data() + line.size();
    auto number = [&p, end](unsigned& out) {
        while (p < end && *p == ' ') {
            ++p;
        }
        const auto result = std::from_chars(p, end, out);
        p = result.ptr;
        return result.ec == std::errc();
    };

    if (!number(scanline) || p == end || *p != ',') {
        return false;
    }
    ++p;
    return number(dot);
}

bool parse(const std::string& line, Expected& out) {
    unsigned long long pc = 0;
    const auto result = std::from_chars(line.data(), line.data() + 4, pc, 16);

    out.pc = static_cast<std::uint16_t>(pc);
    return line.size() > 4 && result.ec == std::errc() && field(line, " A:", 16, out.a) &&
           field(line, " X:", 16, out.x) && field(line, " Y:", 16, out.y) &&
           field(line, " P:", 16, out.p) && field(line, " SP:", 16, out.sp) &&
           field(line, " CYC:", 10, out.cycles) && ppu_position(line, out.scanline, out.dot);
}

bool read_file(const char* path, std::vector<std::uint8_t>& bytes) {
    std::ifstream file(path, std::ios::binary);

    if (!file) {
        return false;
    }
    bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fputs("usage: qnes_nestest nestest.nes nestest.log\n", stderr);
        return 2;
    }
    std::vector<std::uint8_t> image;
    qnes::Cartridge cart;
    std::ifstream log(argv[2]);

    if (!read_file(argv[1], image) || !log) {
        std::fputs("cannot read the ROM or the log\n", stderr);
        return 2;
    }
    if (qnes::parse_ines(image, cart) != qnes::InesError::ok) {
        std::fputs("the ROM is not an iNES image\n", stderr);
        return 2;
    }
    auto nrom = qnes::Nrom::create(std::move(cart));
    if (!nrom) {
        std::fputs("the ROM is not an NROM board\n", stderr);
        return 2;
    }

    qnes::Console console(std::move(nrom));

    /* The reset sequence leaves 7 cycles behind, which is where the log starts counting. Then the
     * registers are set to the state the log begins with: the ROM would otherwise start at the
     * reset vector, and the log's first line is its automation entry point. */
    console.reset();
    (void)console.step_instruction();
    m6502_registers_t start{};
    start.pc = 0xC000;
    start.sp = 0xFD;
    start.p = 0x24;
    if (!console.cpu().set_registers(start)) {
        std::fputs("cannot set the start state\n", stderr);
        return 2;
    }

    std::string line;
    std::size_t count = 0;
    while (std::getline(log, line)) {
        Expected want;

        ++count;
        if (!parse(line, want)) {
            std::fprintf(stderr, "log line %zu cannot be read: %s\n", count, line.c_str());
            return 2;
        }
        const m6502_registers_t got = console.cpu().registers();
        const std::uint64_t cycles = console.cpu_cycles();
        /* The whole run is inside the first frame, so there is no odd-frame skip to account for. */
        const std::uint64_t dots = console.ppu_dots();
        const unsigned scanline = static_cast<unsigned>(dots / 341 % 262);
        const unsigned dot = static_cast<unsigned>(dots % 341);

        if (got.pc != want.pc || got.a != want.a || got.x != want.x || got.y != want.y ||
            got.p != want.p || got.sp != want.sp || cycles != want.cycles ||
            scanline != want.scanline || dot != want.dot) {
            std::fprintf(stderr,
                         "mismatch at log line %zu\n  log: %s\n  got: %04X  A:%02X X:%02X Y:%02X "
                         "P:%02X SP:%02X PPU:%3u,%3u CYC:%llu\n",
                         count, line.c_str(), got.pc, got.a, got.x, got.y, got.p, got.sp, scanline,
                         dot, static_cast<unsigned long long>(cycles));
            return 1;
        }
        if (console.step_instruction() != M6502_TICK_INSTRUCTION_COMPLETE) {
            std::fprintf(stderr, "log line %zu: the CPU did not complete the instruction\n", count);
            return 1;
        }
    }

    /* The ROM leaves its verdict in $02 (the official opcodes) and $03 (the unofficial ones). */
    const std::uint8_t official = console.bus().read(0x0002, qnes::Access::data);
    const std::uint8_t unofficial = console.bus().read(0x0003, qnes::Access::data);
    std::printf("nestest: %zu instructions, %llu cycles, results $02=%02X $03=%02X\n", count,
                static_cast<unsigned long long>(console.cpu_cycles()), official, unofficial);
    return official == 0 && unofficial == 0 ? 0 : 1;
}

/*
 * Runs one of blargg's test ROMs and reports what it says at $6000: the status byte there, and the
 * zero-terminated text from $6004, which are valid once $DE $B0 $61 stand at $6001. Status $80
 * means running, $81 means the ROM wants the reset button, after at least 100 ms, and anything
 * below $80 is the result, 0 being a pass. The older ROMs (blargg's pal_apu_tests) do not use
 * $6000: they print the result on the screen, in the nametable the PPU shows, one tile per ASCII
 * character, as a line starting "PASSED" or "FAILED". Until a ROM has signed on, the screen is
 * looked at about every frame, and such a line is the result (0, or 1 for FAILED, whose line has
 * the ROM's own failure number). Not a unit test: the ROMs are not part of this repository and
 * are given on the command line.
 *
 *     qnes_blargg [--region pal] rom.nes
 *
 * The console is NTSC unless told PAL, whatever the ROM's header says (blargg's ROMs have iNES
 * headers, which name no region). Exit status: 0 when the ROM reports 0, 1 when it reports another result, 2 on bad input, 3 when
 * it reports nothing within the cycle budget.
 */
#include <console.h>
#include <ines.h>
#include <mapper.h>

#include <cstdint>
#include <cstdio>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

constexpr std::uint16_t status_address = 0x6000;
constexpr std::uint16_t text_address = 0x6004;
/* The CPU's clock in Hz: a delay and a budget are time, and a PAL console has fewer cycles in it. */
constexpr std::uint64_t ntsc_cpu_hz = 1789773;
constexpr std::uint64_t pal_cpu_hz = 1662607;

std::uint8_t peek(qnes::Console& console, std::uint16_t address) {
    return console.bus().peek(address);
}

/* True when the ROM has written its signature, so that $6000 and the text are the ROM's. */
bool signed_on(qnes::Console& console) {
    return peek(console, 0x6001) == 0xDE && peek(console, 0x6002) == 0xB0 &&
           peek(console, 0x6003) == 0x61;
}

std::string text(qnes::Console& console) {
    std::string out;

    for (std::uint16_t address = text_address; address != 0x8000; ++address) {
        const char c = static_cast<char>(peek(console, address));

        if (c == '\0') {
            break;
        }
        out += c;
    }
    return out;
}

/* The lines of text in the nametable the PPU shows ($2000 bits 1-0), blanks at both ends dropped
 * and empty lines left out. A tile that is not a printable ASCII character shows as a blank. */
std::vector<std::string> screen_lines(qnes::Console& console) {
    const auto base = static_cast<std::uint16_t>(0x2000U + (console.ppu().ctrl() & 3U) * 0x400U);
    std::vector<std::string> lines;

    for (unsigned row = 0; row < 30; ++row) {
        std::string line;

        for (unsigned col = 0; col < 32; ++col) {
            const auto tile = console.ppu().peek_nametable(
                static_cast<std::uint16_t>(base + row * 32U + col));
            line += tile >= 0x20 && tile < 0x7F ? static_cast<char>(tile) : ' ';
        }
        line.erase(line.find_last_not_of(' ') + 1);  // all blank: npos + 1 is 0, so it empties
        line.erase(0, line.find_first_not_of(' '));  // all blank is empty by now: npos erases it
        if (!line.empty()) {
            lines.push_back(line);
        }
    }
    return lines;
}

/* The screen's verdict: 0 for a line that starts "PASSED", 1 for "FAILED" (in either case), and -1
 * when the screen says neither. */
int screen_verdict(const std::vector<std::string>& lines) {
    for (const std::string& line : lines) {
        std::string start = line.substr(0, 6);

        for (char& c : start) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        if (start == "PASSED") {
            return 0;
        }
        if (start == "FAILED") {
            return 1;
        }
    }
    return -1;
}

}  // namespace

int main(int argc, char** argv) {
    qnes::Region region = qnes::Region::ntsc;

    if (argc == 4 && std::strcmp(argv[1], "--region") == 0 && std::strcmp(argv[2], "pal") == 0) {
        region = qnes::Region::pal;
        argc -= 2;
        argv += 2;
    }
    if (argc != 2) {
        std::fputs("usage: qnes_blargg [--region pal] rom.nes\n", stderr);
        return 2;
    }
    const std::uint64_t cpu_hz = region == qnes::Region::pal ? pal_cpu_hz : ntsc_cpu_hz;
    const std::uint64_t reset_delay = cpu_hz / 5;  // 200 ms, over the 100 the ROM asks for
    const std::uint64_t budget = 60 * cpu_hz;      // a minute of console time
    std::ifstream file(argv[1], std::ios::binary);
    const std::vector<std::uint8_t> image((std::istreambuf_iterator<char>(file)),
                                          std::istreambuf_iterator<char>());
    qnes::Cartridge cart;

    if (!file || qnes::parse_ines(image, cart) != qnes::InesError::ok) {
        std::fputs("cannot read the ROM as an iNES image\n", stderr);
        return 2;
    }
    auto board = qnes::make_mapper(std::move(cart));
    if (!board) {
        std::fputs("the ROM needs a board this does not have\n", stderr);
        return 2;
    }

    qnes::Console console(std::move(board), region);
    std::uint64_t reset_at = 0;  // the cycle the pending reset is due, or 0 for none
    const std::uint64_t scan_every = cpu_hz / 50;  // about a frame
    std::uint64_t scan_at = scan_every;

    while (console.cpu_cycles() < budget) {
        (void)console.step_instruction();
        if (!signed_on(console)) {
            if (console.cpu_cycles() >= scan_at) {
                scan_at += scan_every;
                const std::vector<std::string> lines = screen_lines(console);
                const int verdict = screen_verdict(lines);

                if (verdict >= 0) {
                    for (const std::string& line : lines) {
                        std::printf("%s\n", line.c_str());
                    }
                    std::printf("result $%02X on the screen after %llu cycles\n", verdict,
                                static_cast<unsigned long long>(console.cpu_cycles()));
                    return verdict;
                }
            }
            continue;
        }
        const std::uint8_t status = peek(console, status_address);

        if (status == 0x81 && reset_at == 0) {
            reset_at = console.cpu_cycles() + reset_delay;
        } else if (status < 0x80) {
            std::printf("%s\nresult $%02X after %llu cycles\n", text(console).c_str(), status,
                        static_cast<unsigned long long>(console.cpu_cycles()));
            return status == 0 ? 0 : 1;
        }
        if (reset_at != 0 && console.cpu_cycles() >= reset_at) {
            console.reset();
            reset_at = 0;
        }
    }
    std::printf("%s\nno result within %llu cycles\n", text(console).c_str(),
                static_cast<unsigned long long>(budget));
    return 3;
}

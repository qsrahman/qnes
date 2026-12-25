/*
 * Runs one of blargg's test ROMs and reports what it says at $6000: the status byte there, and the
 * zero-terminated text from $6004, which are valid once $DE $B0 $61 stand at $6001. Status $80
 * means running, $81 means the ROM wants the reset button, after at least 100 ms, and anything
 * below $80 is the result, 0 being a pass. Not a unit test: the ROMs are not part of this
 * repository and are given on the command line.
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

    while (console.cpu_cycles() < budget) {
        (void)console.step_instruction();
        if (!signed_on(console)) {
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

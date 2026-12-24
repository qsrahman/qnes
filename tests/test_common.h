#ifndef TEST_COMMON_H
#define TEST_COMMON_H

#include <nrom.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <utility>
#include <vector>

#define CHECK(expression)                                                         \
    do {                                                                          \
        if (!(expression)) {                                                      \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); \
            return false;                                                         \
        }                                                                         \
    } while (0)

/* An NROM board: 16 KB of PRG with the program at its start, NOPs after it, the reset vector
 * pointing at $8000 and the NMI vector at $9000, where an NMI handler may be given. */
inline std::unique_ptr<qnes::Nrom> board(const std::vector<std::uint8_t>& program,
                                         const std::vector<std::uint8_t>& nmi_handler = {}) {
    qnes::Cartridge cart;

    cart.prg.assign(16384, 0xEA);
    std::copy(program.begin(), program.end(), cart.prg.begin());
    std::copy(nmi_handler.begin(), nmi_handler.end(), cart.prg.begin() + 0x1000);
    cart.prg[0x3FFA] = 0x00;
    cart.prg[0x3FFB] = 0x90;
    cart.prg[0x3FFC] = 0x00;
    cart.prg[0x3FFD] = 0x80;
    cart.chr_ram = true;
    return qnes::Nrom::create(std::move(cart));
}

/* Each test returns true when it passes and false when a CHECK fails. */
bool test_cpu();
bool test_cpu_bus();
bool test_console();
bool test_ppu();
bool test_ines_loader();
bool test_nrom();

#endif

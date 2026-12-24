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
 * pointing at $8000, the NMI vector at $9000 and the IRQ vector at $A000, where handlers may be
 * given. */
inline std::unique_ptr<qnes::Nrom> board(const std::vector<std::uint8_t>& program,
                                         const std::vector<std::uint8_t>& nmi_handler = {},
                                         const std::vector<std::uint8_t>& irq_handler = {}) {
    qnes::Cartridge cart;

    cart.prg.assign(16384, 0xEA);
    std::copy(program.begin(), program.end(), cart.prg.begin());
    std::copy(nmi_handler.begin(), nmi_handler.end(), cart.prg.begin() + 0x1000);
    std::copy(irq_handler.begin(), irq_handler.end(), cart.prg.begin() + 0x2000);
    cart.prg[0x3FFA] = 0x00;
    cart.prg[0x3FFB] = 0x90;
    cart.prg[0x3FFE] = 0x00;
    cart.prg[0x3FFF] = 0xA0;
    cart.prg[0x3FFC] = 0x00;
    cart.prg[0x3FFD] = 0x80;
    cart.chr_ram = true;
    return qnes::Nrom::create(std::move(cart));
}

/*
 * A test is written as TEST(name) { ... } and returns true when it passes and false when a CHECK
 * fails. It registers itself, and main in test_main.cpp runs every one and names the failures.
 */
struct TestCase {
    const char* name;
    bool (*run)();
};

inline std::vector<TestCase>& registry() {
    /* Built on first use: the order in which files register is unspecified. */
    static std::vector<TestCase> tests;
    return tests;
}

struct Registration {
    Registration(const char* name, bool (*run)()) { registry().push_back({name, run}); }
};

#define TEST(name)                                              \
    static bool name();                                         \
    static const Registration registration_##name(#name, name); \
    static bool name()

#endif

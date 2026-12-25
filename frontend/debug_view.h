#ifndef QNES_FRONTEND_DEBUG_VIEW_H
#define QNES_FRONTEND_DEBUG_VIEW_H

#include <console.h>
#include <cpu_bus.h>
#include <m6502.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace qnes {

/* One instruction as the debugger pane lists it. */
struct DisassembledLine {
    std::uint16_t address;
    std::uint8_t length;  // bytes, so the next line is at address + length
    std::string text;     // "LDA ($10),Y"; undocumented opcodes start with '*'
};

/*
 * The text of the debugger pane, with no wxWidgets: where the CPU is and where the PPU's beam is,
 * in the form "PC:8000 A:00 X:00 Y:00 SP:FD P:24 nv-dIzc CYC:7 PPU:0,21". The flags are N V - D I Z C,
 * upper case when set (bit 4, B, is no flag of the register; U is shown as '-'); CYC is the CPU's cycle
 * count, and PPU is the scanline and dot.
 */
inline std::string format_registers(Console& console) {
    const m6502_registers_t regs = console.cpu().registers();
    static constexpr char letters[] = "NV-DIZC";
    static constexpr unsigned bits[] = {7, 6, 5, 3, 2, 1, 0};  // B (bit 4) is not a flag
    char flags[sizeof letters];

    for (unsigned i = 0; i < 7; ++i) {
        const bool set = ((regs.p >> bits[i]) & 1U) != 0;
        const char letter = letters[i];

        flags[i] = letter == '-' || set ? letter : static_cast<char>(letter + ('a' - 'A'));
    }
    flags[7] = '\0';
    char line[96];

    std::snprintf(line, sizeof line, "PC:%04X A:%02X X:%02X Y:%02X SP:%02X P:%02X %s CYC:%llu PPU:%u,%u",
                  regs.pc, regs.a, regs.x, regs.y, regs.sp, regs.p, flags,
                  static_cast<unsigned long long>(console.cpu_cycles()), console.ppu().scanline(),
                  console.ppu().dot());
    return line;
}

/* Whether the CPU is at the start of an instruction, where PC is the address of one: a game that
 * stops at the end of a frame or on a watchpoint usually is not, and a listing from PC is then
 * not what runs next. The library lets the registers be set only between instructions, which this
 * asks of it with the values they have. */
inline bool between_instructions(Console& console) {
    return console.cpu().set_registers(console.cpu().registers());
}

namespace detail {

inline std::uint8_t peek_thunk(void* context, std::uint16_t address) {
    return static_cast<CpuBus*>(context)->peek(address);
}
inline std::uint8_t read_unused(void*, std::uint16_t, m6502_access_kind_t) { return 0; }
inline void write_unused(void*, std::uint16_t, std::uint8_t, m6502_access_kind_t) {}

}  // namespace detail

/*
 * `count` instructions from `from`, read through the bus's `peek` (no register is changed by it), so
 * it can be called while the console is stopped or running. The library's disassembler wants a CPU
 * with a peek callback, so a CPU of its own is made over the bus, which never ticks; the console's
 * is not touched. An address past `$FFFF` wraps to 0.
 */
inline std::vector<DisassembledLine> disassemble(CpuBus& bus, std::uint16_t from, unsigned count) {
    std::vector<DisassembledLine> lines;
    m6502_t cpu{};
    m6502_bus_t c_bus{};

    c_bus.context = &bus;
    c_bus.read = &detail::read_unused;
    c_bus.write = &detail::write_unused;
    c_bus.peek = &detail::peek_thunk;
    if (m6502_init(&cpu, &c_bus, nullptr) != M6502_OK) {
        return lines;
    }
    std::uint16_t address = from;

    for (unsigned i = 0; i < count; ++i) {
        char text[M6502_DISASSEMBLY_SIZE];
        std::uint8_t length = 0;

        if (m6502_disassemble(&cpu, address, text, sizeof text, &length) != M6502_OK) {
            break;
        }
        lines.push_back({address, length, text});
        address = static_cast<std::uint16_t>(address + length);
    }
    return lines;
}

}  // namespace qnes

#endif

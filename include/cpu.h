#ifndef CPU_H
#define CPU_H

#include <m6502.h>

#include <cassert>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace qnes {

/* What a bus access is for, as the CPU reports it; the values are the C library's. */
enum class Access : unsigned {
    opcode_fetch = M6502_ACCESS_OPCODE_FETCH,
    operand_fetch = M6502_ACCESS_OPERAND_FETCH,
    data = M6502_ACCESS_DATA,
    dummy = M6502_ACCESS_DUMMY,
    stack = M6502_ACCESS_STACK,
    vector = M6502_ACCESS_VECTOR,
    jam = M6502_ACCESS_JAM
};

/* What one tick did: the bus access it made, and whether it ended an instruction. */
struct Tick {
    m6502_cycle_info_t cycle;
    m6502_tick_result_t result;
};

namespace detail {

template <class B, class = void>
struct has_peek : std::false_type {};

template <class B>
struct has_peek<B, std::void_t<decltype(std::declval<B&>().peek(std::uint16_t{}))>>
    : std::true_type {};

}  // namespace detail

/*
 * The m6502 CPU of ../mos65xx with a C++ face. Bus is any type with
 *
 *     std::uint8_t read(std::uint16_t address, Access kind);
 *     void write(std::uint16_t address, std::uint8_t value, Access kind);
 *
 * and, for a debugger, optionally `std::uint8_t peek(std::uint16_t address)`, which must not
 * trigger device side effects. The CPU calls them once per cycle; they must not throw, because the
 * calls pass through C code. The bus is held by reference and must outlive the CPU.
 *
 * Errors the caller cannot cause (null pointers, a corrupted state) are asserted; the two it can
 * cause, setting registers in the middle of an instruction and restoring a snapshot that cannot be
 * a CPU's state, return false. Anything not wrapped here is reachable through raw().
 */
template <class Bus>
class Cpu {
public:
    explicit Cpu(Bus& bus, const m6502_config_t& config = {}) {
        m6502_bus_t c_bus{};

        c_bus.context = &bus;
        c_bus.read = &read_thunk;
        c_bus.write = &write_thunk;
        if constexpr (detail::has_peek<Bus>::value) {
            c_bus.peek = &peek_thunk;
        }
        check(m6502_init(&cpu_, &c_bus, &config));
    }

    /* Schedules a reset; its seven cycles run in the next ticks. */
    void reset() { check(m6502_reset(&cpu_)); }

    /* Runs one cycle. */
    Tick tick() {
        Tick tick{};

        check(m6502_tick(&cpu_, &tick.cycle, &tick.result));
        return tick;
    }

    /* Ticks to the next instruction boundary; waits forever if RDY holds a read. */
    m6502_step_result_t step_instruction() {
        m6502_step_result_t result{};

        check(m6502_step_instruction(&cpu_, &result));
        return result;
    }

    /* Runs exactly budget cycles and returns them. */
    std::uint64_t run(std::uint64_t budget) {
        std::uint64_t cycles = 0;

        check(m6502_run(&cpu_, budget, &cycles));
        return cycles;
    }

    /* The input lines; change them between ticks. */
    void set_irq(bool asserted) { check(m6502_set_irq_line(&cpu_, asserted)); }
    void set_nmi(bool asserted) { check(m6502_set_nmi_line(&cpu_, asserted)); }
    void set_rdy(bool ready) { check(m6502_set_rdy_line(&cpu_, ready)); }
    void set_so(bool asserted) { check(m6502_set_so_line(&cpu_, asserted)); }

    m6502_registers_t registers() const {
        m6502_registers_t regs{};

        check(m6502_get_registers(&cpu_, &regs));
        return regs;
    }

    /* False, changing nothing, unless the CPU is between instructions. */
    [[nodiscard]] bool set_registers(const m6502_registers_t& regs) {
        const m6502_error_t error = m6502_set_registers(&cpu_, &regs);

        if (error == M6502_ERROR_NOT_BETWEEN_INSTRUCTIONS) {
            return false;
        }
        check(error);
        return true;
    }

    std::uint64_t cycle_count() const {
        std::uint64_t cycles = 0;

        check(m6502_get_cycle_count(&cpu_, &cycles));
        return cycles;
    }

    bool jammed() const {
        bool jammed = false;

        check(m6502_is_jammed(&cpu_, &jammed));
        return jammed;
    }

    /* The whole state, at any cycle. The bus and the config are not part of it. */
    m6502_snapshot_t snapshot() const {
        m6502_snapshot_t snapshot{};

        check(m6502_get_snapshot(&cpu_, &snapshot));
        return snapshot;
    }

    /* False, changing nothing, if the snapshot holds a state the CPU cannot be in. */
    [[nodiscard]] bool restore(const m6502_snapshot_t& snapshot) {
        const m6502_error_t error = m6502_set_snapshot(&cpu_, &snapshot);

        if (error == M6502_ERROR_INVALID_SNAPSHOT) {
            return false;
        }
        check(error);
        return true;
    }

    m6502_t& raw() { return cpu_; }
    const m6502_t& raw() const { return cpu_; }

private:
    static void check(m6502_error_t error) {
        assert(error == M6502_OK);
        (void)error;  // unused when assertions are off
    }

    /* noexcept: a bus that throws ends the program rather than unwinding through C frames. */
    static std::uint8_t read_thunk(void* context, std::uint16_t address,
                                   m6502_access_kind_t kind) noexcept {
        return static_cast<Bus*>(context)->read(address, static_cast<Access>(kind));
    }

    static void write_thunk(void* context, std::uint16_t address, std::uint8_t value,
                            m6502_access_kind_t kind) noexcept {
        static_cast<Bus*>(context)->write(address, value, static_cast<Access>(kind));
    }

    static std::uint8_t peek_thunk(void* context, std::uint16_t address) noexcept {
        return static_cast<Bus*>(context)->peek(address);
    }

    m6502_t cpu_{};
};

}  // namespace qnes

#endif

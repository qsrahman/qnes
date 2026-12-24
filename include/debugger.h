#ifndef DEBUGGER_H
#define DEBUGGER_H

#include <console.h>
#include <observer.h>

#include <cstdint>
#include <functional>
#include <vector>

namespace qnes {

enum class WatchKind { read, write, access };

/* The addresses first to last, both included. */
struct Watchpoint {
    std::uint16_t first;
    std::uint16_t last;
    WatchKind kind;
};

/* Why the console was asked to stop, and what was seen. */
struct StopInfo {
    enum class Reason { none, breakpoint, watchpoint };

    Reason reason = Reason::none;
    std::uint64_t cycle = 0;   // the CPU cycle it happened on: `m6502_cycle_info_t::cycle`
    std::uint16_t address = 0;  // the breakpoint's address, or the access's
    BusAccess access{};        // the access that hit a watchpoint
};

/*
 * Breakpoints, watchpoints and a per-cycle trace for a frontend, built on the console's Observer.
 * It attaches itself to the console on construction and lets go on destruction, so there is one at
 * a time, and it must not outlive the console.
 *
 * A breakpoint stops the console between instructions, before the one at its address runs: with
 * the registers as it will run, and `Cpu::set_registers` still allowed. A watchpoint stops it at
 * the end of the cycle of the access, which can be in the middle of an instruction (a
 * `Console::step_instruction` finishes it). Both ask the console to stop (`Console::request_stop`),
 * which `Console::run_frame` honours, and note the first thing that did in `stop()`; `resume`
 * clears the request. `tick` and `step_instruction` run whatever is asked of them.
 *
 * A watchpoint sees every access that reaches the bus, whoever made it and of whatever kind
 * (opcode and operand fetches, dummy reads, DMA transfers); a front end that wants fewer filters
 * in its own `set_trace` or by `Access`, as `StopInfo::access` says which it was.
 */
class Debugger : public Observer {
public:
    using Trace = std::function<void(const CycleEvent&)>;

    explicit Debugger(Console& console);
    ~Debugger() override;
    Debugger(const Debugger&) = delete;
    Debugger& operator=(const Debugger&) = delete;

    /* Called at the end of every CPU cycle; an empty function stops it. */
    void set_trace(Trace trace) { trace_ = std::move(trace); }

    void add_breakpoint(std::uint16_t address);
    /* Nothing happens for an address that is not a breakpoint. */
    void remove_breakpoint(std::uint16_t address);
    const std::vector<std::uint16_t>& breakpoints() const { return breakpoints_; }

    void add_watchpoint(const Watchpoint& watch) { watchpoints_.push_back(watch); }
    /* Removes the first equal one; nothing happens if there is none. */
    void remove_watchpoint(const Watchpoint& watch);
    const std::vector<Watchpoint>& watchpoints() const { return watchpoints_; }

    /* What stopped the console, or `Reason::none`; the first of the things that asked, until
     * `resume`. */
    const StopInfo& stop() const { return stop_; }
    /* Lets the console run again, after a stop. */
    void resume();

    void access(const BusAccess& access) override;
    void cycle(const CycleEvent& event) override;

private:
    void stop_with(const StopInfo& info);

    Console& console_;
    Trace trace_;
    std::vector<std::uint16_t> breakpoints_;
    std::vector<Watchpoint> watchpoints_;
    StopInfo stop_;
    bool unnumbered_ = false;  // a watchpoint hit whose cycle number is not noted yet
};

}  // namespace qnes

#endif

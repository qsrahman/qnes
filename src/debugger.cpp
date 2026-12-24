#include <debugger.h>

#include <algorithm>

namespace qnes {

Debugger::Debugger(Console& console) : console_(console) { console_.set_observer(this); }

Debugger::~Debugger() {
    if (console_.observer() == this) {
        console_.set_observer(nullptr);
    }
}

void Debugger::add_breakpoint(std::uint16_t address) {
    if (std::find(breakpoints_.begin(), breakpoints_.end(), address) == breakpoints_.end()) {
        breakpoints_.push_back(address);
    }
}

void Debugger::remove_breakpoint(std::uint16_t address) {
    breakpoints_.erase(std::remove(breakpoints_.begin(), breakpoints_.end(), address),
                       breakpoints_.end());
}

void Debugger::remove_watchpoint(const Watchpoint& watch) {
    const auto same = [&watch](const Watchpoint& other) {
        return other.first == watch.first && other.last == watch.last && other.kind == watch.kind;
    };
    const auto found = std::find_if(watchpoints_.begin(), watchpoints_.end(), same);

    if (found != watchpoints_.end()) {
        watchpoints_.erase(found);
    }
}

void Debugger::resume() {
    stop_ = StopInfo{};
    console_.clear_stop();
}

void Debugger::stop_with(const StopInfo& info) {
    if (stop_.reason == StopInfo::Reason::none) {
        stop_ = info;
    }
    console_.request_stop();
}

void Debugger::access(const BusAccess& access) {
    for (const Watchpoint& watch : watchpoints_) {
        const bool kind = watch.kind == WatchKind::access ||
                          (watch.kind == WatchKind::write) == access.write;

        if (kind && access.address >= watch.first && access.address <= watch.last) {
            StopInfo info;

            info.reason = StopInfo::Reason::watchpoint;
            info.address = access.address;
            info.access = access;
            stop_with(info);
            unnumbered_ = stop_.reason == StopInfo::Reason::watchpoint && stop_.cycle == 0;
            return;
        }
    }
}

void Debugger::cycle(const CycleEvent& event) {
    if (unnumbered_) {  // the cycle of the access, which is over now
        stop_.cycle = event.tick.cycle.cycle;
        unnumbered_ = false;
    }
    if (trace_) {
        trace_(event);
    }
    const m6502_tick_result_t result = event.tick.result;
    const bool boundary = result == M6502_TICK_INSTRUCTION_COMPLETE ||
                          result == M6502_TICK_INTERRUPT_COMPLETE ||
                          result == M6502_TICK_RESET_COMPLETE;

    if (!boundary || breakpoints_.empty()) {
        return;
    }
    const std::uint16_t pc = console_.cpu().registers().pc;

    if (std::find(breakpoints_.begin(), breakpoints_.end(), pc) != breakpoints_.end()) {
        StopInfo info;

        info.reason = StopInfo::Reason::breakpoint;
        info.cycle = event.tick.cycle.cycle;
        info.address = pc;
        stop_with(info);
    }
}

}  // namespace qnes

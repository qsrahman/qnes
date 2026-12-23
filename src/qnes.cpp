#include <qnes.h>

namespace qnes {

std::string_view version() {
    return VERSION;
}

m6502_error_t cpu_init(m6502_t& cpu, const m6502_bus_t& bus) {
    m6502_config_t config{};

    config.decimal_disabled = true;
    return m6502_init(&cpu, &bus, &config);
}

}  // namespace qnes

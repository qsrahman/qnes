#include <qnes.h>

const char* qnes_version(void) {
    return QNES_VERSION;
}

m6502_error_t qnes_cpu_init(m6502_t* cpu, const m6502_bus_t* bus) {
    const m6502_config_t config = {.decimal_disabled = true};

    return m6502_init(cpu, bus, &config);
}

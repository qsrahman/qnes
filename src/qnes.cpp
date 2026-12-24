#include <qnes.h>

namespace qnes {

std::string_view version() {
    return VERSION;
}

m6502_config_t ricoh_2a03_config() {
    m6502_config_t config{};

    config.decimal_disabled = true;
    /* The unofficial LXA/ATX #n ($AB) is A = X = (A | magic) & n. blargg's instr_test-v5 (test 03,
     * "ATX #n") expects A = X = n, which is a magic value of $FF; the CPU library's own default is
     * $EE and the zeroed config would give 0. */
    config.unstable_magic = 0xFF;
    return config;
}

}  // namespace qnes

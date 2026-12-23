#include <qnes.h>

namespace qnes {

std::string_view version() {
    return VERSION;
}

m6502_config_t ricoh_2a03_config() {
    m6502_config_t config{};

    config.decimal_disabled = true;
    return config;
}

}  // namespace qnes

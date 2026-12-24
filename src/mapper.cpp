#include <mapper.h>

#include <discrete.h>
#include <mmc1.h>
#include <mmc3.h>
#include <nrom.h>

#include <utility>

namespace qnes {

std::unique_ptr<Mapper> make_mapper(Cartridge cart) {
    switch (cart.mapper) {
    case 0:
        return Nrom::create(std::move(cart));
    case 1:
        return Mmc1::create(std::move(cart));
    case 2:
        return Uxrom::create(std::move(cart));
    case 3:
        return Cnrom::create(std::move(cart));
    case 4:
        return Mmc3::create(std::move(cart));
    case 7:
        return Axrom::create(std::move(cart));
    case 66:
        return Gxrom::create(std::move(cart));
    default:
        return nullptr;
    }
}

}  // namespace qnes

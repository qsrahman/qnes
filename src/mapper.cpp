#include <mapper.h>

#include <discrete.h>
#include <mmc1.h>
#include <mmc3.h>
#include <nrom.h>

#include <utility>

namespace qnes {

namespace {

template <class Board>
std::unique_ptr<Mapper> make(Cartridge cart) {
    return Board::create(std::move(cart));
}

/* Every board there is, in the order of its number: the one place that lists them. */
struct Entry {
    unsigned mapper;
    const char* name;
    std::unique_ptr<Mapper> (*create)(Cartridge);
};

constexpr Entry boards[] = {
    {0, "NROM", make<Nrom>},   {1, "MMC1", make<Mmc1>},   {2, "UxROM", make<Uxrom>},
    {3, "CNROM", make<Cnrom>}, {4, "MMC3", make<Mmc3>},   {7, "AxROM", make<Axrom>},
    {11, "Color Dreams", make<ColorDreams>}, {34, "BNROM", make<Bnrom>},
    {66, "GxROM", make<Gxrom>}, {71, "Camerica", make<Camerica>},
    {74, "Waixing MMC3", make<Mmc3>}, {79, "NINA-03/06", make<Nina006>},
    {140, "Jaleco JF-11/14", make<Jf11>}, {148, "Sachen SA-008-A", make<Sa008a>},
    {180, "UxROM (Crazy Climber)", make<Uxrom180>}, {191, "Xianfeng MMC3", make<Mmc3>},
};

const Entry* find(unsigned mapper) {
    for (const Entry& entry : boards) {
        if (entry.mapper == mapper) {
            return &entry;
        }
    }
    return nullptr;
}

}  // namespace

std::unique_ptr<Mapper> make_mapper(Cartridge cart) {
    const Entry* entry = find(cart.mapper);

    return entry ? entry->create(std::move(cart)) : nullptr;
}

const char* board_name(unsigned mapper) {
    const Entry* entry = find(mapper);

    return entry ? entry->name : nullptr;
}

std::string supported_mappers() {
    constexpr std::size_t count = sizeof boards / sizeof boards[0];
    std::string text;

    for (std::size_t i = 0; i < count; ++i) {
        text += i == 0 ? "" : i + 1 == count ? " and " : ", ";
        text += std::to_string(boards[i].mapper);
    }
    return text;
}

}  // namespace qnes

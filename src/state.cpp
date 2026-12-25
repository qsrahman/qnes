#include <state.h>

#include <ines.h>

#include <algorithm>
#include <array>

namespace qnes {

namespace {

constexpr std::uint32_t format_version = 3;
constexpr std::array<std::uint8_t, 4> magic = {'Q', 'N', 'S', 'T'};
constexpr std::size_t header_size = 16;  // magic, version, payload length, payload CRC-32

std::uint32_t crc32(const std::uint8_t* data, std::size_t size, std::uint32_t crc = 0) {
    crc = ~crc;
    for (std::size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ (0xEDB88320U & (0U - (crc & 1U)));
        }
    }
    return ~crc;
}

}  // namespace

void state_cartridge(StateIo& io, const Cartridge& cart) {
    const std::uint32_t fields[] = {
        cart.mapper,
        static_cast<std::uint32_t>(cart.prg.size()),
        static_cast<std::uint32_t>(cart.chr.size()),
        crc32(cart.prg.data(), cart.prg.size()),
        crc32(cart.chr.data(), cart.chr.size()),
    };

    for (const std::uint32_t expected : fields) {
        std::uint32_t found = expected;

        io.value(found);
        io.require(found == expected);
    }
}

std::vector<std::uint8_t> frame_state(const std::vector<std::uint8_t>& payload) {
    std::vector<std::uint8_t> file(magic.begin(), magic.end());
    StateIo io(file);
    auto version = format_version;
    auto length = static_cast<std::uint32_t>(payload.size());
    auto crc = crc32(payload.data(), payload.size());

    io.value(version);
    io.value(length);
    io.value(crc);
    file.insert(file.end(), payload.begin(), payload.end());
    return file;
}

bool unframe_state(const std::vector<std::uint8_t>& file, const std::uint8_t*& data,
                   std::size_t& size) {
    if (file.size() < header_size || !std::equal(magic.begin(), magic.end(), file.begin())) {
        return false;
    }
    StateIo io(file.data() + magic.size(), header_size - magic.size());
    std::uint32_t version = 0;
    std::uint32_t length = 0;
    std::uint32_t crc = 0;

    io.value(version);
    io.value(length);
    io.value(crc);
    if (version != format_version || length != file.size() - header_size) {
        return false;
    }
    data = file.data() + header_size;
    size = file.size() - header_size;
    return crc32(data, size) == crc;
}

}  // namespace qnes

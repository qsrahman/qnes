#ifndef QNES_STATE_H
#define QNES_STATE_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

namespace qnes {

struct Cartridge;

/*
 * Saves or loads the bytes of a component's state. Each component has one `state(StateIo&)` that
 * names its fields in order; with a writer the fields are appended to a buffer, with a reader they
 * are read back, so the two cannot disagree. Integers are little-endian at their own width, bool is
 * a byte of 0 or 1. A reader that runs out of bytes, or reads a value outside what `bounded`,
 * `choice` or `require` allow, fails (`ok()` goes false and stays so) and reads zeros from then on;
 * what was loaded is then not to be used.
 */
class StateIo {
public:
    /* A writer: appends to out. */
    explicit StateIo(std::vector<std::uint8_t>& out) : out_(&out) {}
    /* A reader of [data, data + size). */
    StateIo(const std::uint8_t* data, std::size_t size) : in_(data), size_(size) {}

    bool saving() const { return out_ != nullptr; }
    bool loading() const { return out_ == nullptr; }
    bool ok() const { return ok_; }
    /* A reader that has not failed and has used every byte. */
    bool done() const { return ok_ && (saving() || pos_ == size_); }
    void fail() { ok_ = false; }
    /* Loading: fails unless condition holds (for rules that tie fields together). */
    void require(bool condition) {
        if (loading() && !condition) {
            ok_ = false;
        }
    }

    template <class T>
    void value(T& v) {
        if constexpr (std::is_same_v<T, bool>) {
            std::uint8_t byte = v ? 1 : 0;

            value(byte);
            if (loading()) {
                require(byte <= 1);
                v = byte != 0;
            }
        } else {
            static_assert(std::is_integral_v<T> && sizeof(T) <= 8, "only integers are saved");
            using U = std::make_unsigned_t<T>;

            if (saving()) {
                const U u = static_cast<U>(v);

                for (std::size_t i = 0; i < sizeof(T); ++i) {
                    out_->push_back(static_cast<std::uint8_t>(u >> (8 * i)));
                }
            } else {
                U u = 0;

                for (std::size_t i = 0; i < sizeof(T); ++i) {
                    u = static_cast<U>(u | static_cast<U>(static_cast<U>(next()) << (8 * i)));
                }
                v = static_cast<T>(u);
            }
        }
    }

    template <class T, std::size_t N>
    void value(std::array<T, N>& values) {
        for (T& element : values) {
            value(element);
        }
    }

    /* An integer that must be below limit when loaded: an index, a count. */
    template <class T>
    void bounded(T& v, std::uint64_t limit) {
        value(v);
        require(static_cast<std::uint64_t>(v) < limit);
    }

    /* An enumeration whose values run up to and including last. */
    template <class E>
    void choice(E& e, E last) {
        auto raw = static_cast<std::uint8_t>(e);

        value(raw);
        require(raw <= static_cast<std::uint8_t>(last));
        if (ok_ && loading()) {
            e = static_cast<E>(raw);
        }
    }

private:
    std::uint8_t next() {
        if (pos_ >= size_) {
            ok_ = false;
            return 0;
        }
        return in_[pos_++];
    }

    std::vector<std::uint8_t>* out_ = nullptr;
    const std::uint8_t* in_ = nullptr;
    std::size_t size_ = 0;
    std::size_t pos_ = 0;
    bool ok_ = true;
};

/* Names the cartridge a state belongs to: its mapper number, the sizes and CRC-32s of its PRG and
 * CHR ROM. Saving writes them; loading fails if they are not the same cartridge's. A mapper
 * starts its state with it. */
void state_cartridge(StateIo& io, const Cartridge& cart);

/* A state file: the payload behind a header of the magic "QNST", the format version, the payload's
 * length and its CRC-32. */
std::vector<std::uint8_t> frame_state(const std::vector<std::uint8_t>& payload);
/* False if file is not such a file with the current version, whole and intact; else the payload is
 * [data, data + size) inside file. */
bool unframe_state(const std::vector<std::uint8_t>& file, const std::uint8_t*& data,
                   std::size_t& size);

}  // namespace qnes

#endif

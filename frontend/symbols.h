#ifndef QNES_FRONTEND_SYMBOLS_H
#define QNES_FRONTEND_SYMBOLS_H

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace qnes {

/*
 * Names for CPU addresses, read from a Mesen label file (.mlb), which an assembler such as ASM6f or a
 * disassembler writes. Mesen's author documents it (https://mesen.ca/docs/debugging/debuggerintegration.html
 * and the nesdev thread https://nesdev.nes.science/f3/t16619.xhtml) as one label per line,
 *
 *     Type:Address[-Address]:Name[:Comment]
 *
 * with the address in hex, an optional `$` in front, and these types: R is the internal RAM, G is a
 * CPU address ($0000-$FFFF), and P, S and W are offsets into PRG ROM, save RAM and work RAM. R and G
 * name an address qnes shows as it is, so they are kept. A P label is an offset into the ROM file's PRG
 * data, and which CPU address it has depends on the bank the mapper has at that moment; no document says
 * the S and W offsets start at $6000 on every board; so those three are counted and left out, not
 * guessed. A comment is kept ("\n" in it is a line break); a line that is blank or not of this form is
 * left out.
 */
struct Symbol {
    std::uint16_t first;
    std::uint16_t last;  // equal to first for one byte
    std::string name;
    std::string comment;
};

struct SymbolsLoaded {
    std::size_t kept = 0;
    std::size_t skipped = 0;  // a type qnes cannot place, or a line that is not a label
};

class SymbolTable {
public:
    /* Adds the labels in `text`; one with the name of an earlier one replaces it. */
    SymbolsLoaded load_mlb(std::string_view text) {
        SymbolsLoaded loaded;

        while (!text.empty()) {
            const std::size_t end = text.find('\n');
            std::string_view line = text.substr(0, end);

            text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
            if (!line.empty() && line.back() == '\r') {
                line.remove_suffix(1);
            }
            if (line.empty()) {
                continue;
            }
            const auto symbol = parse_line(line);

            if (!symbol) {
                ++loaded.skipped;
                continue;
            }
            add(*symbol);
            ++loaded.kept;
        }
        return loaded;
    }

    void clear() {
        symbols_.clear();
        by_name_.clear();
    }
    bool empty() const { return symbols_.empty(); }
    std::size_t size() const { return symbols_.size(); }

    /* The name of an address: the label of it, or "name+N" inside a labelled range (N in hex), or empty. */
    std::string name_of(std::uint16_t address) const {
        const Symbol* best = nullptr;

        for (const Symbol& symbol : symbols_) {
            if (address < symbol.first || address > symbol.last) {
                continue;
            }
            if (best == nullptr || symbol.first > best->first) {  // the innermost start
                best = &symbol;
            }
        }
        if (best == nullptr) {
            return {};
        }
        if (address == best->first) {
            return best->name;
        }
        char offset[8];

        std::snprintf(offset, sizeof offset, "+%X", address - best->first);
        return best->name + offset;
    }

    /* The label only if it starts at the address, as a line of code is labelled. */
    const Symbol* label_at(std::uint16_t address) const {
        const Symbol* found = nullptr;

        for (const Symbol& symbol : symbols_) {
            if (symbol.first == address && (found == nullptr || symbol.last < found->last)) {
                found = &symbol;
            }
        }
        return found;
    }

    /* The address of a name, exactly as written. */
    std::optional<std::uint16_t> find(std::string_view name) const {
        const auto it = by_name_.find(std::string(name));

        if (it == by_name_.end()) {
            return std::nullopt;
        }
        return symbols_[it->second].first;
    }

private:
    static std::optional<unsigned> hex(std::string_view text) {
        if (!text.empty() && text.front() == '$') {
            text.remove_prefix(1);
        }
        unsigned value = 0;
        const char* end = text.data() + text.size();
        const auto result = std::from_chars(text.data(), end, value, 16);

        if (text.empty() || result.ec != std::errc() || result.ptr != end) {
            return std::nullopt;
        }
        return value;
    }

    static std::optional<Symbol> parse_line(std::string_view line) {
        const std::size_t first_colon = line.find(':');
        const std::size_t second_colon = first_colon == std::string_view::npos ? first_colon : line.find(':', first_colon + 1);

        if (second_colon == std::string_view::npos || first_colon != 1) {
            return std::nullopt;
        }
        const char type = line[0];

        if (type != 'R' && type != 'G') {
            return std::nullopt;
        }
        const std::string_view address = line.substr(2, second_colon - 2);
        const std::size_t dash = address.find('-');
        const auto first = hex(address.substr(0, dash));
        const auto last = dash == std::string_view::npos ? first : hex(address.substr(dash + 1));
        const std::size_t limit = type == 'R' ? 0x07FF : 0xFFFF;  // the internal RAM is 2 KB

        if (!first || !last || *last < *first || *last > limit) {
            return std::nullopt;
        }
        const std::string_view rest = line.substr(second_colon + 1);
        const std::size_t third_colon = rest.find(':');
        const std::string_view name = rest.substr(0, third_colon);

        if (name.empty() || name.find(' ') != std::string_view::npos) {
            return std::nullopt;
        }
        Symbol symbol{static_cast<std::uint16_t>(*first), static_cast<std::uint16_t>(*last), std::string(name), {}};

        if (third_colon != std::string_view::npos) {
            symbol.comment = std::string(rest.substr(third_colon + 1));
            for (std::size_t at = symbol.comment.find("\\n"); at != std::string::npos;
                 at = symbol.comment.find("\\n", at + 1)) {
                symbol.comment.replace(at, 2, "\n");
            }
        }
        return symbol;
    }

    void add(const Symbol& symbol) {
        const auto it = by_name_.find(symbol.name);

        if (it != by_name_.end()) {
            symbols_[it->second] = symbol;
            return;
        }
        by_name_[symbol.name] = symbols_.size();
        symbols_.push_back(symbol);
    }

    std::vector<Symbol> symbols_;
    std::map<std::string, std::size_t> by_name_;
};

}  // namespace qnes

#endif

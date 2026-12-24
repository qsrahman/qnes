#ifndef QNES_FRONTEND_SAVE_FILES_H
#define QNES_FRONTEND_SAVE_FILES_H

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace qnes {

/*
 * Where the files kept for a game live, and reading and writing them. They sit beside the ROM and
 * are named for it: game.sav (battery RAM), game.state1 to game.state10 (the slots) and game.resume
 * (where the game was left). Paths are std::filesystem's, so this knows nothing of wxWidgets.
 */
class SaveFiles {
public:
    /* The ROM the files belong to, as an absolute path; clear() when there is none. */
    void set_rom(std::filesystem::path rom) { rom_ = std::move(rom); }
    void clear() { rom_.clear(); }
    bool has_rom() const { return !rom_.empty(); }
    const std::filesystem::path& rom() const { return rom_; }
    /* The ROM's file name without its extension, for naming other files after the game. */
    std::filesystem::path rom_stem() const { return rom_.stem(); }

    std::filesystem::path battery() const { return beside(".sav"); }
    /* Slots count from 0; the file's extension counts from 1. */
    std::filesystem::path state(int slot) const {
        return beside(".state" + std::to_string(slot + 1));
    }
    std::filesystem::path resume() const { return beside(".resume"); }

    static bool exists(const std::filesystem::path& path) {
        std::error_code error;

        return std::filesystem::exists(path, error);
    }

    /* The whole file; false if it cannot be read in full (missing, a directory, cut short). */
    static bool read(const std::filesystem::path& path, std::vector<std::uint8_t>& bytes) {
        std::error_code error;
        const std::uintmax_t size = std::filesystem::file_size(path, error);

        if (error) {
            return false;
        }
        std::ifstream file(path, std::ios::binary);

        bytes.resize(static_cast<std::size_t>(size));
        return static_cast<bool>(
            file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size)));
    }

    /* Written to a temporary file and renamed over the target, so that a crash or a full disk
     * leaves the old file whole; the temporary is removed if anything fails. */
    static bool write_atomically(const std::filesystem::path& path,
                                 const std::vector<std::uint8_t>& bytes) {
        std::filesystem::path temporary = path;
        std::error_code error;

        temporary += ".tmp";
        {
            std::ofstream file(temporary, std::ios::binary | std::ios::trunc);

            file.write(reinterpret_cast<const char*>(bytes.data()),
                       static_cast<std::streamsize>(bytes.size()));
            file.close();
            if (!file) {
                std::filesystem::remove(temporary, error);
                return false;
            }
        }
        std::filesystem::rename(temporary, path, error);
        if (error) {
            std::filesystem::remove(temporary, error);
            return false;
        }
        return true;
    }

private:
    std::filesystem::path beside(const std::string& extension) const {
        std::filesystem::path path = rom_;

        return path.replace_extension(extension);
    }

    std::filesystem::path rom_;
};

}  // namespace qnes

#endif

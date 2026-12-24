/* The frontend's files beside a ROM (frontend/save_files.h): their names, and how they are read
 * and written. */
#include <save_files.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "test_common.h"

namespace {

namespace fs = std::filesystem;
using qnes::SaveFiles;

/* A scratch folder, empty on entry and gone on exit. */
class Scratch {
public:
    explicit Scratch(const std::string& name)
        : path_(fs::temp_directory_path() / ("qnes_save_files_" + name)) {
        std::error_code error;

        fs::remove_all(path_, error);
        fs::create_directories(path_);
    }
    ~Scratch() {
        std::error_code error;

        fs::remove_all(path_, error);
    }
    const fs::path& path() const { return path_; }

private:
    fs::path path_;
};

std::size_t entries(const fs::path& directory) {
    std::size_t count = 0;

    for (const auto& entry : fs::directory_iterator(directory)) {
        (void)entry;
        ++count;
    }
    return count;
}

TEST(the_files_are_named_for_the_rom_beside_it) {
    SaveFiles files;

    CHECK(!files.has_rom());
    files.set_rom("/games/Mario Bros.nes");
    CHECK(files.has_rom() && files.rom() == fs::path("/games/Mario Bros.nes"));
    CHECK(files.battery() == fs::path("/games/Mario Bros.sav"));
    CHECK(files.resume() == fs::path("/games/Mario Bros.resume"));
    CHECK(files.state(0) == fs::path("/games/Mario Bros.state1"));  // slots count from 0
    CHECK(files.state(9) == fs::path("/games/Mario Bros.state10"));
    CHECK(files.rom_stem() == fs::path("Mario Bros"));
    files.clear();
    CHECK(!files.has_rom());
    return true;
}

TEST(only_the_last_extension_is_replaced_and_a_missing_one_is_added) {
    SaveFiles files;

    files.set_rom("/a.b/game.v2.nes");
    CHECK(files.state(2) == fs::path("/a.b/game.v2.state3"));
    files.set_rom("/games/game");
    CHECK(files.battery() == fs::path("/games/game.sav"));
    return true;
}

TEST(a_name_that_is_not_ascii_is_kept_whole) {
    SaveFiles files;

    files.set_rom(fs::u8path("/games/\xE7\x83\xAD\xE8\xA1\x80.nes"));  // two Chinese characters
    CHECK(files.battery() == fs::u8path("/games/\xE7\x83\xAD\xE8\xA1\x80.sav"));
    CHECK(files.rom_stem() == fs::u8path("\xE7\x83\xAD\xE8\xA1\x80"));
    return true;
}

TEST(what_is_written_is_read_back_and_a_second_write_replaces_it) {
    const Scratch scratch("roundtrip");
    const fs::path file = scratch.path() / "a.sav";
    std::vector<std::uint8_t> bytes;

    CHECK(SaveFiles::write_atomically(file, {1, 2, 3, 0, 255}));
    CHECK(SaveFiles::read(file, bytes));
    CHECK((bytes == std::vector<std::uint8_t>{1, 2, 3, 0, 255}));
    CHECK(SaveFiles::write_atomically(file, {9}));
    CHECK(SaveFiles::read(file, bytes));
    CHECK((bytes == std::vector<std::uint8_t>{9}));
    CHECK(entries(scratch.path()) == 1);  // no temporary left beside it
    return true;
}

/* A crash can leave the temporary behind; the next write must not build on it. */
TEST(a_temporary_left_by_a_crash_is_overwritten_not_appended_to) {
    const Scratch scratch("stale");
    const fs::path file = scratch.path() / "a.sav";
    std::vector<std::uint8_t> bytes;

    CHECK(SaveFiles::write_atomically(scratch.path() / "a.sav.tmp", {1, 1, 1, 1, 1, 1, 1, 1}));
    CHECK(SaveFiles::write_atomically(file, {5, 6}));
    CHECK(SaveFiles::read(file, bytes));
    CHECK((bytes == std::vector<std::uint8_t>{5, 6}));
    CHECK(entries(scratch.path()) == 1);
    return true;
}

TEST(an_empty_file_is_a_file) {
    const Scratch scratch("empty");
    const fs::path file = scratch.path() / "empty.sav";
    std::vector<std::uint8_t> bytes = {7};

    CHECK(SaveFiles::write_atomically(file, {}));
    CHECK(SaveFiles::exists(file));
    CHECK(SaveFiles::read(file, bytes) && bytes.empty());
    return true;
}

TEST(a_file_that_is_not_there_or_not_a_file_cannot_be_read) {
    const Scratch scratch("missing");
    std::vector<std::uint8_t> bytes;

    CHECK(!SaveFiles::exists(scratch.path() / "none.sav"));
    CHECK(!SaveFiles::read(scratch.path() / "none.sav", bytes));
    CHECK(!SaveFiles::read(scratch.path(), bytes));  // a folder
    return true;
}

TEST(a_write_that_fails_leaves_no_temporary_and_the_target_alone) {
    const Scratch scratch("failure");
    const fs::path target = scratch.path() / "game.sav";

    fs::create_directory(target);  // a rename over a folder fails
    CHECK(!SaveFiles::write_atomically(target, {1, 2, 3}));
    CHECK(fs::is_directory(target) && entries(scratch.path()) == 1);
    CHECK(!SaveFiles::write_atomically(scratch.path() / "no" / "such" / "dir.sav", {1}));
    CHECK(entries(scratch.path()) == 1);
    return true;
}

}  // namespace

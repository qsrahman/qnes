cmake_minimum_required(VERSION 3.21)

# C too: the CPU library is C and requires c_std_17 of everything that links it.
project(qnes VERSION 0.10.1 LANGUAGES C CXX)

set(CMAKE_CXX_EXTENSIONS OFF)

if(PROJECT_IS_TOP_LEVEL)
    include(CTest)
endif()

option(QNES_STRICT_WARNINGS "Treat warnings as errors and enable extra diagnostics" OFF)
set(QNES_NESTEST_ROM "" CACHE FILEPATH "nestest.nes; empty skips the nestest comparison")
set(QNES_NESTEST_LOG "" CACHE FILEPATH "nestest.log, the reference log that goes with the ROM")
set(QNES_BLARGG_DIR "" CACHE PATH "Directory of blargg test ROMs (*.nes); empty skips them")
set(QNES_BLARGG_PAL_DIR "" CACHE PATH "Directory of blargg test ROMs built for PAL (*.nes), run as a PAL console; empty skips them")
set(QNES_M6502_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../mos65xx" CACHE PATH
    "Checkout of the mos65xx library, which supplies the CPU")

if(NOT EXISTS "${QNES_M6502_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "QNES_M6502_DIR does not hold the mos65xx library: ${QNES_M6502_DIR}")
endif()
# Its own tests and CTest stay out of this build (it enables them only when top level).
add_subdirectory("${QNES_M6502_DIR}" mos65xx EXCLUDE_FROM_ALL)

set(QNES_WARNING_FLAGS)
if(MSVC)
    list(APPEND QNES_WARNING_FLAGS /W4)
else()
    list(APPEND QNES_WARNING_FLAGS -Wall -Wextra -Wpedantic)
endif()
if(QNES_STRICT_WARNINGS)
    if(MSVC)
        list(APPEND QNES_WARNING_FLAGS /WX)
    else()
        list(APPEND QNES_WARNING_FLAGS -Werror -Wconversion -Wshadow)
    endif()
endif()

add_library(qnes_core STATIC
    src/qnes.cpp
    src/ines.cpp
    src/board.cpp
    src/nrom.cpp
    src/discrete.cpp
    src/mmc1.cpp
    src/mmc3.cpp
    src/mapper.cpp
    src/apu.cpp
    src/cpu_bus.cpp
    src/console.cpp
    src/ppu.cpp
    src/state.cpp
    src/debugger.cpp
    src/palette.cpp
)
target_compile_features(qnes_core PUBLIC cxx_std_17)
target_include_directories(qnes_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_definitions(qnes_core PRIVATE VERSION="${PROJECT_VERSION}")
target_compile_options(qnes_core PRIVATE ${QNES_WARNING_FLAGS})
target_link_libraries(qnes_core PUBLIC m6502_cpp)

if(PROJECT_IS_TOP_LEVEL)
    add_executable(qnes_dump tools/dump.cpp)
    target_compile_options(qnes_dump PRIVATE ${QNES_WARNING_FLAGS})
    target_link_libraries(qnes_dump PRIVATE qnes_core)
endif()

option(QNES_BUILD_FRONTEND "Build the wxWidgets window (qnes) when wxWidgets is found" ON)
if(PROJECT_IS_TOP_LEVEL AND QNES_BUILD_FRONTEND)
    add_subdirectory(frontend)
endif()

if(PROJECT_IS_TOP_LEVEL AND BUILD_TESTING)
    add_executable(qnes_tests
        tests/test_main.cpp
        tests/test_cpu_bus.cpp
        tests/test_controller.cpp
        tests/test_keypad.cpp
        tests/test_save_files.cpp
        tests/test_console.cpp
        tests/test_apu.cpp
        tests/test_dmc.cpp
        tests/test_mixer.cpp
        tests/test_state.cpp
        tests/test_fuzz.cpp
        tests/test_debugger.cpp
        tests/test_dma.cpp
        tests/test_irq.cpp
        tests/test_ines.cpp
        tests/test_ppu_timing.cpp
        tests/test_ppu_status.cpp
        tests/test_ppu_ports.cpp
        tests/test_ppu_background.cpp
        tests/test_ppu_sprites.cpp
        tests/test_ppu_mirroring.cpp
        tests/test_mapper.cpp
        tests/test_discrete.cpp
        tests/test_mmc1.cpp
        tests/test_mmc3.cpp
        tests/test_palette.cpp
        tests/test_debug_view.cpp
        tests/test_symbols.cpp
    )
    target_compile_options(qnes_tests PRIVATE ${QNES_WARNING_FLAGS})
    target_include_directories(qnes_tests PRIVATE frontend)  # keypad.h, debug_view.h: no wxWidgets
    target_link_libraries(qnes_tests PRIVATE qnes_core)
    add_test(NAME qnes_tests COMMAND qnes_tests)

    if(QNES_NESTEST_ROM AND QNES_NESTEST_LOG)
        add_executable(qnes_nestest tests/nestest.cpp)
        target_compile_options(qnes_nestest PRIVATE ${QNES_WARNING_FLAGS})
        target_link_libraries(qnes_nestest PRIVATE qnes_core)
        add_test(NAME qnes_nestest
                 COMMAND qnes_nestest "${QNES_NESTEST_ROM}" "${QNES_NESTEST_LOG}")
    endif()

    if(QNES_BLARGG_DIR OR QNES_BLARGG_PAL_DIR)
        add_executable(qnes_blargg tests/blargg.cpp)
        target_compile_options(qnes_blargg PRIVATE ${QNES_WARNING_FLAGS})
        target_link_libraries(qnes_blargg PRIVATE qnes_core)
    endif()
    if(QNES_BLARGG_DIR)
        file(GLOB QNES_BLARGG_ROMS "${QNES_BLARGG_DIR}/*.nes")
        foreach(rom IN LISTS QNES_BLARGG_ROMS)
            get_filename_component(rom_name "${rom}" NAME_WE)
            add_test(NAME blargg_${rom_name} COMMAND qnes_blargg "${rom}")
        endforeach()
    endif()
    if(QNES_BLARGG_PAL_DIR)
        file(GLOB QNES_BLARGG_PAL_ROMS "${QNES_BLARGG_PAL_DIR}/*.nes")
        foreach(rom IN LISTS QNES_BLARGG_PAL_ROMS)
            get_filename_component(rom_name "${rom}" NAME_WLE)  # blargg's PAL ROMs: "01.len_ctr"
            add_test(NAME blargg_pal_${rom_name} COMMAND qnes_blargg --region pal "${rom}")
        endforeach()
    endif()
endif()

cmake_minimum_required(VERSION 3.21)

# C too: the CPU library is C and requires c_std_17 of everything that links it.
project(qnes VERSION 0.1.0 LANGUAGES C CXX)

if(PROJECT_IS_TOP_LEVEL)
    include(CTest)
endif()

option(QNES_STRICT_WARNINGS "Treat warnings as errors and enable extra diagnostics" OFF)
set(QNES_NESTEST_ROM "" CACHE FILEPATH "nestest.nes; empty skips the nestest comparison")
set(QNES_NESTEST_LOG "" CACHE FILEPATH "nestest.log, the reference log that goes with the ROM")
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

add_library(qnes_core STATIC src/qnes.cpp src/ines.cpp src/nrom.cpp src/cpu_bus.cpp src/console.cpp src/ppu.cpp)
set_target_properties(qnes_core PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)
target_include_directories(qnes_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_definitions(qnes_core PRIVATE VERSION="${PROJECT_VERSION}")
target_compile_options(qnes_core PRIVATE ${QNES_WARNING_FLAGS})
target_link_libraries(qnes_core PUBLIC m6502)

if(PROJECT_IS_TOP_LEVEL AND BUILD_TESTING)
    add_executable(qnes_tests tests/test_main.cpp tests/test_cpu.cpp tests/test_cpu_bus.cpp tests/test_console.cpp tests/test_ines.cpp tests/test_ppu.cpp tests/test_mapper.cpp)
    set_target_properties(qnes_tests PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
    )
    target_compile_options(qnes_tests PRIVATE ${QNES_WARNING_FLAGS})
    target_link_libraries(qnes_tests PRIVATE qnes_core)
    add_test(NAME qnes_tests COMMAND qnes_tests)

    if(QNES_NESTEST_ROM AND QNES_NESTEST_LOG)
        add_executable(qnes_nestest tests/nestest.cpp)
        set_target_properties(qnes_nestest PROPERTIES
            CXX_STANDARD 17
            CXX_STANDARD_REQUIRED ON
            CXX_EXTENSIONS OFF
        )
        target_compile_options(qnes_nestest PRIVATE ${QNES_WARNING_FLAGS})
        target_link_libraries(qnes_nestest PRIVATE qnes_core)
        add_test(NAME qnes_nestest
                 COMMAND qnes_nestest "${QNES_NESTEST_ROM}" "${QNES_NESTEST_LOG}")
    endif()
endif()

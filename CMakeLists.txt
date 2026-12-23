cmake_minimum_required(VERSION 3.21)

project(qnes VERSION 0.1.0 LANGUAGES C)

if(PROJECT_IS_TOP_LEVEL)
    include(CTest)
endif()

option(QNES_STRICT_WARNINGS "Treat warnings as errors and enable extra diagnostics" OFF)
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

# Targets arrive with PLAN.md step 0.1.

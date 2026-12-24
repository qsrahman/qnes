find_package(wxWidgets COMPONENTS core base QUIET)
if(NOT wxWidgets_FOUND)
    message(STATUS "wxWidgets not found: the window frontend (qnes) is not built")
    return()
endif()

include(${wxWidgets_USE_FILE})
add_executable(qnes MACOSX_BUNDLE main.cpp audio.cpp)
set_target_properties(qnes PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "qnes"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.qsrahman.qnes")
target_compile_options(qnes PRIVATE ${QNES_WARNING_FLAGS})
# miniaudio is a single third-party header: SYSTEM keeps the strict warnings off it.
target_include_directories(qnes SYSTEM PRIVATE third_party)
target_link_libraries(qnes PRIVATE qnes_core ${wxWidgets_LIBRARIES})

# miniaudio needs the platform's own audio libraries and nothing else.
if(APPLE)
    target_link_libraries(qnes PRIVATE "-framework CoreFoundation" "-framework CoreAudio"
                                       "-framework AudioToolbox")
elseif(NOT WIN32)
    find_package(Threads REQUIRED)
    target_link_libraries(qnes PRIVATE Threads::Threads ${CMAKE_DL_LIBS} m)
endif()

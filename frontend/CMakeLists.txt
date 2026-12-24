find_package(wxWidgets COMPONENTS core base QUIET)
if(NOT wxWidgets_FOUND)
    message(STATUS "wxWidgets not found: the window frontend (qnes_wx) is not built")
    return()
endif()

include(${wxWidgets_USE_FILE})
add_executable(qnes_wx MACOSX_BUNDLE main.cpp)
set_target_properties(qnes_wx PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "qnes"
    MACOSX_BUNDLE_GUI_IDENTIFIER "dev.qnes.qnes-wx")
target_compile_options(qnes_wx PRIVATE ${QNES_WARNING_FLAGS})
target_link_libraries(qnes_wx PRIVATE qnes_core ${wxWidgets_LIBRARIES})
